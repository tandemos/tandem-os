/* Tandem OS compat - an Objective-C runtime and a small AppKit/Foundation, written from Apple's public
 * documentation. Program classes run as they are; NSWindow, NSView, NSString and the rest live here. */
#include "guest.h"

enum { K_OBJ, K_STR, K_NUM, K_ARR, K_DICT, K_DATA, K_DATE, K_APP, K_WIN, K_VIEW, K_BUTTON, K_FIELD, K_SLIDER, K_POPUP, K_PROG, K_IMGV, K_COLOR, K_FONT, K_PATH, K_TIMER, K_EVENT, K_MENU, K_MITEM, K_ALERT, K_CTX, K_NC, K_NOTE, K_AFF, K_PARA, K_SHARED, K_POOL, K_BLOCK, K_ASTR, K_SET, K_GRAD };
typedef struct { u64 id; int kind, n, cap; Sb s; u64 *v; double d[8]; u64 a[16]; float *p; int np, cp; void *x; } Ob;     /* d/a: per-kind fields, v: children, p: path points */
typedef struct { const char *n, *p; int k; } Hc;
static const Hc hcs[] = {
    {"NSObject", 0, K_OBJ}, {"NSProxy", 0, K_OBJ}, {"NSString", "NSObject", K_STR}, {"NSMutableString", "NSString", K_STR}, {"__NSCFConstantString", "NSString", K_STR}, {"NSValue", "NSObject", K_NUM}, {"NSNumber", "NSValue", K_NUM}, {"NSArray", "NSObject", K_ARR}, {"NSMutableArray", "NSArray", K_ARR}, {"NSDictionary", "NSObject", K_DICT}, {"NSMutableDictionary", "NSDictionary", K_DICT}, {"NSSet", "NSObject", K_SET}, {"NSMutableSet", "NSSet", K_SET}, {"NSData", "NSObject", K_DATA}, {"NSMutableData", "NSData", K_DATA}, {"NSDate", "NSObject", K_DATE}, {"NSAttributedString", "NSObject", K_ASTR}, {"NSMutableAttributedString", "NSAttributedString", K_ASTR},
    {"NSConstantArray", "NSArray", K_ARR}, {"NSConstantDictionary", "NSDictionary", K_DICT}, {"NSConstantIntegerNumber", "NSNumber", K_NUM}, {"NSConstantDoubleNumber", "NSNumber", K_NUM}, {"NSConstantFloatNumber", "NSNumber", K_NUM}, {"NSConstantDate", "NSDate", K_DATE},
    {"NSResponder", "NSObject", K_OBJ}, {"NSApplication", "NSResponder", K_APP}, {"NSWindow", "NSResponder", K_WIN}, {"NSPanel", "NSWindow", K_WIN}, {"NSView", "NSResponder", K_VIEW}, {"NSControl", "NSView", K_VIEW}, {"NSButton", "NSControl", K_BUTTON}, {"NSTextField", "NSControl", K_FIELD}, {"NSSecureTextField", "NSTextField", K_FIELD}, {"NSSlider", "NSControl", K_SLIDER}, {"NSPopUpButton", "NSButton", K_POPUP}, {"NSProgressIndicator", "NSView", K_PROG}, {"NSImageView", "NSControl", K_IMGV}, {"NSBox", "NSView", K_VIEW}, {"NSScrollView", "NSView", K_VIEW}, {"NSViewController", "NSResponder", K_OBJ}, {"NSWindowController", "NSResponder", K_OBJ},
    {"NSError", "NSObject", K_NOTE}, {"MTKView", "NSView", K_VIEW}, {"CALayer", "NSObject", K_OBJ}, {"CAMetalLayer", "CALayer", K_OBJ},
    {"NSColor", "NSObject", K_COLOR}, {"NSFont", "NSObject", K_FONT}, {"NSBezierPath", "NSObject", K_PATH}, {"NSGradient", "NSObject", K_GRAD}, {"NSAffineTransform", "NSObject", K_AFF}, {"NSParagraphStyle", "NSObject", K_PARA}, {"NSMutableParagraphStyle", "NSParagraphStyle", K_PARA}, {"NSGraphicsContext", "NSObject", K_CTX}, {"NSTimer", "NSObject", K_TIMER}, {"NSEvent", "NSObject", K_EVENT}, {"NSMenu", "NSObject", K_MENU}, {"NSMenuItem", "NSObject", K_MITEM}, {"NSAlert", "NSObject", K_ALERT}, {"NSNotification", "NSObject", K_NOTE}, {"NSNotificationCenter", "NSObject", K_NC}, {"NSUserDefaults", "NSObject", K_DICT}, {"NSBundle", "NSObject", K_SHARED}, {"NSProcessInfo", "NSObject", K_SHARED}, {"NSFileManager", "NSObject", K_SHARED}, {"NSRunLoop", "NSObject", K_SHARED}, {"NSScreen", "NSObject", K_SHARED}, {"NSCursor", "NSObject", K_SHARED}, {"NSThread", "NSObject", K_SHARED}, {"NSRunningApplication", "NSObject", K_SHARED}, {"NSCharacterSet", "NSObject", K_SHARED}, {"NSLock", "NSObject", K_SHARED}, {"NSImage", "NSObject", K_OBJ}, {"NSAutoreleasePool", "NSObject", K_POOL}, {"NSException", "NSObject", K_NOTE}, {"NSError", "NSObject", K_NOTE},
};
#define NHC (int)(sizeof hcs / sizeof *hcs)
typedef struct { u64 cls, meta, shared; const char *name; int par; } Rc;
typedef struct { u64 cls, sel, imp; HFn fn; } Mc;
typedef struct { u64 view; double m[6]; int c[4]; } Dl;
typedef struct { double m[6]; int c[4]; u64 fill, stroke; double lw; } Gs;
typedef struct {
    Rc rc[192]; int nrc; u64 mtk[8], mtser;
    Ob **ob; int nob, cob, freei;
    struct { u64 addr; char n[80]; } gc[256]; int ngc;
    u64 cats[64]; int ncats;
    u64 *selp; int nsel; const char *seln[4096]; u64 selt[4096];
    Mc mc[2048];
    u64 *pool; int npool, cpool;
    u64 weak[512][2]; int nweak;
    u64 app, tm[64], wins[16], blk[64]; u64 blkt[64]; int ntm, nwin, nblk;
    u64 obs[128][4]; int nobs;
    double ret[4];
    Dl dl[256]; int ndl, idl; u64 dwin;
    Gs gs[16]; int ngs; u64 cvw; int drawing;
    u64 track, evt; int launched, stop, rbase;
    u64 kdn[256]; int kkey[256];
    double lastx, lasty; u32 lastclick; int clicks;
    struct { char n[56]; u64 at; } cst[128]; int ncst;
    int warned; u64 bools[2], bk[2];
    u64 kc[6];                                                        /* classes of objects the compiler built into the program */
    struct { u64 id; Ob *o; } kob[2048]; int nkob;
} Oc;
#define O ((Oc *)g->objc)
#define ID_MAGIC 0x7A4D000000000000ull
static u64 str(Guest *g, const char *s);
static Oc *oc(Guest *g) { if (!g->objc) { g->objc = kmalloc(sizeof(Oc)); memset(g->objc, 0, sizeof(Oc)); O->freei = -1; } return O; }
static u64 rq(Guest *g, u64 a) { u64 v = 0; sp_get(&g->sp, a, &v, 8); return v; }
static u32 rd(Guest *g, u64 a) { u32 v = 0; sp_get(&g->sp, a, &v, 4); return v; }
static void wq(Guest *g, u64 a, u64 v) { sp_poke(&g->sp, a, &v, 8); }
static void rs(Guest *g, u64 a, char *b, int n) { int i = 0; for (; i < n - 1; i++) { char c = 0; if (!sp_get(&g->sp, a + i, &c, 1) || !c) break; b[i] = c; } b[i] = 0; }

/* ---------------------------------------------------------------- selectors and classes */
static u64 sel(Guest *g, const char *s) {                            /* one address per selector name */
    u32 h = 5381;
    for (const char *p = s; *p; p++) h = h * 33 + (u8)*p;
    for (u32 i = h & 4095;; i = (i + 1) & 4095) {
        if (!O->seln[i]) { int n = slen(s) + 1; u64 a = g_alloc(g, n); sp_poke(&g->sp, a, s, n); O->seln[i] = g_name(g, s); O->selt[i] = a; if (++O->nsel > 4000) g_die(g, "too many selectors"); return a; }
        if (!scmp(O->seln[i], s)) return O->selt[i];
    }
}
static const char *seln(Guest *g, u64 a) { static char b[128]; rs(g, a, b, 128); return b; }
static int rcfind(Guest *g, const char *n) { for (int i = 0; i < O->nrc; i++) if (!scmp(O->rc[i].name, n)) return i; return -1; }
static int rcget(Guest *g, const char *n) {                          /* our class, as an object the program can hold */
    int i = rcfind(g, n), p = -1;
    if (i >= 0) return i;
    const char *pn = "NSObject";
    for (int k = 0; k < NHC; k++) if (!scmp(hcs[k].n, n)) pn = hcs[k].p;
    if (pn && scmp(n, "NSObject")) p = rcget(g, pn);
    if (O->nrc >= 192) { g_die(g, "too many classes"); return 0; }
    i = O->nrc++;
    u64 a = g_alloc(g, 80);
    O->rc[i] = (Rc){a, a + 40, 0, g_name(g, n), p};
    for (int k = 0; k < 80; k += 8) wq(g, a + k, 0);
    wq(g, a, a + 40); wq(g, a + 8, p >= 0 ? O->rc[p].cls : 0);
    wq(g, a + 40, a + 40); wq(g, a + 48, p >= 0 ? O->rc[p].meta : a);
    return i;
}
static int rcof(Guest *g, u64 c, int *meta) { for (int i = 0; i < O->nrc; i++) { if (O->rc[i].cls == c) { *meta = 0; return i; } if (O->rc[i].meta == c) { *meta = 1; return i; } } return -1; }
static u64 ro(Guest *g, u64 c) { return rq(g, c + 32) & 0x00007FFFFFFFFFF8ull; }
static int isg(Guest *g, u64 c) { int m; return rcof(g, c, &m) < 0; }
static void cname(Guest *g, u64 c, char *b, int n) { int m, i = rcof(g, c, &m); if (i >= 0) scpy(b, O->rc[i].name, n); else rs(g, rq(g, ro(g, c) + 24), b, n); }
static int hkind(Guest *g, u64 c) { int m, i; for (int k = 0; k < 40 && (i = rcof(g, c, &m)) < 0; k++) c = rq(g, c + 8); for (; i >= 0; i = O->rc[i].par) for (int k = 0; k < NHC; k++) if (!scmp(hcs[k].n, O->rc[i].name)) return hcs[k].k; return K_OBJ; }
static u64 mlist(Guest *g, u64 l, const char *s) {
    if (!l) return 0;
    u32 e = rd(g, l), n = rd(g, l + 4), z = e & 0xFFFC;
    char b[128];
    if (n > 5000) return 0;
    for (u32 i = 0; i < n; i++) {
        u64 m = l + 8 + (u64)i * z, nm, imp;
        if (e >> 31) { nm = m + (u64)(i64)(i32)rd(g, m); if (!(e & 0x40000000)) nm = rq(g, nm); imp = m + 8 + (u64)(i64)(i32)rd(g, m + 8); } else { nm = rq(g, m); imp = rq(g, m + 16); }
        rs(g, nm, b, 128);
        if (!scmp(b, s)) return imp;
    }
    return 0;
}
typedef struct { const char *c, *s; HFn fn; } Hm;
static const Hm hms[];
static u64 c_col_named(Guest *g, Thr *t), c_mt_prop(Guest *g, Thr *t);
static int mtype(Guest *g, u64 c), mprop(int t, const char *s, int *set);
static void mt_host(void *x);
static int find(Guest *g, u64 c, u64 sl, u64 *imp, HFn *fn) {         /* 1 program method, 2 ours, 0 none */
    Mc *m = &O->mc[(c >> 3 ^ sl >> 2 ^ sl >> 12) & 2047];
    if (m->cls == c && m->sel == sl) { *imp = m->imp; *fn = m->fn; return m->imp ? 1 : m->fn ? 2 : 0; }
    char s[128];
    rs(g, sl, s, 128);
    *imp = 0; *fn = 0;
    for (u64 k = c; k && !*imp && !*fn;) {
        int mt = 0, r = rcof(g, k, &mt);
        for (int i = 0; i < O->ncats && !*imp; i++) { u64 ct = O->cats[i], cc = rq(g, ct + 8); if (cc == k) *imp = mlist(g, rq(g, ct + 16), s); else if (rq(g, cc) == k) *imp = mlist(g, rq(g, ct + 24), s); }
        if (r < 0) { if (!*imp) *imp = mlist(g, rq(g, ro(g, k) + 32), s); k = rq(g, k + 8); continue; }
        if (*imp) break;
        for (const Hm *h = hms; h->c; h++) if ((h->c[0] == '+') == mt && !scmp(h->s, s) && !scmp(h->c + 1, O->rc[r].name)) { *fn = h->fn; break; }
        if (!*fn && !mt && (O->rc[r].name[0] == 'M' || O->rc[r].name[0] == 'C')) { int st, ty = mtype(g, O->rc[r].cls); if (ty && mprop(ty, s, &st) >= 0) *fn = c_mt_prop; }
        if (!*fn && mt && !scmp(O->rc[r].name, "NSColor") && slen(s) > 5 && !scmp(s + slen(s) - 5, "Color")) *fn = c_col_named;
        if (*fn) break;
        if (O->rc[r].par < 0) { if (!mt || *fn) break; for (const Hm *h = hms; h->c; h++) if (h->c[0] == '-' && !scmp(h->c + 1, "NSObject") && !scmp(h->s, s)) { *fn = h->fn; break; } break; }
        k = mt ? O->rc[O->rc[r].par].meta : O->rc[O->rc[r].par].cls;
    }
    *m = (Mc){c, sl, *imp, *fn};
    return *imp ? 1 : *fn ? 2 : 0;
}
static u64 imp_(Guest *g, u64 id, const char *s) { u64 i; HFn f; return id && find(g, rq(g, id), sel(g, s), &i, &f) == 1 ? i : 0; }   /* program's own method, if it has one */
static int responds(Guest *g, u64 id, u64 s) { u64 i; HFn f; return id && find(g, rq(g, id), s, &i, &f); }
static int kindof(Guest *g, u64 c, u64 want) { for (int i = 0; c && i < 60; i++) { if (c == want) return 1; int m, r = rcof(g, c, &m); if (r >= 0) { r = O->rc[r].par; c = r < 0 ? 0 : m ? O->rc[r].meta : O->rc[r].cls; } else c = rq(g, c + 8); } return 0; }

/* ---------------------------------------------------------------- objects */
static Ob *own(Guest *g, u64 id) { if (id < 65536) return 0; u64 h = rq(g, id - 16); u32 i = (u32)h; return (h & 0xFFFF000000000000ull) == ID_MAGIC && i < (u32)O->nob && !((uptr)O->ob[i] & 1) && O->ob[i]->id == id ? O->ob[i] : 0; }
static void push(Guest *g, Ob *o, u64 id);
static Ob *ob(Guest *g, u64 id) {                                    /* ours, or a literal like @[..] @{..} @1 from the program file */
    Ob *o = own(g, id);
    if (o || id < 65536 || id & 7) return o;
    u64 c = rq(g, id);
    int k = 0;
    while (k < 6 && O->kc[k] != c) k++;
    if (k == 6 || !c) return 0;
    u32 h = (u32)(id >> 3) & 2047;
    for (; O->kob[h].o; h = (h + 1) & 2047) if (O->kob[h].id == id) return O->kob[h].o;
    if (O->nkob > 1900 || !(o = kmalloc(sizeof *o))) { g_die(g, "too many literals"); return 0; }
    
    memset(o, 0, sizeof *o);
    O->nkob++; O->kob[h].id = id; O->kob[h].o = o; o->id = id;
    if (k == 0) { o->kind = K_ARR; u64 n = rq(g, id + 8), v = rq(g, id + 16); for (u64 i = 0; i < n; i++) push(g, o, rq(g, v + i * 8)); }
    else if (k == 1) { o->kind = K_DICT; u64 n = rq(g, id + 16), a = rq(g, id + 24), b = rq(g, id + 32); for (u64 i = 0; i < n; i++) { push(g, o, rq(g, a + i * 8)); push(g, o, rq(g, b + i * 8)); } }
    else if (k == 2) { o->kind = K_NUM; o->a[0] = rq(g, id + 16); }
    else { union { u64 u; double d; float f; } x = {rq(g, id + 8)}; o->kind = k == 5 ? K_DATE : K_NUM; o->a[1] = 1; o->d[0] = k == 4 ? (double)x.f : x.d; }
    return o;
}
static u64 alloc(Guest *g, u64 c) {
    u64 z = 16;
    if (isg(g, c)) { z = rd(g, ro(g, c) + 8); if (z < 16) z = 16; }
    u64 p = g_alloc(g, z + 16);
    Ob *o = kmalloc(sizeof *o);
    int i = O->freei;
    if (!p || !o) { g_die(g, "it ran out of memory"); return 0; }
    for (u64 k = 0; k < z + 16; k += 8) wq(g, p + k, 0);
    memset(o, 0, sizeof *o);
    if (i >= 0) O->freei = (int)(u32)(uptr)O->ob[i] >> 1; else {
        if (O->nob == O->cob) { int n = O->cob ? O->cob * 2 : 1024; Ob **b = kmalloc((u32)(n * sizeof *b)); if (!b) { g_die(g, "it ran out of memory"); return 0; } if (O->ob) memcpy(b, O->ob, O->nob * sizeof *b); kfree(O->ob); O->ob = b; O->cob = n; }
        i = O->nob++;
    }
    O->ob[i] = o;
    o->id = p + 16; o->kind = hkind(g, c);
    wq(g, p, ID_MAGIC | (u32)i); wq(g, p + 8, 1); wq(g, p + 16, c);
    return p + 16;
}
static Ob *mk(Guest *g, const char *c, u64 *id) { *id = alloc(g, O->rc[rcget(g, c)].cls); Ob *o = ob(g, *id); static Ob dummy; return o ? o : (memset(&dummy, 0, sizeof dummy), &dummy); }
static u64 bcopy_(Guest *g, Thr *t, u64 b);
static void brel(Guest *g, Thr *t, u64 b);
static int isblk(Guest *g, u64 id) { u64 c = id > 65535 ? rq(g, id) : 0; return c && (c == O->bk[0] || c == O->bk[1]); }
static u64 retain(Guest *g, u64 id) { if (isblk(g, id)) return bcopy_(g, g->th[g->cur], id); if (own(g, id)) wq(g, id - 8, rq(g, id - 8) + 1); return id; }
static void release(Guest *g, Thr *t, u64 id);
static u64 autor(Guest *g, u64 id) { if (!own(g, id) && !isblk(g, id)) return id; if (O->npool == O->cpool) { int n = O->cpool ? O->cpool * 2 : 256; u64 *b = kmalloc((u32)n * 8); if (!b) return id; if (O->pool) memcpy(b, O->pool, O->npool * 8); kfree(O->pool); O->pool = b; O->cpool = n; } O->pool[O->npool++] = id; return id; }
static void push(Guest *g, Ob *o, u64 id) { if (!o) return; if (o->n == o->cap) { int n = o->cap ? o->cap * 2 : 8; u64 *b = kmalloc((u32)n * 8); if (!b) return; if (o->v) memcpy(b, o->v, o->n * 8); kfree(o->v); o->v = b; o->cap = n; } o->v[o->n++] = retain(g, id); }
static void mt_free(Guest *g, Thr *t, Ob *o);
static void destroy(Guest *g, Thr *t, u64 id) {
    Ob *o = own(g, id);
    if (!o) return;
    u32 i = (u32)rq(g, id - 16);
    for (int k = 0; k < O->nweak; k++) if (O->weak[k][1] == id) { wq(g, O->weak[k][0], 0); O->weak[k][0] = O->weak[--O->nweak][0]; O->weak[k][1] = O->weak[O->nweak][1]; k--; }
    for (int k = 0; k < O->nobs; k++) if (O->obs[k][0] == id) { for (int j = 0; j < 4; j++) O->obs[k][j] = O->obs[O->nobs - 1][j]; O->nobs--; k--; }
    if (o->kind == K_WIN && o->a[2]) gw_close(g, (int)o->a[2]);
    if (o->x) mt_free(g, t, o);
    wq(g, id - 16, 0);
    for (int k = 0; k < o->n; k++) { Ob *c = ob(g, o->v[k]); if (c && o->kind >= K_VIEW && o->kind <= K_IMGV) c->a[0] = 0; release(g, t, o->v[k]); }
    kfree(o->v); kfree(o->s.b); kfree(o->p); kfree(o);
    O->ob[i] = (Ob *)(uptr)((u32)O->freei << 1 | 1);
    O->freei = (int)i;
    g_mfree(g, id - 16);
}
static void release(Guest *g, Thr *t, u64 id) {
    if (isblk(g, id)) { brel(g, t, id); return; }
    if (!own(g, id)) return;
    u64 n = rq(g, id - 8);
    if (n > 1) { wq(g, id - 8, n - 1); return; }
    u64 c = rq(g, id);
    if (isg(g, c)) {
        u64 im = imp_(g, id, "dealloc"), a[2] = {id, sel(g, "dealloc")};
        wq(g, id - 8, 1ull << 40);
        if (im) { g_call_sync(g, t, im, a, 2); if (ob(g, id)) destroy(g, t, id); return; }
        for (; c && isg(g, c); c = rq(g, c + 8)) { u64 d = mlist(g, rq(g, ro(g, c) + 32), ".cxx_destruct"); if (d) g_call_sync(g, t, d, a, 2); }
    }
    destroy(g, t, id);
}
static void drain(Guest *g, Thr *t, int to) { while (O->npool > to && !g->dead) release(g, t, O->pool[--O->npool]); }

