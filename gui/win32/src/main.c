#include "appstate.h"
#include "resource_ids.h"
#include "shell.h"
#include "transcript.h"
#include "corebridge.h"
#include "project_tree.h"
#include "icons.h"
#include <commdlg.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

AppState g_app;
static volatile BOOL g_app_shutting_down = FALSE;

int app_scale(int px) {
    return (int)(px * g_app.dpi_scale + 0.5);
}

static wchar_t g_pending_open_path[MAX_PATH];

static void switch_to_thread(int index) {
    if (index < 0 || index >= g_app.thread_count) return;
    if (g_app.active_thread >= 0 && g_app.active_thread < g_app.thread_count) {
        ThreadTab *old = &g_app.threads[g_app.active_thread];
        ShowWindow(old->transcript, SW_HIDE);
        ShowWindow(old->composer, SW_HIDE);
        ShowWindow(old->send_button, SW_HIDE);
    }
    g_app.active_thread = index;
    ThreadTab *cur = &g_app.threads[index];
    ShowWindow(cur->transcript, SW_SHOW);
    ShowWindow(cur->composer, SW_SHOW);
    ShowWindow(cur->send_button, SW_SHOW);
    SendMessageW(g_app.tab_threads, TCM_SETCURSEL, (WPARAM)index, 0);
    shell_layout();
}

static int create_thread_tab(const wchar_t *title) {
    if (g_app.thread_count >= MAX_THREADS) return -1;
    int index = g_app.thread_count++;
    ThreadTab *t = &g_app.threads[index];
    ZeroMemory(t, sizeof(ThreadTab));
    wcsncpy(t->title, title, 63);
    t->transcript = transcript_create(g_app.main, 0);
    t->composer = composer_create(g_app.main);
    t->send_button = CreateWindowExW(0, L"BUTTON", L"Send",
        WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 0, 0, g_app.main, (HMENU)(INT_PTR)IDC_SEND_BUTTON, g_app.instance, NULL);
    SendMessageW(t->send_button, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    t->used = TRUE;

    TCITEMW item;
    ZeroMemory(&item, sizeof(item));
    item.mask = TCIF_TEXT;
    item.pszText = (LPWSTR)title;
    TabCtrl_InsertItem(g_app.tab_threads, index, &item);
    t->tree_item = project_tree_add_thread(title, index);
    return index;
}

static void cmd_new_task(void) {
    wchar_t title[32];
    _snwprintf(title, 32, L"Task %d", g_app.thread_count + 1);
    int idx = create_thread_tab(title);
    if (idx < 0) return;
    switch_to_thread(idx);
    transcript_append_message(g_app.threads[idx].transcript, L"Codex",
        L"# New task\n\nStart with a question, a file, or a local core action.", FALSE);
    SetFocus(g_app.threads[idx].composer);
}

static void on_tree_select_thread(int index) {
    switch_to_thread(index);
}

static void on_thread_context_menu(int thread_index, int screen_x, int screen_y) {
    if (thread_index < 0 || thread_index >= g_app.thread_count) return;
    ThreadTab *t = &g_app.threads[thread_index];
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_THREAD_TOGGLE_PIN, t->pinned ? L"Unpin" : L"Pin");
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                              screen_x, screen_y, 0, g_app.main, NULL);
    DestroyMenu(menu);
    if (cmd == IDM_THREAD_TOGGLE_PIN) {
        if (t->pinned) {
            project_tree_remove_pinned_thread(t->pinned_tree_item);
            t->pinned_tree_item = NULL;
            t->pinned = FALSE;
        } else {
            t->pinned_tree_item = project_tree_add_pinned_thread(t->title, thread_index);
            t->pinned = TRUE;
        }
    }
}

static char *make_request_copy(const char *json) {
    size_t n = strlen(json);
    char *out = (char *)LocalAlloc(LMEM_FIXED, n + 1);
    if (out) CopyMemory(out, json, n + 1);
    return out;
}

static void open_file_path(const wchar_t *path) {
    if (g_app.core_busy) return;
    if (g_app.thread_count == 0) cmd_new_task();
    wcsncpy(g_pending_open_path, path, MAX_PATH - 1);
    g_pending_open_path[MAX_PATH - 1] = 0;
    char *utf8 = wide_to_utf8_alloc(path);
    if (!utf8) return;
    char escaped[MAX_PATH * 2] = {0};
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, utf8);
    LocalFree(utf8);
    char request[MAX_PATH * 3];
    _snprintf(request, sizeof(request) - 1,
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"project.readFile\",\"params\":{\"path\":\"%s\",\"maxBytes\":65536}}",
        escaped);
    shell_set_busy(TRUE, L"Reading file...");
    core_request_async(g_app.main, CORE_RESULT_READ_FILE, make_request_copy(request));
}

static void on_tree_open_file(const wchar_t *path) {
    open_file_path(path);
}

static void cmd_open_file_dialog(void) {
    if (g_app.core_busy) return;
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_app.main;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Markdown and text\0*.md;*.markdown;*.txt\0Source files\0*.c;*.h;*.cpp;*.hpp;*.rs;*.toml;*.json\0All files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn)) return;
    open_file_path(path);
}

static void cmd_open_project_folder(void) {
    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = g_app.main;
    bi.lpszTitle = L"Select a project folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH];
    if (SHGetPathFromIDListW(pidl, path)) {
        project_tree_set_project_root(path);
        wcsncpy(g_app.project_root, path, MAX_PATH - 1);
    }
    CoTaskMemFree(pidl);
}

static void cmd_handshake(void) {
    if (g_app.core_busy) return;
    shell_set_busy(TRUE, L"Connecting...");
    core_request_async(g_app.main, CORE_RESULT_HANDSHAKE,
        make_request_copy("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"xp.handshake\",\"params\":{}}"));
}

