/* Tandem OS - the fast WebAssembly engine (64-bit computers). Part of wasm.c.
 *
 * WebAssembly is a stack machine: "take a, take b, add, put it in c" is four instructions to look up and carry out.
 * Here every function is translated once, the first time it is called, into instructions that name their places
 * directly ("c = a + b"), because the height of the stack at every point is known beforehand. Numbers and local
 * variables go straight into the instruction that uses them, and a comparison melts into the jump after it.
 *
 * The translation also checks the program: every place an instruction names lies inside the function's own frame,
 * and every jump goes to a real label. A program that doesn't add up is refused, not run. */

typedef struct { u16 op, d, a, b; union { u64 v; struct { u32 x, y; }; }; } XI;    /* y: where a jump goes */
typedef struct { u32 frame, nloc; XI *code; } XFn;

#define DBL(f) ((double)(f))
/* name, wasm opcode, result of a and b */
#define X_B32(X) X(add,0x6A,a+b) X(sub,0x6B,a-b) X(mul,0x6C,a*b) X(and,0x71,a&b) X(or,0x72,a|b) X(xor,0x73,a^b) X(shl,0x74,a<<(b&31)) \
    X(sar,0x75,(u32)((int)a>>(b&31))) X(shr,0x76,a>>(b&31)) X(rol,0x77,(a<<(b&31))|(a>>((32-(b&31))&31))) X(ror,0x78,(a>>(b&31))|(a<<((32-(b&31))&31)))
#define X_C32(X) X(eq,0x46,a==b) X(ne,0x47,a!=b) X(lts,0x48,(int)a<(int)b) X(ltu,0x49,a<b) X(gts,0x4A,(int)a>(int)b) X(gtu,0x4B,a>b) \
    X(les,0x4C,(int)a<=(int)b) X(leu,0x4D,a<=b) X(ges,0x4E,(int)a>=(int)b) X(geu,0x4F,a>=b)
#define X_B64(X) X(qeq,0x51,a==b) X(qne,0x52,a!=b) X(qlts,0x53,(long long)a<(long long)b) X(qltu,0x54,a<b) X(qgts,0x55,(long long)a>(long long)b) X(qgtu,0x56,a>b) \
    X(qles,0x57,(long long)a<=(long long)b) X(qleu,0x58,a<=b) X(qges,0x59,(long long)a>=(long long)b) X(qgeu,0x5A,a>=b) \
    X(qadd,0x7C,a+b) X(qsub,0x7D,a-b) X(qmul,0x7E,a*b) X(qand,0x83,a&b) X(qor,0x84,a|b) X(qxor,0x85,a^b) X(qshl,0x86,a<<(b&63)) \
    X(qsar,0x87,(u64)((long long)a>>(b&63))) X(qshr,0x88,a>>(b&63)) X(qrol,0x89,(a<<(b&63))|(a>>((64-(b&63))&63))) X(qror,0x8A,(a>>(b&63))|(a<<((64-(b&63))&63)))
#define X_FF(X) X(feq,0x5B,a==b) X(fne,0x5C,a!=b) X(flt,0x5D,a<b) X(fgt,0x5E,a>b) X(fle,0x5F,a<=b) X(fge,0x60,a>=b) \
    X(fadd,0x92,BF32(a+b)) X(fsub,0x93,BF32(a-b)) X(fmul,0x94,BF32(a*b)) X(fdiv,0x95,BF32(a/b)) X(fmin,0x96,BF32((float)dmin(a,b))) X(fmax,0x97,BF32((float)dmax(a,b)))
#define X_DD(X) X(deq,0x61,a==b) X(dne,0x62,a!=b) X(dlt,0x63,a<b) X(dgt,0x64,a>b) X(dle,0x65,a<=b) X(dge,0x66,a>=b) \
    X(dadd,0xA0,BF64(a+b)) X(dsub,0xA1,BF64(a-b)) X(dmul,0xA2,BF64(a*b)) X(ddiv,0xA3,BF64(a/b)) X(dmin,0xA4,BF64(dmin(a,b))) X(dmax,0xA5,BF64(dmax(a,b)))