/* strings: ours are UTF-8 in o->s; the compiler's @"..." constants are {isa, flags, pointer, length} */
static const char *S(Guest *g, u64 id) {
    static char rb[8][1024];
    static int ri;
    Ob *o = ob(g, id);
    if (o) { if (o->kind == K_ASTR) return S(g, o->a[0]); return o->s.b ? o->s.b : ""; }
    if (!id) return "";
    u64 n = rq(g, id + 24), p = rq(g, id + 16), f = rq(g, id + 8);
    char *b = rb[ri = (ri + 1) & 7];
    if (n > 1000) n = 1000;
    if (f & 0x10) { int k = 0; for (u64 i = 0; i < n && k < 1000; i++) { u16 c = 0; sp_get(&g->sp, p + i * 2, &c, 2); if (c < 0x80) b[k++] = (char)c; else if (c < 0x800) { b[k++] = (char)(0xC0 | c >> 6); b[k++] = (char)(0x80 | (c & 63)); } else { b[k++] = (char)(0xE0 | c >> 12); b[k++] = (char)(0x80 | (c >> 6 & 63)); b[k++] = (char)(0x80 | (c & 63)); } } b[k] = 0; }
    else { sp_get(&g->sp, p, b, n); b[n] = 0; }
    return b;
}
static u64 str(Guest *g, const char *s) { u64 id; Ob *o = mk(g, "NSString", &id); sb_addn(&o->s, s, slen(s)); return id; }
static u64 astr(Guest *g, const char *s) { return autor(g, str(g, s)); }
static u64 num(Guest *g, double d, i64 i, int isd) { u64 id; Ob *o = mk(g, "NSNumber", &id); o->d[0] = d; o->a[0] = (u64)i; o->a[1] = (u64)isd; return autor(g, id); }
static void sets(Ob *o, const char *s) { o->s.n = 0; if (!s[0]) sb_addn(&o->s, "", 0); if (o->s.b) o->s.b[0] = 0; char t[8]; (void)t; sb_addn(&o->s, s, slen(s)); }
static double nd(Ob *o) { return o->a[1] ? o->d[0] : (double)(i64)o->a[0]; }
void mac_desc(Guest *g, Thr *t, u64 id, Sb *o) {
    char b[128];
    if (!g->objc) return;
    if (!id) { sb_add(o, "(null)"); return; }
    Ob *x = ob(g, id);
    if (x) {
        u64 im = isg(g, rq(g, id)) ? imp_(g, id, "description") : 0;
        if (im) { u64 a[2] = {id, sel(g, "description")}; sb_add(o, S(g, g_call_sync(g, t, im, a, 2))); return; }
        switch (x->kind) {
        case K_STR: case K_ASTR: sb_add(o, S(g, id)); return;
        case K_NUM: if (x->a[1] == 2) sb_add(o, x->a[0] ? "1" : "0"); else if (x->a[1]) { static char k[1300]; int n = 0; if (x->d[0] < 0) k[n++] = '-'; for (int p = 1; p < 18; p++) { g_dtoa(x->d[0] < 0 ? -x->d[0] : x->d[0], 'g', p, k + n, 0); break; } g_dtoa(x->d[0] < 0 ? -x->d[0] : x->d[0], 'g', 16, k + n, 0); sb_add(o, k); } else { i64 v = (i64)x->a[0]; char *p = b + 127; int ng = v < 0; u64 u = ng ? 0 - (u64)v : (u64)v; *p = 0; do { *--p = (char)('0' + u % 10); u /= 10; } while (u); if (ng) *--p = '-'; sb_add(o, p); } return;
        case K_ARR: case K_SET: sb_add(o, x->kind == K_ARR ? "(\n" : "{(\n"); for (int i = 0; i < x->n; i++) { sb_add(o, "    "); mac_desc(g, t, x->v[i], o); sb_add(o, i < x->n - 1 ? ",\n" : "\n"); } sb_add(o, x->kind == K_ARR ? ")" : ")}"); return;
        case K_DICT: sb_add(o, "{\n"); for (int i = 0; i + 1 < x->n; i += 2) { sb_add(o, "    "); mac_desc(g, t, x->v[i], o); sb_add(o, " = "); mac_desc(g, t, x->v[i + 1], o); sb_add(o, ";\n"); } sb_add(o, "}"); return;
        case K_NOTE: sb_add(o, S(g, x->a[2] ? x->a[2] : x->a[0])); return;
        }
    }
    int m, r = rcof(g, id, &m);
    if (r >= 0) { sb_add(o, O->rc[r].name); return; }
    for (int i = 0; i < O->ngc; i++) if (O->gc[i].addr == id) { sb_add(o, O->gc[i].n); return; }
    if (rq(g, id) == O->rc[rcget(g, "__NSCFConstantString")].cls) { sb_add(o, S(g, id)); return; }
    cname(g, rq(g, id), b, 100);
    sb_fmt(o, "<%s: 0x%x>", b, (u32)id);
}

/* ---------------------------------------------------------------- message sending */
#define M(n) static u64 c_##n(Guest *g, Thr *t)
#define UN (void)g; (void)t
#define SELF ob(g, A(0))
#define DA(i) t->c.x[i].D[0]
static u64 noimp(Guest *g, Thr *t, u64 id, u64 c, u64 s) {
    char b[100];
    const char *n = seln(g, s);
    int m, k = rcof(g, id, &m) >= 0;
    cname(g, k ? id : c, b, 100);
    if (starts(n, "set") || starts(n, "add") || starts(n, "remove")) { if (O->warned++ < 40) klog("[%s] ignored -[%s %s]", g->name, b, n); (void)t; return 0; }
    g_die(g, "it needs %c[%s %s], which Tandem's Cocoa doesn't have yet", k ? '+' : '-', b, n);
    return 0;
}
static u64 msg(Guest *g, Thr *t, u64 id, u64 c, u64 s) {
    u64 im; HFn f;
    int k = find(g, c, s, &im, &f);
    if (g->trace) klog("    [%x %s] %d", (u32)id, seln(g, s), k);
    if (k == 1) { t->c.rip = im; t->act = ACT_JUMP; return 0; }
    return k == 2 ? f(g, t) : noimp(g, t, id, c, s);
}
M(msgSend) { u64 id = A(0); if (!id) { t->c.x[0].q[0] = t->c.x[1].q[0] = 0; t->c.r[RDX] = 0; return 0; } return msg(g, t, id, rq(g, id), A(1)); }
static u64 supercls(Guest *g, u64 c) { int m, r = rcof(g, c, &m); if (r < 0) return rq(g, c + 8); r = O->rc[r].par; return r < 0 ? 0 : m ? O->rc[r].meta : O->rc[r].cls; }
M(msgSuper) { u64 s = A(0), id = LD(s, 8), c = supercls(g, LD(s + 8, 8)); t->c.r[RDI] = id; return msg(g, t, id, c, A(1)); }
static u64 stret(Guest *g, Thr *t, int sup) {
    u64 bf = A(0), id = A(1), c, s = A(2), im; HFn f;
    if (!id) { for (int i = 0; i < 4; i++) STO(bf + i * 8, 0, 8); return bf; }
    if (sup) { c = supercls(g, LD(id + 8, 8)); id = LD(id, 8); t->c.r[RSI] = id; } else c = rq(g, id);
    int k = find(g, c, s, &im, &f);
    if (k == 1) { t->c.rip = im; t->act = ACT_JUMP; return 0; }
    if (!k) { noimp(g, t, id, c, s); for (int i = 0; i < 4; i++) STO(bf + i * 8, 0, 8); return bf; }
    t->c.r[RDI] = id; t->c.r[RSI] = s; t->c.r[RDX] = t->c.r[RCX]; t->c.r[RCX] = t->c.r[R8]; t->c.r[R8] = t->c.r[R9];
    f(g, t);
    if (t->act != ACT_RET) return 0;
    for (int i = 0; i < 4; i++) { union { double d; u64 u; } x = {O->ret[i]}; STO(bf + i * 8, x.u, 8); }
    return bf;
}
M(msgStret) { return stret(g, t, 0); }
M(msgSuperStret) { return stret(g, t, 1); }
static u64 call(Guest *g, Thr *t, u64 id, const char *s, u64 a1, int again) {     /* async: program or host method, then retry the caller */
    u64 im = imp_(g, id, s), a[3] = {id, sel(g, s), a1};
    if (!im) return 0;
    g_call(g, t, im, a, 3, again ? g_again : 0, 0);
    return 1;
}
static double dsync(Guest *g, Thr *t, u64 id, const char *s, double def) { u64 im = imp_(g, id, s), a[2] = {id, sel(g, s)}; if (!im) return def; return (double)(u8)g_call_sync(g, t, im, a, 2); }

/* ---------------------------------------------------------------- runtime functions */
static u64 hsend(Guest *g, Thr *t, const char *s) { t->c.r[RSI] = sel(g, s); return c_msgSend(g, t); }
M(o_alloc) { return hsend(g, t, "alloc"); }
static u64 ai_k(Guest *g, Thr *t, u64 r, u64 *cx) { (void)cx; t->c.r[RDI] = r; u64 im; HFn f; if (!r) return 0; int k = find(g, rq(g, r), sel(g, "init"), &im, &f); u64 a[2] = {r, sel(g, "init")}; if (k == 1) return g_call(g, t, im, a, 2, 0, 0); t->c.r[RSI] = a[1]; return f ? f(g, t) : r; }
M(o_allocinit) { u64 c = A(0); if (!c) return 0; u64 im; HFn f; int k = find(g, rq(g, c), sel(g, "alloc"), &im, &f); u64 a[2] = {c, sel(g, "alloc")}, cx[4] = {0}; if (k == 1) return g_call(g, t, im, a, 2, ai_k, cx); t->c.r[RSI] = a[1]; return ai_k(g, t, f(g, t), cx); }
M(o_class) { u64 id = A(0); int m; if (!id) return 0; if (rcof(g, id, &m) >= 0) return id; for (int i = 0; i < O->ngc; i++) if (O->gc[i].addr == id) return id; (void)t; return rq(g, id); }
M(o_iskind) { (void)t; return A(0) ? (u64)kindof(g, rq(g, A(0)), A(1)) : 0; }
M(o_responds) { (void)t; return (u64)responds(g, A(0), A(1)); }
M(o_retain) { (void)t; return retain(g, A(0)); }
M(o_release) { release(g, t, A(0)); return 0; }
M(o_autorelease) { (void)t; return autor(g, A(0)); }
M(o_retauto) { (void)t; return autor(g, retain(g, A(0))); }
M(o_storestrong) { u64 p = A(0), v = A(1), o = LD(p, 8); v = retain(g, v); STO(p, v, 8); release(g, t, o); return 0; }
M(o_push) { (void)t; return (u64)O->npool + 1; }
M(o_pop) { drain(g, t, (int)A(0) - 1); return 0; }
static void setweak(Guest *g, u64 p, u64 v) { int i = 0; for (; i < O->nweak; i++) if (O->weak[i][0] == p) break; if (!v || !own(g, v)) { if (i < O->nweak) { O->weak[i][0] = O->weak[--O->nweak][0]; O->weak[i][1] = O->weak[O->nweak][1]; } } else if (i < 512) { O->weak[i][0] = p; O->weak[i][1] = v; if (i == O->nweak) O->nweak++; } }
M(o_storeweak) { u64 p = A(0), v = A(1); setweak(g, p, v); STO(p, v, 8); return v; }
M(o_loadweakr) { return retain(g, LD(A(0), 8)); }
M(o_loadweak) { return autor(g, retain(g, LD(A(0), 8))); }
M(o_destroyweak) { setweak(g, A(0), 0); STO(A(0), 0, 8); return 0; }
M(o_copyweak) { u64 v = LD(A(1), 8); setweak(g, A(0), v); STO(A(0), v, 8); return 0; }
M(o_setprop) { u64 p = A(0) + A(2), v = A(3) , o; if (g->fnname[(t->c.rip - THUNK_BASE) / 16][16] == '_') { p = A(0) + A(3); v = A(2); } o = LD(p, 8); v = retain(g, v); STO(p, v, 8); release(g, t, o); return 0; }
M(o_getprop) { return LD(A(0) + A(2), 8); }
M(o_getclass) { char n[80]; g_s(g, t, A(0), n, 80); for (int i = 0; i < O->ngc; i++) if (!scmp(O->gc[i].n, n)) return O->gc[i].addr; for (int i = 0; i < NHC; i++) if (!scmp(hcs[i].n, n)) return O->rc[rcget(g, n)].cls; return 0; }
M(o_sel) { char n[128]; g_s(g, t, A(0), n, 128); return sel(g, n); }
M(o_throw) { Sb s = {0}; mac_desc(g, t, A(0), &s); g_die(g, "it threw an exception: %s", s.b ? s.b : "?"); kfree(s.b); return 0; }
M(o_nop) { UN; return 0; }
M(o_mut) { UN; g_die(g, "it changed a collection while looping over it"); return 0; }
/* blocks: {isa, flags, reserved, invoke, descriptor, captures...} */
static u64 bcopy_(Guest *g, Thr *t, u64 b) {
    if (!b) return 0;
    u32 f = rd(g, b + 8);
    if (f & (1 << 28)) return b;                                      /* global block */
    if (f & (1 << 24)) { u32 n = f + 2; sp_poke(&g->sp, b + 8, &n, 4); return b; }
    u64 d = rq(g, b + 24), z = rq(g, d + 8), p = g_alloc(g, z);
    for (u64 i = 0; i < z; i += 8) { u64 v = rq(g, b + i); sp_poke(&g->sp, p + i, &v, z - i < 8 ? z - i : 8); }
    f = (f & ~0xFFFFu) | (1 << 24) | 2;
    sp_poke(&g->sp, p + 8, &f, 4);
    if (f & (1 << 25)) { u64 a[2] = {p, b}; g_call_sync(g, t, rq(g, d + 16), a, 2); }
    return p;
}
static void brel(Guest *g, Thr *t, u64 b) { u32 f = rd(g, b + 8); if (!b || !(f & (1 << 24))) return; if ((f & 0xFFFE) > 2) { f -= 2; sp_poke(&g->sp, b + 8, &f, 4); return; } if (f & (1 << 25)) g_call_sync(g, t, rq(g, rq(g, b + 24) + 24), &b, 1); g_mfree(g, b); }
M(b_copy) { return bcopy_(g, t, A(0)); }
M(b_release) { brel(g, t, A(0)); return 0; }
M(b_assign) {
    u64 d = A(0), s = A(1); u32 f = (u32)A(2) & 31;
    if (f == 3) STO(d, retain(g, s), 8);
    else if (f == 7) STO(d, bcopy_(g, t, s), 8);
    else if (f == 8) {                                                /* __block variable: {isa, forwarding, flags, size, ...} */
        u64 fw = LD(s + 8, 8); u32 bf = (u32)LD(fw + 16, 4);
        if (bf & (1 << 24)) { STO(fw + 16, bf + 2, 4); STO(d, fw, 8); return 0; }
        u32 z = (u32)LD(s + 20, 4); u64 p = g_alloc(g, z);
        for (u32 i = 0; i < z; i += 4) STO(p + i, LD(s + i, 4), 4);
        STO(p + 8, p, 8); STO(s + 8, p, 8); STO(p + 16, bf | (1 << 24) | 4, 4);
        STO(d, p, 8);
    } else STO(d, s, 8);
    return 0;
}
M(b_dispose) { u32 f = (u32)A(1) & 31; if (f == 3) release(g, t, A(0)); else if (f == 7) brel(g, t, A(0)); return 0; }
M(d_async) { if (O->nblk < 64) { O->blk[O->nblk] = bcopy_(g, t, A(1)); O->blkt[O->nblk++] = 0; } return 0; }
M(d_sync) { u64 b = A(1); return g_call(g, t, LD(b + 16, 8), &b, 1, 0, 0); }
M(d_after) { if (O->nblk < 64) { O->blk[O->nblk] = bcopy_(g, t, A(2)); O->blkt[O->nblk++] = A(0); } return 0; }
M(d_time) { UN; return (A(0) ? A(0) : plat_ns()) + A(1); }
M(d_queue) { UN; return 0x7A7A00; }

