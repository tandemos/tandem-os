/* Hello Tandem - the SDK sample app */
#include "tandem.h"

static float bx = 80, by = 80, vx = 140, vy = 95, t;
static int clicks, keys, lastkey;
static char msg[64] = "click me, press keys, arrows move the light";
static int lx = 240, ly = 150;

TEXPORT("start") void start(void) {
    t_window(480, 300, "Hello Tandem");
    int saved = 0;
    if (t_load("clicks", &saved, 4) == 4) clicks = saved;
    t_say("Hello from a WebAssembly app!");
    t_log("hello: started");
}

TEXPORT("frame") void frame(int dt) {
    float s = dt / 1000.0f;
    t += s;
    bx += vx * s; by += vy * s;
    if (bx < 0 || bx > 480 - 48) vx = -vx;
    if (by < 40 || by > 300 - 36) vy = -vy;
    if (t_key(T_LEFT)) lx -= 4;
    if (t_key(T_RIGHT)) lx += 4;
    if (t_key(T_UP)) ly -= 4;
    if (t_key(T_DOWN)) ly += 4;
    int ev[4];
    while (t_event(ev)) {
        if (ev[0] == T_EV_KEY) { keys++; lastkey = ev[1]; }
        if (ev[0] == T_EV_CLICK) {
            clicks++;
            t_save("clicks", &clicks, 4);
            t_fmt(msg, sizeof msg, "click %d at %d,%d", clicks, ev[1], ev[2]);
        }
    }
    t_clear(0x16141B);
    for (int i = 0; i < 12; i++)
        t_circle(240 + (int)(t_cos(t + i * 0.52f) * 150), 170 + (int)(t_sin(t * 1.3f + i * 0.52f) * 70), 6, 0x7AA2F7, 200);
    t_rrect((int)bx, (int)by, 48, 36, 6, 0xD97757);
    t_rect((int)bx + 10, (int)by + 10, 6, 10, 0x1F1E1D);
    t_rect((int)bx + 32, (int)by + 10, 6, 10, 0x1F1E1D);
    t_light(lx, ly, 150, 150);
    t_text(16, 10, "Hello from WebAssembly on Tandem", 0xFFFFFF, 1);
    t_text(16, 270, msg, 0xFFD27A, 1);
    char b[64];
    t_fmt(b, sizeof b, "keys %d  last %d  clicks %d  t=%d.%d s", keys, lastkey, clicks, (int)t, (int)(t * 10) % 10);
    t_text(16, 30, b, 0xB8AFC4, 1);
}
