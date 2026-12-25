/* Tandem OS compat - the C library foreign programs link to: msvcrt/ucrt for Windows programs and
 * libSystem for Mac ones, from one implementation that reads arguments in either calling convention. */
#include "guest.h"
#include "../net.h"

#define F(n) static u64 f_##n(Guest *g, Thr *t)
#define UN (void)g; (void)t
#define WIN (g->os == OS_WIN)
#define WC (g->os == OS_WIN ? 2 : 4)                                 /* sizeof(wchar_t) */
#define LONGSZ (g->os == OS_WIN ? 4 : 8)

u64 libc_errno(Guest *g, Thr *t) { if (!t->errno_at) { t->errno_at = g_alloc(g, 16); STO(t->errno_at, 0, 4); } return t->errno_at; }
static u64 seterr(Guest *g, Thr *t, int e) {                         /* Linux errno in, the target's out */
    if (g->os == OS_MAC) e = e == 11 ? 35 : e == 38 ? 78 : e == 39 ? 66 : e == 36 ? 63 : e == 40 ? 62 : e;
    if (WIN && e == 39) e = 41;
    STO(libc_errno(g, t), e, 4);
    return ~0ull;
}
static u64 res(Guest *g, Thr *t, i64 r) { return r < 0 ? seterr(g, t, (int)-r) : (u64)r; }

/* ---------------------------------------------------------------- varargs */
Va va_args(Guest *g, Thr *t, int fixed, int ffp) { Va v = {g, t, 0, 0, 0, fixed, ffp}; v.fp = fixed > 6 ? (u64)(fixed - 6) : 0; return v; }
Va va_ptr(Guest *g, Thr *t, u64 p) { Va v = {g, t, 1, p, 0, 0, 0}; return v; }
static u64 vi(Va *v) {
    Guest *g = v->g; Thr *t = v->t;
    if (!v->mode) {
        if (WIN) return ga(g, t, v->gi++);
        if (v->gi < 6) return ga(g, t, v->gi++);
        return LD(t->c.r[RSP] + 8 + 8 * v->fp++, 8);
    }
    if (WIN) { u64 x = LD(v->gp, 8); v->gp += 8; return x; }
    u32 o = (u32)LD(v->gp, 4);
    if (o < 48) { STO(v->gp, o + 8, 4); return LD(LD(v->gp + 16, 8) + o, 8); }
    u64 p = LD(v->gp + 8, 8);
    STO(v->gp + 8, p + 8, 8);
    return LD(p, 8);
}
static double vd(Va *v) {
    Guest *g = v->g; Thr *t = v->t;
    union { u64 u; double d; } x;
    if (WIN) { x.u = vi(v); return x.d; }
    if (!v->mode) { if (v->fi < 8) return t->c.x[v->fi++].D[0]; x.u = LD(t->c.r[RSP] + 8 + 8 * v->fp++, 8); return x.d; }
    u32 o = (u32)LD(v->gp + 4, 4);
    if (o < 176) { STO(v->gp + 4, o + 16, 4); x.u = LD(LD(v->gp + 16, 8) + o, 8); return x.d; }
    u64 p = LD(v->gp + 8, 8);
    STO(v->gp + 8, p + 8, 8);
    x.u = LD(p, 8);
    return x.d;
}
static double vld(Va *v) {                                           /* 80-bit long double, always on the stack */
    Thr *t = v->t;
    u64 p;
    if (!v->mode) { p = t->c.r[RSP] + 8 + 8 * v->fp; if (p & 8) p += 8; v->fp = (p + 16 - t->c.r[RSP] - 8) / 8; }
    else { p = (LD(v->gp + 8, 8) + 15) & ~15ull; STO(v->gp + 8, p + 16, 8); }
    u64 m = LD(p, 8), e = LD(p + 8, 2);
    double d = km_ldexp((double)m, (int)(e & 0x7FFF) - 16383 - 63);
    return e & 0x8000 ? -d : d;
}

/* ---------------------------------------------------------------- number formatting: exact decimal expansion */
typedef struct { int n, pt; char d[800]; } Dec;                      /* value = 0.d1d2d3... * 10^pt, up to 780 digits */
static void todec(double v, Dec *o) {
    union { double d; u64 u; } x = {v};
    u64 m = x.u & ((1ull << 52) - 1);
    int e = (int)(x.u >> 52 & 0x7FF);
    static u32 b[130];
    int nb = 0, k = 0;
    if (e) m |= 1ull << 52; else e = 1;
    e -= 1075;
    if (!m) { o->n = 1; o->d[0] = '0'; o->pt = 1; return; }
    while (e < 0 && !(m & 1)) { m >>= 1; e++; }
    while (m) { b[nb++] = (u32)(m % 1000000000); m /= 1000000000; }
    if (e < 0) k = -e;
    for (int i = e < 0 ? -e : e; i > 0;) {
        int s = e < 0 ? (i > 13 ? 13 : i) : (i > 29 ? 29 : i);
        u64 mul = 1, c = 0;
        for (int j = 0; j < s; j++) mul *= e < 0 ? 5 : 2;
        for (int j = 0; j < nb; j++) { c += b[j] * mul; b[j] = (u32)(c % 1000000000); c /= 1000000000; }
        while (c) { b[nb++] = (u32)(c % 1000000000); c /= 1000000000; }
        i -= s;
    }
    static char t[1200];
    int n = 0;
    for (int j = nb - 1; j >= 0; j--) { u32 w = b[j]; for (int q = 8; q >= 0; q--) { t[n + q] = (char)('0' + w % 10); w /= 10; } n += 9; }
    int z = 0;
    while (z < n - 1 && t[z] == '0') z++;
    o->pt = n - z - k;
    o->n = n - z > 790 ? 790 : n - z;
    memcpy(o->d, t + z, o->n);
}
static void rounddec(Dec *o, int keep) {                             /* half to even, on exact digits */
    if (keep < 0) { o->n = 0; return; }
    if (keep >= o->n) return;
    int up = o->d[keep] > '5';
    if (o->d[keep] == '5') { for (int i = keep + 1; i < o->n; i++) if (o->d[i] != '0') { up = 1; break; } if (!up) up = keep ? (o->d[keep - 1] & 1) : 0; }
    o->n = keep;
    if (!up) return;
    int i = keep - 1;
    while (i >= 0 && o->d[i] == '9') o->d[i--] = '0';
    if (i >= 0) o->d[i]++;
    else { memmove(o->d + 1, o->d, o->n); o->d[0] = '1'; o->n++; o->pt++; }
}
int g_dtoa(double v, int conv, int prec, char *out, int alt) {       /* magnitude only; out needs ~1200 bytes */
    int up = conv < 'a', c = up ? conv + 32 : conv, o = 0;
    if (v != v) { scpy(out, up ? "NAN" : "nan", 4); return 3; }
    if (v - v != 0) { scpy(out, up ? "INF" : "inf", 4); return 3; }
    static Dec d;
    if (c == 'a') {
        union { double d; u64 u; } x = {v};
        u64 m = x.u & ((1ull << 52) - 1);
        int e = (int)(x.u >> 52 & 0x7FF), nz = 13;
        if (!e && !m) e = 0; else if (!e) e = -1022; else { e -= 1023; m |= 1ull << 52; }
        if (prec >= 0 && prec < 13) { u64 h = 1ull << (51 - prec * 4); if ((m & (h * 2 - 1)) > h || ((m & (h * 2 - 1)) == h && (m >> (52 - prec * 4) & 1))) m += h; m &= ~(h * 2 - 1); nz = prec; }
        o = fmt(out, 8, up ? "0X%c" : "0x%c", '0' + (int)(m >> 52));
        if (prec < 0) while (nz && !(m >> (52 - nz * 4) & 15)) nz--;
        if (nz || alt || prec > 0) out[o++] = '.';
        for (int i = 1; i <= nz; i++) { int h = m >> (52 - i * 4) & 15; out[o++] = (char)(h < 10 ? '0' + h : (up ? 'A' : 'a') + h - 10); }
        for (int i = nz; i < prec; i++) out[o++] = '0';
        return o + fmt(out + o, 12, up ? "P%c%d" : "p%c%d", e < 0 ? '-' : '+', e < 0 ? -e : e);
    }
    if (prec < 0) prec = 6;
    if (prec > 700) prec = 700;
    todec(v, &d);
    int zero = v == 0, strip = 0;
    if (c == 'g') {
        if (!prec) prec = 1;
        rounddec(&d, prec);
        int x = zero ? 0 : d.pt - 1;
        strip = !alt;
        if (x < -4 || x >= prec) { c = 'e'; prec--; } else { c = 'f'; prec = prec - 1 - x; }
    } else if (c == 'e') rounddec(&d, prec + 1);
    else rounddec(&d, d.pt + prec);
    if (c == 'f') {
        if (d.pt <= 0) out[o++] = '0';
        for (int i = 0; i < d.pt; i++) out[o++] = i < d.n ? d.d[i] : '0';
        int st = o;
        if (prec > 0 || alt) out[o++] = '.';
        for (int i = 0; i < prec; i++) { int k = d.pt + i; out[o++] = k >= 0 && k < d.n ? d.d[k] : '0'; }
        if (strip && prec > 0) { while (out[o - 1] == '0') o--; if (out[o - 1] == '.') o--; }
        (void)st;
    } else {
        int x = zero ? 0 : d.pt - 1;
        out[o++] = d.n ? d.d[0] : '0';
        if (prec > 0 || alt) out[o++] = '.';
        for (int i = 1; i <= prec; i++) out[o++] = i < d.n ? d.d[i] : '0';
        if (strip && prec > 0) { while (out[o - 1] == '0') o--; if (out[o - 1] == '.') o--; }
        o += fmt(out + o, 10, up ? "E%c%02d" : "e%c%02d", x < 0 ? '-' : '+', x < 0 ? -x : x);
    }
    out[o] = 0;
    return o;
}
static double pow10i(int n) { double r = 1, b = 10; int m = n < 0 ? -n : n; if (m > 330) m = 330; while (m) { if (m & 1) r *= b; b *= b; m >>= 1; } return n < 0 ? 1 / r : r; }
static double parsed(const char *s, int *len) {
    const char *p = s;
    while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
    int neg = 0;
    if (*p == '-' || *p == '+') neg = *p++ == '-';
    double v = 0;
    if (lower(p[0]) == 'i' && lower(p[1]) == 'n' && lower(p[2]) == 'f') { p += 3; if (sistr(p, "inity") == p) p += 5; union { u64 u; double d; } x = {0x7FF0000000000000ull}; v = x.d; }
    else if (lower(p[0]) == 'n' && lower(p[1]) == 'a' && lower(p[2]) == 'n') { p += 3; union { u64 u; double d; } x = {0x7FF8000000000000ull}; v = x.d; }
    else if (p[0] == '0' && lower(p[1]) == 'x') {
        p += 2;
        int e = 0, dot = 0;
        for (;; p++) { int c = lower(*p), h = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (c == '.' && !dot) { dot = 1; continue; } if (h < 0) break; v = v * 16 + h; if (dot) e -= 4; }
        if (lower(*p) == 'p') { p++; int en = 0, x = 0; if (*p == '-' || *p == '+') en = *p++ == '-'; while (*p >= '0' && *p <= '9') x = x * 10 + *p++ - '0'; e += en ? -x : x; }
        v = km_ldexp(v, e);
    } else {
        u64 m = 0;
        int e = 0, dig = 0, any = 0, dot = 0;
        for (;; p++) {
            if (*p == '.' && !dot) { dot = 1; continue; }
            if (*p < '0' || *p > '9') break;
            any = 1;
            if (dig < 19) { m = m * 10 + (u64)(*p - '0'); if (m) dig++; if (dot) e--; } else if (!dot) e++;
        }
        if (!any) { if (len) *len = 0; return 0; }
        if (lower(*p) == 'e' && ((p[1] >= '0' && p[1] <= '9') || ((p[1] == '-' || p[1] == '+') && p[2] >= '0' && p[2] <= '9'))) {
            p++;
            int en = 0, x = 0;
            if (*p == '-' || *p == '+') en = *p++ == '-';
            while (*p >= '0' && *p <= '9') { if (x < 9999) x = x * 10 + *p - '0'; p++; }
            e += en ? -x : x;
        }
        while (e < 0 && m && m % 10 == 0) { m /= 10; e++; }
        v = (double)m;
        if (m) { if (e < -300) { v /= 1e300; e += 300; } v = e < 0 ? v / pow10i(-e) : v * pow10i(e); }
    }
    if (len) *len = (int)(p - s);
    return neg ? -v : v;
}

