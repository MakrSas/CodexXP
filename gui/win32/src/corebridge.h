#ifndef CODEXXP_COREBRIDGE_H
#define CODEXXP_COREBRIDGE_H

#include <windows.h>

/* Small UTF-8/UTF-16 helpers shared by every module that talks JSON. Callers
   free the result with LocalFree. */
wchar_t *utf8_to_wide_alloc(const char *s);
char *wide_to_utf8_alloc(const wchar_t *wide);

/* Appends src into dst as a JSON string body (no surrounding quotes),
   escaping backslash/quote/control characters. *pos is advanced. */
void json_escape_append(char *dst, size_t cap, size_t *pos, const char *src);

/* Finds "key":"value" in a single-line JSON object and returns an unescaped,
   LocalAlloc'd copy of value, or NULL if not present / not a string. */
char *json_get_string_alloc(const char *json, const char *key);

/* Same shallow-search approach for a numeric field (tolerates the value
   being sent as a JSON string, e.g. "5" instead of 5). */
int json_get_int_alloc(const char *json, const char *key, int fallback);

/* Runs codex-core-xp.exe with a single JSON-RPC request line on stdin and
   returns its full stdout, LocalAlloc'd. Blocks the calling thread until the
   child exits or timeout_ms elapses. Call this off the UI thread (see
   core_request_async) so the GUI stays responsive. */
char *run_core_request_timeout(const char *request, DWORD timeout_ms);

/* Same as run_core_request_timeout with the original fixed 10-second
   timeout, kept for the many callers that don't need a longer one. */
char *run_core_request(const char *request);

/* Terminates the codex-core-xp.exe child currently in flight for a
   run_core_request call on any thread, if one exists. Safe to call from the
   UI thread while a worker thread is blocked inside run_core_request. */
void core_cancel_inflight(void);

/* Launches run_core_request_timeout(request, timeout_ms) on a worker thread
   and posts WM_APP_CORE_RESULT (wParam = kind, lParam = LocalAlloc'd UTF-8
   response or 0) back to target once it completes. Takes ownership of
   `request` (LocalAlloc'd) and frees it on the worker thread. */
void core_request_async_timeout(HWND target, int kind, char *request, DWORD timeout_ms);

/* Same as core_request_async_timeout with the original fixed 10-second
   timeout. */
void core_request_async(HWND target, int kind, char *request);

/* Same as core_request_async_timeout, but also watches the child's stdout
   for real-time "codex/messageDelta" JSON-RPC notification lines (written
   by turn_send_message's on_delta callback as it streams -- see
   core/codex-core-xp/src/main.c's emit_message_delta) and posts each one
   immediately as WM_APP_CORE_RESULT with wParam = delta_kind, lParam =
   LocalAlloc'd UTF-8 delta text, before the final `kind` result arrives.
   Only notification lines matching that method are treated specially;
   everything else (the real final JSON-RPC response) is accumulated and
   delivered via `kind` exactly as core_request_async_timeout would. */
void core_request_async_stream(HWND target, int kind, char *request, DWORD timeout_ms, int delta_kind);

#endif
