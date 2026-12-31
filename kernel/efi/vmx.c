/* Tandem OS - a virtual machine on the real processor (Intel VT-x), for a guest that needs full speed, like the Linux that Firefox runs on.
 * Written from Intel's Software Developer's Manual, volume 3C. Every virtual processor lives on a core of its own that Tandem doesn't use meanwhile, so
 * nothing has to be switched back and forth: the guest leaves for us only when it asks for something, and at least a thousand times a second.
 * The guest sees: memory from 0, an x2APIC, one I/O APIC, a serial port, and virtio devices (vmdev.h). It can't reach anything else.
 * This file has no floating point and calls nobody (built with -mgeneral-regs-only): the guest's registers stay where they are. */
#include "vmx.h"
#if defined(__x86_64__)
#define KEEP static __attribute__((unused))
static inline u64 rdmsr_(u32 r) { u32 a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(r)); return (u64)d << 32 | a; }
static inline void wrmsr_(u32 r, u64 v) { __asm__ volatile("wrmsr" : : "c"(r), "a"((u32)v), "d"((u32)(v >> 32))); }
static inline u64 tsc_(void) { u32 a, d; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); return (u64)d << 32 | a; }
static inline void cpuid_(u32 l, u32 s, u32 *r) { __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(l), "c"(s)); }
static inline u64 vr(u64 f) { u64 v = 0; __asm__ volatile("vmread %1, %0" : "=r"(v) : "r"(f) : "cc"); return v; }
static inline void vw(u64 f, u64 v) { __asm__ volatile("vmwrite %1, %0" : : "r"(f), "r"(v) : "cc"); }
void vm_copy(void *d, const void *s, u64 n) { __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory"); }
void vm_zero(void *d, u64 n) { __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(0) : "memory"); }
void vm_lock(volatile u32 *l) { while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) __asm__ volatile("pause"); }
void vm_unlock(volatile u32 *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }

/* ---- the guest's memory: pieces of 2 MB, wherever Tandem had them */
u8 *vm_mem(Vm *m, u64 gpa, u64 n) { if (gpa >= m->ram || n > m->ram - gpa || (n && gpa >> 21 != (gpa + n - 1) >> 21)) return 0; return m->piece[gpa >> 21] + (gpa & 0x1FFFFF); }
int vm_get(Vm *m, u64 gpa, void *d, u64 n) { u8 *o = d; while (n) { u64 k = 0x200000 - (gpa & 0x1FFFFF); if (k > n) k = n; u8 *p = vm_mem(m, gpa, k); if (!p) return 0; vm_copy(o, p, k); o += k; gpa += k; n -= k; } return 1; }
int vm_put(Vm *m, u64 gpa, const void *s, u64 n) { const u8 *i = s; while (n) { u64 k = 0x200000 - (gpa & 0x1FFFFF); if (k > n) k = n; u8 *p = vm_mem(m, gpa, k); if (!p) return 0; vm_copy(p, i, k); i += k; gpa += k; n -= k; } return 1; }
static u64 r64g(Vm *m, u64 a) { u64 v = 0; vm_get(m, a, &v, 8); return v; }
static int linear(Vcpu *c, u64 va, u64 *pa) {                                   /* through the guest's own page tables */
    if (!(vr(0x6800) >> 31 & 1)) { *pa = va; return 1; }
    u64 t = vr(0x6802) & 0xFFFFFFFFFF000ull; int l = vr(0x6804) >> 12 & 1 ? 5 : 4;
    for (; l > 0; l--) { int sh = 12 + 9 * (l - 1); u64 e = r64g(c->vm, t + (va >> sh & 511) * 8); if (!(e & 1)) return 0; if (l == 1 || (l < 4 && (e & 0x80))) { u64 k = (1ull << sh) - 1; *pa = (e & 0xFFFFFFFFFF000ull & ~k) | (va & k); return 1; } t = e & 0xFFFFFFFFFF000ull; }
    return 0;
}

/* ---- interrupts: a local APIC for each processor (x2APIC, all through registers) and one I/O APIC */
static int top(const volatile u32 *b) { for (int i = 7; i >= 0; i--) { u32 v = b[i]; if (v) return i * 32 + 31 - __builtin_clz(v); } return -1; }
void vm_irqto(Vcpu *c, int v) { if (v > 15 && v < 256) __atomic_or_fetch(&c->irr[v >> 5], 1u << (v & 31), __ATOMIC_ACQ_REL); }
static void ipi(Vcpu *c, u64 icr) {
    Vm *m = c->vm; u32 to = (u32)(icr >> 32), mode = icr >> 8 & 7, sh = icr >> 18 & 3; int v = icr & 255;
    for (int i = 0; i < m->ncpu; i++) {
        Vcpu *t = &m->cpu[i]; int hit = sh == 1 ? t == c : sh == 2 ? 1 : sh == 3 ? t != c : to == 0xFFFFFFFF ? 1 : icr >> 11 & 1 ? (to >> 16) == t->id >> 4 && (to >> (t->id & 15) & 1) : to == (u32)t->id; if (!hit) continue;
        if (mode == 0 || mode == 1) vm_irqto(t, v); else if (mode == 4) t->nmi = 1; else if (mode == 5) { if (!(icr >> 15 & 1) || (icr >> 14 & 1)) { if (t != c) __atomic_store_n(&t->sipi, -1, __ATOMIC_RELEASE); } } else if (mode == 6) { int w = -1; __atomic_compare_exchange_n(&t->sipi, &w, v, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED); }
    }
}
static void io_fire(Vm *m, int pin) { u64 e = m->redir[pin]; if (e >> 16 & 1) return; if (e >> 15 & 1) { if (e >> 14 & 1) return; m->redir[pin] |= 1 << 14; } u32 to = (u32)(e >> 56); int v = e & 255;
    for (int i = 0; i < m->ncpu; i++) if (e >> 11 & 1 ? to >> i & 1 : to == (u32)i || to == 255) { vm_irqto(&m->cpu[i], v); if ((e >> 8 & 7) == 1) break; } }
