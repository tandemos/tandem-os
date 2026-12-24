/* Tandem OS - the host side of WebAssembly programs built with miniquad/macroquad (and plain WASI ones).
 *
 * miniquad's WebAssembly build expects a browser: a WebGL context, a canvas, an animation loop and a
 * few "sapp_" calls. Tandem provides the same calls natively: WebGL goes to the software OpenGL ES
 * driver (glsw.c), the canvas is a window. WASI (wasi_snapshot_preview1) gives the program its
 * standard library: clock, randomness, console output, arguments, environment and files. */
#include "quadhost.h"
#include "net.h"

#define A(i) (args[i])
#define U(i) ((u32)args[i])
#define I(i) ((int)(u32)args[i])
static float Fa(u64 v) { union { u32 i; float f; } u; u.i = (u32)v; return u.f; }
static u64 Fr(float f) { union { u32 i; float f; } u; u.f = f; return u.i; }
static u64 Dr(double d) { union { u64 i; double d; } u; u.d = d; return u.i; }
#define APP ((QuadApp *)vm->user)
#define GL (APP->gl)
#define P(addr, len) wasm_ptr(vm, (u32)(addr), (u32)(len))

static void put32(Vm *vm, u32 addr, u32 v) { u8 *p = P(addr, 4); if (p) memcpy(p, &v, 4); }
static void put64(Vm *vm, u32 addr, u64 v) { u8 *p = P(addr, 8); if (p) memcpy(p, &v, 8); }

/* A C string out of the program's memory (copied, at most max-1 bytes). */
static void cstr(Vm *vm, u32 addr, char *out, int max) {
    int n = 0;
    for (; n < max - 1; n++) { u8 *c = P(addr + n, 1); if (!c || !*c) break; out[n] = *c; }
    out[n] = 0;
}

/* Memory the OS owns inside the program: grown on demand, for strings handed to it (glGetString). */
static u32 host_alloc(Vm *vm, u32 len) {
    QuadApp *a = APP;
    if (a->scratch_left < len) {
        u32 pages = (len + 65535) / 65536;
        int old = wasm_grow(vm, pages);
        if (old < 0) return 0;
        a->scratch = (u32)old * 65536; a->scratch_left = pages * 65536;
    }
    u32 at = a->scratch; a->scratch += len; a->scratch_left -= len;
    return at;
}

/* ---------------- console ---------------- */

static void h_console(Vm *vm, const u64 *args, u64 *ret) {
    char b[400]; cstr(vm, U(0), b, sizeof b);
    if (APP->log) APP->log(APP->ctx, b);
    *ret = 0;
}

/* ---------------- network: only for apps whose manifest says network=lan, only to computers nearby, never to Tandem itself ---------------- */

static int nearby(u32 ip) {
    if (!net.ip || ip == net.ip) return 0;                                   /* Tandem's own doors, the one for agents too, stay closed */
    u8 a = (u8)(ip >> 24), b = (u8)(ip >> 16);
    return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
}
static int own_sock(QuadApp *a, u32 h) { return h < 4 && a->sock[h] ? a->sock[h] - 1 : -1; }
static void n_open(Vm *vm, const u64 *args, u64 *ret) {                      /* (address, its length, port) -> a number from 0, or -errno */
    char s[20]; u32 n = U(1), ip; const u8 *p = n < sizeof s ? P(U(0), n) : 0; int h = 0, port = I(2);
    *ret = (u32)-13; if (!APP->lan) return;
    *ret = (u32)-22; if (!p || port < 1024 || port > 65535) return;
    memcpy(s, p, n); s[n] = 0; if (!ip_parse(s, &ip)) return;
    *ret = (u32)-13; if (!nearby(ip)) return;
    while (h < 4 && APP->sock[h]) h++;
    *ret = (u32)-24; if (h == 4) return;
    int k = so_new(1); if (k < 0) { *ret = (u32)k; return; }
    int r = so_connect(k, ip, port); if (r < 0 && r != -115) { so_close(k); *ret = (u32)r; return; }
    APP->sock[h] = k + 1; *ret = (u32)h;
}
static void n_state(Vm *vm, const u64 *args, u64 *ret) { int k = own_sock(APP, U(0)); *ret = (u32)(k < 0 ? -9 : so_state(k)); }
static void n_send(Vm *vm, const u64 *args, u64 *ret) { int k = own_sock(APP, U(0)); u32 n = U(2) > 65536 ? 65536 : U(2); const u8 *p = P(U(1), n); *ret = (u32)(k < 0 ? -9 : !p ? -14 : so_send(k, p, (int)n)); }
static void n_recv(Vm *vm, const u64 *args, u64 *ret) { int k = own_sock(APP, U(0)); u32 n = U(2) > 65536 ? 65536 : U(2); u8 *p = P(U(1), n); *ret = (u32)(k < 0 ? -9 : !p ? -14 : so_recv(k, p, (int)n, 0, 0, 0)); }
static void n_close(Vm *vm, const u64 *args, u64 *ret) { int k = own_sock(APP, U(0)); if (k >= 0) { so_close(k); APP->sock[U(0)] = 0; } *ret = 0; }
void quad_close(QuadApp *a) { for (int i = 0; i < 4; i++) if (a->sock[i]) { so_close(a->sock[i] - 1); a->sock[i] = 0; } }

