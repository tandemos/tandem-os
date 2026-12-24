/* Throws nonsense at the OpenGL ES driver and the shader compiler: an app must not be able to hurt the kernel with them.
 *   cc -fsanitize=address,bounds -g -O1 -w -Ikernel -DTANDEM_VERSION='""' tools/gltest/fuzzes.c kernel/compat/kmath.c -o build/glesfuzz && build/glesfuzz SEED SECONDS */
int cores(void) { return 4; } void spread(int n, void (*fn)(void *, int), void *arg) { while (n--) fn(arg, n); }        /* strips in the wrong order, to find anything that depends on it */
#include "../../kernel/glsl.c"
#undef P
#include "../../kernel/glsw.c"
void *calloc(size_t, size_t); void free(void *); int printf(const char *, ...); long time(long *); int atoi(const char *); int vsnprintf(char *, size_t, const char *, va_list); unsigned long long clock_gettime_nsec_np(int); int fflush(void *);
static u64 mem_; void *kmalloc(u32 n) { return n > 300u << 20 ? 0 : calloc(1, n ? n : 1); } void kfree(void *p) { free(p); } u64 plat_ns(void) { return clock_gettime_nsec_np(8); }
void klog(const char *f, ...) {} int slen(const char *s) { int n = 0; while (s[n]) n++; return n; } int scmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (u8)*a - (u8)*b; } void scpy(char *d, const char *s, int n) { int i = 0; for (; i < n - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }
int sncmp(const char *a, const char *b, int n) { for (; n > 0; n--, a++, b++) { if (*a != *b) return (u8)*a - (u8)*b; if (!*a) return 0; } return 0; } int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; } int katoi(const char *s) { return atoi(s); } int fmt(char *b, int n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r; }
static u32 s_; static u32 R(void) { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return s_; }
static const char *T[] = {"float ", "vec2 ", "vec3 ", "vec4 ", "mat4 ", "mat2 ", "int ", "bool ", "sampler2D ", "a", "b", "c", "f", "uv", "p", "[", "]", "(", ")", "{", "}", ";", ";", ",", "=", "+", "-", "*", "/", "<", ">", "==", "&&", "||", "?", ":", ".x", ".xyz", ".wzyx", ".rg", "++", "--", "+=", "1.0", "0.5", "3", "60000", "-1", "1e30", "if", "else", "for", "while", "do", "return ", "break;", "discard;", "gl_FragColor", "gl_Position", "gl_FragData[0]", "texture2D(", "sin(", "mix(", "clamp(", "dot(", "normalize(", "vec4(", "vec2(", "mat4(", "\n#define a ", "\n#define Q aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n", "Q", "\n#ifdef a\n", "\n#endif\n", "uniform ", "varying ", "attribute ", "const ", "precision mediump float;", "void main(){", "/*", "*/", "//", "struct "};
static const char *GOOD[] = {"attribute vec3 position; attribute vec2 texcoord; attribute vec4 color0; varying lowp vec2 uv; varying lowp vec4 color; uniform mat4 Model; uniform mat4 Projection; void main() { gl_Position = Projection * Model * vec4(position, 1); color = color0 / 255.0; uv = texcoord; }",
    "varying lowp vec4 color; varying lowp vec2 uv; uniform sampler2D Texture; void main() { gl_FragColor = color * texture2D(Texture, uv); }", "precision mediump float; varying vec2 uv; uniform float t[40]; float f(float a, inout vec3 b) { b.x += a; if (a > 3.0) return a; return f(a + 1.0, b); } void main() { vec3 c = vec3(0.0); float s = 0.0; for (int i = 0; i < 40; i++) { s += t[i] * sin(uv.x * float(i)); } c[int(s)] = f(s, c); gl_FragColor = vec4(c, 1.0); }",
    "attribute vec4 a; varying vec2 uv; uniform mat4 m; float g[100]; void main() { g[1] = 2.0; g[99] = a.x; mat4 q = m; q[1][2] = 3.0; q[2].xy = a.zw; uv = a.xy * g[int(a.z)]; gl_Position = q * a; }", "precision highp float; varying vec2 uv; void main() { float x = 0.0; while (true) { x += 1.0; while (true) { x -= 1.0; } } gl_FragColor = vec4(x); }"};
