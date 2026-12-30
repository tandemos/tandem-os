/* Plays Prop Hunt on this Mac, without Tandem: the same main.c, a pretend clock and window. play [PICTURE FOLDER] */
#include <stdio.h>
#include <stdlib.h>
#include "../../sdk/tlib.c"
#undef TAPI
#undef TEXPORT
#define TEXPORT(n)
#include "../../apps/prophunt/main.c"
int vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
static unsigned char FB[CH][CW][3]; static unsigned clk = 1000; static int evq[256][2], evn, evr, held; static unsigned char font[256][16]; static int offs, paint;   /* paint: only for photos, the rest of the time only the words are checked */
unsigned t_ms(void) { return clk; } unsigned t_rand(void) { return (unsigned)rand() ^ ((unsigned)rand() << 11); }
static void px(int x, int y, unsigned c, int a) { if (x < 0 || y < 0 || x >= CW || y >= CH) return; for (int i = 0; i < 3; i++) { int v = (c >> (16 - 8 * i)) & 255; FB[y][x][i] = (unsigned char)((FB[y][x][i] * (255 - a) + v * a) / 255); } }
void t_window(int w, int h, const char *t) {} int t_width(void) { return CW; } int t_height(void) { return CH; }
void t_rect_a(int x, int y, int w, int h, unsigned c, int a) { if (paint) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) px(x + i, y + j, c, a); }
void t_rect(int x, int y, int w, int h, unsigned c) { t_rect_a(x, y, w, h, c, 255); } void t_clear(unsigned c) { t_rect(0, 0, CW, CH, c); }
void t_rrect(int x, int y, int w, int h, int r, unsigned c) { if (paint) for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { int a = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0, b = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0; if (a * a + b * b <= r * r) px(x + i, y + j, c, 255); } }
void t_circle(int x, int y, int r, unsigned c, int a) { if (paint) for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) if (i * i + j * j <= r * r) px(x + i, y + j, c, a); }
void t_line(int a, int b, int c, int d, unsigned e) {} void t_blit(int x, int y, int w, int h, const unsigned *p, int s) {} void t_light(int x, int y, int r, int d) {}
int t_text_w(const char *s, int k) { return strlen(s) * 8 * k; }
void t_text(int x, int y, const char *s, unsigned c, int k) { if (x < 0 || x + t_text_w(s, k) > CW) { offs++; printf("text leaves the window: x %d width %d \"%s\"\n", x, t_text_w(s, k), s); } if (paint) for (; *s; s++, x += 8 * k) for (int j = 0; j < 16; j++) for (int i = 0; i < 8; i++) if (font[(unsigned char)*s][j] >> (7 - i) & 1) t_rect(x + i * k, y + j * k, k, k, c); }
int t_key(int c) { return held == c; } int t_event(int *e) { if (evr == evn) { evr = evn = 0; return 0; } e[0] = T_EV_KEY; e[1] = evq[evr][0]; e[2] = e[3] = 0; evr++; return 1; } void t_mouse(int *m) {}
void t_say(const char *s) {} void t_notify(const char *a, const char *b) {} void t_log(const char *s) {} int t_asset(const char *n, void *b, int m) { return 0; } int t_save(const char *n, const void *b, int l) { return l; } int t_load(const char *n, void *b, int m) { return 0; } void t_quit(void) {}
static void key(int k) { evq[evn++][0] = k; } static void type(const char *s) { while (*s) key(*s++); key(T_ENTER); } static void run(int ms) { for (int t = 0; t < ms; t += 33) { clk += 33; frame(33); } }
static const char *dir; static void shot(const char *n) { if (!dir) return; paint = 1; draw(); paint = 0; char f[300]; snprintf(f, sizeof f, "%s/%s.ppm", dir, n); FILE *o = fopen(f, "wb"); fprintf(o, "P6 %d %d 255\n", CW, CH); fwrite(FB, 1, sizeof FB, o); fclose(o); }
/* One round of HIDE. style: 0 good answers, 1 "lol moutain", 2 nothing, 3 good answers but running about, 4 good answers and cake. */
static int hideround(int d, int host, int style, const char *pic) {
    det = d; hide(); run(1500); if (pic) shot("ghost"); gx = p[host].x; gy = p[host].y; key(' '); run(66); if (me != host) { mode = MENU; return -1; }
    for (int r = 0; r < 2; r++) { run(5000);
        if (style == 0 || style >= 3) { static char b[100]; strcpy(b, A[host][(q + 3) % NQ]); if (strlen(b) > 84) b[84] = 0; type(b); } else if (style == 1) type("lol im bord bro"); 
        if (style == 3) held = r ? T_LEFT : T_RIGHT; if (style == 4) { p[me].x = 4.5f * T; p[me].y = 2.9f * T; key(T_TAB); }
        run(3000); if (pic && r == 0) { evn = evr = 0; const char *h = "my superpower is moutain"; while (*h) key(*h++); run(66); shot("ask"); while (inl) { key(T_BACKSPACE); run(33); } }
        for (int g = 0; g < 900 && mode == ASK && qn == r; g++) run(33); held = 0; }
    for (int g = 0; g < 1500 && mode != END; g++) run(33); if (pic) shot("verdict"); if (mode != END) { printf("round never ended, mode %d\n", mode); exit(1); } int w = winner == 1; run(1200); key(T_ENTER); run(66); return w; }
