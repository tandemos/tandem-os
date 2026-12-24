/* Tandem OS - a small WebAssembly MVP interpreter (plus sign-extension and saturating truncation).
 * Written from the WebAssembly core spec. One module per app: imports are host functions from
 * the "tandem" module, memory is bounds-checked, and every call runs on a fuel budget so a stuck
 * app can't freeze the desktop. */
#include "wasm.h"

#define NONE 0xFFFFFFFFu
#define FUEL 400000000u
#define WASM_MAXPAGES 16384u

void wasm_trap(Vm *vm, const char *why) { if (!vm->trap[0]) scpy(vm->trap, why, sizeof vm->trap); }

/* ---------------------------------------------------------------- decoding */
typedef struct { const u8 *b; u32 p, end; int bad; } Rd;
static u8 rb(Rd *r) { if (r->p >= r->end) { r->bad = 1; return 0; } return r->b[r->p++]; }
static u32 ru32(Rd *r) {
    u32 v = 0; int sh = 0; u8 c;
    do { c = rb(r); if (sh < 32) v |= (u32)(c & 0x7F) << sh; sh += 7; } while ((c & 0x80) && !r->bad && sh < 40);
    return v;
}
static int rs32(Rd *r) {
    int v = 0, sh = 0; u8 c;
    do { c = rb(r); v |= (int)((u32)(c & 0x7F) << sh); sh += 7; } while ((c & 0x80) && !r->bad && sh < 40);
    if (sh < 32 && (c & 0x40)) v |= (int)(~0u << sh);
    return v;
}
static long long rs64(Rd *r) {
    long long v = 0; int sh = 0; u8 c;
    do { c = rb(r); v |= (long long)((u64)(c & 0x7F) << sh); sh += 7; } while ((c & 0x80) && !r->bad && sh < 70);
    if (sh < 64 && (c & 0x40)) v |= (long long)(~0ull << sh);
    return v;
}
static void skipn(Rd *r, u32 n) { if (r->p > r->end || n > r->end - r->p) { r->bad = 1; r->p = r->end; } else r->p += n; }
static void rname(Rd *r, char *out, int n) {
    u32 l = ru32(r);
    for (u32 i = 0; i < l && !r->bad; i++) { char c = (char)rb(r); if ((int)i < n - 1) out[i] = c; }
    out[l < (u32)n - 1 ? l : (u32)n - 1] = 0;
}

/* ---------------------------------------------------------------- float helpers (no libm) */
typedef union { u32 i; float f; } UF;
typedef union { u64 i; double d; } UD;
static inline float F32(u64 v) { UF u; u.i = (u32)v; return u.f; }
static inline double F64(u64 v) { UD u; u.i = v; return u.d; }
#ifdef WASM_ONENAN              /* for tools/wasmtest: the standard leaves open which not-a-number comes out, so comparing engines needs one fixed */
static inline u64 BF32(float f) { UF u; u.f = f; return f != f ? 0x7FC00000u : u.i; }
static inline u64 BF64(double d) { UD u; u.d = d; return d != d ? 0x7FF8000000000000ull : u.i; }
#else
static inline u64 BF32(float f) { UF u; u.f = f; return u.i; }
static inline u64 BF64(double d) { UD u; u.d = d; return u.i; }
#endif
static double dtrunc(double x) {
    if (x != x) return x;
    double a = x < 0 ? -x : x;
    if (a >= 4503599627370496.0) return x;
    double r = (double)(long long)x;
    return (r == 0 && x < 0) ? -0.0 : r;
}
static double dfloor(double x) { double t = dtrunc(x); return x < t ? t - 1 : t; }
static double dceil(double x) { double t = dtrunc(x); return x > t ? t + 1 : (t == 0 && x < 0 ? -0.0 : t); }
static double dnearest(double x) {
    if (x != x) return x;
    double a = x < 0 ? -x : x;
    if (a >= 4503599627370496.0) return x;
    double r = dfloor(x + 0.5);
    if (r - x == 0.5 && ((long long)r & 1)) r -= 1.0;
    return (r == 0 && x < 0) ? -0.0 : r;
}
static double dmin(double a, double b) { if (a != a || b != b) return a + b; return a < b ? a : b; }
static double dmax(double a, double b) { if (a != a || b != b) return a + b; return a > b ? a : b; }
static int clz32(u32 x) { return x ? __builtin_clz(x) : 32; }
static int ctz32(u32 x) { return x ? __builtin_ctz(x) : 32; }
static int pop32(u32 x) { x = x - ((x >> 1) & 0x55555555); x = (x & 0x33333333) + ((x >> 2) & 0x33333333); return (int)((((x + (x >> 4)) & 0x0F0F0F0F) * 0x01010101) >> 24); }
static int clz64(u64 x) { return x ? __builtin_clzll(x) : 64; }
static int ctz64(u64 x) { return x ? __builtin_ctzll(x) : 64; }
static int pop64(u64 x) { return pop32((u32)x) + pop32((u32)(x >> 32)); }

