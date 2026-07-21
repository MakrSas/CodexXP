#ifndef CODEXXP_SPLITTER_H
#define CODEXXP_SPLITTER_H

#include <windows.h>

#define SPLITTER_THICKNESS 4

void splitter_register_class(HINSTANCE instance);

/* Creates a thin draggable divider. Dragging it adds the mouse delta (along
   the drag axis) to *value, clamped to [min_value, max_value], then calls
   on_change (typically the shell's relayout routine) so the caller does not
   need to poll. horizontal_drag = TRUE means the bar is vertical (a "|") and
   the user drags left/right; FALSE means the bar is horizontal ("-") and the
   user drags up/down. */
HWND splitter_create(HWND parent, BOOL horizontal_drag, int *value,
                      int min_value, int max_value, void (*on_change)(void));

#endif
