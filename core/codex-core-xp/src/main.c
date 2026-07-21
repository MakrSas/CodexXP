#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jsonutil.h"
#include "winutil.h"
#include "auth.h"
#include "configfile.h"
#include "turn.h"

#define CORE_VERSION "0.1.0"
#define PROTOCOL_VERSION "codex-xp-jsonrpc-0.1"

static void write_all(const char *s) {
    DWORD written = 0;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    WriteFile(out, s, (DWORD)strlen(s), &written, NULL);
    WriteFile(out, "\n", 1, &written, NULL);
}

static void json_get_id(const char *json, char *dst, size_t cap) {
    const char *p = strstr(json, "\"id\"");
    if (!p) {
        _snprintf(dst, cap, "null");
        return;
    }
    p = strchr(p, ':');
    if (!p) {
        _snprintf(dst, cap, "null");
        return;
    }
    p++;
    while (*p == ' ' || *p == '\t') p++;
    size_t n = 0;
    if (*p == '"') {
        dst[n++] = *p++;
        while (*p && n + 1 < cap) {
            dst[n++] = *p;
            if (*p == '"' && p[-1] != '\\') {
                p++;
                break;
            }
            p++;
        }
    } else {
        while (*p && *p != ',' && *p != '}' && n + 1 < cap) dst[n++] = *p++;
    }
    dst[n] = 0;
}

static void respond_error(const char *id, int code, const char *message) {
    char escaped[1024] = {0};
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, message);
    char out[1400];
    _snprintf(out, sizeof(out), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"error\":{\"code\":%d,\"message\":\"%s\"}}", id, code, escaped);
    write_all(out);
}

static void handle_handshake(const char *id) {
    OSVERSIONINFOW osvi;
    ZeroMemory(&osvi, sizeof(osvi));
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    GetVersionExW(&osvi);
    char out[1024];
    _snprintf(out, sizeof(out),
        "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"coreVersion\":\"%s\",\"protocolVersion\":\"%s\",\"pid\":%lu,\"windowsMajor\":%lu,\"windowsMinor\":%lu,\"build\":%lu,\"ansiCodePage\":%u,\"oemCodePage\":%u}}",
        id, CORE_VERSION, PROTOCOL_VERSION, GetCurrentProcessId(),
        osvi.dwMajorVersion, osvi.dwMinorVersion, osvi.dwBuildNumber,
        GetACP(), GetOEMCP());
    write_all(out);
}

static void handle_read_file(const char *id, const char *line) {
    char *path = json_get_string(line, "path");
    int max_bytes = json_get_int(line, "maxBytes", 65536);
    if (!path) {
        respond_error(id, -32602, "missing path");
        return;
    }
    wchar_t *wpath = utf8_to_wide(path);
    free(path);
    if (!wpath) {
        respond_error(id, -32602, "invalid utf-8 path");
        return;
    }
    HANDLE f = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wpath);
    if (f == INVALID_HANDLE_VALUE) {
        respond_error(id, (int)GetLastError(), "CreateFileW failed");
        return;
    }
    if (max_bytes < 1) max_bytes = 65536;
    char *buf = (char *)calloc((size_t)max_bytes + 1, 1);
    if (!buf) {
        CloseHandle(f);
        respond_error(id, -32000, "out of memory");
        return;
    }
    DWORD read = 0;
    BOOL ok = ReadFile(f, buf, (DWORD)max_bytes, &read, NULL);
    CloseHandle(f);
    if (!ok) {
        free(buf);
        respond_error(id, (int)GetLastError(), "ReadFile failed");
        return;
    }
    buf[read] = 0;
    size_t cap = (size_t)read * 2 + 1024;
    char *escaped = (char *)calloc(cap, 1);
    if (!escaped) {
        free(buf);
        respond_error(id, -32000, "out of memory");
        return;
    }
    size_t pos = 0;
    json_escape_append(escaped, cap, &pos, buf);
    free(buf);
    char *out = (char *)calloc(cap + 256, 1);
    if (!out) {
        free(escaped);
        respond_error(id, -32000, "out of memory");
        return;
    }
    _snprintf(out, cap + 255, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"bytes\":%lu,\"text\":\"%s\"}}", id, read, escaped);
    free(escaped);
    write_all(out);
    free(out);
}

