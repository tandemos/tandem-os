/* Tandem OS - a virtual machine on the real processor: what vmx.c (the processor), vmdev.c (its devices) and their users share. */
#ifndef VMX_H
#define VMX_H
#ifndef TANDEM_TYPES
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
#endif
#define VM_CPUS 4
#define VM_ZERO 0x10000ull                                                     /* where things are in the guest's memory before it starts */
#define VM_CMD 0x11000ull
#define VM_GDT 0x12000ull
#define VM_PT 0x20000ull
#define VM_MP 0xF0000ull
typedef struct Vm Vm;
typedef struct { Vm *vm; int id; volatile int up, sipi, nmi; int halt; u64 r[16]; volatile u32 irr[8], isr[8]; u32 tpr, svr, lvtt, lvt[9], dcr, tcount; u64 icr, due, tstart, tdiv, xss, idtb, idle, count[64]; u32 tr;
    void *vmxon, *vmcs, *gdt, *tss; } Vcpu;                                    /* a page each */
#define VM_PKTS 256
typedef struct { u32 kind, irq, sel, ready, status, isr, fsel, dsel; u64 feat; struct { u32 n, on; u64 d, a, u; u16 seen; } q[2]; volatile u32 lock; } Vdev;
struct Vm {
    Vcpu cpu[VM_CPUS]; int ncpu; volatile int stop, running, reboot; u64 ram, hz, tscoff, entry; u8 **piece; u64 *ept, *msrmap; u32 p2, apicdiv;      /* ept: 6 pages, msrmap: 1 */
    volatile u32 iolock; u32 iosel, line; u64 redir[24]; const char *why; u64 at, code, qual, addr, odd[40]; int nodd;
    u64 fb; int fbw, fbh; Vdev dev[8]; void *user;
    /* the serial port */ u8 lcr, ier, mcr, scr, dll, dlm; char con[65536]; volatile u32 conw; volatile u32 rx[256], rxw, rxr;
    /* packets from the guest, for the network */ u8 (*pkt)[1536]; volatile u16 pktn[VM_PKTS]; volatile u32 pktw, pktr; u8 mac[6]; volatile u32 lost;
    /* the disk: read from memory, or by somebody else */ const u8 *disk; u64 diskn; u8 cmos;
};
#ifdef __cplusplus
extern "C" {
#endif
void vm_copy(void *d, const void *s, u64 n); void vm_zero(void *d, u64 n); void vm_lock(volatile u32 *l); void vm_unlock(volatile u32 *l);
u8 *vm_mem(Vm *m, u64 gpa, u64 n); int vm_get(Vm *m, u64 gpa, void *d, u64 n); int vm_put(Vm *m, u64 gpa, const void *s, u64 n); void vm_irqto(Vcpu *c, int v); void vm_pin(Vm *m, int pin, int on);
u32 vm_in(Vm *m, u32 port, int n); void vm_out(Vm *m, u32 port, u32 v, int n); u64 vm_dev(Vm *m, u64 gpa, int n, int wr, u64 v); void vm_poll(Vm *m, u64 now);
int vm_net_in(Vm *m, const u8 *p, int n); int vm_net_out(Vm *m, u8 *p, int max); void vm_event(Vm *m, int tablet, int type, int code, int value); void vm_devices(Vm *m, char *cmd, int max); void vm_type(Vm *m, int c);
const char *vmx_can(void); void vmx_memory(Vm *m); const char *vmx_linux(Vm *m, const u8 *k, u64 kn, const u8 *rd, u64 rn, const char *cmd); void vmx_run(Vcpu *c);
#ifdef __cplusplus
}
#endif
#endif
