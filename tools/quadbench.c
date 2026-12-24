/* Runs a WASI + OpenGL ES app (Hollow Hours) with Tandem's own runtime as a Mac command, to see where the time goes. Built by tools/quadbench.sh.
 *   build/quadbench app.wasm W H "keys: N:key, frames counted from 0" FRAMES [picture name: one every 20 frames] */
#include "../kernel/quadhost.h"
#undef NULL
int printf(const char *, ...), open(const char *, int, ...), close(int); long read(int, void *, size_t), write(int, const void *, size_t), lseek(int, long, int); void *mmap(void *, size_t, int, int, int, long); u64 plat_ns(void); extern volatile u32 ticks; int atoi(const char *);
static int frame_no;
static double now_(void *c) { static u32 n; return 1 + frame_no / 30.0 + ++n * 1e-9; }   /* the same time in every run, so pictures can be compared */
static GLCtx *gl; static int W_, H_;
static void picture(const char *name) { u32 *o = kmalloc(W_ * H_ * 4); u8 *b = kmalloc(W_ * H_ * 3); glsw_present(gl, o, W_, H_); for (int i = 0; i < W_ * H_; i++) { b[i * 3] = o[i] >> 16; b[i * 3 + 1] = o[i] >> 8; b[i * 3 + 2] = o[i]; } int p = open(name, 0x601, 0644); char h[40]; int l = fmt(h, 40, "P6\n%d %d\n255\n", W_, H_); write(p, h, l); write(p, b, W_ * H_ * 3); close(p); kfree(o); kfree(b); } static u64 wall_(void *c) { return 1782000000ull * 1000000000ull; } static u32 rand_(void *c) { static u32 s = 12345; s = s * 1103515245 + 12345; return s >> 8; } static void log_(void *c, const char *s) { if (0) printf("[log] %s\n", s); } static void out_(void *c, const char *s, int n) {}
/* other cores, as kernel/efi/cores.c does it: CORES=4 build/quadbench ... */
typedef struct _pt *pthread_t; int pthread_create(pthread_t *, const void *, void *(*)(void *), void *); char *getenv(const char *);
static int ncore_ = 1; static struct { void (*fn)(void *, int); void *arg; int n; } pj; static volatile u32 pgen, pnext, pdone;
int cores(void) { return ncore_; }
static void pch(u32 g) { for (;;) { u32 v = __atomic_load_n(&pnext, 2); if (v >> 16 != (g & 0xFFFF) || (int)(v & 0xFFFF) >= pj.n) return; if (!__atomic_compare_exchange_n(&pnext, &v, v + 1, 0, 4, 0)) continue; pj.fn(pj.arg, (int)(v & 0xFFFF)); __atomic_add_fetch(&pdone, 1, 3); } }
static void *pth(void *x) { u32 s = 0; for (;;) { u32 g = __atomic_load_n(&pgen, 2); if (g != s) { s = g; pch(g); } } }
void spread(int n, void (*fn)(void *, int), void *arg) { if (ncore_ == 1) { for (int i = 0; i < n; i++) fn(arg, i); return; } pj.fn = fn; pj.arg = arg; pj.n = n; pdone = 0; u32 g = pgen + 1; __atomic_store_n(&pnext, g << 16, 3); __atomic_store_n(&pgen, g, 3); pch(g); while (__atomic_load_n(&pdone, 2) < (u32)n) ; }
extern u64 glsw_time, glsw_px, glsw_cnt[8][2]; u64 glsw_flush[4];
int main(int ac, char **av) {
    if (getenv("CORES")) ncore_ = atoi(getenv("CORES")); for (int i = 1; i < ncore_; i++) { pthread_t t; pthread_create(&t, 0, pth, 0); }
    u64 heap = 2000ull << 20; void *h = mmap(0, heap, 3, 0x1002, -1, 0); heap_init((uptr)h, (uptr)h + heap); fs_init(); int f = open(av[1], 0); long n = lseek(f, 0, 2); lseek(f, 0, 0); u8 *w = kmalloc((u32)n); long r = 0, k; while (r < n && (k = read(f, w + r, n - r)) > 0) r += k;
    W_ = atoi(av[2]); H_ = atoi(av[3]); int N = atoi(av[5]); static QuadApp qa; static Vm vm; gl = glsw_new(W_, H_); quad_init(&qa, gl, "hollow", 0); qa.now = now_; qa.wall = wall_; qa.rand = rand_; qa.log = log_; qa.out = out_; qa.env[qa.nenv++] = "HOME=/Users/clawd"; qa.env[qa.nenv++] = "TANDEM=1";
    int nh; const HostDef *hd = quad_hosts(&nh); vm.user = &qa; u64 t = plat_ns(); if (wasm_load(&vm, w, (u32)n, hd, nh)) { printf("load: %s\n", vm.trap); return 1; } printf("load %llu ms\n", (plat_ns() - t) / 1000000); vm.budget = 4000000000u; t = plat_ns(); if (wasm_call(&vm, "_start", 0, 0, 0) == -2 && !qa.exited) { printf("start: %s\n", vm.trap); return 1; } printf("start %llu ms\n", (plat_ns() - t) / 1000000);
    u64 sum = 0, gs = 0, px = 0; int cnt = 0; const char *ks = av[4];
    for (int i = 0; i < N; i++) {
        frame_no = i;
        if (*ks && atoi(ks) == i) { while (*ks && *ks != ':') ks++; ks++; u32 c = *ks == '!' ? 257 : *ks == '_' ? 32 : (u32)*ks - 32; u64 a[3] = {c, 0, 0}; wasm_call(&vm, "key_down", a, 3, 0); if (*ks != '!') { u64 p[1] = {(u32)*ks}; wasm_call(&vm, "key_press", p, 1, 0); } wasm_call(&vm, "frame", 0, 0, 0); wasm_call(&vm, "key_up", a, 2, 0); while (*ks && *ks != ' ') ks++; while (*ks == ' ') ks++; }
        u64 g0 = glsw_time, p0 = glsw_px, f0 = vm.fuel; t = plat_ns(); if (wasm_call(&vm, "frame", 0, 0, 0) == -2) { printf("frame %d: %s\n", i, vm.trap); return 1; } t = plat_ns() - t; f0 = vm.budget - vm.fuel;
        if (ac > 6 && i % 20 == 19) { char nm[200]; fmt(nm, 200, "%s-%d.ppm", av[6], i); picture(nm); }
        if (i % 20 == 19 || i == N - 1) printf("frame %3d: %6.1f ms, drawing %6.1f ms, of it painting %5.2f ms, %6.2f M instructions\n", i, t / 1e6, (glsw_time - g0) / 1e6, (glsw_px - p0) / 1e6, f0 / 1e6);
        if (i == N - 1 || i == 119) { static const char *nm[] = {"solid", "depth only", "solid+depth", "plain blend", "gouraud", "texture", "texture+gouraud", "triangles"}; for (int k = 0; k < 8; k++) if (glsw_cnt[k][0]) printf("   %-16s %7llu rows %9llu pixels\n", nm[k], glsw_cnt[k][0], glsw_cnt[k][1]); }
        if (i == 219 || i == 159) printf("   calls shared %llu, alone %llu (%.2f ms), triangles %llu\n", glsw_flush[1], glsw_flush[0], glsw_flush[3] / 1e6, glsw_flush[2]); for (int k = 0; k < 4; k++) glsw_flush[k] = 0;
        for (int k = 0; k < 8; k++) glsw_cnt[k][0] = glsw_cnt[k][1] = 0;
        if (i >= N - 20) { sum += t; gs += glsw_time - g0; px += glsw_px - p0; cnt++; }
    }
    printf("LAST %d: %.1f ms a frame (%.1f fps), drawing %.1f ms, program %.1f ms, %.2f M pixels\n", cnt, sum / 1e6 / cnt, 1e9 * cnt / sum, gs / 1e6 / cnt, (sum - gs) / 1e6 / cnt, px / 1e6 / cnt);
    return 0;
}