/* ---------------------------------------------------------------- Foundation */
M(alloc) { (void)t; return alloc(g, A(0)); }
M(new) { return c_o_allocinit(g, t); }
M(self) { UN; return A(0); }
M(class) { (void)t; return c_o_class(g, t); }
M(superclass) { return supercls(g, c_o_class(g, t)); }
M(retcount) { return LD(A(0) - 8, 8); }
M(dealloc) { u64 id = A(0), a[2] = {id, 0}, c = rq(g, id); if (!own(g, id)) return 0; for (; c && isg(g, c); c = rq(g, c + 8)) { u64 d = mlist(g, rq(g, ro(g, c) + 32), ".cxx_destruct"); if (d) g_call_sync(g, t, d, a, 2); } destroy(g, t, id); return 0; }
static int eq(Guest *g, u64 a, u64 b) { if (a == b) return 1; if (!a || !b) return 0; int k = hkind(g, rq(g, a)), j = hkind(g, rq(g, b)); if (k != j) return 0; if (k == K_STR) return !scmp(S(g, a), S(g, b)); Ob *x = ob(g, a), *y = ob(g, b); if (!x || !y) return 0; if (k == K_NUM) return nd(x) == nd(y); if (k == K_ARR) { if (x->n != y->n) return 0; for (int i = 0; i < x->n; i++) if (!eq(g, x->v[i], y->v[i])) return 0; return 1; } return 0; }
M(isEqual) { (void)t; return (u64)eq(g, A(0), A(2)); }
M(hash) { (void)t; if (hkind(g, rq(g, A(0))) == K_STR) { u64 h = 5381; for (const char *s = S(g, A(0)); *s; s++) h = h * 33 + (u8)*s; return h; } return A(0) >> 4; }
M(description) { Sb s = {0}; mac_desc(g, t, A(0), &s); u64 r = astr(g, s.b ? s.b : ""); kfree(s.b); return r; }
M(isKind) { if (isblk(g, A(0))) return 0; return (u64)kindof(g, rq(g, A(0)), A(2)); (void)t; }
M(isMember) { (void)t; return rq(g, A(0)) == A(2); }
M(respSel) { (void)t; return (u64)responds(g, A(0), A(2)); }
M(perform) { u64 im; HFn f; int k = find(g, rq(g, A(0)), A(2), &im, &f); u64 a[4] = {A(0), A(2), A(3), A(4)}; if (k == 1) return g_call(g, t, im, a, 4, 0, 0); t->c.r[RSI] = a[1]; t->c.r[RDX] = a[2]; t->c.r[RCX] = a[3]; return f ? f(g, t) : 0; }
M(performAfter) { u64 id; Ob *o = mk(g, "NSTimer", &id); o->d[0] = DA(0); o->d[1] = (double)plat_ns() / 1e9 + DA(0); o->a[0] = retain(g, A(0)); o->a[1] = A(2); o->a[4] = 1; o->a[6] = 1; o->a[5] = A(3); if (O->ntm < 64) O->tm[O->ntm++] = id; return 0; }
M(performMain) { u64 id; Ob *o = mk(g, "NSTimer", &id); (void)t; o->a[0] = retain(g, A(0)); o->a[1] = A(2); o->a[4] = 1; o->a[6] = 1; o->a[5] = A(3); if (O->ntm < 64) O->tm[O->ntm++] = id; return 0; }
M(copy) { u64 id = A(0); Ob *o = ob(g, id); (void)t; if (!o) return id; if (o->kind != K_STR && o->kind != K_ARR && o->kind != K_DICT && o->kind != K_SET && o->kind != K_PATH && o->kind != K_DATA && o->kind != K_PARA) return retain(g, id); u64 r; Ob *n = mk(g, o->kind == K_STR ? "NSMutableString" : o->kind == K_ARR ? "NSMutableArray" : o->kind == K_DICT ? "NSMutableDictionary" : o->kind == K_SET ? "NSMutableSet" : o->kind == K_PATH ? "NSBezierPath" : o->kind == K_DATA ? "NSMutableData" : "NSMutableParagraphStyle", &r); if (o->s.b) sb_addn(&n->s, o->s.b, o->s.n); for (int i = 0; i < o->n; i++) push(g, n, o->v[i]); memcpy(n->d, o->d, sizeof o->d); memcpy(n->a, o->a, sizeof o->a); if (o->np) { n->p = kmalloc((u32)o->np * 4); memcpy(n->p, o->p, o->np * 4); n->np = n->cp = o->np; } return r; }
M(mcopystr) { if (ob(g, A(0))) return c_copy(g, t); u64 r; Ob *n = mk(g, "NSMutableString", &r); sets(n, S(g, A(0))); return r; }
/* NSString */
static u64 strcls(Guest *g, u64 c, const char *s) { u64 id = alloc(g, c); Ob *o = ob(g, id); if (o) sb_addn(&o->s, s, slen(s)); return autor(g, id); }
static u64 fmts(Guest *g, Thr *t, u64 f, Va v, Sb *s) { const char *c = S(g, f); u64 p = g_dup(g, t, c); sb_addn(s, "", 0); g_fmt(&v, p, 0, s); g_mfree(g, p); return 0; }
M(s_str) { (void)t; return strcls(g, A(0), ""); }
M(s_fmt) { Sb s = {0}; fmts(g, t, A(2), va_args(g, t, 3, 0), &s); u64 r = strcls(g, A(0), s.b); kfree(s.b); return r; }
M(s_utf8) { char b[1024]; g_s(g, t, A(2), b, 1024); return strcls(g, A(0), b); }
M(s_withs) { (void)t; return strcls(g, A(0), S(g, A(2))); }
M(s_init) { Ob *o = SELF; (void)t; if (o && !o->s.b) sb_addn(&o->s, "", 0); return A(0); }
M(s_initfmt) { Sb s = {0}; Ob *o = SELF; fmts(g, t, A(2), va_args(g, t, 3, 0), &s); if (o) sets(o, s.b); kfree(s.b); return A(0); }
M(s_initutf8) { char b[1024]; g_s(g, t, A(2), b, 1024); if (SELF) sets(SELF, b); return A(0); }
M(s_inits) { (void)t; if (SELF) sets(SELF, S(g, A(2))); return A(0); }
M(s_initdata) { Ob *d = ob(g, A(2)), *o = SELF; (void)t; if (o && d) { sb_addn(&o->s, d->s.b ? d->s.b : "", d->s.n); } return A(0); }
static int u8n(const char *s) { int n = 0; for (; *s; s++) if ((*s & 0xC0) != 0x80) n += (*s & 0xF8) == 0xF0 ? 2 : 1; return n; }
static const char *u8at(const char *s, int i) { while (*s && i > 0) { i -= (*s & 0xF8) == 0xF0 ? 2 : 1; s++; while ((*s & 0xC0) == 0x80) s++; } return s; }
M(s_length) { (void)t; return (u64)u8n(S(g, A(0))); }
M(s_charat) { const u8 *s = (const u8 *)u8at(S(g, A(0)), (int)A(2)); (void)t; return s[0] < 0x80 ? s[0] : s[0] < 0xE0 ? (s[0] & 31) << 6 | (s[1] & 63) : (s[0] & 15) << 12 | (s[1] & 63) << 6 | (s[2] & 63); }
M(s_c) { const char *s = S(g, A(0)); u64 p = g_dup(g, t, s), id; Ob *o = mk(g, "NSObject", &id); o->a[15] = p; autor(g, id); return p; }
M(s_eq) { (void)t; return A(2) && !scmp(S(g, A(0)), S(g, A(2))); }
static int cmps(const char *a, const char *b, int ci) { for (; *a || *b; a++, b++) { int x = (u8)*a, y = (u8)*b; if (ci) { x = lower(x); y = lower(y); } if (x != y) return x < y ? -1 : 1; } return 0; }
M(compare) { Ob *a = SELF, *b = ob(g, A(2)); (void)t; if (a && a->kind == K_NUM && b) return (u64)(i64)(nd(a) < nd(b) ? -1 : nd(a) > nd(b)); if (a && a->kind == K_DATE && b) return (u64)(i64)(a->d[0] < b->d[0] ? -1 : a->d[0] > b->d[0]); return (u64)(i64)cmps(S(g, A(0)), S(g, A(2)), 0); }
M(s_cmpci) { (void)t; return (u64)(i64)cmps(S(g, A(0)), S(g, A(2)), 1); }
M(s_int) { (void)t; return (u64)(i64)katoi(S(g, A(0))); }
static double dparse(const char *s) { double v = 0, f = 1; int n = 0; while (*s == ' ') s++; if (*s == '-') { n = 1; s++; } for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + *s - '0'; if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++) { f *= 10; v = v * 10 + *s - '0'; } v /= f; if ((*s | 32) == 'e') v *= km_pow(10, katoi(s + 1)); return n ? -v : v; }
M(s_double) { gretd(t, dparse(S(g, A(0)))); return 0; }
M(s_float) { gretf(t, (float)dparse(S(g, A(0)))); return 0; }
M(s_bool) { const char *s = S(g, A(0)); (void)t; return (*s | 32) == 'y' || (*s | 32) == 't' || (*s >= '1' && *s <= '9'); }
M(s_app) { Sb b = {0}; (void)t; sb_add(&b, S(g, A(0))); sb_add(&b, S(g, A(2))); u64 r = astr(g, b.b ? b.b : ""); kfree(b.b); return r; }
M(s_appf) { Sb b = {0}; char a[1024]; scpy(a, S(g, A(0)), 1024); fmts(g, t, A(2), va_args(g, t, 3, 0), &b); Sb c = {0}; sb_add(&c, a); sb_add(&c, b.b); u64 r = astr(g, c.b); kfree(b.b); kfree(c.b); return r; }
M(s_apps) { (void)t; if (SELF) sb_add(&SELF->s, S(g, A(2))); return 0; }
M(s_appsf) { Sb b = {0}; fmts(g, t, A(2), va_args(g, t, 3, 0), &b); if (SELF) sb_add(&SELF->s, b.b); kfree(b.b); return 0; }
M(s_set) { (void)t; if (SELF) sets(SELF, S(g, A(2))); return 0; }
static u64 casec(Guest *g, u64 id, int up) { Sb b = {0}; sb_add(&b, S(g, id)); for (char *p = b.b; p && *p; p++) { if (up == 1 && *p >= 'a' && *p <= 'z') *p -= 32; if (!up) *p = (char)lower(*p); if (up == 2 && *p >= 'a' && *p <= 'z' && (p == b.b || p[-1] == ' ')) *p -= 32; } u64 r = astr(g, b.b ? b.b : ""); kfree(b.b); return r; }
M(s_upper) { (void)t; return casec(g, A(0), 1); }
M(s_lower) { (void)t; return casec(g, A(0), 0); }
M(s_cap) { (void)t; return casec(g, A(0), 2); }
static u64 sub(Guest *g, u64 id, int a, int n) { const char *s = S(g, id), *p = u8at(s, a), *e = n < 0 ? p + slen(p) : u8at(p, n); Sb b = {0}; sb_addn(&b, p, (int)(e - p)); u64 r = astr(g, b.b ? b.b : ""); kfree(b.b); return r; }
M(s_from) { (void)t; return sub(g, A(0), (int)A(2), -1); }
M(s_to) { (void)t; return sub(g, A(0), 0, (int)A(2)); }
M(s_range) { (void)t; return sub(g, A(0), (int)A(2), (int)A(3)); }
M(s_rangeof) { const char *s = S(g, A(0)), *n = S(g, A(2)), *p = *n ? sstr(s, n) : 0; if (!p) { t->c.r[RDX] = 0; return 0x7FFFFFFFFFFFFFFFull; } int k = 0; for (const char *q = s; q < p; q++) k += (*q & 0xC0) != 0x80; t->c.r[RDX] = (u64)u8n(n); return (u64)k; }
M(s_contains) { (void)t; return sstr(S(g, A(0)), S(g, A(2))) != 0; }
M(s_prefix) { (void)t; return (u64)starts(S(g, A(0)), S(g, A(2))); }
M(s_suffix) { const char *a = S(g, A(0)), *b = S(g, A(2)); int n = slen(a), k = slen(b); (void)t; return n >= k && !scmp(a + n - k, b); }
M(s_replace) { const char *s = S(g, A(0)), *f = S(g, A(2)), *r = S(g, A(3)); int n = slen(f); Sb b = {0}; (void)t; sb_addn(&b, "", 0); while (*s) { if (n && starts(s, f)) { sb_add(&b, r); s += n; } else sb_addn(&b, s++, 1); } u64 id = astr(g, b.b); kfree(b.b); return id; }
M(s_split) { const char *s = S(g, A(0)), *d = S(g, A(2)); int n = slen(d); u64 id; Ob *o = mk(g, "NSMutableArray", &id); (void)t; for (;;) { const char *p = n ? sstr(s, d) : 0; Sb b = {0}; sb_addn(&b, s, p ? (int)(p - s) : slen(s)); u64 x = str(g, b.b ? b.b : ""); kfree(b.b); push(g, o, x); release(g, t, x); if (!p) break; s = p + n; } return autor(g, id); }
M(s_trim) { const char *s = S(g, A(0)); (void)t; while (*s == ' ' || (*s >= 9 && *s <= 13)) s++; int n = slen(s); while (n && (s[n - 1] == ' ' || (s[n - 1] >= 9 && s[n - 1] <= 13))) n--; Sb b = {0}; sb_addn(&b, s, n); u64 r = astr(g, b.b ? b.b : ""); kfree(b.b); return r; }
M(s_lastpath) { const char *s = S(g, A(0)), *l = s; (void)t; for (; *s; s++) if (*s == '/' && s[1]) l = s + 1; return astr(g, l); }
M(s_addpath) { char b[600]; const char *a = S(g, A(0)); int n = slen(a); (void)t; fmt(b, 600, "%s%s%s", a, n && a[n - 1] != '/' ? "/" : "", S(g, A(2))); return astr(g, b); }
M(s_data) { u64 id; Ob *o = mk(g, "NSMutableData", &id); const char *s = S(g, A(0)); (void)t; sb_addn(&o->s, s, slen(s)); return autor(g, id); }
M(s_file) { int f = g_path(g, S(g, A(2)), 0, 0); (void)t; if (f <= 0 || fs[f].dir) return 0; u64 id; Ob *o = mk(g, "NSString", &id); sb_addn(&o->s, fs[f].data ? fs[f].data : "", fs[f].len); return autor(g, id); }
M(s_write) { const char *s = S(g, A(0)); int f = g_path(g, S(g, A(2)), 0, 0); (void)t; if (f < 0) f = g_mk(g, S(g, A(2)), 0); if (f <= 0) return 0; fs_trunc(f, 0); fs_write(f, 0, s, (u32)slen(s)); return 1; }
M(d_len) { (void)t; return SELF ? (u64)SELF->s.n : 0; }
M(d_bytes) { Ob *o = SELF; (void)t; if (!o) return 0; if (!o->a[0]) { o->a[0] = g_alloc(g, (u64)o->s.n + 1); sp_poke(&g->sp, o->a[0], o->s.b, o->s.n); } return o->a[0]; }
/* NSNumber */
#define NM(n, e, isd) M(n) { (void)t; return num(g, isd == 1 ? e : 0, isd == 1 ? 0 : (i64)(e), isd); }
NM(n_int, (i32)A(2), 0) NM(n_long, (i64)A(2), 0) NM(n_bool, A(2) & 255 ? 1 : 0, 2) NM(n_double, DA(0), 1) NM(n_float, t->c.x[0].f[0], 1) NM(n_uint, (u32)A(2), 0)
M(n_i) { Ob *o = SELF; (void)t; return !o ? 0 : o->a[1] == 1 ? (u64)(i64)o->d[0] : o->a[0]; }
M(n_b) { Ob *o = SELF; (void)t; return o && nd(o) != 0; }
M(n_d) { gretd(t, SELF ? nd(SELF) : 0); return 0; }
M(n_f) { gretf(t, SELF ? (float)nd(SELF) : 0); return 0; }
/* arrays, sets, dictionaries */
static u64 mkc(Guest *g, u64 c) { return alloc(g, c); }
M(c_new) { (void)t; return autor(g, mkc(g, A(0))); }
M(a_objs) { u64 id = mkc(g, A(0)); Ob *o = ob(g, id); for (u64 i = 0; i < A(3); i++) push(g, o, LD(A(2) + i * 8, 8)); return autor(g, id); }
static u64 vlist(Guest *g, Thr *t, u64 id) { Ob *o = ob(g, id); if (!A(2)) return id; push(g, o, A(2)); for (int i = 3; i < 200; i++) { u64 v = i < 6 ? A(i) : LD(t->c.r[RSP] + 8 + (i - 6) * 8, 8); if (!v) break; push(g, o, v); } return id; }
M(a_list) { return autor(g, vlist(g, t, mkc(g, A(0)))); }
M(a_ilist) { return vlist(g, t, A(0)); }
M(a_with) { u64 id = mkc(g, A(0)); (void)t; push(g, ob(g, id), A(2)); return autor(g, id); }
M(a_witha) { u64 id = mkc(g, A(0)); Ob *s = ob(g, A(2)); (void)t; for (int i = 0; s && i < s->n; i++) push(g, ob(g, id), s->v[i]); return autor(g, id); }
M(a_inita) { Ob *s = ob(g, A(2)); (void)t; for (int i = 0; s && i < s->n; i++) push(g, SELF, s->v[i]); return A(0); }
M(a_count) { Ob *o = SELF; (void)t; return !o ? 0 : (u64)(o->kind == K_DICT ? o->n / 2 : o->n); }
M(a_at) { Ob *o = SELF; (void)t; if (!o || A(2) >= (u64)o->n) { g_die(g, "it threw an exception: index %u beyond bounds [0 .. %d]", (u32)A(2), o ? o->n - 1 : -1); return 0; } return o->v[A(2)]; }
M(a_first) { Ob *o = SELF; (void)t; return o && o->n ? o->v[0] : 0; }
M(a_last) { Ob *o = SELF; (void)t; return o && o->n ? o->v[o->n - 1] : 0; }
M(a_add) { Ob *o = SELF; (void)t; if (!A(2)) { g_die(g, "it threw an exception: tried to add nil to a collection"); return 0; } if (o && o->kind == K_SET) for (int i = 0; i < o->n; i++) if (eq(g, o->v[i], A(2))) return 0; push(g, o, A(2)); return 0; }
M(a_adda) { Ob *s = ob(g, A(2)); (void)t; for (int i = 0, n = s ? s->n : 0; i < n; i++) push(g, SELF, s->v[i]); return 0; }
static void delat(Guest *g, Thr *t, Ob *o, int i, int n) { if (!o || i < 0 || i + n > o->n) return; for (int k = 0; k < n; k++) release(g, t, o->v[i + k]); memmove(o->v + i, o->v + i + n, (o->n - i - n) * 8); o->n -= n; }
M(a_ins) { Ob *o = SELF; int i = (int)A(3); (void)t; if (!o || i > o->n) return 0; push(g, o, A(2)); u64 v = o->v[o->n - 1]; memmove(o->v + i + 1, o->v + i, (o->n - 1 - i) * 8); o->v[i] = v; return 0; }
M(a_delat) { delat(g, t, SELF, (int)A(2), 1); return 0; }
M(a_dellast) { if (SELF) delat(g, t, SELF, SELF->n - 1, 1); return 0; }
M(a_clear) { if (SELF) delat(g, t, SELF, 0, SELF->n); return 0; }
static int idx(Guest *g, Ob *o, u64 v) { for (int i = 0; o && i < o->n; i++) if (eq(g, o->v[i], v)) return i; return -1; }
M(a_del) { Ob *o = SELF; int i; while ((i = idx(g, o, A(2))) >= 0) delat(g, t, o, i, 1); return 0; }
M(a_index) { int i = idx(g, SELF, A(2)); (void)t; return i < 0 ? 0x7FFFFFFFFFFFFFFFull : (u64)i; }
M(a_has) { (void)t; return idx(g, SELF, A(2)) >= 0; }
M(a_setat) { Ob *o = SELF; u64 v, i; if (g->os && seln(g, A(1))[0] == 'r') { i = A(2); v = A(3); } else { v = A(2); i = A(3); } if (!o || i > (u64)o->n) return 0; if (i == (u64)o->n) { push(g, o, v); return 0; } retain(g, v); release(g, t, o->v[i]); o->v[i] = v; return 0; }
M(a_xchg) { Ob *o = SELF; u64 i = A(2), j = A(3); (void)t; if (o && i < (u64)o->n && j < (u64)o->n) { u64 x = o->v[i]; o->v[i] = o->v[j]; o->v[j] = x; } return 0; }
M(a_join) { Ob *o = SELF; Sb b = {0}; char d[128]; scpy(d, S(g, A(2)), 128); sb_addn(&b, "", 0); for (int i = 0; o && i < o->n; i++) { if (i) sb_add(&b, d); mac_desc(g, t, o->v[i], &b); } u64 r = astr(g, b.b); kfree(b.b); return r; }
M(a_enum) { u64 s = A(2), bf = A(3), n = A(4), st = LD(s, 8); Ob *o = SELF; int k = 0, dk = o && o->kind == K_DICT ? 2 : 1; if (!o) return 0; for (; (u64)k < n && (int)st * dk < o->n; k++, st++) STO(bf + k * 8, o->v[st * dk], 8); STO(s, st, 8); STO(s + 8, bf, 8); STO(s + 16, A(0), 8); return (u64)k; }
static u64 sorted(Guest *g, Thr *t, u64 id, u64 blk, u64 sl, int inplace) {
    Ob *s = ob(g, id);
    u64 r = id;
    if (!s) return 0;
    if (!inplace) { mk(g, "NSMutableArray", &r); for (int i = 0; i < s->n; i++) push(g, ob(g, r), s->v[i]); autor(g, r); s = ob(g, r); }
    for (int gap = s->n / 2; gap > 0; gap /= 2) for (int i = gap; i < s->n; i++) for (int j = i - gap; j >= 0 && !g->dead; j -= gap) {
        i64 c;
        u64 x = s->v[j], y = s->v[j + gap];
        if (blk) { u64 a[3] = {blk, x, y}; c = (i64)g_call_sync(g, t, rq(g, blk + 16), a, 3); }
        else { u64 im; HFn f; u64 a[3] = {x, sl, y}; if (find(g, rq(g, x), sl, &im, &f) == 1) c = (i64)g_call_sync(g, t, im, a, 3); else { Cpu sv = t->c; t->c.r[RDI] = x; t->c.r[RSI] = sl; t->c.r[RDX] = y; c = f ? (i64)f(g, t) : 0; t->c = sv; } }
        if (c <= 0) break;
        s->v[j] = y; s->v[j + gap] = x;
    }
    return r;
}
M(a_sortb) { return sorted(g, t, A(0), A(2), 0, 0); }
M(a_sorts) { return sorted(g, t, A(0), 0, A(2), 0); }
M(a_msortb) { sorted(g, t, A(0), A(2), 0, 1); return 0; }
M(a_msorts) { sorted(g, t, A(0), 0, A(2), 1); return 0; }
M(a_each) { Ob *o = SELF; u64 b = A(2), st = g_alloc(g, 16); STO(st, 0, 8); for (int i = 0; o && i < o->n && !g->dead; i++) { u64 a[4] = {b, o->v[i], (u64)i, st}; g_call_sync(g, t, LD(b + 16, 8), a, 4); if (LD(st, 1)) break; } g_mfree(g, st); return 0; }
M(di_each) { Ob *o = SELF; u64 b = A(2), st = g_alloc(g, 16); STO(st, 0, 8); for (int i = 0; o && i + 1 < o->n && !g->dead; i += 2) { u64 a[4] = {b, o->v[i], o->v[i + 1], st}; g_call_sync(g, t, LD(b + 16, 8), a, 4); if (LD(st, 1)) break; } g_mfree(g, st); return 0; }
static u64 dget(Guest *g, Ob *o, u64 k) { for (int i = 0; o && i + 1 < o->n; i += 2) if (eq(g, o->v[i], k)) return o->v[i + 1]; return 0; }
static void dset(Guest *g, Thr *t, Ob *o, u64 k, u64 v) { for (int i = 0; o && i + 1 < o->n; i += 2) if (eq(g, o->v[i], k)) { if (!v) { delat(g, t, o, i, 2); return; } retain(g, v); release(g, t, o->v[i + 1]); o->v[i + 1] = v; return; } if (v) { push(g, o, k); push(g, o, v); } }
M(di_get) { (void)t; return dget(g, SELF, A(2)); }
M(di_set) { dset(g, t, SELF, A(3), A(2)); return 0; }
M(di_del) { dset(g, t, SELF, A(2), 0); return 0; }
M(di_objs) { u64 id = mkc(g, A(0)); for (u64 i = 0; i < A(4); i++) dset(g, t, ob(g, id), LD(A(3) + i * 8, 8), LD(A(2) + i * 8, 8)); return autor(g, id); }
M(di_list) { u64 id = mkc(g, A(0)); Ob *l = ob(g, vlist(g, t, autor(g, mkc(g, O->rc[rcget(g, "NSMutableArray")].cls)))); for (int i = 0; l && i + 1 < l->n; i += 2) dset(g, t, ob(g, id), l->v[i + 1], l->v[i]); return autor(g, id); }
M(di_one) { u64 id = mkc(g, A(0)); dset(g, t, ob(g, id), A(3), A(2)); return autor(g, id); }
static u64 dpart(Guest *g, Ob *o, int k) { u64 id; Ob *a = mk(g, "NSMutableArray", &id); for (int i = k; o && i < o->n; i += 2) push(g, a, o->v[i]); return autor(g, id); }
M(di_keys) { (void)t; return dpart(g, SELF, 0); }
M(di_vals) { (void)t; return dpart(g, SELF, 1); }
static u64 shared(Guest *g, const char *c) { int i = rcget(g, c); if (!O->rc[i].shared) O->rc[i].shared = alloc(g, O->rc[i].cls); return O->rc[i].shared; }
M(shared) { int m, i = rcof(g, A(0), &m); (void)t; if (i < 0) return 0; return shared(g, O->rc[i].name); }
M(ud_int) { Ob *o = ob(g, dget(g, SELF, A(2))); (void)t; return o ? (u64)(i64)nd(o) : 0; }
M(ud_setint) { dset(g, t, SELF, A(3), num(g, 0, (i64)A(2), 0)); return 0; }
M(date) { u64 id; Ob *o = mk(g, "NSDate", &id); (void)t; o->d[0] = (double)g_epoch() + (double)(plat_ns() % 1000000000) / 1e9 - 978307200.0; return autor(g, id); }
M(date_1970) { gretd(t, SELF ? SELF->d[0] + 978307200.0 : 0); return 0; }
M(date_ref) { gretd(t, SELF && SELF->kind == K_DATE ? SELF->d[0] : (double)plat_ns() / 1e9); return 0; }
M(date_since) { Ob *b = ob(g, A(2)); gretd(t, SELF && b ? SELF->d[0] - b->d[0] : 0); return 0; }
M(date_now) { c_date(g, t); double n = ob(g, O->pool[O->npool - 1])->d[0]; gretd(t, SELF ? SELF->d[0] - n : 0); return 0; }
M(uptime) { (void)g; gretd(t, (double)plat_ns() / 1e9); return 0; }
M(pi_args) { u64 id; Ob *o = mk(g, "NSMutableArray", &id); char b[200]; for (int i = 0; i < g->argc; i++) { g_s(g, t, LD(g->argv + i * 8, 8), b, 200); push(g, o, astr(g, b)); } return autor(g, id); }
M(pi_name) { (void)t; return astr(g, g->name); }
M(bundlepath) { char p[160]; scpy(p, g->exe, 160); (void)t; char *a = (char *)sstr(p, ".app/"); if (a) a[4] = 0; return astr(g, p); }
M(respath) { char p[260]; scpy(p, g->exe, 160); char *a = (char *)sstr(p, ".app/"); int n; (void)t; if (a) { a[4] = 0; n = slen(p); fmt(p + n, 260 - n, "/Contents/Resources/%s%s%s", S(g, A(2)), A(3) ? "." : "", S(g, A(3))); } else return 0; return fs_resolve(p, 0) > 0 ? astr(g, p) : 0; }
M(fm_exists) { (void)t; return g_path(g, S(g, A(2)), 0, 0) >= 0; }
M(fm_list) { int d = g_path(g, S(g, A(2)), 0, 0); u64 id; (void)t; if (d < 0) return 0; Ob *o = mk(g, "NSMutableArray", &id); for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == d) push(g, o, astr(g, fs[i].name)); return autor(g, id); }
M(fm_home) { (void)t; return astr(g, "/Users/clawd"); }
M(nslog) { Sb s = {0}; char b[80]; int h, m, x; fmts(g, t, A(0), va_args(g, t, 1, 0), &s); rtc_time(&h, &m, &x); fmt(b, 80, "%02d:%02d:%02d %s: ", h, m, x, g->name); g_out(g, b, slen(b)); g_out(g, s.b, s.n); g_out(g, "\n", 1); kfree(s.b); return 0; }
M(clsfromstr) { const char *n = S(g, A(0)); (void)t; for (int i = 0; i < O->ngc; i++) if (!scmp(O->gc[i].n, n)) return O->gc[i].addr; for (int i = 0; i < NHC; i++) if (!scmp(hcs[i].n, n)) return O->rc[rcget(g, n)].cls; return 0; }
M(strfromcls) { char b[80]; (void)t; cname(g, A(0), b, 80); return astr(g, b); }
M(strfromsel) { (void)t; return astr(g, seln(g, A(0))); }
M(selfromstr) { (void)t; return sel(g, S(g, A(0))); }
/* notifications */
M(nc_add) { (void)t; if (O->nobs < 128) { u64 *o = O->obs[O->nobs++]; o[0] = A(2); o[1] = A(3); o[2] = A(4) ? retain(g, A(4)) : 0; o[3] = A(5); } return 0; }
M(nc_rem) { (void)t; for (int i = 0; i < O->nobs; i++) if (O->obs[i][0] == A(2)) { for (int j = 0; j < 4; j++) O->obs[i][j] = O->obs[O->nobs - 1][j]; O->nobs--; i--; } return 0; }
static void postn(Guest *g, Thr *t, u64 name, u64 obj, u64 info) { u64 id; Ob *n = mk(g, "NSNotification", &id); n->a[0] = retain(g, name); n->a[1] = obj; n->a[3] = info ? retain(g, info) : 0; autor(g, id); for (int i = 0; i < O->nobs && !g->dead; i++) { u64 *o = O->obs[i]; if ((o[2] && !eq(g, o[2], name)) || (o[3] && o[3] != obj)) continue; u64 im; HFn f; if (find(g, rq(g, o[0]), o[1], &im, &f) == 1) { u64 a[3] = {o[0], o[1], id}; g_call_sync(g, t, im, a, 3); } } }
M(nc_post) { postn(g, t, A(2), A(3), A(4)); return 0; }
M(f0) { (void)t; return SELF ? SELF->a[0] : 0; }
M(f1) { (void)t; return SELF ? SELF->a[1] : 0; }
M(f2) { (void)t; return SELF ? SELF->a[2] : 0; }
M(f3) { (void)t; return SELF ? SELF->a[3] : 0; }
M(f4) { (void)t; return SELF ? SELF->a[4] : 0; }
M(ex_new) { u64 id = alloc(g, A(0)); Ob *o = ob(g, id); (void)t; o->a[0] = retain(g, A(2)); o->a[2] = retain(g, A(3)); return autor(g, id); }
M(ex_raisef) { Sb s = {0}; fmts(g, t, A(3), va_args(g, t, 4, 0), &s); g_die(g, "it threw an exception: %s", s.b); kfree(s.b); return 0; }
M(ex_raise) { t->c.r[RDI] = A(0); return c_o_throw(g, t); }
/* timers */
static u64 mktimer(Guest *g, Thr *t, u64 tgt, u64 sl, u64 blk, u64 info, int rep) { u64 id; Ob *o = mk(g, "NSTimer", &id); o->d[0] = DA(0) < 0.001 ? 0.001 : DA(0); o->d[1] = (double)plat_ns() / 1e9 + o->d[0]; o->a[0] = retain(g, tgt); o->a[1] = sl; o->a[2] = blk ? bcopy_(g, t, blk) : 0; o->a[3] = (u64)rep; o->a[4] = 1; o->a[5] = info ? retain(g, info) : 0; return id; }
static u64 addtm(Guest *g, u64 id) { for (int i = 0; i < O->ntm; i++) if (O->tm[i] == id) return 0; if (O->ntm < 64) O->tm[O->ntm++] = retain(g, id); return 0; }
M(tm_sched) { u64 id = mktimer(g, t, A(2), A(3), 0, A(4), (int)A(5) & 255); addtm(g, id); return autor(g, id); }
M(tm_schedb) { u64 id = mktimer(g, t, 0, 0, A(3), 0, (int)A(2) & 255); addtm(g, id); return autor(g, id); }
M(tm_make) { return autor(g, mktimer(g, t, A(2), A(3), 0, A(4), (int)A(5) & 255)); }
M(tm_makeb) { return autor(g, mktimer(g, t, 0, 0, A(3), 0, (int)A(2) & 255)); }
M(tm_inval) { (void)t; if (SELF) SELF->a[4] = 0; return 0; }
M(tm_info) { (void)t; return SELF ? SELF->a[5] : 0; }
M(rl_add) { (void)t; return addtm(g, A(2)); }