/* ---------------------------------------------------------------- printf */
static void u64s(u64 v, int base, int up, char *o) {
    char r[66];
    int k = 0, n = 0;
    do { int d = (int)(v % (u64)base); r[k++] = (char)(d < 10 ? '0' + d : (up ? 'A' : 'a') + d - 10); v /= (u64)base; } while (v);
    while (k) o[n++] = r[--k];
    o[n] = 0;
}
static void put8(Sb *o, u32 c) {
    char b[4];
    int n = 0;
    if (c < 0x80) b[n++] = (char)c;
    else if (c < 0x800) { b[n++] = (char)(0xC0 | c >> 6); b[n++] = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { b[n++] = (char)(0xE0 | c >> 12); b[n++] = (char)(0x80 | (c >> 6 & 63)); b[n++] = (char)(0x80 | (c & 63)); }
    else { b[n++] = (char)(0xF0 | c >> 18); b[n++] = (char)(0x80 | (c >> 12 & 63)); b[n++] = (char)(0x80 | (c >> 6 & 63)); b[n++] = (char)(0x80 | (c & 63)); }
    sb_addn(o, b, n);
}
static void pad(Sb *o, char c, int n) { while (n-- > 0) sb_addn(o, &c, 1); }
void g_fmt(Va *v, u64 f, int wide, Sb *o) {
    Guest *g = v->g; Thr *t = v->t;
    static char nb[1300];
    int cw = wide ? WC : 1;
#define PK(k) ((u32)LD(f + (u64)(k) * cw, cw))
#define ADV(k) (f += (u64)(k) * cw)
    sb_addn(o, "", 0);
    for (;; ADV(1)) {
        u32 c = PK(0);
        if (!c || t->c.exc) return;
        if (c != '%') { if (wide) put8(o, c); else { char b = (char)c; sb_addn(o, &b, 1); } continue; }
        ADV(1);
        int left = 0, plus = 0, sp = 0, alt = 0, zero = 0, w = 0, pr = -1, lng = 0, sh = 0, ld_ = 0;
        for (;; ADV(1)) { c = PK(0); if (c == '-') left = 1; else if (c == '+') plus = 1; else if (c == ' ') sp = 1; else if (c == '#') alt = 1; else if (c == '0') zero = 1; else if (c != '\'') break; }
        if (c == '*') { w = (i32)vi(v); if (w < 0) { left = 1; w = -w; } ADV(1); } else while ((c = PK(0)) >= '0' && c <= '9') { w = w * 10 + (int)c - '0'; ADV(1); }
        if (PK(0) == '.') { ADV(1); pr = 0; if (PK(0) == '*') { pr = (i32)vi(v); ADV(1); } else while ((c = PK(0)) >= '0' && c <= '9') { pr = pr * 10 + (int)c - '0'; ADV(1); } }
        for (;;) {
            c = PK(0);
            if (c == 'l') { lng++; ADV(1); }
            else if (c == 'h') { sh++; ADV(1); }
            else if (c == 'L') { ld_ = 1; ADV(1); }
            else if (c == 'q' || c == 'j' || c == 'z' || c == 't') { lng = 2; ADV(1); }
            else if (c == 'I' && WIN) { if (PK(1) == '6' && PK(2) == '4') { lng = 2; ADV(3); } else if (PK(1) == '3' && PK(2) == '2') { lng = 0; ADV(3); } else { lng = 2; ADV(1); } }
            else if (c == 'w' && WIN) { lng = 1; ADV(1); }
            else break;
        }
        int is64 = lng >= 2 || (lng == 1 && !WIN);
        const char *pre = "";
        c = PK(0);
        switch (c) {
        case 'd': case 'i': {
            i64 x = (i64)vi(v);
            if (!is64) x = sh >= 2 ? (i8)x : sh ? (i16)x : (i32)x;
            pre = x < 0 ? "-" : plus ? "+" : sp ? " " : "";
            u64s(x < 0 ? 0 - (u64)x : (u64)x, 10, 0, nb);
            goto num;
        }
        case 'u': case 'o': case 'x': case 'X': {
            u64 x = vi(v);
            if (!is64) x = sh >= 2 ? (u8)x : sh ? (u16)x : (u32)x;
            u64s(x, c == 'u' ? 10 : c == 'o' ? 8 : 16, c == 'X', nb);
            if (alt && x) pre = c == 'x' ? "0x" : c == 'X' ? "0X" : c == 'o' ? "0" : "";
            goto num;
        }
        case 'p': {
            u64 x = vi(v);
            if (WIN) { u64s(x, 16, 1, nb); if (pr < 0) pr = 16; } else { u64s(x, 16, 0, nb); pre = "0x"; }
            goto num;
        }
        num: {
            int l = slen(nb), z = pr > l ? pr - l : 0, pl = slen(pre);
            if (!pr && nb[0] == '0' && !nb[1]) l = 0;
            if (zero && !left && pr < 0 && w > l + pl) z = w - l - pl;
            if (!left) pad(o, ' ', w - l - z - pl);
            sb_add(o, pre); pad(o, '0', z); sb_addn(o, nb, l);
            if (left) pad(o, ' ', w - l - z - pl);
            break;
        }
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': {
            double x = ld_ && !WIN ? vld(v) : vd(v);
            union { double d; u64 u; } b = {x};
            pre = b.u >> 63 ? "-" : plus ? "+" : sp ? " " : "";
            int l = g_dtoa(b.u >> 63 ? -x : x, (int)c, pr, nb, alt), pl = slen(pre), z = zero && !left && x - x == 0 && w > l + pl ? w - l - pl : 0;
            if (!left) pad(o, ' ', w - l - z - pl);
            sb_add(o, pre); pad(o, '0', z); sb_addn(o, nb, l);
            if (left) pad(o, ' ', w - l - pl);
            break;
        }
        case 'c': case 'C': {
            u32 x = (u32)vi(v);
            int wd = c == 'C' ? !wide : lng ? 1 : sh ? 0 : wide && WIN;
            if (!left) pad(o, ' ', w - 1);
            if (wd) put8(o, x & 0x1FFFFF); else { char b = (char)x; sb_addn(o, &b, 1); }
            if (left) pad(o, ' ', w - 1);
            break;
        }
        case 's': case 'S': {
            u64 a = vi(v);
            int wd = c == 'S' ? !wide || !WIN : lng ? 1 : sh ? 0 : wide && WIN;
            Sb s = {0};
            sb_addn(&s, "", 0);
            if (!a) sb_add(&s, "(null)");
            else if (wd) { for (int i = 0; pr < 0 || i < pr; i++) { u32 x = (u32)LD(a, WC); if (!x || t->c.exc) break; a += WC; if (WC == 2 && x >= 0xD800 && x < 0xDC00) { x = 0x10000 + ((x & 0x3FF) << 10) + ((u32)LD(a, 2) & 0x3FF); a += 2; } put8(&s, x); } }
            else for (int i = 0; pr < 0 || i < pr; i++) { char x = (char)LD(a + i, 1); if (!x || t->c.exc) break; sb_addn(&s, &x, 1); }
            int cols = 0;
            for (int i = 0; i < s.n; i++) if ((s.b[i] & 0xC0) != 0x80 || !wd) cols++;
            if (!left) pad(o, ' ', w - cols);
            if (s.b) sb_addn(o, s.b, s.n);
            if (left) pad(o, ' ', w - cols);
            kfree(s.b);
            break;
        }
        case 'n': { u64 a = vi(v); STO(a, (u64)o->n, is64 ? 8 : 4); break; }
        case 'm': sb_add(o, "error"); break;
        case '@': mac_desc(g, t, vi(v), o); break;
        case '%': sb_add(o, "%"); break;
        case 0: return;
        default: { char b = (char)c; sb_addn(o, &b, 1); }
        }
    }
}

