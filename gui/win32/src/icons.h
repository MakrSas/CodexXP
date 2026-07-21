#ifndef CODEXXP_ICONS_H
#define CODEXXP_ICONS_H

#include <windows.h>
#include <commctrl.h>

enum ToolbarGlyph {
    GLYPH_NEW = 0,
    GLYPH_OPEN,
    GLYPH_SAVE,
    GLYPH_RUN,
    GLYPH_STOP,
    GLYPH_DIFF,
    GLYPH_TERMINAL,
    GLYPH_COUNT
};

/* Draws original 16x16 glyphs (folder, floppy disk, play/stop, diff panes,
   ">_" terminal) with GDI primitives into a new ImageList sized for a
   standard toolbar. Caller owns the returned ImageList. */
HIMAGELIST icons_build_toolbar_imagelist(void);

#endif