static BOOL command_looks_risky(const wchar_t *cmd) {
    static const wchar_t *risky[] = {
        L"del ", L"erase ", L"rd ", L"rmdir", L"format ", L"shutdown",
        L"diskpart", L"reg delete", L"taskkill", L"attrib -", NULL
    };
    wchar_t lower[1200];
    wcsncpy(lower, cmd, 1199);
    lower[1199] = 0;
    for (wchar_t *p = lower; *p; p++) *p = (wchar_t)towlower(*p);
    for (int i = 0; risky[i]; i++) {
        if (wcsstr(lower, risky[i])) return TRUE;
    }
    return FALSE;
}

/* Real gate for the one arbitrary-command-execution surface this build has
   (Run Command), driven by g_app.permission_mode (ТЗ.md 8.6). Custom
   (config.toml) has no parser yet, so it behaves like Full access for now
   -- that limitation is disclosed where the mode is selected, not hidden
   here. */
static BOOL confirm_command_execution(const wchar_t *cmd) {
    wchar_t msg[1400];
    switch (g_app.permission_mode) {
    case PERMISSION_ASK:
        _snwprintf(msg, 1399, L"Allow Codex to run this command?\r\n\r\n%s", cmd);
        return MessageBoxW(g_app.main, msg, L"Confirm command", MB_YESNO | MB_ICONWARNING) == IDYES;
    case PERMISSION_AUTO_RISKY:
        if (!command_looks_risky(cmd)) return TRUE;
        _snwprintf(msg, 1399, L"This command looks potentially unsafe. Allow it to run?\r\n\r\n%s", cmd);
        return MessageBoxW(g_app.main, msg, L"Confirm risky command", MB_YESNO | MB_ICONWARNING) == IDYES;
    case PERMISSION_FULL_ACCESS:
    case PERMISSION_CUSTOM_CONFIG:
    default:
        return TRUE;
    }
}

static void cmd_run_command(void) {
    if (g_app.core_busy) return;
    wchar_t *cmd = shell_prompt_run_command(g_app.main);
    if (!cmd) return;
    wchar_t full[1200];
    _snwprintf(full, 1200, L"cmd.exe /c %s", cmd);
    LocalFree(cmd);
    if (!confirm_command_execution(full)) return;
    char *utf8 = wide_to_utf8_alloc(full);
    if (!utf8) return;
    char escaped[2400] = {0};
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, utf8);
    LocalFree(utf8);
    char request[2600];
    _snprintf(request, sizeof(request) - 1,
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"exec.run\",\"params\":{\"command\":\"%s\",\"timeoutMs\":15000}}",
        escaped);
    shell_set_busy(TRUE, L"Running command...");
    core_request_async(g_app.main, CORE_RESULT_RUN_COMMAND, make_request_copy(request));
}

static void cmd_stop(void) {
    core_cancel_inflight();
}

static void cmd_diff_active_file(void) {
    if (g_app.core_busy) return;
    if (g_app.active_file_path[0] == 0) {
        MessageBoxW(g_app.main, L"Open a file first (Project > Open File...).",
            L"Diff Active File", MB_OK | MB_ICONINFORMATION);
        return;
    }
    char *utf8 = wide_to_utf8_alloc(g_app.active_file_path);
    if (!utf8) return;
    char escaped[MAX_PATH * 2] = {0};
    size_t pos = 0;
    json_escape_append(escaped, sizeof(escaped), &pos, utf8);
    LocalFree(utf8);
    char request[MAX_PATH * 3];
    _snprintf(request, sizeof(request) - 1,
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"project.diffFile\",\"params\":{\"path\":\"%s\"}}", escaped);
    shell_set_busy(TRUE, L"Diffing file...");
    core_request_async(g_app.main, CORE_RESULT_DIFF, make_request_copy(request));
}

static void cmd_focus_output(void) {
    if (!g_app.show_output) shell_toggle_panel(SHELL_PANEL_OUTPUT);
    SetFocus(g_app.output_edit);
}

static void cmd_edit_action(UINT id) {
    HWND focus = GetFocus();
    if (!focus) return;
    switch (id) {
    case IDM_EDIT_UNDO: SendMessageW(focus, WM_UNDO, 0, 0); break;
    case IDM_EDIT_CUT: SendMessageW(focus, WM_CUT, 0, 0); break;
    case IDM_EDIT_COPY: SendMessageW(focus, WM_COPY, 0, 0); break;
    case IDM_EDIT_PASTE: SendMessageW(focus, WM_PASTE, 0, 0); break;
    case IDM_EDIT_SELECT_ALL: SendMessageW(focus, EM_SETSEL, 0, (LPARAM)-1); break;
    }
}

static void cmd_switch_tab(int direction) {
    if (g_app.thread_count == 0) return;
    int next = (g_app.active_thread + direction + g_app.thread_count) % g_app.thread_count;
    switch_to_thread(next);
}

static void cmd_about(void) {
    MessageBoxW(g_app.main,
        L"Codex XP\r\nNative Windows XP client for OpenAI Codex.\r\n\r\n"
        L"Local development build.",
        L"About Codex XP", MB_OK | MB_ICONINFORMATION);
}

static const wchar_t *permission_mode_label(PermissionMode mode) {
    switch (mode) {
    case PERMISSION_ASK: return L"Ask permission";
    case PERMISSION_AUTO_RISKY: return L"Auto-confirm";
    case PERMISSION_FULL_ACCESS: return L"Full access";
    case PERMISSION_CUSTOM_CONFIG: return L"Custom (config.toml)";
    }
    return L"Ask permission";
}

