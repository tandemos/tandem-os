/* Tandem OS - checking Ed25519 signatures, for agents that may take over (agentnet.c). Only checking: Tandem never signs anything,
 * so nothing here is secret. After TweetNaCl (Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers; public domain), with the
 * strict check that S is smaller than L. Tested against another implementation and broken signatures: tools/edtest.sh */
#include "os.h"
#if __SIZEOF_POINTER__ == 8
typedef long long i64; typedef i64 gf[16];
static const gf D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070, 0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203},
    D2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406},
    X = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169},
    Y = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666},
    I_ = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83}, gf0 = {0}, gf1 = {1};
static const u64 K[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe,
    0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
    0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
    0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8, 0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
    0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6,
    0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
#define RO(x, n) ((x) >> (n) | (x) << (64 - (n)))
static void block(u64 *h, const u8 *p) {
    u64 w[80], a[8];
    for (int i = 0; i < 16; i++) { w[i] = 0; for (int k = 0; k < 8; k++) w[i] = w[i] << 8 | p[i * 8 + k]; }
    for (int i = 16; i < 80; i++) w[i] = w[i - 16] + w[i - 7] + (RO(w[i - 15], 1) ^ RO(w[i - 15], 8) ^ w[i - 15] >> 7) + (RO(w[i - 2], 19) ^ RO(w[i - 2], 61) ^ w[i - 2] >> 6);
    for (int i = 0; i < 8; i++) a[i] = h[i];
    for (int i = 0; i < 80; i++) {
        u64 t = a[7] + (RO(a[4], 14) ^ RO(a[4], 18) ^ RO(a[4], 41)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i], u = (RO(a[0], 28) ^ RO(a[0], 34) ^ RO(a[0], 39)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
        for (int k = 7; k; k--) a[k] = a[k - 1];
        a[4] += t; a[0] = t + u;
    }
    for (int i = 0; i < 8; i++) h[i] += a[i];
}
typedef struct { u64 h[8], n; u8 b[128]; } Sha;
static void sinit(Sha *s) { static const u64 iv[8] = {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179}; memcpy(s->h, iv, 64); s->n = 0; }
static void sadd(Sha *s, const u8 *p, u32 n) { while (n--) { s->b[s->n++ & 127] = *p++; if (!(s->n & 127)) block(s->h, s->b); } }
static void send_(Sha *s, u8 *o) { u64 bits = s->n * 8; u8 z = 0x80; sadd(s, &z, 1); z = 0; while ((s->n & 127) != 112) sadd(s, &z, 1); for (int i = 0; i < 8; i++) sadd(s, &z, 1); for (int i = 7; i >= 0; i--) { z = (u8)(bits >> i * 8); sadd(s, &z, 1); } for (int i = 0; i < 64; i++) o[i] = (u8)(s->h[i / 8] >> (56 - i % 8 * 8)); }

static void set(gf r, const gf a) { for (int i = 0; i < 16; i++) r[i] = a[i]; }
static void car(gf o) { for (int i = 0; i < 16; i++) { o[i] += 1LL << 16; i64 c = o[i] >> 16; o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15); o[i] -= c * 65536; } }
static void sel(gf p, gf q, int b) { i64 c = ~(i64)(b - 1); for (int i = 0; i < 16; i++) { i64 t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void pack25(u8 *o, const gf n) {
    gf m, t; set(t, n); car(t); car(t); car(t);
    for (int j = 0; j < 2; j++) { m[0] = t[0] - 0xffed; for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; } m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1); int b = (int)((m[15] >> 16) & 1); m[14] &= 0xffff; sel(t, m, 1 - b); }
    for (int i = 0; i < 16; i++) { o[2 * i] = (u8)t[i]; o[2 * i + 1] = (u8)(t[i] >> 8); }
}
static int same(const u8 *a, const u8 *b) { int d = 0; for (int i = 0; i < 32; i++) d |= a[i] ^ b[i]; return !d; }
static int neq(const gf a, const gf b) { u8 c[32], d[32]; pack25(c, a); pack25(d, b); return !same(c, d); }
static int par(const gf a) { u8 d[32]; pack25(d, a); return d[0] & 1; }
static void unpack25(gf o, const u8 *n) { for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((i64)n[2 * i + 1] << 8); o[15] &= 0x7fff; }
static void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void M(gf o, const gf a, const gf b) { i64 t[31] = {0}; for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j]; for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16]; for (int i = 0; i < 16; i++) o[i] = t[i]; car(o); car(o); }
static void inv(gf o, const gf i) { gf c; set(c, i); for (int a = 253; a >= 0; a--) { M(c, c, c); if (a != 2 && a != 4) M(c, c, i); } set(o, c); }
static void pow2523(gf o, const gf i) { gf c; set(c, i); for (int a = 250; a >= 0; a--) { M(c, c, c); if (a != 1) M(c, c, i); } set(o, c); }
static void add(gf p[4], gf q[4]) {
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]); Z(t, q[1], q[0]); M(a, a, t); A(b, p[0], p[1]); A(t, q[0], q[1]); M(b, b, t); M(c, p[3], q[3]); M(c, c, D2); M(d, p[2], q[2]); A(d, d, d);
    Z(e, b, a); Z(f, d, c); A(g, d, c); A(h, b, a); M(p[0], e, f); M(p[1], h, g); M(p[2], g, f); M(p[3], e, h);
}
static void mul(gf p[4], gf q[4], const u8 *s) { set(p[0], gf0); set(p[1], gf1); set(p[2], gf1); set(p[3], gf0); for (int i = 255; i >= 0; i--) { int b = s[i / 8] >> (i & 7) & 1; for (int k = 0; k < 4; k++) sel(p[k], q[k], b); add(q, p); add(p, p); for (int k = 0; k < 4; k++) sel(p[k], q[k], b); } }
static const u8 L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10};
static void modL(u8 *r, i64 x[64]) {
    i64 c;
    for (int i = 63; i >= 32; i--) { c = 0; int j = i - 32; for (; j < i - 12; j++) { x[j] += c - 16 * x[i] * L[j - (i - 32)]; c = (x[j] + 128) >> 8; x[j] -= c * 256; } x[j] += c; x[i] = 0; }
    c = 0; for (int j = 0; j < 32; j++) { x[j] += c - (x[31] >> 4) * L[j]; c = x[j] >> 8; x[j] &= 255; }
    for (int j = 0; j < 32; j++) x[j] -= c * L[j];
    for (int i = 0; i < 32; i++) { x[i + 1] += x[i] >> 8; r[i] = (u8)(x[i] & 255); }
}
static int unpackneg(gf r[4], const u8 *p) {
    gf t, chk, num, den, d2, d4, d6;
    set(r[2], gf1); unpack25(r[1], p); M(num, r[1], r[1]); M(den, num, D); Z(num, num, r[2]); A(den, r[2], den);
    M(d2, den, den); M(d4, d2, d2); M(d6, d4, d2); M(t, d6, num); M(t, t, den); pow2523(t, t); M(t, t, num); M(t, t, den); M(t, t, den); M(r[0], t, den);
    M(chk, r[0], r[0]); M(chk, chk, den); if (neq(chk, num)) M(r[0], r[0], I_);
    M(chk, r[0], r[0]); M(chk, chk, den); if (neq(chk, num)) return 0;
    if (par(r[0]) == p[31] >> 7) Z(r[0], gf0, r[0]);
    M(r[3], r[0], r[1]); return 1;
}
int ed25519_ok(const u8 *pk, const u8 *sig, const u8 *m, u32 n) {
    u8 h[64], t[32]; i64 x[64]; gf p[4], q[4], b[4]; Sha s;
    for (int i = 31;; i--) { if (sig[32 + i] < L[i]) break; if (sig[32 + i] > L[i] || !i) return 0; }         /* one signature, one form */
    if (!unpackneg(q, pk)) return 0;
    sinit(&s); sadd(&s, sig, 32); sadd(&s, pk, 32); sadd(&s, m, n); send_(&s, h);
    for (int i = 0; i < 64; i++) x[i] = h[i];
    modL(h, x); mul(p, q, h);
    set(b[0], X); set(b[1], Y); set(b[2], gf1); M(b[3], X, Y); mul(q, b, sig + 32); add(p, q);
    gf zi, tx, ty; inv(zi, p[2]); M(tx, p[0], zi); M(ty, p[1], zi); pack25(t, ty); t[31] ^= (u8)(par(tx) << 7);
    return same(t, sig);
}
#else
int ed25519_ok(const u8 *pk, const u8 *sig, const u8 *m, u32 n) { (void)pk; (void)sig; (void)m; (void)n; return 0; }
#endif
