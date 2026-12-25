/* Tandem OS - opens Mac disk images (.dmg): the image and its compression (zlib, bzip2, LZFSE, ADC), then HFS+ or APFS inside. Only reads.
 * What is on the disk is copied to /Volumes/NAME. Written from Apple's documents (TN1150, Apple File System Reference) and by looking at images. */
#include "os.h"
#include "../third_party/lzfse/lzfse.h"
int inflate_to(const u8 *s, u32 n, u8 *o, u32 cap);
size_t unlzvn(void *dst, size_t dn, const void *src, size_t sn);
static u32 b16(const u8 *p) { return (u32)p[0] << 8 | p[1]; } static u32 b32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; } static u64 b64(const u8 *p) { return (u64)b32(p) << 32 | b32(p + 4); }
static u32 l16(const u8 *p) { return p[0] | (u32)p[1] << 8; } static u32 l32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; } static u64 l64(const u8 *p) { return l32(p) | (u64)l32(p + 4) << 32; }

/* ---------------------------------------------------------------- bzip2 */
typedef struct { const u8 *s; u32 n, p; u64 acc; int nb, bad; } Bits;
static u32 bg(Bits *b, int k) { while (b->nb < k) { if (b->p >= b->n) { b->bad = 1; return 0; } b->acc = b->acc << 8 | b->s[b->p++]; b->nb += 8; } b->nb -= k; return (u32)(b->acc >> b->nb) & (k == 32 ? ~0u : (1u << k) - 1); }
typedef struct { int lim[22], base[22], minl; u16 perm[258]; } Hf;
static int bunzip(const u8 *s, u32 n, u8 *out, u32 cap) {
    Bits b = {s, n, 0, 0, 0, 0}; u32 on = 0; if (bg(&b, 24) != 0x425A68) return -1; int lv = (int)bg(&b, 8) - '0'; if (lv < 1 || lv > 9) return -1;
    u32 max = (u32)lv * 100000, *tt = kmalloc(max * 4); Hf *h = kmalloc(sizeof *h * 6); u8 *sel = kmalloc(18002); int ok = 0;
    if (tt && h && sel) for (;;) {
        u32 a = bg(&b, 24), c = bg(&b, 24); if (b.bad) break; if (a == 0x177245 && c == 0x385090) { ok = 1; break; } if (a != 0x314159 || c != 0x265359) break;
        bg(&b, 32); if (bg(&b, 1)) break; u32 org = bg(&b, 24); u8 sy[256]; int ns = 0; u32 m = bg(&b, 16); for (int i = 0; i < 16; i++) if (m >> (15 - i) & 1) { u32 q = bg(&b, 16); for (int j = 0; j < 16; j++) if (q >> (15 - j) & 1) sy[ns++] = (u8)(i * 16 + j); }
        int ng = (int)bg(&b, 3); u32 nsel = bg(&b, 15); if (!ns || ng < 2 || ng > 6 || !nsel || nsel > 18001) break; u8 mtf[6]; for (int i = 0; i < ng; i++) mtf[i] = (u8)i; int fail = 0;
        for (u32 i = 0; i < nsel; i++) { int j = 0; while (bg(&b, 1)) if (++j >= ng) { fail = 1; break; } if (fail || b.bad) { fail = 1; break; } u8 v = mtf[j]; for (; j; j--) mtf[j] = mtf[j - 1]; mtf[0] = sel[i] = v; } if (fail) break;
        int al = ns + 2;
        for (int t = 0; t < ng && !fail; t++) {
            u8 len[258]; int l = (int)bg(&b, 5); for (int i = 0; i < al; i++) { for (;;) { if (l < 1 || l > 20 || b.bad) { fail = 1; break; } if (!bg(&b, 1)) break; l += bg(&b, 1) ? -1 : 1; } if (fail) break; len[i] = (u8)l; } if (fail) break;
            Hf *f = &h[t]; memset(f, 0, sizeof *f); int k = 0, code = 0; f->minl = 21; for (int L = 1; L <= 20; L++) { int cnt = 0; f->base[L] = k - code; for (int i = 0; i < al; i++) if (len[i] == L) { f->perm[k++] = (u16)i; cnt++; } if (cnt && L < f->minl) f->minl = L; code += cnt; f->lim[L] = code; code <<= 1; }
        }
        if (fail) break; u8 ord[256]; for (int i = 0; i < 256; i++) ord[i] = sy[i < ns ? i : 0]; u32 cnt[256] = {0}, nn = 0, run = 0, rb = 1; u32 g = 0; int left = 0; Hf *f = 0;
        for (;;) {
            if (!left) { if (g >= nsel) { fail = 1; break; } f = &h[sel[g++]]; left = 50; } left--; int code = 0, L = 0; do { code = code << 1 | (int)bg(&b, 1); L++; if (L > 20 || b.bad) { fail = 1; break; } } while (code >= f->lim[L]); if (fail) break;
            int at = code + f->base[L]; if (at < 0 || at >= al) { fail = 1; break; } int v = f->perm[at];
            if (v < 2) { if (rb > max) { fail = 1; break; } run += rb << v; rb <<= 1; continue; }
            if (run) { if (run > max - nn) { fail = 1; break; } u8 c0 = ord[0]; cnt[c0] += run; while (run--) tt[nn++] = c0; run = 0; } rb = 1;
            if (v == al - 1) break; if (nn >= max) { fail = 1; break; } u8 q = ord[v - 1]; for (int i = v - 1; i; i--) ord[i] = ord[i - 1]; ord[0] = q; cnt[q]++; tt[nn++] = q;
        }
        if (fail || org >= nn) break; u32 sum = 0; for (int i = 0; i < 256; i++) { u32 t = cnt[i]; cnt[i] = sum; sum += t; } for (u32 i = 0; i < nn; i++) tt[cnt[tt[i] & 255]++] |= i << 8;
        u32 p = tt[org] >> 8; int same = 0, last = -1; for (u32 i = 0; i < nn; i++) { u32 e = tt[p]; u8 v = (u8)e; p = e >> 8; if (same == 4) { if (v > cap - on) { fail = 1; break; } memset(out + on, last, v); on += v; same = 0; last = -1; continue; } if (on >= cap) { fail = 1; break; } out[on++] = v; if (v == last) same++; else { last = v; same = 1; } }
        if (fail) break;
    }
    kfree(tt); kfree(h); kfree(sel); return ok ? (int)on : -1;
}
static int unadc(const u8 *s, u32 n, u8 *o, u32 cap) {                        /* Apple Data Compression, from the 1990s */
    u32 p = 0, on = 0; while (p < n) { u8 c = s[p++]; u32 l, d; if (c & 128) { l = (c & 127) + 1u; if (l > n - p || l > cap - on) return -1; memcpy(o + on, s + p, l); p += l; on += l; continue; } if (c & 64) { if (p + 2 > n) return -1; l = (c & 63) + 4u; d = b16(s + p); p += 2; } else { if (p >= n) return -1; l = (u32)(c >> 2) + 3; d = (u32)(c & 3) << 8 | s[p++]; } if (++d > on || l > cap - on) return -1; while (l--) { o[on] = o[on - d]; on++; } } return (int)on;
}
static int unlzfse(const u8 *s, u32 n, u8 *o, u32 cap) { void *t = kmalloc((u32)lzfse_decode_scratch_size()); if (!t) return -1; u32 r = (u32)lzfse_decode_buffer(o, cap, s, n, t); kfree(t); return r ? (int)r : -1; }

