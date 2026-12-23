/* Tandem OS - GLSL ES 1.00 compiler and shader interpreter (for the software OpenGL ES driver, glsw.c).
 *
 * A shader is parsed into a typed tree. GLSL has no recursion, so every variable (globals, locals,
 * function parameters) gets its own fixed slot in one float array: running a shader is walking the
 * tree over that array. Booleans and integers are kept as floats, as GLSL ES 1.00 allows. */
#pragma once
#include "os.h"

enum { GT_VOID, GT_FLOAT, GT_INT, GT_BOOL, GT_SAMPLER };
enum { GQ_NONE, GQ_CONST, GQ_ATTRIBUTE, GQ_UNIFORM, GQ_VARYING };
enum { GLSL_FAST_NONE, GLSL_FAST_TEX, GLSL_FAST_COLORTEX, GLSL_FAST_OPAQUE, GLSL_FAST_VERTEX };

typedef struct { u8 base, rows, cols; u16 arr; } GType;   /* rows = vector size, cols > 1 = matrix */

typedef struct GNode GNode;
typedef struct GFunc GFunc;

typedef struct {
    char name[48];
    GType ty;
    u8 qual;
    u32 slot;          /* where it lives in the invocation's float array */
} GVar;

#define GLSL_MAXVARS 512
typedef struct GShader {
    int frag;                   /* 0 vertex, 1 fragment */
    int ok;
    char log[256];
    GNode *body;                /* global initialisers, then the call of main() */
    GVar vars[GLSL_MAXVARS];
    int nvars;
    u32 nslots;                 /* floats one invocation needs */
    u32 pos_slot, fragcolor_slot, fragcoord_slot, pointcoord_slot, frontfacing_slot;
    int uses_discard;
    /* Common shapes recognised at compile time so the driver can run them natively (like a GPU driver would):
     * GLSL_FAST_TEX: gl_FragColor = texture2D(s, uv);   GLSL_FAST_COLORTEX: gl_FragColor = c * texture2D(s, uv)
     * GLSL_FAST_OPAQUE: gl_FragColor = vec4(texture2D(s, uv).rgb, 1.0) * c */
    int fast;
    u32 fast_sampler, fast_uv, fast_color;
    void *arena;                /* every node, freed together */
} GShader;

/* What a shader calls back for texture2D: sample texture unit `unit` at (s, t), lod bias, into rgba. */
typedef void (*GSampleFn)(void *ctx, int unit, float s, float t, float lod, float *rgba);

GShader *glsl_compile(const char *src, int frag);      /* never 0; check ->ok and ->log */
void glsl_free(GShader *sh);
GVar *glsl_find(GShader *sh, const char *name);
/* Run the shader once over `mem` (sh->nslots floats). Returns 1, or 0 if it discarded. */
int glsl_run(GShader *sh, float *mem, GSampleFn sample, void *ctx);
static inline u32 glsl_size(GType t) { return (u32)t.rows * t.cols * (t.arr ? t.arr : 1); }
