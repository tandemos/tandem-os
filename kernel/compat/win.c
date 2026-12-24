/* Tandem OS compat - Windows x86-64 programs: PE loader, kernel32/ntdll/advapi32 and friends. */
#include "win.h"

static u32 R32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 R64(const u8 *p) { return R32(p) | (u64)R32(p + 4) << 32; }
static u16 R16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static void pk(Guest *g, u64 a, u64 v, int z) { sp_poke(&g->sp, a, &v, z); }
static u64 gk(Guest *g, u64 a, int z) { u64 v = 0; sp_get(&g->sp, a, &v, z); return v; }
#define BAD (~0ull)

u64 werr(Guest *g, Thr *t, u32 c) { (void)g; STO(t->teb + 0x68, c, 4); return 0; }
static u32 w_of(int e) { return e == 2 ? 2 : e == 20 ? 3 : e == 13 || e == 21 || e == 1 ? 5 : e == 17 ? 183 : e == 39 ? 145 : e == 9 ? 6 : e == 12 ? 8 : 87; }
static u64 wfail(Guest *g, Thr *t, i64 e, u64 ret) { werr(g, t, w_of((int)-e)); return ret; }

/* ---------------------------------------------------------------- handles */
static u64 hnew(Guest *g, int kind) { for (int i = 0; i < NHN; i++) if (!WS->h[i].kind) { memset(&WS->h[i], 0, sizeof(Hn)); WS->h[i].kind = kind; WS->h[i].fd = -1; return HBASE + (u64)i * 4; } return 0; }
static Hn *hp(Guest *g, u64 h) { u64 i = (h - HBASE) / 4; return h >= HBASE && i < NHN && WS->h[i].kind ? &WS->h[i] : 0; }
static int hfd(Guest *g, u64 h) { Hn *x = hp(g, h); return x && x->kind == H_FILE ? x->fd : -1; }
static u64 now100(Guest *g) { return WS->ft0 + (plat_ns() - WS->ns0) / 100; }
static void tick(Guest *g) {                                         /* KUSER_SHARED_DATA clocks, which Go reads directly */
    u64 up = plat_ns() / 100, ft = now100(g);
    u32 a[3] = {(u32)up, (u32)(up >> 32), (u32)(up >> 32)}, b[3] = {(u32)ft, (u32)(ft >> 32), (u32)(ft >> 32)};
    sp_poke(&g->sp, 0x7FFE0008, a, 12);
    sp_poke(&g->sp, 0x7FFE0014, b, 12);
    pk(g, 0x7FFE0320, up / 156250, 8);
    gs_tick(g);
}
F(CloseHandle) { Hn *x = hp(g, A(0)); if (!x) { werr(g, t, 6); return 0; } if (x->kind == H_SOCK) gs_drop(g, A(0)); if (x->kind == H_FILE || x->kind == H_SOCK) g_close(g, x->fd); kfree(x->q); x->q = 0; x->kind = 0; return 1; }
F(DuplicateHandle) { Hn *x = hp(g, A(1)); u64 h; if (A(1) == (u64)-1ll || A(1) == (u64)-2ll) { h = hnew(g, A(1) == (u64)-1ll ? H_PROC : H_THREAD); if (hp(g, h)) hp(g, h)->tid = t->id; } else { if (!x) { werr(g, t, 6); return 0; } h = hnew(g, x->kind); Hn *y = hp(g, h); if (!y) return 0; *y = *x; y->q = 0; if (x->kind == H_FILE) { int n = g_newfd(g, g->fd[x->fd].kind); if (n < 0) return 0; g->fd[n] = g->fd[x->fd]; Pipe *p = g->fd[n].p; if (p) { p->refs++; if (g->fd[n].wr) p->writers++; else p->readers++; } y->fd = n; } } STO(A(3), h, 8); return 1; }
static int sig(Guest *g, Thr *t, u64 h, int take) {                  /* is it signalled? */
    if (h == (u64)-1ll) return 0;
    Hn *x = hp(g, h);
    if (!x) return -1;
    switch (x->kind) {
    case H_EVENT: if (!x->set) return 0; if (take && !x->manual) x->set = 0; return 1;
    case H_MUTEX: if (x->tid && x->tid != t->id) return 0; if (take) { x->tid = t->id; x->cnt++; } return 1;
    case H_SEM: if (x->cnt <= 0) return 0; if (take) x->cnt--; return 1;
    case H_THREAD: return x->dead;
    case H_TIMER: if (!x->set && x->due && plat_ns() / 100 >= x->due) { x->set = 1; x->due = x->per ? plat_ns() / 100 + x->per * 10000 : 0; } if (!x->set) return 0; if (take && !x->manual) x->set = 0; return 1;
    case H_FILE: return g_ready(g, x->fd, 0);
    case H_IOCP: return x->qn > 0;
    }
    return 0;
}
static u64 waitn(Guest *g, Thr *t, int n, u64 arr, u64 one, int all, u32 ms) {
    int ready = 0;
    for (int i = 0; i < n; i++) {
        int r = sig(g, t, arr ? LD(arr + i * 8, 8) : one, !all);
        if (r < 0) { werr(g, t, 6); return 0xFFFFFFFF; }
        if (r && !all) return (u64)i;
        ready += r;
    }
    if (all && ready == n) { for (int i = 0; i < n; i++) sig(g, t, LD(arr + i * 8, 8), 1); return 0; }
    if (!ms) return 258;
    if (ms != 0xFFFFFFFF && waited(t, ms)) { t->act = ACT_RET; return 258; }
    return block(t);
}
F(NtWait) { u32 ms = 0xFFFFFFFF; if (A(2)) { i64 v = (i64)LD(A(2), 8); ms = v < 0 ? (u32)((-v + 9999) / 10000) : 0; } return waitn(g, t, 1, 0, A(0), 0, ms); }
F(WaitForSingleObject) { return waitn(g, t, 1, 0, A(0), 0, (u32)A(1)); }
F(WaitForMultipleObjects) { return waitn(g, t, (int)A(0), A(1), 0, (int)A(2), (u32)A(3)); }
F(CreateEvent) { u64 h = hnew(g, H_EVENT); Hn *x = hp(g, h); if (x) { x->manual = (int)A(1); x->set = (int)A(2) != 0; } werr(g, t, 0); return h; }
F(CreateEventEx) { u64 h = hnew(g, H_EVENT); Hn *x = hp(g, h); if (x) { x->manual = A(2) & 1; x->set = (A(2) & 2) != 0; } werr(g, t, 0); return h; }
F(SetEvent) { Hn *x = hp(g, A(0)); if (!x) { werr(g, t, 6); return 0; } x->set = 1; return 1; }
F(ResetEvent) { Hn *x = hp(g, A(0)); if (!x) { werr(g, t, 6); return 0; } x->set = 0; return 1; }
F(CreateMutex) { u64 h = hnew(g, H_MUTEX); Hn *x = hp(g, h); if (x && (u32)A(1)) { x->tid = t->id; x->cnt = 1; } werr(g, t, 0); return h; }
F(ReleaseMutex) { Hn *x = hp(g, A(0)); if (!x || x->tid != t->id) { werr(g, t, 288); return 0; } if (--x->cnt <= 0) x->tid = 0; return 1; }
F(CreateSemaphore) { u64 h = hnew(g, H_SEM); Hn *x = hp(g, h); if (x) x->cnt = (int)A(1); werr(g, t, 0); return h; }
F(ReleaseSemaphore) { Hn *x = hp(g, A(0)); if (!x) { werr(g, t, 6); return 0; } if (A(2)) STO(A(2), (u32)x->cnt, 4); x->cnt += (int)A(1); return 1; }
F(CreateWaitableTimer) { (void)t; u64 h = hnew(g, H_TIMER); Hn *x = hp(g, h); if (x) x->manual = (int)A(1); return h; }
F(CreateWaitableTimerEx) { (void)t; u64 h = hnew(g, H_TIMER); Hn *x = hp(g, h); if (x) x->manual = A(2) & 1; return h; }
F(SetWaitableTimer) { Hn *x = hp(g, A(0)); if (!x) { werr(g, t, 6); return 0; } i64 d = (i64)LD(A(1), 8); u64 n = plat_ns() / 100; x->set = 0; x->due = d < 0 ? n + (u64)-d : (u64)d > now100(g) ? n + (u64)d - now100(g) : n; x->per = (u32)A(2); return 1; }
F(CancelWaitableTimer) { Hn *x = hp(g, A(0)); (void)t; if (x) x->due = 0; return 1; }
F(CreateIoCompletionPort) { if (A(1)) { Hn *x = hp(g, A(0)); if (x) { x->iocp = A(1); x->key = A(2); } return A(1); } u64 h = hnew(g, H_IOCP); Hn *x = hp(g, h); if (x) x->q = kmalloc(sizeof(Pkt) * 64); (void)t; return h; }
F(PostQueued) { Hn *x = hp(g, A(0)); if (!x || x->kind != H_IOCP || x->qn >= 64) { werr(g, t, 6); return 0; } x->q[x->qn++] = (Pkt){A(2), A(3), (u32)A(1)}; return 1; }
F(GetQueuedEx) {
    Hn *x = hp(g, A(0));
    if (!x || x->kind != H_IOCP) { werr(g, t, 6); return 0; }
    u32 ms = (u32)A(4), n = 0;
    if (!x->qn) { if (ms == 0 || (ms != 0xFFFFFFFF && waited(t, ms))) { t->act = ACT_RET; STO(A(3), 0, 4); werr(g, t, 258); return 0; } return block(t); }
    while (x->qn && n < (u32)A(2)) { u64 e = A(1) + n++ * 32; STO(e, x->q[0].key, 8); STO(e + 8, x->q[0].ov, 8); STO(e + 16, 0, 8); STO(e + 24, x->q[0].bytes, 4); memmove(x->q, x->q + 1, --x->qn * sizeof(Pkt)); }
    STO(A(3), n, 4);
    return 1;
}
F(GetQueued) {
    Hn *x = hp(g, A(0));
    if (!x || x->kind != H_IOCP) { werr(g, t, 6); return 0; }
    u32 ms = (u32)A(4);
    if (!x->qn) { if (ms == 0 || (ms != 0xFFFFFFFF && waited(t, ms))) { t->act = ACT_RET; STO(A(3), 0, 8); werr(g, t, 258); return 0; } return block(t); }
    STO(A(1), x->q[0].bytes, 4); STO(A(2), x->q[0].key, 8); STO(A(3), x->q[0].ov, 8);
    memmove(x->q, x->q + 1, --x->qn * sizeof(Pkt));
    return 1;
}

