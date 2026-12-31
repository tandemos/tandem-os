/* Tandem OS - hardware: IDT, PIC, PIT, PS/2 keyboard + mouse, COM1, RTC, CPUID, E820 */
#include "os.h"

volatile u32 ticks;
char cpu_vendor[13], cpu_brand[49];
u32 mem_total, mem_top;

typedef struct { u32 edi, esi, ebp, esp, ebx, edx, ecx, eax, no, err, eip, cs, eflags; } Regs;
typedef struct { u16 lo, sel; u8 z, attr; u16 hi; } __attribute__((packed)) IdtE;
static IdtE idt[256];
static struct { u16 lim; u32 base; } __attribute__((packed)) idtr;
extern u32 isr_table[48];

static volatile int kq[64];
static volatile int kh, kt;
typedef struct { int dx, dy, b; } MPkt;
static volatile MPkt mq[128];
static volatile int mh, mt;

static const char *exc_names[] = {
    "Divide error", "Debug", "NMI", "Breakpoint", "Overflow", "Bound range", "Invalid opcode",
    "Device not available", "Double fault", "Coprocessor overrun", "Invalid TSS", "Segment not present",
    "Stack fault", "General protection fault", "Page fault", "Reserved", "x87 error", "Alignment check",
    "Machine check", "SIMD error", "Virtualization", "Control protection"};

/* ---- keyboard (scancode set 1) ---- */
static const char km[128] = "\0\x1b" "1234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static const char kms[128] = "\0\x1b" "!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
static int e0, shift, ctrl, caps;

static void kpush(int k) {
    int n = (kh + 1) & 63;
    if (n != kt) { kq[kh] = k; kh = n; }
}
int kb_get(void) {
    if (kt == kh) return -1;
    int k = kq[kt];
    kt = (kt + 1) & 63;
    return k;
}
static void kb_byte(u8 sc) {
    if (sc == 0xE0) { e0 = 1; return; }
    int rel = sc & 0x80;
    sc &= 0x7F;
    if (sc == 0x2A || sc == 0x36) { shift = !rel; e0 = 0; return; }
    if (sc == 0x1D) { ctrl = !rel; e0 = 0; return; }
    if (sc == 0x38) { e0 = 0; return; }
    if (rel) { e0 = 0; return; }
    if (e0) {
        e0 = 0;
        switch (sc) {
        case 0x48: kpush(K_UP); break;
        case 0x50: kpush(K_DOWN); break;
        case 0x4B: kpush(K_LEFT); break;
        case 0x4D: kpush(K_RIGHT); break;
        case 0x5B: case 0x5C: kpush(K_SUPER); break;
        case 0x1C: kpush('\n'); break;
        case 0x53: kpush(K_DEL); break;
        }
        return;
    }
    if (sc == 0x3A) { caps = !caps; return; }
    if (sc == 0x48) { kpush(K_UP); return; }
    if (sc == 0x50) { kpush(K_DOWN); return; }
    if (sc == 0x4B) { kpush(K_LEFT); return; }
    if (sc == 0x4D) { kpush(K_RIGHT); return; }
    char c = (shift ? kms : km)[sc];
    if (caps && c >= 'a' && c <= 'z') c -= 32;
    else if (caps && shift && c >= 'A' && c <= 'Z') c += 32;
    if (ctrl && c >= 'a' && c <= 'z') { kpush(K_CTRL | c); return; }
    if (c) kpush((u8)c);
}

