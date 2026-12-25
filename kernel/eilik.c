/* Tandem OS - Eilik Playroom: faces and moves for an Eilik desk robot. Our Mac app (github.com/jdj212223-ctrl/eilik-playroom), written again for Tandem.
 * What the robot understands comes from eiliksdk.com/protocol (found out by its community, unofficial). */
#include "os.h"
double km_sin(double), km_cos(double);
#define TAU 6.283185307179586
typedef struct { const char *name; u8 kind, eyes, mouth, extra, move; float size, speed, big; char text[32]; u8 px[1024]; } Mood;      /* kind 0 a face, 1 words, 2 your own drawing */

/* ---------------------------------------------------------------- the robot's screen, 128 x 64 points, drawn three times finer */
#define SX 384
#define SY 192
static u8 cv[SY][SX]; static double tx_, ty_, sx_, sy_; static u8 ink_; static double pt[260][2]; static int np;
static void P(double x, double y) { if (np < 260) { pt[np][0] = (x * sx_ + tx_) * 3; pt[np][1] = (y * sy_ + ty_) * 3; np++; } }
static void fill_(void) {
    double lo = 1e9, hi = -1e9; for (int i = 0; i < np; i++) { if (pt[i][1] < lo) lo = pt[i][1]; if (pt[i][1] > hi) hi = pt[i][1]; } int a = lo < 0 ? 0 : (int)lo, b = hi >= SY ? SY - 1 : (int)hi;
    for (int y = a; y <= b && np > 2; y++) { double xs[64], Y = y + .5; int n = 0; for (int i = 0; i < np; i++) { double *p = pt[i], *q = pt[(i + 1) % np]; if ((p[1] <= Y) != (q[1] <= Y) && n < 64) { double x = p[0] + (Y - p[1]) * (q[0] - p[0]) / (q[1] - p[1]); int k = n++; while (k && xs[k - 1] > x) { xs[k] = xs[k - 1]; k--; } xs[k] = x; } } for (int i = 0; i + 1 < n; i += 2) { int l = (int)(xs[i] + .5), r = (int)(xs[i + 1] + .5); if (l < 0) l = 0; if (r > SX) r = SX; for (; l < r; l++) cv[y][l] = ink_; } }
    np = 0;
}
static void oval(double x, double y, double a, double b) { for (int i = 0; i < 40; i++) P(x + a * km_cos(i * TAU / 40), y + b * km_sin(i * TAU / 40)); fill_(); }
static void rr(double x, double y, double w, double h, double r) { if (r > w / 2) r = w / 2; if (r > h / 2) r = h / 2; double cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + h - r, y + h - r, y + r, y + r}; for (int c = 0; c < 4; c++) for (int i = 0; i <= 8; i++) { double a = (c + i / 8.0) * TAU / 4; P(cx[c] + r * km_cos(a), cy[c] + r * km_sin(a)); } fill_(); }
static void seg(double x0, double y0, double x1, double y1, double w) { double dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy; if (l > 1e-6) { double r = l, g = l > 1 ? l : 1; for (int i = 0; i < 20; i++) g = (g + r / g) / 2; dx = dx / g * w / 2; dy = dy / g * w / 2; P(x0 - dy, y0 + dx); P(x1 - dy, y1 + dx); P(x1 + dy, y1 - dx); P(x0 + dy, y0 - dx); fill_(); } oval(x0, y0, w / 2, w / 2); oval(x1, y1, w / 2, w / 2); }
static void arc(double x, double y, double a, double b, double f, double t, double w) { double px_ = 0, py = 0; for (int i = 0; i <= 14; i++) { double v = (f + (t - f) * i / 14) * TAU / 2, X = x + a * km_cos(v), Y = y + b * km_sin(v); if (i) seg(px_, py, X, Y, w); px_ = X; py = Y; } }
static void bez(double x0, double y0, double x1, double y1, double x2, double y2, double x3, double y3) { for (int i = 0; i < 16; i++) { double t = i / 16.0, u = 1 - t; P(u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3, u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3); } }
static const char *const en[] = {"Classic", "Big", "Happy", "Love", "Star", "Angry", "Sad", "Sleepy", "Wink", "Dizzy", "Scared", "Robot", "Cat"}, *const mn[] = {"None", "Smile", "Laugh", "Frown", "Ooh", "Wobbly", "Flat", "Cat", "Tongue"}, *const xn[] = {"None", "Blush", "Glasses", "Mustache", "Whiskers", "Tear", "Zzz", "Brows"}, *const vn[] = {"Still", "Breathe", "Wave", "Dance", "Cheer", "No no", "Look round", "March", "Hug", "Shy", "Wiggle", "Panic"};
static void eye(int k, int s) {
    switch (k) {
    case 0: rr(-9, -13, 18, 26, 9); break; case 1: oval(0, 0, 14, 14); ink_ = 0; oval(4, -5, 4, 4); break; case 2: arc(0, 6, 11, 11, 1.08, 1.92, 6); break;
    case 3: bez(0, 13, -22, -2, -11, -18, 0, -7); bez(0, -7, 11, -18, 22, -2, 0, 13); fill_(); break; case 4: for (int i = 0; i < 10; i++) { double r = i & 1 ? 6 : 15, a = i * TAU / 10 - TAU / 4; P(r * km_cos(a), r * km_sin(a)); } fill_(); break;
    case 5: case 6: { int q = k == 5 ? s : -s; rr(-11, -12, 22, 24, 9); ink_ = 0; P(-16 * q, 0); P(-16 * q, -18); P(16 * q, -18); P(16 * q, -14); fill_(); break; } case 7: arc(0, -4, 11, 11, .12, .88, 5); break;
    case 8: if (s < 0) rr(-9, -13, 18, 26, 9); else seg(-10, 0, 10, 0, 5); break; case 9: seg(-9, -9, 9, 9, 4); seg(9, -9, -9, 9, 4); break; case 10: oval(0, 0, 14, 14); ink_ = 0; oval(0, 0, 11.5, 11.5); ink_ = 1; oval(0, 1, 3.4, 3.4); break;
    case 11: rr(-12, -9, 24, 18, 2); break; case 12: oval(0, 0, 14, 12); ink_ = 0; oval(0, 0, 3, 10); break;
    } ink_ = 1;
}
static void mouth(int k) {
    switch (k) { case 1: arc(0, -5, 9, 9, .15, .85, 3); break; case 2: for (int i = 0; i <= 20; i++) P(9 * km_cos(i * TAU / 40), -3 + 9 * km_sin(i * TAU / 40)); fill_(); break; case 3: arc(0, 9, 8, 8, 1.18, 1.82, 3); break; case 4: arc(0, 1, 4, 5, 0, 2, 3); break;
    case 5: { double ly = 1; for (int x = -14; x <= 14; x++) { double y = 1 + km_sin(x * .9) * 3; if (x > -14) seg(x - 1, ly, x, y, 3); ly = y; } break; } case 6: seg(-7, 1, 7, 1, 3); break; case 7: arc(-5, -1, 5, 5, 0, 1, 2.5); arc(5, -1, 5, 5, 0, 1, 2.5); break; case 8: seg(-10, -2, 10, -2, 3); rr(0, -1, 8, 9, 4); break; }
}
static void extra(int k, double t) {
    int gap = 30; switch (k) { case 1: for (int s = -1; s < 2; s += 2) for (int i = 0; i < 3; i++) { double x = 64 + s * 52 + (i - 1) * 5; seg(x + 1, 42, x - 2, 47, 2); } break;
    case 2: for (int s = -1; s < 2; s += 2) { double x = 64 + s * gap - 17; for (int c = 0; c < 4; c++) { double cx = c == 0 || c == 3 ? x + 24 : x + 10, cy = c < 2 ? 36 : 20; arc(cx, cy, 10, 10, c * .5, c * .5 + .5, 2); } seg(x + 10, 10, x + 24, 10, 2); seg(x + 10, 46, x + 24, 46, 2); seg(x, 20, x, 36, 2); seg(x + 34, 20, x + 34, 36, 2); } seg(64 - gap + 17, 24, 64 + gap - 17, 24, 2); break;
    case 3: for (int s = -1; s < 2; s += 2) { bez(64, 45, 64 + s * 8, 40, 64 + s * 16, 44, 64 + s * 24, 41); bez(64 + s * 24, 41, 64 + s * 20, 54, 64 + s * 6, 54, 64, 48); fill_(); } break; case 4: for (int s = -1; s < 2; s += 2) for (int i = -1; i < 2; i++) seg(64 + s * 44, 46 + i * 4, 64 + s * 61, 46 + i * 8, 2); break;
    case 5: { double y = 46 + (t * 14 - 16 * (int)(t * 14 / 16)), x = 64 + gap; bez(x, y - 6, x + 5, y + 1, x + 5, y + 5, x, y + 5); bez(x, y + 5, x - 5, y + 5, x - 5, y + 1, x, y - 6); fill_(); break; } case 6: { double q = t * 1.2 - 4 * (int)(t * .3); for (int i = 0; i < 3; i++) if (q > i) { double x = 94 + i * 10, y = 13 - i * 4, z = 6 + i * 2; seg(x, y, x + z, y, 1.6); seg(x + z, y, x, y + z, 1.6); seg(x, y + z, x + z, y + z, 1.6); } break; }
    case 7: for (int s = -1; s < 2; s += 2) seg(64 + s * (gap - 10), 9, 64 + s * (gap + 8), 5, 4); break; }
}
static void face(const Mood *m, double t, u8 *fb) {
    memset(fb, 0, 1024); if (m->kind == 2) { memcpy(fb, m->px, 1024); return; }
    if (m->kind == 1) { int n = slen(m->text), sc = n * 16 <= 120 ? n * 24 <= 124 ? 3 : 2 : 2, w = n * 8 * sc, x0 = w <= 126 ? (128 - w) / 2 : 128 - (int)(t * 45) % (w + 128), y0 = 32 - 8 * sc; for (int i = 0; i < n; i++) for (int y = 0; y < 16; y++) for (int x = 0; x < 8; x++) if (FONT[(u8)m->text[i] * 16 + y] >> (7 - x) & 1) for (int k = 0; k < sc * sc; k++) { int X = x0 + (i * 8 + x) * sc + k % sc, Y = y0 + y * sc + k / sc; if (X >= 0 && X < 128 && Y >= 0 && Y < 64) fb[(Y >> 3) * 128 + X] |= (u8)(1 << (Y & 7)); } return; }
    memset(cv, 0, sizeof cv); np = 0; ink_ = 1; double blink = 1, lx = 0, ly = 0; { double b = t - 3.7 * (int)(t / 3.7); if (b < .22) { double d = b - .11; if (d < 0) d = -d; blink = d / .11 < .08 ? .08 : d / .11; } static const i8 LX[7] = {0, 0, 5, 0, -5, 0, 3}, LY[7] = {0, 0, 0, -2, 0, 0, 2}; int k = (int)(t / 2.3) % 7; lx = LX[k]; ly = LY[k]; }
    for (int s = -1; s < 2; s += 2) { tx_ = 64 + s * 30 + lx; ty_ = (m->mouth ? 27 : 32) + ly; sx_ = m->size; sy_ = m->size * blink; eye(m->eyes, s); }
    sx_ = sy_ = 1; tx_ = 64 + lx * .6; ty_ = m->extra == 3 ? 58 : 51; mouth(m->mouth); tx_ = ty_ = 0; extra(m->extra, t);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) { int c = 0; for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) c += cv[y * 3 + j][x * 3 + i]; if (c > 4) fb[(y >> 3) * 128 + x] |= (u8)(1 << (y & 7)); }
}
static double S_(double t, double hz) { return km_sin(t * TAU * hz); }
static void motion(int k, double t, double *o) {                              /* arm on the left, arm on the right, body, head: -1 to 1, arms up is 1 */
    double z[4] = {0, 0, 0, 0}; switch (k) { case 1: z[0] = z[1] = S_(t, .25) * .18; z[2] = S_(t, .12) * .15; z[3] = S_(t, .09) * .2; break; case 2: z[0] = -.2; z[1] = .7 + S_(t, 1.3) * .3; z[2] = .1; z[3] = .25 + S_(t, .4) * .1; break; case 3: z[0] = S_(t, 1); z[1] = -z[0]; z[2] = S_(t, .5) * .9; z[3] = -S_(t, .5) * .8; break;
    case 4: z[0] = z[1] = .65 + S_(t, 1.6) * .35; z[2] = z[3] = S_(t, .8) * .3; break; case 5: z[0] = z[1] = -.2; z[3] = S_(t, 1.1) * .9; break; case 6: z[2] = S_(t, .18) * .6; z[3] = S_(t, .18); break; case 7: z[0] = S_(t, 1.2) * .8; z[1] = -z[0]; z[2] = S_(t, 1.2) * .25; break;
    case 8: z[0] = z[1] = .45 + S_(t, .35) * .35; z[2] = S_(t, .18) * .3; z[3] = .2; break; case 9: z[0] = z[1] = -.5; z[2] = .5 + S_(t, .3) * .2; z[3] = -.8 + S_(t, .4) * .12; break; case 10: z[0] = z[1] = S_(t, 1.4) * .3; z[2] = S_(t, 1.4) * .8; z[3] = -S_(t, 1.4) * .4; break; case 11: z[0] = .7 + S_(t, 2.6) * .3; z[1] = .7 - S_(t, 2.6) * .3; z[2] = S_(t, 1.7) * .6; z[3] = -S_(t, 2.1) * .7; break; }
    for (int i = 0; i < 4; i++) o[i] = z[i] < -1 ? -1 : z[i] > 1 ? 1 : z[i];
}

