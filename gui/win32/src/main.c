#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define IDC_TRANSCRIPT 1001
#define IDC_COMPOSER 1002
#define IDC_NEW_TASK 1003
#define IDC_OPEN_FILE 1004
#define IDC_SEND 1005
#define IDC_HANDSHAKE 1006
#define IDC_RUN_VER 1007
#define IDC_PROJECT_NAME 1008
#define IDC_RUNTIME 1009

#define IDM_FILE_EXIT 40001
#define IDM_CODEX_HANDSHAKE 40002
#define IDM_CODEX_RUN_VER 40003
#define IDM_PROJECT_OPEN_FILE 40004
#define IDM_CODEX_MARKDOWN_DEMO 40005
#define IDM_FILE_NEW_TASK 40006

#define RGB_SIDEBAR RGB(30, 32, 37)
#define RGB_CANVAS RGB(21, 23, 27)
#define RGB_SURFACE RGB(35, 38, 44)
#define RGB_SURFACE_HOVER RGB(45, 49, 57)
#define RGB_BORDER RGB(61, 65, 73)
#define RGB_TEXT RGB(235, 237, 241)
#define RGB_MUTED RGB(158, 164, 176)
#define RGB_ACCENT RGB(46, 179, 124)
#define RGB_LINK RGB(114, 172, 255)
#define RGB_CODE RGB(202, 211, 224)

typedef struct CoreCapture {
    HANDLE pipe;
    char *buffer;
    DWORD length;
} CoreCapture;

static HINSTANCE g_instance;
static HWND g_transcript;
static HWND g_composer;
static HWND g_project_name;
static HWND g_runtime;
static HFONT g_font_ui;
static HFONT g_font_ui_bold;
static HFONT g_font_title;
static HFONT g_font_code;
static HBRUSH g_brush_sidebar;
static HBRUSH g_brush_canvas;
static HBRUSH g_brush_surface;
static HMODULE g_richedit;

static wchar_t *utf8_to_wide_alloc(const char *s);
static void append_markdown(const wchar_t *markdown);

static void set_font(HWND hwnd, HFONT font) {
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)font, TRUE);
}

static HWND create_label(HWND parent, int id, const wchar_t *text) {
    HWND label = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_instance, NULL);
    set_font(label, g_font_ui);
    return label;
}

static HWND create_button(HWND parent, int id, const wchar_t *text) {
    HWND button = CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
        0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_instance, NULL);
    set_font(button, g_font_ui_bold);
    return button;
}

static void set_rich_background(HWND hwnd, COLORREF color) {
    SendMessageW(hwnd, EM_SETBKGNDCOLOR, FALSE, (LPARAM)color);
}

