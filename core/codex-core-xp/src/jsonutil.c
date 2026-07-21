#include "jsonutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void json_escape_append(char *dst, size_t cap, size_t *pos, const char *src) {
    while (*src && *pos + 7 < cap) {
        unsigned char c = (unsigned char)*src++;
        if (c == '\\' || c == '"') {
            dst[(*pos)++] = '\\';
            dst[(*pos)++] = (char)c;
        } else if (c == '\n') {
            dst[(*pos)++] = '\\';
            dst[(*pos)++] = 'n';
        } else if (c == '\r') {
            dst[(*pos)++] = '\\';
            dst[(*pos)++] = 'r';
        } else if (c == '\t') {
            dst[(*pos)++] = '\\';
            dst[(*pos)++] = 't';
        } else if (c < 32) {
            int n = _snprintf(dst + *pos, cap - *pos, "\\u%04x", c);
            if (n > 0) *pos += (size_t)n;
        } else {
            dst[(*pos)++] = (char)c;
        }
    }
    if (*pos < cap) dst[*pos] = 0;
}

char *json_get_string(const char *json, const char *key) {
    char pattern[128];
    _snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return NULL;
    p = strchr(p + strlen(pattern), ':');
    if (!p) return NULL;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return NULL;
    p++;
    char *out = (char *)malloc(strlen(p) + 1);
    if (!out) return NULL;
    char *w = out;
    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            if (*p == 'n') *w++ = '\n';
            else if (*p == 'r') *w++ = '\r';
            else if (*p == 't') *w++ = '\t';
            else if (*p == '\\') *w++ = '\\';
            else if (*p == '"') *w++ = '"';
            else *w++ = *p;
            if (*p) p++;
        } else {
            *w++ = *p++;
        }
    }
    *w = 0;
    return out;
}

int json_get_int(const char *json, const char *key, int fallback) {
    char pattern[128];
    _snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return fallback;
    p = strchr(p + strlen(pattern), ':');
    if (!p) return fallback;
    p++;
    /* Some real-world APIs (e.g. OpenAI's device-code "interval") send
       numeric fields as JSON strings ("5" instead of 5). atoi() alone stops
       at the leading quote and silently returns 0, which is wrong and
       dangerous here (a 0-second poll interval would hammer the endpoint
       in a tight loop) -- skip whitespace and an optional opening quote
       before parsing. */
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') p++;
    return atoi(p);
}
