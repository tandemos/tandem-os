/* Tandem OS - WASI files on Tandem's file system (the fs[] tree in proc.c).
 * The program sees one preopened folder, "/", which is the Tandem folder QuadApp.root. */
#include "quadhost.h"

#define E_OK 0
#define E_BADF 8
#define E_EXIST 20
#define E_INVAL 28
#define E_ISDIR 31
#define E_NOENT 44
#define E_NOSPC 51
#define E_NOTDIR 54
#define E_NOTEMPTY 55

#define FT_DIR 3
#define FT_FILE 4

static void put32(Vm *vm, u32 a, u32 v) { u8 *p = wasm_ptr(vm, a, 4); if (p) memcpy(p, &v, 4); }
static void put64(Vm *vm, u32 a, u64 v) { u8 *p = wasm_ptr(vm, a, 8); if (p) memcpy(p, &v, 8); }

void quad_init(QuadApp *a, GLCtx *gl, const char *name, int root) {
    memset(a, 0, sizeof *a);
    a->gl = gl; a->root = root; a->unpack_align = 4;
    scpy(a->argv0, name, sizeof a->argv0);
    for (int i = 0; i < 3; i++) a->fds[i].used = 1;          /* stdin, stdout, stderr */
    a->fds[3].used = 1; a->fds[3].node = root; a->fds[3].dir = 1; a->fds[3].preopen = 1;
}

#define E_ACCES 2
#define BIGGEST (64u << 20)                                  /* one file, as for other programs */
static QFd *fdp(QuadApp *a, u32 fd) {                       /* a file that was deleted meanwhile isn't open any more */
    QFd *f = fd < QFD_MAX && a->fds[fd].used ? &a->fds[fd] : 0;
    return f && fd > 2 && f->node > 0 && !fs[f->node].used ? 0 : f;
}

/* the node a path names, starting from the folder of dirfd; *parent and *leaf for creating */
static int walk(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, int *parent, char *leaf) {
    QFd *d = fdp(a, dirfd);
    if (!d || !d->dir) return -2;
    u8 *p = wasm_ptr(vm, path, len);
    if (!p) return -2;
    int n = d->node;
    u32 i = 0;
    if (parent) *parent = -1;
    if (leaf) leaf[0] = 0;
    while (i < len) {
        while (i < len && p[i] == '/') i++;
        if (i >= len) break;
        char part[64]; int k = 0;
        while (i < len && p[i] != '/') { if (k < 63) part[k++] = p[i]; i++; }
        part[k] = 0;
        int last = 1; for (u32 j = i; j < len; j++) if (p[j] != '/') last = 0;
        if (!scmp(part, ".")) continue;
        if (!scmp(part, "..")) { if (n != a->root && n > 0) n = fs[n].parent; continue; }
        int c = fs_child(n, part);
        if (last) { if (parent) *parent = n; if (leaf) scpy(leaf, part, 64); }
        if (c < 0) return last ? -1 : -2;
        n = c;
    }
    return n;
}

static void filestat(Vm *vm, u32 buf, int node) {
    u8 *p = wasm_ptr(vm, buf, 64);
    if (!p) return;
    memset(p, 0, 64);
    put64(vm, buf + 0, 1);                                  /* dev */
    put64(vm, buf + 8, (u64)node + 1);                      /* ino */
    p[16] = node == 0 || fs[node].dir ? FT_DIR : FT_FILE;   /* filetype */
    put64(vm, buf + 24, 1);                                 /* nlink */
    put64(vm, buf + 32, node > 0 && !fs[node].dir ? (u64)fs[node].len : 0);   /* size */
}

int wfs_read(QuadApp *a, Vm *vm, u32 fd, u8 *buf, u32 len) {
    (void)vm;
    if (fd == 0) return 0;
    QFd *f = fdp(a, fd);
    if (!f || f->dir) return -1;
    FNode *n = &fs[f->node];
    if (f->pos >= (u64)n->len) return 0;
    u32 k = n->len - (u32)f->pos; if (k > len) k = len;
    memcpy(buf, n->data + f->pos, k);
    f->pos += k;
    return (int)k;
}

