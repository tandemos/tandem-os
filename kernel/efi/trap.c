/* Tandem OS - crashes on UEFI machines: catches CPU exceptions and shows the panic screen, with what is needed to find
 * the bug from a photo. Without this the firmware would freeze, or print to a serial port most computers don't have. */
#include "../os.h"
#include "../../ccl/efi.h"

static u64 base, size;
extern char cpu_brand[49];
static EFI_BOOT_SERVICES *BS;

/* Steps: every risky talk with the firmware runs as a named step. If the firmware crashes in one (real ones do), the step
 * is given up, noted, and Tandem goes on without it. Without a step around it, a crash means the panic screen. */
static const char *doing;                 /* the step we are in, for the panic screen */
static u64 top;                           /* of our stack */
#if defined(__x86_64__)
static u64 back;                          /* where to return to after a crash */
int step_call(void (*fn)(void *), void *arg, u64 *save);
#endif
static char skipped[8][230];
static int nskip;
int step_skips(void) { return nskip; }
const char *step_skip(int i) { return i < nskip && i < 8 ? skipped[i] : ""; }
static void via(char *d, int cap, u64 sp) {   /* our own calls that led to the crash, newest first */
    int n = 0, l = slen(d);
    if ((sp & 7) || sp > top || top - sp > (128u << 10)) return;
    for (u64 *p = (u64 *)(uptr)sp; (u64)(uptr)p < top && n < 7; p++) {
        if (*p - base >= size || *p - base < 0x1006) continue;
        const u8 *c = (const u8 *)(uptr)*p;
#if defined(__x86_64__)
        if (c[-5] != 0xE8 && c[-2] != 0xFF && c[-3] != 0xFF && c[-6] != 0xFF && c[-7] != 0xFF) continue;   /* not just after a call */
        if (*p - (u64)(uptr)step_call < 200) continue;
#endif
        (void)c;
        fmt(d + l, (size_t)(cap - l), "%s+%x", n++ ? " " : ", via ", (u32)(*p - base)); l = slen(d);
    }
}

#if defined(__x86_64__)
static void clue(char *d, int cap, const u64 *g, u64 pc);
#endif
static void crashed(const char *what, u64 pc, u64 code, u64 addr, u64 ret, u64 sp, const u64 *g) {
    char w[100], d[260];
    static int again;
    if (again++) { if (again == 2) panic_plain(); for (;;) ; }                /* crashed while showing the crash */
    if (pc - base < size) fmt(w, sizeof w, "%s in the kernel at +%x", what, (u32)(pc - base));
    else if (ret - base < size) fmt(w, sizeof w, "%s outside the kernel, called from +%x", what, (u32)(ret - base));
    else fmt(w, sizeof w, "%s outside the kernel at %x%08x", what, (u32)(pc >> 32), (u32)pc);
    fmt(d, sizeof d, "code %x, address %x%08x, up %u s", (u32)code, (u32)(addr >> 32), (u32)addr, ticks / 100);
    if (doing) { int l = slen(d); fmt(d + l, sizeof d - (size_t)l, ", during: %s", doing); }
#if defined(__x86_64__)
    clue(d, sizeof d, g, pc);
#endif
    (void)g;
    via(d, sizeof d, sp);
    panic_screen(w, d);
}

