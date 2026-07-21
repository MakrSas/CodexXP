# Core Protocol

The local GUI/core protocol is JSON-RPC 2.0 over newline-delimited UTF-8 JSON.

## Methods

### `xp.handshake`

Returns core version, protocol version, process id, Windows version, and code
page diagnostics.

### `project.readFile`

Parameters:

```json
{"path":"C:\\path\\file.txt","maxBytes":65536}
```

Reads a local file and returns text. This method is intended to be guarded by
project trust and permissions in the GUI.

### `project.writeFile`

Parameters:

```json
{"path":"C:\\path\\file.txt","content":"new text"}
```

Writes content through a temporary file and replaces the target. If the target
already exists, a `.bak` backup is created first. If the host blocks the atomic
rename, the current implementation falls back to a direct `CreateFileW` rewrite
and reports an error only if that also fails.

### `exec.run`

Parameters:

```json
{"command":"cmd.exe /c ver","cwd":"C:\\project","timeoutMs":30000}
```

Runs a command locally with redirected stdout and stderr. The current
implementation captures output after process completion; streaming events are a
near-term protocol extension.

### `project.diffFile`

Parameters:

```json
{"path":"C:\\path\\file.txt"}
```

Compares the current file with the `.bak` created by `project.writeFile` and
returns a simple line diff. This is a first local-agent diff primitive, not a
replacement for a full patch viewer.

## Account / Sign-In Methods

