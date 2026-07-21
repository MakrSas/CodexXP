#ifndef CODEXXP_SHELL_H
#define CODEXXP_SHELL_H

#include <windows.h>
#include <commctrl.h>

/* Panels toggled from the View menu. */
enum ShellPanel { SHELL_PANEL_TREE = 0, SHELL_PANEL_INSPECTOR = 1, SHELL_PANEL_OUTPUT = 2 };

HMENU shell_build_menu(void);

/* Creates the rebar+toolbar, status bar, tree, the three tab controls, the
   inspector list views and the output RichEdit, and registers the splitter
   class + the three splitters. Assumes g_app.main/instance/font_* are
   already set. */
void shell_create_chrome(HWND main_hwnd);

/* Repositions every chrome element for the current client size. Also used
   as the splitter drag callback. */
void shell_layout(void);

void shell_toggle_panel(int which);

void shell_set_connected(BOOL connected);
void shell_set_busy(BOOL busy, const wchar_t *state_text);

/* Appends a line of text to the bottom Output/Terminal pane. */
void shell_output_append(const wchar_t *text);

/* Replaces the Inspector "Changes" list with one row per unified-diff line. */
void shell_changes_set_diff(const wchar_t *diff_text);

/* Shows the modal "Run Command..." dialog. Returns a LocalAlloc'd command
   line, or NULL if the user cancelled. */
wchar_t *shell_prompt_run_command(HWND owner);

/* Generic single-line text prompt with a custom title/label/initial value,
   used for Run Command and "Set model...". Returns a LocalAlloc'd string
   (possibly empty, e.g. to clear a field), or NULL if cancelled. */
wchar_t *shell_prompt_text(HWND owner, const wchar_t *dialog_title, const wchar_t *label,
                           const wchar_t *initial_value);

/* Routes WM_NOTIFY to the right control (tree, tabs, toolbar tooltips). */
LRESULT shell_on_notify(LPNMHDR nmhdr);

#endif
