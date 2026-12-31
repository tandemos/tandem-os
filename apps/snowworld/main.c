/* Snow World for Tandem: the ski game of the iPhone and Mac app, with the same mountain, the same 25 runs and the same physics.
 * Arrows or WASD: left and right steer, up = tuck and go fast, down = brake. Space: hold and let go to jump; hold it in the air with the arrows for flips and spins.
 * O opens the rooms for racing against people (net.h). Enter writes to them.
 * A click on the picture steers with the mouse. T keeps the tuck. P lets the autopilot ski. */
#include "tandem.h"
#include "mountain.h"
#include "draw.h"
#include "friends.h"

enum { LOAD, MENU, COUNT, RACE, DONE, ONLINE };
typedef struct { Skier s, old; Pilot p; In i; double time, dare, home; int falls, wrecked; } Rival;
static int mode = LOAD, sel = 4, top_, tick, wait_, place_, oldplace, crashes, points, topspeed, lost, tuckon, mousey, robot, isrec, quiet, helped, drawn, told, trial, fixed; static unsigned spent;
static const Run *run; static Skier me, old; static Rival rv[6]; static Pilot auto_; static In inp; static double look_, lookold, time_, rest; static double cx_, cy_, cz_; static int fresh;
static float best[25]; static char news[60]; static unsigned newsc; static int newsuntil; static int nb = 6;   /* how many of the six ski along: none when people do */
typedef struct { int who; char s[96], name[20]; int until; } Line; static Line lines[3];
typedef struct { float x, y, z, vx, vy, vz; int t; } Flake; static Flake fl[90]; static int flk;
typedef struct { int who; double t; } Res; static Res res[24]; static int nres;
static unsigned chatuntil[3];
#include "net.h"

/* 67 is banned on this mountain: it becomes 68. */
static void no67(char *s) { for (; s[0] && s[1]; s++) if (s[0] == '6' && s[1] == '7' && !(s[2] >= '0' && s[2] <= '9')) s[1] = '8'; }
static void txt(int x, int y, const char *s, unsigned c, int k) { t_text(x + k, y + k, s, 0x101828, k); t_text(x, y, s, c, k); }
static void mid(int y, const char *s, unsigned c, int k) { txt((CW - t_text_w(s, k)) / 2, y, s, c, k); }
static void clockstr(char *b, double t) { int c = (int)(t * 100 + .5); t_fmt(b, 16, "%d:%02d.%02d", c / 6000, c / 100 % 60, c % 100); no67(b); }
static void say(const char *s, unsigned c) { int n = 0; while (s[n] && n < 59) news[n] = s[n], n++; news[n] = 0; newsc = c; newsuntil = tick + 44; }
static void chat(int who, const char *s) { lines[0] = lines[1]; lines[1] = lines[2]; lines[2].who = who; int n = 0; while (s[n] && n < 95) lines[2].s[n] = s[n], n++; lines[2].s[n] = 0; lines[2].until = tick + 170; chatuntil[0] = chatuntil[1]; chatuntil[1] = chatuntil[2]; chatuntil[2] = t_ms() + 9000; }
static void said(const char *n, const char *t) { chat(-1, t); str2(lines[2].name, n, 20); }
static void talk(int who, int m, int sure) { if (!sure && (tick < quiet || t_randi(0, 9) > 6)) return; quiet = tick + 90; int n = 0; while (n < 3 && FR[who].l[m][n]) n++; chat(who, FR[who].l[m][t_randi(0, n - 1)]); }

