#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include "https.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/error.h"
#include "mbedtls/x509_crt.h"

static BOOL cacert_path(char *out, size_t cap) {
    wchar_t exe_path[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe_path, MAX_PATH)) return FALSE;
    wchar_t *slash = wcsrchr(exe_path, L'\\');
    if (slash) *(slash + 1) = 0;
    wchar_t wide_path[MAX_PATH];
    _snwprintf(wide_path, MAX_PATH - 1, L"%scacert.pem", exe_path);
    wide_path[MAX_PATH - 1] = 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, wide_path, -1, out, (int)cap, NULL, NULL);
    return n > 0;
}

/* Holds every mbedTLS object live across a connection so the connect/
   handshake/send step and the (buffered or streaming) read step can live in
   separate functions without duplicating the security-sensitive TLS setup
   code (cert loading, hostname verification, handshake loop) in two places.
   Always call https_conn_cleanup() exactly once, even on a failed connect --
   every field is initialized before any failure path can return. */
typedef struct HttpsConn {
    mbedtls_net_context server_fd;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cacert;
} HttpsConn;

static void https_conn_cleanup(HttpsConn *conn) {
    mbedtls_ssl_close_notify(&conn->ssl);
    mbedtls_net_free(&conn->server_fd);
    mbedtls_x509_crt_free(&conn->cacert);
    mbedtls_ssl_free(&conn->ssl);
    mbedtls_ssl_config_free(&conn->conf);
    mbedtls_ctr_drbg_free(&conn->ctr_drbg);
    mbedtls_entropy_free(&conn->entropy);
}

/* Connects, completes the TLS 1.2+ handshake with real certificate
   verification, and sends the full HTTP request. Returns 0 on success (conn
   is ready for mbedtls_ssl_read) or a negative mbedTLS-style error code. */
static int https_conn_open_and_send(HttpsConn *conn, const char *host, const char *path,
                                     const char *method, const char *content_type,
                                     const char *body, const char *extra_headers) {
    int ret;
    mbedtls_net_init(&conn->server_fd);
    mbedtls_ssl_init(&conn->ssl);
    mbedtls_ssl_config_init(&conn->conf);
    mbedtls_x509_crt_init(&conn->cacert);
    mbedtls_ctr_drbg_init(&conn->ctr_drbg);
    mbedtls_entropy_init(&conn->entropy);

    char ca_path[MAX_PATH];
    if (!cacert_path(ca_path, MAX_PATH)) return -1;

    ret = mbedtls_x509_crt_parse_file(&conn->cacert, ca_path);
    if (ret < 0) return ret;

    const char *pers = "codexxp_https";
    ret = mbedtls_ctr_drbg_seed(&conn->ctr_drbg, mbedtls_entropy_func, &conn->entropy,
                                 (const unsigned char *)pers, strlen(pers));
    if (ret != 0) return ret;

    ret = mbedtls_net_connect(&conn->server_fd, host, "443", MBEDTLS_NET_PROTO_TCP);
    if (ret != 0) return ret;

    ret = mbedtls_ssl_config_defaults(&conn->conf, MBEDTLS_SSL_IS_CLIENT,
                                       MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) return ret;
    mbedtls_ssl_conf_authmode(&conn->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conn->conf, &conn->cacert, NULL);
    mbedtls_ssl_conf_rng(&conn->conf, mbedtls_ctr_drbg_random, &conn->ctr_drbg);

    ret = mbedtls_ssl_setup(&conn->ssl, &conn->conf);
    if (ret != 0) return ret;
    ret = mbedtls_ssl_set_hostname(&conn->ssl, host);
    if (ret != 0) return ret;
    mbedtls_ssl_set_bio(&conn->ssl, &conn->server_fd, mbedtls_net_send, mbedtls_net_recv, NULL);

    while ((ret = mbedtls_ssl_handshake(&conn->ssl)) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) return ret;
    }
    if (mbedtls_ssl_get_verify_result(&conn->ssl) != 0) return -2;

    size_t body_len = body ? strlen(body) : 0;
    size_t extra_len = extra_headers ? strlen(extra_headers) : 0;
    size_t req_cap = 512 + extra_len + body_len +
                      (content_type ? strlen(content_type) : 0) +
                      strlen(host) + strlen(path) + strlen(method);
    char *request = (char *)malloc(req_cap);
    if (!request) return -3;
    int req_len;
    if (body && body_len > 0) {
        req_len = _snprintf(request, (int)req_cap - 1,
            "%s %s HTTP/1.1\r\nHost: %s\r\n%sContent-Type: %s\r\nContent-Length: %u\r\n"
            "Connection: close\r\nUser-Agent: CodexXP/0.1\r\n\r\n%s",
            method, path, host, extra_headers ? extra_headers : "",
            content_type ? content_type : "application/json",
            (unsigned)body_len, body);
    } else {
        req_len = _snprintf(request, (int)req_cap - 1,
            "%s %s HTTP/1.1\r\nHost: %s\r\n%sConnection: close\r\nUser-Agent: CodexXP/0.1\r\n\r\n",
            method, path, host, extra_headers ? extra_headers : "");
    }
    if (req_len < 0) {
        free(request);
        return -3;
    }

    size_t written = 0;
    while (written < (size_t)req_len) {
        int n = mbedtls_ssl_write(&conn->ssl, (const unsigned char *)request + written,
                                   (size_t)req_len - written);
        if (n < 0) {
            if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            free(request);
            return n;
        }
        written += (size_t)n;
    }
    free(request);
    return 0;
}

