/* Tandem OS - Clawdcraft: a small world of blocks to dig in and build with. Every point of the picture is a look into the world, block by block, shared
 * between the processor's cores. All its own: no code, names or pictures of Minecraft are in here. The world is kept in Documents. */
#include "os.h"
double km_sin(double), km_cos(double);
#define X 96
#define Y 48
#define FILE_ "Clawdcraft.world"
enum { AIR, GRASS, DIRT, STONE, WOOD, LEAF, SAND, WATER, PLANK, BRICK, GLASS, CLAWD, NB };
static const char *const bn[] = {"", "Grass", "Dirt", "Stone", "Wood", "Leaves", "Sand", "Water", "Planks", "Bricks", "Glass", "Clawd"};
static u8 *wd; static u32 *tex, *can; static int cn; static u8 top[X][X]; static float x, y, z, vy, yaw, pitch; static int ground, pick = PLANK, changed, lx, ly; static u64 last; static struct { int k; u32 t; int rep; } held[8]; static int nheld; static struct { int hit, bx, by, bz, nx, ny, nz; } aim;
#define B(a, b, c) wd[((b) * X + (c)) * X + (a)]
static int at(int a, int b, int c) { return a < 0 || c < 0 || a >= X || c >= X || b < 0 ? STONE : b >= Y ? AIR : B(a, b, c); }
static int solid(int b) { return b != AIR && b != WATER; }
static u32 hs(int a, int b, int c) { u32 h = (u32)a * 374761393u + (u32)b * 668265263u + (u32)c * 2147483647u; h = (h ^ h >> 13) * 1274126177u; return h ^ h >> 16; }
static int hill(int a, int c) { int s = 0; for (int o = 0; o < 3; o++) { int g = 24 >> o, u = a / g, v = c / g, fu = a % g * 256 / g, fv = c % g * 256 / g; int p = (int)(hs(u, o, v) & 255), q = (int)(hs(u + 1, o, v) & 255), r = (int)(hs(u, o, v + 1) & 255), t = (int)(hs(u + 1, o, v + 1) & 255); fu = fu * fu / 256 * (768 - 2 * fu) / 256; fv = fv * fv / 256 * (768 - 2 * fv) / 256; int m = p + (q - p) * fu / 256, n = r + (t - r) * fu / 256; s += (m + (n - m) * fv / 256) >> o; } return 8 + s * 18 / 446; }
static void sky(int a, int c) { int b = Y - 1; while (b > 0 && (!solid(B(a, b, c)) || B(a, b, c) == GLASS)) b--; top[a][c] = (u8)b; }
static void fresh(void) {
    memset(wd, 0, X * X * Y); for (int a = 0; a < X; a++) for (int c = 0; c < X; c++) { int h = hill(a, c); for (int b = 0; b <= h; b++) B(a, b, c) = b < h - 3 ? STONE : b < h ? DIRT : h < 15 ? SAND : GRASS; for (int b = h + 1; b <= 13; b++) B(a, b, c) = WATER; }
    for (int i = 0; i < 90; i++) { int a = 3 + (int)(hs(i, 77, 1) % (X - 6)), c = 3 + (int)(hs(i, 78, 2) % (X - 6)), h = hill(a, c); if (h < 15 || B(a, h, c) != GRASS || B(a, h + 1, c)) continue; int t = 4 + (int)(hs(i, 79, 3) % 2); for (int d = -2; d <= 2; d++) for (int e = -2; e <= 2; e++) for (int f = t - 2; f <= t + 1; f++) if (d * d + e * e + (f - t + 1) * (f - t + 1) < 7 && !B(a + d, h + f, c + e)) B(a + d, h + f, c + e) = LEAF; for (int b = 1; b < t; b++) B(a, h + b, c) = WOOD; }
    for (int b = 0; b < 3; b++) for (int d = 0; d < 5; d++) if (b || d % 4 == 0 || d == 1 || d == 3) { int a = X / 2 + d, h = hill(X / 2, X / 2 + 6); B(a, h + 1 + b, X / 2 + 6) = CLAWD; }
}
static void paint(void) {                                                     /* the blocks' pictures, 16 by 16, made up from numbers: top, side */
    static const u32 base[NB] = {0, 0x6AA84F, 0x8A5F3C, 0x8C8C90, 0x6B4A2B, 0x3F7D3A, 0xE0CC8F, 0x3E78C8, 0xB88A55, 0xA5492F, 0xC9E6EE, 0xD97757};
    for (int b = 1; b < NB; b++) for (int f = 0; f < 2; f++) for (int v = 0; v < 16; v++) for (int u = 0; u < 16; u++) {
        u32 c = base[b]; int n = (int)(hs(u, b * 3 + f, v) % 34) - 17; if (b == GRASS && f && v > 3 + (int)(hs(u, 5, 5) % 3)) c = base[DIRT]; if (b == WOOD) { if (f) n = (u % 4 == 0 ? -22 : 4) + n / 3; else { int r = (u - 8) * (u - 8) + (v - 8) * (v - 8); c = r > 50 ? base[WOOD] : 0xB5905E; n = r / 8 % 2 ? -10 : 6; } } if (b == PLANK) n = (v % 4 == 3 ? -30 : 0) + n / 3; if (b == BRICK) { int o = v / 4 % 2 * 4; if (v % 4 == 3 || (u + o) % 8 == 7) c = 0xC9BFB5; n /= 2; } if (b == LEAF) n *= 2; if (b == WATER) n = (v + u / 3) % 5 == 0 ? 16 : n / 4; if (b == GLASS) { n = u == 0 || v == 0 || u == 15 || v == 15 ? -40 : (u + v) % 11 == 0 ? 20 : 0; }
        if (b == CLAWD) { n = 0; if (f && v > 4 && v < 9 && (u == 4 || u == 11)) c = 0x1B1410; } u32 q = 0; for (int s = 0; s < 24; s += 8) { int p = (int)(c >> s & 255) + n; q |= (u32)(p < 0 ? 0 : p > 255 ? 255 : p) << s; } tex[((b * 2 + f) * 16 + v) * 16 + u] = q; }
}
typedef struct { int hit, bx, by, bz, ax, neg; float t; } Ray;
static Ray ray(float ox, float oy, float oz, float dx, float dy, float dz, float max, int water) {
    Ray r = {0}; int p[3] = {(int)ox, (int)oy, (int)oz}, st[3]; float o[3] = {ox, oy, oz}, d[3] = {dx, dy, dz}, dt[3], n[3]; for (int i = 0; i < 3; i++) { float a = d[i] < 0 ? -d[i] : d[i]; if (a < 1e-5f) a = 1e-5f; dt[i] = 1 / a; st[i] = d[i] < 0 ? -1 : 1; n[i] = (d[i] < 0 ? o[i] - (float)p[i] : (float)p[i] + 1 - o[i]) * dt[i]; }
    for (int k = 0; k < 160; k++) { int a = n[0] < n[1] ? n[0] < n[2] ? 0 : 2 : n[1] < n[2] ? 1 : 2; float t = n[a]; if (t > max) return r; p[a] += st[a]; n[a] += dt[a]; if (p[a] < 0 || p[a] >= (a == 1 ? Y : X)) { if (a == 1 && p[a] >= Y && st[1] > 0) return r; if (a != 1 || p[a] < 0) return r; continue; } if (p[1] >= Y) continue; int b = B(p[0], p[1], p[2]); if (b && (b != WATER || water)) { r.hit = b; r.bx = p[0]; r.by = p[1]; r.bz = p[2]; r.ax = a; r.neg = st[a] > 0; r.t = t; return r; } } return r;
}
static struct { int w, h; float cy, sy, cp, sp, ex, ey, ez; int under; } V;
static u32 dim(u32 c, int s) { return (c >> 16 & 255) * (u32)s >> 8 << 16 | (c >> 8 & 255) * (u32)s >> 8 << 8 | (c & 255) * (u32)s >> 8; }
static u32 mixc(u32 a, u32 b, int t) { u32 r = 0; for (int s = 0; s < 24; s += 8) { int p = a >> s & 255, q = b >> s & 255; r |= (u32)(p + (q - p) * t / 256) << s; } return r; }
static void rows(void *a, int i) {
    (void)a; for (int r = i * 8; r < i * 8 + 8 && r < V.h; r++) for (int c = 0; c < V.w; c++) {
        float u = ((float)c - (float)V.w / 2) / (float)V.h * 1.5f, v = ((float)V.h / 2 - (float)r) / (float)V.h * 1.5f, y1 = v * V.cp + V.sp, z1 = V.cp - v * V.sp, dx = u * V.cy + z1 * V.sy, dz = z1 * V.cy - u * V.sy; int e = (int)(y1 * 200 + 40); if (e < 0) e = 0; if (e > 255) e = 255; u32 sk = mixc(0xCFE4F2, 0x4F8FD8, e), out = sk;
        Ray h = ray(V.ex, V.ey, V.ez, dx, y1, dz, 60, !V.under); if (h.hit) {
            float hx = V.ex + dx * h.t, hy = V.ey + y1 * h.t, hz = V.ez + dz * h.t; float fu = h.ax == 0 ? hz : hx, fv = h.ax == 1 ? hz : -hy; int iu = (int)((fu + 1024) * 16) & 15, iv = (int)((fv + 1024) * 16) & 15; u32 q = tex[((h.hit * 2 + (h.ax != 1)) * 16 + iv) * 16 + iu]; int s = h.ax == 1 ? h.neg ? 130 : 256 : h.ax == 0 ? 200 : 170;
            int nx = h.bx - (h.ax == 0 ? h.neg ? 1 : -1 : 0), nz = h.bz - (h.ax == 2 ? h.neg ? 1 : -1 : 0), ny = h.by - (h.ax == 1 ? h.neg ? 1 : -1 : 0); if (nx >= 0 && nz >= 0 && nx < X && nz < X && ny < top[nx][nz]) s = s * 150 / 256; if (aim.hit && h.bx == aim.bx && h.by == aim.by && h.bz == aim.bz && (iu == 0 || iv == 0 || iu == 15 || iv == 15)) s /= 3;
            out = dim(q, s); if (h.hit == WATER || h.hit == GLASS) { Ray g = ray(hx + dx * .01f, hy + y1 * .01f, hz + dz * .01f, dx, y1, dz, 30, 0); u32 under = g.hit && g.hit != GLASS ? dim(tex[((g.hit * 2) * 16 + 8) * 16 + 8], 190) : h.hit == WATER ? 0x2A5AA0 : sk; out = mixc(out, under, h.hit == WATER ? 110 : 190); } int f = (int)((h.t - 26) * 9); if (f > 0) out = mixc(out, sk, f > 256 ? 256 : f); }
        if (V.under) out = mixc(out, 0x2050A0, 130); can[r * V.w + c] = out; }
}
static int blocked(float a, float b, float c) { for (int i = 0; i < 12; i++) { float p = a + (i & 1 ? .28f : -.28f), q = c + (i & 2 ? .28f : -.28f), r = b + (i >> 2) * .85f; if (solid(at((int)(p + 64) - 64, (int)(r + 64) - 64, (int)(q + 64) - 64))) return 1; } return 0; }
static int down(int k) { for (int i = 0; i < nheld; i++) if (held[i].k == k) return 1; return 0; }
static void step(float dt) {
    for (int i = 0; i < nheld;) if (ticks - held[i].t > (held[i].rep ? 9u : 30u)) held[i] = held[--nheld]; else i++; float f = (float)(down('w') - down('s')), s = (float)(down('d') - down('a')), sp = 4.3f * dt; int wet = at((int)x, (int)(y + .5f), (int)z) == WATER; if (wet) sp *= .5f;
    if (down(K_LEFT)) yaw -= 1.9f * dt; if (down(K_RIGHT)) yaw += 1.9f * dt; if (down(K_UP)) pitch += 1.4f * dt; if (down(K_DOWN)) pitch -= 1.4f * dt; if (pitch > 1.5f) pitch = 1.5f; if (pitch < -1.5f) pitch = -1.5f; float cy = (float)km_cos(yaw), sy = (float)km_sin(yaw), dx = (f * sy + s * cy) * sp, dz = (f * cy - s * sy) * sp;
    if (!blocked(x + dx, y, z)) x += dx; else if (ground && dx != 0 && !blocked(x + dx, y + 1.02f, z) && !blocked(x, y + 1.02f, z)) { y += 1.02f; x += dx; } if (!blocked(x, y, z + dz)) z += dz; else if (ground && dz != 0 && !blocked(x, y + 1.02f, z + dz) && !blocked(x, y + 1.02f, z)) { y += 1.02f; z += dz; }
    vy -= (wet ? 6.f : 22.f) * dt; if (wet && vy < -2) vy = -2; if (down(' ')) { if (wet) vy = 3; else if (ground) vy = 7.6f; } float dy = vy * dt; if (dy < -.9f) dy = -.9f; ground = 0; if (!blocked(x, y + dy, z)) y += dy; else { if (dy < 0) { ground = 1; float fl = (float)((int)(y + dy + 64) - 63); if (fl > y + dy && fl <= y + .01f && !blocked(x, fl + .001f, z)) y = fl + .001f; } vy = 0; } if (y < -5) { x = z = X / 2; y = Y - 3; vy = 0; }
}
static void dig(int put) {
    if (!aim.hit) return; int a = aim.bx, b = aim.by, c = aim.bz; if (put) { a += aim.nx; b += aim.ny; c += aim.nz; if (a < 0 || b < 0 || c < 0 || a >= X || b >= Y || c >= X || solid(B(a, b, c))) return; int o = B(a, b, c); B(a, b, c) = (u8)pick; if (solid(pick) && blocked(x, y, z)) { B(a, b, c) = (u8)o; return; } } else { if (!b) return; B(a, b, c) = (u8)(b <= 13 && (at(a + 1, b, c) == WATER || at(a - 1, b, c) == WATER || at(a, b, c + 1) == WATER || at(a, b, c - 1) == WATER || at(a, b + 1, c) == WATER) ? WATER : AIR); } sky(a, c); changed = 1; redraw = 1;
}
static void keep(void) { if (!wd || !changed) return; int d = fs_resolve("/Users/clawd/Documents", 0); if (d < 0) return; int f = fs_child(d, FILE_); if (f < 0) f = fs_new(d, FILE_, 0, ""); if (f > 0) { fs_set(f, (const char *)wd, X * X * Y); changed = 0; } }
static void tick(Proc *p) { Win *w = win_get(p->win); if (!w || w->min || !wd || !tex) return; u64 n = plat_ns(); float dt = (float)(n - last) / 1e9f; if (dt < .012f) return; last = n; if (dt > .06f) dt = .06f; if (w == win_focused()) { if (ui_held() && mx > w->x && mx < w->x + w->w && my > w->y + 31 && my < w->y + w->h) { int dx = mx - lx, dy = my - ly; yaw += (float)dx * .006f; pitch -= (float)dy * .006f; } step(dt); redraw = 1; } lx = mx; ly = my; }
static void c_open(Win *w, const char *a) {
    (void)a; Proc *p = proc_get(w->pid); if (p) { p->tick = tick; p->state = 0; } w->st = w; last = plat_ns(); lx = mx; ly = my; if (wd) return; wd = kmalloc(X * X * Y); tex = kmalloc(NB * 2 * 256 * 4); if (!wd || !tex) { kfree(wd); kfree(tex); wd = 0; tex = 0; return; } paint(); int f = fs_resolve("/Users/clawd/Documents/" FILE_, 0); if (f > 0 && fs[f].len == X * X * Y && fs[f].data) { memcpy(wd, fs[f].data, X * X * Y); for (int i = 0; i < X * X * Y; i++) if (wd[i] >= NB) wd[i] = 0; } else fresh();
    for (int i = 0; i < X; i++) for (int c = 0; c < X; c++) sky(i, c); x = z = X / 2 + .5f; y = Y - 2; while (y > 1 && !blocked(x, y - 1, z)) y -= 1; yaw = 0; pitch = -.1f; vy = 0;
}
static void c_draw(Win *w, int ox, int oy, int cw, int ch) {
    if (!wd) { rect(ox, oy, cw, ch, 0x203040); textc(ox + cw / 2, oy + ch / 2, "There isn't enough free memory.", 0xFFFFFF); return; } int st = cores() > 3 && cw * ch < 700000 ? 1 : cw * ch > 900000 ? 3 : 2; V.w = cw / st; V.h = ch / st; if (V.w * V.h > cn) { kfree(can); can = kmalloc((u32)(V.w * V.h * 4)); cn = can ? V.w * V.h : 0; } if (!can || V.w < 8 || V.h < 8) return;
    V.cy = (float)km_cos(yaw); V.sy = (float)km_sin(yaw); V.cp = (float)km_cos(pitch); V.sp = (float)km_sin(pitch); V.ex = x; V.ey = y + 1.55f; V.ez = z; V.under = at((int)x, (int)V.ey, (int)z) == WATER; Ray r = ray(V.ex, V.ey, V.ez, V.cp * V.sy, V.sp, V.cp * V.cy, 6, 0); memset(&aim, 0, sizeof aim); if (r.hit) { aim.hit = r.hit; aim.bx = r.bx; aim.by = r.by; aim.bz = r.bz; int s = r.neg ? -1 : 1; if (r.ax == 0) aim.nx = s; else if (r.ax == 1) aim.ny = s; else aim.nz = s; }
    spread((V.h + 7) / 8, rows, 0); for (int q = 0; q < V.h * st; q++) { int yy = oy + q; if (yy < 0 || yy >= H) continue; const u32 *s = can + q / st * V.w; u32 *d = bb + yy * W + ox; for (int c = 0; c < V.w * st; c++) if (ox + c >= 0 && ox + c < W) d[c] = s[c / st]; }
    rect(ox + cw / 2 - 8, oy + ch / 2 - 1, 17, 2, 0xFFFFFF); rect(ox + cw / 2 - 1, oy + ch / 2 - 8, 2, 17, 0xFFFFFF); int bw = (NB - 1) * 40, bx = (cw - bw) / 2, by = ch - 50; if (cw > bw) { rrect(ox + bx - 6, oy + by - 6, bw + 12, 48, 10, 0x1D1828); for (int b = 1; b < NB; b++) { int q = bx + (b - 1) * 40; if (b == pick) rrect(ox + q, oy + by - 2, 40, 40, 6, 0xFFFFFF); for (int v = 0; v < 32; v++) for (int u = 0; u < 32; u++) { int sx = ox + q + 4 + u, sy = oy + by + 2 + v; if (sx >= 0 && sx < W && sy >= 0 && sy < H) bb[sy * W + sx] = tex[((b * 2 + 1) * 16 + v / 2) * 16 + u / 2]; } addhit(w, q, by - 2, 40, 40, 100 + b); } textc(ox + cw / 2, oy + by - 26, bn[pick], 0xFFFFFF); }
    if (ticks - w->born < 900) { rrect(ox + 10, oy + 10, 430, 46, 10, 0x1D1828); text(ox + 22, oy + 16, "WASD walk, Space jump, arrows or drag to look", 0xFFFFFF); text(ox + 22, oy + 34, "X or click digs, C builds, 1-9 0 - picks a block", 0xD9D2E2); }
}
static void c_click(Win *w, int a, int b) { int id = hitat(w, a, b); if (id > 100 && id < 100 + NB) pick = id - 100; else dig(0); redraw = 1; }
static void c_drag(Win *w, int a, int b) { (void)w; (void)a; (void)b; }
static void c_key(Win *w, int k) { (void)w; if (k >= 'A' && k <= 'Z') k += 32; if (k == 'x') { dig(0); return; } if (k == 'c' || k == '\n') { dig(1); return; } if (k >= '1' && k <= '9') { pick = k - '0'; return; } if (k == '0') { pick = 10; return; } if (k == '-') { pick = 11; return; } for (int i = 0; i < nheld; i++) if (held[i].k == k) { held[i].rep = ticks - held[i].t < 60; held[i].t = ticks; return; } if (nheld < 8) { held[nheld].k = k; held[nheld].t = ticks; held[nheld++].rep = 0; } }
static void c_close(Win *w) { (void)w; w->st = 0; keep(); nheld = 0; int more = 0; for (int i = 0; i < MAXW; i++) more |= wins[i].used && &wins[i] != w && !scmp(apps[wins[i].app].key, "craft"); if (!more) { kfree(wd); kfree(tex); kfree(can); wd = 0; tex = can = 0; cn = 0; } }
int craft_gaming(void) { Win *w = win_focused(); return w && !scmp(apps[w->app].key, "craft"); }
void craft_register(void) { static const App a = {"craft", "Clawdcraft", 0x5B9A3C, 802, 532, c_open, c_draw, c_click, c_drag, c_key, c_close, 0, 0}; if (napps < APP_FOREIGN) apps[napps++] = a; }