static void rich_set_format(HWND hwnd, LONG start, LONG end, COLORREF color,
                            BOOL bold, BOOL code, int points) {
    CHARFORMATW cf;
    ZeroMemory(&cf, sizeof(cf));
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_FACE | CFM_SIZE;
    cf.crTextColor = color;
    cf.dwEffects = bold ? CFE_BOLD : 0;
    cf.yHeight = points * 20;
    lstrcpynW(cf.szFaceName, code ? L"Courier New" : L"Tahoma", LF_FACESIZE);
    SendMessageW(hwnd, EM_SETSEL, start, end);
    SendMessageW(hwnd, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

static void rich_append_segment(const wchar_t *text, COLORREF color,
                                BOOL bold, BOOL code, int points) {
    LONG start = GetWindowTextLengthW(g_transcript);
    SendMessageW(g_transcript, EM_SETSEL, start, start);
    SendMessageW(g_transcript, EM_REPLACESEL, FALSE, (LPARAM)text);
    LONG end = GetWindowTextLengthW(g_transcript);
    rich_set_format(g_transcript, start, end, color, bold, code, points);
}

static void rich_append_inline(const wchar_t *text, COLORREF color, BOOL bold, int points) {
    const wchar_t *cursor = text;
    const wchar_t *segment = cursor;
    BOOL in_bold = bold;
    BOOL in_code = FALSE;
    while (*cursor) {
        BOOL marker_bold = cursor[0] == L'*' && cursor[1] == L'*';
        BOOL marker_code = cursor[0] == L'`';
        if (!marker_bold && !marker_code) {
            cursor++;
            continue;
        }
        if (cursor > segment) {
            size_t n = (size_t)(cursor - segment);
            wchar_t *part = (wchar_t *)LocalAlloc(LMEM_FIXED, (n + 1) * sizeof(wchar_t));
            if (part) {
                CopyMemory(part, segment, n * sizeof(wchar_t));
                part[n] = 0;
                rich_append_segment(part, in_code ? RGB_CODE : color, in_bold, in_code, points);
                LocalFree(part);
            }
        }
        if (marker_bold) {
            in_bold = !in_bold;
            cursor += 2;
        } else {
            in_code = !in_code;
            cursor++;
        }
        segment = cursor;
    }
    if (cursor > segment) {
        rich_append_segment(segment, in_code ? RGB_CODE : color, in_bold, in_code, points);
    }
}

static void append_markdown_line(const wchar_t *line, BOOL *in_code_block) {
    if (wcsncmp(line, L"```", 3) == 0) {
        *in_code_block = !*in_code_block;
        rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 10);
        return;
    }
    if (*in_code_block) {
        rich_append_segment(line, RGB_CODE, FALSE, TRUE, 10);
        rich_append_segment(L"\r\n", RGB_CODE, FALSE, TRUE, 10);
        return;
    }
    if (line[0] == L'#') {
        int level = 0;
        while (line[level] == L'#') level++;
        const wchar_t *body = line + level;
        while (*body == L' ') body++;
        rich_append_inline(body, RGB_TEXT, TRUE, level == 1 ? 16 : 13);
        rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 10);
        return;
    }
    if ((line[0] == L'-' || line[0] == L'*') && line[1] == L' ') {
        rich_append_segment(L"\x2022 ", RGB_ACCENT, TRUE, FALSE, 10);
        rich_append_inline(line + 2, RGB_TEXT, FALSE, 10);
        rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 10);
        return;
    }
    if (line[0] == L'>' && line[1] == L' ') {
        rich_append_segment(L"| ", RGB_LINK, TRUE, FALSE, 10);
        rich_append_inline(line + 2, RGB_MUTED, FALSE, 10);
        rich_append_segment(L"\r\n", RGB_MUTED, FALSE, FALSE, 10);
        return;
    }
    rich_append_inline(line, RGB_TEXT, FALSE, 10);
    rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 10);
}

static void append_markdown(const wchar_t *markdown) {
    const wchar_t *p = markdown;
    BOOL in_code_block = FALSE;
    while (*p) {
        const wchar_t *end = p;
        while (*end && *end != L'\n' && *end != L'\r') end++;
        size_t n = (size_t)(end - p);
        wchar_t *line = (wchar_t *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, (n + 1) * sizeof(wchar_t));
        if (line) {
            CopyMemory(line, p, n * sizeof(wchar_t));
            append_markdown_line(line, &in_code_block);
            LocalFree(line);
        }
        while (*end == L'\n' || *end == L'\r') end++;
        p = end;
    }
    SendMessageW(g_transcript, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(g_transcript, EM_SCROLLCARET, 0, 0);
}

static void append_message(const wchar_t *author, const wchar_t *body, BOOL user) {
    rich_append_segment(author, user ? RGB_ACCENT : RGB_LINK, TRUE, FALSE, 10);
    rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 10);
    append_markdown(body);
    rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 9);
}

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
    DWORD cap = 8192;
    capture->buffer = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, cap);
    capture->length = 0;
    if (!capture->buffer) return 1;
    for (;;) {
        char chunk[2048];
        DWORD read = 0;
        if (!ReadFile(capture->pipe, chunk, sizeof(chunk), &read, NULL) || read == 0) break;
        if (capture->length + read + 1 > cap) {
            DWORD next_cap = (capture->length + read + 1) * 2;
            if (next_cap > 1024 * 1024) break;
            char *next = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, next_cap);
            if (!next) break;
            CopyMemory(next, capture->buffer, capture->length);
            LocalFree(capture->buffer);
            capture->buffer = next;
            cap = next_cap;
        }
        CopyMemory(capture->buffer + capture->length, chunk, read);
        capture->length += read;
        capture->buffer[capture->length] = 0;
    }
    return 0;
}

static char *run_core_request(const char *request) {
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
    CoreCapture capture;
    ZeroMemory(&capture, sizeof(capture));
    capture.pipe = child_stdout_read;
    HANDLE reader = CreateThread(NULL, 0, core_capture_thread, &capture, 0, NULL);
    DWORD written = 0;
    WriteFile(child_stdin_write, request, (DWORD)lstrlenA(request), &written, NULL);
    WriteFile(child_stdin_write, "\n", 1, &written, NULL);
    CloseHandle(child_stdin_write);
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 124);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (reader) {
        WaitForSingleObject(reader, 10000);
        CloseHandle(reader);
    }
    CloseHandle(child_stdout_read);
    return capture.buffer;
}