static const wchar_t *reasoning_effort_label(ReasoningEffort effort) {
    switch (effort) {
    case REASONING_LOW: return L"Low";
    case REASONING_MEDIUM: return L"Medium";
    case REASONING_HIGH: return L"High";
    case REASONING_XHIGH: return L"XHigh";
    case REASONING_MAX: return L"Max";
    case REASONING_ULTRA: return L"Ultra";
    }
    return L"Medium";
}

static ReasoningEffort parse_reasoning_effort_string(const char *s, ReasoningEffort fallback) {
    static const struct { const char *name; ReasoningEffort value; } NAMES[] = {
        {"low", REASONING_LOW}, {"medium", REASONING_MEDIUM}, {"high", REASONING_HIGH},
        {"xhigh", REASONING_XHIGH}, {"max", REASONING_MAX}, {"ultra", REASONING_ULTRA},
    };
    if (!s) return fallback;
    for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
        const char *a = s, *b = NAMES[i].name;
        BOOL equal = TRUE;
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
            if (ca != cb) { equal = FALSE; break; }
            a++; b++;
        }
        if (equal && *a == 0 && *b == 0) return NAMES[i].value;
    }
    return fallback;
}

/* Bundled model catalog: real, current data pulled directly from a real
   Codex install's own `debug models` output (see PROGRESS.md's model
   catalog research entry) -- not guessed. Real Codex itself currently ships
   the same way (its own live per-account discovery, `model/list` /
   `remote_models`, is disabled in the shipped client; it also just serves
   this bundled catalog). Refresh this table by re-running that same
   extraction against a newer Codex install if models change. The internal
   "codex-auto-review" entry is deliberately excluded here (real Codex
   marks it hidden/internal, not user-facing). */
static const ReasoningEffort EFFORTS_TO_XHIGH[] = {
    REASONING_LOW, REASONING_MEDIUM, REASONING_HIGH, REASONING_XHIGH
};
static const ReasoningEffort EFFORTS_TO_MAX[] = {
    REASONING_LOW, REASONING_MEDIUM, REASONING_HIGH, REASONING_XHIGH, REASONING_MAX
};
static const ReasoningEffort EFFORTS_TO_ULTRA[] = {
    REASONING_LOW, REASONING_MEDIUM, REASONING_HIGH, REASONING_XHIGH, REASONING_MAX, REASONING_ULTRA
};

typedef struct ModelCatalogEntry {
    const wchar_t *id;
    const wchar_t *display_name;
    ReasoningEffort default_effort;
    const ReasoningEffort *efforts;
    int effort_count;
    BOOL deprecated;
} ModelCatalogEntry;

#define EFFORTS(a) (a), (int)(sizeof(a) / sizeof((a)[0]))

static const ModelCatalogEntry MODEL_CATALOG[] = {
    {L"gpt-5.6-sol",   L"GPT-5.6-Sol",   REASONING_LOW,    EFFORTS(EFFORTS_TO_ULTRA), FALSE},
    {L"gpt-5.6-terra", L"GPT-5.6-Terra", REASONING_MEDIUM, EFFORTS(EFFORTS_TO_ULTRA), FALSE},
    {L"gpt-5.6-luna",  L"GPT-5.6-Luna",  REASONING_MEDIUM, EFFORTS(EFFORTS_TO_MAX),   FALSE},
    {L"gpt-5.5",       L"GPT-5.5",       REASONING_MEDIUM, EFFORTS(EFFORTS_TO_XHIGH), FALSE},
    {L"gpt-5.4",       L"GPT-5.4",       REASONING_MEDIUM, EFFORTS(EFFORTS_TO_XHIGH), TRUE},
    {L"gpt-5.4-mini",  L"GPT-5.4-Mini",  REASONING_MEDIUM, EFFORTS(EFFORTS_TO_XHIGH), TRUE},
    {L"gpt-5.2",       L"GPT-5.2",       REASONING_MEDIUM, EFFORTS(EFFORTS_TO_XHIGH), FALSE},
};
#define MODEL_CATALOG_COUNT ((int)(sizeof(MODEL_CATALOG) / sizeof(MODEL_CATALOG[0])))

static int find_model_index(const wchar_t *model_id) {
    for (int i = 0; i < MODEL_CATALOG_COUNT; i++) {
        if (wcscmp(MODEL_CATALOG[i].id, model_id) == 0) return i;
    }
    return -1;
}

static const char *reasoning_effort_wire(ReasoningEffort effort) {
    switch (effort) {
    case REASONING_LOW: return "low";
    case REASONING_MEDIUM: return "medium";
    case REASONING_HIGH: return "high";
    case REASONING_XHIGH: return "xhigh";
    case REASONING_MAX: return "max";
    case REASONING_ULTRA: return "ultra";
    }
    return "medium";
}