/* ---- PS/2 mouse ---- */
static int mcyc;
static u8 mbuf[3];
static void ms_byte(u8 v) {
    if (mcyc == 0 && !(v & 8)) return;
    mbuf[mcyc++] = v;
    if (mcyc == 3) {
        mcyc = 0;
        int dx = mbuf[1] - ((mbuf[0] << 4) & 0x100);
        int dy = mbuf[2] - ((mbuf[0] << 3) & 0x100);
        if (mbuf[0] & 0xC0) dx = dy = 0;
        int n = (mh + 1) & 127;
        if (n != mt) { mq[mh].dx = dx; mq[mh].dy = -dy; mq[mh].b = mbuf[0] & 7; mh = n; }
    }
}
int ms_get(int *dx, int *dy, int *b) {
    if (mt == mh) return 0;
    *dx = mq[mt].dx; *dy = mq[mt].dy; *b = mq[mt].b;
    mt = (mt + 1) & 127;
    return 1;
}
static void ps2_wait_w(void) { int t = 200000; while (t-- && (inb(0x64) & 2)); }
static void ps2_wait_r(void) { int t = 200000; while (t-- && !(inb(0x64) & 1)); }
static void ms_write(u8 v) {
    ps2_wait_w(); outb(0x64, 0xD4);
    ps2_wait_w(); outb(0x60, v);
    ps2_wait_r(); inb(0x60);
}
static void mouse_init(void) {
    ps2_wait_w(); outb(0x64, 0xA8);
    ps2_wait_w(); outb(0x64, 0x20);
    ps2_wait_r();
    u8 st = inb(0x60);
    st |= 3;
    st &= ~0x20;
    ps2_wait_w(); outb(0x64, 0x60);
    ps2_wait_w(); outb(0x60, st);
    ms_write(0xF6);
    ms_write(0xF4);
}

/* ---- COM1 ---- */
#define COM1 0x3F8
static void ser_init(void) {
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x01);
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
}
void ser_putc(char c) {
    int t = 100000;
    while (t-- && !(inb(COM1 + 5) & 0x20));
    outb(COM1, c);
}
void ser_puts(const char *s) {
    for (; *s; s++) {
        if (*s == 1) { if (s[1]) s++; continue; }
        if (*s == '\n') ser_putc('\r');
        ser_putc(*s);
    }
}
int ser_getc(void) { return (inb(COM1 + 5) & 1) ? inb(COM1) : -1; }
void klog(const char *f, ...) {
    char b[300];
    va_list a; va_start(a, f);
    vfmt(b, sizeof b, f, a);
    va_end(a);
    char pre[24];
    fmt(pre, sizeof pre, "[%5u.%02u] ", ticks / 100, ticks % 100);
    ser_puts(pre);
    ser_puts(b);
    ser_puts("\n");
}

/* ---- time base ---- */
static u64 tsc0;
static u32 tsc_per_tick;
static u64 udiv64(u64 n, u32 d) {
    u32 hi = (u32)(n >> 32), lo = (u32)n, qhi = hi / d, r = hi % d, qlo;
    __asm__("divl %4" : "=a"(qlo), "=d"(r) : "a"(lo), "d"(r), "rm"(d));
    return ((u64)qhi << 32) | qlo;
}
static u8 cmos_sec(void) { outb(0x70, 0x0A); while (inb(0x71) & 0x80) { outb(0x70, 0x0A); } outb(0x70, 0); return inb(0x71); }
static void tsc_calibrate(void) {
    /* calibrate against the CMOS RTC (real wall time), not the PIT */
    u8 s = cmos_sec();
    u64 lim = rdtsc();
    while (cmos_sec() == s) if (rdtsc() - lim > 40000000000ull) return;
    u64 a = rdtsc();
    s = cmos_sec();
    while (cmos_sec() == s) if (rdtsc() - a > 40000000000ull) return;
    u64 per_sec = rdtsc() - a;
    u32 d = (u32)udiv64(per_sec, 100);
    if (d > 1000) { tsc_per_tick = d; tsc0 = rdtsc() - (u64)d * ticks; }
    klog("timebase: TSC %u kHz calibrated against the RTC", (u32)udiv64(per_sec, 1000));
}

/* ---- interrupts ---- */
void isr_handler(Regs *r) {
    if (r->no < 32) {
        const char *n = r->no < 22 ? exc_names[r->no] : "CPU exception";
        static int again;
        char w[80], d[60];
        if (again++) { if (again == 2) panic_plain(); for (;;) __asm__ volatile("cli; hlt"); }
        fmt(w, sizeof w, "%s in the kernel at %x", n, r->eip); fmt(d, sizeof d, "code %x, up %u s", r->err, ticks / 100);
        panic_screen(w, d);
        for (;;) __asm__ volatile("cli; hlt");
    }
    int irq = r->no - 32;
    if (irq == 0) {
        /* PIT interrupts can merge when the CPU is busy (notably under emulators),
         * so once calibrated, time comes from the TSC and the PIT just samples it. */
        if (tsc_per_tick) { u32 t = (u32)udiv64(rdtsc() - tsc0, tsc_per_tick); if ((int)(t - ticks) > 0) ticks = t; }
        else ticks++;
    }
    else if (irq == 1 || irq == 12) {
        u8 st = inb(0x64);
        if (st & 1) {
            u8 v = inb(0x60);
            if (st & 0x20) ms_byte(v); else kb_byte(v);
        }
    }
    if (irq >= 8) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}