/* ---------------------------------------------------------------- loading */
static int skip_imm(Rd *r, u8 op) {
    switch (op) {
    case 0x02: case 0x03: case 0x04: {          /* blocktype: 0x40, a valtype, or s33 type index */
        if (r->p >= r->end) { r->bad = 1; return 1; }
        u8 b = r->b[r->p];
        if (b == 0x40 || b == 0x7F || b == 0x7E || b == 0x7D || b == 0x7C || b == 0x70 || b == 0x6F) r->p++;
        else rs64(r);
        return 1;
    }
    case 0x0C: case 0x0D: case 0x10: case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0xD2:
        ru32(r); return 1;
    case 0x0E: { u32 n = ru32(r); for (u32 i = 0; i <= n && !r->bad; i++) ru32(r); return 1; }
    case 0x11: ru32(r); ru32(r); return 1;
    case 0x1C: { u32 n = ru32(r); for (u32 i = 0; i < n && !r->bad; i++) rb(r); return 1; }
    case 0x3F: case 0x40: rb(r); return 1;
    case 0x41: rs32(r); return 1;
    case 0x42: rs64(r); return 1;
    case 0x43: skipn(r, 4); return 1;
    case 0x44: skipn(r, 8); return 1;
    case 0xD0: rb(r); return 1;
    case 0xFC: {
        u32 sub = ru32(r);
        if (sub <= 7) return 1;
        if (sub == 10) { rb(r); rb(r); return 1; }
        if (sub == 11) { rb(r); return 1; }
        return 0;
    }
    }
    if (op >= 0x28 && op <= 0x3E) { ru32(r); ru32(r); return 1; }
    if (op == 0x00 || op == 0x01 || op == 0x05 || op == 0x0B || op == 0x0F || op == 0x1A || op == 0x1B || op == 0xD1) return 1;
    if (op >= 0x45 && op <= 0xC4) return 1;
    return 0;
}
static int scan_blocks(Vm *vm, WFunc *f) {
    u32 stk[512];
    int sp = 0;
    Rd r = {vm->code, f->body, f->end, 0};
    while (r.p < r.end && !r.bad) {
        u32 at = r.p;
        u8 op = rb(&r);
        if (op == 0x02 || op == 0x03 || op == 0x04) { if (sp >= 512) { wasm_trap(vm, "blocks nested too deep"); return 0; } stk[sp++] = at; }
        else if (op == 0x05) { if (sp) vm->elses[stk[sp - 1]] = at; }
        else if (op == 0x0B) { if (sp) vm->ends[stk[--sp]] = at; }
        if (!skip_imm(&r, op)) {
            char b[64];
            fmt(b, sizeof b, "unsupported instruction 0x%x", op);
            wasm_trap(vm, b);
            return 0;
        }
    }
    return !r.bad;
}
static u64 const_expr(Vm *vm, Rd *r) {
    u8 op = rb(r);
    u64 v = 0;
    if (op == 0x41) v = (u32)rs32(r);
    else if (op == 0x42) v = (u64)rs64(r);
    else if (op == 0x43) { for (int i = 0; i < 4; i++) v |= (u64)rb(r) << (i * 8); }
    else if (op == 0x44) { for (int i = 0; i < 8; i++) v |= (u64)rb(r) << (i * 8); }
    else if (op == 0x23) { u32 g = ru32(r); v = g < vm->nglobals ? vm->globals[g] : 0; }
    else wasm_trap(vm, "unsupported constant expression");
    if (rb(r) != 0x0B) wasm_trap(vm, "bad constant expression");
    return v;
}
static void *zalloc(u32 n) { void *p = kmalloc(n ? n : 16); if (p) memset(p, 0, n ? n : 16); return p; }

