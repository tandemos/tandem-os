/* The Great Mountain and how skiing works: Mountain.swift and Skier.swift of Snow World, line by line. One is one meter, 20 ticks are a second. */
#include "slopes.h"
#define PI 3.14159265358979323846
#define TOPY 1960.0
#define BASEY 90.0
static double flo(double x) { return __builtin_floor(x); }
static double sq(double x) { return __builtin_sqrt(x); }
static double ab(double x) { return __builtin_fabs(x); }
static double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static double mx(double a, double b) { return a > b ? a : b; }
static double mn(double a, double b) { return a < b ? a : b; }
static double mixd(double t, double a, double b) { return a + (b - a) * t; }
static double soft(double t) { t = cl(t, 0, 1); return t * t * (3 - 2 * t); }
static double sn(double x) {
    x -= 2 * PI * flo(x / (2 * PI) + .5); if (x > PI / 2) x = PI - x; else if (x < -PI / 2) x = -PI - x; double q = x * x;
    return x * (1 + q * (-1.0 / 6 + q * (1.0 / 120 + q * (-1.0 / 5040 + q * (1.0 / 362880 + q * (-1.0 / 39916800 + q / 6227020800.0))))));
}
static double cs(double x) { return sn(x + PI / 2); }
static double atn(double x) {                         /* halved twice, then the series */
    int inv = ab(x) > 1; double v = inv ? 1 / x : x; v = v / (1 + sq(1 + v * v)); v = v / (1 + sq(1 + v * v)); double q = v * v;
    v = 4 * v * (1 + q * (-1.0 / 3 + q * (1.0 / 5 + q * (-1.0 / 7 + q * (1.0 / 9 + q * (-1.0 / 11 + q / 13)))))); return inv ? (x > 0 ? PI / 2 : -PI / 2) - v : v;
}
static double at2(double y, double x) { if (x > 0) return atn(y / x); if (x < 0) return atn(y / x) + (y >= 0 ? PI : -PI); return y > 0 ? PI / 2 : y < 0 ? -PI / 2 : 0; }
static double ex(double x) { if (x < -700) return 0; double k = flo(x / 0.6931471805599453 + .5), r = x - k * 0.6931471805599453, s = 1, t = 1; for (int i = 1; i < 14; i++) t *= r / i, s += t; union { double d; long long i; } u; u.i = ((long long)k + 1023) << 52; return s * u.d; }
static double th(double x) { if (x > 20) return 1; if (x < -20) return -1; double e = ex(2 * x); return (e - 1) / (e + 1); }
static double hyp(double a, double b) { return sq(a * a + b * b); }
static double wrap(double a) { return a - PI * 2 * flo(a / (PI * 2) + .5); }
static double wrapd(double a) { return a - 360 * flo(a / 360 + .5); }

