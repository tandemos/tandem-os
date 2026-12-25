/* Tandem OS - unpacking deflate (RFC 1951). Part of linapp.c; tools/dmgtest uses it too. */
typedef struct { const u8 *s; u32 n, p, bit, nb; u8 *o; u32 on, cap; int bad; } Inf;
typedef struct { u16 cnt[16], sym[288]; } Huff;
static u32 bits(Inf *z, u32 k) { while (z->nb < k) { if (z->p >= z->n) { z->bad = 1; return 0; } z->bit |= (u32)z->s[z->p++] << z->nb; z->nb += 8; } u32 v = z->bit & ((1u << k) - 1); z->bit >>= k; z->nb -= k; return v; }
static int sym(Inf *z, const Huff *h) { int code = 0, first = 0, at = 0; for (int l = 1; l < 16; l++) { code |= (int)bits(z, 1); if (z->bad) return -1; int n = h->cnt[l]; if (code - n < first) return h->sym[at + code - first]; at += n; first = (first + n) << 1; code <<= 1; } z->bad = 1; return -1; }
static void build(Huff *h, const u8 *l, int n) { u16 off[16]; memset(h->cnt, 0, sizeof h->cnt); for (int i = 0; i < n; i++) h->cnt[l[i]]++; h->cnt[0] = 0; off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->cnt[i]; for (int i = 0; i < n; i++) if (l[i]) h->sym[off[l[i]]++] = (u16)i; }
static void put(Inf *z, u8 b) { if (z->on < z->cap) z->o[z->on++] = b; else z->bad = 1; }
static int infl(Inf *z) {                                                     /* 1: all of it came out */
    const u8 *s = z->s; const u32 n = z->n;
    static const u16 lb[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, db[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const u8 le[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0}, de[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13}, ord[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    Huff *L = kmalloc(sizeof *L * 2), *D = L + 1; int last = 0;
    while (L && !last && !z->bad) {
        last = (int)bits(z, 1); u32 ty = bits(z, 2);
        if (ty == 0) { z->bit = z->nb = 0; if (z->p + 4 > n) { z->bad = 1; break; } u32 k = s[z->p] | s[z->p + 1] << 8; z->p += 4; if (k > n - z->p || k > z->cap - z->on) { z->bad = 1; break; } memcpy(z->o + z->on, s + z->p, k); z->p += k; z->on += k; continue; }
        if (ty == 3) { z->bad = 1; break; }
        u8 l[320]; int nl = 288, nd = 30;
        if (ty == 1) { for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; for (int i = 0; i < 30; i++) l[288 + i] = 5; }
        else {
            nl = (int)bits(z, 5) + 257; nd = (int)bits(z, 5) + 1; int nc = (int)bits(z, 4) + 4, i = 0; u8 cl[19] = {0}; if (nl > 286 || nd > 30) { z->bad = 1; break; }
            for (int k = 0; k < nc; k++) cl[ord[k]] = (u8)bits(z, 3);
            build(L, cl, 19);
            while (i < nl + nd && !z->bad) { int q = sym(z, L); if (q < 0) break; if (q < 16) { l[i++] = (u8)q; continue; } u8 v = 0; int r; if (q == 16) { if (!i) { z->bad = 1; break; } v = l[i - 1]; r = 3 + (int)bits(z, 2); } else r = q == 17 ? 3 + (int)bits(z, 3) : 11 + (int)bits(z, 7); if (i + r > nl + nd) { z->bad = 1; break; } while (r--) l[i++] = v; }
            if (z->bad) break;
        }
        build(L, l, nl); build(D, l + nl, nd);
        for (;;) {
            int q = sym(z, L); if (q < 0 || q == 256) break;
            if (q < 256) { put(z, (u8)q); if (z->bad) break; continue; }
            if ((q -= 257) > 28) { z->bad = 1; break; }
            u32 k = lb[q] + bits(z, le[q]); int d = sym(z, D); if (d < 0 || d > 29) { z->bad = 1; break; }
            u32 far = db[d] + bits(z, de[d]); if (far > z->on || k > z->cap - z->on) { z->bad = 1; break; }
            while (k--) { z->o[z->on] = z->o[z->on - far]; z->on++; }
        }
    }
    kfree(L); return L && !z->bad;
}
int inflate_to(const u8 *s, u32 n, u8 *o, u32 cap) { Inf z = {s, n, 0, 0, 0, o, 0, cap, 0}; return infl(&z) ? (int)z.on : -1; }        /* how much, or -1 */
