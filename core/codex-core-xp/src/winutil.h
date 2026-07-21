#ifndef CODEXXP_CORE_WINUTIL_H
#define CODEXXP_CORE_WINUTIL_H

#include <windows.h>

/* calloc'd; caller frees with free(). */
wchar_t *utf8_to_wide(const char *s);
char *wide_to_utf8(const wchar_t *s);

/* Resolves %CODEX_HOME% if set, else %USERPROFILE%\.codex, matching real
   Codex's CODEX_HOME convention (ТЗ.md section 11: reuse this layout rather
   than inventing a separate one). Returns FALSE if neither can be
   resolved. */
BOOL resolve_codex_home(wchar_t *out, size_t cap_wchars);

#endif