/* ---------------------------------------------------------------- the ground: a band of points along the run, fine near you, coarse far away; every row is worked out once */
#define NC 41
#define NR 72
typedef struct { int k; V w[NC]; V n[NC]; unsigned char ice; } Row;
static Row rows[3][NR]; static float off[NC]; static const float STEP[3] = {3, 12, 60}; static V eyev[NR][NC];
static void ground(void) {
    double h = run->d->half; int c = 0; static const double O[] = {420, 210, 120, 72}; for (int i = 0; i < 4; i++) off[c++] = (float)-(h * 1.7 + O[i]); off[c++] = (float)(-h * 3.2); off[c++] = (float)(-h * 2.4); off[c++] = (float)(-h * 1.9); off[c++] = (float)(-h * 1.6); off[c++] = (float)(-h * 1.35); off[c++] = (float)(-h * 1.15);
    for (int i = -10; i <= 10; i++) off[c++] = (float)(h * i * .1); off[c++] = (float)(h * 1.15); off[c++] = (float)(h * 1.35); off[c++] = (float)(h * 1.6); off[c++] = (float)(h * 1.9); off[c++] = (float)(h * 2.4); off[c++] = (float)(h * 3.2); for (int i = 3; i >= 0; i--) off[c++] = (float)(h * 1.7 + O[i]);
    for (int l = 0; l < 3; l++) for (int i = 0; i < NR; i++) rows[l][i].k = -9999;
}
static Row *row(int l, int k) {
    Row *w = &rows[l][((k % NR) + NR) % NR]; if (w->k == k) return w; w->k = k; double r = k * STEP[l]; if (r < 15) r = 15; double a = rat(run, r), x, z; rpoint(run, r, &x, &z); double sa = sn(a), ca = cs(a);
    for (int i = 0; i < NC; i++) { double px = x - sa * off[i], pz = z + ca * off[i], y = height(px, pz); w->w[i].x = (float)px; w->w[i].y = (float)y; w->w[i].z = (float)pz; } w->ice = 0; return w;
}
static void band(int l, int from, int to) {           /* rows from..to of this level */
    if (to - from > NR - 2) to = from + NR - 2; int rock = 0x77716C, night = is(run, MIDNIGHT);
    for (int k = from; k <= to; k++) { Row *w = row(l, k); V *e = eyev[k - from]; for (int i = 0; i < NC; i++) e[i] = see(w->w[i].x, w->w[i].y, w->w[i].z); }
    for (int k = from; k < to; k++) {
        Row *a = row(l, k), *b = row(l, k + 1); V *p = eyev[k - from], *q = eyev[k + 1 - from];
        for (int i = 0; i + 1 < NC; i++) {
            if (p[i].z < 0 && q[i].z < 0 && p[i + 1].z < 0 && q[i + 1].z < 0) continue; float zz = (p[i].z + q[i + 1].z) * .5f; if (zz > 0 && t_abs(p[i].x) > zz * 1.6f + 30 && t_abs(q[i + 1].x) > zz * 1.6f + 30 && p[i].x * q[i + 1].x > 0) continue;
            V A = a->w[i], B = a->w[i + 1], D = b->w[i], C = b->w[i + 1]; float x1 = C.x - A.x, y1 = C.y - A.y, z1 = C.z - A.z, x2 = D.x - B.x, y2 = D.y - B.y, z2 = D.z - B.z, nx = y1 * z2 - z1 * y2, ny = z1 * x2 - x1 * z2, nz = x1 * y2 - y1 * x2; if (ny < 0) nx = -nx, ny = -ny, nz = -nz; float len = t_sqrt(nx * nx + ny * ny + nz * nz) + 1e-6f; nx /= len; ny /= len; nz /= len;
            float light = .66f + .44f * (nx * .48f + ny * .62f + nz * .36f) + ((k + i) & 1 ? .012f : -.012f); int on = i >= 10 && i < 30; unsigned c = ny < .62f ? (unsigned)rock : on ? 0xFFFFFF : 0xF0F6FF; if (on && l < 2 && (k & 1)) light -= .012f;
            if (ny >= .62f && on && l < 2 && run->d->ice > 0 && noise((A.x + C.x) * .5 / 22, (A.z + C.z) * .5 / 22, 301) > .62 - run->d->ice * 1.1) c = 0xA9DCFA, light += .04f;
            if (on && (i == 10 || i == 29) && l < 2) c = mix3(c, night ? 0x6A60C0 : 0xBFD6F2, 90); V v[4] = {p[i], p[i + 1], q[i + 1], q[i]}; if (night) c = mix3(c, 0x7C8CF0, 120); if (ny >= .62f && light < .96f) c = mix3(c, 0x9DBBE8, (int)((.96f - light) * 620) > 150 ? 150 : (int)((.96f - light) * 620)), light += (.96f - light) * .45f; unsigned o = fogged(lit(c, light), zz < 0 ? 0 : zz);
            if (l == 0 || ny < .8f) { poly(v, 3, o, 1); V u[3] = {v[0], v[2], v[3]}; poly(u, 3, o, 1); } else poly(v, 4, o, 1);
        }
    }
}
static void sky(double yaw) {
    int night = is(run, MIDNIGHT); unsigned up = night ? 0x0B1030 : 0x4F9BE8, lo = fogc; double pitch = at2(dy_, hyp(dx_, dz_)); int hor = FH / 2 + (int)(sn(pitch) / cs(pitch) * foc);
    for (int y = 0; y < FH; y++) { int k = (hor - y) * 256 / (FH + 40); if (k < 0) k = 0; if (k > 256) k = 256; int g = (y - hor) * 5; unsigned c = y > hor ? mix3(lo, night ? 0x5A66A8 : lit(0xF4F8FF, .97f), g > 256 ? 256 : g) : mix3(lo, up, k); unsigned *o = fb + y * FW; float *z = zb + y * FW; for (int x = 0; x < FW; x += 4) { o[x] = o[x + 1] = o[x + 2] = o[x + 3] = c; z[x] = z[x + 1] = z[x + 2] = z[x + 3] = 0; } }
    if (night) for (int i = 0; i < 70; i++) { double a = wrap(hash(i, 1, 5) * 2 * PI - yaw), t; if (ab(a) > .9) continue; t = sn(a) / cs(a); int x = FW / 2 + (int)(t * foc), y = hor - 20 - (int)(hash(i, 2, 5) * 170); if (x >= 0 && x < FW && y >= 0 && y < FH) fb[y * FW + x] = 0xFFFFFF; }
    /* the sun or the moon, square like everything here */
    double a = wrap(2.2 - yaw); if (ab(a) < 1) { int x = FW / 2 + (int)(sn(a) / cs(a) * foc), y = hor - FH / 3, r = FH / 18; for (int j = -r; j < r; j++) for (int i = -r; i < r; i++) if (x + i >= 0 && x + i < FW && y + j >= 0 && y + j < FH) fb[(y + j) * FW + x + i] = night ? 0xE8ECFF : 0xFFF3B8; }
    /* mountains far away */
    for (int x = 0; x < FW; x += 2) { double z = yaw + atn((x - FW / 2) / (double)foc), u = z * 9, f = u - flo(u); int i = (int)flo(u); i = ((i % 57) + 57) % 57; double g = hash(i, 9, 3) * (1 - f) + hash((i + 1) % 57, 9, 3) * f, u2 = z * 31, f2 = u2 - flo(u2); int i2 = (int)flo(u2) & 63; g = g * .8 + .2 * (hash(i2, 4, 3) * (1 - f2) + hash((i2 + 1) & 63, 4, 3) * f2); int t = hor - (int)(g * FH / 5) + FH / 40; unsigned c = mix3(night ? 0x2A2C5C : 0x9DB9DA, fogc, 120), s = mix3(night ? 0x5A5E98 : 0xF4F9FF, fogc, 100); for (int y = t < 0 ? 0 : t; y < hor + FH / 20 && y < FH; y++) { unsigned o = y < t + (int)(g * FH / 14) ? s : c; fb[y * FW + x] = o; if (x + 1 < FW) fb[y * FW + x + 1] = o; } }
}
static void trees(void) {
    int R = 26, mx_ = (int)flo(cx_ / 8), mz = (int)flo(cz_ / 8), fresh_ = 0; int night = is(run, MIDNIGHT);
    for (int a = -R; a <= R; a++) for (int b = -R; b <= R; b++) {
        double wx = a * 8.0, wz = b * 8.0, ah = wx * dx_ + wz * dz_, si = ab(wx * rx + wz * rz); if (ah < -8 || si > ah * 1.15 + 14 || a * a + b * b > R * R) continue; int gx = mx_ + a, gz = mz + b; Tree *q = &cells[((unsigned)gx * 73u + (unsigned)gz * 151u) & 16383];
        if (!(q->cx == gx && q->cz == gz && q->tall != 0) && ++fresh_ > (mode == RACE ? 60 : 400)) continue; const Tree *t = tree(gx, gz); if (!t) continue; V p = see(t->x, t->y, t->z); if (p.z < 1) continue; float h = t->tall, w = h * .30f; unsigned g = night ? 0x1D3A4A : 0x2F6B3C, d = night ? 0x162C3C : 0x255632, s = night ? 0x9AA6D8 : 0xF2F8FF; float z = p.z;
        card(p, -h * .035f, -1, h * .035f, h * .2f, fogged(0x5A4030, z)); for (int i = 0; i < 4; i++) { float y = h * (.14f + i * .215f), e = w * (1 - i * .23f), n = h * .215f; card(p, -e, y, e, y + n * .55f, fogged(i & 1 ? d : g, z)); card(p, -e * .72f, y + n * .55f, e * .72f, y + n, fogged(i & 1 ? g : d, z)); if (z < 160) { V f = p; f.z -= .15f; card(f, -e, y + n * .38f, e, y + n * .55f, fogged(s, z)); } } card(p, -w * .12f, h, w * .12f, h * 1.04f, fogged(s, z));
    }
}
static void figure(const Skier *a, const Skier *b, double t, unsigned suit, unsigned skin, unsigned helmet, int tuck, int brake, int who) {
    double x = a->x + (b->x - a->x) * t, y = a->y + (b->y - a->y) * t, z = a->z + (b->z - a->z) * t; V p = see(x, y + 1, z); if (p.z < .5f || p.z > 700 || t_abs(p.x) > p.z * 1.4f + 4) return;
    if (p.z > 130) { card(p, -.4f, -1, .4f, .2f, fogged(suit, p.z)); card(p, -.28f, .2f, .28f, .8f, fogged(helmet, p.z)); return; }
    double yaw = (a->yaw + wrapd(b->yaw - a->yaw) * t) * PI / 180, e = .9, gx = (height(x + e, z) - height(x - e, z)) / (2 * e), gz = (height(x, z + e) - height(x, z - e)) / (2 * e), fx = -sn(yaw), fz = cs(yaw), pitch = b->grounded || a->grounded ? atn(gx * fx + gz * fz) : -.15, bank = b->lean * .45;
    M m = {{fz, 0, -fx}, {0, 1, 0}, {fx, 0, fz}, {x, y, z}}; if (!b->grounded && !b->down) m.p[1] += .0; axis(&m, 0, pitch);
    if (b->down) { m.p[1] += .5; axis(&m, 0, b->tumble * PI / 180); axis(&m, 2, b->tumble * .7 * PI / 180); } else if (!b->grounded) { m = moved(&m, 0, .9, 0); axis(&m, 1, -(a->spin + (b->spin - a->spin) * t) * PI / 180); axis(&m, 0, (a->flip + (b->flip - a->flip) * t) * PI / 180); m = moved(&m, 0, -.9, 0); }
    double yy = 0; if (brake && !b->down) axis(&m, 1, .5); for (int s = -1; s <= 1; s += 2) { box(&m, s * .17, .04, .1, .13, .06, 1.75, who < 0 ? 0xFFD030 : suit); box(&m, s * .17, .12, .98, .13, .1, .12, who < 0 ? 0xFFD030 : suit); box(&m, s * .17, .14, 0, .17, .16, .34, 0x26282E); }
    axis(&m, 2, -bank); double k = tuck ? .55 : .12; for (int s = -1; s <= 1; s += 2) { M l = moved(&m, s * .15, .2, -.02); axis(&l, 0, tuck ? -.5 : -.12); box(&l, 0, .3, 0, .2, tuck ? .5 : .62, .22, lit(suit, .72f)); }
    M b2 = moved(&m, 0, tuck ? .66 : .82, tuck ? -.18 : -.04); axis(&b2, 0, tuck ? 1.0 : k * 1.5); box(&b2, 0, .3, 0, .48, .64, .28, suit); if (who == 2) box(&b2, 0, .3, 0, .5, .12, .3, 0xF2F2F6); if (who == 5 || who < 0) box(&b2, 0, .3, 0, .5, .08, .3, who < 0 ? 0xFFD030 : 0xF4E9D8);
    for (int s = -1; s <= 1; s += 2) { M r = moved(&b2, s * .33, .52, 0); axis(&r, 0, tuck ? -1.5 : b->down ? 2.4 : -.7); axis(&r, 2, s * (b->grounded ? .1 : .7)); box(&r, 0, -.26, 0, .16, .56, .18, lit(suit, .85f)); box(&r, 0, -.56, 0, .17, .12, .19, skin); M o = moved(&r, 0, -.56, 0); axis(&o, 0, tuck ? 2.9 : 1.1); if (p.z < 60) box(&o, 0, -.45, 0, .04, 1.0, .04, 0x303438); }
    M h = moved(&b2, 0, .64, 0); axis(&h, 0, tuck ? -.85 : -k * 1.2); box(&h, 0, .22, 0, .42, .42, .42, skin); box(&h, 0, .37, -.02, .47, .2, .48, helmet); if (p.z < 60) box(&h, 0, .24, .2, .4, .13, .06, who == 0 ? 0x39D8F0 : 0x20242C); if (who == 1) for (int s = -1; s <= 1; s += 2) box(&h, s * .13, .6, -.05, .1, .3, .1, skin); if (who == 2) box(&h, 0, .5, 0, .56, .08, .56, 0xD03040); if (who == 4) box(&h, 0, .3, 0, .6, .05, .6, helmet); (void)yy;
}
static void furniture(void) {
    double r = hyp(me.x, me.z), h = run->d->half; unsigned col = run->d->color == 0x202028 ? 0x505060 : run->d->color;
    for (int k = (int)((r - 40) / 24); k * 24 < r + 420; k++) { double q = k * 24.0 + 6; if (q < 30 || q > run->finish + 1) continue; double a = rat(run, q), x, z; rpoint(run, q, &x, &z); for (int s = -1; s <= 1; s += 2) { double px = x - sn(a) * s * h * .97, pz = z + cs(a) * s * h * .97; V v = see(px, height(px, pz), pz); if (v.z > 1) card(v, -.07f, 0, .07f, 2.2f, fogged(col, v.z)), card(v, -.07f, 1.7f, .55f, 2.2f, fogged(col, v.z)); } }
    /* arrows on the snow in the middle of my run */
    for (int k = (int)((r - 5) / 26); k * 26 < r + 160; k++) { double q = k * 26.0 + 19; if (q < 45 || q > run->finish - 15 || q < r - 4) continue; double x, z, x2, z2; rpoint(run, q, &x, &z); rpoint(run, q + 4, &x2, &z2); double l = hyp(x2 - x, z2 - z), fx = (x2 - x) / l, fz = (z2 - z) / l; for (int s = -1; s <= 1; s += 2) { V v[4]; static const double U[4] = {2.6, .9, -1.9, -.2}, W[4] = {0, 0, 2.2, 2.2}; for (int i = 0; i < 4; i++) { double px = x + fx * U[i] - fz * s * W[i], pz = z + fz * U[i] + fx * s * W[i]; v[i] = see(px, height(px, pz) + .12, pz); } poly(v, 4, fogged(0xFFC020, v[0].z < 0 ? 0 : v[0].z), 1.012f); } }
    for (int e = 0; e < 2; e++) { double q = e ? run->finish : 24, a = rat(run, q), x, z, w = mn(h, 9); rpoint(run, q, &x, &z); if (ab(q - r) > 500) continue; double y = mx(height(x, z), mx(height(x + sn(a) * w, z - cs(a) * w), height(x - sn(a) * w, z + cs(a) * w))); M m = {{-sn(a), 0, cs(a)}, {0, 1, 0}, {-cs(a), 0, -sn(a)}, {x, y, z}}; unsigned c = e ? 0xE02030 : col; box(&m, -w, 2, 0, .5, 9, .5, c); box(&m, w, 2, 0, .5, 9, .5, c); box(&m, 0, 5.4, 0, w * 2 + .5, 2, .4, 0x181C24); if (e) for (int i = 0; i < 12; i++) { box(&m, -w + .75 + (w * 2 - 1.5) * i / 11, 5.4 + (i & 1 ? .45 : -.45), 0, w * 2 / 13, .8, .5, 0xF4F4F4); } }
}
static void archtext(void) {                          /* the name on the arch, written over the finished picture */
    double r = hyp(me.x, me.z); if (r > 34) return; double x, z, a = rat(run, 24), w = mn(run->d->half, 9); rpoint(run, 24, &x, &z); double y = mx(height(x, z), mx(height(x + sn(a) * w, z - cs(a) * w), height(x - sn(a) * w, z + cs(a) * w))); V v = see(x, y + 5.4, z); if (v.z < 6) return; float k = foc * SC / v.z; int s = k > 26 ? 3 : k > 13 ? 2 : 1, tw = t_text_w(run->d->title, s); if (tw > w * 2 * k) return; int X = CW / 2 + (int)(v.x * k) - tw / 2, Y = CH / 2 - (int)(v.y * k) - 8 * s; if (X < 0 || X + tw > CW || Y < 34 || Y > CH - 48) return; t_text(X, Y, run->d->title, 0xFFFFFF, s);
}

