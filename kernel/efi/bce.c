/* Tandem OS - talking to Apple's T2 chip ourselves. Behind PCI function 106b:1801 sits a "buffer copy engine": queues in our memory
 * that the T2 reads and fills. Over them runs a pretend USB controller with the keyboard, trackpad, Touch Bar and more on its ports.
 * Apple's firmware has a driver for it that only powers the keyboard; this one replaces it, so it runs the keyboard too.
 * The message numbers and their order are what the chip expects, learned from the Linux driver; this code shares nothing with it:
 * one thread, no interrupts, everything is polled, one transfer at a time per endpoint.
 * It offers the same calls as the firmware's USB2 host controller, so tbhw.c works with either. Included by tbhw.c. */

/* ---------------------------------------------------------------- queues */
typedef struct { u16 id, n, tail, head, cq; u8 *m; u64 dev; u32 el; } Q;    /* cq == 0xFFFF for completion queues */
#define MAXQ 80
static Q qs[MAXQ]; static int nq;
static struct { u8 done, st; u32 size; } fin[MAXQ];                          /* the last completion on a submission queue */
static u8 *pool; static u64 pooldev; static u32 poolat;
#define POOL (4u << 20)
static int t2on;                          /* our driver runs the T2 */
static u32 t2ports; static u64 stampt;
static char t2why[100];

static u8 *take(u32 n, u64 *dev) { poolat = (poolat + 4095) & ~4095u; if (poolat + n > POOL) return 0; u8 *p = pool + poolat; *dev = pooldev + poolat; poolat += n; memset(p, 0, n); return p; }
static void stamp(void) { u64 t = nanos(); if (t - stampt < 150000000ull) return; stampt = t; mbr(0xC008); fence(); mbw(0xC008, (u32)t); mbw(0xC000, (u32)(t >> 32)); }     /* the T2 wants to know the time */
static int mail(int type, u64 val, u64 *ans) {
    u64 m = (u64)type << 58 | val;
    for (int i = 0; i < 16 && (mbr(0x108) >> 20 & 15); i++) for (int k = 0; k < 4; k++) mbr(0x810 + k * 4);      /* old answers */
    mbw(0x820, (u32)m); mbw(0x824, (u32)(m >> 32)); mbw(0x828, 0); mbw(0x82C, 0);
    for (int i = 0; i < 1000; i++) {
        if (mbr(0x108) >> 20 & 15) { u32 lo = mbr(0x810), hi = mbr(0x814); mbr(0x818); mbr(0x81C); *ans = (u64)hi << 32 | lo; return 1; }
        ms(1);
    }
    return 0;
}
static void ring_(int q, u32 v) { fence(); dmw(0x44000 + 4 * qs[q].id, v); }
static int newq(int n, int el, int cq) {
    if (nq == MAXQ) return -1;
    Q *q = &qs[nq]; q->id = (u16)nq; q->n = (u16)n; q->el = (u32)el; q->cq = (u16)cq; q->tail = q->head = 0;
    if (!(q->m = take((u32)(n * el), &q->dev))) return -1;
    return nq++;
}
static void events(int q, int idx, int st, u32 size);
static void drain(void) {                                                    /* collect everything the T2 finished */
    stamp();
    for (int c = 0; c < nq; c++) {
        Q *q = &qs[c]; int any = 0;
        if (q->cq != 0xFFFF) continue;
        for (;;) {
            volatile u8 *e = q->m + q->head * 24;
            if (!(e[23] & 0x80)) break;
            fence();
            int id = e[16] | e[17] << 8, ix = e[18] | e[19] << 8, st = e[20] | e[21] << 8; u32 size = le((const u8 *)e + 8, 4);
            e[22] = e[23] = 0;
            q->head = (u16)((q->head + 1) % q->n); any = 1;
            if (id < nq && qs[id].cq != 0xFFFF) { qs[id].head = (u16)((ix + 1) % qs[id].n); fin[id].done = 1; fin[id].st = (u8)st; fin[id].size = size; events(id, ix, st, size); }
        }
        if (any) ring_(c, q->head);
    }
}
static int waitfor(int q, u32 t) { for (u32 i = 0; i < t * 4; i++) { drain(); if (fin[q].done) return 1; us(250); } return 0; }
static int waitdata(int q, const int *bad, u32 t) { for (u32 i = 0; i < t * 4; i++) { drain(); if (fin[q].done) return 1; if (*bad > 1) return 0; us(250); } return 0; }
static u8 *next(int q) { return qs[q].m + qs[q].tail * qs[q].el; }
static void go(int q) { qs[q].tail = (u16)((qs[q].tail + 1) % qs[q].n); fin[q].done = 0; ring_(q, qs[q].tail); }
static int cmdq(int op, int flags, int id, Q *q, const char *name) {         /* a command to the engine itself; 1 when accepted */
    u8 *c = next(1); memset(c, 0, 64);
    pu(c, (u32)op, 2); pu(c + 2, (u32)flags, 2); pu(c + 4, (u32)id, 2);
    if (q) { int l = 0; while (name && name[l] && l < 32) { c[16 + l] = (u8)name[l]; l++; } pu(c + 8, q->n, 2); pu(c + 10, q->cq == 0xFFFF ? 0 : q->cq, 2); pu(c + 14, (u32)l, 2); pu(c + 48, q->dev, 8); pu(c + 56, (u64)q->n * q->el, 8); }
    go(1);
    return waitfor(1, 1000) && fin[1].st == 0;
}
static int cqueue(int n) { int q = newq(n, 24, 0xFFFF); return q >= 0 && cmdq(0x20, 0, q, &qs[q], 0) ? q : -1; }
static int squeue(int n, int cq, const char *name, int out) { int q = cq < 0 ? -1 : newq(n, 32, cq); return q >= 0 && cmdq(0x20, 2 | out, q, &qs[q], name) ? q : -1; }
static void submit(int q, u64 dev, u32 n) { u8 *s = next(q); memset(s, 0, 32); pu(s, n, 8); pu(s + 8, dev, 8); go(q); }

