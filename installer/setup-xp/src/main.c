#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <stdio.h>

#define APP_NAME L"Codex XP"
#define INSTALL_SUBDIR L"Codex XP"

static void join_path(wchar_t *out, DWORD cap, const wchar_t *a, const wchar_t *b) {
    _snwprintf(out, cap, L"%s\\%s", a, b);
}

static BOOL file_exists(const wchar_t *path) {
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL same_path(const wchar_t *a, const wchar_t *b) {
    wchar_t full_a[MAX_PATH], full_b[MAX_PATH];
    DWORD na = GetFullPathNameW(a, MAX_PATH, full_a, NULL);
    DWORD nb = GetFullPathNameW(b, MAX_PATH, full_b, NULL);
    if (na == 0 || nb == 0 || na >= MAX_PATH || nb >= MAX_PATH) {
        return lstrcmpiW(a, b) == 0;
    }
    return lstrcmpiW(full_a, full_b) == 0;
}

static void get_own_dir(wchar_t *out, DWORD cap) {
    GetModuleFileNameW(NULL, out, cap);
    wchar_t *slash = wcsrchr(out, L'\\');
    if (slash) *slash = 0;
}

static BOOL get_install_dir(wchar_t *out, DWORD cap) {
    wchar_t base[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, base);
    if (FAILED(hr)) {
        hr = SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, base);
    }
    if (FAILED(hr)) return FALSE;
    join_path(out, cap, base, INSTALL_SUBDIR);
    return TRUE;
}

static BOOL ensure_dir(const wchar_t *path) {
    if (CreateDirectoryW(path, NULL)) return TRUE;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static BOOL copy_named_file(const wchar_t *src_dir, const wchar_t *dst_dir, const wchar_t *name) {
    wchar_t src[MAX_PATH], dst[MAX_PATH];
    join_path(src, MAX_PATH, src_dir, name);
    join_path(dst, MAX_PATH, dst_dir, name);
    if (!file_exists(src)) {
        wchar_t msg[512];
        _snwprintf(msg, 512, L"Required installer payload file is missing:\n%s", src);
        MessageBoxW(NULL, msg, APP_NAME, MB_ICONERROR);
        return FALSE;
    }
    if (!CopyFileW(src, dst, FALSE)) {
        if (same_path(src, dst)) {
            return TRUE;
        }
        wchar_t msg[512];
        _snwprintf(msg, 512, L"Failed to copy:\n%s\n\nto:\n%s\n\nError: %lu\n\nIf Codex XP is running, close it and run setup again.", src, dst, GetLastError());
        MessageBoxW(NULL, msg, APP_NAME, MB_ICONERROR);
        return FALSE;
    }
    return TRUE;
}

static BOOL create_shortcut(const wchar_t *lnk_path, const wchar_t *target, const wchar_t *workdir, const wchar_t *description) {
    HRESULT hr;
    IShellLinkW *link = NULL;
    IPersistFile *persist = NULL;
    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link);
    if (FAILED(hr)) return FALSE;
    link->lpVtbl->SetPath(link, target);
    link->lpVtbl->SetWorkingDirectory(link, workdir);
    link->lpVtbl->SetDescription(link, description);
    hr = link->lpVtbl->QueryInterface(link, &IID_IPersistFile, (void **)&persist);
    if (SUCCEEDED(hr)) {
        hr = persist->lpVtbl->Save(persist, lnk_path, TRUE);
        persist->lpVtbl->Release(persist);
    }
    link->lpVtbl->Release(link);
    return SUCCEEDED(hr);
}

static void create_start_menu(const wchar_t *install_dir) {
    wchar_t programs[MAX_PATH], folder[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, programs))) {
        return;
    }
    join_path(folder, MAX_PATH, programs, APP_NAME);
    ensure_dir(folder);

    wchar_t target[MAX_PATH], lnk[MAX_PATH];
    join_path(target, MAX_PATH, install_dir, L"CodexXP.exe");
    join_path(lnk, MAX_PATH, folder, L"Codex XP.lnk");
    create_shortcut(lnk, target, install_dir, L"Open Codex XP");

    join_path(target, MAX_PATH, install_dir, L"CodexXP-Updater.exe");
    join_path(lnk, MAX_PATH, folder, L"Check for Updates.lnk");
    create_shortcut(lnk, target, install_dir, L"Update Codex XP");

    join_path(target, MAX_PATH, install_dir, L"CodexXP-Uninstall.exe");
    join_path(lnk, MAX_PATH, folder, L"Uninstall Codex XP.lnk");
    create_shortcut(lnk, target, install_dir, L"Uninstall Codex XP");
}

