#include "winutil.h"
#include <stdlib.h>
#include <wchar.h>

wchar_t *utf8_to_wide(const char *s) {
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) return NULL;
    wchar_t *w = (wchar_t *)calloc((size_t)need, sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, need);
    return w;
}

char *wide_to_utf8(const wchar_t *s) {
    int need = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (need <= 0) return NULL;
    char *out = (char *)calloc((size_t)need, 1);
    if (!out) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out, need, NULL, NULL);
    return out;
}

BOOL resolve_codex_home(wchar_t *out, size_t cap_wchars) {
    DWORD n = GetEnvironmentVariableW(L"CODEX_HOME", out, (DWORD)cap_wchars);
    if (n > 0 && n < cap_wchars) return TRUE;

    wchar_t profile[MAX_PATH];
    n = GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return FALSE;
    _snwprintf(out, cap_wchars - 1, L"%s\\.codex", profile);
    out[cap_wchars - 1] = 0;
    return TRUE;
}
