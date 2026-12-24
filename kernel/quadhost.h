/* Tandem OS - running WebAssembly programs that use WASI and miniquad (WebGL) on Tandem. */
#pragma once
#include "os.h"
#include "wasm.h"
#include "glsw.h"

#define QFD_MAX 64
typedef struct { int used, node, dir, preopen; u64 pos; int rdcookie; } QFd;

typedef struct QuadApp {
    GLCtx *gl;
    void *ctx;                                         /* the embedder's own data */
    void (*log)(void *ctx, const char *line);          /* console.log */
    void (*out)(void *ctx, const char *s, int n);      /* stdout / stderr */
    double (*now)(void *ctx);                          /* seconds, monotonic */
    u64 (*wall)(void *ctx);                            /* nanoseconds since 1970 */
    u32 (*rand)(void *ctx);
    int webgl, running, exited, exit_code, cursor_grab, fullscreen, unpack_align;
    u32 scratch, scratch_left;
    char clip[256];
    char argv0[32];
    const char *env[8]; int nenv;
    QFd fds[QFD_MAX];
    int lan, sock[4];                                  /* network=lan in the manifest: it may talk to computers nearby; its connections + 1 */
    int root;                                          /* the Tandem folder the program sees as "/" */
} QuadApp;

const HostDef *quad_hosts(int *n);
void quad_close(QuadApp *a);                            /* ends its connections */
void quad_init(QuadApp *a, GLCtx *gl, const char *name, int root);

/* WASI files over Tandem's file system (quadfs.c). Return WASI error numbers. */
int wfs_read(QuadApp *a, Vm *vm, u32 fd, u8 *buf, u32 len);
int wfs_write(QuadApp *a, Vm *vm, u32 fd, const u8 *buf, u32 len);
int wfs_close(QuadApp *a, u32 fd);
int wfs_seek(QuadApp *a, u32 fd, long long off, u32 whence, u64 *pos);
int wfs_fdstat(QuadApp *a, Vm *vm, u32 fd, u32 buf);
int wfs_fd_filestat(QuadApp *a, Vm *vm, u32 fd, u32 buf);
int wfs_prestat(QuadApp *a, Vm *vm, u32 fd, u32 buf);
int wfs_prestat_name(QuadApp *a, Vm *vm, u32 fd, u32 path, u32 len);
int wfs_open(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, u32 oflags, u32 fdflags, u32 out);
int wfs_path_filestat(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, u32 buf);
int wfs_mkdir(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len);
int wfs_unlink(QuadApp *a, Vm *vm, u32 dirfd, u32 path, u32 len, int dir);
int wfs_rename(QuadApp *a, Vm *vm, u32 fd1, u32 p1, u32 l1, u32 fd2, u32 p2, u32 l2);
int wfs_readdir(QuadApp *a, Vm *vm, u32 fd, u32 buf, u32 len, u64 cookie, u32 used);
