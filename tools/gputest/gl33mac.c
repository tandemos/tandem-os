#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <OpenGL/glext.h>
#define __gl_h_
#include <stdio.h>
#include <dlfcn.h>
void glMatrixMode(GLenum), glLoadMatrixf(const float *), glLoadIdentity(void), glRotatef(float, float, float, float), glEnableClientState(GLenum), glDisableClientState(GLenum), glVertexPointer(int, GLenum, int, const void *), glNormalPointer(GLenum, int, const void *), glTexCoordPointer(int, GLenum, int, const void *), glBegin(GLenum), glEnd(void), glColor3f(float, float, float), glVertex3f(float, float, float), glTexCoord2f(float, float);
static void say(const char *s) { fprintf(stderr, "Mac: %s\n", s); }
#include "gl33.h"
static unsigned char out[N * N * 4];
int main(void) { for (int core = 1; core >= 0; core--) { CGLPixelFormatAttribute a[] = {kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)(core ? kCGLOGLPVersion_GL4_Core : kCGLOGLPVersion_Legacy), kCGLPFAColorSize, 24, 0}; CGLPixelFormatObj p = 0; CGLContextObj c; GLint n; GLuint f, r[2]; if (CGLChoosePixelFormat(a, &p, &n) || !p) { say("no format"); return 1; } CGLCreateContext(p, 0, &c); CGLSetCurrentContext(c); if (core) fprintf(stderr, "%s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    glGenFramebuffers(1, &f); glBindFramebuffer(0x8D40, f); glGenRenderbuffers(2, r); glBindRenderbuffer(0x8D41, r[0]); glRenderbufferStorage(0x8D41, 0x8058, N, N); glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, r[0]); glBindRenderbuffer(0x8D41, r[1]); glRenderbufferStorage(0x8D41, 0x88F0, N, N); glFramebufferRenderbuffer(0x8D40, 0x821A, 0x8D41, r[1]); glViewport(0, 0, N, N); setup_(core);
    for (int i = 0; i < (core ? 12 : 4); i++) { if (core) scene3(i, f); else scene2(i); GLenum e = glGetError(); if (e) fprintf(stderr, "Mac: scene %d: error %x\n", i, e); glBindFramebuffer(0x8CA8, f); glReadBuffer(0x8CE0); glReadPixels(0, 0, N, N, 0x1908, 0x1401, out); fwrite(out, 1, sizeof out, stdout); } } return 0; }
