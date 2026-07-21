#include "icons.h"

#define GLYPH_SIZE 16

static void glyph_new(HDC dc) {
    Rectangle(dc, 3, 2, 11, 13);
    MoveToEx(dc, 8, 2, NULL);
    LineTo(dc, 11, 5);
    LineTo(dc, 8, 5);
    LineTo(dc, 8, 2);
    MoveToEx(dc, 9, 9, NULL);
    LineTo(dc, 13, 9);
    MoveToEx(dc, 11, 7, NULL);
    LineTo(dc, 11, 11);
}

static void glyph_open(HDC dc) {
    POINT tab[5] = {{2, 5}, {5, 5}, {6, 3}, {9, 3}, {9, 5}};
    Polyline(dc, tab, 5);
    Rectangle(dc, 2, 5, 14, 13);
}

static void glyph_save(HDC dc) {
    Rectangle(dc, 2, 2, 14, 14);
    Rectangle(dc, 4, 2, 11, 6);
    Rectangle(dc, 4, 9, 10, 14);
}

static void glyph_run(HDC dc, HBRUSH brush) {
    POINT tri[3] = {{4, 3}, {4, 13}, {13, 8}};
    HGDIOBJ old = SelectObject(dc, brush);
    Polygon(dc, tri, 3);
    SelectObject(dc, old);
}

static void glyph_stop(HDC dc, HBRUSH brush) {
    HGDIOBJ old = SelectObject(dc, brush);
    Rectangle(dc, 4, 4, 12, 12);
    SelectObject(dc, old);
}

static void glyph_diff(HDC dc) {
    Rectangle(dc, 2, 3, 7, 13);
    Rectangle(dc, 9, 3, 14, 13);
}

static void glyph_terminal(HDC dc, HFONT font) {
    Rectangle(dc, 2, 2, 14, 14);
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, 4, 3, L">_", 2);
    SelectObject(dc, old);
}

static HBITMAP make_glyph_bitmap(HDC ref_dc, int glyph) {
    HDC mem = CreateCompatibleDC(ref_dc);
    HBITMAP bmp = CreateCompatibleBitmap(ref_dc, GLYPH_SIZE, GLYPH_SIZE);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);

    RECT r = {0, 0, GLYPH_SIZE, GLYPH_SIZE};
    HBRUSH face = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    FillRect(mem, &r, face);

    HPEN pen = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_BTNTEXT));
    HBRUSH ink = CreateSolidBrush(GetSysColor(COLOR_BTNTEXT));
    HGDIOBJ old_pen = SelectObject(mem, pen);
    HGDIOBJ old_brush = SelectObject(mem, GetStockObject(NULL_BRUSH));

    HFONT glyph_font = CreateFontW(-9, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
        FIXED_PITCH | FF_MODERN, L"Courier New");
    SetTextColor(mem, GetSysColor(COLOR_BTNTEXT));

    switch (glyph) {
    case GLYPH_NEW: glyph_new(mem); break;
    case GLYPH_OPEN: glyph_open(mem); break;
    case GLYPH_SAVE: glyph_save(mem); break;
    case GLYPH_RUN: glyph_run(mem, ink); break;
    case GLYPH_STOP: glyph_stop(mem, ink); break;
    case GLYPH_DIFF: glyph_diff(mem); break;
    case GLYPH_TERMINAL: glyph_terminal(mem, glyph_font); break;
    }

    DeleteObject(glyph_font);
    SelectObject(mem, old_brush);
    SelectObject(mem, old_pen);
    DeleteObject(pen);
    DeleteObject(ink);
    DeleteObject(face);
    SelectObject(mem, old_bmp);
    DeleteDC(mem);
    return bmp;
}

HIMAGELIST icons_build_toolbar_imagelist(void) {
    HDC screen = GetDC(NULL);
    HIMAGELIST list = ImageList_Create(GLYPH_SIZE, GLYPH_SIZE, ILC_COLOR24, GLYPH_COUNT, 0);
    for (int i = 0; i < GLYPH_COUNT; i++) {
        HBITMAP bmp = make_glyph_bitmap(screen, i);
        ImageList_Add(list, bmp, NULL);
        DeleteObject(bmp);
    }
    ReleaseDC(NULL, screen);
    return list;
}
