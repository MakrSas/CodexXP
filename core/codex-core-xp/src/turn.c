#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include "turn.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "https.h"
#include "auth.h"
#include "jsonutil.h"

#define CODEX_API_HOST "chatgpt.com"
#define CODEX_API_PATH "/backend-api/codex/responses"

static void write_error(char *out_json, size_t cap, const char *json_fragment) {
    _snprintf(out_json, (int)cap - 1, "%s", json_fragment);
    out_json[cap - 1] = 0;
}

/* Accumulates state across possibly-many https_request_stream chunk
   callbacks: a pending-line buffer (network reads rarely align to SSE
   event/line boundaries), the full concatenated answer built from every
   response.output_text.delta event (used as the final "text" field even
   though the caller already saw it incrementally via on_delta), and any
   backend-reported failure event's message. */
typedef struct TurnStreamState {
    char line_buf[8192];
    size_t line_len;
    char *answer;
    size_t answer_len;
    size_t answer_cap;
    char error_msg[2048];
    BOOL got_error;
    TurnDeltaCallback on_delta;
} TurnStreamState;

static void turn_stream_append_answer(TurnStreamState *state, const char *text, size_t len) {
    if (!state->answer || state->answer_len + len + 1 > state->answer_cap) {
        size_t next_cap = (state->answer_len + len + 1) * 2;
        char *next = (char *)realloc(state->answer, next_cap);
        if (!next) return;
        state->answer = next;
        state->answer_cap = next_cap;
    }
    memcpy(state->answer + state->answer_len, text, len);
    state->answer_len += len;
    state->answer[state->answer_len] = 0;
}

/* Processes one complete SSE line (no trailing newline). Only "data: {...}"
   lines carry a JSON payload -- "event: ..." lines and blank separator
   lines are ignored, matching real SSE framing. Each data line is one
   complete JSON object (JSON escapes embedded newlines), so no multi-line
   JSON parsing is needed here. */
static void turn_stream_process_line(TurnStreamState *state, const char *line, size_t linelen) {
    if (linelen <= 5 || strncmp(line, "data:", 5) != 0) return;
    const char *json_start = line + 5;
    size_t skip = 5;
    while (skip < linelen && *json_start == ' ') { json_start++; skip++; }
    size_t jsonlen = linelen - skip;
    char *jsonbuf = (char *)malloc(jsonlen + 1);
    if (!jsonbuf) return;
    memcpy(jsonbuf, json_start, jsonlen);
    jsonbuf[jsonlen] = 0;

    char *type = json_get_string(jsonbuf, "type");
    if (type && strstr(type, "output_text.delta")) {
        char *delta = json_get_string(jsonbuf, "delta");
        if (delta) {
            turn_stream_append_answer(state, delta, strlen(delta));
            if (state->on_delta) state->on_delta(delta);
            free(delta);
        }
    } else if (type && (strstr(type, "failed") || strstr(type, "error"))) {
        char *msg = json_get_string(jsonbuf, "message");
        if (msg) {
            _snprintf(state->error_msg, sizeof(state->error_msg) - 1, "%s", msg);
            state->error_msg[sizeof(state->error_msg) - 1] = 0;
            state->got_error = TRUE;
            free(msg);
        }
    }
    if (type) free(type);
    free(jsonbuf);
}

static void turn_on_https_chunk(const char *chunk, size_t len, void *user_data) {
    TurnStreamState *state = (TurnStreamState *)user_data;
    for (size_t i = 0; i < len; i++) {
        char c = chunk[i];
        if (state->line_len + 1 < sizeof(state->line_buf)) {
            state->line_buf[state->line_len++] = c;
        }
        if (c == '\n') {
            size_t linelen = state->line_len;
            /* strip the trailing \n (and \r before it, if present) */
            if (linelen > 0 && state->line_buf[linelen - 1] == '\n') linelen--;
            if (linelen > 0 && state->line_buf[linelen - 1] == '\r') linelen--;
            turn_stream_process_line(state, state->line_buf, linelen);
            state->line_len = 0;
        }
    }
}