static wchar_t *utf8_to_wide_alloc(const char *s) {
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) return NULL;
    wchar_t *wide = (wchar_t *)LocalAlloc(LMEM_FIXED, (UINT)need * sizeof(wchar_t));
    if (!wide) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, wide, need);
    return wide;
}

static char *wide_to_utf8_alloc(const wchar_t *wide) {
    int need = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *text = (char *)LocalAlloc(LMEM_FIXED, (UINT)need);
    if (!text) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, need, NULL, NULL);
    return text;
}

static void json_escape_append(char *dst, size_t cap, size_t *pos, const char *src) {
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

static char *json_get_string_alloc(const char *json, const char *key) {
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

static void append_core_result(const wchar_t *title, const char *response) {
    wchar_t *wide = utf8_to_wide_alloc(response ? response : "");
    append_message(title, L"```\n", FALSE);
    if (wide) {
        rich_append_segment(wide, RGB_CODE, FALSE, TRUE, 9);
        rich_append_segment(L"\r\n", RGB_CODE, FALSE, TRUE, 9);
        LocalFree(wide);
    } else {
        rich_append_segment(L"No response from local core.\r\n", RGB_CODE, FALSE, TRUE, 9);
    }
    rich_append_segment(L"\r\n", RGB_TEXT, FALSE, FALSE, 9);
}

static void do_handshake(void) {
    char *response = run_core_request("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"xp.handshake\",\"params\":{}}");
    append_core_result(L"Local core", response);
    if (response) LocalFree(response);
}

static void do_run_ver(void) {
    char *response = run_core_request("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"exec.run\",\"params\":{\"command\":\"cmd.exe /c ver\",\"timeoutMs\":10000}}");
    append_core_result(L"Command result", response);
    if (response) LocalFree(response);
}

static void open_markdown_file(void) {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetParent(g_transcript);
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Markdown and text\0*.md;*.markdown;*.txt\0Source files\0*.c;*.h;*.cpp;*.hpp;*.rs;*.toml;*.json\0All files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;
    char *utf8 = wide_to_utf8_alloc(path);
    if (!utf8) return;
    char escaped[MAX_PATH * 2] = {0};
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, utf8);
    LocalFree(utf8);
    char request[MAX_PATH * 3];
    _snprintf(request, sizeof(request), "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"project.readFile\",\"params\":{\"path\":\"%s\",\"maxBytes\":65536}}", escaped);
    char *response = run_core_request(request);
    char *text = response ? json_get_string_alloc(response, "text") : NULL;
    const wchar_t *name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    SetWindowTextW(g_project_name, name);
    if (text) {
        wchar_t *wide = utf8_to_wide_alloc(text);
        append_message(name, wide ? wide : L"Unable to decode this file as UTF-8.", FALSE);
        if (wide) LocalFree(wide);
        LocalFree(text);
    } else {
        append_core_result(L"File read", response);
    }
    if (response) LocalFree(response);
}

static void new_task(void) {
    SetWindowTextW(g_project_name, L"No file selected");
    SetWindowTextW(g_transcript, L"");
    append_message(L"Codex", L"# New task\n\nStart with a question, a file, or a local core action.", FALSE);
    SetFocus(g_composer);
}

static void show_markdown_demo(void) {
    append_message(L"Codex", L"# Markdown preview\n\n- Native RichEdit renderer\n- **Bold text** and `inline code`\n- Quoted context\n\n> No browser engine is required.\n\n```\ncmd.exe /c ver\n```", FALSE);
}

static void send_composer(void) {
    int length = GetWindowTextLengthW(g_composer);
    if (length < 1) return;
    wchar_t *text = (wchar_t *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, (length + 1) * sizeof(wchar_t));
    if (!text) return;
    GetWindowTextW(g_composer, text, length + 1);
    append_message(L"You", text, TRUE);
    SetWindowTextW(g_composer, L"");
    append_message(L"Codex", L"The native workspace accepted this message. Cloud chat will be connected after the device-login and TLS layer is added to the core.", FALSE);
    LocalFree(text);
}

static HMENU build_menu(void) {
    HMENU menu = CreateMenu();
    HMENU file = CreatePopupMenu();
    HMENU project = CreatePopupMenu();
    HMENU codex = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_FILE_NEW_TASK, L"New Task");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, IDM_FILE_EXIT, L"Exit");
    AppendMenuW(project, MF_STRING, IDM_PROJECT_OPEN_FILE, L"Open File...");
    AppendMenuW(codex, MF_STRING, IDM_CODEX_HANDSHAKE, L"Core Handshake");
    AppendMenuW(codex, MF_STRING, IDM_CODEX_RUN_VER, L"Run Windows Version Check");
    AppendMenuW(codex, MF_STRING, IDM_CODEX_MARKDOWN_DEMO, L"Markdown Preview Demo");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)file, L"File");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)project, L"Project");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)codex, L"Codex");
    return menu;
}

