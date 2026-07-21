#ifndef CODEXXP_PROJECT_TREE_H
#define CODEXXP_PROJECT_TREE_H

#include <windows.h>
#include <commctrl.h>

/* Builds the left navigation tree: a "New Task" action row, a real Projects
   subtree, honest grayed-out placeholders for features that don't exist yet
   (Pull Requests / Sites / Scheduled / Plugins / Skills), a real Pinned
   section, and a Tasks section (the open thread tabs).
   - on_open_file: double-click on a real (non-directory) Projects entry.
   - on_select_thread: double-click on a Tasks/Pinned entry (0-based index).
   - on_new_task: double-click on the "New Task" row.
   - on_thread_context_menu: right-click on a Tasks/Pinned entry; screen_x/y
     are where to show a popup menu (e.g. Pin/Unpin). */
void project_tree_init(HWND tree,
                        void (*on_open_file)(const wchar_t *path),
                        void (*on_select_thread)(int thread_index),
                        void (*on_new_task)(void),
                        void (*on_thread_context_menu)(int thread_index, int screen_x, int screen_y));

/* Replaces the Projects subtree with a real, lazily-expanded listing rooted
   at folder_path (via FindFirstFileW), one directory level at a time. */
void project_tree_set_project_root(const wchar_t *folder_path);

HTREEITEM project_tree_add_thread(const wchar_t *title, int thread_index);
void project_tree_remove_thread(HTREEITEM item);

/* Same as above but under the Pinned section; remove restores the "(none
   pinned)" placeholder once the last pinned entry is gone. */
HTREEITEM project_tree_add_pinned_thread(const wchar_t *title, int thread_index);
void project_tree_remove_pinned_thread(HTREEITEM item);

/* Dispatches TVN_ITEMEXPANDING (lazy directory listing), TVN_DELETEITEM
   (frees owned path strings), NM_DBLCLK (open file / select thread / new
   task), NM_RCLICK (thread context menu), and NM_CUSTOMDRAW (grays out the
   unimplemented placeholder rows). Call from the parent's WM_NOTIFY handler
   when nmhdr->hwndFrom is the tree, and return its result as-is. */
LRESULT project_tree_on_notify(HWND tree, LPNMHDR nmhdr);

#endif
