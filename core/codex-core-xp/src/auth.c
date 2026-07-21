#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include "auth.h"
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "https.h"
#include "jsonutil.h"
#include "winutil.h"

/* Real client id / endpoints found in openai/codex (codex-rs, crate
   codex-login) -- see PROGRESS.md's auth/TLS research entry. Not guessed. */
#define CLIENT_ID "app_EMoamEEZ73f0CkXaXp7hrann"
#define ISSUER_HOST "auth.openai.com"

/* ---------------------------------------------------------------------- */
/* DPAPI-wrapped $CODEX_HOME/auth.json (ТЗ.md section 6: never store       */
/* tokens in plain text; section 11: reuse the CODEX_HOME layout).         */
/* ---------------------------------------------------------------------- */

static BOOL dpapi_protect(const char *plaintext, unsigned char **out, DWORD *out_len) {
    DATA_BLOB in_blob, out_blob;
    in_blob.pbData = (BYTE *)plaintext;
    in_blob.cbData = (DWORD)strlen(plaintext);
    if (!CryptProtectData(&in_blob, L"CodexXP auth.json", NULL, NULL, NULL,
                           CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
        return FALSE;
    }
    *out = out_blob.pbData;
    *out_len = out_blob.cbData;
    return TRUE;
}

static BOOL dpapi_unprotect(const unsigned char *data, DWORD len, char **out_plaintext) {
    DATA_BLOB in_blob, out_blob;
    in_blob.pbData = (BYTE *)data;
    in_blob.cbData = len;
    if (!CryptUnprotectData(&in_blob, NULL, NULL, NULL, NULL,
                             CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
        return FALSE;
    }
    char *text = (char *)malloc((size_t)out_blob.cbData + 1);
    if (!text) {
        LocalFree(out_blob.pbData);
        return FALSE;
    }
    memcpy(text, out_blob.pbData, out_blob.cbData);
    text[out_blob.cbData] = 0;
    LocalFree(out_blob.pbData);
    *out_plaintext = text;
    return TRUE;
}

static BOOL auth_file_path(wchar_t *out, size_t cap) {
    wchar_t home[MAX_PATH];
    if (!resolve_codex_home(home, MAX_PATH)) return FALSE;
    CreateDirectoryW(home, NULL);
    _snwprintf(out, (int)cap - 1, L"%s\\auth.json", home);
    out[cap - 1] = 0;
    return TRUE;
}

static BOOL write_auth_json(const char *plaintext_json) {
    wchar_t path[MAX_PATH];
    if (!auth_file_path(path, MAX_PATH)) return FALSE;
    unsigned char *blob = NULL;
    DWORD blob_len = 0;
    if (!dpapi_protect(plaintext_json, &blob, &blob_len)) return FALSE;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        LocalFree(blob);
        return FALSE;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(f, blob, blob_len, &written, NULL);
    CloseHandle(f);
    LocalFree(blob);
    return ok;
}

static char *read_auth_json(void) {
    wchar_t path[MAX_PATH];
    if (!auth_file_path(path, MAX_PATH)) return NULL;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL);
    if (size == INVALID_FILE_SIZE || size == 0 || size > 65536) {
        CloseHandle(f);
        return NULL;
    }
    unsigned char *buf = (unsigned char *)malloc(size);
    if (!buf) {
        CloseHandle(f);
        return NULL;
    }
    DWORD read = 0;
    BOOL ok = ReadFile(f, buf, size, &read, NULL);
    CloseHandle(f);
    if (!ok) {
        free(buf);
        return NULL;
    }
    char *plaintext = NULL;
    BOOL unwrapped = dpapi_unprotect(buf, read, &plaintext);
    free(buf);
    if (!unwrapped) return NULL;
    return plaintext;
}

/* ---------------------------------------------------------------------- */
/* Minimal base64url + JWT payload peek. No signature verification is      */
/* needed client-side -- the token was already validated server-side       */
/* during the OAuth exchange; we only read our own claims to show the      */
/* user their email/plan.                                                  */
/* ---------------------------------------------------------------------- */

static int b64url_decode(const char *in, unsigned char *out, size_t out_cap) {
    size_t out_len = 0;
    unsigned int buf = 0;
    int bits = 0;
    for (const char *p = in; *p; p++) {
        char c = *p;
        int val;
        if (c >= 'A' && c <= 'Z') val = c - 'A';
        else if (c >= 'a' && c <= 'z') val = c - 'a' + 26;
        else if (c >= '0' && c <= '9') val = c - '0' + 52;
        else if (c == '-') val = 62;
        else if (c == '_') val = 63;
        else continue;
        buf = (buf << 6) | (unsigned int)val;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (out_len >= out_cap) return -1;
            out[out_len++] = (unsigned char)((buf >> bits) & 0xFF);
        }
    }
    if (out_len < out_cap) out[out_len] = 0;
    return (int)out_len;
}