/* ---------------------------------------------------------------- threads */
static void teb(Guest *g, Thr *t, u64 lo, u64 hi) {
    u64 a = sp_find(&g->sp, 0x7FF700000000ull, 12288);
    sp_map(&g->sp, a, 12288, P_R | P_W);
    t->teb = a; t->c.gsb = a; t->start = lo; t->param = hi - lo;
    pk(g, a + 8, hi, 8); pk(g, a + 0x10, lo, 8); pk(g, a + 0x30, a, 8); pk(g, a + 0x40, 1000, 8); pk(g, a + 0x48, (u64)t->id * 4 + 1000, 8); pk(g, a + 0x60, WS->peb, 8);
    if (WS->tlsdir) {
        u64 s = gk(g, WS->tlsdir, 8), e = gk(g, WS->tlsdir + 8, 8), z = gk(g, WS->tlsdir + 32, 4), n = e - s + z, b = sp_find(&g->sp, 0x7FF600000000ull, n + 4096);
        if (n < 1 << 24 && sp_map(&g->sp, b, n + 4096, P_R | P_W)) { for (u64 i = 0; i < e - s; i++) pk(g, b + i, gk(g, s + i, 1), 1); pk(g, a + 0x2000, b, 8); pk(g, a + 0x58, a + 0x2000, 8); }
    }
}
static u64 tend(Guest *g, Thr *t, int code) { for (int i = 0; i < NHN; i++) if (WS->h[i].kind == H_THREAD && WS->h[i].tid == t->id && !WS->h[i].dead) { WS->h[i].dead = 1; WS->h[i].code = code; } t->dead = 1; return 0; }
static u64 t_end(Guest *g, Thr *t, u64 r, u64 *cx) { (void)cx; return tend(g, t, (int)r); }
F(thread_go) { if (t->sigmask) return block(t); u64 a = t->h; return g_call(g, t, t->altstack, &a, 1, t_end, 0); }
static u64 mkthread(Guest *g, Thr *t, u64 stk, u64 fn, u64 arg, u32 fl, u64 idp) {
    u64 z = (stk < 65536 ? 512 << 10 : stk + 65535) & ~65535ull, s;
    if (fl & 0x10000 && z > 512 << 10) z = 512 << 10;
    s = sp_find(&g->sp, 0x7FF500000000ull, z + 8192);
    if (!s || !sp_map(&g->sp, s + 4096, z, P_R | P_W)) { werr(g, t, 8); return 0; }
    Thr *n = g_thread(g, g_thunk(g, "<thread>", w_thread_go), s + 4096 + z - 256);
    if (!n) { werr(g, t, 8); return 0; }
    teb(g, n, s + 4096, s + 4096 + z);
    n->altstack = fn; n->h = arg; n->sigmask = fl & 4 ? 1 : 0;
    u64 h = hnew(g, H_THREAD);
    if (hp(g, h)) hp(g, h)->tid = n->id;
    if (idp) STO(idp, (u64)n->id * 4 + 1000, 4);
    return h;
}
F(CreateThread) { return mkthread(g, t, A(1), A(2), A(3), (u32)A(4), A(5)); }
F(beginthreadex) { return mkthread(g, t, (u32)A(1), A(2), A(3), (u32)A(4), A(5)); }
F(beginthread) { return mkthread(g, t, (u32)A(1), A(0), A(2), 0, 0); }
F(ExitThread) { return tend(g, t, (int)A(0)); }
static Thr *thof(Guest *g, u64 h) { Hn *x = hp(g, h); if (x && x->kind == H_THREAD) for (int i = 0; i < GTHR; i++) if (g->th[i] && g->th[i]->id == x->tid) return g->th[i]; return 0; }
F(ResumeThread) { Thr *x = thof(g, A(0)); (void)t; if (!x) return 0xFFFFFFFF; u64 o = x->sigmask; if (o) x->sigmask--; return o; }
F(ret0) { UN; return 0; }
F(ret1) { UN; return 1; }
F(retm1) { UN; return BAD; }
F(ret32m1) { UN; return 0xFFFFFFFF; }
F(arg0) { return A(0); }
F(GetExitCodeThread) { Hn *x = hp(g, A(0)); STO(A(1), x && x->dead ? (u32)x->code : 259, 4); return 1; }
F(GetCurrentThreadId) { (void)g; return (u64)t->id * 4 + 1000; }
F(GetCurrentProcessId) { UN; return 1000; }
F(GetCurrentThread) { UN; return (u64)-2ll; }
F(GetCurrentProcess) { UN; return (u64)-1ll; }
F(ExitProcess) { g_exit(g, (int)A(0)); (void)t; return 0; }
F(TerminateProcess) { g_exit(g, (int)A(1)); (void)t; return 1; }
F(TlsAlloc) { (void)t; for (int i = 0; i < 64; i++) if (!(WS->tlsused >> i & 1)) { WS->tlsused |= 1ull << i; return (u64)i; } return 0xFFFFFFFF; }
F(TlsFree) { (void)t; if (A(0) < 64) WS->tlsused &= ~(1ull << A(0)); return 1; }
F(TlsGetValue) { werr(g, t, 0); return A(0) < 64 ? LD(t->teb + 0x1480 + (u32)A(0) * 8, 8) : 0; }
F(TlsSetValue) { if (A(0) >= 64) return 0; STO(t->teb + 0x1480 + (u32)A(0) * 8, A(1), 8); return 1; }
/* critical section: LockCount +8, recursion +12, owner +16 */
F(InitCS) { u64 c = A(0); for (int i = 0; i < 40; i += 8) STO(c + i, 0, 8); STO(c + 8, 0xFFFFFFFF, 4); return 1; }
static int cs_try(Thr *t, u64 c) { u64 o = LD(c + 16, 8); if (o && o != (u64)t->id) return 0; STO(c + 16, (u64)t->id, 8); STO(c + 12, LD(c + 12, 4) + 1, 4); return 1; }
static void cs_out(Thr *t, u64 c) { u32 n = (u32)LD(c + 12, 4); if (n > 1) STO(c + 12, n - 1, 4); else { STO(c + 12, 0, 4); STO(c + 16, 0, 8); } }
F(EnterCS) { return cs_try(t, A(0)) ? 0 : block(t); }
F(TryEnterCS) { return (u64)cs_try(t, A(0)); }
F(LeaveCS) { cs_out(t, A(0)); return 0; }
/* slim lock: 0 free, ~0 held exclusively, n readers */
F(InitSRW) { STO(A(0), 0, 8); return 0; }
F(AcqSRWX) { if (LD(A(0), 8)) return block(t); STO(A(0), BAD, 8); return 0; }
F(AcqSRWS) { u64 v = LD(A(0), 8); if (v == BAD) return block(t); STO(A(0), v + 1, 8); return 0; }
F(TryAcqSRWX) { if (LD(A(0), 8)) return 0; STO(A(0), BAD, 8); return 1; }
F(RelSRWX) { STO(A(0), 0, 8); return 0; }
F(RelSRWS) { u64 v = LD(A(0), 8); if (v && v != BAD) STO(A(0), v - 1, 8); return 0; }
static u64 cvwait(Guest *g, Thr *t, int srw, u32 ms) {
    if (!t->b0) t->bl_arg = 0;
    if (!t->bl_arg) { if (srw) STO(A(1), 0, 8); else cs_out(t, A(1)); t->bl_arg = 1; }
    if (t->bl_arg == 1) { int r = g_bind(g, t, A(0), ms == 0xFFFFFFFF ? ~0ull : ms); if (!r) return 0; t->bl_arg = (u64)r + 1; }
    if (srw ? LD(A(1), 8) != 0 : !cs_try(t, A(1))) return block(t);
    if (srw) STO(A(1), BAD, 8);
    u64 r = t->bl_arg == 2;
    t->bl_arg = 0;
    if (!r) werr(g, t, 1460);
    return r;
}
F(SleepCVCS) { return cvwait(g, t, 0, (u32)A(2)); }
F(SleepCVSRW) { return cvwait(g, t, 1, (u32)A(2)); }
F(WakeCV) { (void)t; g_wakekey(g, A(0), 1); return 0; }
F(WakeAllCV) { (void)t; g_wakekey(g, A(0), GTHR); return 0; }
F(WaitOnAddress) { int z = (int)A(2); if (!t->b0 && LD(A(0), z) != LD(A(1), z)) return 1; int r = g_bind(g, t, A(0), (u32)A(3) == 0xFFFFFFFF ? ~0ull : (u32)A(3)); if (!r) return 0; if (r == 2) werr(g, t, 1460); return r == 1; }
F(InitOnceBegin) { u64 v = LD(A(0), 8); STO(A(2), v != 2, 4); return 1; }
F(InitOnceComplete) { STO(A(0), 2, 8); return 1; }
F(InitOnceExec) { if (LD(A(0), 8) == 2) return 1; STO(A(0), 2, 8); u64 a[3] = {A(0), A(2), A(3)}; return g_call(g, t, A(1), a, 3, 0, 0); }
F(Sleep) { (void)g; u32 ms = (u32)A(0); if (!ms) { if (t->b0) { t->act = ACT_RET; return 0; } return block(t); } if (!waited(t, ms)) return block(t); t->act = ACT_RET; return 0; }

/* ---------------------------------------------------------------- memory */
static u32 prot(u32 p) { p &= 255; return p == 1 || !p ? 0 : p == 2 ? P_R : p == 4 || p == 8 ? P_R | P_W : p == 0x10 || p == 0x20 ? P_R | P_X : P_R | P_W | P_X; }
static u32 wprot(u32 p) { return !p ? 1 : p & P_X ? (p & P_W ? 0x40 : 0x20) : p & P_W ? 4 : 2; }
F(VirtualAlloc) {
    u64 a = A(0) & ~4095ull, n = A(1);
    u32 ty = (u32)A(2), p = prot((u32)A(3));
    if (!n) { werr(g, t, 87); return 0; }
    n = (n + (A(0) & 4095) + 4095) & ~4095ull;
    if (ty & 0x2000 || !a) {
        if (a) { a &= ~65535ull; if (sp_find(&g->sp, a, n) != a) { werr(g, t, 487); return 0; } }
        else { a = (sp_find(&g->sp, g->mmap_at, n + 65536) + 65535) & ~65535ull; g->mmap_at = a; }
        if (!a || WS->nresv >= 1024 || !sp_map(&g->sp, a, n, ty & 0x1000 ? p : 0)) { werr(g, t, 8); return 0; }
        WS->resv[WS->nresv][0] = a; WS->resv[WS->nresv++][1] = n;
        return a;
    }
    if (!sp_protect(&g->sp, a, n, p)) { werr(g, t, 487); return 0; }
    return a;
}
F(VirtualFree) {
    u64 a = A(0), n = A(1);
    if (A(2) & 0x8000) { for (int i = 0; i < WS->nresv; i++) if (WS->resv[i][0] == a) { sp_unmap(&g->sp, a, WS->resv[i][1]); WS->resv[i][0] = WS->resv[--WS->nresv][0]; WS->resv[i][1] = WS->resv[WS->nresv][1]; return 1; } werr(g, t, 487); return 0; }
    n = (n + (a & 4095) + 4095) & ~4095ull;
    sp_map(&g->sp, a & ~4095ull, n, 0);
    return 1;
}
F(VirtualProtect) { u64 a = A(0) & ~4095ull, n = (A(0) + A(1) + 4095 - a) & ~4095ull; Vma *v = sp_vma(&g->sp, a); if (!v) { werr(g, t, 487); return 0; } if (A(3)) STO(A(3), wprot(v->prot), 4); return (u64)sp_protect(&g->sp, a, n, prot((u32)A(2))); }
F(VirtualQuery) {
    u64 a = A(0) & ~4095ull, m = A(1), base = a;
    Vma *v = sp_vma(&g->sp, a);
    for (int i = 0; i < WS->nresv; i++) if (a >= WS->resv[i][0] && a < WS->resv[i][0] + WS->resv[i][1]) base = WS->resv[i][0];
    if (a >= g->img && a < g->imgend) base = g->img; else if (v && base == a) base = v->s;
    STO(m, a, 8); STO(m + 8, v ? base : 0, 8); STO(m + 16, 4, 8); STO(m + 24, v ? v->e - a : 65536, 8);
    STO(m + 32, !v ? 0x10000 : v->prot ? 0x1000 : 0x2000, 4); STO(m + 36, v ? wprot(v->prot) : 1, 4); STO(m + 40, a >= g->img && a < g->imgend ? 0x1000000 : 0x20000, 8);
    return 48;
}
F(HeapAlloc) { u64 n = A(2), p = g_alloc(g, n); if (p && A(1) & 8) for (u64 i = 0; i < n; i += 8) STO(p + i, 0, n - i < 8 ? 1 : 8); if (p && A(1) & 8 && n & 7) for (u64 i = n & ~7ull; i < n; i++) STO(p + i, 0, 1); return p; }
F(HeapReAlloc) { u64 o = g_msize(g, A(2)), n = A(3), p = g_realloc(g, A(2), n); if (p && A(1) & 8) for (u64 i = o; i < n; i++) STO(p + i, 0, 1); return p; }
F(HeapFree) { (void)t; g_mfree(g, A(2)); return 1; }
F(HeapSize) { (void)t; return g_msize(g, A(2)); }
F(GetProcessHeap) { UN; return 0x5000000; }
F(GlobalAlloc) { u64 n = A(1), p = g_alloc(g, n); if (p && A(0) & 0x40) for (u64 i = 0; i < n; i++) STO(p + i, 0, 1); return p; }
F(GlobalReAlloc) { (void)t; return g_realloc(g, A(0), A(1)); }
F(GlobalFree) { (void)t; g_mfree(g, A(0)); return 0; }
F(GlobalSize) { (void)t; return g_msize(g, A(0)); }