int wasm_load(Vm *vm, const u8 *wasm, u32 len, const HostDef *host, int nhost) {
    void *user = vm->user;          /* the host's own data stays attached */
    memset(vm, 0, sizeof *vm);
    vm->user = user;
    vm->code = wasm; vm->len = len; vm->host = host; vm->nhost = nhost;
    if (len < 8 || memcmp(wasm, "\0asm", 4) || wasm[4] != 1) { wasm_trap(vm, "not a WebAssembly module"); return -1; }
    vm->ends = zalloc(len * 4);
    vm->elses = zalloc(len * 4);
    if (!vm->ends || !vm->elses) { wasm_trap(vm, "out of memory"); return -1; }
    for (u32 i = 0; i < len; i++) vm->elses[i] = NONE;
    Rd r = {wasm, 8, len, 0};
    u32 nfdecl = 0, start = NONE; int last = 0, coded = 0;
    while (r.p < len && !r.bad && !vm->trap[0]) {
        u8 id = rb(&r);
        u32 sz = ru32(&r), sec = r.p, sec_end = r.p + sz;
        if (r.bad || sz > len - r.p) { wasm_trap(vm, "truncated section"); break; }
        /* every section comes once, in this order (custom ones, 0, anywhere) */
        if (id) { int rank = id == 12 ? 19 : id * 2; if (id > 12 || rank <= last) { wasm_trap(vm, "sections out of order"); break; } last = rank; }
        Rd s = {wasm, sec, sec_end, 0};
        if (id == 1) {
            vm->ntypes = ru32(&s);
            if (vm->ntypes > sz) { vm->ntypes = 0; wasm_trap(vm, "bad type count"); break; }
            vm->types = zalloc(vm->ntypes * sizeof(WType));
            if (!vm->types) { vm->ntypes = 0; wasm_trap(vm, "out of memory"); break; }
            for (u32 i = 0; i < vm->ntypes; i++) {
                if (rb(&s) != 0x60) { wasm_trap(vm, "bad function type"); break; }
                u32 np = ru32(&s);
                if (np > 64) { wasm_trap(vm, "too many parameters"); break; }
                vm->types[i].np = (u8)np;
                for (u32 k = 0; k < np; k++) vm->types[i].p[k] = rb(&s);
                u32 nr = ru32(&s);
                if (nr > 1) { wasm_trap(vm, "multiple return values are not supported"); break; }
                vm->types[i].nr = (u8)nr;
                if (nr) vm->types[i].r = rb(&s);
            }
        } else if (id == 2) {
            u32 n = ru32(&s);
            if (n > sz) { wasm_trap(vm, "bad import count"); break; }
            vm->funcs = zalloc((n + 1) * sizeof(WFunc));
            if (!vm->funcs) { wasm_trap(vm, "out of memory"); break; }
            for (u32 i = 0; i < n; i++) {
                char mod[24], name[40];
                rname(&s, mod, sizeof mod);
                rname(&s, name, sizeof name);
                u8 kind = rb(&s);
                if (kind != 0) { wasm_trap(vm, "only function imports are supported"); break; }
                WFunc *f = &vm->funcs[vm->nimports++];
                f->type = ru32(&s);
                f->host = -1;
                for (int h = 0; h < nhost; h++) if (!scmp(host[h].name, name)) f->host = h;
                if (f->host < 0) {
                    char b[80];
                    fmt(b, sizeof b, "this Tandem has no API '%s.%s'", mod, name);
                    wasm_trap(vm, b);
                }
            }
            vm->nfuncs = vm->nimports;
        } else if (id == 3) {
            nfdecl = ru32(&s);
            if (nfdecl > sz) { nfdecl = 0; wasm_trap(vm, "bad function count"); break; }
            /* room for the imports read before and every function declared here */
            WFunc *all = zalloc((vm->nimports + nfdecl + 1) * sizeof(WFunc));
            if (!all) { wasm_trap(vm, "out of memory for the functions"); break; }
            if (vm->funcs) { memcpy(all, vm->funcs, vm->nimports * sizeof(WFunc)); kfree(vm->funcs); }
            vm->funcs = all;
            for (u32 i = 0; i < nfdecl; i++) { vm->funcs[vm->nimports + i].type = ru32(&s); vm->funcs[vm->nimports + i].host = -1; }
            vm->nfuncs = vm->nimports + nfdecl;
        } else if (id == 4) {
            if (ru32(&s) >= 1) {
                rb(&s);
                u8 fl = rb(&s);
                vm->ntable = ru32(&s);
                if (fl & 1) ru32(&s);
                if (vm->ntable > 10000000) { vm->ntable = 0; wasm_trap(vm, "table too big"); break; }
                vm->table = zalloc(vm->ntable * 4 + 4);
                if (!vm->table) { vm->ntable = 0; wasm_trap(vm, "out of memory"); break; }
                for (u32 i = 0; i < vm->ntable; i++) vm->table[i] = NONE;
            }
        } else if (id == 5) {
            if (ru32(&s) >= 1) {
                u8 fl = rb(&s);
                vm->pages = ru32(&s);
                /* An app may grow to WASM_MAXPAGES (64 KiB each): 1 GiB, enough for big programs like games. */
                vm->maxpages = (fl & 1) ? ru32(&s) : WASM_MAXPAGES;
                if (vm->maxpages > WASM_MAXPAGES) vm->maxpages = WASM_MAXPAGES;
                if (vm->pages > vm->maxpages) { wasm_trap(vm, "app wants too much memory"); break; }
                vm->mem = zalloc(vm->pages * 65536);
                if (!vm->mem) { wasm_trap(vm, "out of memory for the app"); break; }
            }
        } else if (id == 6) {
            vm->nglobals = ru32(&s);
            if (vm->nglobals > sz) { vm->nglobals = 0; wasm_trap(vm, "bad variable count"); break; }
            vm->globals = zalloc(vm->nglobals * 8);
            if (!vm->globals) { vm->nglobals = 0; wasm_trap(vm, "out of memory"); break; }
            for (u32 i = 0; i < vm->nglobals; i++) { rb(&s); rb(&s); vm->globals[i] = const_expr(vm, &s); }
        } else if (id == 7) {
            u32 n = ru32(&s);
            for (u32 i = 0; i < n && !s.bad; i++) {
                char name[24];
                rname(&s, name, sizeof name);
                u8 kind = rb(&s);
                u32 idx = ru32(&s);
                if (kind == 0 && vm->nexports < 24) { scpy(vm->exports[vm->nexports].name, name, 24); vm->exports[vm->nexports++].idx = idx; }
            }
        } else if (id == 8) {
            start = ru32(&s);
        } else if (id == 9) {
            u32 n = ru32(&s);
            for (u32 i = 0; i < n && !s.bad; i++) {
                u32 fl = ru32(&s);
                if (fl != 0) { wasm_trap(vm, "unsupported element segment"); break; }
                u32 off = (u32)const_expr(vm, &s), cnt = ru32(&s);
                for (u32 k = 0; k < cnt && !s.bad; k++) {
                    u32 fi = ru32(&s);
                    if ((u64)off + k < vm->ntable) vm->table[off + k] = fi;
                }
            }
        } else if (id == 10) {
            u32 n = ru32(&s);
            if (n != nfdecl) { wasm_trap(vm, "function and code counts differ"); break; }
            coded = 1;
            for (u32 i = 0; i < n; i++) {
                u32 bsz = ru32(&s), bend = s.p + bsz;
                if (s.bad || bsz > s.end - s.p) { wasm_trap(vm, "truncated function"); break; }
                WFunc *f = &vm->funcs[vm->nimports + i];
                u32 groups = ru32(&s);
                for (u32 g = 0; g < groups && !s.bad; g++) { u32 c = ru32(&s); rb(&s); if (c > 50000 || (f->nlocals += c) > 50000) { wasm_trap(vm, "too many local variables"); break; } }
                if (vm->trap[0] || s.p > bend) { wasm_trap(vm, "truncated function"); break; }
                f->body = s.p;
                f->end = bend;
                s.p = bend;
                if (!scan_blocks(vm, f)) break;
            }
        } else if (id == 11) {
            u32 n = ru32(&s);
            for (u32 i = 0; i < n && !s.bad; i++) {
                u32 fl = ru32(&s);
                if (fl == 2) ru32(&s);
                if (fl == 1) { u32 l = ru32(&s); skipn(&s, l); continue; }
                u32 off = (u32)const_expr(vm, &s), l = ru32(&s);
                if (!vm->mem || (u64)off + l > (u64)vm->pages * 65536 || s.bad || l > sec_end - s.p) { wasm_trap(vm, "data segment out of bounds"); break; }
                memcpy(vm->mem + off, wasm + s.p, l);
                s.p += l;
            }
        }
        if (s.bad) wasm_trap(vm, "truncated section");
        r.p = sec_end;
    }
    if (!vm->trap[0] && (r.bad || (nfdecl && !coded))) wasm_trap(vm, "truncated program");
    for (u32 i = 0; i < vm->nfuncs && !vm->trap[0]; i++) if (vm->funcs[i].type >= vm->ntypes) wasm_trap(vm, "bad function type");
    if (!vm->trap[0] && vm->pages && !vm->mem) wasm_trap(vm, "out of memory for the app");
    if (vm->trap[0]) return -1;
    vm->stcap = 1u << 20;   /* 8 MiB of values: big programs recurse deeply */
    vm->st = kmalloc(vm->stcap * 8);
    vm->lcap = 1u << 16;
    vm->lb = kmalloc(vm->lcap * sizeof(WLabel));
    vm->fast = zalloc((vm->nfuncs + 1) * sizeof(void *));
    if (!vm->st || !vm->lb || !vm->fast) { wasm_trap(vm, "out of memory"); return -1; }
    if (start != NONE) {
        char nm[8] = "#start";
        if (vm->nexports < 24) { scpy(vm->exports[vm->nexports].name, nm, 24); vm->exports[vm->nexports++].idx = start; }
        if (wasm_call(vm, nm, 0, 0, 0) == -2) return -1;
    }
    return 0;
}

