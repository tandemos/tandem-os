#define N 128
typedef struct { const char *vs, *fs; int topo, n, idx, inst, cull, ccw, ztest, zfunc, zwrite, blend, tex, smp, sc, srgb, clampz, stencil, wide; float bias; } Scene;
extern const char *SRC; extern const Scene SC[]; extern const int NSC;
