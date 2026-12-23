/* Clawd 3D: a sample Windows program that uses OpenGL 1.1 (opengl32 and glu32). Drag to look around, click to make Clawd jump. */
#include "win.h"
#include "gl.h"
int _fltused;
static int down, lx, ly, jump = -9999, dist = 11; static float ax = 18, ay = 28; static HDC dc; static GLuint font, floor_;
static float sn(float d) { while (d > 180) d -= 360; while (d < -180) d += 360; float s = d < 0 ? -1.f : 1.f; d *= s; float k = d * (180 - d); return s * 4 * k / (40500 - k); }      /* close enough for walking */
static void box(float x, float y, float z, float w, float h, float d) {
    static const signed char n[6][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}}, q[6][4] = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7}, {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
    glBegin(GL_QUADS);
    for (int i = 0; i < 6; i++) { glNormal3f(n[i][0], n[i][1], n[i][2]); for (int k = 0; k < 4; k++) { int c = q[i][k]; glVertex3f(x + (c & 1 ? w : 0), y + (c & 2 ? h : 0), z + (c & 4 ? d : 0)); } }
    glEnd();
}
static void clawd(float a, int colours) {
    if (colours) glColor3f(.85f, .47f, .34f);
    box(-2, 1, -1, 4, 3, 2); box(-3, 2, -.5f, 1, 1, 1); box(2, 2, -.5f, 1, 1, 1);
    for (int i = 0; i < 4; i++) { static const float x[4] = {-1.75f, -.9f, .4f, 1.25f}; glPushMatrix(); glTranslatef(x[i] + .25f, 1.1f, 0); glRotatef(sn(a * 6 + (float)(i % 2 ? 180 : 0)) * 28, 1, 0, 0); box(-.25f, -1.1f, -.3f, .5f, 1.2f, .6f); glPopMatrix(); }
    if (colours) { glColor3f(.08f, .06f, .08f); box(-1.25f, 2.3f, .95f, .4f, .9f, .1f); box(.85f, 2.3f, .95f, .4f, .9f, .1f); }
}
static void write(int x, int y, const char *s) { int n = 0; while (s[n]) n++; glRasterPos2f((float)x, (float)y); glListBase(font); glCallLists(n, GL_UNSIGNED_BYTE, s); }
static void draw(HWND w) {
    static const float sun[4] = {4, 9, 6, 0}, soft[4] = {.42f, .36f, .42f, 1}, sky[4] = {.91f, .54f, .39f, 1}; static DWORD t0, tn; static int frames, fps; static const float shadow[16] = {1, 0, 0, 0, -.44f, 0, -.67f, 0, 0, 0, 1, 0, 0, .01f, 0, 1};
    RECT r; GetClientRect(w, &r); if (r.bottom < 1) r.bottom = 1; DWORD t = GetTickCount(); float a = (float)(t % 720000) * .06f, j = (float)((int)t - jump) / 700, h = j > 0 && j < 1 ? 12 * j * (1 - j) : 0;
    if (!t0) t0 = tn = t; frames++; if (t - tn >= 1000) { fps = (int)((DWORD)frames * 1000 / (t - tn)); frames = 0; tn = t; }
    glViewport(0, 0, r.right, r.bottom); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); glDisable(GL_DEPTH_TEST); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glBegin(GL_QUADS); glColor3f(.91f, .54f, .39f); glVertex2f(-1, -.1f); glVertex2f(1, -.1f); glColor3f(.12f, .13f, .24f); glVertex2f(1, 1); glVertex2f(-1, 1); glColor3f(.91f, .54f, .39f); glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, -.1f); glVertex2f(-1, -.1f); glEnd();
    glEnable(GL_DEPTH_TEST); glMatrixMode(GL_PROJECTION); gluPerspective(45, (double)r.right / r.bottom, 1, 80); glMatrixMode(GL_MODELVIEW); glTranslatef(0, -1.6f, (float)-dist); glRotatef(ax, 1, 0, 0); glRotatef(ay, 0, 1, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, sun); glLightModelfv(GL_LIGHT_MODEL_AMBIENT, soft); glEnable(GL_FOG); glFogfv(GL_FOG_COLOR, sky); glFogi(GL_FOG_MODE, GL_LINEAR); glFogf(GL_FOG_START, 12); glFogf(GL_FOG_END, 42);
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, floor_); glColor3f(1, 1, 1); float go = (float)(t % 4000) / 4000; glBegin(GL_QUADS); for (int i = 0; i < 4; i++) { int X = i == 1 || i == 2, Z = i < 2; glTexCoord2f(X * 20.f, (Z ? 0 : 20.f) + go * 2); glVertex3f(X ? 40.f : -40.f, 0, Z ? 40.f : -40.f); } glEnd(); glDisable(GL_TEXTURE_2D);
    glPushMatrix(); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1, -2); glPushMatrix(); { double m[16]; for (int i = 0; i < 16; i++) m[i] = shadow[i]; glMultMatrixd(m); } glTranslatef(0, h, 0); glColor3f(.2f, .13f, .2f); clawd(a, 0); glPopMatrix(); glDisable(GL_POLYGON_OFFSET_FILL); glPopMatrix();
    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL); glPushMatrix(); glTranslatef(0, h + (sn(a * 12) + 1) * .05f, 0); clawd(a, 1); glPopMatrix(); glDisable(GL_LIGHTING); glDisable(GL_FOG); glDisable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, r.right, 0, r.bottom); glMatrixMode(GL_MODELVIEW); glLoadIdentity(); char b[80]; wsprintfA(b, "OpenGL %s, %d pictures a second", (const char *)glGetString(GL_VERSION), fps); glColor3f(1, 1, 1); write(12, r.bottom - 24, b); write(12, 12, "Drag to look around, click to jump"); SwapBuffers(dc);
}
static LRESULT proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    int x = (short)lp, y = (short)(lp >> 16);
    switch (m) {
    case 0x201: down = 1; lx = x; ly = y; jump = (int)GetTickCount(); SetCapture(w); return 0;
    case 0x202: down = 0; ReleaseCapture(); return 0;
    case 0x200: if (down) { ay += (float)(x - lx) * .5f; ax += (float)(y - ly) * .5f; if (ax < 2) ax = 2; if (ax > 80) ax = 80; lx = x; ly = y; } return 0;
    case 2: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}