void wasm_free(Vm *vm) {
    if (vm->fast) for (u32 i = 0; i < vm->nfuncs; i++) if (vm->fast[i]) { kfree(*(void **)((u8 *)vm->fast[i] + 8)); kfree(vm->fast[i]); }
    kfree(vm->fast);
    kfree(vm->ends); kfree(vm->elses); kfree(vm->types); kfree(vm->funcs); kfree(vm->table);
    kfree(vm->globals); kfree(vm->mem); kfree(vm->st); kfree(vm->lb);
    memset(vm, 0, sizeof *vm);
}

u8 *wasm_ptr(Vm *vm, u32 addr, u32 len) {
    if (!vm->mem || (u64)addr + len > (u64)vm->pages * 65536) return 0;
    return vm->mem + addr;
}

/* ---------------------------------------------------------------- execution */
#define PUSH(v) (st[sp++] = (u64)(v))
#define POP() (st[--sp])
#define TOP() (st[sp - 1])
#define TRAP(msg) do { wasm_trap(vm, msg); goto fail; } while (0)
#define BIN32(expr) do { u32 b = (u32)POP(), a = (u32)POP(); PUSH((u32)(expr)); } while (0)
#define BIN64(expr) do { u64 b = POP(), a = POP(); PUSH((u64)(expr)); } while (0)
#define CMP32S(o) do { int b = (int)(u32)POP(), a = (int)(u32)POP(); PUSH(a o b); } while (0)
#define CMP64S(o) do { long long b = (long long)POP(), a = (long long)POP(); PUSH(a o b); } while (0)
#define FBIN(expr) do { float b = F32(POP()), a = F32(POP()); PUSH(BF32(expr)); } while (0)
#define DBIN(expr) do { double b = F64(POP()), a = F64(POP()); PUSH(BF64(expr)); } while (0)
#define FCMP(o) do { float b = F32(POP()), a = F32(POP()); PUSH(a o b); } while (0)
#define DCMP(o) do { double b = F64(POP()), a = F64(POP()); PUSH(a o b); } while (0)


/* Immediates in code: most fit in one LEB128 byte, so that case is read inline (pc stays in a register). */
#define IMMU(v) do { u8 c_ = code[pc]; if (c_ < 0x80) { pc++; v = c_; } else { r.p = pc; v = ru32(&r); pc = r.p; } } while (0)
#define IMMS(v) do { u8 c_ = code[pc]; if (c_ < 0x80) { pc++; v = c_ < 0x40 ? (int)c_ : (int)c_ - 0x80; } else { r.p = pc; v = rs32(&r); pc = r.p; } } while (0)

static int run(Vm *vm, u32 fi);

/* a function of ours. Kept out of do_call, so its room for arguments isn't taken again at every level of the program's own calls */
__attribute__((noinline)) static int host_call(Vm *vm, WFunc *f) {
    WType *t = &vm->types[f->type];
    u64 args[64], ret = 0;
    vm->sp -= t->np;
    for (int i = 0; i < t->np; i++) args[i] = vm->st[vm->sp + i];
    vm->host[f->host].fn(vm, args, &ret);
    if (vm->trap[0]) return -1;
    if (t->nr) vm->st[vm->sp++] = ret;
    return 0;
}
static int do_call(Vm *vm, u32 fi) {
    if (fi >= vm->nfuncs) { wasm_trap(vm, "call to a missing function"); return -1; }
    WFunc *f = &vm->funcs[fi];
    if (f->host >= 0) return host_call(vm, f);
    return run(vm, fi);
}