static int parse_http_response(const char *raw, HttpsResponse *response) {
    const char *sp = strchr(raw, ' ');
    if (!sp) return -10;
    response->status_code = atoi(sp + 1);

    const char *header_end = strstr(raw, "\r\n\r\n");
    if (!header_end) return -11;
    const char *body_start = header_end + 4;

    size_t hlen = (size_t)(header_end - raw);
    char headers[4096];
    if (hlen >= sizeof(headers)) hlen = sizeof(headers) - 1;
    memcpy(headers, raw, hlen);
    headers[hlen] = 0;

    BOOL chunked = strstr(headers, "Transfer-Encoding: chunked") != NULL ||
                   strstr(headers, "transfer-encoding: chunked") != NULL;

    if (!chunked) {
        response->body = (char *)malloc(strlen(body_start) + 1);
        if (!response->body) return -4;
        strcpy(response->body, body_start);
        return 0;
    }

    size_t cap = strlen(body_start) + 1;
    char *out = (char *)malloc(cap);
    if (!out) return -4;
    size_t out_len = 0;
    const char *p = body_start;
    for (;;) {
        char *endptr = NULL;
        long chunk_size = strtol(p, &endptr, 16);
        if (endptr == p) break;
        p = endptr;
        while (*p == '\r' || *p == '\n') p++;
        if (chunk_size <= 0) break;
        memcpy(out + out_len, p, (size_t)chunk_size);
        out_len += (size_t)chunk_size;
        p += chunk_size;
        while (*p == '\r' || *p == '\n') p++;
    }
    out[out_len] = 0;
    response->body = out;
    return 0;
}

/* Decodes as many complete chunked-transfer-encoding chunks as are fully
   present in body[0..avail_len). Stops cleanly at the last fully-received
   chunk if the buffer ends mid-chunk -- the caller re-decodes from scratch
   as more bytes arrive, so a chunk boundary split across two network reads
   just means that chunk's bytes show up on the next call instead of this
   one. Mirrors parse_http_response's dechunking loop exactly, bounded to
   avail_len instead of assuming a NUL-terminated complete body. */
static size_t decode_chunked_prefix(const char *body_start, size_t avail_len,
                                     char *out, size_t out_cap) {
    size_t out_len = 0;
    const char *p = body_start;
    const char *end = body_start + avail_len;
    for (;;) {
        if (p >= end) break;
        char *endptr = NULL;
        long chunk_size = strtol(p, &endptr, 16);
        if (endptr == p || endptr >= end) break;
        p = endptr;
        while (p < end && (*p == '\r' || *p == '\n')) p++;
        if (chunk_size <= 0) break;
        if (p + chunk_size > end) break;
        if (out_len + (size_t)chunk_size < out_cap) {
            memcpy(out + out_len, p, (size_t)chunk_size);
            out_len += (size_t)chunk_size;
        }
        p += (size_t)chunk_size;
        while (p < end && (*p == '\r' || *p == '\n')) p++;
    }
    return out_len;
}

