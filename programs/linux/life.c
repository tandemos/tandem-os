/* Conway's Game of Life for a Linux terminal: a static x86-64 Linux program with no libraries, only system calls. */
typedef unsigned char u8; typedef long i64;
static i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d) { i64 r; register i64 r10 __asm__("r10") = d; __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory"); return r; }
enum { W = 84, H = 42 };
static u8 g[H][W], n[H][W];
static char o[16384], old[64], raw[64];
static int ol;
static void s(const char *p) { while (*p) o[ol++] = *p++; }
static void num(int v) { char b[12]; int i = 0; do b[i++] = (char)('0' + v % 10); while (v /= 10); while (i) o[ol++] = b[--i]; }
static unsigned rs = 12345;
static void seed(void) { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { rs = rs * 1103515245 + 12345; g[y][x] = (rs >> 16) % 4 == 0; } }
int main_(void) {
    int gen = 0, pause = 0;
    i64 ts[2] = {0, 90000000};
    sc(228, 0, (i64)ts, 0, 0); rs ^= (unsigned)ts[1]; ts[0] = 0; ts[1] = 90000000;
    sc(16, 0, 0x5401, (i64)old, 0);
    for (int i = 0; i < 64; i++) raw[i] = old[i];
    *(unsigned *)(raw + 12) &= ~0xAu; raw[17 + 6] = 0; raw[17 + 5] = 0;
    sc(16, 0, 0x5402, (i64)raw, 0);
    seed();
    s("\033[2J\033[?25l");
    for (;;) {
        int alive = 0;
        s("\033[H");
        for (int y = 0; y < H; y += 2) {
            s(y < 14 ? "\033[92m" : y < 28 ? "\033[93m" : "\033[91m");
            for (int x = 0; x < W; x++) { int a = g[y][x], b = g[y + 1][x]; alive += a + b; s(a && b ? "\u2588" : a ? "\u2580" : b ? "\u2584" : " "); }
            s("\n");
        }
        s("\033[0mGame of Life  generation "); num(gen); s("  alive "); num(alive); s("   space: pause  r: restart  q: quit\033[K");
        sc(1, 1, (i64)o, ol, 0); ol = 0;
        char c = 0;
        struct { int fd; short e, r; } p = {0, 1, 0};
        if (sc(7, (i64)&p, 1, 0, 0) > 0 && sc(0, 0, (i64)&c, 1, 0) == 1) { if (c == 'q' || c == 3) break; if (c == ' ') pause = !pause; if (c == 'r') { seed(); gen = 0; } }
        sc(35, (i64)ts, 0, 0, 0);
        if (pause) continue;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int k = 0; for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) if (i || j) k += g[(y + j + H) % H][(x + i + W) % W]; n[y][x] = k == 3 || (k == 2 && g[y][x]); }
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) g[y][x] = n[y][x];
        gen++;
    }
    s("\033[?25h\n"); sc(1, 1, (i64)o, ol, 0);
    sc(16, 0, 0x5402, (i64)old, 0);
    sc(231, 0, 0, 0, 0);
    return 0;
}
__attribute__((naked)) void _start(void) { __asm__("xor %ebp, %ebp; and $-16, %rsp; call main_"); }