void vm_pin(Vm *m, int pin, int on) { vm_lock(&m->iolock); int was = m->line >> pin & 1; if (on) m->line |= 1u << pin; else m->line &= ~(1u << pin); if (on && (!was || m->redir[pin] >> 15 & 1)) io_fire(m, pin); vm_unlock(&m->iolock); }
static void io_eoi(Vm *m, int v) { vm_lock(&m->iolock); for (int i = 0; i < 24; i++) if ((m->redir[i] >> 14 & 1) && (int)(m->redir[i] & 255) == v) { m->redir[i] &= ~(1ull << 14); if (m->line >> i & 1) io_fire(m, i); } vm_unlock(&m->iolock); }
static u32 ioapic(Vm *m, u32 off, int wr, u32 v) {
    if (off == 0) { if (wr) m->iosel = v & 255; return m->iosel; } if (off != 0x10) return 0; u32 s = m->iosel, r = 0; vm_lock(&m->iolock);
    if (s == 0) r = 0; else if (s == 1) r = 0x170011; else if (s >= 16 && s < 64) { int p = (int)(s - 16) >> 1; u64 *e = &m->redir[p]; if (!wr) r = s & 1 ? (u32)(*e >> 32) : (u32)*e; else { if (s & 1) *e = (*e & 0xFFFFFFFF) | (u64)v << 32; else *e = (*e & 0xFFFFFFFF00005000ull) | (v & ~0x5000u); if (!(*e >> 15 & 1)) *e &= ~(1ull << 14); if (!(s & 1) && (m->line >> p & 1) && (*e >> 15 & 1)) io_fire(m, p); } }
    vm_unlock(&m->iolock); return r;
}
static u32 left(Vcpu *c) { if (!c->tcount) return 0; u64 t = tsc_() - c->tstart, k = t / c->tdiv; if (c->lvtt >> 17 & 1) return c->tcount - (u32)(k % c->tcount); return k >= c->tcount ? 0 : c->tcount - (u32)k; }
static u32 divs(u32 d) { static const u8 s[8] = {2, 4, 8, 16, 32, 64, 128, 1}; return s[(d & 3) | (d >> 1 & 4)]; }
static int apic_rd(Vcpu *c, u32 r, u64 *v) {
    *v = 0; if (r >= 0x810 && r < 0x818) { *v = c->isr[r - 0x810]; return 1; } if (r >= 0x818 && r < 0x820) return 1; if (r >= 0x820 && r < 0x828) { *v = c->irr[r - 0x820]; return 1; }
    switch (r) { case 0x802: *v = c->id; break; case 0x803: *v = 0x50014; break; case 0x808: *v = c->tpr; break; case 0x80A: { int s = top(c->isr); u32 p = s < 0 ? 0 : s & 0xF0; *v = (c->tpr & 0xF0) >= p ? c->tpr : p; break; } case 0x80D: *v = (u64)(c->id >> 4) << 16 | 1u << (c->id & 15); break; case 0x80F: *v = c->svr; break; case 0x828: break; case 0x830: *v = c->icr; break;
        case 0x82F: case 0x833: case 0x834: case 0x835: case 0x836: case 0x837: *v = c->lvt[r - 0x82F]; break; case 0x832: *v = c->lvtt; break; case 0x838: *v = c->tcount; break; case 0x839: *v = left(c); break; case 0x83E: *v = c->dcr; break; default: return 0; } return 1;
}
static void arm(Vcpu *c) { c->tdiv = divs(c->dcr) * (u64)c->vm->apicdiv; c->tstart = tsc_(); c->due = c->tcount && (c->lvtt >> 17 & 3) != 2 ? c->tstart + c->tcount * c->tdiv : 0; }
static int apic_wr(Vcpu *c, u32 r, u64 v) {
    switch (r) { case 0x808: c->tpr = v & 255; break; case 0x80B: { int s = top(c->isr); if (s >= 0) { c->isr[s >> 5] &= ~(1u << (s & 31)); io_eoi(c->vm, s); } break; } case 0x80F: c->svr = (u32)v; break; case 0x828: break; case 0x830: c->icr = v; ipi(c, v); break; case 0x83F: vm_irqto(c, v & 255); break;
        case 0x82F: case 0x833: case 0x834: case 0x835: case 0x836: case 0x837: c->lvt[r - 0x82F] = (u32)v; break; case 0x832: if ((c->lvtt ^ (u32)v) >> 17 & 3) { c->due = 0; c->tcount = 0; } c->lvtt = (u32)v; break; case 0x838: c->tcount = (u32)v; arm(c); break; case 0x83E: c->dcr = v & 11; if (c->due) arm(c); break; default: return 0; } return 1;
}
static void timer(Vcpu *c, u64 now) { if (!c->due || now < c->due) return; if (!(c->lvtt >> 16 & 1)) vm_irqto(c, c->lvtt & 255); if ((c->lvtt >> 17 & 3) == 1 && c->tcount) { u64 p = c->tcount * c->tdiv; c->due += p; c->tstart += p; if (c->due < now) { c->tstart = now; c->due = now + p; } } else c->due = 0; }

