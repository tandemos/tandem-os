/* Tandem OS - freestanding C library: memory, strings, formatting, heap */
#include "os.h"

#define NB __attribute__((no_builtin))
#if defined(__i386__)
void *memset(void *d, int c, size_t n) {
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return r;
}
void memset32(u32 *d, u32 v, size_t n) { __asm__ volatile("rep stosl" : "+D"(d), "+c"(n) : "a"(v) : "memory"); }
void memcpy32(void *d, const void *s, size_t n) { __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(n)::"memory"); }
#else
NB void *memset(void *d, int c, size_t n) {
    u8 *p = d;
    while (n && ((uptr)p & 7)) { *p++ = (u8)c; n--; }
    u64 v = (u8)c; v |= v << 8; v |= v << 16; v |= v << 32;
    for (; n >= 8; n -= 8, p += 8) *(u64 *)p = v;
    while (n--) *p++ = (u8)c;
    return d;
}
NB void *memcpy(void *d, const void *s, size_t n) {
    u8 *a = d; const u8 *b = s;
    if ((((uptr)a | (uptr)b) & 7) == 0)
        for (; n >= 8; n -= 8, a += 8, b += 8) *(u64 *)a = *(const u64 *)b;
    while (n--) *a++ = *b++;
    return d;
}
NB void memset32(u32 *d, u32 v, size_t n) {
    if (n && ((uptr)d & 4)) { *d++ = v; n--; }
    u64 vv = ((u64)v << 32) | v;
    for (; n >= 2; n -= 2, d += 2) *(u64 *)d = vv;
    if (n) *d = v;
}
NB void memcpy32(void *d, const void *s, size_t n) { memcpy(d, s, n * 4); }
#endif
NB void *memmove(void *d, const void *s, size_t n) {
    u8 *a = d; const u8 *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
int scmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (u8)*a - (u8)*b; }
int sncmp(const char *a, const char *b, int n) {
    for (; n > 0; n--, a++, b++) { if (*a != *b) return (u8)*a - (u8)*b; if (!*a) return 0; }
    return 0;
}
int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int sieq(const char *a, const char *b) { while (*a && lower(*a) == lower(*b)) a++, b++; return lower(*a) == lower(*b); }
void scpy(char *d, const char *s, int n) { int i = 0; for (; i < n - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }
int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
const char *sstr(const char *h, const char *n) {
    int l = slen(n);
    for (; *h; h++) if (!sncmp(h, n, l)) return h;
    return 0;
}
const char *sistr(const char *h, const char *n) {
    int l = slen(n);
    for (; *h; h++) {
        int i = 0;
        while (i < l && h[i] && lower(h[i]) == lower(n[i])) i++;
        if (i == l) return h;
    }
    return 0;
}
int katoi(const char *s) {
    int v = 0, neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') neg = 1, s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

int vfmt(char *b, int n, const char *f, va_list ap) {
    int o = 0;
#define PUT(ch) do { if (o < n - 1) b[o] = (ch); o++; } while (0)
    for (; *f; f++) {
        if (*f != '%') { PUT(*f); continue; }
        f++;
        if (!*f) break;
        int z = 0, wd = 0, left = 0;
        if (*f == '-') { left = 1; f++; }
        if (*f == '0') { z = 1; f++; }
        while (*f >= '0' && *f <= '9') wd = wd * 10 + (*f++ - '0');
        char tmp[16];
        const char *s = tmp;
        int l = 0;
        switch (*f) {
        case 'd': case 'i': {
            int v = va_arg(ap, int);
            u32 u = v < 0 ? (u32)(-(long long)v) : (u32)v;
            char r[12]; int k = 0;
            do { r[k++] = '0' + u % 10; u /= 10; } while (u);
            if (v < 0) r[k++] = '-';
            while (k) tmp[l++] = r[--k];
            break;
        }
        case 'u': {
            u32 u = va_arg(ap, u32);
            char r[12]; int k = 0;
            do { r[k++] = '0' + u % 10; u /= 10; } while (u);
            while (k) tmp[l++] = r[--k];
            break;
        }
        case 'x': case 'X': {
            u32 u = va_arg(ap, u32);
            const char *dg = *f == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
            char r[12]; int k = 0;
            do { r[k++] = dg[u & 15]; u >>= 4; } while (u);
            while (k) tmp[l++] = r[--k];
            break;
        }
        case 's': s = va_arg(ap, const char *); if (!s) s = "(null)"; l = slen(s); break;
        case 'c': tmp[0] = (char)va_arg(ap, int); l = 1; break;
        default: tmp[0] = *f; l = 1;
        }
        if (!left) while (l < wd) { PUT(z ? '0' : ' '); wd--; }
        for (int i = 0; i < l; i++) PUT(s[i]);
        if (left) while (l < wd) { PUT(' '); wd--; }
    }
    if (n > 0) b[o < n ? o : n - 1] = 0;
    return o;
#undef PUT
}
int fmt(char *b, int n, const char *f, ...) {
    va_list a; va_start(a, f);
    int r = vfmt(b, n, f, a);
    va_end(a);
    return r;
}

/* ---- first-fit heap with coalescing ---- */
typedef struct HB { u32 size, free; struct HB *next; } __attribute__((aligned(16))) HB;
static HB *heap;
static u32 heap_sz;
void heap_init(uptr start, uptr end) {
    start = (start + 15) & ~(uptr)15;
#ifdef TEST_JUNK                          /* for tests: memory full of leftovers, like a real computer's */
    for (u32 *p = (u32 *)start, s = 1; (uptr)p < end && (uptr)p < start + (160u << 20); p++) *p = s = s * 1664525 + 1013904223;
#endif
    heap = (HB *)start;
    heap->size = (u32)(end - start - sizeof(HB));
    heap->free = 1;
    heap->next = 0;
    heap_sz = (u32)(end - start);
}
static HB *rover;                       /* where the next search starts */
void *kmalloc(u32 n) {
    n = (n + 15) & ~15u;
    HB *start = rover ? rover : heap, *h = start;
    for (int lap = 0; lap < 2; lap++, h = heap)
        for (; h && !(lap && h == start && h != heap); h = h->next) {
            if (!h->free) continue;
            while (h->next && h->next->free) {       /* join free neighbours as we pass them */
                if (h->next == start) start = h;
                if (h->next == rover) rover = h;
                h->size += h->next->size + sizeof(HB);
                h->next = h->next->next;
            }
            if (h->size < n) continue;
            if (h->size >= n + sizeof(HB) + 32) {
                HB *s = (HB *)((u8 *)(h + 1) + n);
                s->size = h->size - n - sizeof(HB);
                s->free = 1;
                s->next = h->next;
                h->next = s;
                h->size = n;
            }
            h->free = 0;
            rover = h->next;
            return h + 1;
        }
    rover = 0;
    klog("kmalloc: out of memory (%u bytes, %u of %u KB are used)", n, heap_used() >> 10, heap_sz >> 10);
    return 0;
}
void kfree(void *p) {
    if (!p) return;
    HB *h = (HB *)p - 1;
    h->free = 1;
    while (h->next && h->next->free) {
        if (h->next == rover) rover = h;
        h->size += h->next->size + sizeof(HB);
        h->next = h->next->next;
    }
}
u32 heap_used(void) {
    u32 u = 0;
    for (HB *h = heap; h; h = h->next) if (!h->free) u += h->size + sizeof(HB);
    return u;
}
u32 heap_total(void) { return heap_sz; }

static u32 rs = 0x9E3779B9;
u32 rnd(void) {
    if (rs == 0x9E3779B9) rs ^= (u32)cycles();
    rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5;
    return rs;
}

/* ---- growable string builder ---- */
void sb_addn(Sb *s, const char *t, int n) {
    if (s->n + n + 1 > s->cap) {
        int nc = s->cap ? s->cap * 2 : 256;
        while (nc < s->n + n + 1) nc *= 2;
        char *b = kmalloc(nc);
        if (!b) return;
        if (s->b) { memcpy(b, s->b, s->n); kfree(s->b); }
        s->b = b;
        s->cap = nc;
    }
    memcpy(s->b + s->n, t, n);
    s->n += n;
    s->b[s->n] = 0;
}
void sb_add(Sb *s, const char *t) { sb_addn(s, t, slen(t)); }
void sb_fmt(Sb *s, const char *f, ...) {
    char t[600];
    va_list a; va_start(a, f);
    vfmt(t, sizeof t, f, a);
    va_end(a);
    sb_add(s, t);
}
void sb_json(Sb *s, const char *t) {
    sb_add(s, "\"");
    for (; *t; t++) {
        u8 c = *t;
        if (c == 1) { if (t[1]) t++; continue; }
        if (c == '"' || c == '\\') { char e[3] = {'\\', (char)c, 0}; sb_add(s, e); }
        else if (c == '\n') sb_add(s, "\\n");
        else if (c < 32 || c > 126) sb_fmt(s, "\\u%04x", c);
        else sb_addn(s, (const char *)&c, 1);
    }
    sb_add(s, "\"");
}

int weekday(int y, int m, int d) {
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[(m - 1) % 12] + d) % 7;
}
