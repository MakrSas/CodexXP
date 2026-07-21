#ifndef CODEXXP_CORE_HTTPS_H
#define CODEXXP_CORE_HTTPS_H

#include <stddef.h>

typedef struct HttpsResponse {
    int status_code;
    char *body; /* malloc'd, NUL-terminated; NULL on failure. Caller frees
                   with https_response_free(). */
} HttpsResponse;

/* Performs one HTTPS request over a fresh TLS 1.2+ connection (real
   certificate verification against the cacert.pem shipped next to this
   exe -- see docs/xp-compatibility.md), reads the full response, and
   dechunks it if the server used chunked transfer-encoding. No
   keep-alive/connection pooling; each call opens and closes its own
   connection, matching how this project's core process is invoked fresh
   per JSON-RPC request anyway.

   host must be a bare hostname (no scheme/port), e.g. "auth.openai.com".
   method is "GET" or "POST". body/content_type may be NULL for a GET.
   extra_headers, if not NULL, is a raw block of additional header lines,
   each already terminated with "\r\n" (e.g. "Authorization: Bearer x\r\n"),
   inserted right after the Host: line.

   Returns 0 on success (response->status_code and response->body are
   valid). Returns a negative mbedTLS-style error code on failure to
   connect/handshake/verify/parse; response->body may still hold a short
   diagnostic string in that case. */
int https_request_ex(const char *host, const char *path, const char *method,
                      const char *content_type, const char *body,
                      const char *extra_headers, HttpsResponse *response);

/* Same as https_request_ex with no extra headers. */
int https_request(const char *host, const char *path, const char *method,
                   const char *content_type, const char *body,
                   HttpsResponse *response);

/* Invoked with each newly-decoded slice of the response body as it arrives
   over the network (already de-chunked if the server used chunked transfer
   encoding), before the full response has been read. chunk is NOT
   NUL-terminated; len is its exact byte length. Only called while the
   response status is 2xx -- error bodies are left to the normal
   response->body/status_code path so callers don't have to guard against
   partial error JSON showing up as stream data. */
typedef void (*HttpsChunkCallback)(const char *chunk, size_t len, void *user_data);

/* Same as https_request_ex, but also streams the response body to on_chunk
   as it is received instead of only after the connection closes. response
   is still fully populated at the end exactly as https_request_ex would
   (same status_code/body), so error handling and any final fallback parsing
   work unchanged -- this only adds a way to observe the body incrementally
   for a real 2xx response, e.g. Server-Sent-Events. */
int https_request_stream(const char *host, const char *path, const char *method,
                          const char *content_type, const char *body,
                          const char *extra_headers,
                          HttpsChunkCallback on_chunk, void *user_data,
                          HttpsResponse *response);

void https_response_free(HttpsResponse *response);

#endif
