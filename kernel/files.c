/* Tandem OS - which app opens which file. */
#include "os.h"
int file_open(int n) {                                                        /* 0: nothing special does, so Notes gets it */
    char p[128], e[160]; if (n <= 0 || fs[n].dir || !fs[n].data) return 0; fs_path(n, p, sizeof p);
    if (jar_is(n)) { char c[160]; fmt(c, sizeof c, "java -jar \"%s\"", p); Win *w = win_open(app_find("terminal"), c); if (w) fmt(w->title, sizeof w->title, "Java - %s", fs[n].name); return 1; }
    if (dmg_is(fs[n].name, (const u8 *)fs[n].data, (u32)fs[n].len)) {
        int v = dmg_open(n, e, sizeof e); if (v <= 0) { toast("This disk image won't open", e); return 1; }
        fs_path(v, p, sizeof p); toast(fs[v].name, e); win_open(app_find("files"), p); return 1;
    }
    if (dos_is(n)) { dos_open(n, 0); return 1; }
    if (emu_can(n)) { win_open(app_find("arcade"), p); return 1; }
    return 0;
}