/* ---------------------------------------------------------------- the image: a list of pieces, unpacked when they are needed */
typedef struct { u64 at, len, off, clen; u32 type; } Piece;
#define NC 6
static struct { const u8 *d; u64 n; Piece *pc; u32 npc; u64 size; u8 *cb[NC]; u32 cc[NC], ct[NC], tick; int raw; } im;
static int order(u32 a, u32 b) { return im.pc[a].at < im.pc[b].at; } static void sift(u32 i, u32 n) { for (;;) { u32 c = i * 2 + 1; if (c >= n) return; if (c + 1 < n && order(c, c + 1)) c++; if (!order(i, c)) return; Piece t = im.pc[i]; im.pc[i] = im.pc[c]; im.pc[c] = t; i = c; } }
static u8 *piece(u32 i) {
    Piece *p = &im.pc[i]; int o = 0; for (int k = 0; k < NC; k++) { if (im.cb[k] && im.cc[k] == i) { im.ct[k] = ++im.tick; return im.cb[k]; } if (im.ct[k] < im.ct[o]) o = k; }
    u8 *b = kmalloc((u32)p->len + 1); if (!b) return 0; const u8 *s = im.d + p->off; u32 c = (u32)p->clen; int r = -1;
    switch (p->type) { case 0x80000004: r = unadc(s, c, b, (u32)p->len); break; case 0x80000005: r = c > 2 ? inflate_to(s + 2, c - 2, b, (u32)p->len) : -1; break; case 0x80000006: r = bunzip(s, c, b, (u32)p->len); break; case 0x80000007: r = unlzfse(s, c, b, (u32)p->len); break; }
    if (r < 0) { kfree(b); return 0; } if ((u32)r < p->len) memset(b + r, 0, (size_t)(p->len - (u32)r)); kfree(im.cb[o]); im.cb[o] = b; im.cc[o] = i; im.ct[o] = ++im.tick; return b;
}
static int rd(u64 at, void *to, u64 n) {                                      /* n bytes of the disk; 0 when they can't be read */
    u8 *o = to; if (at > im.size || n > im.size - at) return 0; if (im.raw) { memcpy(o, im.d + at, (size_t)n); return 1; }
    while (n) {
        u32 lo = 0, hi = im.npc; while (lo < hi) { u32 m = (lo + hi) / 2; if (im.pc[m].at + im.pc[m].len <= at) lo = m + 1; else hi = m; } u64 k;
        if (lo >= im.npc) { memset(o, 0, (size_t)n); return 1; } Piece *p = &im.pc[lo]; if (p->at > at) { k = p->at - at; if (k > n) k = n; memset(o, 0, (size_t)k); }
        else { u64 in = at - p->at; k = p->len - in; if (k > n) k = n; if (p->type == 1) memcpy(o, im.d + p->off + in, (size_t)k); else { u8 *b = piece(lo); if (!b) return 0; memcpy(o, b + in, (size_t)k); } }
        o += k; at += k; n -= k;
    }
    return 1;
}
static void image_close(void) { for (int i = 0; i < NC; i++) kfree(im.cb[i]); kfree(im.pc); memset(&im, 0, sizeof im); }
static int b64v(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; }
static u64 starts_[64]; static int nstart;
static const char *find(const char *s, const char *e, const char *w) { u32 l = (u32)slen(w); for (; s + l <= e; s++) if (*s == *w && !memcmp(s, w, l)) return s; return 0; }
static const char *image_open(const u8 *d, u64 n) {
    im.d = d; im.n = n; nstart = 0; if (n < 1024) return "This file is too small to be a disk image.";
    const u8 *k = d + n - 512; if (memcmp(k, "koly", 4)) { im.raw = 1; im.size = n; return 0; }
    u64 df = b64(k + 24), dl = b64(k + 32), xo = b64(k + 216), xl = b64(k + 224); if (df > n || dl > n - df || xo > n || xl > n - xo || !xl) return "This disk image is damaged, or not all of it was downloaded.";
    const char *x = (const char *)d + xo, *xe = x + xl, *q = find(x, xe, "<key>blkx</key>"), *qe = q ? find(q, xe, "</array>") : 0; if (!qe) return "This kind of disk image isn't known to Tandem."; u32 cap = 0;
    while ((q = find(q, qe, "<data>"))) {
        const char *e = find(q += 6, qe, "</data>"); if (!e) break; u8 *t = kmalloc((u32)(e - q) + 4); u32 m = 0, acc = 0, nb = 0; if (!t) return "There isn't enough memory to open this disk image.";
        for (; q < e; q++) { int v = b64v(*q); if (v < 0) continue; acc = acc << 6 | (u32)v; if ((nb += 6) >= 8) { nb -= 8; t[m++] = (u8)(acc >> nb); } }
        if (m >= 204 && !memcmp(t, "mish", 4)) {
            u64 first = b64(t + 8), dof = b64(t + 24); u32 cnt = b32(t + 200); if (nstart < 64 && first < 1ull << 40) starts_[nstart++] = first * 512;
            for (u32 i = 0; i < cnt && 244 + i * 40 <= m; i++) {
                const u8 *c = t + 204 + i * 40; u32 ty = b32(c); u64 s = b64(c + 8), l = b64(c + 16), o = b64(c + 24), z = b64(c + 32); if (ty == 0xFFFFFFFF) break; if (ty != 1 && (ty < 0x80000004 || ty > 0x80000008) && ty != 0 && ty != 2) continue;
                if (s > 1ull << 40 || l > 1ull << 40 || first > 1ull << 40) { kfree(t); return "This disk image is damaged."; } u64 end = (first + s + l) * 512; if (end > im.size) im.size = end; if (ty == 0 || ty == 2 || !l) continue;
                if (ty == 0x80000008) { kfree(t); return "This disk image is packed with LZMA, which Tandem can't unpack."; }
                if (dof > n || o > n || df + dof + o > n || z > n - (df + dof + o) || ty != 1 && l * 512 > 64u << 20 || ty == 1 && z < l * 512) { kfree(t); return "This disk image is damaged, or not all of it was downloaded."; }
                if (im.npc == cap) { u32 nc = cap ? cap * 2 : 1024; Piece *np = kmalloc(nc * sizeof *np); if (!np) { kfree(t); return "There isn't enough memory to open this disk image."; } if (cap) memcpy(np, im.pc, cap * sizeof *np); kfree(im.pc); im.pc = np; cap = nc; }
                im.pc[im.npc++] = (Piece){(first + s) * 512, l * 512, df + dof + o, z, ty};
            }
        }
        kfree(t);
    }
    if (!im.npc) return "This disk image is empty."; for (u32 i = im.npc / 2; i--;) sift(i, im.npc); for (u32 i = im.npc; i-- > 1;) { Piece t = im.pc[0]; im.pc[0] = im.pc[i]; im.pc[i] = t; sift(0, i); } return 0;
}