/* one value v (all 64 bits) */
#define X_U(X) X(eqz,0x45,(u32)v==0) X(qeqz,0x50,v==0) X(clz,0x67,(u32)clz32((u32)v)) X(ctz,0x68,(u32)ctz32((u32)v)) X(pop,0x69,(u32)pop32((u32)v)) \
    X(qclz,0x79,(u64)clz64(v)) X(qctz,0x7A,(u64)ctz64(v)) X(qpop,0x7B,(u64)pop64(v)) X(fabs,0x8B,(u32)v&0x7FFFFFFFu) X(fneg,0x8C,(u32)v^0x80000000u) \
    X(fceil,0x8D,BF32((float)dceil(F32(v)))) X(ffloor,0x8E,BF32((float)dfloor(F32(v)))) X(ftrunc,0x8F,BF32((float)dtrunc(F32(v)))) X(fnear,0x90,BF32((float)dnearest(F32(v)))) \
    X(fsqrt,0x91,BF32(__builtin_sqrtf(F32(v)))) X(dabs,0x99,v&0x7FFFFFFFFFFFFFFFull) X(dneg,0x9A,v^0x8000000000000000ull) X(dceil,0x9B,BF64(dceil(F64(v)))) \
    X(dfloor,0x9C,BF64(dfloor(F64(v)))) X(dtrunc,0x9D,BF64(dtrunc(F64(v)))) X(dnear,0x9E,BF64(dnearest(F64(v)))) X(dsqrt,0x9F,BF64(__builtin_sqrt(F64(v)))) \
    X(wrap,0xA7,(u32)v) X(exts,0xAC,(u64)(long long)(int)(u32)v) X(extu,0xAD,(u32)v) X(fi,0xB2,BF32((float)(int)(u32)v)) X(fu,0xB3,BF32((float)(u32)v)) \
    X(fq,0xB4,BF32((float)(long long)v)) X(fqu,0xB5,BF32((float)v)) X(fd,0xB6,BF32((float)F64(v))) X(di,0xB7,BF64((double)(int)(u32)v)) X(du,0xB8,BF64((double)(u32)v)) \
    X(dq,0xB9,BF64((double)(long long)v)) X(dqu,0xBA,BF64((double)v)) X(df,0xBB,BF64((double)F32(v))) X(re1,0xBC,(u32)v) X(re2,0xBD,v) X(re3,0xBE,(u32)v) X(re4,0xBF,v) \
    X(s8,0xC0,(u32)(int)(signed char)v) X(s16,0xC1,(u32)(int)(short)v) X(q8,0xC2,(u64)(long long)(signed char)v) X(q16,0xC3,(u64)(long long)(short)v) X(q32,0xC4,(u64)(long long)(int)(u32)v)
#define X_LD(X) X(l32,0x28,u32,(u64)t) X(l64,0x29,u64,t) X(lf,0x2A,u32,(u64)t) X(ld,0x2B,u64,t) X(l8s,0x2C,signed char,(u32)(int)t) X(l8u,0x2D,u8,t) X(l16s,0x2E,short,(u32)(int)t) X(l16u,0x2F,u16,t) \
    X(q8s,0x30,signed char,(u64)(long long)t) X(q8u,0x31,u8,t) X(q16s,0x32,short,(u64)(long long)t) X(q16u,0x33,u16,t) X(q32s,0x34,int,(u64)(long long)t) X(q32u,0x35,u32,t)
#define X_ST(X) X(s32,0x36,u32) X(s64,0x37,u64) X(sf,0x38,u32) X(sd,0x39,u64) X(s8_,0x3A,u8) X(s16_,0x3B,u16) X(t8,0x3C,u8) X(t16,0x3D,u16) X(t32,0x3E,u32)
#define X_REST(X) X(mov) X(cst) X(jmp) X(jmov) X(jz) X(jnz) X(fuel) X(brt) X(call) X(calli) X(ret) X(trap) X(sel) X(gget) X(gset) X(size) X(grow) X(copy) X(fillm) X(satf) X(cvt) X(div) X(csf) X(csd)

enum {
    X_NONE,
#define X(n, c, e) R_##n, I_##n,
    X_B32(X) X_C32(X) X_B64(X) X_FF(X) X_DD(X)
#undef X
#define X(n, c, e) JR_##n, JI_##n,
    X_C32(X)
#undef X
#define X(n, c, ...) U_##n,
    X_U(X) X_LD(X) X_ST(X)
#undef X
#define X(n) O_##n,
    X_REST(X)
#undef X
    X_COUNT
};
static const u16 x_bin[256] = {
#define X(n, c, e) [c] = R_##n,
    X_B32(X) X_C32(X) X_B64(X) X_FF(X) X_DD(X)
#undef X
};
static const u16 x_one[256] = {
#define X(n, c, ...) [c] = U_##n,
    X_U(X) X_LD(X) X_ST(X)
#undef X
};

/* ---------------------------------------------------------------- translating */
enum { E_SLOT, E_LOCAL, E_CONST };
typedef struct { u8 k; u32 x; u64 v; } XEnt;              /* a value on the stack: in its own place, in a local variable, or a plain number */
typedef struct { u8 op, arity; u32 h, loop, fix, other; } XCtl;
#define X_MAXH 4096
#define X_MAXC 512
typedef struct {
    Vm *vm; XI *c; u32 n, cap, nloc, maxh, h; int last, bad;
    XEnt e[X_MAXH]; XCtl ctl[X_MAXC]; int nc;
} XC;