static void handle_write_file(const char *id, const char *line) {
    char *path = json_get_string(line, "path");
    char *content = json_get_string(line, "content");
    if (!path || !content) {
        free(path);
        free(content);
        respond_error(id, -32602, "missing path or content");
        return;
    }
    wchar_t *wpath = utf8_to_wide(path);
    wchar_t *tmp = NULL;
    wchar_t *bak = NULL;
    free(path);
    if (!wpath) {
        free(content);
        respond_error(id, -32602, "invalid utf-8 path");
        return;
    }
    size_t wlen = wcslen(wpath);
    tmp = (wchar_t *)calloc(wlen + 8, sizeof(wchar_t));
    bak = (wchar_t *)calloc(wlen + 8, sizeof(wchar_t));
    if (!tmp || !bak) {
        free(content);
        free(wpath);
        free(tmp);
        free(bak);
        respond_error(id, -32000, "out of memory");
        return;
    }
    wcscpy(tmp, wpath);
    wcscat(tmp, L".tmp");
    wcscpy(bak, wpath);
    wcscat(bak, L".bak");
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        free(content);
        free(wpath);
        free(tmp);
        free(bak);
        respond_error(id, (int)GetLastError(), "CreateFileW temp failed");
        return;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(f, content, (DWORD)strlen(content), &written, NULL);
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) {
        free(content);
        DeleteFileW(tmp);
        free(wpath);
        free(tmp);
        free(bak);
        respond_error(id, (int)GetLastError(), "WriteFile failed");
        return;
    }
    if (GetFileAttributesW(wpath) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(wpath, bak, FALSE);
    }
    if (!MoveFileExW(tmp, wpath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        DWORD move_error = GetLastError();
        BOOL replaced = FALSE;
        if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) {
            replaced = MoveFileW(tmp, wpath);
            if (!replaced) move_error = GetLastError();
        } else {
            replaced = CopyFileW(tmp, wpath, FALSE);
            if (replaced) {
                DeleteFileW(tmp);
            } else {
                move_error = GetLastError();
            }
        }
        if (!replaced) {
            HANDLE direct = CreateFileW(wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (direct != INVALID_HANDLE_VALUE) {
                DWORD direct_written = 0;
                replaced = WriteFile(direct, content, (DWORD)strlen(content), &direct_written, NULL);
                FlushFileBuffers(direct);
                CloseHandle(direct);
                if (replaced) {
                    written = direct_written;
                    DeleteFileW(tmp);
                } else {
                    move_error = GetLastError();
                }
            } else {
                move_error = GetLastError();
            }
            if (!replaced) {
                free(content);
                free(wpath);
                free(tmp);
                free(bak);
                respond_error(id, (int)move_error, "replace temp file failed");
                return;
            }
        }
    }
    free(content);
    free(wpath);
    free(tmp);
    free(bak);
    char out[256];
    _snprintf(out, sizeof(out), "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"written\":%lu}}", id, written);
    write_all(out);
}

static char *read_file_utf8_for_diff(const wchar_t *path, DWORD max_bytes) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL);
    if (size == INVALID_FILE_SIZE || size > max_bytes) {
        CloseHandle(f);
        return NULL;
    }
    char *buf = (char *)calloc(size + 1, 1);
    if (!buf) {
        CloseHandle(f);
        return NULL;
    }
    DWORD read = 0;
    if (!ReadFile(f, buf, size, &read, NULL)) {
        free(buf);
        CloseHandle(f);
        return NULL;
    }
    CloseHandle(f);
    buf[read] = 0;
    return buf;
}

static const char *line_end(const char *s) {
    const char *p = s;
    while (*p && *p != '\n' && *p != '\r') p++;
    return p;
}

