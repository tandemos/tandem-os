/* Tandem Paint: an ordinary Win32 program (user32 + gdi32). Runs on real Windows as well. */
#include "win.h"
enum { PW = 560, PH = 330, BAR = 74 };
static HDC mem; static HANDLE bmp; static HWND name, list, spray, status;
static DWORD pal[10] = {RGB(30, 30, 30), RGB(217, 119, 87), RGB(220, 50, 47), RGB(240, 180, 0), RGB(60, 160, 70), RGB(38, 139, 210), RGB(108, 72, 190), RGB(230, 110, 180), RGB(130, 90, 60), RGB(255, 255, 255)};
static int col = 1, size = 6, down, lx, ly, strokes, secs, sx, sy;
static unsigned seed = 7;
static int rnd(int n) { seed = seed * 1103515245 + 12345; return (int)(seed >> 16) % n; }
static void clear(void) { RECT r = {0, 0, PW, PH}; HBRUSH b = CreateSolidBrush(RGB(255, 255, 255)); FillRect(mem, &r, b); DeleteObject(b); }
static void dab(HWND w, int x, int y) {
    int tool = (int)SendMessageA(list, 0x188, 0, 0), y0 = y - BAR, l = ly - BAR;
    HANDLE pen = CreatePen(0, size, pal[col]), br = CreateSolidBrush(pal[col]), op = SelectObject(mem, pen), ob = SelectObject(mem, br);
    if (SendMessageA(spray, 0xF0, 0, 0)) { for (int i = 0; i < 24; i++) SetPixel(mem, x + rnd(size * 4) - size * 2, y0 + rnd(size * 4) - size * 2, pal[col]); }
    else if (tool == 0) { MoveToEx(mem, lx, l, 0); LineTo(mem, x, y0); SelectObject(mem, GetStockObject(8)); if (size > 2) Ellipse(mem, x - size / 2, y0 - size / 2, x + size / 2 + 1, y0 + size / 2 + 1); }
    SelectObject(mem, op); SelectObject(mem, ob); DeleteObject(pen); DeleteObject(br);
    lx = x; ly = y;
    InvalidateRect(w, 0, 0);
}
static void shape(int x, int y) {
    int tool = (int)SendMessageA(list, 0x188, 0, 0);
    HANDLE pen = CreatePen(0, 2, RGB(40, 40, 40)), br = CreateSolidBrush(pal[col]), op = SelectObject(mem, pen), ob = SelectObject(mem, br);
    int a = sy - BAR, b = y - BAR, l = sx < x ? sx : x, r = sx < x ? x : sx, t = a < b ? a : b, u = a < b ? b : a;
    if (tool == 1) Rectangle(mem, l, t, r, u);
    if (tool == 2) Ellipse(mem, l, t, r, u);
    if (tool == 3) { POINT p[3] = {{(l + r) / 2, t}, {r, u}, {l, u}}; Polygon(mem, p, 3); }
    SelectObject(mem, op); SelectObject(mem, ob); DeleteObject(pen); DeleteObject(br);
}
static LRESULT proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    int x = (short)lp, y = (short)(lp >> 16);
    char b[160], n[64];
    switch (m) {
    case 1: {
        HDC dc = GetDC(w);
        mem = CreateCompatibleDC(dc); bmp = CreateCompatibleBitmap(dc, PW, PH); SelectObject(mem, bmp); ReleaseDC(w, dc); clear();
        CreateWindowExA(0, "BUTTON", "&Clear", 0x50010000, 300, 8, 66, 26, w, (HMENU)1, 0, 0);
        CreateWindowExA(0, "BUTTON", "&About", 0x50010000, 372, 8, 66, 26, w, (HMENU)2, 0, 0);
        spray = CreateWindowExA(0, "BUTTON", "Spray", 0x50010003, 300, 40, 80, 24, w, (HMENU)3, 0, 0);
        name = CreateWindowExA(0x200, "EDIT", "my drawing", 0x50810080, 382, 40, 170, 24, w, (HMENU)4, 0, 0);
        list = CreateWindowExA(0, "LISTBOX", "", 0x50810001, 206, 6, 84, 62, w, (HMENU)5, 0, 0);
        status = CreateWindowExA(0, "STATIC", "ready", 0x50000000, 446, 12, 110, 20, w, (HMENU)6, 0, 0);
        SendMessageA(list, 0x180, 0, (LPARAM)"Brush"); SendMessageA(list, 0x180, 0, (LPARAM)"Box"); SendMessageA(list, 0x180, 0, (LPARAM)"Circle"); SendMessageA(list, 0x180, 0, (LPARAM)"Triangle"); SendMessageA(list, 0x186, 0, 0);
        SetTimer(w, 1, 1000, 0);
        return 0;
    }
    case 0x113: secs++; wsprintfA(b, "%d s, %d", secs, strokes); SetWindowTextA(status, b); return 0;
    case 15: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps);
        for (int i = 0; i < 10; i++) { RECT r = {8 + i % 5 * 26, 8 + i / 5 * 30, 30 + i % 5 * 26, 34 + i / 5 * 30}; HBRUSH q = CreateSolidBrush(pal[i]); HANDLE o = SelectObject(dc, q); RoundRect(dc, r.left, r.top, r.right, r.bottom, 8, 8); SelectObject(dc, o); DeleteObject(q); if (i == col) { HBRUSH k = CreateSolidBrush(0); RECT z = {r.left - 2, r.top - 2, r.right + 2, r.bottom + 2}; FrameRect(dc, &z, k); DeleteObject(k); } }
        for (int i = 0; i < 3; i++) { int s = 4 + i * 6, cy = 18 + i * 20; HANDLE q = SelectObject(dc, GetStockObject(size == 2 + i * 4 ? 4 : 2)); Ellipse(dc, 170 - s / 2, cy - s / 2, 170 + s / 2, cy + s / 2); SelectObject(dc, q); }
        BitBlt(dc, 0, BAR, PW, PH, mem, 0, 0, 0xCC0020);
        EndPaint(w, &ps);
        return 0;
    }
    case 0x201:
        SetFocus(w);
        if (y < BAR) {
            if (x < 140) { int c = (x - 8) / 26 + (y > 36 ? 5 : 0); if (c >= 0 && c < 10) col = c; } else if (x > 150 && x < 192) size = 2 + (y / 24) * 4;
            InvalidateRect(w, 0, 1);
            return 0;
        }
        down = 1; SetCapture(w); lx = sx = x; ly = sy = y; strokes++; dab(w, x, y);
        return 0;
    case 0x200: if (down) dab(w, x, y); return 0;
    case 0x202: if (down) { down = 0; ReleaseCapture(); shape(x, y); InvalidateRect(w, 0, 0); } return 0;
    case 0x111:
        if ((wp & 0xFFFF) == 1 && MessageBoxA(w, "Clear the whole drawing?", "Tandem Paint", 4) == 6) { clear(); InvalidateRect(w, 0, 0); }
        if ((wp & 0xFFFF) == 2) { GetWindowTextA(name, n, 64); wsprintfA(b, "\"%s\" has %d strokes.\nThis is a Windows program (user32 and gdi32) running on Tandem OS.", n, strokes); MessageBoxA(w, b, "About", 0); }
        if ((wp & 0xFFFF) == 4 && wp >> 16 == 0x300) { GetWindowTextA(name, n, 64); wsprintfA(b, "Tandem Paint - %s", n); SetWindowTextA(w, b); }
        return 0;
    case 2: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}
void start(void) {
    WNDCLASSA c = {0, proc, 0, 0, GetModuleHandleA(0), 0, 0, (HBRUSH)16, 0, "TandemPaint"};
    MSG m;
    RegisterClassA(&c);
    HWND w = CreateWindowExA(0, "TandemPaint", "Tandem Paint", 0x10CF0000, 0x80000000, 0x80000000, PW + 16, PH + BAR + 39, 0, 0, c.hInstance, 0);
    if (!w) ExitProcess(1);
    while (GetMessageA(&m, 0, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageA(&m); }
    ExitProcess((UINT)m.wParam);
}