/* ---------------- canvas and window ---------------- */

static void h_init_webgl(Vm *vm, const u64 *args, u64 *ret) { (void)args; APP->webgl = (int)A(0); *ret = 0; }
static void h_setup_canvas(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = 0; }
static void h_canvas_w(Vm *vm, const u64 *args, u64 *ret) { (void)args; *ret = (u32)glsw_width(GL); }
static void h_canvas_h(Vm *vm, const u64 *args, u64 *ret) { (void)args; *ret = (u32)glsw_height(GL); }
static void h_dpi(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = Fr(1.0f); }
static void h_run_loop(Vm *vm, const u64 *args, u64 *ret) { (void)args; APP->running = 1; *ret = 0; }
static void h_now(Vm *vm, const u64 *args, u64 *ret) { (void)args; *ret = Dr(APP->now ? APP->now(APP->ctx) : 0); }
static void h_noop(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = 0; }
static void h_cursor_grab(Vm *vm, const u64 *args, u64 *ret) { APP->cursor_grab = (int)A(0); *ret = 0; }
static void h_fullscreen(Vm *vm, const u64 *args, u64 *ret) { APP->fullscreen = (int)A(0); *ret = 0; }
static void h_clipboard(Vm *vm, const u64 *args, u64 *ret) {
    u32 n = U(1); if (n > sizeof APP->clip - 1) n = sizeof APP->clip - 1;
    u8 *p = P(U(0), n); if (p) { memcpy(APP->clip, p, n); APP->clip[n] = 0; }
    *ret = 0;
}
/* files the browser would fetch: none here (programs read files through WASI) */
static void h_fs_size(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = (u64)(u32)-1; }

/* ---------------- WebGL ---------------- */

static void h_glClearColor(Vm *vm, const u64 *args, u64 *ret) { gl_ClearColor(GL, Fa(A(0)), Fa(A(1)), Fa(A(2)), Fa(A(3))); *ret = 0; }
static void h_glClear(Vm *vm, const u64 *args, u64 *ret) { gl_Clear(GL, U(0)); *ret = 0; }
static void h_glClearDepthf(Vm *vm, const u64 *args, u64 *ret) { gl_ClearDepthf(GL, Fa(A(0))); *ret = 0; }
static void h_glClearStencil(Vm *vm, const u64 *args, u64 *ret) { gl_ClearStencil(GL, I(0)); *ret = 0; }
static void h_glColorMask(Vm *vm, const u64 *args, u64 *ret) { gl_ColorMask(GL, I(0), I(1), I(2), I(3)); *ret = 0; }
static void h_glViewport(Vm *vm, const u64 *args, u64 *ret) { gl_Viewport(GL, I(0), I(1), I(2), I(3)); *ret = 0; }
static void h_glScissor(Vm *vm, const u64 *args, u64 *ret) { gl_Scissor(GL, I(0), I(1), I(2), I(3)); *ret = 0; }
static void h_glEnable(Vm *vm, const u64 *args, u64 *ret) { gl_Enable(GL, U(0), 1); *ret = 0; }
static void h_glDisable(Vm *vm, const u64 *args, u64 *ret) { gl_Enable(GL, U(0), 0); *ret = 0; }
static void h_glDepthFunc(Vm *vm, const u64 *args, u64 *ret) { gl_DepthFunc(GL, U(0)); *ret = 0; }
static void h_glFrontFace(Vm *vm, const u64 *args, u64 *ret) { gl_FrontFace(GL, U(0)); *ret = 0; }
static void h_glCullFace(Vm *vm, const u64 *args, u64 *ret) { gl_CullFace(GL, U(0)); *ret = 0; }
static void h_glBlendFuncSeparate(Vm *vm, const u64 *args, u64 *ret) { gl_BlendFuncSeparate(GL, U(0), U(1), U(2), U(3)); *ret = 0; }
static void h_glBlendFunc(Vm *vm, const u64 *args, u64 *ret) { gl_BlendFuncSeparate(GL, U(0), U(1), U(0), U(1)); *ret = 0; }
static void h_glBlendEquationSeparate(Vm *vm, const u64 *args, u64 *ret) { gl_BlendEquationSeparate(GL, U(0), U(1)); *ret = 0; }

