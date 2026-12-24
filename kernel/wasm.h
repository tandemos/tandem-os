/* Tandem OS - WebAssembly (MVP) interpreter used to run Tandem apps (.tap) */
#pragma once
#include "os.h"

typedef struct Vm Vm;
typedef void (*HostFn)(Vm *vm, const u64 *args, u64 *ret);
typedef struct { const char *name; HostFn fn; } HostDef;

typedef struct { u8 np, nr; u8 p[64], r; } WType;   /* up to 64 parameters (big Rust programs have long ones) */
typedef struct { u32 type; int host; u32 body, end, nlocals; } WFunc;
typedef struct { u32 cont, sp; u8 arity, loop; } WLabel;

struct Vm {
    const u8 *code;
    u32 len;
    WType *types;
    u32 ntypes;
    WFunc *funcs;
    u32 nfuncs, nimports;
    u32 *table;
    u32 ntable;
    u64 *globals;
    u32 nglobals;
    u8 *mem;
    u32 pages, maxpages, room;               /* room: pages that are really there; the rest of them is ready to grow into */
    struct { char name[24]; u32 idx; } exports[24];
    int nexports;
    u32 *ends, *elses;          /* side tables indexed by code offset: end / else of each block */
    u64 *st;
    u32 sp, stcap;
    WLabel *lb;
    u32 lsp, lcap;
    void **fast;                /* every function translated so far (wasmfast.h) */
    const HostDef *host;
    int nhost, depth;
    u32 fuel;
    u32 budget;                 /* instructions one call may run before it counts as stuck (0: FUEL) */
    char trap[96];
    void *user;
};

int wasm_load(Vm *vm, const u8 *wasm, u32 len, const HostDef *host, int nhost);   /* 0 = ok, else vm->trap */
int wasm_call(Vm *vm, const char *name, const u64 *args, int nargs, u64 *ret);  /* 0 ok, -1 no such export, -2 trap */
void wasm_free(Vm *vm);
u8 *wasm_ptr(Vm *vm, u32 addr, u32 len);       /* pointer into linear memory, or 0 if out of bounds */
void wasm_trap(Vm *vm, const char *why);
int wasm_grow(Vm *vm, u32 pages);              /* old size in pages, or -1 */