/* Base64url-decodes the JWT payload segment and pulls out a single named
   claim. Returns FALSE (out left empty) if the token is malformed or the
   claim isn't present -- never fabricates a value. */
static BOOL extract_jwt_claim(const char *id_token, const char *key, char *out, size_t cap) {
    out[0] = 0;
    const char *first_dot = strchr(id_token, '.');
    if (!first_dot) return FALSE;
    const char *second_dot = strchr(first_dot + 1, '.');
    if (!second_dot) return FALSE;
    size_t seg_len = (size_t)(second_dot - (first_dot + 1));
    char segment[2048];
    if (seg_len >= sizeof(segment)) seg_len = sizeof(segment) - 1;
    memcpy(segment, first_dot + 1, seg_len);
    segment[seg_len] = 0;

    unsigned char decoded[4096];
    int n = b64url_decode(segment, decoded, sizeof(decoded) - 1);
    if (n <= 0) return FALSE;
    decoded[n] = 0;

    char *value = json_get_string((const char *)decoded, key);
    if (!value) return FALSE;
    _snprintf(out, (int)cap - 1, "%s", value);
    out[cap - 1] = 0;
    free(value);
    return TRUE;
}

static void extract_jwt_claims(const char *id_token, char *email_out, size_t email_cap,
                                char *plan_out, size_t plan_cap) {
    extract_jwt_claim(id_token, "email", email_out, email_cap);
    extract_jwt_claim(id_token, "chatgpt_plan_type", plan_out, plan_cap);
}

/* ---------------------------------------------------------------------- */
/* Public API                                                               */
/* ---------------------------------------------------------------------- */

BOOL auth_login_start(char *out_json, size_t cap) {
    HttpsResponse resp;
    const char *req_body = "{\"client_id\":\"" CLIENT_ID "\"}";
    int ret = https_request(ISSUER_HOST, "/api/accounts/deviceauth/usercode", "POST",
                             "application/json", req_body, &resp);
    if (ret != 0 || !resp.body) {
        _snprintf(out_json, (int)cap - 1, "{\"error\":\"network_error\",\"code\":%d}", ret);
        out_json[cap - 1] = 0;
        https_response_free(&resp);
        return FALSE;
    }
    if (resp.status_code < 200 || resp.status_code >= 300) {
        _snprintf(out_json, (int)cap - 1, "{\"error\":\"http_%d\"}", resp.status_code);
        out_json[cap - 1] = 0;
        https_response_free(&resp);
        return FALSE;
    }
    char *device_auth_id = json_get_string(resp.body, "device_auth_id");
    char *user_code = json_get_string(resp.body, "user_code");
    int interval = json_get_int(resp.body, "interval", 5);
    https_response_free(&resp);
    if (!device_auth_id || !user_code) {
        _snprintf(out_json, (int)cap - 1, "{\"error\":\"unexpected_response\"}");
        out_json[cap - 1] = 0;
        free(device_auth_id);
        free(user_code);
        return FALSE;
    }
    _snprintf(out_json, (int)cap - 1,
        "{\"verificationUrl\":\"https://%s/codex/device\",\"userCode\":\"%s\","
        "\"deviceAuthId\":\"%s\",\"interval\":%d}",
        ISSUER_HOST, user_code, device_auth_id, interval);
    out_json[cap - 1] = 0;
    free(device_auth_id);
    free(user_code);
    return TRUE;
}