#if defined(__x86_64__)
static const char *const names[32] = {"Divide error", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode", "Device not available", "Double fault", "Coprocessor overrun", "Invalid TSS", "Segment not present", "Stack fault", "General protection fault", "Page fault", 0, "x87 error", "Alignment check", "Machine check", "SIMD error"};
/* each stub leaves: number, error code, rip, cs, rflags, rsp, ss */
#define E0(n) "trap" #n ": pushq $0\n pushq $" #n "\n jmp trapall\n"
#define E1(n) "trap" #n ": pushq $" #n "\n jmp trapall\n"
__asm__(".text\n" E0(0) E0(4) E0(5) E0(6) E0(7) E1(8) E1(10) E1(11) E1(12) E1(13) E1(14) E0(16) E1(17) E0(19)
        /* number, error code, rip, cs, rflags, rsp, ss are on the stack; below them r15..rax, in the order of f[0..14] */
        "trapall: pushq %rax\n pushq %rcx\n pushq %rdx\n pushq %rbx\n pushq %rbp\n pushq %rsi\n pushq %rdi\n pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
        "movq %rsp, %rcx\n movq %rsp, %rbp\n subq $144, %rsp\n andq $-16, %rsp\n cld\n"
        "movaps %xmm0, 32(%rsp)\n movaps %xmm1, 48(%rsp)\n movaps %xmm2, 64(%rsp)\n movaps %xmm3, 80(%rsp)\n movaps %xmm4, 96(%rsp)\n movaps %xmm5, 112(%rsp)\n"
        "call trap_regs\n"
        "movaps 32(%rsp), %xmm0\n movaps 48(%rsp), %xmm1\n movaps 64(%rsp), %xmm2\n movaps 80(%rsp), %xmm3\n movaps 96(%rsp), %xmm4\n movaps 112(%rsp), %xmm5\n"
        "movq %rbp, %rsp\n testl %eax, %eax\n"
        "popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %r11\n popq %r10\n popq %r9\n popq %r8\n popq %rdi\n popq %rsi\n popq %rbp\n popq %rbx\n popq %rdx\n popq %rcx\n popq %rax\n"
        "jnz 1f\n leaq 16(%rsp), %rsp\n iretq\n"                          /* 0: go on after the instruction */
        "1: js 2f\n ret\n"                                                  /* 1: to the firmware's own handler (its address is where the number was) */
        "2: leaq 8(%rsp), %rsp\n ret\n");                                  /* -1: the same, for faults without an error code (its address is where that was) */
/* (The 4096 bytes: firmware that writes past a buffer in fn must not reach the saved registers.)
 * step_call(fn, arg, &back) runs fn(arg) and returns 1; step_back(back) makes it return 0 from anywhere deeper down */
__asm__("step_call: pushq %rbp\n pushq %rbx\n pushq %rdi\n pushq %rsi\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n subq $200, %rsp\n"
        "movaps %xmm6, 32(%rsp)\n movaps %xmm7, 48(%rsp)\n movaps %xmm8, 64(%rsp)\n movaps %xmm9, 80(%rsp)\n movaps %xmm10, 96(%rsp)\n"
        "movaps %xmm11, 112(%rsp)\n movaps %xmm12, 128(%rsp)\n movaps %xmm13, 144(%rsp)\n movaps %xmm14, 160(%rsp)\n movaps %xmm15, 176(%rsp)\n"
        "stmxcsr 192(%rsp)\n movq %rsp, (%r8)\n movq %rcx, %rax\n movq %rdx, %rcx\n subq $4096, %rsp\n call *%rax\n addq $4096, %rsp\n movl $1, %eax\n jmp 2f\n"
        "step_back: movq %rcx, %rsp\n cld\n fninit\n xorl %eax, %eax\n"
        "2: ldmxcsr 192(%rsp)\n movaps 32(%rsp), %xmm6\n movaps 48(%rsp), %xmm7\n movaps 64(%rsp), %xmm8\n movaps 80(%rsp), %xmm9\n movaps 96(%rsp), %xmm10\n"
        "movaps 112(%rsp), %xmm11\n movaps 128(%rsp), %xmm12\n movaps 144(%rsp), %xmm13\n movaps 160(%rsp), %xmm14\n movaps 176(%rsp), %xmm15\n"
        "addq $200, %rsp\n popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rsi\n popq %rdi\n popq %rbx\n popq %rbp\n ret\n");
void step_back(u64 to) __attribute__((noreturn));
static void calm(void *on) {
    ((UINTN (*)(UINTN))BS->RaiseTPL)(31);                                    /* the crash may have left the firmware's event level raised */
    ((void (*)(UINTN))BS->RestoreTPL)(4);
    if (on) __asm__ volatile("sti");
}
int guard(const char *name, void (*fn)(void *), void *arg) {
    const char *od = doing;
    u64 ob = back, fl;
    __asm__ volatile("pushfq; popq %0" : "=r"(fl));
    doing = name;
    int ok = step_call(fn, arg, &back);
    back = ob; doing = od;
    if (ok) return 1;
    for (int i = 0; i < 3; i++) {                                            /* lowering the level runs events that waited, and those can crash too */
        ob = back; doing = "cleaning up";
        ok = step_call(calm, (void *)(uptr)(fl & 512), &back);
        back = ob; doing = od;
        if (ok) break;
    }
    if (scmp(name, "serial port")) klog("skipped: %s", step_skip(nskip - 1));   /* the log goes through the serial port */
    return 0;
}
#ifdef TEST_FAULT                         /* for tests: code at this address counts as sandboxed */
u64 test_ring3;
#define TEST_RING3(pc) ((pc) - test_ring3 < 64)
#else
#define TEST_RING3(pc) 0
#endif
static u64 fwh[32];                       /* the firmware's own handlers */
static void clue(char *d, int cap, const u64 *g, u64 pc) {                   /* the instruction that failed */
    int l = slen(d);
    if (pc < 0x1000 || pc >> 47 || pc - base < size) return;
    const u8 *c = (const u8 *)(uptr)pc;
    fmt(d + l, (size_t)(cap - l), " [%02x%02x%02x%02x%02x%02x%02x%02x cx %x]", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], (u32)g[13]);
}
static void trap_c(u64 *f, u64 *g);
#ifdef TEST_FAULT
__asm__("test_gp: addq $10, 8(%rsp)\n incq test_gps(%rip)\n addq $8, %rsp\n iretq\n");
u64 test_gps;
#endif
/* Firmware may cause faults on purpose and catch them itself (asking for a CPU register that may not be there, for one).
 * Those must not become crashes. Returns 0: handled, go on; 1 or -1: let the firmware's handler have it. */