/* ---------------------------------------------------------------- colours, fonts, geometry */
static u64 color(Guest *g, double r, double gg, double b, double a) { u64 id; Ob *o = mk(g, "NSColor", &id); o->d[0] = r; o->d[1] = gg; o->d[2] = b; o->d[3] = a; return autor(g, id); }
static u32 crgb(Guest *g, u64 id, u32 def, int *al) { Ob *o = ob(g, id); *al = 255; if (!o) return def; if (o->kind != K_COLOR) return def; double v[4]; for (int i = 0; i < 4; i++) v[i] = o->d[i] < 0 ? 0 : o->d[i] > 1 ? 1 : o->d[i]; *al = (int)(v[3] * 255 + 0.5); return (u32)(v[0] * 255 + 0.5) << 16 | (u32)(v[1] * 255 + 0.5) << 8 | (u32)(v[2] * 255 + 0.5); }
M(col_rgb) { (void)A(0); return color(g, DA(0), DA(1), DA(2), DA(3)); }
M(col_white) { return color(g, DA(0), DA(0), DA(0), DA(1)); }
static double hx(double h, double s, double v, int n) { double k = km_fmod(n + h * 6, 6), a = k < 4 - k ? k : 4 - k; if (a > 1) a = 1; if (a < 0) a = 0; return v - v * s * a; }
M(col_hsb) { double h = DA(0), s = DA(1), v = DA(2); return color(g, hx(h, s, v, 5), hx(h, s, v, 3), hx(h, s, v, 1), DA(3)); }
M(col_named) {
    static const struct { const char *n; u32 c; int a; } cs[] = {{"black", 0, 255}, {"white", 0xFFFFFF, 255}, {"red", 0xFF0000, 255}, {"green", 0x00FF00, 255}, {"blue", 0x0000FF, 255}, {"yellow", 0xFFFF00, 255}, {"orange", 0xFF8000, 255}, {"purple", 0x800080, 255}, {"brown", 0x996633, 255}, {"cyan", 0x00FFFF, 255}, {"magenta", 0xFF00FF, 255}, {"gray", 0x808080, 255}, {"grey", 0x808080, 255}, {"lightGray", 0xAAAAAA, 255}, {"darkGray", 0x555555, 255}, {"clear", 0, 0}, {"systemRed", 0xFF3B30, 255}, {"systemGreen", 0x28CD41, 255}, {"systemBlue", 0x007AFF, 255}, {"systemOrange", 0xFF9500, 255}, {"systemYellow", 0xFFCC00, 255}, {"systemPink", 0xFF2D55, 255}, {"systemPurple", 0xAF52DE, 255}, {"systemTeal", 0x59ADC4, 255}, {"systemIndigo", 0x5856D6, 255}, {"systemBrown", 0xA2845E, 255}, {"systemGray", 0x8E8E93, 255}, {"label", 0x1D1D1F, 255}, {"secondaryLabel", 0x6E6E73, 255}, {"tertiaryLabel", 0xA0A0A5, 255}, {"text", 0x1D1D1F, 255}, {"textBackground", 0xFFFFFF, 255}, {"controlText", 0x1D1D1F, 255}, {"control", 0xFFFFFF, 255}, {"controlBackground", 0xFFFFFF, 255}, {"windowBackground", 0xECECEC, 255}, {"controlAccent", 0xD97757, 255}, {"separator", 0xD0D0D0, 255}, {"grid", 0xE0E0E0, 255}, {"selectedControl", 0xF3CDBF, 255}, {"selectedTextBackground", 0xF3CDBF, 255}};
    const char *n = seln(g, A(1));
    int l = slen(n) - 5;
    (void)t;
    for (u32 i = 0; i < sizeof cs / sizeof *cs; i++) if (slen(cs[i].n) == l && !sncmp(cs[i].n, n, l)) return color(g, (cs[i].c >> 16) / 255.0, (cs[i].c >> 8 & 255) / 255.0, (cs[i].c & 255) / 255.0, cs[i].a / 255.0);
    return color(g, 0, 0, 0, 1);
}
M(col_alpha) { Ob *o = SELF; return o ? color(g, o->d[0], o->d[1], o->d[2], DA(0)) : 0; }
M(col_blend) { Ob *o = SELF, *b = ob(g, A(2)); double f = DA(0); if (!o || !b) return A(0); return color(g, o->d[0] + (b->d[0] - o->d[0]) * f, o->d[1] + (b->d[1] - o->d[1]) * f, o->d[2] + (b->d[2] - o->d[2]) * f, o->d[3] + (b->d[3] - o->d[3]) * f); }
#define CC(n, i) M(n) { gretd(t, SELF ? SELF->d[i] : 0); return 0; }
CC(d0, 0) CC(d1, 1) CC(d2, 2) CC(d3, 3)
#define GS (&O->gs[O->ngs])
M(col_set) { const char *n = seln(g, A(1)); (void)t; if (n[3] != 'S') GS->fill = A(0); if (n[3] != 'F') GS->stroke = A(0); retain(g, A(0)); autor(g, A(0)); return 0; }
static u64 font(Guest *g, double sz, int bold) { u64 id; Ob *o = mk(g, "NSFont", &id); o->d[0] = sz <= 0 ? 13 : sz; o->a[0] = (u64)bold; return autor(g, id); }
M(fo_sys) { return font(g, DA(0), 0); }
M(fo_bold) { return font(g, DA(0), 1); }
M(fo_weight) { return font(g, DA(0), DA(1) >= 0.23); }
M(fo_name) { return font(g, DA(0), sistr(S(g, A(2)), "bold") != 0); }
M(fo_size) { gretd(t, 13); (void)g; return 0; }
static int fsc(Guest *g, u64 f, int *bold) { Ob *o = ob(g, f); *bold = o && o->kind == K_FONT && o->a[0]; double z = o && o->kind == K_FONT ? o->d[0] : 13; return z < 22 ? 1 : (int)((z + 4) / 13); }
static void dtext(int x, int y, const char *s, u32 c, int sc, int bold) { if (sc > 1) { texts(x, y, s, c, sc); if (bold) texts(x + 1, y, s, c, sc); } else if (bold) textb(x, y, s, c); else text(x, y, s, c); }
static u64 retr(Guest *g, double x, double y, double w, double h) { O->ret[0] = x; O->ret[1] = y; O->ret[2] = w; O->ret[3] = h; return 0; }
static void rarg(Thr *t, int k, double *r) { for (int i = 0; i < 4; i++) { union { u64 u; double d; } v = {LD(t->c.r[RSP] + 8 + k * 32 + i * 8, 8)}; r[i] = v.d; } }
static void ret2(Thr *t, double a, double b) { t->c.x[0].D[0] = a; t->c.x[1].D[0] = b; }

/* ---------------------------------------------------------------- drawing: affine transform + anti-aliased scanline fill */
static void ident(double *m) { m[0] = m[3] = 1; m[1] = m[2] = m[4] = m[5] = 0; }
static void cat(double *m, double a, double b, double c, double d, double e, double f) { double n[6] = {a * m[0] + b * m[2], a * m[1] + b * m[3], c * m[0] + d * m[2], c * m[1] + d * m[3], e * m[0] + f * m[2] + m[4], e * m[1] + f * m[3] + m[5]}; memcpy(m, n, sizeof n); }
static int canvas(Guest *g, GfxTarget *sv) { Ob *w = ob(g, O->cvw); int cw, ch; if (!w || !w->a[2]) return 0; u32 *p = gw_canvas(g, (int)w->a[2], &cw, &ch); if (!p) return 0; gfx_target(sv, p, cw, ch); clip(GS->c[0], GS->c[1], GS->c[2] - GS->c[0], GS->c[3] - GS->c[1]); return 1; }
#define CANVAS GfxTarget sv; if (!canvas(g, &sv)) return 0
#define DONE gfx_target_restore(&sv)
typedef struct { float x0, y0, x1, y1; int w; } Ed;
static Ed eds[6000];
static int ned;
static void edge(double x0, double y0, double x1, double y1) { if (ned >= 6000 || y0 == y1) return; Ed *e = &eds[ned++]; if (y0 < y1) *e = (Ed){(float)x0, (float)y0, (float)x1, (float)y1, 1}; else *e = (Ed){(float)x1, (float)y1, (float)x0, (float)y0, -1}; }
static void fill(u32 col, int al, int eo) {
    static u16 cov[4100];
    int c[4], lo = 1 << 30, hi = -(1 << 30);
    clip_save(c);
    for (int i = 0; i < ned; i++) { int a = (int)km_floor(eds[i].y0), b = (int)km_ceil(eds[i].y1); if (a < lo) lo = a; if (b > hi) hi = b; }
    if (lo < c[1]) lo = c[1];
    if (hi > c[3]) hi = c[3];
    int wd = c[2] - c[0];
    if (wd > 4096) wd = 4096;
    for (int y = lo; y < hi && wd > 0; y++) {
        memset(cov, 0, (wd + 2) * 2);
        int any = 0;
        for (int s = 0; s < 4; s++) {
            float yy = (float)y + 0.125f + 0.25f * (float)s, xs[128];
            int ws[128], n = 0;
            for (int i = 0; i < ned && n < 128; i++) if (eds[i].y0 <= yy && eds[i].y1 > yy) { float x = eds[i].x0 + (yy - eds[i].y0) * (eds[i].x1 - eds[i].x0) / (eds[i].y1 - eds[i].y0); int k = n++; while (k && xs[k - 1] > x) { xs[k] = xs[k - 1]; ws[k] = ws[k - 1]; k--; } xs[k] = x; ws[k] = eds[i].w; }
            for (int i = 0, w = 0; i + 1 < n; i++) {
                w += eo ? 1 : ws[i];
                if (eo ? !(w & 1) : !w) continue;
                float a = xs[i] - (float)c[0], b = xs[i + 1] - (float)c[0];
                if (a < 0) a = 0;
                if (b > (float)wd) b = (float)wd;
                if (b <= a) continue;
                any = 1;
                int ia = (int)a, ib = (int)b;
                if (ia == ib) cov[ia] += (u16)((b - a) * 64);
                else { cov[ia] += (u16)(((float)(ia + 1) - a) * 64); for (int x = ia + 1; x < ib; x++) cov[x] += 64; if (ib < wd) cov[ib] += (u16)((b - (float)ib) * 64); }
            }
        }
        if (any) for (int x = 0; x < wd; x++) if (cov[x]) { int a = cov[x] * al / 256; u32 *p = &bb[y * W + c[0] + x]; *p = a >= 254 ? col : mix(col, *p, a > 255 ? 255 : a); }
    }
    ned = 0;
}
#define TX(m, x, y) ((x) * (m)[0] + (y) * (m)[2] + (m)[4])
#define TY(m, x, y) ((x) * (m)[1] + (y) * (m)[3] + (m)[5])
/* paths: runs of {op, args}: 0 move, 1 line, 2 curve(3 points), 3 close; points in user space */
static void padd(Ob *o, int op, int n, const double *v) { if (o->np + n + 1 > o->cp) { int c = o->cp ? o->cp * 2 : 64; float *b = kmalloc((u32)c * 4); if (!b) return; if (o->p) memcpy(b, o->p, o->np * 4); kfree(o->p); o->p = b; o->cp = c; } o->p[o->np++] = (float)op; for (int i = 0; i < n; i++) o->p[o->np++] = (float)v[i]; if (n) { o->d[2] = v[n - 2]; o->d[3] = v[n - 1]; } if (!op) { o->d[4] = v[0]; o->d[5] = v[1]; } if (op == 3) { o->d[2] = o->d[4]; o->d[3] = o->d[5]; } }
static void seg_stroke(double x0, double y0, double x1, double y1, double w) {      /* a line as a quad plus round ends */
    double dx = x1 - x0, dy = y1 - y0, l = km_sqrt(dx * dx + dy * dy), h = w / 2;
    if (l < 1e-6) { dx = 1; dy = 0; l = 1; }
    double nx = -dy / l * h, ny = dx / l * h;
    edge(x0 + nx, y0 + ny, x1 + nx, y1 + ny); edge(x1 + nx, y1 + ny, x1 - nx, y1 - ny); edge(x1 - nx, y1 - ny, x0 - nx, y0 - ny); edge(x0 - nx, y0 - ny, x0 + nx, y0 + ny);
}
static void joint(double x, double y, double w) { double px_ = x + w / 2, py = y; int n = w > 8 ? 12 : 8; for (int i = 1; i <= n; i++) { double a = 6.283185307 * i / n, qx = x + km_cos(a) * w / 2, qy = y + km_sin(a) * w / 2; edge(px_, py, qx, qy); px_ = qx; py = qy; } }
static void pathgo(Guest *g, Ob *o, int stroke, double lw) {
    const double *m = GS->m;
    double sx = 0, sy = 0, x = 0, y = 0, k = km_sqrt(m[0] * m[0] + m[1] * m[1]) * lw;
    int open = 0;
    if (k < 1) k = 1;
#define SEG(a, b) do { double nx_ = (a), ny_ = (b); if (stroke) { seg_stroke(x, y, nx_, ny_, k); if (k > 2.5) joint(nx_, ny_, k); } else edge(x, y, nx_, ny_); x = nx_; y = ny_; } while (0)
    ned = 0;
    for (int i = 0; i < o->np;) {
        int op = (int)o->p[i++];
        float *v = o->p + i;
        if (op == 0) { if (open && !stroke) SEG(sx, sy); sx = x = TX(m, v[0], v[1]); sy = y = TY(m, v[0], v[1]); i += 2; open = 1; }
        else if (op == 1) { SEG(TX(m, v[0], v[1]), TY(m, v[0], v[1])); i += 2; }
        else if (op == 2) {
            double x1 = TX(m, v[0], v[1]), y1 = TY(m, v[0], v[1]), x2 = TX(m, v[2], v[3]), y2 = TY(m, v[2], v[3]), x3 = TX(m, v[4], v[5]), y3 = TY(m, v[4], v[5]), x0 = x, y0 = y, sp = (x3 > x0 ? x3 - x0 : x0 - x3) + (y3 > y0 ? y3 - y0 : y0 - y3);
            int n = sp > 200 ? 28 : sp > 40 ? 16 : 8;
            for (int j = 1; j <= n; j++) { double u = (double)j / n, w = 1 - u; SEG(w * w * w * x0 + 3 * w * w * u * x1 + 3 * w * u * u * x2 + u * u * u * x3, w * w * w * y0 + 3 * w * w * u * y1 + 3 * w * u * u * y2 + u * u * u * y3); }
            i += 6;
        } else { SEG(sx, sy); open = 0; }
    }
    if (open && !stroke) SEG(sx, sy);
}
static void prect(Ob *o, double x, double y, double w, double h) { double a[2] = {x, y}, b[2] = {x + w, y}, c[2] = {x + w, y + h}, d[2] = {x, y + h}; padd(o, 0, 2, a); padd(o, 1, 2, b); padd(o, 1, 2, c); padd(o, 1, 2, d); padd(o, 3, 0, a); }
static void parc(Ob *o, double cx, double cy, double rx, double ry, double a0, double a1, int first) { int n = (int)km_ceil((a1 > a0 ? a1 - a0 : a0 - a1) / 1.5707963 - 1e-6); if (n < 1) n = 1; double d = (a1 - a0) / n, k = 4.0 / 3 * km_tan(d / 4); double p[2] = {cx + rx * km_cos(a0), cy + ry * km_sin(a0)}; padd(o, first && !o->np ? 0 : first == 2 ? 0 : 1, 2, p); for (int i = 0; i < n; i++) { double a = a0 + d * i, b = a + d, c[6] = {cx + rx * (km_cos(a) - k * km_sin(a)), cy + ry * (km_sin(a) + k * km_cos(a)), cx + rx * (km_cos(b) + k * km_sin(b)), cy + ry * (km_sin(b) - k * km_cos(b)), cx + rx * km_cos(b), cy + ry * km_sin(b)}; padd(o, 2, 6, c); } }
static void pround(Ob *o, double x, double y, double w, double h, double r, double q) { if (r > w / 2) r = w / 2; if (q > h / 2) q = h / 2; if (r <= 0 || q <= 0) { prect(o, x, y, w, h); return; } double P = 3.14159265358979; parc(o, x + w - r, y + q, r, q, -P / 2, 0, 2); parc(o, x + w - r, y + h - q, r, q, 0, P / 2, 0); parc(o, x + r, y + h - q, r, q, P / 2, P, 0); parc(o, x + r, y + q, r, q, P, 1.5 * P, 0); padd(o, 3, 0, &P); }
static u64 newpath(Guest *g, Ob **o) { u64 id; *o = mk(g, "NSBezierPath", &id); (*o)->d[0] = 1; return autor(g, id); }
static u64 paint(Guest *g, Ob *p, int stroke, double lw, int eo) { int al; if (!p) return 0; CANVAS; u32 c = crgb(g, stroke ? GS->stroke : GS->fill, 0, &al); pathgo(g, p, stroke, lw); fill(c, al, eo); DONE; return 0; }
M(p_new) { Ob *o; (void)t; return newpath(g, &o); }
M(p_init) { (void)t; if (SELF) SELF->d[0] = 1; return A(0); }
M(p_rect) { Ob *o; double r[4]; u64 id = newpath(g, &o); rarg(t, 0, r); prect(o, r[0], r[1], r[2], r[3]); return id; }
M(p_oval) { Ob *o; double r[4]; u64 id = newpath(g, &o); rarg(t, 0, r); parc(o, r[0] + r[2] / 2, r[1] + r[3] / 2, r[2] / 2, r[3] / 2, 0, 6.28318530717959, 2); padd(o, 3, 0, r); return id; }
M(p_round) { Ob *o; double r[4]; u64 id = newpath(g, &o); rarg(t, 0, r); pround(o, r[0], r[1], r[2], r[3], DA(0), DA(1)); return id; }
M(p_move) { double v[2] = {DA(0), DA(1)}; (void)g; if (SELF) padd(SELF, 0, 2, v); return 0; }
M(p_line) { double v[2] = {DA(0), DA(1)}; (void)g; if (SELF) padd(SELF, 1, 2, v); return 0; }
M(p_curve) { double v[6] = {DA(2), DA(3), DA(4), DA(5), DA(0), DA(1)}; (void)g; if (SELF) padd(SELF, 2, 6, v); return 0; }
M(p_close) { double v = 0; (void)t; if (SELF) padd(SELF, 3, 0, &v); return 0; }
M(p_addrect) { double r[4]; rarg(t, 0, r); if (SELF) prect(SELF, r[0], r[1], r[2], r[3]); return 0; }
M(p_addoval) { double r[4]; rarg(t, 0, r); if (SELF) { parc(SELF, r[0] + r[2] / 2, r[1] + r[3] / 2, r[2] / 2, r[3] / 2, 0, 6.28318530717959, 2); padd(SELF, 3, 0, r); } return 0; }
M(p_addround) { double r[4]; rarg(t, 0, r); if (SELF) pround(SELF, r[0], r[1], r[2], r[3], DA(0), DA(1)); return 0; }
M(p_arc) { double a = DA(3) * 0.0174532925199433, b = DA(4) * 0.0174532925199433; int cw = seln(g, A(1))[slen("appendBezierPathWithArcWithCenter:radius:startAngle:endAngle:")] ? (int)A(2) & 255 : 0; if (!cw) while (b < a) b += 6.28318530717959; else while (b > a) b -= 6.28318530717959; if (SELF) parc(SELF, DA(0), DA(1), DA(2), DA(2), a, b, 1); return 0; }
M(p_lw) { (void)g; if (SELF) SELF->d[0] = DA(0); return 0; }
M(p_rule) { (void)t; if (SELF) SELF->a[1] = A(2); return 0; }
M(p_clear) { (void)t; if (SELF) SELF->np = 0; return 0; }
M(p_fill) { (void)t; return paint(g, SELF, 0, 0, SELF ? (int)SELF->a[1] : 0); }
M(p_stroke) { (void)t; return paint(g, SELF, 1, SELF ? SELF->d[0] : 1, 0); }
M(p_bounds) { Ob *o = SELF; float a = 1e30f, b = 1e30f, c = -1e30f, d = -1e30f; (void)t; if (o) for (int i = 0; i < o->np;) { int op = (int)o->p[i++], n = op == 2 ? 6 : op == 3 ? 0 : 2; for (int k = 0; k < n; k += 2) { float x = o->p[i + k], y = o->p[i + k + 1]; if (x < a) a = x; if (y < b) b = y; if (x > c) c = x; if (y > d) d = y; } i += n; } return a > c ? retr(g, 0, 0, 0, 0) : retr(g, a, b, c - a, d - b); }
M(p_clip) { Ob *o = SELF; if (!o) return 0; c_p_bounds(g, t); const double *m = GS->m; double *r = O->ret, x0 = TX(m, r[0], r[1]), y0 = TY(m, r[0], r[1]), x1 = TX(m, r[0] + r[2], r[1] + r[3]), y1 = TY(m, r[0] + r[2], r[1] + r[3]); if (x0 > x1) { double q = x0; x0 = x1; x1 = q; } if (y0 > y1) { double q = y0; y0 = y1; y1 = q; } int c[4] = {(int)x0, (int)y0, (int)km_ceil(x1), (int)km_ceil(y1)}; for (int i = 0; i < 2; i++) { if (c[i] > GS->c[i]) GS->c[i] = c[i]; if (c[i + 2] < GS->c[i + 2]) GS->c[i + 2] = c[i + 2]; } return 0; }
static u64 frect(Guest *g, const double *r, int stroke, double lw) { Ob o; memset(&o, 0, sizeof o); prect(&o, r[0], r[1], r[2], r[3]); paint(g, &o, stroke, lw, 0); kfree(o.p); return 0; }
M(p_frect) { double r[4]; rarg(t, 0, r); return frect(g, r, 0, 0); }
M(p_srect) { double r[4]; rarg(t, 0, r); return frect(g, r, 1, 1); }
M(p_sline) { Ob o; double a[2] = {DA(0), DA(1)}, b[2] = {DA(2), DA(3)}; memset(&o, 0, sizeof o); padd(&o, 0, 2, a); padd(&o, 1, 2, b); paint(g, &o, 1, 1, 0); kfree(o.p); return 0; }
M(framerect) { double r[4]; rarg(t, 0, r); r[0] += 0.5; r[1] += 0.5; r[2] -= 1; r[3] -= 1; return frect(g, r, 1, 1); }
M(gr_init) { Ob *o = SELF; (void)t; if (o) { o->a[0] = retain(g, A(2)); o->a[1] = retain(g, A(3)); } return A(0); }
M(gr_rect) { double r[4], an = DA(0); Ob *o = SELF; rarg(t, 0, r); if (!o) return 0; CANVAS; const double *m = GS->m; int a1, a2, c[4]; u32 p = crgb(g, o->a[0], 0, &a1), q = crgb(g, o->a[1], 0, &a2); double x0 = TX(m, r[0], r[1]), y0 = TY(m, r[0], r[1]), x1 = TX(m, r[0] + r[2], r[1] + r[3]), y1 = TY(m, r[0] + r[2], r[1] + r[3]); int fy = y0 > y1; if (fy) { double z = y0; y0 = y1; y1 = z; } clip_save(c); int vert = an > 45 || an < -45; for (int y = (int)y0; y < (int)y1; y++) { if (y < c[1] || y >= c[3]) continue; for (int x = (int)x0; x < (int)x1; x++) { if (x < c[0] || x >= c[2]) continue; double f = vert ? (fy ? y1 - y : y - y0) / (y1 - y0) : (x - x0) / (x1 - x0); if (an < 0) f = 1 - f; u32 v = mix(q, p, (int)(f * 255)); bb[y * W + x] = a1 >= 250 ? v : mix(v, bb[y * W + x], a1); } } DONE; return 0; }
/* graphics state */
M(gs_save) { (void)t; if (O->ngs < 15) { O->gs[O->ngs + 1] = O->gs[O->ngs]; O->ngs++; } return 0; }
M(gs_rest) { (void)t; if (O->ngs > 0) O->ngs--; return 0; }
M(gs_cur) { (void)t; return shared(g, "NSGraphicsContext"); }
M(cg_ctx) { UN; return 0x7A7B00; }
M(af_new) { u64 id; Ob *o = mk(g, "NSAffineTransform", &id); (void)t; ident(o->d); return autor(g, id); }
M(af_tr) { (void)g; if (SELF) cat(SELF->d, 1, 0, 0, 1, DA(0), DA(1)); return 0; }
M(af_sc) { double y = seln(g, A(1))[5] == 'X' ? DA(1) : DA(0); if (SELF) cat(SELF->d, DA(0), 0, 0, y, 0, 0); return 0; }
M(af_rot) { double a = DA(0) * (seln(g, A(1))[8] == 'D' ? 0.0174532925199433 : 1); if (SELF) cat(SELF->d, km_cos(a), km_sin(a), -km_sin(a), km_cos(a), 0, 0); return 0; }
M(af_cat) { double *d = SELF ? SELF->d : 0; (void)t; if (d) cat(GS->m, d[0], d[1], d[2], d[3], d[4], d[5]); return 0; }
M(cg_col) { u64 id; const char *n = g->fnname[(t->c.rip - THUNK_BASE) / 16]; if (sstr(n, "Gray")) { id = color(g, DA(0), DA(0), DA(0), DA(1)); } else id = color(g, DA(0), DA(1), DA(2), DA(3)); if (sstr(n, "Fill")) GS->fill = id; else GS->stroke = id; return 0; }
M(cg_lw) { GS->lw = DA(0); return 0; }
M(cg_frect) { double r[4]; rarg(t, 0, r); return frect(g, r, 0, 0); }
M(cg_srect) { double r[4]; rarg(t, 0, r); return frect(g, r, 1, GS->lw > 0 ? GS->lw : 1); }
M(cg_foval) { double r[4]; Ob o; rarg(t, 0, r); memset(&o, 0, sizeof o); parc(&o, r[0] + r[2] / 2, r[1] + r[3] / 2, r[2] / 2, r[3] / 2, 0, 6.28318530717959, 2); paint(g, &o, g->fnname[(t->c.rip - THUNK_BASE) / 16][9] == 'S', GS->lw > 0 ? GS->lw : 1, 0); kfree(o.p); return 0; }
static Ob cgp;
M(cg_begin) { UN; cgp.np = 0; return 0; }
M(cg_move) { double v[2] = {DA(0), DA(1)}; (void)g; padd(&cgp, 0, 2, v); return 0; }
M(cg_line) { double v[2] = {DA(0), DA(1)}; (void)g; padd(&cgp, 1, 2, v); return 0; }
M(cg_curve) { double v[6] = {DA(0), DA(1), DA(2), DA(3), DA(4), DA(5)}; (void)g; padd(&cgp, 2, 6, v); return 0; }
M(cg_close) { double v = 0; UN; padd(&cgp, 3, 0, &v); return 0; }
M(cg_addrect) { double r[4]; (void)g; rarg(t, 0, r); prect(&cgp, r[0], r[1], r[2], r[3]); return 0; }
M(cg_arc) { double a = DA(3), b = DA(4); (void)g; if (!(int)A(1)) while (b < a) b += 6.28318530717959; else while (b > a) b -= 6.28318530717959; parc(&cgp, DA(0), DA(1), DA(2), DA(2), a, b, 1); return 0; }
M(cg_fill) { (void)t; paint(g, &cgp, 0, 0, 0); cgp.np = 0; return 0; }
M(cg_stroke) { (void)t; paint(g, &cgp, 1, GS->lw > 0 ? GS->lw : 1, 0); cgp.np = 0; return 0; }
M(cg_tr) { cat(GS->m, 1, 0, 0, 1, DA(0), DA(1)); return 0; }
M(cg_sc) { cat(GS->m, DA(0), 0, 0, DA(1), 0, 0); return 0; }
M(cg_rot) { double a = DA(0); cat(GS->m, km_cos(a), km_sin(a), -km_sin(a), km_cos(a), 0, 0); return 0; }
/* text */
static void tattr(Guest *g, u64 d, u64 *f, u64 *c, int *al) { Ob *o = ob(g, d); *f = *c = 0; *al = 0; for (int i = 0; o && i + 1 < o->n; i += 2) { const char *k = S(g, o->v[i]); if (sstr(k, "NSFont")) *f = o->v[i + 1]; else if (sstr(k, "ForegroundColor") || !scmp(k, "NSColor")) *c = o->v[i + 1]; else if (sstr(k, "Paragraph")) { Ob *p = ob(g, o->v[i + 1]); if (p) *al = (int)p->a[0]; } } }
static u64 dstr(Guest *g, const char *s, u64 at, double x, double y, double w, double h, int inrect) {
    u64 f, c;
    int al, bold, a, sc;
    tattr(g, at, &f, &c, &al);
    sc = fsc(g, f, &bold);
    CANVAS;
    const double *m = GS->m;
    u32 col = crgb(g, c, 0, &a);
    int flip = m[3] < 0, X = (int)TX(m, x, y), Y = (int)TY(m, x, inrect && flip ? y + h : y), cw = 8 * sc, th = 16 * sc, cols = inrect ? (int)w / cw : 1 << 20;
    if (!inrect && flip) { int n = 1; for (const char *p = s; *p; p++) n += *p == '\n'; Y -= th * n; }
    if (cols < 1) cols = 1;
    char b[256];
    for (const char *p = s; *p; Y += th) {
        int n = 0, sp = 0;
        while (p[n] && p[n] != '\n' && n < cols && n < 255) { if (p[n] == ' ') sp = n; n++; }
        if (p[n] && p[n] != '\n' && sp) n = sp;
        memcpy(b, p, n); b[n] = 0;
        if (!inrect || Y < (int)TY(m, x, flip ? y : y + h)) dtext(inrect && al == 1 ? X + (int)w - n * cw : inrect && al == 2 ? X + ((int)w - n * cw) / 2 : X, Y, b, col, sc, bold);
        p += n;
        if (*p == '\n' || *p == ' ') p++;
    }
    DONE;
    return 0;
}
static u64 sattr(Guest *g, Thr *t, u64 id, int i) { Ob *o = ob(g, id); return o && o->kind == K_ASTR ? o->a[1] : A(i); }
M(st_at) { char b[1024]; scpy(b, S(g, A(0)), 1024); return dstr(g, b, sattr(g, t, A(0), 2), DA(0), DA(1), 0, 0, 0); }
M(st_in) { char b[1024]; double r[4]; rarg(t, 0, r); scpy(b, S(g, A(0)), 1024); return dstr(g, b, sattr(g, t, A(0), 2), r[0], r[1], r[2], r[3], 1); }
M(st_size) { u64 f, c; int al, bold, n = 0, m = 0, l = 1; tattr(g, sattr(g, t, A(0), 2), &f, &c, &al); int sc = fsc(g, f, &bold); for (const char *s = S(g, A(0)); *s; s++) { if (*s == '\n') { n = 0; l++; } else if ((*s & 0xC0) != 0x80 && ++n > m) m = n; } ret2(t, m * 8 * sc, l * 16 * sc); return 0; }
M(as_init) { Ob *o = SELF; (void)t; if (o) { o->a[0] = retain(g, A(2)); o->a[1] = A(3) ? retain(g, A(3)) : 0; } return A(0); }
M(as_initp) { Ob *o = SELF; (void)t; if (o) o->a[0] = retain(g, A(2)); return A(0); }
M(set0) { (void)t; if (SELF) SELF->a[0] = A(2); return 0; }

