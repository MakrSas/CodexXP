#include "project_tree.h"
#include "appstate.h"
#include <wchar.h>

static void (*g_on_open_file)(const wchar_t *path);
static void (*g_on_select_thread)(int thread_index);
static void (*g_on_new_task)(void);
static void (*g_on_thread_context_menu)(int thread_index, int screen_x, int screen_y);

static HTREEITEM g_pinned_placeholder;

/* TVM_EXPAND (and the +/- glyph) is driven by the parent's cChildren flag,
   not by whether it actually has a child item attached. Every insert below
   attaches its item to a parent that was created with cChildren left at 0
   (Projects/Tasks/Pinned, and later the lazy-dummy directories), so without
   this the tree looks permanently collapsed even once real children exist. */
static void ensure_parent_expanded(HWND tree, HTREEITEM parent) {
    if (!parent) return;
    TVITEMW tvi;
    ZeroMemory(&tvi, sizeof(tvi));
    tvi.mask = TVIF_CHILDREN | TVIF_HANDLE;
    tvi.hItem = parent;
    tvi.cChildren = 1;
    TreeView_SetItem(tree, &tvi);
    TreeView_Expand(tree, parent, TVE_EXPAND);
}

static HTREEITEM tree_insert(HWND tree, HTREEITEM parent, HTREEITEM after,
                              const wchar_t *text, LPARAM lparam, BOOL has_children) {
    TVINSERTSTRUCTW ins;
    ZeroMemory(&ins, sizeof(ins));
    ins.hParent = parent;
    ins.hInsertAfter = after ? after : TVI_LAST;
    ins.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
    ins.item.pszText = (LPWSTR)text;
    ins.item.lParam = lparam;
    ins.item.cChildren = has_children ? 1 : 0;
    HTREEITEM item = TreeView_InsertItem(tree, &ins);
    if (parent != TVI_ROOT) ensure_parent_expanded(tree, parent);
    return item;
}

void project_tree_init(HWND tree,
                        void (*on_open_file)(const wchar_t *path),
                        void (*on_select_thread)(int thread_index),
                        void (*on_new_task)(void),
                        void (*on_thread_context_menu)(int thread_index, int screen_x, int screen_y)) {
    g_on_open_file = on_open_file;
    g_on_select_thread = on_select_thread;
    g_on_new_task = on_new_task;
    g_on_thread_context_menu = on_thread_context_menu;

    g_app.tree_item_new_task = tree_insert(tree, TVI_ROOT, NULL, L"New Task", 0, FALSE);

    g_app.tree_root_projects = tree_insert(tree, TVI_ROOT, NULL, L"Projects", 0, FALSE);
    tree_insert(tree, g_app.tree_root_projects, NULL, L"(no project open)", 0, FALSE);

    g_app.tree_item_pull_requests = tree_insert(tree, TVI_ROOT, NULL, L"Pull Requests", 0, FALSE);
    g_app.tree_item_sites = tree_insert(tree, TVI_ROOT, NULL, L"Sites", 0, FALSE);
    g_app.tree_item_scheduled = tree_insert(tree, TVI_ROOT, NULL, L"Scheduled", 0, FALSE);
    g_app.tree_item_plugins = tree_insert(tree, TVI_ROOT, NULL, L"Plugins", 0, FALSE);
    g_app.tree_item_skills = tree_insert(tree, TVI_ROOT, NULL, L"Skills", 0, FALSE);

    g_app.tree_root_pinned = tree_insert(tree, TVI_ROOT, NULL, L"Pinned", 0, FALSE);
    g_pinned_placeholder = tree_insert(tree, g_app.tree_root_pinned, NULL, L"(none pinned)", 0, FALSE);

    g_app.tree_root_threads = tree_insert(tree, TVI_ROOT, NULL, L"Tasks", 0, FALSE);
}

static void delete_children(HWND tree, HTREEITEM parent) {
    HTREEITEM child;
    while ((child = TreeView_GetChild(tree, parent)) != NULL) {
        TreeView_DeleteItem(tree, child);
    }
}