int trap_regs(u64 *g) {
    u64 *f = g + 15, pc = f[2];
    static u64 seen[4];
    static int nseen, given;
    int out = pc - base >= size && pc >= 0x1000 && !(pc >> 47), n = (int)f[0];
    if (!out || panicking || n == 8) { trap_c(f, g); }
    /* Apple's firmware runs some drivers in ring 3, where reading the clock (rdtsc) faults, and answers those faults itself, thousands
     * of times. They are not crashes and never ours: always pass them on. (Giving up a step in the middle of one breaks its sandbox.) */
    if (((f[3] & 3) || TEST_RING3(pc)) && fwh[n]) goto theirs;
    const u8 *c = (const u8 *)(uptr)pc;
    if (n == 13 && c[0] == 0x0F && (c[1] == 0x32 || c[1] == 0x30)) {         /* rdmsr, wrmsr of a register this CPU doesn't have */
        int k = 0;
        while (k < nseen && seen[k] != pc) k++;
        if (k == nseen && nseen < 4) {
            seen[nseen++] = pc;
            if (nskip < 8) fmt(skipped[nskip++], sizeof skipped[0], "(no harm) the firmware %s CPU register %x at %x%08x, during: %s", c[1] == 0x32 ? "asked for" : "set", (u32)g[13], (u32)(pc >> 32), (u32)pc, doing ? doing : "-");
        }
        if (c[1] == 0x32) g[14] = g[12] = 0;                                 /* rax, rdx */
        f[2] += 2;
        return 0;
    }
    if (back && given < 1 && nskip < 6) trap_c(f, g);                        /* gives up the step; doesn't come back */
    if (!fwh[n] || given >= 50) trap_c(f, g);
    if (!given++) {                                                          /* not in a step, or too often: maybe the firmware knows what to do. If not, this stays on the screen */
        char b[230];
        fmt(b, sizeof b, "%s at %x%08x", names[n] ? names[n] : "Fault", (u32)(pc >> 32), (u32)pc);
        clue(b, sizeof b, g, pc); 
        if (doing) { int l = slen(b); fmt(b + l, sizeof b - (size_t)l, " during: %s", doing); }
        unclip(); rect(0, H - 110, W, 66, 0x5A1620);
        textc(W / 2, H - 104, "Left to the computer's firmware. If it stops here, take a photo:", 0xFFFFFF);
        textc(W / 2, H - 84, b, 0xFFD9A8); b[0] = b[1] = 0; via(b, sizeof b, f[5]); textc(W / 2, H - 64, b, 0xFFD9A8); flip();
        if (nskip < 8) { char *s = skipped[nskip++]; fmt(s, sizeof skipped[0], "left to the firmware: %s at %x%08x", names[n] ? names[n] : "fault", (u32)(pc >> 32), (u32)pc); clue(s, sizeof skipped[0], g, pc); }
    }
theirs:
    if (n == 8 || (n >= 10 && n <= 14) || n == 17) { f[0] = fwh[n]; return 1; }
    f[1] = fwh[n];
    return -1;
}
static void trap_c(u64 *f, u64 *g) {
    u64 cr2;
    __asm__ volatile("movq %%cr2, %0" : "=r"(cr2));
    if (back && f[0] != 8 && !panicking) {
        u64 to = back;
        char *s = skipped[nskip < 8 ? nskip : 7];
        back = 0;                                                            /* a crash while noting the crash goes to the panic screen */
        fmt(s, sizeof skipped[0], "%s: %s at %x%08x", doing, names[f[0] & 31] ? names[f[0] & 31] : "crash", (u32)(f[2] >> 32), (u32)f[2]);
        if (f[2] - base < size) fmt(s, sizeof skipped[0], "%s: %s in Tandem at +%x", doing, names[f[0] & 31] ? names[f[0] & 31] : "crash", (u32)(f[2] - base));
        clue(s, sizeof skipped[0], g, f[2]);
        via(s, sizeof skipped[0], f[5]);
        if (nskip < 8) nskip++;
        step_back(to);
    }
    u64 sp = f[5], ret = sp && !(sp & 7) && f[0] != 12 && f[0] != 8 ? *(u64 *)sp : 0;     /* after a bad call, the return address is on top */
    crashed(names[f[0] & 31] ? names[f[0] & 31] : "CPU exception", f[2], f[1], f[0] == 14 ? cr2 : 0, ret, f[5], g);
}
#define T(n) void trap##n(void)
T(0); T(4); T(5); T(6); T(7); T(8); T(10); T(11); T(12); T(13); T(14); T(16); T(17); T(19);
struct Dt { u16 lim; u64 at; } __attribute__((packed));
static struct Dt was;
void trap_off(void) { if (was.at) __asm__ volatile("lidt %0" :: "m"(was)); }     /* the firmware's own table again */
void trap_init(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    BS = st->BootServices; top = (u64)(uptr)__builtin_frame_address(0);
    static const struct { int n; void (*f)(void); } t[] = {{0, trap0}, {4, trap4}, {5, trap5}, {6, trap6}, {7, trap7}, {8, trap8}, {10, trap10}, {11, trap11}, {12, trap12}, {13, trap13}, {14, trap14}, {16, trap16}, {17, trap17}, {19, trap19}};
    static u8 idt[4096] __attribute__((aligned(16)));
    struct Dt r;
    u16 cs;
#ifdef TEST_FAULT
    if (TEST_FAULT & 1024) {                                                 /* a pretend firmware handler for #GP that steps over a 10-byte instruction */
        extern void test_gp(void);
        __asm__ volatile("sidt %0" : "=m"(r));
        u8 *g = (u8 *)(uptr)r.at + 13 * 16; u64 a = (u64)(uptr)test_gp;
        g[0] = (u8)a; g[1] = (u8)(a >> 8); for (int k = 0; k < 6; k++) g[6 + k] = (u8)(a >> (16 + 8 * k));
    }
#endif
    __asm__ volatile("sidt %0" : "=m"(r));
    __asm__ volatile("movw %%cs, %0" : "=r"(cs));
    if (!r.at || r.lim < 32 * 16 - 1) return;
    u32 n = (u32)r.lim + 1 > sizeof idt ? sizeof idt : (u32)r.lim + 1;
    memcpy(idt, (void *)(uptr)r.at, n);                                      /* a copy: the firmware's timer and devices keep theirs */
    for (int i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
        u64 a = (u64)(uptr)t[i].f;
        u8 *g = idt + t[i].n * 16;
        if (g[5] & 0x80) fwh[t[i].n] = (u64)g[0] | (u64)g[1] << 8 | (u64)g[6] << 16 | (u64)g[7] << 24 | (u64)(u32)(g[8] | g[9] << 8 | g[10] << 16 | (u32)g[11] << 24) << 32;
        g[0] = (u8)a; g[1] = (u8)(a >> 8); g[2] = (u8)cs; g[3] = (u8)(cs >> 8); g[4] = 0; g[5] = 0x8E;
        for (int k = 0; k < 6; k++) g[6 + k] = (u8)(a >> (16 + 8 * k));
        memset(g + 12, 0, 4);
    }
    was = r;
    r.lim = (u16)(n - 1); r.at = (u64)(uptr)idt;
    u64 fl;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(fl));
    __asm__ volatile("lidt %0" :: "m"(r));
    if (fl & 512) __asm__ volatile("sti");