static u32 x_emit(XC *t, u16 op, u32 d, u32 a, u32 b, u64 v) {
    if (t->n == t->cap) {
        u32 cap = t->cap ? t->cap * 2 : 64; XI *c = cap > (1u << 25) ? 0 : kmalloc(cap * sizeof(XI));
        if (!c) { t->bad = 1; t->n = 0; if (!t->cap) return 0; }
        else { for (u32 i = 0; i < t->n; i++) c[i] = t->c[i]; kfree(t->c); t->c = c; t->cap = cap; }
    }
    t->c[t->n] = (XI){op, (u16)d, (u16)a, (u16)b, {v}}; t->last = -1;
    return t->n++;
}
static u32 x_slot(XC *t, u32 pos) { return t->nloc + pos; }
static void x_push(XC *t, u8 k, u32 x, u64 v) {
    if (t->h >= X_MAXH) { t->bad = 1; return; }
    t->e[t->h++] = (XEnt){k, x, v}; if (t->h > t->maxh) t->maxh = t->h;
}
/* an instruction that puts its result on top of the stack */
static void x_res(XC *t, u16 op, u32 a, u32 b, u64 v) { u32 i = x_emit(t, op, x_slot(t, t->h), a, b, v); x_push(t, E_SLOT, 0, 0); t->last = (int)i; }
static void x_own(XC *t, u32 pos) {                       /* the value at this height goes to its own place */
    XEnt *e = &t->e[pos];
    if (e->k == E_LOCAL) x_emit(t, O_mov, x_slot(t, pos), e->x, 0, 0); else if (e->k == E_CONST) x_emit(t, O_cst, x_slot(t, pos), 0, 0, e->v);
    e->k = E_SLOT;
}
static u32 x_src(XC *t, u32 pos) { if (t->e[pos].k == E_LOCAL) return t->e[pos].x; if (t->e[pos].k == E_CONST) x_own(t, pos); return x_slot(t, pos); }
static int x_need(XC *t, u32 n) { u32 base = t->nc ? t->ctl[t->nc - 1].h : 0; if (t->h < base + n) { t->bad = 1; return 0; } return 1; }
static void x_flush(XC *t) { for (u32 i = 0; i < t->h; i++) if (t->e[i].k != E_SLOT) x_own(t, i); }
static void x_setlocal(XC *t, u32 x, int tee) {
    if (!x_need(t, 1)) return;
    XEnt e = t->e[--t->h]; u32 pos = t->h; int moved = 0;
    for (u32 i = 0; i < t->h; i++) if (t->e[i].k == E_LOCAL && t->e[i].x == x) { x_own(t, i); moved = 1; }
    if (e.k == E_CONST) x_emit(t, O_cst, x, 0, 0, e.v);
    else if (e.k == E_LOCAL) { if (e.x != x) x_emit(t, O_mov, x, e.x, 0, 0); }
    else if (!moved && t->last >= 0 && t->last == (int)t->n - 1 && t->c[t->last].d == x_slot(t, pos)) t->c[t->last].d = (u16)x;     /* put it there straight away */
    else x_emit(t, O_mov, x, x_slot(t, pos), 0, 0);
    t->last = -1;
    if (tee) { if (e.k == E_CONST) x_push(t, E_CONST, 0, e.v); else x_push(t, E_LOCAL, x, 0); }
}
static u32 x_not(u32 op) {                                /* the opposite jump */
    switch (op) {
#define P(p, q) case JR_##p: return JR_##q; case JI_##p: return JI_##q; case JR_##q: return JR_##p; case JI_##q: return JI_##p;
    P(eq, ne) P(lts, ges) P(ltu, geu) P(gts, les) P(gtu, leu)
#undef P
    case O_jz: return O_jnz; case O_jnz: return O_jz;
    }
    return 0;
}
/* a jump that depends on the top of the stack: taken if it is (yes) or isn't (!yes) zero-free. Returns where it is. */
static u32 x_cond(XC *t, int yes) {
    u32 pos = --t->h; XEnt e = t->e[pos];
    if (e.k == E_SLOT && t->last >= 0 && t->last == (int)t->n - 1 && t->c[t->last].d == x_slot(t, pos)) {
        XI *i = &t->c[t->last]; u32 op = 0;
        switch (i->op) {
#define X(n, c, e) case R_##n: op = JR_##n; break; case I_##n: op = JI_##n; break;
        X_C32(X)
#undef X
        case U_eqz: op = O_jz; break;
        }
        if (op) { i->op = (u16)(yes ? op : x_not(op)); i->y = NONE; t->last = -1; return t->n - 1; }
    }
    t->h = pos + 1; u32 a = x_src(t, pos); t->h = pos;
    return x_emit(t, yes ? O_jnz : O_jz, 0, a, 0, (u64)NONE << 32);
}
static void x_to(XC *t, u32 at, XCtl *c) {                /* the jump at `at` goes to this block's label */
    if (t->bad) return;
    if (c->op == 0x03) t->c[at].y = c->loop; else { t->c[at].y = c->fix; c->fix = at; }
}
static void x_patch(XC *t, u32 at) { while (at != NONE && !t->bad) { u32 nx = t->c[at].y; t->c[at].y = t->n; at = nx; } t->last = -1; }
static void x_jump(XC *t, XCtl *c) {
    int ar = c->op == 0x03 ? 0 : c->arity;
    if (ar && !x_need(t, 1)) return;
    if (ar) { u32 a = x_src(t, t->h - 1), d = x_slot(t, c->h); x_to(t, x_emit(t, a == d ? O_jmp : O_jmov, d, a, 0, (u64)NONE << 32), c); }
    else x_to(t, x_emit(t, O_jmp, 0, 0, 0, (u64)NONE << 32), c);
}