/* ---------------------------------------------------------------- messages of the pretend USB controller: 16 bytes */
typedef struct { int q; u8 *m; u64 dev; } Mq;
static Mq hcmd, hsys, hasy, fev[5];                                          /* ours to the T2 (two more exist but stay empty), and the T2's to us */
static struct { int cmd, st; u32 p1; u64 p2; int got; } reply;
static struct { u16 cmd; u32 p1; u64 p2; } todo[8]; static int ntodo;        /* requests from the T2, answered outside of drain() */
typedef struct { int dev, ep, type, mps, in, out, nreq, ctl, armed; u32 req[8]; u8 *buf; u64 bdev; EFI_USB_ASYNC_CB cb; void *ctx; u32 len; } Ep;
static Ep eps[32]; static int neps;
static u8 *bounce; static u64 bouncedev;
#define BNC (300u << 10)

static void msg(Mq *q, int cmd, int st, u32 p1, u64 p2) { int i = qs[q->q].tail; u8 *m = q->m + i * 16; pu(m, (u32)cmd, 2); pu(m + 2, (u32)st, 2); pu(m + 4, p1, 4); pu(m + 8, p2, 8); submit(q->q, q->dev + (u64)i * 16, 16); }
static void offer(Mq *q) { int i = qs[q->q].tail; submit(q->q, q->dev + (u64)i * 16, 16); }
static Ep *epf(int dev, int ep) { for (int i = 0; i < neps; i++) if (eps[i].dev == dev && eps[i].ep == (ep & 0x8F)) return &eps[i]; return 0; }
static void arm(Ep *e) { msg(&hasy, 0x1000, 0, (u32)(e->dev | e->ep << 8), e->len); submit(e->in, e->bdev, e->len); e->armed = 1; }
static void events(int id, int idx, int st, u32 size) {
    for (int i = 0; i < 5; i++) {
        if (fev[i].q != id || !fev[i].m) continue;
        const u8 *m = fev[i].m + idx * 16; int cmd = (int)le(m, 2); u32 p1 = le(m + 4, 4); u64 p2 = le(m + 8, 4) | (u64)le(m + 12, 4) << 32;
        if (st == 2) return;                                                 /* flushed */
        if (cmd & 0x8000) { reply.cmd = cmd & 0x7FFF; reply.st = (int)le(m + 2, 2); reply.p1 = p1; reply.p2 = p2; reply.got = 1; }
        else if (cmd == 0x1000 || cmd == 0x1005) {
            Ep *e = epf((int)(p1 & 255), (int)(p1 >> 8 & 255));
            if (e && cmd == 0x1005) e->ctl = (int)le(m + 2, 2);
            else if (e && e->nreq < 8) e->req[e->nreq++] = (u32)p2;
        } else if (!i && ntodo < 8) { todo[ntodo].cmd = (u16)cmd; todo[ntodo].p1 = p1; todo[ntodo++].p2 = p2; }
        offer(&fev[i]);
        return;
    }
    for (int i = 0; i < neps; i++) if (eps[i].cb && eps[i].armed && eps[i].in == id) {
        eps[i].armed = 0;
        if (st == 0) { eps[i].cb(eps[i].buf, size, eps[i].ctx, 0); arm(&eps[i]); }
        return;
    }
}
static int vcmd(int cmd, u32 p1, u64 p2, u64 *res, u32 t) {                  /* 1 is success, 0 no answer, else the chip's error */
    reply.got = 0; msg(&hcmd, cmd, 0, p1, p2);
    for (u32 i = 0; i < t * 4; i++) { drain(); if (reply.got) { if (reply.cmd == cmd) { if (res) *res = reply.p2; return reply.st; } reply.got = 0; } us(250); }
    msg(&hcmd, cmd | 0x4000, 0, p1, p2);                                     /* never mind */
    for (int i = 0; i < 400; i++) { drain(); us(250); }
    return 0;
}
static int say_ep(Ep *e, int state) { u64 r = 9; int s = vcmd(0x42, (u32)(e->dev | e->ep << 8), (u64)state, &r, 1000); return s == 1 && (int)r == state; }
static void flush(Ep *e) { if (e->in >= 0) cmdq(0x40, 0, e->in, 0, 0); if (e->out >= 0) cmdq(0x40, 0, e->out, 0, 0); drain(); e->nreq = 0; }
static void answers(void) {                                                  /* the T2 asks to pause or go on with an endpoint */
    while (ntodo) {
        int cmd = todo[0].cmd, st = 5; u32 p1 = todo[0].p1; u64 p2 = todo[0].p2; Ep *e = epf((int)(p1 & 255), (int)(p1 >> 8 & 255));
        ntodo--; for (int i = 0; i < ntodo; i++) todo[i] = todo[i + 1];
        if (cmd == 0x43 && e && p2 == 1) { e->armed = 0; say_ep(e, 1); flush(e); st = 1; }
        else if (cmd == 0x43 && e && !p2) { say_ep(e, 0); if (e->cb && !e->armed) arm(e); st = 1; }
        else if (cmd == 0x42 && e && p2 == 2) st = 1;
        msg(&hsys, cmd | 0x8000, st, p1, 0);
    }
}
static Ep *mkep(int dev, int ep, int type, int mps, int every) {
    Ep *e = epf(dev, ep); char nm[16];
    if (e) return e;
    if (neps == 32) return 0;
    e = &eps[neps]; memset(e, 0, sizeof *e); e->dev = dev; e->ep = ep & 0x8F; e->type = type; e->mps = mps; e->in = e->out = -1;
    int cq = cqueue(256);
    if (ep & 0x80 || !type) { fmt(nm, sizeof nm, "VHC1-%d-%02x", dev, 0x80 | (ep & 15)); if ((e->in = squeue(256, cq, nm, 0)) < 0) return 0; }
    if (!(ep & 0x80)) { fmt(nm, sizeof nm, "VHC1-%d-%02x", dev, ep & 15); if ((e->out = squeue(256, cq, nm, 1)) < 0) return 0; }
    neps++;                                                                  /* before the chip hears of it: it asks for data at once */
    int s = vcmd(0x40, (u32)(dev | e->ep << 8), (u64)type | (type == 2 ? 2 << 4 : 0) | (u64)(type == 3 && every ? every - 1 : 0) << 8 | (u64)mps << 16 | (u64)mps << 32, 0, 2000);
    if (s != 1) { klog("t2: endpoint %d/%x refused (%d)", dev, ep, s); neps--; return 0; }
    return e;
}
static void unstick(Ep *e) { flush(e); vcmd(0x44, (u32)(e->dev | e->ep << 8), 0, 0, 1000); say_ep(e, 0); e->ctl = 0; }

