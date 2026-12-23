/* Tandem OS - crashes on UEFI machines: catches CPU exceptions and shows the panic screen, with what is needed to find
 * the bug from a photo. Without this the firmware would freeze, or print to a serial port most computers don't have. */
#include "../os.h"
#include "../../ccl/efi.h"

static u64 base, size;
extern char cpu_brand[49];

static void crashed(const char *what, u64 pc, u64 code, u64 addr, u64 ret) {
    char w[100], d[100];
    static int again;
    if (again++) { if (again == 2) panic_plain(); for (;;) ; }                /* crashed while showing the crash */
    if (pc - base < size) fmt(w, sizeof w, "%s in the kernel at +%x", what, (u32)(pc - base));
    else if (ret - base < size) fmt(w, sizeof w, "%s outside the kernel, called from +%x", what, (u32)(ret - base));
    else fmt(w, sizeof w, "%s outside the kernel at %x%08x", what, (u32)(pc >> 32), (u32)pc);
    fmt(d, sizeof d, "code %x, address %x%08x, up %u s", (u32)code, (u32)(addr >> 32), (u32)addr, ticks / 100);
    panic_screen(w, d);
}

#if defined(__x86_64__)
static const char *const names[32] = {"Divide error", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode", "Device not available", "Double fault", "Coprocessor overrun", "Invalid TSS", "Segment not present", "Stack fault", "General protection fault", "Page fault", 0, "x87 error", "Alignment check", "Machine check", "SIMD error"};
/* each stub leaves: number, error code, rip, cs, rflags, rsp, ss */
#define E0(n) "trap" #n ": pushq $0\n pushq $" #n "\n jmp trapall\n"
#define E1(n) "trap" #n ": pushq $" #n "\n jmp trapall\n"
__asm__(".text\n" E0(0) E0(4) E0(5) E0(6) E0(7) E1(8) E1(10) E1(11) E1(12) E1(13) E1(14) E0(16) E1(17) E0(19)
        "trapall: movq %rsp, %rcx\n andq $-16, %rsp\n subq $32, %rsp\n cld\n call trap_c\n1: jmp 1b\n");
void trap_c(u64 *f) {
    u64 cr2;
    __asm__ volatile("movq %%cr2, %0" : "=r"(cr2));
    u64 sp = f[5], ret = sp && !(sp & 7) && f[0] != 12 && f[0] != 8 ? *(u64 *)sp : 0;     /* after a bad call, the return address is on top */
    crashed(names[f[0] & 31] ? names[f[0] & 31] : "CPU exception", f[2], f[1], f[0] == 14 ? cr2 : 0, ret);
}
#define T(n) void trap##n(void)
T(0); T(4); T(5); T(6); T(7); T(8); T(10); T(11); T(12); T(13); T(14); T(16); T(17); T(19);
void trap_init(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    static const struct { int n; void (*f)(void); } t[] = {{0, trap0}, {4, trap4}, {5, trap5}, {6, trap6}, {7, trap7}, {8, trap8}, {10, trap10}, {11, trap11}, {12, trap12}, {13, trap13}, {14, trap14}, {16, trap16}, {17, trap17}, {19, trap19}};
    static u8 idt[4096] __attribute__((aligned(16)));
    struct { u16 lim; u64 at; } __attribute__((packed)) r;
    u16 cs;
    __asm__ volatile("sidt %0" : "=m"(r));
    __asm__ volatile("movw %%cs, %0" : "=r"(cs));
    if (!r.at || r.lim < 32 * 16 - 1) return;
    u32 n = (u32)r.lim + 1 > sizeof idt ? sizeof idt : (u32)r.lim + 1;
    memcpy(idt, (void *)(uptr)r.at, n);                                      /* a copy: the firmware's timer and devices keep theirs */
    for (int i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
        u64 a = (u64)(uptr)t[i].f;
        u8 *g = idt + t[i].n * 16;
        g[0] = (u8)a; g[1] = (u8)(a >> 8); g[2] = (u8)cs; g[3] = (u8)(cs >> 8); g[4] = 0; g[5] = 0x8E;
        for (int k = 0; k < 6; k++) g[6 + k] = (u8)(a >> (16 + 8 * k));
        memset(g + 12, 0, 4);
    }
    r.lim = (u16)(n - 1); r.at = (u64)(uptr)idt;
    u64 fl;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(fl));
    __asm__ volatile("lidt %0" :: "m"(r));
    if (fl & 512) __asm__ volatile("sti");
#else
static void onsync(long long type, u64 *x) {                                 /* the firmware's saved registers: 32 general, 32 vector, then ELR SPSR FPSR ESR FAR */
    (void)type;
    u32 esr = (u32)x[99], ec = esr >> 26;
    const char *w = ec == 0 ? "Invalid instruction" : ec == 0x20 || ec == 0x21 ? "Jump to bad memory" : ec == 0x24 || ec == 0x25 ? "Bad memory access" : ec == 0x22 || ec == 0x26 ? "Alignment fault" : ec == 0x3C ? "Breakpoint" : "CPU exception";
    crashed(w, x[96], esr, x[100], x[30]);
}
void trap_init(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    static EFI_GUID gc = {0x26baccb1, 0x6f42, 0x11d4, {0xbc, 0xe7, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};
    typedef struct Cpu { void *flush, *on, *off, *state, *init; EFI_STATUS (*Register)(struct Cpu *, long long type, void (*)(long long, u64 *)); } Cpu;
    Cpu *cpu;
    if (st->BootServices->LocateProtocol(&gc, 0, (void **)&cpu) || cpu->Register(cpu, 0, onsync)) { klog("panic: this firmware keeps crashes to itself"); }
#endif
    EFI_GUID gl = GUID_LOADED_IMAGE;
    EFI_LOADED_IMAGE *li;
    if (!st->BootServices->HandleProtocol(img, &gl, (void **)&li)) { base = (u64)(uptr)li->ImageBase; size = li->ImageSize; }
}