static char src[40000];
static const char *shader(void) {
    int n = 0; if (R() % 40 == 0) { int c = "(-{!["[R() % 5], k = 100 + R() % 9000; const char *h = "precision mediump float; void main() { float x = "; while (*h) src[n++] = *h++; while (k--) src[n++] = (char)c; src[n] = 0; return src; }
    if (R() % 40 == 0) { const char *h = "precision mediump float; void main() { float x = 1.0"; while (*h) src[n++] = *h++; for (int k = R() % 3000; k--;) { src[n++] = '+'; src[n++] = '2'; } h = "; gl_FragColor = vec4(x); }"; while (*h) src[n++] = *h++; src[n] = 0; return src; }
    if (R() % 3) { const char *g = GOOD[R() % 5]; int e = R() % 6; for (int i = 0; g[i]; i++) { if (e && R() % 120 == 0) { const char *t = T[R() % (sizeof T / 8)]; while (*t) src[n++] = *t++; if (R() & 1) while (g[i + 1] && g[i] != ' ') i++; continue; } src[n++] = g[i]; } }
    else for (int k = R() % 300; k--;) { const char *t = T[R() % (sizeof T / 8)]; while (*t) src[n++] = *t++; }
    src[n] = 0; return src;
}
static const u32 E[] = {0xDE1, 0x8892, 0x8893, 0x8D40, 0x8CA8, 0x8CA9, 0x8CE0, 0x8D00, 0x821A, 0x1907, 0x1908, 0x1909, 0x190A, 0x1906, 0x1903, 0x1902, 0x81A5, 0x88F0, 0x1401, 0x1406, 0x1403, 0x1405, 0x140B, 0x2600, 0x2601, 0x2703, 0x2800, 0x2801, 0x2802, 0x2803, 0x2901, 0x812F, 0xB71, 0xBE2, 0xB44, 0xC11, 0x302, 0x303, 0x203, 0x207, 0x4000, 0x4100, 0x8058, 0x8229};
static int I_(void) { switch (R() % 7) { case 0: return (int)R(); case 1: return (int)E[R() % (sizeof E / 4)]; case 2: return -(int)(R() % 9); default: return (int)(R() % 40); } }
static u8 blob[1 << 20];
int main(int ac, char **av) {
    s_ = (u32)atoi(av[1]) * 7919 + 1; long end = time(0) + atoi(av[2]); u64 n = 0, ok = 0, worst = 0, linked = 0; for (u32 i = 0; i < sizeof blob; i++) blob[i] = (u8)R();
    while (time(0) < end) {
        GLCtx *g = glsw_new(1 + R() % 80, 1 + R() % 80); u32 o[GLO_KINDS][6] = {{0}};
        for (int k = 0; k < GLO_KINDS; k++) for (int i = 0; i < 6; i++) o[k][i] = k == GLO_SHADER ? gl_CreateShader(g, i & 1 ? 0x8B30 : 0x8B31) : gl_Gen(g, k);
        for (int k = 0; k < 1500; k++, n++) {
            #define ANY(k) (R() % 20 ? o[k][R() % 6] : (u32)I_())
            u64 t = plat_ns(); int op = R() % 34;
            switch (op) {
            case 0: { u32 id = ANY(GLO_SHADER); gl_ShaderSource(g, id, shader()); gl_CompileShader(g, id); ok += gl_GetShaderiv(g, id, 0x8B81) != 0; break; }
            case 1: case 2: { u32 p = ANY(GLO_PROGRAM); int q = R() % 3; if (!q) { gl_ShaderSource(g, o[2 + 4][0], GOOD[0]); gl_ShaderSource(g, o[GLO_SHADER][1], GOOD[1 + R() % 2]); } gl_AttachShader(g, p, o[GLO_SHADER][R() % 3 * 2]); gl_AttachShader(g, p, o[GLO_SHADER][R() % 3 * 2 + 1]); gl_LinkProgram(g, p); linked += gl_GetProgramiv(g, p, 0x8B82); gl_UseProgram(g, p); break; }
            case 3: gl_BindBuffer(g, E[1 + R() % 2], ANY(GLO_BUFFER)); break; case 4: gl_BufferData(g, E[1 + R() % 2], R() % 20 ? R() % 4000 : (u32)I_() % (1 << 20), blob); break; case 5: gl_BufferSubData(g, E[1 + R() % 2], (u32)I_(), R() % 3000, blob); break;
            case 6: case 7: gl_EnableVertexAttribArray(g, (u32)R() % 18, R() % 5 != 0); gl_VertexAttribPointer(g, R() % 18, R() % 9 ? 1 + R() % 4 : I_(), E[18 + R() % 5], R() & 1, R() % 6 ? R() % 40 : I_(), R() % 6 ? R() % 200 : (u32)I_(), R() & 1); break;
            case 8: gl_BindTexture(g, 0xDE1, ANY(GLO_TEXTURE)); gl_ActiveTexture(g, 0x84C0 + R() % 20); break;
            case 9: { int w = R() % 9 ? R() % 60 : I_(), h = R() % 9 ? R() % 60 : I_(); gl_TexImage2D(g, R() % 9 ? 0 : I_(), E[9 + R() % 9], w, h, E[9 + R() % 7], E[18 + R() % 5], (u32)w < 100 && (u32)h < 100 && R() % 5 ? blob : 0, 1 << R() % 4); break; }
            case 10: gl_TexSubImage2D(g, 0, I_(), I_(), R() % 60, R() % 60, E[9 + R() % 7], E[18 + R() % 5], blob, 1 << R() % 4); break; case 11: gl_TexParameteri(g, E[26 + R() % 4], (int)E[23 + R() % 9]); break; case 12: gl_CopyTexImage2D(g, 0x1908, I_(), I_(), R() % 9 ? R() % 70 : I_(), R() % 9 ? R() % 70 : I_()); break;
            case 13: gl_BindFramebuffer(g, E[3 + R() % 3], R() % 3 ? 0 : ANY(GLO_FRAMEBUFFER)); break; case 14: gl_BindRenderbuffer(g, ANY(GLO_RENDERBUFFER)); gl_RenderbufferStorage(g, E[14 + R() % 4], R() % 9 ? R() % 70 : I_(), R() % 9 ? R() % 70 : I_()); break; case 15: gl_FramebufferTexture2D(g, E[6 + R() % 3], ANY(GLO_TEXTURE)); break; case 16: gl_FramebufferRenderbuffer(g, E[6 + R() % 3], ANY(GLO_RENDERBUFFER)); break;
            case 17: gl_ReadPixels(g, I_(), I_(), R() % 200, R() % 200, 0x1908, 0x1401, blob); break; case 18: gl_BlitFramebuffer(g, R() % 90, R() % 90, I_() % 500, I_() % 500, R() % 90, R() % 90, I_() % 500, I_() % 500, 0x4000); break;
            case 19: gl_Viewport(g, R() % 5 ? 0 : I_(), R() % 5 ? 0 : I_(), R() % 5 ? 80 : I_(), R() % 5 ? 80 : I_()); break; case 20: gl_Scissor(g, I_(), I_(), I_(), I_()); break; case 21: gl_Enable(g, E[32 + R() % 4], R() & 1); break; case 22: gl_Clear(g, 0x4100); break; case 23: gl_BlendFuncSeparate(g, E[36 + R() % 2], E[36 + R() % 2], 1, 0); break; case 24: gl_DepthFunc(g, E[38 + R() % 2]); break;
            case 25: { float v[256]; for (int i = 0; i < 256; i++) v[i] = R() % 9 ? (float)(int)(R() % 400) / 100 - 2 : *(float *)(blob + R() % 9999 * 4); gl_Uniformf(g, I_(), 1 + R() % 4, R() % 60, v); gl_Uniformi(g, I_(), 1, R() % 3, (int *)v); break; } case 26: gl_GetUniformLocation(g, ANY(GLO_PROGRAM), "t[999999]"); break; case 27: if (R() % 6 == 0) { int k2 = R() % GLO_KINDS, i = R() % 6; gl_Delete(g, k2, o[k2][i]); o[k2][i] = k2 == GLO_SHADER ? gl_CreateShader(g, i & 1 ? 0x8B30 : 0x8B31) : gl_Gen(g, k2); } break;
            case 28: case 29: case 30: gl_DrawArrays(g, R() % 8, R() % 5 ? R() % 20 : I_(), R() % 9 ? R() % 60 : I_(), R() % 9 ? 1 : I_()); break; case 31: case 32: gl_DrawElements(g, R() % 8, R() % 9 ? R() % 90 : I_(), E[18 + R() % 5], R() % 5 ? R() % 50 : (u32)I_(), R() % 9 ? 1 : I_()); break; case 33: gl_BindVertexArray(g, R() & 1 ? 0 : ANY(GLO_VAO)); break;
            }
            t = (plat_ns() - t) / 1000000; if (t > worst) { worst = t; printf("slowest so far: op %d, %llu ms\n", op, t); fflush(0); }
        }
        glsw_free(g);
    }
    printf("fine: %llu commands, %llu shaders compiled, %llu programs linked\n", n, ok, linked); return 0;
}