typedef struct { const Def *d; double angle, length, drop, finish, end; float *turn, *high, *steep; int n; } Run;
static Run runs[25]; static float pool[360000]; static int pooled, ready;
static double dn(const short *d, int n, double f) {   /* smooth through all the measured heights, never uphill between two of them (Fritsch and Carlson) */
    int i = (int)f; if (i < 0) i = 0; if (i > n - 2) i = n - 2; double t = f - i, a = d[i] / 10.0, b = d[i + 1] / 10.0, m = b - a, p = i > 0 ? a - d[i - 1] / 10.0 : m, q = i + 2 < n ? d[i + 2] / 10.0 - b : m;
    double u = p * m <= 0 ? 0 : 2 * p * m / (p + m), v = q * m <= 0 ? 0 : 2 * q * m / (q + m), t2 = t * t, t3 = t2 * t; return a * (2 * t3 - 3 * t2 + 1) + u * (t3 - 2 * t2 + t) + b * (3 * t2 - 2 * t3) + v * (t3 - t2);
}
static short made[600];
static void build(int k) {
    Run *q = &runs[k]; const Def *D = &DEF[k]; const short *d = D->down; int nd = D->n; q->d = D; q->angle = D->slot * PI * 2 / 25;
    if (!d) {
        nd = (int)flo(D->len / 25 + .5) + 1; static double h[600]; h[0] = 0;
        for (int i = 1; i < nd; i++) { double f = (i - .5) / (nd - 1) * (D->ns - 1); int j = (int)f; if (j > D->ns - 2) j = D->ns - 2; double t = f - (int)f; t = t * t * (3 - 2 * t); h[i] = h[i - 1] + (D->shape[j] * (1 - t) + D->shape[j + 1] * t) * mn(1, .35 + i * .1); }
        for (int i = 0; i < nd; i++) made[i] = (short)flo(h[i] / h[nd - 1] * D->drop * 10 + .5);
        d = made;
    }
    q->length = D->step * (nd - 1); q->drop = d[nd - 1] / 10.0; int n = (int)q->length + 900; q->n = n; q->turn = pool + pooled; q->high = q->turn + n; q->steep = q->high + n; pooled += 3 * n;
    double s = 0, line = 0, phase = D->slot * 2.4, before = 0;
    for (int r = 0; r < n; r++) {
        double v = r, tu;
        if (D->turns > .3) { double wide = cl(v * .085, 14, q->length > 9000 ? 330 : 60 + q->length * .03); phase += D->turns / wide; tu = q->angle + wide * mn(1, v / 160) * (sn(phase) + .1 * sn(phase * 2.7 + 1)) / mx(1, v); }
        else tu = q->angle + D->swing * th(v * .06 / D->swing) / mx(1, v) * (sn(v / D->wave) + .4 * sn(v / (D->wave * .37) + 1.7) * mn(1, v / 400));
        if (r > 16) { double a = tu - before, m = v - .5; s += sq(1 + a * a * m * m); }
        before = tu; q->turn[r] = (float)tu; if (line == 0 && s >= q->length) line = v;
        q->high[r] = (float)(s <= q->length ? TOPY - dn(d, nd, s / D->step) : TOPY - q->drop - 4 * (1 - ex((q->length - s) / 90)));
    }
    q->finish = line; q->end = line + 60; for (int r = 0; r < n; r++) q->steep[r] = (q->high[r < 10 ? 0 : r - 10] - q->high[r + 10 > n - 1 ? n - 1 : r + 10]) / 20;
}
static double look1(const float *t, int n, double r) { if (r <= 0) return t[0]; int i = (int)r; if (i >= n - 1) return t[n - 1]; double q = r - i; return t[i] * (1 - q) + t[i + 1] * q; }
static double rat(const Run *q, double r) { return look1(q->turn, q->n, r); }
static double rline(const Run *q, double r) { return look1(q->high, q->n, r); }
static double rsteep(const Run *q, double r) { return look1(q->steep, q->n, r); }
#define GREEN 0
static int is(const Run *q, int k) { return q == &runs[k]; }
#define HEADPAT 20
#define MIDNIGHT 23
#define DRAGON 24
static double calm(const Run *q) { return is(q, GREEN) ? 900 : is(q, HEADPAT) ? 400 : 150; }
static double wildat(const Run *q, double r) { return is(q, GREEN) ? mixd(cl((r - 800) / 150, 0, 1), .35, q->d->wild) : q->d->wild; }
static int hard(const Run *q) { double s = q->drop / q->length + (q->d->wild - 1) * .22 + (q->length > 9000 ? .12 : 0); return s < .21 ? 1 : s < .31 ? 2 : s < .40 ? 3 : 4; }

