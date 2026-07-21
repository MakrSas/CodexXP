#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include "corebridge.h"
#include "resource_ids.h"
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

typedef struct CoreCapture {
    HANDLE pipe;
    char *buffer;
    DWORD length;
    DWORD cap;
    /* When stream_target is non-NULL, every complete line read from the
       child's stdout is inspected: a "codex/messageDelta" notification is
       posted immediately (and NOT added to `buffer`) instead of being
       accumulated for the final return value. Any other line (the real
       final JSON-RPC response) is appended to `buffer` as usual. When
       stream_target is NULL this whole line-buffering path is skipped and
       bytes are accumulated exactly as before (zero behavior change for
       every non-streaming caller). */
    HWND stream_target;
    int stream_delta_kind;
    char line_buf[8192];
    DWORD line_len;
} CoreCapture;

static void capture_grow(CoreCapture *capture, DWORD extra) {
    if (capture->length + extra + 1 <= capture->cap) return;
    DWORD next_cap = (capture->length + extra + 1) * 2;
    char *next = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, next_cap);
    if (!next) return;
    if (capture->buffer) {
        CopyMemory(next, capture->buffer, capture->length);
        LocalFree(capture->buffer);
    }
    capture->buffer = next;
    capture->cap = next_cap;
}

static void capture_append_final(CoreCapture *capture, const char *data, DWORD len) {
    capture_grow(capture, len);
    if (!capture->buffer) return;
    CopyMemory(capture->buffer + capture->length, data, len);
    capture->length += len;
    capture->buffer[capture->length] = 0;
}

/* Handles one complete line (no trailing newline) from the child's stdout.
   A real notification line looks like {"jsonrpc":"2.0","method":"codex/
   messageDelta","params":{"delta":"..."}} -- no "id", so it can never be
   mistaken for the actual JSON-RPC response, which always echoes back the
   request's id. */
static void capture_process_line(CoreCapture *capture, const char *line, DWORD linelen) {
    if (capture->stream_target) {
        char *linebuf = (char *)LocalAlloc(LMEM_FIXED, linelen + 1);
        if (linebuf) {
            CopyMemory(linebuf, line, linelen);
            linebuf[linelen] = 0;
            if (strstr(linebuf, "\"method\":\"codex/messageDelta\"") != NULL) {
                char *delta = json_get_string_alloc(linebuf, "delta");
                LocalFree(linebuf);
                if (delta) {
                    PostMessageW(capture->stream_target, WM_APP_CORE_RESULT,
                                 (WPARAM)capture->stream_delta_kind, (LPARAM)delta);
                }
                return;
            }
            LocalFree(linebuf);
        }
    }
    capture_append_final(capture, line, linelen);
    capture_append_final(capture, "\n", 1);
}

/* Guards the single in-flight codex-core-xp.exe child process handle so the
   UI thread can cancel it. Only one core request runs at a time (the shell
   disables Run/Handshake/Diff while g_app.core_busy is set), so a plain
   volatile handle is sufficient here without a critical section. */
static HANDLE volatile g_inflight_process = NULL;

static wchar_t *exe_dir(void) {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, path, MAX_PATH)) return NULL;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash) *slash = 0;
    size_t bytes = (wcslen(path) + 1) * sizeof(wchar_t);
    wchar_t *out = (wchar_t *)LocalAlloc(LMEM_FIXED, bytes);
    if (out) CopyMemory(out, path, bytes);
    return out;
}