static void draw_button(const DRAWITEMSTRUCT *item) {
    HDC dc = item->hDC;
    RECT rect = item->rcItem;
    BOOL primary = item->CtlID == IDC_SEND || item->CtlID == IDC_NEW_TASK;
    BOOL hot = (item->itemState & ODS_SELECTED) != 0;
    COLORREF fill = primary ? RGB_ACCENT : (hot ? RGB_SURFACE_HOVER : RGB_SURFACE);
    HBRUSH brush = CreateSolidBrush(fill);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
    HBRUSH edge = CreateSolidBrush(primary ? RGB_ACCENT : RGB_BORDER);
    FrameRect(dc, &rect, edge);
    DeleteObject(edge);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, primary ? RGB(15, 35, 25) : RGB_TEXT);
    HFONT old = (HFONT)SelectObject(dc, g_font_ui_bold);
    wchar_t caption[128];
    GetWindowTextW(item->hwndItem, caption, 128);
    DrawTextW(dc, caption, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

static void layout_controls(HWND hwnd, int width, int height) {
    int sidebar = width < 860 ? 190 : 232;
    int details = width < 980 ? 0 : 238;
    int body_left = sidebar + 24;
    int body_right = width - details - 24;
    int composer_height = 92;
    int composer_top = height - composer_height - 22;
    int transcript_top = 92;
    int transcript_height = composer_top - transcript_top - 14;

    MoveWindow(GetDlgItem(hwnd, IDC_NEW_TASK), 16, 58, sidebar - 32, 34, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_OPEN_FILE), 16, 102, sidebar - 32, 30, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_HANDSHAKE), 16, height - 100, sidebar - 32, 28, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_RUN_VER), 16, height - 64, sidebar - 32, 28, TRUE);
    MoveWindow(g_transcript, body_left, transcript_top, body_right - body_left, transcript_height, TRUE);
    MoveWindow(g_composer, body_left, composer_top, body_right - body_left - 92, composer_height, TRUE);
    MoveWindow(GetDlgItem(hwnd, IDC_SEND), body_right - 82, composer_top + composer_height - 34, 82, 34, TRUE);
    if (details) {
        MoveWindow(g_project_name, width - details + 22, 120, details - 44, 24, TRUE);
        MoveWindow(g_runtime, width - details + 22, 214, details - 44, 42, TRUE);
    }
    ShowWindow(g_project_name, details ? SW_SHOW : SW_HIDE);
    ShowWindow(g_runtime, details ? SW_SHOW : SW_HIDE);
}