static double hash(int x, int z, int s) { unsigned h = (unsigned)x * 374761393u + (unsigned)z * 668265263u + (unsigned)s * 1274126177u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (double)(h & 0xFFFFFF) / 0xFFFFFF; }
static double noise(double x, double z, int seed) {
    double fx = flo(x), fz = flo(z); int i = (int)fx, k = (int)fz; double u = x - fx, v = z - fz, g[4];
    for (int c = 0; c < 4; c++) { int a = c & 1, b = c >> 1; double t = hash(i + a, k + b, seed) * 2 * PI; g[c] = cs(t) * (u - a) + sn(t) * (v - b); }
    double s = u * u * u * (u * (u * 6 - 15) + 10), t = v * v * v * (v * (v * 6 - 15) + 10); return mixd(t, mixd(s, g[0], g[1]), mixd(s, g[2], g[3])) * 1.5;
}
static double fbm(double x, double z, double size, int oct, int seed) { double a = 1, f = 1 / size, s = 0, n = 0; for (int o = 0; o < oct; o++) { s += noise(x * f, z * f, seed + o) * a; n += a; a *= .5; f *= 2; } return s / n; }
static double ridged(double x, double z) { double a = 1, f = 1.0 / 900, s = 0, n = 0; for (int o = 0; o < 4; o++) { s += (1 - ab(noise(x * f, z * f, 11 + o)) * 2) * a; n += a; a *= .5; f *= 2; } return s / n; }
/* The run here or the closest one, and how far from its middle in half widths: under 1 is on it. */
static const Run *spot(double x, double z, double *side, double *rr) { double r = hyp(x, z), a = at2(z, x), near = 1e9; const Run *best = runs; for (int i = 0; i < 25; i++) { double d = wrap(a - rat(&runs[i], r)) * r / runs[i].d->half; if (ab(d) < ab(near)) near = d, best = &runs[i]; } *side = near; *rr = r; return best; }
static double fmd(double a, double b) { return a - b * flo(a / b); }
static double kicker(const Run *q, double r, double side) {
    const Def *D = q->d; if (D->jumps < .35) return 0; double gap = (260 - D->wild * 60) / mn(1.7, mx(.6, D->jumps)), on = r + (double)(q - runs) * 57, at = fmd(on, gap); if (r - at < calm(q) || r > q->end - 260 || ab(side) > .62) return 0;
    double len = 12 + D->wild * 6, might = cl((rsteep(q, r - at) - .1) / .12, 0, 1), high = (1.6 + D->wild * 2.6) * might * cl(D->jumps, .6, 1.35); if (at <= len) return high * soft(at / len);
    double hole = 9 + D->wild * 5, u = (at - len) / hole; if (u >= 1 || (int)(on / gap) % 3 != 2) return 0; return -4.5 * might * soft(u * 7) * (1 - soft((u - .3) / .7)) * soft((.62 - ab(side)) / .12);
}
static double moguls(const Run *q, double r, double side) { double lng = mn(500, 110 * mx(1, q->d->bumps)), at = fmd(r + (double)(q - runs) * 131, 640); if (at > lng || r - at < calm(q) || r > q->end - 200) return 0; return .42 * soft(at / 14) * soft((lng - at) / 14) * soft((1 - ab(side)) / .2) * sn(r / 1.7) * cs(side * q->d->half / 1.6); }
static double height(double x, double z) {
    double r = hyp(x, z), a = at2(z, x); if (r < 14) return TOPY + 1;
    const Run *run = runs, *one = runs, *two = runs; double side = 1e9, d1 = 9, d2 = 9;
    for (int i = 0; i < 25; i++) { const Run *q = &runs[i]; double d = wrap(a - rat(q, r)), w = d * r / q->d->half, e = ab(d); if (ab(w) < ab(side)) side = w, run = q; if (e < d1) two = one, d2 = d1, one = q, d1 = e; else if (e < d2) two = q, d2 = e; }
    double w = soft((d1 / (d1 + d2) - .22) / .56), up = mixd(w, cl(1 - r / one->end, 0, 1), cl(1 - r / two->end, 0, 1)), off = ab(side), cal = cl((r - 14) / 60, 0, 1), wild = soft((off - 1) / 1.6), all = mixd(w, rline(one, r), rline(two, r)), flat = cl(rsteep(run, r) / .16, .12, 1);
    double roll = (is(run, DRAGON) ? sn(r / 31) * 3.4 : 0) * cal * flat + (sn(r / 23) * .9 + fbm(x, z, 70, 2, 71) * 1.6) * wildat(run, r) * flat, bank = off < 2.6 ? cl((off - .72) / .6, 0, 1) * (3.2 + mn(2, run->d->turns)) * cl((run->end - r) / 20, 0, 1) : 0;
    double ground = off < 1 ? roll + bank + kicker(run, r, side) + moguls(run, r, side) : roll + bank, fre = 0;
    if (wild > 0) { double m = rat(one, r), far = d1 * r / mn(260, r * .35); fre = (ridged(x, z) - ridged(cs(m) * r, sn(m) * r) * ex(-far * far)) * 105 * up + fbm(x, z, 120, 4, 31) * 26 * (.25 + up) + fbm(x, z, 18, 2, 51) * 2.4; }
    return cl(all + mixd(wild, ground, fre) * cal, BASEY - 60, 2020);
}
static int icy(double x, double z) { double s, r; const Run *q = spot(x, z, &s, &r); return ab(s) < 1 && r > 120 && noise(x / 22, z / 22, 301) > .62 - q->d->ice * 1.1; }
/* A spruce in this 8 by 8 cell, never on a run. Asked for again and again, so the answers are kept. */
typedef struct { int cx, cz; float x, y, z, tall; } Tree;
static Tree cells[16384];
static const Tree *tree(int cx, int cz) {
    Tree *t = &cells[((unsigned)cx * 73u + (unsigned)cz * 151u) & 16383]; if (t->cx == cx && t->cz == cz && t->tall != 0) return t->tall > 0 ? t : 0;
    t->cx = cx; t->cz = cz; t->tall = -1; if (hash(cx, cz, 201) > .62) return 0;
    double x = cx * 8 + hash(cx, cz, 202) * 8, z = cz * 8 + hash(cx, cz, 203) * 8, s, r; const Run *q = spot(x, z, &s, &r); if (ab(s) < 1.55 || r < 60 || r > q->end + 400) return 0;
    double h = height(x, z); if (h > q->d->trees + noise(x / 160, z / 160, 91) * 50 || ab(height(x + 2, z) - h) > 3.4 || ab(height(x, z + 2) - h) > 3.4) return 0;
    t->x = (float)x; t->y = (float)h; t->z = (float)z; t->tall = (float)(6 + hash(cx, cz, 204) * 7); return t;
}