static void idt_set(int i, u32 h) {
    idt[i].lo = h & 0xFFFF;
    idt[i].hi = h >> 16;
    idt[i].sel = 0x08;
    idt[i].z = 0;
    idt[i].attr = 0x8E;
}
static void pic_init(void) {
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait(); outb(0xA1, 0x28); io_wait();
    outb(0x21, 4); io_wait(); outb(0xA1, 2); io_wait();
    outb(0x21, 1); io_wait(); outb(0xA1, 1); io_wait();
    outb(0x21, (u8)~((1 << 0) | (1 << 1) | (1 << 2)));
    outb(0xA1, (u8)~(1 << 4));
}
static void pit_init(u32 hz) {
    u32 d = 1193182 / hz;
    outb(0x43, 0x36);
    outb(0x40, d & 0xFF);
    outb(0x40, d >> 8);
}

/* ---- CPU + memory ---- */
static void cpuid(u32 l, u32 *a, u32 *b, u32 *c, u32 *d) {
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(l), "c"(0));
}
static void cpu_detect(void) {
    u32 a, b, c, d;
    cpuid(0, &a, &b, &c, &d);
    memcpy(cpu_vendor, &b, 4); memcpy(cpu_vendor + 4, &d, 4); memcpy(cpu_vendor + 8, &c, 4);
    cpu_vendor[12] = 0;
    cpuid(0x80000000, &a, &b, &c, &d);
    if (a >= 0x80000004) {
        u32 r[12];
        for (int i = 0; i < 3; i++) cpuid(0x80000002 + i, &r[i * 4], &r[i * 4 + 1], &r[i * 4 + 2], &r[i * 4 + 3]);
        char *s = (char *)r;
        s[47] = 0;
        while (*s == ' ') s++;
        scpy(cpu_brand, s, 49);
    } else scpy(cpu_brand, cpu_vendor, 49);
}
static void mem_detect(void) {
    u32 n = BOOTINFO->e820n;
    u8 *e = (u8 *)0x6000;
    for (u32 i = 0; i < n; i++, e += 24) {
        u32 base = *(u32 *)e, bhi = *(u32 *)(e + 4), len = *(u32 *)(e + 8), lhi = *(u32 *)(e + 12), type = *(u32 *)(e + 16);
        if (type != 1 || bhi) continue;
        if (lhi || base + len < base) len = 0xF0000000 - base;
        mem_total += len;
        if (base + len > mem_top) mem_top = base + len;
    }
    /* the heap is one contiguous range from 16 MiB: stop at the end of the usable region
     * that contains it (UEFI memory maps have reserved holes further up) */
    e = (u8 *)0x6000;
    for (u32 i = 0; i < n; i++, e += 24) {
        u32 base = *(u32 *)e, bhi = *(u32 *)(e + 4), len = *(u32 *)(e + 8), lhi = *(u32 *)(e + 12), type = *(u32 *)(e + 16);
        if (type != 1 || bhi) continue;
        u32 end = (lhi || base + len < base) ? 0xF0000000 : base + len;
        if (base <= 0x1000000 && end > 0x1000000) mem_top = end;
    }
    if (mem_top > 0xF0000000) mem_top = 0xF0000000;
    if (!mem_total) { mem_total = 64 << 20; mem_top = 64 << 20; }
}

void hw_init(void) {
    ser_init();
    cpu_detect();
    mem_detect();
    for (int i = 0; i < 48; i++) idt_set(i, isr_table[i]);
    idtr.lim = sizeof idt - 1;
    idtr.base = (u32)idt;
    __asm__ volatile("lidt %0" ::"m"(idtr));
    pic_init();
    pit_init(100);
    while (inb(0x64) & 1) inb(0x60);
    mouse_init();
    while (inb(0x64) & 1) inb(0x60);
    __asm__ volatile("sti");
    tsc_calibrate();
}

