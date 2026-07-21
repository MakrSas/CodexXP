#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include "configfile.h"
#include "winutil.h"
#include "jsonutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Finds the first top-level `key = "value"` line (before any `[table]`
   header) and copies value into out. Returns FALSE if not found. */
static BOOL toml_get_string(const char *text, const char *key, char *out, size_t cap) {
    size_t key_len = strlen(key);
    const char *p = text;
    while (*p) {
        const char *line_start = p;
        while (*p && *p != '\n') p++;
        const char *line_end = p;
        if (*p == '\n') p++;

        const char *ls = line_start;
        while (ls < line_end && (*ls == ' ' || *ls == '\t')) ls++;
        if (ls >= line_end) continue;
        if (*ls == '#') continue;
        if (*ls == '[') break; /* first [table] section ends the top-level scan */

        if ((size_t)(line_end - ls) > key_len && strncmp(ls, key, key_len) == 0) {
            char next_char = ls[key_len];
            if (next_char != ' ' && next_char != '\t' && next_char != '=') continue;
            const char *after = ls + key_len;
            while (after < line_end && (*after == ' ' || *after == '\t')) after++;
            if (after < line_end && *after == '=') {
                after++;
                while (after < line_end && (*after == ' ' || *after == '\t')) after++;
                if (after < line_end && *after == '"') {
                    after++;
                    const char *val_start = after;
                    while (after < line_end && *after != '"') after++;
                    size_t n = (size_t)(after - val_start);
                    if (n >= cap) n = cap - 1;
                    memcpy(out, val_start, n);
                    out[n] = 0;
                    return TRUE;
                }
            }
        }
    }
    return FALSE;
}

BOOL config_read_model_defaults(char *out_json, size_t cap) {
    char model[128] = {0};
    char effort[64] = {0};
    BOOL have_model = FALSE, have_effort = FALSE;

    wchar_t home[MAX_PATH];
    if (resolve_codex_home(home, MAX_PATH)) {
        wchar_t config_path[MAX_PATH];
        _snwprintf(config_path, MAX_PATH - 1, L"%s\\config.toml", home);
        config_path[MAX_PATH - 1] = 0;
        HANDLE f = CreateFileW(config_path, GENERIC_READ, FILE_SHARE_READ, NULL,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD size = GetFileSize(f, NULL);
            if (size != INVALID_FILE_SIZE && size > 0 && size < 65536) {
                char *buf = (char *)malloc((size_t)size + 1);
                if (buf) {
                    DWORD read = 0;
                    if (ReadFile(f, buf, size, &read, NULL)) {
                        buf[read] = 0;
                        have_model = toml_get_string(buf, "model", model, sizeof(model));
                        have_effort = toml_get_string(buf, "model_reasoning_effort", effort, sizeof(effort));
                    }
                    free(buf);
                }
            }
            CloseHandle(f);
        }
    }

    char escaped_model[256] = {0}, escaped_effort[128] = {0};
    size_t p1 = 0, p2 = 0;
    if (have_model) json_escape_append(escaped_model, sizeof(escaped_model), &p1, model);
    if (have_effort) json_escape_append(escaped_effort, sizeof(escaped_effort), &p2, effort);

    if (have_model && have_effort) {
        _snprintf(out_json, (int)cap - 1, "{\"model\":\"%s\",\"reasoningEffort\":\"%s\"}",
                  escaped_model, escaped_effort);
    } else if (have_model) {
        _snprintf(out_json, (int)cap - 1, "{\"model\":\"%s\"}", escaped_model);
    } else if (have_effort) {
        _snprintf(out_json, (int)cap - 1, "{\"reasoningEffort\":\"%s\"}", escaped_effort);
    } else {
        _snprintf(out_json, (int)cap - 1, "{}");
    }
    out_json[cap - 1] = 0;
    return TRUE;
}