int https_request_ex(const char *host, const char *path, const char *method,
                      const char *content_type, const char *body,
                      const char *extra_headers, HttpsResponse *response) {
    response->status_code = 0;
    response->body = NULL;

    HttpsConn conn;
    int ret = https_conn_open_and_send(&conn, host, path, method, content_type, body, extra_headers);
    if (ret != 0) {
        https_conn_cleanup(&conn);
        return ret;
    }

    char *raw = NULL;
    size_t cap = 16384, len = 0;
    raw = (char *)malloc(cap);
    if (!raw) {
        https_conn_cleanup(&conn);
        return -4;
    }
    for (;;) {
        if (len + 4096 + 1 > cap) {
            cap *= 2;
            char *next = (char *)realloc(raw, cap);
            if (!next) {
                free(raw);
                https_conn_cleanup(&conn);
                return -4;
            }
            raw = next;
        }
        int n = mbedtls_ssl_read(&conn.ssl, (unsigned char *)raw + len, (unsigned int)(cap - len - 1));
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == 0) break;
        if (n < 0) {
            free(raw);
            https_conn_cleanup(&conn);
            return n;
        }
        len += (size_t)n;
    }
    raw[len] = 0;

    ret = parse_http_response(raw, response);
    free(raw);
    https_conn_cleanup(&conn);
    return ret;
}

int https_request(const char *host, const char *path, const char *method,
                   const char *content_type, const char *body,
                   HttpsResponse *response) {
    return https_request_ex(host, path, method, content_type, body, NULL, response);
}

int https_request_stream(const char *host, const char *path, const char *method,
                          const char *content_type, const char *body,
                          const char *extra_headers,
                          HttpsChunkCallback on_chunk, void *user_data,
                          HttpsResponse *response) {
    response->status_code = 0;
    response->body = NULL;

    HttpsConn conn;
    int ret = https_conn_open_and_send(&conn, host, path, method, content_type, body, extra_headers);
    if (ret != 0) {
        https_conn_cleanup(&conn);
        return ret;
    }

    size_t cap = 16384, len = 0;
    char *raw = (char *)malloc(cap);
    if (!raw) {
        https_conn_cleanup(&conn);
        return -4;
    }

    BOOL headers_parsed = FALSE;
    BOOL is_2xx = FALSE;
    BOOL chunked = FALSE;
    size_t body_start_offset = 0;
    size_t decoded_cap = 0;
    char *decoded = NULL;
    size_t last_decoded_len = 0;

    for (;;) {
        if (len + 4096 + 1 > cap) {
            cap *= 2;
            char *next = (char *)realloc(raw, cap);
            if (!next) {
                free(raw);
                if (decoded) free(decoded);
                https_conn_cleanup(&conn);
                return -4;
            }
            raw = next;
            if (decoded_cap < cap) {
                char *next_decoded = (char *)realloc(decoded, cap);
                if (next_decoded) {
                    decoded = next_decoded;
                    decoded_cap = cap;
                }
            }
        }
        int n = mbedtls_ssl_read(&conn.ssl, (unsigned char *)raw + len, (unsigned int)(cap - len - 1));
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == 0) break;
        if (n < 0) {
            free(raw);
            if (decoded) free(decoded);
            https_conn_cleanup(&conn);
            return n;
        }
        len += (size_t)n;
        raw[len] = 0;

        if (!headers_parsed) {
            const char *header_end = strstr(raw, "\r\n\r\n");
            if (header_end) {
                const char *sp = strchr(raw, ' ');
                int status_code = sp ? atoi(sp + 1) : 0;
                is_2xx = status_code >= 200 && status_code < 300;
                size_t hlen = (size_t)(header_end - raw);
                char headers[4096];
                if (hlen >= sizeof(headers)) hlen = sizeof(headers) - 1;
                memcpy(headers, raw, hlen);
                headers[hlen] = 0;
                chunked = strstr(headers, "Transfer-Encoding: chunked") != NULL ||
                          strstr(headers, "transfer-encoding: chunked") != NULL;
                body_start_offset = (size_t)(header_end - raw) + 4;
                headers_parsed = TRUE;
                if (!decoded) {
                    decoded_cap = cap;
                    decoded = (char *)malloc(decoded_cap);
                }
            }
        }

        if (headers_parsed && is_2xx && decoded && on_chunk) {
            size_t avail = len - body_start_offset;
            size_t new_decoded_len;
            if (chunked) {
                new_decoded_len = decode_chunked_prefix(raw + body_start_offset, avail, decoded, decoded_cap);
            } else {
                new_decoded_len = avail < decoded_cap ? avail : decoded_cap;
                memcpy(decoded, raw + body_start_offset, new_decoded_len);
            }
            if (new_decoded_len > last_decoded_len) {
                on_chunk(decoded + last_decoded_len, new_decoded_len - last_decoded_len, user_data);
                last_decoded_len = new_decoded_len;
            }
        }
    }
    if (decoded) free(decoded);

    ret = parse_http_response(raw, response);
    free(raw);
    https_conn_cleanup(&conn);
    return ret;
}

void https_response_free(HttpsResponse *response) {
    if (response && response->body) {
        free(response->body);
        response->body = NULL;
    }
}