/* ---------------------------------------------------------------- files */
static void wpath(Guest *g, int node, char *o, int n) { char b[200]; (void)g; fs_path(node, b, 200); fmt(o, n, "C:%s", b); for (char *c = o; *c; c++) if (*c == '/') *c = '\\'; }
static u64 mkfile(Guest *g, Thr *t, const char *p, u32 acc, u32 disp, u32 fl) {
    if (sieq(p, "CONOUT$") || sieq(p, "CONIN$") || sieq(p, "CON")) p = "/dev/tty"; else if (sieq(p, "NUL") || sieq(p, "\\\\.\\NUL")) p = "/dev/null";
    int dev = starts(p, "/dev/"), n = dev ? 1 : g_path(g, p, 0, 0), ex = n >= 0, o = acc & 0x50000000 || acc & 6 ? (acc & 0x90000000 ? 2 : 1) : 0;
    if (!dev) {
        if (disp == 1 && ex) { werr(g, t, 80); return BAD; }
        if ((disp == 3 || disp == 5) && !ex) { char d[200]; scpy(d, p, 200); int l = slen(d); while (l && d[l - 1] != '\\' && d[l - 1] != '/') l--; d[l ? l - 1 : 0] = 0; werr(g, t, l > 1 && d[l - 2] != ':' && g_path(g, d, 0, 0) < 0 ? 3 : 2); return BAD; }
        if (ex && fs[n].dir && !(fl & 0x02000000)) { werr(g, t, 5); return BAD; }
        if (disp == 2 || disp == 5) o |= 01000;
        if (disp != 3 && disp != 5) o |= 0100;
        if ((acc & 4) && !(acc & 0x40000002)) o |= 02000;
    }
    int fd = g_open(g, p, dev && acc & 0x40000000 ? 2 : o);
    if (fd < 0) return wfail(g, t, fd, BAD);
    u64 h = hnew(g, H_FILE);
    if (!h) { g_close(g, fd); return BAD; }
    hp(g, h)->fd = fd;
    werr(g, t, ex && (disp == 2 || disp == 4) ? 183 : 0);
    return h;
}
F(CreateFileA) { char p[256]; g_s(g, t, A(0), p, 256); return mkfile(g, t, p, (u32)A(1), (u32)A(4), (u32)A(5)); }
F(CreateFileW) { char p[256]; g_ws(g, t, A(0), p, 256); return mkfile(g, t, p, (u32)A(1), (u32)A(4), (u32)A(5)); }
F(ReadFile) {
    int fd = hfd(g, A(0));
    if (fd < 0) { werr(g, t, 6); return 0; }
    u64 ov = A(4), sv = 0;
    if (ov && g->fd[fd].kind == FD_FILE) { sv = g->fd[fd].pos; g->fd[fd].pos = LD(ov + 16, 8); }
    i64 r = g_read(g, t, fd, A(1), (u32)A(2));
    if (t->act == ACT_BLOCK) return 0;
    if (ov) { STO(ov + 8, r < 0 ? 0 : r, 8); (void)sv; }
    if (A(3)) STO(A(3), r < 0 ? 0 : r, 4);
    if (r < 0) return wfail(g, t, r, 0);
    if (!r && (u32)A(2) && g->fd[fd].kind == FD_PIPE) { werr(g, t, 109); return 0; }
    if (!r && ov && (u32)A(2)) { werr(g, t, 38); return 0; }
    return 1;
}
F(WriteFile) {
    int fd = hfd(g, A(0));
    if (fd < 0) { werr(g, t, 6); return 0; }
    u64 ov = A(4);
    if (ov && g->fd[fd].kind == FD_FILE) { u64 o = LD(ov + 16, 8); g->fd[fd].pos = o == BAD ? (u64)fs[g->fd[fd].node].len : o; }
    i64 r = g_write(g, t, fd, A(1), (u32)A(2));
    if (t->act == ACT_BLOCK) return 0;
    if (ov) STO(ov + 8, r < 0 ? 0 : r, 8);
    if (A(3)) STO(A(3), r < 0 ? 0 : r, 4);
    return r < 0 ? wfail(g, t, r, 0) : 1;
}
F(SetFilePointer) { i64 o = A(2) ? (i64)((u32)A(1) | LD(A(2), 4) << 32) : (i32)A(1), r = g_seek(g, hfd(g, A(0)), o, (int)A(3)); if (r < 0) return wfail(g, t, r, 0xFFFFFFFF); if (A(2)) STO(A(2), (u64)r >> 32, 4); werr(g, t, 0); return (u32)r; }
F(SetFilePointerEx) { i64 r = g_seek(g, hfd(g, A(0)), (i64)A(1), (int)A(3)); if (r < 0) return wfail(g, t, r, 0); if (A(2)) STO(A(2), r, 8); return 1; }
F(SetEndOfFile) { int fd = hfd(g, A(0)); if (fd < 0 || g->fd[fd].kind != FD_FILE) { werr(g, t, 6); return 0; } fs_trunc(g->fd[fd].node, (u32)g->fd[fd].pos); return 1; }
static i64 fsize(Guest *g, u64 h) { int fd = hfd(g, h); return fd < 0 || g->fd[fd].kind != FD_FILE ? -1 : fs[g->fd[fd].node].len; }
F(GetFileSize) { i64 n = fsize(g, A(0)); if (n < 0) { werr(g, t, 6); return 0xFFFFFFFF; } if (A(1)) STO(A(1), 0, 4); return (u64)n; }
F(GetFileSizeEx) { i64 n = fsize(g, A(0)); if (n < 0) { werr(g, t, 6); return 0; } STO(A(1), n, 8); return 1; }
F(GetFileType) { int fd = hfd(g, A(0)); if (fd < 0) { werr(g, t, 6); return 0; } int k = g->fd[fd].kind; return k == FD_FILE || k == FD_DIR ? 1 : k == FD_PIPE ? 3 : 2; }
static u32 attr(int n) { return fs[n].dir ? 0x10 : 0x20; }
static u64 gattr(Guest *g, Thr *t, const char *p) { int n = g_path(g, p, 0, 0); if (n < 0) { werr(g, t, 2); return 0xFFFFFFFF; } return attr(n); }
F(GetFileAttributesA) { char p[256]; g_s(g, t, A(0), p, 256); return gattr(g, t, p); }
F(GetFileAttributesW) { char p[256]; g_ws(g, t, A(0), p, 256); return gattr(g, t, p); }
static u64 attrex(Guest *g, Thr *t, const char *p, u64 o) { int n = g_path(g, p, 0, 0); if (n < 0) { werr(g, t, 2); return 0; } u64 f = now100(g); STO(o, attr(n), 4); STO(o + 4, f, 8); STO(o + 12, f, 8); STO(o + 20, f, 8); STO(o + 28, 0, 4); STO(o + 32, fs[n].dir ? 0 : fs[n].len, 4); return 1; }
F(GetFileAttributesExA) { char p[256]; g_s(g, t, A(0), p, 256); return attrex(g, t, p, A(2)); }
F(GetFileAttributesExW) { char p[256]; g_ws(g, t, A(0), p, 256); return attrex(g, t, p, A(2)); }
F(GetFileInfo) { int fd = hfd(g, A(0)); if (fd < 0 || (g->fd[fd].kind != FD_FILE && g->fd[fd].kind != FD_DIR)) { werr(g, t, 6); return 0; } int n = g->fd[fd].node; u64 o = A(1), f = now100(g); STO(o, attr(n), 4); STO(o + 4, f, 8); STO(o + 12, f, 8); STO(o + 20, f, 8); STO(o + 28, 0x7A7DE305, 4); STO(o + 32, 0, 4); STO(o + 36, fs[n].dir ? 0 : fs[n].len, 4); STO(o + 40, 1, 4); STO(o + 44, 0, 4); STO(o + 48, n + 1, 4); return 1; }
F(GetFileInfoEx) {
    int fd = hfd(g, A(0)), c = (int)A(1);
    u64 o = A(2), z = (u32)A(3);
    if (fd < 0) { werr(g, t, 6); return 0; }
    Fd *f = &g->fd[fd];
    if (c == 9) { STO(o, f->kind == FD_DIR ? 0x10 : 0x20, 4); STO(o + 4, 0, 4); return 1; }
    if (c == 1) { STO(o, fsize(g, A(0)), 8); STO(o + 8, fsize(g, A(0)), 8); STO(o + 16, 1, 4); STO(o + 20, f->kind == FD_DIR ? 256 : 0, 4); return 1; }
    if (c != 10 && c != 11 && c != 14 && c != 15) { werr(g, t, 87); return 0; }
    if (f->kind != FD_DIR) { werr(g, t, 87); return 0; }
    if (c == 11 || c == 15) f->pos = 0;
    int hd = c >= 14 ? 68 : 104;
    u64 at = 0, last = BAD, ft = now100(g);
    for (; f->pos < MAXF + 2; f->pos++) {
        int i = (int)f->pos - 2;
        if (i >= 0 && (!i || !fs[i].used || fs[i].parent != f->node)) continue;
        const char *nm = i == -2 ? "." : i == -1 ? ".." : fs[i].name;
        u64 l = (u64)slen(nm) * 2, e = o + at;
        if (at + hd + l + 2 > z) break;
        for (int k = 0; k < hd; k += 4) STO(e + k, 0, 4);
        if (last != BAD) STO(o + last, at - last, 4);
        for (int k = 8; k < 40; k += 8) STO(e + k, ft, 8);
        STO(e + 40, i < 0 || fs[i].dir ? 0 : fs[i].len, 8); STO(e + 48, i < 0 || fs[i].dir ? 0 : fs[i].len, 8); STO(e + 56, i < 0 ? 0x10 : attr(i), 4); STO(e + 60, l, 4);
        if (hd == 104) STO(e + 96, i + 3, 8);
        for (u64 k = 0; k < l / 2; k++) STO(e + hd + k * 2, (u8)nm[k], 2);
        last = at;
        at = (at + hd + l + 7) & ~7ull;
    }
    if (last == BAD) { werr(g, t, 18); return 0; }
    return 1;
}
static int wild(const char *p, const char *s) { for (; *p; p++, s++) { if (*p == '*') { while (*p == '*' || (*p == '.' && p[1] == '*' && p[2] == 0)) p++; if (!*p) return 1; for (; *s; s++) if (wild(p, s)) return 1; return 0; } if (!*s || (*p != '?' && lower(*p) != lower(*s))) return 0; } return !*s; }
static u64 fnext(Guest *g, Thr *t, Hn *x, u64 o, int wide) {
    for (; x->pos < MAXF + 2; x->pos++) {
        int i = x->pos - 2;
        if (i >= 0 && (!i || !fs[i].used || fs[i].parent != x->dir)) continue;
        const char *nm = i == -2 ? "." : i == -1 ? ".." : fs[i].name;
        if (!wild(x->pat, nm)) continue;
        u64 f = now100(g);
        STO(o, i < 0 ? 0x10 : attr(i), 4); STO(o + 4, f, 8); STO(o + 12, f, 8); STO(o + 20, f, 8); STO(o + 28, 0, 4); STO(o + 32, i < 0 || fs[i].dir ? 0 : fs[i].len, 4); STO(o + 36, 0, 8);
        if (wide) { g_putw(t, o + 44, nm, 260); STO(o + 564, 0, 2); } else { g_puts(t, o + 44, nm); STO(o + 304, 0, 1); }
        x->pos++;
        return 1;
    }
    werr(g, t, 18);
    return 0;
}
static u64 ffirst(Guest *g, Thr *t, char *p, u64 o, int wide) {
    int l = slen(p);
    while (l && p[l - 1] != '\\' && p[l - 1] != '/') l--;
    char pat[64], d[256];
    scpy(pat, p + l, 64); scpy(d, p, 256); d[l] = 0;
    int n = l ? g_path(g, d, 0, 0) : g->cwd;
    if (n < 0 || !fs[n].dir) { werr(g, t, 3); return BAD; }
    u64 h = hnew(g, H_FIND);
    Hn *x = hp(g, h);
    if (!x) return BAD;
    x->dir = n; scpy(x->pat, pat, 64);
    int magic = sstr(pat, "*") || sstr(pat, "?");
    if (!magic) x->pos = 2;
    if (!fnext(g, t, x, o, wide)) { x->kind = 0; werr(g, t, 2); return BAD; }
    return h;
}
F(FindFirstFileA) { char p[256]; g_s(g, t, A(0), p, 256); return ffirst(g, t, p, A(1), 0); }
F(FindFirstFileW) { char p[256]; g_ws(g, t, A(0), p, 256); return ffirst(g, t, p, A(1), 1); }
F(FindFirstFileExW) { char p[256]; g_ws(g, t, A(0), p, 256); return ffirst(g, t, p, A(2), 1); }
F(FindNextFileA) { Hn *x = hp(g, A(0)); return x ? fnext(g, t, x, A(1), 0) : 0; }
F(FindNextFileW) { Hn *x = hp(g, A(0)); return x ? fnext(g, t, x, A(1), 1) : 0; }
static u64 del(Guest *g, Thr *t, const char *p, int dir) { int n = g_path(g, p, 0, 0); if (n <= 0) { werr(g, t, 2); return 0; } if (fs[n].dir != dir) { werr(g, t, dir ? 267 : 5); return 0; } if (dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) { werr(g, t, 145); return 0; } if (guard_deny(g->name, n)) { werr(g, t, 5); return 0; } fs_del(n); return 1; }
F(DeleteFileA) { char p[256]; g_s(g, t, A(0), p, 256); return del(g, t, p, 0); }
F(DeleteFileW) { char p[256]; g_ws(g, t, A(0), p, 256); return del(g, t, p, 0); }
F(RemoveDirA) { char p[256]; g_s(g, t, A(0), p, 256); return del(g, t, p, 1); }
F(RemoveDirW) { char p[256]; g_ws(g, t, A(0), p, 256); return del(g, t, p, 1); }
F(CreateDirA) { char p[256]; g_s(g, t, A(0), p, 256); int r = g_mk(g, p, 1); return r < 0 ? wfail(g, t, r, 0) : 1; }
F(CreateDirW) { char p[256]; g_ws(g, t, A(0), p, 256); int r = g_mk(g, p, 1); return r < 0 ? wfail(g, t, r, 0) : 1; }
static u64 mv(Guest *g, Thr *t, const char *a, const char *b, int over) {
    int n = g_path(g, a, 0, 0), m = g_path(g, b, 0, 0);
    if (n <= 0) { werr(g, t, 2); return 0; }
    if (m != n && (guard_deny(g->name, n) || (m > 0 && guard_deny(g->name, m)))) { werr(g, t, 5); return 0; }
    if (m > 0 && m != n) { if (!over) { werr(g, t, 183); return 0; } fs_del(m); }
    if (m == n) return 1;
    if ((m = g_mk(g, b, 0)) < 0) return wfail(g, t, m, 0);
    int par = fs[m].parent;
    scpy(fs[n].name, fs[m].name, sizeof fs[n].name);
    fs_del(m); fs[n].parent = par;
    return 1;
}
F(MoveFileA) { char a[256], b[256]; g_s(g, t, A(0), a, 256); g_s(g, t, A(1), b, 256); return mv(g, t, a, b, 0); }
F(MoveFileW) { char a[256], b[256]; g_ws(g, t, A(0), a, 256); g_ws(g, t, A(1), b, 256); return mv(g, t, a, b, 0); }
F(MoveFileExW) { char a[256], b[256]; g_ws(g, t, A(0), a, 256); g_ws(g, t, A(1), b, 256); return mv(g, t, a, b, A(2) & 1); }
static u64 cp(Guest *g, Thr *t, const char *a, const char *b, int noover) { int n = g_path(g, a, 0, 0), m = g_path(g, b, 0, 0); if (n <= 0 || fs[n].dir) { werr(g, t, 2); return 0; } if (m > 0 && noover) { werr(g, t, 80); return 0; } if (m <= 0) m = g_mk(g, b, 0); if (m < 0) return wfail(g, t, m, 0); if (guard_deny(g->name, m)) { werr(g, t, 5); return 0; } fs_trunc(m, 0); fs_write(m, 0, fs[n].data, (u32)fs[n].len); return 1; }
F(CopyFileA) { char a[256], b[256]; g_s(g, t, A(0), a, 256); g_s(g, t, A(1), b, 256); return cp(g, t, a, b, (int)A(2)); }
F(CopyFileW) { char a[256], b[256]; g_ws(g, t, A(0), a, 256); g_ws(g, t, A(1), b, 256); return cp(g, t, a, b, (int)A(2)); }
/* string results in the (size, buffer) style */
static u64 sret(Thr *t, u64 b, u64 n, const char *s, int wide) { u64 l = (u64)slen(s); if (!b || n <= l) return l + 1; if (wide) g_putw(t, b, s, (int)n); else g_puts(t, b, s); return l; }
F(GetCurDirA) { char p[256]; wpath(g, g->cwd, p, 256); return sret(t, A(1), (u32)A(0), p, 0); }
F(GetCurDirW) { char p[256]; wpath(g, g->cwd, p, 256); return sret(t, A(1), (u32)A(0), p, 1); }
static u64 cd(Guest *g, Thr *t, const char *p) { int n = g_path(g, p, 0, 0); if (n < 0 || !fs[n].dir) { werr(g, t, 2); return 0; } g->cwd = n; return 1; }
F(SetCurDirA) { char p[256]; g_s(g, t, A(0), p, 256); return cd(g, t, p); }
F(SetCurDirW) { char p[256]; g_ws(g, t, A(0), p, 256); return cd(g, t, p); }
F(GetTempPathA) { return sret(t, A(1), (u32)A(0), "C:\\tmp\\", 0); (void)g; }
F(GetTempPathW) { return sret(t, A(1), (u32)A(0), "C:\\tmp\\", 1); (void)g; }
F(SysDirW) { return sret(t, A(0), (u32)A(1), "C:\\Windows\\System32", 1); (void)g; }
F(SysDirA) { return sret(t, A(0), (u32)A(1), "C:\\Windows\\System32", 0); (void)g; }
static void full(Guest *g, const char *p, char *o) {
    char b[256], part[64];
    if (p[0] && p[1] == ':') { p += 2; b[0] = 0; } else if (*p == '\\' || *p == '/') b[0] = 0; else { wpath(g, g->cwd, b, 200); memmove(b, b + 2, slen(b) - 1); if (b[1] == 0) b[0] = 0; }
    int l = slen(b);
    while (*p) { while (*p == '\\' || *p == '/') p++; int k = 0; while (*p && *p != '\\' && *p != '/') { if (k < 63) part[k++] = *p; p++; } part[k] = 0; if (!k || !scmp(part, ".")) continue; if (!scmp(part, "..")) { while (l && b[l - 1] != '\\') l--; if (l) l--; b[l] = 0; continue; } l += fmt(b + l, 256 - l, "\\%s", part); }
    fmt(o, 260, "C:%s", l ? b : "\\");
}
static u64 fpn(Guest *g, Thr *t, const char *p, int w) { char o[260]; full(g, p, o); u64 r = sret(t, A(2), (u32)A(1), o, w); if (A(3) && A(2)) { int l = slen(o); while (l && o[l - 1] != '\\') l--; STO(A(3), o[l] ? A(2) + l * (w ? 2 : 1) : 0, 8); } return r; }
F(GetFullPathA) { char p[256]; g_s(g, t, A(0), p, 256); return fpn(g, t, p, 0); }
F(GetFullPathW) { char p[256]; g_ws(g, t, A(0), p, 256); return fpn(g, t, p, 1); }
F(GetLongPathW) { char p[256]; g_ws(g, t, A(0), p, 256); return sret(t, A(1), (u32)A(2), p, 1); }
F(GetFinalPathW) { int fd = hfd(g, A(0)); if (fd < 0) { werr(g, t, 6); return 0; } char p[256], q[264]; wpath(g, g->fd[fd].node, p, 256); fmt(q, 264, "\\\\?\\%s", p); return sret(t, A(1), (u32)A(2), q, 1); }
static void exew(Guest *g, char *o) { fmt(o, 200, "C:%s", g->exe); for (char *c = o; *c; c++) if (*c == '/') *c = '\\'; }
F(GetModuleFileNameA) { char p[200]; exew(g, p); u64 r = sret(t, A(1), (u32)A(2), p, 0); werr(g, t, 0); return r; }
F(GetModuleFileNameW) { char p[200]; exew(g, p); u64 r = sret(t, A(1), (u32)A(2), p, 1); werr(g, t, 0); return r; }
F(GetLogicalDrives) { UN; return 4; }
F(GetDriveType) { UN; return 3; }
F(GetVolumeInfoW) { if (A(1)) g_putw(t, A(1), "TANDEM", (int)A(2)); if (A(3)) STO(A(3), 0x7A7DE305, 4); if (A(4)) STO(A(4), 255, 4); if (A(5)) STO(A(5), 7, 4); if (A(6)) g_putw(t, A(6), "RAMFS", (int)A(7)); return 1; }
F(CreatePipe) {
    Pipe *p = kmalloc(sizeof *p);
    if (!p) return 0;
    memset(p, 0, sizeof *p);
    int r = g_newfd(g, FD_PIPE), w = g_newfd(g, FD_PIPE);
    if (r < 0 || w < 0) return 0;
    g->fd[r].p = g->fd[w].p = p; g->fd[w].wr = 1; p->refs = 2; p->readers = p->writers = 1;
    u64 a = hnew(g, H_FILE), b = hnew(g, H_FILE);
    if (!a || !b) return 0;
    hp(g, a)->fd = r; hp(g, b)->fd = w;
    STO(A(0), a, 8); STO(A(1), b, 8);
    return 1;
}

