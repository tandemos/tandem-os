/* Tandem OS - installing to a disk, and keeping files on it (UEFI builds).
 *
 * The installer adds two partitions: an EFI System Partition that is a copy of the volume Tandem started from, and
 * "Tandem files". They go on a fresh GPT that takes over the whole disk, or into unused space on a disk that has other
 * systems. In the second case nothing that is there is moved, resized or written to; only the partition table changes,
 * last, and its backup copy before the main one, so there is a good table on the disk at every moment. Disks are reached through the firmware's Block I/O, so whatever the
 * firmware can boot from works. Only a person can start it: clicks and keys made by agents don't count.
 *
 * Files still live in memory. When Tandem starts from an installed disk, everything outside the system folders is
 * written to the files partition a few seconds after it changes. There are two slots, used in turn, each with
 * checksums, so losing power in the middle of a save leaves the save before it intact. */
#include "../os.h"
#include "../../ccl/efi.h"
#include "../net.h"

typedef struct { u32 MediaId; u8 Removable, Present, Logical, ReadOnly, WriteCaching; u32 BlockSize, IoAlign; u64 LastBlock; } Media;
typedef struct Bio {
    u64 Revision;
    Media *m;
    void *Reset;
    EFI_STATUS (*Read)(struct Bio *, u32 id, u64 lba, UINTN n, void *);
    EFI_STATUS (*Write)(struct Bio *, u32 id, u64 lba, UINTN n, void *);
    EFI_STATUS (*Flush)(struct Bio *);
} Bio;
static EFI_GUID gbio = {0x964e5b21, 0x6459, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static EFI_GUID gdp = {0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static EFI_GUID gpci = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};
static const u8 T_ESP[16] = {0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11, 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
static const u8 T_FILES[16] = {0x54, 0x41, 0x4E, 0x44, 0x45, 0x4D, 0x4F, 0x53, 0x8F, 0x11, 0x46, 0x49, 0x4C, 0x45, 0x53, 0x01};

/* sizes in bytes; positions on a disk are in its own blocks, of 512 or 4096 bytes */
#define MIB 1048576ull
#define ESPN (256 * MIB)                /* room for later versions */
#define SLOT (64 * MIB)                 /* two of them */
#define NEED (ESPN + 2 * SLOT)
#define CH (1u << 20)

u64 plat_ns(void);
static EFI_BOOT_SERVICES *BS;
static EFI_RUNTIME_SERVICES *RS;
static u8 *buf, *chk;                   /* 1 MiB each, page aligned: some drivers need aligned memory */
static Bio *src;                        /* the volume Tandem started from */
static u8 bootdp[1024];                 /* device path of the disk that volume is on */
static int bootn;
static EFI_HANDLE bootdev;

static u32 crc(const void *p, u64 n) { u32 c = 0; if (n) BS->CalculateCrc32((void *)p, n, &c); return c; }
static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 rd64(const u8 *p) { return rd32(p) | (u64)rd32(p + 4) << 32; }
static void wr32(u8 *p, u32 v) { for (int i = 0; i < 4; i++) p[i] = (u8)(v >> i * 8); }
static void wr64(u8 *p, u64 v) { wr32(p, (u32)v); wr32(p + 4, (u32)(v >> 32)); }

/* n bytes (whole blocks) at a block number, through the aligned buffer; 1 if it worked */
static int rd(Bio *b, u32 id, u64 lba, void *d, u64 n) {
    for (u64 at = 0; at < n; at += CH) {
        u64 k = n - at < CH ? n - at : CH;
        if (b->Read(b, id, lba + at / b->m->BlockSize, k, buf)) return 0;
        memcpy((u8 *)d + at, buf, k);
    }
    return 1;
}
static int wr(Bio *b, u32 id, u64 lba, const void *s, u64 n) {               /* writes, then reads back and compares */
    for (u64 at = 0; at < n; at += CH) {
        u64 k = n - at < CH ? n - at : CH;
        memcpy(buf, (const u8 *)s + at, k);
        if (b->Write(b, id, lba + at / b->m->BlockSize, k, buf)) return 0;
        if (b->Read(b, id, lba + at / b->m->BlockSize, k, chk) || memcmp(buf, chk, k)) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- which disks are there */
typedef struct { u64 at, n; u8 kind; } Seg;                                  /* a stretch of a disk; kind 0 unused, 1 macOS, 2 Windows, 3 Linux, 4 Tandem, 5 something else */
#define NSEG 16
typedef struct { Seg seg[NSEG]; int nseg; u64 unused; EFI_HANDLE h; Bio *io; u32 id, bs; u64 blocks, esp, fil, gap, gapn; int boot, tandem, gptok; char name[64], has[64], why[72]; } Disk;
#define MAXD 8
static Disk dk[MAXD];
#define NPL 14
static int ndk;

static int dplen(const u8 *p) {                                              /* bytes before the end node; 0 if it makes no sense */
    int n = 0;
    while (p[n] != 0x7F) { int l = p[n + 2] | p[n + 3] << 8; if (l < 4 || n + l > 1000) return 0; n += l; }
    return n;
}
static void sizestr(char *o, int n, u64 bytes) {
    u32 t = (u32)(bytes / 100000000ull);
    if (t >= 10) fmt(o, n, "%u.%u GB", t / 10, t % 10); else fmt(o, n, "%u MB", (u32)(bytes / 1000000));
}
/* a valid GPT (the main one, or the backup): returns its partition entries in a heap block (free it), or 0 */
static u8 *gptat(Bio *b, u32 id, u64 lba, u32 *cnt, u8 *hdr) {
    static u8 t[4096];
    u8 h[92];
    if (b->m->BlockSize > sizeof t || !rd(b, id, lba, t, b->m->BlockSize) || memcmp(t, "EFI PART", 8)) return 0;
    memcpy(h, t, 92);
    u32 want = rd32(h + 16), n = rd32(h + 80), sz = rd32(h + 84);
    if (rd32(h + 12) != 92 || sz != 128 || !n || n > 128 || rd64(h + 24) != lba) return 0;
    wr32(h + 16, 0);
    if (crc(h, 92) != want) return 0;
    u8 *e = kmalloc(128 * 128);
    if (!e) return 0;
    if (!rd(b, id, rd64(h + 72), e, 128 * 128) || crc(e, (u64)n * 128) != rd32(h + 88)) { kfree(e); return 0; }
    *cnt = n;
    if (hdr) memcpy(hdr, h, 92);
    return e;
}
static u8 *gpt(Bio *b, u32 id, u32 *cnt) { u8 *e = gptat(b, id, 1, cnt, 0); return e ? e : gptat(b, id, b->m->LastBlock, cnt, 0); }
/* where Tandem is on this disk: a files partition with an EFI partition right before it */
static int ours(const u8 *e, u32 n, u32 bs, u64 *esp, u64 *fil) {
    for (u32 i = 0; i < n; i++) {
        const u8 *f = e + i * 128;
        u64 at = rd64(f + 32);
        if (memcmp(f, T_FILES, 16) || rd64(f + 40) != at + 2 * SLOT / bs - 1) continue;
        for (u32 k = 0; k < n; k++) if (!memcmp(e + k * 128, T_ESP, 16) && rd64(e + k * 128 + 40) == at - 1 && rd64(e + k * 128 + 32) == at - ESPN / bs) { *fil = at; *esp = at - ESPN / bs; return 1; }
    }
    return 0;
}
/* The largest unused stretch, aligned to 1 MiB. 0 if both copies of the table aren't there and equal, or anything about them is odd: then we keep off. */
static int freespace(Bio *b, u32 id, u64 *at, u64 *len) {
    u32 n = 0, m = 0, bs = b->m->BlockSize, slots = 0;
    u64 tot = b->m->LastBlock + 1, al = MIB / bs;
    u8 h[92], g[92], *e = gptat(b, id, 1, &n, h), *f = gptat(b, id, tot - 1, &m, g);
    int ok = e && f && n == m && !memcmp(e, f, (size_t)n * 128) && rd64(h + 32) == tot - 1 && rd64(g + 32) == 1 && rd64(h + 72) == 2 && rd64(g + 72) == tot - 1 - 16384 / bs;
    u64 lo = rd64(h + 40), hi = rd64(h + 48);
    if (ok && (lo < 2 + 16384 / bs || hi >= tot - 1 - 16384 / bs || lo > hi || lo != rd64(g + 40) || hi != rd64(g + 48))) ok = 0;
    *at = *len = 0;
    for (u32 i = 0; ok && i < n; i++) {
        const u8 *p = e + i * 128;
        static const u8 z[16];
        if (!memcmp(p, z, 16)) { slots++; continue; }
        u64 s = rd64(p + 32), t = rd64(p + 40);
        if (s < lo || t > hi || s > t) ok = 0;
        for (u32 k = 0; k < i; k++) if (memcmp(e + k * 128, z, 16) && s <= rd64(e + k * 128 + 40) && rd64(e + k * 128 + 32) <= t) ok = 0;      /* overlapping */
    }
    for (u32 i = 0; ok && slots >= 2 && i <= n; i++) {                       /* a gap starts at the front or behind a partition */
        static const u8 z[16];
        if (i < n && !memcmp(e + i * 128, z, 16)) continue;
        u64 s = i < n ? rd64(e + i * 128 + 40) + 1 : lo, t = hi + 1;
        s = (s + al - 1) / al * al;
        int in = 0;
        for (u32 k = 0; k < n; k++) {
            const u8 *p = e + k * 128;
            if (!memcmp(p, z, 16)) continue;
            u64 a = rd64(p + 32);
            if (a <= s && rd64(p + 40) >= s) in = 1;
            if (a > s && a < t) t = a;
        }
        if (!in && t > s && t - s > *len) { *at = s; *len = t - s; }
    }
    kfree(e); kfree(f);
    return ok;
}
/* line i of what is on the disk, in the order it lies there: partitions with name and size, and the unused stretches of 1 MB and more. 0 when there are no more. */
static int partline(const u8 *e, u32 n, u32 bs, u64 last, int i, char *o, int on) {
    static const struct { u32 t; const char *n; } K[] = {{0x7C3457EF, "macOS"}, {0x48465300, "Mac files"}, {0xEBD0A0A2, "Windows or data"}, {0xDE94BBA4, "Windows recovery"}, {0x0FC63DAF, "Linux"}, {0x4F68BCE3, "Linux"}, {0x44479540, "Linux"}, {0xE6D6D379, "Linux LVM"}, {0x0657FD6D, "Linux swap"}, {0xBC13C2FF, "Linux boot"}, {0xC12A7328, "Startup files (EFI)"}, {0xE3C9E316, "Windows reserved"}, {0x426F6F74, "Mac startup"}, {0x52637672, "Mac recovery"}};
    u64 at = 0; int k = 0; char z[24];
    for (;;) {
        const u8 *b = 0; u64 s = last + 1;
        for (u32 j = 0; j < n; j++) { const u8 *p = e + j * 128; u64 a = rd64(p + 32); if (rd32(p) && a >= at && a < s) { s = a; b = p; } }
        if (s > at && (s - at) * bs >= MIB * 2 && k++ == i) { sizestr(z, sizeof z, (s - at) * bs); fmt(o, on, "%s   unused", z); return 1; }
        if (!b) return 0;
        if (k++ == i) {
            char nm[37]; int l = 0; const char *t = "Unknown";
            for (; l < 36; l++) { int c = b[56 + l * 2] | b[57 + l * 2] << 8; if (!c) break; nm[l] = c >= 32 && c < 127 ? (char)c : '?'; } nm[l] = 0;
            for (int q = 0; q < (int)(sizeof K / sizeof K[0]); q++) if (K[q].t == rd32(b)) t = K[q].n;
            sizestr(z, sizeof z, (rd64(b + 40) - s + 1) * bs); fmt(o, on, "%s   %s%s%s%s", z, t, l ? " \"" : "", nm, l ? "\"" : ""); return 1;
        }
        at = rd64(b + 40) + 1; if (at <= s) return 0;
    }
}
static int parts(Disk *d, char o[][72], int max) { u32 n; int k = 0; u8 *e = d->bs == 512 || d->bs == 4096 ? gpt(d->io, d->id, &n) : 0; if (!e) return 0; while (k < max && partline(e, n, d->bs, d->io->m->LastBlock, k, o[k], 72)) k++; kfree(e); return k; }
static void segments(Disk *d, const u8 *e, u32 n) {
    u64 at_ = 0, last = d->io->m->LastBlock; d->nseg = 0; d->unused = 0;
    for (int g = 0; g < 260; g++) {
        const u8 *b = 0; u64 s = last + 1; for (u32 j = 0; j < n; j++) { const u8 *p = e + j * 128; u64 a = rd64(p + 32); if (rd32(p) && a >= at_ && a < s) { s = a; b = p; } }
        if (s > at_ && (s - at_) * d->bs >= MIB * 2) { d->unused += s - at_; if (d->nseg < NSEG) d->seg[d->nseg++] = (Seg){at_, s - at_, 0}; } if (!b) return;
        u32 t = rd32(b); u64 end = rd64(b + 40); if (end < s) return; int k = t == 0x7C3457EF || t == 0x48465300 ? 1 : t == 0xEBD0A0A2 || t == 0xDE94BBA4 || t == 0xE3C9E316 ? 2 : t == 0x0FC63DAF || t == 0x4F68BCE3 || t == 0x44479540 || t == 0x0657FD6D ? 3 : !memcmp(b, T_FILES, 16) || (d->tandem && s == d->esp) ? 4 : 5; if (d->nseg < NSEG) d->seg[d->nseg++] = (Seg){s, end - s + 1, (u8)k}; at_ = end + 1;
    }
}
static const u32 segc[6] = {0xDDD6CC, 0x8E8E98, 0x3D8BDD, 0xE0A030, 0xD97757, 0x9A8FB0}; static const char *const segn[6] = {"free", "macOS", "Windows", "Linux", "Tandem", "other"};
static void diskmap(const Disk *d, int x, int y, int w, int h, u64 take) {    /* take: draw this much of the biggest gap as Tandem already */
    rrect(x, y, w, h, 4, 0xCFC7BC); if (!d->blocks) return; int px0 = x;
    for (int i = 0; i < d->nseg; i++) { const Seg *s = &d->seg[i]; int a = x + (int)(s->at * (u64)w / d->blocks), b = x + (int)((s->at + s->n) * (u64)w / d->blocks); if (a < px0) a = px0; if (b < a + 3) b = a + 3; if (b > x + w) b = x + w; if (b <= a) continue; rect(a, y, b - a, h, segc[s->kind]); if (take && !s->kind && d->gap >= s->at && d->gap < s->at + s->n) { int g = (int)(take / d->bs * (u64)w / d->blocks); if (g < 6) g = 6; if (g > b - a) g = b - a; rect(a, y, g, h, segc[4]); } if (i) rect(a, y, 1, h, 0xFFFFFF); px0 = b; }
}
static void look(Disk *d) {                                                  /* what's on it, so nobody erases the wrong one */
    static const struct { u32 t; const char *n; } K[] = {{0x7C3457EF, "macOS"}, {0x48465300, "Mac files"}, {0xEBD0A0A2, "Windows or data"}, {0xDE94BBA4, "Windows"}, {0x0FC63DAF, "Linux"}, {0x4F68BCE3, "Linux"}, {0x44479540, "Linux"}, {0xE6D6D379, "Linux"}};
    u32 n;
    static u8 s[4096];
    u8 *e = gpt(d->io, d->id, &n);
    if (e) {
        int parts = 0, seen = 0, l;
        d->tandem = ours(e, n, d->bs, &d->esp, &d->fil);
        d->gptok = freespace(d->io, d->id, &d->gap, &d->gapn); segments(d, e, n);
        fmt(d->has, sizeof d->has, "has ");
        for (u32 i = 0; i < n; i++) {
            const u8 *p = e + i * 128;
            if (!rd32(p)) continue;
            parts++;
            for (int k = 0; k < (int)(sizeof K / sizeof K[0]); k++)
                if (K[k].t == rd32(p) && !sstr(d->has, K[k].n)) { l = slen(d->has); fmt(d->has + l, (int)sizeof d->has - l, "%s%s", seen++ ? ", " : "", K[k].n); }
        }
        if (d->tandem) { l = slen(d->has); fmt(d->has + l, (int)sizeof d->has - l, "%sTandem", seen++ ? ", " : ""); }
        if (!seen) fmt(d->has, sizeof d->has, parts ? "has %d partition(s)" : "no partitions on it", parts);
        kfree(e);
    } else if (!rd(d->io, d->id, 0, s, d->bs)) { scpy(d->has, "can't be read", sizeof d->has); scpy(d->why, "The disk can't be read", sizeof d->why); }
    else if (s[510] == 0x55 && s[511] == 0xAA) {
        if (!memcmp(s + 82, "FAT", 3) || !memcmp(s + 54, "FAT", 3) || !memcmp(s + 3, "EXFAT", 5) || !memcmp(s + 3, "NTFS", 4)) {
            char v[12] = "";
            if (!memcmp(s + 82, "FAT32", 5)) memcpy(v, s + 71, 11); else if (!memcmp(s + 54, "FAT", 3)) memcpy(v, s + 43, 11);
            v[11] = 0;
            for (int i = 10; i >= 0 && v[i] == ' '; i--) v[i] = 0;
            for (int i = 0; v[i]; i++) if (v[i] < 32 || v[i] > 126) v[i] = '?';
            fmt(d->has, sizeof d->has, v[0] ? "a drive called %s" : "a drive for files", v);
        } else scpy(d->has, "has partitions or files", sizeof d->has);
    } else {                                                                 /* only call it empty if it is: this may be an encrypted disk, say */
        int any = 0;
        for (u32 o = 0; o < CH && !any; o += 65536) {
            if (d->io->Read(d->io, d->id, o / d->bs, 65536, buf)) { any = 1; break; }
            for (u32 i = 0; i < 65536 && !any; i++) any = buf[i] != 0;
        }
        scpy(d->has, any ? "has something on it that Tandem doesn't recognise" : "looks empty", sizeof d->has); if (!any) d->unused = d->blocks;
    }
}
static void scan(void) {
    static int once;
    UINTN n = 0;
    EFI_HANDLE *hs = 0;
    if (!once++ && !BS->LocateHandleBuffer(2, &gpci, 0, &n, &hs) && hs) {    /* fast-booting firmware skips disks it didn't boot from */
        for (UINTN i = 0; i < n; i++) {
            void **io; u32 cls = 0;
            if (BS->HandleProtocol(hs[i], &gpci, (void **)&io)) continue;
            EFI_STATUS (*rdcfg)(void *, u32, u32, UINTN, void *) = (EFI_STATUS (*)(void *, u32, u32, UINTN, void *))io[6];
            if (!rdcfg(io, 2, 8, 1, &cls) && cls >> 24 == 1) BS->ConnectController(hs[i], 0, 0, 1);
        }
        BS->FreePool(hs);
    }
    n = 0; hs = 0; ndk = 0;
    if (BS->LocateHandleBuffer(2, &gbio, 0, &n, &hs) || !hs) return;
    for (UINTN i = 0; i < n && ndk < MAXD; i++) {
        Bio *b;
        u8 *p = 0;
        if (BS->HandleProtocol(hs[i], &gbio, (void **)&b) || !b->m || b->m->Logical || !b->m->Present || b->m->LastBlock < 2048) continue;
        int pn = BS->HandleProtocol(hs[i], &gdp, (void **)&p) || !p ? 0 : dplen(p), boot = bootn && pn == bootn && !memcmp(p, bootdp, (size_t)bootn);
        if ((b->m->ReadOnly || b->m->BlockSize == 2048) && !boot) continue;  /* discs */
        Disk *d = &dk[ndk++];
        memset(d, 0, sizeof *d);
        d->h = hs[i]; d->io = b; d->id = b->m->MediaId; d->bs = b->m->BlockSize; d->blocks = b->m->LastBlock + 1; d->boot = boot;
        const char *bus = b->m->Removable ? "Removable disk" : "Disk";
        for (int k = 0; k < pn; k += p[k + 2] | p[k + 3] << 8) if (p[k] == 3) {
            int t = p[k + 1];
            if (t == 5 || t == 15 || t == 16) bus = "USB drive"; else if (t == 23) bus = "NVMe SSD"; else if (t == 18 || t == 1) bus = "SATA disk"; else if (t == 26 || t == 29) bus = "Memory card";
        }
        char z[24];
        sizestr(z, sizeof z, d->blocks * b->m->BlockSize);
        fmt(d->name, sizeof d->name, "%s, %s", bus, z);
        if (d->bs != 512 && d->bs != 4096) { scpy(d->has, "", 2); fmt(d->why, sizeof d->why, "Its %u-byte sectors aren't supported yet", b->m->BlockSize); }
        else look(d);
        if (boot) scpy(d->why, "Tandem is running from this one", sizeof d->why);
        else if (!d->why[0] && d->blocks * d->bs < NEED + 4 * MIB) scpy(d->why, "Too small: Tandem needs 400 MB", sizeof d->why);
    }
    BS->FreePool(hs);
}
static Bio *bootdisk(u32 *id) {
    UINTN n = 0;
    EFI_HANDLE *hs = 0;
    Bio *r = 0;
    if (!bootn || BS->LocateHandleBuffer(2, &gbio, 0, &n, &hs) || !hs) return 0;
    for (UINTN i = 0; i < n && !r; i++) {
        Bio *b; u8 *p;
        if (BS->HandleProtocol(hs[i], &gbio, (void **)&b) || !b->m || b->m->Logical || !b->m->Present || BS->HandleProtocol(hs[i], &gdp, (void **)&p)) continue;
        if (dplen(p) == bootn && !memcmp(p, bootdp, (size_t)bootn)) { r = b; *id = b->m->MediaId; }
    }
    BS->FreePool(hs);
    return r;
}

/* ---------------------------------------------------------------- installing */
static int st;                          /* 0 idle, 1 writing, 2 finished, 3 failed */
static int how;                         /* 0 the whole disk, 1 updating (files are kept), 2 into free space */
static u64 pesp, pfil;                  /* where the two partitions are, or will be */
static u8 *otab;                        /* free space: the partition table as it was when we looked */
static int entry;                       /* 1 if the firmware's boot menu now lists Tandem */
static Disk sel, tg;                   /* own copies: the list is rebuilt whenever anyone looks at the disks */
static u64 fatn, at;
static char msg[110];

static int ust;                         /* an update from the network: 0 no, 1 writing, 2 done, 3 failed */
static char *mem;                       /* ... which is here, all of it */
static u64 memoff;
static int fail(const char *m) {
    if (how >= 3) { ust = 3; st = 0; how = 0; kfree(mem); mem = 0; scpy(msg, m, sizeof msg); return 0; }
    st = 3; scpy(msg, m, sizeof msg); klog("install: failed: %s", m); redraw = 1; return 0; }
static u64 srcsize(void) {                                                   /* size of the volume we started from, from its own boot sector */
    static u8 s[4096];
    if (!src || !src->m->Present || src->m->BlockSize > 4096 || !rd(src, src->m->MediaId, 0, s, src->m->BlockSize)) return 0;
    if (memcmp(s + 3, "TANDEMCC", 8) || s[510] != 0x55 || s[511] != 0xAA) return 0;
    u64 n = (u64)(s[19] | s[20] << 8 ? (u32)(s[19] | s[20] << 8) : rd32(s + 32)) * (s[11] | s[12] << 8);
    return n && n <= (src->m->LastBlock + 1) * src->m->BlockSize ? n : 0;
}
static int blocksize(u8 *s, u32 bs) {                                        /* the volume's first sector, for a disk with other blocks. tools/mkfat.py lays everything out on 4096-byte borders */
    u32 o = s[11] | s[12] << 8, tot = s[19] | s[20] << 8 ? (u32)(s[19] | s[20] << 8) : rd32(s + 32);
    u32 spc = s[13] * o, rsv = (s[14] | s[15] << 8) * o, f = (s[22] | s[23] << 8) * o, root = (u32)(s[17] | s[18] << 8) * 32;
    u64 n = (u64)tot * o;
    if (o == bs) return 1;
    if (!o || spc % bs || rsv % bs || f % bs || root % bs || n % bs || !(spc / bs)) return 0;
    s[11] = (u8)bs; s[12] = (u8)(bs >> 8); s[13] = (u8)(spc / bs); s[14] = (u8)(rsv / bs); s[15] = (u8)(rsv / bs >> 8);
    s[22] = (u8)(f / bs); s[23] = (u8)(f / bs >> 8);
    n /= bs;
    s[19] = s[20] = 0; wr32(s + 32, 0);
    if (n < 65536) { s[19] = (u8)n; s[20] = (u8)(n >> 8); } else wr32(s + 32, (u32)n);
    return 1;
}
static int same(const Disk *d) {                                             /* is it still the disk that was chosen? */
    UINTN n = 0;
    EFI_HANDLE *hs = 0;
    int ok = 0;
    if (BS->LocateHandleBuffer(2, &gbio, 0, &n, &hs) || !hs) return 0;
    for (UINTN i = 0; i < n; i++) {
        Bio *b;
        if (hs[i] == d->h && !BS->HandleProtocol(hs[i], &gbio, (void **)&b) && b == d->io)
            ok = b->m->Present && !b->m->Logical && b->m->MediaId == d->id && b->m->LastBlock + 1 == d->blocks && b->m->BlockSize == d->bs;
    }
    BS->FreePool(hs);
    return ok;
}
static int begin(const Disk *d, int mode) {
    static u8 z[8 * 4096];
    if (st == 1) return 0;
    how = 0;
    if (ust == 2) return fail("Tandem was just updated. Restart first. Nothing was changed.");
    how = mode; at = 0; tg = *d; msg[0] = 0; entry = 0;
    u32 n, bs = tg.bs;
    fatn = srcsize();
    if (!bootn || !fatn || fatn > ESPN) return fail("Tandem couldn't read the drive it started from. Nothing was changed.");
    if (d->why[0] || d->boot || !same(&tg)) return fail("That disk was changed or unplugged. Nothing was changed.");
    if (tg.io->m->ReadOnly) return fail("That disk is write-protected. Nothing was changed.");
    if (mode == 1) { u8 *e = gpt(tg.io, tg.id, &n); int ok = e && ours(e, n, bs, &pesp, &pfil); kfree(e); if (!ok) return fail("Tandem isn't on that disk any more. Nothing was changed."); }
    else if (mode == 2) {
        u64 g, gn;
        if (!freespace(tg.io, tg.id, &g, &gn) || g != tg.gap || gn != tg.gapn || gn < NEED / bs || tg.tandem) return fail("The free space on that disk changed. Nothing was changed.");
        kfree(otab);
        if (!(otab = gpt(tg.io, tg.id, &n))) return fail("The partition table can't be read. Nothing was changed.");
        pesp = g; pfil = g + ESPN / bs;
    } else {
        u32 k = 32768 / bs;                                                  /* first make the old contents unbootable, so a half-finished install can't be mistaken for a working disk */
        pesp = MIB / bs; pfil = pesp + ESPN / bs;
        if (!wr(tg.io, tg.id, 0, z, 32768) || !wr(tg.io, tg.id, tg.blocks - k, z, 32768)) return fail("The disk refused to be written. It may be worn out or write-protected.");
    }
    if (mode != 1 && (!wr(tg.io, tg.id, pfil, z, 4096) || !wr(tg.io, tg.id, pfil + SLOT / bs, z, 4096))) return fail("The disk refused to be written. It may be worn out or write-protected.");
    klog("install: %s on %s, %u-byte blocks, at block %u", mode == 1 ? "updating" : mode ? "installing in free space" : "installing", tg.name, bs, (u32)pesp);
    st = 1; redraw = 1;
    return 1;
}
static void guid(u8 *g) {
    if (!plat_entropy(g, 16)) for (int i = 0; i < 16; i += 4) wr32(g + i, rnd() ^ (u32)cycles());
    g[7] = (g[7] & 15) | 64; g[8] = (g[8] & 63) | 128;
}
static void addparts(u8 *a, u8 *b) {
    static const char *nm[2] = {"Tandem OS", "Tandem files"};
    u8 *p[2] = {a, b};
    memset(a, 0, 128); memset(b, 0, 128);
    memcpy(a, T_ESP, 16); wr64(a + 32, pesp); wr64(a + 40, pfil - 1);
    memcpy(b, T_FILES, 16); wr64(b + 32, pfil); wr64(b + 40, pfil + 2 * SLOT / tg.bs - 1);
    for (int i = 0; i < 2; i++) { guid(p[i] + 16); for (int k = 0; nm[i][k]; k++) p[i][56 + k * 2] = (u8)nm[i][k]; }
}
static int finish(void) {                                                    /* the partition table goes last: before this the disk doesn't boot */
    static u8 e[128 * 128], h[4096], mbr[4096];
    u32 bs = tg.bs, en = 16384 / bs;
    u64 tot = tg.blocks;
    memset(e, 0, sizeof e);
    addparts(e, e + 128);
    u8 dg[16];
    guid(dg);
    for (int bk = 1; bk >= 0; bk--) {                                        /* backup first */
        u64 my = bk ? tot - 1 : 1, el = bk ? tot - 1 - en : 2;
        memset(h, 0, sizeof h);
        memcpy(h, "EFI PART", 8); wr32(h + 8, 0x10000); wr32(h + 12, 92);
        wr64(h + 24, my); wr64(h + 32, bk ? 1 : tot - 1); wr64(h + 40, 2 + en); wr64(h + 48, tot - 2 - en);
        memcpy(h + 56, dg, 16); wr64(h + 72, el); wr32(h + 80, 128); wr32(h + 84, 128); wr32(h + 88, crc(e, sizeof e));
        wr32(h + 16, crc(h, 92));
        if (!wr(tg.io, tg.id, el, e, sizeof e) || !wr(tg.io, tg.id, my, h, bs)) return 0;
    }
    memset(mbr, 0, sizeof mbr);
    mbr[446 + 2] = 2; mbr[446 + 4] = 0xEE; mbr[446 + 5] = mbr[446 + 6] = mbr[446 + 7] = 0xFF;
    wr32(mbr + 454, 1); wr32(mbr + 458, tot - 1 > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)(tot - 1));
    mbr[510] = 0x55; mbr[511] = 0xAA;
    return wr(tg.io, tg.id, 0, mbr, bs);
}
static u8 espguid[16];
static int addto(void) {                                                     /* add our two partitions to a table that has others */
    static u8 e[128 * 128], h[4096];
    u32 n, bs = tg.bs;
    u64 g, gn;
    if (!freespace(tg.io, tg.id, &g, &gn) || g != tg.gap || gn != tg.gapn) return 0;
    u8 *now = gpt(tg.io, tg.id, &n);
    int ok = now && !memcmp(now, otab, sizeof e), a = -1, b = -1;             /* still exactly the table we planned with */
    if (ok) memcpy(e, now, sizeof e);
    kfree(now);
    static const u8 z[16];
    for (u32 i = 0; ok && i < n; i++) if (!memcmp(e + i * 128, z, 16)) { if (a < 0) a = (int)i; else if (b < 0) b = (int)i; }
    if (!ok || b < 0) return 0;
    addparts(e + a * 128, e + b * 128);
    memcpy(espguid, e + a * 128 + 16, 16);
    for (int bk = 1; bk >= 0; bk--) {                                        /* the backup first. Whenever this is cut off, one of the two is whole */
        u64 my = bk ? tg.blocks - 1 : 1;
        if (!rd(tg.io, tg.id, my, h, bs)) return 0;
        wr32(h + 88, crc(e, (u64)n * 128)); wr32(h + 16, 0); wr32(h + 16, crc(h, 92));
        if (!wr(tg.io, tg.id, rd64(h + 72), e, sizeof e) || !wr(tg.io, tg.id, my, h, bs) || tg.io->Flush(tg.io)) return 0;
    }
    return 1;
}
/* ---- the firmware's own list of systems. PCs keep it as Boot0000, Boot0001... and BootOrder. */
static EFI_GUID gvar = {0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}};
static u16 bo[256];
static u8 bv[1024];
static int apple, asked;                                                     /* a Mac's own firmware; the question about the order was shown */
static EFI_STATUS vget(const CHAR16 *n, UINTN *l, void *d) { u32 a; return ((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32 *, UINTN *, void *))RS->GetVariable)(n, &gvar, &a, l, d); }
static EFI_STATUS vset(const CHAR16 *n, UINTN l, const void *d) { return ((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32, UINTN, const void *))RS->SetVariable)(n, &gvar, 7, l, d); }
static CHAR16 *bname(int i) { static CHAR16 nm[9] = L"Boot0000"; for (int k = 0; k < 4; k++) nm[4 + k] = (CHAR16)"0123456789ABCDEF"[i >> (12 - 4 * k) & 15]; return nm; }
static int border(void) {                                                    /* reads the order; how many, or -1: hands off */
    UINTN n = sizeof bo - 2;
    EFI_STATUS r = vget(L"BootOrder", &n, bo);
    return !r ? (int)(n / 2) : r == 0x800000000000000Eull ? 0 : -1;
}
/* entry i, checked: where its device path starts in bv, 0 if there is none */
static u32 bread(int i, u32 *end) {
    UINTN l = sizeof bv;
    if (vget(bname(i), &l, bv) || l < 8) return 0;
    u32 n = 6, pl = bv[4] | bv[5] << 8;
    while (n + 1 < l && (bv[n] || bv[n + 1])) n += 2;
    n += 2;
    if (n + pl > l) return 0;
    *end = n + pl;
    return n;
}
static int bmine(int i, const u8 *guid) {                                    /* does entry i start the partition with this name? */
    u32 e, n = bread(i, &e);
    if (!n || !(bv[0] & 1)) return 0;
    while (n + 4 <= e) {
        u32 l = bv[n + 2] | bv[n + 3] << 8;
        if (l < 4 || n + l > e || bv[n] == 0x7F) return 0;
        if (bv[n] == 4 && bv[n + 1] == 1 && l == 42) return bv[n + 41] == 2 && !memcmp(bv + n + 24, guid, 16);
        n += l;
    }
    return 0;
}
static int bnew(const u8 *hd) {                                              /* a new entry for the partition in this device path node; its number or -1 */
#if defined(__aarch64__)
    static const CHAR16 file[] = L"\\EFI\\BOOT\\BOOTAA64.EFI";
#else
    static const CHAR16 file[] = L"\\EFI\\BOOT\\BOOTX64.EFI";
#endif
    static const CHAR16 desc[] = L"Tandem OS";
    static u8 o[256];
    int num = -1;
    for (int i = 0; i < 0x200 && num < 0; i++) { UINTN l = sizeof bv; if (vget(bname(i), &l, bv) == 0x800000000000000Eull) num = i; }
    if (num < 0) return -1;
    u32 n = 6, fl = 4 + sizeof file;
    wr32(o, 1); o[4] = (u8)(42 + fl + 4); o[5] = 0;
    memcpy(o + n, desc, sizeof desc); n += sizeof desc;
    u8 *d = o + n;                                                           /* which partition, then which file on it */
    memcpy(d, hd, 42);
    d[42] = 4; d[43] = 4; d[44] = (u8)fl; d[45] = 0; memcpy(d + 46, file, sizeof file);
    d[42 + fl] = 0x7F; d[43 + fl] = 0xFF; d[44 + fl] = 4; d[45 + fl] = 0;
    return vset(bname(num), n + 46 + fl, o) ? -1 : num;
}
/* After installing beside other systems, the firmware's menu gets a "Tandem OS" line at the end: what starts by itself
 * stays the same until the person says so (boot_first). Macs look for systems themselves. */