static XFn *x_translate(Vm *vm, u32 fi) {
    WFunc *f = &vm->funcs[fi]; WType *ft = &vm->types[f->type];
    XC *t = kmalloc(sizeof(XC)); XFn *fn = kmalloc(sizeof(XFn)); u32 *brt = 0;
    if (!t || !fn) { kfree(t); kfree(fn); wasm_trap(vm, "out of memory"); return 0; }
    t->vm = vm; t->c = 0; t->n = t->cap = t->maxh = t->h = 0; t->last = -1; t->bad = 0; t->nc = 0; t->nloc = ft->np + f->nlocals;
    const char *why = "this program is broken (it doesn't add up)";
    if (f->nlocals > 50000 || t->nloc > 50000 || ft->nr > 1) { why = "function too big"; goto refuse; }
    Rd r = {vm->code, f->body, f->end, 0}; u32 skip = 0; int dead = 0, done = 0;
    t->ctl[t->nc++] = (XCtl){0x02, ft->nr, 0, 0, NONE, NONE};
    { u32 cost = (f->end - f->body) / 8; x_emit(t, O_fuel, 0, 0, 0, cost < 4 ? 4 : cost); }
    while (!done) {
        if (r.p >= r.end || r.bad || t->bad) goto refuse;
        u32 at = r.p; u8 op = rb(&r);
        if (dead) {                                       /* after a jump: nothing runs until this block ends */
            if (op >= 0x02 && op <= 0x04) skip++;
            else if (skip && op == 0x0B) { skip--; continue; }
            else if (!skip && (op == 0x05 || op == 0x0B)) goto live;
            if (!skip_imm(&r, op)) goto refuse;
            continue;
        }
    live:
        switch (op) {
        case 0x00: x_emit(t, O_trap, 0, 0, 0, 0); dead = 1; break;
        case 0x01: break;
        case 0x02: case 0x03: case 0x04: {
            if (r.p >= r.end) goto refuse;
            u8 b = vm->code[r.p]; u8 ar = 0;
            if (b == 0x40) r.p++;
            else if (b == 0x7F || b == 0x7E || b == 0x7D || b == 0x7C || b == 0x70 || b == 0x6F) { r.p++; ar = 1; }
            else { u32 ti = (u32)rs64(&r); if (ti >= vm->ntypes || vm->types[ti].np || vm->types[ti].nr > 1) { why = "block parameters are not supported"; goto refuse; } ar = vm->types[ti].nr; }
            if (t->nc >= X_MAXC) { why = "blocks nested too deep"; goto refuse; }
            u32 other = NONE;
            if (op == 0x04) {
                if (!x_need(t, 1)) goto refuse;
                for (u32 i = 0; i + 1 < t->h; i++) if (t->e[i].k != E_SLOT) x_own(t, i);
                other = x_cond(t, 0);
            } else x_flush(t);
            t->ctl[t->nc++] = (XCtl){op, ar, t->h, t->n, NONE, other};
            t->last = -1;
            if (op == 0x03) { u32 end = vm->ends[at], cost = end > at ? (end - at) / 8 : 0; x_emit(t, O_fuel, 0, 0, 0, cost < 2 ? 2 : cost); }
            break;
        }
        case 0x05: case 0x0B: {
            XCtl *c = &t->ctl[t->nc - 1];
            if (op == 0x05 && c->op != 0x04) goto refuse;
            if (!dead) {
                if (t->h != c->h + c->arity) goto refuse;
                if (c->arity) x_own(t, t->h - 1);
                if (op == 0x05) x_to(t, x_emit(t, O_jmp, 0, 0, 0, (u64)NONE << 32), c);
            }
            dead = 0; t->h = c->h; t->last = -1;
            if (op == 0x05) { x_patch(t, c->other); c->other = NONE; c->op = 0x05; break; }
            if (c->op == 0x04) { if (c->arity) goto refuse; x_patch(t, c->other); }
            x_patch(t, c->fix);
            t->nc--;
            if (c->arity) x_push(t, E_SLOT, 0, 0);
            if (!t->nc) { x_emit(t, O_ret, 0, x_slot(t, 0), ft->nr, 0); done = 1; }
            break;
        }
        case 0x0C: case 0x0D: {
            u32 l = ru32(&r); if (l >= (u32)t->nc) goto refuse;
            XCtl *c = &t->ctl[t->nc - 1 - l];
            if (op == 0x0C) { x_jump(t, c); dead = 1; break; }
            int ar = c->op == 0x03 ? 0 : c->arity;
            if (!x_need(t, 1 + ar)) goto refuse;
            if (!ar) { x_to(t, x_cond(t, 1), c); break; }
            if (t->e[t->h - 2].k == E_CONST) x_own(t, t->h - 2);
            { u32 over = x_cond(t, 0); x_jump(t, c); if (!t->bad) t->c[over].y = t->n; t->last = -1; }
            break;
        }
        case 0x0E: {
            u32 n = ru32(&r); if (n > 100000 || !x_need(t, 1)) goto refuse;
            u32 idx = x_src(t, t->h - 1); t->h--;
            /* a value that goes along has to be somewhere before the choice is made */
            if (t->h > t->ctl[t->nc - 1].h && t->e[t->h - 1].k == E_CONST) x_own(t, t->h - 1);
            x_emit(t, O_brt, 0, idx, 0, n);
            for (u32 i = 0; i <= n; i++) { u32 l = ru32(&r); if (r.bad || t->bad || l >= (u32)t->nc) goto refuse; x_jump(t, &t->ctl[t->nc - 1 - l]); }
            dead = 1; break;
        }
        case 0x0F: { u32 a = 0; if (ft->nr) { if (!x_need(t, 1)) goto refuse; a = x_src(t, t->h - 1); } x_emit(t, O_ret, 0, a, ft->nr, 0); dead = 1; break; }
        case 0x10: case 0x11: {
            u32 callee = ru32(&r), idx = 0; WType *a;
            if (op == 0x11) { ru32(&r); if (callee >= vm->ntypes || !x_need(t, 1)) goto refuse; a = &vm->types[callee]; idx = x_src(t, t->h - 1); t->h--; }
            else { if (callee >= vm->nfuncs) goto refuse; a = &vm->types[vm->funcs[callee].type]; }
            if (a->nr > 1 || !x_need(t, a->np)) goto refuse;
            for (u32 i = t->h - a->np; i < t->h; i++) if (t->e[i].k != E_SLOT) x_own(t, i);
            t->h -= a->np;
            x_emit(t, op == 0x11 ? O_calli : O_call, a->np, x_slot(t, t->h), idx, callee);
            if (a->nr) x_push(t, E_SLOT, 0, 0);
            break;
        }
        case 0x1A: if (!x_need(t, 1)) goto refuse; t->h--; t->last = -1; break;
        case 0x1C: { u32 n = ru32(&r); if (n != 1) goto refuse; rb(&r); }   /* fall through */
        case 0x1B: {
            if (!x_need(t, 3)) goto refuse;
            u32 c = x_src(t, t->h - 1), b = x_src(t, t->h - 2), a = x_src(t, t->h - 3); t->h -= 3; x_res(t, O_sel, a, b, c); break;
        }
        case 0x20: { u32 x = ru32(&r); if (x >= t->nloc) goto refuse; x_push(t, E_LOCAL, x, 0); break; }
        case 0x21: case 0x22: { u32 x = ru32(&r); if (x >= t->nloc) goto refuse; x_setlocal(t, x, op == 0x22); break; }
        case 0x23: { u32 x = ru32(&r); if (x >= vm->nglobals) goto refuse; x_res(t, O_gget, 0, 0, x); break; }
        case 0x24: { u32 x = ru32(&r); if (x >= vm->nglobals || !x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_emit(t, O_gset, 0, a, 0, x); break; }
        case 0x3F: rb(&r); x_res(t, O_size, 0, 0, 0); break;
        case 0x40: { rb(&r); if (!x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_res(t, O_grow, a, 0, 0); t->last = -1; break; }
        case 0x41: x_push(t, E_CONST, 0, (u32)rs32(&r)); break;
        case 0x42: x_push(t, E_CONST, 0, (u64)rs64(&r)); break;
        case 0x43: { u32 v = 0; for (int i = 0; i < 4; i++) v |= (u32)rb(&r) << (i * 8); x_push(t, E_CONST, 0, v); break; }
        case 0x44: { u64 v = 0; for (int i = 0; i < 8; i++) v |= (u64)rb(&r) << (i * 8); x_push(t, E_CONST, 0, v); break; }
        case 0x6D: case 0x6E: case 0x6F: case 0x70: case 0x7F: case 0x80: case 0x81: case 0x82: case 0x98: case 0xA6: {
            if (!x_need(t, 2)) goto refuse;
            u32 b = x_src(t, t->h - 1), a = x_src(t, t->h - 2); t->h -= 2; x_res(t, op == 0x98 ? O_csf : op == 0xA6 ? O_csd : O_div, a, b, op); break;
        }
        case 0xA8: case 0xA9: case 0xAA: case 0xAB: case 0xAE: case 0xAF: case 0xB0: case 0xB1: {
            if (!x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_res(t, O_cvt, a, 0, op); break;
        }
        case 0xFC: {
            u32 sub = ru32(&r);
            if (sub <= 7) { if (!x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_res(t, O_satf, a, 0, sub); break; }
            if ((sub != 10 && sub != 11) || !x_need(t, 3)) goto refuse;
            rb(&r); if (sub == 10) rb(&r);
            { u32 n = x_src(t, t->h - 1), s2 = x_src(t, t->h - 2), d = x_src(t, t->h - 3); t->h -= 3; x_emit(t, sub == 10 ? O_copy : O_fillm, d, s2, n, 0); }
            break;
        }
        default:
            if (op >= 0x28 && op <= 0x35) { ru32(&r); u32 off = ru32(&r); if (!x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_res(t, x_one[op], a, 0, off); break; }
            if (op >= 0x36 && op <= 0x3E) { ru32(&r); u32 off = ru32(&r); if (!x_need(t, 2)) goto refuse; u32 b = x_src(t, t->h - 1), a = x_src(t, t->h - 2); t->h -= 2; x_emit(t, x_one[op], 0, a, b, off); break; }
            if (x_one[op]) { if (!x_need(t, 1)) goto refuse; u32 a = x_src(t, t->h - 1); t->h--; x_res(t, x_one[op], a, 0, 0); break; }
            if (x_bin[op]) {
                if (!x_need(t, 2)) goto refuse;
                XEnt *a = &t->e[t->h - 2], *b = &t->e[t->h - 1];
                if (a->k == E_CONST && b->k == E_LOCAL && (op == 0x6A || op == 0x6C || op == 0x71 || op == 0x72 || op == 0x73 || op == 0x7C || op == 0x7E)) { XEnt s = *a; *a = *b; *b = s; }
                if (b->k == E_CONST) { u64 v = b->v; u32 s = x_src(t, t->h - 2); t->h -= 2; x_res(t, x_bin[op] + 1, s, 0, v); break; }
                u32 sb = x_src(t, t->h - 1), sa = x_src(t, t->h - 2); t->h -= 2; x_res(t, x_bin[op], sa, sb, 0); break;
            }
            goto refuse;
        }
        if (t->nloc + t->maxh > 60000) { why = "function too big"; goto refuse; }
    }
    if (t->bad || r.bad) goto refuse;
    fn->frame = t->nloc + t->maxh + 1; fn->nloc = t->nloc; fn->code = kmalloc(t->n * sizeof(XI));
    if (!fn->code) { why = "out of memory"; goto refuse; }
    for (u32 i = 0; i < t->n; i++) fn->code[i] = t->c[i];
    kfree(t->c); kfree(t); (void)brt;
    return fn;
refuse:
    kfree(t->c); kfree(t); kfree(fn); wasm_trap(vm, why); return 0;
}

/* ---------------------------------------------------------------- running */
static __attribute__((noinline)) int x_div(Vm *vm, u32 op, u64 a, u64 b, u64 *o) {
    if (op < 0x7F ? !(u32)b : !b) { wasm_trap(vm, "integer divide by zero"); return -1; }
    int ia = (int)(u32)a, ib = (int)(u32)b; long long la = (long long)a, lb = (long long)b;
    if ((op == 0x6D && ia == (int)0x80000000 && ib == -1) || (op == 0x7F && la == (long long)0x8000000000000000ull && lb == -1)) { wasm_trap(vm, "integer overflow"); return -1; }
    switch (op) {
    case 0x6D: *o = (u32)(ia / ib); break; case 0x6E: *o = (u32)a / (u32)b; break; case 0x6F: *o = (u32)(ib == -1 ? 0 : ia % ib); break; case 0x70: *o = (u32)a % (u32)b; break;
    case 0x7F: *o = (u64)(la / lb); break; case 0x80: *o = a / b; break; case 0x81: *o = (u64)(lb == -1 ? 0 : la % lb); break; default: *o = a % b;
    }
    return 0;
}
static __attribute__((noinline)) int x_cvt(Vm *vm, u32 op, u64 v, u64 *o) {
    double x = (op == 0xA8 || op == 0xA9 || op == 0xAE || op == 0xAF) ? F32(v) : F64(v);
    if (x != x) { wasm_trap(vm, "invalid conversion to integer"); return -1; }
    double t = dtrunc(x); int bad;
    switch (op) {
    case 0xA8: case 0xAA: bad = t < -2147483648.0 || t > 2147483647.0; if (!bad) *o = (u32)(int)t; break;
    case 0xA9: case 0xAB: bad = t < 0 || t > 4294967295.0; if (!bad) *o = (u32)t; break;
    case 0xAE: case 0xB0: bad = t < -9223372036854775808.0 || t >= 9223372036854775808.0; if (!bad) *o = (u64)(long long)t; break;
    default: bad = t < 0 || t >= 18446744073709551616.0; if (!bad) *o = (u64)t; break;
    }
    if (bad) { wasm_trap(vm, "integer overflow"); return -1; }
    return 0;
}
static u64 x_sat(u32 sub, u64 v) {
    double x = (sub == 0 || sub == 1 || sub == 4 || sub == 5) ? F32(v) : F64(v), t = x != x ? 0 : dtrunc(x);
    switch (sub) {
    case 0: case 2: return (u32)(int)(t < -2147483648.0 ? -2147483648.0 : t > 2147483647.0 ? 2147483647.0 : t);
    case 1: case 3: return (u32)(t < 0 ? 0 : t > 4294967295.0 ? 4294967295.0 : t);
    case 4: case 6: return (u64)(t < -9223372036854775808.0 ? (long long)0x8000000000000000ull : t >= 9223372036854775808.0 ? 0x7FFFFFFFFFFFFFFFll : (long long)t);
    }
    return t < 0 ? 0 : t >= 18446744073709551616.0 ? ~0ull : (u64)t;
}
#define PEEK(T, p) (((const struct __attribute__((packed, may_alias)) { T t; } *)(p))->t)
#define POKE(T, p, v) (((struct __attribute__((packed, may_alias)) { T t; } *)(p))->t = (T)(v))

static int run(Vm *vm, u32 fi) {
    XFn *fn = vm->fast[fi];
    if (!fn) { fn = vm->fast[fi] = x_translate(vm, fi); if (!fn) return -1; }
    WFunc *f = &vm->funcs[fi]; u32 np = vm->types[f->type].np, base = vm->sp - np;
    if (vm->depth >= 300) { wasm_trap(vm, "call stack exhausted (recursion too deep)"); return -1; }
    if ((u64)base + fn->frame + 128 >= vm->stcap) { wasm_trap(vm, "value stack overflow"); return -1; }
    vm->depth++;
    u64 *const s = vm->st + base;
    for (u32 i = np; i < fn->nloc; i++) s[i] = 0;
    const XI *const code = fn->code, *i = code; u8 *mem = vm->mem; u64 memsz = (u64)vm->pages * 65536;
    static const void *const go[X_COUNT] = {
        [X_NONE] = &&L_none,
#define X(n, c, e) [R_##n] = &&LR_##n, [I_##n] = &&LI_##n,
        X_B32(X) X_C32(X) X_B64(X) X_FF(X) X_DD(X)
#undef X
#define X(n, c, e) [JR_##n] = &&LJR_##n, [JI_##n] = &&LJI_##n,
        X_C32(X)
#undef X
#define X(n, c, ...) [U_##n] = &&LU_##n,
        X_U(X) X_LD(X) X_ST(X)
#undef X
#define X(n) [O_##n] = &&LO_##n,
        X_REST(X)
#undef X
    };
#define GO goto *go[i->op]
#define NEXT do { i++; GO; } while (0)
    GO;
#define X(n, c, e) LR_##n: { u32 a = (u32)s[i->a], b = (u32)s[i->b]; s[i->d] = (u32)(e); NEXT; } LI_##n: { u32 a = (u32)s[i->a], b = i->x; s[i->d] = (u32)(e); NEXT; }
    X_B32(X) X_C32(X)
#undef X
#define X(n, c, e) LJR_##n: { u32 a = (u32)s[i->a], b = (u32)s[i->b]; if (e) { i = code + i->y; GO; } NEXT; } LJI_##n: { u32 a = (u32)s[i->a], b = i->x; if (e) { i = code + i->y; GO; } NEXT; }
    X_C32(X)
#undef X
#define X(n, c, e) LR_##n: { u64 a = s[i->a], b = s[i->b]; s[i->d] = (u64)(e); NEXT; } LI_##n: { u64 a = s[i->a], b = i->v; s[i->d] = (u64)(e); NEXT; }
    X_B64(X)
#undef X
#define X(n, c, e) LR_##n: { float a = F32(s[i->a]), b = F32(s[i->b]); s[i->d] = (e); NEXT; } LI_##n: { float a = F32(s[i->a]), b = F32(i->v); s[i->d] = (e); NEXT; }
    X_FF(X)
#undef X
#define X(n, c, e) LR_##n: { double a = F64(s[i->a]), b = F64(s[i->b]); s[i->d] = (e); NEXT; } LI_##n: { double a = F64(s[i->a]), b = F64(i->v); s[i->d] = (e); NEXT; }
    X_DD(X)
#undef X
#define X(n, c, e) LU_##n: { u64 v = s[i->a]; s[i->d] = (e); NEXT; }
    X_U(X)
#undef X
#define X(n, c, T, e) LU_##n: { u64 ea = (u64)(u32)s[i->a] + i->x; if (ea + sizeof(T) > memsz) goto outside; T t = PEEK(T, mem + ea); s[i->d] = (e); NEXT; }
    X_LD(X)
#undef X
#define X(n, c, T) LU_##n: { u64 ea = (u64)(u32)s[i->a] + i->x; if (ea + sizeof(T) > memsz) goto outside; POKE(T, mem + ea, s[i->b]); NEXT; }
    X_ST(X)
#undef X
    LO_mov: s[i->d] = s[i->a]; NEXT;
    LO_cst: s[i->d] = i->v; NEXT;
    LO_jmov: s[i->d] = s[i->a];                           /* fall through */
    LO_jmp: i = code + i->y; GO;
    LO_jz: if (!(u32)s[i->a]) { i = code + i->y; GO; } NEXT;
    LO_jnz: if ((u32)s[i->a]) { i = code + i->y; GO; } NEXT;
    LO_fuel: if (vm->fuel <= i->x) TRAP("app is not responding (ran too long)"); vm->fuel -= i->x; NEXT;
    LO_brt: { u32 k = (u32)s[i->a]; i += 1 + (k < i->x ? k : i->x); GO; }
    LO_calli: {
        u32 k = (u32)s[i->b];
        if (k >= vm->ntable || vm->table[k] == NONE) TRAP("call through an empty table slot");
        k = vm->table[k];
        if (k >= vm->nfuncs) TRAP("bad table entry");
        u32 have = vm->funcs[k].type;
        if (have != i->x) { WType *a = &vm->types[i->x], *b = &vm->types[have]; if (a->np != b->np || a->nr != b->nr || memcmp(a->p, b->p, a->np) || (a->nr && a->r != b->r)) TRAP("indirect call signature mismatch"); }
        vm->sp = base + i->a + i->d;
        if (do_call(vm, k)) goto fail;
        mem = vm->mem; memsz = (u64)vm->pages * 65536; NEXT;
    }
    LO_call: vm->sp = base + i->a + i->d; if (do_call(vm, i->x)) goto fail; mem = vm->mem; memsz = (u64)vm->pages * 65536; NEXT;
    LO_ret: if (i->b) s[0] = s[i->a]; vm->sp = base + i->b; vm->depth--; return 0;
    LO_trap: TRAP("unreachable executed");
    LO_sel: s[i->d] = (u32)s[i->x] ? s[i->a] : s[i->b]; NEXT;
    LO_gget: s[i->d] = vm->globals[i->x]; NEXT;
    LO_gset: vm->globals[i->x] = s[i->a]; NEXT;
    LO_size: s[i->d] = vm->pages; NEXT;
    LO_grow: { u32 n = (u32)s[i->a]; s[i->d] = n ? (u32)wasm_grow(vm, n) : vm->pages; mem = vm->mem; memsz = (u64)vm->pages * 65536; NEXT; }
    LO_copy: { u32 d = (u32)s[i->d], q = (u32)s[i->a], n = (u32)s[i->b]; if ((u64)q + n > memsz || (u64)d + n > memsz) TRAP("memory.copy out of bounds"); memmove(mem + d, mem + q, n); NEXT; }
    LO_fillm: { u32 d = (u32)s[i->d], q = (u32)s[i->a], n = (u32)s[i->b]; if ((u64)d + n > memsz) TRAP("memory.fill out of bounds"); memset(mem + d, (int)q, n); NEXT; }
    LO_satf: s[i->d] = x_sat(i->x, s[i->a]); NEXT;
    LO_cvt: { u64 o = 0; if (x_cvt(vm, i->x, s[i->a], &o)) goto fail; s[i->d] = o; NEXT; }
    LO_div: { u64 o = 0; if (x_div(vm, i->x, s[i->a], s[i->b], &o)) goto fail; s[i->d] = o; NEXT; }
    LO_csf: s[i->d] = ((u32)s[i->a] & 0x7FFFFFFFu) | ((u32)s[i->b] & 0x80000000u); NEXT;
    LO_csd: s[i->d] = (s[i->a] & 0x7FFFFFFFFFFFFFFFull) | (s[i->b] & 0x8000000000000000ull); NEXT;
    L_none: TRAP("bad instruction");
outside: wasm_trap(vm, "memory access out of bounds");
fail:
    vm->sp = base; vm->depth--; return -1;
}