/* ---------------------------------------------------------------- console */
F(GetStdHandle) { (void)t; i32 n = (i32)A(0); return n <= -10 && n >= -12 ? WS->data + 0 == 0 ? 0 : HBASE + (u64)(-10 - n) * 4 : BAD; }
F(GetConsoleMode) { int fd = hfd(g, A(0)); if (fd < 0 || g->fd[fd].kind != FD_TTY) { werr(g, t, 6); return 0; } STO(A(1), A(0) == HBASE ? (g->raw ? 0 : 3u) | (g->noecho ? 0 : 4u) : 7, 4); return 1; }
F(SetConsoleMode) { int fd = hfd(g, A(0)); if (fd < 0 || g->fd[fd].kind != FD_TTY) { werr(g, t, 6); return 0; } if (A(0) == HBASE) { g->raw = !(A(1) & 2); g->noecho = !(A(1) & 4); } return 1; }
F(WriteConsoleA) { return w_WriteFile(g, t); }
static void outw(Guest *g, Thr *t, u64 p, u64 n) {
    char b[1100];
    int o = 0;
    for (u64 i = 0; i < n; i++) {
        u32 c = (u32)LD(p + i * 2, 2);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) { c = 0x10000 + ((c & 0x3FF) << 10) + ((u32)LD(p + ++i * 2, 2) & 0x3FF); b[o++] = (char)(0xF0 | c >> 18); b[o++] = (char)(0x80 | (c >> 12 & 63)); b[o++] = (char)(0x80 | (c >> 6 & 63)); b[o++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x80) b[o++] = (char)c;
        else if (c < 0x800) { b[o++] = (char)(0xC0 | c >> 6); b[o++] = (char)(0x80 | (c & 63)); }
        else { b[o++] = (char)(0xE0 | c >> 12); b[o++] = (char)(0x80 | (c >> 6 & 63)); b[o++] = (char)(0x80 | (c & 63)); }
        if (o > 1000) { g_out(g, b, o); o = 0; }
    }
    if (o) g_out(g, b, o);
}
F(WriteConsoleW) { outw(g, t, A(1), (u32)A(2)); if (A(3)) STO(A(3), A(2), 4); return 1; }
F(ReadConsoleW) { u64 n = (u32)A(2), b = A(1); if (!n || n > 1 << 16) return 0; if (!t->cs[6]) t->cs[6] = g_alloc(g, 4096); if (n > 4096) n = 4096; i64 r = g_read(g, t, 0, t->cs[6], n); if (t->act == ACT_BLOCK) return 0; if (r < 0) return 0; for (i64 i = 0; i < r; i++) STO(b + i * 2, LD(t->cs[6] + i, 1), 2); STO(A(3), r, 4); return 1; }
F(ReadConsoleA) { i64 r = g_read(g, t, 0, A(1), (u32)A(2)); if (t->act == ACT_BLOCK) return 0; STO(A(3), r < 0 ? 0 : r, 4); return r >= 0; }
F(ReadConsoleInput) {
    if (g->it == g->ih) return block(t);
    int k = (u8)g->in[g->it];
    g->it = (g->it + 1) % (int)sizeof g->in;
    u64 e = A(1);
    STO(e, 1, 4); STO(e + 4, 1, 4); STO(e + 8, 1, 2); STO(e + 10, k >= 'a' && k <= 'z' ? k - 32 : k == '\n' ? 13 : k == 127 ? 8 : k, 2); STO(e + 12, 0, 2); STO(e + 14, k == '\n' ? 13 : k == 127 ? 8 : k, 2); STO(e + 16, 0, 4);
    STO(A(3), 1, 4);
    return 1;
}
F(NumConsoleEvents) { STO(A(1), g->it != g->ih, 4); return 1; }
F(GetConsoleInfo) { int fd = hfd(g, A(0)); if (fd < 0 || g->fd[fd].kind != FD_TTY) { werr(g, t, 6); return 0; } u64 o = A(1); STO(o, (u64)g->cols | (u64)g->rows << 16, 4); STO(o + 4, 0, 4); STO(o + 8, 7, 2); STO(o + 10, 0, 4); STO(o + 14, (u64)(g->cols - 1) | (u64)(g->rows - 1) << 16, 4); STO(o + 18, (u64)g->cols | (u64)g->rows << 16, 4); return 1; }
F(SetConsoleAttr) { static const u8 m[8] = {0, 4, 2, 6, 1, 5, 3, 7}; int a = (int)A(1) & 255; char b[24]; (void)t; int n = a == 7 ? fmt(b, 24, "\x1b[0m") : fmt(b, 24, "\x1b[%d;%dm", (a & 8 ? 90 : 30) + m[a & 7], (a & 128 ? 100 : 40) + m[a >> 4 & 7]); if (a != 7 && !(a >> 4)) n = fmt(b, 24, "\x1b[%dm", (a & 8 ? 90 : 30) + m[a & 7]); g_out(g, b, n); return 1; }
F(SetConsolePos) { char b[24]; (void)t; g_out(g, b, fmt(b, 24, "\x1b[%d;%dH", (int)(i16)(A(1) >> 16) + 1, (int)(i16)A(1) + 1)); return 1; }
F(FillConsole) { (void)t; if ((u32)A(2) >= (u32)(g->cols * g->rows) / 2 && (A(3) & 0xFFFFFFFF) == 0) g_out(g, "\x1b[2J", 4); if (A(4)) STO(A(4), A(2), 4); return 1; }
F(GetConsoleCP) { UN; return 65001; }
F(GetACP) { UN; return 65001; }

