#include "../../programs/win/win.h"
#include "../../programs/win/gl.h"
int _fltused; void *memset(void *d, int c, unsigned long long n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; } void *memcpy(void *d, const void *s, unsigned long long n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
#include "scenes.h"
__declspec(dllimport) HANDLE GetStdHandle(DWORD); __declspec(dllimport) BOOL WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
static GLubyte out[N * N * 4];
static LRESULT proc(HWND w, UINT m, WPARAM a, LPARAM b) { return DefWindowProcA(w, m, a, b); }
void start(void) {
    WNDCLASSA c = {0, proc, 0, 0, GetModuleHandleA(0), 0, 0, 0, 0, "gltest"}; RegisterClassA(&c);
    HWND w = CreateWindowExA(0, "gltest", "gltest", 0x90000000, 0, 0, N, N, 0, 0, c.hInstance, 0); HDC d = GetDC(w);
    PIXELFORMATDESCRIPTOR p = {sizeof p, 1, 0x25, 0, 32}; SetPixelFormat(d, ChoosePixelFormat(d, &p), &p); HANDLE rc = wglCreateContext(d); if (!wglMakeCurrent(d, rc)) ExitProcess(3);
    glViewport(0, 0, N, N); glPixelStorei(GL_PACK_ALIGNMENT, 1); int bad = 0;
    for (int i = 0; i < NSCENE; i++) { DWORD n; scene(i); if (glGetError()) bad |= 1 << i; glReadPixels(0, 0, N, N, GL_RGBA, GL_UNSIGNED_BYTE, out); WriteFile(GetStdHandle((DWORD)-11), out, sizeof out, &n, 0); SwapBuffers(d); }
    ExitProcess(bad ? 4 : 0);
}
