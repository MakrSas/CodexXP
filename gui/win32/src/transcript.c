#include "transcript.h"
#include "appstate.h"
#include "corebridge.h"
#include <richedit.h>
#include <wchar.h>

#ifndef COLOR_HOTLIGHT
#define COLOR_HOTLIGHT 26
#endif

static HMODULE g_richedit_module;

BOOL transcript_load_richedit(void) {
    if (!g_richedit_module) g_richedit_module = LoadLibraryW(L"Riched20.dll");
    return g_richedit_module != NULL;
}

void transcript_unload_richedit(void) {
    if (g_richedit_module) {
        FreeLibrary(g_richedit_module);
        g_richedit_module = NULL;
    }
}

static void set_rich_background(HWND hwnd, COLORREF color) {
    SendMessageW(hwnd, EM_SETBKGNDCOLOR, FALSE, (LPARAM)color);
}

HWND transcript_create(HWND parent, int width_hint) {
    (void)width_hint;
    HWND hwnd = CreateWindowExW(0, L"RichEdit20W", L"",
        WS_CHILD | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
        0, 0, 0, 0, parent, NULL, g_app.instance, NULL);
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    set_rich_background(hwnd, GetSysColor(COLOR_WINDOW));
    return hwnd;
}

HWND composer_create(HWND parent) {
    HWND hwnd = CreateWindowExW(WS_EX_CLIENTEDGE, L"RichEdit20W", L"",
        WS_CHILD | WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL,
        0, 0, 0, 0, parent, NULL, g_app.instance, NULL);
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    set_rich_background(hwnd, GetSysColor(COLOR_WINDOW));
    return hwnd;
}

static void rich_set_format(HWND transcript, LONG start, LONG end, COLORREF color,
                            BOOL bold, BOOL code, int points) {
    CHARFORMATW cf;
    ZeroMemory(&cf, sizeof(cf));
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_FACE | CFM_SIZE;
    cf.crTextColor = color;
    cf.dwEffects = bold ? CFE_BOLD : 0;
    cf.yHeight = points * 20;
    lstrcpynW(cf.szFaceName, code ? L"Courier New" : L"Tahoma", LF_FACESIZE);
    SendMessageW(transcript, EM_SETSEL, start, end);
    SendMessageW(transcript, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}

static void rich_append_segment(HWND transcript, const wchar_t *text, COLORREF color,
                                BOOL bold, BOOL code, int points) {
    LONG start = GetWindowTextLengthW(transcript);
    SendMessageW(transcript, EM_SETSEL, start, start);
    SendMessageW(transcript, EM_REPLACESEL, FALSE, (LPARAM)text);
    LONG end = GetWindowTextLengthW(transcript);
    rich_set_format(transcript, start, end, color, bold, code, points);
}

/* GetWindowTextLengthW (WM_GETTEXTLENGTH) is documented to sometimes return
   a worst-case *estimate* rather than the real character count on RichEdit
   controls. rich_append_segment's before/after use of it is self-consistent
   in practice (both calls happen back-to-back around one insert), but
   transcript_end_stream needs to delete a RANGE spanning many inserts made
   since transcript_begin_stream, where any estimate vs. real-count mismatch
   (e.g. from how CRLF pairs get counted) would make that range wrong and
   corrupt/splice the transcript -- which is exactly what happened when this
   was tried with plain wcslen-based bookkeeping. Fetching the actual text
   via GetWindowTextW and using its real return count sidesteps the
   estimate entirely; EM_GETTEXTLENGTHEX would give an exact count too but
   crashed on real XP's RichEdit 2.0 (see PROGRESS.md), so this sticks to
   the plainest, most universally-safe Win32 text APIs. */
static LONG richedit_exact_length(HWND transcript) {
    int estimate = GetWindowTextLengthW(transcript);
    if (estimate < 0) estimate = 0;
    int cap = estimate + 2;
    wchar_t *buf = (wchar_t *)LocalAlloc(LMEM_FIXED, (SIZE_T)cap * sizeof(wchar_t));
    if (!buf) return (LONG)estimate;
    int actual = GetWindowTextW(transcript, buf, cap);
    LocalFree(buf);
    return (LONG)actual;
}

static void rich_append_inline(HWND transcript, const wchar_t *text, COLORREF color, BOOL bold, int points) {
    COLORREF code_color = GetSysColor(COLOR_WINDOWTEXT);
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
                rich_append_segment(transcript, part, in_code ? code_color : color, in_bold, in_code, points);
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
        rich_append_segment(transcript, segment, in_code ? code_color : color, in_bold, in_code, points);
    }
}