/* ---------------------------------------------------------------- process, modules, environment */
static const char *mods[] = {"kernel32", "kernelbase", "ntdll", "user32", "gdi32", "msvcrt", "ucrtbase", "advapi32", "shell32", "shlwapi", "ole32", "comctl32", "comdlg32", "winmm", "ws2_32", "mswsock", "iphlpapi", "dnsapi", "bcryptprimitives", "version", "vcruntime140", "vcruntime140_1", "userenv", "uxtheme", "imm32", "dwmapi", "opengl32", "glu32", "vulkan-1"};
static u64 modh(const char *s) {
    char b[64];
    for (const char *p = s; *p; p++) if (*p == '\\' || *p == '/') s = p + 1;
    scpy(b, s, 64);
    int l = slen(b);
    if (l > 4 && sieq(b + l - 4, ".dll")) b[l - 4] = 0;
    if (sistr(b, "api-ms-win-") == b) return 0x7FFD00000000ull;
    for (u32 i = 0; i < sizeof mods / sizeof *mods; i++) if (sieq(b, mods[i])) return 0x7FFD00000000ull + i * 65536;
    return 0;
}
static u64 getmod(Guest *g, Thr *t, const char *s) { char e[200]; exew(g, e); int l = slen(e), k = slen(s); if (k && k < l && sieq(e + l - k, s)) return WS->base; u64 h = modh(s); if (!h) werr(g, t, 126); return h; }
F(GetModuleHandleA) { char b[200]; if (!A(0)) return WS->base; g_s(g, t, A(0), b, 200); return getmod(g, t, b); }
F(GetModuleHandleW) { char b[200]; if (!A(0)) return WS->base; g_ws(g, t, A(0), b, 200); return getmod(g, t, b); }
F(GetModuleHandleExW) { char b[200]; u64 h = A(0) & 4 || !A(1) ? WS->base : (g_ws(g, t, A(1), b, 200), getmod(g, t, b)); STO(A(2), h, 8); return h != 0; }
static HFn look(const char *n);
static u64 hostfn(Guest *g, const char *n) {
    HFn f = look(n);
    if (!f) return 0;
    for (int i = 1; i < g->nfn; i++) if (g->fn[i] == f && !scmp(g->fnname[i], n)) return THUNK_BASE + (u64)i * 16;
    return g_thunk(g, g_name(g, n), f);
}
F(GetProcAddress) { char b[128]; if (A(1) < 65536) { werr(g, t, 127); return 0; } g_s(g, t, A(1), b, 128); u64 r = hostfn(g, b); if (!r) { werr(g, t, 127); if (g->trace) klog("[%s] GetProcAddress: no %s", g->name, b); } return r; }
F(LastError) { (void)g; return LD(t->teb + 0x68, 4); }
F(SetLastError) { return werr(g, t, (u32)A(0)); }
F(GetCommandLineA) { (void)t; return WS->cmda; }
F(GetCommandLineW) { (void)t; return WS->cmdw; }
F(GetEnvStringsW) { (void)t; return WS->wenv; }
static u64 envget(Guest *g, Thr *t, const char *n) { int l = slen(n); for (u64 p = g->envp, s; (s = LD(p, 8)) != 0; p += 8) { char b[100]; g_s(g, t, s, b, 100); int i = 0; while (i < l && lower(b[i]) == lower(n[i])) i++; if (i == l && b[l] == '=') return s + l + 1; } return 0; }
F(GetEnvA) { char n[100], v[300]; g_s(g, t, A(0), n, 100); u64 s = envget(g, t, n); if (!s) { werr(g, t, 203); return 0; } g_s(g, t, s, v, 300); werr(g, t, 0); return sret(t, A(1), (u32)A(2), v, 0); }
F(GetEnvW) { char n[100], v[300]; g_ws(g, t, A(0), n, 100); u64 s = envget(g, t, n); if (!s) { werr(g, t, 203); return 0; } g_s(g, t, s, v, 300); werr(g, t, 0); return sret(t, A(1), (u32)A(2), v, 1); }
static u64 envset(Guest *g, Thr *t, const char *n, const char *v) { char b[420]; int l = slen(n), k = 0; u64 s; fmt(b, 420, "%s=%s", n, v ? v : ""); for (; (s = LD(g->envp + k * 8, 8)) != 0; k++) { char e[100]; g_s(g, t, s, e, 100); int i = 0; while (i < l && lower(e[i]) == lower(n[i])) i++; if (i == l && e[l] == '=') break; } if (k < 62) { if (!s) STO(g->envp + k * 8 + 8, 0, 8); STO(g->envp + k * 8, g_dup(g, t, b), 8); } return 1; }
F(SetEnvA) { char n[100], v[300]; g_s(g, t, A(0), n, 100); if (A(1)) g_s(g, t, A(1), v, 300); return envset(g, t, n, A(1) ? v : 0); }
F(SetEnvW) { char n[100], v[300]; g_ws(g, t, A(0), n, 100); if (A(1)) g_ws(g, t, A(1), v, 300); return envset(g, t, n, A(1) ? v : 0); }
F(ExpandEnvW) { char s[300], o[400], n[100], v[200]; int k = 0; g_ws(g, t, A(0), s, 300); for (char *p = s; *p && k < 390; p++) { if (*p == '%') { char *e = (char *)sstr(p + 1, "%"); if (e && e - p < 90) { scpy(n, p + 1, (int)(e - p)); u64 a = envget(g, t, n); if (a) { g_s(g, t, a, v, 200); k += fmt(o + k, 400 - k, "%s", v); p = e; continue; } } } o[k++] = *p; } o[k] = 0; u64 r = sret(t, A(1), (u32)A(2), o, 1); return r + (r <= (u64)k); }
F(StartupInfoW) { u64 a = A(0); for (int i = 0; i < 104; i += 8) STO(a + i, 0, 8); STO(a, 104, 4); (void)g; return 0; }
F(GetSystemInfo) { u64 a = A(0); (void)g; STO(a, 9, 4); STO(a + 4, 4096, 4); STO(a + 8, 0x10000, 8); STO(a + 16, 0x7FFFFFFEFFFFull, 8); STO(a + 24, 1, 8); STO(a + 32, 1, 4); STO(a + 36, 8664, 4); STO(a + 40, 65536, 4); STO(a + 44, 6, 4); return 0; }
F(Affinity) { STO(A(1), 1, 8); STO(A(2), 1, 8); (void)g; return 1; }
F(MemStatusEx) { u64 a = A(0); (void)g; STO(a + 4, 20, 4); for (int i = 0; i < 7; i++) STO(a + 8 + i * 8, 256 << 20, 8); return 1; }
F(GetVersion) { UN; return 0x4A65000A; }
F(GetVersionExW) { u64 a = A(0); (void)g; STO(a + 4, 10, 4); STO(a + 8, 0, 4); STO(a + 12, 19045, 4); STO(a + 16, 2, 4); STO(a + 20, 0, 2); return 1; }
F(RtlGetVersion) { w_GetVersionExW(g, t); return 0; }
F(RtlGetNtVersions) { STO(A(0), 10, 4); STO(A(1), 0, 4); STO(A(2), 0xF0000000 | 19045, 4); (void)g; return 0; }
F(IsProcFeature) { u64 f = A(0); UN; return f == 10 || f == 6 || f == 13 || f == 14 || f == 2 || f == 12; }
F(QPC) { STO(A(0), plat_ns() / 100, 8); (void)g; return 1; }
F(QPF) { STO(A(0), 10000000, 8); (void)g; return 1; }
F(GetTickCount) { UN; return (u32)(plat_ns() / 1000000); }
F(GetTickCount64) { UN; return plat_ns() / 1000000; }
F(SysTimeAsFile) { STO(A(0), now100(g), 8); return 0; }
static void civ(u64 ft, u32 *o) { i64 s = (i64)(ft / 10000000) - 11644473600ll, d = s / 86400, r = s % 86400; if (r < 0) { r += 86400; d--; } i64 z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, y = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * y + y / 4 - y / 100), mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9; o[0] = (u32)(y + era * 400 + (m <= 2)); o[1] = (u32)m; o[2] = (u32)(((d % 7) + 11) % 7); o[3] = (u32)(doy - (153 * mp + 2) / 5 + 1); o[4] = (u32)(r / 3600); o[5] = (u32)(r / 60 % 60); o[6] = (u32)(r % 60); o[7] = (u32)(ft / 10000 % 1000); }
static void putst(Thr *t, u64 a, u64 ft) { u32 o[8]; civ(ft, o); for (int i = 0; i < 8; i++) STO(a + i * 2, o[i], 2); }
F(GetSystemTime) { putst(t, A(0), now100(g)); return 0; }
F(FileToSys) { putst(t, A(1), LD(A(0), 8)); (void)g; return 1; }
F(SysToFile) { u64 a = A(0); (void)g; i64 y = (i64)LD(a, 2), m = (i64)LD(a + 2, 2), d = (i64)LD(a + 6, 2); y -= m <= 2; i64 era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy, s = (era * 146097 + doe - 719468) * 86400 + (i64)LD(a + 8, 2) * 3600 + (i64)LD(a + 10, 2) * 60 + (i64)LD(a + 12, 2); STO(A(1), (u64)(s + 11644473600ll) * 10000000 + LD(a + 14, 2) * 10000, 8); return 1; }
F(FileToLocal) { STO(A(1), LD(A(0), 8), 8); (void)g; return 1; }
F(TimeZone) { u64 a = A(0); (void)g; for (int i = 0; i < 172; i += 4) STO(a + i, 0, 4); g_putw(t, a + 4, "UTC", 32); g_putw(t, a + 88, "UTC", 32); return 0; }
F(MB2WC) {
    u64 s = A(2), d = A(4);
    i64 n = (i32)A(3), max = (i32)A(5), o = 0;
    int cp = (int)A(0);
    if (n < 0) n = (i64)g_len(t, s) + 1;
    for (i64 i = 0; i < n;) {
        u32 c = (u32)LD(s + i++, 1);
        if (cp != 28591 && cp != 1252 && c >= 0xC2) { int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; if (i + k <= n && (LD(s + i, 1) & 0xC0) == 0x80) { c &= 0x3F >> k; while (k--) c = c << 6 | (LD(s + i++, 1) & 63); } }
        int two = c >= 0x10000;
        if (max) { if (o + 1 + two > max) { werr(g, t, 122); return 0; } if (two) { STO(d + o * 2, 0xD800 + ((c - 0x10000) >> 10), 2); STO(d + o * 2 + 2, 0xDC00 + (c & 0x3FF), 2); } else STO(d + o * 2, c, 2); }
        o += 1 + two;
        if (t->c.exc) return 0;
    }
    return (u64)o;
}
F(WC2MB) {
    u64 s = A(2), d = A(4);
    i64 n = (i32)A(3), max = (i32)A(5), o = 0;
    if (n < 0) n = (i64)g_wlen(t, s) + 1;
    for (i64 i = 0; i < n; i++) {
        u32 c = (u32)LD(s + i * 2, 2);
        u8 b[4];
        int k = 0;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) c = 0x10000 + ((c & 0x3FF) << 10) + ((u32)LD(s + ++i * 2, 2) & 0x3FF);
        if (c < 0x80) b[k++] = (u8)c; else if (c < 0x800) { b[k++] = (u8)(0xC0 | c >> 6); b[k++] = (u8)(0x80 | (c & 63)); }
        else if (c < 0x10000) { b[k++] = (u8)(0xE0 | c >> 12); b[k++] = (u8)(0x80 | (c >> 6 & 63)); b[k++] = (u8)(0x80 | (c & 63)); }
        else { b[k++] = (u8)(0xF0 | c >> 18); b[k++] = (u8)(0x80 | (c >> 12 & 63)); b[k++] = (u8)(0x80 | (c >> 6 & 63)); b[k++] = (u8)(0x80 | (c & 63)); }
        if (max) { if (o + k > max) { werr(g, t, 122); return 0; } for (int j = 0; j < k; j++) STO(d + o + j, b[j], 1); }
        o += k;
        if (t->c.exc) return 0;
    }
    return (u64)o;
}
F(lstrlenA) { (void)g; return A(0) ? g_len(t, A(0)) : 0; }
F(lstrlenW) { (void)g; return A(0) ? g_wlen(t, A(0)) : 0; }
F(lstrcpynW) { u64 d = A(0), s = A(1); (void)g; int n = (int)A(2), i = 0; for (; i < n - 1; i++) { u64 c = LD(s + i * 2, 2); if (!c) break; STO(d + i * 2, c, 2); } if (n > 0) STO(d + i * 2, 0, 2); return d; }
F(lstrcpynA) { u64 d = A(0), s = A(1); (void)g; int n = (int)A(2), i = 0; for (; i < n - 1; i++) { u64 c = LD(s + i, 1); if (!c) break; STO(d + i, c, 1); } if (n > 0) STO(d + i, 0, 1); return d; }
F(MulDiv) { i64 a = (i32)A(0), b = (i32)A(1), c = (i32)A(2); UN; if (!c) return 0xFFFFFFFF; i64 p = a * b; return (u32)((p + (p < 0 ? -1 : 1) * (c < 0 ? -c : c) / 2) / c); }
F(CompareStringW) { u64 a = A(2), b = A(4); i64 n = (i32)A(3), m = (i32)A(5); if (n < 0) n = (i64)g_wlen(t, a); if (m < 0) m = (i64)g_wlen(t, b); int ci = A(1) & 1; (void)g; for (i64 i = 0; i < n && i < m; i++) { int x = (int)LD(a + i * 2, 2), y = (int)LD(b + i * 2, 2); if (ci) { x = lower(x); y = lower(y); } if (x != y) return x < y ? 1 : 3; } return n == m ? 2 : n < m ? 1 : 3; }
F(CompareStringOrd) { u64 a = A(0), b = A(2); i64 n = (i32)A(1), m = (i32)A(3); (void)g; if (n < 0) n = (i64)g_wlen(t, a); if (m < 0) m = (i64)g_wlen(t, b); for (i64 i = 0; i < n && i < m; i++) { int x = (int)LD(a + i * 2, 2), y = (int)LD(b + i * 2, 2); if (A(4)) { x = lower(x); y = lower(y); } if (x != y) return x < y ? 1 : 3; } return n == m ? 2 : n < m ? 1 : 3; }
static u64 lcmap(Guest *g, Thr *t, int k) { u32 fl = (u32)A(1); u64 s = A(2), d = A(4); i64 n = (i32)A(3), m = (i32)A(5); (void)g; (void)k; if (n < 0) n = (i64)g_wlen(t, s) + 1; if (!m) return (u64)n; if (m < n) return 0; for (i64 i = 0; i < n; i++) { int c = (int)LD(s + i * 2, 2); if (fl & 0x100) c = lower(c); else if (fl & 0x200 && c >= 'a' && c <= 'z') c -= 32; STO(d + i * 2, c, 2); } return (u64)n; }
F(LCMapStringW) { return lcmap(g, t, 0); }
F(GetStringTypeW) { u64 s = A(1), o = A(3); i64 n = (i32)A(2); (void)g; if (n < 0) n = (i64)g_wlen(t, s) + 1; for (i64 i = 0; i < n; i++) { u32 c = (u32)LD(s + i * 2, 2), r = 0; if (c >= 'A' && c <= 'Z') r |= 0x101; if (c >= 'a' && c <= 'z') r |= 0x102; if (c >= '0' && c <= '9') r |= 4; if (c == ' ' || (c >= 9 && c <= 13)) r |= 8; if (c > 32 && c < 127 && !r) r |= 0x10; if (c < 32) r |= 0x20; if (c == ' ') r |= 0x40; if (r & 7 && (c <= '9' || (c | 32) <= 'f')) r |= 0x80; STO(o + i * 2, r | 0x200, 2); } return 1; }
F(GetCPInfo) { u64 a = A(1); (void)g; STO(a, A(0) == 65001 || A(0) < 4 ? 4 : 1, 4); STO(a + 4, '?', 2); for (int i = 0; i < 12; i++) STO(a + 6 + i, 0, 1); return 1; }
F(FormatMsg) {
    u32 fl = (u32)A(0), id = (u32)A(2);
    char b[200];
    const char *m = id == 2 ? "The system cannot find the file specified." : id == 3 ? "The system cannot find the path specified." : id == 5 ? "Access is denied." : id == 6 ? "The handle is invalid." : id == 87 ? "The parameter is incorrect." : id == 0 ? "The operation completed successfully." : id == 183 || id == 80 ? "The file exists." : id == 126 ? "The specified module could not be found." : 0;
    int wide = g->fnname[(t->c.rip - THUNK_BASE) / 16][13] == 'W';
    if (!(fl & 0x1000)) { werr(g, t, 317); return 0; }
    if (m) fmt(b, 200, "%s\r\n", m); else fmt(b, 200, "Error %d.\r\n", (int)id);
    u64 d = A(4), l = (u64)slen(b);
    if (fl & 0x100) { u64 p = g_alloc(g, l * 2 + 2); STO(d, p, 8); d = p; } else if ((u32)A(5) <= l) { werr(g, t, 122); return 0; }
    if (wide) g_putw(t, d, b, (int)l + 1); else g_puts(t, d, b);
    return l;
}
F(DebugStr) { char b[300]; if (g->fnname[(t->c.rip - THUNK_BASE) / 16][17] == 'W') g_ws(g, t, A(0), b, 300); else g_s(g, t, A(0), b, 300); klog("[%s] %s", g->name, b); return 0; }
F(CreateProcess) { UN; werr(g, t, 5); return 0; }
F(Flush) { UN; return 1; }
F(notfound) { UN; return 2; }                                        /* registry: nothing is there */
F(Argv) { int n = g->argc; u64 a = g_alloc(g, (u64)(n + 1) * 8); for (int i = 0; i <= n; i++) STO(a + i * 8, LD(WS->wargv + i * 8, 8), 8); STO(A(1), n, 4); return a; }
F(FolderPathW) { g_putw(t, A(4), "C:\\Users\\clawd", 260); return 0; (void)g; }
F(UserNameW) { g_putw(t, A(0), "clawd", 6); STO(A(1), 6, 4); return 1; (void)g; }
F(CompNameW) { g_putw(t, A(0), "TANDEM", 7); STO(A(1), 6, 4); return 1; (void)g; }
F(Random) { u64 a = A(0), n = A(1); (void)g; g_random(t, a, n); return 1; }
F(BCryptRandom) { u64 a = A(1), n = (u32)A(2); (void)g; g_random(t, a, n); return 0; }
F(SList0) { (void)g; STO(A(0), 0, 8); STO(A(0) + 8, 0, 8); return 0; }
F(LocaleInfoEx) { u32 ty = (u32)A(1) & 0xFFFF; const char *s = ty == 0x5C || ty == 0x59 ? "en" : ty == 0xE ? "." : ty == 0xF ? "," : "en-US"; (void)g; int l = slen(s) + 1; if (!A(3)) return (u64)l; g_putw(t, A(2), s, (int)A(3)); return (u64)l; }
F(LangID) { UN; return 0x409; }
/* resources: ids only, first language */
u64 win_res(Guest *g, u64 type, u64 name, u32 *size) {
    u64 b = WS->base + WS->res, d = b;
    if (!WS->res) return 0;
    for (int lv = 0; lv < 3; lv++) {
        u32 n = (u32)gk(g, d + 12, 2), m = (u32)gk(g, d + 14, 2), hit = 0;
        for (u32 i = lv == 2 ? 0 : n; i < n + m; i++) { u32 id = (u32)gk(g, d + 16 + i * 8, 4), o = (u32)gk(g, d + 20 + i * 8, 4); if (lv < 2 && id != (lv ? name : type)) continue; hit = o; break; }
        if (!hit) return 0;
        d = b + (hit & 0x7FFFFFFF);
        if (!(hit >> 31)) break;
    }
    if (size) *size = (u32)gk(g, d + 4, 4);
    return WS->base + gk(g, d, 4);
}
static u64 rid(Guest *g, Thr *t, u64 v) { if (v < 65536) return v; char b[32]; if (g->fnname[(t->c.rip - THUNK_BASE) / 16][12] == 'W') g_ws(g, t, v, b, 32); else g_s(g, t, v, b, 32); return b[0] == '#' ? (u64)katoi(b + 1) : BAD; }
F(FindResource) { u32 z; u64 ty = rid(g, t, A(2)), nm = rid(g, t, A(1)); u64 a = win_res(g, ty, nm, &z); if (!a) { werr(g, t, 1814); return 0; } u64 h = g_alloc(g, 16); STO(h, a, 8); STO(h + 8, z, 8); return h; }
F(LoadResource) { (void)g; return A(1) ? LD(A(1), 8) : 0; }
F(SizeofResource) { (void)g; return A(1) ? LD(A(1) + 8, 4) : 0; }
F(LoadString) {
    u32 id = (u32)A(1), z;
    int wide = g->fnname[(t->c.rip - THUNK_BASE) / 16][10] == 'W', max = (int)A(3), n = 0;
    u64 p = win_res(g, 6, id / 16 + 1, &z);
    if (!p) { werr(g, t, 1814); return 0; }
    for (u32 i = id & 15; i--;) p += 2 + LD(p, 2) * 2;
    n = (int)LD(p, 2);
    if (wide && !max) { STO(A(2), p + 2, 8); return (u64)n; }
    if (n > max - 1) n = max - 1;
    for (int i = 0; i < n; i++) STO(A(2) + i * (wide ? 2 : 1), LD(p + 2 + i * 2, 2), wide ? 2 : 1);
    STO(A(2) + n * (wide ? 2 : 1), 0, wide ? 2 : 1);
    return (u64)n;
}

