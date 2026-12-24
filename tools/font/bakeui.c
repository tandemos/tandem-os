/* Turns Geist Sans into kernel/uifont.h (on a Mac): cc -framework CoreText -framework CoreGraphics -framework CoreFoundation tools/font/bakeui.c -o build/bakeui && build/bakeui Regular.ttf SemiBold.ttf > kernel/uifont.h */
#include <CoreText/CoreText.h>
#include <stdio.h>
#include <math.h>
static void bake(const char *file, const char *name, double size, int sub) {
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(0, (const UInt8 *)file, strlen(file), 0); CGFontRef g = CGFontCreateWithDataProvider(CGDataProviderCreateWithURL(u)); CTFontRef f = CTFontCreateWithGraphicsFont(g, size, 0, 0);
    int up = (int)ceil(size * .98), h = up + (int)ceil(size * .3); static unsigned char ink[4000000]; int n = 0, adv[95], w[95], off[95 * 4];
    for (int c = 0; c < 95; c++) {
        UniChar ch = c + 32; CGGlyph gl; CTFontGetGlyphsForCharacters(f, &ch, &gl, 1); CGSize a; CTFontGetAdvancesForGlyphs(f, kCTFontOrientationDefault, &gl, &a, 1); CGRect r = CTFontGetBoundingRectsForGlyphs(f, kCTFontOrientationDefault, &gl, 0, 1);
        adv[c] = (int)round(a.width * 64); w[c] = (int)ceil(fmax(a.width, r.origin.x + r.size.width)) + 3;
        for (int s = 0; s < sub; s++) {
            off[c * sub + s] = n; memset(ink + n, 0, w[c] * h); CGContextRef x = CGBitmapContextCreate(ink + n, w[c], h, 8, w[c], 0, kCGImageAlphaOnly); CGPoint p = {1 + (double)s / sub, h - up};
            CGContextSetShouldAntialias(x, 1); CGContextSetShouldSmoothFonts(x, 0); CGContextSetAllowsFontSubpixelPositioning(x, 1); CGContextSetShouldSubpixelPositionFonts(x, 1); CGContextSetAllowsFontSubpixelQuantization(x, 0); CGContextSetShouldSubpixelQuantizeFonts(x, 0); CTFontDrawGlyphs(f, &gl, &p, 1, x); CGContextRelease(x); n += w[c] * h;
        }
    }
    printf("static const u16 %s_adv[95] = {", name); for (int i = 0; i < 95; i++) printf("%d,", adv[i]); printf("};\nstatic const u8 %s_w[95] = {", name); for (int i = 0; i < 95; i++) printf("%d,", w[i]);
    printf("};\nstatic const u32 %s_off[%d] = {", name, 95 * sub); for (int i = 0; i < 95 * sub; i++) printf("%d,", off[i]); printf("};\nstatic const u8 %s_ink[%d] = {", name, n); for (int i = 0; i < n; i++) printf("%d,", ink[i]);
    printf("};\nstatic const Face %s = {%d, %d, %d, %s_adv, %s_w, %s_off, %s_ink};\n", name, up, h, sub, name, name, name, name);
}
int main(int ac, char **av) { printf("/* Geist Sans by Vercel and Basement.studio, SIL Open Font License 1.1 (third_party/geist). Made by tools/font/bakeui.c: ink per pixel, small sizes at four places between pixels. */\n");
    bake(av[1], "f15", 14.6, 4); bake(av[2], "f15b", 14.6, 4); bake(av[2], "f22", 22, 2); bake(av[2], "f54", 54, 1); }