static const char *next_line(const char *s) {
    while (*s && *s != '\n') s++;
    if (*s == '\n') s++;
    return s;
}

static int line_equal(const char *a, const char *ae, const char *b, const char *be) {
    size_t an = (size_t)(ae - a);
    size_t bn = (size_t)(be - b);
    return an == bn && strncmp(a, b, an) == 0;
}

static void append_diff_line(char *dst, size_t cap, size_t *pos, char prefix, const char *start, const char *end) {
    char marker[4] = {prefix, ' ', 0, 0};
    json_escape_append(dst, cap, pos, marker);
    while (start < end && *pos + 8 < cap) {
        char ch[2] = {*start++, 0};
        json_escape_append(dst, cap, pos, ch);
    }
    json_escape_append(dst, cap, pos, "\n");
}

static void handle_diff_file(const char *id, const char *line) {
    char *path = json_get_string(line, "path");
    if (!path) {
        respond_error(id, -32602, "missing path");
        return;
    }
    wchar_t *wpath = utf8_to_wide(path);
    free(path);
    if (!wpath) {
        respond_error(id, -32602, "invalid utf-8 path");
        return;
    }
    size_t wlen = wcslen(wpath);
    wchar_t *bak = (wchar_t *)calloc(wlen + 8, sizeof(wchar_t));
    if (!bak) {
        free(wpath);
        respond_error(id, -32000, "out of memory");
        return;
    }
    wcscpy(bak, wpath);
    wcscat(bak, L".bak");
    char *old_text = read_file_utf8_for_diff(bak, 256 * 1024);
    char *new_text = read_file_utf8_for_diff(wpath, 256 * 1024);
    free(wpath);
    free(bak);
    if (!old_text || !new_text) {
        free(old_text);
        free(new_text);
        respond_error(id, -32001, "diff requires current file and .bak under 256 KiB");
        return;
    }
    size_t cap = strlen(old_text) + strlen(new_text) + 4096;
    char *diff = (char *)calloc(cap, 1);
    if (!diff) {
        free(old_text);
        free(new_text);
        respond_error(id, -32000, "out of memory");
        return;
    }
    size_t pos = 0;
    const char *o = old_text;
    const char *n = new_text;
    while (*o || *n) {
        const char *oe = line_end(o);
        const char *ne = line_end(n);
        if (*o && *n && line_equal(o, oe, n, ne)) {
            append_diff_line(diff, cap, &pos, ' ', o, oe);
        } else {
            if (*o) append_diff_line(diff, cap, &pos, '-', o, oe);
            if (*n) append_diff_line(diff, cap, &pos, '+', n, ne);
        }
        o = next_line(o);
        n = next_line(n);
    }
    char *out = (char *)calloc(cap + 256, 1);
    if (!out) {
        free(old_text);
        free(new_text);
        free(diff);
        respond_error(id, -32000, "out of memory");
        return;
    }
    _snprintf(out, cap + 255, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"diff\":\"%s\"}}", id, diff);
    write_all(out);
    free(old_text);
    free(new_text);
    free(diff);
    free(out);
}

typedef struct CaptureState {
    HANDLE pipe;
    char *buf;
    size_t cap;
    size_t len;
    DWORD error;
} CaptureState;

static DWORD WINAPI capture_thread_proc(LPVOID param) {
    CaptureState *state = (CaptureState *)param;
    state->cap = 8192;
    state->len = 0;
    state->buf = (char *)calloc(state->cap, 1);
    if (!state->buf) {
        state->error = ERROR_OUTOFMEMORY;
        return 1;
    }
    for (;;) {
        char tmp[2048];
        DWORD read = 0;
        BOOL ok = ReadFile(state->pipe, tmp, sizeof(tmp), &read, NULL);
        if (!ok || read == 0) break;
        if (state->len + read + 1 > state->cap) {
            size_t next = (state->len + read + 1) * 2;
            if (next > 1024 * 1024) {
                state->error = ERROR_MORE_DATA;
                break;
            }
            char *nbuf = (char *)realloc(state->buf, next);
            if (!nbuf) {
                state->error = ERROR_OUTOFMEMORY;
                return 1;
            }
            state->buf = nbuf;
            state->cap = next;
        }
        memcpy(state->buf + state->len, tmp, read);
        state->len += read;
        state->buf[state->len] = 0;
    }
    return 0;
}

