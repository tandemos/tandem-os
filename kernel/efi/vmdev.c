/* Tandem OS - what the guest of vmx.c finds around it: a serial port for its first words, and virtio devices (OASIS virtio 1.x, over MMIO): a disk that is
 * only read, a network card, a keyboard and a tablet. All of it works on the guest's memory from whatever core calls; every device has a lock. */
#include "vmx.h"
#if defined(__x86_64__)
#define BASE 0xD0000000ull
enum { D_NET, D_DISK, D_KEYS, D_TABLET, D_N };
static u16 g16(Vm *m, u64 a) { u16 v = 0; vm_get(m, a, &v, 2); return v; }
typedef struct { u64 a; u32 n; u16 fl, next; } Desc;
static void raise(Vm *m, Vdev *d) { d->isr |= 1; vm_pin(m, (int)d->irq, 1); }
/* the next request in a queue: its first descriptor, or -1 */
static int take(Vm *m, Vdev *d, int q) { if (!d->q[q].on || !d->q[q].n) return -1; u16 w = g16(m, d->q[q].a + 2); __atomic_thread_fence(__ATOMIC_ACQUIRE); if (w == d->q[q].seen) return -1; int h = g16(m, d->q[q].a + 4 + 2 * (d->q[q].seen % d->q[q].n)); d->q[q].seen++; return h < (int)d->q[q].n ? h : -1; }
static int desc(Vm *m, Vdev *d, int q, int i, Desc *o) { return i < (int)d->q[q].n && vm_get(m, d->q[q].d + (u64)i * 16, o, 16); }
static void give(Vm *m, Vdev *d, int q, int h, u32 len) { u16 w = g16(m, d->q[q].u + 2); u32 e[2] = {(u32)h, len}; vm_put(m, d->q[q].u + 4 + 8ull * (w % d->q[q].n), e, 8); __atomic_thread_fence(__ATOMIC_RELEASE); w++; vm_put(m, d->q[q].u + 2, &w, 2); }
static int wants(Vm *m, Vdev *d, int q) { return !(g16(m, d->q[q].a) & 1); }