/* ---- the control structure */
enum { PIN = 0x4000, PROC = 0x4002, EXC = 0x4004, XCTL = 0x400C, ECTL = 0x4012, EINT = 0x4016, EERR = 0x4018, ELEN = 0x401A, PROC2 = 0x401E, WHY = 0x4402, XINT = 0x4404, XERR = 0x4406, IDTV = 0x4408, IDTE = 0x440A, XLEN = 0x440C, BLOCK = 0x4824, ACT = 0x4826, PTMR = 0x482E, QUAL = 0x6400, GPA = 0x2400, RIP = 0x681E, RSP = 0x681C, RFL = 0x6820, CR0G = 0x6800, CR3G = 0x6802, CR4G = 0x6804, EFERG = 0x2806 };
static u32 fit(u32 msr, u32 want) { u64 v = rdmsr_(msr); return (want | (u32)v) & (u32)(v >> 32); }
static void seg(int i, u32 sel, u64 base, u32 lim, u32 ar) { vw(0x800 + (u32)i * 2, sel); vw(0x4800 + (u32)i * 2, lim); vw(0x4814 + (u32)i * 2, ar); vw(0x6806 + (u32)i * 2, base); }      /* es cs ss ds fs gs ldtr tr */
#define CR0OWN (0x20ull | 0x60000000ull)                                       /* NE, CD, NW: what the guest wants isn't what it gets */
static u64 cr0fix(u64 v) { return (v | 0x20) & ~0x60000000ull; }
static void set_cr0(Vcpu *c, u64 v) {
    u64 old = (vr(CR0G) & ~CR0OWN) | (vr(0x6004) & CR0OWN); vw(0x6004, v); vw(CR0G, cr0fix(v)); (void)c;
    if ((old ^ v) >> 31 & 1) { u64 e = vr(EFERG); if (v >> 31 & 1 && e >> 8 & 1) e |= 1 << 10; else e &= ~(1ull << 10); vw(EFERG, e); u32 t = (u32)vr(ECTL); vw(ECTL, e >> 10 & 1 ? t | 0x200 : t & ~0x200u); if (e >> 10 & 1) { u32 a = (u32)vr(0x4822); if ((a & 15) != 11) vw(0x4822, (a & ~15u) | 11); } }
}
static void real_mode(Vcpu *c, int v) {                                        /* where a second processor begins: 16 bits, at page v */
    for (int i = 0; i < 6; i++) seg(i, 0, 0, 0xFFFF, i == 1 ? 0x9B : 0x93); seg(1, (u32)v << 8, (u64)v << 12, 0xFFFF, 0x9B); seg(6, 0, 0, 0xFFFF, 0x82); seg(7, 0, 0, 0xFFFF, 0x8B);
    vw(0x6816, 0); vw(0x4810, 0xFFFF); vw(0x6818, 0); vw(0x4812, 0xFFFF); vw(0x6004, 0x60000010); vw(CR0G, 0x30); vw(CR3G, 0); vw(0x6006, 0); vw(CR4G, 0x2000); vw(EFERG, 0); vw(ECTL, vr(ECTL) & ~0x200ull); vw(RIP, 0); vw(RSP, 0); vw(RFL, 2); for (int i = 0; i < 16; i++) c->r[i] = 0; c->r[2] = 0x600;
}
static void long_mode(Vcpu *c) {                                              /* where the first one begins: 64 bits, as Linux asks for in Documentation/arch/x86/boot.rst */
    for (int i = 0; i < 6; i++) seg(i, 0x18, 0, 0xFFFFFFFF, 0xC093); seg(1, 0x10, 0, 0xFFFFFFFF, 0xA09B); seg(6, 0, 0, 0xFFFF, 0x82); seg(7, 0x20, 0, 0x67, 0x8B);
    vw(0x6816, VM_GDT); vw(0x4810, 47); vw(0x6818, 0); vw(0x4812, 0); vw(0x6004, 0x80000011); vw(CR0G, 0x80000031); vw(CR3G, VM_PT); vw(0x6006, 0x20); vw(CR4G, 0x2020); vw(EFERG, 0x500); vw(ECTL, vr(ECTL) | 0x200); vw(RIP, c->vm->entry); vw(RSP, VM_PT - 16); vw(RFL, 2); for (int i = 0; i < 16; i++) c->r[i] = 0; c->r[6] = VM_ZERO;
}
extern void vmx_exit(void); extern int vmx_enter(u64 *regs, int again);
static int setup(Vcpu *c) {
    Vm *m = c->vm; u64 basic = rdmsr_(0x480); int t = basic >> 55 & 1; u32 pin = fit(t ? 0x48D : 0x481, 0x49), pr = fit(t ? 0x48E : 0x482, 0x91180080 | 1 << 3), p2 = fit(0x48B, 0x2 | 0x8 | 0x20 | 0x80 | 0x1000 | 0x100000), xc = fit(t ? 0x48F : 0x483, 0x1C0200 | 1 << 21), ec = fit(t ? 0x490 : 0x484, 0xC200);
    if (!(pin & 0x40) || !(pr >> 31) || !(p2 & 2) || !(p2 & 0x80) || !(pr >> 28 & 1)) { m->why = "this processor's virtual machines lack something"; return 0; } m->p2 = p2;
    vw(PIN, pin); vw(PROC, pr); vw(PROC2, p2); vw(XCTL, xc); vw(ECTL, ec); vw(EXC, 0); vw(0x4006, 0); vw(0x4008, 0); vw(0x400A, 0); vw(0x400E, 0); vw(0x4010, 0); vw(0x4014, 0); vw(EINT, 0);
    vw(0x2004, (u64)m->msrmap); vw(0x201A, (u64)m->ept | 0x1E); vw(0x2010, m->tscoff); vw(0x2800, ~0ull); vw(0, (u64)c->id + 1); vw(0x202C, 0); vw(0x6000, CR0OWN); vw(0x6002, 0x2000);
    u64 cr0, cr3, cr4; u16 s[6]; __asm__ volatile("movq %%cr0, %0" : "=r"(cr0)); __asm__ volatile("movq %%cr3, %0" : "=r"(cr3)); __asm__ volatile("movq %%cr4, %0" : "=r"(cr4)); __asm__ volatile("movw %%es, %0" : "=r"(s[0])); __asm__ volatile("movw %%cs, %0" : "=r"(s[1])); __asm__ volatile("movw %%ss, %0" : "=r"(s[2])); __asm__ volatile("movw %%ds, %0" : "=r"(s[3])); __asm__ volatile("movw %%fs, %0" : "=r"(s[4])); __asm__ volatile("movw %%gs, %0" : "=r"(s[5]));
    for (u32 i = 0; i < 6; i++) vw(0xC00 + i * 2, s[i] & ~7u); vw(0xC0C, c->tr); vw(0x6C00, cr0); vw(0x6C02, cr3); vw(0x6C04, cr4); vw(0x6C06, rdmsr_(0xC0000100)); vw(0x6C08, rdmsr_(0xC0000101)); vw(0x6C0A, (u64)c->tss); vw(0x6C0C, (u64)c->gdt); vw(0x6C0E, c->idtb);
    vw(0x4C00, (u32)rdmsr_(0x174)); vw(0x6C10, rdmsr_(0x175)); vw(0x6C12, rdmsr_(0x176)); vw(0x2C00, rdmsr_(0x277)); vw(0x2C02, rdmsr_(0xC0000080)); vw(0x6C16, (u64)vmx_exit);
    vw(0x2802, 0); vw(0x2804, 0x0007040600070406ull); vw(0x482A, 0); vw(0x6824, 0); vw(0x6826, 0); vw(0x681A, 0x400); vw(BLOCK, 0); vw(ACT, 0); vw(0x6822, 0); return 1;
}
__asm__(".globl vmx_enter\nvmx_enter:\n pushq %rbx\n pushq %rbp\n pushq %rdi\n pushq %rsi\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
#if defined(__MINGW32__) || defined(_WIN64) || defined(__CYGWIN__)
    " movq %rcx, %rdi\n movl %edx, %esi\n"
#endif
    " pushq %rdi\n movl $0x6C14, %eax\n vmwrite %rsp, %rax\n testl %esi, %esi\n"
    " movq 0(%rdi), %rax\n movq 8(%rdi), %rcx\n movq 16(%rdi), %rdx\n movq 24(%rdi), %rbx\n movq 40(%rdi), %rbp\n movq 48(%rdi), %rsi\n movq 64(%rdi), %r8\n movq 72(%rdi), %r9\n movq 80(%rdi), %r10\n movq 88(%rdi), %r11\n movq 96(%rdi), %r12\n movq 104(%rdi), %r13\n movq 112(%rdi), %r14\n movq 120(%rdi), %r15\n movq 56(%rdi), %rdi\n"
    " jnz 1f\n vmlaunch\n jmp 2f\n1: vmresume\n2: popq %rdi\n movl $1, %eax\n jmp 3f\n"
    ".globl vmx_exit\nvmx_exit:\n pushq %rdi\n movq 8(%rsp), %rdi\n movq %rax, 0(%rdi)\n movq %rcx, 8(%rdi)\n movq %rdx, 16(%rdi)\n movq %rbx, 24(%rdi)\n movq %rbp, 40(%rdi)\n movq %rsi, 48(%rdi)\n popq %rax\n movq %rax, 56(%rdi)\n movq %r8, 64(%rdi)\n movq %r9, 72(%rdi)\n movq %r10, 80(%rdi)\n movq %r11, 88(%rdi)\n movq %r12, 96(%rdi)\n movq %r13, 104(%rdi)\n movq %r14, 112(%rdi)\n movq %r15, 120(%rdi)\n popq %rdi\n xorl %eax, %eax\n"
    "3: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rsi\n popq %rdi\n popq %rbp\n popq %rbx\n ret\n");

