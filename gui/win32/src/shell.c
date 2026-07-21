#include "shell.h"
#include "appstate.h"
#include "resource_ids.h"
#include "icons.h"
#include "splitter.h"
#include "project_tree.h"
#include <richedit.h>
#include <wchar.h>

#define MIN_TREE_W 120
#define MAX_TREE_W 420
#define MIN_INSPECTOR_W 140
#define MAX_INSPECTOR_W 420
#define MIN_OUTPUT_H 60
#define MAX_OUTPUT_H 400
#define MIN_CENTER 120

/* ---------------------------------------------------------------------- */
/* Menu                                                                    */
/* ---------------------------------------------------------------------- */

HMENU shell_build_menu(void) {
    HMENU menu = CreateMenu();

    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_FILE_NEW_TASK, L"New Task\tCtrl+N");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, IDM_FILE_EXIT, L"Exit");

    HMENU edit = CreatePopupMenu();
    AppendMenuW(edit, MF_STRING, IDM_EDIT_UNDO, L"Undo\tCtrl+Z");
    AppendMenuW(edit, MF_SEPARATOR, 0, NULL);
    AppendMenuW(edit, MF_STRING, IDM_EDIT_CUT, L"Cut\tCtrl+X");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_COPY, L"Copy\tCtrl+C");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_PASTE, L"Paste\tCtrl+V");
    AppendMenuW(edit, MF_SEPARATOR, 0, NULL);
    AppendMenuW(edit, MF_STRING, IDM_EDIT_SELECT_ALL, L"Select All\tCtrl+A");

    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_STRING | MF_CHECKED, IDM_VIEW_PROJECTS, L"Navigation Panel");
    AppendMenuW(view, MF_STRING | MF_CHECKED, IDM_VIEW_INSPECTOR, L"Inspector Panel");
    AppendMenuW(view, MF_STRING | MF_CHECKED, IDM_VIEW_OUTPUT, L"Output Panel");

    HMENU project = CreatePopupMenu();
    AppendMenuW(project, MF_STRING, IDM_PROJECT_OPEN_FILE, L"Open File...");
    AppendMenuW(project, MF_STRING, IDM_PROJECT_OPEN_FOLDER, L"Open Project Folder...");

    HMENU codex = CreatePopupMenu();
    AppendMenuW(codex, MF_STRING, IDM_CODEX_HANDSHAKE, L"Core Handshake");
    AppendMenuW(codex, MF_STRING, IDM_CODEX_RUN_COMMAND, L"Run Command...");
    AppendMenuW(codex, MF_STRING | MF_GRAYED, IDM_CODEX_STOP, L"Stop");
    AppendMenuW(codex, MF_STRING, IDM_CODEX_DIFF, L"Diff Active File");

    HMENU tools = CreatePopupMenu();
    AppendMenuW(tools, MF_STRING, IDM_TOOLS_TERMINAL, L"Focus Output Panel");

    HMENU window = CreatePopupMenu();
    AppendMenuW(window, MF_STRING, IDM_WINDOW_NEXT_TAB, L"Next Tab\tCtrl+Tab");
    AppendMenuW(window, MF_STRING, IDM_WINDOW_PREV_TAB, L"Previous Tab\tCtrl+Shift+Tab");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, IDM_HELP_ABOUT, L"About Codex XP...");

    AppendMenuW(menu, MF_POPUP, (UINT_PTR)file, L"File");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)edit, L"Edit");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)view, L"View");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)project, L"Project");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)codex, L"Codex");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)tools, L"Tools");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)window, L"Window");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)help, L"Help");
    return menu;
}

/* ---------------------------------------------------------------------- */
/* Chrome creation                                                         */
/* ---------------------------------------------------------------------- */

static void set_button(TBBUTTON *b, int bitmap, int command, BYTE state, BYTE style) {
    ZeroMemory(b, sizeof(TBBUTTON));
    b->iBitmap = bitmap;
    b->idCommand = command;
    b->fsState = state;
    b->fsStyle = style;
}