/* ---------------------------------------------------------------- twenty times a second */
static void puff(const Skier *s, int n, float up) { while (n--) { Flake *f = &fl[flk = (flk + 1) % 90]; f->x = (float)s->x + t_randi(-40, 40) * .01f; f->y = (float)s->y + .1f; f->z = (float)s->z + t_randi(-40, 40) * .01f; f->vx = (float)s->vx * .5f + t_randi(-10, 10) * .008f; f->vz = (float)s->vz * .5f + t_randi(-10, 10) * .008f; f->vy = up * t_randi(4, 14) * .01f; f->t = t_randi(8, 16); } }
static void begin(int k) {
    run = &runs[k]; ground(); tick = 0; me.lean = 0; putat(&me, run, 16, 0); look_ = lookold = me.yaw; old = me; nb = net_ == N_ROOM && npe ? 0 : 6; for (int i = 0; i < 6; i++) { Rival *q = &rv[i]; Skier z = {0}; q->s = z; q->home = (i - 2.5) * .2; putat(&q->s, run, 15, (i - 2.5) * 2.1 + (i >= 3 ? 1.6 : -1.6)); q->old = q->s; q->time = 0; q->falls = 0; q->dare = cl(FR[i].nerve + t_randi(-12, 12) * .01, .2, 1); Pilot p = {FR[i].skill, q->dare, q->home, 0}; q->p = p; In n = {0}; q->i = n; }
    time_ = rest = 0; crashes = points = topspeed = lost = isrec = oldplace = robot = helped = 0; place_ = 1; wait_ = 80; news[0] = 0; for (int i = 0; i < 3; i++) lines[i].until = 0; for (int i = 0; i < 90; i++) fl[i].t = 0; Pilot a = {.85, .8, 0, 0}; auto_ = a; fresh = 1; mode = COUNT; quiet = 0; mousey = 0; if (nb) talk(t_randi(0, 5), M_START, 1); place(1, k); for (int i = 0; i < npe; i++) pe[i].done = 0; typing = 0;
    fogc = is(run, MIDNIGHT) ? 0x232A5A : 0xC9DEF4; bright = is(run, MIDNIGHT) ? .66f : 1;
}
static double time_done;
static void finish(void) {
    mode = DONE; time_done = time_; double t = time_, r = hyp(me.x, me.z); (void)r; if (!helped && (best[run - runs] == 0 || t < best[run - runs])) { best[run - runs] = (float)t; isrec = 1; t_save("best", best, sizeof best); }
    nres = 0; for (int i = 0; i < nb; i++) { double q = hyp(rv[i].s.x, rv[i].s.z), left = run->finish - q; res[nres].who = i; res[nres++].t = rv[i].time > 0 ? rv[i].time : t + left / mx(8, q / t); } res[nres].who = -1; res[nres++].t = t; for (int i = 0; i < nres; i++) for (int j = i + 1; j < nres; j++) if (res[j].t < res[i].t) { Res x = res[i]; res[i] = res[j]; res[j] = x; }
    if (net_ == N_ROOM) { char b[60]; int n = t_fmt(b, 40, "{\"t\":\"done\",\"seconds\":"); n += dec(b + n, t); t_fmt(b + n, 4, "}"); netdo("@net:send", b); }
    if (key_[0] && !helped && !waits_ && net_ >= N_IN) { char b[90]; int n = t_fmt(b, 50, "{\"run\":\"%s\",\"seconds\":", run->d->id); n += dec(b + n, t); t_fmt(b + n, 24, ",\"top\":%d}", topspeed); post("/api/best", b, W_BEST); }
    if (nb) for (int i = 0; i < nres; i++) if (res[i].who < 0) place_ = i + 1; if (!nb) ; else if (res[0].who >= 0) talk(res[0].who, M_WIN, 1); else talk(t_randi(0, 5), M_LOSE, 1);
    char b[80], c[16]; clockstr(c, t); t_fmt(b, sizeof b, "%s in %s, number %d of %d", run->d->title, c, place_, 1 + nb + (nb ? 0 : racers())); t_say(b);
}
static void step(void) {
    tick++; if (tick % 2 == 0) sendme(&me, &inp); old = me; lookold = look_; for (int i = 0; i < 6; i++) rv[i].old = rv[i].s; for (int i = 0; i < 90; i++) if (fl[i].t) { fl[i].t--; fl[i].x += fl[i].vx; fl[i].y += fl[i].vy; fl[i].z += fl[i].vz; fl[i].vy -= .012f; }
    if (mode == COUNT) { if (--wait_ <= 0) mode = RACE, say("GO!", 0x7CFF8A); return; }
    time_ += .05; double x = 0, y = 0; if (t_key(T_LEFT) || t_key('a')) x = -1; if (t_key(T_RIGHT) || t_key('d')) x = 1; if (t_key(T_UP) || t_key('w') || tuckon) y = 1; if (t_key(T_DOWN) || t_key('s')) y = -1; int jump = t_key(' ');
    if (mousey) { int m[3]; t_mouse(m); double u = (m[0] - CW / 2) / 230.0, v = (CH / 2 - m[1]) / 150.0; if (x == 0) x = ab(u) < .12 ? 0 : cl(u, -1, 1); if (y == 0) y = cl(v, -1, 1); if (m[2]) jump = 1; }
    double r = hyp(me.x, me.z);
    if (robot || typing || mode == DONE) { inp = pilot(&auto_, &me, run); if (mode == DONE) inp.tuck = 0, inp.brake = speed(&me) > .1; look_ = inp.look; }
    else { double v = speed(&me), go = v > .15 ? at2(-me.vx, me.vz) * 180 / PI : look_; look_ += x * (5.4 - mn(2.6, v * 1.1)); if (ab(x) < .12 && me.grounded) look_ += cl(wrapd(go - look_), -2, 2); double o = wrapd(look_ - go); if (v > .3) look_ = go + cl(o, -100, 100); In n = {y > .35, y < -.35, x < -.3, x > .3, jump, look_}; inp = n; }
    if (me.down > 0) {
        double qx, qz; rpoint(run, r + 25, &qx, &qz); double way = at2(-(qx - me.x), qz - me.z) * 180 / PI; if (ab(x) < .12) look_ += cl(wrapd(way - look_) * .18, -7, 7); look_ = way + cl(wrapd(look_ - way), -75, 75); puff(&me, 2, 1);
        if (slide(&me)) { double s, q; me.yaw = look_; me.lean = 0; spot(me.x, me.z, &s, &q); if (ab(s) >= 2.2) putat(&me, run, cl(r, 16, run->finish - 5), 0), look_ = me.yaw; else clearof(&me); }
    } else {
        double v = kmh(&me); int e = ski(&me, inp), hit = v > 28 && trunk(&me);
        if (hit || e == E_WOBBLE || e == E_BAD) { char b[60]; fall(&me, v); crashes++; t_fmt(b, sizeof b, "%s  %d km/h", hit ? "TREE!" : e == E_WOBBLE ? "TOO FAST!" : "BAD LANDING!", (int)v); no67(b); say(b, 0xFF6A5A); puff(&me, 40, 2); if (nb) talk(t_randi(0, 5), M_LAUGH, 1); }
        else if (e == E_HARD) say("BRUTAL LANDING", 0xFFB050), puff(&me, 16, 1.4f); else if (e == E_TRICK) { char b[60]; points += me.points; t_fmt(b, sizeof b, "%s  +%d", me.trick, me.points); say(b, 0xE6A0FF); puff(&me, 14, 1.3f); } else if (e == E_LAND) puff(&me, 8, 1);
        double aside = ab(wrap(at2(me.z, me.x) - rat(run, r))) * r / run->d->half; lost = mode == RACE && r > 60 && aside > 1.5 ? lost + 1 : 0; if (lost && lost % 60 == 20) { double s, q; say(spot(me.x, me.z, &s, &q) == run ? "FOLLOW THE ARROW" : "WRONG RUN! FOLLOW THE ARROW", 0xFFE060); }
        if (mode == RACE && (lost > 240 || aside > 9)) putat(&me, run, cl(r, 16, run->finish - 5), 0), look_ = lookold = me.yaw, lost = 0, fresh = 1, say("BACK ON THE RUN", 0xFFE060);
        if (me.grounded) { int n = (int)(me.carve * 5 + (inp.brake ? speed(&me) * 3 : 0) + speed(&me) * .5); puff(&me, n > 5 ? 5 : n, .8f); }
    }
    for (int i = 0; i < nb; i++) {
        Rival *q = &rv[i]; if (q->time > 0) { In n = {0}; n.brake = speed(&q->s) > .08; n.look = q->s.yaw; q->i = n; ski(&q->s, n); continue; } if (q->s.down > 0) { if (slide(&q->s)) putat(&q->s, run, hyp(q->s.x, q->s.z), q->home * run->d->half * .5); continue; }
        double d = hyp(q->s.x, q->s.z) - r; q->p.nerve = cl(q->dare - (d > 90 ? .25 : 0) + (d < -140 ? .22 : 0), .15, 1.1); q->i = pilot(&q->p, &q->s, run); double v = kmh(&q->s); int e = ski(&q->s, q->i), slip = (v > 70 && t_randi(0, 99999) < FR[i].clumsy * 35) || (e == E_HARD && t_randi(0, 99) < FR[i].clumsy * 30);
        if (e == E_WOBBLE || e == E_BAD || slip || (v > 28 && trunk(&q->s))) { fall(&q->s, v); q->falls++; if (ab(d) < 60) puff(&q->s, 20, 1.6f); if (ab(d) < 160) talk(i, M_CRASH, 0); } if (hyp(q->s.x, q->s.z) >= run->finish) q->time = time_;
    }
    if (mode == RACE) { int n = 1; for (int i = 0; i < nb; i++) n += rv[i].time > 0 || hyp(rv[i].s.x, rv[i].s.z) > r; for (int i = 0; i < npe; i++) n += pe[i].race && pe[i].run == run - runs && (pe[i].done > 0 || (pe[i].live && hyp(pe[i].b[0], pe[i].b[2]) > r)); if (nb && oldplace && n > oldplace) { int c = 0; double b = 1e9; for (int i = 0; i < 6; i++) { double d = ab(hyp(rv[i].s.x, rv[i].s.z) - r); if (d < b) b = d, c = i; } talk(c, M_PASS, 0); } place_ = oldplace = n; int v = (int)kmh(&me); if (v > topspeed) topspeed = v; if (r >= run->finish) finish(); }
}

