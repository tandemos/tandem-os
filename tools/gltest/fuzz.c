/* Throws nonsense at the OpenGL engine: a program must not be able to hurt the kernel with it.
 *   cc -fsanitize=address,bounds -g -O1 -w -Ikernel -DTANDEM_VERSION='""' tools/gltest/fuzz.c kernel/compat/kmath.c -o build/glfuzz && build/glfuzz SEED SECONDS */
#define GL_ALONE
#include "../../kernel/compat/gl.c"
void *calloc(size_t, size_t); void free(void *); int printf(const char *, ...); long time(long *); int atoi(const char *);
void *kmalloc(u32 n) { return n > 64u << 20 ? 0 : calloc(1, n ? n : 1); } void kfree(void *p) { free(p); }
int fflush(void *); static u64 worst, T, P; static u32 s; static u32 r(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static float rf(void) { union { u32 i; float f; } u; switch (r() % 8) { case 0: u.i = r(); return u.f; case 1: return 0; case 2: return (float)(int)r(); case 3: return 1e30f; default: return (float)(int)(r() % 2000) / 500.f - 2; } }
static const int en[] = {0x200, 0x203, 0x207, 0x302, 0x303, 0x404, 0x405, 0x408, 0x900, 0x901, 0x1200, 0x1201, 0x1203, 0x1206, 0x1700, 0x1701, 0x1702, 0x1B00, 0x1B01, 0x1B02, 0x1D00, 0x1E01, 0x1E02, 0x2100, 0x2101, 0xBE2, 0x2200, 0x2400, 0x2402, 0x2500, 0x2501, 0x2600, 0x2601, 0x2700, 0x2703, 0x2800, 0x2801, 0x2802, 0x2803, 0x2900, 0x2901, 0x812D, 0x812F, 0x8370, 0xDE0, 0xDE1, 0xB65, 0xB66, 0x4500, 0xFFFFF};
static int ri(void) { switch (r() % 6) { case 0: return (int)r(); case 1: return en[r() % (sizeof en / 4)]; case 2: return -(int)(r() % 20); default: return (int)(r() % 70); } }
static int rd(void *u, u64 a, void *b, u32 n) { for (u32 i = 0; i < n; i++) ((u8 *)b)[i] = (u8)r(); return r() % 50 != 0; }
int main(int ac, char **av) {
    s = (u32)atoi(av[1]) * 7919 + 1; long end = time(0) + atoi(av[2]); u64 n = 0; Gl *c = 0;
    while (time(0) < end) {
        if (c) { T += c->tris; P += c->pix; gl_free(c); } c = gl_new(rd, 0); gl_size(c, 1 + r() % 90, 1 + r() % 90);
        for (int k = 0; k < 4000 && (k % 16 || time(0) < end); k++, n++) {
            union { int i[4200]; float f[4200]; } a; int op = (int)(r() % (OP_RECT + 1)), l = 24;
            if (k % 25 == 0) { int v[4] = {0, 0, c->w, c->h}; float m[16]; gl_ident(m); m[0] = m[5] = m[10] = .3f; gl_do(c, OP_VIEWPORT, v, 4); gl_do(c, OP_SCISSOR, v, 4); gl_do(c, OP_LOADM, m, 16); int e = E_CULL; if (r() & 1) gl_do(c, OP_DISABLE, &e, 1); gl_do(c, OP_FINISH, 0, 0); }
            for (int i = 0; i < 24; i++) if (r() & 1) a.i[i] = ri(); else a.f[i] = rf();
            if (r() % 3 == 0) op = r() & 1 ? OP_VERTEX : OP_BEGIN;
            if (op == OP_VERTEX && r() % 4) { for (int i = 0; i < 3; i++) a.f[i] = (float)(int)(r() % 1200) / 100.f - 6; a.f[3] = 1; } else if (op == OP_VERTEX || op == OP_LOADM || op == OP_MULTM) for (int i = 0; i < 16; i++) a.f[i] = rf();
            if (op == OP_BEGIN) a.i[0] = (int)(r() % 11); if (op == OP_ENABLE || op == OP_DISABLE) a.i[0] = (int)(r() % E_OTHER);
            if (op == OP_TEXIMG) { a.i[2] = 1 + r() % 6; a.i[1] = r() % 13; a.i[3] = r() % 64; a.i[4] = r() % 64; l = 4200; } if (op == OP_TEXSUB) { a.i[4] = r() % 64; a.i[5] = r() % 64; l = 4200; } if (op == OP_DRAWPIX) { a.i[0] = r() % 64; a.i[1] = r() % 64; l = 4200; } if (op == OP_BITMAP) { a.i[0] = r() % 64; a.i[1] = r() % 64; l = 4200; }
            if (op == OP_COPYTEX) { a.i[2] = 1 + r() % 6; a.i[5] = r() % 64; a.i[6] = r() % 64; } if (op == OP_COPYSUB) { a.i[6] = r() % 64; a.i[7] = r() % 64; }
            switch (r() % 40) {
            case 0: gl_newlist(c, ri(), r() & 1 ? 0x1300 : 0x1301); continue; case 1: gl_endlist(c); continue; case 2: gl_del(c, r() % 3, ri()); continue; case 3: gl_gen(c, r() % 3, ri()); continue; case 4: gl_size(c, 1 + r() % 90, 1 + r() % 90); continue;
            case 5: { static const int ty[] = {0x1400, 0x1401, 0x1402, 0x1403, 0x1404, 0x1405, 0x1406, 0x140A}; Arr *q[4] = {&c->av, &c->an, &c->ac, &c->at}; *q[r() % 4] = (Arr){1, 1 + r() % 4, ty[r() % 8], ri(), r(), 0}; continue; } case 6: gl_draw(c, r() % 11, ri(), r() % 100, 0, 0, 0); continue; case 7: gl_draw(c, r() % 11, 0, r() % 3000, 0x1401 + r() % 3 * 2, r(), 1); continue;
            case 8: { static const int fm[] = {0x1903, 0x1906, 0x1907, 0x1908, 0x1909, 0x190A, 0x80E0, 0x80E1}, ty[] = {0x1401, 0x1406, 0x8363, 0x8033, 0x8367, 0x1403}; c->urow = r() % 100; kfree(gl_unpack(c, r() % 64, r() % 64, fm[r() % 8], ty[r() % 6], 1, r() % 7)); continue; } }
            { extern unsigned long long clock_gettime_nsec_np(int); u64 t = clock_gettime_nsec_np(8), p = c->pix; int lv = c->lcur; gl_do(c, op, &a, l); t = (clock_gettime_nsec_np(8) - t) / 1000000; if (t > worst) { worst = t; printf("slowest so far: op %d, %llu ms, %llu pixels, left %d, %dx%d\n", op, t, c->pix - p, c->left, c->w, c->h); fflush(0); } }
        }
    }
    gl_free(c); printf("fine: %llu commands, %llu triangles, %llu pixels\n", n, T, P); return 0;
}