int wfs_write(QuadApp *a, Vm *vm, u32 fd, const u8 *buf, u32 len) {
    (void)vm;
    QFd *f = fdp(a, fd);
    if (!f || f->dir) return -1;
    FNode *n = &fs[f->node];
    u64 end = f->pos + len;
    if (f->pos > BIGGEST || end > BIGGEST || guard_locked(f->node)) return -1;
    if (end > (u64)n->len) {
        /* grow: fs_set copies, so build the new contents first */
        char *nd = kmalloc((u32)end + 1);
        if (!nd) return -1;
        if (n->len) memcpy(nd, n->data, n->len);
        if (f->pos > (u64)n->len) memset(nd + n->len, 0, (u32)(f->pos - n->len));
        memcpy(nd + f->pos, buf, len);
        fs_set(f->node, nd, (int)end);
        kfree(nd);
    } else memcpy(n->data + f->pos, buf, len);
    f->pos = end;
    return (int)len;
}

int wfs_close(QuadApp *a, u32 fd) {
    QFd *f = fdp(a, fd);
    if (!f || fd < 3) return fd < 3 ? E_OK : E_BADF;
    if (f->preopen) return E_OK;
    f->used = 0;
    return E_OK;
}

int wfs_seek(QuadApp *a, u32 fd, long long off, u32 whence, u64 *pos) {
    QFd *f = fdp(a, fd);
    if (!f || f->dir) return E_BADF;
    long long base = whence == 0 ? 0 : whence == 1 ? (long long)f->pos : fs[f->node].len;
    if (off > (long long)BIGGEST || off < -(long long)BIGGEST || base + off < 0 || base + off > (long long)BIGGEST) return E_INVAL;
    f->pos = (u64)(base + off);
    *pos = f->pos;
    return E_OK;
}

int wfs_fdstat(QuadApp *a, Vm *vm, u32 fd, u32 buf) {
    QFd *f = fdp(a, fd);
    if (!f) return E_BADF;
    u8 *p = wasm_ptr(vm, buf, 24);
    if (!p) return E_INVAL;
    memset(p, 0, 24);
    p[0] = fd < 3 ? 2 /* character device */ : f->dir ? FT_DIR : FT_FILE;
    put64(vm, buf + 8, ~0ull);                              /* every right */
    put64(vm, buf + 16, ~0ull);
    return E_OK;
}

int wfs_fd_filestat(QuadApp *a, Vm *vm, u32 fd, u32 buf) {
    QFd *f = fdp(a, fd);
    if (!f) return E_BADF;
    if (fd < 3) { u8 *p = wasm_ptr(vm, buf, 64); if (p) { memset(p, 0, 64); p[16] = 2; } return E_OK; }
    filestat(vm, buf, f->node);
    return E_OK;
}

int wfs_prestat(QuadApp *a, Vm *vm, u32 fd, u32 buf) {
    QFd *f = fdp(a, fd);
    if (!f || !f->preopen) return E_BADF;
    put32(vm, buf, 0);          /* a directory */
    put32(vm, buf + 4, 1);      /* its name: "/" */
    return E_OK;
}
int wfs_prestat_name(QuadApp *a, Vm *vm, u32 fd, u32 path, u32 len) {
    QFd *f = fdp(a, fd);
    if (!f || !f->preopen) return E_BADF;
    u8 *p = wasm_ptr(vm, path, len);
    if (p && len) p[0] = '/';
    return E_OK;
}

int wfs_open(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, u32 oflags, u32 fdflags, u32 out) {
    int parent; char leaf[64];
    int n = walk(a, vm, dirfd, path, len, &parent, leaf);
    if (n == -2) return E_NOENT;
    if (n == -1) {
        if (!(oflags & 1) || parent < 0) return E_NOENT;           /* O_CREAT */
        if (guard_new(a->argv0, parent, leaf)) return E_ACCES;
        n = fs_new(parent, leaf, 0, "");
        if (n < 0) return E_NOSPC;
    } else if ((oflags & 5) == 5) return E_EXIST;                   /* O_CREAT and O_EXCL */
    int isdir = n == 0 || fs[n].dir;
    if ((oflags & 2) && !isdir) return E_NOTDIR;                    /* O_DIRECTORY */
    if ((oflags & 8) && !isdir && guard_deny(a->argv0, n)) return E_ACCES;
    if ((oflags & 8) && !isdir) fs_set(n, "", 0);                    /* O_TRUNC */
    for (int i = 4; i < QFD_MAX; i++) if (!a->fds[i].used) {
        QFd *f = &a->fds[i];
        memset(f, 0, sizeof *f);
        f->used = 1; f->node = n; f->dir = isdir;
        if ((fdflags & 1) && !isdir) f->pos = fs[n].len;            /* append */
        put32(vm, out, i);
        return E_OK;
    }
    return E_NOSPC;
}