/* ---------------------------------------------------------------- exceptions: vectored handlers get real CONTEXT records */
static const u16 ctxr[16] = {0x78, 0x80, 0x88, 0x90, 0x98, 0xA0, 0xA8, 0xB0, 0xB8, 0xC0, 0xC8, 0xD0, 0xD8, 0xE0, 0xE8, 0xF0};
static u64 veh_k(Guest *g, Thr *t, u64 r, u64 *cx) {
    u64 rec = cx[0], i = cx[1], cxr = rec + 0xC0;
    if ((i32)r == -1) {
        for (int k = 0; k < 16; k++) t->c.r[k] = LD(cxr + ctxr[k], 8);
        for (int k = 0; k < 16; k++) { t->c.x[k].q[0] = LD(cxr + 0x1A0 + k * 16, 8); t->c.x[k].q[1] = LD(cxr + 0x1A8 + k * 16, 8); }
        x64_setflags(&t->c, LD(cxr + 0x44, 4));
        t->c.rip = LD(cxr + 0xF8, 8);
        t->act = ACT_JUMP;
        return 0;
    }
    while (i < (u64)WS->nveh && !WS->veh[i]) i++;
    if (i < (u64)WS->nveh) { u64 a = rec + 0xA0, c2[4] = {rec, i + 1, 0, 0}; return g_call(g, t, WS->veh[i], &a, 1, veh_k, c2); }
    if (i == (u64)WS->nveh && WS->uef) { u64 a = rec + 0xA0, c2[4] = {rec, i + 1, 0, 0}; return g_call(g, t, WS->uef, &a, 1, veh_k, c2); }
    u32 code = (u32)LD(rec, 4);
    g_die(g, code == 0xE06D7363 ? "it threw a C++ exception, which Tandem can't unwind yet" : code == 0xC0000005 ? "it hit a bad memory access at %x%08x" : "it stopped with exception %x%08x", code == 0xC0000005 ? (u32)(LD(rec + 16, 8) >> 32) : 0, code == 0xC0000005 ? (u32)LD(rec + 16, 8) : code);
    return 0;
}
static u64 raise_(Guest *g, Thr *t, u32 code, int np, const u64 *pr) {
    u64 sp = t->c.r[RSP], rec = (sp - 0x700) & ~63ull, cxr = rec + 0xC0;
    for (int i = 0; i < 0x5A0; i += 8) STO(rec + i, 0, 8);
    if (t->c.exc) { t->c.exc = 0; g_die(g, "it ran out of stack"); return 0; }
    STO(rec, code, 4); STO(rec + 16, t->c.rip, 8); STO(rec + 24, np, 4);
    for (int i = 0; i < np && i < 15; i++) STO(rec + 32 + i * 8, pr[i], 8);
    STO(rec + 0xA0, rec, 8); STO(rec + 0xA8, cxr, 8);
    STO(cxr + 0x30, 0x10000B, 4); STO(cxr + 0x34, t->c.mxcsr, 4); STO(cxr + 0x38, 0x33, 2); STO(cxr + 0x44, x64_flags(&t->c) | 0x202, 4);
    for (int k = 0; k < 16; k++) { STO(cxr + ctxr[k], t->c.r[k], 8); STO(cxr + 0x1A0 + k * 16, t->c.x[k].q[0], 8); STO(cxr + 0x1A8 + k * 16, t->c.x[k].q[1], 8); }
    STO(cxr + 0xF8, t->c.rip, 8);
    t->c.r[RSP] = rec - 64;
    u64 cx[4] = {rec, 0, 0, 0};
    return veh_k(g, t, 0, cx);
}
static int fault(Guest *g, Thr *t) {
    if (!WS->nveh && !WS->uef) return 0;
    int e = t->c.exc;
    u64 p[2] = {e == X_FETCH ? 8 : 0, t->c.fa};
    t->c.exc = 0;
    t->act = ACT_RET;
    raise_(g, t, e == X_DIV ? 0xC0000094 : e == X_ILL ? 0xC000001D : e == X_INT3 ? 0x80000003 : 0xC0000005, e == X_FAULT || e == X_FETCH ? 2 : 0, p);
    return 1;
}
F(RaiseException) { u64 p[15]; int n = (int)A(2); if (n > 15) n = 15; for (int i = 0; i < n; i++) p[i] = A(3) ? LD(A(3) + i * 8, 8) : 0; t->c.rip = LD(t->c.r[RSP], 8); t->c.r[RSP] += 8; return raise_(g, t, (u32)A(0), n, p); }
F(AddVEH) { (void)t; if (WS->nveh >= 8) return 0; if (A(0)) { memmove(WS->veh + 1, WS->veh, WS->nveh * 8); WS->veh[0] = A(1); } else WS->veh[WS->nveh] = A(1); WS->nveh++; return A(1); }
F(RemoveVEH) { (void)t; for (int i = 0; i < WS->nveh; i++) if (WS->veh[i] == A(0)) WS->veh[i] = 0; return 1; }
F(SetUEF) { (void)t; u64 o = WS->uef; WS->uef = A(0); return o; }
F(CppThrow) { UN; g_die(g, "it threw a C++ exception, which Tandem can't unwind yet"); return 0; }
F(FailFast) { UN; g_die(g, "it stopped itself after an internal error"); return 0; }

/* ---------------------------------------------------------------- C runtime start-up */
#define D(o) (WS->data + (o))
F(getmainargs) { STO(A(0), g->argc, 4); STO(A(1), g->argv, 8); STO(A(2), g->envp, 8); return 0; }
F(wgetmainargs) { STO(A(0), g->argc, 4); STO(A(1), WS->wargv, 8); STO(A(2), D(0x700), 8); return 0; }
static u64 initk(Guest *g, Thr *t, u64 r, u64 *cx) {
    if (cx[2] && (u32)r) return (u32)r;
    u64 p = cx[0], f = 0;
    while (p < cx[1] && !(f = LD(p, 8))) p += 8;
    if (p >= cx[1]) return 0;
    u64 c[4] = {p + 8, cx[1], cx[2], 0};
    return g_call(g, t, f, 0, 0, initk, c);
}
F(initterm) { u64 c[4] = {A(0), A(1), 0, 0}; return initk(g, t, 0, c); }
F(initterm_e) { u64 c[4] = {A(0), A(1), 1, 0}; return initk(g, t, 0, c); }
F(CurPeb) { (void)t; return WS->peb; }
F(GetFinalPathA) { int fd = hfd(g, A(0)); if (fd < 0) { werr(g, t, 6); return 0; } char p[256], q[264]; wpath(g, g->fd[fd].node, p, 256); fmt(q, 264, "\\\\?\\%s", p); return sret(t, A(1), (u32)A(2), q, 0); }
F(p_argc) { (void)t; return D(0); }
F(p_argv) { (void)t; return D(8); }
F(p_wargv) { (void)t; return D(16); }
F(p_env) { (void)t; return D(24); }
F(p_fmode) { (void)t; return D(32); }
F(p_commode) { (void)t; return D(40); }
F(p_acmdln) { (void)t; return D(48); }
F(p_wcmdln) { (void)t; return D(56); }
F(getenviron) { (void)t; return g->envp; }
F(narrowcmd) { (void)t; return WS->cmda + (u64)slen(g->exe) + 5; }
F(widecmd) { (void)t; return WS->cmdw + ((u64)slen(g->exe) + 5) * 2; }
F(iob) { (void)t; return g_fileptr(g, 0); }
F(acrt_iob) { (void)t; return g_fileptr(g, (int)A(0)); }
F(regonexit) { (void)t; if (g->natexit < 32) g->atexit_[g->natexit++] = A(1); return 0; }
F(crtatexit) { (void)t; if (g->natexit < 32) g->atexit_[g->natexit++] = A(0); return 0; }
F(controlfp) { UN; return 0x9001F; }
F(controlfp_s) { if (A(0)) STO(A(0), 0x9001F, 4); (void)g; return 0; }
F(amsgexit) { g_die(g, "C runtime error %d", (int)A(0)); (void)t; return 0; }
F(splitpath) {
    char p[260], b[260];
    g_s(g, t, A(0), p, 260);
    char *s = p, *e, *d;
    if (s[0] && s[1] == ':') { if (A(1)) { b[0] = s[0]; b[1] = ':'; b[2] = 0; g_puts(t, A(1), b); } s += 2; } else if (A(1)) STO(A(1), 0, 1);
    e = s; for (char *q = s; *q; q++) if (*q == '\\' || *q == '/') e = q + 1;
    if (A(2)) { scpy(b, s, (int)(e - s) + 1); g_puts(t, A(2), b); }
    d = 0; for (char *q = e; *q; q++) if (*q == '.') d = q;
    if (!d) d = e + slen(e);
    if (A(4)) g_puts(t, A(4), d);
    if (A(3)) { scpy(b, e, (int)(d - e) + 1); g_puts(t, A(3), b); }
    return 0;
}
F(start) {                                                           /* TLS callbacks, then the entry point */
    if (WS->ninits > 0) { u64 a[3] = {WS->base, 1, 0}, f = WS->inits[--WS->ninits]; return g_call(g, t, f, a, 3, g_again, 0); }
    return g_call(g, t, g->entry, 0, 0, t_end, 0);
}