BOOL auth_login_complete(const char *device_auth_id, const char *user_code,
                          int interval_seconds, char *out_json, size_t cap) {
    if (interval_seconds < 2) interval_seconds = 5;
    DWORD deadline = GetTickCount() + 16u * 60u * 1000u;
    char *authorization_code = NULL;
    char *code_verifier = NULL;

    while ((long)(deadline - GetTickCount()) > 0) {
        char body[512];
        _snprintf(body, sizeof(body) - 1,
            "{\"device_auth_id\":\"%s\",\"user_code\":\"%s\"}", device_auth_id, user_code);
        body[sizeof(body) - 1] = 0;

        HttpsResponse resp;
        int ret = https_request(ISSUER_HOST, "/api/accounts/deviceauth/token", "POST",
                                 "application/json", body, &resp);
        if (ret == 0 && resp.body && resp.status_code == 200) {
            authorization_code = json_get_string(resp.body, "authorization_code");
            code_verifier = json_get_string(resp.body, "code_verifier");
            https_response_free(&resp);
            if (authorization_code) break;
        } else if (ret == 0 && (resp.status_code == 403 || resp.status_code == 404)) {
            https_response_free(&resp);
            /* still pending -- fall through to sleep and retry */
        } else {
            _snprintf(out_json, (int)cap - 1,
                "{\"status\":\"error\",\"stage\":\"poll\",\"httpStatus\":%d,\"mbedtlsError\":%d}",
                resp.status_code, ret);
            out_json[cap - 1] = 0;
            https_response_free(&resp);
            return FALSE;
        }
        Sleep((DWORD)interval_seconds * 1000);
    }

    if (!authorization_code) {
        _snprintf(out_json, (int)cap - 1, "{\"status\":\"expired\"}");
        out_json[cap - 1] = 0;
        free(code_verifier);
        return FALSE;
    }

    char exchange_body[2048];
    _snprintf(exchange_body, sizeof(exchange_body) - 1,
        "grant_type=authorization_code&code=%s&redirect_uri=https%%3A%%2F%%2F%s%%2Fdeviceauth%%2Fcallback"
        "&client_id=%s%s%s",
        authorization_code, ISSUER_HOST, CLIENT_ID,
        code_verifier ? "&code_verifier=" : "", code_verifier ? code_verifier : "");
    exchange_body[sizeof(exchange_body) - 1] = 0;

    HttpsResponse token_resp;
    int ret = https_request(ISSUER_HOST, "/oauth/token", "POST",
                             "application/x-www-form-urlencoded", exchange_body, &token_resp);
    free(authorization_code);
    free(code_verifier);

    if (ret != 0 || !token_resp.body || token_resp.status_code < 200 || token_resp.status_code >= 300) {
        _snprintf(out_json, (int)cap - 1,
            "{\"status\":\"error\",\"stage\":\"tokenExchange\",\"httpStatus\":%d,\"mbedtlsError\":%d}",
            token_resp.status_code, ret);
        out_json[cap - 1] = 0;
        https_response_free(&token_resp);
        return FALSE;
    }

    char *id_token = json_get_string(token_resp.body, "id_token");
    char *access_token = json_get_string(token_resp.body, "access_token");
    char *refresh_token = json_get_string(token_resp.body, "refresh_token");
    https_response_free(&token_resp);

    if (!id_token || !access_token) {
        _snprintf(out_json, (int)cap - 1,
            "{\"status\":\"error\",\"stage\":\"tokenExchange\",\"reason\":\"missing tokens in response\"}");
        out_json[cap - 1] = 0;
        free(id_token);
        free(access_token);
        free(refresh_token);
        return FALSE;
    }

    char email[256], plan[64];
    extract_jwt_claims(id_token, email, sizeof(email), plan, sizeof(plan));

    char escaped_id[4096] = {0}, escaped_access[2048] = {0}, escaped_refresh[2048] = {0};
    size_t p1 = 0, p2 = 0, p3 = 0;
    json_escape_append(escaped_id, sizeof(escaped_id), &p1, id_token);
    json_escape_append(escaped_access, sizeof(escaped_access), &p2, access_token);
    if (refresh_token) json_escape_append(escaped_refresh, sizeof(escaped_refresh), &p3, refresh_token);

    char plaintext[8192];
    _snprintf(plaintext, sizeof(plaintext) - 1,
        "{\"auth_mode\":\"chatgpt\",\"tokens\":{\"id_token\":\"%s\",\"access_token\":\"%s\","
        "\"refresh_token\":\"%s\"},\"email\":\"%s\",\"planType\":\"%s\"}",
        escaped_id, escaped_access, escaped_refresh, email, plan);
    plaintext[sizeof(plaintext) - 1] = 0;

    BOOL saved = write_auth_json(plaintext);

    free(id_token);
    free(access_token);
    free(refresh_token);

    if (!saved) {
        _snprintf(out_json, (int)cap - 1, "{\"status\":\"error\",\"stage\":\"save\"}");
        out_json[cap - 1] = 0;
        return FALSE;
    }

    _snprintf(out_json, (int)cap - 1, "{\"status\":\"success\",\"email\":\"%s\",\"planType\":\"%s\"}",
              email, plan);
    out_json[cap - 1] = 0;
    return TRUE;
}

