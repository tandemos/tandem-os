/* Tandem OS - how hard this computer works. Playing: everything the processor has, and nothing else gets in the way. Nobody there: it dozes,
 * wakes up rarely and asks the processor for its most economical speed. In between: normal. Also how fast the pointer goes.
 * On Intel processors the wish goes through Hardware P-states (Intel SDM volume 3, "Hardware-Controlled Performance States") or the older
 * energy bias. A virtual machine and ARM firmware keep that to themselves: there Tandem only saves its own work. */
#include "os.h"
#include "net.h"
int power_now = 1;                                                            /* 0 dozing, 1 normal, 2 playing */
static int deep; static u32 loops, lastloops, since; static const char *how = "this processor or virtual machine doesn't take wishes";
#if defined(__x86_64__)
static int hwp, epb, dts, ready; static u32 caps, tjmax;
static u64 rdm(u32 r) { u32 a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(r)); return (u64)d << 32 | a; }
static void wrm(u32 r, u64 v) { __asm__ volatile("wrmsr" : : "c"(r), "a"((u32)v), "d"((u32)(v >> 32))); }
static void idq(u32 l, u32 *a, u32 *b, u32 *c, u32 *d) { __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(l), "c"(0)); }
static void look_(void *x) { (void)x;                                                   /* only registers this processor says it has are touched */
    u32 a, b, c, d; ready = 1; idq(0, &a, &b, &c, &d); u32 top = a; if (b != 0x756E6547 || top < 6) return;       /* Genu-ineIntel */
    idq(1, &a, &b, &c, &d); if (c >> 31) return;                              /* a virtual machine */
    idq(6, &a, &b, &c, &d); dts = a & 1; epb = c >> 3 & 1; hwp = (a >> 7 & 1) && (a >> 10 & 1);
    if (dts) tjmax = (u32)(rdm(0x1A2) >> 16) & 255;
    if (hwp) { if (!(rdm(0x770) & 1)) wrm(0x770, 1); caps = (u32)rdm(0x771); how = "Hardware P-states"; } else if (epb) how = "energy bias";
}
void power_core(void) {                                                       /* every core asks for itself: also called on the others, by cores.c */
    if (!ready) return;
    if (hwp) {
        u32 hi = caps & 255, sure = caps >> 8 & 255, thrifty = caps >> 16 & 255, lo = caps >> 24, min = power_now == 2 ? sure : lo, max = power_now ? hi : (thrifty + sure) / 2, pref = power_now == 2 ? 0 : power_now ? 0x60 : 0xFF;
        if (max < lo) max = lo; if (min > max) min = max;
        wrm(0x774, min | max << 8 | pref << 24);
    } else if (epb) wrm(0x1B0, (rdm(0x1B0) & ~15ull) | (power_now == 2 ? 0 : power_now ? 6 : 15));
}
static void quit_(void) { hwp = epb = dts = 0; }                                 /* a processor that lied about what it has: never ask it again */
static int celsius(void) { if (!dts || !tjmax) return 0; u64 v = rdm(0x19C); return v >> 31 & 1 ? (int)tjmax - (int)(v >> 16 & 127) : 0; }
#else
static int ready; static void look_(void *x) { (void)x; } static void quit_(void) {}
void power_core(void) {}
static int celsius(void) { return 0; }
#endif
static void first_(void *x) { (void)x; power_core(); (void)celsius(); }
static void change(int l) { if (l == power_now) return; power_now = l; since = ticks; power_core(); redraw = 1; }
void power_tick(void) {                                                       /* from the main loop */
    if (!ready) { ready = 1; if (!plat_guard("processor speed", look_)) { quit_(); how = "nothing: this processor refused, so it is left alone"; } else if (!plat_guard("processor speed", first_)) { quit_(); how = "nothing: this processor refused, so it is left alone"; } }
    static u32 t; loops++; if (ticks - t >= 100) { lastloops = loops * 100 / (ticks - t); loops = 0; t = ticks; }
    u32 quiet = ui_quiet(); int busy = prog_busy() || net_active() || disk_busy() || linux_state() || setup_on || (agent_cmds && ticks - agent_last < 1000);
    int game = app_gaming(), nobody = quiet > 2000 && !busy && !game;
    change(me.power == 1 ? 2 : me.power == 2 ? 0 : game ? 2 : nobody ? 0 : 1);
    deep = nobody && quiet > 12000;
    plat_rate(nobody && me.power != 1 ? deep ? 100 : 40 : 10);                 /* how often it wakes up to look around, in ms */
}
int power_doze(void) { return !power_now && ui_quiet() > 2000; }
static const char *const modes[] = {"automatic", "fast", "quiet"};
void power_describe(char *b, int n) { fmt(b, n, "%s", power_now == 2 ? app_gaming() ? "Playing: everything this computer has" : "Full power" : power_now ? "Normal" : power_doze() ? "Dozing until you're back" : "Quiet"); }
void power_cmd(int ac, char **av, void (*out)(const char *)) {
    char b[240], d[60]; int c = celsius();
    if (ac > 1) { int k = 0; while (k < 3 && scmp(av[1], modes[k])) k++; if (k < 3) { me.power = k; me_save(); power_tick(); } else { out("power [automatic | fast | quiet]\n"); return; } }
    power_describe(d, sizeof d);
    fmt(b, sizeof b, "Mode: %s. Now: %s, for %u s\nWakes up %u times a second. The processor is asked through: %s\n", modes[me.power], d, (ticks - since) / 100, lastloops, how); out(b);
    if (c > 0) { fmt(b, sizeof b, "Processor: %d degrees C\n", c); out(b); }
    cpu_cmd(out);
}

/* ---------------------------------------------------------------- the pointer: a slow finger is exact, a fast one gets far. Speeds 1 to 10 */
void ptr_pace(int *dx, int *dy, int mouse) {
    static const int base[11] = {0, 7, 10, 13, 16, 20, 25, 31, 39, 48, 60}; static int fx, fy, v; static u32 last;
    int x = *dx, y = *dy, a = (x < 0 ? -x : x) + (y < 0 ? -y : y); if (!a) return;
    u32 dt = ticks - last; last = ticks; if (dt < 1) dt = 1; if (dt > 12) { v = 0; dt = 2; }
    v = (v * 2 + a * 16 / (int)dt) / 3;                                        /* sixteenths of a pixel in 10 ms, smoothed */
    int g = base[me.ptr >= 1 && me.ptr <= 10 ? me.ptr : 7], up = v < 24 ? 14 : 16 + (v - 24) / 10; if (up > 52) up = 52;
    if (mouse) g = g * 9 / 16;                                                /* a mouse has farther to go than a finger */
    fx += x * g * up; fy += y * g * up; *dx = fx / 256; *dy = fy / 256; fx %= 256; fy %= 256;
}