int wfs_path_filestat(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, u32 buf) {
    int n = walk(a, vm, dirfd, path, len, 0, 0);
    if (n < 0) return E_NOENT;
    filestat(vm, buf, n);
    return E_OK;
}

int wfs_mkdir(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len) {
    int parent; char leaf[64];
    int n = walk(a, vm, dirfd, path, len, &parent, leaf);
    if (n >= 0) return E_EXIST;
    if (n == -2 || parent < 0) return E_NOENT;
    if (guard_new(a->argv0, parent, leaf)) return E_ACCES;
    return fs_new(parent, leaf, 1, 0) < 0 ? E_NOSPC : E_OK;
}

int wfs_unlink(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, int dir) {
    int n = walk(a, vm, dirfd, path, len, 0, 0);
    if (n <= 0) return E_NOENT;
    if (dir && !fs[n].dir) return E_NOTDIR;
    if (!dir && fs[n].dir) return E_ISDIR;
    if (dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) return E_NOTEMPTY;
    if (guard_deny(a->argv0, n)) return E_ACCES;
    for (int i = 0; i < QFD_MAX; i++) if (a->fds[i].used && a->fds[i].node == n && !a->fds[i].preopen) a->fds[i].used = 0;
    fs_del(n);
    return E_OK;
}

int wfs_rename(QuadApp *a, Vm *vm, u32 fd1, u32 p1, u32 l1, u32 fd2, u32 p2, u32 l2) {
    int n = walk(a, vm, fd1, p1, l1, 0, 0);
    if (n <= 0) return E_NOENT;
    int parent; char leaf[64];
    int to = walk(a, vm, fd2, p2, l2, &parent, leaf);
    if (to == -2 || parent < 0) return E_NOENT;
    if (to == n) return E_OK;
    if (guard_deny(a->argv0, n) || (to > 0 && guard_deny(a->argv0, to)) || guard_new(a->argv0, parent, leaf)) return E_ACCES;
    for (int i = parent, k = 0; i > 0; i = fs[i].parent) if (i == n || ++k > 60) return E_INVAL;      /* a folder can't go into itself */
    if (to > 0) {
        if (fs[to].dir) return E_ISDIR;
        for (int i = 0; i < QFD_MAX; i++) if (a->fds[i].used && a->fds[i].node == to && !a->fds[i].preopen) a->fds[i].node = n;
        fs_del(to);
    }
    fs[n].parent = parent;
    scpy(fs[n].name, leaf, sizeof fs[n].name);
    return E_OK;
}

/* dirent: d_next u64, d_ino u64, d_namlen u32, d_type u8 (+3 padding), then the name */
int wfs_readdir(QuadApp *a, Vm *vm, u32 fd, u32 buf, u32 len, u64 cookie, u32 used) {
    QFd *f = fdp(a, fd);
    if (!f || !f->dir) return E_BADF;
    u32 at = 0;
    u64 k = 0;
    for (int i = 1; i < MAXF && at < len; i++) {
        if (!fs[i].used || fs[i].parent != f->node) continue;
        if (k++ < cookie) continue;
        u8 ent[24]; int nl = slen(fs[i].name);
        u64 next = k, ino = (u64)i + 1; u32 namlen = nl;
        memcpy(ent, &next, 8); memcpy(ent + 8, &ino, 8); memcpy(ent + 16, &namlen, 4);
        ent[20] = fs[i].dir ? FT_DIR : FT_FILE; ent[21] = ent[22] = ent[23] = 0;
        for (int b = 0; b < 24 && at < len; b++, at++) { u8 *p = wasm_ptr(vm, buf + at, 1); if (p) *p = ent[b]; }
        for (int b = 0; b < nl && at < len; b++, at++) { u8 *p = wasm_ptr(vm, buf + at, 1); if (p) *p = (u8)fs[i].name[b]; }
    }
    put32(vm, used, at);
    return E_OK;
}
