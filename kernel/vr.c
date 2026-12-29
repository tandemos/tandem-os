/* Tandem OS - TandemVR: the open windows as big screens in a room, drawn twice, once for each eye, and bent the way the lenses of a simple headset
 * (Cardboard, or one that works as a second display) bend it back. Look with the mouse or the arrows. There are no drivers for headsets with their own sensors. */
#include "os.h"
double km_sin(double), km_cos(double);
#define TW 1024
#define TH 768
#define NS 3
typedef struct { u32 *px; int w, h, id; } Tex; static Tex tx[NS]; static u32 *cl; static int on, flat, typing, lastx, lasty, wid, turnp; static float yaw, pitch, posx, posz, ipd = .032f; static int gaze = -1, gx, gy; static u64 moved;
static struct { float cy, sy, cp, sp; } R; static const float ang[NS] = {0, -.95f, .95f};
static float sqf(float v) { float r = v > 0 ? v : 0, g = r > 1 ? r : 1; for (int i = 0; i < 12; i++) g = .5f * (g + r / g); return v > 0 ? g : 0; }
static u32 mixc(u32 a, u32 b, int t) { u32 r = 0; for (int s = 0; s < 24; s += 8) { int p = a >> s & 255, q = b >> s & 255; r |= (u32)(p + (q - p) * t / 256) << s; } return r; }