static void send_composer(void) {
    if (g_app.thread_count == 0) return;
    if (g_app.core_busy) return;
    ThreadTab *t = &g_app.threads[g_app.active_thread];
    int length = GetWindowTextLengthW(t->composer);
    if (length < 1) return;
    wchar_t *text = (wchar_t *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, (length + 1) * sizeof(wchar_t));
    if (!text) return;
    GetWindowTextW(t->composer, text, length + 1);
    transcript_append_message(t->transcript, L"You", text, TRUE);
    SetWindowTextW(t->composer, L"");

    if (!g_app.signed_in) {
        transcript_append_message(t->transcript, L"Codex",
            L"Not signed in \x2014 use the account button at the bottom of the "
            L"sidebar to sign in before sending a real message.", FALSE);
        LocalFree(text);
        return;
    }

    char *utf8_message = wide_to_utf8_alloc(text);
    LocalFree(text);
    if (!utf8_message) return;

    size_t escaped_cap = strlen(utf8_message) * 2 + 64;
    char *escaped = (char *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, escaped_cap);
    if (!escaped) {
        LocalFree(utf8_message);
        return;
    }
    size_t pos = 0;
    json_escape_append(escaped, escaped_cap, &pos, utf8_message);
    LocalFree(utf8_message);

    int model_index = find_model_index(g_app.model_name);
    const wchar_t *model_wide = model_index >= 0 ? MODEL_CATALOG[model_index].id
                                : (g_app.model_name[0] ? g_app.model_name : MODEL_CATALOG[3].id);
    char *model_utf8 = wide_to_utf8_alloc(model_wide);
    if (!model_utf8) {
        LocalFree(escaped);
        return;
    }
    const char *effort_wire = reasoning_effort_wire(g_app.reasoning_effort);

    size_t request_cap = strlen(escaped) + strlen(model_utf8) + 256;
    char *request = (char *)LocalAlloc(LMEM_FIXED, request_cap);
    if (!request) {
        LocalFree(escaped);
        LocalFree(model_utf8);
        return;
    }
    _snprintf(request, (int)request_cap - 1,
        "{\"jsonrpc\":\"2.0\",\"id\":16,\"method\":\"codex/sendMessage\","
        "\"params\":{\"model\":\"%s\",\"reasoningEffort\":\"%s\",\"message\":\"%s\"}}",
        model_utf8, effort_wire, escaped);
    request[request_cap - 1] = 0;
    LocalFree(escaped);
    LocalFree(model_utf8);

    shell_set_busy(TRUE, L"Sending message...");
    g_app.streaming_thread_index = g_app.active_thread;
    transcript_begin_stream(t->transcript, L"Codex", FALSE, &g_app.send_stream_state);
    core_request_async_stream(g_app.main, CORE_RESULT_SEND_MESSAGE, request, 180000,
                               CORE_RESULT_SEND_MESSAGE_DELTA);
}

static void update_model_button_label(void) {
    int index = find_model_index(g_app.model_name);
    const wchar_t *name = index >= 0 ? MODEL_CATALOG[index].display_name
                                      : (g_app.model_name[0] ? g_app.model_name : L"(default model)");
    wchar_t label[300];
    _snwprintf(label, 299, L"%s \x00b7 %s", name, reasoning_effort_label(g_app.reasoning_effort));
    label[299] = 0;
    SetWindowTextW(g_app.model_button, label);
}

static void select_model(int index) {
    if (index < 0 || index >= MODEL_CATALOG_COUNT) return;
    const ModelCatalogEntry *m = &MODEL_CATALOG[index];
    wcsncpy(g_app.model_name, m->id, 63);
    g_app.model_name[63] = 0;
    BOOL supported = FALSE;
    for (int i = 0; i < m->effort_count; i++) {
        if (m->efforts[i] == g_app.reasoning_effort) { supported = TRUE; break; }
    }
    if (!supported) g_app.reasoning_effort = m->default_effort;
    update_model_button_label();
}

static void cmd_show_model_menu(void) {
    RECT r;
    GetWindowRect(g_app.model_button, &r);

    int current_index = find_model_index(g_app.model_name);
    const ModelCatalogEntry *current = current_index >= 0 ? &MODEL_CATALOG[current_index] : NULL;

    HMENU model_menu = CreatePopupMenu();
    for (int i = 0; i < MODEL_CATALOG_COUNT; i++) {
        wchar_t label[100];
        if (MODEL_CATALOG[i].deprecated) {
            _snwprintf(label, 99, L"%s (deprecated)", MODEL_CATALOG[i].display_name);
        } else {
            _snwprintf(label, 99, L"%s", MODEL_CATALOG[i].display_name);
        }
        label[99] = 0;
        UINT flags = MF_STRING | (i == current_index ? MF_CHECKED : 0);
        AppendMenuW(model_menu, flags, IDM_MODEL_CATALOG_BASE + i, label);
    }
    AppendMenuW(model_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(model_menu, MF_STRING, IDM_MODEL_OTHER, L"Other model...");

    HMENU effort_menu = CreatePopupMenu();
    if (current) {
        for (int i = 0; i < current->effort_count; i++) {
            ReasoningEffort e = current->efforts[i];
            UINT flags = MF_STRING | (e == g_app.reasoning_effort ? MF_CHECKED : 0);
            AppendMenuW(effort_menu, flags, IDM_EFFORT_BASE + e, reasoning_effort_label(e));
        }
    } else {
        AppendMenuW(effort_menu, MF_STRING | MF_GRAYED, 0, L"(pick a bundled model to filter this list)");
    }

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)model_menu, L"Model");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)effort_menu, L"Reasoning Effort");

    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                              r.left, r.top, 0, g_app.main, NULL);
    DestroyMenu(menu);

    if (cmd == IDM_MODEL_OTHER) {
        wchar_t *value = shell_prompt_text(g_app.main, L"Set Model",
            L"Model name (not in the bundled catalog; not yet used by any live API call):",
            g_app.model_name);
        if (value) {
            wcsncpy(g_app.model_name, value, 63);
            g_app.model_name[63] = 0;
            LocalFree(value);
            update_model_button_label();
        }
    } else if (cmd >= IDM_MODEL_CATALOG_BASE && cmd < IDM_MODEL_CATALOG_BASE + MODEL_CATALOG_COUNT) {
        select_model(cmd - IDM_MODEL_CATALOG_BASE);
    } else if (cmd >= IDM_EFFORT_BASE && cmd <= IDM_EFFORT_BASE + REASONING_ULTRA) {
        g_app.reasoning_effort = (ReasoningEffort)(cmd - IDM_EFFORT_BASE);
        update_model_button_label();
    }
}