static void gen(Vm *vm, const u64 *args, int kind) { for (u32 i = 0; i < U(0) && i < 4096; i++) put32(vm, U(1) + i * 4, gl_Gen(GL, kind)); }
static void del(Vm *vm, const u64 *args, int kind) {
    for (u32 i = 0; i < U(0) && i < 4096; i++) { u8 *p = P(U(1) + i * 4, 4); if (p) { u32 id; memcpy(&id, p, 4); gl_Delete(GL, kind, id); } }
}
static void h_glGenBuffers(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_BUFFER); *ret = 0; }
static void h_glGenTextures(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_TEXTURE); *ret = 0; }
static void h_glGenFramebuffers(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_FRAMEBUFFER); *ret = 0; }
static void h_glGenRenderbuffers(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_RENDERBUFFER); *ret = 0; }
static void h_glGenVertexArrays(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_VAO); *ret = 0; }
static void h_glGenQueries(Vm *vm, const u64 *args, u64 *ret) { gen(vm, args, GLO_QUERY); *ret = 0; }
static void h_glDeleteBuffers(Vm *vm, const u64 *args, u64 *ret) { del(vm, args, GLO_BUFFER); *ret = 0; }
static void h_glDeleteTextures(Vm *vm, const u64 *args, u64 *ret) { del(vm, args, GLO_TEXTURE); *ret = 0; }
static void h_glDeleteFramebuffers(Vm *vm, const u64 *args, u64 *ret) { del(vm, args, GLO_FRAMEBUFFER); *ret = 0; }
static void h_glDeleteRenderbuffers(Vm *vm, const u64 *args, u64 *ret) { del(vm, args, GLO_RENDERBUFFER); *ret = 0; }

static void h_glBindBuffer(Vm *vm, const u64 *args, u64 *ret) { gl_BindBuffer(GL, U(0), U(1)); *ret = 0; }
static void h_glBufferData(Vm *vm, const u64 *args, u64 *ret) {
    u32 size = U(1); u8 *data = U(2) ? P(U(2), size) : 0;
    gl_BufferData(GL, U(0), size, data); *ret = 0;
}
static void h_glBufferSubData(Vm *vm, const u64 *args, u64 *ret) { u8 *d = P(U(3), U(2)); if (d) gl_BufferSubData(GL, U(0), U(1), U(2), d); *ret = 0; }
static void h_glBindVertexArray(Vm *vm, const u64 *args, u64 *ret) { gl_BindVertexArray(GL, U(0)); *ret = 0; }
static void h_glEnableVAA(Vm *vm, const u64 *args, u64 *ret) { gl_EnableVertexAttribArray(GL, U(0), 1); *ret = 0; }
static void h_glDisableVAA(Vm *vm, const u64 *args, u64 *ret) { gl_EnableVertexAttribArray(GL, U(0), 0); *ret = 0; }
static void h_glVAP(Vm *vm, const u64 *args, u64 *ret) { gl_VertexAttribPointer(GL, U(0), I(1), U(2), I(3), I(4), U(5), 0); *ret = 0; }
static void h_glVAIP(Vm *vm, const u64 *args, u64 *ret) { gl_VertexAttribPointer(GL, U(0), I(1), U(2), 0, I(3), U(4), 1); *ret = 0; }
static void h_glVADivisor(Vm *vm, const u64 *args, u64 *ret) { gl_VertexAttribDivisor(GL, U(0), U(1)); *ret = 0; }

