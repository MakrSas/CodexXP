#ifndef CODEXXP_CORE_TURN_H
#define CODEXXP_CORE_TURN_H

#include <windows.h>
#include <stddef.h>

/* Invoked with a real, incrementally-decoded piece of the model's answer
   text as it streams in over the network (delta_utf8 is a small,
   NUL-terminated UTF-8 fragment -- not the full answer). Called zero or
   more times before turn_send_message returns; the caller uses this to show
   text appearing live instead of only after the whole answer has arrived.
   May be NULL to opt out of live deltas (the full answer is still returned
   in out_json's "text" field either way). */
typedef void (*TurnDeltaCallback)(const char *delta_utf8);

/* Sends a single, tool-free turn to the real ChatGPT-mode Codex backend:
   POST https://chatgpt.com/backend-api/codex/responses, the same OpenAI
   Responses API shape and endpoint the real Codex client itself uses (see
   PROGRESS.md's turn-execution research entry) -- not an invented protocol.
   The backend rejects stream:false outright ({"detail":"Stream must be set
   to true"}, confirmed against the live endpoint), so this always requests
   stream:true and parses the real Server-Sent-Events response as it
   arrives, calling on_delta for each response.output_text.delta event.
   Deliberately simplified from what the real client does: no WebSocket
   transport, and store:false (no server-side conversation persistence /
   previous_response_id continuity yet -- every call is a fresh,
   independent turn). No tool-calling.

   Requires a stored sign-in (see auth.c). Always writes a JSON object to
   out_json and returns TRUE only on a genuine successful answer:
   - success: {"status":"success","text":"..."} -- "text" is the full
     answer for callers that don't care about live deltas; on_delta
     callers should already have shown the same text incrementally.
   - not signed in: {"status":"error","reason":"not_signed_in"}
   - network/TLS failure: {"status":"error","reason":"network","mbedtlsError":N}
   - non-2xx HTTP: {"status":"error","httpStatus":N,"body":"..."} -- body is
     the real raw server response (truncated), so a wire-format mismatch
     is diagnosable from the actual error instead of a silent black box
   - a real backend-reported failure mid-stream:
     {"status":"error","reason":"backend_error","message":"..."}
   - unrecognized 2xx response shape: {"status":"error",
     "reason":"unrecognized_response_shape","body":"..."}
   Never fabricates an answer. */
BOOL turn_send_message(const char *model, const char *reasoning_effort,
                        const char *user_text, char *out_json, size_t cap,
                        TurnDeltaCallback on_delta);

#endif