/* ---------------------------------------------------------------- FILE */
static u64 fstride(Guest *g) { return WIN ? 48 : 160; }
u64 g_fileptr(Guest *g, int i) { return g->file_at + (u64)i * fstride(g); }
static GFile *fp_(Guest *g, u64 a) {
    u64 i = (a - g->file_at) / fstride(g);
    if (a < g->file_at || i >= GFILES || !g->file[i].used) return 0;
    return &g->file[i];
}
void libc_init(Guest *g) {
    g->file_at = g_alloc(g, 160 * GFILES + 64);
    for (int i = 0; i < 160 * GFILES; i += 8) { u64 z = 0; sp_poke(&g->sp, g->file_at + i, &z, 8); }
    for (int i = 0; i < 3; i++) { g->file[i].used = 1; g->file[i].fd = i; }
}
static i64 hwrite(Guest *g, int fd, const char *b, int n) {         /* write from host memory */
    if (fd < 0 || fd >= GFDS || !g->fd[fd].kind) return -9;
    Fd *f = &g->fd[fd];
    if (f->kind == FD_TTY) g_out(g, b, n);
    else if (f->kind == FD_FILE) { if (f->flags & 02000) f->pos = fs[f->node].len; if (!fs_write(f->node, f->pos, b, (u32)n)) return -28; f->pos += n; }
    else if (f->kind == FD_PIPE) { if (n > (int)sizeof f->p->b - f->p->n) n = (int)sizeof f->p->b - f->p->n; memcpy(f->p->b + f->p->n, b, n); f->p->n += n; }
    return n;
}
static u64 fout(Guest *g, Thr *t, u64 fp, const char *b, int n) {
    GFile *f = fp_(g, fp);
    if (!f) return seterr(g, t, 9);
    i64 r = hwrite(g, f->fd, b, n);
    if (r < 0) { f->err = 1; return seterr(g, t, 9); }
    return (u64)n;
}
/* -1 end of file, -2 would have to wait */
static int gch(Guest *g, Thr *t, GFile *f) {
    if (f->npb) return f->pb[--f->npb];
    if (f->fd < 0 || f->fd >= GFDS) return -1;
    Fd *d = &g->fd[f->fd];
    if (d->kind == FD_FILE) { FNode *x = &fs[d->node]; if (d->pos >= (u64)x->len) { f->eof = 1; return -1; } return (u8)x->data[d->pos++]; }
    if (d->kind == FD_TTY) {
        if (!g_tty_ready(g)) return -2;
        if (g->it == g->ih) { f->eof = 1; return -1; }
        int c = (u8)g->in[g->it];
        g->it = (g->it + 1) % (int)sizeof g->in;
        return c;
    }
    if (d->kind == FD_PIPE) { Pipe *p = d->p; if (!p->n) { if (p->writers) return -2; f->eof = 1; return -1; } int c = (u8)p->b[0]; memmove(p->b, p->b + 1, --p->n); return c; }
    (void)t;
    f->eof = 1;
    return -1;
}
static void ungch(GFile *f, int c) { if (c >= 0 && f->npb < (int)sizeof f->pb) { f->pb[f->npb++] = (u8)c; f->eof = 0; } }
static u64 out_free(Guest *g, Thr *t, u64 fp, Sb *s) { u64 r = fout(g, t, fp, s->b ? s->b : "", s->n); kfree(s->b); return r == ~0ull ? r : (u64)s->n; }
static u64 sout(Thr *t, u64 d, u64 max, Sb *s, int trunc_ret) {      /* snprintf semantics */
    int n = s->n;
    if (max) { u64 k = (u64)n < max - 1 ? (u64)n : max - 1; if (k) { for (u64 i = 0; i < k; i++) STO(d + i, (u8)s->b[i], 1); } STO(d + k, 0, 1); }
    kfree(s->b);
    return trunc_ret && (u64)n >= max ? ~0ull : (u64)n;
}
static u64 swout(Guest *g, Thr *t, u64 d, u64 max, Sb *s) {
    int n = 0;
    const char *p = s->b ? s->b : "";
    while (*p) {
        u32 c = (u8)*p++;
        int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (k) c &= 0x3F >> k;
        while (k-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 63);
        if (WC == 2 && c >= 0x10000) { if ((u64)n + 1 < max) STO(d + (u64)n * 2, 0xD800 + ((c - 0x10000) >> 10), 2); n++; c = 0xDC00 + (c & 0x3FF); }
        if ((u64)n + 1 < max) STO(d + (u64)n * WC, c, WC);
        n++;
    }
    if (max) STO(d + ((u64)n < max ? (u64)n : max - 1) * WC, 0, WC);
    kfree(s->b);
    return (u64)n < max ? (u64)n : ~0ull;
}
#define FMT(v, f) Sb s = {0}; Va va = v; g_fmt(&va, f, 0, &s)
#define FMTW(v, f) Sb s = {0}; Va va = v; g_fmt(&va, f, 1, &s)
F(printf) { FMT(va_args(g, t, 1, 0), A(0)); return out_free(g, t, g_fileptr(g, 1), &s); }
F(vprintf) { FMT(va_ptr(g, t, A(1)), A(0)); return out_free(g, t, g_fileptr(g, 1), &s); }
F(fprintf) { FMT(va_args(g, t, 2, 0), A(1)); return out_free(g, t, A(0), &s); }
F(vfprintf) { FMT(va_ptr(g, t, A(2)), A(1)); return out_free(g, t, A(0), &s); }
F(sprintf) { FMT(va_args(g, t, 2, 0), A(1)); return sout(t, A(0), 1u << 30, &s, 0); }
F(vsprintf) { FMT(va_ptr(g, t, A(2)), A(1)); return sout(t, A(0), 1u << 30, &s, 0); }
F(snprintf) { FMT(va_args(g, t, 3, 0), A(2)); return sout(t, A(0), A(1), &s, 0); }
F(_snprintf) { FMT(va_args(g, t, 3, 0), A(2)); return sout(t, A(0), A(1), &s, 1); }
F(vsnprintf) { FMT(va_ptr(g, t, A(3)), A(2)); return sout(t, A(0), A(1), &s, 0); }
F(_vsnprintf) { FMT(va_ptr(g, t, A(3)), A(2)); return sout(t, A(0), A(1), &s, 1); }
F(sprintf_chk) { FMT(va_args(g, t, 4, 0), A(3)); return sout(t, A(0), A(2), &s, 0); }
F(snprintf_chk) { FMT(va_args(g, t, 5, 0), A(4)); return sout(t, A(0), A(1), &s, 0); }
F(vsnprintf_chk) { FMT(va_ptr(g, t, A(5)), A(4)); return sout(t, A(0), A(1), &s, 0); }
F(vsprintf_chk) { FMT(va_ptr(g, t, A(4)), A(3)); return sout(t, A(0), A(2), &s, 0); }
F(asprintf) { FMT(va_args(g, t, 2, 0), A(1)); u64 p = g_alloc(g, (u64)s.n + 1); STO(A(0), p, 8); return sout(t, p, (u64)s.n + 1, &s, 0); }
F(vasprintf) { FMT(va_ptr(g, t, A(2)), A(1)); u64 p = g_alloc(g, (u64)s.n + 1); STO(A(0), p, 8); return sout(t, p, (u64)s.n + 1, &s, 0); }
F(wprintf) { FMTW(va_args(g, t, 1, 0), A(0)); return out_free(g, t, g_fileptr(g, 1), &s); }
F(fwprintf) { FMTW(va_args(g, t, 2, 0), A(1)); return out_free(g, t, A(0), &s); }
F(vfwprintf) { FMTW(va_ptr(g, t, A(2)), A(1)); return out_free(g, t, A(0), &s); }
F(swprintf) { FMTW(va_args(g, t, 3, 0), A(2)); return swout(g, t, A(0), A(1), &s); }
F(vsnwprintf) { FMTW(va_ptr(g, t, A(3)), A(2)); return swout(g, t, A(0), A(1), &s); }
/* ucrt: (options, stream/buffer, [size], format, locale, va_list) */
F(ucrt_vfprintf) { FMT(va_ptr(g, t, A(4)), A(2)); return out_free(g, t, A(1), &s); }
F(ucrt_vfwprintf) { FMTW(va_ptr(g, t, A(4)), A(2)); return out_free(g, t, A(1), &s); }
F(ucrt_vsprintf) {
    FMT(va_ptr(g, t, A(5)), A(3));
    u64 b = A(1), n = A(2);
    if (!b) { kfree(s.b); return (u64)s.n; }
    return sout(t, b, n > 1u << 30 ? 1u << 30 : n, &s, !(A(0) & 2));
}
F(ucrt_vswprintf) { FMTW(va_ptr(g, t, A(5)), A(3)); u64 b = A(1), n = A(2); if (!b) { u64 k = (u64)s.n; kfree(s.b); return k; } return swout(g, t, b, n > 1u << 30 ? 1u << 30 : n, &s); }

/* scanf: rolls everything back and waits if the terminal runs dry half way */
typedef struct { Guest *g; Thr *t; GFile *f; u64 s; int n, stall; u8 seen[1024]; } In;
static int ig(In *i) {
    int c;
    Thr *t = i->t;
    if (i->f) { c = gch(i->g, i->t, i->f); if (c == -2) { i->stall = 1; return -1; } } else { c = (int)LD(i->s, 1); if (!c) return -1; i->s++; }
    if (c >= 0 && i->n < 1024) i->seen[i->n] = (u8)c;
    if (c >= 0) i->n++;
    return c;
}
static void iu(In *i, int c) { if (c < 0) return; if (i->f) ungch(i->f, c); else i->s--; i->n--; }
static u64 scan(In *in, Va *v, u64 f) {
    Guest *g = in->g; Thr *t = in->t;
    int got = 0, c;
    for (;; f++) {
        u32 fc = (u32)LD(f, 1);
        if (!fc) break;
        if (fc == ' ' || (fc >= 9 && fc <= 13)) { while ((c = ig(in)) == ' ' || (c >= 9 && c <= 13)) ; iu(in, c); if (in->stall) in->stall = LD(f + 1, 1) != 0; if (in->stall) goto stall; continue; }
        if (fc != '%') { c = ig(in); if (in->stall) goto stall; if (c != (int)fc) { iu(in, c); break; } continue; }
        int sup = 0, w = 0, l = 0, h = 0;
        fc = (u32)LD(++f, 1);
        if (fc == '*') { sup = 1; fc = (u32)LD(++f, 1); }
        while (fc >= '0' && fc <= '9') { w = w * 10 + (int)fc - '0'; fc = (u32)LD(++f, 1); }
        for (;; fc = (u32)LD(++f, 1)) { if (fc == 'l') l++; else if (fc == 'h') h++; else if (fc == 'L' || fc == 'j' || fc == 'z' || fc == 't' || fc == 'q') l = 2; else if (fc == 'I' && WIN) { l = 2; if (LD(f + 1, 1) == '6') f += 2; } else break; }
        if (fc != 'c' && fc != '[' && fc != 'n' && fc != '%') { while ((c = ig(in)) == ' ' || (c >= 9 && c <= 13)) ; iu(in, c); if (in->stall) goto stall; if (c < 0) { if (!got) got = -1; break; } }
        u64 dst = sup || fc == '%' ? 0 : vi(v);
        if (fc == 'n') { STO(dst, (u64)in->n, 4); continue; }
        if (fc == '%') { c = ig(in); if (c != '%') { iu(in, c); break; } continue; }
        if (fc == 's' || fc == 'c' || fc == '[') {
            u8 set[32];
            int inv = 0, k = 0;
            memset(set, 0, 32);
            if (fc == '[') {
                f++;
                if (LD(f, 1) == '^') { inv = 1; f++; }
                int first = 1;
                for (;; f++, first = 0) { u32 a = (u32)LD(f, 1), b; if (!a || (a == ']' && !first)) break; b = a; if (LD(f + 1, 1) == '-' && LD(f + 2, 1) && LD(f + 2, 1) != ']') { b = (u32)LD(f + 2, 1); f += 2; } for (u32 x = a; x <= b; x++) set[x >> 3 & 31] |= (u8)(1 << (x & 7)); }
            }
            int max = w ? w : fc == 'c' ? 1 : 1 << 20;
            while (k < max) {
                c = ig(in);
                if (in->stall) goto stall;
                if (c < 0) break;
                if (fc == 's' && (c == ' ' || (c >= 9 && c <= 13))) { iu(in, c); break; }
                if (fc == '[' && ((set[c >> 3] >> (c & 7)) & 1) == inv) { iu(in, c); break; }
                if (dst) STO(dst + k, c, 1);
                k++;
            }
            if (!k) { if (c < 0 && !got) got = -1; break; }
            if (dst && fc != 'c') STO(dst + k, 0, 1);
            if (!sup) got++;
            continue;
        }
        char b[80];
        int k = 0, base = fc == 'd' || fc == 'u' ? 10 : fc == 'x' || fc == 'X' || fc == 'p' ? 16 : fc == 'o' ? 8 : fc == 'i' ? 0 : -1;
        if (!w || w > 78) w = 78;
        while (k < w) {
            c = ig(in);
            if (in->stall) goto stall;
            int lc = lower(c), ok = c >= '0' && c <= '9';
            if ((c == '-' || c == '+') && (!k || (base < 0 && lower(b[k - 1]) == 'e'))) ok = 1;
            if (base < 0 && (c == '.' || lc == 'e')) ok = 1;
            if ((base == 16 || base == 0) && ((lc >= 'a' && lc <= 'f') || lc == 'x')) ok = 1;
            if (!ok) { iu(in, c); break; }
            b[k++] = (char)c;
        }
        b[k] = 0;
        if (!k) break;
        if (base < 0) {
            double d = parsed(b, &c);
            if (!c) break;
            if (dst) { if (l) { union { double d; u64 u; } x = {d}; STO(dst, x.u, 8); } else { union { float f; u32 u; } x = {(float)d}; STO(dst, x.u, 4); } }
        } else {
            char *p = b;
            int neg = 0;
            u64 x = 0;
            if (*p == '-' || *p == '+') neg = *p++ == '-';
            if (p[0] == '0' && lower(p[1]) == 'x') { p += 2; base = 16; } else if (!base) base = p[0] == '0' ? 8 : 10;
            if (!*p) break;
            for (; *p; p++) x = x * (u64)base + (u64)(*p <= '9' ? *p - '0' : lower(*p) - 'a' + 10);
            if (neg) x = 0 - x;
            if (dst) STO(dst, x, l >= 2 || fc == 'p' ? 8 : l == 1 ? LONGSZ : h >= 2 ? 1 : h ? 2 : 4);
        }
        if (!sup) got++;
    }
    return (u64)(i64)got;
stall:
    for (int i = (in->n > 1024 ? 1024 : in->n) - 1; i >= 0; i--) ungch(in->f, in->seen[i]);
    return block(t);
}
static In inf_(Guest *g, Thr *t, u64 fp) { In i; memset(&i, 0, sizeof i); i.g = g; i.t = t; i.f = fp_(g, fp); return i; }
static In ins_(Guest *g, Thr *t, u64 s) { In i; memset(&i, 0, sizeof i); i.g = g; i.t = t; i.s = s; return i; }
F(scanf) { In i = inf_(g, t, g_fileptr(g, 0)); Va v = va_args(g, t, 1, 0); return scan(&i, &v, A(0)); }
F(fscanf) { In i = inf_(g, t, A(0)); Va v = va_args(g, t, 2, 0); return scan(&i, &v, A(1)); }
F(sscanf) { In i = ins_(g, t, A(0)); Va v = va_args(g, t, 2, 0); return scan(&i, &v, A(1)); }
F(ucrt_vfscanf) { In i = inf_(g, t, A(1)); Va v = va_ptr(g, t, A(4)); return scan(&i, &v, A(2)); }
F(ucrt_vsscanf) { In i = ins_(g, t, A(1)); Va v = va_ptr(g, t, A(5)); return scan(&i, &v, A(3)); }

