/* Tandem OS - the other processor cores. Tandem runs on one; spread() lends work to the rest, for drawing 3D. They come from the firmware's multiprocessor
 * service (UEFI PI). They only calculate: no firmware calls, no memory handling, nothing shared but the job. When there was no work for a moment they
 * go back to the firmware, which lets them sleep: waiting awake would make a laptop hot. */
#include "../os.h"
#include "../../ccl/efi.h"
static EFI_BOOT_SERVICES *BS;
typedef struct MP { EFI_STATUS (*Count)(struct MP *, UINTN *, UINTN *); void *Info; EFI_STATUS (*All)(struct MP *, void (*)(void *), u8 single, EFI_EVENT, UINTN us, void *arg, UINTN **failed); void *One, *Switch, *Enable; EFI_STATUS (*Who)(struct MP *, UINTN *); } MP;
static MP *mp; static int ncore = 1, awake; static EFI_EVENT back;
static struct { void (*fn)(void *, int); void *arg; int n; } job;
static volatile u32 gen, nexti, done, in, quit; static volatile u64 lastjob;
u64 plat_ns(void);
#if defined(__x86_64__)
#define RELAX() __asm__ volatile("pause")
#else
#define RELAX() __asm__ volatile("yield")
#endif
static void chores(u32 g) {                                                   /* take pieces until there are none. The generation is part of the counter, so a core that is late can't take a piece of the next job */
    for (;;) {
        u32 v = __atomic_load_n(&nexti, __ATOMIC_ACQUIRE); if (v >> 16 != (g & 0xFFFF) || (int)(v & 0xFFFF) >= job.n) return;
        if (!__atomic_compare_exchange_n(&nexti, &v, v + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
        job.fn(job.arg, (int)(v & 0xFFFF)); __atomic_add_fetch(&done, 1, __ATOMIC_RELEASE);
    }
}
static void helper(void *x) {
    (void)x; power_core(); u32 seen = __atomic_load_n(&gen, __ATOMIC_ACQUIRE); __atomic_add_fetch(&in, 1, __ATOMIC_RELEASE);
    chores(seen);
    for (u32 k = 0;; k++) {
        u32 g = __atomic_load_n(&gen, __ATOMIC_ACQUIRE);
        if (g != seen) { seen = g; chores(g); k = 0; continue; }
        if (quit || (!(k & 1023) && plat_ns() - lastjob > 60000000ull)) break;       /* nothing for 60 ms: go to sleep */
        RELAX();
    }
    __atomic_sub_fetch(&in, 1, __ATOMIC_RELEASE);
}
void cores_firmware(EFI_SYSTEM_TABLE *st) { BS = st->BootServices; }
void cores_init(void) {
    static EFI_GUID g = {0x3fdda605, 0xa76e, 0x4f46, {0xad, 0x29, 0x12, 0xf4, 0x53, 0x1b, 0x3d, 0x08}}; UINTN all = 0, on = 0;
    if (BS->LocateProtocol(&g, 0, (void **)&mp) || !mp) { mp = 0; klog("cores: this firmware doesn't lend the other cores"); return; }
    if (mp->Count(mp, &all, &on) || on < 2) { mp = 0; klog("cores: one processor core"); return; }
    if (BS->CreateEvent(0, 0, 0, 0, &back)) { mp = 0; return; }
    ncore = on > 16 ? 16 : (int)on; klog("cores: %d processor cores", ncore);
}
int cores(void) { return ncore; }
static void rouse(void) {                                                     /* wake them if they went to sleep */
    if (awake && in) return;
    if (awake) { if (((EFI_STATUS (*)(EFI_EVENT))BS->CheckEvent)(back)) return; awake = 0; }               /* the firmware has to have them all back first */
    if (!mp->All(mp, helper, 0, back, 0, 0, 0)) awake = 1; else { static int bad; if (++bad == 20) { klog("cores: the firmware doesn't start them; going on with one"); mp = 0; ncore = 1; } }
}
/* A core for one long job (the virtual machine Firefox runs in). While any is lent, spread() works alone: the firmware starts all the others only together. */
static EFI_EVENT lev[16]; static u8 lent[16]; static int nlent;
int core_free(void) { return mp ? ncore - 1 - nlent : 0; }
void core_tidy(void) { for (int i = 0; i < 16; i++) if (lent[i] && !((EFI_STATUS (*)(EFI_EVENT))BS->CheckEvent)(lev[i])) { lent[i] = 0; nlent--; } }
int core_lend(void (*fn)(void *), void *arg) {
    if (!mp) return 0; core_tidy(); if (awake) { quit = 1; for (u64 t = plat_ns(); plat_ns() - t < 300000000ull && awake;) if (!((EFI_STATUS (*)(EFI_EVENT))BS->CheckEvent)(back)) awake = 0; quit = 0; if (awake) return 0; }
    UINTN me = 0; mp->Who(mp, &me); EFI_STATUS (*one)(MP *, void (*)(void *), UINTN, EFI_EVENT, UINTN, void *, u8 *) = (EFI_STATUS (*)(MP *, void (*)(void *), UINTN, EFI_EVENT, UINTN, void *, u8 *))mp->One;
    for (UINTN i = 0; i < 16; i++) { if (i == me || lent[i]) continue; if (!lev[i] && BS->CreateEvent(0, 0, 0, 0, &lev[i])) return 0; if (!one(mp, fn, i, lev[i], 0, arg, 0)) { lent[i] = 1; nlent++; return 1; } } return 0;
}
void spread(int n, void (*fn)(void *, int), void *arg) {
    if (n < 1) return;
    if (nlent) core_tidy(); if (!mp || n == 1 || nlent) { for (int i = 0; i < n; i++) fn(arg, i); return; }
    job.fn = fn; job.arg = arg; job.n = n; done = 0; lastjob = plat_ns(); u32 g = gen + 1;
    __atomic_store_n(&nexti, g << 16, __ATOMIC_RELEASE); __atomic_store_n(&gen, g, __ATOMIC_RELEASE);
    rouse(); chores(g);
    while (__atomic_load_n(&done, __ATOMIC_ACQUIRE) < (u32)n) RELAX();
}

/* ---- cpu: how fast this processor really runs. A chain of additions takes exactly one clock tick each, whatever the clock is */
static void spin_(void *x, int i) { (void)i; u64 n = *(u64 *)x, a = 1;
#if defined(__x86_64__)
    __asm__ volatile("1: addq $1, %0\n addq $1, %0\n addq $1, %0\n addq $1, %0\n addq $1, %0\n addq $1, %0\n addq $1, %0\n addq $1, %0\n subq $8, %1\n jg 1b" : "+r"(a), "+r"(n) : : "cc");
#else
    __asm__ volatile("1: add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n add %0, %0, #1\n subs %1, %1, #8\n b.gt 1b" : "+r"(a), "+r"(n) : : "cc");
#endif
}
void cpu_cmd(void (*out)(const char *)) {
    char b[200]; u64 n = 200000000, best = ~0ull, t0, t1;
    for (int k = 0; k < 3; k++) { t0 = plat_ns(); spin_(&n, 0); t1 = plat_ns() - t0; if (t1 < best) best = t1; }
    int mhz = (int)(n * 1000 / best);
    fmt(b, sizeof b, "%s\nRuns at about %d.%02d GHz now. Cores Tandem can use: %d\n", cpu_brand, mhz / 1000, mhz % 1000 / 10, ncore); out(b);
    if (ncore > 1) { t0 = plat_ns(); spread(ncore, spin_, &n); t1 = plat_ns() - t0; int x = (int)((u64)ncore * best * 10 / t1); fmt(b, sizeof b, "All cores together do %d.%d times the work of one.\n", x / 10, x % 10); out(b); }
}