#else
int guard(const char *name, void (*fn)(void *), void *arg) { const char *od = doing; doing = name; fn(arg); doing = od; return 1; }   /* ARM: only says where it crashed */
static void onsync(long long type, u64 *x) {                                 /* the firmware's saved registers: 32 general, 32 vector, then ELR SPSR FPSR ESR FAR */
    (void)type;
    u32 esr = (u32)x[99], ec = esr >> 26;
    const char *w = ec == 0 ? "Invalid instruction" : ec == 0x20 || ec == 0x21 ? "Jump to bad memory" : ec == 0x24 || ec == 0x25 ? "Bad memory access" : ec == 0x22 || ec == 0x26 ? "Alignment fault" : ec == 0x3C ? "Breakpoint" : "CPU exception";
    crashed(w, x[96], esr, x[100], x[30], x[31], x);
}
void trap_init(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    BS = st->BootServices; top = (u64)(uptr)__builtin_frame_address(0);
    static EFI_GUID gc = {0x26baccb1, 0x6f42, 0x11d4, {0xbc, 0xe7, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};
    typedef struct Cpu { void *flush, *on, *off, *state, *init; EFI_STATUS (*Register)(struct Cpu *, long long type, void (*)(long long, u64 *)); } Cpu;
    Cpu *cpu;
    if (st->BootServices->LocateProtocol(&gc, 0, (void **)&cpu) || cpu->Register(cpu, 0, onsync)) { klog("panic: this firmware keeps crashes to itself"); }
#endif
    EFI_GUID gl = GUID_LOADED_IMAGE;
    EFI_LOADED_IMAGE *li;
    if (!st->BootServices->HandleProtocol(img, &gl, (void **)&li)) { base = (u64)(uptr)li->ImageBase; size = li->ImageSize; }
}
static void plain(void *f) { ((void (*)(void))f)(); }
int boot_step(const char *name, void (*fn)(void)) {                               /* a startup step: its name stays on the screen, so a photo of a freeze says where */
    char b[90];
    unclip(); rect(0, H - 40, W, 30, 0x1A2030);
    fmt(b, sizeof b, "Starting: %s", name); textc(W / 2, H - 34, b, 0x8FA3B8); flip();
    return guard(name, plain, (void *)fn);
}
void step_report(void) {                                                     /* before the boot menu: what had to be skipped, long enough for a photo */
    if (!nskip) return;
    u32 end = ticks + 3000;
    while ((int)(end - ticks) > 0 && kb_get() < 0) {
        char b[80];
        unclip(); rect(0, 0, W, H, 0x1A2030);
        texts(W / 2 - 14 * 12, H / 4, "Tandem survived", 0xFFFFFF, 3);
        textc(W / 2, H / 4 + 60, "This computer's firmware crashed, so Tandem goes on without:", 0xA9C4DC);
        for (int i = 0; i < nskip && i < 8; i++) {                           /* long lines are cut in two */
            char l[100]; int n = slen(skipped[i]), c = n > 90 ? 90 : n;
            while (n > 90 && c > 50 && skipped[i][c] != ' ') c--;
            scpy(l, skipped[i], c + 1); textc(W / 2, H / 4 + 100 + i * 44, l, 0xFFD9A8);
            textc(W / 2, H / 4 + 118 + i * 44, skipped[i] + c, 0xFFD9A8);
        }
        fmt(b, sizeof b, "Take a photo of this. Going on in %u s, or press a key.", (end - ticks) / 100 + 1);
        textc(W / 2, H - 60, b, 0xFFFFFF); flip();
        for (int i = 0; i < 20; i++) plat_idle();
    }
}