static u64 lineout(Guest *g, Thr *t, u64 fp, u64 s, int nl) {
    u64 n = g_len(t, s);
    char *b = kmalloc((u32)n + 2);
    if (!b) return ~0ull;
    sp_get(&g->sp, s, b, n);
    if (nl) b[n] = '\n';
    u64 r = fout(g, t, fp, b, (int)n + nl);
    kfree(b);
    return r == ~0ull ? r : 1;
}
F(puts) { return lineout(g, t, g_fileptr(g, 1), A(0), 1); }
F(fputs) { return lineout(g, t, A(1), A(0), 0); }
F(putchar) { char c = (char)A(0); fout(g, t, g_fileptr(g, 1), &c, 1); return (u8)c; }
F(fputc) { char c = (char)A(0); return fout(g, t, A(1), &c, 1) == ~0ull ? ~0ull : (u8)c; }
F(fputwc) { Sb s = {0}; put8(&s, (u32)A(0)); out_free(g, t, A(1), &s); return A(0); }
F(putwchar) { Sb s = {0}; put8(&s, (u32)A(0)); out_free(g, t, g_fileptr(g, 1), &s); return A(0); }
F(fputws) { u64 p = A(0); Sb s = {0}; sb_addn(&s, "", 0); for (u32 c; (c = (u32)LD(p, WC)); p += WC) put8(&s, c); return out_free(g, t, A(1), &s); }
F(fwrite) {
    u64 n = A(1) * A(2), p = A(0);
    GFile *f = fp_(g, A(3));
    if (!f || !A(1)) return 0;
    char b[1024];
    for (u64 i = 0; i < n;) { u64 k = n - i > 1024 ? 1024 : n - i; if (!sp_get(&g->sp, p + i, b, k)) { LD(p + i, 1); return 0; } if (hwrite(g, f->fd, b, (int)k) < 0) { f->err = 1; return i / A(1); } i += k; }
    return A(2);
}
F(fread) {
    u64 n = A(1) * A(2), p = A(0), i = t->bl_arg;
    GFile *f = fp_(g, A(3));
    if (!f || !n) return 0;
    if (!t->b0) i = 0;
    for (; i < n; i++) { int c = gch(g, t, f); if (c == -2) { t->bl_arg = i; return block(t); } if (c < 0) break; STO(p + i, c, 1); }
    return i / A(1);
}
static u64 dogets(Guest *g, Thr *t, GFile *f, u64 b, u64 max, int keep) {
    u64 i = 0;
    int c = 0;
    if (!f) return 0;
    while (i + 1 < max) { c = gch(g, t, f); if (c < 0) break; STO(b + i++, c, 1); if (c == '\n') break; }
    if (c == -2) { while (i--) ungch(f, (int)LD(b + i, 1)); return block(t); }
    if (c < 0 && !i) return 0;
    if (!keep && i && c == '\n') i--;
    STO(b + i, 0, 1);
    return b;
}
F(fgets) { return dogets(g, t, fp_(g, A(2)), A(0), (u32)A(1), 1); }
F(gets) { return dogets(g, t, fp_(g, g_fileptr(g, 0)), A(0), 1 << 20, 0); }
F(getline) {
    GFile *f = fp_(g, A(2));
    if (!f) return ~0ull;
    u64 b = LD(A(0), 8), cap = LD(A(1), 8);
    if (!b || cap < 4096) { b = g_realloc(g, b, 4096); STO(A(0), b, 8); STO(A(1), 4096, 8); cap = 4096; }
    u64 r = dogets(g, t, f, b, cap, 1);
    return t->act == ACT_BLOCK ? 0 : r ? g_len(t, b) : ~0ull;
}
F(fgetc) { GFile *f = fp_(g, A(0)); int c = f ? gch(g, t, f) : -1; return c == -2 ? block(t) : (u64)(i64)c; }
F(getchar) { GFile *f = &g->file[0]; int c = gch(g, t, f); return c == -2 ? block(t) : (u64)(i64)c; }
F(ungetc) { GFile *f = fp_(g, A(1)); if (f) ungch(f, (int)(u8)A(0)); return A(0); }
F(getch) {                                                           /* conio: one key, no echo */
    if (!g->raw) { g->raw = 1; t->bl_arg = 77; }
    if (g->it == g->ih) return block(t);
    int c = (u8)g->in[g->it];
    g->it = (g->it + 1) % (int)sizeof g->in;
    if (t->bl_arg == 77) { g->raw = 0; t->bl_arg = 0; }
    return c == 127 ? 8 : (u64)c;
}
F(kbhit) { if (!g->raw) g->raw = 1; return g->it != g->ih; }
static u64 newfile(Guest *g, Thr *t, int fd) {
    for (int i = 3; i < GFILES; i++) if (!g->file[i].used) { memset(&g->file[i], 0, sizeof g->file[i]); g->file[i].used = 1; g->file[i].fd = fd; return g_fileptr(g, i); }
    g_close(g, fd);
    seterr(g, t, 24);
    return 0;
}
static int mode(const char *m) {
    int fl = m[0] == 'r' ? 0 : m[0] == 'w' ? 01101 : 02101;
    for (; *m; m++) if (*m == '+') fl = (fl & ~3) | 2;
    return fl;
}
static u64 fopen_(Guest *g, Thr *t, const char *p, const char *m) { int fd = g_open(g, p, mode(m)); if (fd < 0) { seterr(g, t, -fd); return 0; } return newfile(g, t, fd); }
F(fopen) { char p[256], m[16]; g_s(g, t, A(0), p, 256); g_s(g, t, A(1), m, 16); return fopen_(g, t, p, m); }
F(wfopen) { char p[256], m[16]; g_ws(g, t, A(0), p, 256); g_ws(g, t, A(1), m, 16); return fopen_(g, t, p, m); }
F(fopen_s) { char p[256], m[16]; g_s(g, t, A(1), p, 256); g_s(g, t, A(2), m, 16); u64 f = fopen_(g, t, p, m); STO(A(0), f, 8); return f ? 0 : LD(libc_errno(g, t), 4); }
F(fdopen) { return newfile(g, t, (int)A(0)); }
F(fclose) { GFile *f = fp_(g, A(0)); if (!f) return ~0ull; g_close(g, f->fd); f->used = 0; return 0; }
F(fseek) { GFile *f = fp_(g, A(0)); if (!f) return ~0ull; i64 off = WIN && 0 ? 0 : (i64)A(1); if (WIN) off = (i32)off; if ((int)A(2) == 1) off -= f->npb; f->npb = f->eof = 0; return res(g, t, g_seek(g, f->fd, off, (int)A(2))) == ~0ull ? ~0ull : 0; }
F(fseek64) { GFile *f = fp_(g, A(0)); if (!f) return ~0ull; i64 off = (i64)A(1); if ((int)A(2) == 1) off -= f->npb; f->npb = f->eof = 0; return g_seek(g, f->fd, off, (int)A(2)) < 0 ? ~0ull : 0; }
F(ftell) { GFile *f = fp_(g, A(0)); return f ? (u64)(g_seek(g, f->fd, 0, 1) - f->npb) : ~0ull; }
F(rewind) { GFile *f = fp_(g, A(0)); if (f) { f->npb = f->eof = f->err = 0; g_seek(g, f->fd, 0, 0); } (void)t; return 0; }
F(feof) { GFile *f = fp_(g, A(0)); return f && f->eof && !f->npb; }
F(ferror) { GFile *f = fp_(g, A(0)); return f && f->err; }
F(clearerr) { GFile *f = fp_(g, A(0)); if (f) f->eof = f->err = 0; return 0; }
F(fileno) { GFile *f = fp_(g, A(0)); return f ? (u64)f->fd : ~0ull; }
F(isatty) { int fd = (int)A(0); return fd >= 0 && fd < GFDS && g->fd[fd].kind == FD_TTY; }
F(ret0) { UN; return 0; }
F(ret1) { UN; return 1; }
F(retm1) { UN; return ~0ull; }
F(retarg0) { return A(0); }
static const char *errs[] = {"No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted system call", "Input/output error", "No such device or address", "Argument list too long", "Exec format error", "Bad file descriptor", "No child processes", "Resource temporarily unavailable", "Cannot allocate memory", "Permission denied", "Bad address", "Block device required", "Device busy", "File exists", "Improper link", "No such device", "Not a directory", "Is a directory", "Invalid argument"};
static const char *estr(int e) { return e >= 0 && e < 23 ? errs[e] : e == 34 ? "Result too large" : e == 39 || e == 41 || e == 66 ? "Directory not empty" : "Unknown error"; }
static u64 sbuf(Guest *g, Thr *t, const char *s) { static char k[1]; (void)k; u64 a = t->cs[0]; if (!a) a = t->cs[0] = g_alloc(g, 512); g_puts(t, a, s); return a; }
F(strerror) { return sbuf(g, t, estr((int)A(0))); }
F(perror) { char b[256], o[330]; g_s(g, t, A(0), b, 256); int n = fmt(o, 330, "%s%s%s\n", b, b[0] ? ": " : "", estr((int)LD(libc_errno(g, t), 4))); fout(g, t, g_fileptr(g, 2), o, n); return 0; }
F(errno) { return libc_errno(g, t); }

/* POSIX-style file calls */
static int oflags(Guest *g, int f) {                                 /* the target's O_ flags -> Linux's */
    int r = f & 3;
    if (WIN) { if (f & 8) r |= 02000; if (f & 0x100) r |= 0100; if (f & 0x200) r |= 01000; if (f & 0x400) r |= 0200; }
    else { if (f & 4) r |= 04000; if (f & 8) r |= 02000; if (f & 0x200) r |= 0100; if (f & 0x400) r |= 01000; if (f & 0x800) r |= 0200; if (f & 0x100000) r |= 0200000; }
    return r;
}
F(open) { char p[256]; g_s(g, t, A(0), p, 256); return res(g, t, g_open(g, p, oflags(g, (int)A(1)))); }
F(openat) { char p[256]; g_s(g, t, A(1), p, 256); return res(g, t, g_open(g, p, oflags(g, (int)A(2)))); }
F(wopen) { char p[256]; g_ws(g, t, A(0), p, 256); return res(g, t, g_open(g, p, oflags(g, (int)A(1)))); }
F(read) { i64 r = g_read(g, t, (int)A(0), A(1), WIN ? (u32)A(2) : A(2)); return t->act == ACT_BLOCK ? 0 : res(g, t, r); }
F(write) { i64 r = g_write(g, t, (int)A(0), A(1), WIN ? (u32)A(2) : A(2)); return t->act == ACT_BLOCK ? 0 : res(g, t, r); }
F(close) { return res(g, t, g_close(g, (int)A(0))); }
F(lseek) { return res(g, t, g_seek(g, (int)A(0), WIN ? (i32)A(1) : (i64)A(1), (int)A(2))); }
F(lseeki64) { return res(g, t, g_seek(g, (int)A(0), (i64)A(1), (int)A(2))); }
F(pread) { int fd = (int)A(0); i64 o = g_seek(g, fd, 0, 1); if (o < 0) return res(g, t, o); g_seek(g, fd, (i64)A(3), 0); i64 r = g_read(g, t, fd, A(1), A(2)); g_seek(g, fd, o, 0); return res(g, t, r); }
static u64 rm(Guest *g, Thr *t, const char *p, int dir) {
    int n = g_path(g, p, 0, 0);
    if (n <= 0) return seterr(g, t, 2);
    if (dir >= 0 && fs[n].dir != dir) return seterr(g, t, dir ? 20 : 21);
    if (fs[n].dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) return seterr(g, t, 39);
    if (guard_deny(g->name, n)) return seterr(g, t, 13);
    fs_del(n);
    return 0;
}
F(remove) { char p[256]; g_s(g, t, A(0), p, 256); return rm(g, t, p, -1); }
F(unlink) { char p[256]; g_s(g, t, A(0), p, 256); return rm(g, t, p, 0); }
F(rmdir) { char p[256]; g_s(g, t, A(0), p, 256); return rm(g, t, p, 1); }
F(mkdir) { char p[256]; g_s(g, t, A(0), p, 256); int r = g_mk(g, p, 1); return r < 0 ? seterr(g, t, -r) : 0; }
F(rename) {
    char a[256], b[256];
    g_s(g, t, A(0), a, 256); g_s(g, t, A(1), b, 256);
    int n = g_path(g, a, 0, 0), m = g_path(g, b, 0, 0);
    if (n <= 0) return seterr(g, t, 2);
    if (n == m) return 0;
    if (guard_deny(g->name, n) || (m > 0 && guard_deny(g->name, m))) return seterr(g, t, 13);
    if (m > 0) fs_del(m);
    m = g_mk(g, b, 0);
    if (m < 0) return seterr(g, t, -m);
    scpy(fs[n].name, fs[m].name, sizeof fs[n].name);
    int par = fs[m].parent;
    fs_del(m);
    fs[n].parent = par;
    return 0;
}
F(access) { char p[256]; g_s(g, t, A(0), p, 256); return g_path(g, p, 0, 0) < 0 ? seterr(g, t, 2) : 0; }
F(getcwd) { char p[256]; fs_path(g->cwd, p, 200); if (WIN) { char q[260]; fmt(q, 260, "C:%s", p); for (char *c = q; *c; c++) if (*c == '/') *c = '\\'; scpy(p, q, 256); } u64 b = A(0); if (!b) b = g_alloc(g, 1024); g_puts(t, b, p); return b; }
F(chdir) { char p[256]; g_s(g, t, A(0), p, 256); int n = g_path(g, p, 0, 0); if (n < 0) return seterr(g, t, 2); if (!fs[n].dir) return seterr(g, t, 20); g->cwd = n; return 0; }