static void bootentry(void) {
    u8 d[42] = {4, 1, 42};
    if (apple) return;
    int n = border(), num;
    if (n < 0 || n > 254) return;
    wr32(d + 4, 1); wr64(d + 8, pesp); wr64(d + 16, ESPN / tg.bs); memcpy(d + 24, espguid, 16); d[40] = 2; d[41] = 2;
    { u32 pn; u8 *e = gpt(tg.io, tg.id, &pn); for (u32 i = 0; e && i < pn; i++) if (!memcmp(e + i * 128 + 16, espguid, 16)) wr32(d + 4, i + 1); kfree(e); }
    if ((num = bnew(d)) < 0) return;
    bo[n] = (u16)num;
    if (vset(L"BootOrder", (UINTN)(n + 1) * 2, bo)) { vset(bname(num), 0, 0); return; }
    entry = 1;
    klog("install: added Boot%x to the end of the firmware's boot menu", (u32)num);
}
static void step(void) {
    static u8 *c;
    if (!c && !(c = kmalloc(CH))) { fail("Not enough memory."); return; }
    if (!same(&tg)) { fail("The disk was unplugged. Start again."); return; }
    if (at < fatn) {
      u64 t0 = plat_ns();
      while (at < fatn && plat_ns() - t0 < 60000000ull) {                      /* short turns, so the desktop stays alive on slow drives */
        if (mem) {                                                           /* from the network */
            u64 k = fatn - at < 65536 ? fatn - at : 65536;
            memcpy(c, mem + memoff + at, (size_t)k);
            if (how == 3 && !at && !blocksize(c, tg.bs)) { fail("This version doesn't fit this kind of disk."); return; }
            if (!wr(tg.io, tg.id, pesp + at / tg.bs, c, k)) { fail("The disk couldn't be written. Use a stick to repair it."); return; }
            at += k;
            continue;
        }
        u64 k = fatn - at < 65536 ? fatn - at : 65536, bs = src->m->BlockSize, r = (k + bs - 1) / bs * bs, w = (k + tg.bs - 1) / tg.bs * tg.bs;
        if (!rd(src, src->m->MediaId, at / bs, c, r)) { fail("Tandem couldn't read the drive it started from. Start again."); return; }
        if (!at && !blocksize(c, tg.bs)) { fail("This version of Tandem can't be put on that kind of disk."); return; }
        if (!wr(tg.io, tg.id, pesp + at / tg.bs, c, w)) { fail("The disk didn't keep what was written. It may be worn out."); return; }
        at += k;
      }
    } else {
        if (tg.io->Flush(tg.io) || (!how && !finish()) || tg.io->Flush(tg.io)) { fail("The disk stopped working near the end. Start again."); return; }
        if (how == 2) { if (!addto()) { fail("The partition table couldn't be changed, so Tandem isn't installed."); return; } bootentry(); }
        if (how >= 3) { ust = 2; st = 0; how = 0; kfree(mem); mem = 0; redraw = 1; return; }
        st = 2;
        klog("install: finished, %u KiB copied and checked", (u32)(fatn >> 10));
        toast(how == 1 ? "Tandem is updated" : "Tandem is installed", "Take the stick out and restart");
    }
    redraw = 1;
}