/* ---------------------------------------------------------------- views */
#define VSUP a[0]
#define VWIN a[1]
#define VTGT a[2]
#define VACT a[3]
#define VTAG a[4]
#define VST a[5]
#define VOFF a[6]
#define VHID a[7]
#define VFONT a[8]
#define VTCOL a[9]
#define VBG a[10]
#define VMASK a[11]
#define VTY a[12]                                                    /* button type, or field flags: 1 editable, 2 bezeled, 4 background, 8 secure, 16 wraps */
#define VDEL a[13]
#define VAL a[14]
#define VCAR a[15]
static void dirty(Guest *g, u64 v) { Ob *o = ob(g, v); for (int i = 0; o && o->VSUP && i < 60; i++) o = ob(g, o->VSUP); Ob *w = o ? ob(g, o->VWIN) : 0; if (w) w->a[4] = 1; }
static u64 vwin(Guest *g, Ob *o) { for (int i = 0; o && o->VSUP && i < 60; i++) o = ob(g, o->VSUP); return o ? o->VWIN : 0; }
static int flipped(Guest *g, Thr *t, u64 v) { return dsync(g, t, v, "isFlipped", 0) != 0; }
/* window (bottom-left origin) coordinates of a view's own origin, and whether it is flipped */
static void vorg(Guest *g, Thr *t, u64 v, double *x, double *y, int *fl) {
    Ob *o = ob(g, v);
    *fl = flipped(g, t, v);
    if (!o || !o->VSUP) { *x = 0; *y = *fl && o ? o->d[3] : 0; return; }
    double px_, py; int pf;
    vorg(g, t, o->VSUP, &px_, &py, &pf);
    *x = px_ + o->d[0];
    double lo = pf ? py - o->d[1] - o->d[3] : py + o->d[1];
    *y = *fl ? lo + o->d[3] : lo;
}
static void vlocal(Guest *g, Thr *t, u64 v, double *x, double *y) { double ox, oy; int f; vorg(g, t, v, &ox, &oy, &f); *x -= ox; *y = f ? oy - *y : *y - oy; }
M(v_init) { double r[4]; Ob *o = SELF; rarg(t, 0, r); if (!o) return 0; memcpy(o->d, r, 32); if (o->kind == K_FIELD) o->VTY = 7; if (o->kind == K_SLIDER || o->kind == K_PROG) { o->d[5] = o->kind == K_PROG ? 100 : 1; } if (o->kind == K_FIELD || o->kind == K_BUTTON) sets(o, ""); { char n[80]; cname(g, rq(g, A(0)), n, 80); if (!scmp(n, "NSSecureTextField")) o->VTY |= 8; } return A(0); }
M(v_init0) { (void)t; if (SELF && SELF->kind == K_FIELD) SELF->VTY = 7; if (SELF && SELF->kind == K_SLIDER) SELF->d[5] = 1; return A(0); }
M(v_frame) { Ob *o = SELF; (void)t; return o ? retr(g, o->d[0], o->d[1], o->d[2], o->d[3]) : retr(g, 0, 0, 0, 0); }
M(v_bounds) { Ob *o = SELF; (void)t; return o ? retr(g, 0, 0, o->d[2], o->d[3]) : retr(g, 0, 0, 0, 0); }
static void resize(Guest *g, u64 v, double w, double h) {
    Ob *o = ob(g, v);
    if (!o) return;
    double dw = w - o->d[2], dh = h - o->d[3];
    o->d[2] = w; o->d[3] = h;
    if (dw != 0 || dh != 0) for (int i = 0; i < o->n; i++) {
        Ob *c = ob(g, o->v[i]);
        if (!c || !c->VMASK) continue;
        int m = (int)c->VMASK, nx = (m & 1) + (m >> 1 & 1) + (m >> 2 & 1), ny = (m >> 3 & 1) + (m >> 4 & 1) + (m >> 5 & 1);
        double nw = c->d[2] + (m & 2 ? dw / nx : 0), nh = c->d[3] + (m & 16 ? dh / ny : 0);
        if (m & 1) c->d[0] += dw / nx;
        if (m & 8) c->d[1] += dh / ny;
        resize(g, o->v[i], nw, nh);
    }
}
M(v_setframe) { double r[4]; rarg(t, 0, r); if (SELF) { SELF->d[0] = r[0]; SELF->d[1] = r[1]; resize(g, A(0), r[2], r[3]); dirty(g, A(0)); } return 0; }
M(v_setorigin) { if (SELF) { SELF->d[0] = DA(0); SELF->d[1] = DA(1); dirty(g, A(0)); } return 0; }
M(v_setsize) { if (SELF) { resize(g, A(0), DA(0), DA(1)); dirty(g, A(0)); } return 0; }
M(v_unlink) { Ob *o = SELF, *p = o ? ob(g, o->VSUP) : 0; if (!p) return 0; dirty(g, A(0)); o->VSUP = 0; for (int i = 0; i < p->n; i++) if (p->v[i] == A(0)) { delat(g, t, p, i, 1); break; } return 0; }
M(v_add) { Ob *c = ob(g, A(2)); if (!SELF || !c) return 0; retain(g, A(2)); if (c->VSUP) { u64 s = t->c.r[RDI]; t->c.r[RDI] = A(2); c_v_unlink(g, t); t->c.r[RDI] = s; } push(g, SELF, A(2)); release(g, t, A(2)); c->VSUP = A(0); dirty(g, A(0)); { u64 im = imp_(g, A(2), "viewDidMoveToWindow"), a[2] = {A(2), 0}; if (im && vwin(g, SELF)) g_call(g, t, im, a, 2, 0, 0); } return 0; }
M(v_subs) { u64 id; Ob *o = mk(g, "NSMutableArray", &id); (void)t; for (int i = 0; SELF && i < SELF->n; i++) push(g, o, SELF->v[i]); return autor(g, id); }
M(v_super) { (void)t; return SELF ? SELF->VSUP : 0; }
M(v_window) { (void)t; return SELF ? vwin(g, SELF) : 0; }
M(v_dirty) { (void)t; dirty(g, A(0)); return 0; }
M(v_hide) { (void)t; if (SELF) SELF->VHID = A(2) & 255; dirty(g, A(0)); return 0; }
M(v_hidden) { (void)t; return SELF ? SELF->VHID : 0; }
M(v_mask) { (void)t; if (SELF) SELF->VMASK = A(2); return 0; }
M(v_tag) { (void)t; if (SELF) SELF->VTAG = A(2); return 0; }
M(v_gettag) { (void)t; return SELF ? SELF->VTAG : 0; }
M(v_tagged) { Ob *o = SELF; (void)t; for (int i = 0; o && i < o->n; i++) { Ob *c = ob(g, o->v[i]); if (c && c->VTAG == A(2)) return o->v[i]; } return 0; }
M(v_from) { double x = DA(0), y = DA(1), ox, oy; int f; if (A(2)) { vorg(g, t, A(2), &ox, &oy, &f); x += ox; y = f ? oy - y : oy + y; } vlocal(g, t, A(0), &x, &y); ret2(t, x, y); return 0; }
M(v_to) { double x = DA(0), y = DA(1), ox, oy; int f; vorg(g, t, A(0), &ox, &oy, &f); x += ox; y = f ? oy - y : oy + y; if (A(2)) vlocal(g, t, A(2), &x, &y); ret2(t, x, y); return 0; }
M(ctl_target) { (void)t; if (SELF) SELF->VTGT = A(2); return 0; }
M(ctl_action) { (void)t; if (SELF) SELF->VACT = A(2); return 0; }
M(ctl_enable) { (void)t; if (SELF) SELF->VOFF = !(A(2) & 255); dirty(g, A(0)); return 0; }
M(ctl_enabled) { (void)t; return SELF && !SELF->VOFF; }
M(ctl_sets) { (void)t; if (SELF) { sets(SELF, S(g, A(2))); SELF->VCAR = (u64)SELF->s.n; dirty(g, A(0)); } return 0; }
M(ctl_gets) { (void)t; return astr(g, S(g, A(0))); }
M(ctl_setint) { char b[24]; (void)t; if (SELF) { if (SELF->kind == K_FIELD) { fmt(b, 24, "%d", (int)A(2)); sets(SELF, b); } else SELF->d[6] = (double)(i32)A(2); dirty(g, A(0)); } return 0; }
M(ctl_getint) { (void)t; return !SELF ? 0 : SELF->kind == K_FIELD ? (u64)(i64)katoi(S(g, A(0))) : SELF->kind == K_BUTTON ? SELF->VST : (u64)(i64)SELF->d[6]; }
M(ctl_setd) { if (SELF) { if (SELF->kind == K_FIELD) { char b[1300]; int n = 0; double v = DA(0); if (v < 0) { b[n++] = '-'; v = -v; } g_dtoa(v, 'g', 15, b + n, 0); sets(SELF, b); } else SELF->d[6] = DA(0); dirty(g, A(0)); } return 0; }
M(ctl_getd) { gretd(t, !SELF ? 0 : SELF->kind == K_FIELD ? dparse(S(g, A(0))) : SELF->d[6]); return 0; }
M(ctl_getf) { gretf(t, !SELF ? 0 : SELF->kind == K_FIELD ? (float)dparse(S(g, A(0))) : (float)SELF->d[6]); return 0; }
M(ctl_font) { (void)t; if (SELF) SELF->VFONT = retain(g, A(2)); dirty(g, A(0)); return 0; }
M(ctl_tcol) { (void)t; if (SELF) SELF->VTCOL = retain(g, A(2)); dirty(g, A(0)); return 0; }
M(ctl_bg) { (void)t; if (SELF) SELF->VBG = retain(g, A(2)); dirty(g, A(0)); return 0; }
M(ctl_align) { (void)t; if (SELF) SELF->VAL = A(2); return 0; }
M(ctl_del) { (void)t; if (SELF) SELF->VDEL = A(2); return 0; }
M(ctl_getdel) { (void)t; return SELF ? SELF->VDEL : 0; }
M(b_state) { (void)t; return SELF ? SELF->VST : 0; }
M(b_setstate) { (void)t; if (SELF) SELF->VST = A(2); dirty(g, A(0)); return 0; }
M(b_type) { (void)t; if (SELF) SELF->VTY = A(2); return 0; }
static void fit(Guest *g, Ob *o) { int b, sc = fsc(g, o->VFONT, &b), n = u8n(S(g, o->id)) * 8 * sc; o->d[2] = n + (o->kind == K_BUTTON ? (o->VTY == 3 || o->VTY == 4 ? 24 : 32) : 6); o->d[3] = 16 * sc + (o->kind == K_BUTTON ? 12 : 4); }
static u64 mkbtn(Guest *g, Thr *t, int ty) { u64 id = alloc(g, A(0)); Ob *o = ob(g, id); (void)t; sets(o, S(g, A(2))); o->VTGT = A(3); o->VACT = A(4); o->VTY = (u64)ty; fit(g, o); return autor(g, id); }
M(b_with) { return mkbtn(g, t, 0); }
M(b_check) { return mkbtn(g, t, 3); }
M(b_radio) { return mkbtn(g, t, 4); }
M(f_label) { u64 id = alloc(g, A(0)); Ob *o = ob(g, id); (void)t; sets(o, S(g, A(2))); if (seln(g, A(1))[0] == 't') o->VTY = 7; if (seln(g, A(1))[0] == 'w') o->VTY = 16; fit(g, o); return autor(g, id); }
static u64 flag(Guest *g, u64 id, int bit, u64 on) { Ob *o = ob(g, id); if (o) { if (on & 255) o->VTY |= (u64)bit; else o->VTY &= ~(u64)bit; dirty(g, id); } return 0; }
M(f_edit) { (void)t; return flag(g, A(0), 1, A(2)); }
M(f_bezel) { (void)t; return flag(g, A(0), 2, A(2)); }
M(f_drawbg) { (void)t; return flag(g, A(0), 4, A(2)); }
M(fitsize) { (void)t; if (SELF) fit(g, SELF); return 0; }
M(sl_with) { u64 id = alloc(g, A(0)); Ob *o = ob(g, id); o->d[6] = DA(0); o->d[4] = DA(1); o->d[5] = DA(2); o->VTGT = A(2); o->VACT = A(3); o->d[2] = 120; o->d[3] = 24; return autor(g, id); }
M(sl_min) { if (SELF) SELF->d[4] = DA(0); (void)g; return 0; }
M(sl_max) { if (SELF) SELF->d[5] = DA(0); (void)g; return 0; }
M(pu_add) { Ob *o = SELF; (void)t; push(g, o, astr(g, S(g, A(2)))); if (o && o->n == 1) o->VST = 0; dirty(g, A(0)); return 0; }
M(pu_adds) { Ob *s = ob(g, A(2)); (void)t; for (int i = 0; s && i < s->n; i++) push(g, SELF, astr(g, S(g, s->v[i]))); dirty(g, A(0)); return 0; }
M(pu_title) { Ob *o = SELF; (void)t; return o && (int)o->VST < o->n ? o->v[o->VST] : 0; }
M(pu_index) { (void)t; return SELF && SELF->n ? SELF->VST : ~0ull; }
M(pg_inc) { if (SELF) SELF->d[6] += DA(0); dirty(g, A(0)); return 0; }