static void disk(Vm *m, Vdev *d) {
    int h, any = 0; while ((h = take(m, d, 0)) >= 0) {
        Desc x; struct { u32 type, pad; u64 sec; } r = {0, 0, 0}; u32 got = 0; u8 st = 0; int i = h, k = 0; if (!desc(m, d, 0, i, &x) || x.n < 16) { give(m, d, 0, h, 0); continue; } vm_get(m, x.a, &r, 16); u64 at = r.sec * 512; if (r.type != 0 && r.type != 4 && r.type != 8) st = 2;
        while ((x.fl & 1) && k++ < 1024) { i = x.next; if (!desc(m, d, 0, i, &x)) break; if (!(x.fl & 1)) { vm_put(m, x.a, &st, 1); got++; break; }
            if (x.fl & 2) { if (r.type == 8) { vm_put(m, x.a, "tandem-firefox\0\0\0\0\0", x.n < 20 ? x.n : 20); } else if (!st && at <= m->diskn && x.n <= m->diskn - at) vm_put(m, x.a, m->disk + at, x.n); else if (!st) st = 1; at += x.n; got += x.n; } }
        give(m, d, 0, h, got); any = 1;
    } if (any && wants(m, d, 0)) raise(m, d);
}
static void net_tx(Vm *m, Vdev *d) {
    int h, any = 0; while ((h = take(m, d, 1)) >= 0) {
        u32 w = m->pktw, n = 0; int room = m->pkt && w - __atomic_load_n(&m->pktr, __ATOMIC_ACQUIRE) < VM_PKTS, skip = 12, i = h, k = 0; u8 *o = room ? m->pkt[w % VM_PKTS] : 0; Desc x;
        do { if (!desc(m, d, 1, i, &x)) break; u64 a = x.a; u32 l = x.n; if (skip) { u32 s = l < (u32)skip ? l : (u32)skip; a += s; l -= s; skip -= (int)s; } if (l && o && n + l <= 1536) vm_get(m, a, o + n, l); n += l; i = x.next; } while ((x.fl & 1) && k++ < 64);
        if (o && n >= 14 && n <= 1536) { m->pktn[w % VM_PKTS] = (u16)n; __atomic_store_n(&m->pktw, w + 1, __ATOMIC_RELEASE); } else m->lost++; give(m, d, 1, h, 0); any = 1;
    } if (any && wants(m, d, 1)) raise(m, d);
}
int vm_net_out(Vm *m, u8 *p, int max) { u32 r = m->pktr; if (r == __atomic_load_n(&m->pktw, __ATOMIC_ACQUIRE)) return 0; int n = m->pktn[r % VM_PKTS]; if (n > max) n = max; vm_copy(p, m->pkt[r % VM_PKTS], (u64)n); __atomic_store_n(&m->pktr, r + 1, __ATOMIC_RELEASE); return n; }
int vm_net_in(Vm *m, const u8 *p, int n) {                                      /* a packet for the guest. 0: it has no room */
    Vdev *d = &m->dev[D_NET]; vm_lock(&d->lock); int h = d->status & 4 ? take(m, d, 0) : -1; if (h < 0) { vm_unlock(&d->lock); return 0; } u8 hd[12] = {0}; hd[10] = 1; Desc x; int i = h, k = 0; u32 at = 0, all = (u32)n + 12;
    do { if (!desc(m, d, 0, i, &x)) break; u32 l = x.n, o = 0; while (o < l && at < all) { u32 c; if (at < 12) { c = 12 - at; if (c > l - o) c = l - o; vm_put(m, x.a + o, hd + at, c); } else { c = all - at; if (c > l - o) c = l - o; vm_put(m, x.a + o, p + at - 12, c); } at += c; o += c; } i = x.next; } while ((x.fl & 1) && at < all && k++ < 64);
    give(m, d, 0, h, at); int w = wants(m, d, 0); if (w) raise(m, d); vm_unlock(&d->lock); return 1;
}
void vm_event(Vm *m, int tablet, int type, int code, int value) {              /* one event of the keyboard or tablet; type 0 ends a group */
    Vdev *d = &m->dev[tablet ? D_TABLET : D_KEYS]; vm_lock(&d->lock); int h = d->status & 4 ? take(m, d, 0) : -1; if (h >= 0) { Desc x; struct { u16 t, c; u32 v; } e = {(u16)type, (u16)code, (u32)value}; if (desc(m, d, 0, h, &x)) vm_put(m, x.a, &e, 8); give(m, d, 0, h, 8); if (!type && wants(m, d, 0)) raise(m, d); } vm_unlock(&d->lock);
}
static u32 config(Vm *m, Vdev *d, u32 off) {                                   /* one byte of a device's own part */
    if (d->kind == 2) { u64 s = m->diskn / 512; return off < 8 ? s >> off * 8 & 255 : off == 12 ? 254 : 0; } if (d->kind == 1) return off < 6 ? m->mac[off] : off == 6 ? 1 : 0;
    int tab = d == &m->dev[D_TABLET]; if (off == 0) return d->fsel >> 16 & 255; if (off == 1) return d->dsel >> 16 & 255; u32 s = d->fsel >> 16 & 255, b = d->dsel >> 16 & 255; u8 u[128]; vm_zero(u, 128); u32 n = 0;
    if (s == 1) { const char *t = tab ? "Tandem pointer" : "Tandem keyboard"; while (t[n]) { u[n] = (u8)t[n]; n++; } } else if (s == 3) { n = 8; u[0] = 6; u[2] = 0x27; u[3] = 6; u[4] = (u8)(1 + tab); u[6] = 1; }
    else if (s == 0x10 && tab) { n = 0; } else if (s == 0x11 && b == 1) { if (tab) { n = 0x23; u[0x22] = 7; } else { n = 32; for (int i = 0; i < 31; i++) u[i] = 255; u[0] = 0xFE; } } else if (s == 0x11 && b == 2 && tab) { n = 2; u[1] = 1; } else if (s == 0x11 && b == 3 && tab) { n = 1; u[0] = 3; } else if (s == 0x12 && tab && b < 2) { n = 20; u[4] = 0xFF; u[5] = 0x7F; }
    return off == 2 ? n : off >= 8 && off < 136 ? u[off - 8] : 0;
}
u64 vm_dev(Vm *m, u64 gpa, int n, int wr, u64 v) {
    if (gpa < BASE || gpa >= BASE + D_N * 0x1000ull) return ~0ull; Vdev *d = &m->dev[(gpa - BASE) >> 12]; u32 o = gpa & 0xFFF, x = (u32)v; u64 r = 0; int q = d->sel < 2 ? (int)d->sel : -1; if (!d->kind) return 0;
    vm_lock(&d->lock);
    if (o >= 0x100) { if (wr) { if (d->kind == 18) { if (o == 0x100) { d->fsel = (d->fsel & 0xFFFF) | (x & 255) << 16; if (n > 1) d->dsel = (d->dsel & 0xFFFF) | (x >> 8 & 255) << 16; } else if (o == 0x101) d->dsel = (d->dsel & 0xFFFF) | (x & 255) << 16; } } else for (int i = 0; i < n; i++) r |= (u64)config(m, d, o - 0x100 + (u32)i) << 8 * i; }
    else if (!wr) switch (o) {
        case 0: r = 0x74726976; break; case 4: r = 2; break; case 8: r = d->kind; break; case 0xC: r = 0x444E4154; break; case 0x10: r = (d->fsel & 0xFFFF) == 1 ? 1 : (d->fsel & 0xFFFF) ? 0 : d->kind == 1 ? 1 << 5 | 1 << 16 : d->kind == 2 ? 1 << 5 | 1 << 2 : 0; break;
        case 0x34: r = q < 0 || (q && d->kind == 2) ? 0 : 256; break; case 0x44: r = q < 0 ? 0 : d->q[q].on; break; case 0x60: r = d->isr; break; case 0x70: r = d->status; break; default: break;
    } else switch (o) {
        case 0x14: d->fsel = (d->fsel & 0xFF0000) | (x & 0xFFFF); break; case 0x24: d->dsel = (d->dsel & 0xFF0000) | (x & 0xFFFF); break; case 0x20: if ((d->dsel & 0xFFFF) < 2) { int s = (d->dsel & 1) * 32; d->feat = (d->feat & ~(0xFFFFFFFFull << s)) | (u64)x << s; } break; case 0x30: d->sel = x; break;
        case 0x38: if (q >= 0 && x <= 256) d->q[q].n = x; break; case 0x44: if (q >= 0) { d->q[q].on = x & 1; if (x & 1) d->q[q].seen = 0; } break;
#define HALF(f, s) if (q >= 0) d->q[q].f = (d->q[q].f & ~(0xFFFFFFFFull << (s))) | (u64)x << (s)
        case 0x80: HALF(d, 0); break; case 0x84: HALF(d, 32); break; case 0x90: HALF(a, 0); break; case 0x94: HALF(a, 32); break; case 0xA0: HALF(u, 0); break; case 0xA4: HALF(u, 32); break;
        case 0x50: if (d->kind == 2) disk(m, d); else if (d->kind == 1 && x == 1) net_tx(m, d); else if (d->kind == 18 && x == 1) { int h, any = 0; while ((h = take(m, d, 1)) >= 0) { give(m, d, 1, h, 0); any = 1; } if (any) raise(m, d); } break;
        case 0x64: d->isr &= ~x; if (!d->isr) vm_pin(m, (int)d->irq, 0); break; case 0x70: d->status = x; if (!x) { d->isr = 0; d->feat = 0; for (int i = 0; i < 2; i++) { d->q[i].on = d->q[i].n = 0; d->q[i].seen = 0; } vm_pin(m, (int)d->irq, 0); } break; default: break;
    }
    vm_unlock(&d->lock); return r;
}
void vm_devices(Vm *m, char *cmd, int max) {                                  /* switches them on, and adds their places to the kernel's words */
    static const u8 kind[D_N] = {1, 2, 18, 18}; int l = 0; while (cmd[l]) l++; for (int i = 0; i < D_N; i++) { m->dev[i].kind = kind[i] == 2 && !m->disk ? 0 : kind[i]; m->dev[i].irq = (u32)(9 + i); if (!m->dev[i].kind) continue; const char *s = " virtio_mmio.device=4K@0xd000"; while (*s && l < max - 8) cmd[l++] = *s++; cmd[l++] = (char)('0' + i); const char *t = "000:"; while (*t) cmd[l++] = *t++; if (i) cmd[l++] = '1'; cmd[l++] = i ? (char)('0' + i - 1) : '9'; cmd[l] = 0; }
}

