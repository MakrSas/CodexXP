#ifndef CODEXXP_RESOURCE_IDS_H
#define CODEXXP_RESOURCE_IDS_H

/* Fixed shell chrome controls. */
#define IDC_REBAR              1101
#define IDC_TOOLBAR            1102
#define IDC_STATUSBAR          1103
#define IDC_TREE_NAV           1104
#define IDC_TAB_THREADS        1105
#define IDC_TAB_INSPECTOR      1106
#define IDC_TAB_OUTPUT         1107
#define IDC_SPLIT_LEFT         1108
#define IDC_SPLIT_RIGHT        1109
#define IDC_SPLIT_BOTTOM       1110
#define IDC_LIST_CHANGES       1111
#define IDC_LIST_AGENTS        1112
#define IDC_LIST_TOOLS         1114
#define IDC_OUTPUT_EDIT        1115
#define IDC_SEND_BUTTON        1116
#define IDC_ACCOUNT_BUTTON     1117
#define IDC_PERMISSION_BUTTON  1118
#define IDC_MODEL_BUTTON       1119

/* Menu / toolbar command ids. Toolbar buttons reuse the matching menu id so
   a single WM_COMMAND switch handles both entry points. */
#define IDM_FILE_NEW_TASK        40001
#define IDM_FILE_EXIT            40002

#define IDM_EDIT_UNDO            40010
#define IDM_EDIT_CUT             40011
#define IDM_EDIT_COPY            40012
#define IDM_EDIT_PASTE           40013
#define IDM_EDIT_SELECT_ALL      40014

#define IDM_VIEW_PROJECTS        40020
#define IDM_VIEW_INSPECTOR       40021
#define IDM_VIEW_OUTPUT          40022

#define IDM_PROJECT_OPEN_FILE    40030
#define IDM_PROJECT_OPEN_FOLDER  40031

#define IDM_CODEX_HANDSHAKE      40040
#define IDM_CODEX_RUN_COMMAND    40041
#define IDM_CODEX_STOP           40042
#define IDM_CODEX_DIFF           40043

#define IDM_TOOLS_TERMINAL       40050
#define IDM_TOOLS_SAVE           40051

#define IDM_WINDOW_NEXT_TAB      40060
#define IDM_WINDOW_PREV_TAB      40061

#define IDM_HELP_ABOUT           40070

#define IDM_ACCOUNT_SIGN_IN      40080
#define IDM_ACCOUNT_SETTINGS     40081
#define IDM_ACCOUNT_SIGN_OUT     40082

#define IDM_PERM_ASK             40090
#define IDM_PERM_AUTO            40091
#define IDM_PERM_FULL            40092
#define IDM_PERM_CUSTOM          40093

/* Model submenu: one id per bundled catalog entry (see MODEL_CATALOG in
   main.c), plus a fallback free-text entry. Effort submenu: one id per
   ReasoningEffort value, offset from IDM_EFFORT_BASE -- do not renumber
   ReasoningEffort without checking this stays within the reserved block. */
#define IDM_MODEL_CATALOG_BASE   40100 /* .. 40100+31 */
#define IDM_MODEL_OTHER          40140
#define IDM_EFFORT_BASE          40150 /* .. 40150+15 */

/* Toolbar-only aliases: kept distinct from the menu ids they mirror so the
   toolbar can be built as a flat command table. */
#define IDT_NEW      IDM_FILE_NEW_TASK
#define IDT_OPEN     IDM_PROJECT_OPEN_FILE
#define IDT_SAVE     IDM_TOOLS_SAVE
#define IDT_RUN      IDM_CODEX_RUN_COMMAND
#define IDT_STOP     IDM_CODEX_STOP
#define IDT_DIFF     IDM_CODEX_DIFF
#define IDT_TERMINAL IDM_TOOLS_TERMINAL

/* Generic single-line text-prompt dialog, reused for "Run Command..." and
   "Set model...". */
#define IDD_RUN_COMMAND       500
#define IDC_RUN_COMMAND_EDIT  501
#define IDC_RUN_COMMAND_LABEL 504

/* Tasks/Pinned tree item right-click popup. */
#define IDM_THREAD_TOGGLE_PIN 502

/* Posted from the async core worker thread back to the main window.
   wParam = CoreResultKind, lParam = LocalAlloc'd UTF-8 response (or 0). */
#define WM_APP_CORE_RESULT (WM_APP + 1)

enum CoreResultKind {
    CORE_RESULT_HANDSHAKE = 1,
    CORE_RESULT_RUN_COMMAND = 2,
    CORE_RESULT_DIFF = 3,
    CORE_RESULT_READ_FILE = 4,
    CORE_RESULT_LOGIN_START = 5,
    CORE_RESULT_LOGIN_COMPLETE = 6,
    CORE_RESULT_ACCOUNT_READ = 7,
    CORE_RESULT_LOGOUT = 8,
    CORE_RESULT_CONFIG_READ = 9,
    CORE_RESULT_SEND_MESSAGE = 10,
    /* Posted zero or more times before CORE_RESULT_SEND_MESSAGE, once per
       real codex/messageDelta notification line the core process writes as
       it parses the live SSE response. lParam is a LocalAlloc'd UTF-8 delta
       fragment (not the full response) -- see core_capture_thread. */
    CORE_RESULT_SEND_MESSAGE_DELTA = 11
};

#endif
