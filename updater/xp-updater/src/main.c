#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <urlmon.h>
#include <stdio.h>

#define APP_NAME L"Codex XP Updater"
#define CURRENT_VERSION "0.1.0"

static void join_path(wchar_t *out, DWORD cap, const wchar_t *a, const wchar_t *b) {
    _snwprintf(out, cap, L"%s\\%s", a, b);
}

static void get_own_dir(wchar_t *out, DWORD cap) {
    GetModuleFileNameW(NULL, out, cap);
    wchar_t *slash = wcsrchr(out, L'\\');
    if (slash) *slash = 0;
}

static char *read_text_file_w(const wchar_t *path) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL);
    if (size == INVALID_FILE_SIZE || size > 1024 * 1024) {
        CloseHandle(f);
        return NULL;
    }
    char *buf = (char *)calloc(size + 1, 1);
    if (!buf) {
        CloseHandle(f);
        return NULL;
    }
    DWORD read = 0;
    ReadFile(f, buf, size, &read, NULL);
    CloseHandle(f);
    buf[read] = 0;
    return buf;
}

static void trim(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = 0;
    }
}

static BOOL manifest_value(const char *manifest, const char *key, char *out, size_t cap) {
    size_t key_len = strlen(key);
    const char *p = manifest;
    while (*p) {
        while (*p == '\r' || *p == '\n') p++;
        if (strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            p += key_len + 1;
            size_t n = 0;
            while (*p && *p != '\r' && *p != '\n' && n + 1 < cap) out[n++] = *p++;
            out[n] = 0;
            trim(out);
            return TRUE;
        }
        while (*p && *p != '\r' && *p != '\n') p++;
    }
    return FALSE;
}

static wchar_t *utf8_to_wide(const char *s) {
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (need <= 0) {
        need = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
        if (need <= 0) return NULL;
        wchar_t *w = (wchar_t *)calloc(need, sizeof(wchar_t));
        if (w) MultiByteToWideChar(CP_ACP, 0, s, -1, w, need);
        return w;
    }
    wchar_t *w = (wchar_t *)calloc(need, sizeof(wchar_t));
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, need);
    return w;
}

static BOOL is_url_w(const wchar_t *s) {
    return wcsncmp(s, L"http://", 7) == 0 || wcsncmp(s, L"https://", 8) == 0 || wcsncmp(s, L"file://", 7) == 0;
}

static BOOL copy_or_download(const wchar_t *src, const wchar_t *dst) {
    if (is_url_w(src)) {
        HRESULT hr = URLDownloadToFileW(NULL, src, dst, 0, NULL);
        return SUCCEEDED(hr);
    }
    return CopyFileW(src, dst, FALSE);
}

static BOOL download_manifest(const wchar_t *manifest_ref, wchar_t *local_manifest, DWORD cap) {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    join_path(local_manifest, cap, temp, L"codex-xp-update-manifest.txt");
    DeleteFileW(local_manifest);
    if (is_url_w(manifest_ref)) {
        return SUCCEEDED(URLDownloadToFileW(NULL, manifest_ref, local_manifest, 0, NULL));
    }
    return CopyFileW(manifest_ref, local_manifest, FALSE);
}

static BOOL get_manifest_from_config(wchar_t *out, DWORD cap) {
    wchar_t dir[MAX_PATH], ini[MAX_PATH];
    get_own_dir(dir, MAX_PATH);
    join_path(ini, MAX_PATH, dir, L"update.ini");
    DWORD n = GetPrivateProfileStringW(L"Update", L"Manifest", L"", out, cap, ini);
    return n > 0;
}

static BOOL build_source_ref(const char *base, const char *file, wchar_t *out, DWORD cap) {
    char combined[1024];
    size_t n = strlen(base);
    if (n == 0) return FALSE;
    if (base[n - 1] == '/' || base[n - 1] == '\\') {
        _snprintf(combined, sizeof(combined), "%s%s", base, file);
    } else if (strncmp(base, "http://", 7) == 0 || strncmp(base, "https://", 8) == 0 || strncmp(base, "file://", 7) == 0) {
        _snprintf(combined, sizeof(combined), "%s/%s", base, file);
    } else {
        _snprintf(combined, sizeof(combined), "%s\\%s", base, file);
    }
    wchar_t *w = utf8_to_wide(combined);
    if (!w) return FALSE;
    wcsncpy(out, w, cap - 1);
    out[cap - 1] = 0;
    free(w);
    return TRUE;
}