#define S(n) {#n, w_##n}
#define AW(n, f) {n "A", f}, {n "W", f}
static const Sym win_syms[] = {
    S(CloseHandle), S(DuplicateHandle), S(WaitForSingleObject), {"WaitForSingleObjectEx", w_WaitForSingleObject}, {"NtWaitForSingleObject", w_NtWait}, {"AddDllDirectory", w_ret1}, {"RemoveDllDirectory", w_ret1}, S(WaitForMultipleObjects), {"WaitForMultipleObjectsEx", w_WaitForMultipleObjects}, AW("CreateEvent", w_CreateEvent), AW("CreateEventEx", w_CreateEventEx), S(SetEvent), S(ResetEvent), AW("CreateMutex", w_CreateMutex), S(ReleaseMutex), AW("CreateSemaphore", w_CreateSemaphore), S(ReleaseSemaphore), AW("CreateWaitableTimer", w_CreateWaitableTimer), AW("CreateWaitableTimerEx", w_CreateWaitableTimerEx), S(SetWaitableTimer), S(CancelWaitableTimer), S(CreateIoCompletionPort), {"PostQueuedCompletionStatus", w_PostQueued}, {"GetQueuedCompletionStatusEx", w_GetQueuedEx}, {"GetQueuedCompletionStatus", w_GetQueued}, {"SetFileCompletionNotificationModes", w_ret1},
    S(CreateThread), {"_beginthreadex", w_beginthreadex}, {"_beginthread", w_beginthread}, S(ExitThread), {"_endthreadex", w_ExitThread}, {"_endthread", w_ExitThread}, {"FreeLibraryAndExitThread", w_ExitThread}, S(ResumeThread), {"SuspendThread", w_ret32m1}, {"GetThreadContext", w_ret0}, {"SetThreadContext", w_ret0}, {"SetThreadPriority", w_ret1}, {"GetThreadPriority", w_ret0}, {"SetThreadDescription", w_ret0}, {"SetPriorityClass", w_ret1}, {"SetThreadAffinityMask", w_ret1}, S(GetExitCodeThread), S(GetCurrentThreadId), S(GetCurrentProcessId), S(GetCurrentThread), S(GetCurrentProcess), S(ExitProcess), {"RtlExitUserProcess", w_ExitProcess}, S(TerminateProcess), {"TerminateThread", w_ret0}, {"OpenProcess", w_ret0}, {"GetExitCodeProcess", w_ret0},
    S(TlsAlloc), S(TlsFree), S(TlsGetValue), S(TlsSetValue), {"FlsAlloc", w_TlsAlloc}, {"FlsFree", w_TlsFree}, {"FlsGetValue", w_TlsGetValue}, {"FlsGetValue2", w_TlsGetValue}, {"FlsSetValue", w_TlsSetValue},
    {"InitializeCriticalSection", w_InitCS}, {"InitializeCriticalSectionAndSpinCount", w_InitCS}, {"InitializeCriticalSectionEx", w_InitCS}, {"DeleteCriticalSection", w_ret0}, {"EnterCriticalSection", w_EnterCS}, {"TryEnterCriticalSection", w_TryEnterCS}, {"LeaveCriticalSection", w_LeaveCS}, {"InitializeSRWLock", w_InitSRW}, {"AcquireSRWLockExclusive", w_AcqSRWX}, {"AcquireSRWLockShared", w_AcqSRWS}, {"TryAcquireSRWLockExclusive", w_TryAcqSRWX}, {"ReleaseSRWLockExclusive", w_RelSRWX}, {"ReleaseSRWLockShared", w_RelSRWS}, {"InitializeConditionVariable", w_InitSRW}, {"SleepConditionVariableCS", w_SleepCVCS}, {"SleepConditionVariableSRW", w_SleepCVSRW}, {"WakeConditionVariable", w_WakeCV}, {"WakeAllConditionVariable", w_WakeAllCV}, S(WaitOnAddress), {"WakeByAddressSingle", w_WakeCV}, {"WakeByAddressAll", w_WakeAllCV}, {"InitOnceBeginInitialize", w_InitOnceBegin}, S(InitOnceComplete), {"InitOnceExecuteOnce", w_InitOnceExec}, S(Sleep), {"SleepEx", w_Sleep}, {"SwitchToThread", w_ret0},
    S(VirtualAlloc), S(VirtualFree), S(VirtualProtect), S(VirtualQuery), {"HeapCreate", w_GetProcessHeap}, {"HeapDestroy", w_ret1}, S(GetProcessHeap), S(HeapAlloc), {"RtlAllocateHeap", w_HeapAlloc}, S(HeapReAlloc), S(HeapFree), {"RtlFreeHeap", w_HeapFree}, S(HeapSize), {"HeapSetInformation", w_ret1}, {"HeapValidate", w_ret1}, {"HeapCompact", w_ret1}, S(GlobalAlloc), S(GlobalReAlloc), S(GlobalFree), S(GlobalSize), {"GlobalLock", w_arg0}, {"GlobalUnlock", w_ret1}, {"LocalAlloc", w_GlobalAlloc}, {"LocalReAlloc", w_GlobalReAlloc}, {"LocalFree", w_GlobalFree}, {"LocalLock", w_arg0}, {"LocalUnlock", w_ret1}, {"CoTaskMemFree", w_GlobalFree},
    S(CreateFileA), S(CreateFileW), S(ReadFile), S(WriteFile), S(SetFilePointer), S(SetFilePointerEx), S(SetEndOfFile), S(GetFileSize), S(GetFileSizeEx), S(GetFileType), S(GetFileAttributesA), S(GetFileAttributesW), S(GetFileAttributesExA), S(GetFileAttributesExW), {"SetFileAttributesA", w_ret1}, {"SetFileAttributesW", w_ret1}, {"GetFileInformationByHandle", w_GetFileInfo}, {"GetFileInformationByHandleEx", w_GetFileInfoEx}, {"SetFileInformationByHandle", w_ret1}, {"SetFileTime", w_ret1}, {"FlushFileBuffers", w_Flush}, {"LockFileEx", w_ret1}, {"UnlockFileEx", w_ret1}, {"CancelIoEx", w_ret0}, {"CancelIo", w_ret0}, {"DeviceIoControl", w_ret0},
    S(FindFirstFileA), S(FindFirstFileW), S(FindFirstFileExW), S(FindNextFileA), S(FindNextFileW), {"FindClose", w_CloseHandle}, S(DeleteFileA), S(DeleteFileW), {"RemoveDirectoryA", w_RemoveDirA}, {"RemoveDirectoryW", w_RemoveDirW}, {"CreateDirectoryA", w_CreateDirA}, {"CreateDirectoryW", w_CreateDirW}, S(MoveFileA), S(MoveFileW), S(MoveFileExW), S(CopyFileA), S(CopyFileW), {"GetCurrentDirectoryA", w_GetCurDirA}, {"GetCurrentDirectoryW", w_GetCurDirW}, {"SetCurrentDirectoryA", w_SetCurDirA}, {"SetCurrentDirectoryW", w_SetCurDirW}, S(GetTempPathA), S(GetTempPathW), {"GetTempPath2W", w_GetTempPathW}, {"GetSystemDirectoryA", w_SysDirA}, {"GetSystemDirectoryW", w_SysDirW}, {"GetWindowsDirectoryA", w_SysDirA}, {"GetWindowsDirectoryW", w_SysDirW}, {"GetFullPathNameA", w_GetFullPathA}, {"GetFullPathNameW", w_GetFullPathW}, {"GetLongPathNameW", w_GetLongPathW}, {"GetShortPathNameW", w_GetLongPathW}, {"GetFinalPathNameByHandleA", w_GetFinalPathA}, {"RtlGetCurrentPeb", w_CurPeb}, {"SetHandleCount", w_arg0}, {"WSAEnumProtocolsW", w_ret0}, {"WSAEnumProtocolsA", w_ret0}, {"WSAGetOverlappedResult", w_ret0}, {"GetStringTypeA", w_ret0}, {"GenerateConsoleCtrlEvent", w_ret0}, {"GetFinalPathNameByHandleW", w_GetFinalPathW}, S(GetModuleFileNameA), S(GetModuleFileNameW), S(GetLogicalDrives), AW("GetDriveType", w_GetDriveType), {"GetVolumeInformationW", w_GetVolumeInfoW}, {"GetVolumeInformationByHandleW", w_GetVolumeInfoW}, S(CreatePipe), {"SetHandleInformation", w_ret1},
    S(GetStdHandle), {"SetStdHandle", w_ret1}, S(GetConsoleMode), S(SetConsoleMode), S(WriteConsoleA), S(WriteConsoleW), S(ReadConsoleA), S(ReadConsoleW), AW("ReadConsoleInput", w_ReadConsoleInput), {"GetNumberOfConsoleInputEvents", w_NumConsoleEvents}, {"FlushConsoleInputBuffer", w_ret1}, {"GetConsoleScreenBufferInfo", w_GetConsoleInfo}, {"SetConsoleTextAttribute", w_SetConsoleAttr}, {"SetConsoleCursorPosition", w_SetConsolePos}, AW("FillConsoleOutputCharacter", w_FillConsole), {"FillConsoleOutputAttribute", w_ret1}, {"GetConsoleCursorInfo", w_ret0}, {"SetConsoleCursorInfo", w_ret1}, AW("SetConsoleTitle", w_ret1), {"SetConsoleCtrlHandler", w_ret1}, S(GetConsoleCP), {"GetConsoleOutputCP", w_GetConsoleCP}, {"SetConsoleCP", w_ret1}, {"SetConsoleOutputCP", w_ret1}, {"AllocConsole", w_ret1}, {"FreeConsole", w_ret1}, {"AttachConsole", w_ret0}, {"GetConsoleWindow", w_ret0}, {"GetLargestConsoleWindowSize", w_ret0},
    S(GetModuleHandleA), S(GetModuleHandleW), S(GetModuleHandleExW), {"LoadLibraryA", w_GetModuleHandleA}, {"LoadLibraryW", w_GetModuleHandleW}, {"LoadLibraryExA", w_GetModuleHandleA}, {"LoadLibraryExW", w_GetModuleHandleW}, {"FreeLibrary", w_ret1}, {"DisableThreadLibraryCalls", w_ret1}, S(GetProcAddress), {"GetLastError", w_LastError}, S(SetLastError), {"RtlGetLastWin32Error", w_LastError}, S(GetCommandLineA), S(GetCommandLineW), {"GetEnvironmentStringsW", w_GetEnvStringsW}, {"FreeEnvironmentStringsW", w_ret1}, {"GetEnvironmentVariableA", w_GetEnvA}, {"GetEnvironmentVariableW", w_GetEnvW}, {"SetEnvironmentVariableA", w_SetEnvA}, {"SetEnvironmentVariableW", w_SetEnvW}, {"ExpandEnvironmentStringsW", w_ExpandEnvW}, {"GetStartupInfoA", w_StartupInfoW}, {"GetStartupInfoW", w_StartupInfoW},
    S(GetSystemInfo), {"GetNativeSystemInfo", w_GetSystemInfo}, {"GetProcessAffinityMask", w_Affinity}, {"GlobalMemoryStatusEx", w_MemStatusEx}, S(GetVersion), {"GetVersionExA", w_GetVersionExW}, S(GetVersionExW), S(RtlGetVersion), {"RtlGetNtVersionNumbers", w_RtlGetNtVersions}, {"VerifyVersionInfoW", w_ret1}, {"VerSetConditionMask", w_ret0}, {"IsProcessorFeaturePresent", w_IsProcFeature}, {"QueryPerformanceCounter", w_QPC}, {"QueryPerformanceFrequency", w_QPF}, S(GetTickCount), S(GetTickCount64), {"timeGetTime", w_GetTickCount}, {"timeBeginPeriod", w_ret0}, {"timeEndPeriod", w_ret0}, {"GetSystemTimeAsFileTime", w_SysTimeAsFile}, {"GetSystemTimePreciseAsFileTime", w_SysTimeAsFile}, S(GetSystemTime), {"GetLocalTime", w_GetSystemTime}, {"FileTimeToSystemTime", w_FileToSys}, {"SystemTimeToFileTime", w_SysToFile}, {"FileTimeToLocalFileTime", w_FileToLocal}, {"SystemTimeToTzSpecificLocalTime", w_ret0}, {"GetTimeZoneInformation", w_TimeZone}, {"GetDynamicTimeZoneInformation", w_ret0}, {"SetErrorMode", w_ret0}, {"GetErrorMode", w_ret0}, {"SetThreadErrorMode", w_ret1}, {"WerSetFlags", w_ret0}, {"WerGetFlags", w_ret0}, {"SetProcessPriorityBoost", w_ret1}, {"SetSearchPathMode", w_ret1}, {"SetDllDirectoryW", w_ret1}, {"SetDefaultDllDirectories", w_ret1}, {"GetProcessTimes", w_ret0}, {"K32GetProcessMemoryInfo", w_ret0}, {"IsWow64Process", w_ret0}, {"SetInformationJobObject", w_ret0}, {"AssignProcessToJobObject", w_ret0}, {"QueryInformationJobObject", w_ret0}, {"CreateJobObjectA", w_ret0}, {"CreateJobObjectW", w_ret0},
    {"MultiByteToWideChar", w_MB2WC}, {"WideCharToMultiByte", w_WC2MB}, S(lstrlenA), S(lstrlenW), S(lstrcpynA), S(lstrcpynW), S(MulDiv), S(CompareStringW), {"CompareStringEx", w_CompareStringW}, {"CompareStringOrdinal", w_CompareStringOrd}, S(LCMapStringW), {"LCMapStringEx", w_LCMapStringW}, S(GetStringTypeW), S(GetACP), {"GetOEMCP", w_GetACP}, {"IsValidCodePage", w_ret1}, S(GetCPInfo), {"GetLocaleInfoEx", w_LocaleInfoEx}, {"GetLocaleInfoW", w_LocaleInfoEx}, {"GetUserDefaultLCID", w_LangID}, {"GetSystemDefaultLCID", w_LangID}, {"GetUserDefaultLangID", w_LangID}, {"GetThreadLocale", w_LangID}, {"GetUserDefaultUILanguage", w_LangID}, {"IsValidLocale", w_ret1}, {"IsDBCSLeadByte", w_ret0}, {"IsDBCSLeadByteEx", w_ret0}, {"FormatMessageA", w_FormatMsg}, {"FormatMessageW", w_FormatMsg}, {"OutputDebugStringA", w_DebugStr}, {"OutputDebugStringW", w_DebugStr}, {"CreateProcessA", w_CreateProcess}, {"CreateProcessW", w_CreateProcess}, {"IsDebuggerPresent", w_ret0}, {"CheckRemoteDebuggerPresent", w_ret0}, {"DebugBreak", w_FailFast},
    {"RaiseException", w_RaiseException}, {"AddVectoredExceptionHandler", w_AddVEH}, {"RemoveVectoredExceptionHandler", w_RemoveVEH}, {"AddVectoredContinueHandler", w_ret1}, {"SetUnhandledExceptionFilter", w_SetUEF}, {"UnhandledExceptionFilter", w_ret0}, {"RaiseFailFastException", w_FailFast}, {"RtlCaptureContext", w_ret0}, {"RtlCaptureStackBackTrace", w_ret0}, {"RtlLookupFunctionEntry", w_ret0}, {"RtlVirtualUnwind", w_ret0}, {"RtlUnwindEx", w_CppThrow}, {"RtlUnwind", w_CppThrow}, {"RtlPcToFileHeader", w_ret0}, {"RtlAddFunctionTable", w_ret1}, {"_CxxThrowException", w_CppThrow}, {"__CxxFrameHandler3", w_ret1}, {"__CxxFrameHandler4", w_ret1}, {"__C_specific_handler", w_ret1}, {"EncodePointer", w_arg0}, {"DecodePointer", w_arg0}, {"RtlEncodePointer", w_arg0}, {"InitializeSListHead", w_SList0}, {"InterlockedFlushSList", w_ret0}, {"InterlockedPushEntrySList", w_ret0}, {"RtlNtStatusToDosError", w_arg0},
    {"FindResourceA", w_FindResource}, {"FindResourceW", w_FindResource}, S(LoadResource), {"LockResource", w_arg0}, S(SizeofResource), {"LoadStringA", w_LoadString}, {"LoadStringW", w_LoadString},
    {"RegOpenKeyExA", w_notfound}, {"RegOpenKeyExW", w_notfound}, {"RegCreateKeyExA", w_notfound}, {"RegCreateKeyExW", w_notfound}, {"RegQueryValueExA", w_notfound}, {"RegQueryValueExW", w_notfound}, {"RegGetValueW", w_notfound}, {"RegGetValueA", w_notfound}, {"RegSetValueExA", w_notfound}, {"RegSetValueExW", w_notfound}, {"RegCloseKey", w_ret0}, {"CommandLineToArgvW", w_Argv}, {"SHGetFolderPathW", w_FolderPathW}, {"SHGetSpecialFolderPathW", w_ret0}, {"ShellExecuteA", w_notfound}, {"ShellExecuteW", w_notfound}, {"GetUserNameW", w_UserNameW}, {"GetComputerNameW", w_CompNameW}, {"GetComputerNameExW", w_ret0}, {"SystemFunction036", w_Random}, {"ProcessPrng", w_Random}, {"BCryptGenRandom", w_BCryptRandom}, {"CoInitialize", w_ret0}, {"CoInitializeEx", w_ret0}, {"CoUninitialize", w_ret0}, {"OleInitialize", w_ret0}, {"OleUninitialize", w_ret0}, {"CoCreateInstance", w_notfound}, {"PlaySoundA", w_ret1}, {"PlaySoundW", w_ret1}, {"Beep", w_ret1}, {"WSAStartup", w_ret0}, {"WSACleanup", w_ret0},
    {"__getmainargs", w_getmainargs}, {"__wgetmainargs", w_wgetmainargs}, {"_initterm", w_initterm}, {"_initterm_e", w_initterm_e}, {"__set_app_type", w_ret0}, {"_set_app_type", w_ret0}, {"__setusermatherr", w_ret0}, {"_configthreadlocale", w_ret0}, {"__lconv_init", w_ret0}, {"_set_new_mode", w_ret0}, {"_set_fmode", w_ret0}, {"_set_invalid_parameter_handler", w_ret0}, {"_invalid_parameter_noinfo", w_ret0}, {"_invalid_parameter_noinfo_noreturn", w_FailFast}, {"_set_abort_behavior", w_ret0}, {"_set_purecall_handler", w_ret0}, {"_purecall", w_FailFast}, {"terminate", w_FailFast}, {"?terminate@@YAXXZ", w_FailFast}, {"_configure_narrow_argv", w_ret0}, {"_configure_wide_argv", w_ret0}, {"_initialize_narrow_environment", w_ret0}, {"_initialize_wide_environment", w_ret0}, {"_get_initial_narrow_environment", w_getenviron}, {"_get_narrow_winmain_command_line", w_narrowcmd}, {"_get_wide_winmain_command_line", w_widecmd}, {"_initialize_onexit_table", w_ret0}, {"_register_onexit_function", w_regonexit}, {"_execute_onexit_table", w_ret0}, {"_crt_atexit", w_crtatexit}, {"_register_thread_local_exe_atexit_callback", w_ret0}, {"_seh_filter_exe", w_ret0}, {"_seh_filter_dll", w_ret0}, {"_XcptFilter", w_ret0}, {"__current_exception", w_p_argc}, {"__current_exception_context", w_p_argc}, {"__vcrt_InitializeCriticalSectionEx", w_InitCS},
    {"__p___argc", w_p_argc}, {"__p___argv", w_p_argv}, {"__p___wargv", w_p_wargv}, {"__p__environ", w_p_env}, {"__p__fmode", w_p_fmode}, {"__p__commode", w_p_commode}, {"__p__acmdln", w_p_acmdln}, {"__p__wcmdln", w_p_wcmdln}, {"__iob_func", w_iob}, {"__acrt_iob_func", w_acrt_iob}, {"_controlfp", w_controlfp}, {"_control87", w_controlfp}, {"_controlfp_s", w_controlfp_s}, {"_clearfp", w_ret0}, {"_statusfp", w_ret0}, {"_fpreset", w_ret0}, {"_amsg_exit", w_amsgexit}, {"_splitpath", w_splitpath}, {"_resetstkoflw", w_ret1}, {"___lc_codepage_func", w_GetACP}, {"___mb_cur_max_func", w_ret1}, {"__lc_codepage_func", w_GetACP}, {"_execv", w_retm1}, {"_get_pgmptr", w_ret0},
    {0, 0}
};
u64 win_fn(Guest *g, const char *n) { return hostfn(g, n); }
static HFn look(const char *n) { HFn f = g_sym(wsock_syms, n); if (!f) f = g_sym(sock_syms, n); if (!f) f = g_sym(win_syms, n); if (!f) f = g_sym(user_syms, n); if (!f) f = g_sym(wgl_syms, n); if (!f) f = g_sym(gl_syms, n); if (!f) f = g_sym(gl2_syms, n); if (!f) f = g_sym(vk_syms, n); if (!f) f = g_sym(libc_syms, n); return f; }