/* ---------------------------------------------------------------- memory and strings */
F(malloc) { return g_alloc(g, A(0)); (void)t; }
F(calloc) {
    u64 n = A(0) * A(1), p = g_alloc(g, n);
    static const u8 z[1024];
    if (p && n + 16 <= 65536) for (u64 i = 0; i < n; i += 1024) sp_poke(&g->sp, p + i, z, n - i > 1024 ? 1024 : n - i);
    return p;
}
F(realloc) { return g_realloc(g, A(0), A(1)); }
F(free) { g_mfree(g, A(0)); return 0; }
F(msize) { return g_msize(g, A(0)); }
F(aligned_alloc) { u64 al = A(0), n = A(1); if (al <= 16) return g_alloc(g, n); u64 a = sp_find(&g->sp, 0x620000000000ull, n); sp_map(&g->sp, a, n, P_R | P_W); return a; }
F(posix_memalign) { u64 al = A(1), n = A(2), a; if (al <= 16) a = g_alloc(g, n); else { a = sp_find(&g->sp, 0x620000000000ull, n + 1); sp_map(&g->sp, a, n + 1, P_R | P_W); } STO(A(0), a, 8); return a ? 0 : 12; }
static void cpy(Guest *g, Thr *t, u64 d, u64 s, u64 n) {
    u8 b[1024];
    if (d == s || !n) return;
    if (d > s && d < s + n) { while (n) { u64 k = n > 1024 ? 1024 : n; n -= k; if (!sp_get(&g->sp, s + n, b, k)) { LD(s + n, 1); LD(s + n + k - 1, 1); return; } if (!sp_put(&g->sp, d + n, b, k)) { STO(d + n, 0, 1); STO(d + n + k - 1, 0, 1); return; } } return; }
    for (u64 i = 0; i < n;) { u64 k = n - i > 1024 ? 1024 : n - i; if (!sp_get(&g->sp, s + i, b, k)) { LD(s + i, 1); LD(s + i + k - 1, 1); return; } if (!sp_put(&g->sp, d + i, b, k)) { STO(d + i, 0, 1); STO(d + i + k - 1, 0, 1); return; } i += k; }
}
F(memcpy) { cpy(g, t, A(0), A(1), A(2)); return A(0); }
F(memccpy) { u64 d = A(0), s = A(1), n = A(3); for (u64 i = 0; i < n; i++) { u64 c = LD(s + i, 1); STO(d + i, c, 1); if (c == (A(2) & 255)) return d + i + 1; } return 0; }
F(memset) {
    u8 b[1024];
    u64 d = A(0), n = A(2);
    memset(b, (int)A(1), n < 1024 ? n : 1024);
    for (u64 i = 0; i < n;) { u64 k = n - i > 1024 ? 1024 : n - i; if (!sp_put(&g->sp, d + i, b, k)) { STO(d + i, 0, 1); STO(d + i + k - 1, 0, 1); break; } i += k; }
    return d;
}
F(bzero) { u64 d = A(0), n = A(1); for (u64 i = 0; i < n; i++) STO(d + i, 0, 1); return 0; }
F(memset_pattern16) { u64 d = A(0), p = A(1), n = A(2); for (u64 i = 0; i < n; i++) STO(d + i, LD(p + (i & 15), 1), 1); return 0; }
F(memcmp) { u64 a = A(0), b = A(1), n = A(2); for (u64 i = 0; i < n && !t->c.exc; i++) { int x = (int)LD(a + i, 1) - (int)LD(b + i, 1); if (x) return (u64)(i64)x; } return 0; }
F(memchr) { u64 a = A(0), c = A(1) & 255, n = A(2); for (u64 i = 0; i < n && !t->c.exc; i++) if (LD(a + i, 1) == c) return a + i; return 0; }
F(strlen) { return g_len(t, A(0)); (void)g; }
F(strnlen) { u64 a = A(0), n = A(1), i = 0; while (i < n && LD(a + i, 1)) i++; return i; }
F(strcpy) { cpy(g, t, A(0), A(1), g_len(t, A(1)) + 1); return A(0); }
F(stpcpy) { u64 n = g_len(t, A(1)); cpy(g, t, A(0), A(1), n + 1); return A(0) + n; }
F(strncpy) { u64 d = A(0), s = A(1), n = A(2), i = 0; for (; i < n; i++) { u64 c = LD(s + i, 1); STO(d + i, c, 1); if (!c) break; } for (; i < n; i++) STO(d + i, 0, 1); return d; }
F(strlcpy) { u64 n = g_len(t, A(1)), m = A(2); if (m) { u64 k = n < m - 1 ? n : m - 1; cpy(g, t, A(0), A(1), k); STO(A(0) + k, 0, 1); } return n; }
F(strlcat) { u64 a = g_len(t, A(0)), n = g_len(t, A(1)), m = A(2); if (a < m) { u64 k = n < m - a - 1 ? n : m - a - 1; cpy(g, t, A(0) + a, A(1), k); STO(A(0) + a + k, 0, 1); } return a + n; }
F(strcat) { cpy(g, t, A(0) + g_len(t, A(0)), A(1), g_len(t, A(1)) + 1); return A(0); }
F(strncat) { u64 d = A(0) + g_len(t, A(0)), s = A(1), n = A(2), i = 0; for (; i < n; i++) { u64 c = LD(s + i, 1); if (!c) break; STO(d + i, c, 1); } STO(d + i, 0, 1); return A(0); }
F(strcpy_s) { u64 n = g_len(t, A(2)) + 1; if (n > A(1)) { STO(A(0), 0, 1); return 34; } cpy(g, t, A(0), A(2), n); return 0; }
F(strcat_s) { u64 a = g_len(t, A(0)), n = g_len(t, A(2)) + 1; if (a + n > A(1)) return 34; cpy(g, t, A(0) + a, A(2), n); return 0; }
static u64 cmp_(Thr *t, u64 a, u64 b, u64 n, int ci, int z) { for (u64 i = 0; i < n && !t->c.exc; i++) { int x = (int)LD(a + i * z, z), y = (int)LD(b + i * z, z); if (ci) { x = lower(x); y = lower(y); } if (x != y) return (u64)(i64)(x < y ? -1 : 1); if (!x) break; } return 0; }
F(strcmp) { return cmp_(t, A(0), A(1), ~0ull, 0, 1); }
F(strncmp) { return cmp_(t, A(0), A(1), A(2), 0, 1); }
F(stricmp) { return cmp_(t, A(0), A(1), ~0ull, 1, 1); }
F(strnicmp) { return cmp_(t, A(0), A(1), A(2), 1, 1); }
F(strchr) { u64 a = A(0), c = A(1) & 255; for (; !t->c.exc; a++) { u64 x = LD(a, 1); if (x == c) return a; if (!x) break; } return 0; }
F(strrchr) { u64 a = A(0), c = A(1) & 255, r = 0; for (; !t->c.exc; a++) { u64 x = LD(a, 1); if (x == c) r = a; if (!x) break; } return r; }
static u64 str_(Thr *t, u64 h, u64 n, u64 max, int ci) { u64 l = g_len(t, n); if (!l) return h; for (u64 i = 0; i < max && LD(h, 1) && !t->c.exc; h++, i++) if (!cmp_(t, h, n, l, ci, 1)) return h; return 0; }
F(strstr) { return str_(t, A(0), A(1), ~0ull, 0); }
F(strcasestr) { return str_(t, A(0), A(1), ~0ull, 1); }
F(strnstr) { return str_(t, A(0), A(1), A(2), 0); }
static int inset(Thr *t, u64 s, u64 c) { for (u64 x; (x = LD(s, 1)) != 0; s++) if (x == c) return 1; return 0; }
F(strspn) { u64 a = A(0), n = 0, c; while ((c = LD(a + n, 1)) && inset(t, A(1), c)) n++; return n; }
F(strcspn) { u64 a = A(0), n = 0, c; while ((c = LD(a + n, 1)) && !inset(t, A(1), c)) n++; return n; }
F(strpbrk) { u64 a = A(0), c; for (; (c = LD(a, 1)) != 0; a++) if (inset(t, A(1), c)) return a; return 0; }
static u64 tok(Thr *t, u64 s, u64 d, u64 *sv) { u64 c; if (!s) s = *sv; if (!s) return 0; while ((c = LD(s, 1)) && inset(t, d, c)) s++; if (!c) { *sv = 0; return 0; } u64 b = s; while ((c = LD(s, 1)) && !inset(t, d, c)) s++; if (c) { STO(s, 0, 1); *sv = s + 1; } else *sv = 0; return b; }
F(strtok) { return tok(t, A(0), A(1), &t->cs[1]); }
F(strtok_r) { u64 sv = LD(A(2), 8), r = tok(t, A(0), A(1), &sv); STO(A(2), sv, 8); return r; }
F(strsep) { u64 s = LD(A(0), 8), b = s, c; if (!s) return 0; while ((c = LD(s, 1)) && !inset(t, A(1), c)) s++; if (c) { STO(s, 0, 1); STO(A(0), s + 1, 8); } else STO(A(0), 0, 8); return b; }
F(strdup) { u64 n = g_len(t, A(0)) + 1, p = g_alloc(g, n); if (p) cpy(g, t, p, A(0), n); return p; }
F(strndup) { u64 n = 0, m = A(1); while (n < m && LD(A(0) + n, 1)) n++; u64 p = g_alloc(g, n + 1); if (p) { cpy(g, t, p, A(0), n); STO(p + n, 0, 1); } return p; }
F(strlwr) { for (u64 a = A(0), c; (c = LD(a, 1)) != 0; a++) STO(a, lower((int)c), 1); return A(0); }
F(strupr) { for (u64 a = A(0), c; (c = LD(a, 1)) != 0; a++) if (c >= 'a' && c <= 'z') STO(a, c - 32, 1); return A(0); }
F(strrev) { u64 a = A(0), n = g_len(t, a); for (u64 i = 0; i < n / 2; i++) { u64 x = LD(a + i, 1), y = LD(a + n - 1 - i, 1); STO(a + i, y, 1); STO(a + n - 1 - i, x, 1); } return a; }
F(wcslen) { u64 a = A(0), n = 0; while (LD(a + n * WC, WC)) n++; return n; }
F(wcscpy) { u64 a = A(1), n = 0; while (LD(a + n * WC, WC)) n++; cpy(g, t, A(0), a, (n + 1) * WC); return A(0); }
F(wcscpy_s) { u64 a = A(2), n = 0; while (LD(a + n * WC, WC)) n++; if (n >= A(1)) return 34; cpy(g, t, A(0), a, (n + 1) * WC); return 0; }
F(wcsncpy) { u64 d = A(0), s = A(1), n = A(2), i = 0; for (; i < n; i++) { u64 c = LD(s + i * WC, WC); STO(d + i * WC, c, WC); if (!c) break; } for (; i < n; i++) STO(d + i * WC, 0, WC); return d; }
F(wcscat) { u64 d = A(0), s = A(1), c; while (LD(d, WC)) d += WC; do { c = LD(s, WC); STO(d, c, WC); s += WC; d += WC; } while (c); return A(0); }
F(wcscmp) { return cmp_(t, A(0), A(1), ~0ull, 0, WC); }
F(wcsncmp) { return cmp_(t, A(0), A(1), A(2), 0, WC); }
F(wcsicmp) { return cmp_(t, A(0), A(1), ~0ull, 1, WC); }
F(wcsnicmp) { return cmp_(t, A(0), A(1), A(2), 1, WC); }
F(wcschr) { u64 a = A(0), c = A(1) & (WC == 2 ? 0xFFFF : ~0u); for (; !t->c.exc; a += WC) { u64 x = LD(a, WC); if (x == c) return a; if (!x) break; } return 0; }
F(wcsrchr) { u64 a = A(0), c = A(1) & (WC == 2 ? 0xFFFF : ~0u), r = 0; for (; !t->c.exc; a += WC) { u64 x = LD(a, WC); if (x == c) r = a; if (!x) break; } return r; }
F(wcsdup) { u64 a = A(0), n = 0; while (LD(a + n * WC, WC)) n++; u64 p = g_alloc(g, (n + 1) * WC); cpy(g, t, p, a, (n + 1) * WC); return p; }
F(wcsstr) { u64 h = A(0), n = A(1), l = 0; while (LD(n + l * WC, WC)) l++; if (!l) return h; for (; LD(h, WC); h += WC) if (!cmp_(t, h, n, l, 0, WC)) return h; return 0; }
F(wmemset) { u64 a = A(0); for (u64 i = 0; i < A(2); i++) STO(a + i * WC, A(1), WC); return a; }
F(wcsncat) { u64 d = A(0), s = A(1), n = A(2), c = 1; while (LD(d, WC)) d += WC; for (; n && (c = LD(s, WC)); n--, s += WC, d += WC) STO(d, c, WC); STO(d, 0, WC); return A(0); }
F(wcswidth) { u64 a = A(0), n = 0; while (n < A(1) && LD(a + n * WC, WC)) n++; return n; }
F(fgetln) {
    GFile *f = fp_(g, A(0));
    if (!f) return 0;
    if (!t->cs[3]) t->cs[3] = g_alloc(g, 65536);
    u64 r = dogets(g, t, f, t->cs[3], 65536, 1);
    if (r) { u64 n = g_len(t, r); STO(A(1), n, 8); }
    return r;
}
F(setlocale) { return sbuf(g, t, "C"); }
F(mbstowcs) { u64 d = A(0), s = A(1), n = A(2), i = 0; for (;; i++) { u64 c = LD(s + i, 1); if (d) { if (i >= n) break; STO(d + i * WC, c, WC); } if (!c) break; } return i; }
F(wcstombs) { u64 d = A(0), s = A(1), n = A(2), i = 0; for (;; i++) { u64 c = LD(s + i * WC, WC); if (d) { if (i >= n) break; STO(d + i, c < 256 ? c : '?', 1); } if (!c) break; } return i; }