static void cmd_show_permission_menu(void) {
    RECT r;
    GetWindowRect(g_app.permission_button, &r);
    HMENU menu = CreatePopupMenu();
    UINT f_ask = MF_STRING | (g_app.permission_mode == PERMISSION_ASK ? MF_CHECKED : 0);
    UINT f_auto = MF_STRING | (g_app.permission_mode == PERMISSION_AUTO_RISKY ? MF_CHECKED : 0);
    UINT f_full = MF_STRING | (g_app.permission_mode == PERMISSION_FULL_ACCESS ? MF_CHECKED : 0);
    UINT f_custom = MF_STRING | (g_app.permission_mode == PERMISSION_CUSTOM_CONFIG ? MF_CHECKED : 0);
    AppendMenuW(menu, f_ask, IDM_PERM_ASK, L"Ask for permission");
    AppendMenuW(menu, f_auto, IDM_PERM_AUTO, L"Auto-confirm (ask only for risky commands)");
    AppendMenuW(menu, f_full, IDM_PERM_FULL, L"Full access");
    AppendMenuW(menu, f_custom, IDM_PERM_CUSTOM, L"Custom (config.toml)");
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                              r.left, r.top, 0, g_app.main, NULL);
    DestroyMenu(menu);
    switch (cmd) {
    case IDM_PERM_ASK: g_app.permission_mode = PERMISSION_ASK; break;
    case IDM_PERM_AUTO: g_app.permission_mode = PERMISSION_AUTO_RISKY; break;
    case IDM_PERM_FULL: g_app.permission_mode = PERMISSION_FULL_ACCESS; break;
    case IDM_PERM_CUSTOM:
        MessageBoxW(g_app.main,
            L"Custom permissions from config.toml aren't implemented yet "
            L"(there is no config.toml parser in this build). Selecting this "
            L"mode would currently behave exactly like Full access.",
            L"Custom permissions", MB_OK | MB_ICONINFORMATION);
        return;
    default:
        return;
    }
    SetWindowTextW(g_app.permission_button, permission_mode_label(g_app.permission_mode));
}

static void update_account_button_label(void) {
    if (g_app.signed_in && g_app.account_email[0]) {
        wchar_t label[300];
        if (g_app.account_plan[0]) {
            _snwprintf(label, 299, L"%s \x00b7 %s", g_app.account_email, g_app.account_plan);
        } else {
            _snwprintf(label, 299, L"%s", g_app.account_email);
        }
        label[299] = 0;
        SetWindowTextW(g_app.account_button, label);
    } else {
        SetWindowTextW(g_app.account_button, L"Not signed in");
    }
}

static void cmd_check_account(void) {
    core_request_async(g_app.main, CORE_RESULT_ACCOUNT_READ,
        make_request_copy("{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"account/read\",\"params\":{}}"));
}

/* Seeds model/reasoning-effort from the user's own real config.toml, if
   they already have one from a real Codex install on this machine --
   see configfile.c in the core. */
static void cmd_check_config(void) {
    core_request_async(g_app.main, CORE_RESULT_CONFIG_READ,
        make_request_copy("{\"jsonrpc\":\"2.0\",\"id\":15,\"method\":\"config/read\",\"params\":{}}"));
}

static void cmd_start_sign_in(void) {
    if (g_app.core_busy) return;
    shell_set_busy(TRUE, L"Starting sign-in...");
    core_request_async(g_app.main, CORE_RESULT_LOGIN_START,
        make_request_copy("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"account/login/start\",\"params\":{}}"));
}

static void cmd_sign_out(void) {
    if (g_app.core_busy) return;
    shell_set_busy(TRUE, L"Signing out...");
    core_request_async(g_app.main, CORE_RESULT_LOGOUT,
        make_request_copy("{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"account/logout\",\"params\":{}}"));
}

static void cmd_show_account_menu(void) {
    RECT r;
    GetWindowRect(g_app.account_button, &r);
    HMENU menu = CreatePopupMenu();
    if (g_app.signed_in) {
        wchar_t label[300];
        _snwprintf(label, 299, L"Signed in: %s", g_app.account_email[0] ? g_app.account_email : L"(unknown)");
        label[299] = 0;
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, label);
    } else {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"Not signed in");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | (g_app.signed_in ? MF_GRAYED : 0), IDM_ACCOUNT_SIGN_IN, L"Sign in...");
    AppendMenuW(menu, MF_STRING, IDM_ACCOUNT_SETTINGS, L"Settings...");
    AppendMenuW(menu, MF_STRING | (g_app.signed_in ? 0 : MF_GRAYED), IDM_ACCOUNT_SIGN_OUT, L"Sign out");
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_NONOTIFY,
                              r.left, r.top, 0, g_app.main, NULL);
    DestroyMenu(menu);
    switch (cmd) {
    case IDM_ACCOUNT_SIGN_IN:
        cmd_start_sign_in();
        break;
    case IDM_ACCOUNT_SETTINGS:
        MessageBoxW(g_app.main,
            L"A graphical config.toml editor isn't implemented yet.",
            L"Settings", MB_OK | MB_ICONINFORMATION);
        break;
    case IDM_ACCOUNT_SIGN_OUT:
        cmd_sign_out();
        break;
    }
}