#if __SIZEOF_POINTER__ == 8 && !defined(WASM_SLOW)
#include "wasmfast.h"
#else
static int run(Vm *vm, u32 fi) {
    WFunc *f = &vm->funcs[fi];
    WType *t = &vm->types[f->type];
    if (++vm->depth > 300) { wasm_trap(vm, "call stack exhausted (recursion too deep)"); return -1; }
    u64 *st = vm->st;
    u32 sp = vm->sp;
    u32 base = sp - t->np;
    if (sp + f->nlocals + 2048 >= vm->stcap || vm->lsp + 1100 >= vm->lcap) { wasm_trap(vm, "value stack overflow"); vm->depth--; return -1; }
    for (u32 i = 0; i < f->nlocals; i++) st[sp++] = 0;
    u32 lbase = vm->lsp;
    vm->lb[vm->lsp++] = (WLabel){f->end, sp, t->nr, 0};
    const u8 *code = vm->code;
    u8 *mem = vm->mem;
    u64 memsz = (u64)vm->pages * 65536;
    u32 pc = f->body;
    Rd r = {code, 0, f->end, 0};
    u32 br_depth;

#ifdef WASM_PROFILE
    extern u64 wasm_prof[];
#endif
    for (;;) {
        if (!--vm->fuel) TRAP("app is not responding (ran too long)");
#ifdef WASM_PROFILE
        wasm_prof[fi]++;
#endif
        u32 at = pc;
        u8 op = code[pc++];
        switch (op) {
        case 0x00: TRAP("unreachable executed");
        case 0x01: break;
        case 0x02: case 0x03: case 0x04: {
            u8 b = code[pc];
            u8 arity = 0;
            if (b == 0x40) pc++;
            else if (b == 0x7F || b == 0x7E || b == 0x7D || b == 0x7C || b == 0x70 || b == 0x6F) { pc++; arity = 1; }
            else { r.p = pc; u32 ti = (u32)rs64(&r); pc = r.p; if (ti < vm->ntypes) { arity = vm->types[ti].nr; if (vm->types[ti].np) TRAP("block parameters are not supported"); } }
            if (op == 0x03) { vm->lb[vm->lsp++] = (WLabel){pc, sp, 0, 1}; break; }
            u32 end = vm->ends[at];
            if (op == 0x02) { vm->lb[vm->lsp++] = (WLabel){end + 1, sp, arity, 0}; break; }
            u32 c = (u32)POP();
            vm->lb[vm->lsp++] = (WLabel){end + 1, sp, arity, 0};
            if (!c) {
                if (vm->elses[at] != NONE) pc = vm->elses[at] + 1;
                else { pc = end + 1; vm->lsp--; }
            }
            if (vm->lsp >= vm->lcap - 4) TRAP("blocks nested too deep");
            break;
        }
        case 0x05: { WLabel *L = &vm->lb[vm->lsp - 1]; pc = L->cont; vm->lsp--; break; }
        case 0x0B:
            if (vm->lsp - 1 == lbase) goto ret;
            vm->lsp--;
            break;
        case 0x0C: IMMU(br_depth); goto branch;
        case 0x0D: IMMU(br_depth); if ((u32)POP()) goto branch; break;
        case 0x0E: {
            r.p = pc;
            u32 n = ru32(&r), idx = (u32)POP(), sel = 0;
            for (u32 i = 0; i <= n; i++) { u32 l = ru32(&r); if (i == idx || i == n) { sel = l; if (i == idx) break; } }
            br_depth = sel;
            goto branch;
        }
        case 0x0F: goto ret;
        case 0x10: {
            u32 callee; IMMU(callee);
            vm->sp = sp;
            if (do_call(vm, callee)) goto fail;
            sp = vm->sp; mem = vm->mem; memsz = (u64)vm->pages * 65536;
            break;
        }
        case 0x11: {
            r.p = pc; u32 ti = ru32(&r); ru32(&r); pc = r.p;
            u32 i = (u32)POP();
            if (i >= vm->ntable || vm->table[i] == NONE) TRAP("call through an empty table slot");
            u32 callee = vm->table[i];
            if (callee >= vm->nfuncs) TRAP("bad table entry");
            WType *a = &vm->types[ti], *b2 = &vm->types[vm->funcs[callee].type];
            if (a->np != b2->np || a->nr != b2->nr || memcmp(a->p, b2->p, a->np) || (a->nr && a->r != b2->r)) TRAP("indirect call signature mismatch");
            vm->sp = sp;
            if (do_call(vm, callee)) goto fail;
            sp = vm->sp; mem = vm->mem; memsz = (u64)vm->pages * 65536;
            break;
        }
        case 0x1A: sp--; break;
        case 0x1C: { r.p = pc; u32 n = ru32(&r); r.p += n; pc = r.p; }   /* fall through */
        case 0x1B: { u32 c = (u32)POP(); u64 b = POP(), a = POP(); PUSH(c ? a : b); break; }
        case 0x20: { u32 x; IMMU(x); PUSH(st[base + x]); } break;
        case 0x21: { u32 x; IMMU(x); st[base + x] = POP(); } break;
        case 0x22: { u32 x; IMMU(x); st[base + x] = TOP(); } break;
        case 0x23: { u32 x; IMMU(x); PUSH(x < vm->nglobals ? vm->globals[x] : 0); } break;
        case 0x24: { u32 x; IMMU(x); u64 v = POP(); if (x < vm->nglobals) vm->globals[x] = v; } break;

        case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: {
            u32 off; IMMU(off); IMMU(off);
            u64 ea = (u64)(u32)POP() + off;
            static const u8 sz[] = {4, 8, 4, 8, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4};
            if (ea + sz[op - 0x28] > memsz) TRAP("memory access out of bounds");
            u8 *p = mem + ea;
            u64 v = 0;
            for (int i = sz[op - 0x28] - 1; i >= 0; i--) v = v << 8 | p[i];
            switch (op) {
            case 0x2C: v = (u32)(int)(signed char)v; break;
            case 0x2E: v = (u32)(int)(short)v; break;
            case 0x30: v = (u64)(long long)(signed char)v; break;
            case 0x32: v = (u64)(long long)(short)v; break;
            case 0x34: v = (u64)(long long)(int)(u32)v; break;
            }
            PUSH(v);
            break;
        }
        case 0x36: case 0x37: case 0x38: case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D: case 0x3E: {
            u32 off; IMMU(off); IMMU(off);
            u64 v = POP();
            u64 ea = (u64)(u32)POP() + off;
            static const u8 sz[] = {4, 8, 4, 8, 1, 2, 1, 2, 4};
            u8 n = sz[op - 0x36];
            if (ea + n > memsz) TRAP("memory access out of bounds");
            u8 *p = mem + ea;
            for (int i = 0; i < n; i++, v >>= 8) p[i] = (u8)v;
            break;
        }
        case 0x3F: pc++; PUSH(vm->pages); break;
        case 0x40: {
            pc++;
            u32 n = (u32)POP(), old = vm->pages;
            if ((u64)old + n > vm->maxpages) { PUSH(0xFFFFFFFFu); break; }
            if (n) {
                if (wasm_grow(vm, n) < 0) { PUSH(0xFFFFFFFFu); break; }
                mem = vm->mem;
                memsz = (u64)vm->pages * 65536;
            }
            PUSH(old);
            break;
        }
        case 0x41: { int v; IMMS(v); PUSH((u32)v); } break;
        case 0x42: r.p = pc; PUSH((u64)rs64(&r)); pc = r.p; break;
        case 0x43: PUSH((u32)code[pc] | (u32)code[pc + 1] << 8 | (u32)code[pc + 2] << 16 | (u32)code[pc + 3] << 24); pc += 4; break;
        case 0x44: { u64 v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | code[pc + i]; pc += 8; PUSH(v); break; }

        case 0x45: TOP() = (u32)TOP() == 0; break;
        case 0x46: BIN32(a == b); break;
        case 0x47: BIN32(a != b); break;
        case 0x48: CMP32S(<); break;
        case 0x49: BIN32(a < b); break;
        case 0x4A: CMP32S(>); break;
        case 0x4B: BIN32(a > b); break;
        case 0x4C: CMP32S(<=); break;
        case 0x4D: BIN32(a <= b); break;
        case 0x4E: CMP32S(>=); break;
        case 0x4F: BIN32(a >= b); break;
        case 0x50: TOP() = TOP() == 0; break;
        case 0x51: BIN64(a == b); break;
        case 0x52: BIN64(a != b); break;
        case 0x53: CMP64S(<); break;
        case 0x54: BIN64(a < b); break;
        case 0x55: CMP64S(>); break;
        case 0x56: BIN64(a > b); break;
        case 0x57: CMP64S(<=); break;
        case 0x58: BIN64(a <= b); break;
        case 0x59: CMP64S(>=); break;
        case 0x5A: BIN64(a >= b); break;
        case 0x5B: FCMP(==); break;
        case 0x5C: FCMP(!=); break;
        case 0x5D: FCMP(<); break;
        case 0x5E: FCMP(>); break;
        case 0x5F: FCMP(<=); break;
        case 0x60: FCMP(>=); break;
        case 0x61: DCMP(==); break;
        case 0x62: DCMP(!=); break;
        case 0x63: DCMP(<); break;
        case 0x64: DCMP(>); break;
        case 0x65: DCMP(<=); break;
        case 0x66: DCMP(>=); break;

        case 0x67: TOP() = (u32)clz32((u32)TOP()); break;
        case 0x68: TOP() = (u32)ctz32((u32)TOP()); break;
        case 0x69: TOP() = (u32)pop32((u32)TOP()); break;
        case 0x6A: BIN32(a + b); break;
        case 0x6B: BIN32(a - b); break;
        case 0x6C: BIN32(a * b); break;
        case 0x6D: { int b = (int)(u32)POP(), a = (int)(u32)POP(); if (!b) TRAP("integer divide by zero"); if (a == (int)0x80000000 && b == -1) TRAP("integer overflow"); PUSH((u32)(a / b)); break; }
        case 0x6E: { u32 b = (u32)POP(), a = (u32)POP(); if (!b) TRAP("integer divide by zero"); PUSH(a / b); break; }
        case 0x6F: { int b = (int)(u32)POP(), a = (int)(u32)POP(); if (!b) TRAP("integer divide by zero"); PUSH((u32)(b == -1 ? 0 : a % b)); break; }
        case 0x70: { u32 b = (u32)POP(), a = (u32)POP(); if (!b) TRAP("integer divide by zero"); PUSH(a % b); break; }
        case 0x71: BIN32(a & b); break;
        case 0x72: BIN32(a | b); break;
        case 0x73: BIN32(a ^ b); break;
        case 0x74: BIN32(a << (b & 31)); break;
        case 0x75: BIN32((u32)((int)a >> (b & 31))); break;
        case 0x76: BIN32(a >> (b & 31)); break;
        case 0x77: BIN32((a << (b & 31)) | (a >> ((32 - (b & 31)) & 31))); break;
        case 0x78: BIN32((a >> (b & 31)) | (a << ((32 - (b & 31)) & 31))); break;
        case 0x79: TOP() = (u64)clz64(TOP()); break;
        case 0x7A: TOP() = (u64)ctz64(TOP()); break;
        case 0x7B: TOP() = (u64)pop64(TOP()); break;
        case 0x7C: BIN64(a + b); break;
        case 0x7D: BIN64(a - b); break;
        case 0x7E: BIN64(a * b); break;
        case 0x7F: { long long b = (long long)POP(), a = (long long)POP(); if (!b) TRAP("integer divide by zero"); if (a == (long long)0x8000000000000000ull && b == -1) TRAP("integer overflow"); PUSH((u64)(a / b)); break; }
        case 0x80: { u64 b = POP(), a = POP(); if (!b) TRAP("integer divide by zero"); PUSH(a / b); break; }
        case 0x81: { long long b = (long long)POP(), a = (long long)POP(); if (!b) TRAP("integer divide by zero"); PUSH((u64)(b == -1 ? 0 : a % b)); break; }
        case 0x82: { u64 b = POP(), a = POP(); if (!b) TRAP("integer divide by zero"); PUSH(a % b); break; }
        case 0x83: BIN64(a & b); break;
        case 0x84: BIN64(a | b); break;
        case 0x85: BIN64(a ^ b); break;
        case 0x86: BIN64(a << (b & 63)); break;
        case 0x87: BIN64((u64)((long long)a >> (b & 63))); break;
        case 0x88: BIN64(a >> (b & 63)); break;
        case 0x89: BIN64((a << (b & 63)) | (a >> ((64 - (b & 63)) & 63))); break;
        case 0x8A: BIN64((a >> (b & 63)) | (a << ((64 - (b & 63)) & 63))); break;

        case 0x8B: TOP() = (u32)TOP() & 0x7FFFFFFFu; break;
        case 0x8C: TOP() = (u32)TOP() ^ 0x80000000u; break;
        case 0x8D: TOP() = BF32((float)dceil(F32(TOP()))); break;
        case 0x8E: TOP() = BF32((float)dfloor(F32(TOP()))); break;
        case 0x8F: TOP() = BF32((float)dtrunc(F32(TOP()))); break;
        case 0x90: TOP() = BF32((float)dnearest(F32(TOP()))); break;
        case 0x91: TOP() = BF32(__builtin_sqrtf(F32(TOP()))); break;
        case 0x92: FBIN(a + b); break;
        case 0x93: FBIN(a - b); break;
        case 0x94: FBIN(a * b); break;
        case 0x95: FBIN(a / b); break;
        case 0x96: FBIN((float)dmin(a, b)); break;
        case 0x97: FBIN((float)dmax(a, b)); break;
        case 0x98: { u32 b = (u32)POP(), a = (u32)POP(); PUSH((a & 0x7FFFFFFFu) | (b & 0x80000000u)); break; }
        case 0x99: TOP() &= 0x7FFFFFFFFFFFFFFFull; break;
        case 0x9A: TOP() ^= 0x8000000000000000ull; break;
        case 0x9B: TOP() = BF64(dceil(F64(TOP()))); break;
        case 0x9C: TOP() = BF64(dfloor(F64(TOP()))); break;
        case 0x9D: TOP() = BF64(dtrunc(F64(TOP()))); break;
        case 0x9E: TOP() = BF64(dnearest(F64(TOP()))); break;
        case 0x9F: TOP() = BF64(__builtin_sqrt(F64(TOP()))); break;
        case 0xA0: DBIN(a + b); break;
        case 0xA1: DBIN(a - b); break;
        case 0xA2: DBIN(a * b); break;
        case 0xA3: DBIN(a / b); break;
        case 0xA4: DBIN(dmin(a, b)); break;
        case 0xA5: DBIN(dmax(a, b)); break;
        case 0xA6: { u64 b = POP(), a = POP(); PUSH((a & 0x7FFFFFFFFFFFFFFFull) | (b & 0x8000000000000000ull)); break; }

        case 0xA7: TOP() = (u32)TOP(); break;
        case 0xA8: case 0xA9: case 0xAA: case 0xAB: case 0xAE: case 0xAF: case 0xB0: case 0xB1: {
            double x = (op == 0xA8 || op == 0xA9 || op == 0xAE || op == 0xAF) ? F32(POP()) : F64(POP());
            if (x != x) TRAP("invalid conversion to integer");
            double tx = dtrunc(x);
            switch (op) {
            case 0xA8: case 0xAA: if (tx < -2147483648.0 || tx > 2147483647.0) TRAP("integer overflow"); PUSH((u32)(int)tx); break;
            case 0xA9: case 0xAB: if (tx < 0 || tx > 4294967295.0) TRAP("integer overflow"); PUSH((u32)tx); break;
            case 0xAE: case 0xB0: if (tx < -9223372036854775808.0 || tx >= 9223372036854775808.0) TRAP("integer overflow"); PUSH((u64)(long long)tx); break;
            default: if (tx < 0 || tx >= 18446744073709551616.0) TRAP("integer overflow"); PUSH((u64)tx); break;
            }
            break;
        }
        case 0xAC: TOP() = (u64)(long long)(int)(u32)TOP(); break;
        case 0xAD: TOP() = (u32)TOP(); break;
        case 0xB2: TOP() = BF32((float)(int)(u32)TOP()); break;
        case 0xB3: TOP() = BF32((float)(u32)TOP()); break;
        case 0xB4: TOP() = BF32((float)(long long)TOP()); break;
        case 0xB5: TOP() = BF32((float)TOP()); break;
        case 0xB6: TOP() = BF32((float)F64(TOP())); break;
        case 0xB7: TOP() = BF64((double)(int)(u32)TOP()); break;
        case 0xB8: TOP() = BF64((double)(u32)TOP()); break;
        case 0xB9: TOP() = BF64((double)(long long)TOP()); break;
        case 0xBA: TOP() = BF64((double)TOP()); break;
        case 0xBB: TOP() = BF64((double)F32(TOP())); break;
        case 0xBC: case 0xBE: TOP() = (u32)TOP(); break;
        case 0xBD: case 0xBF: break;
        case 0xC0: TOP() = (u32)(int)(signed char)TOP(); break;
        case 0xC1: TOP() = (u32)(int)(short)TOP(); break;
        case 0xC2: TOP() = (u64)(long long)(signed char)TOP(); break;
        case 0xC3: TOP() = (u64)(long long)(short)TOP(); break;
        case 0xC4: TOP() = (u64)(long long)(int)(u32)TOP(); break;
        case 0xFC: {
            r.p = pc; u32 sub = ru32(&r); pc = r.p;
            if (sub <= 7) {                       /* saturating float -> int */
                double x = (sub == 0 || sub == 1 || sub == 4 || sub == 5) ? F32(POP()) : F64(POP());
                double tx = x != x ? 0 : dtrunc(x);
                switch (sub) {
                case 0: case 2: PUSH((u32)(int)(tx < -2147483648.0 ? -2147483648.0 : tx > 2147483647.0 ? 2147483647.0 : tx)); break;
                case 1: case 3: PUSH((u32)(tx < 0 ? 0 : tx > 4294967295.0 ? 4294967295.0 : tx)); break;
                case 4: case 6: PUSH((u64)(tx < -9223372036854775808.0 ? (long long)0x8000000000000000ull : tx >= 9223372036854775808.0 ? 0x7FFFFFFFFFFFFFFFll : (long long)tx)); break;
                default: PUSH(tx < 0 ? 0 : tx >= 18446744073709551616.0 ? ~0ull : (u64)tx); break;
                }
            } else if (sub == 10) {
                pc += 2;
                u32 n = (u32)POP(), s2 = (u32)POP(), d = (u32)POP();
                if ((u64)s2 + n > memsz || (u64)d + n > memsz) TRAP("memory.copy out of bounds");
                memmove(mem + d, mem + s2, n);
            } else if (sub == 11) {
                pc += 1;
                u32 n = (u32)POP(), v = (u32)POP(), d = (u32)POP();
                if ((u64)d + n > memsz) TRAP("memory.fill out of bounds");
                memset(mem + d, (int)v, n);
            } else TRAP("unsupported 0xFC instruction");
            break;
        }
        default: {
            char b[48];
            fmt(b, sizeof b, "bad instruction 0x%x", op);
            TRAP(b);
        }
        }
        continue;

    branch: {
            u32 li = vm->lsp - 1 - br_depth;
            if (li == lbase) goto ret;
            WLabel *L = &vm->lb[li];
            u32 ar = L->arity;
            for (u32 i = 0; i < ar; i++) st[L->sp + i] = st[sp - ar + i];
            sp = L->sp + ar;
            pc = L->cont;
            vm->lsp = L->loop ? li + 1 : li;
            continue;
        }
    ret: {
            for (u32 i = 0; i < t->nr; i++) st[base + i] = st[sp - t->nr + i];
            vm->sp = base + t->nr;
            vm->lsp = lbase;
            vm->depth--;
            return 0;
        }
    }
fail:
    vm->sp = base;
    vm->lsp = lbase;
    vm->depth--;
    return -1;
}