/* ---- RTC ---- */
static u8 cmos(u8 r) { outb(0x70, r); return inb(0x71); }
static int bcd(int v) { return (v & 15) + (v >> 4) * 10; }
void rtc_time(int *h, int *m, int *s) {
    while (cmos(0x0A) & 0x80);
    int B = cmos(0x0B), ss = cmos(0), mm = cmos(2), hh = cmos(4);
    if (!(B & 4)) { ss = bcd(ss); mm = bcd(mm); hh = bcd(hh & 0x7F) | (hh & 0x80); }
    if (!(B & 2) && (hh & 0x80)) hh = ((hh & 0x7F) + 12) % 24;
    *h = hh & 0x7F; *m = mm; *s = ss;
}
void rtc_date(int *y, int *mo, int *d) {
    while (cmos(0x0A) & 0x80);
    int B = cmos(0x0B), dd = cmos(7), mm = cmos(8), yy = cmos(9);
    if (!(B & 4)) { dd = bcd(dd); mm = bcd(mm); yy = bcd(yy); }
    *y = 2000 + yy; *mo = mm; *d = dd;
}

int clock_state(void) { return 0; }
int vr_on(void) { return 0; } void vr_draw(void) {} void vr_key(int k) { (void)k; } void vr_click(int d) { (void)d; } int vr_tick(void) { return 0; } void vr_register(void) {} void craft_register(void) {}
/* DOS works here too: kernel/dos.c and the Rust PC, with a few programs built in (dos/built-in.asm), because this Tandem can't read drives. */
u8 *drive_file(const char *p, u32 *n, u32 max) { (void)p; (void)n; (void)max; return 0; } u8 *gunzip(const u8 *s, u32 n, u32 max, u32 *len) { (void)s; (void)n; (void)max; (void)len; return 0; } int guard(const char *w, void (*fn)(void *), void *a) { (void)w; fn(a); return 1; }
int sse_on(void) {                                                            /* the Rust half counts with SSE2 */
    u32 a = 1, b, c, d; __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d)); if (!(d >> 26 & 1)) return 0; __asm__ volatile("movl %%cr0, %0; andl $~12, %0; orl $2, %0; movl %0, %%cr0; movl %%cr4, %0; orl $0x600, %0; movl %0, %%cr4; fninit" : "=r"(a)); return 1;
}
u64 plat_ns(void) { u64 t = rdtsc() - tsc0; if (!tsc_per_tick) return (u64)ticks * 10000000; u32 k = (u32)udiv64(t, tsc_per_tick), r = (u32)(t - (u64)k * tsc_per_tick); return (u64)k * 10000000 + udiv64((u64)r * 10000000, tsc_per_tick); }
int bcmp(const void *a, const void *b, unsigned long n) { return memcmp(a, b, n); } _Noreturn void rust_panic(const u8 *m, u32 n) { char b[80]; if (n > 79) n = 79; memcpy(b, m, n); b[n] = 0; klog("rust: something impossible happened in %s", b); __builtin_trap(); }
extern const u8 dosbin[]; void dos_builtin(void) {
    int d = fs_resolve("/Programs", 0); if (d < 0) d = fs_new(0, "Programs", 1, 0); const u8 *p = dosbin; while (*p) { char n[14]; int k = 0; while ((n[k] = (char)*p++)) k++; u32 l = p[0] | p[1] << 8; p += 2; int f = fs_new(d, n, 0, ""); if (f > 0) fs_set(f, (const char *)p, (int)l); p += l; }
}
int temple_have(void) { return 0; } int temple_on(void) { return 0; } int temple_tick(void) { return 0; } void temple_stop(void) {} void temple_register(void) {} void temple_cmd(int ac, char **av, const char *r, void (*o)(const char *)) { (void)ac; (void)av; (void)r; o("TempleOS needs the UEFI version of Tandem.\n"); }
void sleep_ticks(u32 n) {
    u32 t = ticks + n;
    while ((int)(t - ticks) > 0) __asm__ volatile("hlt");
}
void reboot(void) {
    klog("reboot requested");
    ps2_wait_w();
    outb(0x64, 0xFE);
    for (;;) __asm__ volatile("cli; hlt");
}
void poweroff(void) {
    klog("power off requested");
    outw(0x604, 0x2000);
    outw(0xB004, 0x2000);
    outw(0x4004, 0x3400);
    for (;;) __asm__ volatile("cli; hlt");
}