static void create_toolbar_and_rebar(HWND main_hwnd) {
    g_app.rebar = CreateWindowExW(WS_EX_TOOLWINDOW, REBARCLASSNAMEW, NULL,
        WS_CHILD | WS_VISIBLE | WS_BORDER | CCS_NODIVIDER | RBS_VARHEIGHT | RBS_BANDBORDERS,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_REBAR, g_app.instance, NULL);

    g_app.toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
        WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_NORESIZE | CCS_NOPARENTALIGN,
        0, 0, 0, 0, g_app.rebar, (HMENU)(INT_PTR)IDC_TOOLBAR, g_app.instance, NULL);
    SendMessageW(g_app.toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    g_app.toolbar_images = icons_build_toolbar_imagelist();
    SendMessageW(g_app.toolbar, TB_SETIMAGELIST, 0, (LPARAM)g_app.toolbar_images);

    TBBUTTON buttons[9];
    set_button(&buttons[0], GLYPH_NEW, IDT_NEW, TBSTATE_ENABLED, BTNS_BUTTON);
    set_button(&buttons[1], GLYPH_OPEN, IDT_OPEN, TBSTATE_ENABLED, BTNS_BUTTON);
    set_button(&buttons[2], GLYPH_SAVE, IDT_SAVE, 0, BTNS_BUTTON);
    set_button(&buttons[3], 0, 0, TBSTATE_ENABLED, BTNS_SEP);
    set_button(&buttons[4], GLYPH_RUN, IDT_RUN, TBSTATE_ENABLED, BTNS_BUTTON);
    set_button(&buttons[5], GLYPH_STOP, IDT_STOP, 0, BTNS_BUTTON);
    set_button(&buttons[6], 0, 0, TBSTATE_ENABLED, BTNS_SEP);
    set_button(&buttons[7], GLYPH_DIFF, IDT_DIFF, TBSTATE_ENABLED, BTNS_BUTTON);
    set_button(&buttons[8], GLYPH_TERMINAL, IDT_TERMINAL, TBSTATE_ENABLED, BTNS_BUTTON);
    SendMessageW(g_app.toolbar, TB_ADDBUTTONSW, 9, (LPARAM)buttons);
    SendMessageW(g_app.toolbar, TB_AUTOSIZE, 0, 0);

    DWORD size = (DWORD)SendMessageW(g_app.toolbar, TB_GETBUTTONSIZE, 0, 0);
    int toolbar_h = HIWORD(size);

    REBARBANDINFOW band;
    ZeroMemory(&band, sizeof(band));
    band.cbSize = sizeof(band);
    band.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE;
    band.fStyle = RBBS_CHILDEDGE | RBBS_GRIPPERALWAYS;
    band.hwndChild = g_app.toolbar;
    band.cyMinChild = toolbar_h + app_scale(4);
    band.cxMinChild = 0;
    band.cx = app_scale(600);
    SendMessageW(g_app.rebar, RB_INSERTBANDW, (WPARAM)-1, (LPARAM)&band);
}

static void create_statusbar(HWND main_hwnd) {
    g_app.statusbar = CreateWindowExW(0, STATUSCLASSNAMEW, NULL,
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_STATUSBAR, g_app.instance, NULL);
    SendMessageW(g_app.statusbar, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
}

static HWND create_list(HWND parent, DWORD extra_style) {
    HWND list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, NULL,
        WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | extra_style,
        0, 0, 0, 0, parent, NULL, g_app.instance, NULL);
    SendMessageW(list, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT);
    return list;
}