static void h_glActiveTexture(Vm *vm, const u64 *args, u64 *ret) { gl_ActiveTexture(GL, U(0)); *ret = 0; }
static void h_glBindTexture(Vm *vm, const u64 *args, u64 *ret) { gl_BindTexture(GL, U(0), U(1)); *ret = 0; }
static void h_glPixelStorei(Vm *vm, const u64 *args, u64 *ret) { if (U(0) == 0x0CF5 && (I(1) == 1 || I(1) == 2 || I(1) == 4 || I(1) == 8)) APP->unpack_align = I(1); *ret = 0; }
static int tex_bytes(u32 w, u32 h, u32 fmt, u32 type, int align) {
    int n = fmt == 0x1908 ? 4 : fmt == 0x1907 ? 3 : fmt == 0x190A ? 2 : 1;
    int b = type == 0x1406 ? 4 : (type == 0x140B || type == 0x8D61 || type == 0x1403) ? 2 : 1;
    int row = w * n * b; if (align > 1) row = (row + align - 1) / align * align;
    return row * h;
}
#define TOOBIG(w, h) ((w) < 0 || (h) < 0 || (w) > GLSW_MAXDIM || (h) > GLSW_MAXDIM)      /* so sizes in bytes always fit */
static void h_glTexImage2D(Vm *vm, const u64 *args, u64 *ret) {
    int w = I(3), h = I(4); u32 fmt = U(6), type = U(7);
    *ret = 0; if (TOOBIG(w, h)) return;
    u8 *px = U(8) ? P(U(8), tex_bytes(w, h, fmt, type, APP->unpack_align)) : 0;
    gl_TexImage2D(GL, I(1), U(2), w, h, fmt, type, px, APP->unpack_align); *ret = 0;
}
static void h_glTexSubImage2D(Vm *vm, const u64 *args, u64 *ret) {
    int w = I(4), h = I(5); u32 fmt = U(6), type = U(7);
    *ret = 0; if (TOOBIG(w, h)) return;
    u8 *px = U(8) ? P(U(8), tex_bytes(w, h, fmt, type, APP->unpack_align)) : 0;
    gl_TexSubImage2D(GL, I(1), I(2), I(3), w, h, fmt, type, px, APP->unpack_align); *ret = 0;
}
static void h_glTexParameteri(Vm *vm, const u64 *args, u64 *ret) { gl_TexParameteri(GL, U(1), I(2)); *ret = 0; }
static void h_glCopyTexImage2D(Vm *vm, const u64 *args, u64 *ret) { gl_CopyTexImage2D(GL, U(2), I(3), I(4), I(5), I(6)); *ret = 0; }

static void h_glBindFramebuffer(Vm *vm, const u64 *args, u64 *ret) { gl_BindFramebuffer(GL, U(0), U(1)); *ret = 0; }
static void h_glBindRenderbuffer(Vm *vm, const u64 *args, u64 *ret) { gl_BindRenderbuffer(GL, U(1)); *ret = 0; }
static void h_glRenderbufferStorageMS(Vm *vm, const u64 *args, u64 *ret) { gl_RenderbufferStorage(GL, U(2), I(3), I(4)); *ret = 0; }
static void h_glFramebufferTexture2D(Vm *vm, const u64 *args, u64 *ret) { gl_FramebufferTexture2D(GL, U(1), U(3)); *ret = 0; }
static void h_glFramebufferRenderbuffer(Vm *vm, const u64 *args, u64 *ret) { gl_FramebufferRenderbuffer(GL, U(1), U(3)); *ret = 0; }
static void h_glCheckFramebufferStatus(Vm *vm, const u64 *args, u64 *ret) { (void)args; *ret = gl_CheckFramebufferStatus(GL); }
static void h_glReadPixels(Vm *vm, const u64 *args, u64 *ret) {
    *ret = 0; if (TOOBIG(I(2), I(3))) return;
    int w = I(2), h = I(3); u8 *out = P(U(6), w * h * (U(4) == 0x1907 ? 3 : 4));
    if (out) gl_ReadPixels(GL, I(0), I(1), w, h, U(4), U(5), out);
    *ret = 0;
}
static void h_glBlitFramebuffer(Vm *vm, const u64 *args, u64 *ret) { gl_BlitFramebuffer(GL, I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), U(8)); *ret = 0; }

