/* Just enough of the Win32 API, written from the public documentation, to build the sample programs. */
#pragma once
typedef void *HANDLE, *HWND, *HDC, *HINSTANCE, *HBRUSH, *HGDIOBJ, *HMENU, *HICON; typedef unsigned UINT; typedef unsigned long long WPARAM, ULONG_PTR; typedef long long LPARAM, LRESULT; typedef unsigned short WORD; typedef unsigned DWORD; typedef int BOOL;
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct { int left, top, right, bottom; } RECT; typedef struct { int x, y; } POINT;
typedef struct { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL a, b; unsigned char r[32]; } PAINTSTRUCT;
typedef struct { UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon, hCursor; HBRUSH hbrBackground; const char *lpszMenuName, *lpszClassName; } WNDCLASSA;
typedef struct { DWORD size; int w, h; WORD planes, bpp; DWORD comp, isz; int xp, yp; DWORD used, imp; } BITMAPINFOHEADER;
#define I __declspec(dllimport)
#define RGB(r, g, b) ((DWORD)((r) | (g) << 8 | (b) << 16))
I WORD RegisterClassA(const WNDCLASSA *); I HWND CreateWindowExA(DWORD, const char *, const char *, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, void *);
I LRESULT DefWindowProcA(HWND, UINT, WPARAM, LPARAM); I BOOL GetMessageA(MSG *, HWND, UINT, UINT), TranslateMessage(const MSG *), ShowWindow(HWND, int), UpdateWindow(HWND), DestroyWindow(HWND), InvalidateRect(HWND, const RECT *, BOOL), GetClientRect(HWND, RECT *), EndPaint(HWND, const PAINTSTRUCT *), SetWindowTextA(HWND, const char *), KillTimer(HWND, ULONG_PTR), ReleaseCapture(void), MoveWindow(HWND, int, int, int, int, BOOL);
I BOOL PeekMessageA(MSG *, HWND, UINT, UINT, UINT); I LRESULT DispatchMessageA(const MSG *), SendMessageA(HWND, UINT, WPARAM, LPARAM); I void PostQuitMessage(int); I HDC BeginPaint(HWND, PAINTSTRUCT *), GetDC(HWND), CreateCompatibleDC(HDC); I int ReleaseDC(HWND, HDC), MessageBoxA(HWND, const char *, const char *, UINT), GetWindowTextA(HWND, char *, int), FillRect(HDC, const RECT *, HBRUSH), FrameRect(HDC, const RECT *, HBRUSH), DrawTextA(HDC, const char *, int, RECT *, UINT);
I ULONG_PTR SetTimer(HWND, ULONG_PTR, UINT, void *); I HWND SetCapture(HWND), SetFocus(HWND), GetDlgItem(HWND, int); I short GetAsyncKeyState(int); I int wsprintfA(char *, const char *, ...);
I HANDLE CreateCompatibleBitmap(HDC, int, int), CreateSolidBrush(DWORD), CreatePen(int, int, DWORD), SelectObject(HDC, HANDLE), GetStockObject(int), CreateFontA(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, const char *), CreateDIBSection(HDC, const void *, UINT, void **, HANDLE, DWORD);
I BOOL DeleteObject(HANDLE), DeleteDC(HDC), Ellipse(HDC, int, int, int, int), Rectangle(HDC, int, int, int, int), RoundRect(HDC, int, int, int, int, int, int), LineTo(HDC, int, int), MoveToEx(HDC, int, int, POINT *), TextOutA(HDC, int, int, const char *, int), BitBlt(HDC, int, int, int, int, HDC, int, int, DWORD), Polygon(HDC, const POINT *, int); I DWORD SetTextColor(HDC, DWORD), SetPixel(HDC, int, int, DWORD); I int SetBkMode(HDC, int);
I HINSTANCE GetModuleHandleA(const char *); I void ExitProcess(UINT), Sleep(DWORD); I DWORD GetTickCount(void);