static char *read_pipe_to_string_async(HANDLE pipe, HANDLE *thread, CaptureState *state) {
    ZeroMemory(state, sizeof(*state));
    state->pipe = pipe;
    *thread = CreateThread(NULL, 0, capture_thread_proc, state, 0, NULL);
    if (!*thread) return NULL;
    return (char *)1;
}

static char *finish_pipe_capture(HANDLE thread, CaptureState *state) {
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    if (state->error != 0 && state->error != ERROR_MORE_DATA) {
        free(state->buf);
        return NULL;
    }
    if (!state->buf) {
        state->buf = (char *)calloc(1, 1);
    }
    return state->buf;
}

static void handle_exec_run(const char *id, const char *line) {
    char *command = json_get_string(line, "command");
    char *cwd = json_get_string(line, "cwd");
    int timeout_ms = json_get_int(line, "timeoutMs", 30000);
    if (!command) {
        respond_error(id, -32602, "missing command");
        return;
    }
    wchar_t *wcmd = utf8_to_wide(command);
    wchar_t *wcwd = cwd ? utf8_to_wide(cwd) : NULL;
    free(command);
    free(cwd);
    if (!wcmd) {
        respond_error(id, -32602, "invalid command");
        return;
    }
    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE out_read = NULL, out_write = NULL;
    if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
        free(wcmd);
        free(wcwd);
        respond_error(id, (int)GetLastError(), "CreatePipe failed");
        return;
    }
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = out_write;
    si.hStdError = out_write;
    BOOL ok = CreateProcessW(NULL, wcmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, wcwd, &si, &pi);
    CloseHandle(out_write);
    if (!ok) {
        CloseHandle(out_read);
        free(wcmd);
        free(wcwd);
        respond_error(id, (int)GetLastError(), "CreateProcessW failed");
        return;
    }
    HANDLE reader = NULL;
    CaptureState capture;
    if (!read_pipe_to_string_async(out_read, &reader, &capture)) {
        CloseHandle(out_read);
        TerminateProcess(pi.hProcess, 125);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        free(wcmd);
        free(wcwd);
        respond_error(id, (int)GetLastError(), "CreateThread failed");
        return;
    }
    DWORD wait = WaitForSingleObject(pi.hProcess, timeout_ms < 1 ? 30000 : (DWORD)timeout_ms);
    BOOL timed_out = FALSE;
    if (wait == WAIT_TIMEOUT) {
        timed_out = TRUE;
        TerminateProcess(pi.hProcess, 124);
    }
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    char *captured = finish_pipe_capture(reader, &capture);
    CloseHandle(out_read);
    free(wcmd);
    free(wcwd);
    if (!captured) {
        respond_error(id, -32000, "failed to capture output");
        return;
    }
    size_t cap = strlen(captured) * 2 + 1024;
    char *escaped = (char *)calloc(cap, 1);
    if (!escaped) {
        free(captured);
        respond_error(id, -32000, "out of memory");
        return;
    }
    size_t pos = 0;
    json_escape_append(escaped, cap, &pos, captured);
    free(captured);
    char *out = (char *)calloc(cap + 256, 1);
    if (!out) {
        free(escaped);
        respond_error(id, -32000, "out of memory");
        return;
    }
    _snprintf(out, cap + 255, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"exitCode\":%lu,\"timedOut\":%s,\"output\":\"%s\"}}", id, exit_code, timed_out ? "true" : "false", escaped);
    free(escaped);
    write_all(out);
    free(out);
}