static void h_glCreateShader(Vm *vm, const u64 *args, u64 *ret) { *ret = gl_CreateShader(GL, U(0)); }
static void h_glShaderSource(Vm *vm, const u64 *args, u64 *ret) {
    /* (shader, count, const char **strings, const int *lengths) */
    u32 count = U(1);
    int total = 0;
    for (u32 i = 0; i < count && i < 64; i++) {
        u8 *pp = P(U(2) + i * 4, 4); if (!pp) continue;
        u32 sp; memcpy(&sp, pp, 4);
        int len = -1;
        if (U(3)) { u8 *lp = P(U(3) + i * 4, 4); if (lp) memcpy(&len, lp, 4); }
        if (len < 0) { len = 0; while (len < 1 << 20 && P(sp + len, 1) && *P(sp + len, 1)) len++; }
        total = len > (1 << 20) - total ? 1 << 20 : total + len;
    }
    char *src = kmalloc(total + 1); int at = 0; *ret = 0;
    if (!src) return;
    for (u32 i = 0; i < count && i < 64; i++) {
        u8 *pp = P(U(2) + i * 4, 4); if (!pp) continue;
        u32 sp; memcpy(&sp, pp, 4);
        int len = -1;
        if (U(3)) { u8 *lp = P(U(3) + i * 4, 4); if (lp) memcpy(&len, lp, 4); }
        if (len < 0) { len = 0; while (len < 1 << 20 && P(sp + len, 1) && *P(sp + len, 1)) len++; }
        u8 *s = P(sp, len); if (s && len <= total - at) { memcpy(src + at, s, len); at += len; }
    }
    src[at] = 0;
    gl_ShaderSource(GL, U(0), src);
    kfree(src);
    *ret = 0;
}
static void h_glCompileShader(Vm *vm, const u64 *args, u64 *ret) { gl_CompileShader(GL, U(0)); *ret = 0; }
static void h_glGetShaderiv(Vm *vm, const u64 *args, u64 *ret) { put32(vm, U(2), (u32)gl_GetShaderiv(GL, U(0), U(1))); *ret = 0; }
static void log_out(Vm *vm, const char *log, u32 max, u32 lenp, u32 out) {
    int n = slen(log); if (max && (u32)n > max - 1) n = max - 1;
    if (out && max) { u8 *o = P(out, n + 1); if (o) { memcpy(o, log, n); o[n] = 0; } }
    if (lenp) put32(vm, lenp, n);
}
static void h_glGetShaderInfoLog(Vm *vm, const u64 *args, u64 *ret) { log_out(vm, gl_ShaderLog(GL, U(0)), U(1), U(2), U(3)); *ret = 0; }
static void h_glDeleteShader(Vm *vm, const u64 *args, u64 *ret) { gl_Delete(GL, GLO_SHADER, U(0)); *ret = 0; }
static void h_glCreateProgram(Vm *vm, const u64 *args, u64 *ret) { (void)args; *ret = gl_CreateProgram(GL); }
static void h_glAttachShader(Vm *vm, const u64 *args, u64 *ret) { gl_AttachShader(GL, U(0), U(1)); *ret = 0; }
static void h_glDetachShader(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = 0; }
static void h_glLinkProgram(Vm *vm, const u64 *args, u64 *ret) { gl_LinkProgram(GL, U(0)); *ret = 0; }
static void h_glGetProgramiv(Vm *vm, const u64 *args, u64 *ret) { put32(vm, U(2), (u32)gl_GetProgramiv(GL, U(0), U(1))); *ret = 0; }
static void h_glGetProgramInfoLog(Vm *vm, const u64 *args, u64 *ret) { log_out(vm, gl_ProgramLog(GL, U(0)), U(1), U(2), U(3)); *ret = 0; }
static void h_glUseProgram(Vm *vm, const u64 *args, u64 *ret) { gl_UseProgram(GL, U(0)); *ret = 0; }
static void h_glDeleteProgram(Vm *vm, const u64 *args, u64 *ret) { gl_Delete(GL, GLO_PROGRAM, U(0)); *ret = 0; }
static void h_glGetAttribLocation(Vm *vm, const u64 *args, u64 *ret) { char n[64]; cstr(vm, U(1), n, 64); *ret = (u32)gl_GetAttribLocation(GL, U(0), n); }
static void h_glGetUniformLocation(Vm *vm, const u64 *args, u64 *ret) { char n[64]; cstr(vm, U(1), n, 64); *ret = (u32)gl_GetUniformLocation(GL, U(0), n); }

static void unif(Vm *vm, const u64 *args, int comps, int isint) {
    int count = I(1); if (count < 0) count = 0; if (count > 1024 / comps) count = 1024 / comps;
    u8 *p = P(U(2), count * comps * 4);
    if (!p) return;
    if (isint) gl_Uniformi(GL, I(0), comps, count, (const int *)p); else gl_Uniformf(GL, I(0), comps, count, (const float *)p);
}
static void h_glUniform1fv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 1, 0); *ret = 0; }
static void h_glUniform2fv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 2, 0); *ret = 0; }
static void h_glUniform3fv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 3, 0); *ret = 0; }
static void h_glUniform4fv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 4, 0); *ret = 0; }
static void h_glUniform1iv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 1, 1); *ret = 0; }
static void h_glUniform2iv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 2, 1); *ret = 0; }
static void h_glUniform3iv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 3, 1); *ret = 0; }
static void h_glUniform4iv(Vm *vm, const u64 *args, u64 *ret) { unif(vm, args, 4, 1); *ret = 0; }
static void h_glUniform1i(Vm *vm, const u64 *args, u64 *ret) { int v = I(1); gl_Uniformi(GL, I(0), 1, 1, &v); *ret = 0; }
static void h_glUniformMatrix4fv(Vm *vm, const u64 *args, u64 *ret) {
    /* (location, count, transpose, value) */
    int count = I(1); if (count < 0) count = 0; if (count > 64) count = 64;
    u8 *p = P(U(3), count * 64);
    if (p) gl_Uniformf(GL, I(0), 16, count, (const float *)p);
    *ret = 0;
}
static void h_glDrawElementsInstanced(Vm *vm, const u64 *args, u64 *ret) { gl_DrawElements(GL, U(0), I(1), U(2), U(3), I(4)); *ret = 0; }