/* ---------------------------------------------------------------- windows, app, events */
M(w_init) { double r[4]; Ob *o = SELF; u64 cv; rarg(t, 0, r); if (!o) return 0; memcpy(o->d, r, 32); o->a[6] = A(2); Ob *c = mk(g, "NSView", &cv); c->d[2] = r[2]; c->d[3] = r[3]; c->VWIN = A(0); o->a[0] = cv; o->a[4] = 1; if (O->nwin < 16) O->wins[O->nwin++] = A(0); return A(0); }
static void w_open(Guest *g, u64 id) { Ob *o = ob(g, id); int cw, ch; if (!o || o->a[2]) { return; } o->a[2] = (u64)gw_open(g, S(g, id), (int)o->d[2], (int)o->d[3]); o->a[4] = 1; if (gw_canvas(g, (int)o->a[2], &cw, &ch)) { o->d[2] = cw; o->d[3] = ch; resize(g, o->a[0], cw, ch); } }
M(w_front) { (void)t; w_open(g, A(0)); return 0; }
M(w_out) { Ob *o = SELF; (void)t; if (o && o->a[2]) { gw_close(g, (int)o->a[2]); o->a[2] = 0; } return 0; }
static int nopen(Guest *g) { int n = 0; for (int i = 0; i < O->nwin; i++) { Ob *o = ob(g, O->wins[i]); n += o && o->a[2] != 0; } return n; }
static void w_shut(Guest *g, Thr *t, u64 id) {
    Ob *o = ob(g, id);
    if (!o || !o->a[2]) return;
    postn(g, t, astr(g, "NSWindowWillCloseNotification"), id, 0);
    u64 im = imp_(g, o->a[1], "windowWillClose:");
    if (im) { u64 n; Ob *x = mk(g, "NSNotification", &n); x->a[1] = id; autor(g, n); u64 a[3] = {o->a[1], 0, n}; g_call_sync(g, t, im, a, 3); }
    if ((o = ob(g, id)) != 0) { gw_close(g, (int)o->a[2]); o->a[2] = 0; }
    Ob *ap = ob(g, O->app);
    if (!nopen(g) && ap && dsync(g, t, ap->a[1], "applicationShouldTerminateAfterLastWindowClosed:", 0)) O->stop = 2;
}
M(w_close) { w_shut(g, t, A(0)); return 0; }
M(w_title) { Ob *o = SELF; (void)t; if (o) { sets(o, S(g, A(2))); if (o->a[2]) gw_title(g, (int)o->a[2], o->s.b); } return 0; }
M(w_setcv) { Ob *o = SELF, *c = ob(g, A(2)); if (!o || !c) return 0; retain(g, A(2)); release(g, t, o->a[0]); o->a[0] = A(2); c->VSUP = 0; c->VWIN = A(0); c->d[0] = c->d[1] = 0; resize(g, A(2), o->d[2], o->d[3]); o->a[4] = 1; return 0; }
M(w_del) { (void)t; if (SELF) SELF->a[1] = A(2); return 0; }
M(w_first) { (void)t; if (SELF) { SELF->a[3] = A(2); SELF->a[4] = 1; } return 1; }
M(w_bg) { (void)t; if (SELF) { SELF->a[5] = retain(g, A(2)); SELF->a[4] = 1; } return 0; }
M(w_getfirst) { (void)t; return SELF ? SELF->a[3] : 0; }
M(w_visible) { (void)t; return SELF && SELF->a[2]; }
M(w_loc) { Ob *o = SELF; (void)g; ret2(t, o ? O->lastx : 0, o ? O->lasty : 0); return 0; }
static u64 appobj(Guest *g);
M(app_shared) { (void)t; return appobj(g); }
M(app_set1) { (void)t; if (SELF) SELF->a[1] = A(2); return 0; }
M(app_menu) { (void)t; if (SELF) SELF->a[2] = retain(g, A(2)); return 0; }
M(app_policy) { UN; return 1; }
M(app_term) { Ob *o = SELF; u64 im = o ? imp_(g, o->a[1], "applicationWillTerminate:") : 0; if (im) { u64 a[3] = {o->a[1], 0, 0}; g_call_sync(g, t, im, a, 3); } return g_runexit(g, t, 0); }
M(app_stop) { UN; O->stop = 1; return 0; }
M(app_key) { (void)t; for (int i = O->nwin - 1; i >= 0; i--) { Ob *o = ob(g, O->wins[i]); if (o && o->a[2]) return O->wins[i]; } return 0; }
M(app_wins) { u64 id; Ob *o = mk(g, "NSMutableArray", &id); (void)t; for (int i = 0; i < O->nwin; i++) if (ob(g, O->wins[i])) push(g, o, O->wins[i]); return autor(g, id); }
M(menu_init) { (void)t; if (SELF) sets(SELF, A(2) ? S(g, A(2)) : ""); return A(0); }
M(menu_add) { (void)t; push(g, SELF, A(2)); return 0; }
static u64 mitem(Guest *g, u64 id, u64 ti, u64 ac, u64 ke) { Ob *o = ob(g, id); sets(o, S(g, ti)); o->a[1] = ac; o->a[2] = ke ? retain(g, ke) : 0; return id; }
M(mi_init) { (void)t; return mitem(g, A(0), A(2), A(3), A(4)); }
M(menu_addt) { u64 id; (void)t; mk(g, "NSMenuItem", &id); mitem(g, id, A(2), A(3), A(4)); push(g, SELF, id); release(g, t, id); return id; }
M(mi_sub) { (void)t; if (SELF) SELF->a[3] = retain(g, A(2)); return 0; }
M(mi_tgt) { (void)t; if (SELF) SELF->a[4] = A(2); return 0; }
M(mi_sep) { u64 id; (void)t; mk(g, "NSMenuItem", &id); return autor(g, id); }
M(al_msg) { (void)t; if (SELF) SELF->a[0] = retain(g, A(2)); return 0; }
M(al_info) { (void)t; if (SELF) SELF->a[1] = retain(g, A(2)); return 0; }
M(al_btn) { (void)t; push(g, SELF, astr(g, S(g, A(2)))); return 0; }
M(al_run) { Ob *o = SELF; char m[600], b[3][20]; const char *p[3] = {"OK"}; int n = 1; if (!o) return 0; fmt(m, 600, "%s\n\n%s", S(g, o->a[0]), S(g, o->a[1])); if (o->n) { n = o->n > 3 ? 3 : o->n; for (int i = 0; i < n; i++) { scpy(b[i], S(g, o->v[i]), 20); p[i] = b[i]; } } int r = gw_msgbox(g, t, g->name, m, p, n); return r < 0 ? block(t) : 1000 + (u64)r; }
M(ev_loc) { ret2(t, SELF ? SELF->d[0] : 0, SELF ? SELF->d[1] : 0); return 0; }
M(sc_frame) { (void)t; return retr(g, 0, 0, W, H); }
M(sc_all) { u64 id; Ob *o = mk(g, "NSMutableArray", &id); (void)t; push(g, o, shared(g, "NSScreen")); return autor(g, id); }
M(one) { UN; return 1; }
M(dbl1) { (void)g; gretd(t, 1); return 0; }

static u64 mkev(Guest *g, u64 win, int ty, double x, double y, int k, int clicks) {
    static const u8 kc[26] = {0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6}, nc[10] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
    u64 id;
    Ob *o = mk(g, "NSEvent", &id);
    char b[8] = {0};
    int f = 0, code = 0;
    o->a[0] = (u64)ty; o->a[1] = win; o->a[4] = (u64)clicks; o->d[0] = x; o->d[1] = y;
    if (k >= K_CTRL && k < K_CTRL + 128) { f = 1 << 20; k -= K_CTRL; }
    if (k >= K_UP && k <= K_RIGHT) { b[0] = (char)0xEF; b[1] = (char)0x9C; b[2] = (char)(0x80 + k - K_UP); code = k == K_UP ? 126 : k == K_DOWN ? 125 : k == K_LEFT ? 123 : 124; }
    else if (k == '\n') { b[0] = 13; code = 36; } else if (k == 8 || k == 127) { b[0] = 127; code = 51; } else if (k == 27) { b[0] = 27; code = 53; } else if (k == 9) { b[0] = 9; code = 48; } else if (k == ' ') { b[0] = ' '; code = 49; }
    else if (k > 0 && k < 128) { b[0] = (char)k; int l = lower(k); if (l >= 'a' && l <= 'z') code = kc[l - 'a']; if (k >= '0' && k <= '9') code = nc[k - '0']; if (k >= 'A' && k <= 'Z') f |= 1 << 17; }
    o->a[2] = (u64)code; o->a[3] = (u64)f; o->a[5] = str(g, b);
    return autor(g, id);
}
M(ev_chars) { (void)t; return SELF ? SELF->a[5] : 0; }
static u64 hit(Guest *g, Thr *t, u64 v, double x, double y) {        /* x, y in window coordinates */
    Ob *o = ob(g, v);
    double ox, oy, lx = x, ly = y; int f;
    if (!o || o->VHID) return 0;
    vorg(g, t, v, &ox, &oy, &f);
    vlocal(g, t, v, &lx, &ly);
    if (lx < 0 || ly < 0 || lx >= o->d[2] || ly >= o->d[3]) return 0;
    for (int i = o->n - 1; i >= 0; i--) { u64 h = hit(g, t, o->v[i], x, y); if (h) return h; }
    return v;
}
static u64 respond(Guest *g, u64 v, const char *s) { for (int i = 0; v && i < 60; i++) { if (imp_(g, v, s)) return v; Ob *o = ob(g, v); if (!o) return 0; v = o->kind == K_WIN || o->kind == K_APP ? 0 : o->VSUP ? o->VSUP : o->VWIN; } return 0; }
static int action(Guest *g, Thr *t, u64 snd, u64 tgt, u64 ac) {       /* send a control's action; 1 if program code is now running */
    u64 im; HFn f;
    if (!ac) return 0;
    if (!tgt) { Ob *ap = ob(g, O->app); u64 c[4] = {0, 0, ap ? ap->a[1] : 0, O->app}; Ob *s = ob(g, snd); if (s && s->kind >= K_VIEW && s->kind <= K_IMGV) { c[0] = vwin(g, s); Ob *w = ob(g, c[0]); c[1] = w ? w->a[0] : 0; } else { c[0] = c_app_key(g, t); Ob *w = ob(g, c[0]); c[1] = w ? (w->a[3] ? w->a[3] : w->a[0]) : 0; } for (int i = 0; i < 4 && !tgt; i++) if (responds(g, c[i], ac)) tgt = c[i]; }
    if (!tgt) return 0;
    int k = find(g, rq(g, tgt), ac, &im, &f);
    u64 a[3] = {tgt, ac, snd};
    if (k == 1) { g_call(g, t, im, a, 3, g_again, 0); return 1; }
    if (k == 2) { Cpu sv = t->c; t->c.r[RDI] = tgt; t->c.r[RSI] = ac; t->c.r[RDX] = snd; f(g, t); if (t->act == ACT_RET) t->c = sv; else return 1; }
    return 0;
}
static int menukey(Guest *g, Thr *t, u64 m, int c) { Ob *o = ob(g, m); for (int i = 0; o && i < o->n; i++) { Ob *x = ob(g, o->v[i]); if (!x) continue; const char *k = x->a[2] ? S(g, x->a[2]) : ""; if (k[0] && lower(k[0]) == c && !k[1]) return action(g, t, o->v[i], x->a[4], x->a[1]) ? 1 : 2; if (x->a[3]) { int r = menukey(g, t, x->a[3], c); if (r) return r; } } return 0; }
/* a built-in control handles the mouse; 1 if program code is now running */
static int ctlmouse(Guest *g, Thr *t, u64 v, int ty, double x, double y) {
    Ob *o = ob(g, v), *w = ob(g, vwin(g, o));
    vlocal(g, t, v, &x, &y);
    int in = x >= 0 && y >= 0 && x < o->d[2] && y < o->d[3];
    if (o->VOFF) return 0;
    dirty(g, v);
    if (o->kind == K_BUTTON || o->kind == K_POPUP) {
        if (ty == 2) o->d[7] = 1;
        if (ty == 4) o->d[7] = in;
        if (ty != 3) return 0;
        o->d[7] = 0;
        if (!in) return 0;
        if (o->kind == K_POPUP) o->VST = o->n ? (o->VST + 1) % (u64)o->n : 0;
        else if (o->VTY == 3 || o->VTY == 1 || o->VTY == 2) o->VST = !o->VST;
        else if (o->VTY == 4) { Ob *p = ob(g, o->VSUP); for (int i = 0; p && i < p->n; i++) { Ob *c = ob(g, p->v[i]); if (c && c->kind == K_BUTTON && c->VTY == 4 && c->VACT == o->VACT) c->VST = 0; } o->VST = 1; }
        return action(g, t, v, o->VTGT, o->VACT);
    }
    if (o->kind == K_SLIDER) { double f = (x - 8) / (o->d[2] - 16); f = f < 0 ? 0 : f > 1 ? 1 : f; o->d[6] = o->d[4] + f * (o->d[5] - o->d[4]); return ty != 3 ? action(g, t, v, o->VTGT, o->VACT) : 0; }
    if (o->kind == K_FIELD && o->VTY & 1 && ty == 2) { int b, cw = 8 * fsc(g, o->VFONT, &b), k = (int)((x - 5 + cw / 2) / cw); o->VCAR = (u64)(k < 0 ? 0 : k > o->s.n ? o->s.n : k); if (w) w->a[3] = v; }
    return 0;
}
static int fieldkey(Guest *g, Thr *t, u64 v, int k) {
    Ob *o = ob(g, v);
    int c = (int)o->VCAR, n = o->s.n;
    if (c > n) c = n;
    dirty(g, v);
    if (k == K_LEFT) { if (c) c--; o->VCAR = (u64)c; return 0; }
    if (k == K_RIGHT) { if (c < n) c++; o->VCAR = (u64)c; return 0; }
    if (k == '\n') return action(g, t, v, o->VTGT, o->VACT);
    if (k == 8 || k == 127) { if (!c) return 0; memmove(o->s.b + c - 1, o->s.b + c, n - c + 1); o->s.n--; c--; }
    else if (k == K_DEL) { if (c >= n) return 0; memmove(o->s.b + c, o->s.b + c + 1, n - c); o->s.n--; }
    else if (k >= 32 && k < 127) { char b = (char)k; sb_addn(&o->s, &b, 1); memmove(o->s.b + c + 1, o->s.b + c, n - c); o->s.b[c++] = b; }
    else return 0;
    o->VCAR = (u64)c;
    u64 im = imp_(g, o->VDEL, "controlTextDidChange:");
    if (im) { u64 nt; Ob *x = mk(g, "NSNotification", &nt); x->a[1] = v; autor(g, nt); u64 a[3] = {o->VDEL, sel(g, "controlTextDidChange:"), nt}; g_call(g, t, im, a, 3, g_again, 0); return 1; }
    return 0;
}
static int event(Guest *g, Thr *t, u64 win, GEv *e) {                /* 1: program code is running, come back later */
    Ob *w = ob(g, win);
    double x = e->x, y = w->d[3] - 1 - e->y;
    if (e->type == 6) { w->d[2] = e->x; w->d[3] = e->y; resize(g, w->a[0], e->x, e->y); w->a[4] = 1; return call(g, t, w->a[1], "windowDidResize:", 0, 1) != 0; }
    if (e->type == 5) { if (imp_(g, w->a[1], "windowShouldClose:") && !dsync(g, t, w->a[1], "windowShouldClose:", 1)) return 0; w_shut(g, t, win); return 0; }
    if (e->type == 1) {
        if (e->k >= K_CTRL && e->k < K_CTRL + 128) { Ob *a = ob(g, O->app); int r = a ? menukey(g, t, a->a[2], e->k - K_CTRL) : 0; if (r) return r == 1; }
        Ob *f = ob(g, w->a[3]);
        if (f && f->kind == K_FIELD && f->VTY & 1) return fieldkey(g, t, w->a[3], e->k);
        int vk = e->k & 255;
        u64 ev = mkev(g, win, 10, x, y, e->k, 0), h = respond(g, w->a[3] ? w->a[3] : w->a[0], "keyDown:");
        if (!h) h = imp_(g, win, "keyDown:") ? win : 0;
        O->kdn[vk] = win; O->kkey[vk] = e->k;
        O->evt = ev;
        return h ? call(g, t, h, "keyDown:", ev, 1) != 0 : 0;
    }
    O->lastx = x; O->lasty = y;
    int k = e->type;
    if (k == 2) { if (ticks - O->lastclick < 45) O->clicks++; else O->clicks = 1; O->lastclick = ticks; O->track = hit(g, t, w->a[0], x, y); }
    if (k == 4 && !O->track) { u64 h = respond(g, hit(g, t, w->a[0], x, y), "mouseMoved:"); return h ? call(g, t, h, "mouseMoved:", mkev(g, win, 5, x, y, 0, 0), 1) != 0 : 0; }
    u64 v = O->track;
    Ob *o = ob(g, v);
    if (k == 3) O->track = 0;
    if (!o) return 0;
    if (o->kind > K_VIEW && o->kind <= K_IMGV && !imp_(g, v, "mouseDown:")) return ctlmouse(g, t, v, k, x, y);
    if (k == 2 && w->a[3] != v) { if (dsync(g, t, v, "acceptsFirstResponder", 0)) w->a[3] = v; w->a[4] = 1; }
    const char *s = k == 2 ? "mouseDown:" : k == 3 ? "mouseUp:" : "mouseDragged:";
    u64 h = respond(g, v, s);
    return h ? call(g, t, h, s, O->evt = mkev(g, win, k == 2 ? 1 : k == 3 ? 2 : 6, x, y, 0, O->clicks), 1) != 0 : 0;
}