int main(int c, char **v) {
    dir = c > 1 ? v[1] : 0; FILE *f = fopen(c > 2 ? v[2] : "font.bin", "rb"); if (f) { fread(font, 1, 4096, f); fclose(f); } srand(7); start(); run(100); shot("menu"); msel = 4; key(T_ENTER); run(66); shot("laws"); key(T_ENTER); run(66);
    static const char *ST[] = {"plays well", "writes lol", "says nothing", "runs about", "eats the cake"}; hideround(MISTRAL, GORDON, 0, "x"); int n = c > 3 ? atoi(v[3]) : 40;
    printf("how often YOU win, out of 100:\n%-14s%9s%9s%9s\n", "", "Claude", "Mistral", "Ollama");
    for (int s = 0; s < 5; s++) { printf("%-14s", ST[s]); for (int d = CLAUDE; d != -1; d = d == CLAUDE ? MISTRAL : d == MISTRAL ? OLLAMA : -1) { int w = 0, m = 0; for (int i = 0; i < n; i++) { int h; do h = rand() % NP; while (h == d || (s == 2 && h == GORDON)); int r = hideround(d, h, s, 0); if (r >= 0) w += r, m++; } printf("%9d", m ? w * 100 / m : -1); } puts(""); }
    int w = 0; int m3 = 0; for (int i = 0; i < 12; i++) { int r = hideround(i & 1 ? MISTRAL : OLLAMA, GORDON, 2, 0); w += r == 1; m3 += r >= 0; } printf("Law 3, silent Gordon: %d of %d\n", w, m3); if (w != m3) return 1;
    /* SEEK */
    seek(); run(500); int slips = 0, all = 0; for (int i = 0; i < 4; i++) { gx = p[i].x + 12; gy = p[i].y; run(66); for (int k = '1'; k <= '6'; k++) { key(k); run(200); } if (i == 1) shot("seek"); all++; } gx = (float)bodyx; gy = (float)bodyy; run(66); shot("body"); key(' '); run(66); printf("slap: %s\n", mode == END && winner == 1 ? "win" : "BAD"); shot("slapped"); run(1200); key(T_ENTER); run(66);
    seek(); run(200); gx = p[me].x; gy = p[me].y; run(66); if (near == me) { key(T_ENTER); run(66); printf("right guess: %s\n", winner == 1 ? "win" : "BAD"); } mode = MENU; seek(); run(200); int bad = 0; for (int i = 0; i < 4 && bad < 2; i++) if (i != me) { gx = p[i].x; gy = p[i].y; run(33); if (near != i) continue; key(T_ENTER); run(66); bad++; } printf("two wrong guesses: %s\n", bad < 2 ? "not tried" : winner == 2 ? "lost" : "BAD"); mode = MENU; seek(); run(121000); printf("time up: %s\n", winner == 2 ? "lost" : "BAD");
    /* a monkey on the keyboard */
    for (int i = 0; i < 60000; i++) { static const int K[] = {T_ENTER, ' ', '1', '5', '6', '7', T_TAB, 'x', T_BACKSPACE, T_UP, T_DOWN, T_LEFT, T_RIGHT}; if (rand() % 3 == 0) key(rand() % 400 ? K[rand() % 13] : T_ESC); held = rand() % 4 ? K[9 + rand() % 4] : 0; clk += 33; frame(33); }
    printf("monkey survived, texts outside the window: %d\n", offs); return offs > 0;
}
