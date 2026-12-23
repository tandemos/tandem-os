/* Turns a font into kernel/smooth.h (on a Mac): cc -framework CoreText -framework CoreGraphics -framework CoreFoundation tools/font/bake.c -o build/bake && build/bake Regular.ttf Bold.ttf > kernel/smooth.h */
#include <CoreText/CoreText.h>
#include <stdio.h>
static void bake(const char *file, const char *name, int w, int h, double size, double base) {
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(0, (const UInt8 *)file, strlen(file), 0); CGFontRef g = CGFontCreateWithDataProvider(CGDataProviderCreateWithURL(u)); CTFontRef f = CTFontCreateWithGraphicsFont(g, size, 0, 0);
    printf("static const u8 %s[95][%d] = {\n", name, w * h);
    for (int c = 32; c < 127; c++) {
        UInt8 b[4096] = {0}; CGContextRef x = CGBitmapContextCreate(b, w, h, 8, w, 0, kCGImageAlphaOnly); UniChar ch = c; CGGlyph gl; CTFontGetGlyphsForCharacters(f, &ch, &gl, 1);
        CGSize adv; CTFontGetAdvancesForGlyphs(f, kCTFontOrientationDefault, &gl, &adv, 1); CGPoint p = {(w - adv.width) / 2, base};
        CGContextSetShouldAntialias(x, 1); CGContextSetShouldSmoothFonts(x, 0); CGContextSetAllowsFontSubpixelPositioning(x, 1); CGContextSetShouldSubpixelPositionFonts(x, 1); CTFontDrawGlyphs(f, &gl, &p, 1, x);
        printf("{"); for (int i = 0; i < w * h; i++) printf("%d,", b[i]); printf("},\n"); CGContextRelease(x);
    }
    printf("};\n");
}
int main(int ac, char **av) { printf("/* Geist Mono by Vercel and Basement.studio, SIL Open Font License 1.1 (third_party/geist). Made by tools/font/bake.c: how much ink is in every pixel. */\n");
    bake(av[1], "smooth", 8, 16, 13.33, 4); bake(av[2], "smoothb", 8, 16, 13.33, 4); bake(av[1], "smooth2", 16, 32, 26.66, 8); }
