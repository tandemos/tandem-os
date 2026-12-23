/* Snake for Tandem */
#include "tandem.h"
#define GW 30
#define GH 18
#define C 16
static int x[GW * GH], y[GW * GH], n, dx, dy, qx, qy, fx, fy, score, best, dead, wait, started;
static int on(int a, int b, int from) { for (int i = from; i < n; i++) if (x[i] == a && y[i] == b) return 1; return 0; }
static void food(void) { do { fx = t_randi(0, GW - 1); fy = t_randi(0, GH - 1); } while (on(fx, fy, 0)); }
static void reset(void) { n = 4; for (int i = 0; i < n; i++) { x[i] = 8 - i; y[i] = 9; } dx = qx = 1; dy = qy = 0; score = dead = wait = 0; food(); }
TEXPORT("start") void start(void) { t_window(GW * C + 2, GH * C + 52, "Snake"); int b; if (t_load("best", &b, 4) == 4) best = b; reset(); }
static void step(void) {
    dx = qx; dy = qy;
    int a = x[0] + dx, b = y[0] + dy, eat = a == fx && b == fy;
    if (a < 0 || b < 0 || a >= GW || b >= GH || on(a, b, 0)) { dead = 1; if (score > best) { best = score; t_save("best", &best, 4); t_say("A new record! Sssuper!"); } else t_say("Ouch. That was your tail."); return; }
    if (eat && n < GW * GH) n++;
    for (int i = n - 1; i > 0; i--) { x[i] = x[i - 1]; y[i] = y[i - 1]; }
    x[0] = a; y[0] = b;
    if (eat) { score++; food(); }
}
TEXPORT("frame") void frame(int dt) {
    int ev[4]; char s[80];
    while (t_event(ev)) if (ev[0] == T_EV_KEY) {
        int k = ev[1];
        if (dead) { if (k == ' ' || k == '\n') reset(); continue; }
        started = 1;
        if (k == T_LEFT && dx != 1) { qx = -1; qy = 0; } if (k == T_RIGHT && dx != -1) { qx = 1; qy = 0; }
        if (k == T_UP && dy != 1) { qx = 0; qy = -1; } if (k == T_DOWN && dy != -1) { qx = 0; qy = 1; }
    }
    int speed = 130 - score * 3; if (speed < 60) speed = 60;
    if (started && !dead && (wait += dt) >= speed) { wait = 0; step(); }
    t_clear(0x101810);
    for (int i = 0; i < GW * GH; i++) if ((i % GW + i / GW) & 1) t_rect(i % GW * C + 1, i / GW * C + 32, C, C, 0x142016);
    t_circle(fx * C + 9, fy * C + 40, 6, 0xE5484D, 255);
    for (int i = n - 1; i >= 0; i--) t_rrect(x[i] * C + 2, y[i] * C + 33, C - 2, C - 2, 5, i ? (i & 1 ? 0x4FAF6A : 0x5CC47A) : 0x9BF0AE);
    t_rect(x[0] * C + 5, y[0] * C + 37, 2, 3, 0x101810); t_rect(x[0] * C + 11, y[0] * C + 37, 2, 3, 0x101810);
    t_fmt(s, sizeof s, "Score %d", score); t_text(10, 8, s, 0xFFFFFF, 1); t_fmt(s, sizeof s, "Best %d", best); t_text(400, 8, s, 0x8FBF9B, 1);
    if (dead) { t_rrect(121, 130, 240, 70, 10, 0x1D2B20); t_text(205, 146, "Game over", 0xFFB4B4, 1); t_text(149, 170, "Space to play again", 0xFFFFFF, 1); }
    else if (!started) t_text(137, 150, "Arrow keys to start", 0xFFFFFF, 1);
}