static void populate_directory_children(HWND tree, HTREEITEM parent, const wchar_t *dir_path) {
    wchar_t pattern[MAX_PATH];
    _snwprintf(pattern, MAX_PATH, L"%s\\*", dir_path);
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(pattern, &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        wchar_t child_path[MAX_PATH];
        _snwprintf(child_path, MAX_PATH, L"%s\\%s", dir_path, fd.cFileName);
        wchar_t *owned = (wchar_t *)LocalAlloc(LMEM_FIXED, (wcslen(child_path) + 1) * sizeof(wchar_t));
        if (!owned) continue;
        wcscpy(owned, child_path);
        BOOL dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        HTREEITEM item = tree_insert(tree, parent, NULL, fd.cFileName, (LPARAM)owned, dir);
        if (dir) {
            /* Lazy dummy child so the expand box appears without scanning
               the whole subtree up front (section 10: no eager full scan). */
            tree_insert(tree, item, NULL, L"...", 0, FALSE);
        }
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

void project_tree_set_project_root(const wchar_t *folder_path) {
    HWND tree = g_app.tree;
    delete_children(tree, g_app.tree_root_projects);
    wchar_t *owned = (wchar_t *)LocalAlloc(LMEM_FIXED, (wcslen(folder_path) + 1) * sizeof(wchar_t));
    if (!owned) return;
    wcscpy(owned, folder_path);
    const wchar_t *name = wcsrchr(folder_path, L'\\');
    name = name ? name + 1 : folder_path;
    HTREEITEM root_item = tree_insert(tree, g_app.tree_root_projects, NULL, name, (LPARAM)owned, TRUE);
    populate_directory_children(tree, root_item, folder_path);
    TreeView_Expand(tree, g_app.tree_root_projects, TVE_EXPAND);
    TreeView_Expand(tree, root_item, TVE_EXPAND);
}

HTREEITEM project_tree_add_thread(const wchar_t *title, int thread_index) {
    return tree_insert(g_app.tree, g_app.tree_root_threads, NULL, title, (LPARAM)(thread_index + 1), FALSE);
}

void project_tree_remove_thread(HTREEITEM item) {
    if (item) TreeView_DeleteItem(g_app.tree, item);
}

HTREEITEM project_tree_add_pinned_thread(const wchar_t *title, int thread_index) {
    if (g_pinned_placeholder) {
        TreeView_DeleteItem(g_app.tree, g_pinned_placeholder);
        g_pinned_placeholder = NULL;
    }
    return tree_insert(g_app.tree, g_app.tree_root_pinned, NULL, title, (LPARAM)(thread_index + 1), FALSE);
}

void project_tree_remove_pinned_thread(HTREEITEM item) {
    if (!item) return;
    TreeView_DeleteItem(g_app.tree, item);
    if (TreeView_GetChild(g_app.tree, g_app.tree_root_pinned) == NULL) {
        g_pinned_placeholder = tree_insert(g_app.tree, g_app.tree_root_pinned, NULL, L"(none pinned)", 0, FALSE);
    }
}

static BOOL item_is_dummy(HWND tree, HTREEITEM item) {
    wchar_t text[16] = L"";
    TVITEMW tvi;
    ZeroMemory(&tvi, sizeof(tvi));
    tvi.mask = TVIF_TEXT | TVIF_HANDLE;
    tvi.hItem = item;
    tvi.pszText = text;
    tvi.cchTextMax = 16;
    TreeView_GetItem(tree, &tvi);
    return wcscmp(text, L"...") == 0;
}

static HTREEITEM find_root_ancestor(HWND tree, HTREEITEM item) {
    HTREEITEM parent;
    while ((parent = TreeView_GetParent(tree, item)) != NULL) {
        item = parent;
    }
    return item;
}

static BOOL is_placeholder_item(HTREEITEM item) {
    return item == g_app.tree_item_pull_requests || item == g_app.tree_item_sites ||
           item == g_app.tree_item_scheduled || item == g_app.tree_item_plugins ||
           item == g_app.tree_item_skills;
}

LRESULT project_tree_on_notify(HWND tree, LPNMHDR nmhdr) {
    if (nmhdr->code == TVN_DELETEITEMW || nmhdr->code == TVN_DELETEITEMA) {
        NMTREEVIEWW *nmtv = (NMTREEVIEWW *)nmhdr;
        if (nmtv->itemOld.lParam != 0) {
            HTREEITEM root = find_root_ancestor(tree, nmtv->itemOld.hItem);
            if (root == g_app.tree_root_projects) {
                LocalFree((HLOCAL)nmtv->itemOld.lParam);
            }
        }
        return 0;
    }
    if (nmhdr->code == TVN_ITEMEXPANDINGW) {
        NMTREEVIEWW *nmtv = (NMTREEVIEWW *)nmhdr;
        if (nmtv->action == TVE_EXPAND) {
            HTREEITEM item = nmtv->itemNew.hItem;
            HTREEITEM child = TreeView_GetChild(tree, item);
            if (child && item_is_dummy(tree, child) && TreeView_GetNextSibling(tree, child) == NULL) {
                TVITEMW tvi;
                ZeroMemory(&tvi, sizeof(tvi));
                tvi.mask = TVIF_PARAM | TVIF_HANDLE;
                tvi.hItem = item;
                TreeView_GetItem(tree, &tvi);
                wchar_t *path = (wchar_t *)tvi.lParam;
                if (path) {
                    TreeView_DeleteItem(tree, child);
                    populate_directory_children(tree, item, path);
                }
            }
        }
        return 0;
    }
    if (nmhdr->code == NM_DBLCLK) {
        TVHITTESTINFO hit;
        ZeroMemory(&hit, sizeof(hit));
        GetCursorPos(&hit.pt);
        ScreenToClient(tree, &hit.pt);
        HTREEITEM item = TreeView_HitTest(tree, &hit);
        if (item) {
            if (item == g_app.tree_item_new_task) {
                if (g_on_new_task) g_on_new_task();
                return 0;
            }
            if (is_placeholder_item(item)) return 0;
            HTREEITEM root = find_root_ancestor(tree, item);
            TVITEMW tvi;
            ZeroMemory(&tvi, sizeof(tvi));
            tvi.mask = TVIF_PARAM | TVIF_HANDLE | TVIF_CHILDREN;
            tvi.hItem = item;
            TreeView_GetItem(tree, &tvi);
            if (root == g_app.tree_root_projects && tvi.lParam != 0 && tvi.cChildren == 0) {
                if (g_on_open_file) g_on_open_file((const wchar_t *)tvi.lParam);
            } else if ((root == g_app.tree_root_threads || root == g_app.tree_root_pinned) && tvi.lParam != 0) {
                if (g_on_select_thread) g_on_select_thread((int)tvi.lParam - 1);
            }
        }
        return 0;
    }
    if (nmhdr->code == NM_RCLICK) {
        TVHITTESTINFO hit;
        ZeroMemory(&hit, sizeof(hit));
        POINT screen;
        GetCursorPos(&screen);
        hit.pt = screen;
        ScreenToClient(tree, &hit.pt);
        HTREEITEM item = TreeView_HitTest(tree, &hit);
        if (item) {
            HTREEITEM root = find_root_ancestor(tree, item);
            if (root == g_app.tree_root_threads || root == g_app.tree_root_pinned) {
                TVITEMW tvi;
                ZeroMemory(&tvi, sizeof(tvi));
                tvi.mask = TVIF_PARAM | TVIF_HANDLE;
                tvi.hItem = item;
                TreeView_GetItem(tree, &tvi);
                if (tvi.lParam != 0) {
                    TreeView_SelectItem(tree, item);
                    if (g_on_thread_context_menu) {
                        g_on_thread_context_menu((int)tvi.lParam - 1, screen.x, screen.y);
                    }
                }
            }
        }
        return 0;
    }
    if (nmhdr->code == NM_CUSTOMDRAW) {
        LPNMTVCUSTOMDRAW cd = (LPNMTVCUSTOMDRAW)nmhdr;
        switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            if (is_placeholder_item((HTREEITEM)cd->nmcd.dwItemSpec)) {
                cd->clrText = GetSysColor(COLOR_GRAYTEXT);
            }
            return CDRF_NEWFONT;
        default:
            return CDRF_DODEFAULT;
        }
    }
    return 0;
}
