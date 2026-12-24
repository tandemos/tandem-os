/* Tandem OS - looks after the Linux that runs beside Tandem (lin.c): gets the kernel from the drive, gives it processor time, keeps what it wrote. */
#include "lin.h"
#define KEEP 24000
#define MB 256
static char back[KEEP]; static int bn, state; static u32 upat; static char ver[40];        /* state: 0 off, 1 starting, 2 up */
static void (*sink)(void *, const char *, int); static void *sinkctx; static Proc *pr;

/* ---------------------------------------------------------------- unpacking .gz (RFC 1951 and 1952) */
typedef struct { const u8 *s; u32 n, p, bit, nb; u8 *o; u32 on, cap; int bad; } Inf;
typedef struct { u16 cnt[16], sym[288]; } Huff;
static u32 bits(Inf *z, u32 k) { while (z->nb < k) { if (z->p >= z->n) { z->bad = 1; return 0; } z->bit |= (u32)z->s[z->p++] << z->nb; z->nb += 8; } u32 v = z->bit & ((1u << k) - 1); z->bit >>= k; z->nb -= k; return v; }
static int sym(Inf *z, const Huff *h) { int code = 0, first = 0, at = 0; for (int l = 1; l < 16; l++) { code |= (int)bits(z, 1); if (z->bad) return -1; int n = h->cnt[l]; if (code - n < first) return h->sym[at + code - first]; at += n; first = (first + n) << 1; code <<= 1; } z->bad = 1; return -1; }
static void build(Huff *h, const u8 *l, int n) { u16 off[16]; memset(h->cnt, 0, sizeof h->cnt); for (int i = 0; i < n; i++) h->cnt[l[i]]++; h->cnt[0] = 0; off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->cnt[i]; for (int i = 0; i < n; i++) if (l[i]) h->sym[off[l[i]]++] = (u16)i; }
static void put(Inf *z, u8 b) { if (z->on < z->cap) z->o[z->on++] = b; else z->bad = 1; }
static u8 *gunzip(const u8 *s, u32 n, u32 max, u32 *len) {
    static const u16 lb[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, db[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const u8 le[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0}, de[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13}, ord[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    if (n < 20 || s[0] != 31 || s[1] != 139 || s[2] != 8 || s[3] & 0xE2) return 0;
    Inf z = {s, n, 10, 0, 0, 0, 0, 0, 0}; if (s[3] & 4) z.p += 2u + s[10] + (s[11] << 8); for (int k = 8; k <= 16; k *= 2) if (s[3] & k) { while (z.p < n && s[z.p]) z.p++; z.p++; }
    u32 size = s[n - 4] | s[n - 3] << 8 | s[n - 2] << 16 | (u32)s[n - 1] << 24; if (!size || size > max || !(z.o = kmalloc(size))) return 0;
    z.cap = size; Huff *L = kmalloc(sizeof *L * 2), *D = L + 1; int last = 0;
    while (L && !last && !z.bad) {
        last = (int)bits(&z, 1); u32 ty = bits(&z, 2);
        if (ty == 0) { z.bit = z.nb = 0; if (z.p + 4 > n) { z.bad = 1; break; } u32 k = s[z.p] | s[z.p + 1] << 8; z.p += 4; if (k > n - z.p || k > z.cap - z.on) { z.bad = 1; break; } memcpy(z.o + z.on, s + z.p, k); z.p += k; z.on += k; continue; }
        if (ty == 3) { z.bad = 1; break; }
        u8 l[320]; int nl = 288, nd = 30;
        if (ty == 1) { for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; for (int i = 0; i < 30; i++) l[288 + i] = 5; }
        else {
            nl = (int)bits(&z, 5) + 257; nd = (int)bits(&z, 5) + 1; int nc = (int)bits(&z, 4) + 4, i = 0; u8 cl[19] = {0}; if (nl > 286 || nd > 30) { z.bad = 1; break; }
            for (int k = 0; k < nc; k++) cl[ord[k]] = (u8)bits(&z, 3);
            build(L, cl, 19);
            while (i < nl + nd && !z.bad) { int q = sym(&z, L); if (q < 0) break; if (q < 16) { l[i++] = (u8)q; continue; } u8 v = 0; int r; if (q == 16) { if (!i) { z.bad = 1; break; } v = l[i - 1]; r = 3 + (int)bits(&z, 2); } else r = q == 17 ? 3 + (int)bits(&z, 3) : 11 + (int)bits(&z, 7); if (i + r > nl + nd) { z.bad = 1; break; } while (r--) l[i++] = v; }
            if (z.bad) break;
        }
        build(L, l, nl); build(D, l + nl, nd);
        for (;;) {
            int q = sym(&z, L); if (q < 0 || q == 256) break;
            if (q < 256) { put(&z, (u8)q); if (z.bad) break; continue; }
            if ((q -= 257) > 28) { z.bad = 1; break; }
            u32 k = lb[q] + bits(&z, le[q]); int d = sym(&z, D); if (d < 0 || d > 29) { z.bad = 1; break; }
            u32 far = db[d] + bits(&z, de[d]); if (far > z.on || k > z.cap - z.on) { z.bad = 1; break; }
            while (k--) { z.o[z.on] = z.o[z.on - far]; z.on++; }
        }
    }
    kfree(L); if (!L || z.bad || z.on != size) { kfree(z.o); return 0; }
    *len = size; return z.o;
}

/* ---------------------------------------------------------------- */
static void heard(void *x, const char *s, int n) {
    (void)x; if (sink) sink(sinkctx, s, n);
    if (n > KEEP / 2) { s += n - KEEP / 2; n = KEEP / 2; }
    if (bn + n > KEEP - 1) { int k = KEEP / 2; memmove(back, back + bn - k, (size_t)k); bn = k; }
    memcpy(back + bn, s, (size_t)n); bn += n; back[bn] = 0;
    if (state == 1) { const char *u = sstr(back, "LINUX-IS-UP "); if (u) { int k = 0; for (u += 12; *u > ' ' && k < 39; u++) ver[k++] = *u; if (*u) { ver[k] = 0; state = 2; klog("linux: %s is up beside Tandem after %u.%u s", ver, (ticks - upat) / 100, (ticks - upat) / 10 % 10); clawd_say("A penguin just moved in!", 5); } } }
}
int linux_have(void) { static int k = -1; if (k < 0) k = drive_file("\\TANDEM\\LINUX\\RVLINUX.GZ", 0, 0) != 0; return k; }
int linux_state(void) { return state; }
const char *linux_ver(void) { return ver; }
const char *linux_start(void) {                                               /* 0, or what is wrong */
    if (state) return 0;
    if (!linux_have()) return "Linux isn't on this drive. Your Tandem was built without it.";
    u32 zn = 0, rn = 0, il = 0; u8 *z = drive_file("\\TANDEM\\LINUX\\RVLINUX.GZ", &zn, 40u << 20), *r = drive_file("\\TANDEM\\LINUX\\RVINIT.GZ", &rn, 60u << 20), *im = z ? gunzip(z, zn, 90u << 20, &il) : 0; const char *e = 0;
    bn = 0; ver[0] = 0;
    if (!z || !r) e = "Linux couldn't be read from the drive. Is the stick still in?"; else if (!im) e = "The Linux kernel on the drive is damaged.";
    else if (!lin_boot(im, il, r, rn, MB, "console=ttyS0 earlycon=sbi loglevel=6", heard, 0)) e = "There isn't enough free memory for Linux (it takes 256 MB).";
    kfree(z); kfree(r); kfree(im); if (e) return e;
    state = 1; upat = ticks; pr = proc_spawn("linux", "linux.kernel", PERS_LINUX, INIT_KERNEL, 0); if (pr) pr->state = 0; klog("linux: starting beside Tandem"); return 0;
}
static void ended(void) { state = 0; if (pr) { Proc *p = pr; pr = 0; proc_exit(p->pid); } redraw = 1; }
void linux_stop(void) { if (!state) return; lin_stop(); ended(); klog("linux: switched off"); }
int linux_tick(void) {                                                        /* from the main loop. 1: it has work, don't sleep */
    if (!state) return 0;
    if (pr && !proc_get(pr->pid)) { pr = 0; linux_stop(); toast("Linux was stopped", "Start it again from the launcher"); return 0; }
    u64 t0 = cycles();
    if (!lin_run(sink ? 9000000 : 5000000)) { static const char bye[] = "\r\n[Linux switched itself off]\r\n"; heard(0, bye, sizeof bye - 1); lin_stop(); ended(); return 0; }
    if (pr) pr->cpu += (u32)((cycles() - t0) >> 8);
    return !lin_idle();
}
void linux_attach(void (*out)(void *, const char *, int), void *ctx) { sink = out; sinkctx = ctx; if (out && bn) out(ctx, back, bn); }
void linux_type(int k) {
    static const struct { int k; const char *s; } m[] = {{K_UP, "\x1b[A"}, {K_DOWN, "\x1b[B"}, {K_RIGHT, "\x1b[C"}, {K_LEFT, "\x1b[D"}};
    for (int i = 0; i < 4; i++) if (m[i].k == k) { for (const char *s = m[i].s; *s; s++) lin_key(*s); return; }
    if (k == 8) lin_key(127); else if ((k & K_CTRL) && (k & 255) >= 'a' && (k & 255) <= 'z') lin_key(k & 31); else if (k == '\n') lin_key('\r'); else if (k == '\t' || k == 27 || (k >= 32 && k < 127)) lin_key(k);
}