/* ---- platform layer for the bare-metal PC build ---- */
const u8 *font8x16p = (const u8 *)0x5000;          /* VGA BIOS font copied by TandemBoot / CCL */
static u8 *fbp;
static int fpitch;
u64 cycles(void) { return rdtsc(); }
void plat_idle(void) { __asm__ volatile("hlt"); }
const char *plat_name(void) { return BOOTINFO->drive == 0xEF ? "PC (UEFI, bare metal)" : "PC (BIOS)"; }
void plat_present_span(const u32 *row, int y, int x0, int x1) {
    memcpy32(fbp + y * fpitch + x0 * 4, row + x0, x1 - x0 + 1);
}
void plat_present_end(void) {}

void kmain(void) {
    if (BOOTINFO->magic != 0x314D4454) { for (;;) __asm__ volatile("cli; hlt"); }
    hw_init();
    u32 hs = 0x1000000, he = mem_top;
    if (he < hs + (32u << 20)) he = hs + (32u << 20);
    heap_init(hs, he);
    fbp = (u8 *)BOOTINFO->fb;
    fpitch = BOOTINFO->pitch;
    gfx_init(BOOTINFO->w, BOOTINFO->h);
    klog("framebuffer %dx%d, %u MiB RAM, heap %u MiB", W, H, mem_total >> 20, (he - hs) >> 20);
    tandem_main();
}

