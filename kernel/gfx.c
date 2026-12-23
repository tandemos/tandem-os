/* Tandem OS - framebuffer graphics: double buffer, shapes, BIOS 8x16 font, wallpapers */
#include "os.h"

int W, H;
u32 *bb, *wallbuf;
static int cx0, cy0, cx1, cy1;
static u32 *front;

static GfxTarget real;
void gfx_screen(void) { bb = real.bb; W = real.W; H = real.H; unclip(); }
void gfx_init(int w, int h) {
    W = w; H = h;
    bb = kmalloc(W * H * 4);
    wallbuf = kmalloc(W * H * 4);
    for (int i = 0; i < W * H; i++) bb[i] = wallbuf[i] = 0x1A2030;           /* a real computer's memory is full of leftovers: they would show as colourful noise */
    real.bb = bb; real.W = W; real.H = H;
    front = 0;
    unclip();
}
/* Only push changed spans to the screen: video memory writes are slow (MMIO-tracked under
 * emulators, uncached on real hardware), so we diff against a RAM copy of what's on screen. */
void flip(void) {
    if (!front) {
        front = kmalloc(W * H * 4);
        memcpy32(front, bb, W * H);
        for (int y = 0; y < H; y++) plat_present_span(bb + y * W, y, 0, W - 1);
        plat_present_end();
        return;
    }
    for (int y = 0; y < H; y++) {
        u32 *a = bb + y * W, *f = front + y * W;
        int l = 0, r = W - 1;
        while (l < W && a[l] == f[l]) l++;
        if (l == W) continue;
        while (a[r] == f[r]) r--;
        memcpy32(f + l, a + l, r - l + 1);
        plat_present_span(a, y, l, r);
        if (!(y & 31) && !panicking) net_pump();
    }
    plat_present_end();
}
void gfx_target(GfxTarget *sv, u32 *buf, int w, int h) {
    sv->bb = bb; sv->W = W; sv->H = H;
    clip_save(sv->c);
    bb = buf; W = w; H = h;
    unclip();
}
void gfx_target_restore(const GfxTarget *sv) {
    bb = sv->bb; W = sv->W; H = sv->H;
    clip_load(sv->c);
}
void unclip(void) { cx0 = 0; cy0 = 0; cx1 = W; cy1 = H; }
void clip(int x, int y, int w, int h) {
    cx0 = x < 0 ? 0 : x; cy0 = y < 0 ? 0 : y;
    cx1 = x + w > W ? W : x + w; cy1 = y + h > H ? H : y + h;
}
void clip_save(int *c) { c[0] = cx0; c[1] = cy0; c[2] = cx1; c[3] = cy1; }
void clip_load(const int *c) { cx0 = c[0]; cy0 = c[1]; cx1 = c[2]; cy1 = c[3]; }