/* ---------------------------------------------------------------- loader */
static u64 putstr(Guest *g, const char *s, int wide) { int n = slen(s) + 1; u64 a = g_alloc(g, (u64)n * (wide ? 2 : 1)); for (int i = 0; i < n; i++) pk(g, a + i * (wide ? 2 : 1), (u8)s[i], wide ? 2 : 1); return a; }
static void wfree(Guest *g) { for (int i = 0; i < NHN; i++) if (WS->h[i].kind == H_IOCP) kfree(WS->h[i].q); gs_free(g); winui_free(g); }
int win_load(Guest *g, const u8 *d, u32 n) {
    u32 pe = R32(d + 60);
    if (pe + 264 > n) return -1;
    const u8 *o = d + pe + 24;
    int ns = R16(d + pe + 6), osz = R16(d + pe + 20);
    if (R16(o) != 0x20B || pe + 24 + osz + ns * 40 > n) return -1;
    u32 entry = R32(o + 16), isz = R32(o + 56), hsz = R32(o + 60), sub = R16(o + 68);
    u64 want = R64(o + 24), base = want, stk = R64(o + 72);
    if (R16(d + pe + 22) & 0x2000) { scpy(g->err, "it is a library (DLL), not a program", sizeof g->err); return -1; }
    if (sub == 1 || (sub > 3 && sub < 14)) { scpy(g->err, "it is a Windows driver or firmware program", sizeof g->err); return -1; }
    if (isz > 200u << 20 || hsz > n) return -1;
    if (R32(o + 112 + 14 * 8)) { scpy(g->err, "it is a .NET program, and Tandem has no .NET", sizeof g->err); return -1; }
    if (sp_find(&g->sp, base, isz) != base) base = sp_find(&g->sp, 0x180000000ull, isz);
    if (!sp_map(&g->sp, base, isz, P_R | P_W) || !sp_poke(&g->sp, base, d, hsz)) return -1;
    const u8 *s = o + osz;
    for (int i = 0; i < ns; i++, s += 40) {
        u32 vs = R32(s + 8), va = R32(s + 12), rs = R32(s + 16), rp = R32(s + 20);
        if (rs > vs && vs) rs = vs;
        if (va > isz || rs > isz - va || rp > n || rs > n - rp) return -1;
        if (rs && !sp_poke(&g->sp, base + va, d + rp, rs)) return -1;
    }
    g->os_data = kmalloc(sizeof(WinS));
    if (!g->os_data) return -1;
    memset(g->os_data, 0, sizeof(WinS));
    g->os_free = wfree; g->fault = fault; g->tick = tick;
    g->img = base; g->imgend = base + isz; g->entry = base + entry;
    WS->base = base;
    WS->ns0 = plat_ns(); WS->ft0 = g_epoch() * 10000000 + 116444736000000000ull;
    WS->res = R32(o + 112 + 16); WS->ressz = R32(o + 116 + 16);
    libc_init(g);
    if (base != want) {
        u32 r = R32(o + 112 + 40), z = R32(o + 116 + 40);
        if (!r) { scpy(g->err, "it can't be moved to a free address", sizeof g->err); return -1; }
        for (u32 at = 0; at + 8 <= z;) {
            u32 pg = (u32)gk(g, base + r + at, 4), bs = (u32)gk(g, base + r + at + 4, 4);
            if (bs < 8) break;
            for (u32 k = 8; k < bs; k += 2) { u32 e = (u32)gk(g, base + r + at + k, 2); if (e >> 12 == 10) { u64 a = base + pg + (e & 0xFFF); pk(g, a, gk(g, a, 8) + base - want, 8); } }
            at += bs;
        }
    }
    /* data the C runtime exports as variables */
    WS->data = g_alloc(g, 4096);
    for (int i = 0; i < 4096; i += 8) pk(g, D(i), 0, 8);
    static char av[24][160], cmd[480];
    char ex[200];
    exew(g, ex);
    scpy(av[0], ex, 160);
    g->argc = 1 + g_split(g->args, av + 1, 23);
    fmt(cmd, sizeof cmd, "\"%s\" %s", ex, g->args);
    WS->cmda = putstr(g, cmd, 0); WS->cmdw = putstr(g, cmd, 1);
    static const char *env[] = {"ALLUSERSPROFILE=C:\\ProgramData", "APPDATA=C:\\Users\\clawd", "COMPUTERNAME=TANDEM", "GODEBUG=asyncpreemptoff=1", "HOMEDRIVE=C:", "HOMEPATH=\\Users\\clawd", "LOCALAPPDATA=C:\\Users\\clawd", "NUMBER_OF_PROCESSORS=1", "OS=Windows_NT", "PATH=C:\\Windows\\System32", "SystemRoot=C:\\Windows", "TEMP=C:\\tmp", "TMP=C:\\tmp", "USERNAME=clawd", "USERPROFILE=C:\\Users\\clawd", "windir=C:\\Windows"};
    g->argv = g_alloc(g, 26 * 8); WS->wargv = g_alloc(g, 26 * 8); g->envp = g_alloc(g, 65 * 8);
    for (int i = 0; i < g->argc; i++) { pk(g, g->argv + i * 8, putstr(g, av[i], 0), 8); pk(g, WS->wargv + i * 8, putstr(g, av[i], 1), 8); }
    pk(g, g->argv + g->argc * 8, 0, 8); pk(g, WS->wargv + g->argc * 8, 0, 8);
    WS->wenv = g_alloc(g, 2048);
    int we = 0;
    for (int i = 0; i < 16; i++) { pk(g, g->envp + i * 8, putstr(g, env[i], 0), 8); for (const char *c = env[i];; c++) { pk(g, WS->wenv + we++ * 2, (u8)*c, 2); if (!*c) break; } }
    pk(g, g->envp + 128, 0, 8); pk(g, WS->wenv + we * 2, 0, 2);
    u64 dv[8] = {(u64)g->argc, g->argv, WS->wargv, g->envp, 0, 0, WS->cmda, WS->cmdw};
    for (int i = 0; i < 8; i++) pk(g, D(i * 8), dv[i], 8);
    pk(g, D(0x700), 0, 8);
    static const struct { const char *n; int o; } dt[] = {{"_fmode", 32}, {"_commode", 40}, {"_acmdln", 48}, {"_wcmdln", 56}, {"__initenv", 24}, {"_environ", 24}, {"__argc", 0}, {"__argv", 8}, {"__wargv", 16}, {"_adjust_fdiv", 72}};
    /* imports, then delay-loaded ones */
    for (int dl = 0; dl < 2; dl++) {
        u32 r = R32(o + 112 + (dl ? 13 * 8 : 8));
        for (u64 q = base + r; r; q += dl ? 32 : 20) {
            u32 nm = (u32)gk(g, q + (dl ? 4 : 12), 4), iat = (u32)gk(g, q + (dl ? 12 : 16), 4), ilt = (u32)gk(g, q + (dl ? 16 : 0), 4);
            if (!nm) break;
            char dn[64], fnm[160];
            for (int i = 0; i < 64; i++) { dn[i] = (char)gk(g, base + nm + i, 1); if (!dn[i]) break; }
            dn[63] = 0;
            if (!modh(dn) && !dl) klog("[%s] needs %s, which Tandem doesn't have", g->name, dn);
            for (u32 k = 0;; k += 8) {
                u64 e = gk(g, base + (ilt ? ilt : iat) + k, 8), v = 0;
                if (!e) break;
                if (e >> 63) fmt(fnm, 160, "%s #%d", dn, (int)(e & 0xFFFF));
                else {
                    for (int i = 0; i < 160; i++) { fnm[i] = (char)gk(g, base + (u32)e + 2 + i, 1); if (!fnm[i]) break; }
                    fnm[159] = 0;
                    for (u32 i = 0; i < sizeof dt / sizeof *dt; i++) if (!scmp(fnm, dt[i].n)) v = D(dt[i].o);
                    if (!scmp(fnm, "_iob")) v = g_fileptr(g, 0);
                    if (!v) v = hostfn(g, fnm);
                }
                if (!v && sieq(dn, "comctl32.dll")) v = g_thunk(g, "InitCommonControls", w_ret1);
                if (!v) v = g_thunk(g, g_name(g, fnm), g_missing);
                if (!v) return -1;
                pk(g, base + iat + k, v, 8);
            }
        }
    }
    WS->tlsdir = R32(o + 112 + 72) ? base + R32(o + 112 + 72) : 0;
    if (WS->tlsdir) {
        u64 ix = gk(g, WS->tlsdir + 16, 8), cb = gk(g, WS->tlsdir + 24, 8), f, l[32];
        int k = 0;
        if (ix) pk(g, ix, 0, 4);
        while (cb && k < 32 && (f = gk(g, cb, 8)) != 0) { l[k++] = f; cb += 8; }
        while (k) WS->inits[WS->ninits++] = l[--k];
    }
    sp_protect(&g->sp, base, (hsz + 4095) & ~4095ull, P_R);
    s = o + osz;
    for (int i = 0; i < ns; i++, s += 40) { u32 c = R32(s + 36), vs = R32(s + 8); if (!vs) vs = R32(s + 16); sp_protect(&g->sp, base + R32(s + 12), (vs + 4095) & ~4095ull, P_R | (c >> 31 ? P_W : 0) | (c & 0x20000000 ? P_X : 0)); }
    /* PEB, shared clock page, standard handles, first thread */
    WS->peb = 0x7FF7FFFF0000ull;
    sp_map(&g->sp, WS->peb, 8192, P_R | P_W);
    pk(g, WS->peb + 0x10, base, 8); pk(g, WS->peb + 0x20, WS->peb + 0x1000, 8); pk(g, WS->peb + 0x30, 0x5000000, 8); pk(g, WS->peb + 0xB8, 1, 4); pk(g, WS->peb + 0x118, 10, 4); pk(g, WS->peb + 0x120, 19045, 2); pk(g, WS->peb + 0x124, 2, 4);
    pk(g, WS->peb + 0x1070, (u64)slen(cmd) * 2 | (u64)(slen(cmd) * 2 + 2) << 16, 8); pk(g, WS->peb + 0x1078, WS->cmdw, 8);
    sp_map(&g->sp, 0x7FFE0000, 4096, P_R);
    pk(g, 0x7FFE0004, 0xFA00000, 4); pk(g, 0x7FFE0260, 19045, 4); pk(g, 0x7FFE026C, 10, 4); pk(g, 0x7FFE0274 + 10, 1, 1);
    tick(g);
    for (int i = 0; i < 3; i++) { WS->h[i].kind = H_FILE; WS->h[i].fd = i; }
    if (stk < 1 << 20) stk = 1 << 20;
    if (stk > 8 << 20) stk = 8 << 20;
    u64 sa = 0x7FF400000000ull;
    if (!sp_map(&g->sp, sa, stk, P_R | P_W)) return -1;
    Thr *t = g_thread(g, g_thunk(g, "<start>", w_start), sa + stk - 256);
    if (!t) return -1;
    teb(g, t, sa, sa + stk);
    return 0;
}