/* ---------------------------------------------------------------- transfers */
static int getdata(Ep *e, u32 *n, u32 t) {                                   /* into the bounce buffer */
    msg(&hasy, 0x1000, 0, (u32)(e->dev | e->ep << 8), *n);
    submit(e->in, bouncedev, *n);
    if (!waitdata(e->in, &e->ctl, t) || fin[e->in].st) return 0;
    *n = fin[e->in].size;
    return 1;
}
static int putdata(Ep *e, u32 n, u32 t) {                                    /* from the bounce buffer, as the chip asks for it */
    for (u32 at = 0, i = 0; at < n;) {
        drain();
        if (!e->nreq) { if (e->ctl > 1 || i++ > t * 4) return 0; us(250); continue; }
        u32 l = e->req[0]; e->nreq--; for (int k = 0; k < e->nreq; k++) e->req[k] = e->req[k + 1];
        if (!l || l > n - at) l = n - at;
        submit(e->out, bouncedev + at, l);
        if (!waitfor(e->out, t) || fin[e->out].st) return 0;
        at += l; i = 0;
    }
    return 1;
}
static EFI_STATUS tControl(Hc *h, u8 a, u8 sp, UINTN mx, EFI_USB_REQ *r, u32 dir, void *data, UINTN *len, UINTN t, void *tt, u32 *res) {
    (void)h; (void)sp; (void)mx; (void)tt; Ep *e = epf(a, 0); u32 n = dir == EfiUsbNoData ? 0 : (u32)*len; *res = 0;
    if (!e || n > BNC) return 7;
    if (!r->RequestType && r->Request == 5) return 0;                        /* devices have their address already */
    e->ctl = 0;
    memcpy(bounce, r, 8);
    if (!putdata(e, 8, (u32)t)) goto bad;
    if (n && dir == EfiUsbDataIn) { if (!getdata(e, &n, (u32)t)) goto bad; memcpy(data, bounce, n); *len = n; }
    else if (n) { memcpy(bounce, data, n); if (!putdata(e, n, (u32)t)) goto bad; }
    for (u32 i = 0; i < t * 4 && !e->ctl; i++) { drain(); us(250); }
    if (e->ctl == 1) return 0;
bad:
    *res = (u32)e->ctl; unstick(e);
    return 0x8000000000000007ull;
}
static EFI_STATUS tBulk(Hc *h, u8 a, u8 ep, u8 sp, UINTN mx, u8 nb, void **d, UINTN *len, u8 *tg, UINTN t, void *tt, u32 *res) {
    (void)h; (void)sp; (void)nb; (void)tg; (void)tt; *res = 0; Ep *e = mkep(a, ep, 2, (int)mx, 0); u32 n = (u32)*len;
    if (!e || n > BNC) return 7;
    if (ep & 0x80) { if (getdata(e, &n, (u32)t)) { memcpy(d[0], bounce, n); *len = n; return 0; } } else { memcpy(bounce, d[0], n); if (putdata(e, n, (u32)t)) return 0; }
    unstick(e);
    return 0x8000000000000012ull;
}
static EFI_STATUS tAsync(Hc *h, u8 a, u8 ep, u8 sp, UINTN mx, u8 on, u8 *tg, UINTN every, UINTN len, void *tt, EFI_USB_ASYNC_CB cb, void *ctx) {
    (void)h; (void)sp; (void)tg; (void)tt; Ep *e = on ? mkep(a, ep, 3, (int)mx, (int)every) : epf(a, ep);
    if (!e) return 7;
    if (!on) { e->cb = 0; e->armed = 0; say_ep(e, 1); flush(e); return 0; }
    if (!e->buf && !(e->buf = take(512, &e->bdev))) return 9;
    e->cb = cb; e->ctx = ctx; e->len = len > 512 ? 512 : (u32)len; arm(e);
    return 0;
}
static u32 pst(int p, u32 clear) { u64 r = 0; return vcmd(0x16, (u32)p, clear & 0x560000, &r, 1000) == 1 ? (u32)r : 0; }
static int t2device(Sb *o, int p) {                                          /* power, reset and create what is on a port; its address, or 0 */
    u64 dev = 0; int a = vcmd(0x10, (u32)p, 0, 0, 2000); u32 s = 0;
    for (int i = 0; i < 40; i++) { s = pst(p, 0); if (s & 4) break; for (int k = 0; k < 25; k++) { drain(); ms(1); } }
    if (!(s & 4)) { sb_fmt(o, "  port %d: power %d, nothing there (%x)\n", p, a, s); return 0; }
    pst(p, 0x40000);
    int b = vcmd(0x14, (u32)p, 0, 0, 2000);
    for (int i = 0; i < 40 && !((s = pst(p, 0)) & 16); i++) ms(10);
    int c = vcmd(0x30, (u32)p, 0, &dev, 2000);
    if (c != 1 || !dev || !mkep((int)dev, 0, 0, 64, 0)) { sb_fmt(o, "  port %d: SOMETHING IS THERE, but: power %d reset %d create %d (%x)\n", p, a, b, c, s); return 0; }
    return (int)dev;
}
static void t2poll(void) { drain(); answers(); }
static Hc t2hc = {0, 0, 0, 0, tControl, tBulk, tAsync, 0, 0, 0, 0, 0, 0};