/* ---------------------------------------------------------------- the picture */
static Skier ghost(const Person *q) { Skier s = {0}; double k = cl(q->at / .1, 0, 1.6), v[8]; for (int i = 0; i < 8; i++) { double d = q->b[i] - q->a[i]; if (i == 3) d = wrapd(d); v[i] = i == 7 || (i == 6 && ab(d) > 180) ? q->b[i] : q->a[i] + d * k; } s.x = v[0]; s.y = v[1]; s.z = v[2]; s.yaw = v[3]; s.lean = v[5] / 40; s.grounded = !((int)v[7] & 4); if (ab(v[6]) > 1 && s.grounded) s.down = 5, s.tumble = v[6]; else s.flip = v[6]; if (s.grounded && !s.down) s.y = height(s.x, s.z); return s; }
static void tag(double x, double y, double z, const char *n, unsigned c) { V p = see(x, y, z); if (p.z < 3 || p.z > 140) return; int X = CW / 2 + (int)(p.x / p.z * foc * SC), Y = CH / 2 - (int)(p.y / p.z * foc * SC) - 8, w = t_text_w(n, 1); if (X < w || X > CW - w || Y < 36 || Y > CH - 30) return; txt(X - w / 2, Y, n, c, 1); }
static void picture(double dt) {
    double t = rest / .05, x = old.x + (me.x - old.x) * t, y = old.y + (me.y - old.y) * t, z = old.z + (me.z - old.z) * t, a = -(lookold + wrapd(look_ - lookold) * t) * PI / 180, dx = sn(a), dz = cs(a), v = speed(&me), wx = x - dx * (6.4 + v * 1.1), wz = z - dz * (6.4 + v * 1.1), wy = mx(y + 2.7 + v * .35, height(wx, wz) + 1.5);
    if (fresh || hyp(cx_ - wx, cz_ - wz) > 40) cx_ = wx, cy_ = wy, cz_ = wz, fresh = 0; else { double k = mn(1, dt * 9); cx_ += (wx - cx_) * k; cy_ += (wy - cy_) * k; cz_ += (wz - cz_) * k; }
    double fx = x + dx * 22, fz = z + dz * 22, fy = (y + 1.4) * .62 + (height(fx, fz) + 1) * .38; eye(cx_, cy_, cz_, x * .45 + fx * .55, y * .45 + fy * .55 + .5, z * .45 + fz * .55, 66 + mn(16, v * 6));
    sky(at2(dx_, dz_)); double r = hyp(x, z); int f0 = (int)flo((r - 22) / 12) * 4, t0 = ((int)flo((r + 66) / 12)) * 4, f1 = (int)flo((r - 80) / 60) * 5, t1 = ((int)flo((r + 330) / 60)) * 5; if (f0 < 4) f0 = 4; if (f1 < 1) f1 = 1; if (t0 > f0 + 60) t0 = f0 + 60;
    furniture(); if (mode != DONE || 1) figure(&old, &me, t, 0xE03A3A, 0xF0C8A8, 0x2A5FD0, inp.tuck && me.grounded, inp.brake && me.grounded, -1); for (int i = 0; i < nb; i++) figure(&rv[i].old, &rv[i].s, t, FR[i].suit, FR[i].skin, FR[i].helmet, rv[i].i.tuck && rv[i].s.grounded, rv[i].i.brake && rv[i].s.grounded, i);
    for (int i = 0; i < npe; i++) if (pe[i].live && pe[i].race && pe[i].run == run - runs) { Skier g = ghost(&pe[i]); figure(&g, &g, 1, pe[i].suit, pe[i].face, pe[i].helmet, (int)pe[i].b[7] & 1, (int)pe[i].b[7] & 2, 9); }
    band(0, f0, t0); band(1, f1, f0 / 4); band(1, t0 / 4, t1); { int lo = f1 / 5, hi = t1 / 5, top = hi + 17, end = (int)(run->end + 600) / 60; band(2, lo - 3 < 0 ? 0 : lo - 3, lo); band(2, hi, top > end ? (end > hi ? end : hi) : top); } trees();
    for (int i = 0; i < 90; i++) if (fl[i].t) { V p = see(fl[i].x, fl[i].y, fl[i].z); float s = .05f + (i % 3) * .02f; card(p, -s, -s, s, s, bright < 1 ? 0xB8C0F0 : 0xFFFFFF); }
    t_blit(0, 0, FW, FH, fb, SC); if (FH * SC < CH) t_rect(0, FH * SC, CW, CH - FH * SC, 0); archtext();
    if (mode != DONE) { for (int i = 0; i < nb; i++) tag(rv[i].old.x + (rv[i].s.x - rv[i].old.x) * t, rv[i].s.y + 2.5, rv[i].old.z + (rv[i].s.z - rv[i].old.z) * t, FR[i].name, FR[i].tag); for (int i = 0; i < npe; i++) if (pe[i].live && pe[i].race && pe[i].run == run - runs) { Skier g = ghost(&pe[i]); tag(g.x, g.y + 2.6, g.z, pe[i].name, 0xFFFF90); } }
}
static void chatbox(int y0, int a) {
    char b[40]; for (int i = 0; i < 3; i++) if ((int)(chatuntil[i] - t_ms()) > 0 && lines[i].s[0]) { int me_ = lines[i].who < 0, Y = y0 + i * 20 - (typing ? 20 : 0); t_fmt(b, sizeof b, "%s:", me_ ? lines[i].name : FR[lines[i].who].name); int n = t_text_w(b, 1); char s[96]; int m = str2(s, lines[i].s, 96); while (m > 3 && a + n + 14 + m * 8 > CW - 8) s[--m] = 0; t_rect_a(a - 6, Y - 1, n + 20 + m * 8, 18, 0x0C1424, 150); t_text(a, Y, b, me_ ? 0xFFFF90 : FR[lines[i].who].tag, 1); t_text(a + n + 8, Y, s, 0xF4F8FF, 1); }
    if (typing) { int m = tl, off_ = m > 66 ? m - 66 : 0; t_rect(a - 6, y0 + 40, CW - a - 2, 20, 0x1C2C50); t_text(a, y0 + 42, "You:", 0xFFFFFF, 1); t_text(a + 40, y0 + 42, typein + off_, 0xFFFFFF, 1); if ((t_ms() / 400) & 1) t_rect(a + 40 + (m - off_) * 8, y0 + 44, 8, 13, 0xFFFFFF); }
}
static void hud(void) {
    char b[100], c[16]; int v = (int)kmh(&me); static const char *N[] = {"1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th", "9th", "10th", "11th", "12th", "13th", "14th", "15th", "16th", "17th"}; if (place_ > 17) place_ = 17; double r = hyp(me.x, me.z);
    t_rect_a(0, 0, CW, 34, 0x0C1424, 120); t_fmt(b, sizeof b, "%s", N[place_ - 1]); txt(12, 1, b, place_ == 1 ? 0xFFD84A : 0xFFFFFF, 2); clockstr(c, time_); mid(1, c, 0xFFFFFF, 2); int left = (int)mx(0, run->finish - r); t_fmt(b, sizeof b, "%d m", left); no67(b); txt(CW - 12 - t_text_w(b, 2), 1, b, 0xFFFFFF, 2);
    int w = 300, X = CW / 2 - w / 2; t_rect(X, 36, w, 4, 0x2A3A58); for (int i = 0; i < npe; i++) if (pe[i].live && pe[i].race && pe[i].run == run - runs) t_rect(X + (int)(cl(hyp(pe[i].b[0], pe[i].b[2]) / run->finish, 0, 1) * w) - 1, 33, 4, 10, 0xFFFF90); for (int i = 0; i < nb; i++) { double q = cl(hyp(rv[i].s.x, rv[i].s.z) / run->finish, 0, 1); t_rect(X + (int)(q * w) - 1, 34, 3, 8, FR[i].tag); } t_rect(X + (int)(cl(r / run->finish, 0, 1) * w) - 2, 32, 5, 12, 0xFF4040);
    t_fmt(b, sizeof b, "%d", v); no67(b); txt(14, CH - 60, b, v > 150 ? 0xFF7A5A : v > 110 ? 0xFFD84A : 0xFFFFFF, 3); txt(20 + t_text_w(b, 3), CH - 36, "km/h", 0xDCE8F8, 1); if (me.wobble > .2) { t_rect(14, CH - 66, 110, 5, 0x402020); t_rect(14, CH - 66, (int)(110 * mn(1, me.wobble)), 5, 0xFF5040); }
    if (points) { t_fmt(b, sizeof b, "%d points", points); txt(CW - 12 - t_text_w(b, 1), 40, b, 0xE6A0FF, 1); } if (robot) txt(12, 40, "AUTOPILOT (P)", 0xFFD84A, 1); if (tuckon) txt(12, 58, "TUCK STAYS ON (T)", 0x9FE8FF, 1); if (mousey) txt(12, 76, "MOUSE STEERS (click = jump, M = off)", 0x9FE8FF, 1);
    if (mode == COUNT) { int n = (wait_ + 19) / 20; t_fmt(b, sizeof b, "%d", n > 3 ? 3 : n); if (wait_ <= 60) mid(130, b, 0xFFD84A, 8); t_fmt(b, sizeof b, "%d m long, %d m down.  Up = fast, Down = brake, Space = jump", (int)run->length, (int)run->drop); no67(b); mid(48, b, 0xFFFFFF, 1); }
    if (tick < newsuntil && news[0]) mid(96, news, newsc, 3 - (t_text_w(news, 3) > CW - 20));
    if (lost > 10) { double qx, qz; rpoint(run, mn(run->finish, r + 45), &qx, &qz); double w2 = wrapd(at2(-(qx - me.x), qz - me.z) * 180 / PI - look_); mid(150, w2 > 20 ? ">>>" : w2 < -20 ? "<<<" : "^", 0xFFC020, 4); }
    chatbox(CH - 66, 190);
    if (mode == DONE) {
        t_rect_a(CW / 2 - 190, 66, 380, 268, 0x0C1424, 215); t_fmt(b, sizeof b, "%s", place_ == 1 ? "YOU WON!" : isrec ? "NEW RECORD!" : "FINISH"); mid(74, b, place_ == 1 ? 0xFFD84A : 0xFFFFFF, 2);
        if (!nb) { nres = 0; res[nres].who = -1; res[nres++].t = time_done; for (int i = 0; i < npe && nres < 9; i++) if (pe[i].race && pe[i].run == run - runs) res[nres].who = 100 + i, res[nres++].t = pe[i].done > 0 ? pe[i].done : 1e9; for (int i = 0; i < nres; i++) for (int j = i + 1; j < nres; j++) if (res[j].t < res[i].t) { Res x = res[i]; res[i] = res[j]; res[j] = x; } for (int i = 0; i < nres; i++) if (res[i].who < 0) place_ = i + 1; }
        for (int i = 0; i < nres && i < 7; i++) { int w_ = res[i].who, me_ = w_ < 0, Y = 112 + i * 21; if (me_) t_rect_a(CW / 2 - 180, Y - 2, 360, 20, 0xFFD84A, 60); t_fmt(b, sizeof b, "%d.  %s", i + 1, me_ ? "You" : w_ >= 100 ? pe[w_ - 100].name : FR[w_].name); t_text(CW / 2 - 168, Y, b, me_ ? 0xFFFFFF : w_ >= 100 ? 0xFFFF90 : FR[w_].tag, 1); if (res[i].t > 9e8) str2(c, "still skiing", 16); else clockstr(c, res[i].t); t_text(CW / 2 + 168 - t_text_w(c, 1), Y, c, 0xFFFFFF, 1); }
        t_fmt(b, sizeof b, "Top speed %d km/h   Crashes %d   Points %d", topspeed, crashes, points); no67(b); mid(266, b, 0xBFD4F0, 1); if (helped) mid(286, "The autopilot helped, so this is no record.", 0x8FA6C8, 1); else if (isrec) mid(286, "Your best time on this run!", 0x7CFF8A, 1); mid(308, net_ == N_ROOM ? starts_ ? "Enter = race again, for everybody   C = chat   Esc = all runs" : "Esc = all runs     C = chat" : "Enter = again     Esc = all runs", 0xFFD84A, 1);
    }
}
static void menu(void) {
    char b[120], c[16]; t_clear(0x9CCBF4); for (int i = 0; i < CH; i += 8) t_rect(0, i, CW, 8, mix3(0x4F9BE8, 0xD6E9FB, i * 256 / CH)); static const char *H[] = {"", "easy", "medium", "hard", "insane"}; static const unsigned HC[] = {0, 0x35C04A, 0x3A7BFF, 0xE03030, 0x202028};
    for (int i = 0; i < 60; i++) t_rect((i * 137 + (int)(t_ms() / 40)) % CW, (i * 89 + (int)(t_ms() / (unsigned)(14 + i % 4 * 5))) % CH, 2 + i % 3, 2 + i % 3, 0xFFFFFF);
    txt(24, 12, "SNOW WORLD", 0xFFFFFF, 4); txt(360, 40, "The Great Mountain, 25 runs", 0xF0F8FF, 1);
    if (sel < top_) top_ = sel; if (sel > top_ + 15) top_ = sel - 15; t_rect_a(18, 84, 340, 16 * 23 + 8, 0x0C1C38, 150);
    for (int i = 0; i < 16 && top_ + i < 25; i++) { int k = top_ + i, Y = 88 + i * 23; const Def *d = &DEF[k]; if (k == sel) t_rrect(22, Y, 332, 22, 4, 0xF2F8FF); t_circle(36, Y + 11, 6, d->color, 255); t_text(50, Y + 3, d->title, k == sel ? 0x14243C : 0xFFFFFF, 1); if (best[k] > 0) { clockstr(c, best[k]); t_text(346 - t_text_w(c, 1), Y + 3, c, k == sel ? 0x1E7A3C : 0x9FF0B0, 1); } }
    const Run *q = &runs[sel]; int X = 380, W = 366; t_rect_a(X, 84, W, 376, 0x0C1C38, 150); t_text(X + 14, 94, q->d->title, 0xFFFFFF, t_text_w(q->d->title, 3) > W - 28 ? 2 : 3); t_text(X + 14, 146, q->d->place, 0xBFD8F8, 1); int h = hard(q); t_rrect(X + 14, 168, t_text_w(H[h], 1) + 16, 20, 4, HC[h]); t_text(X + 22, 170, H[h], 0xFFFFFF, 1);
    t_fmt(b, sizeof b, "%d m long, %d m down", (int)q->length, (int)q->drop); no67(b); t_text(X + 14 + t_text_w(H[h], 1) + 28, 170, b, 0xFFFFFF, 1);
    double lo = rline(q, q->finish), sc = 120 / mx(1, TOPY - lo); for (int i = 0; i < W - 28; i += 2) { double r = 16 + (q->finish - 16) * i / (W - 28); int y = 206 + (int)((TOPY - rline(q, r)) * sc); double s = rsteep(q, r); t_rect(X + 14 + i, y, 2, 334 - y, s > .55 ? 0xE04848 : s > .38 ? 0xF0A040 : s > .24 ? 0x6FA8F0 : 0x7CD08C); t_rect(X + 14 + i, y, 2, 4, 0xFFFFFF); }
    t_text(X + 14, 342, "green flat, blue, orange, red very steep", 0x9FB8DC, 1); if (best[sel] > 0) { clockstr(c, best[sel]); t_fmt(b, sizeof b, "Your best: %s", c); t_text(X + 14, 364, b, 0x9FF0B0, 1); }
    t_text(X + 14, 392, "Up fast  Down brake  Left Right steer", 0xFFFFFF, 1); t_text(X + 14, 410, "Space jump (hold + arrows: flips)", 0xFFFFFF, 1); t_text(X + 14, 434, "Enter = SKI!", 0xFFD84A, 1); t_text(X + 130, 434, "T tuck  M mouse  P autopilot", 0x9FB8DC, 1);
    if (net_ != N_NONE) { t_rrect(560, 14, 186, 26, 5, net_ == N_ROOM ? 0x1E9E5A : 0xF07A18); char o[40]; if (net_ == N_ROOM) t_fmt(o, sizeof o, "O = room %s, %d", room_, npe + 1); else str2(o, "O = race people", 40); t_text(560 + (186 - t_text_w(o, 1)) / 2, 19, o, 0xFFFFFF, 1); if (net_ == N_ROOM) t_text(380, 62, starts_ ? "Enter starts the race for everybody" : "The host starts the race", 0xFFFFFF, 1); } chatbox(CH - 84, 24);
}
/* The rooms: log in, open one or go into one, see who is there. */
static void online(void) {
    char b[120]; for (int i = 0; i < CH; i += 8) t_rect(0, i, CW, 8, mix3(0x2A3F8C, 0xA8C8F4, i * 256 / CH)); for (int i = 0; i < 60; i++) t_rect((i * 137 + (int)(t_ms() / 40)) % CW, (i * 89 + (int)(t_ms() / (unsigned)(14 + i % 4 * 5))) % CH, 2 + i % 3, 2 + i % 3, 0xFFFFFF);
    mid(24, "RACE PEOPLE", 0xFFFFFF, 4); mid(92, "On Tandem, in browsers, and on iPhone and Mac: all on the same mountain", 0xE4EEFF, 1); t_rect_a(120, 122, CW - 240, 300, 0x0C1C38, 190); int y = 140;
#define L(s, c, k) (mid(y, s, c, k), y += 20 * k + 4)
    if (net_ == N_NONE) { L("This Tandem can't do that yet.", 0xFFD84A, 2); L("It comes with the next version, over Settings > Updates.", 0xFFFFFF, 1); L("In a browser it works already.", 0xBFD8F8, 1); }
    else if (net_ == N_OUT || net_ == N_ASK) { L("Not logged in", 0xFFD84A, 2); L("You need an account of Snow World: a name and a password,", 0xFFFFFF, 1); L("no email. The game never sees the password.", 0xFFFFFF, 1); y += 16; L(net_ == N_ASK ? "One moment..." : "Enter = log in", 0x7CFF8A, 2); }
    else if (net_ == N_CODE) { L("Open this page, log in, and type the code:", 0xFFFFFF, 1); y += 6; L("snow-world.jdj212223.workers.dev", 0xBFE4FF, 2); y += 10; L(code_, 0xFFD84A, 5); y += 6; L("The game goes on by itself after that.", 0xBFD8F8, 1); }
    else if (net_ == N_IN || net_ == N_JOINING) { t_fmt(b, sizeof b, "Hi %s!", myname[0] ? myname : "skier"); L(b, 0xFFD84A, 2); y += 8; L("Enter = open a room of your own", 0x7CFF8A, 1); y += 8; L("or type the 6 letters of a room:", 0xFFFFFF, 1); t_fmt(b, sizeof b, "%s%s", typein, tl < 6 && (t_ms() / 400) & 1 ? "_" : ""); y += 6; mid(y, tl || (t_ms() / 400) & 1 ? b : " ", 0xFFFFFF, 4); y += 76; L("Tab = log out", 0x8FA6C8, 1); }
    else { L("Your room", 0xBFD8F8, 1); L(room_, 0xFFD84A, 5); L("Tell your friends these 6 letters.", 0xFFFFFF, 1); y += 6; t_fmt(b, sizeof b, "%s (you)%s", myname[0] ? myname : "you", host_ ? "  host" : ""); L(b, 0xFFFFFF, 1); y -= 4; for (int i = 0; i < npe && i < 5; i++) { t_fmt(b, sizeof b, "%s%s%s%s", pe[i].name, pe[i].host ? "  host" : "", pe[i].race ? "  skis " : "", pe[i].race && pe[i].run >= 0 ? DEF[pe[i].run].title : ""); L(b, 0xFFFF90, 1); y -= 4; } if (!npe) L("Nobody else is here yet. The six ski with you until then.", 0x8FA6C8, 1); mid(398, starts_ ? "Esc = choose a run      C = chat      Tab = leave" : "The host starts the race.   C = chat   Tab = leave", 0x7CFF8A, 1); }
    if (note[0]) mid(net_ == N_ROOM ? 376 : 390, note, 0xFFB0A0, 1); chatbox(CH - 62, 24);
}
static void go_(int k) { if (net_ == N_ROOM && npe) { if (starts_) { char b[60]; t_fmt(b, sizeof b, "{\"t\":\"race\",\"run\":\"%s\"}", DEF[k].id); netdo("@net:send", b); } else begin(k); } else begin(k); }
static void keys(void) {
    int e[4]; while (t_event(e)) {
        int k = e[1]; if (e[0] == T_EV_CLICK) { if (mode == MENU) { if (e[1] < 360 && e[2] > 88 && e[2] < 88 + 16 * 23) { int i = top_ + (e[2] - 88) / 23; if (i == sel) go_(sel); else if (i < 25) sel = i; } else if (e[1] > 380 && e[2] > 420) go_(sel); else if (e[1] > 560 && e[2] < 42) mode = ONLINE; } else if (mode == DONE) mode = MENU, place(0, 0); continue; } if (e[0] != T_EV_KEY) continue; if (k == '\r') k = T_ENTER; if (k == 127) k = T_BACKSPACE;
        if (typing) { if (k == T_ESC) typing = 0; else if (k == T_BACKSPACE) { if (tl) typein[--tl] = 0; } else if (k == T_ENTER) { if (tl) { static char b[240]; b[0] = 0; put(b, sizeof b, ""); t_fmt(b, 24, "{\"t\":\"chat\",\"text\":\""); put(b, 230, typein); int n = strlen(b); b[n++] = '"'; b[n++] = '}'; b[n] = 0; netdo("@net:send", b); said("You", typein); } typing = tl = 0; typein[0] = 0; } else if (k >= 32 && k < 127 && tl < 80) typein[tl++] = (char)k, typein[tl] = 0; continue; }
        if (k >= 'A' && k <= 'Z') k += 32; if (net_ == N_ROOM && k == 'c' && mode != LOAD) { typing = 1; tl = 0; typein[0] = 0; continue; }
        if (mode == ONLINE) {
            if (k == T_ESC) { mode = MENU; tl = 0; typein[0] = 0; } else if (net_ == N_OUT) { if (k == T_ENTER || k == ' ') { net_ = N_ASK; note[0] = 0; key_[0] = 0; post("/api/game/start", "{}", W_START); } }
            else if (net_ == N_IN) { char u = (char)(k >= 'a' && k <= 'z' ? k - 32 : k); if (k == T_TAB) { post("/api/logout", "{}", W_BEST); key_[0] = 0; t_save("key", key_, sizeof key_); net_ = N_OUT; } else if (k == T_BACKSPACE) { if (tl) typein[--tl] = 0; } else if (k == T_ENTER) { if (!tl) str2(note, "Opening...", sizeof note), post("/api/room", "{}", W_ROOM); } else if (((u >= 'A' && u <= 'Z') || (u >= '2' && u <= '9')) && tl < 6) { typein[tl++] = u; typein[tl] = 0; if (tl == 6) { join(typein); tl = 0; typein[0] = 0; } } }
            else if (net_ == N_ROOM) { if (k == T_TAB) leave(""); else if (k == T_ENTER) mode = MENU; } continue; }
        if (mode == MENU) { if (k == T_UP || k == 'w') sel = (sel + 24) % 25; else if (k == T_DOWN || k == 's') sel = (sel + 1) % 25; else if (k == T_ENTER || k == ' ') go_(sel); else if (k == 'o') { mode = ONLINE; tl = 0; typein[0] = 0; note[0] = 0; if (net_ == N_IN && !waits_) post("/api/me", "{}", W_ME); } else if (k == T_ESC) t_quit(); continue; }
        if (mode == LOAD) continue; if (k == T_ESC) { mode = MENU; place(0, 0); continue; } if (k == 't') tuckon = !tuckon; if (k == 'm') mousey = !mousey; if (k == 'p' && mode == RACE) robot = !robot, helped = 1; if (mode == DONE && k == T_ENTER && !(net_ == N_ROOM && npe && !starts_)) go_((int)(run - runs));
    }
}
TEXPORT("start") void start(void) { t_window(CW, CH, "Snow World"); t_load("best", best, sizeof best); t_log("snowworld: started"); char o[2] = ""; if (t_asset("@net:ok", o, 0) == 1) { net_ = N_OUT; if (t_load("key", key_, sizeof key_) > 0) { key_[sizeof key_ - 1] = 0; if (key_[0]) net_ = N_IN, post("/api/me", "{}", W_ME); } } }
TEXPORT("frame") void frame(int ms) {
    if (mode == LOAD) { for (int i = 0; i < 3 && ready < 25; i++) build(ready++); t_clear(0x4F9BE8); mid(170, "SNOW WORLD", 0xFFFFFF, 5); mid(280, "Building the mountain...", 0xFFFFFF, 1); t_rect(234, 310, 300, 10, 0x2A5FA0); t_rect(234, 310, 12 * ready, 10, 0xFFFFFF); if (ready == 25) mode = MENU; return; }
    nettick(ms / 1000.0); if (called >= 0) { int k = called; called = -1; sel = k; begin(k); } keys(); if (mode == MENU) { menu(); return; } if (mode == ONLINE) { online(); return; } if (mode == LOAD) return;
    double dt = ms / 1000.0; if (dt > .2) dt = .2; rest += dt; while (rest >= .05) { rest -= .05; step(); } 
#ifdef TEST_SKIP
    if (TEST_SKIP) return;
#endif
    picture(dt); hud();
    /* Under 11 pictures a second: try a coarser one. If that doesn't make it faster, something else is slow, and the fine one comes back for good. */
    spent += (unsigned)ms; if (++drawn == 60) {
        int gap = (int)(spent / 60), want = SC; char b[70]; if (!told) t_fmt(b, sizeof b, "snowworld: a picture every %d ms", gap), t_log(b); told = 1; spent = 0; drawn = 0;
        if (trial) { if (gap > trial * 85 / 100) want = SC - 1, fixed = 1; trial = 0; } else if (!fixed && gap > 90 && SC < 4) want = SC + 1, trial = gap;
        if (want != SC) { SC = want; FW = CW / SC & ~3; FH = CH / SC; t_fmt(b, sizeof b, "snowworld: %d ms, pixels of %d now", gap, SC); t_log(b); }
    }
}