static void h_glGetIntegerv(Vm *vm, const u64 *args, u64 *ret) { put32(vm, U(1), (u32)gl_GetInteger(GL, U(0))); *ret = 0; }
static void h_glGetString(Vm *vm, const u64 *args, u64 *ret) {
    const char *s = U(0) == 0x1F02 ? "WebGL 1.0" : U(0) == 0x1F00 ? "Tandem" : U(0) == 0x1F01 ? "Tandem software renderer"
        : U(0) == 0x8B8C ? "WebGL GLSL ES 1.0" : "";
    int n = slen(s);
    u32 at = host_alloc(vm, n + 1);
    u8 *o = at ? P(at, n + 1) : 0;
    if (o) { memcpy(o, s, n); o[n] = 0; }
    *ret = at;
}

/* ---------------- WASI ---------------- */

#define WASI_ESUCCESS 0
#define WASI_EBADF 8
#define WASI_ENOENT 44
#define WASI_ENOSYS 52
#define WASI_EINVAL 28

static void w_fd_write(Vm *vm, const u64 *args, u64 *ret) {
    u32 fd = U(0), iovs = U(1), n = U(2), total = 0;
    for (u32 i = 0; i < n; i++) {
        u8 *e = P(iovs + i * 8, 8); if (!e) break;
        u32 buf, len; memcpy(&buf, e, 4); memcpy(&len, e + 4, 4);
        u8 *p = P(buf, len);
        if (!p) break;
        if (fd == 1 || fd == 2) { if (APP->out) APP->out(APP->ctx, (const char *)p, (int)len); }
        else if (wfs_write(APP, vm, fd, p, len) < 0) { *ret = WASI_EBADF; return; }
        total += len;
    }
    put32(vm, U(3), total);
    *ret = WASI_ESUCCESS;
}
static void w_clock(Vm *vm, const u64 *args, u64 *ret) {
    double t = APP->now ? APP->now(APP->ctx) : 0;
    u64 ns = U(0) == 0 && APP->wall ? APP->wall(APP->ctx) : (u64)(t * 1e9);
    put64(vm, U(2), ns);
    *ret = 0;
}
static void w_random(Vm *vm, const u64 *args, u64 *ret) {
    u8 *p = P(U(0), U(1));
    for (u32 i = 0; p && i < U(1); i++) p[i] = (u8)(APP->rand ? APP->rand(APP->ctx) : i * 77);
    *ret = 0;
}
static void w_args_sizes(Vm *vm, const u64 *args, u64 *ret) { put32(vm, U(0), 1); put32(vm, U(1), slen(APP->argv0) + 1); *ret = 0; }
static void w_args_get(Vm *vm, const u64 *args, u64 *ret) {
    int n = slen(APP->argv0);
    put32(vm, U(0), U(1));
    u8 *o = P(U(1), n + 1); if (o) { memcpy(o, APP->argv0, n); o[n] = 0; }
    *ret = 0;
}
static void w_env_sizes(Vm *vm, const u64 *args, u64 *ret) {
    int count = 0, bytes = 0;
    for (int i = 0; i < APP->nenv; i++) { count++; bytes += slen(APP->env[i]) + 1; }
    put32(vm, U(0), count); put32(vm, U(1), bytes); *ret = 0;
}
static void w_env_get(Vm *vm, const u64 *args, u64 *ret) {
    u32 at = U(1);
    for (int i = 0; i < APP->nenv; i++) {
        int n = slen(APP->env[i]);
        put32(vm, U(0) + i * 4, at);
        u8 *o = P(at, n + 1); if (o) { memcpy(o, APP->env[i], n); o[n] = 0; }
        at += n + 1;
    }
    *ret = 0;
}
static void w_exit(Vm *vm, const u64 *args, u64 *ret) { APP->exited = 1; APP->exit_code = I(0); wasm_trap(vm, "the program ended"); *ret = 0; }
static void w_yield(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = 0; }
static void w_poll(Vm *vm, const u64 *args, u64 *ret) { put32(vm, U(3), 0); *ret = 0; }