static void handle_account_login_start(const char *id) {
    char result[1024];
    auth_login_start(result, sizeof(result));
    char out[1400];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_account_login_complete(const char *id, const char *line) {
    char *device_auth_id = json_get_string(line, "deviceAuthId");
    char *user_code = json_get_string(line, "userCode");
    int interval = json_get_int(line, "interval", 5);
    if (!device_auth_id || !user_code) {
        respond_error(id, -32602, "missing deviceAuthId or userCode");
        free(device_auth_id);
        free(user_code);
        return;
    }
    char result[2048];
    auth_login_complete(device_auth_id, user_code, interval, result, sizeof(result));
    free(device_auth_id);
    free(user_code);
    char out[2400];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_account_read(const char *id) {
    char result[512];
    auth_read(result, sizeof(result));
    char out[700];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_account_logout(const char *id) {
    char result[128];
    auth_logout(result, sizeof(result));
    char out[300];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_config_read(const char *id) {
    char result[512];
    config_read_model_defaults(result, sizeof(result));
    char out[700];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

/* Written to stdout the moment a real response.output_text.delta event is
   parsed, interleaved with whatever else this process is doing, so the GUI
   can show text appearing live instead of only after the whole answer
   arrives. Not a JSON-RPC response (no "id") -- the GUI side recognizes it
   by its "method" and does not treat it as the answer to the in-flight
   request. */
static void emit_message_delta(const char *delta_utf8) {
    char escaped[4096];
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, delta_utf8);
    char out[4300];
    _snprintf(out, sizeof(out) - 1,
        "{\"jsonrpc\":\"2.0\",\"method\":\"codex/messageDelta\",\"params\":{\"delta\":\"%s\"}}",
        escaped);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_codex_send_message(const char *id, const char *line) {
    char *model = json_get_string(line, "model");
    char *effort = json_get_string(line, "reasoningEffort");
    char *message = json_get_string(line, "message");
    if (!message) {
        respond_error(id, -32602, "missing message");
        free(model);
        free(effort);
        return;
    }
    char result[8192];
    turn_send_message(model ? model : "gpt-5.5", effort ? effort : "medium", message,
                       result, sizeof(result), emit_message_delta);
    free(model);
    free(effort);
    free(message);
    char out[8500];
    _snprintf(out, sizeof(out) - 1, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}", id, result);
    out[sizeof(out) - 1] = 0;
    write_all(out);
}

static void handle_line(const char *line) {
    char id[128];
    json_get_id(line, id, sizeof(id));
    char *method = json_get_string(line, "method");
    if (!method) {
        respond_error(id, -32600, "missing method");
        return;
    }
    if (strcmp(method, "xp.handshake") == 0) {
        handle_handshake(id);
    } else if (strcmp(method, "project.readFile") == 0) {
        handle_read_file(id, line);
    } else if (strcmp(method, "project.writeFile") == 0) {
        handle_write_file(id, line);
    } else if (strcmp(method, "project.diffFile") == 0) {
        handle_diff_file(id, line);
    } else if (strcmp(method, "exec.run") == 0) {
        handle_exec_run(id, line);
    } else if (strcmp(method, "account/login/start") == 0) {
        handle_account_login_start(id);
    } else if (strcmp(method, "account/login/complete") == 0) {
        handle_account_login_complete(id, line);
    } else if (strcmp(method, "account/read") == 0) {
        handle_account_read(id);
    } else if (strcmp(method, "account/logout") == 0) {
        handle_account_logout(id);
    } else if (strcmp(method, "config/read") == 0) {
        handle_config_read(id);
    } else if (strcmp(method, "codex/sendMessage") == 0) {
        handle_codex_send_message(id, line);
    } else {
        respond_error(id, -32601, "method not found");
    }
    free(method);
}

int main(void) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    char line[65536];
    while (fgets(line, sizeof(line), stdin)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
            line[--n] = 0;
        }
        if (n == 0) continue;
        handle_line(line);
        fflush(stdout);
    }
    return 0;
}