/* The 32-bit legacy kernel has no FPU setup, so it doesn't run WebAssembly apps (UEFI builds do). */
void plat_load_apps(void) {}
#include "efi/wifi.h"
int wifi_ready(void) { return 0; }
void wifi_joined(void) {}
int wifi_built(void) { return 0; }
int wifi_scan(void) { return 0; }
int wifi_count(void) { return 0; }
const Bss *wifi_net(int i) { (void)i; return 0; }
int wifi_join(const char *n, int l, const char *p, int w) { (void)w; (void)n; (void)l; (void)p; return 0; }
const char *wifi_why(void) { return "This simpler version of Tandem has no networking."; }
int linux_have(void) { return 0; }
int linux_state(void) { return 0; }
const char *linux_ver(void) { return ""; }
const char *linux_start(void) { return "Needs the UEFI version of Tandem."; }
void linux_stop(void) {}
int linux_tick(void) { return 0; }
void linux_attach(void (*o)(void *, const char *, int), void *c) { (void)o; (void)c; }
void linux_type(int k) { (void)k; }
int cores(void) { return 1; }
void cores_init(void) {}
void cpu_cmd(void (*out)(const char *)) { out("Needs the UEFI version of Tandem.\n"); }
/* no Guard here, so no root either (see cmd_root) */
int guard_locked(int n) {                                                      /* the same folders as in guard.c */
    static const char *const L[] = {"System", "etc", "Programs", "Applications", "Quarantine", "Packages", "Accounts", 0}; for (int i = 0; n > 0 && i < 64; i++, n = fs[n].parent) if (!fs[n].parent) { for (int k = 0; L[k]; k++) if (!scmp(fs[n].name, L[k])) return 1; return 0; } return 0;
}
int guard_new(const char *prog, int parent, const char *name) { (void)prog; (void)parent; (void)name; return 0; }
void guard_hash(const u8 *d, u32 n, char *hex) { (void)d; (void)n; hex[0] = 0; }
void rand_bytes(void *b, u32 n) { for (u8 *p = b; n--;) *p++ = (u8)rnd(); }
int tapp_add(const u8 *d, u32 n, const char *from, char *why, int wn) { (void)d; (void)n; (void)from; scpy(why, "Needs the UEFI version of Tandem.", wn); return 0; }
int tapp_remove(const char *id, char *why, int wn) { (void)id; (void)why; (void)wn; return 1; }
void gpu_describe(Sb *o) { sb_add(o, "Needs the UEFI version of Tandem.\n"); }
void fps_cmd(void (*out)(const char *)) { out("Needs the UEFI version of Tandem.\n"); }
void tapp_cmd(int f, void (*out)(const char *)) { (void)f; out("Needs the UEFI version of Tandem.\n"); }
int tapp_install(const u8 *pkg, u32 len, const char *origin) { (void)pkg; (void)len; (void)origin; return -1; }
int tapp_count(void) { return 0; }
void serve_boot(void) {} void serve_tick(void) {} int serve_screen(void) { return 0; } int serve_busy(void) { return 0; } void serve_wake(void) {} void serve_draw(void) {} void serve_cmd(int ac, char **av, int g, void (*o)(const char *)) { (void)ac; (void)av; (void)g; o("Needs the UEFI version of Tandem.\n"); }
void disk_util(Sb *o, int df) { (void)df; sb_add(o, "Needs the UEFI version of Tandem.\n"); } int upd_screen(void) { return 0; } void upd_draw(void) {} void upd_key(int k) { (void)k; }
void fox_register(void) {} int fox_running(void) { return 0; } void emu_register(void) {} void eilik_register(void) {} void eilik_text(Sb *o) { (void)o; } int file_open(int n) { if (!dos_is(n)) return 0; dos_open(n, 0); return 1; } int jar_is(int n) { (void)n; return 0; } int jar_have(void) { return 0; } int jar_on(void) { return 0; } int guard_start(int n, char *w, int k) { (void)n; (void)w; (void)k; return 1; }
const char *jar_start(int f, const char *a, int c, int r, void (*o)(void *, const char *, int), void *x, void (*d)(void *, int, const char *)) { (void)f; (void)a; (void)c; (void)r; (void)o; (void)x; (void)d; return "Java needs the UEFI version of Tandem."; }
/* ... and neither does it run Linux, Windows or Mac programs. */
int prog_kind(int n) { (void)n; return 0; }
const char *prog_kindname(int n) { (void)n; return "program"; }
int prog_isgui(int n) { (void)n; return 0; }
int prog_find(const char *s, int c) { (void)s; (void)c; return -1; }
int prog_start(int n, const char *a, int c, void (*o)(void *, const char *, int), void *x, void (*d)(void *, int, const char *), int p) { (void)n; (void)a; (void)c; (void)o; (void)x; (void)d; (void)p; return 0; }
const char *prog_error(void) { return "Programs need the UEFI version of Tandem."; }
void prog_input(int i, int k) { (void)i; (void)k; }
int prog_alive(int i) { (void)i; return 0; }
void prog_size(int i, int c, int r) { (void)i; (void)c; (void)r; }
void prog_kill(int i) { (void)i; }
int prog_busy(void) { return 0; }
Win *prog_open(int n, int a) { (void)n; (void)a; return 0; }
void prog_capture(int n, const char *a, int c, Sb *o) { (void)n; (void)a; (void)c; (void)o; }
void prog_dock(const char *t) { (void)t; }
void gui_register(void) {}
void gui_release(void) {}
void gui_hover(void) {}
int gui_askclose(Win *w) { (void)w; return 0; }
void plat_poll(void) {}
void prog_quiet(int i) { (void)i; }
/* ... and it has no network card driver. */
void net_poll(void) {}
void net_pump(void) {}
int net_online(char *ip) { ip[0] = 0; return -1; }
void net_describe(Sb *o) { sb_add(o, "Networking needs the UEFI version of Tandem.\n"); }
void net_stat(Sb *o) { net_describe(o); }
int net_config(const char *a, char *e, int n) { (void)a; scpy(e, "Networking needs the UEFI version of Tandem.", n); return 0; }
int netcmd(int k, const char *s, int c, void (*o)(void *, const char *, int), void *x, void (*d)(void *, int, const char *)) { (void)k; (void)s; (void)c; (void)o; (void)x; (void)d; return 0; }
int netcmd_alive(int i) { (void)i; return 0; }
void netcmd_stop(int i, int q) { (void)i; (void)q; }
void netcmd_tick(void) {}
void web_register(void) {}
void anet_tick(void) {}
int anet_state(char *u, int n) { (void)n; u[0] = 0; return -1; }
void anet_set(int v) { (void)v; }
int anet_peer(int i, char *b, int n) { (void)i; (void)b; (void)n; return 0; }
void anet_drop(int i) { (void)i; }
void anet_draw(void) {}
int tb_look(int k) { (void)k; return 0; } int tb_config(void) { return -1; }
int power_now = 1; void power_tick(void) {} int power_doze(void) { return 0; } int app_gaming(void) { return 0; } void ptr_describe(Sb *o) { (void)o; } void power_describe(char *b, int n) { scpy(b, "Normal", n); } void power_cmd(int ac, char **av, void (*out)(const char *)) { (void)ac; (void)av; out("Needs the UEFI version of Tandem.\n"); }
void anet_person(void) {} int anet_esc(void) { return 0; } int anet_full(char *w, int n) { (void)w; (void)n; return 0; } void anet_reopen(void) {} int anet_shut(void) { return 0; } int anet_trusted(void) { return 0; } void anet_forget(void) {}
int anet_click(int x, int y, int r) { (void)x; (void)y; (void)r; return 0; }
void web_text(Win *w, Sb *o) { (void)w; (void)o; }
/* ... and no disk driver. */
void hw_report(Sb *o) { sb_add(o, "Needs the UEFI version of Tandem.\n"); }
void hw_wifi(Sb *o) { hw_report(o); }
void wifi_cmd(int ac, char **av, const char *r, void (*out)(const char *)) { (void)ac; (void)av; (void)r; out("Needs the UEFI version of Tandem.\n"); }
void guard_register(void) { }
void guard_icon(int x, int y, int s, u32 c) { (void)x; (void)y; (void)s; (void)c; }
void guard_cmd(int ac, char **av, int agent, void (*out)(const char *)) { (void)ac; (void)av; (void)agent; out("Needs the UEFI version of Tandem.\n"); }
int battery(int *st) { *st = 0; return -1; }
void bat_tick(void) { }
void bat_osd(void) { }
void bat_report(Sb *o) { hw_report(o); }
int hw_save(const char *s, int n) { (void)s; (void)n; return 0; }
int upd_auto = 1;
void upd_tick(void) {}
void upd_check(void) {}
void upd_press(void) {}
const char *upd_label(void) { return "Check now"; }
int upd_ready(void) { return 0; }
void upd_describe(char *b, int n) { scpy(b, "Needs the UEFI version of Tandem.", n); }
void disk_load(void) {}
void disk_settings(void) {}
void disk_tick(void) {}
int disk_sync(void) { return 0; }
int disk_busy(void) { return 0; }
int disk_live(void) { return 1; }
int boot_state(void) { return -1; }
int snd_on(void) { return 0; } const char *snd_what(void) { return "Sound needs the UEFI version of Tandem"; } void snd_stop(void) {} void snd_tick(void) {}
int boot_first(int on) { (void)on; return 0; }
void boot_list(Sb *o) { sb_fmt(o, "Needs the UEFI version of Tandem.\n"); }
void disk_describe(Sb *o) { sb_add(o, "Disks need the UEFI version of Tandem.\n"); }

/* steps protect against UEFI firmware crashes; there is none here */
int boot_step(const char *name, void (*fn)(void)) { (void)name; fn(); return 1; }
void step_report(void) { }
int step_skips(void) { return 0; }
const char *step_skip(int i) { (void)i; return ""; }
void tb_register(void) { }
void tb_draw(int x, int y) { (void)x; (void)y; }
void tb_osd(void) { }
int tb_star(const char *k) { (void)k; return 0; }
void tb_find(Sb *o, int k) { (void)k; hw_report(o); }
int kernel_start(const u8 *p, u32 n) { (void)p; (void)n; return 0; }
void tb_wake(Sb *o) { hw_report(o); }
void tb_tick(void) { }
void tb_sleep(void) { }
#ifdef TANDEM_CHAOS
int chaos_left; int chaos_wipe(void) { return 0; } void chaos_tick(void) { if (chaos_left) { chaos_left = 0; reboot(); } }      /* the chaos box is a UEFI machine */
#endif