/* ---------------------------------------------------------------- ctype, numbers, misc */
#define CT(n, e) F(n) { u32 c = (u32)A(0); return (e) ? 1 : 0; }
#define AL(c) ((c | 32) >= 'a' && (c | 32) <= 'z')
#define DG(c) (c >= '0' && c <= '9')
CT(isalpha, AL(c)) CT(isdigit, DG(c)) CT(isalnum, AL(c) || DG(c)) CT(isspace, c == ' ' || (c >= 9 && c <= 13)) CT(isupper, c >= 'A' && c <= 'Z') CT(islower, c >= 'a' && c <= 'z')
CT(isxdigit, DG(c) || ((c | 32) >= 'a' && (c | 32) <= 'f')) CT(ispunct, c > 32 && c < 127 && !AL(c) && !DG(c)) CT(isprint, c >= 32 && c < 127) CT(isgraph, c > 32 && c < 127) CT(iscntrl, c < 32 || c == 127) CT(isblank, c == ' ' || c == 9) CT(isascii, c < 128)
F(tolower) { return (u64)(i64)lower((int)A(0)); }
F(toupper) { int c = (int)A(0); return (u64)(i64)(c >= 'a' && c <= 'z' ? c - 32 : c); }
static u32 runetype(u32 c) {
    u32 r = 0;
    if (c >= 128) return 0;
    if (AL(c)) r |= 0x100 | (c & 32 ? 0x1000 : 0x8000);
    if (DG(c)) r |= 0x400 | (c - '0');
    if (DG(c) || ((c | 32) >= 'a' && (c | 32) <= 'f')) r |= 0x10000;
    if (c < 32 || c == 127) r |= 0x200;
    if (c > 32 && c < 127) r |= 0x800;
    if (c >= 32 && c < 127) r |= 0x40000;
    if (c == ' ' || (c >= 9 && c <= 13)) r |= 0x4000;
    if (c == ' ' || c == 9) r |= 0x20000;
    if ((r & 0x800) && !(r & 0x500)) r |= 0x2000;
    return r;
}
F(maskrune) { return runetype((u32)A(0)) & A(1); }
static u64 strtoi(Guest *g, Thr *t, u64 s, u64 end, int base, int bits, int sgn, int z) {
    u64 p = s, v = 0, c;
    int neg = 0, any = 0, ovf = 0;
    while ((c = LD(p, z)) == ' ' || (c >= 9 && c <= 13)) p += z;
    if (c == '-' || c == '+') { neg = c == '-'; p += z; }
    if ((base == 0 || base == 16) && LD(p, z) == '0' && (LD(p + z, z) | 32) == 'x') { p += 2 * z; base = 16; any = 1; }
    else if (!base) base = LD(p, z) == '0' ? 8 : 10;
    for (;; p += z) {
        c = LD(p, z);
        int d = DG(c) ? (int)c - '0' : AL(c) ? (int)(c | 32) - 'a' + 10 : 99;
        if (d >= base) break;
        any = 1;
        unsigned __int128 n = (unsigned __int128)v * (u64)base + (u64)d;
        if (n >> 64) ovf = 1;
        v = (u64)n;
    }
    if (end) STO(end, any ? p : s, 8);
    u64 lim = sgn ? (1ull << (bits - 1)) - !neg : bits == 64 ? ~0ull : (1ull << bits) - 1;
    if (ovf || v > lim) { seterr(g, t, 34); v = lim; if (!sgn) return v; }
    v = neg ? 0 - v : v;
    return bits == 32 ? (sgn ? (u64)(i64)(i32)v : (u32)v) : v;
}
F(atoi) { return (u32)strtoi(g, t, A(0), 0, 10, 32, 1, 1); }
F(atol) { return strtoi(g, t, A(0), 0, 10, LONGSZ * 8, 1, 1); }
F(atoll) { return strtoi(g, t, A(0), 0, 10, 64, 1, 1); }
F(wtoi) { return (u32)strtoi(g, t, A(0), 0, 10, 32, 1, WC); }
F(strtol) { return strtoi(g, t, A(0), A(1), (int)A(2), LONGSZ * 8, 1, 1); }
F(strtoul) { return strtoi(g, t, A(0), A(1), (int)A(2), LONGSZ * 8, 0, 1); }
F(strtoll) { return strtoi(g, t, A(0), A(1), (int)A(2), 64, 1, 1); }
F(strtoull) { return strtoi(g, t, A(0), A(1), (int)A(2), 64, 0, 1); }
F(wcstol) { return strtoi(g, t, A(0), A(1), (int)A(2), LONGSZ * 8, 1, WC); }
F(wcstoul) { return strtoi(g, t, A(0), A(1), (int)A(2), LONGSZ * 8, 0, WC); }
F(strtod) { char b[400]; int l; g_s(g, t, A(0), b, 400); double v = parsed(b, &l); if (A(1)) STO(A(1), A(0) + l, 8); gretd(t, v); return 0; }
F(strtof) { char b[400]; int l; g_s(g, t, A(0), b, 400); double v = parsed(b, &l); if (A(1)) STO(A(1), A(0) + l, 8); gretf(t, (float)v); return 0; }
F(atof) { char b[400]; g_s(g, t, A(0), b, 400); gretd(t, parsed(b, 0)); return 0; }
F(itoa) { char b[70], o[72]; i64 v = (i32)A(0); int bs = (int)A(2); if (bs == 10 && v < 0) { o[0] = '-'; u64s((u64)-v, 10, 0, o + 1); } else u64s((u32)v, bs, 0, o); (void)b; g_puts(t, A(1), o); return A(1); }
F(i64toa) { char o[72]; i64 v = (i64)A(0); int bs = (int)A(2); if (bs == 10 && v < 0) { o[0] = '-'; u64s(0 - (u64)v, 10, 0, o + 1); } else u64s((u64)v, bs, 0, o); g_puts(t, A(1), o); return A(1); }
F(abs) { i32 v = (i32)A(0); return (u32)(v < 0 ? -v : v); }
F(labs) { i64 v = WIN ? (i32)A(0) : (i64)A(0); return (u64)(v < 0 ? -v : v); }
F(llabs) { i64 v = (i64)A(0); return (u64)(v < 0 ? -v : v); }
F(div) { i32 a = (i32)A(0), b = (i32)A(1); if (!b) { t->c.exc = X_DIV; return 0; } return (u32)(a / b) | (u64)(u32)(a % b) << 32; }
F(rand) { if (WIN) { g->rseed = g->rseed * 214013 + 2531011; return g->rseed >> 16 & 0x7FFF; } g->rseed = (u32)((u64)g->rseed * 16807 % 2147483647); return g->rseed; (void)t; }
F(srand) { g->rseed = (u32)A(0); if (!g->rseed) g->rseed = 123459876; return 0; }
F(arc4random) { UN; u32 v; rand_bytes(&v, 4); return v; }
F(arc4random_uniform) { u32 n = (u32)A(0); u64 v; rand_bytes(&v, 8); return n ? v % n : 0; (void)g; }
F(arc4random_buf) { u64 a = A(0), n = A(1); g_random(t, a, n); return 0; (void)g; }
F(rand_s) { g_random(t, A(0), 4); return 0; }
F(rand_r) { u32 s = (u32)LD(A(0), 4); s = s * 1103515245 + 12345; STO(A(0), s, 4); return s >> 1; }
static u64 el(Guest *g, Thr *t, u64 fn, u64 a, u64 b, u64 ctx, int cx) { u64 v[3] = {a, b, ctx}; if (cx == 2) { v[0] = ctx; v[1] = a; v[2] = b; } return g_call_sync(g, t, fn, v, cx ? 3 : 2); }
static void swp(Thr *t, u64 a, u64 b, u64 z) { while (z) { int k = z >= 8 ? 8 : z >= 4 ? 4 : 1; u64 x = LD(a, k), y = LD(b, k); STO(a, y, k); STO(b, x, k); a += k; b += k; z -= k; } }
static u64 sort(Guest *g, Thr *t, u64 b, u64 n, u64 z, u64 fn, u64 ctx, int cx) {   /* heapsort: in place, no surprises */
    for (u64 s = n / 2, e = n; e > 1 && !g->dead && !t->c.exc;) {
        if (s) s--; else { e--; swp(t, b, b + e * z, z); }
        for (u64 r = s, c; (c = r * 2 + 1) < e; r = c) {
            if (c + 1 < e && (i32)el(g, t, fn, b + c * z, b + (c + 1) * z, ctx, cx) < 0) c++;
            if ((i32)el(g, t, fn, b + r * z, b + c * z, ctx, cx) >= 0) break;
            swp(t, b + r * z, b + c * z, z);
        }
    }
    return 0;
}
F(qsort) { return sort(g, t, A(0), A(1), A(2), A(3), 0, 0); }
F(qsort_s) { return sort(g, t, A(0), A(1), A(2), A(3), A(4), 2); }
F(qsort_r) { return sort(g, t, A(0), A(1), A(2), A(4), A(3), 2); }
F(bsearch) { u64 k = A(0), b = A(1), lo = 0, hi = A(2), z = A(3), fn = A(4); while (lo < hi && !g->dead) { u64 m = (lo + hi) / 2; i32 r = (i32)el(g, t, fn, k, b + m * z, 0, 0); if (!r) return b + m * z; if (r < 0) hi = m; else lo = m + 1; } return 0; }

