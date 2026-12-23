/* Makes random WebAssembly programs and runs each in the plain interpreter and in the fast engine: results, memory, globals and errors must be
 * the same. Then it breaks bytes in them: the fast engine has to refuse or run them without touching anything it shouldn't (built with
 * AddressSanitizer). tools/wasmtest/run.sh [seed] [seconds] */
#define wasm_load slow_load
#define wasm_call slow_call
#define wasm_free slow_free
#define wasm_ptr slow_ptr
#define wasm_grow slow_grow
#define wasm_trap slow_trap
#define WASM_SLOW
#include "../../kernel/wasm.c"
#undef wasm_load
#undef wasm_call
#undef wasm_free
#undef wasm_ptr
#undef wasm_grow
#undef wasm_trap
#undef NULL
int printf(const char *, ...); void *malloc(size_t); void free(void *), abort(void); unsigned long long strtoull(const char *, char **, int); double atof(const char *); unsigned long clock(void); typedef struct FILE FILE; FILE *fopen(const char *, const char *); size_t fwrite(const void *, size_t, size_t, FILE *); int fclose(FILE *), strcmp(const char *, const char *);
#define CLOCKS_PER_SEC 1000000
typedef unsigned long clock_t;
int wasm_load(Vm *, const u8 *, u32, const HostDef *, int); int wasm_call(Vm *, const char *, const u64 *, int, u64 *); void wasm_free(Vm *); void wasm_trap(Vm *, const char *);
void *kmalloc(u32 n) { return malloc(n); } void kfree(void *p) { free(p); }
static u64 rs = 1; static u32 rr(u32 n) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (u32)(rs >> 20) % n; }
static u8 o[1 << 20]; static u32 n; static void b(int v) { if (n < sizeof o - 64) o[n++] = (u8)v; }
static void leb(u32 v) { do { u8 c = v & 127; v >>= 7; b(c | (v ? 128 : 0)); } while (v); }
static void sleb(long long v) { for (;;) { u8 c = v & 127; v >>= 7; if ((v == 0 && !(c & 64)) || (v == -1 && (c & 64))) { b(c); return; } b(c | 128); } }
enum { I, L, F, D }; static const u8 ty[4] = {0x7F, 0x7E, 0x7D, 0x7C};
#define NF 5
static int loc[12] = {I, L, F, D, I, I, L, F, D, I, I, I};     /* 0..3 are the parameters, 11 counts loops */
static struct { int res, loop; } bl[64]; static int nb, fno, left;
static void expr(int t, int d);
static void konst(int t) {
    static const long long odd[] = {0, 1, -1, 2, 31, 32, 63, 64, 127, 128, 255, 256, 65535, 65536, 2147483647, -2147483648ll, 4294967295ll, 9223372036854775807ll, -9223372036854775807ll - 1};
    long long v = rr(3) ? odd[rr(19)] : (long long)(rs * 7);
    if (t == I) { b(0x41); sleb((int)v); } else if (t == L) { b(0x42); sleb(v); }
    else if (t == F) { float f = rr(4) ? (float)(int)rr(2000) / 8 - 100 : (float)v; b(0x43); u8 q[4]; memcpy(q, &f, 4); for (int i = 0; i < 4; i++) b(q[i]); }
    else { double f = rr(4) ? (double)(int)rr(2000) / 8 - 100 : (double)v; b(0x44); u8 q[8]; memcpy(q, &f, 8); for (int i = 0; i < 8; i++) b(q[i]); }
}
static int pickloc(int t) { int k; do k = rr(11); while (loc[k] != t); return k; }
static void addr(int d) { expr(I, d - 1); if (rr(400)) { b(0x41); sleb(0xF000); b(0x71); } }
static void stmt(int d) {
    if (--left < 0) return;
    int t = rr(4);
    switch (rr(12)) {
    case 0: case 1: case 2: expr(t, d); b(0x21); leb(pickloc(t)); break;
    case 3: addr(d); expr(t, d - 1); { static const u8 op[4][5] = {{0x36, 0x3A, 0x3B, 0x36, 0x36}, {0x37, 0x3C, 0x3D, 0x3E, 0x37}, {0x38, 0x38, 0x38, 0x38, 0x38}, {0x39, 0x39, 0x39, 0x39, 0x39}}; b(op[t][rr(5)]); b(0); leb(rr(200) ? rr(200) : rr(70000)); } break;
    case 4: if (nb < 40 && d > 0) { b(0x02); b(0x40); bl[nb].res = -1; bl[nb++].loop = 0; for (int i = rr(4); i >= 0; i--) stmt(d - 1); nb--; b(0x0B); } break;
    case 5: if (nb < 40 && d > 0) { expr(I, d - 1); b(0x04); b(0x40); bl[nb].res = -1; bl[nb++].loop = 0; for (int i = rr(3); i >= 0; i--) stmt(d - 1); if (rr(2)) { b(0x05); for (int i = rr(3); i >= 0; i--) stmt(d - 1); } nb--; b(0x0B); } break;
    case 6: if (nb < 40 && d > 0) {                  /* a loop that ends: local 11 only ever goes down */
        b(0x03); b(0x40); bl[nb].res = -1; bl[nb++].loop = 1; for (int i = rr(3); i >= 0; i--) stmt(d - 1);
        b(0x20); leb(11); b(0x41); sleb(1); b(0x6B); b(0x22); leb(11); b(0x41); sleb(0); b(0x4A); b(0x0D); leb(0); nb--; b(0x0B); } break;
    case 7: { int k = rr(nb); if (bl[k].res < 0 && !bl[k].loop) { expr(I, d - 1); b(0x0D); leb(nb - 1 - k); } } break;
    case 8: expr(t, d); b(0x24); leb(t); break;
    case 9: { int k = rr(nb), k2 = rr(nb); if (bl[k].res < 0 && !bl[k].loop && bl[k2].res < 0 && !bl[k2].loop && nb < 40) { b(0x02); b(0x40); nb++; bl[nb - 1].res = -1; bl[nb - 1].loop = 0; expr(I, d - 1); b(0x0E); leb(2); leb(0); leb(nb - 1 - k); leb(nb - 1 - k2); if (rr(2)) { b(0x1A); b(0x6A); } nb--; b(0x0B); } } break;
    case 10: expr(t, d); b(0x1A); break;
    case 11: if (!rr(6)) { addr(d); addr(d); b(0x41); sleb(rr(300)); b(0xFC); if (rr(2)) { leb(10); b(0); b(0); } else { leb(11); b(0); } } break;
    }
}
static void expr(int t, int d) {
    left--;
    if (d <= 0 || left < 0) { if (rr(2)) konst(t); else { b(0x20); leb(pickloc(t)); } return; }
    static const u8 i2[] = {0x6A, 0x6B, 0x6C, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x6D, 0x6E, 0x6F, 0x70}, lc[] = {0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A},
        l2[] = {0x7C, 0x7D, 0x7E, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x7F, 0x80, 0x81, 0x82};
    switch (rr(14)) {
    case 0: case 1: case 2: expr(t, d - 1); expr(t, d - 1); b(t == I ? i2[rr(rr(60) ? 21 : 25)] : t == L ? l2[rr(rr(60) ? 11 : 15)] : (t == F ? 0x92 : 0xA0) + rr(7)); return;
    case 3: case 4: b(0x20); leb(pickloc(t)); return;
    case 5: expr(t, d - 1); b(0x22); leb(pickloc(t)); return;
    case 6: addr(d); { static const u8 op[4][7] = {{0x28, 0x2C, 0x2D, 0x2E, 0x2F, 0x28, 0x28}, {0x29, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35}, {0x2A, 0x2A, 0x2A, 0x2A, 0x2A, 0x2A, 0x2A}, {0x2B, 0x2B, 0x2B, 0x2B, 0x2B, 0x2B, 0x2B}}; b(op[t][rr(7)]); b(0); leb(rr(200) ? rr(200) : rr(70000)); } return;
    case 7: expr(t, d - 1); expr(t, d - 1); expr(I, d - 1); b(0x1B); return;
    case 8: if (nb < 40) { b(0x02); b(ty[t]); bl[nb].res = t; bl[nb++].loop = 0; if (rr(2)) stmt(d - 1); expr(t, d - 1); if (rr(2)) { expr(I, d - 1); b(0x0D); leb(0); } if (!rr(4)) { b(0x0C); leb(0); expr(t, 0); } nb--; b(0x0B); return; } break;
    case 9: if (nb < 40) { expr(I, d - 1); b(0x04); b(ty[t]); bl[nb].res = t; bl[nb++].loop = 0; if (rr(2)) stmt(d - 1); expr(t, d - 1); b(0x05); expr(t, d - 1); nb--; b(0x0B); return; } break;
    case 10: if (fno + 1 < NF) { for (int k = 0; k < 4; k++) expr(k, d - 2); int f = fno + 1 + rr(NF - fno - 1); if (rr(2)) { b(0x10); leb(f); } else { b(0x41); sleb(rr(400) ? f : (int)rr(20)); b(0x11); leb(f & 3); b(0); } if ((f & 3) == t) return; b(0x1A); } break;
    case 11: b(0x23); leb(t); return;
    case 12:
        if (t == I) switch (rr(7)) { case 0: expr(L, d - 1); b(0xA7); return; case 1: expr(F, d - 1); expr(F, d - 1); b(0x5B + rr(6)); return; case 2: expr(D, d - 1); expr(D, d - 1); b(0x61 + rr(6)); return; case 3: expr(L, d - 1); expr(L, d - 1); b(lc[rr(10)]); return; case 4: expr(L, d - 1); b(0x50); return; case 5: { int q = rr(2); expr(q ? D : F, d - 1); if (rr(60)) { b(0xFC); leb((q ? 2 : 0) + rr(2)); } else b((q ? 0xAA : 0xA8) + rr(2)); return; } default: expr(I, d - 1); b(rr(2) ? 0x45 : rr(2) ? 0x67 + rr(3) : 0xC0 + rr(2)); return; }
        if (t == L) switch (rr(4)) { case 0: expr(I, d - 1); b(0xAC + rr(2)); return; case 1: { int q = rr(2); expr(q ? D : F, d - 1); if (rr(60)) { b(0xFC); leb((q ? 6 : 4) + rr(2)); } else b((q ? 0xB0 : 0xAE) + rr(2)); return; } case 2: expr(D, d - 1); b(0xBD); return; default: expr(L, d - 1); b(rr(2) ? 0x79 + rr(3) : 0xC2 + rr(3)); return; }
        if (t == F) switch (rr(4)) { case 0: expr(I, d - 1); b(0xB2 + rr(2)); return; case 1: expr(L, d - 1); b(0xB4 + rr(2)); return; case 2: expr(D, d - 1); b(0xB6); return; default: expr(F, d - 1); b(0x8B + rr(7)); return; }
        switch (rr(4)) { case 0: expr(I, d - 1); b(0xB7 + rr(2)); return; case 1: expr(L, d - 1); b(0xB9 + rr(2)); return; case 2: expr(F, d - 1); b(0xBB); return; default: expr(D, d - 1); b(0x99 + rr(7)); return; }
    case 13: if (t == I && !rr(4)) { b(0x3F); b(0); return; } if (t == I && !rr(20)) { b(0x41); sleb(rr(3)); b(0x40); b(0); return; } break;
    }
    konst(t);
}
static u32 body0;
static void module(void) {
    static u8 save[1 << 20]; n = 0; const u8 h[8] = {0, 'a', 's', 'm', 1, 0, 0, 0}; for (int i = 0; i < 8; i++) b(h[i]);
#define SEC(id, code) do { b(id); u32 at = n; code; u32 l = n - at; memcpy(save, o + at, l); n = at; leb(l); for (u32 i_ = 0; i_ < l; i_++) b(save[i_]); } while (0)
    SEC(1, { leb(4); for (int k = 0; k < 4; k++) { b(0x60); leb(4); for (int i = 0; i < 4; i++) b(ty[i]); leb(1); b(ty[k]); } });
    SEC(3, { leb(NF); for (int i = 0; i < NF; i++) leb(i & 3); });
    SEC(4, { leb(1); b(0x70); b(0); leb(16); });
    SEC(5, { leb(1); b(1); leb(1); leb(4); });
    SEC(6, { leb(4); for (int k = 0; k < 4; k++) { b(ty[k]); b(1); konst(k); b(0x0B); } });
    SEC(7, { leb(1); leb(1); b('f'); b(0); leb(0); });
    SEC(9, { leb(1); b(0); b(0x41); sleb(0); b(0x0B); leb(NF); for (int i = 0; i < NF; i++) leb(i); });
    b(10); u32 at = n; static u8 all[1 << 20]; u32 an = 0; leb(NF); an = n - at; memcpy(all, o + at, an);
    for (int f = 0; f < NF; f++) {
        n = at; fno = f; leb(8); for (int i = 4; i < 12; i++) { leb(1); b(ty[loc[i]]); } bl[0].res = f & 3; bl[0].loop = 0; nb = 1; left = 220;
        b(0x41); sleb(1 + rr(6)); b(0x21); leb(11);
        for (int i = rr(8); i >= 0; i--) stmt(4);
        expr(f & 3, 5); if (!rr(4)) { b(0x0F); } b(0x0B);
        u32 l = n - at; memcpy(save, o + at, l); n = at; leb(l); u32 hd = n - at; if (an + hd + l > sizeof all) abort(); memcpy(all + an, o + at, hd); memcpy(all + an + hd, save, l); an += hd + l;
    }
    n = at; leb(an); if (n + an > sizeof o) abort(); memcpy(o + n, all, an); body0 = n; n += an;
}
static int isnan_(int t, u64 v) { return t == F ? ((u32)v & 0x7FFFFFFF) > 0x7F800000 : t == D ? (v & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull : 0; }
int main(int ac, char **av) {
    rs = (ac > 1 ? strtoull(av[1], 0, 10) : 1) * 0x9E3779B97F4A7C15ull | 1; if (ac > 1 && av[1][0] == '=') rs = strtoull(av[1] + 1, 0, 10); double secs = ac > 2 ? atof(av[2]) : 20; clock_t t0 = clock(); int breaking = ac > 3; u64 runs = 0, traps = 0, refused = 0; static u8 good[1 << 20];
    while ((clock() - t0) / (double)CLOCKS_PER_SEC < secs) {
        u64 seed = rs; module(); u32 len = n; memcpy(good, o, len);
        for (int round = 0; round < (breaking ? 30 : 1); round++) {
            u8 *w = malloc(len); memcpy(w, good, len);
            if (breaking) for (int k = rr(3); k >= 0; k--) w[rr(3) ? body0 + rr(len - body0) : rr(len)] = (u8)(rr(2) ? rr(256) : rr(16));
            u64 args[4] = {(u32)rs, rs * 31, BF32((float)rr(100) - 50), BF64((double)rr(1000) / 7)}, ra = 0, rb_ = 0; static Vm a, c; memset(&a, 0, sizeof a); memset(&c, 0, sizeof c); a.budget = c.budget = breaking ? 300000 : 40000000;
            int lb = wasm_load(&c, w, len, 0, 0), x = 0, y = lb ? -3 : wasm_call(&c, "f", args, 4, &rb_); runs++;
            if (breaking) { if (y) refused++; }
            else {
                if (slow_load(&a, w, len, 0, 0) || lb) { printf("seed %llu: didn't load: %s / %s\n", seed, a.trap, c.trap); return 1; }
                x = slow_call(&a, "f", args, 4, &ra); if (x) traps++;
                int same = x == y && !strcmp(a.trap, c.trap) && (x || ra == rb_) && a.pages == c.pages;
                /* not-a-number has many spellings, and they may differ: then only the kind counts */
                if (!same && x == y && !x && 0) same = 1;
                if (same && !x) for (int k = 0; k < 4; k++) if (a.globals[k] != c.globals[k] && !(isnan_(k, a.globals[k]) && isnan_(k, c.globals[k]))) same = 0;
                if (same && memcmp(a.mem, c.mem, a.pages * 65536)) same = 0;
                if (!same) { printf("seed %llu run %llu DIFFERENT: %d %s %llx / %d %s %llx pages %u %u\n", seed, runs, x, a.trap, ra, y, c.trap, rb_, a.pages, c.pages); for (int k = 0; k < 4; k++) if (a.globals[k] != c.globals[k]) printf("  global %d: %llx / %llx\n", k, a.globals[k], c.globals[k]); int sh = 0; for (u32 k = 0; k < a.pages * 65536 && k < c.pages * 65536 && sh < 6; k += 4) if (*(u32 *)(a.mem + k) != *(u32 *)(c.mem + k)) sh++, printf("  memory %x: %x / %x\n", k, *(u32 *)(a.mem + k), *(u32 *)(c.mem + k)); FILE *f = fopen("build/wasmtest/bad.wasm", "wb"); fwrite(w, 1, len, f); fclose(f); return 1; }
                slow_free(&a);
            }
            wasm_free(&c); free(w);
        }
    }
    printf("seed %s: %llu %s programs, %llu %s: all fine\n", ac > 1 ? av[1] : "1", runs, breaking ? "broken" : "random", breaking ? refused : traps, breaking ? "refused or stopped" : "ended in the same error"); return 0;
}