static int cast_(float ox, float oz, float dx, float dy, float dz, float *u, float *v, float *far_) {      /* which screen does this look hit, and where: 0..1 */
    int best = -1; for (int i = 0; i < NS; i++) {
        if (!tx[i].id) continue; float s = (float)km_sin(ang[i]), c = (float)km_cos(ang[i]), nx = s, nz = c, den = dx * nx + dz * nz; if (den < .01f) continue; float t = (3.1f - ox * nx - oz * nz) / den; if (t <= 0 || (best >= 0 && t >= *far_)) continue;
        float hx = ox + dx * t, hy = dy * t, hz = oz + dz * t, a = hx * c - hz * s, hw = 1.35f, hh = hw * (float)tx[i].h / (float)tx[i].w, m = .03f; if (a < -hw - m || a > hw + m || hy < -hh - m || hy > hh + m) continue;
        *u = (a + hw) / (2 * hw); *v = (hh - hy) / (2 * hh); *far_ = t; best = i;
    } return best;
}
static struct { float s[NS], c[NS], hh[NS]; } P;
static u32 scene(float ox, float oz, float dx, float dy, float dz) {
    float bt = 1e9f, u = 0, v = 0; int b = -1; for (int i = 0; i < NS; i++) { if (!tx[i].id) continue; float den = dx * P.s[i] + dz * P.c[i]; if (den < .01f) continue; float t = (3.1f - ox * P.s[i] - oz * P.c[i]) / den; if (t <= 0 || t >= bt) continue; float a = (ox + dx * t) * P.c[i] - (oz + dz * t) * P.s[i], y = dy * t; if (a < -1.38f || a > 1.38f || y < -P.hh[i] - .03f || y > P.hh[i] + .03f) continue; bt = t; b = i; u = (a + 1.35f) / 2.7f; v = (P.hh[i] - y) / (2 * P.hh[i]); }
    if (dz * R.cy + dx * R.sy > .1f || 1) {                                      /* Clawd stands on the floor, always turned to you */
        float cx = 1.05f, cz = 1.7f, ex = cx - ox, ez = cz - oz, l = ex * dx + ez * dz, q = dx * dx + dz * dz; if (l > 0 && q > 0) { float t = (ex * ex + ez * ez) / l; if (t < bt) { float hx = dx * t - ex, hz = dz * t - ez, a = (hx * ez - hz * ex) / sqf(ex * ex + ez * ez), y = dy * t + 1.5f; if (a > -.3f && a < .3f && y > 0 && y < .4f) { u32 c = cl[(int)((.4f - y) * 160) * 96 + (int)((a + .3f) * 160)]; if (c != 0xFF00FF) return c; } } } }
    if (b >= 0) { if (u < 0 || v < 0 || u >= 1 || v >= 1) return b == gaze ? typing ? 0x4CC38A : 0xD97757 : 0x2A2338; Tex *t = &tx[b]; int x = (int)(u * (float)t->w * 256) - 128, y = (int)(v * (float)t->h * 256) - 128; if (x < 0) x = 0; if (y < 0) y = 0; int X = x >> 8, Y = y >> 8, X1 = X + 1 < t->w ? X + 1 : X, Y1 = Y + 1 < t->h ? Y + 1 : Y; const u32 *a = t->px + Y * t->w, *c = t->px + Y1 * t->w; if (bt > 1.9f) return ((a[X] >> 2) & 0x3F3F3F) + ((a[X1] >> 2) & 0x3F3F3F) + ((c[X] >> 2) & 0x3F3F3F) + ((c[X1] >> 2) & 0x3F3F3F); return mixc(mixc(a[X], a[X1], x & 255), mixc(c[X], c[X1], x & 255), y & 255); }
    if (dy < -.02f) { float t = -1.5f / dy, x = ox + dx * t, z = oz + dz * t; int cx = (int)(x + 1000), cz = (int)(z + 1000), f = (int)(t * 14); if (f > 255) f = 255; float fx = x + 1000 - (float)cx, fz = z + 1000 - (float)cz; u32 c = fx < .03f || fz < .03f ? 0x8A5A6A : (cx + cz) & 1 ? 0x3A2A44 : 0x33253C; return mixc(c, 0xE0805A, f); }
    int e = (int)(dy * 420); if (e > 255) e = 255; if (e < 0) e = 0; u32 s = e < 90 ? mixc(0xE8895C, 0xA0506E, e * 256 / 90) : mixc(0xA0506E, 0x141126, (e - 90) * 256 / 165);
    if (e > 120) { int a = (int)(dx * 190 + 400), c = (int)(dy * 190), d = (int)(dz * 190 + 400); u32 h = (u32)(a * 73856093) ^ (u32)(c * 19349663) ^ (u32)(d * 83492791); h ^= h >> 13; h *= 0x5bd1e995; if ((h >> 7) % 900 == 0) s = 0xFFF4E0; } return s;
}
typedef struct { int eyes, hw, st; } Pass;
static void band(void *a, int i) {
    Pass *p = a; int y0 = i * 16, y1 = y0 + 16; if (y1 > H) y1 = H; float half = (float)(p->hw < H ? p->hw : H) / 2;
    for (int y = y0; y < y1; y += p->st) for (int e = 0; e < p->eyes; e++) { float off = p->eyes == 1 ? 0 : e ? ipd : -ipd, ox = posx + off * R.cy, oz = posz - off * R.sy, v = ((float)H / 2 - (float)y) / half; u32 *d = bb + y * W + e * p->hw;
        for (int x = 0; x < p->hw; x += p->st) { float u = ((float)x - (float)p->hw / 2) / half, r2 = u * u + v * v; u32 c = 0; if (p->eyes == 1 || r2 < 1.7f) { float k = p->eyes == 1 ? .85f : .82f * (1 + .22f * r2 + .1f * r2 * r2), a = u * k, b = v * k, y1_ = b * R.cp + R.sp, z1 = R.cp - b * R.sp, dx = a * R.cy + z1 * R.sy, dz = z1 * R.cy - a * R.sy; c = scene(ox, oz, dx, y1_, dz); if (p->eyes == 2 && r2 > 1.35f) c = mixc(c, 0, (int)((r2 - 1.35f) * 731)); }
            for (int q = 0; q < p->st && y + q < H; q++) for (int g = 0; g < p->st && x + g < p->hw; g++) d[q * W + x + g] = c; } }
}
int vr_on(void) { return on; }
static void grab(void) {                                                      /* the windows, drawn where the picture goes later, and kept */
    static int turn; int ids[NS], n = 0; for (int k = 0; k < MAXW && n < NS; k++) { Win *w = 0; for (int i = 0; i < MAXW; i++) { if (!wins[i].used || wins[i].min || wins[i].id == wid) continue; int had = 0; for (int j = 0; j < n; j++) had |= ids[j] == wins[i].id; if (!had && (!w || (wins[i].id == tx[0].id) || (w->id != tx[0].id && wins[i].born > w->born))) w = &wins[i]; } if (!w) break; ids[n++] = w->id; }
    int fresh = 0; for (int i = 0; i < NS; i++) { int id = i < n ? ids[i] : 0; if (tx[i].id != id) { tx[i].id = id; tx[i].w = tx[i].h = 0; fresh = 1; } }
    for (int i = 0; i < NS; i++) { if (!tx[i].id || (!fresh && i != gaze && i != turn % NS)) continue; Win *w = win_get(tx[i].id); if (!w) { tx[i].id = 0; continue; } int cw = w->w - 2, ch = w->h - 32; if (cw > TW) cw = TW; if (ch > TH) ch = TH; if (cw > W) cw = W; if (ch > H) ch = H; if (cw < 8 || ch < 8) { tx[i].id = 0; continue; }
        int ox = w->x, oy = w->y; w->x = -1; w->y = -31; clip(0, 0, cw, ch); rect(0, 0, cw, ch, 0xFAF7F2); if (apps[w->app].draw) apps[w->app].draw(w, 0, 0, cw, ch); unclip(); w->x = ox; w->y = oy; tx[i].w = cw; tx[i].h = ch; for (int y = 0; y < ch; y++) memcpy32(tx[i].px + y * cw, bb + y * W, (size_t)cw); } turn++;
}
void vr_draw(void) {
    grab(); rect(0, 0, 100, 70, 0xFF00FF); draw_clawd(8, 6, 6, ticks / 25 & 1, ticks % 400 < 12, 0); for (int y = 0; y < 64; y++) memcpy32(cl + y * 96, bb + y * W, 96);
    int dx = mx - lastx, dy = my - lasty; if (dx || dy) { yaw += (float)dx * .0032f; pitch -= (float)dy * .0032f; moved = plat_ns(); } if (mx < 80 || my < 80 || mx > W - 80 || my > H - 80) { mx = W / 2; my = H / 2; } lastx = mx; lasty = my; if (pitch > 1.3f) pitch = 1.3f; if (pitch < -1.3f) pitch = -1.3f;
    R.cy = (float)km_cos(yaw); R.sy = (float)km_sin(yaw); R.cp = (float)km_cos(pitch); R.sp = (float)km_sin(pitch); for (int i = 0; i < NS; i++) { P.s[i] = (float)km_sin(ang[i]); P.c[i] = (float)km_cos(ang[i]); P.hh[i] = tx[i].id ? 1.35f * (float)tx[i].h / (float)tx[i].w : 0; }
    float u = 0, v = 0, t = 0; int g = cast_(posx, posz, R.cp * R.sy, R.sp, R.cp * R.cy, &u, &v, &t); if (g != gaze) typing = 0; gaze = g; if (g >= 0) { gx = (int)(u * (float)tx[g].w); gy = (int)(v * (float)tx[g].h); if (gx >= 0 && gy >= 0 && gx < tx[g].w && gy < tx[g].h) for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++) if (x * x + y * y < 12 && gx + x >= 0 && gy + y >= 0 && gx + x < tx[g].w && gy + y < tx[g].h) tx[g].px[(gy + y) * tx[g].w + gx + x] = x * x + y * y < 6 ? 0xD97757 : 0xFFFFFF; }
    static int st = 1; u64 t0 = plat_ns(); Pass p = {flat ? 1 : 2, flat ? W : W / 2, st}; p.hw &= ~1; spread((H + 15) / 16, band, &p); t0 = plat_ns() - t0; if (st == 1 && t0 > 45000000) st = 2; else if (st == 2 && t0 < 8000000) st = 1;       /* sharp, as long as it stays smooth */
    if (ticks < (u32)turnp) { for (int e = 0; e < p.eyes; e++) { int cx = p.hw * e + p.hw / 2, y = H * 3 / 4; rrect(cx - 170, y - 12, 340, 66, 14, 0x1D1828); textc(cx, y, gaze >= 0 && typing ? "Typing here. Esc stops." : "Look: mouse, arrows. Move: WASD", 0xFFFFFF); textc(cx, y + 18, "Click or Enter: press. T: type into it", 0xD9D2E2); textc(cx, y + 36, "F: one picture. - +: eyes. Esc: leave", 0xD9D2E2); } }
}
static void leave(void) { on = 0; for (int i = 0; i < NS; i++) { kfree(tx[i].px); tx[i].px = 0; tx[i].id = 0; } kfree(cl); cl = 0; mx = W / 2; my = H / 2; redraw = 1; }
void vr_click(int down) { if (gaze < 0 || !tx[gaze].id) return; Win *w = win_get(tx[gaze].id); if (!w || !down) return; win_focus(w); if (apps[w->app].click) apps[w->app].click(w, gx, gy); }
void vr_key(int k) {
    if (k == 27) { if (typing) typing = 0; else leave(); return; } if (typing && gaze >= 0) { Win *w = win_get(tx[gaze].id); if (w && apps[w->app].onkey) apps[w->app].onkey(w, k); return; }
    float s = .18f; if (k == K_LEFT) yaw -= .09f; if (k == K_RIGHT) yaw += .09f; if (k == K_UP) pitch += .07f; if (k == K_DOWN) pitch -= .07f; if (k == 'w') posx += R.sy * s, posz += R.cy * s; if (k == 's') posx -= R.sy * s, posz -= R.cy * s; if (k == 'a') posx -= R.cy * s, posz += R.sy * s; if (k == 'd') posx += R.cy * s, posz -= R.sy * s; if (posx * posx + posz * posz > 5) posx *= .9f, posz *= .9f;
    if (k == '\n' || k == ' ') vr_click(1); if (k == 't') { typing = gaze >= 0; turnp = (int)ticks + 200; } if (k == 'f') flat = !flat; if (k == '-' && ipd > .01f) ipd -= .002f; if ((k == '+' || k == '=') && ipd < .06f) ipd += .002f; if (k == 'h') turnp = (int)ticks + 800;
}
int vr_tick(void) { if (wid && win_get(wid) && on) { int i = wid; wid = 0; win_close_id(i); } if (!on) return 0; redraw = 1; return 1; }
static void v_open(Win *w, const char *a) {
    (void)a; for (int i = 0; i < NS; i++) if (!tx[i].px) tx[i].px = kmalloc(TW * TH * 4); if (!cl) cl = kmalloc(96 * 64 * 4); if (!tx[0].px || !tx[1].px || !tx[2].px || !cl) { toast("TandemVR", "Not enough memory"); return; }
    int n = 0; for (int i = 0; i < MAXW; i++) n += wins[i].used && !wins[i].min && &wins[i] != w; if (!n) win_open(app_find("about"), 0); wid = w->id; on = 1; typing = 0; yaw = pitch = posx = posz = 0; mx = lastx = W / 2; my = lasty = H / 2; turnp = (int)ticks + 900;
}
void vr_register(void) { static const App a = {"vr", "TandemVR", 0x6C3FC5, 300, 160, v_open, 0, 0, 0, 0, 0, 0, 0}; if (napps < APP_FOREIGN) apps[napps++] = a; }