/* ---------------------------------------------------------------- keeping files */
typedef struct { char magic[8]; u32 ver, seq, len, pcrc, style, wall, clawd, runtime, hcrc; } SHdr;
static Bio *sv;                         /* the installed disk we run from, or 0: files are not kept */
static u64 svat;                        /* where the files partition starts */
static u32 svid, seq, loadedset[4];
static int haveset, svbad;
static u64 savedh, prevh;
static u32 savet, lastsave;
static short rec[MAXF], ord[MAXF];

static int sysdir(const char *n) {
    static const char *S[] = {"System", "Applications", "Programs", "etc", "var", "dev", "tmp", "Volumes"};
    for (int i = 0; i < 8; i++) if (!scmp(n, S[i])) return 1;
    return 0;
}
static int walk(int dir, int n, int depth) {                                 /* everything that is kept, parents first */
    for (int i = 1; i < MAXF && n < MAXF; i++) {
        if (!fs[i].used || fs[i].parent != dir || rec[i] >= 0 || (!dir && sysdir(fs[i].name))) continue;
        rec[i] = (short)n; ord[n++] = (short)i;
        if (fs[i].dir && depth < 60) n = walk(i, n, depth + 1);
    }
    return n;
}
static int collect(void) { for (int i = 0; i < MAXF; i++) rec[i] = -1; return walk(0, 0, 0); }
static u64 mixh(u64 h, const void *p, u32 n) {
    const u8 *d = p;
    u64 v;
    for (; n >= 8; n -= 8, d += 8) { memcpy(&v, d, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    v = n;
    for (u32 i = 0; i < n; i++) v = v << 8 | d[i];
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 32;
}
static u64 state(int n) {
    u32 s[4] = {(u32)style, (u32)wallp, (u32)clawd_on | (u32)!upd_auto << 1 | (u32)asked << 2, (u32)app_runtime};
    u64 h = mixh(1, s, sizeof s);
    for (int k = 0; k < n; k++) {
        FNode *f = &fs[ord[k]];
        u32 q[3] = {f->parent ? (u32)rec[f->parent] : 0xFFFF, (u32)f->dir, (u32)f->len};
        h = mixh(mixh(h, q, sizeof q), f->name, (u32)slen(f->name));
        if (!f->dir && f->data) h = mixh(h, f->data, (u32)f->len);
    }
    return h;
}
static void trouble(const char *m) { if (!svbad) toast("Files are not being saved", m); svbad = 1; }
static void store(int n, u64 h) {
    u64 len = 0;
    for (int k = 0; k < n; k++) len += 8 + slen(fs[ord[k]].name) + (fs[ord[k]].dir ? 0 : fs[ord[k]].len);
    if (len > SLOT - 4096) { trouble("Together they are over 64 MB"); return; }
    u32 pad = (u32)((len + 4095) & ~4095ull);
    u8 *b = kmalloc(pad + 4096), *p = b;
    if (!b) { trouble("Not enough memory"); return; }
    memset(b + (pad ? pad - 4096 : 0), 0, 4096);
    for (int k = 0; k < n; k++) {
        FNode *f = &fs[ord[k]];
        u32 q = f->parent ? (u32)rec[f->parent] : 0xFFFF, nl = (u32)slen(f->name), l = f->dir || !f->data ? 0 : (u32)f->len;
        p[0] = (u8)q; p[1] = (u8)(q >> 8); p[2] = (u8)f->dir; p[3] = (u8)nl; wr32(p + 4, l);
        memcpy(p + 8, f->name, nl); p += 8 + nl;
        if (l) memcpy(p, f->data, l);
        p += l;
    }
    static u8 hb[4096];
    memset(hb, 0, sizeof hb);
    SHdr *s = (SHdr *)hb;
    memcpy(s->magic, "TANDFILE", 8);
    s->ver = 1; s->seq = seq + 1; s->len = (u32)(p - b); s->pcrc = crc(b, s->len);
    s->style = (u32)style; s->wall = (u32)wallp; s->clawd = (u32)clawd_on | (u32)!upd_auto << 1 | (u32)asked << 2; s->runtime = (u32)app_runtime;
    s->hcrc = crc(hb, sizeof *s - 4);
    u64 lba = svat + (s->seq & 1) * SLOT / sv->m->BlockSize;                                    /* never the slot holding the newest save */
    int ok = sv->m->MediaId == svid && wr(sv, svid, lba + 4096 / sv->m->BlockSize, b, pad) && !sv->Flush(sv) && wr(sv, svid, lba, hb, 4096) && !sv->Flush(sv);
    kfree(b);
    if (!ok) { trouble("The disk can't be written"); return; }
    seq++; savedh = h; lastsave = ticks; 
    if (svbad) { svbad = 0; toast("Files are being saved again", "Everything is on the disk"); }
}
static int unpack(const u8 *b, u32 len) {                                    /* 1 if every file came back */
    static short map[MAXF];
    int n = 0, all = 1;
    for (int i = 1; i < MAXF; i++) if (fs[i].used && !fs[i].parent && !sysdir(fs[i].name)) fs_del(i);
    for (u32 o = 0; o < len;) {
        if (len - o < 8 || n >= MAXF) return 0;
        u32 q = b[o] | b[o + 1] << 8, nl = b[o + 3], l = rd32(b + o + 4);
        int dir = b[o + 2] != 0, par;
        o += 8;
        if (nl < 1 || nl > 63 || nl > len - o || l > len - o - nl) return 0;
        char nm[64];
        memcpy(nm, b + o, nl); nm[nl] = 0;
        o += nl;
        par = q == 0xFFFF ? 0 : (int)q < n ? map[q] : -1;
        int f = par < 0 ? -1 : fs_new(par, nm, dir, 0);
        map[n++] = (short)f;
        if (f < 0) all = 0;
        else if (!dir) {
            char *d = kmalloc(l + 1);
            if (d) { memcpy(d, b + o, l); d[l] = 0; kfree(fs[f].data); fs[f].data = d; fs[f].len = (int)l; fs[f].cap = 0; } else all = 0;
        }
        o += l;
    }
    return all;
}
static u64 bootpart(void) {                                                  /* first block of the partition we started from */
    u8 *p;
    if (!bootdev || BS->HandleProtocol(bootdev, &gdp, (void **)&p)) return 0;
    int n = dplen(p);
    return n >= bootn + 42 && p[bootn] == 4 && p[bootn + 1] == 1 ? rd64(p + bootn + 8) : 0;
}
static void ins_open(Win *w, const char *a), ins_draw(Win *w, int ox, int oy, int cw, int ch), ins_click(Win *w, int x, int y), ins_key(Win *w, int k);
static void bf_draw(Win *w, int ox, int oy, int cw, int ch), bf_click(Win *w, int x, int y);
void disk_load(void) {                                                       /* at startup, once the built-in files are there */
    static const App a = {"install", "Install Tandem", 0x2E8B6F, 640, 520, ins_open, ins_draw, ins_click, 0, ins_key, 0, 0, 0};
    u32 id = 0, n;
    if (!buf) return;
    static const App bf = {"bootorder", "Boot order", 0x3D6FB6, 640, 310, 0, bf_draw, bf_click, 0, 0, 0, 0, 0};
    if (napps < APP_FOREIGN) apps[napps++] = a;
    if (napps < APP_FOREIGN) apps[napps++] = bf;
    Bio *b = bootdisk(&id);
    if (!b || (b->m->BlockSize != 512 && b->m->BlockSize != 4096) || b->m->ReadOnly) return;
    u32 bs = b->m->BlockSize;
    u64 esp, start = bootpart();
    u8 *e = gpt(b, id, &n);
    int ok = e && ours(e, n, bs, &esp, &svat) && esp == start;                /* started from the installed partition itself, not another one on this disk */
    kfree(e);
    if (!ok) return;
    sv = b; svid = id;
    SHdr h[2];
    static u8 t[4096];
    int good[2];
    for (int i = 0; i < 2; i++) {
        good[i] = rd(b, id, svat + (u64)i * SLOT / bs, t, 4096) && !memcmp(t, "TANDFILE", 8) && crc(t, sizeof(SHdr) - 4) == ((SHdr *)t)->hcrc;
        memcpy(&h[i], t, sizeof h[i]);
        if (good[i] && (h[i].ver != 1 || h[i].len > SLOT - 4096)) good[i] = 0;
        if (good[i] && h[i].seq > seq) seq = h[i].seq;
    }
    for (int pass = 0; pass < 2; pass++) {
        int i = good[0] && (!good[1] || h[0].seq > h[1].seq) ? 0 : 1;
        if (!good[i]) break;
        good[i] = 0;
        u32 pad = (h[i].len + 4095) & ~4095u;
        u8 *d = kmalloc(pad + 1);
        if (!d) { sv = 0; toast("Your files could not be loaded", "Not enough memory to open them"); return; }
        if (!rd(b, id, svat + ((u64)i * SLOT + 4096) / bs, d, pad) || crc(d, h[i].len) != h[i].pcrc) { kfree(d); klog("files: save %u is damaged, trying the one before", h[i].seq); continue; }
        int all = unpack(d, h[i].len);
        kfree(d);
        loadedset[0] = h[i].style; loadedset[1] = h[i].wall; loadedset[2] = h[i].clawd; loadedset[3] = h[i].runtime;
        haveset = 1;
        seq = h[i].seq;                                                      /* so the next save goes to the other slot, never over this one */
        klog("files: loaded save %u, %u bytes", h[i].seq, h[i].len);
        if (!all) { sv = 0; toast("Some files could not be loaded", "Saving is off to protect them"); return; }   /* saving now would lose them */
        break;
    }
    if (!haveset && seq) toast("Your saved files are damaged", "Tandem starts with fresh ones");
    else if (!haveset) klog("files: installed disk, nothing saved yet");
}
void disk_settings(void) {
    if (!haveset) return;
    set_style((int)loadedset[0]); set_wall((int)loadedset[1]);
    clawd_on = loadedset[2] & 1; upd_auto = !(loadedset[2] & 2); asked = loadedset[2] >> 2 & 1; app_runtime = loadedset[3] != 0;
    savedh = state(collect());
}
int disk_sync(void) {                                                        /* save now if anything changed; 0 if files aren't kept */
    if (!sv) return 0;
    int n = collect();
    u64 h = state(n);
    if (h != savedh) store(n, h);
    return !svbad;
}
/* ---- Firefox's files (fox.c) are too big for either partition. If the installed disk has unused space, they get a third one there: a header, then the
 * three files, each at a whole MiB. The header is written last, so half a copy never counts. Nothing that is on the disk is moved or written to. */
#define FOXN (320 * MIB)
static const u8 T_FOX[16] = {0x54, 0x41, 0x4E, 0x44, 0x45, 0x4D, 0x4F, 0x53, 0x8F, 0x11, 0x46, 0x49, 0x52, 0x45, 0x46, 0x58};
typedef struct { char magic[8]; u32 len[3], crc[3], hcrc; } FHdr;
static u64 foxat; static FHdr fxh; static int foxok, foxknown;
static void foxlook(void) {
    if (foxknown || !sv) return;
    foxknown = 1; u32 n; u8 *e = gpt(sv, svid, &n); static u8 t[4096];
    for (u32 i = 0; e && i < n; i++) if (!memcmp(e + i * 128, T_FOX, 16) && rd64(e + i * 128 + 40) + 1 - rd64(e + i * 128 + 32) >= FOXN / sv->m->BlockSize) foxat = rd64(e + i * 128 + 32);
    kfree(e);
    if (!foxat || !rd(sv, svid, foxat, t, 4096)) return;
    memcpy(&fxh, t, sizeof fxh); u64 all = MIB; for (int i = 0; i < 3; i++) all += (fxh.len[i] + MIB - 1) & ~(MIB - 1);
    foxok = !memcmp(fxh.magic, "TANDFOX1", 8) && crc(&fxh, sizeof fxh - 4) == fxh.hcrc && fxh.len[0] && fxh.len[1] && fxh.len[2] && all <= FOXN;
}
int foxd_have(void) { foxlook(); return foxok; }
int foxd_room(void) { u64 g, gn; foxlook(); return sv && (foxat || (freespace(sv, svid, &g, &gn) && gn >= FOXN / sv->m->BlockSize)); }
static u64 foxpos(int i) { u64 o = MIB; for (int k = 0; k < i; k++) o += (fxh.len[k] + MIB - 1) & ~(MIB - 1); return o; }
u8 *foxd_file(int i, u32 *n) {                                               /* a heap block, or 0 */
    foxlook(); if (!foxok || sv->m->MediaId != svid) return 0;
    u32 l = fxh.len[i], pad = (l + 4095) & ~4095u; u8 *b = kmalloc(pad + 8); if (!b) return 0;
    if (!rd(sv, svid, foxat + foxpos(i) / sv->m->BlockSize, b, pad) || crc(b, l) != fxh.crc[i]) { kfree(b); klog("firefox: file %d on the disk is damaged", i + 1); foxok = 0; return 0; }
    *n = l; return b;
}
static int foxpart(void) {                                                   /* one more partition, in unused space; like addto() */
    static u8 e[128 * 128], h[2][4096]; static const u8 z[4096]; u32 n, bs = sv->m->BlockSize; u64 g, gn;
    if (!freespace(sv, svid, &g, &gn) || gn < FOXN / bs) return 0;
    u8 *now = gpt(sv, svid, &n); int a = -1; if (!now) return 0;
    memcpy(e, now, sizeof e); kfree(now);
    for (u32 i = 0; i < n && a < 0; i++) if (!memcmp(e + i * 128, z, 16)) a = (int)i;
    if (a < 0 || !rd(sv, svid, 1, h[0], bs) || !rd(sv, svid, sv->m->LastBlock, h[1], bs) || !wr(sv, svid, g, z, 4096)) return 0;
    u8 *q = e + a * 128; memset(q, 0, 128); memcpy(q, T_FOX, 16); guid(q + 16); wr64(q + 32, g); wr64(q + 40, g + FOXN / bs - 1); static const char nm[] = "Tandem Firefox"; for (int k = 0; nm[k]; k++) q[56 + k * 2] = (u8)nm[k];
    for (int bk = 1; bk >= 0; bk--) {                                        /* the backup first: whenever this is cut off, one of the two is whole */
        u8 *t = h[bk]; wr32(t + 88, crc(e, (u64)n * 128)); wr32(t + 16, 0); wr32(t + 16, crc(t, 92));
        if (!wr(sv, svid, rd64(t + 72), e, sizeof e) || !wr(sv, svid, bk ? sv->m->LastBlock : 1, t, bs) || sv->Flush(sv)) return 0;
    }
    foxat = g; klog("firefox: a partition of its own at block %u", (u32)g); return 1;
}
/* copies them there, 4 MB at each call: percent, 101 when all is there, -1 if it didn't work. Only a person gets here (fox.c). */
int foxd_save(u8 *const *d, const u32 *len, int first) {
    static u64 o; static int i; static FHdr t; if (!sv || sv->m->MediaId != svid) return -1; foxlook();
    u64 all = MIB, before = 0; for (int k = 0; k < 3; k++) all += (len[k] + MIB - 1) & ~(MIB - 1);
    if (first) { static const u8 z[4096]; if (all > FOXN || (!foxat && !foxpart())) return -1; foxok = 0; if (!wr(sv, svid, foxat, z, 4096)) return -1; o = 0; i = 0; memset(&t, 0, sizeof t); memcpy(t.magic, "TANDFOX1", 8); for (int k = 0; k < 3; k++) { t.len[k] = len[k]; t.crc[k] = crc(d[k], len[k]); } fxh = t; }
    for (int k = 0; k < 3; k++) if (len[k] != t.len[k]) return -1;
    for (int c = 0; c < 4 && i < 3; c++) {
        static u8 last[4096]; u64 k = len[i] - o < MIB ? len[i] - o : MIB, w = k & ~4095ull, at_ = foxat + (foxpos(i) + o) / sv->m->BlockSize;
        if (w && !wr(sv, svid, at_, d[i] + o, w)) return -1;
        if (k > w) { memset(last, 0, sizeof last); memcpy(last, d[i] + o + w, k - w); if (!wr(sv, svid, at_ + w / sv->m->BlockSize, last, 4096)) return -1; }
        o += k; if (o >= len[i]) { i++; o = 0; }
    }
    if (i < 3) { for (int k = 0; k < i; k++) before += len[k]; return (int)((before + o) * 100 / ((u64)len[0] + len[1] + len[2])); }
    static u8 hb[4096]; memset(hb, 0, sizeof hb); t.hcrc = crc(&t, sizeof t - 4); memcpy(hb, &t, sizeof t);
    if (sv->Flush(sv) || !wr(sv, svid, foxat, hb, 4096) || sv->Flush(sv)) return -1;
    fxh = t; foxok = 1; klog("firefox: kept on the disk"); return 101;
}
/* 2: installed, 1: a stick with nothing but Tandem on it, which can be written over while Tandem runs from memory, 0: neither (a disc) */
#include "newver.h"
u64 disk_at(void) { return at; } int disk_looking(int *of) { *of = upf_n; return prep ? upi : -1; }
static Disk *running(void) { if (st != 1) scan(); for (int i = 0; i < ndk; i++) if (dk[i].boot) return &dk[i]; return 0; }
int disk_canupdate(void) {
    static int known = -1;
    if (known >= 0) return known;
    Disk *d = running();
    u32 n;
    known = 0;
    if (!d || d->io->m->ReadOnly) return 0;
    if (sv) return known = 2;
    u8 *e = d->bs == 512 ? gpt(d->io, d->id, &n) : 0;
    int parts = 0;
    for (u32 i = 0; e && i < n; i++) if (rd32(e + i * 128)) parts += rd64(e + i * 128 + 32) == bootpart() && !memcmp(e + i * 128, T_ESP, 16) ? 1 : 100;
    kfree(e);
    return known = parts == 1;
}
void disk_update(char *iso, u32 len) {                                       /* takes the memory over */
    const u8 *p = (const u8 *)iso, *e = p + 1024;
    u64 a, z;
    int can = disk_canupdate();
    Disk *d = running();
    kfree(mem);
    mem = iso; ust = 1; at = 0; msg[0] = 0; how = can == 2 ? 3 : 4;
    if (st == 1 || prep) { mem = 0; kfree(iso); ust = 3; how = 0; scpy(msg, "Tandem is being installed.", sizeof msg); return; }
    if (!can || !d || !same(d)) { fail("The drive Tandem runs from is gone."); return; }
    if (len < MIB || len % 512 || memcmp(p + 512, "EFI PART", 8) || memcmp(e, T_ESP, 16)) { fail("The download isn't a Tandem disc."); return; }
    a = rd64(e + 32); z = rd64(e + 40);
    klog("update: %u bytes, volume from %u to %u", len, (u32)a, (u32)z); if (a < 34 || z < a || z >= len / 512 || (z - a + 1) * 512 > ESPN || memcmp(p + a * 512 + 3, "TANDEMCC", 8) || (z - a + 1) % 8) { fail("The download isn't a Tandem disc."); return; }
    tg = *d;
    if (how == 3) {
        u32 n; u64 s = bootpart();
        u8 *t = gpt(tg.io, tg.id, &n);
        int ok = t && ours(t, n, tg.bs, &pesp, &pfil) && pesp == s;
        kfree(t);
        if (!ok) { fail("The disk's partitions changed."); return; }
        memoff = a * 512; fatn = (z - a + 1) * 512;
    } else { pesp = 0; memoff = 0; fatn = len; if (len / 512 > tg.blocks) { fail("The new version doesn't fit on the stick."); return; } }
    disk_sync();
    klog("install: updating %s from the network", tg.name);
    volat = how == 3 ? 0 : a * 512; upf_n = 0; prep = 1; redraw = 1;
}
int disk_updating(char *m, int n) {                                          /* percent, 101 when it's done, or -1 and why */
    if (m) scpy(m, msg, n);
    return ust == 2 ? 101 : ust == 3 ? -1 : fatn ? (int)(at * 100 / fatn) : 0;
}
static const u8 *mynode(void) {                                              /* the partition Tandem started from, as the firmware names it */
    u8 *p;
    if (!sv || !bootdev || BS->HandleProtocol(bootdev, &gdp, (void **)&p)) return 0;
    return dplen(p) >= bootn + 42 && p[bootn] == 4 && p[bootn + 1] == 1 && p[bootn + 41] == 2 ? p + bootn : 0;
}
static int bdisk(int i) {                                                    /* entry i is this whole disk, and nothing but Tandem starts from it */
    u32 e, n = bread(i, &e), c, esps = 0;
    if (!n || !(bv[0] & 1) || !bootn || n + (u32)bootn + 4 > e || memcmp(bv + n, bootdp, (size_t)bootn) || bv[n + bootn] != 0x7F) return 0;
    u8 *g = gpt(sv, svid, &c);
    for (u32 k = 0; g && k < c; k++) esps += !memcmp(g + k * 128, T_ESP, 16);
    kfree(g);
    return esps == 1;
}
int boot_state(void) {                                                       /* 1 Tandem starts first, 0 it doesn't, -1 not installed, -2 a Mac: it decides itself, -3 the firmware won't say */
    const u8 *hd = mynode();
    if (!hd) return -1;
    if (apple) return -2;
    int n = border();
    return n < 0 ? -3 : n && (bmine(bo[0], hd + 24) || bdisk(bo[0]));
}
int boot_first(int on) {                                                     /* moves Tandem to the front or the end of the order; every other system stays in the list */
    const u8 *hd = mynode();
    int n, mine = -1, at = -1, made = 0;
    if (!hd || apple || (n = border()) < 0) return 0;
    for (int i = 0; i < n && mine < 0; i++) if (bmine(bo[i], hd + 24)) { mine = bo[i]; at = i; }
    if (mine < 0) { if (n > 254 || (mine = bnew(hd)) < 0) return 0; made = 1; at = n++; }
    for (int i = at; i + 1 < n; i++) bo[i] = bo[i + 1];
    if (on) { for (int i = n - 1; i; i--) bo[i] = bo[i - 1]; bo[0] = (u16)mine; } else bo[n - 1] = (u16)mine;
    if (vset(L"BootOrder", (UINTN)n * 2, bo)) { if (made) vset(bname(mine), 0, 0); return 0; }
    klog("boot order: Boot%x is %s now", (u32)mine, on ? "first" : "last");
    return boot_state() == (n == 1 ? 1 : on);                                /* asked again: some firmware says yes and does nothing */
}
void boot_list(Sb *o) {
    int n = border(); u32 e; char t[64];
    if (apple || n < 0) { sb_fmt(o, "This firmware doesn't show its list.\n"); return; }
    for (int i = 0; i < n; i++) {
        int k = 0;
        if (!bread(bo[i], &e)) continue;
        for (u32 q = 6; k < 63 && (bv[q] || bv[q + 1]); q += 2) t[k++] = bv[q + 1] || bv[q] < 32 || bv[q] > 126 ? '?' : (char)bv[q];
        t[k] = 0;
        const u8 *hd = mynode();
        sb_fmt(o, "%d. %s%s\n", i + 1, t, hd && bmine(bo[i], hd + 24) ? "   <- this Tandem" : "");
    }
}
/* asked once on every installed Tandem, new or updated */
static int bres;
static void bf_draw(Win *w, int ox, int oy, int cw, int ch) {
    (void)ch;
    rect(ox, oy, cw, ch, 0xFBF9F6);
    grad(ox, oy, cw, 64, 0x2A1F33, 0xD97757);
    texts(ox + 24, oy + 16, "Start Tandem first?", 0xFFFFFF, 2);
    int y = oy + 88, x = ox + 24;
    if (apple) {
        text(x, y, "A Mac chooses by itself what starts first, so this is your click:", 0x2A2522);
        text(x, y + 30, "1. Hold Option while the Mac starts.", 0x2A2522);
        text(x, y + 52, "2. Select EFI Boot, hold Control, and press Return.", 0x2A2522);
        text(x, y + 82, "From then on, it starts by itself. Option still shows every system.", 0x6A6372);
        button(w, ox, oy, 24, 214, 120, "OK", 2, 1);
        return;
    }
    if (bres) {
        text(x, y, bres > 0 ? "Done. Tandem starts first from now on." : "This computer's firmware didn't allow it.", 0x2A2522);
        text(x, y + 26, bres > 0 ? "Settings > Updates changes it back." : "Its own setup screen has the boot order (often F2, F10 or Delete).", 0x6A6372);
        button(w, ox, oy, 24, 214, 120, "OK", 2, 1);
        return;
    }
    text(x, y, "Another system is first in this computer's boot order.", 0x2A2522);
    text(x, y + 26, "Tandem can go to the top. The others stay in the list, and the", 0x2A2522);
    text(x, y + 46, "firmware's boot menu still starts them.", 0x2A2522);
    text(x, y + 78, "Settings > Updates changes it any time.", 0x6A6372);
    button(w, ox, oy, 24, 214, 190, "Start Tandem first", 1, 1);
    button(w, ox, oy, 226, 214, 130, "Leave it", 2, 0);
}
static void bf_click(Win *w, int x, int y) {
    int id = hitat(w, x, y);
    if (id == 2) { win_close(w); return; }
    if (id == 1 && (!agent_input || agent_full)) bres = boot_first(1) ? 1 : -1;
    redraw = 1;
}
static void bf_tick(void) {
    static int looked;
    if (looked || asked || !sv || svbad || ticks < 1500 || setup_on || st == 1 || prep) return;
    looked = 1;
    int s = boot_state();
    if (s != 0 && s != -2) return;                                           /* first already, or nothing Tandem can do */
    asked = 1; bres = 0;                                                     /* saved with the settings: never asked again */
    win_open(app_find("bootorder"), 0);
}
int disk_busy(void) { return st == 1 || prep; }
int disk_live(void) { return !sv; }
void disk_tick(void) {
    static int waited;
    bf_tick();
    if (prep) { prepare(); return; }
    if (st == 1) step();
    if (!sv || ticks - savet < 200) return;
    savet = ticks;
    int n = collect();
    u64 h = state(n);
    if (h != savedh && (h == prevh || ++waited > 4)) { store(n, h); waited = 0; }   /* wait for a pause, but not forever */
    prevh = h;
}
/* diskutil list, and df: what is on every disk, and whether Tandem would fit */
void disk_util(Sb *o, int df) {
    char z[24], u[24]; if (!buf) { sb_add(o, "Disks can't be read here.\n"); return; } if (st != 1) scan();
    if (df) { sb_fmt(o, "Files in memory   %u KB in %d files\n", heap_used() >> 10, ({ int k = 0; for (int i = 1; i < MAXF; i++) k += fs[i].used && !fs[i].dir; k; })); sb_fmt(o, "Memory            %u MB used of %u MB\n", heap_used() >> 20, heap_total() >> 20); }
    for (int i = 0; i < ndk; i++) {
        Disk *d = &dk[i]; sizestr(z, sizeof z, d->blocks * d->bs); sizestr(u, sizeof u, d->unused * d->bs);
        if (df) { sb_fmt(o, "disk%d             %s, %s unused by any system\n", i, z, d->nseg || d->unused ? u : "an unknown amount"); continue; }
        sb_fmt(o, "/dev/disk%d  %s%s\n   #   KIND       SIZE\n", i, d->name, d->boot ? "  (Tandem runs from here)" : "");
        for (int k = 0; k < d->nseg; k++) { sizestr(u, sizeof u, d->seg[k].n * d->bs); sb_fmt(o, "   %d   %-9s  %s\n", k, segn[d->seg[k].kind], u); }
        if (!d->nseg) sb_fmt(o, "   %s%s\n", d->has, d->unused ? ". All of it is free." : ""); sizestr(u, sizeof u, d->gapn * d->bs); if (d->boot) continue;
        if (d->gptok) sb_fmt(o, "   Biggest free stretch: %s. Tandem needs 403 MB: %s\n", d->gapn ? u : "none", d->gapn * d->bs >= NEED ? "it fits, next to what is there." : "it doesn't fit without erasing."); else if (d->why[0]) sb_fmt(o, "   %s\n", d->why);
    }
    if (!ndk) sb_add(o, "No disks found.\n");
}
void disk_describe(Sb *o) {
    if (!buf) return;
    if (st != 1) scan();
    for (int i = 0; i < ndk; i++) {
        sb_fmt(o, "%d  %s: %s%s%s", i + 1, dk[i].name, dk[i].has, dk[i].why[0] && dk[i].has[0] ? ". " : "", dk[i].why);
        if (dk[i].gptok && !dk[i].boot && dk[i].gapn) { char z[24]; sizestr(z, sizeof z, dk[i].gapn * dk[i].bs); sb_fmt(o, ", %s unused", z); }
        sb_add(o, "\n");
        static char pl[NPL][72]; int np = dk[i].boot ? 0 : parts(&dk[i], pl, NPL);
        for (int k = 0; k < np; k++) sb_fmt(o, "      %s\n", pl[k]);
    }
    if (!ndk) sb_add(o, "No disks found.\n");
    if (st == 1) sb_fmt(o, "Installing: %d%%\n", (int)(at * 100 / fatn));
    else if (st == 2) sb_add(o, "Installed. Take out the stick or disc, then restart.\n");
    else if (st == 3) sb_fmt(o, "Install failed: %s\n", msg);
    if (sv) sb_fmt(o, "Running from an installed disk. Files are %s (save %u).\n", svbad ? "NOT being saved" : "saved by themselves", seq);
    else sb_add(o, "Running live: files are gone after a restart. Open Install Tandem to install it.\n");
}

/* ---------------------------------------------------------------- the app */
static int page;                        /* page 0: choose a disk, 1: are you sure */
static char typed[8];

static void ins_open(Win *w, const char *a) { (void)w; (void)a; if (st != 1) { st = 0; page = 0; typed[0] = 0; scan(); } }
static void ins_draw(Win *w, int ox, int oy, int cw, int ch) {
    char b[140];
    rect(ox, oy, cw, ch, 0xFBF9F6);
    grad(ox, oy, cw, 76, 0x2A1F33, 0xD97757);
    draw_icon(app_find("install"), ox + 18, oy + 16, 44);
    texts(ox + 76, oy + 14, "Install Tandem", 0xFFFFFF, 2);
    text(ox + 76, oy + 48, sv ? "Tandem runs from an installed disk. Files are saved by themselves." : "You're trying it live. Installed, it keeps your files.", 0xFFE9DF);
    int y = oy + 94, x = ox + 22;
    if (st == 1) {
        int bw = cw - 44, pc = (int)(at * 100 / fatn);
        textb(x, y, how == 1 || how >= 3 ? "Updating Tandem..." : "Installing Tandem...", 0x2A2522);
        text(x, y + 24, tg.name, 0x6B6258);
        rrect(x, y + 56, bw, 18, 9, 0xE6E0D8);
        if (pc > 3) rrect(x, y + 56, bw * pc / 100, 18, 9, 0xD97757);
        fmt(b, sizeof b, "%d%%  Every part is read back and checked.", pc); text(x, y + 86, b, 0x5C544C);
        textb(x, y + 118, "Don't unplug anything or turn the computer off.", 0xC0392B);
        return;
    }
    if (st == 2) {
        textb(x, y, how == 1 ? "Tandem is updated." : "Tandem is installed.", 0x2E7D32);
        text(x, y + 28, tg.name, 0x6B6258);
        text(x, y + 60, "1. Restart.", 0x2A2522);
        text(x, y + 82, "2. Take out the stick or disc you started from.", 0x2A2522);
        if (apple) { text(x, y + 104, "3. Hold Option while the Mac starts, and choose EFI Boot. If there are", 0x2A2522); text(x, y + 122, "   two, try both. Without Option, the Mac starts as it always did.", 0x2A2522); }
        else if (how == 2) { text(x, y + 104, entry ? "3. Open the computer's boot menu and choose Tandem OS. Otherwise the" : "3. The boot menu couldn't be changed. In the computer's firmware setup, add", 0x2A2522); text(x, y + 122, entry ? "   computer starts as it always did." : "   EFI/BOOT/BOOTX64.EFI from the Tandem OS partition.", 0x2A2522); }
        else { text(x, y + 104, "3. If the computer doesn't start Tandem by itself, open its boot menu", 0x2A2522); text(x, y + 122, "   and choose the disk.", 0x2A2522); }
        button(w, ox, oy, 22, y - oy + 156, 130, "Restart now", 3, 1);
        return;
    }
    if (st == 3) {
        textb(x, y, "That didn't work.", 0xC0392B);
        text(x, y + 28, msg, 0x2A2522);
        button(w, ox, oy, 22, y - oy + 64, 130, "Back", 2, 1);
        return;
    }
    if (!page) {
        textb(x, y, bootn ? "Which disk should Tandem go on?" : "Tandem can't tell which disk it started from, so it can't install.", 0x2A2522);
        y += 26;
        for (int i = 0; i < ndk && bootn; i++) {
            if (y + 72 > oy + ch - 74) { text(x, y, "...and more. Unplug some to see the rest.", 0x8A8178); break; }
            rrect(x, y, cw - 44, 66, 8, dk[i].why[0] ? 0xF1EDE8 : 0xFFFFFF); diskmap(&dk[i], x + 14, y + 47, cw - 44 - 28 - (dk[i].why[0] ? 0 : 100), 10, 0);
            textb(x + 14, y + 6, dk[i].name, dk[i].why[0] ? 0x9A9188 : 0x2A2522);
            if (dk[i].why[0]) scpy(b, dk[i].why, sizeof b); else { char u[24]; sizestr(u, sizeof u, dk[i].gapn * dk[i].bs); fmt(b, sizeof b, dk[i].tandem ? "%s. Free: %s" : dk[i].gptok && dk[i].gapn * dk[i].bs >= NEED ? "%s. Free: %s, enough for Tandem" : dk[i].gptok ? "%s. Free: %s, not enough" : dk[i].unused ? "%s, all of it is free. Tandem takes 403 MB" : "%s", dk[i].has, dk[i].gapn ? u : "0 MB"); }
            text(x + 14, y + 24, b, 0x7A7168);
            if (!dk[i].why[0]) button(w, ox, oy, cw - 22 - 100, y - oy + 8, 88, "Choose", 10 + i, 0);
            y += 72;
        }
        if (!ndk) text(x, y, "No disks found.", 0x7A7168);
        { int lx = x + 146; for (int i = 0; i < 6; i++) { rrect(lx, oy + ch - 30, 12, 12, 3, segc[i]); text(lx + 17, oy + ch - 32, segn[i], 0x7A7168); lx += 17 + textw(segn[i]) + 12; } }
        text(x, oy + ch - 60, "Nothing is changed until you confirm on the next page.", 0x7A7168);
        button(w, ox, oy, 22, ch - 38, 130, "Look again", 1, 0);
        return;
    }
    Disk *d = &sel;
    char z[24];
    textb(x, y, d->name, 0x2A2522);
    fmt(b, sizeof b, "Now: %s", d->has); text(x, y + 18, b, 0x5C544C);
    y += 46;
    rrect(x, y, cw - 44, 104, 10, 0xE4F2E8);                                 /* the ways that erase nothing come first */
    sizestr(z, sizeof z, d->gapn * d->bs);
    if (d->tandem) {
        textb(x + 14, y + 10, "Update Tandem", 0x1F6B3A);
        text(x + 14, y + 32, "Puts this version on it and keeps the files saved there.", 0x2A2522);
        button(w, ox, oy, 36, y - oy + 62, 200, "Update, keep files", 5, 1);
    } else if (d->gptok && d->gapn * d->bs >= NEED) {
        textb(x + 14, y + 10, "Install next to what's there", 0x1F6B3A);
        char r[24]; sizestr(r, sizeof r, d->gapn * d->bs - NEED); fmt(b, sizeof b, "Free: %s. Tandem takes 403 MB, and %s stay free.", z, r); text(x + 14, y + 32, b, 0x2A2522);
        button(w, ox, oy, 36, y - oy + 66, 200, "Install in free space", 6, 1); text(x + 250, y + 58, "How it will look:", 0x5C544C); diskmap(d, x + 250, y + 78, cw - 44 - 268, 14, NEED);
    } else {
        textb(x + 14, y + 10, "Install next to what's there: not possible yet", 0x6B6258);
        if (d->gptok) fmt(b, sizeof b, "Only %s of this disk belongs to no system. Tandem needs 403 MB.", d->gapn ? z : "0 MB"); else scpy(b, "The disk's partition table is missing, old or damaged.", sizeof b);
        text(x + 14, y + 32, b, 0x5C544C);
        if (d->gptok) { text(x + 14, y + 54, "Free space inside macOS, Windows or Linux doesn't count, and neither", 0x5C544C); text(x + 14, y + 72, "does an empty partition. Type disks in Terminal to see what is where.", 0x5C544C); }
    }
    y += 118;
    rrect(x, y, cw - 44, 132, 10, 0xFBE3E0);
    textb(x + 14, y + 10, "Or erase the whole disk", 0xA5281B);
    text(x + 14, y + 32, "Everything on it will be gone for good, other systems included.", 0x2A2522);
    text(x + 14, y + 62, "To do that, type ERASE:", 0x2A2522);
    rrect(x + 214, y + 56, 90, 28, 6, 0xFFFFFF); frame(x + 214, y + 56, 90, 28, 0xC8C0B6);
    textb(x + 224, y + 62, typed, 0xA5281B);
    button(w, ox, oy, 36, y - oy + 94, 190, "Erase and install", 4, !scmp(typed, "ERASE"));
    button(w, ox, oy, 22, ch - 38, 100, "Back", 2, 0);
    text(x + 116, oy + ch - 32, "Only a person can do this, not an agent.", 0x7A7168);
}
static void ins_click(Win *w, int x, int y) {
    int id = hitat(w, x, y);
    redraw = 1;
    if (st == 1 || !id) return;
    if (agent_input && id != 1 && id != 2) { toast("Installing needs a person", "An agent tried to click there"); return; }
    if (id == 1) scan();
    else if (id == 2) { st = 0; page = 0; typed[0] = 0; scan(); }
    else if (id == 3 && st == 2) reboot();
    else if (id >= 10 && id < 10 + ndk && !st && !page && !dk[id - 10].why[0]) { sel = dk[id - 10]; page = 1; typed[0] = 0; }
    else if (id == 4 && !st && page == 1) { if (!scmp(typed, "ERASE")) begin(&sel, 0); else toast("Type ERASE first", "On the keyboard"); typed[0] = 0; }
    else if (id == 5 && !st && page == 1 && sel.tandem) begin(&sel, 1);
    else if (id == 6 && !st && page == 1 && sel.gptok && !sel.tandem) begin(&sel, 2);
}
static void ins_key(Win *w, int k) {
    (void)w;
    int n = slen(typed);
    if (agent_input || st || page != 1) return;
    if (k == 8 && n) typed[n - 1] = 0;
    else if (k > 32 && k < 127 && n < 7) { typed[n] = (char)(k >= 'a' && k <= 'z' ? k - 32 : k); typed[n + 1] = 0; }
    redraw = 1;
}
void *disk_init(void *image, void *systab) {                                 /* returns the volume Tandem started from */
    static EFI_GUID gli = GUID_LOADED_IMAGE;
    EFI_LOADED_IMAGE *li;
    EFI_HANDLE dev = 0;
    u8 *p;
    u64 pg = 0;
    BS = ((EFI_SYSTEM_TABLE *)systab)->BootServices;
    RS = ((EFI_SYSTEM_TABLE *)systab)->RuntimeServices;
    { const CHAR16 *v = ((EFI_SYSTEM_TABLE *)systab)->FirmwareVendor; apple = v && v[0] == 'A' && v[1] == 'p' && v[2] == 'p' && v[3] == 'l' && v[4] == 'e'; }
    if (BS->AllocatePages(AllocateAnyPages, EfiBootServicesData, 2 * CH >> 12, &pg)) return 0;
    buf = (u8 *)(uptr)pg; chk = buf + CH;
    for (EFI_HANDLE h = image; h && !dev && !BS->HandleProtocol(h, &gli, (void **)&li); h = li->ParentHandle) { dev = li->DeviceHandle; if (h == li->ParentHandle) break; }   /* CCL loads the kernel from memory, so the volume is CCL's */
    if (dev && !BS->HandleProtocol(dev, &gbio, (void **)&src) && !BS->HandleProtocol(dev, &gdp, (void **)&p)) {
        int n = dplen(p), cut = n;
        for (int i = 0; i < n; i += p[i + 2] | p[i + 3] << 8) if (p[i] == 4 && (p[i + 1] == 1 || p[i + 1] == 2)) { cut = i; break; }
        memcpy(bootdp, p, (size_t)cut);
        bootn = cut; bootdev = dev;
    } else src = 0;
    klog("disk: started from %s", bootn ? "a known drive" : "an unknown drive");
    return dev;
}