/* ---------------------------------------------------------------- the skier */
#define G 0.038
typedef struct { int tuck, brake, left, right, jump; double look; } In;
enum { E_NONE, E_JUMP, E_LAND, E_HARD, E_WOBBLE, E_BAD, E_TRICK, E_SCRAPE };
typedef struct { double x, y, z, vx, vy, vz, yaw, lean, spin, flip, wobble, carve, tumble; int air, charge, lastair, grounded, points, down; char trick[40]; } Skier;
static double speed(const Skier *s) { return sq(s->vx * s->vx + s->vz * s->vz); }
static double kmh(const Skier *s) { return sq(s->vx * s->vx + s->vy * s->vy + s->vz * s->vz) * 72; }
static double homein(double a, double full) { double to = flo(ab(a / full) + .5) * (a < 0 ? -1 : 1) * full, d = to - a; return ab(d) < full * .3 ? a + cl(d, -9, 9) : a; }
static int ski(Skier *s, In i) {
    double e = .8, gx = (height(s->x + e, s->z) - height(s->x - e, s->z)) / (2 * e), gz = (height(s->x, s->z + e) - height(s->x, s->z - e)) / (2 * e), v = speed(s); int out = E_NONE;
    double side = (i.right ? 1 : 0) - (i.left ? 1 : 0); s->lean += (side - s->lean) * .22;
    if (s->grounded) {
        int ice = icy(s->x, s->z); double steep = 1 + gx * gx + gz * gz; s->vx -= G * gx / steep; s->vz -= G * gz / steep;
        double rate = cl(11 - v * 3.4, 2.4, 11) * 1.25 * (ice ? .6 : 1), d = wrapd(i.look + s->lean * 38 - s->yaw); s->yaw += cl(d, -rate, rate); s->yaw += sn(s->wobble * 40 + s->x * 3) * s->wobble * 4;
        double fx = -sn(s->yaw * PI / 180), fz = cs(s->yaw * PI / 180), along = s->vx * fx + s->vz * fz, sx = s->vx - fx * along, sz = s->vz - fz * along, slip = hyp(sx, sz), lost = slip * (ice ? .06 : .24);
        along = (along < 0 ? -1 : 1) * sq(along * along + (slip * slip - (slip - lost) * (slip - lost)) * .93); double left = slip > 1e-9 ? (slip - lost) / slip : 0; s->vx = fx * along + sx * left; s->vz = fz * along + sz * left; s->carve = slip * 1.6 + ab(d) * v * .012;
        v = speed(s); double drag = (ice ? .0003 : .0012) + .0033 * v * v * (i.tuck ? .52 : 1) + (i.brake ? (.018 + .03 * v) * (ice ? .3 : 1) : 0), f = v > 1e-6 ? mx(0, v - drag) / v : 0; s->vx *= f; s->vz *= f;
        if (i.tuck && v < .5) s->vx += fx * .03, s->vz += fz * .03;           /* poling */
        double limit = 2.45, before = s->wobble; s->wobble = cl(s->wobble + (v > limit ? (v - limit) * .055 * (i.tuck ? .6 : 1) * (1 + ab(s->lean)) : -.035) - (i.brake ? .05 : 0), 0, 1.2); if (s->wobble >= 1 && before < 1) return E_WOBBLE;
        if ((i.brake && v > .5) || s->carve > .55) out = E_SCRAPE;
        int pop = !i.jump && s->charge > 0; double power = .3 + (s->charge < 14 ? s->charge : 14) * .032; s->charge = i.jump ? s->charge + 1 : 0; s->x += s->vx; s->z += s->vz; double now = height(s->x, s->z), follow = now - s->y;
        if (pop) s->vy = mx(s->vy, 0) * .9 + power, s->grounded = 0; else if (follow < s->vy - .168 && v > .45) s->grounded = 0;      /* the ground drops away faster than one falls */
        if (s->grounded) { s->vy = mixd(.55, s->vy, cl(follow, -4, 1.6)); s->y = now; s->air = 0; return out; }
        s->y += s->vy; s->air = 1; s->spin = s->flip = 0; if (s->y < now) s->y = now; return E_JUMP;
    }
    s->air++; s->vy = (s->vy - .058) * .996; s->vx *= .9985; s->vz *= .9985; s->charge = 0; s->wobble = mx(0, s->wobble - .05);
    if (i.jump) s->spin += side * 13, s->flip += ((i.tuck ? 1 : 0) - (i.brake ? 1 : 0)) * 12.5; else if (s->air > 3) s->spin = homein(s->spin, 180), s->flip = homein(s->flip, 360);
    s->yaw += cl(wrapd(i.look - s->yaw), -4, 4); s->carve = 0; s->x += s->vx; s->y += s->vy; s->z += s->vz; double now = height(s->x, s->z); if (s->y > now) return E_NONE;
    double ground = gx * s->vx + gz * s->vz, hit = ground - s->vy; s->y = now; s->grounded = 1; s->lastair = s->air; s->air = 0; double upside = ab(wrapd(s->flip)), across = ab(wrapd(s->spin)); if (across > 90) across = 180 - across;
    int flips = (int)flo(ab(s->flip) / 360 + .5), half = (int)flo(ab(s->spin) / 180 + .5); double f = s->flip; s->vy = ground; s->flip = s->spin = 0; if (upside > 62 || across > 58 || hit > 1.8) return E_BAD;
    s->trick[0] = 0; s->points = 0;
    if (flips > 0 || half > 0 || s->lastair > 34) {
        char *t = s->trick; if (flips > 3) t += t_fmt(t, 8, "%dx ", flips); else if (flips > 1) t += t_fmt(t, 10, "%s", flips == 2 ? "DOUBLE " : "TRIPLE "); if (flips) t += t_fmt(t, 14, "%s", f > 0 ? "FRONTFLIP " : "BACKFLIP "); if (half) t += t_fmt(t, 8, "%d", half * 180);
        if (t == s->trick) t_fmt(t, 10, "HUGE AIR"); s->points = flips * 400 + half * 150 + s->lastair * 4;
    }
    if (hit > .95) { s->vx *= .86; s->vz *= .86; s->wobble = mn(.7, s->wobble + .35); return E_HARD; }
    return s->points > 0 ? E_TRICK : E_LAND;
}
static void fall(Skier *s, double k) { s->down = (int)cl(16 + k * .22, 20, 70); s->wobble = 0; s->charge = 0; s->spin = s->flip = 0; }
static int slide(Skier *s) {                          /* 1 when it is over */
    s->down--; s->tumble += 18 + kmh(s) * .12; double e = .8; s->vx = (s->vx - .02 * (height(s->x + e, s->z) - height(s->x - e, s->z)) / 1.6) * .955; s->vz = (s->vz - .02 * (height(s->x, s->z + e) - height(s->x, s->z - e)) / 1.6) * .955; s->vy -= .06; s->x += s->vx; s->y += s->vy; s->z += s->vz;
    double now = height(s->x, s->z); if (s->y <= now) { s->vy = s->vy < -.3 ? -s->vy * .3 : 0; s->y = now; s->grounded = 1; } else s->grounded = 0;
    if (s->down == 0) { s->grounded = 1; s->tumble = 0; s->y = now; s->vy = 0; return 1; } return 0;
}
static int trunk(const Skier *s) { int cx = (int)flo(s->x / 8), cz = (int)flo(s->z / 8); for (int a = cx - 1; a <= cx + 1; a++) for (int b = cz - 1; b <= cz + 1; b++) { const Tree *t = tree(a, b); if (t && hyp(t->x - s->x, t->z - s->z) < .75 && s->y < t->y + t->tall * .8) return 1; } return 0; }
static void clearof(Skier *s) { int cx = (int)flo(s->x / 8), cz = (int)flo(s->z / 8); for (int a = cx - 1; a <= cx + 1; a++) for (int b = cz - 1; b <= cz + 1; b++) { const Tree *t = tree(a, b); if (!t) continue; double dx = s->x - t->x, dz = s->z - t->z; if (hyp(dx, dz) < 1.6) { double fx = -sn(s->yaw * PI / 180), fz = cs(s->yaw * PI / 180), k = dx * -fz + dz * fx >= 0 ? 1 : -1; s->x = t->x - fz * k * 1.7; s->z = t->z + fx * k * 1.7; s->y = height(s->x, s->z); } } }
static void rpoint(const Run *q, double r, double *x, double *z) { double a = rat(q, r); *x = cs(a) * r; *z = sn(a) * r; }
static void putat(Skier *s, const Run *q, double r, double side) { double a = rat(q, r), x, z; rpoint(q, r, &x, &z); s->x = x - sn(a) * side; s->z = z + cs(a) * side; s->y = height(s->x, s->z); s->vx = s->vy = s->vz = 0; s->grounded = 1; s->down = 0; s->tumble = s->wobble = 0; s->charge = s->air = 0; s->spin = s->flip = 0; rpoint(q, r + 12, &x, &z); s->yaw = at2(-(x - s->x), z - s->z) * 180 / PI; }

