#ifndef CODEXXP_APPSTATE_H
#define CODEXXP_APPSTATE_H

#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <commctrl.h>
#include "transcript.h"

#define MAX_THREADS 32

/* Mirrors real Codex's approval-policy concept (ТЗ.md 8.6): governs whether
   exec.run calls are confirmed before they actually run. Not a per-task
   setting in this build (there is one shared composer-row indicator, since
   there is exactly one local command executor regardless of which task
   tab is active). */
typedef enum PermissionMode {
    PERMISSION_ASK = 0,
    PERMISSION_AUTO_RISKY = 1,
    PERMISSION_FULL_ACCESS = 2,
    PERMISSION_CUSTOM_CONFIG = 3
} PermissionMode;

/* A real, stored, user-editable setting -- not yet consumed by any live
   model/Codex API call (none exist in this build yet), so it has no
   observable effect beyond being remembered and shown, same honest
   scoping as PermissionMode had before Run Command existed to gate.
   These six levels (and no Minimal/Custom) match what the real Codex
   client's own bundled model catalog actually exposes today -- see
   PROGRESS.md's model-catalog research entry. Values are used as an
   offset from IDM_EFFORT_BASE for menu command ids, so don't renumber
   without checking resource_ids.h. */
typedef enum ReasoningEffort {
    REASONING_LOW = 0,
    REASONING_MEDIUM = 1,
    REASONING_HIGH = 2,
    REASONING_XHIGH = 3,
    REASONING_MAX = 4,
    REASONING_ULTRA = 5
} ReasoningEffort;

typedef struct ThreadTab {
    wchar_t title[64];
    HWND transcript;
    HWND composer;
    HWND send_button;
    HTREEITEM tree_item;
    HTREEITEM pinned_tree_item;
    BOOL pinned;
    BOOL used;
} ThreadTab;

typedef struct AppState {
    HINSTANCE instance;
    HWND main;
    HWND rebar;
    HWND toolbar;
    HWND statusbar;
    HWND tree;
    HWND tab_threads;
    HWND tab_inspector;
    HWND tab_output;
    HWND list_changes;
    HWND list_agents;
    HWND list_tools;
    HWND output_edit;
    HWND account_button;
    HWND permission_button;
    HWND model_button;

    HFONT font_ui;
    HFONT font_ui_bold;
    HFONT font_code;
    HIMAGELIST toolbar_images;

    double dpi_scale;

    HTREEITEM tree_root_projects;
    HTREEITEM tree_root_threads;
    HTREEITEM tree_root_pinned;
    HTREEITEM tree_item_new_task;
    HTREEITEM tree_item_pull_requests;
    HTREEITEM tree_item_sites;
    HTREEITEM tree_item_scheduled;
    HTREEITEM tree_item_plugins;
    HTREEITEM tree_item_skills;
    HTREEITEM tree_project_item;
    wchar_t project_root[MAX_PATH];
    wchar_t active_file_path[MAX_PATH];

    ThreadTab threads[MAX_THREADS];
    int thread_count;
    int active_thread;

    BOOL show_tree;
    BOOL show_inspector;
    BOOL show_output;
    int split_left_w;
    int split_right_w;
    int split_bottom_h;

    BOOL core_busy;
    BOOL core_connected;
    int inflight_kind;

    PermissionMode permission_mode;
    wchar_t model_name[64];
    ReasoningEffort reasoning_effort;

    /* Real ChatGPT sign-in state (device-code flow; see auth.c in the core
       and docs/xp-compatibility.md). signed_in/account_email/account_plan
       reflect what account/read last reported, not a guess. Between
       account/login/start and account/login/complete, the GUI round-trips
       these identifiers back to the core (see corebridge.h). */
    BOOL signed_in;
    wchar_t account_email[256];
    wchar_t account_plan[64];
    wchar_t pending_device_auth_id[128];
    wchar_t pending_user_code[64];
    int pending_login_interval;

    /* Which thread tab a live codex/sendMessage stream is targeting -- not
       necessarily g_app.active_thread, since the user can switch tabs while
       a long answer is still streaming in. -1 when no stream is in flight.
       Only one core request runs at a time (core_busy gates new ones), so a
       single slot is enough. */
    int streaming_thread_index;
    TranscriptStreamState send_stream_state;
} AppState;

extern AppState g_app;

int app_scale(int px);

#endif