/* ---------------------------------------------------------------- redraw */
static void ctldraw(Guest *g, u64 id) {
    Ob *o = ob(g, id), *w = ob(g, vwin(g, o));
    GfxTarget sv;
    if (o->kind <= K_VIEW || !canvas(g, &sv)) return;
    int bold, sc = fsc(g, o->VFONT, &bold), cw = 8 * sc, th = 16 * sc, a, foc = w && w->a[3] == id;
    int x = (int)GS->m[4], y = (int)(GS->m[3] < 0 ? GS->m[5] - o->d[3] : GS->m[5]), W_ = (int)o->d[2], H_ = (int)o->d[3];
    u32 fg = o->VOFF ? 0xA0A0A0 : crgb(g, o->VTCOL, 0x1D1D1F, &a);
    const char *s = S(g, id);
    int n = u8n(s);
    if (o->kind == K_BUTTON && (o->VTY == 3 || o->VTY == 4)) {
        int cy = y + H_ / 2;
        if (o->VTY == 4) { circ(x + 9, cy, 8, o->VST ? accent() : 0xB0B0B0, 255); circ(x + 9, cy, o->VST ? 3 : 7, 0xFFFFFF, 255); }
        else { rrect(x + 2, cy - 7, 15, 15, 4, o->VST ? accent() : 0xB0B0B0); if (!o->VST) rrect(x + 3, cy - 6, 13, 13, 3, 0xFFFFFF); else for (int k = 0; k < 2; k++) { line(x + 5, cy + k, x + 8, cy + 3 + k, 0xFFFFFF); line(x + 8, cy + 3 + k, x + 13, cy - 3 + k, 0xFFFFFF); } }
        dtext(x + 23, cy - th / 2, s, fg, sc, bold);
    } else if (o->kind == K_BUTTON || o->kind == K_POPUP) {
        int bh = H_ > 32 && o->VTY == 0 && sc == 1 && !o->VBG ? 28 : H_ - 2, by = y + (H_ - bh) / 2;
        if (o->kind == K_POPUP) { s = o->n ? S(g, o->v[o->VST % (u64)o->n]) : ""; n = u8n(s); }
        rrect(x + 1, by, W_ - 2, bh, 7, 0xC4BEB8);
        rrect(x + 2, by + 1, W_ - 4, bh - 2, 6, o->d[7] != 0 || (o->VTY != 0 && o->VTY != 7 && o->VST) ? 0xE3DAD2 : 0xFFFFFF);
        dtext(o->kind == K_POPUP ? x + 10 : x + (W_ - n * cw) / 2, by + (bh - th) / 2, s, fg, sc, bold);
        if (o->kind == K_POPUP) text(x + W_ - 18, by + (bh - 16) / 2, "v", 0x777777);
    } else if (o->kind == K_FIELD) {
        int f = (int)o->VTY, pd = f & 2 ? 5 : 2, ed = f & 1;
        if (f & 4) rect(x, y, W_, H_, crgb(g, o->VBG, 0xFFFFFF, &a));
        if (f & 2) frame(x, y, W_, H_, foc && ed ? accent() : 0xC4C4C4);
        int cols = (W_ - 2 * pd) / cw, ty = f & 16 || H_ > 2 * th ? y + 2 : y + (H_ - th) / 2, st = ed && (int)o->VCAR > cols - 1 ? (int)o->VCAR - cols + 1 : 0;
        if (cols < 1) cols = 1;
        char b[256];
        if (st > o->s.n) st = 0;
        for (const char *p = s + st;; ty += th) {
            int k = 0, sp = 0;
            while (p[k] && p[k] != '\n' && k < cols && k < 255) { b[k] = f & 8 ? '*' : p[k]; if (p[k] == ' ') sp = k; k++; }
            if (p[k] && p[k] != '\n' && sp && !ed) k = sp;
            b[k] = 0;
            int m = u8n(b);
            dtext(o->VAL == 2 ? x + (W_ - m * cw) / 2 : o->VAL == 1 ? x + W_ - pd - m * cw : x + pd, ty, b, fg, sc, bold);
            p += k;
            if (!*p || ed || ty + 2 * th > y + H_ + 4) break;
            p++;
        }
        if (foc && ed) { int tx = o->VAL == 2 ? x + (W_ - (o->s.n - st) * cw) / 2 : o->VAL == 1 ? x + W_ - pd - (o->s.n - st) * cw : x + pd; rect(tx + ((int)o->VCAR - st) * cw, ty, 1 + sc, th, accent()); }
    } else if (o->kind == K_SLIDER || o->kind == K_PROG) {
        double r = o->d[5] - o->d[4], v = r != 0 ? (o->d[6] - o->d[4]) / r : 0;
        int cy = y + H_ / 2, k;
        v = v < 0 ? 0 : v > 1 ? 1 : v;
        k = (int)(v * (W_ - 16));
        rrect(x + 4, cy - 3, W_ - 8, 6, 3, 0xD8D2CC); if (k > 0) rrect(x + 4, cy - 3, k + 4, 6, 3, accent());
        if (o->kind == K_SLIDER) { circ(x + 8 + k, cy, 9, 0xB8B0A8, 255); circ(x + 8 + k, cy, 8, 0xFFFFFF, 255); }
    }
    gfx_target_restore(&sv);
}
static void plan(Guest *g, Thr *t, u64 v, const int *pc, double ch) { /* flatten the view tree into a draw list */
    Ob *o = ob(g, v);
    double x, y; int f;
    if (!o || o->VHID || O->ndl >= 256) return;
    vorg(g, t, v, &x, &y, &f);
    Dl *d = &O->dl[O->ndl++];
    int top = (int)(ch - (f ? y : y + o->d[3])), left = (int)x;
    d->view = v;
    d->m[0] = 1; d->m[1] = d->m[2] = 0; d->m[3] = f ? 1 : -1; d->m[4] = x; d->m[5] = ch - y;
    d->c[0] = left > pc[0] ? left : pc[0]; d->c[1] = top > pc[1] ? top : pc[1];
    d->c[2] = left + (int)o->d[2] < pc[2] ? left + (int)o->d[2] : pc[2]; d->c[3] = top + (int)o->d[3] < pc[3] ? top + (int)o->d[3] : pc[3];
    int c[4];
    memcpy(c, d->c, sizeof c);
    for (int i = 0; i < o->n; i++) plan(g, t, o->v[i], c, ch);
}
static void mblit(Guest *g, Thr *t, u64 v);
static int mview(Ob *o);
static u64 drawk(Guest *g, Thr *t, u64 r, u64 *cx) {
    (void)r; (void)cx;
    while (O->idl < O->ndl && !g->dead) {
        Dl *d = &O->dl[O->idl++];
        Ob *o = ob(g, d->view);
        if (!o) continue;
        O->ngs = 0;
        memset(GS, 0, sizeof *GS);
        memcpy(GS->m, d->m, sizeof d->m); memcpy(GS->c, d->c, sizeof d->c);
        if (d->c[0] >= d->c[2] || d->c[1] >= d->c[3]) continue;
        if (o->VBG && o->kind == K_VIEW) { double b[4] = {0, 0, o->d[2], o->d[3]}; GS->fill = o->VBG; frect(g, b, 0, 0); }
        if (o->x && mview(o)) { mblit(g, t, d->view); if (mtype(g, rq(g, d->view))) continue; }
        u64 im = imp_(g, d->view, "drawRect:");
        if (!im) { ctldraw(g, d->view); continue; }
        u64 a[2] = {d->view, sel(g, "drawRect:")};
        /* the NSRect argument goes on the stack, just above the return address g_call pushes */
        g_call(g, t, im, a, 2, drawk, 0);
        double b[4] = {0, 0, o->d[2], o->d[3]};
        for (int i = 0; i < 4; i++) { union { double d; u64 u; } v = {b[i]}; STO(t->c.r[RSP] + 8 + i * 8, v.u, 8); }
        return 0;
    }
    O->ndl = O->idl = 0;
    O->drawing = 0;
    { Ob *w = ob(g, O->cvw); if (w) gw_present(g, (int)w->a[2]); }
    t->act = ACT_RETRY;
    return 0;
}
static int redrawn(Guest *g, Thr *t) {
    for (int i = 0; i < O->nwin; i++) {
        Ob *w = ob(g, O->wins[i]);
        if (!w || !w->a[2] || !w->a[4]) continue;
        w->a[4] = 0;
        O->cvw = O->wins[i];
        int c[4] = {0, 0, (int)w->d[2], (int)w->d[3]}, a;
        O->ngs = 0;
        memcpy(GS->c, c, sizeof c);
        GfxTarget sv;
        if (canvas(g, &sv)) { rect(0, 0, c[2], c[3], crgb(g, w->a[5], 0xECECEC, &a)); gfx_target_restore(&sv); }
        O->ndl = O->idl = 0;
        plan(g, t, w->a[0], c, w->d[3]);
        O->drawing = 1;
        drawk(g, t, 0, 0);
        return 1;
    }
    return 0;
}
#include "metal.h"
/* one turn of the run loop: 1 if something ran (or is now running) */
static int turn(Guest *g, Thr *t) {
    GEv e;
    double now = (double)plat_ns() / 1e9;
    for (int i = 0; i < O->nblk; i++) if (O->blkt[i] <= plat_ns()) { u64 b = O->blk[i]; for (int k = i; k < O->nblk - 1; k++) { O->blk[k] = O->blk[k + 1]; O->blkt[k] = O->blkt[k + 1]; } O->nblk--; g_call(g, t, rq(g, b + 16), &b, 1, g_again, 0); return 1; }
    for (int i = 0; i < O->nwin; i++) { Ob *w = ob(g, O->wins[i]); while (w && w->a[2] && gw_event(g, (int)w->a[2], &e)) { if (event(g, t, O->wins[i], &e)) return 1; if (O->stop || g->dead) return 1; w = ob(g, O->wins[i]); } }
    for (int k = 0; k < 256; k++) if (O->kdn[k] && !gw_key(O->kkey[k])) { u64 w = O->kdn[k]; Ob *o = ob(g, w); O->kdn[k] = 0; u64 h = o ? respond(g, o->a[3] ? o->a[3] : o->a[0], "keyUp:") : 0; if (h && call(g, t, h, "keyUp:", mkev(g, w, 11, 0, 0, O->kkey[k], 0), 1)) return 1; }
    for (int i = 0; i < O->ntm; i++) {
        u64 id = O->tm[i];
        Ob *o = ob(g, id);
        if (!o || !o->a[4]) { for (int k = i; k < O->ntm - 1; k++) O->tm[k] = O->tm[k + 1]; O->ntm--; release(g, t, id); i--; continue; }
        if (now < o->d[1]) continue;
        o->d[1] += o->d[0];
        if (o->d[1] < now) o->d[1] = now + o->d[0];
        if (!o->a[3]) o->a[4] = 0;
        if (o->a[2]) { u64 a[2] = {o->a[2], id}; g_call(g, t, rq(g, o->a[2] + 16), a, 2, g_again, 0); return 1; }
        u64 im; HFn f;
        if (find(g, rq(g, o->a[0]), o->a[1], &im, &f) == 1) { u64 a[3] = {o->a[0], o->a[1], o->a[6] ? o->a[5] : id}; g_call(g, t, im, a, 3, g_again, 0); return 1; }
        if (f) { Cpu sv = t->c; t->c.r[RDI] = o->a[0]; t->c.r[RSI] = o->a[1]; t->c.r[RDX] = o->a[5]; f(g, t); t->c = sv; }
    }
    if (redrawn(g, t)) return 1;
    return mturn(g, t);
}
M(app_run) {
    Ob *a = SELF;
    if (!a) return 0;
    if (O->launched < 2) {
        if (!O->launched) O->rbase = O->npool;
        const char *s = O->launched++ ? "applicationDidFinishLaunching:" : "applicationWillFinishLaunching:";
        u64 n; Ob *x = mk(g, "NSNotification", &n); x->a[0] = astr(g, "NSApplicationDidFinishLaunchingNotification"); retain(g, x->a[0]); x->a[1] = A(0); autor(g, n);
        if (O->launched == 2) postn(g, t, x->a[0], A(0), 0);
        if (!call(g, t, a->a[1], s, n, 1)) t->act = ACT_RETRY;
        return 0;
    }
    if (O->stop) { int s = O->stop; O->stop = 0; if (s == 2) return c_app_term(g, t); return 0; }
    drain(g, t, O->rbase);
    if (turn(g, t)) { if (t->act == ACT_RET) t->act = ACT_RETRY; return 0; }
    if (O->stop) { t->act = ACT_RETRY; return 0; }
    return block(t);
}
M(app_main) { char p[200]; scpy(p, g->exe, 200); char *a = (char *)sstr(p, ".app/"); if (a) { fmt(a, 200 - (int)(a - p), ".app/Contents/Info.plist"); int f = fs_resolve(p, 0); if (f > 0 && fs[f].data && (sstr(fs[f].data, "NSMainNibFile") || sstr(fs[f].data, "NSMainStoryboardFile"))) { g_die(g, "its windows are stored in an Interface Builder file, which Tandem can't read"); return 0; } } t->c.r[RDI] = O->app; return c_app_run(g, t); }
M(rl_run) { double end = 0; Ob *o = ob(g, A(3)); const char *s = seln(g, A(1)); if (s[3]) { if (s[3] == 'U') o = ob(g, A(2)); if (o) { c_date(g, t); end = o->d[0] - ob(g, O->pool[O->npool - 1])->d[0]; if (end <= 0) return 1; } } if (!O->ntm && !O->nblk && !nopen(g)) return 0; if (turn(g, t)) { if (t->act == ACT_RET) t->act = ACT_RETRY; return 0; } return block(t); }

