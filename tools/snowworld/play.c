/* Skis Snow World on this Mac, without Tandem: the same main.c, a pretend clock and window. play PICTURE_FOLDER FONT [RUN SECOND...] */
#include <stdio.h>
#include <stdlib.h>
#include "../../sdk/tlib.c"
#undef TAPI
#undef TEXPORT
#define TEXPORT(n)
static int skip_, nth_;
#define TEST_SKIP (skip_ && nth_++ % 15)
#include "../../apps/snowworld/main.c"
int vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
static unsigned char FB[CH][CW][3]; static unsigned clk = 1000; static int evq[256][2], evn, evr, held; static unsigned char font[256][16]; static int offs, paint;   /* paint: only for photos, the rest of the time only the words are checked */
unsigned t_ms(void) { return clk; } unsigned t_rand(void) { return (unsigned)rand() ^ ((unsigned)rand() << 11); }
static void px(int x, int y, unsigned c, int a) { if (x < 0 || y < 0 || x >= CW || y >= CH) return; for (int i = 0; i < 3; i++) { int v = (c >> (16 - 8 * i)) & 255; FB[y][x][i] = (unsigned char)((FB[y][x][i] * (255 - a) + v * a) / 255); } }
void t_window(int w, int h, const char *t) {} int t_width(void) { return CW; } int t_height(void) { return CH; }
void t_rect_a(int x, int y, int w, int h, unsigned c, int a) { if (paint) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px(x + i, y + j, c, a); }
void t_rect(int x, int y, int w, int h, unsigned c) { t_rect_a(x, y, w, h, c, 255); } void t_clear(unsigned c) { t_rect(0, 0, CW, CH, c); }
void t_rrect(int x, int y, int w, int h, int r, unsigned c) { if (paint) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { int a = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0, b = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0; if (a * a + b * b <= r * r) px(x + i, y + j, c, 255); } }
void t_circle(int x, int y, int r, unsigned c, int a) { if (paint) for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) if (i * i + j * j <= r * r) px(x + i, y + j, c, a); }
void t_line(int a, int b, int c, int d, unsigned e) {} void t_blit(int x, int y, int w, int h, const unsigned *p, int s) { if (paint) for (int j = 0; j < h * s; j++) for (int i = 0; i < w * s; i++) px(x + i, y + j, p[j / s * w + i / s], 255); } void t_light(int x, int y, int r, int d) {}
int t_text_w(const char *s, int k) { return strlen(s) * 8 * k; }
void t_text(int x, int y, const char *s, unsigned c, int k) { if (x < 0 || x + t_text_w(s, k) > CW) { offs++; printf("text leaves the window: x %d width %d \"%s\"\n", x, t_text_w(s, k), s); } if (paint) for (; *s; s++, x += 8 * k) for (int j = 0; j < 16; j++) for (int i = 0; i < 8; i++) if (font[(unsigned char)*s][j] >> (7 - i) & 1) t_rect(x + i * k, y + j * k, k, k, c); }
static int held2; int t_key(int c) { return held == c || held2 == c; } int t_event(int *e) { if (evr == evn) { evr = evn = 0; return 0; } e[0] = T_EV_KEY; e[1] = evq[evr][0]; e[2] = e[3] = 0; evr++; return 1; } void t_mouse(int *m) {}
void t_say(const char *s) {} void t_notify(const char *a, const char *b) {} void t_log(const char *s) {} int t_asset(const char *n, void *b, int m) { return 0; } int t_save(const char *n, const void *b, int l) { return l; } int t_load(const char *n, void *b, int m) { return 0; } void t_quit(void) {}
static void key(int k) { evq[evn++][0] = k; } static void go(int ms) { for (int t = 0; t < ms; t += 33) { clk += 33; frame(33); } }
static const char *dir; static void shot(const char *n) { if (!dir) return; int k_ = skip_; skip_ = 0; paint = 1; frame(0); paint = 0; skip_ = k_; char f[300]; snprintf(f, sizeof f, "%s/%s.ppm", dir, n); FILE *o = fopen(f, "wb"); fprintf(o, "P6 %d %d 255\n", CW, CH); fwrite(FB, 1, sizeof FB, o); fclose(o); }

int main(int c, char **v) {
    dir = v[1]; FILE *f = fopen(v[2], "rb"); if (f) { fread(font, 1, 4096, f); fclose(f); } srand(7); start(); go(500); if (mode != MENU) return 1;
    if (c > 3) { int k = atoi(v[3]); char n[40]; begin(k); shot("start"); go(4100); robot = helped = 1; double at = 0; for (int i = 4; i < c; i++) { double s = atof(v[i]); go((int)((s - at) * 1000)); at = s; sprintf(n, "r%d_%s", k, v[i]); shot(n); printf("%s s: %d km/h, place %d, r %.0f, crashes %d\n", v[i], (int)kmh(&me), place_, hyp(me.x, me.z), crashes); } return 0; }
    int part = getenv("PART") ? atoi(getenv("PART")) : -1; if (part < 1) shot("menu"); int bad = 0; skip_ = 1;
    for (int k = 0; k < 25; k++) { if (part >= 0 && k % 5 != part) continue; begin(k); go(4100); robot = helped = 1; int g = 0; while (mode == RACE && g++ < 40000) go(33); printf("%-16s %s %7.2f s  place %d  top %3d km/h  crashes %d  rivals fell %d\n", run->d->title, mode == DONE ? "ok " : "NOT DONE", time_, place_, topspeed, crashes, rv[0].falls + rv[1].falls + rv[2].falls + rv[3].falls + rv[4].falls + rv[5].falls); bad += mode != DONE; go(3000); if (k == 4) shot("done"); }
    if (part > 0) return bad || offs; begin(4); go(4100); for (int i = 0; i < 40000; i++) { static const int K[] = {T_LEFT, T_RIGHT, T_UP, T_DOWN, ' ', 0}; if (rand() % 12 == 0) held = K[rand() % 6]; if (rand() % 12 == 0) held2 = K[rand() % 6]; if (rand() % 60 == 0) key("tmpx\n1"[rand() % 6]); if (rand() % 900 == 0) key(27); go(33); }
    printf("monkey survived: %d crashes, %d points, texts outside the window: %d\n", crashes, points, offs); return bad || offs;
}