/* ---- what the guest asks for */
static void next(void) { vw(RIP, vr(RIP) + vr(XLEN)); u64 b = vr(BLOCK); if (b & 3) vw(BLOCK, b & ~3ull); }
static void fault(int v, int has, u32 err) { vw(EINT, 0x80000000u | (has ? 0x800 : 0) | 3 << 8 | (u32)v); if (has) vw(EERR, err); }
static u64 reg(Vcpu *c, int i) { return i == 4 ? vr(RSP) : c->r[i]; }
static void setreg(Vcpu *c, int i, u64 v) { if (i == 4) vw(RSP, v); else c->r[i] = v; }
static void cpuid_exit(Vcpu *c) {
    u32 l = (u32)c->r[0], s = (u32)c->r[1], r[4] = {0, 0, 0, 0}; Vm *m = c->vm;
    if (l >= 0x40000000 && l < 0x40000100) { if (l == 0x40000000) { r[0] = 0x40000001; r[1] = 0x4B4D564B; r[2] = 0x564B4D56; r[3] = 0x4D; } }      /* says it is KVM, so Linux trusts the x2APIC. No paravirtual features */
    else if (l < 0x40000000 || l >= 0x80000000) {
        cpuid_(l, s, r);
        if (l == 0) { if (r[0] < 0x16) r[0] = 0x16; } else if (l == 1) { r[1] = (r[1] & 0xFFFF) | (u32)m->ncpu << 16 | (u32)c->id << 24; r[2] &= ~(1u << 3 | 1u << 5 | 1u << 6 | 1u << 7 | 1u << 8 | 1u << 10 | 1u << 15 | 1u << 18 | 1u << 27); r[2] |= 1u << 31 | 1u << 21 | 1u << 24; if (vr(CR4G) >> 18 & 1) r[2] |= 1u << 27; r[3] &= ~(1u << 7 | 1u << 12 | 1u << 14 | 1u << 21 | 1u << 22 | 1u << 29 | 1u << 31); if (m->ncpu > 1) r[3] |= 1u << 28; }
        else if (l == 2) ; else if (l == 4) { if (r[0] & 31) r[0] = (r[0] & 0x3FFF) | ((r[0] >> 5 & 7) == 3 ? (u32)(m->ncpu - 1) << 14 : 0) | (u32)(m->ncpu - 1) << 26; }
        else if (l == 7) { if (s) { r[0] = r[1] = r[2] = r[3] = 0; } else { r[0] = 0; r[1] &= ~(1u << 1 | 1u << 2 | 1u << 4 | 1u << 11 | 1u << 12 | 1u << 15 | 1u << 25 | 1u << 14 | 1u << 16 | 1u << 17 | 1u << 21 | 1u << 26 | 1u << 27 | 1u << 28 | 1u << 30 | 1u << 31); if (!(m->p2 & 0x1000)) r[1] &= ~(1u << 10); r[2] &= ~(1u << 3 | 1u << 4 | 1u << 5 | 1u << 7 | 1u << 13 | 1u << 16 | 1u << 22 | 1u << 24 | 1u << 25 | 1u << 27 | 1u << 28 | 1u << 29 | 1u << 30 | 1u << 31); r[3] &= 1u << 10; } }      /* tsx, sgx, protection keys and mitigations that need more registers stay hidden */
        else if (l == 5 || l == 6 || l == 9 || l == 10 || l == 0xF || l == 0x10 || l == 0x12 || l == 0x14 || (l >= 0x17 && l < 0x40000000)) r[0] = r[1] = r[2] = r[3] = 0;
        else if (l == 0xB) { r[0] = s ? 0 : 0; r[1] = s == 0 ? 1 : s == 1 ? (u32)m->ncpu : 0; if (s == 1) r[0] = 4; r[2] = (s & 255) | (s == 0 ? 1u : s == 1 ? 2u : 0) << 8; r[3] = (u32)c->id; }
        else if (l == 0xD) { if (s == 0) { r[0] &= 7; r[3] = 0; r[2] = 832; if (r[1] > 832) r[1] = 832; } else if (s == 1) { r[0] &= 7; r[2] = r[3] = 0; } else if (s != 2) r[0] = r[1] = r[2] = r[3] = 0; }      /* FPU, SSE and AVX */
        else if (l == 0x15) { r[0] = 1; r[1] = 100; r[2] = (u32)(m->hz / 100); r[3] = 0; } else if (l == 0x16) { r[0] = r[1] = (u32)(m->hz / 1000000); r[2] = 100; r[3] = 0; }
        else if (l == 0x80000001) r[3] &= ~(1u << 27) | (m->p2 >> 3 & 1) << 27; else if (l == 0x80000007) r[3] = 1 << 8; else if (l == 0x80000008) { r[0] = (r[0] & 0xFF00) | 39; r[1] = r[2] = 0; }
    }
    c->r[0] = r[0]; c->r[3] = r[1]; c->r[1] = r[2]; c->r[2] = r[3]; next();
}
static void msr_exit(Vcpu *c, int wr) {
    u32 n = (u32)c->r[1]; u64 v = wr ? (c->r[0] & 0xFFFFFFFF) | c->r[2] << 32 : 0; int ok = 1;
    if (n >= 0x800 && n < 0x900) ok = wr ? apic_wr(c, n, v) : apic_rd(c, n, &v);
    else switch (n) {
        case 0x1B: v = 0xFEE00000 | 0xC00 | (c->id ? 0 : 0x100); break; case 0x6E0: if (wr) { c->due = 0; if (v) { c->due = v - c->vm->tscoff; if (!c->due) c->due = 1; } } else v = c->due ? c->due + c->vm->tscoff : 0; break;
        case 0xC0000080: if (wr) { u64 o = vr(EFERG); vw(EFERG, (v & 0xD01 & ~0x400ull) | (o & 0x400)); } else v = vr(EFERG); break; case 0x277: if (wr) vw(0x2804, v); else v = vr(0x2804); break;
        case 0x10: if (wr) { } else v = tsc_() + c->vm->tscoff; break; case 0x3B: v = 0; break;
        case 0xDA0: if (wr) c->xss = 0; else v = 0; break; case 0xFE: v = 0; break; case 0x1A0: v = 1; break; case 0x17: case 0x8B: case 0x3A: case 0xCE: case 0x34: case 0x64E: case 0x140: case 0x1D9: case 0x186: case 0x187: case 0x38F: case 0x390: case 0x1AD: case 0x2FF: case 0x179: case 0x17A: case 0x1B0: case 0x199: case 0x198: case 0x606: case 0x1FC: case 0x79: if (n == 0x3A) v = 1; else v = 0; break;
        default: ok = 0;
    }
    if (!ok) { if (c->vm->nodd < 40) { c->vm->odd[c->vm->nodd++] = n | (u64)wr << 63; } fault(13, 1, 0); return; }
    if (!wr) { c->r[0] = (u32)v; c->r[2] = v >> 32; } next();
}
static void io_exit(Vcpu *c) {
    u64 q = vr(QUAL); int n = (int)(q & 7) + 1, in = q >> 3 & 1; u32 p = q >> 16 & 0xFFFF; u64 k = n == 4 ? 0xFFFFFFFF : (1ull << n * 8) - 1;
    if (q >> 4 & 1) { next(); return; }                                       /* strings: nobody here has any */
    if (in) { u32 v = vm_in(c->vm, p, n); c->r[0] = n == 4 ? v : (c->r[0] & ~k) | (v & k); } else vm_out(c->vm, p, (u32)(c->r[0] & k), n); next();
}
/* the guest touched memory that isn't there: a device. The instruction has to be read to know what it wanted; Linux only uses simple moves for this */
static int mmio(Vcpu *c, u64 gpa) {
    u8 b[16]; u64 ip = vr(RIP), pa; int lm = vr(EFERG) >> 10 & 1, n = 0; if (!lm) ip += vr(0x6808); for (; n < 15; n++) { if (!linear(c, ip + (u64)n, &pa) || !vm_get(c->vm, pa, b + n, 1)) break; } if (n < 2) return 0;
    int i = 0, w16 = 0, rex = 0, sz, wr, imm = 0, ext = 0; for (;; i++) { if (b[i] == 0x66) w16 = 1; else if (b[i] != 0x2E && b[i] != 0x3E && b[i] != 0x26 && b[i] != 0x64 && b[i] != 0x65 && b[i] != 0xF0) break; if (i > 5) return 0; } if (lm && (b[i] & 0xF0) == 0x40) rex = b[i++];
    int op = b[i++]; sz = w16 ? 2 : rex & 8 ? 8 : 4;
    if (op == 0x8A) { wr = 0; sz = 1; } else if (op == 0x8B) wr = 0; else if (op == 0x88) { wr = 1; sz = 1; } else if (op == 0x89) wr = 1; else if (op == 0xC6) { wr = 1; imm = 1; sz = 1; } else if (op == 0xC7) { wr = 1; imm = sz == 2 ? 2 : 4; } else if (op == 0x0F && (b[i] == 0xB6 || b[i] == 0xB7)) { wr = 0; ext = sz; sz = b[i++] == 0xB6 ? 1 : 2; } else return 0;
    int mr = b[i++], md = mr >> 6, r = (mr >> 3 & 7) | (rex & 4) << 1; if (md == 3) return 0; if ((mr & 7) == 4) { int sib = b[i++]; if (!md && (sib & 7) == 5) i += 4; } else if (!md && (mr & 7) == 5) i += 4; if (md == 1) i++; else if (md == 2) i += 4;
    u64 v = 0; if (imm) { for (int k = 0; k < imm; k++) v |= (u64)b[i++] << 8 * k; } else if (wr) { v = sz == 1 && !rex && r > 3 ? reg(c, r - 4) >> 8 : reg(c, r); } if (sz < 8) v &= (1ull << sz * 8) - 1;
    if (gpa >> 12 == 0xFEC00) v = ioapic(c->vm, gpa & 0xFFF, wr, (u32)v); else v = vm_dev(c->vm, gpa, sz, wr, v);
    if (!wr) { if (sz == 1 && !ext) { if (!rex && r > 3) { u64 o = reg(c, r - 4); setreg(c, r - 4, (o & ~0xFF00ull) | (v & 255) << 8); } else setreg(c, r, (reg(c, r) & ~255ull) | (v & 255)); } else if ((ext ? ext : sz) == 2) setreg(c, r, (reg(c, r) & ~0xFFFFull) | (v & 0xFFFF)); else setreg(c, r, v); }
    vw(RIP, vr(RIP) + (u64)i); u64 bl = vr(BLOCK); if (bl & 3) vw(BLOCK, bl & ~3ull); return 1;
}
static int crash(Vcpu *c, const char *w) { Vm *m = c->vm; if (!m->why) { m->why = w; m->at = vr(RIP); m->code = vr(WHY); m->qual = vr(QUAL); m->addr = vr(GPA); } m->stop = 1; return 0; }
static int handle(Vcpu *c) {                                                  /* 0: this processor is done */
    u32 w = (u32)vr(WHY); if (w >> 31) return crash(c, "the virtual machine's state isn't allowed"); c->count[w & 63]++;
    u64 iv = vr(IDTV); if (iv >> 31 & 1) { vw(EINT, iv & ~0x1000u); if (iv >> 11 & 1) vw(EERR, vr(IDTE)); u32 ty = iv >> 8 & 7; if (ty == 4 || ty == 5 || ty == 6) vw(ELEN, vr(XLEN)); if (ty == 2) vw(BLOCK, vr(BLOCK) & ~8ull); }      /* something was on its way when it left: send it again */
    switch (w & 0xFFFF) {
        case 1: __asm__ volatile("sti\n nop\n cli"); break; case 0: { u32 x = (u32)vr(XINT); if ((x >> 8 & 7) == 2) break; return crash(c, "an exception came to us"); }
        case 2: if (c->vm->reboot) { c->vm->stop = 1; return 0; } return crash(c, "the guest crashed (triple fault)"); case 7: vw(PROC, vr(PROC) & ~4ull); break; case 52: break;
        case 10: cpuid_exit(c); break; case 12: next(); c->halt = 1; break; case 18: c->r[0] = (u64)-1000; next(); break;
        case 28: { u64 q = vr(QUAL); int cr = q & 15, t = q >> 4 & 3; if (t == 0) { u64 v = reg(c, q >> 8 & 15); if (cr == 0) set_cr0(c, v); else if (cr == 4) { vw(0x6006, v); vw(CR4G, v | 0x2000); } else if (cr == 3) vw(CR3G, v & ~(1ull << 63)); else if (cr == 8) c->tpr = (u32)(v & 15) << 4; } else if (t == 1) setreg(c, q >> 8 & 15, cr == 3 ? vr(CR3G) : cr == 8 ? c->tpr >> 4 : 0); else if (t == 2) { vw(CR0G, vr(CR0G) & ~8ull); vw(0x6004, vr(0x6004) & ~8ull); } else { u64 v = (vr(CR0G) & ~CR0OWN) | (vr(0x6004) & CR0OWN); v = (v & ~14ull) | (q >> 16 & 15) | (v & 1); set_cr0(c, v); } next(); break; }
        case 30: io_exit(c); break; case 31: msr_exit(c, 0); break; case 32: msr_exit(c, 1); break; case 40: next(); break; case 54: case 13: next(); break; case 55: { u64 v = (c->r[0] & 0xFFFFFFFF) | c->r[2] << 32; if ((u32)c->r[1] || !(v & 1) || (v & ~7ull) || (v & 6) == 4) { fault(13, 1, 0); break; } __asm__ volatile("xsetbv" : : "a"((u32)v), "d"(0), "c"(0)); next(); break; }
        case 36: case 39: case 11: case 17: case 19: case 20: case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 50: case 53: case 59: fault(6, 0, 0); break; case 15: fault(13, 1, 0); break;
        case 48: { u64 g = vr(GPA); if (iv >> 31 & 1) return crash(c, "an interrupt went to a device's memory"); if (!mmio(c, g)) return crash(c, "the guest used a device in a way we don't know"); break; }
        default: return crash(c, "the guest did something we don't know");
    }
    return 1;
}
/* what waits for the guest goes in, if the guest can take it now */
static void deliver(Vcpu *c) {
    if (vr(EINT) >> 31 & 1) return; if (c->nmi && !(vr(BLOCK) & 11)) { c->nmi = 0; vw(EINT, 0x80000202u); return; }
    int v = top(c->irr), s = top(c->isr); u32 p = s < 0 ? 0 : (u32)s >> 4; if (c->tpr >> 4 > p) p = c->tpr >> 4; if (v < 0 || (u32)v >> 4 <= p) return;
    if (!(vr(RFL) >> 9 & 1) || (vr(BLOCK) & 3)) { vw(PROC, vr(PROC) | 4); return; }
    __atomic_and_fetch(&c->irr[v >> 5], ~(1u << (v & 31)), __ATOMIC_ACQ_REL); c->isr[v >> 5] |= 1u << (v & 31); vw(EINT, 0x80000000u | (u32)v);
}
static int waits(Vcpu *c) { int v = top(c->irr), s = top(c->isr); u32 p = s < 0 ? 0 : (u32)s >> 4; if (c->tpr >> 4 > p) p = c->tpr >> 4; return c->nmi || (v >= 0 && (u32)v >> 4 > p); }
static void loop(Vcpu *c) {
    Vm *m = c->vm; int again = 0; u32 sh = rdmsr_(0x485) & 31; u64 quantum = m->hz / 1000;
    if (c->id) { int v; while ((v = __atomic_load_n(&c->sipi, __ATOMIC_ACQUIRE)) < 0) { if (m->stop) return; __asm__ volatile("pause"); } real_mode(c, v); c->up = 1; } else { long_mode(c); c->up = 1; }
    while (!m->stop) {
        u64 now = tsc_(); timer(c, now); if (!c->id) vm_poll(m, now);
        if (c->halt) { if (!waits(c)) { __asm__ volatile("pause"); c->idle++; continue; } c->halt = 0; }
        deliver(c); now = tsc_(); u64 t = quantum; if (c->due) { u64 d = c->due > now ? c->due - now : 0; if (d < t) t = d; } vw(PTMR, t >> sh);
        if (vmx_enter(c->r, again)) { m->code = vr(0x4400); m->why = "the processor didn't accept the virtual machine"; m->at = vr(RIP); m->stop = 1; return; } again = 1;
        if (!handle(c)) return;
    }
}
/* Runs one virtual processor on the core that calls this, until the machine stops. */
void vmx_run(Vcpu *c) {
    Vm *m = c->vm; u64 cr0, cr4, f = rdmsr_(0x3A), x0 = 0; int fail; u32 xa, xd; if (!(f & 1)) { wrmsr_(0x3A, f | 5); f = rdmsr_(0x3A); } if (!(f & 4)) { m->why = "the firmware switched virtual machines off"; m->stop = 1; goto out; }
    struct __attribute__((packed)) { u16 l; u64 b; } g0, g1, i0; __asm__ volatile("sgdt %0" : "=m"(g0)); __asm__ volatile("sidt %0" : "=m"(i0)); c->idtb = i0.b; u32 n = g0.l + 1u; if (n > 1024) { m->why = "this firmware's table of segments is too long"; m->stop = 1; goto out; }
    /* the processor wants a task register from its host, and firmware has none: a copy of its table with one more entry */
    vm_copy(c->gdt, (void *)g0.b, n); n = (n + 15) & ~15u; u64 tb = (u64)c->tss, *e = (u64 *)((u8 *)c->gdt + n); vm_zero(c->tss, 104); e[0] = 0x67 | (tb & 0xFFFFFF) << 16 | 0x89ull << 40 | (tb >> 24 & 255) << 56; e[1] = tb >> 32; c->tr = n; g1.l = (u16)(n + 15); g1.b = (u64)c->gdt; __asm__ volatile("lgdt %0" : : "m"(g1)); u16 tr = (u16)n; __asm__ volatile("ltr %0" : : "r"(tr));
    __asm__ volatile("movq %%cr0, %0" : "=r"(cr0)); __asm__ volatile("movq %%cr4, %0" : "=r"(cr4)); u32 id[4]; cpuid_(1, 0, id); int xs = id[2] >> 26 & 1; u64 n0 = (cr0 | rdmsr_(0x486)) & rdmsr_(0x487), n4 = (cr4 | rdmsr_(0x488) | 0x2000 | (xs ? 0x40000 : 0) | 0x600) & rdmsr_(0x489); __asm__ volatile("movq %0, %%cr0" : : "r"(n0 & ~8ull)); __asm__ volatile("movq %0, %%cr4" : : "r"(n4));
    if (xs) { __asm__ volatile("xgetbv" : "=a"(xa), "=d"(xd) : "c"(0)); x0 = (u64)xd << 32 | xa; } __asm__ volatile("fxsave64 (%0)" : : "r"((u8 *)c->tss + 512) : "memory"); static const u32 keep[] = {0xC0000081, 0xC0000082, 0xC0000083, 0xC0000084, 0xC0000102, 0xC0000103}; u64 old[6]; for (int i = 0; i < 6; i++) old[i] = rdmsr_(keep[i]);
    *(u32 *)c->vmxon = *(u32 *)c->vmcs = (u32)rdmsr_(0x480) & 0x7FFFFFFF; u64 a = (u64)c->vmxon, b = (u64)c->vmcs; __asm__ volatile("vmxon %1\n setna %b0" : "=q"(fail) : "m"(a) : "cc", "memory");
    if (fail & 255) { m->why = "the processor refused to switch virtual machines on"; m->stop = 1; } else {
        __asm__ volatile("vmclear %1\n setna %b0" : "=q"(fail) : "m"(b) : "cc", "memory"); __asm__ volatile("vmptrld %1\n setna %b0" : "=q"(fail) : "m"(b) : "cc", "memory"); struct { u64 a, b; } d = {(u64)m->ept | 0x1E, 0}, dv = {0, 0}; __asm__ volatile("invept %0, %1" : : "m"(d), "r"(1ull) : "cc", "memory"); if (rdmsr_(0x48C) >> 32 & 1) __asm__ volatile("invvpid %0, %1" : : "m"(dv), "r"(2ull) : "cc", "memory");
        if ((fail & 255)) { m->why = "the processor refused the virtual machine"; m->stop = 1; } else if (setup(c)) loop(c); else m->stop = 1;
        __asm__ volatile("vmclear %0" : : "m"(b) : "cc", "memory"); __asm__ volatile("vmxoff" : : : "cc");
    }
    for (int i = 0; i < 6; i++) wrmsr_(keep[i], old[i]); __asm__ volatile("fxrstor64 (%0)" : : "r"((u8 *)c->tss + 512) : "memory"); if (xs) __asm__ volatile("xsetbv" : : "a"((u32)x0), "d"((u32)(x0 >> 32)), "c"(0)); __asm__ volatile("movq %0, %%cr4" : : "r"(cr4)); __asm__ volatile("movq %0, %%cr0" : : "r"(cr0)); __asm__ volatile("lgdt %0" : : "m"(g0)); __asm__ volatile("lidt %0" : : "m"(i0));
out: c->up = 0; __atomic_sub_fetch(&m->running, 1, __ATOMIC_RELEASE);
}
const char *vmx_can(void) {                                                   /* 0, or why not */
    u32 r[4]; cpuid_(0, 0, r); if (r[1] != 0x756E6547) return "it needs an Intel processor"; cpuid_(1, 0, r); if (!(r[2] >> 5 & 1)) return "this processor can't run virtual machines"; u64 f = rdmsr_(0x3A); if ((f & 1) && !(f & 4)) return "the firmware switched virtual machines off";
    if (!(rdmsr_(0x482) >> 63)) return "this processor is too old for it"; u64 s = rdmsr_(0x48B) >> 32; return (s & 0x82) == 0x82 ? 0 : "this processor is too old for it";
}