static int apply_update(const wchar_t *manifest_ref) {
    wchar_t local_manifest[MAX_PATH];
    if (!download_manifest(manifest_ref, local_manifest, MAX_PATH)) {
        MessageBoxW(NULL, L"Could not load update manifest.", APP_NAME, MB_ICONERROR);
        return 1;
    }
    char *manifest = read_text_file_w(local_manifest);
    if (!manifest) {
        MessageBoxW(NULL, L"Could not read update manifest.", APP_NAME, MB_ICONERROR);
        return 1;
    }
    char version[64] = {0}, base[512] = {0}, files[512] = {0};
    manifest_value(manifest, "version", version, sizeof(version));
    manifest_value(manifest, "baseUrl", base, sizeof(base));
    manifest_value(manifest, "basePath", base, sizeof(base));
    manifest_value(manifest, "files", files, sizeof(files));
    if (base[0] == 0 || files[0] == 0) {
        free(manifest);
        MessageBoxW(NULL, L"Manifest must contain baseUrl/basePath and files.", APP_NAME, MB_ICONERROR);
        return 1;
    }

    wchar_t app_dir[MAX_PATH], backup_dir[MAX_PATH], temp_dir[MAX_PATH];
    get_own_dir(app_dir, MAX_PATH);
    join_path(backup_dir, MAX_PATH, app_dir, L"backup");
    join_path(temp_dir, MAX_PATH, app_dir, L"update-tmp");
    CreateDirectoryW(backup_dir, NULL);
    CreateDirectoryW(temp_dir, NULL);

    char *cursor = files;
    while (*cursor) {
        char *semi = strchr(cursor, ';');
        if (semi) *semi = 0;
        trim(cursor);
        if (cursor[0] != 0 && strcmp(cursor, "CodexXP-Updater.exe") != 0) {
            wchar_t src[MAX_PATH], tmp[MAX_PATH], dst[MAX_PATH], bak[MAX_PATH];
            if (!build_source_ref(base, cursor, src, MAX_PATH)) {
                free(manifest);
                MessageBoxW(NULL, L"Could not build update source path.", APP_NAME, MB_ICONERROR);
                return 1;
            }
            wchar_t *wfile = utf8_to_wide(cursor);
            if (!wfile) {
                free(manifest);
                return 1;
            }
            join_path(tmp, MAX_PATH, temp_dir, wfile);
            join_path(dst, MAX_PATH, app_dir, wfile);
            join_path(bak, MAX_PATH, backup_dir, wfile);
            DeleteFileW(tmp);
            if (!copy_or_download(src, tmp)) {
                free(wfile);
                free(manifest);
                MessageBoxW(NULL, L"Failed to fetch an update file.", APP_NAME, MB_ICONERROR);
                return 1;
            }
            CopyFileW(dst, bak, FALSE);
            if (!CopyFileW(tmp, dst, FALSE)) {
                free(wfile);
                free(manifest);
                MessageBoxW(NULL, L"Failed to replace an installed file. Close Codex XP and try again.", APP_NAME, MB_ICONERROR);
                return 1;
            }
            DeleteFileW(tmp);
            free(wfile);
        }
        if (!semi) break;
        cursor = semi + 1;
    }

    free(manifest);
    wchar_t msg[256];
    _snwprintf(msg, 256, L"Codex XP update applied.\nInstalled version: %S", version[0] ? version : CURRENT_VERSION);
    MessageBoxW(NULL, msg, APP_NAME, MB_ICONINFORMATION);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev, LPWSTR cmd, int show) {
    (void)instance;
    (void)prev;
    (void)show;
    wchar_t manifest[MAX_PATH];
    if (cmd && wcslen(cmd) > 0) {
        while (*cmd == L' ' || *cmd == L'"') cmd++;
        wcsncpy(manifest, cmd, MAX_PATH - 1);
        manifest[MAX_PATH - 1] = 0;
        size_t n = wcslen(manifest);
        while (n > 0 && (manifest[n - 1] == L'"' || manifest[n - 1] == L' ')) manifest[--n] = 0;
    } else if (!get_manifest_from_config(manifest, MAX_PATH)) {
        MessageBoxW(NULL,
            L"No update manifest is configured.\n\n"
            L"Edit update.ini and set Manifest to a local path, file URL, or HTTP URL.\n"
            L"Modern HTTPS on XP will be handled in the bundled TLS stage.",
            APP_NAME,
            MB_ICONINFORMATION);
        return 0;
    }
    return apply_update(manifest);
}