/* exit runs atexit handlers one at a time, then ends the process */
static u64 exit_k(Guest *g, Thr *t, u64 r, u64 *cx) { (void)r; return g_runexit(g, t, (int)cx[0]); }
u64 g_runexit(Guest *g, Thr *t, int code) {
    u64 cx[4] = {(u64)code, 0, 0, 0};
    if (g->natexit > 0) { u64 a = 0; return g_call(g, t, g->atexit_[--g->natexit], &a, 1, exit_k, cx); }
    g_exit(g, code);
    return 0;
}
F(exit) { return g_runexit(g, t, (int)A(0)); }
F(_exit) { g_exit(g, (int)A(0)); (void)t; return 0; }
F(abort) { UN; g_die(g, "it called abort()"); return 0; }
F(atexit) { if (g->natexit < 32) g->atexit_[g->natexit++] = A(0); return 0; }
F(cxa_atexit) { return f_atexit(g, t); }
F(onexit) { f_atexit(g, t); return A(0); }
F(assert) { char a[200], b[100], c[100]; if (WIN) { g_s(g, t, A(0), a, 200); g_s(g, t, A(1), b, 100); g_die(g, "assertion failed: %s (%s:%d)", a, b, (int)A(2)); } else { g_s(g, t, A(3), a, 200); g_s(g, t, A(1), b, 100); g_s(g, t, A(0), c, 100); g_die(g, "assertion failed: %s, %s, %s:%d", a, c, b, (int)A(2)); } return 0; }
F(wassert) { char a[200], b[100]; g_ws(g, t, A(0), a, 200); g_ws(g, t, A(1), b, 100); g_die(g, "assertion failed: %s (%s:%d)", a, b, (int)A(2)); return 0; }
F(stack_chk_fail) { UN; g_die(g, "it overflowed a buffer on its stack"); return 0; }
static u64 env(Guest *g, Thr *t, const char *n) {
    int l = slen(n);
    for (u64 p = g->envp, s; p && (s = LD(p, 8)) != 0; p += 8) {
        char b[128];
        g_s(g, t, s, b, 128);
        int i = 0;
        while (i < l && (WIN ? lower(b[i]) == lower(n[i]) : b[i] == n[i])) i++;
        if (i == l && b[l] == '=') return s + l + 1;
    }
    return 0;
}
F(getenv) { char n[128]; g_s(g, t, A(0), n, 128); return env(g, t, n); }
F(setjmp) {
    u64 b = A(0);
    static const u8 r[] = {RBX, RBP, R12, R13, R14, R15, RDI, RSI};
    int n = WIN ? 8 : 6;
    STO(b, LD(t->c.r[RSP], 8), 8); STO(b + 8, t->c.r[RSP] + 8, 8);
    for (int i = 0; i < n; i++) STO(b + 16 + i * 8, t->c.r[r[i]], 8);
    STO(b + 16 + n * 8, t->nct, 8);
    if (WIN) for (int i = 6; i < 16; i++) { STO(b + 96 + (i - 6) * 16, t->c.x[i].q[0], 8); STO(b + 104 + (i - 6) * 16, t->c.x[i].q[1], 8); }
    return 0;
}
F(longjmp) {
    u64 b = A(0), v = (u32)A(1);
    static const u8 r[] = {RBX, RBP, R12, R13, R14, R15, RDI, RSI};
    int n = WIN ? 8 : 6;
    if (WIN) for (int i = 6; i < 16; i++) { t->c.x[i].q[0] = LD(b + 96 + (i - 6) * 16, 8); t->c.x[i].q[1] = LD(b + 104 + (i - 6) * 16, 8); }
    for (int i = 0; i < n; i++) t->c.r[r[i]] = LD(b + 16 + i * 8, 8);
    t->nct = (int)LD(b + 16 + n * 8, 8);
    t->c.r[RSP] = LD(b + 8, 8);
    t->c.rip = LD(b, 8);
    t->c.r[RAX] = v ? v : 1;
    t->act = ACT_JUMP;
    return 0;
}

/* ---------------------------------------------------------------- time */
static void civil(i64 s, int *o) {                                   /* struct tm order */
    i64 d = s / 86400, r = s % 86400;
    if (r < 0) { r += 86400; d--; }
    o[0] = (int)(r % 60); o[1] = (int)(r / 60 % 60); o[2] = (int)(r / 3600);
    o[6] = (int)((d % 7 + 11) % 7);
    i64 z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    o[3] = (int)(doy - (153 * mp + 2) / 5 + 1);
    o[4] = (int)(mp < 10 ? mp + 2 : mp - 10);
    y += o[4] < 2;
    o[5] = (int)(y - 1900);
    static const short cum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    o[7] = cum[o[4]] + o[3] - 1 + (o[4] > 1 && ((y % 4 == 0 && y % 100) || y % 400 == 0));
    o[8] = 0;
}
static i64 uncivil(const int *o) {
    i64 y = o[5] + 1900 + o[4] / 12;
    int m = o[4] % 12 + 1;
    if (m < 1) { m += 12; y--; }
    y -= m <= 2;
    i64 era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + o[3] - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (era * 146097 + doe - 719468) * 86400 + o[2] * 3600ll + o[1] * 60ll + o[0];
}
F(time) { u64 s = g_epoch(); if (A(0)) STO(A(0), s, 8); return s; }
F(time32) { u64 s = g_epoch(); if (A(0)) STO(A(0), s, 4); return s; }
F(clock) { u64 ms = g_ms() - g->t0; (void)t; return WIN ? ms : ms * 1000; }
static u64 puttm(Guest *g, Thr *t, u64 at, i64 s) { int o[9]; if (!at) { if (!t->cs[2]) t->cs[2] = g_alloc(g, 64); at = t->cs[2]; } civil(s, o); for (int i = 0; i < 9; i++) STO(at + i * 4, (u32)o[i], 4); if (!WIN) { STO(at + 40, 0, 8); STO(at + 48, 0, 8); } return at; }
F(localtime) { return puttm(g, t, 0, (i64)LD(A(0), 8)); }
F(localtime_r) { return puttm(g, t, A(1), (i64)LD(A(0), 8)); }
F(localtime_s) { puttm(g, t, A(0), (i64)LD(A(1), 8)); return 0; }
F(mktime) { int o[9]; for (int i = 0; i < 9; i++) o[i] = (i32)LD(A(0) + i * 4, 4); i64 s = uncivil(o); puttm(g, t, A(0), s); return (u64)s; }
static const char *dn[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"}, *mn[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static void strft(Sb *s, const char *f, const int *o) {
    for (; *f; f++) {
        if (*f != '%') { sb_addn(s, f, 1); continue; }
        switch (*++f) {
        case 'Y': sb_fmt(s, "%d", o[5] + 1900); break; case 'm': sb_fmt(s, "%02d", o[4] + 1); break; case 'd': sb_fmt(s, "%02d", o[3]); break; case 'e': sb_fmt(s, "%2d", o[3]); break;
        case 'H': sb_fmt(s, "%02d", o[2]); break; case 'I': sb_fmt(s, "%02d", (o[2] + 11) % 12 + 1); break; case 'M': sb_fmt(s, "%02d", o[1]); break; case 'S': sb_fmt(s, "%02d", o[0]); break;
        case 'y': sb_fmt(s, "%02d", o[5] % 100); break; case 'j': sb_fmt(s, "%03d", o[7] + 1); break; case 'p': sb_add(s, o[2] < 12 ? "AM" : "PM"); break; case 'w': sb_fmt(s, "%d", o[6]); break;
        case 'a': sb_addn(s, dn[o[6] % 7], 3); break; case 'A': sb_add(s, dn[o[6] % 7]); break; case 'b': case 'h': sb_addn(s, mn[o[4] % 12], 3); break; case 'B': sb_add(s, mn[o[4] % 12]); break;
        case '+': strft(s, "%a %b %e %H:%M:%S %Z %Y", o); break;
        case 'E': case 'O': case '-': f--; f[1] == 'E' || f[1] == 'O' || f[1] == '-' ? f++ : f; { char k[3] = {'%', f[1], 0}; if (f[1]) f++; strft(s, k, o); } break;
        case 'c': strft(s, "%a %b %e %H:%M:%S %Y", o); break; case 'x': case 'D': strft(s, "%m/%d/%y", o); break; case 'X': case 'T': strft(s, "%H:%M:%S", o); break; case 'F': strft(s, "%Y-%m-%d", o); break; case 'R': strft(s, "%H:%M", o); break;
        case 'Z': sb_add(s, "UTC"); break; case 'z': sb_add(s, "+0000"); break; case 'n': sb_add(s, "\n"); break; case 't': sb_add(s, "\t"); break; case '%': sb_add(s, "%"); break;
        case 's': { char b[24]; u64s((u64)uncivil(o), 10, 0, b); sb_add(s, b); break; }
        case 0: return;
        }
    }
}
F(strftime) { char f[256]; int o[9]; Sb s = {0}; g_s(g, t, A(2), f, 256); for (int i = 0; i < 9; i++) o[i] = (i32)LD(A(3) + i * 4, 4); strft(&s, f, o); if ((u64)s.n >= A(1)) { kfree(s.b); return 0; } return sout(t, A(0), A(1), &s, 0); }
F(wcsftime) {
    char f[256]; int o[9]; Sb s = {0};
    g_ws(g, t, A(2), f, 256);
    for (int i = 0; i < 9; i++) o[i] = (i32)LD(A(3) + i * 4, 4);
    sb_addn(&s, "", 0);
    strft(&s, f, o);
    u64 r = swout(g, t, A(0), A(1), &s);
    return r == ~0ull ? 0 : r;
}
static u64 asct(Guest *g, Thr *t, const int *o) { Sb s = {0}; strft(&s, "%a %b %e %H:%M:%S %Y\n", o); u64 r = sbuf(g, t, s.b); kfree(s.b); return r; }
F(asctime) { int o[9]; for (int i = 0; i < 9; i++) o[i] = (i32)LD(A(0) + i * 4, 4); return asct(g, t, o); }
F(ctime) { int o[9]; civil((i64)LD(A(0), 8), o); return asct(g, t, o); }
F(difftime) { gretd(t, (double)((i64)A(0) - (i64)A(1))); return 0; }

/* ---------------------------------------------------------------- math */
#define M1(n, e) F(n) { double x = gd(g, t, 0, 0); gretd(t, e); return 0; } F(n##f) { double x = t->c.x[0].f[0]; (void)g; gretf(t, (float)(e)); return 0; }
#define M2(n, e) F(n) { double x = gd(g, t, 0, 0), y = gd(g, t, 1, 1); gretd(t, e); return 0; } F(n##f) { double x = t->c.x[0].f[0], y = t->c.x[1].f[0]; (void)g; gretf(t, (float)(e)); return 0; }
M1(sin, km_sin(x)) M1(cos, km_cos(x)) M1(tan, km_tan(x)) M1(asin, km_asin(x)) M1(acos, km_acos(x)) M1(atan, km_atan(x)) M1(sinh, km_sinh(x)) M1(cosh, km_cosh(x)) M1(tanh, km_tanh(x))
M1(exp, km_exp(x)) M1(exp2, km_pow(2, x)) M1(log, km_log(x)) M1(log2, km_log2(x)) M1(log10, km_log10(x)) M1(sqrt, km_sqrt(x)) M1(cbrt, km_cbrt(x)) M1(floor, km_floor(x)) M1(ceil, km_ceil(x)) M1(trunc, km_trunc(x)) M1(rint, km_rint(x)) M1(fabs, x < 0 ? -x : x + 0.0)
M1(round, x < 0 ? -km_floor(-x + 0.5) : km_floor(x + 0.5)) M1(expm1, x < 1e-5 && x > -1e-5 ? x + x * x / 2 : km_exp(x) - 1) M1(log1p, x < 1e-5 && x > -1e-5 ? x - x * x / 2 : km_log(1 + x))
M2(pow, km_pow(x, y)) M2(atan2, km_atan2(x, y)) M2(fmod, km_fmod(x, y)) M2(hypot, km_sqrt(x * x + y * y)) M2(fmin, x < y || y != y ? x : y) M2(fmax, x > y || y != y ? x : y) M2(copysign, (x < 0) != (y < 0) ? -x : x) M2(fdim, x > y ? x - y : 0)
F(ldexp) { gretd(t, km_ldexp(gd(g, t, 0, 0), (int)A(WIN ? 1 : 0))); return 0; }
F(frexp) { int e; double r = km_frexp(gd(g, t, 0, 0), &e); STO(A(WIN ? 1 : 0), (u32)e, 4); gretd(t, r); return 0; }
F(modf) { double x = gd(g, t, 0, 0), i = km_trunc(x); union { double d; u64 u; } b = {i}; STO(A(WIN ? 1 : 0), b.u, 8); gretd(t, x - i); return 0; }
F(modff) { float x = t->c.x[0].f[0], i = (float)km_trunc(x); union { float d; u32 u; } b = {i}; STO(A(WIN ? 1 : 0), b.u, 4); gretf(t, x - i); return 0; }
F(lround) { double x = gd(g, t, 0, 0); i64 r = (i64)(x < 0 ? -km_floor(-x + 0.5) : km_floor(x + 0.5)); return (u64)r; }
F(lroundf) { double x = t->c.x[0].f[0]; (void)g; return (u64)(i64)(x < 0 ? -km_floor(-x + 0.5) : km_floor(x + 0.5)); }
F(lrint) { return (u64)(i64)km_rint(gd(g, t, 0, 0)); }
F(isnan) { double x = gd(g, t, 0, 0); return x != x; }
F(finite) { double x = gd(g, t, 0, 0); return x - x == 0; }
F(signbit) { return t->c.x[0].q[0] >> 63; (void)g; }