/* ---------------------------------------------------------------- what is on the disk, the same for both file systems */
typedef struct { u64 id, key, at, len; } Ext;                                 /* key: where in the file; at: where on the disk */
typedef struct { u64 id, parent; char name[64]; u8 dir, link, comp; } Ent;
typedef struct { u64 id, size, data; u16 mode; u8 comp; } Ino;
typedef struct { u64 id, str; u32 len; u8 kind; u8 *d; } Att;                 /* kind: 1 decmpfs, 2 resource fork (str: its extents, or d) */
static struct { Ext *x; Ent *e; Ino *i; Att *a; u32 nx, ne, ni, na, cx, ce, ci, ca; int full; u32 bs; u64 base; char vol[64]; } v;
static int more(void **p, u32 n, u32 *cap, u32 sz, u32 max) { if (n < *cap) return 1; u32 c = *cap ? *cap * 2 : 512; if (c > max || !*p != !*cap) { v.full = 1; return 0; } void *q = kmalloc(c * sz); if (!q) { v.full = 1; return 0; } if (*cap) memcpy(q, *p, *cap * sz); kfree(*p); *p = q; *cap = c; return 1; }
#define ADD(arr, cnt, cap, max, ...) do { if (more((void **)&v.arr, v.cnt, &v.cap, sizeof *v.arr, max)) v.arr[v.cnt++] = __VA_ARGS__; } while (0)
static void vol_close(void) { for (u32 i = 0; i < v.na; i++) kfree(v.a[i].d); kfree(v.x); kfree(v.e); kfree(v.i); kfree(v.a); memset(&v, 0, sizeof v); }
static int fread_(u64 id, u64 at, u8 *o, u64 n) {                             /* from the pieces of a file */
    memset(o, 0, (size_t)n); for (u32 i = 0; i < v.nx; i++) { Ext *x = &v.x[i]; if (x->id != id || x->key >= at + n || x->key + x->len <= at) continue; u64 s = x->key > at ? x->key : at, e = x->key + x->len < at + n ? x->key + x->len : at + n; if (!rd(x->at + (s - x->key), o + (s - at), e - s)) return 0; } return 1;
}
static Ino *ino(u64 id) { for (u32 i = 0; i < v.ni; i++) if (v.i[i].id == id) return &v.i[i]; return 0; }
static Att *att(u64 id, int k) { for (u32 i = 0; i < v.na; i++) if (v.a[i].id == id && v.a[i].kind == k) return &v.a[i]; return 0; }
static int unpack1(u32 ty, const u8 *s, u32 n, u8 *o, u32 want) {             /* one 64 KB part of a file macOS stored packed */
    if (!n) return 0; if (ty <= 4 && s[0] == 0xFF || ty > 4 && ty <= 8 && s[0] == 6 || ty > 8 && s[0] == 0xFF) { if (n - 1 < want) return 0; memcpy(o, s + 1, want); return 1; }
    if (ty <= 4) return n > 2 && inflate_to(s + 2, n - 2, o, want) == (int)want; if (ty <= 8) return unlzvn(o, want, s, n) == want; return unlzfse(s, n, o, want) == (int)want;
}
static u8 *file_get(Ino *f, u32 *len) {                                       /* the whole file, or 0 */
    Att *z = f->comp ? att(f->id, 1) : 0; if (!z) { if (f->size > 512u << 20) return 0; u8 *b = kmalloc((u32)f->size + 1); if (!b) return 0; if (!fread_(f->data, 0, b, f->size)) { kfree(b); return 0; } b[f->size] = 0; *len = (u32)f->size; return b; }
    if (z->len < 16 || memcmp(z->d, "fpmc", 4)) return 0; u32 ty = l32(z->d + 4); u64 size = l64(z->d + 8); if (size > 512u << 20) return 0; u8 *b = kmalloc((u32)size + 1); if (!b) return 0; b[size] = 0; *len = (u32)size; int ok = 0;
    if (ty == 1) { ok = z->len - 16 >= size; if (ok) memcpy(b, z->d + 16, (size_t)size); } else if (ty == 3 || ty == 7 || ty == 11) ok = !size || unpack1(ty, z->d + 16, z->len - 16, b, (u32)size);
    else if (ty == 4 || ty == 8 || ty == 12) {
        Att *r = att(f->id, 2); u32 rl = r ? r->len : 0; u8 *t = rl > 8 && rl < 600u << 20 ? r->d ? r->d : kmalloc(rl) : 0;
        if (t && (r->d || fread_(r->str, 0, t, rl))) { u32 nb = (u32)((size + 65535) >> 16), hd = ty == 4 ? b32(t) : 0; ok = 1;
            for (u32 i = 0; i < nb && ok; i++) { u64 o, l; if (ty == 4) { u64 e = (u64)hd + 8 + i * 8ull; if (e + 8 > rl) { ok = 0; break; } o = (u64)hd + 4 + l32(t + e); l = l32(t + e + 4); } else { if (i * 4ull + 8 > rl) { ok = 0; break; } o = l32(t + i * 4); l = l32(t + i * 4 + 4); if (l < o) { ok = 0; break; } l -= o; }
                if (o > rl || l > rl - o) { ok = 0; break; } u32 w = i == nb - 1 ? (u32)(size - (u64)i * 65536) : 65536; ok = unpack1(ty, t + o, (u32)l, b + (u64)i * 65536, w); } }
        if (r && !r->d) kfree(t);
    }
    if (!ok) { kfree(b); return 0; } return b;
}
static void put8(char *o, int *n, int max, u32 c) { if (c >= 0x80 && c < 0x800) { if (*n + 2 < max) { o[(*n)++] = (char)(0xC0 | c >> 6); o[(*n)++] = (char)(0x80 | (c & 63)); } } else if (c >= 0x800) { if (*n + 3 < max) { o[(*n)++] = (char)(0xE0 | c >> 12); o[(*n)++] = (char)(0x80 | (c >> 6 & 63)); o[(*n)++] = (char)(0x80 | (c & 63)); } } else if (*n + 1 < max) o[(*n)++] = c < 32 || c == '/' ? ':' : (char)c; }

