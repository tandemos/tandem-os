/* Tandem OS - software OpenGL ES 2 (with the WebGL 2 bits miniquad uses: VAOs, instancing, blits).
 * Everything is drawn by the CPU into memory: textures, renderbuffers and the window's own framebuffer.
 * Shaders are GLSL ES 1.00, compiled by glsl.c. Pixels follow GL's convention: row 0 is the bottom. */
#pragma once
#include "os.h"
#include "glsl.h"

typedef struct GLCtx GLCtx;
#define GLSW_MAXDIM 4096          /* textures, render targets */

GLCtx *glsw_new(int w, int h);
void glsw_free(GLCtx *g);
void glsw_resize(GLCtx *g, int w, int h);
/* the window's picture, top row first, 0x00RRGGBB, w*h */
void glsw_present(GLCtx *g, u32 *out, int w, int h);
int glsw_width(GLCtx *g);
int glsw_height(GLCtx *g);

/* --- the GL calls (names as in OpenGL, pointers already inside the app's memory) --- */
void gl_ClearColor(GLCtx *g, float r, float gg, float b, float a);
void gl_ClearDepthf(GLCtx *g, float d);
void gl_ClearStencil(GLCtx *g, int s);
void gl_Clear(GLCtx *g, u32 mask);
void gl_ColorMask(GLCtx *g, int r, int gg, int b, int a);
void gl_Viewport(GLCtx *g, int x, int y, int w, int h);
void gl_Scissor(GLCtx *g, int x, int y, int w, int h);
void gl_Enable(GLCtx *g, u32 cap, int on);
void gl_DepthFunc(GLCtx *g, u32 f);
void gl_DepthMask(GLCtx *g, int on);
void gl_FrontFace(GLCtx *g, u32 m);
void gl_CullFace(GLCtx *g, u32 m);
void gl_BlendFuncSeparate(GLCtx *g, u32 srgb, u32 drgb, u32 sa, u32 da);
void gl_BlendEquationSeparate(GLCtx *g, u32 rgb, u32 a);

u32 gl_Gen(GLCtx *g, int kind);          /* GLO_BUFFER, GLO_TEXTURE, ... */
void gl_Delete(GLCtx *g, int kind, u32 id);
enum { GLO_BUFFER, GLO_TEXTURE, GLO_FRAMEBUFFER, GLO_RENDERBUFFER, GLO_VAO, GLO_QUERY, GLO_SHADER, GLO_PROGRAM, GLO_KINDS };

void gl_BindBuffer(GLCtx *g, u32 target, u32 id);
void gl_BufferData(GLCtx *g, u32 target, u32 size, const void *data);
void gl_BufferSubData(GLCtx *g, u32 target, u32 off, u32 size, const void *data);
void gl_BindVertexArray(GLCtx *g, u32 id);
void gl_EnableVertexAttribArray(GLCtx *g, u32 i, int on);
void gl_VertexAttribPointer(GLCtx *g, u32 i, int size, u32 type, int norm, int stride, u32 off, int integer);
void gl_VertexAttribDivisor(GLCtx *g, u32 i, u32 div);

void gl_ActiveTexture(GLCtx *g, u32 unit);
void gl_BindTexture(GLCtx *g, u32 target, u32 id);
void gl_TexImage2D(GLCtx *g, int level, u32 ifmt, int w, int h, u32 fmt, u32 type, const void *px, int unpack_align);
void gl_TexSubImage2D(GLCtx *g, int level, int x, int y, int w, int h, u32 fmt, u32 type, const void *px, int unpack_align);
void gl_TexParameteri(GLCtx *g, u32 pname, int v);
void gl_CopyTexImage2D(GLCtx *g, u32 ifmt, int x, int y, int w, int h);

void gl_BindFramebuffer(GLCtx *g, u32 target, u32 id);
void gl_BindRenderbuffer(GLCtx *g, u32 id);
void gl_RenderbufferStorage(GLCtx *g, u32 fmt, int w, int h);
void gl_FramebufferTexture2D(GLCtx *g, u32 attach, u32 tex);
void gl_FramebufferRenderbuffer(GLCtx *g, u32 attach, u32 rb);
u32 gl_CheckFramebufferStatus(GLCtx *g);
void gl_ReadPixels(GLCtx *g, int x, int y, int w, int h, u32 fmt, u32 type, void *out);
void gl_BlitFramebuffer(GLCtx *g, int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1, u32 mask);

u32 gl_CreateShader(GLCtx *g, u32 type);
void gl_ShaderSource(GLCtx *g, u32 sh, const char *src);
void gl_CompileShader(GLCtx *g, u32 sh);
int gl_GetShaderiv(GLCtx *g, u32 sh, u32 pname);
const char *gl_ShaderLog(GLCtx *g, u32 sh);
u32 gl_CreateProgram(GLCtx *g);
void gl_AttachShader(GLCtx *g, u32 prog, u32 sh);
void gl_LinkProgram(GLCtx *g, u32 prog);
int gl_GetProgramiv(GLCtx *g, u32 prog, u32 pname);
const char *gl_ProgramLog(GLCtx *g, u32 prog);
void gl_UseProgram(GLCtx *g, u32 prog);
int gl_GetAttribLocation(GLCtx *g, u32 prog, const char *name);
int gl_GetUniformLocation(GLCtx *g, u32 prog, const char *name);
void gl_Uniformf(GLCtx *g, int loc, int comps, int count, const float *v);
void gl_Uniformi(GLCtx *g, int loc, int comps, int count, const int *v);

void gl_DrawElements(GLCtx *g, u32 mode, int count, u32 type, u32 off, int instances);
void gl_DrawArrays(GLCtx *g, u32 mode, int first, int count, int instances);
int gl_GetInteger(GLCtx *g, u32 pname);