static void paint_shell(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    int width = client.right;
    int height = client.bottom;
    int sidebar = width < 860 ? 190 : 232;
    int details = width < 980 ? 0 : 238;
    RECT r = {0, 0, width, height};
    FillRect(dc, &r, g_brush_canvas);
    r.right = sidebar;
    FillRect(dc, &r, g_brush_sidebar);
    if (details) {
        r.left = width - details;
        r.right = width;
        FillRect(dc, &r, g_brush_sidebar);
    }
    HPEN pen = CreatePen(PS_SOLID, 1, RGB_BORDER);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    MoveToEx(dc, sidebar, 0, NULL); LineTo(dc, sidebar, height);
    if (details) { MoveToEx(dc, width - details, 0, NULL); LineTo(dc, width - details, height); }
    MoveToEx(dc, sidebar, 52, NULL); LineTo(dc, width - details, 52);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB_TEXT);
    HFONT old = (HFONT)SelectObject(dc, g_font_title);
    TextOutW(dc, 16, 17, L"Codex", 5);
    TextOutW(dc, sidebar + 24, 17, L"New task", 8);
    if (details) TextOutW(dc, width - details + 22, 78, L"Context", 7);
    SelectObject(dc, g_font_ui_bold);
    SetTextColor(dc, RGB_MUTED);
    TextOutW(dc, 16, 150, L"WORKSPACE", 9);
    if (details) {
        TextOutW(dc, width - details + 22, 101, L"PROJECT", 7);
        TextOutW(dc, width - details + 22, 194, L"RUNTIME", 7);
    }
    SelectObject(dc, old);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_richedit = LoadLibraryW(L"Riched20.dll");
        g_transcript = CreateWindowExW(0, L"RichEdit20W", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_TRANSCRIPT, g_instance, NULL);
        g_composer = CreateWindowExW(WS_EX_CLIENTEDGE, L"RichEdit20W", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL,
            0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_COMPOSER, g_instance, NULL);
        set_font(g_transcript, g_font_ui);
        set_font(g_composer, g_font_ui);
        set_rich_background(g_transcript, RGB_CANVAS);
        set_rich_background(g_composer, RGB_SURFACE);
        create_button(hwnd, IDC_NEW_TASK, L"+ New task");
        create_button(hwnd, IDC_OPEN_FILE, L"Open file");
        create_button(hwnd, IDC_HANDSHAKE, L"Core status");
        create_button(hwnd, IDC_RUN_VER, L"Run smoke test");
        create_button(hwnd, IDC_SEND, L"Send");
        g_project_name = create_label(hwnd, IDC_PROJECT_NAME, L"No file selected");
        g_runtime = create_label(hwnd, IDC_RUNTIME, L"Native Win32\r\nWindows XP compatible");
        append_message(L"Codex", L"# New task\n\nStart with a question, a file, or a local core action.", FALSE);
        return 0;
    case WM_SIZE:
        layout_controls(hwnd, LOWORD(lp), HIWORD(lp));
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_PAINT:
        paint_shell(hwnd);
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        HWND control = (HWND)lp;
        SetTextColor(dc, RGB_TEXT);
        SetBkColor(dc, control == g_composer ? RGB_SURFACE : RGB_CANVAS);
        return (LRESULT)(control == g_composer ? g_brush_surface : g_brush_canvas);
    }
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp, RGB_MUTED);
        SetBkColor((HDC)wp, RGB_SIDEBAR);
        return (LRESULT)g_brush_sidebar;
    case WM_DRAWITEM:
        draw_button((DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_FILE_EXIT: DestroyWindow(hwnd); return 0;
        case IDM_FILE_NEW_TASK:
        case IDC_NEW_TASK: new_task(); return 0;
        case IDM_PROJECT_OPEN_FILE:
        case IDC_OPEN_FILE: open_markdown_file(); return 0;
        case IDM_CODEX_HANDSHAKE:
        case IDC_HANDSHAKE: do_handshake(); return 0;
        case IDM_CODEX_RUN_VER:
        case IDC_RUN_VER: do_run_ver(); return 0;
        case IDM_CODEX_MARKDOWN_DEMO: show_markdown_demo(); return 0;
        case IDC_SEND: send_composer(); return 0;
        }
        break;
    case WM_DESTROY:
        if (g_richedit) FreeLibrary(g_richedit);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show) {
    (void)previous;
    (void)command;
    g_instance = instance;
    g_font_ui = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
    g_font_ui_bold = CreateFontW(-15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
    g_font_title = CreateFontW(-18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
    g_font_code = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              FIXED_PITCH | FF_MODERN, L"Courier New");
    g_brush_sidebar = CreateSolidBrush(RGB_SIDEBAR);
    g_brush_canvas = CreateSolidBrush(RGB_CANVAS);
    g_brush_surface = CreateSolidBrush(RGB_SURFACE);
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_brush_canvas;
    wc.lpszClassName = L"CodexXPMainWindow";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Codex XP",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
        NULL, build_menu(), instance, NULL);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    MSG message;
    while (GetMessageW(&message, NULL, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DeleteObject(g_font_ui);
    DeleteObject(g_font_ui_bold);
    DeleteObject(g_font_title);
    DeleteObject(g_font_code);
    DeleteObject(g_brush_sidebar);
    DeleteObject(g_brush_canvas);
    DeleteObject(g_brush_surface);
    return (int)message.wParam;
}
