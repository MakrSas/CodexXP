#ifndef CODEXXP_CORE_JSONUTIL_H
#define CODEXXP_CORE_JSONUTIL_H

#include <stddef.h>

/* Appends src into dst as a JSON string body (no surrounding quotes),
   escaping backslash/quote/control characters. *pos is advanced. */
void json_escape_append(char *dst, size_t cap, size_t *pos, const char *src);

/* Finds "key":"value" anywhere in a JSON blob (shallow substring search --
   fine for the flat, single-level request/response objects this project
   uses; not a general JSON parser) and returns an unescaped, malloc'd copy,
   or NULL if not found / not a string. Caller frees with free(). */
char *json_get_string(const char *json, const char *key);

/* Same shallow-search approach for a numeric field. */
int json_get_int(const char *json, const char *key, int fallback);

#endif