static void add_report_column(HWND list, int index, const wchar_t *text, int width) {
    LVCOLUMNW col;
    ZeroMemory(&col, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = (LPWSTR)text;
    col.cx = width;
    ListView_InsertColumn(list, index, &col);
}

void shell_create_chrome(HWND main_hwnd) {
    splitter_register_class(g_app.instance);
    create_toolbar_and_rebar(main_hwnd);
    create_statusbar(main_hwnd);

    g_app.tree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, NULL,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASLINES | TVS_HASBUTTONS |
        TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_TREE_NAV, g_app.instance, NULL);
    SendMessageW(g_app.tree, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);

    g_app.account_button = CreateWindowExW(0, L"BUTTON", L"Not signed in",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_LEFT | BS_VCENTER,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_ACCOUNT_BUTTON, g_app.instance, NULL);
    SendMessageW(g_app.account_button, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);

    g_app.tab_threads = CreateWindowExW(0, WC_TABCONTROLW, NULL,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_MULTILINE,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_TAB_THREADS, g_app.instance, NULL);
    SendMessageW(g_app.tab_threads, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);

    g_app.tab_inspector = CreateWindowExW(0, WC_TABCONTROLW, NULL,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_MULTILINE,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_TAB_INSPECTOR, g_app.instance, NULL);
    SendMessageW(g_app.tab_inspector, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    {
        TCITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = TCIF_TEXT;
        item.pszText = L"Changes";
        TabCtrl_InsertItem(g_app.tab_inspector, 0, &item);
        item.pszText = L"Agents";
        TabCtrl_InsertItem(g_app.tab_inspector, 1, &item);
        item.pszText = L"Tools";
        TabCtrl_InsertItem(g_app.tab_inspector, 2, &item);
    }

    g_app.list_changes = create_list(main_hwnd, 0);
    add_report_column(g_app.list_changes, 0, L"Change", app_scale(400));
    g_app.list_agents = create_list(main_hwnd, 0);
    add_report_column(g_app.list_agents, 0, L"Agent", app_scale(400));
    g_app.list_tools = create_list(main_hwnd, 0);
    add_report_column(g_app.list_tools, 0, L"Tool", app_scale(400));

    {
        wchar_t *placeholder = L"(none \x2014 not implemented yet)";
        LVITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = LVIF_TEXT;
        item.pszText = placeholder;
        ListView_InsertItem(g_app.list_agents, &item);
        ListView_InsertItem(g_app.list_tools, &item);
    }

    /* Permission mode isn't a separate Inspector tab in real Codex — it's a
       clickable indicator in the composer row (see shell_layout). One
       shared control is enough since the policy applies to the single
       local command executor, not per task tab. */
    g_app.permission_button = CreateWindowExW(0, L"BUTTON", L"Ask permission",
        WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON | BS_LEFT,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_PERMISSION_BUTTON, g_app.instance, NULL);
    SendMessageW(g_app.permission_button, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);

    /* Same story as the permission button: real Codex shows model/reasoning
       as one clickable indicator in the composer row, not a separate
       settings tab. */
    g_app.model_button = CreateWindowExW(0, L"BUTTON", L"(default model) \x00b7 Medium",
        WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON | BS_LEFT,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_MODEL_BUTTON, g_app.instance, NULL);
    SendMessageW(g_app.model_button, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);

    g_app.tab_output = CreateWindowExW(0, WC_TABCONTROLW, NULL,
        WS_CHILD | WS_TABSTOP | TCS_MULTILINE,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_TAB_OUTPUT, g_app.instance, NULL);
    SendMessageW(g_app.tab_output, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
    {
        TCITEMW item;
        ZeroMemory(&item, sizeof(item));
        item.mask = TCIF_TEXT;
        item.pszText = L"Output";
        TabCtrl_InsertItem(g_app.tab_output, 0, &item);
    }
    g_app.output_edit = CreateWindowExW(0, L"RichEdit20W", L"",
        WS_CHILD | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
        0, 0, 0, 0, main_hwnd, (HMENU)(INT_PTR)IDC_OUTPUT_EDIT, g_app.instance, NULL);
    SendMessageW(g_app.output_edit, WM_SETFONT, (WPARAM)g_app.font_code, TRUE);
    SendMessageW(g_app.output_edit, EM_SETBKGNDCOLOR, FALSE, (LPARAM)GetSysColor(COLOR_WINDOW));

    g_app.split_left_w = app_scale(190);
    g_app.split_right_w = app_scale(220);
    g_app.split_bottom_h = app_scale(140);
    g_app.show_tree = TRUE;
    g_app.show_inspector = TRUE;
    g_app.show_output = TRUE;

    HWND split_left = splitter_create(main_hwnd, TRUE, &g_app.split_left_w,
        app_scale(MIN_TREE_W), app_scale(MAX_TREE_W), shell_layout);
    HWND split_right = splitter_create(main_hwnd, TRUE, &g_app.split_right_w,
        app_scale(MIN_INSPECTOR_W), app_scale(MAX_INSPECTOR_W), shell_layout);
    HWND split_bottom = splitter_create(main_hwnd, FALSE, &g_app.split_bottom_h,
        app_scale(MIN_OUTPUT_H), app_scale(MAX_OUTPUT_H), shell_layout);
    SetWindowLongPtrW(split_left, GWLP_ID, IDC_SPLIT_LEFT);
    SetWindowLongPtrW(split_right, GWLP_ID, IDC_SPLIT_RIGHT);
    SetWindowLongPtrW(split_bottom, GWLP_ID, IDC_SPLIT_BOTTOM);
}

/* ---------------------------------------------------------------------- */
/* Layout                                                                  */
/* ---------------------------------------------------------------------- */

static RECT position_tab(HWND tab, int x, int y, int w, int h, BOOL visible) {
    ShowWindow(tab, visible ? SW_SHOW : SW_HIDE);
    RECT area = {x, y, x, y};
    if (!visible || w <= 0 || h <= 0) return area;
    MoveWindow(tab, x, y, w, h, TRUE);
    RECT inner = {0, 0, w, h};
    TabCtrl_AdjustRect(tab, FALSE, &inner);
    area.left = x + inner.left;
    area.top = y + inner.top;
    area.right = x + inner.right;
    area.bottom = y + inner.bottom;
    return area;
}

void shell_layout(void) {
    if (!g_app.main) return;
    RECT client;
    GetClientRect(g_app.main, &client);
    int width = client.right;
    int height = client.bottom;

    MoveWindow(g_app.rebar, 0, 0, width, app_scale(200), TRUE);
    RECT rebar_rect;
    GetWindowRect(g_app.rebar, &rebar_rect);
    int rebar_h = rebar_rect.bottom - rebar_rect.top;
    MoveWindow(g_app.rebar, 0, 0, width, rebar_h, TRUE);

    SendMessageW(g_app.statusbar, WM_SIZE, 0, 0);
    RECT status_rect;
    GetClientRect(g_app.statusbar, &status_rect);
    int status_h = status_rect.bottom;
    {
        int part_w = width / 6;
        int parts[6];
        for (int i = 0; i < 5; i++) parts[i] = part_w * (i + 1);
        parts[5] = -1;
        SendMessageW(g_app.statusbar, SB_SETPARTS, 6, (LPARAM)parts);
    }

    int top = rebar_h;
    int bottom = height - status_h;
    int avail_h = bottom - top;
    if (avail_h < 0) avail_h = 0;

    int st = SPLITTER_THICKNESS;
    int tree_w = g_app.show_tree ? g_app.split_left_w : 0;
    int insp_w = g_app.show_inspector ? g_app.split_right_w : 0;

    /* If the tree + inspector + minimum center width don't fit the current
       window width, shrink the inspector first and then the tree down to
       their floors, rather than only widening the center afterwards — that
       used to leave the inspector's own rect (computed separately below
       from split_right_w) overlapping the widened center block on narrow
       windows. */
    int reserved = (g_app.show_tree ? tree_w + st : 0) + (g_app.show_inspector ? insp_w + st : 0);
    int overflow = reserved + app_scale(MIN_CENTER) - width;
    if (overflow > 0 && g_app.show_inspector) {
        int floor = app_scale(MIN_INSPECTOR_W);
        int shrink = overflow < (insp_w - floor) ? overflow : (insp_w - floor);
        if (shrink > 0) { insp_w -= shrink; overflow -= shrink; }
    }
    if (overflow > 0 && g_app.show_tree) {
        int floor = app_scale(MIN_TREE_W);
        int shrink = overflow < (tree_w - floor) ? overflow : (tree_w - floor);
        if (shrink > 0) { tree_w -= shrink; overflow -= shrink; }
    }

    int center_left = g_app.show_tree ? tree_w + st : 0;
    int center_right = g_app.show_inspector ? width - insp_w - st : width;
    if (center_right < center_left) center_right = center_left;
    int center_w = center_right - center_left;

    int account_h = app_scale(24);
    ShowWindow(g_app.tree, g_app.show_tree ? SW_SHOW : SW_HIDE);
    ShowWindow(g_app.account_button, g_app.show_tree ? SW_SHOW : SW_HIDE);
    if (g_app.show_tree) {
        int tree_h = avail_h - account_h;
        if (tree_h < 0) tree_h = 0;
        MoveWindow(g_app.tree, 0, top, tree_w, tree_h, TRUE);
        MoveWindow(g_app.account_button, 0, top + tree_h, tree_w, account_h, TRUE);
    }
    HWND split_left = GetDlgItem(g_app.main, IDC_SPLIT_LEFT);
    ShowWindow(split_left, g_app.show_tree ? SW_SHOW : SW_HIDE);
    if (g_app.show_tree) MoveWindow(split_left, tree_w, top, st, avail_h, TRUE);

    ShowWindow(g_app.tab_inspector, g_app.show_inspector ? SW_SHOW : SW_HIDE);
    HWND split_right = GetDlgItem(g_app.main, IDC_SPLIT_RIGHT);
    ShowWindow(split_right, g_app.show_inspector ? SW_SHOW : SW_HIDE);
    if (g_app.show_inspector) {
        MoveWindow(split_right, width - insp_w - st, top, st, avail_h, TRUE);
        RECT ia = position_tab(g_app.tab_inspector, width - insp_w, top, insp_w, avail_h, TRUE);
        int iw = ia.right - ia.left, ih = ia.bottom - ia.top;
        int sel = (int)SendMessageW(g_app.tab_inspector, TCM_GETCURSEL, 0, 0);
        HWND lists[3] = {g_app.list_changes, g_app.list_agents, g_app.list_tools};
        for (int i = 0; i < 3; i++) {
            if (i == sel) MoveWindow(lists[i], ia.left, ia.top, iw, ih, TRUE);
            ShowWindow(lists[i], i == sel ? SW_SHOW : SW_HIDE);
        }
    } else {
        HWND lists[3] = {g_app.list_changes, g_app.list_agents, g_app.list_tools};
        for (int i = 0; i < 3; i++) ShowWindow(lists[i], SW_HIDE);
    }

    int output_h = g_app.show_output ? g_app.split_bottom_h : 0;
    int content_bottom = g_app.show_output ? (bottom - output_h - st) : bottom;
    if (content_bottom - top < app_scale(MIN_CENTER)) content_bottom = top + app_scale(MIN_CENTER);
    int center_top_h = content_bottom - top;

    RECT ta = position_tab(g_app.tab_threads, center_left, top, center_w, center_top_h, TRUE);
    int aw = ta.right - ta.left, ah = ta.bottom - ta.top;
    if (g_app.thread_count > 0 && g_app.active_thread >= 0) {
        ThreadTab *t = &g_app.threads[g_app.active_thread];
        int composer_h = app_scale(90);
        int send_w = app_scale(80);
        int gap = app_scale(6);
        int perm_h = app_scale(22);
        int perm_w = app_scale(150);
        int model_w = app_scale(200);
        int transcript_h = ah - composer_h - gap - perm_h - gap;
        if (transcript_h < 0) transcript_h = 0;
        MoveWindow(t->transcript, ta.left, ta.top, aw, transcript_h, TRUE);
        int perm_y = ta.top + transcript_h + gap;
        ShowWindow(g_app.permission_button, SW_SHOW);
        MoveWindow(g_app.permission_button, ta.left, perm_y, perm_w, perm_h, TRUE);
        ShowWindow(g_app.model_button, SW_SHOW);
        MoveWindow(g_app.model_button, ta.left + perm_w + gap, perm_y, model_w, perm_h, TRUE);
        int composer_y = perm_y + perm_h + gap;
        MoveWindow(t->composer, ta.left, composer_y, aw - send_w - gap, composer_h, TRUE);
        MoveWindow(t->send_button, ta.left + aw - send_w, composer_y + composer_h - app_scale(28),
                   send_w, app_scale(28), TRUE);
    } else {
        ShowWindow(g_app.permission_button, SW_HIDE);
        ShowWindow(g_app.model_button, SW_HIDE);
    }

    HWND split_bottom = GetDlgItem(g_app.main, IDC_SPLIT_BOTTOM);
    ShowWindow(split_bottom, g_app.show_output ? SW_SHOW : SW_HIDE);
    if (g_app.show_output) {
        MoveWindow(split_bottom, center_left, content_bottom, center_w, st, TRUE);
        RECT oa = position_tab(g_app.tab_output, center_left, content_bottom + st, center_w, output_h, TRUE);
        MoveWindow(g_app.output_edit, oa.left, oa.top, oa.right - oa.left, oa.bottom - oa.top, TRUE);
        ShowWindow(g_app.output_edit, SW_SHOW);
    } else {
        ShowWindow(g_app.tab_output, SW_HIDE);
        ShowWindow(g_app.output_edit, SW_HIDE);
    }
}

/* ---------------------------------------------------------------------- */
/* Panel toggles + status                                                  */
/* ---------------------------------------------------------------------- */

void shell_toggle_panel(int which) {
    BOOL *flag = NULL;
    UINT menu_id = 0;
    switch (which) {
    case SHELL_PANEL_TREE: flag = &g_app.show_tree; menu_id = IDM_VIEW_PROJECTS; break;
    case SHELL_PANEL_INSPECTOR: flag = &g_app.show_inspector; menu_id = IDM_VIEW_INSPECTOR; break;
    case SHELL_PANEL_OUTPUT: flag = &g_app.show_output; menu_id = IDM_VIEW_OUTPUT; break;
    default: return;
    }
    *flag = !*flag;
    HMENU menu = GetMenu(g_app.main);
    CheckMenuItem(menu, menu_id, MF_BYCOMMAND | (*flag ? MF_CHECKED : MF_UNCHECKED));
    shell_layout();
}

void shell_set_connected(BOOL connected) {
    g_app.core_connected = connected;
    SendMessageW(g_app.statusbar, SB_SETTEXTW, 0,
        (LPARAM)(connected ? L"Connected" : L"Disconnected"));
}

void shell_set_busy(BOOL busy, const wchar_t *state_text) {
    g_app.core_busy = busy;
    SendMessageW(g_app.statusbar, SB_SETTEXTW, 5, (LPARAM)(state_text ? state_text : (busy ? L"Busy" : L"Ready")));
    SendMessageW(g_app.toolbar, TB_ENABLEBUTTON, IDT_RUN, MAKELPARAM(!busy, 0));
    SendMessageW(g_app.toolbar, TB_ENABLEBUTTON, IDT_DIFF, MAKELPARAM(!busy, 0));
    SendMessageW(g_app.toolbar, TB_ENABLEBUTTON, IDT_STOP, MAKELPARAM(busy, 0));
    EnableMenuItem(GetMenu(g_app.main), IDM_CODEX_RUN_COMMAND, busy ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(GetMenu(g_app.main), IDM_CODEX_HANDSHAKE, busy ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(GetMenu(g_app.main), IDM_CODEX_DIFF, busy ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(GetMenu(g_app.main), IDM_CODEX_STOP, busy ? MF_ENABLED : MF_GRAYED);
}

void shell_output_append(const wchar_t *text) {
    LONG start = GetWindowTextLengthW(g_app.output_edit);
    SendMessageW(g_app.output_edit, EM_SETSEL, start, start);
    SendMessageW(g_app.output_edit, EM_REPLACESEL, FALSE, (LPARAM)text);
    SendMessageW(g_app.output_edit, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
    SendMessageW(g_app.output_edit, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(g_app.output_edit, EM_SCROLLCARET, 0, 0);
}

void shell_changes_set_diff(const wchar_t *diff_text) {
    ListView_DeleteAllItems(g_app.list_changes);
    if (!diff_text) return;
    const wchar_t *p = diff_text;
    int index = 0;
    while (*p) {
        const wchar_t *end = p;
        while (*end && *end != L'\n' && *end != L'\r') end++;
        size_t n = (size_t)(end - p);
        if (n > 0) {
            wchar_t *line = (wchar_t *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, (n + 1) * sizeof(wchar_t));
            if (line) {
                CopyMemory(line, p, n * sizeof(wchar_t));
                LVITEMW item;
                ZeroMemory(&item, sizeof(item));
                item.mask = LVIF_TEXT;
                item.iItem = index++;
                item.pszText = line;
                ListView_InsertItem(g_app.list_changes, &item);
                LocalFree(line);
            }
        }
        while (*end == L'\n' || *end == L'\r') end++;
        p = end;
    }
}

/* ---------------------------------------------------------------------- */
/* Generic single-line text-prompt dialog (Run Command, Set Model, ...)    */
/* ---------------------------------------------------------------------- */

static wchar_t g_text_prompt_result[1024];
static BOOL g_text_prompt_ok;
static const wchar_t *g_text_prompt_title;
static const wchar_t *g_text_prompt_label;
static const wchar_t *g_text_prompt_initial;

static INT_PTR CALLBACK text_prompt_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        if (g_text_prompt_title) SetWindowTextW(dlg, g_text_prompt_title);
        if (g_text_prompt_label) SetDlgItemTextW(dlg, IDC_RUN_COMMAND_LABEL, g_text_prompt_label);
        if (g_text_prompt_initial) SetDlgItemTextW(dlg, IDC_RUN_COMMAND_EDIT, g_text_prompt_initial);
        SendDlgItemMessageW(dlg, IDC_RUN_COMMAND_EDIT, WM_SETFONT, (WPARAM)g_app.font_ui, TRUE);
        SetFocus(GetDlgItem(dlg, IDC_RUN_COMMAND_EDIT));
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            GetDlgItemTextW(dlg, IDC_RUN_COMMAND_EDIT, g_text_prompt_result, 1024);
            g_text_prompt_ok = TRUE;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            g_text_prompt_ok = FALSE;
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

wchar_t *shell_prompt_text(HWND owner, const wchar_t *dialog_title, const wchar_t *label,
                           const wchar_t *initial_value) {
    g_text_prompt_ok = FALSE;
    g_text_prompt_result[0] = 0;
    g_text_prompt_title = dialog_title;
    g_text_prompt_label = label;
    g_text_prompt_initial = initial_value;
    DialogBoxParamW(g_app.instance, MAKEINTRESOURCEW(IDD_RUN_COMMAND), owner, text_prompt_proc, 0);
    if (!g_text_prompt_ok) return NULL;
    size_t n = wcslen(g_text_prompt_result);
    wchar_t *out = (wchar_t *)LocalAlloc(LMEM_FIXED, (n + 1) * sizeof(wchar_t));
    if (out) wcscpy(out, g_text_prompt_result);
    return out;
}

wchar_t *shell_prompt_run_command(HWND owner) {
    wchar_t *result = shell_prompt_text(owner, L"Run Command",
        L"Command line (passed to cmd.exe):", NULL);
    if (result && result[0] == 0) {
        LocalFree(result);
        return NULL;
    }
    return result;
}

/* ---------------------------------------------------------------------- */
/* Notifications                                                           */
/* ---------------------------------------------------------------------- */

static const wchar_t *tooltip_for(UINT id) {
    switch (id) {
    case IDT_NEW: return L"New Task";
    case IDT_OPEN: return L"Open File";
    case IDT_SAVE: return L"Save (requires the file editor tab, not yet implemented)";
    case IDT_RUN: return L"Run Command...";
    case IDT_STOP: return L"Stop the running command";
    case IDT_DIFF: return L"Diff Active File";
    case IDT_TERMINAL: return L"Focus Output Panel";
    default: return L"";
    }
}

LRESULT shell_on_notify(LPNMHDR nmhdr) {
    if (nmhdr->hwndFrom == g_app.tree) {
        return project_tree_on_notify(g_app.tree, nmhdr);
    }
    if (nmhdr->hwndFrom == g_app.tab_inspector && nmhdr->code == TCN_SELCHANGE) {
        shell_layout();
        return 0;
    }
    if (nmhdr->code == TTN_NEEDTEXTW) {
        NMTTDISPINFOW *info = (NMTTDISPINFOW *)nmhdr;
        info->lpszText = (LPWSTR)tooltip_for((UINT)nmhdr->idFrom);
        return 0;
    }
    return 0;
}