/* files: quadfs.c */
static void w_fd_read(Vm *vm, const u64 *args, u64 *ret) {
    u32 iovs = U(1), n = U(2), total = 0;
    for (u32 i = 0; i < n; i++) {
        u8 *e = P(iovs + i * 8, 8); if (!e) break;
        u32 buf, len; memcpy(&buf, e, 4); memcpy(&len, e + 4, 4);
        u8 *p = P(buf, len); if (!p) break;
        int r = wfs_read(APP, vm, U(0), p, len);
        if (r < 0) { *ret = WASI_EBADF; return; }
        total += r;
        if ((u32)r < len) break;
    }
    put32(vm, U(3), total);
    *ret = 0;
}
static void w_fd_close(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_close(APP, U(0)); }
static void w_fd_seek(Vm *vm, const u64 *args, u64 *ret) {
    u64 pos; int r = wfs_seek(APP, U(0), (long long)A(1), U(2), &pos);
    if (!r) put64(vm, U(3), pos);
    *ret = r;
}
static void w_fd_fdstat(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_fdstat(APP, vm, U(0), U(1)); }
static void w_fd_setflags(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = 0; }
static void w_fd_filestat(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_fd_filestat(APP, vm, U(0), U(1)); }
static void w_prestat(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_prestat(APP, vm, U(0), U(1)); }
static void w_prestat_name(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_prestat_name(APP, vm, U(0), U(1), U(2)); }
static void w_path_open(Vm *vm, const u64 *args, u64 *ret) {
    /* (dirfd, dirflags, path, path_len, oflags, rights_base(u64), rights_inh(u64), fdflags, *fd) */
    *ret = wfs_open(APP, vm, U(0), U(2), U(3), U(4), U(7), U(8));
}
static void w_path_filestat(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_path_filestat(APP, vm, U(0), U(2), U(3), U(4)); }
static void w_path_mkdir(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_mkdir(APP, vm, U(0), U(1), U(2)); }
static void w_path_unlink(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_unlink(APP, vm, U(0), U(1), U(2), 0); }
static void w_path_rmdir(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_unlink(APP, vm, U(0), U(1), U(2), 1); }
static void w_path_rename(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_rename(APP, vm, U(0), U(1), U(2), U(3), U(4), U(5)); }
static void w_readdir(Vm *vm, const u64 *args, u64 *ret) { *ret = wfs_readdir(APP, vm, U(0), U(1), U(2), A(3), U(4)); }
static void w_readlink(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = WASI_EINVAL; }

static void w_nosock(Vm *vm, const u64 *args, u64 *ret) { (void)vm; (void)args; *ret = WASI_ENOSYS; }      /* apps have no network yet */