/* ---------------------------------------------------------------- HFS+ */
static void forkx(u64 id, const u8 *f) { u64 at = 0, size = b64(f); for (int i = 0; i < 8 && at < size; i++) { u64 s = b32(f + 16 + i * 8), l = (u64)b32(f + 20 + i * 8) * v.bs; if (!l) break; ADD(x, nx, cx, 1 << 20, (Ext){id, at, v.base + s * v.bs, l}); at += l; } }
static int leaves(u64 tree, u64 size, void (*rec)(const u8 *k, const u8 *d, u32 dl)) {      /* every record of a B-tree, in order */
    u8 h[64]; if (size < 512 || !fread_(tree, 0, h, 64)) return 0; u32 ns = b16(h + 32), nd = b32(h + 24); if (ns < 512 || ns > 65536) return 0; u8 *b = kmalloc(ns); if (!b) return 0; u32 guard_ = (u32)(size / ns) + 1;
    while (nd && guard_--) { if ((u64)nd * ns + ns > size || !fread_(tree, (u64)nd * ns, b, ns) || (i8)b[8] != -1) break; u32 c = b16(b + 10); for (u32 i = 0; i < c && (i + 2) * 2 <= ns; i++) { u32 o = b16(b + ns - 2 - i * 2), e = b16(b + ns - 4 - i * 2); if (o < 14 || e > ns || e < o + 4) break; u32 kl = b16(b + o) + 2; kl += kl & 1; if (o + kl >= e) continue; rec(b + o, b + o + kl, e - o - kl); } nd = b32(b); }
    kfree(b); return nd == 0;
}
#define T_CAT 1ull
#define T_ATT 2ull
#define RSRC (1ull << 62)
static void cat(const u8 *k, const u8 *d, u32 dl) {
    u32 kl = b16(k), nl = kl >= 6 ? b16(k + 6) : 0; if (kl < 6 + nl * 2 || dl < 2) return; u32 ty = b16(d); u64 par = b32(k + 2); if (ty != 1 && ty != 2 || dl < 88 || ty == 2 && dl < 248) return; u64 id = b32(d + 8); Ent e = {id, par, "", ty == 1, 0, 0}; int n = 0; for (u32 i = 0; i < nl; i++) put8(e.name, &n, 63, b16(k + 8 + i * 2)); e.name[n] = 0; if (n && e.name[n - 1] == '\r') return;
    if (id == 2) { scpy(v.vol, e.name, sizeof v.vol); return; } if (ty == 2) { u16 mode = (u16)b16(d + 42); e.link = (mode & 0xF000) == 0xA000; e.comp = (d[41] & 0x20) != 0; ADD(i, ni, ci, 1 << 19, (Ino){id, b64(d + 88), id, mode, e.comp}); if (b64(d + 88)) forkx(id, d + 88); if (b64(d + 168)) { forkx(id | RSRC, d + 168); if (e.comp) ADD(a, na, ca, 1 << 19, (Att){id, id | RSRC, (u32)b64(d + 168), 2, 0}); } }
    ADD(e, ne, ce, 1 << 19, e);
}
static void attr(const u8 *k, const u8 *d, u32 dl) {
    static const char w[] = "com.apple.decmpfs"; if (b16(k) < 12 + 34 || b16(k + 12) != 17 || dl < 16 || b32(d) != 0x10) return; for (int i = 0; i < 17; i++) if (b16(k + 14 + i * 2) != (u32)w[i]) return; u32 l = b32(d + 12); if (l > dl - 16) return; u8 *q = kmalloc(l + 1); if (!q) return; memcpy(q, d + 16, l); u32 was = v.na; ADD(a, na, ca, 1 << 19, (Att){b32(k + 4), 0, l, 1, q}); if (v.na == was) kfree(q);
}
static const char *hfs(u64 at) {
    u8 h[512]; if (!rd(at + 1024, h, 512)) return "The disk in this image can't be read."; v.bs = b32(h + 40); v.base = at; if (v.bs < 512 || v.bs > 1 << 20 || v.bs & (v.bs - 1)) return "The disk in this image is damaged."; forkx(T_CAT, h + 272); forkx(T_ATT, h + 352);
    if (!leaves(T_CAT, b64(h + 272), cat)) return "The disk in this image is damaged."; if (b64(h + 352)) leaves(T_ATT, b64(h + 352), attr); return 0;
}