#define S(n) {#n, f_##n}
#define S_(n) {#n, f_##n}, {"_" #n, f_##n}
#define SM(n) {#n, f_##n}, {#n "f", f_##n##f}
const Sym libc_syms[] = {
    S(printf), S(vprintf), S(fprintf), S(vfprintf), S(sprintf), S(vsprintf), S(snprintf), S(_snprintf), S(vsnprintf), S(_vsnprintf), S(asprintf), S(vasprintf),
    {"printf_s", f_printf}, {"fprintf_s", f_fprintf}, {"__printf_chk", f_printf}, {"__sprintf_chk", f_sprintf_chk}, {"__snprintf_chk", f_snprintf_chk}, {"__vsnprintf_chk", f_vsnprintf_chk}, {"__vsprintf_chk", f_vsprintf_chk},
    S(wprintf), S(fwprintf), S(vfwprintf), S(swprintf), {"_snwprintf", f_swprintf}, {"_vsnwprintf", f_vsnwprintf}, {"vswprintf", f_vsnwprintf},
    {"__stdio_common_vfprintf", f_ucrt_vfprintf}, {"__stdio_common_vfprintf_s", f_ucrt_vfprintf}, {"__stdio_common_vfwprintf", f_ucrt_vfwprintf}, {"__stdio_common_vsprintf", f_ucrt_vsprintf}, {"__stdio_common_vsprintf_s", f_ucrt_vsprintf}, {"__stdio_common_vsnprintf_s", f_ucrt_vsprintf}, {"__stdio_common_vswprintf", f_ucrt_vswprintf}, {"__stdio_common_vswprintf_s", f_ucrt_vswprintf}, {"__stdio_common_vfscanf", f_ucrt_vfscanf}, {"__stdio_common_vsscanf", f_ucrt_vsscanf},
    S(scanf), S(fscanf), S(sscanf), S(puts), S(fputs), S(putchar), S(fputc), {"putc", f_fputc}, {"__swbuf", f_fputc}, S(fputwc), S(fputws), S(fwrite), S(fread), S(fgets), S(gets), S(getline), S(fgetc), {"getc", f_fgetc}, {"__srget", f_fgetc}, S(getchar), S(ungetc),
    S_(getch), S_(kbhit), {"_getwch", f_getch}, S(fopen), {"fopen$DARWIN_EXTSN", f_fopen}, {"_wfopen", f_wfopen}, S(fopen_s), S_(fdopen), S(fclose), S(fseek), {"_fseeki64", f_fseek64}, {"fseeko", f_fseek64}, S(ftell), {"_ftelli64", f_ftell}, {"ftello", f_ftell}, S(rewind), S(feof), S(ferror), S(clearerr), S_(fileno), S_(isatty), {"fflush", f_ret0}, {"setvbuf", f_ret0}, {"setbuf", f_ret0}, {"_setmode", f_ret0},
    S(strerror), S(perror), {"_errno", f_errno}, {"__error", f_errno},
    S_(open), S(openat), {"_wopen", f_wopen}, S_(read), S_(write), S_(close), S_(lseek), {"_lseeki64", f_lseeki64}, S(pread), S(remove), S_(unlink), S_(rmdir), S_(mkdir), S(rename), S_(access), S_(getcwd), S_(chdir),
    {"open$NOCANCEL", f_open}, {"read$NOCANCEL", f_read}, {"write$NOCANCEL", f_write}, {"close$NOCANCEL", f_close},
    S(malloc), S(calloc), S(realloc), S(free), {"_msize", f_msize}, {"malloc_size", f_msize}, S(aligned_alloc), {"_aligned_malloc", f_malloc}, {"_aligned_free", f_free}, S(posix_memalign), {"valloc", f_malloc}, {"reallocf", f_realloc}, {"_malloc_base", f_malloc}, {"_calloc_base", f_calloc}, {"_free_base", f_free}, {"malloc_type_malloc", f_malloc}, {"malloc_type_calloc", f_calloc}, {"malloc_type_realloc", f_realloc}, {"malloc_type_free", f_free},
    {"??2@YAPEAX_K@Z", f_malloc}, {"??3@YAXPEAX@Z", f_free}, {"??3@YAXPEAX_K@Z", f_free}, {"??_U@YAPEAX_K@Z", f_malloc}, {"??_V@YAXPEAX@Z", f_free}, {"_Znwm", f_malloc}, {"_Znam", f_malloc}, {"_ZdlPv", f_free}, {"_ZdaPv", f_free}, {"_ZdlPvm", f_free},
    S(memcpy), {"memmove", f_memcpy}, {"__memcpy_chk", f_memcpy}, {"__memmove_chk", f_memcpy}, S(memset), {"__memset_chk", f_memset}, S(bzero), {"__bzero", f_bzero}, S(memset_pattern16), S(memcmp), {"bcmp", f_memcmp}, S(memchr), S(memccpy), S(strlen), S(strnlen), S(strcpy), {"__strcpy_chk", f_strcpy}, S(stpcpy), {"__stpcpy_chk", f_stpcpy}, S(strncpy), {"__strncpy_chk", f_strncpy}, S(strlcpy), {"__strlcpy_chk", f_strlcpy}, S(strlcat), {"__strlcat_chk", f_strlcat}, S(strcat), {"__strcat_chk", f_strcat}, S(strncat), {"__strncat_chk", f_strncat}, S(strcpy_s), S(strcat_s),
    S(strcmp), {"strcoll", f_strcmp}, S(strncmp), S_(stricmp), {"_strcmpi", f_stricmp}, {"strcasecmp", f_stricmp}, S_(strnicmp), {"strncasecmp", f_strnicmp}, S(strchr), {"index", f_strchr}, S(strrchr), {"rindex", f_strrchr}, S(strstr), S(strcasestr), S(strnstr), S(strspn), S(strcspn), S(strpbrk), S(strtok), S(strtok_r), {"strtok_s", f_strtok_r}, S(strsep), S_(strdup), S(strndup), S_(strlwr), S_(strupr), S_(strrev),
    S(wcslen), S(wcscpy), S(wcscpy_s), S(wcsncpy), S(wcscat), S(wcscmp), S(wcsncmp), {"_wcsicmp", f_wcsicmp}, {"_wcsnicmp", f_wcsnicmp}, S(wcschr), S(wcsrchr), S(wcsstr), {"_wcsdup", f_wcsdup}, S(mbstowcs), S(wcstombs),
    S(isalpha), S(isdigit), S(isalnum), S(isspace), S(isupper), S(islower), S(isxdigit), S(ispunct), S(isprint), S(isgraph), S(iscntrl), S(isblank), S(isascii), S(tolower), S(toupper), {"__tolower", f_tolower}, {"__toupper", f_toupper}, {"towlower", f_tolower}, {"towupper", f_toupper}, {"iswalpha", f_isalpha}, {"iswdigit", f_isdigit}, {"iswspace", f_isspace}, {"iswalnum", f_isalnum}, {"iswprint", f_isprint}, {"__maskrune", f_maskrune},
    S(atoi), S(atol), S(atoll), {"_atoi64", f_atoll}, {"_wtoi", f_wtoi}, S(strtol), S(strtoul), S(strtoll), S(strtoull), {"strtoimax", f_strtoll}, {"strtoumax", f_strtoull}, {"_strtoi64", f_strtoll}, {"_strtoui64", f_strtoull}, S(wcstol), S(wcstoul), S(strtod), S(strtof), S(atof), S_(itoa), {"_ltoa", f_itoa}, {"_i64toa", f_i64toa}, S(abs), S(labs), S(llabs), S(div),
    S(rand), S(srand), {"random", f_rand}, {"srandom", f_srand}, S(arc4random), S(arc4random_uniform), S(arc4random_buf), S(rand_s), S(rand_r), S(qsort), S(qsort_s), S(qsort_r), S(bsearch), {"mergesort", f_qsort}, {"heapsort", f_qsort},
    S(exit), S(_exit), {"_Exit", f__exit}, {"_cexit", f_ret0}, {"_c_exit", f_ret0}, S(abort), S(atexit), {"__cxa_atexit", f_cxa_atexit}, {"_onexit", f_onexit}, {"__assert_rtn", f_assert}, {"_assert", f_assert}, {"_wassert", f_wassert}, {"__stack_chk_fail", f_stack_chk_fail}, S(getenv),
    {"_setjmp", f_setjmp}, {"setjmp", f_setjmp}, {"sigsetjmp", f_setjmp}, {"_setjmpex", f_setjmp}, {"__intrinsic_setjmp", f_setjmp}, {"__intrinsic_setjmpex", f_setjmp}, S(longjmp), {"_longjmp", f_longjmp}, {"siglongjmp", f_longjmp},
    S(time), {"_time64", f_time}, {"_time32", f_time32}, S(clock), S(localtime), {"_localtime64", f_localtime}, {"gmtime", f_localtime}, {"_gmtime64", f_localtime}, S(localtime_r), {"gmtime_r", f_localtime_r}, S(localtime_s), {"_localtime64_s", f_localtime_s}, {"_gmtime64_s", f_localtime_s}, S(mktime), {"_mktime64", f_mktime}, {"timegm", f_mktime}, S(strftime), S(wcsftime), S(asctime), S(ctime), {"_ctime64", f_ctime}, S(difftime), {"_difftime64", f_difftime}, {"tzset", f_ret0}, {"_tzset", f_ret0},
    SM(sin), SM(cos), SM(tan), SM(asin), SM(acos), SM(atan), SM(sinh), SM(cosh), SM(tanh), SM(exp), SM(exp2), SM(log), SM(log2), SM(log10), SM(sqrt), SM(cbrt), SM(floor), SM(ceil), SM(trunc), SM(rint), SM(fabs), SM(round), SM(expm1), SM(log1p), SM(pow), SM(atan2), SM(fmod), SM(hypot), SM(fmin), SM(fmax), SM(copysign), SM(fdim), {"nearbyint", f_rint}, {"nearbyintf", f_rintf}, {"_hypot", f_hypot}, {"_copysign", f_copysign},
    S(ldexp), {"scalbn", f_ldexp}, S(frexp), S(modf), S(modff), S(lround), S(lroundf), {"llround", f_lround}, S(lrint), {"llrint", f_lrint}, {"_isnan", f_isnan}, {"isnan", f_isnan}, {"_finite", f_finite}, {"_signbit", f_signbit},
    {"setlocale", f_setlocale}, S(wmemset), S(wcsncat), S(wcswidth), {"wcscoll", f_wcscmp}, S(fgetln), {"putwchar", f_putwchar}, {"strtoq", f_strtoll}, {"strtouq", f_strtoull}, {"signal", f_ret0}, {"_lock", f_ret0}, {"_unlock", f_ret0}, {"_lock_file", f_ret0}, {"_unlock_file", f_ret0}, {"flockfile", f_ret0}, {"funlockfile", f_ret0}, {"__cxa_pure_virtual", f_abort}, {"sigaction", f_ret0}, {"sigprocmask", f_ret0}, {"sigemptyset", f_ret0}, {"fegetround", f_ret0}, {"fesetround", f_ret0}, {"__cxa_finalize", f_ret0}, {"__isoc99_sscanf", f_sscanf}, {"_get_osfhandle", f_retarg0}, {"raise", f_abort}, {"system", f_retm1}, {"tmpfile", f_ret0}, {"_putch", f_putchar},
    {0, 0}
};