/* ---- ports: a 16550, and what an old PC would answer */
static void uart_irq(Vm *m) { int on = ((m->ier & 1) && m->rxr != m->rxw) || (m->ier & 2); vm_pin(m, 4, on); }
void vm_type(Vm *m, int c) { u32 w = m->rxw; if (w - m->rxr >= 256) return; m->rx[w % 256] = (u32)c; __atomic_store_n(&m->rxw, w + 1, __ATOMIC_RELEASE); uart_irq(m); }
u32 vm_in(Vm *m, u32 p, int n) {
    if (p >= 0x3F8 && p < 0x400) switch (p - 0x3F8) {
        case 0: if (m->lcr & 0x80) return m->dll; { u32 r = m->rxr; if (r == m->rxw) return 0; u32 c = m->rx[r % 256]; __atomic_store_n(&m->rxr, r + 1, __ATOMIC_RELEASE); uart_irq(m); return c; }
        case 1: return m->lcr & 0x80 ? m->dlm : m->ier; case 2: { int rx = (m->ier & 1) && m->rxr != m->rxw; u32 v = rx ? 0xC4 : m->ier & 2 ? 0xC2 : 0xC1; return v; } case 3: return m->lcr; case 4: return m->mcr; case 5: return 0x60 | (m->rxr != m->rxw); case 6: return m->mcr & 0x10 ? (m->mcr & 2) << 3 | (m->mcr & 1) << 5 | (m->mcr & 0xC) << 4 : 0xB0; case 7: return m->scr;
    }
    if (p == 0x71) { static const u8 c[14] = {0, 0, 0, 0, 0, 0, 4, 1, 1, 0x27, 0x26, 2, 0, 0x80}; return m->cmos < 14 ? c[m->cmos] : m->cmos == 0x32 ? 0x20 : 0; } if (p == 0x61) return 0x20; (void)n; return 0xFFFFFFFF;
}
void vm_out(Vm *m, u32 p, u32 v, int n) {
    (void)n; if (p >= 0x3F8 && p < 0x400) switch (p - 0x3F8) {
        case 0: if (m->lcr & 0x80) { m->dll = (u8)v; return; } m->con[m->conw % sizeof m->con] = (char)v; __atomic_store_n(&m->conw, m->conw + 1, __ATOMIC_RELEASE); if (m->ier & 2) { vm_pin(m, 4, 0); uart_irq(m); } return;
        case 1: if (m->lcr & 0x80) m->dlm = (u8)v; else { m->ier = v & 15; uart_irq(m); } return; case 3: m->lcr = (u8)v; return; case 4: m->mcr = (u8)v; return; case 7: m->scr = (u8)v; return; default: return;
    }
    if (p == 0x70) m->cmos = v & 127; else if ((p == 0x64 && v == 0xFE) || (p == 0xCF9 && (v & 4))) { m->reboot = 1; m->stop = 1; }
}
#ifdef VMX_SHOW
void vm_show(void);
void vm_poll(Vm *m, u64 now) { (void)m; (void)now; vm_show(); }
#else
void vm_poll(Vm *m, u64 now) { (void)m; (void)now; }
#endif
#endif
