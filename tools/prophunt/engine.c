/* Runs the finished PROPHUNT.TAP in Tandem's own WebAssembly engine (kernel/wasm.c) on this Mac: engine FILE.TAP */
#include "../../kernel/os.h"
#include "../../kernel/wasm.h"
#undef NULL
int printf(const char *, ...); void *malloc(size_t); void free(void *); void exit(int); int rand(void); typedef struct F F; F *fopen(const char *, const char *); size_t fread(void *, size_t, size_t, F *); unsigned long clock(void);
int vsnprintf(char *, size_t, const char *, __builtin_va_list);
void *kmalloc(u32 n) { return malloc(n); } void kfree(void *p) { free(p); }
static u32 ms = 1000, calls, ntext; static int kq[64], kn, kr; static char saw[64][100]; static u32 nsaw;
static void nop(Vm *v, const u64 *a, u64 *r) { *r = 0; calls++; } static void h_ms(Vm *v, const u64 *a, u64 *r) { *r = ms; } static void h_rand(Vm *v, const u64 *a, u64 *r) { *r = (u32)rand(); }
static void h_textw(Vm *v, const u64 *a, u64 *r) { u32 n = 0; while (n < 250) { u8 *p = wasm_ptr(v, (u32)a[0] + n, 1); if (!p || !*p) break; n++; } *r = n * 8 * (u32)a[1]; }
static void h_text(Vm *v, const u64 *a, u64 *r) { char *d = saw[nsaw++ % 64]; u32 n = 0; while (n < 99) { u8 *p = wasm_ptr(v, (u32)a[2] + n, 1); if (!p || !*p) break; d[n++] = (char)*p; } d[n] = 0; ntext++; *r = 0; }
static void h_event(Vm *v, const u64 *a, u64 *r) { if (kr == kn) { kr = kn = 0; *r = 0; return; } int *e = (int *)wasm_ptr(v, (u32)a[0], 16); e[0] = 1; e[1] = kq[kr++]; e[2] = e[3] = 0; *r = 1; }
static const HostDef API[] = {{"window", nop}, {"width", nop}, {"height", nop}, {"clear", nop}, {"rect", nop}, {"rect_a", nop}, {"rrect", nop}, {"circle", nop}, {"line", nop}, {"text", h_text}, {"text_w", h_textw}, {"blit", nop}, {"light", nop}, {"key", nop}, {"event", h_event}, {"mouse", nop}, {"ms", h_ms}, {"rand", h_rand}, {"say", nop}, {"notify", nop}, {"log", nop}, {"asset", nop}, {"save", nop}, {"load", nop}, {"quit", nop}};
static Vm vm; static u8 f[1 << 20]; static void bad(const char *w) { printf("FAIL %s: %s\n", w, vm.trap); exit(1); }
static u32 worst; static void run(int n) { while (n--) { u64 a = 33, r = 0; ms += 33; unsigned long c = clock(); if (wasm_call(&vm, "frame", &a, 1, &r)) bad("frame"); c = clock() - c; if (c > worst) worst = (u32)c; } }
static int seen(const char *w) { for (int i = 0; i < 64; i++) for (char *s = saw[i]; *s; s++) { int k = 0; while (w[k] && s[k] == w[k]) k++; if (!w[k]) return 1; } return 0; }
int main(int c, char **v) {
    F *o = fopen(v[1], "rb"); u32 n = (u32)fread(f, 1, sizeof f, o), at = 8, cnt = *(u32 *)(f + 4), len = 0; u8 *w = 0;
    for (u32 i = 0; i < cnt; i++) { u32 nl = f[at] | f[at + 1] << 8; u32 sz = f[at + 2 + nl] | f[at + 3 + nl] << 8 | f[at + 4 + nl] << 16 | (u32)f[at + 5 + nl] << 24; if (nl == 8 && f[at + 2] == 'a' && f[at + 6] == 'w') w = f + at + 6 + nl, len = sz; at += 6 + nl + sz; }
    if (!w || at != n) { printf("FAIL the package\n"); return 1; } if (wasm_load(&vm, w, len, API, sizeof API / sizeof *API)) bad("load"); u64 r = 0; if (wasm_call(&vm, "start", 0, 0, &r)) bad("start");
    run(30); if (!seen("PROP HUNT")) bad("menu"); kq[kn++] = '\n'; run(30); if (!seen("YOU ARE A GHOST")) bad("ghost"); run(480); if (!seen("Question 1")) bad("question"); const char *t = "i am here. nothing happened."; while (*t) kq[kn++] = *t++; kq[kn++] = '\n'; run(1600); int end = 0; for (int i = 0; i < 40 && !end; i++) { run(20); end = seen("Enter = menu"); } if (!end) bad("the end of the round");
    run(60); kq[kn++] = '\n'; run(5); for (int i = 0; i < 3; i++) kq[kn++] = 0x102; kq[kn++] = '\n'; run(30); if (!seen("FIND CLAUDE")) bad("seek"); for (int i = 0; i < 20000; i++) { static const int K[] = {'\n', ' ', '1', '6', 9, 'x', 8, 0x101, 0x102, 27}; if (rand() % 6 == 0) kq[kn++] = K[rand() % 10]; run(1); }
    printf("PASS Tandem's engine plays Prop Hunt: %u texts, slowest picture %u.%u ms\n", ntext, worst / 1000, worst / 100 % 10); return 0; }