static void write_uninstall_registry(const wchar_t *install_dir) {
    HKEY key;
    wchar_t uninstall_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CodexXP";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, uninstall_key, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS) {
        return;
    }
    wchar_t uninstall[MAX_PATH + 32];
    _snwprintf(uninstall, MAX_PATH + 32, L"\"%s\\CodexXP-Uninstall.exe\" /uninstall", install_dir);
    DWORD one = 1;
    RegSetValueExW(key, L"DisplayName", 0, REG_SZ, (const BYTE *)APP_NAME, ((DWORD)wcslen(APP_NAME) + 1) * sizeof(wchar_t));
    RegSetValueExW(key, L"DisplayVersion", 0, REG_SZ, (const BYTE *)L"0.1.0", 12);
    RegSetValueExW(key, L"Publisher", 0, REG_SZ, (const BYTE *)L"Codex XP", 18);
    RegSetValueExW(key, L"InstallLocation", 0, REG_SZ, (const BYTE *)install_dir, ((DWORD)wcslen(install_dir) + 1) * sizeof(wchar_t));
    RegSetValueExW(key, L"UninstallString", 0, REG_SZ, (const BYTE *)uninstall, ((DWORD)wcslen(uninstall) + 1) * sizeof(wchar_t));
    RegSetValueExW(key, L"NoModify", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
    RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
    RegCloseKey(key);
}

static void remove_start_menu(void) {
    wchar_t programs[MAX_PATH], folder[MAX_PATH], lnk[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, programs))) {
        return;
    }
    join_path(folder, MAX_PATH, programs, APP_NAME);
    join_path(lnk, MAX_PATH, folder, L"Codex XP.lnk");
    DeleteFileW(lnk);
    join_path(lnk, MAX_PATH, folder, L"Check for Updates.lnk");
    DeleteFileW(lnk);
    join_path(lnk, MAX_PATH, folder, L"Uninstall Codex XP.lnk");
    DeleteFileW(lnk);
    RemoveDirectoryW(folder);
}

static int uninstall(void) {
    wchar_t install_dir[MAX_PATH];
    if (!get_install_dir(install_dir, MAX_PATH)) {
        MessageBoxW(NULL, L"Could not locate the per-user install folder.", APP_NAME, MB_ICONERROR);
        return 1;
    }
    if (MessageBoxW(NULL, L"Uninstall Codex XP for this user?", APP_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return 0;
    }
    remove_start_menu();
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\CodexXP");

    wchar_t path[MAX_PATH];
    const wchar_t *files[] = {
        L"CodexXP.exe",
        L"codex-core-xp.exe",
        L"CodexXP-Updater.exe",
        L"CodexXP-Uninstall.exe",
        L"README-XP-SMOKE.txt",
        L"update.ini",
        NULL
    };
    for (int i = 0; files[i]; ++i) {
        join_path(path, MAX_PATH, install_dir, files[i]);
        DeleteFileW(path);
    }
    RemoveDirectoryW(install_dir);
    MessageBoxW(NULL, L"Codex XP was removed.", APP_NAME, MB_ICONINFORMATION);
    return 0;
}

static int install(void) {
    wchar_t src_dir[MAX_PATH], install_dir[MAX_PATH], own_exe[MAX_PATH], uninstaller[MAX_PATH];
    get_own_dir(src_dir, MAX_PATH);
    if (!get_install_dir(install_dir, MAX_PATH)) {
        MessageBoxW(NULL, L"Could not locate a per-user install folder.", APP_NAME, MB_ICONERROR);
        return 1;
    }
    if (!ensure_dir(install_dir)) {
        MessageBoxW(NULL, L"Could not create the install folder.", APP_NAME, MB_ICONERROR);
        return 1;
    }

    if (!copy_named_file(src_dir, install_dir, L"CodexXP.exe")) return 1;
    if (!copy_named_file(src_dir, install_dir, L"codex-core-xp.exe")) return 1;
    if (!copy_named_file(src_dir, install_dir, L"CodexXP-Updater.exe")) return 1;
    copy_named_file(src_dir, install_dir, L"README-XP-SMOKE.txt");

    GetModuleFileNameW(NULL, own_exe, MAX_PATH);
    join_path(uninstaller, MAX_PATH, install_dir, L"CodexXP-Uninstall.exe");
    CopyFileW(own_exe, uninstaller, FALSE);

    wchar_t update_ini[MAX_PATH];
    join_path(update_ini, MAX_PATH, install_dir, L"update.ini");
    if (!file_exists(update_ini)) {
        HANDLE f = CreateFileW(update_ini, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            const char *ini =
                "# Codex XP updater config\r\n"
                "# Set Manifest to a local path, file URL, or HTTP URL.\r\n"
                "# Modern HTTPS on XP is not guaranteed until the bundled TLS stage.\r\n"
                "[Update]\r\n"
                "Manifest=\r\n";
            DWORD written;
            WriteFile(f, ini, (DWORD)lstrlenA(ini), &written, NULL);
            CloseHandle(f);
        }
    }

    CoInitialize(NULL);
    create_start_menu(install_dir);
    CoUninitialize();
    write_uninstall_registry(install_dir);

    wchar_t msg[MAX_PATH + 128];
    _snwprintf(msg, MAX_PATH + 128, L"Codex XP was installed for this user:\n%s", install_dir);
    MessageBoxW(NULL, msg, APP_NAME, MB_ICONINFORMATION);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev, LPWSTR cmd, int show) {
    (void)instance;
    (void)prev;
    (void)show;
    if (cmd && wcsstr(cmd, L"/uninstall")) {
        return uninstall();
    }
    return install();
}