#endif

/* Programs run on a stack of their own: the one the firmware gives us (often 128 KB) is too small for 300 calls inside each other and
 * a shader on top. */
#define BIGSTACK (2u << 20)
static u8 *bigst; static int onbig;
static void on_stack(void (*fn)(void *), void *arg, void *top) {
#if defined(__x86_64__) && !defined(__APPLE__)
    __asm__ volatile("movq %%rsp, %%rbx\n\tmovq %[t], %%rsp\n\tsubq $32, %%rsp\n\tcallq *%[f]\n\tmovq %%rbx, %%rsp" : "+c"(arg) : [f] "r"(fn), [t] "r"(top)
                     : "rax", "rbx", "rdx", "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "memory", "cc");
#elif defined(__aarch64__) && !defined(__APPLE__)
    register void *x0 __asm__("x0") = arg; register void *x9 __asm__("x9") = (void *)fn; register void *x10 __asm__("x10") = top;
    __asm__ volatile("mov x19, sp\n\tmov sp, x10\n\tblr x9\n\tmov sp, x19" : "+r"(x0), "+r"(x9), "+r"(x10) :
                     : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x19", "x30", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7",
                       "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31", "memory", "cc");
#else
    (void)top; fn(arg);
#endif
}
typedef struct { Vm *vm; const char *name; const u64 *args; int nargs, r; u64 *ret; } Call;
static int wasm_call_(Vm *vm, const char *name, const u64 *args, int nargs, u64 *ret);
static void callit(void *p) { Call *c = p; c->r = wasm_call_(c->vm, c->name, c->args, c->nargs, c->ret); }
int wasm_call(Vm *vm, const char *name, const u64 *args, int nargs, u64 *ret) {
    Call c = {vm, name, args, nargs, -2, ret};
    if (!bigst) bigst = kmalloc(BIGSTACK);
    if (onbig || !bigst) callit(&c); else { onbig = 1; on_stack(callit, &c, (void *)(((uptr)bigst + BIGSTACK) & ~(uptr)63)); onbig = 0; }
    return c.r;
}
static int wasm_call_(Vm *vm, const char *name, const u64 *args, int nargs, u64 *ret) {
    for (int i = 0; i < vm->nexports; i++) {
        if (scmp(vm->exports[i].name, name)) continue;
        u32 fi = vm->exports[i].idx;
        if (fi >= vm->nfuncs) return -1;
        WType *t = &vm->types[vm->funcs[fi].type];
        if (nargs != t->np) { wasm_trap(vm, "export called with the wrong number of arguments"); return -2; }
        vm->sp = 0; vm->lsp = 0; vm->depth = 0;
        vm->fuel = vm->budget ? vm->budget : FUEL;
        for (int k = 0; k < nargs; k++) vm->st[vm->sp++] = args[k];
        if (do_call(vm, fi)) return -2;
        if (ret) *ret = t->nr ? vm->st[vm->sp - 1] : 0;
        return 0;
    }
    return -1;
}

/* Grow an app's memory by n pages from outside (the OS handing it data, as memory.grow would).
 * Returns the old size in pages, or -1. */
int wasm_grow(Vm *vm, u32 n) {
    u32 old = vm->pages;
    if ((u64)old + n > vm->maxpages) return -1;
    if (old + n > vm->room) {                                                /* moving for every page would leave nothing but holes in Tandem's memory: take a good piece more */
        u32 want = old + n + (old + n) / 2 + 16; u8 *nm;
        if (want > vm->maxpages) want = vm->maxpages;
        if (!(nm = kmalloc(want * 65536))) { want = old + n; nm = kmalloc(want * 65536); }
        if (!nm) return -1;
        if (vm->mem) memcpy(nm, vm->mem, (size_t)old * 65536);
        kfree(vm->mem);
        vm->mem = nm; vm->room = want;
    }
    memset(vm->mem + (size_t)old * 65536, 0, (size_t)n * 65536);
    vm->pages = old + n;
    return (int)old;
}
