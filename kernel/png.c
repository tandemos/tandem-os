/* Tandem OS - a small PNG encoder (fixed Huffman codes, 32 KB window), for sending screenshots to agents. */
#include "os.h"
typedef struct { u8 *b; u32 n, cap, bits; int nb; } Out;
static void byte(Out *o, u32 v) { if (o->n < o->cap) o->b[o->n] = (u8)v; o->n++; }
static void put(Out *o, u32 v, int n) { o->bits |= v << o->nb; o->nb += n; while (o->nb >= 8) { byte(o, o->bits & 255); o->bits >>= 8; o->nb -= 8; } }
static void code(Out *o, u32 v, int n) { u32 r = 0; for (int i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i); put(o, r, n); }
static void sym(Out *o, int s) { if (s < 144) code(o, 0x30 + (u32)s, 8); else if (s < 256) code(o, 0x190 + (u32)s - 144, 9); else if (s < 280) code(o, (u32)s - 256, 7); else code(o, 0xC0 + (u32)s - 280, 8); }
static const u16 LB[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const u8 LX[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const u16 DB[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static void match(Out *o, int l, int d) {
    int i = 28, k = 29;
    while (LB[i] > l) i--;
    while (DB[k] > d) k--;
    sym(o, 257 + i); put(o, (u32)(l - LB[i]), LX[i]);
    code(o, (u32)k, 5); put(o, (u32)(d - DB[k]), k < 4 ? 0 : k / 2 - 1);
}
static u32 crct[256];
static void be(Out *o, u32 v) { byte(o, v >> 24); byte(o, v >> 16 & 255); byte(o, v >> 8 & 255); byte(o, v & 255); }
static void endchunk(Out *o, u32 at) {                               /* at: where the length field is; fills it in and adds the CRC */
    u32 n = o->n - at - 8, c = ~0u;
    if (o->n > o->cap) return;
    for (int i = 0; i < 4; i++) o->b[at + (u32)i] = (u8)(n >> (24 - 8 * i));
    for (u32 i = at + 4; i < o->n; i++) c = crct[(c ^ o->b[i]) & 255] ^ c >> 8;
    be(o, ~c);
}
static u32 chunk(Out *o, const char *t) { u32 at = o->n; be(o, 0); for (int i = 0; i < 4; i++) byte(o, (u8)t[i]); return at; }
u8 *png_encode(const u32 *px, int w, int h, u32 *len) {              /* returns a kmalloc'd file, or 0 */
    u32 row = (u32)w * 3 + 1, n = row * (u32)h, A = 1, B = 0;
    u8 *raw = kmalloc(n);
    int *hd = kmalloc(32768 * sizeof(int));
    Out o = {0};
    o.cap = n / 2 + 65536;
    o.b = kmalloc(o.cap);
    if (!raw || !hd || !o.b) { kfree(raw); kfree(hd); kfree(o.b); return 0; }
    for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; crct[i] = c; }
    for (int y = 0; y < h; y++) {                                    /* "up" filter: rows become the difference from the row above */
        u8 *r = raw + (u32)y * row;
        const u32 *a = px + y * w, *b = y ? a - w : 0;
        *r++ = 2;
        for (int x = 0; x < w; x++, r += 3) { u32 p = a[x], q = b ? b[x] : 0; r[0] = (u8)((p >> 16) - (q >> 16)); r[1] = (u8)((p >> 8) - (q >> 8)); r[2] = (u8)(p - q); }
        if (!(y & 63)) net_pump();
    }
    for (u32 i = 0; i < n;) { u32 e = i + 5552 < n ? i + 5552 : n; for (; i < e; i++) { A += raw[i]; B += A; } A %= 65521; B %= 65521; }
    static const u8 sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    for (int i = 0; i < 8; i++) byte(&o, sig[i]);
    u32 c = chunk(&o, "IHDR");
    be(&o, (u32)w); be(&o, (u32)h); byte(&o, 8); byte(&o, 2); byte(&o, 0); byte(&o, 0); byte(&o, 0);
    endchunk(&o, c);
    c = chunk(&o, "IDAT");
    byte(&o, 0x78); byte(&o, 1); put(&o, 3, 3);                      /* one final block with fixed codes */
    for (int i = 0; i < 32768; i++) hd[i] = -1;
    for (u32 i = 0; i < n;) {
        int l = 0, d = 0;
        if (i + 4 <= n) {
            u32 k = (raw[i] | raw[i + 1] << 8 | raw[i + 2] << 16 | (u32)raw[i + 3] << 24) * 2654435761u >> 17;
            int j = hd[k];
            hd[k] = (int)i;
            if (j >= 0 && i - (u32)j <= 32768) { while (l < 258 && i + (u32)l < n && raw[j + l] == raw[i + (u32)l]) l++; d = (int)(i - (u32)j); }
        }
        if (l >= 4) { match(&o, l, d); i += (u32)l; } else sym(&o, raw[i++]);
    }
    sym(&o, 256);
    if (o.nb) put(&o, 0, 8 - o.nb);
    be(&o, B << 16 | A);
    endchunk(&o, c);
    endchunk(&o, chunk(&o, "IEND"));
    kfree(raw); kfree(hd);
    if (o.n > o.cap) { kfree(o.b); return 0; }
    *len = o.n;
    return o.b;
}