static DWORD WINAPI core_capture_thread(LPVOID parameter) {
    CoreCapture *capture = (CoreCapture *)parameter;
    capture->cap = 8192;
    capture->buffer = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, capture->cap);
    capture->length = 0;
    capture->line_len = 0;
    if (!capture->buffer) return 1;
    for (;;) {
        char chunk[2048];
        DWORD read = 0;
        if (!ReadFile(capture->pipe, chunk, sizeof(chunk), &read, NULL) || read == 0) break;
        for (DWORD i = 0; i < read; i++) {
            char c = chunk[i];
            if (capture->line_len + 1 < sizeof(capture->line_buf)) {
                capture->line_buf[capture->line_len++] = c;
            }
            if (c == '\n') {
                DWORD linelen = capture->line_len;
                if (linelen > 0 && capture->line_buf[linelen - 1] == '\n') linelen--;
                if (linelen > 0 && capture->line_buf[linelen - 1] == '\r') linelen--;
                capture_process_line(capture, capture->line_buf, linelen);
                capture->line_len = 0;
            }
        }
    }
    if (capture->line_len > 0) {
        capture_process_line(capture, capture->line_buf, capture->line_len);
        capture->line_len = 0;
    }
    return 0;
}

static char *run_core_request_timeout_ex(const char *request, DWORD timeout_ms,
                                          HWND stream_target, int stream_delta_kind) {
    wchar_t *dir = exe_dir();
    if (!dir) return NULL;
    wchar_t core_path[MAX_PATH];
    _snwprintf(core_path, MAX_PATH, L"%s\\codex-core-xp.exe", dir);

    SECURITY_ATTRIBUTES sa;
    ZeroMemory(&sa, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE child_stdin_read = NULL, child_stdin_write = NULL;
    HANDLE child_stdout_read = NULL, child_stdout_write = NULL;
    if (!CreatePipe(&child_stdin_read, &child_stdin_write, &sa, 0) ||
        !CreatePipe(&child_stdout_read, &child_stdout_write, &sa, 0)) {
        LocalFree(dir);
        return NULL;
    }
    SetHandleInformation(child_stdin_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(child_stdout_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = child_stdin_read;
    si.hStdOutput = child_stdout_write;
    si.hStdError = child_stdout_write;
    BOOL started = CreateProcessW(core_path, NULL, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                 NULL, dir, &si, &pi);
    LocalFree(dir);
    CloseHandle(child_stdin_read);
    CloseHandle(child_stdout_write);
    if (!started) {
        CloseHandle(child_stdin_write);
        CloseHandle(child_stdout_read);
        return NULL;
    }
    g_inflight_process = pi.hProcess;
    CoreCapture capture;
    ZeroMemory(&capture, sizeof(capture));
    capture.pipe = child_stdout_read;
    capture.stream_target = stream_target;
    capture.stream_delta_kind = stream_delta_kind;
    HANDLE reader = CreateThread(NULL, 0, core_capture_thread, &capture, 0, NULL);
    DWORD written = 0;
    WriteFile(child_stdin_write, request, (DWORD)lstrlenA(request), &written, NULL);
    WriteFile(child_stdin_write, "\n", 1, &written, NULL);
    CloseHandle(child_stdin_write);
    if (WaitForSingleObject(pi.hProcess, timeout_ms) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 124);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    g_inflight_process = NULL;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (reader) {
        WaitForSingleObject(reader, 10000);
        CloseHandle(reader);
    }
    CloseHandle(child_stdout_read);
    return capture.buffer;
}

char *run_core_request_timeout(const char *request, DWORD timeout_ms) {
    return run_core_request_timeout_ex(request, timeout_ms, NULL, 0);
}

char *run_core_request(const char *request) {
    return run_core_request_timeout(request, 10000);
}

void core_cancel_inflight(void) {
    HANDLE process = g_inflight_process;
    if (process) {
        TerminateProcess(process, 125);
    }
}

typedef struct AsyncCoreJob {
    HWND target;
    int kind;
    char *request;
    DWORD timeout_ms;
    int delta_kind; /* 0 = no live streaming for this job */
} AsyncCoreJob;

static DWORD WINAPI async_core_worker(LPVOID parameter) {
    AsyncCoreJob *job = (AsyncCoreJob *)parameter;
    char *response = run_core_request_timeout_ex(job->request, job->timeout_ms,
                                                  job->delta_kind ? job->target : NULL,
                                                  job->delta_kind);
    LocalFree(job->request);
    PostMessageW(job->target, WM_APP_CORE_RESULT, (WPARAM)job->kind, (LPARAM)response);
    LocalFree(job);
    return 0;
}

static void core_request_async_ex(HWND target, int kind, char *request, DWORD timeout_ms, int delta_kind) {
    AsyncCoreJob *job = (AsyncCoreJob *)LocalAlloc(LMEM_FIXED, sizeof(AsyncCoreJob));
    if (!job) {
        LocalFree(request);
        PostMessageW(target, WM_APP_CORE_RESULT, (WPARAM)kind, (LPARAM)NULL);
        return;
    }
    job->target = target;
    job->kind = kind;
    job->request = request;
    job->timeout_ms = timeout_ms;
    job->delta_kind = delta_kind;
    HANDLE thread = CreateThread(NULL, 0, async_core_worker, job, 0, NULL);
    if (!thread) {
        LocalFree(job->request);
        LocalFree(job);
        PostMessageW(target, WM_APP_CORE_RESULT, (WPARAM)kind, (LPARAM)NULL);
        return;
    }
    CloseHandle(thread);
}

void core_request_async_timeout(HWND target, int kind, char *request, DWORD timeout_ms) {
    core_request_async_ex(target, kind, request, timeout_ms, 0);
}

void core_request_async(HWND target, int kind, char *request) {
    core_request_async_timeout(target, kind, request, 10000);
}

void core_request_async_stream(HWND target, int kind, char *request, DWORD timeout_ms, int delta_kind) {
    core_request_async_ex(target, kind, request, timeout_ms, delta_kind);
}

wchar_t *utf8_to_wide_alloc(const char *s) {
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) return NULL;
    wchar_t *wide = (wchar_t *)LocalAlloc(LMEM_FIXED, (UINT)need * sizeof(wchar_t));
    if (!wide) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, wide, need);
    return wide;
}

char *wide_to_utf8_alloc(const wchar_t *wide) {
    int need = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *text = (char *)LocalAlloc(LMEM_FIXED, (UINT)need);
    if (!text) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, need, NULL, NULL);
    return text;
}