typedef struct { double skill, nerve, side; int clock; } Pilot;
static In pilot(Pilot *p, const Skier *s, const Run *run) {
    p->clock++; In i = {0}; double r = hyp(s->x, s->z), v = speed(s), ahead = r + 8 + v * (14 - p->skill * 3), a = rat(run, ahead), lane = (p->side + sn(p->clock / 90.0 + p->side * 9) * .12 * (1 - p->skill)) * run->d->half, tx = cs(a) * ahead - sn(a) * lane, tz = sn(a) * ahead + cs(a) * lane, want = at2(-(tx - s->x), tz - s->z) * 180 / PI; i.look = want;
    double go = at2(-s->vx, s->vz) * 180 / PI, off = v > .2 ? ab(wrapd(want - go)) : 0, b1 = rat(run, r + 20), b2 = rat(run, r + 55 + v * 24), bend = ab(wrap(b2 - b1)) * r / mx(20, 35 + v * 24);      /* how much the way turns soon */
    double edge = ab(wrap(at2(s->z, s->x) - rat(run, r))) * r / run->d->half, dare = (1.15 + p->nerve * 1.25) * cl(1.15 - bend * .9 - off / 90, .35, 1) * (edge > .85 ? .7 : 1); i.brake = v > dare; i.tuck = v < dare * .86 && off < 14 && s->grounded; if (off > 10) { double d = wrapd(want - s->yaw); i.left = d < -9; i.right = d > 9; } return i;
}