static void append_markdown_line(HWND transcript, const wchar_t *line, BOOL *in_code_block) {
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF muted_color = GetSysColor(COLOR_GRAYTEXT);
    COLORREF accent_color = GetSysColor(COLOR_HIGHLIGHT);
    if (wcsncmp(line, L"```", 3) == 0) {
        *in_code_block = !*in_code_block;
        rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
        return;
    }
    if (*in_code_block) {
        rich_append_segment(transcript, line, text_color, FALSE, TRUE, 10);
        rich_append_segment(transcript, L"\r\n", text_color, FALSE, TRUE, 10);
        return;
    }
    if (line[0] == L'#') {
        int level = 0;
        while (line[level] == L'#') level++;
        const wchar_t *body = line + level;
        while (*body == L' ') body++;
        rich_append_inline(transcript, body, text_color, TRUE, level == 1 ? 16 : 13);
        rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
        return;
    }
    if ((line[0] == L'-' || line[0] == L'*') && line[1] == L' ') {
        rich_append_segment(transcript, L"\x2022 ", accent_color, TRUE, FALSE, 10);
        rich_append_inline(transcript, line + 2, text_color, FALSE, 10);
        rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
        return;
    }
    if (line[0] == L'>' && line[1] == L' ') {
        rich_append_segment(transcript, L"| ", accent_color, TRUE, FALSE, 10);
        rich_append_inline(transcript, line + 2, muted_color, FALSE, 10);
        rich_append_segment(transcript, L"\r\n", muted_color, FALSE, FALSE, 10);
        return;
    }
    rich_append_inline(transcript, line, text_color, FALSE, 10);
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
}

void transcript_append_markdown(HWND transcript, const wchar_t *markdown) {
    const wchar_t *p = markdown;
    BOOL in_code_block = FALSE;
    while (*p) {
        const wchar_t *end = p;
        while (*end && *end != L'\n' && *end != L'\r') end++;
        size_t n = (size_t)(end - p);
        wchar_t *line = (wchar_t *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, (n + 1) * sizeof(wchar_t));
        if (line) {
            CopyMemory(line, p, n * sizeof(wchar_t));
            append_markdown_line(transcript, line, &in_code_block);
            LocalFree(line);
        }
        while (*end == L'\n' || *end == L'\r') end++;
        p = end;
    }
    SendMessageW(transcript, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(transcript, EM_SCROLLCARET, 0, 0);
}

void transcript_append_message(HWND transcript, const wchar_t *author, const wchar_t *body, BOOL user) {
    COLORREF accent_color = GetSysColor(COLOR_HIGHLIGHT);
    COLORREF link_color = GetSysColor(COLOR_HOTLIGHT);
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    rich_append_segment(transcript, author, user ? accent_color : link_color, TRUE, FALSE, 10);
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
    transcript_append_markdown(transcript, body);
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 9);
}

void transcript_begin_stream(HWND transcript, const wchar_t *author, BOOL user,
                              TranscriptStreamState *state) {
    COLORREF accent_color = GetSysColor(COLOR_HIGHLIGHT);
    COLORREF link_color = GetSysColor(COLOR_HOTLIGHT);
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    rich_append_segment(transcript, author, user ? accent_color : link_color, TRUE, FALSE, 10);
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 10);
    ZeroMemory(state, sizeof(*state));
    state->body_start_pos = richedit_exact_length(transcript);
}

void transcript_append_stream_delta(HWND transcript, const wchar_t *delta_text,
                                     TranscriptStreamState *state) {
    if (!delta_text || !delta_text[0]) return;
    (void)state;
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    rich_append_segment(transcript, delta_text, text_color, FALSE, FALSE, 10);
    SendMessageW(transcript, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(transcript, EM_SCROLLCARET, 0, 0);
}

void transcript_end_stream(HWND transcript, TranscriptStreamState *state, const wchar_t *full_text) {
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    if (full_text) {
        LONG end = richedit_exact_length(transcript);
        SendMessageW(transcript, EM_SETSEL, state->body_start_pos, end);
        SendMessageW(transcript, EM_REPLACESEL, FALSE, (LPARAM)L"");
        transcript_append_markdown(transcript, full_text);
    }
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 9);
    SendMessageW(transcript, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(transcript, EM_SCROLLCARET, 0, 0);
}

void transcript_append_result(HWND transcript, const wchar_t *title, const char *utf8_response) {
    COLORREF text_color = GetSysColor(COLOR_WINDOWTEXT);
    transcript_append_message(transcript, title, L"```\n", FALSE);
    wchar_t *wide = utf8_response ? utf8_to_wide_alloc(utf8_response) : NULL;
    if (wide) {
        rich_append_segment(transcript, wide, text_color, FALSE, TRUE, 9);
        rich_append_segment(transcript, L"\r\n", text_color, FALSE, TRUE, 9);
        LocalFree(wide);
    } else {
        rich_append_segment(transcript, L"No response from local core.\r\n", text_color, FALSE, TRUE, 9);
    }
    rich_append_segment(transcript, L"\r\n", text_color, FALSE, FALSE, 9);
}