void json_escape_append(char *dst, size_t cap, size_t *pos, const char *src) {
    while (*src && *pos + 7 < cap) {
        unsigned char c = (unsigned char)*src++;
        if (c == '\\' || c == '"') {
            dst[(*pos)++] = '\\'; dst[(*pos)++] = (char)c;
        } else if (c == '\n') {
            dst[(*pos)++] = '\\'; dst[(*pos)++] = 'n';
        } else if (c == '\r') {
            dst[(*pos)++] = '\\'; dst[(*pos)++] = 'r';
        } else if (c == '\t') {
            dst[(*pos)++] = '\\'; dst[(*pos)++] = 't';
        } else {
            dst[(*pos)++] = (char)c;
        }
    }
    dst[*pos] = 0;
}

char *json_get_string_alloc(const char *json, const char *key) {
    char pattern[96];
    _snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return NULL;
    p = strchr(p + lstrlenA(pattern), ':');
    if (!p) return NULL;
    while (*++p == ' ' || *p == '\t') { }
    if (*p != '"') return NULL;
    p++;
    char *result = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, lstrlenA(p) + 1);
    if (!result) return NULL;
    char *out = result;
    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            if (*p == 'n') *out++ = '\n';
            else if (*p == 'r') *out++ = '\r';
            else if (*p == 't') *out++ = '\t';
            else if (*p == '\\' || *p == '"') *out++ = *p;
            else *out++ = *p;
            if (*p) p++;
        } else {
            *out++ = *p++;
        }
    }
    *out = 0;
    return result;
}

int json_get_int_alloc(const char *json, const char *key, int fallback) {
    char pattern[96];
    _snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return fallback;
    p = strchr(p + lstrlenA(pattern), ':');
    if (!p) return fallback;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    /* Some real-world APIs send numeric fields as JSON strings; skip an
       optional opening quote (see the matching fix in the core's
       jsonutil.c -- OpenAI's device-code "interval" field does this). */
    if (*p == '"') p++;
    return atoi(p);
}
