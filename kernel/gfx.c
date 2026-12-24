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
/* ---- dark mode. Apps draw in light colours; while `night` is set, light surfaces turn dark and dark letters turn light on their way to
 * the screen. Strong colours and surfaces that are dark already stay as they are. */
int night;
int palon; u32 palbg, palink;                                                 /* a colour palette (desks.h): light areas become its background, dark letters its ink */
int lum(u32 c) { return (int)((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10; }
static u32 surf(u32 c) {
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255), hi = r > g ? r > b ? r : b : g > b ? g : b, lo = r < g ? r < b ? r : b : g < b ? g : b, l = (r * 3 + g * 6 + b) / 10;
    if (l < 90 || hi - lo > 60) return c;
    if (palon) return mix(palink, palbg, (255 - l) * 7 / 16);
    int n = 285 - l; if (n < 27) n = 27;
    r = n + (r - l) / 2; g = n + (g - l) / 2; b = n + (b - l) / 2 + 3;
    return (u32)(r < 0 ? 0 : r) << 16 | (u32)(g < 0 ? 0 : g) << 8 | (u32)(b < 0 ? 0 : b > 255 ? 255 : b);
}
static u32 inkc(u32 c) {
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255), hi = r > g ? r > b ? r : b : g > b ? g : b, lo = r < g ? r < b ? r : b : g < b ? g : b, l = (r * 3 + g * 6 + b) / 10;
    if (l > 165) return c;
    if (hi - lo > 60 && (!palon || lum(palbg) < 128)) return mix(0xFFFFFF, c, l < 110 ? 130 : 60);
    if (palon) return hi - lo > 60 ? c : mix(palbg, palink, l * 3 / 4);
    int n = 282 - l; if (n > 240) n = 240; return (u32)n << 16 | (u32)n << 8 | (u32)(n + 4 > 255 ? 255 : n + 4);
}
#define SURF(c) (night ? surf(c) : (c))
void px(int x, int y, u32 c) { if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) bb[y * W + x] = SURF(c); }
static void pxr(int x, int y, u32 c, int a) { if (a > 0 && x >= cx0 && x < cx1 && y >= cy0 && y < cy1) bb[y * W + x] = mix(c, bb[y * W + x], a); }
void pxa(int x, int y, u32 c, int a) {
    c = SURF(c);
    if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) bb[y * W + x] = mix(c, bb[y * W + x], a);
}
u32 getpx(int x, int y) { return (x >= 0 && x < W && y >= 0 && y < H) ? bb[y * W + x] : 0; }
static void hraw(int x, int y, int w, u32 c) {
    if (y < cy0 || y >= cy1) return;
    int x1 = x + w;
    if (x < cx0) x = cx0;
    if (x1 > cx1) x1 = cx1;
    if (x1 > x) memset32(bb + y * W + x, c, x1 - x);
}
void hline(int x, int y, int w, u32 c) { hraw(x, y, w, SURF(c)); }
static void hlinear(int x, int y, int w, u32 c, int a) {
    if (a >= 255) { hraw(x, y, w, c); return; }
    if (y < cy0 || y >= cy1 || a <= 0) return;
    int x1 = x + w;
    if (x < cx0) x = cx0;
    if (x1 > cx1) x1 = cx1;
    u32 *p = bb + y * W;
    for (int i = x; i < x1; i++) p[i] = mix(c, p[i], a);
}
static void hlinea(int x, int y, int w, u32 c, int a) { hlinear(x, y, w, SURF(c), a); }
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
    c = SURF(c);
    for (int j = 0; j < h; j++) {
        int k = j < r ? j : j >= h - r ? h - 1 - j : -1;
        if (k < 0) { hlinear(x, y + j, w, c, a); continue; }
        int d = 2 * (r - k) - 1, in16 = r * 16 - isqrt((4 * r * r - d * d) * 64);      /* where the curve starts, in 16ths of a pixel */
        int in = in16 >> 4, f = in16 & 15;
        hlinear(x + in + 1, y + j, w - 2 * in - 2, c, a);
        pxr(x + in, y + j, c, a * (16 - f) / 16); if (w - 1 - in != in) pxr(x + w - 1 - in, y + j, c, a * (16 - f) / 16);
        if (in > 0 && f < 4 && k < r / 3) { pxr(x + in - 1, y + j, c, a * (4 - f) / 24); pxr(x + w - in, y + j, c, a * (4 - f) / 24); }
    }
}
void rrect(int x, int y, int w, int h, int r, u32 c) { rrecta(x, y, w, h, r, c, 255); }
/* a soft shadow, a little below: darkest at the edge and fading over 22 pixels, round at the corners. Only around the box: what is inside gets drawn over */
void shadow(int x, int y, int w, int h, int r, int strength) {
    enum { N = 22 }; y += 5; if (r < 4) r = 4;
    for (int j = -N; j < h + N; j++) {
        int Y = y + j; if (Y < cy0 || Y >= cy1) continue;
        int dy = j < r ? r - j : j >= h - r ? j - (h - r) + 1 : 0;           /* how far into the rounded part, or beyond it */
        for (int side = 0; side < 2; side++) for (int i = -N; i < (dy ? r : 0); i++) {
            int dx = i < r ? r - i : 0, d = isqrt((dx * dx + dy * dy) * 16) - r * 4; if (d < 0) d = 0; if (d >= N * 4) continue;
            int f = N * 4 - d; pxr(side ? x + w - 1 - i : x + i, Y, 0, strength * f / (N * 4) * f / (N * 4));
        }
        if (dy) { int d = dy - r; if (d < 0) d = 0; if (d < N) { int f = N - d; hlinear(x + r, Y, w - 2 * r, 0, strength * f / N * f / N); } }
    }
}
void circ(int cx, int cy, int r, u32 c, int a) {
    c = SURF(c);
    if (r < 2) { for (int dy = -r; dy <= r; dy++) { int hw = isqrt(r * r - dy * dy); hlinear(cx - hw, cy + dy, 2 * hw + 1, c, a); } return; }
    if (r > 1400) return;
    int R = r * 16 + 7;                                                      /* the edge lies between pixels: in 16ths */
    for (int dy = -r; dy <= r; dy++) {
        int hw = isqrt(R * R - dy * dy * 256), i = hw >> 4, f = hw & 15;     /* covers cx - hw/16 .. cx + hw/16 around the middle of a pixel */
        int whole = f >= 8 ? i : i - 1, part = f >= 8 ? f - 8 : f + 8;
        if (whole >= 0) hlinear(cx - whole, cy + dy, 2 * whole + 1, c, a);
        pxr(cx - whole - 1, cy + dy, c, a * part / 16); if (whole + 1) pxr(cx + whole + 1, cy + dy, c, a * part / 16);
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
#include "smooth.h"
/* a letter with soft edges, w x h pixels of ink */
static void soft(int x, int y, const u8 *g, int w, int h, u32 c) {
    int x0 = x < cx0 ? cx0 - x : 0, x1 = x + w > cx1 ? cx1 - x : w, y0 = y < cy0 ? cy0 - y : 0, y1 = y + h > cy1 ? cy1 - y : h;
    u32 crb = c & 0xFF00FF, cg = c & 0xFF00;
    for (int r = y0; r < y1; r++) {
        u32 *row = bb + (y + r) * W + x; const u8 *in = g + r * w;
        for (int i = x0; i < x1; i++) {
            u32 a = in[i], d; if (!a) continue;
            if (a > 250) { row[i] = c; continue; }
            a += a >> 7; d = row[i];
            row[i] = (((d & 0xFF00FF) * (256 - a) + crb * a) >> 8 & 0xFF00FF) | (((d & 0xFF00) * (256 - a) + cg * a) >> 8 & 0xFF00);
        }
    }
}
static int bold;
/* The interface has a font with letters of different widths; programs and the Terminal keep the one where all are equally wide. */
typedef struct { u8 up, h, sub; const u16 *adv; const u8 *w; const u32 *off; const u8 *ink; } Face;
int prop, monofont;                                                          /* text() uses the interface font; the theme wants typewriter letters everywhere */
#if __SIZEOF_POINTER__ == 8
#include "uifont.h"
static int fwidth(const Face *f, const char *s) { int n = 0; for (; *s; s++) { if (*s == 1) { if (s[1]) s++; continue; } u8 c = (u8)*s; n += c >= 32 && c < 127 ? f->adv[c - 32] : 512; } return (n + 32) >> 6; }
static void fdraw(const Face *f, int x, int base, const char *s, u32 c) {
    int p = x * 64;
    for (; *s; s++) {
        u8 k = (u8)*s; if (k == 1) { if (s[1]) s++; continue; }
        if (k < 32 || k >= 127) { char b[2] = {(char)k, 0}; int sv = prop; prop = 0; texts(p >> 6, base - 12, b, c, 1); prop = sv; p += 512; continue; }
        k -= 32; int q = (p & 63) * f->sub >> 6;
        if (k) soft((p >> 6) - 1, base - f->up, f->ink + f->off[k * f->sub + q], f->w[k], f->h, c);
        p += f->adv[k];
    }
}
void hero(int x, int y, const char *s, u32 c) { fdraw(&f54, x, y + 52, s, night ? inkc(c) : c); }
int herow(const char *s) { return fwidth(&f54, s); }
void head(int x, int y, const char *s, u32 c) { fdraw(&f22, x, y + 21, s, night ? inkc(c) : c); }
int headw(const char *s) { return fwidth(&f22, s); }
#else
void hero(int x, int y, const char *s, u32 c) { texts(x, y + 14, s, c, 2); }
int herow(const char *s) { return textw(s) * 2; }
void head(int x, int y, const char *s, u32 c) { textb(x, y + 6, s, c); }
int headw(const char *s) { return textw(s); }
#endif
static void texts_(int x, int y, const char *s, u32 c, int sc);
void texts(int x, int y, const char *s, u32 c, int sc) {
#if __SIZEOF_POINTER__ == 8
    if (prop && !monofont && sc == 1) { fdraw(bold ? &f15b : &f15, x, y + 13, s, night ? inkc(c) : c); return; }
    if (prop && !monofont && sc == 2) { fdraw(&f22, x, y + 24, s, night ? inkc(c) : c); return; }
#endif
    { int nt = night; if (nt) c = inkc(c); night = 0; texts_(x, y, s, c, sc); night = nt; }
}
static void texts_(int x, int y, const char *s, u32 c, int sc) {
    for (; *s; s++) {
        u8 ch = *s;
        if (ch == 1) { if (s[1]) s++; continue; }
        if (sc < 3 && ch >= 32 && ch < 127) { if (ch > 32) { if (sc == 1) soft(x, y, bold ? smoothb[ch - 32] : smooth[ch - 32], 8, 16, c); else soft(x, y, smooth2[ch - 32], 16, 32, c); } x += 8 * sc; continue; }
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
void textb(int x, int y, const char *s, u32 c) { bold = 1; texts(x, y, s, c, 1); bold = 0; }
void textn(int x, int y, const char *s, int n, u32 c) {
    char b[256];
    if (n > 255) n = 255;
    int i = 0;
    for (; i < n && s[i]; i++) b[i] = s[i];
    b[i] = 0;
    text(x, y, b, c);
}
int textbw(const char *s) {
#if __SIZEOF_POINTER__ == 8
    if (prop && !monofont) return fwidth(&f15b, s);
#endif
    return textw(s);
}
int textw(const char *s) {
#if __SIZEOF_POINTER__ == 8
    if (prop && !monofont) return fwidth(&f15, s);
#endif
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
/* hills with fine steps, a soft edge, and mist rising from below */
static int fsin(int a) { a &= 65535; int x = a & 32767, v = (int)((u32)x * (u32)(32768 - x) >> 18); return a & 32768 ? -v : v; }      /* 0..65535 is a whole turn, -1024..1024 */
static void ridge(int base, int amp, int freq, int ph, u32 top, u32 low) {
    for (int x = 0; x < W; x++) {
        int a = (int)((u32)x * 65536u / (u32)W * (u32)freq) + ph * 256;
        int up = fsin(a) * amp / 4 + fsin(a * 2 + ph * 700) * amp / 12 + fsin(a * 5 + ph * 311) * amp / 60;      /* in 256ths of a pixel */
        int yy = base * 256 - up, y = yy >> 8, f = yy & 255;
        if (y < 0) y = 0;
        if (y < H) pxa(x, y, top, 255 - f);
        if (y + 1 < H) grad(x, y + 1, 1, H - y - 1, top, low);
    }
}
static void hill(int base, int amp, int freq, int ph, u32 c, u32 low) { ridge(base, amp, freq, ph, c, low ? low : mix(0xFFFFFF, c, 26)); }
static void cloud(int x, int y, int s) {
    circ(x, y, s, 0xFFFFFF, 210);
    circ(x + s, y - s / 2, s * 5 / 4, 0xFFFFFF, 210);
    circ(x + s * 2 + s / 2, y, s, 0xFFFFFF, 210);
    rect(x, y, s * 5 / 2, s, 0xFFFFFF);
}

/* ---- frosted glass: a blurred copy of the wallpaper, a sixteenth of its size, made whenever the wallpaper changes */
static u32 *fog; static int fw, fh, fogn;
static void blur_wall(void) {
    int nw = W / 16 + 2, nh = H / 16 + 2;
    if (!fog || fw != nw || fh != nh) { kfree(fog); fog = kmalloc((u32)(nw * nh * 4)); fw = nw; fh = nh; }
    if (!fog) return;
    fogn++;
    for (int y = 0; y < fh; y++) for (int x = 0; x < fw; x++) {
        u32 r = 0, g = 0, b = 0, n = 0;
        for (int j = 0; j < 40; j += 5) for (int i = 0; i < 40; i += 5) { int X = x * 16 - 20 + i, Y = y * 16 - 20 + j; if (X < 0) X = 0; if (Y < 0) Y = 0; if (X >= W) X = W - 1; if (Y >= H) Y = H - 1; u32 c = wallbuf[Y * W + X]; r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; n++; }
        fog[y * fw + x] = r / n << 16 | g / n << 8 | b / n;
    }
}
static u32 fogat(int x, int y) {
    int i = x >> 4, j = y >> 4, a = (x & 15) * 17, b = (y & 15) * 17; if (i > fw - 2) i = fw - 2; if (j > fh - 2) j = fh - 2;
    const u32 *p = fog + j * fw + i; return mix(mix(p[fw + 1], p[fw], a), mix(p[1], p[0], a), b);
}
void glass(int x, int y, int w, int h, int r, u32 tint, int a) {            /* tint: how the glass is coloured, a: how much (0-255) */
    if (!fog) { rrecta(x, y, w, h, r, tint, 235); return; }
    if (!x && !y && w == W && h == H && !r) {                                /* the whole screen: worked out once, then copied */
        static u32 *full, ft; static int fa = -1, fs_, fW, fH;
        if (!full || fW != W || fH != H) { kfree(full); full = kmalloc((u32)(W * H * 4)); fW = W; fH = H; fa = -1; }
        if (full) {
            if (fa != a || ft != tint || fs_ != fogn) { for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) full[j * W + i] = mix(tint, fogat(i, j), a); fa = a; ft = tint; fs_ = fogn; }
            memcpy32(bb, full, (size_t)(W * H)); return;
        }
    }
    if (r * 2 > h) r = h / 2;
    for (int j = 0; j < h; j++) {
        int k = j < r ? j : j >= h - r ? h - 1 - j : -1, in16 = 0, Y = y + j; if (Y < cy0 || Y >= cy1) continue;
        if (k >= 0 && r) { int d = 2 * (r - k) - 1; in16 = r * 16 - isqrt((4 * r * r - d * d) * 64); }
        int in = in16 >> 4, f = in16 & 15;
        for (int X = x + in; X < x + w - in; X++) { if (X < cx0 || X >= cx1) continue; u32 c = mix(tint, fogat(X, Y), a); if (f && (X == x + in || X == x + w - in - 1)) c = mix(c, bb[Y * W + X], 255 * (16 - f) / 16); bb[Y * W + X] = c; }
    }
}

/* Wallpapers: 0 Dusk (Tandem), 1 Lagoon (GNOME-ish), 2 Prism (KDE-ish), 3 Meadow (Windows-ish), 4 Slate (Mac-ish) */
/* the desktops' own wallpapers, from number 5: two colours of sky, two for shapes, and what kind of shapes */
static const struct { const char *n; u32 a, b, c, d; int k; } wp[] = {{"Aubergine", 0x2C0A24, 0xB8432E, 0x77216F, 0xE95420, 1}, {"Mint", 0x1E3B2A, 0x7DBB74, 0x4E8F58, 0xBFE3A8, 0}, {"Mouse", 0x1C3550, 0x5E92BE, 0x34618C, 0xA9CBE6, 0}, {"Tide", 0x0E1E3C, 0x3F7CC4, 0x5294E2, 0x8FE0E8, 2}, {"Valley", 0x5B7FA8, 0xF3D9B8, 0x55708F, 0x2C4258, 3}, {"Orbit", 0x07080F, 0x1B2440, 0x2AA1B3, 0x6F5BD6, 5}, {"Neon", 0x0B0B1A, 0x2A1248, 0x33CCFF, 0xC24BFF, 2}, {"Steel", 0x5B5B78, 0x3A3A52, 0x6C6C8C, 0x4B4B66, 4}, {"Motif", 0x4A7F87, 0x4A7F87, 0x5B929A, 0x3D6D75, 4}, {"Crystal", 0x2F66AE, 0x9CC4EE, 0x5F97DA, 0xE3F0FF, 1}};
int wall_count(void) { return 5 + (int)(sizeof wp / sizeof *wp); }
const char *wall_name(int i) { static const char *const f[5] = {"Dusk", "Lagoon", "Prism", "Meadow", "Slate"}; return i < 5 ? f[i] : wp[i - 5].n; }
void wall_colours(int i, u32 *a, u32 *b) { static const u32 f[5][2] = {{0x3A2A5C, 0xF0A070}, {0x0B3D91, 0x62A0EA}, {0x12141A, 0x3DAEE9}, {0x1E5FC8, 0x4E9A2F}, {0x23262E, 0x8A94A6}}; if (i < 5) { *a = f[i][0]; *b = f[i][1]; } else { *a = wp[i - 5].a; *b = wp[i - 5].b; } }
static void wall_more(int i) {
    u32 a = wp[i].a, b = wp[i].b, c = wp[i].c, d = wp[i].d; grad(0, 0, W, H, a, b);
    switch (wp[i].k) {
    case 0: for (int k = 0; k < 5; k++) hill(H * (38 + k * 13) / 100, H / (9 + k), 1 + k % 2, 20 + k * 61, mix(k & 1 ? c : d, b, 210 - k * 34), 0); break;
    case 1: for (int k = 0; k < 7; k++) { int x0 = -H + k * W / 5, th = W / 5 + k * 12; for (int y = 0; y < H; y++) recta(x0 + y * (k % 2 ? 5 : 3) / 4, y, th, 1, k & 1 ? c : d, 18 + k * 7); } break;
    case 2: for (int k = 0; k < 6; k++) { int cx = W * (12 + k * 17) / 100, cy = H * (k & 1 ? 72 : 30) / 100, R = H / (3 + k % 3); for (int r = R; r > 0; r -= 6) circ(cx, cy, r, k & 1 ? c : d, 7); } break;
    case 3: circ(W * 70 / 100, H * 30 / 100, H / 14, 0xFFF3DC, 235); for (int k = 0; k < 4; k++) ridge(H * (52 + k * 13) / 100, H / 9, 2 + k % 2, 40 + k * 77, mix(d, b, 70 + k * 60), mix(c, b, 60 + k * 50)); break;
    case 4: for (int y = 0; y < H; y += 24) for (int x = 0; x < W; x += 24) { int o = (y / 24) % 2 * 12; rect(x + o, y, 11, 11, c); rect(x + o + 2, y + 2, 7, 7, d); } break;
    default: for (int k = 0; k < 260; k++) pxa(wr() % W, wr() % H, 0xFFFFFF, 60 + wr() % 190); for (int r = H / 2; r > H / 5; r -= 5) circ(W * 74 / 100, H * 84 / 100, r, d, 9); circ(W * 74 / 100, H * 84 / 100, H / 5, 0x0C1022, 255); for (int r = H / 6; r > 0; r -= 5) circ(W * 71 / 100, H * 80 / 100, r, c, 9);
    }
}
void wall_render(int n) {
    unclip();
    wseed = 1234 + n;
    if (n >= 5) wall_more(n - 5); else if (n == 0) {
        /* Dusk: a sky of five colours, dithered so it has no stripes, a glowing sun and soft hills in the mist */
        static const u32 sky[6] = {0x0B1026, 0x1C1D46, 0x4B2F62, 0xA5506A, 0xE98A62, 0xF9C98B};
        int hz = H * 74 / 100, sx = W * 68 / 100, sy = H * 60 / 100, sr = H / 13;
        for (int y = 0; y < H; y++) {
            u32 *row = bb + y * W; int p = y < hz ? y * 1280 / hz : 1279, k = p >> 8, f = p & 255; u32 a = sky[k], b = sky[k + 1];
            int ch[3]; for (int q = 0; q < 3; q++) { int u = (int)(a >> (16 - q * 8) & 255), v = (int)(b >> (16 - q * 8) & 255); ch[q] = u * 256 + (v - u) * f; }
            for (int x = 0; x < W; x++) {
                int dx = x - sx, dy = y - sy, d2 = dx * dx + dy * dy, g = 0, R = H * 45 / 100;
                if (d2 < R * R) { g = 256 - (int)((u32)d2 / (u32)(R * R / 256 + 1)); if (g < 0) g = 0; g = g * g / 256; }
                static const u8 B4[16] = {8, 136, 40, 168, 200, 72, 232, 104, 56, 184, 24, 152, 248, 120, 216, 88};
                int n0 = B4[(y & 3) * 4 + (x & 3)];         /* a regular pattern: random grain made screenshots many times bigger */
                u32 c = 0; for (int q = 0; q < 3; q++) { static const int glow[3] = {255, 205, 150}; int v = ch[q] + (glow[q] * 256 - ch[q]) * g / 256 * 5 / 8 + n0; if (v < 0) v = 0; if (v > 65535) v = 65535; c = c << 8 | (u32)(v >> 8); }
                row[x] = c;
            }
        }
        for (int i = 0; i < 190; i++) { int x = wr() % W, y = wr() % (H * 45 / 100), a = 210 - y * 420 / H; if (a > 0) { pxa(x, y, 0xFFFFFF, a); if (i % 9 == 0) { pxa(x + 1, y, 0xFFFFFF, a / 3); pxa(x - 1, y, 0xFFFFFF, a / 3); pxa(x, y + 1, 0xFFFFFF, a / 3); pxa(x, y - 1, 0xFFFFFF, a / 3); } } }
        circ(sx, sy, sr, 0xFFF0D0, 255);
        ridge(H * 66 / 100, H / 13, 2, 40, 0xB9657A, 0xD98A7C); ridge(H * 73 / 100, H / 12, 3, 120, 0x7E4468, 0xA35C73);
        ridge(H * 82 / 100, H / 13, 2, 200, 0x4A2A53, 0x6C3C62); ridge(H * 92 / 100, H / 14, 1, 10, 0x1D142D, 0x2C1C3B);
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
    blur_wall();
}
void wall_blit(void) { memcpy32(bb, wallbuf, W * H); }