BOOL auth_read(char *out_json, size_t cap) {
    char *plaintext = read_auth_json();
    if (!plaintext) {
        _snprintf(out_json, (int)cap - 1, "{\"authenticated\":false}");
        out_json[cap - 1] = 0;
        return TRUE;
    }
    char *email = json_get_string(plaintext, "email");
    char *plan = json_get_string(plaintext, "planType");
    _snprintf(out_json, (int)cap - 1, "{\"authenticated\":true,\"email\":\"%s\",\"planType\":\"%s\"}",
              email ? email : "", plan ? plan : "");
    out_json[cap - 1] = 0;
    free(email);
    free(plan);
    free(plaintext);
    return TRUE;
}

BOOL auth_logout(char *out_json, size_t cap) {
    wchar_t path[MAX_PATH];
    if (auth_file_path(path, MAX_PATH)) {
        DeleteFileW(path);
    }
    _snprintf(out_json, (int)cap - 1, "{\"status\":\"success\"}");
    out_json[cap - 1] = 0;
    return TRUE;
}

BOOL auth_get_credentials_for_api(char *access_token_out, size_t token_cap,
                                   char *account_id_out, size_t account_cap) {
    access_token_out[0] = 0;
    account_id_out[0] = 0;
    char *plaintext = read_auth_json();
    if (!plaintext) return FALSE;

    char *access_token = json_get_string(plaintext, "access_token");
    char *id_token = json_get_string(plaintext, "id_token");
    BOOL have_token = FALSE;
    if (access_token) {
        _snprintf(access_token_out, (int)token_cap - 1, "%s", access_token);
        access_token_out[token_cap - 1] = 0;
        have_token = TRUE;
        free(access_token);
    }
    if (id_token) {
        /* account_id is not stored separately -- re-derive it from the
           same id_token JWT we already keep, rather than duplicating it
           in auth.json. */
        extract_jwt_claim(id_token, "chatgpt_account_id", account_id_out, account_cap);
        free(id_token);
    }
    free(plaintext);
    return have_token;
}
