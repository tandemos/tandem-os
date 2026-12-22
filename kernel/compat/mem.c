/* Tandem OS compat - sparse 48-bit guest address space with permissions, filled on first touch. */
#include "x64.h"

static void tlb_flush(Space *s) { for (int i = 0; i < TLBN; i++) s->tlb[i].tr = s->tlb[i].tw = ~0ull; }
int sp_init(Space *s) {
    memset(s, 0, sizeof *s);
    s->root = kmalloc(4096);
    if (!s->root) return 0;
    memset(s->root, 0, 4096);
    s->maxpages = 256 * 256;                             /* 256 MiB per program */
    tlb_flush(s);
    return 1;
}
static void free_tab(u64 *t, int lvl) {
    if (lvl) for (int i = 0; i < 512; i++) if (t[i]) free_tab((u64 *)(uptr)t[i], lvl - 1);
    kfree(t);
}
void sp_free(Space *s) {
    if (s->root) free_tab(s->root, 3);
    kfree(s->v);
    for (PChunk *c = s->chunks; c;) { PChunk *n = c->next; kfree(c); c = n; }
    memset(s, 0, sizeof *s);
}
static u8 *pg_alloc(Space *s) {
    if (!s->freep) {
        if (s->pages >= s->maxpages) { s->oom = 1; return 0; }
        PChunk *c = kmalloc(65 * 4096 + 16);
        if (!c) { s->oom = 1; return 0; }
        c->next = s->chunks; s->chunks = c;
        u8 *p = (u8 *)(((uptr)(c + 1) + 4095) & ~(uptr)4095);
        for (int i = 0; i < 64; i++, p += 4096) { *(u8 **)p = s->freep; s->freep = p; }
        s->pages += 64;
    }
    u8 *p = s->freep;
    s->freep = *(u8 **)p;
    memset(p, 0, 4096);
    return p;
}
static void pg_free(Space *s, u8 *p) { *(u8 **)p = s->freep; s->freep = p; }
static u64 *pte(Space *s, u64 a, int make) {
    u64 *t = s->root;
    if (a >> 48) return 0;
    for (int sh = 39; sh > 12; sh -= 9) {
        u64 *e = &t[a >> sh & 511];
        if (!*e) {
            if (!make) return 0;
            u64 *n = kmalloc(4096);
            if (!n) { s->oom = 1; return 0; }
            memset(n, 0, 4096);
            *e = (u64)(uptr)n;
        }
        t = (u64 *)(uptr)*e;
    }
    return &t[a >> 12 & 511];
}
static int vidx(Space *s, u64 a) {                       /* first vma with e > a */
    int lo = 0, hi = s->nv;
    while (lo < hi) { int m = (lo + hi) / 2; if (s->v[m].e > a) hi = m; else lo = m + 1; }
    return lo;
}
Vma *sp_vma(Space *s, u64 a) { int i = vidx(s, a); return i < s->nv && s->v[i].s <= a ? &s->v[i] : 0; }
static int vins(Space *s, int i, Vma v) {
    if (s->nv == s->cv) {
        int nc = s->cv ? s->cv * 2 : 32;
        Vma *n = kmalloc(nc * sizeof(Vma));
        if (!n) return 0;
        if (s->v) { memcpy(n, s->v, s->nv * sizeof(Vma)); kfree(s->v); }
        s->v = n; s->cv = nc;
    }
    memmove(s->v + i + 1, s->v + i, (s->nv - i) * sizeof(Vma));
    s->v[i] = v;
    s->nv++;
    return 1;
}
static void vsplit(Space *s, u64 a) {
    int i = vidx(s, a);
    if (i < s->nv && s->v[i].s < a) { Vma v = s->v[i]; s->v[i].e = a; v.s = a; vins(s, i + 1, v); }
}
static void vmerge(Space *s, int i) {
    while (i > 0 && i < s->nv && s->v[i - 1].e == s->v[i].s && s->v[i - 1].prot == s->v[i].prot) {
        s->v[i - 1].e = s->v[i].e;
        memmove(s->v + i, s->v + i + 1, (s->nv - i - 1) * sizeof(Vma));
        s->nv--;
    }
}
/* visit present pages in [a,e), skipping holes in the page table */
static void each(Space *s, u64 a, u64 e, int op, u32 prot) {
    while (a < e) {
        u64 *t = s->root, step = 0;
        for (int sh = 39; sh > 12; sh -= 9) {
            u64 x = t[a >> sh & 511];
            if (!x) { step = 1ull << sh; break; }
            t = (u64 *)(uptr)x;
        }
        if (step) { a = (a & ~(step - 1)) + step; continue; }
        u64 *p = &t[a >> 12 & 511];
        if (*p) {
            if (op == 0) { pg_free(s, (u8 *)(uptr)(*p & ~4095ull)); *p = 0; }
            else *p = (*p & ~7ull) | prot;
        }
        a += 4096;
    }
}
void sp_unmap(Space *s, u64 a, u64 len) {
    u64 e = (a + len + 4095) & ~4095ull;
    a &= ~4095ull;
    if (e <= a || e >> 48) return;
    vsplit(s, a); vsplit(s, e);
    int i = vidx(s, a), j = i;
    while (j < s->nv && s->v[j].e <= e) j++;
    if (j > i) {
        memmove(s->v + i, s->v + j, (s->nv - j) * sizeof(Vma));
        s->nv -= j - i;
        each(s, a, e, 0, 0);
    }
    tlb_flush(s);
}
int sp_map(Space *s, u64 a, u64 len, u32 prot) {
    u64 e = (a + len + 4095) & ~4095ull;
    a &= ~4095ull;
    if (e <= a || e >> 47) return 0;
    sp_unmap(s, a, e - a);
    int i = vidx(s, a);
    Vma v = {a, e, prot, 0};
    if (!vins(s, i, v)) return 0;
    vmerge(s, i + 1);
    vmerge(s, i);
    return 1;
}
int sp_protect(Space *s, u64 a, u64 len, u32 prot) {
    u64 e = (a + len + 4095) & ~4095ull;
    a &= ~4095ull;
    if (e <= a) return 1;
    vsplit(s, a); vsplit(s, e);
    int i = vidx(s, a);
    u64 at = a;
    int k = i;
    for (; k < s->nv && s->v[k].s < e; k++) { if (s->v[k].s != at) break; s->v[k].prot = prot; at = s->v[k].e; }
    each(s, a, at, 1, prot);
    for (int m = k; m >= i && m >= 1; m--) vmerge(s, m);
    tlb_flush(s);
    return at >= e;
}
u64 sp_find(Space *s, u64 hint, u64 len) {
    u64 a = (hint + 4095) & ~4095ull;
    len = (len + 4095) & ~4095ull;
    for (int i = vidx(s, a); i < s->nv; i++) {
        if (s->v[i].s >= a + len) return a;
        a = s->v[i].e;
    }
    return a + len < (1ull << 47) ? a : 0;
}
u8 *sp_page(Space *s, u64 a, u32 need) {
    u64 *p = pte(s, a, 0);
    if (!p || !*p) {
        Vma *v = sp_vma(s, a);
        if (!v || (v->prot & need) != need) return 0;
        p = pte(s, a, 1);
        if (!p) return 0;
        u8 *h = pg_alloc(s);
        if (!h) return 0;
        *p = (u64)(uptr)h | v->prot;
        return h;
    }
    return (*p & need) == need ? (u8 *)(uptr)(*p & ~4095ull) : 0;
}
static int copy(Space *s, u64 a, void *buf, u64 n, u32 need, int wr) {
    u8 *b = buf;
    while (n) {
        u64 o = a & 4095, c = 4096 - o < n ? 4096 - o : n;
        u8 *h = sp_page(s, a, need);
        if (!h) return 0;
        if (wr) memcpy(h + o, b, c); else memcpy(b, h + o, c);
        a += c; b += c; n -= c;
    }
    return 1;
}
int sp_get(Space *s, u64 a, void *buf, u64 n) { return copy(s, a, buf, n, P_R, 0); }
int sp_put(Space *s, u64 a, const void *buf, u64 n) { return copy(s, a, (void *)buf, n, P_W, 1); }
int sp_poke(Space *s, u64 a, const void *buf, u64 n) { return copy(s, a, (void *)buf, n, 0, 1); }