/* The T2 remembers queues from whoever drove it before: Apple's driver lets go without taking its own away, and then ours, with the same numbers, are
 * refused, and afterwards Apple's too. "Sleep, and forget" followed by "wake up" (what Linux sends around the Mac's sleep) empties it. 1: it's empty */
static int t2forget(Sb *o) {
    u64 a = 0, b = 0; int x = mail(0x14, 0, &a), y; ms(50); y = mail(0x15, 0, &b); ms(50);
    if (o) sb_fmt(o, "  T2: asked to forget: %x %x%s\n", x ? (u32)(a >> 58) : 0, y ? (u32)(b >> 58) : 0, y && b >> 58 == 0x15 ? ", done" : "");
    return y && b >> 58 == 0x15;
}
/* What a real MacBook Pro of 2019 said (24 December 2026): it takes our first two queues and an unnamed third, and refuses the first one with a name,
 * state 1, also after "forget". Linux sends the same thing and is accepted, but Linux comes when Apple's firmware is gone. So a queue with that name may
 * still be there, from Apple's driver, under a number we don't know: close them all */
static void t2sweep(Sb *o) {
    int gone = 0, silent = 0; sb_add(o, "  T2: old queues closed:");
    for (int id = 2; id < 256 && silent < 2; id++) { if (cmdq(0x30, 0, id, 0, 0)) { gone++; sb_fmt(o, " %d", id); } else if (!fin[1].done) silent++; }
    sb_add(o, gone ? "\n" : silent ? " it stopped answering\n" : " none\n");
}
static void t2probe(Sb *o) {                                                  /* still refused: small experiments, so that one try tells why */
    static const struct { const char *what, *name; int flags, n; } t[] = {{"system events", "VHC1HostSystemEvents", 3, 256}, {"to us", "VHC1FirmwareCommands", 2, 256}, {"other direction", "VHC1HostCommands", 2, 256}, {"short", "VHC1HostCommands", 3, 32}, {"sound", "com.apple.BridgeAudio.IntelToARM", 3, 32}, {"made up", "TandemTest", 3, 32}, {"no name", 0, 1, 32}};
    int c = cqueue(256); sb_fmt(o, "  T2: experiments: list %d,", c >= 0);
    for (u32 i = 0; c >= 0 && i < sizeof t / sizeof *t; i++) { int q = newq(t[i].n, 32, c); if (q < 0) break; int ok = cmdq(0x20, t[i].flags, q, &qs[q], t[i].name); sb_fmt(o, " %s %s%d,", t[i].what, fin[1].done ? "" : "silent ", fin[1].done ? fin[1].st : 0); if (ok) cmdq(0x30, 0, q, 0, 0); }
    sb_add(o, "\n");
}
static int fresh_;                                                            /* it was emptied: the first two queues have to be made again */
/* ---------------------------------------------------------------- start and stop */
static int t2fail(Sb *o, const char *s) { scpy(t2why, s, sizeof t2why); sb_fmt(o, "  T2: %s\n", s); return 0; }
static int t2start(Sb *o) {
    static const char *const host[] = {"VHC1HostCommands", "VHC1HostSystemEvents", "VHC1HostIsochronousEvents", "VHC1HostInterruptEvents", "VHC1HostAsynchronousEvents"};
    static const char *const firm[] = {"VHC1FirmwareCommands", "VHC1FirmwareSystemEvents", "VHC1FirmwareIsochronousEvents", "VHC1FirmwareInterruptEvents", "VHC1FirmwareAsynchronousEvents"};
    u64 a = 0, d; u8 *cfg;
    if (!(fresh_ ? regs_ok() : t2take(o))) return 0;                         /* Apple's driver lets go; registers mapped */
    if (!pool && !(pool = t2mem(POOL, &pooldev))) return t2fail(o, "no memory it can reach");
    memset(pool, 0, POOL); poolat = 0; nq = neps = ntodo = 0; memset(fev, 0, sizeof fev);
    mbr(0xC000); mbw(0xC008, 0xFFFFFFFCu); mbw(0xC000, 0xFFFFFFFFu); stampt = nanos();
    if (!mail(0xC, 0x20001, &a)) return t2fail(o, "it doesn't answer its mailbox");
    sb_fmt(o, "  T2: says hello, version %x\n", (u32)a);
    if (a >> 58 != 0xC || (u32)a != 0x20001) return t2fail(o, "it speaks another version");
    if (!(cfg = take(4096, &d))) return 0;
    if (fresh_ && !t2forget(o)) sb_add(o, "  T2: it may not have forgotten\n");
    int c = newq(32, 24, 0xFFFF), s = newq(32, 64, 0);
    pu(cfg, 0, 2); pu(cfg + 2, 32, 2); pu(cfg + 8, qs[c].dev, 8); pu(cfg + 16, 32 * 24, 8); fence();
    if (!mail(8, d, &a) || a >> 58 != 0xB) return t2fail(o, "it refuses the first queue");
    pu(cfg + 64, 1, 2); pu(cfg + 66, 32, 2); pu(cfg + 72, qs[s].dev, 8); pu(cfg + 80, 32 * 64, 8); fence();
    if (!mail(7, d + 64, &a) || a >> 58 != 0xB) return t2fail(o, "it refuses the command queue");
    t2sweep(o);
    if (!(bounce = take(BNC, &bouncedev))) return 0;
    for (int i = 0; i < 5; i++) {
        Mq q; q.q = squeue(256, cqueue(256), host[i], 1); q.m = take(4096, &q.dev);
        if (q.q < 0 || !q.m) { sb_fmt(o, "  T2: queue %d, answer %d, state %d\n", nq - 1, fin[1].done, fin[1].st); t2probe(o); return t2fail(o, "it refuses our message queues"); }
        if (i == 0) hcmd = q; if (i == 1) hsys = q; if (i == 4) hasy = q;
    }
    int ev = cqueue(256);
    for (int i = 0; i < 5; i++) {
        Mq q; q.q = squeue(256, ev, firm[i], 0); q.m = take(4096, &q.dev);
        if (q.q < 0 || !q.m) return t2fail(o, "it refuses its message queues");
        fev[i] = q; for (int k = 0; k < 32; k++) offer(&fev[i]);
    }
    sb_add(o, "  T2: all queues are open\n");
    int r = vcmd(1, 0x7101, 0, &a, 10000);
    if (r != 1) { sb_fmt(o, "  T2: controller answer %d\n", r); return t2fail(o, "the USB controller doesn't switch on"); }
    t2ports = (u32)a & 0xFFFF;
    r = vcmd(3, 0, 0, 0, 10000);
    if (r != 1) return t2fail(o, "the USB controller doesn't start");
    sb_fmt(o, "  T2: USB is running, ports %x\n", t2ports);
    t2on = 1;
    return 1;
}
static void t2stop(void) {
    int spoke = nq > 1;
    if (nq > 2 && hcmd.m) { vcmd(4, 0, 0, 0, 2000); vcmd(2, 0, 0, 0, 2000); for (int i = nq - 1; i > 1; i--) cmdq(0x30, 0, i, 0, 0); }
    if (regs_ok() && spoke) t2forget(0);                                     /* Apple's driver should find it empty */
    if (regs_ok()) { mbw(0xC008, 0xFFFFFFFEu); mbw(0xC000, 0xFFFFFFFFu); }
    t2on = 0; nq = neps = 0; memset(fev, 0, sizeof fev); memset(&hcmd, 0, sizeof hcmd);
    t2give(); plat_ptr_reset();                                                                /* Apple's driver, and with it the keyboard, comes back */
}