static const Hm hms[] = {
#define C(c, s, f) {"+" c, s, c_##f}
#define I(c, s, f) {"-" c, s, c_##f}
    METAL_METHODS
    C("NSObject", "alloc", alloc), C("NSObject", "allocWithZone:", alloc), C("NSObject", "new", new), C("NSObject", "class", self), C("NSObject", "self", self), C("NSObject", "superclass", superclass), C("NSObject", "initialize", o_nop), C("NSObject", "load", o_nop), C("NSObject", "instancesRespondToSelector:", one), C("NSObject", "cancelPreviousPerformRequestsWithTarget:", o_nop),
    I("NSObject", "init", self), I("NSObject", "self", self), I("NSObject", "class", class), I("NSObject", "superclass", superclass), I("NSObject", "retain", o_retain), I("NSObject", "release", o_release), I("NSObject", "autorelease", o_autorelease), I("NSObject", "retainCount", retcount), I("NSObject", "dealloc", dealloc), I("NSObject", "isEqual:", isEqual), I("NSObject", "hash", hash), I("NSObject", "description", description), I("NSObject", "debugDescription", description), I("NSObject", "isKindOfClass:", isKind), I("NSObject", "isMemberOfClass:", isMember), I("NSObject", "respondsToSelector:", respSel), I("NSObject", "conformsToProtocol:", one), I("NSObject", "performSelector:", perform), I("NSObject", "performSelector:withObject:", perform), I("NSObject", "performSelector:withObject:withObject:", perform), I("NSObject", "performSelector:withObject:afterDelay:", performAfter), I("NSObject", "performSelectorOnMainThread:withObject:waitUntilDone:", performMain), I("NSObject", "copy", copy), I("NSObject", "mutableCopy", copy), I("NSObject", "awakeFromNib", o_nop), I("NSObject", "finalize", o_nop),
    C("NSString", "string", s_str), C("NSString", "stringWithFormat:", s_fmt), C("NSString", "localizedStringWithFormat:", s_fmt), C("NSString", "stringWithUTF8String:", s_utf8), C("NSString", "stringWithCString:encoding:", s_utf8), C("NSString", "stringWithString:", s_withs), C("NSMutableString", "stringWithCapacity:", s_str), C("NSString", "stringWithContentsOfFile:encoding:error:", s_file), I("NSString", "init", s_init), I("NSString", "initWithFormat:", s_initfmt), I("NSString", "initWithUTF8String:", s_initutf8), I("NSString", "initWithString:", s_inits), I("NSString", "initWithCapacity:", s_init), I("NSString", "initWithData:encoding:", s_initdata), I("NSString", "length", s_length), I("NSString", "characterAtIndex:", s_charat), I("NSString", "UTF8String", s_c), I("NSString", "cStringUsingEncoding:", s_c), I("NSString", "fileSystemRepresentation", s_c), I("NSString", "isEqualToString:", s_eq), I("NSString", "compare:", compare), I("NSString", "localizedCompare:", compare), I("NSString", "localizedStandardCompare:", s_cmpci), I("NSString", "caseInsensitiveCompare:", s_cmpci), I("NSString", "localizedCaseInsensitiveCompare:", s_cmpci), I("NSString", "intValue", s_int), I("NSString", "integerValue", s_int), I("NSString", "longLongValue", s_int), I("NSString", "doubleValue", s_double), I("NSString", "floatValue", s_float), I("NSString", "boolValue", s_bool), I("NSString", "stringByAppendingString:", s_app), I("NSString", "stringByAppendingFormat:", s_appf), I("NSMutableString", "appendString:", s_apps), I("NSMutableString", "appendFormat:", s_appsf), I("NSMutableString", "setString:", s_set), I("NSString", "uppercaseString", s_upper), I("NSString", "lowercaseString", s_lower), I("NSString", "capitalizedString", s_cap), I("NSString", "substringFromIndex:", s_from), I("NSString", "substringToIndex:", s_to), I("NSString", "substringWithRange:", s_range), I("NSString", "rangeOfString:", s_rangeof), I("NSString", "containsString:", s_contains), I("NSString", "hasPrefix:", s_prefix), I("NSString", "hasSuffix:", s_suffix), I("NSString", "stringByReplacingOccurrencesOfString:withString:", s_replace), I("NSString", "componentsSeparatedByString:", s_split), I("NSString", "stringByTrimmingCharactersInSet:", s_trim), I("NSString", "lastPathComponent", s_lastpath), I("NSString", "stringByAppendingPathComponent:", s_addpath), I("NSString", "dataUsingEncoding:", s_data), I("NSString", "writeToFile:atomically:encoding:error:", s_write), I("NSString", "copy", copy), I("NSString", "mutableCopy", mcopystr), I("NSString", "drawAtPoint:withAttributes:", st_at), I("NSString", "drawInRect:withAttributes:", st_in), I("NSString", "sizeWithAttributes:", st_size),
    I("NSAttributedString", "initWithString:attributes:", as_init), I("NSAttributedString", "initWithString:", as_initp), I("NSAttributedString", "string", f0), I("NSAttributedString", "length", s_length), I("NSAttributedString", "drawAtPoint:", st_at), I("NSAttributedString", "drawInRect:", st_in), I("NSAttributedString", "size", st_size),
    I("NSData", "length", d_len), I("NSData", "bytes", d_bytes), C("NSCharacterSet", "whitespaceCharacterSet", shared), C("NSCharacterSet", "whitespaceAndNewlineCharacterSet", shared), C("NSCharacterSet", "newlineCharacterSet", shared),
    C("NSNumber", "numberWithInt:", n_int), C("NSNumber", "numberWithInteger:", n_long), C("NSNumber", "numberWithLong:", n_long), C("NSNumber", "numberWithLongLong:", n_long), C("NSNumber", "numberWithUnsignedInt:", n_uint), C("NSNumber", "numberWithUnsignedInteger:", n_long), C("NSNumber", "numberWithUnsignedLong:", n_long), C("NSNumber", "numberWithUnsignedLongLong:", n_long), C("NSNumber", "numberWithBool:", n_bool), C("NSNumber", "numberWithChar:", n_int), C("NSNumber", "numberWithDouble:", n_double), C("NSNumber", "numberWithFloat:", n_float), I("NSNumber", "intValue", n_i), I("NSNumber", "integerValue", n_i), I("NSNumber", "unsignedIntegerValue", n_i), I("NSNumber", "unsignedIntValue", n_i), I("NSNumber", "longValue", n_i), I("NSNumber", "longLongValue", n_i), I("NSNumber", "charValue", n_i), I("NSNumber", "boolValue", n_b), I("NSNumber", "doubleValue", n_d), I("NSNumber", "floatValue", n_f), I("NSNumber", "stringValue", description), I("NSNumber", "compare:", compare), I("NSNumber", "isEqualToNumber:", isEqual),
#define COLL(c, m) C(c, "arrayWithObjects:count:", a_objs), C(c, "arrayWithObjects:", a_list), C(c, "array", c_new), C(m, "arrayWithCapacity:", c_new), C(c, "arrayWithObject:", a_with), C(c, "arrayWithArray:", a_witha)
    COLL("NSArray", "NSMutableArray"), I("NSArray", "initWithObjects:", a_ilist), I("NSArray", "initWithCapacity:", self), I("NSArray", "initWithArray:", a_inita), I("NSArray", "count", a_count), I("NSArray", "objectAtIndex:", a_at), I("NSArray", "objectAtIndexedSubscript:", a_at), I("NSArray", "firstObject", a_first), I("NSArray", "lastObject", a_last), I("NSMutableArray", "addObject:", a_add), I("NSMutableArray", "addObjectsFromArray:", a_adda), I("NSMutableArray", "insertObject:atIndex:", a_ins), I("NSMutableArray", "removeObjectAtIndex:", a_delat), I("NSMutableArray", "removeLastObject", a_dellast), I("NSMutableArray", "removeAllObjects", a_clear), I("NSMutableArray", "removeObject:", a_del), I("NSArray", "indexOfObject:", a_index), I("NSArray", "containsObject:", a_has), I("NSMutableArray", "setObject:atIndexedSubscript:", a_setat), I("NSMutableArray", "replaceObjectAtIndex:withObject:", a_setat), I("NSMutableArray", "exchangeObjectAtIndex:withObjectAtIndex:", a_xchg), I("NSArray", "componentsJoinedByString:", a_join), I("NSArray", "countByEnumeratingWithState:objects:count:", a_enum), I("NSArray", "sortedArrayUsingComparator:", a_sortb), I("NSArray", "sortedArrayUsingSelector:", a_sorts), I("NSMutableArray", "sortUsingComparator:", a_msortb), I("NSMutableArray", "sortUsingSelector:", a_msorts), I("NSArray", "enumerateObjectsUsingBlock:", a_each), I("NSArray", "isEqualToArray:", isEqual),
    C("NSSet", "set", c_new), C("NSSet", "setWithObjects:", a_list), C("NSSet", "setWithArray:", a_witha), I("NSSet", "count", a_count), I("NSSet", "containsObject:", a_has), I("NSMutableSet", "addObject:", a_add), I("NSMutableSet", "removeObject:", a_del), I("NSMutableSet", "removeAllObjects", a_clear), I("NSSet", "anyObject", a_first), I("NSSet", "allObjects", v_subs), I("NSSet", "countByEnumeratingWithState:objects:count:", a_enum),
    C("NSDictionary", "dictionary", c_new), C("NSMutableDictionary", "dictionaryWithCapacity:", c_new), C("NSDictionary", "dictionaryWithObjects:forKeys:count:", di_objs), C("NSDictionary", "dictionaryWithObjectsAndKeys:", di_list), C("NSDictionary", "dictionaryWithObject:forKey:", di_one), C("NSDictionary", "dictionaryWithDictionary:", a_witha), I("NSDictionary", "initWithCapacity:", self), I("NSDictionary", "count", a_count), I("NSDictionary", "objectForKey:", di_get), I("NSDictionary", "objectForKeyedSubscript:", di_get), I("NSDictionary", "valueForKey:", di_get), I("NSMutableDictionary", "setObject:forKey:", di_set), I("NSMutableDictionary", "setObject:forKeyedSubscript:", di_set), I("NSMutableDictionary", "setValue:forKey:", di_set), I("NSMutableDictionary", "removeObjectForKey:", di_del), I("NSMutableDictionary", "removeAllObjects", a_clear), I("NSDictionary", "allKeys", di_keys), I("NSDictionary", "allValues", di_vals), I("NSDictionary", "countByEnumeratingWithState:objects:count:", a_enum), I("NSDictionary", "enumerateKeysAndObjectsUsingBlock:", di_each),
    C("NSUserDefaults", "standardUserDefaults", shared), I("NSUserDefaults", "objectForKey:", di_get), I("NSUserDefaults", "stringForKey:", di_get), I("NSUserDefaults", "integerForKey:", ud_int), I("NSUserDefaults", "boolForKey:", ud_int), I("NSUserDefaults", "setObject:forKey:", di_set), I("NSUserDefaults", "setInteger:forKey:", ud_setint), I("NSUserDefaults", "setBool:forKey:", ud_setint), I("NSUserDefaults", "synchronize", one), I("NSUserDefaults", "registerDefaults:", o_nop),
    C("NSDate", "date", date), I("NSDate", "timeIntervalSince1970", date_1970), I("NSDate", "timeIntervalSinceReferenceDate", date_ref), C("NSDate", "timeIntervalSinceReferenceDate", date_ref), I("NSDate", "timeIntervalSinceDate:", date_since), I("NSDate", "timeIntervalSinceNow", date_now), I("NSDate", "compare:", compare),
    C("NSProcessInfo", "processInfo", shared), I("NSProcessInfo", "arguments", pi_args), I("NSProcessInfo", "processName", pi_name), I("NSProcessInfo", "setProcessName:", o_nop), I("NSProcessInfo", "systemUptime", uptime), I("NSProcessInfo", "operatingSystemVersionString", pi_name), C("NSBundle", "mainBundle", shared), I("NSBundle", "bundlePath", bundlepath), I("NSBundle", "resourcePath", bundlepath), I("NSBundle", "pathForResource:ofType:", respath), I("NSBundle", "infoDictionary", o_nop), I("NSBundle", "objectForInfoDictionaryKey:", o_nop), I("NSBundle", "bundleIdentifier", pi_name), C("NSFileManager", "defaultManager", shared), I("NSFileManager", "fileExistsAtPath:", fm_exists), I("NSFileManager", "contentsOfDirectoryAtPath:error:", fm_list), I("NSFileManager", "currentDirectoryPath", fm_home), I("NSLock", "lock", o_nop), I("NSLock", "unlock", o_nop), C("NSThread", "isMainThread", one), C("NSThread", "currentThread", shared), C("NSThread", "mainThread", shared), I("NSThread", "isMainThread", one),
    I("NSAutoreleasePool", "drain", o_nop), I("NSAutoreleasePool", "release", o_nop), C("NSNotificationCenter", "defaultCenter", shared), I("NSNotificationCenter", "addObserver:selector:name:object:", nc_add), I("NSNotificationCenter", "removeObserver:", nc_rem), I("NSNotificationCenter", "postNotificationName:object:", nc_post), I("NSNotificationCenter", "postNotificationName:object:userInfo:", nc_post), I("NSNotification", "name", f0), I("NSNotification", "object", f1), I("NSNotification", "userInfo", f3), C("NSException", "exceptionWithName:reason:userInfo:", ex_new), C("NSException", "raise:format:", ex_raisef), I("NSException", "raise", ex_raise), I("NSException", "reason", f2), I("NSException", "name", f0), I("NSError", "localizedDescription", description),
    C("NSTimer", "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:", tm_sched), C("NSTimer", "scheduledTimerWithTimeInterval:repeats:block:", tm_schedb), C("NSTimer", "timerWithTimeInterval:target:selector:userInfo:repeats:", tm_make), C("NSTimer", "timerWithTimeInterval:repeats:block:", tm_makeb), I("NSTimer", "invalidate", tm_inval), I("NSTimer", "isValid", f4), I("NSTimer", "userInfo", tm_info), I("NSTimer", "timeInterval", d0), C("NSRunLoop", "currentRunLoop", shared), C("NSRunLoop", "mainRunLoop", shared), I("NSRunLoop", "addTimer:forMode:", rl_add), I("NSRunLoop", "run", rl_run), I("NSRunLoop", "runUntilDate:", rl_run), I("NSRunLoop", "runMode:beforeDate:", rl_run),
    C("NSColor", "colorWithRed:green:blue:alpha:", col_rgb), C("NSColor", "colorWithCalibratedRed:green:blue:alpha:", col_rgb), C("NSColor", "colorWithDeviceRed:green:blue:alpha:", col_rgb), C("NSColor", "colorWithSRGBRed:green:blue:alpha:", col_rgb), C("NSColor", "colorWithWhite:alpha:", col_white), C("NSColor", "colorWithCalibratedWhite:alpha:", col_white), C("NSColor", "colorWithDeviceWhite:alpha:", col_white), C("NSColor", "colorWithHue:saturation:brightness:alpha:", col_hsb), C("NSColor", "colorWithCalibratedHue:saturation:brightness:alpha:", col_hsb), C("NSColor", "colorWithDeviceHue:saturation:brightness:alpha:", col_hsb), I("NSColor", "set", col_set), I("NSColor", "setFill", col_set), I("NSColor", "setStroke", col_set), I("NSColor", "colorWithAlphaComponent:", col_alpha), I("NSColor", "blendedColorWithFraction:ofColor:", col_blend), I("NSColor", "redComponent", d0), I("NSColor", "greenComponent", d1), I("NSColor", "blueComponent", d2), I("NSColor", "alphaComponent", d3), I("NSColor", "colorUsingColorSpaceName:", self), I("NSColor", "colorUsingColorSpace:", self), I("NSColor", "CGColor", self),
    C("NSFont", "systemFontOfSize:", fo_sys), C("NSFont", "boldSystemFontOfSize:", fo_bold), C("NSFont", "systemFontOfSize:weight:", fo_weight), C("NSFont", "monospacedSystemFontOfSize:weight:", fo_weight), C("NSFont", "monospacedDigitSystemFontOfSize:weight:", fo_weight), C("NSFont", "userFixedPitchFontOfSize:", fo_sys), C("NSFont", "userFontOfSize:", fo_sys), C("NSFont", "labelFontOfSize:", fo_sys), C("NSFont", "fontWithName:size:", fo_name), C("NSFont", "systemFontSize", fo_size), C("NSFont", "smallSystemFontSize", fo_size), C("NSFont", "labelFontSize", fo_size), I("NSFont", "pointSize", d0), I("NSParagraphStyle", "setAlignment:", set0), C("NSParagraphStyle", "defaultParagraphStyle", shared),
    C("NSBezierPath", "bezierPath", p_new), I("NSBezierPath", "init", p_init), C("NSBezierPath", "bezierPathWithRect:", p_rect), C("NSBezierPath", "bezierPathWithOvalInRect:", p_oval), C("NSBezierPath", "bezierPathWithRoundedRect:xRadius:yRadius:", p_round), I("NSBezierPath", "moveToPoint:", p_move), I("NSBezierPath", "lineToPoint:", p_line), I("NSBezierPath", "curveToPoint:controlPoint1:controlPoint2:", p_curve), I("NSBezierPath", "closePath", p_close), I("NSBezierPath", "appendBezierPathWithRect:", p_addrect), I("NSBezierPath", "appendBezierPathWithOvalInRect:", p_addoval), I("NSBezierPath", "appendBezierPathWithRoundedRect:xRadius:yRadius:", p_addround), I("NSBezierPath", "appendBezierPathWithArcWithCenter:radius:startAngle:endAngle:", p_arc), I("NSBezierPath", "appendBezierPathWithArcWithCenter:radius:startAngle:endAngle:clockwise:", p_arc), I("NSBezierPath", "setLineWidth:", p_lw), I("NSBezierPath", "lineWidth", d0), I("NSBezierPath", "setWindingRule:", p_rule), I("NSBezierPath", "removeAllPoints", p_clear), I("NSBezierPath", "fill", p_fill), I("NSBezierPath", "stroke", p_stroke), I("NSBezierPath", "bounds", p_bounds), I("NSBezierPath", "addClip", p_clip), C("NSBezierPath", "fillRect:", p_frect), C("NSBezierPath", "strokeRect:", p_srect), C("NSBezierPath", "strokeLineFromPoint:toPoint:", p_sline), C("NSBezierPath", "clipRect:", o_nop), C("NSBezierPath", "setDefaultLineWidth:", o_nop), I("NSGradient", "initWithStartingColor:endingColor:", gr_init), I("NSGradient", "drawInRect:angle:", gr_rect),
    C("NSGraphicsContext", "currentContext", gs_cur), C("NSGraphicsContext", "saveGraphicsState", gs_save), C("NSGraphicsContext", "restoreGraphicsState", gs_rest), I("NSGraphicsContext", "saveGraphicsState", gs_save), I("NSGraphicsContext", "restoreGraphicsState", gs_rest), I("NSGraphicsContext", "CGContext", cg_ctx), I("NSGraphicsContext", "graphicsPort", cg_ctx), I("NSGraphicsContext", "flushGraphics", o_nop), C("NSAffineTransform", "transform", af_new), I("NSAffineTransform", "translateXBy:yBy:", af_tr), I("NSAffineTransform", "scaleBy:", af_sc), I("NSAffineTransform", "scaleXBy:yBy:", af_sc), I("NSAffineTransform", "rotateByDegrees:", af_rot), I("NSAffineTransform", "rotateByRadians:", af_rot), I("NSAffineTransform", "concat", af_cat),
    I("NSResponder", "acceptsFirstResponder", o_nop), I("NSResponder", "becomeFirstResponder", one), I("NSResponder", "resignFirstResponder", one), I("NSResponder", "keyDown:", o_nop), I("NSResponder", "keyUp:", o_nop), I("NSResponder", "mouseDown:", o_nop), I("NSResponder", "mouseUp:", o_nop), I("NSResponder", "mouseDragged:", o_nop), I("NSResponder", "mouseMoved:", o_nop), I("NSResponder", "flagsChanged:", o_nop), I("NSResponder", "nextResponder", v_super), I("NSResponder", "interpretKeyEvents:", o_nop),
    I("NSView", "initWithFrame:", v_init), I("NSView", "init", v_init0), I("NSView", "frame", v_frame), I("NSView", "bounds", v_bounds), I("NSView", "visibleRect", v_bounds), I("NSView", "setFrame:", v_setframe), I("NSView", "setFrameOrigin:", v_setorigin), I("NSView", "setFrameSize:", v_setsize), I("NSView", "addSubview:", v_add), I("NSView", "removeFromSuperview", v_unlink), I("NSView", "subviews", v_subs), I("NSView", "superview", v_super), I("NSView", "window", v_window), I("NSView", "setNeedsDisplay:", v_dirty), I("NSView", "setNeedsDisplayInRect:", v_dirty), I("NSView", "display", v_dirty), I("NSView", "displayIfNeeded", v_dirty), I("NSView", "setHidden:", v_hide), I("NSView", "isHidden", v_hidden), I("NSView", "setAutoresizingMask:", v_mask), I("NSView", "setTag:", v_tag), I("NSView", "tag", v_gettag), I("NSView", "viewWithTag:", v_tagged), I("NSView", "convertPoint:fromView:", v_from), I("NSView", "convertPoint:toView:", v_to), I("NSView", "isFlipped", o_nop), I("NSView", "drawRect:", o_nop), I("NSView", "viewDidMoveToWindow", o_nop), I("NSView", "acceptsFirstMouse:", one), I("NSView", "sizeToFit", fitsize), I("NSView", "inLiveResize", o_nop), I("NSView", "layout", o_nop), I("NSView", "updateLayer", o_nop), I("NSView", "resetCursorRects", o_nop),
    I("NSControl", "setTarget:", ctl_target), I("NSControl", "setAction:", ctl_action), I("NSControl", "setEnabled:", ctl_enable), I("NSControl", "isEnabled", ctl_enabled), I("NSControl", "setStringValue:", ctl_sets), I("NSControl", "stringValue", ctl_gets), I("NSControl", "setIntValue:", ctl_setint), I("NSControl", "setIntegerValue:", ctl_setint), I("NSControl", "intValue", ctl_getint), I("NSControl", "integerValue", ctl_getint), I("NSControl", "setDoubleValue:", ctl_setd), I("NSControl", "doubleValue", ctl_getd), I("NSControl", "floatValue", ctl_getf), I("NSControl", "setFont:", ctl_font), I("NSControl", "setAlignment:", ctl_align), I("NSProgressIndicator", "setDoubleValue:", ctl_setd), I("NSProgressIndicator", "doubleValue", ctl_getd), I("NSProgressIndicator", "incrementBy:", pg_inc), I("NSProgressIndicator", "setMinValue:", sl_min), I("NSProgressIndicator", "setMaxValue:", sl_max), I("NSProgressIndicator", "startAnimation:", o_nop), I("NSProgressIndicator", "stopAnimation:", o_nop),
    C("NSButton", "buttonWithTitle:target:action:", b_with), C("NSButton", "checkboxWithTitle:target:action:", b_check), C("NSButton", "radioButtonWithTitle:target:action:", b_radio), I("NSButton", "setTitle:", ctl_sets), I("NSButton", "title", ctl_gets), I("NSButton", "state", b_state), I("NSButton", "setState:", b_setstate), I("NSButton", "setButtonType:", b_type), C("NSTextField", "labelWithString:", f_label), C("NSTextField", "wrappingLabelWithString:", f_label), C("NSTextField", "textFieldWithString:", f_label), I("NSTextField", "setEditable:", f_edit), I("NSTextField", "setBezeled:", f_bezel), I("NSTextField", "setBordered:", f_bezel), I("NSTextField", "setDrawsBackground:", f_drawbg), I("NSTextField", "setTextColor:", ctl_tcol), I("NSTextField", "setBackgroundColor:", ctl_bg), I("NSTextField", "setDelegate:", ctl_del), I("NSTextField", "delegate", ctl_getdel), C("NSSlider", "sliderWithValue:minValue:maxValue:target:action:", sl_with), I("NSSlider", "setMinValue:", sl_min), I("NSSlider", "setMaxValue:", sl_max), I("NSPopUpButton", "addItemWithTitle:", pu_add), I("NSPopUpButton", "addItemsWithTitles:", pu_adds), I("NSPopUpButton", "titleOfSelectedItem", pu_title), I("NSPopUpButton", "indexOfSelectedItem", pu_index), I("NSPopUpButton", "selectItemAtIndex:", b_setstate), I("NSPopUpButton", "initWithFrame:pullsDown:", v_init),
    I("NSWindow", "initWithContentRect:styleMask:backing:defer:", w_init), I("NSWindow", "makeKeyAndOrderFront:", w_front), I("NSWindow", "orderFront:", w_front), I("NSWindow", "orderFrontRegardless", w_front), I("NSWindow", "makeKeyWindow", w_front), I("NSWindow", "orderOut:", w_out), I("NSWindow", "close", w_close), I("NSWindow", "performClose:", w_close), I("NSWindow", "setTitle:", w_title), I("NSWindow", "title", ctl_gets), I("NSWindow", "contentView", f0), I("NSWindow", "setContentView:", w_setcv), I("NSWindow", "setDelegate:", w_del), I("NSWindow", "delegate", f1), I("NSWindow", "makeFirstResponder:", w_first), I("NSWindow", "firstResponder", w_getfirst), I("NSWindow", "setBackgroundColor:", w_bg), I("NSWindow", "center", o_nop), I("NSWindow", "frame", v_frame), I("NSWindow", "contentLayoutRect", v_bounds), I("NSWindow", "isVisible", w_visible), I("NSWindow", "isKeyWindow", w_visible), I("NSWindow", "mouseLocationOutsideOfEventStream", w_loc), I("NSWindow", "display", o_nop), I("NSWindow", "displayIfNeeded", o_nop), I("NSWindow", "backingScaleFactor", dbl1), I("NSWindow", "styleMask", o_nop), I("NSWindow", "miniaturize:", o_nop), I("NSWindow", "invalidateShadow", o_nop),
    C("NSApplication", "sharedApplication", app_shared), I("NSApplication", "run", app_run), I("NSApplication", "setDelegate:", app_set1), I("NSApplication", "delegate", f1), I("NSApplication", "setMainMenu:", app_menu), I("NSApplication", "mainMenu", f2), I("NSApplication", "setActivationPolicy:", app_policy), I("NSApplication", "activateIgnoringOtherApps:", o_nop), I("NSApplication", "activate", o_nop), I("NSApplication", "finishLaunching", o_nop), I("NSApplication", "terminate:", app_term), I("NSApplication", "stop:", app_stop), I("NSApplication", "keyWindow", app_key), I("NSApplication", "mainWindow", app_key), I("NSApplication", "windows", app_wins), I("NSApplication", "isActive", one), I("NSApplication", "currentEvent", o_nop), I("NSApplication", "hide:", o_nop), I("NSApplication", "orderFrontStandardAboutPanel:", o_nop), C("NSRunningApplication", "currentApplication", shared), I("NSRunningApplication", "activateWithOptions:", one),
    I("NSMenu", "init", menu_init), I("NSMenu", "initWithTitle:", menu_init), I("NSMenu", "addItem:", menu_add), I("NSMenu", "addItemWithTitle:action:keyEquivalent:", menu_addt), I("NSMenuItem", "init", mi_init), I("NSMenuItem", "initWithTitle:action:keyEquivalent:", mi_init), I("NSMenuItem", "setSubmenu:", mi_sub), I("NSMenuItem", "submenu", f3), I("NSMenuItem", "setTarget:", mi_tgt), I("NSMenuItem", "setTitle:", ctl_sets), I("NSMenuItem", "title", ctl_gets), C("NSMenuItem", "separatorItem", mi_sep), I("NSAlert", "setMessageText:", al_msg), I("NSAlert", "setInformativeText:", al_info), I("NSAlert", "addButtonWithTitle:", al_btn), I("NSAlert", "runModal", al_run),
    I("NSEvent", "type", f0), I("NSEvent", "window", f1), I("NSEvent", "keyCode", f2), I("NSEvent", "modifierFlags", f3), I("NSEvent", "clickCount", f4), I("NSEvent", "characters", ev_chars), I("NSEvent", "charactersIgnoringModifiers", ev_chars), I("NSEvent", "locationInWindow", ev_loc), I("NSEvent", "isARepeat", o_nop), I("NSEvent", "timestamp", uptime), I("NSEvent", "buttonNumber", o_nop), C("NSScreen", "mainScreen", shared), C("NSScreen", "screens", sc_all), I("NSScreen", "frame", sc_frame), I("NSScreen", "visibleFrame", sc_frame), I("NSScreen", "backingScaleFactor", dbl1), C("NSCursor", "arrowCursor", shared), C("NSCursor", "pointingHandCursor", shared), C("NSCursor", "crosshairCursor", shared), I("NSCursor", "set", o_nop), I("NSCursor", "push", o_nop), C("NSCursor", "hide", o_nop), C("NSCursor", "unhide", o_nop),
    {0, 0, 0}
};
#undef I
#undef C
static const Sym fns[] = {
#define P(n, f) {n, c_##f}
    P("objc_msgSend", msgSend), P("objc_msgSend_fpret", msgSend), P("objc_msgSendSuper2", msgSuper), P("objc_msgSend_stret", msgStret), P("objc_msgSendSuper2_stret", msgSuperStret), P("objc_alloc", o_alloc), P("objc_allocWithZone", o_alloc), P("objc_alloc_init", o_allocinit), P("objc_opt_new", o_allocinit), P("objc_opt_class", o_class), P("object_getClass", o_class), P("objc_opt_self", self), P("objc_opt_isKindOfClass", o_iskind), P("objc_opt_respondsToSelector", o_responds), P("objc_retain", o_retain), P("objc_release", o_release), P("objc_autorelease", o_autorelease), P("objc_storeStrong", o_storestrong), P("objc_retainAutoreleasedReturnValue", o_retain), P("objc_claimAutoreleasedReturnValue", o_retain), P("objc_unsafeClaimAutoreleasedReturnValue", self), P("objc_autoreleaseReturnValue", o_autorelease), P("objc_retainAutoreleaseReturnValue", o_retauto), P("objc_retainAutorelease", o_retauto), P("objc_autoreleasePoolPush", o_push), P("objc_autoreleasePoolPop", o_pop), P("objc_initWeak", o_storeweak), P("objc_storeWeak", o_storeweak), P("objc_loadWeakRetained", o_loadweakr), P("objc_loadWeak", o_loadweak), P("objc_destroyWeak", o_destroyweak), P("objc_copyWeak", o_copyweak), P("objc_moveWeak", o_copyweak), P("objc_setProperty", o_setprop), P("objc_setProperty_nonatomic", o_setprop), P("objc_setProperty_nonatomic_copy", o_setprop), P("objc_setProperty_atomic", o_setprop), P("objc_setProperty_atomic_copy", o_setprop), P("objc_getProperty", o_getprop), P("objc_getClass", o_getclass), P("objc_lookUpClass", o_getclass), P("sel_registerName", o_sel), P("sel_getUid", o_sel), P("sel_getName", self), P("objc_exception_throw", o_throw), P("objc_begin_catch", self), P("objc_end_catch", o_nop), P("objc_sync_enter", o_nop), P("objc_sync_exit", o_nop), P("objc_enumerationMutation", o_mut), P("objc_retainBlock", b_copy), P("_Block_copy", b_copy), P("_Block_release", b_release), P("_Block_object_assign", b_assign), P("_Block_object_dispose", b_dispose),
    P("MTLCreateSystemDefaultDevice", f_mtldev), P("MTLCopyAllDevices", f_mtldevs), P("dispatch_semaphore_create", sem_new), P("dispatch_semaphore_signal", sem_sig), P("dispatch_semaphore_wait", sem_wait),
    P("dispatch_async", d_async), P("dispatch_sync", d_sync), P("dispatch_after", d_after), P("dispatch_time", d_time), P("dispatch_get_global_queue", d_queue), P("dispatch_queue_create", d_queue), P("NSLog", nslog), P("NSClassFromString", clsfromstr), P("NSStringFromClass", strfromcls), P("NSStringFromSelector", strfromsel), P("NSSelectorFromString", selfromstr), P("NSApplicationMain", app_main), P("NSRectFill", cg_frect), P("NSFrameRect", framerect), P("NSRectFillUsingOperation", cg_frect), P("NSHomeDirectory", fm_home), P("NSUserName", pi_name), P("NSBeep", o_nop), P("CFRelease", o_release), P("CFRetain", o_retain), P("CFAbsoluteTimeGetCurrent", date_ref), P("CACurrentMediaTime", uptime),
    P("CGContextSetRGBFillColor", cg_col), P("CGContextSetRGBStrokeColor", cg_col), P("CGContextSetGrayFillColor", cg_col), P("CGContextSetGrayStrokeColor", cg_col), P("CGContextSetLineWidth", cg_lw), P("CGContextFillRect", cg_frect), P("CGContextStrokeRect", cg_srect), P("CGContextFillEllipseInRect", cg_foval), P("CGContextStrokeEllipseInRect", cg_foval), P("CGContextBeginPath", cg_begin), P("CGContextMoveToPoint", cg_move), P("CGContextAddLineToPoint", cg_line), P("CGContextAddCurveToPoint", cg_curve), P("CGContextClosePath", cg_close), P("CGContextAddRect", cg_addrect), P("CGContextAddArc", cg_arc), P("CGContextFillPath", cg_fill), P("CGContextStrokePath", cg_stroke), P("CGContextSaveGState", gs_save), P("CGContextRestoreGState", gs_rest), P("CGContextTranslateCTM", cg_tr), P("CGContextScaleCTM", cg_sc), P("CGContextRotateCTM", cg_rot), P("CGContextSetLineCap", o_nop), P("CGContextSetLineJoin", o_nop), P("CGContextSetShouldAntialias", o_nop),
    {0, 0}
};
static u64 appobj(Guest *g) { if (!O->app) { O->app = 1; mk(g, "NSApplication", &O->app); } return O->app; }
static u64 var(Guest *g, const char *s, u64 v) { for (int i = 0; i < O->ncst; i++) if (!scmp(O->cst[i].n, s)) return O->cst[i].at; if (O->ncst >= 128) return 0; u64 a = g_alloc(g, 32); wq(g, a, v); wq(g, a + 8, 0); wq(g, a + 16, 0); wq(g, a + 24, 0); scpy(O->cst[O->ncst].n, s, 56); O->cst[O->ncst++].at = a; return a; }
u64 mac_objc(Guest *g, const char *s) {
    int l = slen(s);
    if (starts(s, "OBJC_CLASS_$_")) {
        static const char *const kn[6] = {"NSConstantArray", "NSConstantDictionary", "NSConstantIntegerNumber", "NSConstantDoubleNumber", "NSConstantFloatNumber", "NSConstantDate"};
        oc(g);
        u64 c = O->rc[rcget(g, s + 13)].cls;
        for (int i = 0; i < 6; i++) if (!scmp(kn[i], s + 13)) O->kc[i] = c;
        return c;
    }
    if (starts(s, "__kCFBoolean") || starts(s, "kCFBoolean")) { oc(g); int st = s[0] == '_'; const char *n = st ? s : "__kCFBooleanTrue"; if (!st && sstr(s, "False")) n = "__kCFBooleanFalse"; static const char *const bn[2] = {"__kCFBooleanFalse", "__kCFBooleanTrue"}; int v = !scmp(n, bn[1]); if (!O->bools[v]) { u64 id; Ob *o = mk(g, "NSNumber", &id); o->a[0] = (u64)v; o->a[1] = 2; O->bools[v] = id; } return st ? O->bools[v] : var(g, s, O->bools[v]); }
    if (starts(s, "OBJC_METACLASS_$_")) { oc(g); return O->rc[rcget(g, s + 17)].meta; }
    if (starts(s, "OBJC_EHTYPE_$_") || !scmp(s, "_objc_empty_cache") || !scmp(s, "_objc_empty_vtable") || !scmp(s, "_dispatch_main_q")) { oc(g); return var(g, s, 0); }
    if (!scmp(s, "__CFConstantStringClassReference")) { oc(g); return O->rc[rcget(g, "__NSCFConstantString")].cls; }
    if (starts(s, "_NSConcrete")) { oc(g); int k = sstr(s, "Global") != 0; u64 a = var(g, s, 0); if (k || !sstr(s, "Malloc")) O->bk[k] = a; return a; }
    HFn f = g_sym(fns, s);
    if (f) { oc(g); for (int i = 1; i < g->nfn; i++) if (g->fn[i] == f && !scmp(g->fnname[i], s)) return THUNK_BASE + (u64)i * 16; return g_thunk(g, g_name(g, s), f); }
    if (s[0] == 'N' && s[1] == 'S') {
        oc(g);
        if (!scmp(s, "NSApp")) return var(g, s, appobj(g));
        if (starts(s, "NSZero")) return var(g, s, 0);
        if (l > 6 && (!scmp(s + l - 4, "Name") || !scmp(s + l - 4, "Mode") || !scmp(s + l - 4, "Role") || !scmp(s + l - 3, "Key") || !scmp(s + l - 6, "Domain") || !scmp(s + l - 5, "Modes") || sstr(s, "Notification") || sstr(s, "FontWeight"))) {
            if (sstr(s, "FontWeight")) { union { double d; u64 u; } v = {sstr(s, "Bold") || sstr(s, "Heavy") || sstr(s, "Black") ? 0.4 : sstr(s, "Semibold") ? 0.3 : sstr(s, "Medium") ? 0.23 : 0.0}; return var(g, s, v.u); }
            return var(g, s, str(g, s));
        }
    }
    return 0;
}
static u32 L32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 L64(const u8 *p) { return L32(p) | (u64)L32(p + 4) << 32; }
void mac_objc_image(Guest *g, const u8 *d, u32 n) {                  /* unique the program's selectors and learn its classes */
    const u8 *p = d + 32;
    for (u32 i = 0, c = L32(d + 16); i < c && p + 8 <= d + n; i++, p += L32(p + 4)) {
        if (L32(p) != 0x19) continue;
        for (u32 k = 0; k < L32(p + 64); k++) {
            const u8 *q = p + 72 + k * 80;
            u64 a = L64(q + 32), z = L64(q + 40);
            char b[128];
            if (!sncmp((const char *)q, "__objc_selrefs", 16)) { oc(g); for (u64 x = 0; x < z; x += 8) { rs(g, rq(g, a + x), b, 128); wq(g, a + x, sel(g, b)); } }
            else if (!sncmp((const char *)q, "__objc_classlist", 16)) { oc(g); for (u64 x = 0; x < z && O->ngc < 256; x += 8) { u64 cl = rq(g, a + x); O->gc[O->ngc].addr = cl; rs(g, rq(g, ro(g, cl) + 24), O->gc[O->ngc++].n, 80); } }
            else if (!sncmp((const char *)q, "__objc_catlist", 16)) { oc(g); for (u64 x = 0; x < z && O->ncats < 64; x += 8) O->cats[O->ncats++] = rq(g, a + x); }
        }
    }
}
void mac_objc_free(Guest *g) {
    if (!g->objc) return;
    for (int i = 0; i < O->nob; i++) { Ob *o = O->ob[i]; if ((uptr)o & 1 || !o) continue; mt_host(o->x); kfree(o->v); kfree(o->s.b); kfree(o->p); kfree(o); }
    for (int i = 0; i < 2048; i++) if (O->kob[i].o) { kfree(O->kob[i].o->v); kfree(O->kob[i].o->s.b); kfree(O->kob[i].o); }
    kfree(O->ob); kfree(O->pool); kfree(O);
    g->objc = 0;
}
