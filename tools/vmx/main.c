/* The virtual machine of kernel/efi/vmx.c by itself, on a pretend PC (Bochs has VT-x, QEMU on a Mac doesn't). Everything goes to the serial port. */
#include "../../kernel/efi/vmx.h"
static void outb(u16 p, u8 v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p)); } static u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p)); return v; }
static void pc(int c) { while (!(inb(0x3FD) & 0x20)) ; outb(0x3F8, (u8)c); } static void ps(const char *s) { while (*s) pc(*s++); } static void px(u64 v) { for (int i = 60; i >= 0; i -= 4) pc("0123456789abcdef"[v >> i & 15]); pc(' '); }
extern const u8 pay[]; static Vm m; static u8 *piece[2048]; static u8 pages[VM_CPUS * 4 + 8][4096] __attribute__((aligned(4096))); static char cmd[1024];
typedef struct { u64 magic, kn, rn, dn, ram; char cmd[472]; } Head;
void _start(void) __attribute__((section(".first")));
static u32 shown; void vm_show(void) { while (shown != m.conw) pc(m.con[shown++ % sizeof m.con]); }
void _start(void) {
    outb(0x3FB, 3); outb(0x21, 255); outb(0xA1, 255); ps("host: 64 bits\n"); const char *no = vmx_can(); if (no) { ps(no); for (;;) __asm__ volatile("hlt"); } const Head *h = (const Head *)0x200000; const u8 *k = (const u8 *)h + 4096, *r = k + ((h->kn + 4095) & ~4095ull), *d = r + ((h->rn + 4095) & ~4095ull);
    m.ram = h->ram; for (u64 i = 0; i < m.ram >> 21; i++) piece[i] = (u8 *)(0x40000000ull + (i << 21)); m.piece = piece; m.ept = (u64 *)pages[0]; m.msrmap = (u64 *)pages[6]; m.ncpu = 1; m.apicdiv = 100;
    { u32 a, dd; __asm__ volatile("rdtsc" : "=a"(a), "=d"(dd)); m.tscoff = -((u64)dd << 32 | a); } m.hz = 1000000000ull; { u32 q[4]; __asm__ volatile("cpuid" : "=a"(q[0]), "=b"(q[1]), "=c"(q[2]), "=d"(q[3]) : "a"(0x15), "c"(0)); }
    for (int i = 0; i < VM_CPUS; i++) { Vcpu *c = &m.cpu[i]; c->vm = &m; c->id = i; c->sipi = -1; c->vmxon = pages[8 + i * 4]; c->vmcs = pages[9 + i * 4]; c->gdt = pages[10 + i * 4]; c->tss = pages[11 + i * 4]; for (int j = 0; j < 9; j++) c->lvt[j] = 0x10000; c->lvtt = 0x10000; c->svr = 0xFF; }
    m.disk = h->dn ? d : 0; m.diskn = h->dn; vm_copy(cmd, h->cmd, sizeof h->cmd); vm_devices(&m, cmd, sizeof cmd); vmx_memory(&m); no = vmx_linux(&m, k, h->kn, h->rn ? r : 0, h->rn, cmd); if (no) { ps(no); for (;;) __asm__ volatile("hlt"); }
    ps("host: starting the guest: "); ps(cmd); pc('\n'); m.running = 1; vmx_run(&m.cpu[0]); vm_show();
    ps("\nhost: it stopped: "); ps(m.why ? m.why : m.reboot ? "restart" : "?"); ps("\nat reason qual addr "); px(m.at); px(m.code); px(m.qual); px(m.addr); ps("\ncounts "); for (int i = 0; i < 64; i++) if (m.cpu[0].count[i]) { pc('0' + i / 10); pc('0' + i % 10); pc(':'); px(m.cpu[0].count[i]); } ps("\nodd registers "); for (int i = 0; i < m.nodd; i++) px(m.odd[i]); ps("\nhost: end\n"); for (;;) __asm__ volatile("cli\n hlt");
}