/* ---------------------------------------------------------------- APFS */
static int blk(u64 n, u8 *b) { return n < 1ull << 40 && rd(v.base + n * v.bs, b, v.bs); }
typedef struct { const u8 *k, *d; u32 kl, dl; } Kv;
static int kv(const u8 *b, u32 i, Kv *o) {                                    /* entry i of a tree node */
    u32 fl = l16(b + 32), n = l32(b + 36), to = l16(b + 40), tl = l16(b + 42), end = v.bs - (fl & 1 ? 40 : 0), ks = 56 + to + tl, t; if (i >= n || ks > end) return 0; u32 ko, vo; int leaf = (fl & 2) != 0;
    if (fl & 4) { t = 56 + to + i * 4; if (t + 4 > ks) return 0; ko = l16(b + t); vo = l16(b + t + 2); o->kl = 16; o->dl = leaf ? 16 : 8; } else { t = 56 + to + i * 8; if (t + 8 > ks) return 0; ko = l16(b + t); o->kl = l16(b + t + 2); vo = l16(b + t + 4); o->dl = l16(b + t + 6); }
    if (ks + ko + o->kl > end || vo > end - ks || o->dl > vo) return 0; o->k = b + ks + ko; o->d = b + end - vo; return 1;
}
static u64 omap(u64 tree, u64 oid, u64 xid) {                                 /* where a numbered object is now; 0: nowhere */
    u8 *b = kmalloc(v.bs); u64 r = 0; if (!b) return 0; for (int depth = 0; depth < 12; depth++) { if (!blk(tree, b)) break; u32 n = l32(b + 36); int hit = -1; Kv q; if (n > v.bs / 4) break; for (u32 i = 0; i < n; i++) { if (!kv(b, i, &q) || q.kl < 16) break; u64 o = l64(q.k), x = l64(q.k + 8); if (o < oid || o == oid && x <= xid) hit = (int)i; else break; } if (hit < 0 || !kv(b, (u32)hit, &q)) break; if (l16(b + 34) == 0) { if (l64(q.k) == oid && q.dl >= 16) r = l64(q.d + 8); break; } if (q.dl < 8) break; tree = l64(q.d); } kfree(b); return r;
}
static int hashed; static u32 budget;
static void afs(const Kv *q) {
    if (q->kl < 8) return; u64 h = l64(q->k), id = h & 0x0FFFFFFFFFFFFFFFull; const u8 *d = q->d;
    switch (h >> 60) {
    case 3: { if (q->dl < 92) return; Ino i = {id, 0, l64(d + 8), (u16)l16(d + 80), (l32(d + 68) & 0x20) != 0}; if (q->dl >= 96) { u32 n = l16(d + 92), at = 96 + n * 4; for (u32 k = 0; k < n && 100 + k * 4 <= q->dl; k++) { u32 ty = d[96 + k * 4], sz = l16(d + 98 + k * 4); if (at + sz > q->dl) break; if (ty == 8 && sz >= 8) i.size = l64(d + at); at += (sz + 7) & ~7u; } } ADD(i, ni, ci, 1 << 19, i); break; }
    case 4: { if (q->kl < 11 || q->dl < 4) return; u32 nl = l16(q->k + 8); if (10 + nl > q->kl || !nl) return; const char *n = (const char *)q->k + 10; if (n[nl - 1]) return; int k = !scmp(n, "com.apple.decmpfs") ? 1 : !scmp(n, "com.apple.ResourceFork") ? 2 : 0; if (!k) return; u32 fl = l16(d), l = l16(d + 2); if (fl & 1) { if (q->dl >= 20) ADD(a, na, ca, 1 << 19, (Att){id, l64(d + 4), (u32)l64(d + 12), (u8)k, 0}); return; } if (l > q->dl - 4) return; u8 *c = kmalloc(l + 1); if (!c) return; memcpy(c, d + 4, l); u32 was = v.na; ADD(a, na, ca, 1 << 19, (Att){id, 0, l, (u8)k, c}); if (v.na == was) kfree(c); break; }
    case 8: { if (q->kl < 16 || q->dl < 16) return; u64 l = l64(d) & 0x00FFFFFFFFFFFFFFull, at = l64(d + 8); if (at && at < 1ull << 40 && l < 1ull << 40) ADD(x, nx, cx, 1 << 20, (Ext){id, l64(q->k + 8), v.base + at * v.bs, l}); break; }
    case 9: { u32 o = hashed ? 12 : 10; if (q->kl < o + 1 || q->dl < 18) return; u32 nl = hashed ? l32(q->k + 8) & 0x3FF : l16(q->k + 8); if (!nl || o + nl > q->kl) return; Ent e = {l64(d), id, "", (l16(d + 16) & 15) == 4, (l16(d + 16) & 15) == 10, 0}; scpy(e.name, (const char *)q->k + o, (int)(nl < 64 ? nl : 64)); ADD(e, ne, ce, 1 << 19, e); break; }
    }
}
static int tree(u64 om, u64 xid, u64 oid, int depth) {
    if (depth > 12 || !budget) return 0; budget--; u64 at = omap(om, oid, xid); u8 *b = at ? kmalloc(v.bs) : 0; if (!b) return 0; int ok = blk(at, b); u32 n = ok ? l32(b + 36) : 0; if (n > v.bs / 4) ok = n = 0; Kv q;
    for (u32 i = 0; i < n && !v.full; i++) { if (!kv(b, i, &q)) { ok = 0; break; } if (l16(b + 34) == 0) afs(&q); else if (q.dl < 8 || !tree(om, xid, l64(q.d), depth + 1)) ok = 0; } kfree(b); return ok;
}
static const char *apfs(u64 at) {
    static const char bad[] = "The disk in this image is damaged."; u8 *h = kmalloc(65536), *q = kmalloc(65536); const char *r = bad; v.base = at; v.bs = 4096; if (!h || !q) { r = "There isn't enough memory to open this disk image."; goto out; } if (!blk(0, h) || memcmp(h + 32, "NXSB", 4)) goto out;
    v.bs = l32(h + 36); if (v.bs < 4096 || v.bs > 65536 || v.bs & (v.bs - 1) || !blk(0, h)) goto out; u64 best = l64(h + 16), base = l64(h + 112); u32 n = l32(h + 104) & 0x7FFFFFFF; if (n < 4096) for (u32 i = 0; i < n; i++) if (blk(base + i, q) && !memcmp(q + 32, "NXSB", 4) && l32(q + 36) == v.bs && l64(q + 16) > best) { best = l64(q + 16); memcpy(h, q, v.bs); }
    if (!blk(l64(h + 160), q)) goto out; u64 om = l64(q + 48), xid = l64(h + 16);
    for (int i = 0; i < 100; i++) {
        u64 o = l64(h + 184 + i * 8), p = o ? omap(om, o, xid) : 0; if (!p || !blk(p, q) || memcmp(q + 32, "APSB", 4)) continue; if (l64(q + 264) & 1 ? 0 : 1) { r = "This disk image is encrypted."; continue; }
        hashed = (l64(q + 56) & 9) != 0; scpy(v.vol, (char *)q + 704, sizeof v.vol); u64 root = l64(q + 136), vx = l64(q + 16), vo = l64(q + 128); if (!blk(vo, q)) continue; budget = 200000; if (!tree(l64(q + 48), vx, root, 0) && !v.ne) continue; r = 0; break;
    }
out: kfree(h); kfree(q); return r;
}

