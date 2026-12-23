/* Clawd Jump for Tandem: run, jump over bugs, don't think about it */
#include "tandem.h"
static float cy, vy, t, speed; static struct { float x; int kind; } bug[4]; static int score, best, dead, on, said;
static const char *const lines[] = {"A bug! In MY code?!", "That one was a feature.", "Works on my machine.", "Who wrote this? ...oh. Me."};
static void reset(void) { cy = vy = t = 0; speed = 230; dead = score = said = 0; for (int i = 0; i < 4; i++) { bug[i].x = 700 + i * 260 + t_randi(0, 90); bug[i].kind = t_randi(0, 1); } }
TEXPORT("start") void start(void) { t_window(640, 300, "Clawd Jump"); int b; if (t_load("best", &b, 4) == 4) best = b; reset(); }
static void clawd(int x, int y) {
    int leg = cy > 0 ? 0 : (int)(t * 12) & 1;
    t_rect(x + 6, y, 36, 34, 0xD97757); t_rect(x, y + 14, 48, 10, 0xD97757); t_rect(x + 13, y + 8, 4, 9, 0x1F1E1D); t_rect(x + 31, y + 8, 4, 9, 0x1F1E1D);
    for (int i = 0; i < 4; i++) t_rect(x + 8 + i * 9, y + 34, 5, 8 - (((i & 1) == leg && on && !dead) ? 4 : 0), 0xD97757);
}
TEXPORT("frame") void frame(int dt) {
    int ev[4]; char s[80]; float k = dt / 1000.0f;
    while (t_event(ev)) if (ev[0] == T_EV_CLICK || (ev[0] == T_EV_KEY && (ev[1] == ' ' || ev[1] == T_UP || ev[1] == '\n'))) {
        if (dead) { if (t > 0.6f) reset(); } else { on = 1; if (cy <= 0) vy = 560; }
    }
    t += k;
    if (on && !dead) {
        cy += vy * k; vy -= 1500 * k; if (cy <= 0) { cy = 0; vy = 0; }
        speed += 5 * k;
        for (int i = 0; i < 4; i++) {
            bug[i].x -= speed * k;
            if (bug[i].x < -40) { float far = 0; for (int j = 0; j < 4; j++) if (bug[j].x > far) far = bug[j].x; bug[i].x = far + 210 + t_randi(0, 190); if (bug[i].x < 660) bug[i].x = 660; bug[i].kind = t_randi(0, 1); score++; }
            if (bug[i].x < 112 && bug[i].x + 28 > 74 && cy < 22 + bug[i].kind * 10) { dead = 1; t = 0; if (score > best) { best = score; t_save("best", &best, 4); t_say("New record! Now let me lie down."); } else t_say(lines[t_randi(0, 3)]); }
        }
    }
    t_clear(0x1B1830);
    for (int i = 0; i < 30; i++) t_rect((i * 97 + 640 - (int)(on ? t * 8 : 0) % 640) % 640, (i * 53) % 170 + 10, 2, 2, 0x6B6390);
    t_circle(540, 60, 26, 0xF2E6C8, 255); t_circle(530, 54, 22, 0x1B1830, 255);
    t_rect(0, 240, 640, 60, 0x2C2747); for (int i = 0; i < 12; i++) t_rect(((i * 60 - (int)(on && !dead ? t * speed : 0)) % 720 + 720) % 720 - 40, 252, 26, 3, 0x453E6B);
    for (int i = 0; i < 4; i++) { int x = (int)bug[i].x, h = 16 + bug[i].kind * 10, y = 240 - h; t_rrect(x, y, 28, h, 7, bug[i].kind ? 0xB48BF2 : 0x7BD88F); t_rect(x + 5, y + 4, 4, 4, 0x1B1830); t_rect(x + 18, y + 4, 4, 4, 0x1B1830); t_rect(x + 4, y - 5, 2, 5, 0x8BD17C); t_rect(x + 21, y - 5, 2, 5, 0x8BD17C); }
    clawd(66, 198 - (int)cy);
    t_fmt(s, sizeof s, "Bugs dodged: %d", score); t_text(14, 12, s, 0xFFFFFF, 1); t_fmt(s, sizeof s, "Best: %d", best); t_text(540, 12, s, 0xB8AFC4, 1);
    if (dead) { t_text(260, 110, "Squashed by a bug", 0xFFB4B4, 1); t_text(248, 134, "Space to try again", 0xFFFFFF, 1); } else if (!on) t_text(244, 120, "Space to start running", 0xFFFFFF, 1);
}