/* ---- before it starts: memory map, the kernel, and where everything is. The pages of ept, msrmap and so on come zeroed */
void vmx_memory(Vm *m) {
    u64 *l4 = m->ept, *l3 = l4 + 512; l4[0] = (u64)l3 | 7; for (int g = 0; g < 4; g++) { u64 *l2 = l3 + 512 + g * 512; l3[g] = (u64)l2 | 7; for (int i = 0; i < 512; i++) { u64 a = (u64)g << 30 | (u64)i << 21; l2[i] = a < m->ram ? (u64)m->piece[a >> 21] | 0xB7 : 0; } }
    static const u32 pass[] = {0x174, 0x175, 0x176, 0xC0000100, 0xC0000101, 0xC0000102, 0xC0000081, 0xC0000082, 0xC0000083, 0xC0000084, 0xC0000103}; for (u64 i = 0; i < 512; i++) m->msrmap[i] = ~0ull;
    for (u32 i = 0; i < sizeof pass / 4; i++) { u32 r = pass[i], hi = r >> 31, b = r & 0x1FFF; u8 *p = (u8 *)m->msrmap; p[hi * 1024 + b / 8] &= (u8)~(1 << (b & 7)); p[2048 + hi * 1024 + b / 8] &= (u8)~(1 << (b & 7)); }
}
/* a Linux kernel (bzImage) and its first files. 0, or what is wrong */
const char *vmx_linux(Vm *m, const u8 *k, u64 kn, const u8 *rd, u64 rn, const char *cmd) {
    static u8 z[4096]; vm_zero(z, 4096); if (kn < 0x1000 || *(u32 *)(k + 0x202) != 0x53726448 || !(k[0x236] & 1)) return "this isn't a 64-bit Linux kernel"; u32 hl = 0x202 + k[0x201] - 0x1F1, su = k[0x1F1] ? k[0x1F1] : 4; vm_copy(z + 0x1F1, k + 0x1F1, hl); u64 at = 0x1000000, body = (su + 1) * 512ull; m->entry = at + 0x200;
    if (body >= kn || !vm_put(m, at, k + body, kn - body)) return "not enough memory for the kernel"; u64 top_ = m->fb ? m->fb : m->ram, ra = (top_ - rn) & ~0x1FFFFFull; if (rn && (ra < at + 0x4000000 || !vm_put(m, ra, rd, rn))) return "not enough memory for its files";
    z[0x210] = 0xFF; z[0x211] |= 0x80 | 1; *(u16 *)(z + 0x224) = 0xDE00; *(u32 *)(z + 0x218) = (u32)ra; *(u32 *)(z + 0x21C) = (u32)rn; if (!rn) *(u32 *)(z + 0x218) = 0; *(u32 *)(z + 0x228) = VM_CMD; *(u32 *)(z + 0x214) = (u32)at; u64 cl = 0; while (cmd[cl]) cl++; if (!vm_put(m, VM_CMD, cmd, cl + 1)) return "no memory";
    struct { u64 a, n; u32 t; } __attribute__((packed)) e[4] = {{0, 0x9F000, 1}, {0x9F000, 0x61000, 2}, {0x100000, top_ - 0x100000, 1}, {top_, m->ram - top_, 2}}; z[0x1E8] = m->fb ? 4 : 3; vm_copy(z + 0x2D0, e, sizeof e);
    if (m->fb) { z[6] = 0; z[0xF] = 0x70; *(u16 *)(z + 0x12) = (u16)m->fbw; *(u16 *)(z + 0x14) = (u16)m->fbh; *(u16 *)(z + 0x16) = 32; *(u32 *)(z + 0x18) = (u32)m->fb; *(u32 *)(z + 0x1C) = (u32)(m->fbw * m->fbh * 4); *(u16 *)(z + 0x24) = (u16)(m->fbw * 4); z[0x26] = 8; z[0x27] = 16; z[0x28] = 8; z[0x29] = 8; z[0x2A] = 8; z[0x2B] = 0; z[0x2C] = 8; z[0x2D] = 24; }      /* screen_info: a plain picture in memory */
    if (!vm_put(m, VM_ZERO, z, 4096)) return "no memory"; vm_zero(z, 4096); u64 *p = (u64 *)z; p[2] = 0x00AF9B000000FFFFull; p[3] = 0x00CF93000000FFFFull; p[4] = 0x00008B0000000067ull; vm_put(m, VM_GDT, z, 4096);
    vm_zero(z, 4096); p[0] = (VM_PT + 0x1000) | 3; vm_put(m, VM_PT, z, 4096); p[0] = 0; for (u64 g = 0; g < 4; g++) p[g] = (VM_PT + 0x2000 + g * 0x1000) | 3; vm_put(m, VM_PT + 0x1000, z, 4096); for (u64 g = 0; g < 4; g++) { for (u64 i = 0; i < 512; i++) p[i] = g << 30 | i << 21 | 0x83; vm_put(m, VM_PT + 0x2000 + g * 0x1000, z, 4096); }
    /* the processors and the I/O APIC, in the old table from before ACPI (Intel's MultiProcessor Specification) */
    vm_zero(z, 4096); u8 *t = z + 16, *q = t + 44; int cnt = 0; for (int i = 0; i < m->ncpu; i++) { q[0] = 0; q[1] = (u8)i; q[2] = 0x14; q[3] = (u8)(1 | (i ? 0 : 2)); *(u32 *)(q + 4) = 0x600; *(u32 *)(q + 8) = 0x201; q += 20; cnt++; }
    q[0] = 1; q[1] = 0; vm_copy(q + 2, "ISA   ", 6); q += 8; cnt++; q[0] = 2; q[1] = (u8)m->ncpu; q[2] = 0x11; q[3] = 1; *(u32 *)(q + 4) = 0xFEC00000; q += 8; cnt++; for (int i = 0; i < 24; i++) { q[0] = 3; q[1] = 0; *(u16 *)(q + 2) = i >= 5 ? 0x0D : 0; q[4] = 0; q[5] = (u8)i; q[6] = (u8)m->ncpu; q[7] = (u8)i; q += 8; cnt++; } for (int i = 0; i < 2; i++) { q[0] = 4; q[1] = i ? 1 : 3; q[4] = 0; q[5] = 0; q[6] = 0xFF; q[7] = (u8)i; q += 8; cnt++; }
    vm_copy(t, "PCMP", 4); *(u16 *)(t + 4) = (u16)(q - t); t[6] = 4; vm_copy(t + 8, "TANDEM  FIREFOX     ", 20); *(u16 *)(t + 34) = (u16)cnt; *(u32 *)(t + 36) = 0xFEE00000; u8 s = 0; for (u8 *x = t; x < q; x++) s = (u8)(s + *x); t[7] = (u8)-s; vm_copy(z, "_MP_", 4); *(u32 *)(z + 4) = VM_MP + 16; z[8] = 1; z[9] = 4; s = 0; for (int i = 0; i < 16; i++) s = (u8)(s + z[i]); z[10] = (u8)-s; vm_put(m, VM_MP, z, 4096); return 0;
}
#endif