/* ---------------------------------------------------------------- the keyboard and trackpad, which are ours now */
static int heard;                          /* 1 a key, 2 the trackpad: what has worked since we took over */
static u8 kold[6]; static int krep; static u32 krept;
static int keychar(int k, int mod) {
    static const char lo[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\x08\t -=[]\\\\;'`,./", up[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\x08\t _+{}||:\"~<>?";
    int sh = (mod & 0x22) != 0;
    switch (k) { case 0x4F: return K_RIGHT; case 0x50: return K_LEFT; case 0x51: return K_DOWN; case 0x52: return K_UP; case 0x4C: return K_DEL; case 0x3A: return K_SUPER; case 0x58: return '\n'; }
    if (k == 0x64) return sh ? '~' : '`';                                    /* the extra key of European keyboards */
    if (k < 4 || k > 0x38) return 0;
    int c = (sh ? up : lo)[k - 4];
    if (mod & 0x11 && k < 30) return K_CTRL | lo[k - 4];
    return c;
}
static EFI_STATUS keys(void *data, UINTN len, void *ctx, u32 st) {
    const u8 *d = data; (void)ctx; if (st || len < 8) return 0;
    for (int i = 2; i < 8; i++) if (d[i] > 3) heard |= 1;
    for (int i = 2; i < 8; i++) { int was = 0; for (int k = 0; k < 6; k++) was |= kold[k] == d[i]; if (d[i] > 3 && !was) { int c = keychar(d[i], d[0]); if (c) { plat_key(c); krep = c; krept = ticks + 45; } } }
    if (krep) { int held = 0; for (int i = 2; i < 8; i++) if (d[i] > 3) held = 1; if (!held) krep = 0; }
    memcpy(kold, d + 2, 6);
    return 0;
}
static EFI_STATUS pad(void *data, UINTN len, void *ctx, u32 st) { const u8 *d = data; (void)ctx; if (!st && len >= 3 && (d[1] || d[2] || d[0] & 3)) heard |= 2; if (!st && len >= 3) plat_rel((signed char)d[1], (signed char)d[2], d[0] & 3); return 0; }
static void t2repeat(void) { if (krep && (int)(ticks - krept) >= 0) { plat_key(krep); krept = ticks + 4; } }
static int t2input(Sb *o, int a) {                                           /* 05ac:027b: a keyboard and a mouse, in the simple mode every computer knows */
    static u8 b[512], t1, t2; int kb = 0, ms_ = 0;
    if (ctl(a, 0x80, 6, 0x200, 0, io, 9)) return 0;
    int n = (int)le(io + 2, 2); if (n > 512) n = 512;
    if (ctl(a, 0x80, 6, 0x200, 0, io, (u32)n)) return 0;
    memcpy(b, io, (size_t)n);
    if (ctl(a, 0, 9, b[5], 0, 0, 0)) return 0;
    for (int i = 0, inf = 0, pr = 0; i + 1 < n && b[i] >= 2; i += b[i]) {
        if (b[i + 1] == 4) { inf = b[i + 2]; pr = b[i + 5] == 3 && b[i + 6] == 1 ? b[i + 7] : 0; }
        if (b[i + 1] != 5 || !(b[i + 2] & 0x80) || !pr) continue;
        ctl(a, 0x21, 0x0B, 0, inf, 0, 0); ctl(a, 0x21, 0x0A, 0, inf, 0, 0);
        u32 mx = le(b + i + 4, 2) & 0x7FF; EFI_STATUS e = tAsync(0, (u8)a, b[i + 2], 2, mx, 1, pr == 1 ? &t1 : &t2, b[i + 6], mx, 0, pr == 1 ? keys : pad, 0);
        if (pr == 1) kb = !e; else ms_ = !e;
        pr = 0;
    }
    sb_fmt(o, "  keyboard %s, trackpad %s\n", kb ? "works" : "FAILED", ms_ ? "works" : "FAILED");
    return kb && ms_;                                                        /* without both, Apple's driver is the better one */
}