void start(void) {
    WNDCLASSA c = {0, proc, 0, 0, GetModuleHandleA(0), 0, 0, 0, 0, "Clawd3D"}; MSG m; PIXELFORMATDESCRIPTOR p = {sizeof p, 1, 0x25, 0, 32}; static GLubyte px[32 * 32 * 3];
    RegisterClassA(&c); HWND w = CreateWindowExA(0, "Clawd3D", "Clawd 3D", 0x10CF0000, 0x80000000, 0x80000000, 560, 420, 0, 0, c.hInstance, 0); if (!w) ExitProcess(1);
    p.depth = 24; dc = GetDC(w); if (!SetPixelFormat(dc, ChoosePixelFormat(dc, &p), &p) || !wglMakeCurrent(dc, wglCreateContext(dc))) { MessageBoxA(w, "This computer has no OpenGL.", "Clawd 3D", 0); ExitProcess(1); }
    for (int i = 0; i < 1024; i++) { int k = (i / 16 ^ i / 512) & 1; px[i * 3] = (GLubyte)(k ? 150 : 96); px[i * 3 + 1] = (GLubyte)(k ? 86 : 58); px[i * 3 + 2] = (GLubyte)(k ? 104 : 86); }
    glGenTextures(1, &floor_); glBindTexture(GL_TEXTURE_2D, floor_); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); gluBuild2DMipmaps(GL_TEXTURE_2D, 3, 32, 32, GL_RGB, GL_UNSIGNED_BYTE, px);
    font = glGenLists(256); wglUseFontBitmapsA(dc, 0, 256, font);
    for (;;) { while (PeekMessageA(&m, 0, 0, 0, 1)) { if (m.message == 0x12) ExitProcess(0); TranslateMessage(&m); DispatchMessageA(&m); } draw(w); }
}
