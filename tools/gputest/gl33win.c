#include "../../programs/win/win.h"
#include "../../programs/win/gl.h"
int _fltused; __declspec(dllimport) HANDLE __stdcall GetStdHandle(DWORD); __declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, DWORD, DWORD *, void *); __declspec(dllimport) void *__stdcall wglGetProcAddress(const char *);
void *memset(void *d, int c, unsigned long long n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; } void *memcpy(void *d, const void *s, unsigned long long n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
typedef long long sz;
#define FN(X) X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char **, const int *)) X(void, CompileShader, (unsigned)) X(void, GetShaderiv, (unsigned, unsigned, int *)) X(void, GetShaderInfoLog, (unsigned, int, int *, char *)) X(unsigned, CreateProgram, (void)) X(void, AttachShader, (unsigned, unsigned)) X(void, LinkProgram, (unsigned)) X(void, GetProgramiv, (unsigned, unsigned, int *)) X(void, GetProgramInfoLog, (unsigned, int, int *, char *)) X(void, DeleteShader, (unsigned)) X(void, UseProgram, (unsigned)) X(void, GenVertexArrays, (int, unsigned *)) X(void, BindVertexArray, (unsigned)) X(void, GenBuffers, (int, unsigned *)) X(void, BindBuffer, (unsigned, unsigned)) X(void, BufferData, (unsigned, sz, const void *, unsigned)) X(void, GenerateMipmap, (unsigned)) X(void, EnableVertexAttribArray, (unsigned)) X(void, DisableVertexAttribArray, (unsigned)) X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void *)) X(void, VertexAttribIPointer, (unsigned, int, unsigned, int, const void *)) X(int, GetUniformLocation, (unsigned, const char *)) X(int, GetAttribLocation, (unsigned, const char *)) X(void, ActiveTexture, (unsigned)) X(void, UniformMatrix4fv, (int, int, unsigned char, const float *)) X(void, Uniform1i, (int, int)) X(void, Uniform1f, (int, float)) X(void, Uniform3f, (int, float, float, float)) X(void, Uniform4fv, (int, int, const float *)) X(void, Uniform2fv, (int, int, const float *)) \
    X(void, UniformBlockBinding, (unsigned, unsigned, unsigned)) X(unsigned, GetUniformBlockIndex, (unsigned, const char *)) X(void, BindBufferBase, (unsigned, unsigned, unsigned)) X(void, DrawElementsInstanced, (unsigned, int, unsigned, const void *, int)) X(void, DrawArraysInstanced, (unsigned, int, int, int)) X(void, GenFramebuffers, (int, unsigned *)) X(void, BindFramebuffer, (unsigned, unsigned)) X(void, FramebufferTexture2D, (unsigned, unsigned, unsigned, unsigned, int)) X(unsigned, CheckFramebufferStatus, (unsigned)) X(void, DrawBuffers, (int, const unsigned *)) X(void, BlitFramebuffer, (int, int, int, int, int, int, int, int, unsigned, unsigned)) X(void, BlendFuncSeparate, (unsigned, unsigned, unsigned, unsigned)) X(void, TexImage3D, (unsigned, int, int, int, int, int, int, unsigned, unsigned, const void *))
#define DECL(r, n, a) static r (__stdcall *p##n) a;
FN(DECL)
__declspec(dllimport) void glDrawBuffer(unsigned), glReadBuffer(unsigned), glReadPixels(int, int, int, int, unsigned, unsigned, void *);
#define glCreateShader pCreateShader
#define glShaderSource pShaderSource
#define glCompileShader pCompileShader
#define glGetShaderiv pGetShaderiv
#define glGetShaderInfoLog pGetShaderInfoLog
#define glCreateProgram pCreateProgram
#define glAttachShader pAttachShader
#define glLinkProgram pLinkProgram
#define glGetProgramiv pGetProgramiv
#define glGetProgramInfoLog pGetProgramInfoLog
#define glDeleteShader pDeleteShader
#define glUseProgram pUseProgram
#define glGenVertexArrays pGenVertexArrays
#define glBindVertexArray pBindVertexArray
#define glGenBuffers pGenBuffers
#define glBindBuffer pBindBuffer
#define glBufferData pBufferData
#define glGenerateMipmap pGenerateMipmap
#define glEnableVertexAttribArray pEnableVertexAttribArray
#define glDisableVertexAttribArray pDisableVertexAttribArray
#define glVertexAttribPointer pVertexAttribPointer
#define glVertexAttribIPointer pVertexAttribIPointer
#define glGetUniformLocation pGetUniformLocation
#define glGetAttribLocation pGetAttribLocation
#define glActiveTexture pActiveTexture
#define glUniformMatrix4fv pUniformMatrix4fv
#define glUniform1i pUniform1i
#define glUniform1f pUniform1f
#define glUniform3f pUniform3f
#define glUniform4fv pUniform4fv
#define glUniform2fv pUniform2fv
#define glUniformBlockBinding pUniformBlockBinding
#define glGetUniformBlockIndex pGetUniformBlockIndex
#define glBindBufferBase pBindBufferBase
#define glDrawElementsInstanced pDrawElementsInstanced
#define glDrawArraysInstanced pDrawArraysInstanced
#define glGenFramebuffers pGenFramebuffers
#define glBindFramebuffer pBindFramebuffer
#define glFramebufferTexture2D pFramebufferTexture2D
#define glCheckFramebufferStatus pCheckFramebufferStatus
#define glDrawBuffers pDrawBuffers
#define glBlitFramebuffer pBlitFramebuffer
#define glBlendFuncSeparate pBlendFuncSeparate
#define glTexImage3D pTexImage3D
static void put(int h, const void *p, int n) { DWORD k; const char *q = p; while (n > 0) { WriteFile(GetStdHandle((DWORD)h), q, (DWORD)(n > 32768 ? 32768 : n), &k, 0); q += 32768; n -= 32768; } }
static void say(const char *s) { int n = 0; while (s[n]) n++; put(-12, "Tandem: ", 8); put(-12, s, n); put(-12, "\n", 1); }
#include "gl33.h"
static unsigned char out[N * N * 4]; static LRESULT __stdcall proc(HWND w, UINT m, WPARAM a, LPARAM l) { return DefWindowProcA(w, m, a, l); }
void start(void) {
    WNDCLASSA wc = {0}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(0); wc.lpszClassName = "t"; RegisterClassA(&wc); HWND w = CreateWindowExA(0, "t", "gl33", 0x10CF0000, 0, 0, N + 60, N + 80, 0, 0, wc.hInstance, 0); HDC dc = GetDC(w); PIXELFORMATDESCRIPTOR d = {0}; d.size = sizeof d; d.ver = 1; SetPixelFormat(dc, ChoosePixelFormat(dc, &d), &d);
    for (int core = 1; core >= 0; core--) { HANDLE c = (HANDLE)wglCreateContext(dc); wglMakeCurrent(dc, c);
#define LOAD(r, n, a) p##n = (void *)wglGetProcAddress("gl" #n); if (!p##n) { say("no gl" #n); ExitProcess(3); }
        FN(LOAD) glViewport(0, 0, N, N); glPixelStorei(0xD05, 1); setup_(core); for (int i = 0; i < (core ? 12 : 4); i++) { if (core) scene3(i, 0); else scene2(i); unsigned e = glGetError(); if (e) { char b[] = "scene ??: error 0x0000"; b[6] = (char)('0' + i / 10); b[7] = (char)('0' + i % 10); for (int k = 0; k < 4; k++) b[18 + k] = "0123456789abcdef"[e >> (12 - 4 * k) & 15]; say(b); } glBindFramebuffer(0x8CA8, 0); glReadPixels(0, 0, N, N, 0x1908, 0x1401, out); put(-11, out, sizeof out); } }
    ExitProcess(0);
}