static const HostDef HOSTS[] = {
    /* miniquad */
    {"console_log", h_console}, {"console_error", h_console}, {"console_warn", h_console}, {"console_info", h_console}, {"console_debug", h_console},
    {"init_webgl", h_init_webgl}, {"setup_canvas_size", h_setup_canvas}, {"canvas_width", h_canvas_w}, {"canvas_height", h_canvas_h},
    {"dpi_scale", h_dpi}, {"run_animation_loop", h_run_loop}, {"now", h_now}, {"sapp_schedule_update", h_noop},
    {"sapp_set_cursor_grab", h_cursor_grab}, {"sapp_set_cursor", h_noop}, {"sapp_set_fullscreen", h_fullscreen}, {"sapp_set_clipboard", h_clipboard},
    {"tandem_net_open", n_open}, {"tandem_net_state", n_state}, {"tandem_net_send", n_send}, {"tandem_net_recv", n_recv}, {"tandem_net_close", n_close},
    {"fs_get_buffer_size", h_fs_size}, {"fs_take_buffer", h_noop},
    /* WebGL */
    {"glClearColor", h_glClearColor}, {"glClear", h_glClear}, {"glClearDepthf", h_glClearDepthf}, {"glClearStencil", h_glClearStencil},
    {"glColorMask", h_glColorMask}, {"glViewport", h_glViewport}, {"glScissor", h_glScissor}, {"glEnable", h_glEnable}, {"glDisable", h_glDisable},
    {"glDepthFunc", h_glDepthFunc}, {"glFrontFace", h_glFrontFace}, {"glCullFace", h_glCullFace}, {"glBlendFuncSeparate", h_glBlendFuncSeparate},
    {"glBlendFunc", h_glBlendFunc}, {"glBlendEquationSeparate", h_glBlendEquationSeparate}, {"glStencilOpSeparate", h_noop},
    {"glStencilFuncSeparate", h_noop}, {"glStencilMaskSeparate", h_noop}, {"glFlush", h_noop}, {"glFinish", h_noop},
    {"glGenBuffers", h_glGenBuffers}, {"glGenTextures", h_glGenTextures}, {"glGenFramebuffers", h_glGenFramebuffers},
    {"glGenRenderbuffers", h_glGenRenderbuffers}, {"glGenVertexArrays", h_glGenVertexArrays}, {"glGenQueries", h_glGenQueries},
    {"glDeleteBuffers", h_glDeleteBuffers}, {"glDeleteTextures", h_glDeleteTextures}, {"glDeleteFramebuffers", h_glDeleteFramebuffers},
    {"glDeleteRenderbuffers", h_glDeleteRenderbuffers}, {"glBindBuffer", h_glBindBuffer}, {"glBufferData", h_glBufferData},
    {"glBufferSubData", h_glBufferSubData}, {"glBindVertexArray", h_glBindVertexArray}, {"glEnableVertexAttribArray", h_glEnableVAA},
    {"glDisableVertexAttribArray", h_glDisableVAA}, {"glVertexAttribPointer", h_glVAP}, {"glVertexAttribIPointer", h_glVAIP},
    {"glVertexAttribDivisor", h_glVADivisor}, {"glActiveTexture", h_glActiveTexture}, {"glBindTexture", h_glBindTexture},
    {"glPixelStorei", h_glPixelStorei}, {"glTexImage2D", h_glTexImage2D}, {"glTexSubImage2D", h_glTexSubImage2D},
    {"glTexParameteri", h_glTexParameteri}, {"glCopyTexImage2D", h_glCopyTexImage2D}, {"glGenerateMipmap", h_noop},
    {"glBindFramebuffer", h_glBindFramebuffer}, {"glBindRenderbuffer", h_glBindRenderbuffer},
    {"glRenderbufferStorageMultisample", h_glRenderbufferStorageMS}, {"glFramebufferTexture2D", h_glFramebufferTexture2D},
    {"glFramebufferRenderbuffer", h_glFramebufferRenderbuffer}, {"glCheckFramebufferStatus", h_glCheckFramebufferStatus},
    {"glDrawBuffers", h_noop}, {"glReadBuffer", h_noop}, {"glReadPixels", h_glReadPixels}, {"glBlitFramebuffer", h_glBlitFramebuffer},
    {"glCreateShader", h_glCreateShader}, {"glShaderSource", h_glShaderSource}, {"glCompileShader", h_glCompileShader},
    {"glGetShaderiv", h_glGetShaderiv}, {"glGetShaderInfoLog", h_glGetShaderInfoLog}, {"glDeleteShader", h_glDeleteShader},
    {"glCreateProgram", h_glCreateProgram}, {"glAttachShader", h_glAttachShader}, {"glDetachShader", h_glDetachShader},
    {"glLinkProgram", h_glLinkProgram}, {"glGetProgramiv", h_glGetProgramiv}, {"glGetProgramInfoLog", h_glGetProgramInfoLog},
    {"glUseProgram", h_glUseProgram}, {"glDeleteProgram", h_glDeleteProgram}, {"glGetAttribLocation", h_glGetAttribLocation},
    {"glGetUniformLocation", h_glGetUniformLocation}, {"glUniform1fv", h_glUniform1fv}, {"glUniform2fv", h_glUniform2fv},
    {"glUniform3fv", h_glUniform3fv}, {"glUniform4fv", h_glUniform4fv}, {"glUniform1iv", h_glUniform1iv}, {"glUniform2iv", h_glUniform2iv},
    {"glUniform3iv", h_glUniform3iv}, {"glUniform4iv", h_glUniform4iv}, {"glUniform1i", h_glUniform1i},
    {"glUniformMatrix4fv", h_glUniformMatrix4fv}, {"glDrawElementsInstanced", h_glDrawElementsInstanced},
    {"glGetIntegerv", h_glGetIntegerv}, {"glGetString", h_glGetString}, {"glBeginQuery", h_noop}, {"glEndQuery", h_noop},
    /* WASI */
    {"fd_write", w_fd_write}, {"fd_read", w_fd_read}, {"fd_close", w_fd_close}, {"fd_seek", w_fd_seek},
    {"fd_fdstat_get", w_fd_fdstat}, {"fd_fdstat_set_flags", w_fd_setflags}, {"fd_filestat_get", w_fd_filestat},
    {"fd_prestat_get", w_prestat}, {"fd_prestat_dir_name", w_prestat_name}, {"fd_readdir", w_readdir},
    {"path_open", w_path_open}, {"path_filestat_get", w_path_filestat}, {"path_create_directory", w_path_mkdir},
    {"path_unlink_file", w_path_unlink}, {"path_remove_directory", w_path_rmdir}, {"path_rename", w_path_rename},
    {"path_readlink", w_readlink}, {"clock_time_get", w_clock}, {"random_get", w_random}, {"args_sizes_get", w_args_sizes},
    {"args_get", w_args_get}, {"environ_sizes_get", w_env_sizes}, {"environ_get", w_env_get}, {"proc_exit", w_exit},
    {"sock_accept", w_nosock}, {"sock_recv", w_nosock}, {"sock_send", w_nosock}, {"sock_shutdown", w_nosock},
    {"sched_yield", w_yield}, {"poll_oneoff", w_poll},
};

const HostDef *quad_hosts(int *n) { *n = sizeof HOSTS / sizeof HOSTS[0]; return HOSTS; }
