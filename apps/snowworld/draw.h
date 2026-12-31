/* A small 3D engine for the processor: flat polygons, a depth for every pixel, fog. */
#define CW 768
#define CH 480
static unsigned fb[384 * 240 + 8]; static float zb[384 * 240 + 8]; static int SC = 2, FW = 384, FH = 240;
typedef struct { float x, y, z; } V;                   /* seen from the eye: right, up, ahead */
static double ex_, ey_, ez_, rx, rz, ux, uy, uz, dx_, dy_, dz_; static float foc = 180; static unsigned fogc = 0xC9DEF4; static float fogfar = 1100, bright = 1;
static void eye(double x, double y, double z, double tx, double ty, double tz, double fov) {
    ex_ = x; ey_ = y; ez_ = z; double a = tx - x, b = ty - y, c = tz - z, l = sq(a * a + b * b + c * c); dx_ = a / l; dy_ = b / l; dz_ = c / l; l = hyp(dx_, dz_); rx = -dz_ / l; rz = dx_ / l;
    ux = -rz * dy_; uy = rz * dx_ - rx * dz_; uz = rx * dy_; if (uy < 0) ux = -ux, uy = -uy, uz = -uz; double h = fov * PI / 360; foc = (float)(FH / 2 / (sn(h) / cs(h)));
}
static V see(double x, double y, double z) { x -= ex_; y -= ey_; z -= ez_; V v = {(float)(x * rx + z * rz), (float)(x * ux + y * uy + z * uz), (float)(x * dx_ + y * dy_ + z * dz_)}; return v; }
static unsigned mix3(unsigned a, unsigned b, int k) { return (((a & 0xFF00FF) * (256 - k) + (b & 0xFF00FF) * k) >> 8 & 0xFF00FF) | (((a & 0xFF00) * (256 - k) + (b & 0xFF00) * k) >> 8 & 0xFF00); }
static unsigned lit(unsigned c, float l) { l *= bright; int k = (int)(l * 256); unsigned r = (c >> 16) * k >> 8, g = (c >> 8 & 255) * k >> 8, b = (c & 255) * k >> 8; if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; return r << 16 | g << 8 | b; }
static unsigned fogged(unsigned c, float z) { float k = z / fogfar; if (k > 1) k = 1; return mix3(c, fogc, (int)(k * k * (3 - 2 * k) * 250)); }
/* A flat polygon of 3 to 6 corners. bias pulls it closer, for things painted on the snow. */
static void poly(const V *p, int n, unsigned c, float bias) {
    V q[10]; int m = 0; const float N = .35f;
    for (int i = 0; i < n; i++) { V a = p[i], b = p[(i + 1) % n]; if (a.z >= N) q[m++] = a; if ((a.z >= N) != (b.z >= N)) { float t = (N - a.z) / (b.z - a.z); V v = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, N}; q[m++] = v; } }
    if (m < 3) return; float X[10], Y[10], I[10], lo = 1e9f, hi = -1e9f, le = 1e9f, ri = -1e9f; for (int i = 0; i < m; i++) { float k = 1 / q[i].z; I[i] = k * bias; X[i] = FW * .5f + q[i].x * k * foc; Y[i] = FH * .5f - q[i].y * k * foc; if (Y[i] < lo) lo = Y[i]; if (Y[i] > hi) hi = Y[i]; if (X[i] < le) le = X[i]; if (X[i] > ri) ri = X[i]; }
    if (hi < 0 || lo >= FH || ri < 0 || le >= FW) return; float A = 0, B = 0, det = 0;
    for (int i = 1; i + 1 < m; i++) { float x1 = X[i] - X[0], y1 = Y[i] - Y[0], x2 = X[i + 1] - X[0], y2 = Y[i + 1] - Y[0], d = x1 * y2 - x2 * y1; if (t_abs(d) > t_abs(det)) { det = d; float i1 = I[i] - I[0], i2 = I[i + 1] - I[0]; A = (i1 * y2 - i2 * y1) / d; B = (x1 * i2 - x2 * i1) / d; } }
    if (t_abs(det) < .02f) return; int y0 = lo < 0 ? 0 : (int)(lo + .5f), y1 = hi > FH ? FH : (int)(hi + .5f); float C = I[0] - A * X[0] - B * Y[0];
    for (int y = y0; y < y1; y++) {
        float v = y + .5f, a = 1e9f, b = -1e9f; for (int i = 0; i < m; i++) { int j = i + 1 == m ? 0 : i + 1; float p0 = Y[i], p1 = Y[j]; if ((p0 <= v) == (p1 <= v)) continue; float x = X[i] + (X[j] - X[i]) * (v - p0) / (p1 - p0); if (x < a) a = x; if (x > b) b = x; }
        int x0 = a < 0 ? 0 : (int)(a + .5f), x1 = b > FW ? FW : (int)(b + .5f); if (x0 >= x1) continue; float z = A * (x0 + .5f) + B * v + C; float *d = zb + y * FW + x0, *e = zb + y * FW + x1; unsigned *o = fb + y * FW + x0;
        for (; d < e; d++, o++, z += A) if (z > *d) { *d = z; *o = c; }
    }
}
/* Upright, always facing the eye: trees, poles, snowflakes. x and y are meters from the point. */
static void card(V p, float x0, float y0, float x1, float y1, unsigned c) {
    if (p.z < .6f) return; float k = foc / p.z, iz = 1 / p.z; int a = (int)(FW * .5f + (p.x + x0) * k + .5f), b = (int)(FW * .5f + (p.x + x1) * k + .5f), t = (int)(FH * .5f - (p.y + y1) * k + .5f), u = (int)(FH * .5f - (p.y + y0) * k + .5f);
    if (b == a) b++; if (u == t) u++; if (a < 0) a = 0; if (t < 0) t = 0; if (b > FW) b = FW; if (u > FH) u = FH; for (int y = t; y < u; y++) { float *d = zb + y * FW; unsigned *o = fb + y * FW; for (int x = a; x < b; x++) if (iz > d[x]) d[x] = iz, o[x] = c; }
}
/* A turned box. m: three axes and a place, all in the world. */
typedef struct { double a[3], b[3], c[3], p[3]; } M; static float turnside = 1;
static void axis(M *m, int k, double t) { double s = sn(t), c = cs(t); double *u = k == 0 ? m->b : k == 1 ? m->c : m->a, *v = k == 0 ? m->c : k == 1 ? m->a : m->b; for (int i = 0; i < 3; i++) { double x = u[i] * c + v[i] * s; v[i] = v[i] * c - u[i] * s; u[i] = x; } }
static M moved(const M *m, double x, double y, double z) { M o = *m; for (int i = 0; i < 3; i++) o.p[i] += m->a[i] * x + m->b[i] * y + m->c[i] * z; return o; }
static void box(const M *m, double x, double y, double z, double w, double h, double d, unsigned c) {   /* middle and size */
    M o = moved(m, x, y, z); V v[8]; for (int i = 0; i < 8; i++) { double s = i & 1 ? w / 2 : -w / 2, t = i & 2 ? h / 2 : -h / 2, u = i & 4 ? d / 2 : -d / 2; v[i] = see(o.p[0] + m->a[0] * s + m->b[0] * t + m->c[0] * u, o.p[1] + m->a[1] * s + m->b[1] * t + m->c[1] * u, o.p[2] + m->a[2] * s + m->b[2] * t + m->c[2] * u); }
    static const unsigned char F[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}}; 
    for (int f = 0; f < 6; f++) { const double *n = f < 2 ? m->a : f < 4 ? m->b : m->c; double g = f & 1 ? 1 : -1, l = .74 + .26 * g * (n[0] * .45 + n[1] * .8 + n[2] * .3); V a = v[F[f][0]], b = v[F[f][1]], e = v[F[f][2]]; float px = (b.y - a.y) * (e.z - a.z) - (b.z - a.z) * (e.y - a.y), py = (b.z - a.z) * (e.x - a.x) - (b.x - a.x) * (e.z - a.z), pz = (b.x - a.x) * (e.y - a.y) - (b.y - a.y) * (e.x - a.x); if ((px * a.x + py * a.y + pz * a.z) * turnside > 0) continue; V q[4] = {a, b, e, v[F[f][3]]}; poly(q, 4, fogged(lit(c, (float)l), a.z), 1.002f); }
}