/* ---------------------------------------------------------------- the cable. These are ALL the commands Tandem can send: others in Eilik's list write its
 * firmware or erase its memory card, and one of them once left a real Eilik stuck in update mode. They must never be added here. */
enum { PING = 0x01, READM = 0xA1, WRITEM = 0xA2, SHOW = 0xA4, LETGO = 0xA6 };
enum { OFF, ASKING, ON, LEAVING };
static const int lim[4][2] = {{1150, 1850}, {1150, 1850}, {1350, 1650}, {1300, 1700}};      /* the true limits are unknown, so these are careful */
static int link, wait_, misses, motors, cur[4], home, rn, phase_; static u64 sent_, lastm, lasth, lastshow; static u8 rx[2400], want[1024]; static int goal[4]; static char note[170]; static u32 frames;
static u8 sum(const u8 *p, int n) { u32 s = 0; while (n--) s += *p++; return (u8)(255 - (s & 255)); }
static void say(const char *s) { scpy(note, s, sizeof note); redraw = 1; }
static void cutoff(const char *s) { usbser_close(); link = OFF; wait_ = 0; say(s); }
static int ask(int cmd, const u8 *d, int n) { static u8 b[1100]; b[0] = b[1] = b[2] = 0xAA; b[3] = (u8)(n + 4); b[4] = (u8)((n + 4) >> 8); b[5] = (u8)cmd; if (n) memcpy(b + 6, d, (size_t)n); b[6 + n] = sum(b + 3, n + 3); rn = 0; if (!usbser_write(b, n + 7)) { cutoff("Eilik was unplugged."); return 0; } wait_ = cmd; sent_ = plat_ns(); return 1; }
static void moveto(const int *g) { u8 d[13] = {4}; int same = 1; for (int i = 0; i < 4; i++) { int t = g[i] < lim[i][0] ? lim[i][0] : g[i] > lim[i][1] ? lim[i][1] : g[i], v = t - cur[i]; if (v > 260) v = 260; if (v < -260) v = -260; if (v) same = 0; goal[i] = cur[i] + v; d[1 + i * 3] = (u8)(i + 1); d[2 + i * 3] = (u8)goal[i]; d[3 + i * 3] = (u8)(goal[i] >> 8); } u64 n = plat_ns(); if (same) { if (n - lasth > 300000000) { lasth = n; ask(READM, 0, 0); } return; } lastm = n; ask(WRITEM, d, 13); }
static u32 l4(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static const char *stuck(const u8 *p, int n) {                                /* why this Eilik can't be used now, from its own answer; 0: all is well */
    if (n < 25) return "Eilik gave an answer Tandem doesn't understand. Switch it off and on, then try again."; if (l4(p + 12) != 0x1925B) return "This is a different robot model. This app only works with Eilik."; int s = p[24];
    if (l4(p + 20)) return s >= 2 && s <= 4 ? "Eilik is in update mode and still checking its memory card. Wait a minute, then try again." : s == 5 ? "Eilik is stuck in update mode and reports a problem with its memory card. Ask EnergizeLab support." : "Eilik is stuck in update mode. Run a normal online update in the EnergizeLab app on a phone or PC.";
    return s >= 6 && s <= 8 ? "Eilik is still checking its memory card. Wait a minute, then try again." : s == 9 ? "Eilik reports a problem with its memory card. See what the EnergizeLab app says." : 0;
}
static void heard(int c, const u8 *p, int n) {
    wait_ = 0; misses = 0;
    if (c == PING && link == ASKING) { const char *e = stuck(p, n); if (e) { cutoff(e); return; } phase_ = 1; ask(READM, 0, 0); return; }
    if (c == READM && n >= 13) { int v[4] = {0, 0, 0, 0}, ok = 1; for (int i = 0; i < 4; i++) { int id = p[1 + i * 3]; if (id >= 1 && id <= 4) v[id - 1] = p[2 + i * 3] | p[3 + i * 3] << 8; } for (int i = 0; i < 4; i++) ok &= v[i] > 0;
        if (link == ASKING) { motors = ok; if (ok) memcpy(cur, v, sizeof cur); link = ON; frames = 0; say(ok ? "Connected. He does what you see here." : "The face works, but the motors don't answer. Switch Eilik off and on with its power switch, then connect again."); }
        else if (ok) for (int i = 0; i < 4; i++) { int d = v[i] - cur[i]; if (d > 100 || d < -100) { memcpy(cur, v, sizeof cur); break; } } }
    else if (c == WRITEM) memcpy(cur, goal, sizeof cur); else if (c == SHOW) frames++; else if (c == LETGO && link == LEAVING) cutoff("Eilik is himself again.");
}
static void cable(void) {                                                     /* one command at a time: overlapping ones crash the robot */
    if (link == OFF) return;
    if (wait_) {
        for (int k = 0; k < 40 && wait_; k++) { int n = usbser_read(rx + rn, (int)sizeof rx - rn); if (n < 0) { cutoff("Eilik was unplugged."); return; } if (!n) break; rn += n; if (rn > 2300) rn = 0;
            while (rn >= 7) { int len = rx[3] | rx[4] << 8; if (rx[0] != 0xAA || rx[1] != 0xAA || rx[2] != 0xAA || len < 4 || len > 2100) { memmove(rx, rx + 1, (size_t)--rn); continue; } if (rn < len + 3) break; if (sum(rx + 3, len - 1) != rx[len + 2]) { memmove(rx, rx + 1, (size_t)--rn); continue; } static u8 f[2200]; int c = rx[5], n2 = len - 4; memcpy(f, rx + 6, (size_t)n2); rn -= len + 3; memmove(rx, rx + len + 3, (size_t)rn); if (c == wait_) { heard(c, f, n2); return; } } }
        if (wait_ && plat_ns() - sent_ > 600000000ull) { wait_ = 0; if (link == ASKING) { cutoff("That USB device didn't answer like Eilik. Is he switched on?"); return; } if (++misses >= 3) cutoff("Eilik stopped answering. Press Connect, and Tandem will find out why."); }
        return;
    }
    if (link == ASKING) return; u64 n = plat_ns();
    if (link == LEAVING) { static const int mid[4] = {1500, 1500, 1500, 1500}; if (n - lastm < 110000000) return; if (motors && home-- > 0 && memcmp(cur, mid, sizeof mid)) { moveto(mid); return; } u8 z = 0; ask(LETGO, &z, 1); return; }
    phase_ = !phase_; if (phase_ && motors && n - lastm >= 100000000) { int g[4]; memcpy(g, goal + 0, sizeof g); extern int eilik_goal[4]; memcpy(g, eilik_goal, sizeof g); moveto(g); if (wait_) return; } if (n - lastshow < 40000000) return; lastshow = n; ask(SHOW, want, 1024);
}
int eilik_goal[4] = {1500, 1500, 1500, 1500};

/* ---------------------------------------------------------------- the app */
#define NM 8
static Mood mood[NM + 1] = {{"Hello", 0, 0, 1, 0, 2, 1, 1, .8f}, {"Party", 0, 4, 2, 0, 3, 1, 1.2f, 1}, {"In love", 0, 3, 1, 1, 8, 1, 1, .8f}, {"Grumpy", 0, 5, 3, 0, 5, 1, 1, .8f}, {"Professor", 0, 0, 6, 2, 6, .8f, 1, .8f}, {"Scared", 0, 10, 5, 0, 11, 1, 1, .8f}, {"Kitty", 0, 12, 7, 4, 10, 1, .7f, .8f}, {"Nap time", 0, 7, 0, 6, 1, 1, .6f, .8f}};
static Mood now_; static int open_, tab, picked; static double pose[4], ph; static u8 fb[1024]; static u64 last;
static void turn(const u8 *a, u8 *o) { memset(o, 0, 1024); for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) if (a[(y >> 3) * 128 + x] >> (y & 7) & 1) { int X = 127 - x, Y = 63 - y; o[(Y >> 3) * 128 + X] |= (u8)(1 << (Y & 7)); } }      /* his screen is built in upside down */
static void tick_(Proc *p) {
    Win *w = win_get(p->win); u64 n = plat_ns(); cable(); if (!w || n - last < 40000000) return; double dt = (n - last) / 1e9; if (dt > .2) dt = .2; last = n; ph += dt * now_.speed; double g[4]; motion(now_.move, ph, g);
    for (int i = 0; i < 4; i++) { double d = g[i] * now_.big - pose[i], m = 6 * dt; pose[i] += d > m ? m : d < -m ? -m : d; } face(&now_, n / 1e9, fb); turn(fb, want);
    eilik_goal[0] = (int)(1500 - 330 * pose[0]); eilik_goal[1] = (int)(1500 + 330 * pose[1]); eilik_goal[2] = (int)(1500 + 140 * pose[2]); eilik_goal[3] = (int)(1500 + 190 * pose[3]); if (!w->min) redraw = 1;
}
static void el_open(Win *w, const char *a) { (void)a; if (!open_++) now_ = mood[0]; last = plat_ns(); Proc *p = proc_get(w->pid); if (p) { p->tick = tick_; p->state = 0; } if (link == OFF) say(usbser_find(0x28E9018A) ? "An Eilik is plugged in. Press Connect." : "Plug Eilik in with USB and switch him on, or play with the one on the screen."); }
static void leave(void) { if (link == ON) { link = LEAVING; home = 5; wait_ = wait_; say("Eilik goes back to being himself..."); } }
static void el_close(Win *w) { (void)w; if (open_ && --open_) return; if (link == ON) { link = LEAVING; home = 5; } for (u64 t = plat_ns(); link == LEAVING && plat_ns() - t < 2500000000ull;) { cable(); plat_poll(); } if (link != OFF) { usbser_close(); link = OFF; } }
static void poly4(int cx, int cy, double a, double x, double y, double w, double h, double k, u32 c) { double s = km_sin(a), q = km_cos(a); int r = (int)(w < h ? w * k / 2 : h * k / 2); if (r < 1) r = 1; double L = (w > h ? w : h) - (w < h ? w : h), mx_ = x + w / 2, my_ = y + h / 2; int st = (int)(L * k / 3) + 1; for (int i = 0; i <= st; i++) { double d = (i / (double)st - .5) * L, X = mx_ + (w > h ? d : 0), Y = my_ + (w > h ? 0 : d); circ(cx + (int)((X * q - Y * s) * k), cy + (int)((X * s + Y * q) * k), r, c, 255); } }
static void robot(int ox, int oy, int w, int h) {
    int cx = ox + w / 2, desk = oy + h * 84 / 100; double k = w / 480.0; if (k > h / 470.0) k = h / 470.0; u32 shell = 0xF7FAFC, shade = 0xDBE5EC, blue = 0x4D9FDC; rect(ox, oy, w, desk - oy, 0xBFE3F7); rect(ox, desk, w, oy + h - desk, 0xFFCA4D); int by = desk + (int)(18 * k); double bx = pose[2] * 12, hx = bx + pose[3] * 16;
#define XX(v) (cx + (int)((v) * k))
#define YY(v) (by + (int)((v) * k))
    rrect(XX(-74), YY(-26), (int)(148 * k), (int)(32 * k), (int)(15 * k), blue); for (int s = -1; s < 2; s += 2) { double a = -s * ((s < 0 ? pose[0] : pose[1]) * 1.15 + .1); int ax = XX(s * 84 + bx), ay = YY(-138); circ(ax, ay, (int)(20 * k), blue, 255); poly4(ax, ay, a - s * .25, -15, -6, 30, 82, k, shell); poly4(ax, ay, a - s * .25, -15, 50, 30, 30, k, shade); }
    for (int y = -172; y < -17; y++) { double t = (y + 172) / 154.0, hw = 60 + 30 * (t < .72 ? t / .72 : (1 - t) / .28 * .75 + .25); hline(XX(bx * (1 - t) - hw), YY(y), (int)(hw * 2 * k), shell); if (k > 1) hline(XX(bx * (1 - t) - hw), YY(y) + 1, (int)(hw * 2 * k), shell); }
    circ(XX(bx * 2), YY(-84), (int)(30 * k), shade, 255); circ(XX(bx * 2), YY(-84), (int)(11 * k), blue, 255); rrect(XX(hx - 150 - pose[3] * 8), YY(-308), (int)(34 * k), (int)(80 * k), (int)(15 * k), blue); rrect(XX(hx + 116 - pose[3] * 8), YY(-308), (int)(34 * k), (int)(80 * k), (int)(15 * k), blue); rrect(XX(hx - 136), YY(-372), (int)(272 * k), (int)(208 * k), (int)(86 * k), shell);
    int fx = XX(hx - 112 + pose[3] * 14), fy = YY(-338), fw = (int)(224 * k), fh = (int)(136 * k); rrect(fx, fy, fw, fh, (int)(50 * k), 0x0F1726); int iw = (int)(192 * k), ih = iw / 2, x0 = fx + (fw - iw) / 2, y0 = fy + (fh - ih) / 2; for (int y = 0; y < ih; y++) for (int x = 0; x < iw; x++) { int X = x * 128 / iw, Y = y * 64 / ih; if (fb[(Y >> 3) * 128 + X] >> (Y & 7) & 1) px(x0 + x, y0 + y, 0x7FE9FF); }
}
static void small_(int x, int y, const Mood *m) { static u8 t[1024]; face(m, m->extra == 6 ? 3 : .5, t); rrect(x, y, 64, 32, 6, 0x0F1726); for (int j = 0; j < 32; j++) for (int i = 0; i < 64; i++) { int c = 0; for (int q = 0; q < 4; q++) { int X = i * 2 + (q & 1), Y = j * 2 + (q >> 1); c += t[(Y >> 3) * 128 + X] >> (Y & 7) & 1; } if (c > 1) px(x + i, y + j, 0x7FE9FF); } }
static int chips(Win *w, int ox, int oy, int x, int y, int cw, const char *const *n, int k, int on, int id) { int X = x; for (int i = 0; i < k; i++) { int l = textw(n[i]) + 20; if (X + l > cw - 14) { X = x; y += 34; } button(w, ox, oy, X, y, l, n[i], id + i, on == i); X += l + 6; } return y + 42; }
static void el_draw(Win *w, int ox, int oy, int cw, int ch) {
    int lw = cw * 44 / 100; robot(ox, oy, lw, ch); rect(ox + lw, oy, cw - lw, ch, 0xFFFFFF); int x = lw + 16, y = 12; char b[64];
    button(w, ox, oy, 14, ch - 40, 150, link == ON ? "Let him go" : link == OFF ? "Connect Eilik" : "...", 1, link == OFF); if (link == ON) { rrect(ox + 14, oy + 12, 96, 24, 12, 0x2E9E5B); textc(ox + 62, oy + 16, "Connected", 0xFFFFFF); }
    static const char *const tn[4] = {"Moods", "Face", "Words", "Draw"}; for (int i = 0; i < 4; i++) button(w, ox, oy, x + i * 84, y, 78, tn[i], 10 + i, tab == i); y += 46;
    if (tab == 0) { for (int i = 0; i < NM; i++) { int X = x + i % 4 * 100, Y = y + i / 4 * 74; if (picked == i) rrect(ox + X - 5, oy + Y - 5, 94, 66, 8, 0xFFE3D6); small_(ox + X + 10, oy + Y, &mood[i]); textc(ox + X + 42, oy + Y + 38, mood[i].name, 0x2A2522); addhit(w, X - 4, Y - 4, 92, 64, 20 + i); } y += 160; }
    else if (tab == 1) { textb(ox + x, oy + y, "Eyes", 0x6A6372); y = chips(w, ox, oy, x, y + 22, cw, en, 13, now_.eyes, 100); textb(ox + x, oy + y, "Mouth", 0x6A6372); y = chips(w, ox, oy, x, y + 22, cw, mn, 9, now_.mouth, 120); textb(ox + x, oy + y, "Extras", 0x6A6372); y = chips(w, ox, oy, x, y + 22, cw, xn, 8, now_.extra, 140); }
    else if (tab == 2) { text(ox + x, oy + y, "Type what he should say:", 0x6A6372); rrect(ox + x, oy + y + 24, 380, 36, 8, 0xF3EEE8); fmt(b, sizeof b, "%s%s", now_.text, ticks / 50 & 1 ? "_" : ""); textb(ox + x + 12, oy + y + 34, b, 0x241F2B); y += 84; }
    else { int s = (cw - lw - 32) / 128; if (s < 1) s = 1; rect(ox + x, oy + y, 128 * s, 64 * s, 0x0F1726); for (int j = 0; j < 64; j++) for (int i = 0; i < 128; i++) if (now_.px[(j >> 3) * 128 + i] >> (j & 7) & 1) rect(ox + x + i * s, oy + y + j * s, s, s, 0x7FE9FF); y += 64 * s + 10; button(w, ox, oy, x, y, 90, "Clear", 3, 0); button(w, ox, oy, x + 96, y, 170, "Start from this face", 4, 0); y += 44; }
    if (y < ch - 150) { textb(ox + x, oy + y, "Moves", 0x6A6372); y = chips(w, ox, oy, x, y + 22, cw, vn, 12, now_.move, 160); }
    text(ox + x, oy + ch - 24, note, 0x6A6372);
}
static void dot(Win *w, int x, int y, int on) { int cw = w->w - 2, lw = cw * 44 / 100, s = (cw - lw - 32) / 128; if (s < 1) s = 1; int X = (x - lw - 16) / s, Y = (y - 58) / s; if (x < lw + 16 || y < 58 || X >= 128 || Y >= 64) return; for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) { int a = X + i, b = Y + j; if (a < 0 || b < 0 || a > 127 || b > 63) continue; if (on) now_.px[(b >> 3) * 128 + a] |= (u8)(1 << (b & 7)); else now_.px[(b >> 3) * 128 + a] &= (u8)~(1 << (b & 7)); } }
static void el_click(Win *w, int x, int y) {
    int id = hitat(w, x, y); redraw = 1; if (tab == 3 && !id) { now_.kind = 2; dot(w, x, y, 1); return; }
    if (id == 1) { if (link == ON) leave(); else if (link == OFF) { if (agent_input && !agent_full) { toast("Connecting needs a person", "An agent tried to reach the robot"); return; } if (!usbser_open(0x28E9018A)) { say("No Eilik found. Plug him in with USB and switch him on."); return; } link = ASKING; misses = 0; say("Saying hello..."); ask(PING, 0, 0); } }
    else if (id == 3) { memset(now_.px, 0, 1024); now_.kind = 2; } else if (id == 4) { static u8 t[1024]; Mood m = now_; m.kind = 0; face(&m, .5, t); memcpy(now_.px, t, 1024); now_.kind = 2; }
    else if (id >= 10 && id < 14) { tab = id - 10; now_.kind = tab == 2 ? 1 : tab == 3 ? 2 : 0; if (tab == 2 && !now_.text[0]) scpy(now_.text, "Hi!", 32); }
    else if (id >= 20 && id < 20 + NM) { picked = id - 20; static u8 keep_[1024]; memcpy(keep_, now_.px, 1024); now_ = mood[picked]; memcpy(now_.px, keep_, 1024); } else if (id >= 100 && id < 113) { now_.eyes = (u8)(id - 100); now_.kind = 0; } else if (id >= 120 && id < 129) { now_.mouth = (u8)(id - 120); now_.kind = 0; } else if (id >= 140 && id < 148) { now_.extra = (u8)(id - 140); now_.kind = 0; } else if (id >= 160 && id < 172) now_.move = (u8)(id - 160);
}
static void el_drag(Win *w, int x, int y) { if (tab == 3) { dot(w, x, y, 1); redraw = 1; } }
static void el_key(Win *w, int k) { (void)w; if (tab != 2) return; int n = slen(now_.text); if (k == 8 && n) now_.text[n - 1] = 0; else if (k >= 32 && k < 127 && n < 30) { now_.text[n] = (char)k; now_.text[n + 1] = 0; } now_.kind = 1; redraw = 1; }
void eilik_text(Sb *o) { sb_fmt(o, "link %d, motors %d, frames %u, %s\n", link, motors, frames, note); }
void eilik_register(void) { static const App a = {"eilik", "Eilik Playroom", 0x4D9FDC, 800, 520, el_open, el_draw, el_click, el_drag, el_key, el_close, 0, 0}; if (napps < APP_FOREIGN) apps[napps++] = a; }
