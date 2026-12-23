#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <OpenGL/glu.h>
#include <stdio.h>
#include "scenes.h"
static GLubyte out[N * N * 4];
int main(int ac, char **av) {
    CGLPixelFormatAttribute a[] = {kCGLPFAColorSize, 24, kCGLPFADepthSize, 24, kCGLPFAStencilSize, 8, ac > 1 ? kCGLPFARendererID : 0, kCGLRendererGenericFloatID, 0}; CGLPixelFormatObj p = 0; CGLContextObj c; GLint n; GLuint f, r[2];
    if (CGLChoosePixelFormat(a, &p, &n) || !p) { fprintf(stderr, "no format\n"); return 1; } CGLCreateContext(p, 0, &c); CGLSetCurrentContext(c); fprintf(stderr, "%s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    glGenFramebuffersEXT(1, &f); glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, f); glGenRenderbuffersEXT(2, r); glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, r[0]); glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, N, N); glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, r[0]); glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, r[1]); glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, N, N); glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, r[1]); glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, r[1]);
    glViewport(0, 0, N, N); glScissor(0, 0, N, N); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    for (int i = 0; i < NSCENE; i++) { scene(i); GLenum e = glGetError(); if (e) fprintf(stderr, "scene %d: error %x\n", i, e); glReadPixels(0, 0, N, N, GL_RGBA, GL_UNSIGNED_BYTE, out); fwrite(out, 1, sizeof out, stdout); }
}