static void handle_core_result(int kind, char *response) {
    /* A background worker thread can still be mid-request (especially a
       long-running codex/sendMessage stream, which posts one message per
       delta) when the user closes the main window. WM_DESTROY sets this
       before tearing down fonts/RichEdit/etc.; bail out here before
       touching any of those rather than racing the teardown. */
    if (g_app_shutting_down) {
        if (response) LocalFree(response);
        return;
    }
    /* A delta is a mid-stream progress notification, not the end of the
       request -- clearing busy here would re-enable Send/Run/etc. while
       the answer is still arriving. Only the eventual final result (every
       other kind, including CORE_RESULT_SEND_MESSAGE itself) clears it. */
    if (kind != CORE_RESULT_SEND_MESSAGE_DELTA) {
        shell_set_busy(FALSE, L"Ready");
    }
    switch (kind) {
    case CORE_RESULT_HANDSHAKE: {
        BOOL ok = response != NULL && strstr(response, "\"result\"") != NULL;
        shell_set_connected(ok);
        if (g_app.thread_count > 0) {
            transcript_append_result(g_app.threads[g_app.active_thread].transcript, L"Core handshake", response);
        }
        break;
    }
    case CORE_RESULT_RUN_COMMAND: {
        wchar_t *wide = response ? utf8_to_wide_alloc(response) : NULL;
        shell_output_append(wide ? wide : L"No response from local core.");
        if (wide) LocalFree(wide);
        break;
    }
    case CORE_RESULT_DIFF: {
        char *diff = response ? json_get_string_alloc(response, "diff") : NULL;
        wchar_t *wide = diff ? utf8_to_wide_alloc(diff) : NULL;
        shell_changes_set_diff(wide ? wide : L"(no diff available; open and re-save the file once first)");
        if (wide && wide[0] != 0 && g_app.thread_count > 0) {
            int added = 0, removed = 0;
            const wchar_t *p = wide;
            while (*p) {
                if (p[0] == L'+' && p[1] == L' ') added++;
                else if (p[0] == L'-' && p[1] == L' ') removed++;
                while (*p && *p != L'\n') p++;
                if (*p == L'\n') p++;
            }
            const wchar_t *name = wcsrchr(g_app.active_file_path, L'\\');
            name = name ? name + 1 : g_app.active_file_path;
            wchar_t summary[600];
            _snwprintf(summary, 599, L"Changed **%s** (+%d/-%d lines) \x2014 see Inspector > Changes for the full diff.",
                       name, added, removed);
            transcript_append_message(g_app.threads[g_app.active_thread].transcript, L"Codex", summary, FALSE);
        }
        if (wide) LocalFree(wide);
        if (diff) LocalFree(diff);
        break;
    }
    case CORE_RESULT_READ_FILE: {
        char *text = response ? json_get_string_alloc(response, "text") : NULL;
        const wchar_t *name = wcsrchr(g_pending_open_path, L'\\');
        name = name ? name + 1 : g_pending_open_path;
        if (g_app.thread_count > 0) {
            HWND transcript = g_app.threads[g_app.active_thread].transcript;
            if (text) {
                wchar_t *wide = utf8_to_wide_alloc(text);
                transcript_append_message(transcript, name, wide ? wide : L"Unable to decode this file as UTF-8.", FALSE);
                if (wide) LocalFree(wide);
            } else {
                transcript_append_result(transcript, L"File read", response);
            }
        }
        if (text) {
            wcsncpy(g_app.active_file_path, g_pending_open_path, MAX_PATH - 1);
            LocalFree(text);
        }
        break;
    }
    case CORE_RESULT_LOGIN_START: {
        char *verification_url = response ? json_get_string_alloc(response, "verificationUrl") : NULL;
        char *user_code = response ? json_get_string_alloc(response, "userCode") : NULL;
        char *device_auth_id = response ? json_get_string_alloc(response, "deviceAuthId") : NULL;
        int interval = response ? json_get_int_alloc(response, "interval", 5) : 5;
        if (verification_url && user_code && device_auth_id) {
            wchar_t *w_url = utf8_to_wide_alloc(verification_url);
            wchar_t *w_code = utf8_to_wide_alloc(user_code);
            wchar_t *w_device = utf8_to_wide_alloc(device_auth_id);
            if (w_url && w_code && w_device) {
                wcsncpy(g_app.pending_device_auth_id, w_device, 127);
                g_app.pending_device_auth_id[127] = 0;
                wcsncpy(g_app.pending_user_code, w_code, 63);
                g_app.pending_user_code[63] = 0;
                g_app.pending_login_interval = interval;

                wchar_t msg[700];
                _snwprintf(msg, 699,
                    L"1. Open this address (on this or any other device):\r\n   %s\r\n\r\n"
                    L"2. Enter this code:\r\n   %s\r\n\r\n"
                    L"Click OK once you've done this \x2014 Codex XP will then wait "
                    L"(up to ~15 minutes) for the sign-in to be confirmed. You can "
                    L"cancel anytime with Codex > Stop.",
                    w_url, w_code);
                msg[699] = 0;
                MessageBoxW(g_app.main, msg, L"Sign in to ChatGPT", MB_OK | MB_ICONINFORMATION);

                char request[600];
                _snprintf(request, sizeof(request) - 1,
                    "{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"account/login/complete\","
                    "\"params\":{\"deviceAuthId\":\"%s\",\"userCode\":\"%s\",\"interval\":%d}}",
                    device_auth_id, user_code, interval);
                request[sizeof(request) - 1] = 0;
                shell_set_busy(TRUE, L"Waiting for sign-in confirmation...");
                core_request_async_timeout(g_app.main, CORE_RESULT_LOGIN_COMPLETE,
                                            make_request_copy(request), 17 * 60 * 1000);
            }
            if (w_url) LocalFree(w_url);
            if (w_code) LocalFree(w_code);
            if (w_device) LocalFree(w_device);
        } else {
            wchar_t detail[300] = L"";
            if (response) {
                wchar_t *w = utf8_to_wide_alloc(response);
                if (w) {
                    wcsncpy(detail, w, 299);
                    detail[299] = 0;
                    LocalFree(w);
                }
            }
            wchar_t msg[500];
            _snwprintf(msg, 499, L"Could not start sign-in. %s", detail);
            msg[499] = 0;
            MessageBoxW(g_app.main, msg, L"Sign in", MB_OK | MB_ICONERROR);
        }
        if (verification_url) LocalFree(verification_url);
        if (user_code) LocalFree(user_code);
        if (device_auth_id) LocalFree(device_auth_id);
        break;
    }
    case CORE_RESULT_LOGIN_COMPLETE: {
        char *status = response ? json_get_string_alloc(response, "status") : NULL;
        if (status && strcmp(status, "success") == 0) {
            char *email = json_get_string_alloc(response, "email");
            char *plan = json_get_string_alloc(response, "planType");
            g_app.signed_in = TRUE;
            if (email) {
                wchar_t *w = utf8_to_wide_alloc(email);
                if (w) {
                    wcsncpy(g_app.account_email, w, 255);
                    g_app.account_email[255] = 0;
                    LocalFree(w);
                }
            }
            if (plan) {
                wchar_t *w = utf8_to_wide_alloc(plan);
                if (w) {
                    wcsncpy(g_app.account_plan, w, 63);
                    g_app.account_plan[63] = 0;
                    LocalFree(w);
                }
            }
            update_account_button_label();
            wchar_t msg[350];
            _snwprintf(msg, 349, L"Signed in as %s.", g_app.account_email);
            msg[349] = 0;
            MessageBoxW(g_app.main, msg, L"Signed in", MB_OK | MB_ICONINFORMATION);
            if (email) LocalFree(email);
            if (plan) LocalFree(plan);
        } else if (status && strcmp(status, "expired") == 0) {
            MessageBoxW(g_app.main, L"Sign-in expired before it was confirmed. Try again.",
                        L"Sign in", MB_OK | MB_ICONWARNING);
        } else {
            wchar_t detail[300] = L"";
            if (response) {
                wchar_t *w = utf8_to_wide_alloc(response);
                if (w) {
                    wcsncpy(detail, w, 299);
                    detail[299] = 0;
                    LocalFree(w);
                }
            }
            wchar_t msg[500];
            _snwprintf(msg, 499, L"Sign-in failed or was cancelled. %s", detail);
            msg[499] = 0;
            MessageBoxW(g_app.main, msg, L"Sign in", MB_OK | MB_ICONERROR);
        }
        if (status) LocalFree(status);
        break;
    }
    case CORE_RESULT_ACCOUNT_READ: {
        BOOL authenticated = response && strstr(response, "\"authenticated\":true") != NULL;
        g_app.signed_in = authenticated;
        if (authenticated) {
            char *email = json_get_string_alloc(response, "email");
            char *plan = json_get_string_alloc(response, "planType");
            if (email) {
                wchar_t *w = utf8_to_wide_alloc(email);
                if (w) {
                    wcsncpy(g_app.account_email, w, 255);
                    g_app.account_email[255] = 0;
                    LocalFree(w);
                }
                LocalFree(email);
            }
            if (plan) {
                wchar_t *w = utf8_to_wide_alloc(plan);
                if (w) {
                    wcsncpy(g_app.account_plan, w, 63);
                    g_app.account_plan[63] = 0;
                    LocalFree(w);
                }
                LocalFree(plan);
            }
        } else {
            g_app.account_email[0] = 0;
            g_app.account_plan[0] = 0;
        }
        update_account_button_label();
        break;
    }
    case CORE_RESULT_LOGOUT: {
        g_app.signed_in = FALSE;
        g_app.account_email[0] = 0;
        g_app.account_plan[0] = 0;
        update_account_button_label();
        break;
    }
    case CORE_RESULT_CONFIG_READ: {
        char *model = response ? json_get_string_alloc(response, "model") : NULL;
        char *effort = response ? json_get_string_alloc(response, "reasoningEffort") : NULL;
        if (model) {
            wchar_t *w = utf8_to_wide_alloc(model);
            if (w) {
                wcsncpy(g_app.model_name, w, 63);
                g_app.model_name[63] = 0;
                LocalFree(w);
            }
            LocalFree(model);
        }
        if (effort) {
            g_app.reasoning_effort = parse_reasoning_effort_string(effort, g_app.reasoning_effort);
            LocalFree(effort);
        }
        if (model || effort) update_model_button_label();
        break;
    }
    case CORE_RESULT_SEND_MESSAGE_DELTA: {
        if (g_app.streaming_thread_index >= 0 && g_app.streaming_thread_index < g_app.thread_count) {
            HWND transcript = g_app.threads[g_app.streaming_thread_index].transcript;
            wchar_t *wide = response ? utf8_to_wide_alloc(response) : NULL;
            if (wide) {
                transcript_append_stream_delta(transcript, wide, &g_app.send_stream_state);
                LocalFree(wide);
            }
        }
        break;
    }
    case CORE_RESULT_SEND_MESSAGE: {
        if (g_app.streaming_thread_index >= 0 && g_app.streaming_thread_index < g_app.thread_count) {
            HWND transcript = g_app.threads[g_app.streaming_thread_index].transcript;
            char *status = response ? json_get_string_alloc(response, "status") : NULL;
            BOOL success = status && strcmp(status, "success") == 0;
            if (success) {
                /* Whatever streamed live was plain text -- swap it for a
                   properly Markdown-rendered pass of the definitive final
                   answer now that it's fully known. */
                char *text = json_get_string_alloc(response, "text");
                wchar_t *wide = text ? utf8_to_wide_alloc(text) : NULL;
                transcript_end_stream(transcript, &g_app.send_stream_state, wide ? wide : L"(empty response)");
                if (wide) LocalFree(wide);
                if (text) LocalFree(text);
            } else {
                /* No definitive final text on the error path -- leave
                   whatever partial plain text already streamed (if any) in
                   place rather than discarding it, and append the error
                   below it. */
                transcript_end_stream(transcript, &g_app.send_stream_state, NULL);
                char *reason = response ? json_get_string_alloc(response, "reason") : NULL;
                if (reason && strcmp(reason, "not_signed_in") == 0) {
                    transcript_append_message(transcript, L"Codex",
                        L"Not signed in \x2014 use the account button at the bottom of "
                        L"the sidebar to sign in first.", FALSE);
                } else {
                    transcript_append_result(transcript, L"Codex (error)", response);
                }
                if (reason) LocalFree(reason);
            }
            if (status) LocalFree(status);
            g_app.streaming_thread_index = -1;
        }
        break;
    }
    }
    if (response) LocalFree(response);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_app.main = hwnd;
        HDC dc = GetDC(hwnd);
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(hwnd, dc);
        if (dpi <= 0) dpi = 96;
        g_app.dpi_scale = dpi / 96.0;
        const int pt = 8;
        g_app.font_ui = CreateFontW(-MulDiv(pt, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
        g_app.font_ui_bold = CreateFontW(-MulDiv(pt, dpi, 72), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
        g_app.font_code = CreateFontW(-MulDiv(pt, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            FIXED_PITCH | FF_MODERN, L"Courier New");
        transcript_load_richedit();
        shell_create_chrome(hwnd);
        project_tree_init(g_app.tree, on_tree_open_file, on_tree_select_thread, cmd_new_task, on_thread_context_menu);
        g_app.permission_mode = PERMISSION_ASK;
        g_app.reasoning_effort = REASONING_MEDIUM;
        cmd_new_task();
        shell_set_connected(FALSE);
        shell_set_busy(FALSE, L"Ready");
        cmd_check_account();
        cmd_check_config();
        return 0;
    }
    case WM_SIZE:
        shell_layout();
        return 0;
    case WM_NOTIFY: {
        LPNMHDR nmhdr = (LPNMHDR)lp;
        if (nmhdr->hwndFrom == g_app.tab_threads && nmhdr->code == TCN_SELCHANGE) {
            int sel = (int)SendMessageW(g_app.tab_threads, TCM_GETCURSEL, 0, 0);
            switch_to_thread(sel);
            return 0;
        }
        return shell_on_notify(nmhdr);
    }
    case WM_APP_CORE_RESULT:
        handle_core_result((int)wp, (char *)lp);
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == IDC_ACCOUNT_BUTTON) {
            cmd_show_account_menu();
            return 0;
        }
        if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == IDC_PERMISSION_BUTTON) {
            cmd_show_permission_menu();
            return 0;
        }
        if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == IDC_MODEL_BUTTON) {
            cmd_show_model_menu();
            return 0;
        }
        if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) == IDC_SEND_BUTTON) {
            send_composer();
            return 0;
        }
        switch (LOWORD(wp)) {
        case IDM_FILE_NEW_TASK: cmd_new_task(); return 0;
        case IDM_FILE_EXIT: DestroyWindow(hwnd); return 0;
        case IDM_EDIT_UNDO:
        case IDM_EDIT_CUT:
        case IDM_EDIT_COPY:
        case IDM_EDIT_PASTE:
        case IDM_EDIT_SELECT_ALL: cmd_edit_action(LOWORD(wp)); return 0;
        case IDM_VIEW_PROJECTS: shell_toggle_panel(SHELL_PANEL_TREE); return 0;
        case IDM_VIEW_INSPECTOR: shell_toggle_panel(SHELL_PANEL_INSPECTOR); return 0;
        case IDM_VIEW_OUTPUT: shell_toggle_panel(SHELL_PANEL_OUTPUT); return 0;
        case IDM_PROJECT_OPEN_FILE: cmd_open_file_dialog(); return 0;
        case IDM_PROJECT_OPEN_FOLDER: cmd_open_project_folder(); return 0;
        case IDM_CODEX_HANDSHAKE: cmd_handshake(); return 0;
        case IDM_CODEX_RUN_COMMAND: cmd_run_command(); return 0;
        case IDM_CODEX_STOP: cmd_stop(); return 0;
        case IDM_CODEX_DIFF: cmd_diff_active_file(); return 0;
        case IDM_TOOLS_TERMINAL: cmd_focus_output(); return 0;
        case IDM_WINDOW_NEXT_TAB: cmd_switch_tab(1); return 0;
        case IDM_WINDOW_PREV_TAB: cmd_switch_tab(-1); return 0;
        case IDM_HELP_ABOUT: cmd_about(); return 0;
        }
        break;
    case WM_DESTROY:
        /* A background worker thread from a long-running codex/sendMessage
           stream (or any other in-flight core request) may still be alive
           here. Stop it from touching UI state as teardown proceeds (see
           handle_core_result) and terminate its child process so it
           unblocks and exits on its own soon after. */
        g_app_shutting_down = TRUE;
        core_cancel_inflight();
        if (g_app.toolbar_images) ImageList_Destroy(g_app.toolbar_images);
        if (g_app.font_ui) DeleteObject(g_app.font_ui);
        if (g_app.font_ui_bold) DeleteObject(g_app.font_ui_bold);
        if (g_app.font_code) DeleteObject(g_app.font_code);
        transcript_unload_richedit();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show) {
    (void)previous;
    (void)command;
    g_app.instance = instance;
    g_app.streaming_thread_index = -1;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_BAR_CLASSES | ICC_COOL_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"CodexXPMainWindow";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Codex XP",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
        NULL, shell_build_menu(), instance, NULL);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG message;
    while (GetMessageW(&message, NULL, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return (int)message.wParam;
}
