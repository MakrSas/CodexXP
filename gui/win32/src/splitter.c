#include "splitter.h"

typedef struct SplitterInfo {
    int *value;
    int min_value;
    int max_value;
    BOOL horizontal_drag;
    void (*on_change)(void);
    POINT drag_start;
    int start_value;
    BOOL dragging;
} SplitterInfo;

static LRESULT CALLBACK splitter_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SplitterInfo *info = (SplitterInfo *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_SETCURSOR:
        if (info) {
            SetCursor(LoadCursorW(NULL, info->horizontal_drag ? IDC_SIZEWE : IDC_SIZENS));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN:
        if (info) {
            SetCapture(hwnd);
            GetCursorPos(&info->drag_start);
            info->start_value = *info->value;
            info->dragging = TRUE;
        }
        return 0;
    case WM_MOUSEMOVE:
        if (info && info->dragging) {
            POINT p;
            GetCursorPos(&p);
            int delta = info->horizontal_drag ? (p.x - info->drag_start.x) : (p.y - info->drag_start.y);
            int next = info->start_value + delta;
            if (next < info->min_value) next = info->min_value;
            if (next > info->max_value) next = info->max_value;
            if (*info->value != next) {
                *info->value = next;
                if (info->on_change) info->on_change();
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (info && info->dragging) {
            info->dragging = FALSE;
            ReleaseCapture();
        }
        return 0;
    case WM_NCDESTROY:
        if (info) LocalFree(info);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void splitter_register_class(HINSTANCE instance) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = splitter_wnd_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"CodexXPSplitter";
    RegisterClassW(&wc);
}

HWND splitter_create(HWND parent, BOOL horizontal_drag, int *value,
                      int min_value, int max_value, void (*on_change)(void)) {
    HWND hwnd = CreateWindowExW(0, L"CodexXPSplitter", L"", WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, parent, NULL, (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
    SplitterInfo *info = (SplitterInfo *)LocalAlloc(LMEM_FIXED | LMEM_ZEROINIT, sizeof(SplitterInfo));
    if (info) {
        info->value = value;
        info->min_value = min_value;
        info->max_value = max_value;
        info->horizontal_drag = horizontal_drag;
        info->on_change = on_change;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)info);
    }
    return hwnd;
}