These are an adapted subset of real Codex's `account/*` app-server surface
(see PROGRESS.md's auth research entry for the exact upstream endpoints).
The shape differs from upstream in one deliberate way: real Codex keeps a
long-lived app-server process and pushes an async
`account/login/completed` notification when a login finishes. This
project's core process is spawned fresh per JSON-RPC call and exits after
responding (see architecture.md), so there is no persistent connection to
push a notification over. Instead, `account/login/start` and
`account/login/complete` are two separate blocking round-trips, and the
GUI is responsible for holding the identifiers returned by the first call
and passing them into the second. Only device-code sign-in is implemented;
the browser/local-callback OAuth flow is not.

### `account/login/start`

Parameters: `{}`

Makes a real HTTPS request to `auth.openai.com` and returns:

```json
{"verificationUrl":"https://auth.openai.com/codex/device","userCode":"ABCD-1234","deviceAuthId":"deviceauth_...","interval":5}
```

Fast (well under a second) and anonymous — safe to call without an
account. On failure returns `{"error":"..."}` instead (network failure,
non-2xx HTTP status, or an unexpected response shape), never a fabricated
success.

### `account/login/complete`

Parameters:

```json
{"deviceAuthId":"deviceauth_...","userCode":"ABCD-1234","interval":5}
```

Blocks, polling `auth.openai.com` every `interval` seconds, until the user
finishes the browser step, ~15 minutes pass, or the process is killed
(the GUI's Codex > Stop terminates the whole core process, which aborts
this call cleanly). On success, exchanges the resulting code for real
OAuth tokens and saves them DPAPI-encrypted to `$CODEX_HOME/auth.json` (see
security.md), returning:

```json
{"status":"success","email":"user@example.com","planType":"plus"}
```

Otherwise returns `{"status":"expired"}` or
`{"status":"error","stage":"...","httpStatus":...}`.

### `account/read`

Parameters: `{}`. Returns `{"authenticated":false}` if nothing is stored
(a normal, successful result, not an error), or
`{"authenticated":true,"email":"...","planType":"..."}` if it is.

### `account/logout`

Parameters: `{}`. Deletes the stored credentials and returns
`{"status":"success"}` unconditionally (including when nothing was
stored).

### `config/read`

Parameters: `{}`. Shallow-reads `$CODEX_HOME/config.toml` (real Codex's own
config file, not a Codex XP invention) for the top-level `model` and
`model_reasoning_effort` string keys, returning whichever are actually
present, e.g. `{"model":"gpt-5.5","reasoningEffort":"high"}`, `{"model":"..."}`,
or `{}` if the file doesn't exist or doesn't set either. This is not a TOML
parser — see `core/codex-core-xp/src/configfile.c` for exactly what it
recognizes (simple `key = "value"` lines before the first `[table]`
section). Used once at GUI startup to seed the Model & Reasoning button
from whatever the user's real Codex install already has configured.

### `codex/sendMessage`

Parameters:

```json
{"model":"gpt-5.5","reasoningEffort":"high","message":"user's text"}
```

**Not part of real Codex's own JSON-RPC vocabulary** — it's this project's
own simplified adaptation of the real HTTP call real Codex's core actually
makes to send a turn, since we talk to the model backend directly rather
than reimplementing the full `thread/start`/`turn/start`/`item/*` app-server
protocol real Codex uses internally (see PROGRESS.md's turn-execution
research entry for exactly what that internal protocol looks like, in case
a future version wants to mirror it instead).

Internally (`core/codex-core-xp/src/turn.c`) this makes one real HTTPS
`POST` to `https://chatgpt.com/backend-api/codex/responses` — the same
endpoint and OpenAI Responses API request shape the real client sends,
minus the WebSocket-first transport and multi-turn `previous_response_id`
continuity the real client uses (`store:false` here — deliberate v1
simplifications, not oversights).  Authenticates with the stored sign-in's
`Authorization: Bearer` + `chatgpt-account-id` headers (see
`auth_get_credentials_for_api` in `auth.c`).

Two wire-format details were only discoverable by testing against the live
endpoint from real XP hardware, not from documentation alone (both are now
fixed):
- `input` must be a list of input items
  (`[{"role":"user","content":[{"type":"input_text","text":"..."}]}]`), not
  a bare string — the first real device test got back
  `{"status":"error","httpStatus":400,"body":"{\"detail\":\"Input must be a
  list\"}"}` with the earlier bare-string shape.
- The endpoint rejects `stream:false` outright with
  `{"detail":"Stream must be set to true"}`. So this always sends
  `stream:true` and parses the real Server-Sent-Events response.

Because the response is now genuinely an SSE stream, `turn_send_message`
parses it incrementally as bytes arrive (`https_request_stream` in
`https.c`, which dechunks and hands the caller each newly-decoded slice
instead of only returning after the connection closes) rather than reading
the whole body and parsing it afterward. Each `response.output_text.delta`
event's `delta` field is both (a) appended to the full answer text used for
this call's `"text"` result and (b) handed to an `on_delta` callback in real
time — see the `codex/messageDelta` notification below, which is how the
GUI shows the answer appearing live instead of only once it's complete.

Returns one of:
- `{"status":"success","text":"..."}` — the full real model answer
  (concatenated from the same delta events already streamed live via
  `codex/messageDelta`).
- `{"status":"error","reason":"not_signed_in"}` — no stored credentials;
  never attempts a call.
- `{"status":"error","reason":"network","mbedtlsError":N}` — TLS/connect
  failure.
- `{"status":"error","httpStatus":N,"body":"..."}` — the backend responded
  with a non-2xx status; `body` is the real raw response so a request
  shape mismatch is diagnosable, not a silent black box.
- `{"status":"error","reason":"backend_error","message":"..."}` — a real
  `response.failed`/`error` SSE event arrived mid-stream (possibly after
  some real delta text already streamed); `message` is the backend's own
  text.
- `{"status":"error","reason":"unrecognized_response_shape","body":"..."}` —
  a 2xx response with no recognized delta events at all; falls back to a
  flat scan for `output_text`/`text` before giving up and returning the raw
  body.

No tool-calling (shell commands, file edits) is wired into this yet — it is
a plain text-only turn, and no reasoning-summary events are requested or
parsed (the real client can ask the backend to include a running
description of what the model is doing; this project doesn't yet). Token
refresh is also not implemented, so an expired access token surfaces as an
HTTP 401 in the `httpStatus` field rather than being silently retried.

#### `codex/messageDelta` (notification, core -> GUI only)

```json
{"jsonrpc":"2.0","method":"codex/messageDelta","params":{"delta":"..."}}
```

Not a response to anything -- no `id`. Written to stdout the moment the
core process parses a real `response.output_text.delta` SSE event (see
`emit_message_delta` in `main.c`, called from `turn_send_message`'s
`on_delta`), interleaved with whatever else is happening, so the GUI can
show the answer appearing live instead of only once the whole response has
arrived. Zero or more of these precede the eventual real `codex/sendMessage`
response for the same request.

The GUI (`gui/win32/src/corebridge.c`'s `core_capture_thread`) recognizes
these by scanning the child's stdout line-by-line for
`"method":"codex/messageDelta"` and posts each one immediately via
`core_request_async_stream` instead of accumulating it into the final
response buffer. The streamed text is rendered as plain text
(`transcript_append_stream_delta` in `transcript.c`), not run through the
Markdown renderer live -- which formatting rule applies to a line isn't
knowable until the line is complete, and retroactively reformatting
already-inserted text mid-stream wasn't worth the complexity for a
readability polish; the final non-streaming render paths keep full
Markdown formatting. If no deltas were recognized at all, the GUI falls
back to rendering the final response's flat `"text"` field through the
normal Markdown path, so a real answer is never silently dropped.