BOOL turn_send_message(const char *model, const char *reasoning_effort,
                        const char *user_text, char *out_json, size_t cap,
                        TurnDeltaCallback on_delta) {
    char access_token[4096];
    char account_id[128];
    if (!auth_get_credentials_for_api(access_token, sizeof(access_token), account_id, sizeof(account_id))) {
        write_error(out_json, cap, "{\"status\":\"error\",\"reason\":\"not_signed_in\"}");
        return FALSE;
    }

    size_t text_cap = strlen(user_text) * 2 + 64;
    char *escaped_text = (char *)malloc(text_cap);
    if (!escaped_text) {
        write_error(out_json, cap, "{\"status\":\"error\",\"reason\":\"out_of_memory\"}");
        return FALSE;
    }
    size_t pos = 0;
    json_escape_append(escaped_text, text_cap, &pos, user_text);

    size_t body_cap = text_cap + 640;
    char *body = (char *)malloc(body_cap);
    if (!body) {
        free(escaped_text);
        write_error(out_json, cap, "{\"status\":\"error\",\"reason\":\"out_of_memory\"}");
        return FALSE;
    }
    /* The Responses API's "input" field must be a list of input items, not
       a bare string -- confirmed against the real endpoint, which rejected
       a plain string with {"detail":"Input must be a list"}. One user
       message item, one input_text content part. The real endpoint also
       rejects stream:false with {"detail":"Stream must be set to true"},
       confirmed the same way -- so this always streams and parses the SSE
       response incrementally (see turn_on_https_chunk) rather than reading
       one final JSON object. */
    _snprintf(body, (int)body_cap - 1,
        "{\"model\":\"%s\",\"input\":[{\"role\":\"user\",\"content\":"
        "[{\"type\":\"input_text\",\"text\":\"%s\"}]}],"
        "\"reasoning\":{\"effort\":\"%s\"},\"stream\":true,\"store\":false}",
        model, escaped_text, reasoning_effort);
    body[body_cap - 1] = 0;
    free(escaped_text);

    char headers[4608];
    _snprintf(headers, sizeof(headers) - 1,
        "Authorization: Bearer %s\r\n%s%s%s",
        access_token,
        account_id[0] ? "chatgpt-account-id: " : "",
        account_id[0] ? account_id : "",
        account_id[0] ? "\r\n" : "");
    headers[sizeof(headers) - 1] = 0;

    TurnStreamState state;
    ZeroMemory(&state, sizeof(state));
    state.on_delta = on_delta;
    state.answer_cap = 4096;
    state.answer = (char *)malloc(state.answer_cap);
    if (state.answer) state.answer[0] = 0;

    HttpsResponse resp;
    int ret = https_request_stream(CODEX_API_HOST, CODEX_API_PATH, "POST",
                                    "application/json", body, headers,
                                    turn_on_https_chunk, &state, &resp);
    free(body);
    /* Flush a final line that never got a trailing newline before the
       connection closed (SSE streams normally end each event in a blank
       line, but be defensive about a truncated final chunk anyway). */
    if (state.line_len > 0) {
        turn_stream_process_line(&state, state.line_buf, state.line_len);
        state.line_len = 0;
    }

    if (ret != 0 || !resp.body) {
        if (state.answer) free(state.answer);
        _snprintf(out_json, (int)cap - 1,
            "{\"status\":\"error\",\"reason\":\"network\",\"mbedtlsError\":%d}", ret);
        out_json[cap - 1] = 0;
        https_response_free(&resp);
        return FALSE;
    }

    if (resp.status_code < 200 || resp.status_code >= 300) {
        if (state.answer) free(state.answer);
        char escaped_body[2048] = {0};
        size_t bpos = 0;
        json_escape_append(escaped_body, sizeof(escaped_body), &bpos, resp.body);
        _snprintf(out_json, (int)cap - 1,
            "{\"status\":\"error\",\"httpStatus\":%d,\"body\":\"%s\"}",
            resp.status_code, escaped_body);
        out_json[cap - 1] = 0;
        https_response_free(&resp);
        return FALSE;
    }

    if (state.got_error) {
        char escaped_msg[2048] = {0};
        size_t mpos = 0;
        json_escape_append(escaped_msg, sizeof(escaped_msg), &mpos, state.error_msg);
        _snprintf(out_json, (int)cap - 1,
            "{\"status\":\"error\",\"reason\":\"backend_error\",\"message\":\"%s\"}",
            escaped_msg);
        out_json[cap - 1] = 0;
        if (state.answer) free(state.answer);
        https_response_free(&resp);
        return TRUE;
    }

    if (state.answer && state.answer[0]) {
        char *escaped_out = (char *)malloc(state.answer_len * 2 + 64);
        if (escaped_out) {
            size_t tpos = 0;
            json_escape_append(escaped_out, state.answer_len * 2 + 64, &tpos, state.answer);
            _snprintf(out_json, (int)cap - 1, "{\"status\":\"success\",\"text\":\"%s\"}", escaped_out);
            out_json[cap - 1] = 0;
            free(escaped_out);
        } else {
            write_error(out_json, cap, "{\"status\":\"error\",\"reason\":\"out_of_memory\"}");
        }
        free(state.answer);
    } else {
        /* No recognized delta events were found -- either an unrecognized
           SSE event-type naming, or (defensively) a plain non-SSE JSON body
           in case the backend ever ignores stream:true. Fall back to a flat
           whole-body scan for "output_text"/"text", then finally an honest
           raw-body error, same shallow-parsing caveat as before: this could
           grab a nested same-named field, which is why it is the last
           resort rather than the primary path now that real delta events
           are the normal case. */
        if (state.answer) free(state.answer);
        char *text = json_get_string(resp.body, "output_text");
        if (!text) text = json_get_string(resp.body, "text");
        if (text) {
            char *escaped_out = (char *)malloc(strlen(text) * 2 + 64);
            if (escaped_out) {
                size_t tpos = 0;
                json_escape_append(escaped_out, strlen(text) * 2 + 64, &tpos, text);
                _snprintf(out_json, (int)cap - 1, "{\"status\":\"success\",\"text\":\"%s\"}", escaped_out);
                out_json[cap - 1] = 0;
                free(escaped_out);
            }
            free(text);
        } else {
            char escaped_body[2048] = {0};
            size_t bpos = 0;
            json_escape_append(escaped_body, sizeof(escaped_body), &bpos, resp.body);
            _snprintf(out_json, (int)cap - 1,
                "{\"status\":\"error\",\"reason\":\"unrecognized_response_shape\",\"body\":\"%s\"}",
                escaped_body);
            out_json[cap - 1] = 0;
        }
    }
    https_response_free(&resp);
    return TRUE;
}