u32 mix(u32 a, u32 b, int t) {
    if (t >= 255) return a;
    if (t <= 0) return b;
    u32 rb = (((a & 0xFF00FF) * t + (b & 0xFF00FF) * (255 - t)) >> 8) & 0xFF00FF;
    u32 g = (((a & 0xFF00) * t + (b & 0xFF00) * (255 - t)) >> 8) & 0xFF00;
    return rb | g;
}
void px(int x, int y, u32 c) { if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) bb[y * W + x] = c; }
void pxa(int x, int y, u32 c, int a) {
    if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) bb[y * W + x] = mix(c, bb[y * W + x], a);
}
u32 getpx(int x, int y) { return (x >= 0 && x < W && y >= 0 && y < H) ? bb[y * W + x] : 0; }
void hline(int x, int y, int w, u32 c) {
    if (y < cy0 || y >= cy1) return;
    int x1 = x + w;
    if (x < cx0) x = cx0;
    if (x1 > cx1) x1 = cx1;
    if (x1 > x) memset32(bb + y * W + x, c, x1 - x);
}
static void hlinea(int x, int y, int w, u32 c, int a) {
    if (a >= 255) { hline(x, y, w, c); return; }
    if (y < cy0 || y >= cy1 || a <= 0) return;
    int x1 = x + w;
    if (x < cx0) x = cx0;
    if (x1 > cx1) x1 = cx1;
    u32 *p = bb + y * W;
    for (int i = x; i < x1; i++) p[i] = mix(c, p[i], a);
}
void rect(int x, int y, int w, int h, u32 c) { for (int j = 0; j < h; j++) hline(x, y + j, w, c); }
void recta(int x, int y, int w, int h, u32 c, int a) { for (int j = 0; j < h; j++) hlinea(x, y + j, w, c, a); }
void frame(int x, int y, int w, int h, u32 c) {
    hline(x, y, w, c); hline(x, y + h - 1, w, c);
    rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
int isqrt(int v) {
    if (v <= 0) return 0;
    int r = 0, b = 1 << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}
int rinset(int r, int j) {
    int d = 2 * (r - j) - 1;
    return r - (isqrt(4 * r * r - d * d) + 1) / 2;
}
void rrecta(int x, int y, int w, int h, int r, u32 c, int a) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r < 0) r = 0;
    for (int j = 0; j < h; j++) {
        int in = 0;
        if (j < r) in = rinset(r, j);
        else if (j >= h - r) in = rinset(r, h - 1 - j);
        hlinea(x + in, y + j, w - 2 * in, c, a);
    }
}
void rrect(int x, int y, int w, int h, int r, u32 c) { rrecta(x, y, w, h, r, c, 255); }
/* soft drop shadow: blends only the strips outside the (x,y,w,h) box */
void shadow(int x, int y, int w, int h, int r, int strength) {
    for (int i = 1; i <= 8; i++) {
        int a = strength * (9 - i) / 9;
        int x0 = x - i, y0 = y - i + 4, w0 = w + 2 * i, h0 = h + 2 * i;
        hlinea(x0 + r, y0, w0 - 2 * r, 0, a);
        hlinea(x0 + r, y0 + h0 - 1, w0 - 2 * r, 0, a);
        for (int j = y0 + 1; j < y0 + h0 - 1; j++) { pxa(x0, j, 0, a); pxa(x0 + w0 - 1, j, 0, a); }
    }
}
void circ(int cx, int cy, int r, u32 c, int a) {
    for (int dy = -r; dy <= r; dy++) {
        int hw = isqrt(r * r - dy * dy);
        hlinea(cx - hw, cy + dy, 2 * hw + 1, c, a);
    }
}
void ring(int cx, int cy, int r, int t, u32 c) {
    for (int dy = -r; dy <= r; dy++) {
        int o = isqrt(r * r - dy * dy);
        int ri = r - t, i = (dy * dy < ri * ri) ? isqrt(ri * ri - dy * dy) : -1;
        if (i < 0) hline(cx - o, cy + dy, 2 * o + 1, c);
        else { hline(cx - o, cy + dy, o - i, c); hline(cx + i + 1, cy + dy, o - i, c); }
    }
}
void line(int x0, int y0, int x1, int y1, u32 c) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {
        px(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
void grad(int x, int y, int w, int h, u32 a, u32 b) {
    for (int j = 0; j < h; j++) hline(x, y + j, w, mix(b, a, h > 1 ? j * 255 / (h - 1) : 0));
}

/* ---- text (BIOS 8x16 font, CP437). '\x01'+digit in strings is a colour escape and is skipped ---- */
void texts(int x, int y, const char *s, u32 c, int sc) {
    for (; *s; s++) {
        u8 ch = *s;
        if (ch == 1) { if (s[1]) s++; continue; }
        const u8 *g = FONT + ch * 16;
        if (sc == 1 && x >= cx0 && x + 8 <= cx1 && y >= cy0 && y + 16 <= cy1) {
            u32 *row = bb + y * W + x;
            for (int r = 0; r < 16; r++, row += W) {
                u8 bits = g[r];
                if (!bits) continue;
                for (int b = 0; b < 8; b++) if (bits & (0x80 >> b)) row[b] = c;
            }
        } else if (x + 8 * sc > cx0 && x < cx1 && y + 16 * sc > cy0 && y < cy1)
            for (int r = 0; r < 16; r++) {
                u8 bits = g[r];
                if (!bits) continue;
                for (int b = 0; b < 8; b++)
                    if (bits & (0x80 >> b)) {
                        if (sc == 1) px(x + b, y + r, c);
                        else rect(x + b * sc, y + r * sc, sc, sc, c);
                    }
            }
        x += 8 * sc;
    }
}
void text(int x, int y, const char *s, u32 c) { texts(x, y, s, c, 1); }
void textb(int x, int y, const char *s, u32 c) { texts(x, y, s, c, 1); texts(x + 1, y, s, c, 1); }
void textn(int x, int y, const char *s, int n, u32 c) {
    char b[256];
    if (n > 255) n = 255;
    int i = 0;
    for (; i < n && s[i]; i++) b[i] = s[i];
    b[i] = 0;
    text(x, y, b, c);
}
int textw(const char *s) {
    int n = 0;
    for (; *s; s++) { if (*s == 1) { if (s[1]) s++; continue; } n++; }
    return n * 8;
}
void textc(int cx, int y, const char *s, u32 c) { text(cx - textw(s) / 2, y, s, c); }

/* 256-step sine, amplitude 1024 (parabolic approximation) */
int isin(int a) {
    a &= 255;
    int x = a & 127, v = x * (128 - x) / 4;
    return (a & 128) ? -v : v;
}

static u32 wseed;
static u32 wr(void) { wseed = wseed * 1103515245 + 12345; return (wseed >> 8) & 0xFFFFFF; }
static void hill(int base, int amp, int freq, int ph, u32 c, u32 c2) {
    for (int x = 0; x < W; x++) {
        int a = (x * 256 * freq / W + ph) & 255;
        int y = base - isin(a) * amp / 1024 - isin((a * 2 + ph * 3) & 255) * amp / 3072;
        if (y < 0) y = 0;
        if (c2) grad(x, y, 1, H - y, c, c2); else rect(x, y, 1, H - y, c);
        rect(x, y, 1, 2, mix(0xFFFFFF, c, 40));
    }
}
static void cloud(int x, int y, int s) {
    circ(x, y, s, 0xFFFFFF, 210);
    circ(x + s, y - s / 2, s * 5 / 4, 0xFFFFFF, 210);
    circ(x + s * 2 + s / 2, y, s, 0xFFFFFF, 210);
    rect(x, y, s * 5 / 2, s, 0xFFFFFF);
}

/* Wallpapers: 0 Dusk (Tandem), 1 Lagoon (GNOME-ish), 2 Prism (KDE-ish), 3 Meadow (Windows-ish), 4 Slate (Mac-ish) */
void wall_render(int n) {
    unclip();
    wseed = 1234 + n;
    if (n == 0) {
        int hz = H * 7 / 10;
        grad(0, 0, W, hz, 0x0F1A33, 0xE8875F);
        grad(0, hz, W, H - hz, 0xE8875F, 0xF2B880);
        for (int i = 0; i < 160; i++) {
            int x = wr() % W, y = wr() % (H / 2);
            pxa(x, y, 0xFFFFFF, 220 - y * 400 / H);
        }
        int sx = W * 68 / 100, sy = H * 63 / 100, sr = H / 10;
        circ(sx, sy, sr + 60, 0xF6D7A7, 18);
        circ(sx, sy, sr + 28, 0xF6D7A7, 40);
        circ(sx, sy, sr, 0xFBE3B8, 255);
        hill(H * 70 / 100, H / 14, 2, 40, 0x9A5B6B, 0);
        hill(H * 79 / 100, H / 12, 3, 100, 0x5E3A55, 0);
        hill(H * 90 / 100, H / 16, 1, 10, 0x2B1D33, 0);
    } else if (n == 1) {
        grad(0, 0, W, H, 0x0B3D91, 0x62A0EA);
        for (int i = 0; i < 14; i++) circ(wr() % W, wr() % (H * 2 / 3), 30 + wr() % 90, 0xFFFFFF, 14);
        hill(H * 62 / 100, H / 22, 2, 30, 0x1C71D8, 0);
        hill(H * 72 / 100, H / 20, 3, 90, 0x1A5FB4, 0);
        hill(H * 84 / 100, H / 24, 2, 170, 0x0F4C9A, 0);
    } else if (n == 2) {
        grad(0, 0, W, H, 0x12141A, 0x272B36);
        static const u32 cs[] = {0x3DAEE9, 0x1D99F3, 0x8E44AD, 0x16A085, 0x3DAEE9, 0xF67400};
        for (int b = 0; b < 6; b++) {
            int start = -H + b * W / 4, th = 50 + b * 28, al = 40 + b * 14;
            for (int y = 0; y < H; y++) recta(start + y * 3 / 4, y, th, 1, cs[b], al);
        }
        for (int b = 0; b < 4; b++) {
            int start = -H / 2 + b * W / 3;
            for (int y = 0; y < H; y++) recta(start + y * 3 / 4 + 120, y, 2, 1, 0xFFFFFF, 90);
        }
    } else if (n == 3) {
        int hz = H * 70 / 100;
        grad(0, 0, W, hz, 0x1E5FC8, 0xBFE3FF);
        cloud(W / 8, H / 6, 34); cloud(W / 2, H / 9, 26); cloud(W * 3 / 4, H / 4, 40);
        hill(H * 64 / 100, H / 9, 1, 210, 0x7CC243, 0x2E6B1A);
        hill(H * 86 / 100, H / 18, 2, 60, 0x4E9A2F, 0x245214);
    } else {
        grad(0, 0, W, H, 0x23262E, 0x5A6372);
        for (int i = 0; i < 5; i++) {
            int base = H * (40 + i * 13) / 100;
            hill(base, H / 7 - i * 8, 1 + i % 2, 20 + i * 47, mix(0x1B1D22, 0x8A94A6, i * 60), 0);
        }
        for (int i = 0; i < 90; i++) pxa(wr() % W, wr() % (H / 3), 0xFFFFFF, 160);
    }
    memcpy32(wallbuf, bb, W * H);
}
void wall_blit(void) { memcpy32(bb, wallbuf, W * H); }