/* ---------------------------------------------------------------- into /Volumes */
static int skip(const Ent *e) { return !e->name[0] || e->name[0] == '.' || e->link || starts(e->name, "\xE2\x90\x80") || starts(e->name, ":"); }
static u32 left, lost, done; static int nodes_free(void) { int n = 0; for (int i = 1; i < MAXF; i++) n += !fs[i].used; return n; }
static void copy(u64 id, int to, int depth, int files) {
    if (depth > 24) return; for (u32 i = 0; i < v.ne; i++) { Ent *e = &v.e[i]; if (e->parent != id || skip(e) || e->dir == files) continue; if (nodes_free() < 40) { lost++; continue; }
        if (e->dir) { int d = fs_new(to, e->name, 1, 0); if (d > 0) { copy(e->id, d, depth + 1, 1); copy(e->id, d, depth + 1, 0); } continue; }
        Ino *f = ino(e->id); u32 n = 0; if (!f || (!f->comp && f->size > left)) { lost++; continue; } u8 *b = file_get(f, &n); if (!b || n > left) { kfree(b); lost++; continue; } int k = fs_new(to, e->name, 0, 0); if (k <= 0) { kfree(b); lost++; continue; } kfree(fs[k].data); fs[k].data = (char *)b; fs[k].len = (int)n; fs[k].cap = 0; left -= n; done++; }
}
static int open_(const u8 *d, u32 n, char *err, int en) {                     /* the folder it is in now, or -1 */
    memset(&im, 0, sizeof im); memset(&v, 0, sizeof v); const char *e = image_open(d, n); int r = -1; u8 b[512]; if (e) goto out;
    if (nstart < 60) starts_[nstart++] = 0; if (rd(512, b, 512) && !memcmp(b, "EFI PART", 8)) { u64 at = l64(b + 72) * 512; u32 cnt = l32(b + 80), sz = l32(b + 84); if (sz >= 128 && sz <= 512 && at < 1ull << 40) for (u32 i = 0; i < cnt && i < 128 && nstart < 64; i++) { u8 g[128]; if (!rd(at + i * sz, g, 128)) break; u64 s = l64(g + 32); if (s && s < 1ull << 40) starts_[nstart++] = s * 512; } }
    if (rd(512, b, 512) && b[0] == 'P' && b[1] == 'M') { u32 cnt = b32(b + 4); for (u32 i = 1; i <= cnt && i < 64 && nstart < 64; i++) { if (!rd(i * 512ull, b, 512)) break; starts_[nstart++] = (u64)b32(b + 8) * 512; } }
    e = "Tandem doesn't know the file system in this disk image.";
    for (int i = 0; i < nstart; i++) { if (!rd(starts_[i], b, 64)) continue; if (!memcmp(b + 32, "NXSB", 4)) { e = apfs(starts_[i]); if (e) { vol_close(); continue; } break; } u8 s[4]; if (rd(starts_[i] + 1024, s, 4) && s[0] == 'H' && (s[1] == '+' || s[1] == 'X')) { e = hfs(starts_[i]); if (e) { vol_close(); continue; } break; } }
    if (e) goto out; int vs = fs_resolve("/Volumes", 0); if (vs < 0) vs = fs_new(0, "Volumes", 1, 0); if (vs <= 0) { e = "Tandem has too many files already."; goto out; } if (!v.vol[0]) scpy(v.vol, "Disk", sizeof v.vol);
    int old = fs_child(vs, v.vol); if (old > 0) fs_del(old); int top = fs_new(vs, v.vol, 1, 0); if (top <= 0) { e = "Tandem has too many files already."; goto out; } u32 fr = heap_total() - heap_used(); left = fr / 2; lost = done = 0; copy(2, top, 0, 1); copy(2, top, 0, 0); r = top; if (lost) fmt(err, en, "%u files are here, %u didn't fit or couldn't be read.", done, lost); else fmt(err, en, "%u files", done);
out: if (e) scpy(err, e, en); vol_close(); image_close(); return r;
}
static struct { const u8 *d; u32 n; char *e; int en, r; } job_; static void run_(void *x) { (void)x; job_.r = open_(job_.d, job_.n, job_.e, job_.en); }
int dmg_open(int f, char *err, int n) { err[0] = 0; if (f <= 0 || fs[f].dir || !fs[f].data) return -1; job_.d = (const u8 *)fs[f].data; job_.n = (u32)fs[f].len; job_.e = err; job_.en = n; job_.r = -1; if (!guard("opening a disk image", run_, 0)) { scpy(err, "This disk image is so damaged that Tandem gave up on it.", n); return -1; } return job_.r; }
int dmg_is(const char *name, const u8 *d, u32 n) { int l = slen(name); return l > 4 && sieq(name + l - 4, ".dmg") || n > 1024 && !memcmp(d + n - 512, "koly", 4); }
