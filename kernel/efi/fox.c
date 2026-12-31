/* Tandem OS - Firefox. The real one, on a small Linux of its own (tools/vmx), which runs on the real processor in the virtual machine of vmx.c. It gets some of
 * the other processor cores, a part of the memory, the picture in this window, the pointer and the keyboard, and the internet through Tandem (net.c). It can't
 * reach Tandem's files. Its own files come from the drive (\TANDEM\FOX) or from /tmp/fox, where a button in the window downloads them (programs/go/fetch/firefox.go), and stay in memory while it runs; what it writes is gone afterwards. */
#include "../os.h"
#include "../net.h"
#include "../../ccl/efi.h"
u64 plat_ns(void); void net_guest(int on, const u8 *mac);
static EFI_BOOT_SERVICES *BS; void fox_firmware(EFI_SYSTEM_TABLE *st) { BS = st->BootServices; }
#if defined(__x86_64__)
#define TANDEM_TYPES
#include "vmx.h"
int core_free(void); int core_lend(void (*fn)(void *), void *arg); void core_tidy(void);
static Vm *m; static u8 *piece[2048]; static int npiece, state, lx = -1, ly = -1, lb, nlast; static u64 pagesat; static u8 *root; static char why[160], cmd[1024]; static u64 began, stopped; static u32 seen; static const char *const part[] = {"VMLINUZ", "INITRD.GZ", "ROOT.SQF"};
int foxd_have(void), foxd_room(void), foxd_save(u8 *const *d, const u32 *len, int first); u8 *foxd_file(int i, u32 *n);
static u8 *pages(u64 n, u64 al) { u64 a = 0; if (BS->AllocatePages(AllocateAnyPages, EfiLoaderData, (n + al - 4096) >> 12, &a)) return 0; return (u8 *)(uptr)a; }
static u8 *file(int i, u32 *n) {                                               /* from memory if somebody put it there, else from the drive */
    static const char *const low[] = {"/tmp/fox/vmlinuz", "/tmp/fox/initrd.gz", "/tmp/fox/root.sqf"}; int f = fs_resolve(low[i], 0); if (f > 0 && !fs[f].dir && fs[f].len > 4096) { *n = (u32)fs[f].len; return (u8 *)fs[f].data; }
    if (foxd_have()) { u8 *b = foxd_file(i, n); if (b) return b; } char p[40]; fmt(p, sizeof p, "\\TANDEM\\FOX\\%s", part[i]); return drive_file(p, n, 700u << 20);
}
static int have(void) { if (foxd_have()) return 1; static const char *const low[] = {"/tmp/fox/vmlinuz", "/tmp/fox/initrd.gz", "/tmp/fox/root.sqf"}; for (int i = 0; i < 3; i++) { char p[40]; fmt(p, sizeof p, "\\TANDEM\\FOX\\%s", part[i]); int f = fs_resolve(low[i], 0); if ((f <= 0 || fs[f].len <= 4096) && !drive_file(p, 0, 0)) return 0; } return 1; }
static void drop(void) { if (!m) return; for (int i = 0; i < npiece; i += 32) BS->FreePages((uptr)piece[i], 32 * 512); npiece = 0; }
static void core(void *x) { vmx_run(x); }
static const char *begin(int w, int h, const char *url) {
    const char *e = vmx_can(); if (e) return e; if (core_free() < 1) return "it needs a second processor core"; if (!have()) return "its files aren't on this drive"; if (!m) { m = kmalloc(sizeof *m); if (!m) return "there isn't enough memory"; }
    u8 (*pk)[1536] = m->pkt; memset(m, 0, sizeof *m); m->pkt = pk ? pk : kmalloc(VM_PKTS * 1536); if (!pagesat) pagesat = (u64)(uptr)pages((VM_CPUS * 4 + 7) * 4096, 4096); if (!pagesat || !m->pkt) return "there isn't enough memory"; u8 *g = (u8 *)(uptr)pagesat; memset(g, 0, (VM_CPUS * 4 + 7) * 4096);
    /* memory in pieces of 64 MB, so that it doesn't have to be in one place; between 768 MB and 2 GB */
    npiece = 0; while (npiece < 1024) { u64 a = 0; if (BS->AllocatePages(AllocateAnyPages, EfiLoaderData, 33 * 512, &a)) break; u64 b = (a + 0x1FFFFF) & ~0x1FFFFFull; if (b > a) BS->FreePages(a, (b - a) >> 12); if (b - a < 0x200000) BS->FreePages(b + (64u << 20), (0x200000 - (b - a)) >> 12); for (int i = 0; i < 32; i++) piece[npiece++] = (u8 *)(uptr)(b + ((u64)i << 21)); }
    if (npiece > 32) { npiece -= 32; BS->FreePages((uptr)piece[npiece], 32 * 512); }      /* the firmware needs some for itself */ if (npiece < 384) { drop(); return "there isn't enough free memory (it needs 768 MB)"; }
    m->piece = piece; m->ram = (u64)npiece << 21; m->ept = (u64 *)g; m->msrmap = (u64 *)(g + 6 * 4096); m->apicdiv = 100; m->ncpu = core_free() > 3 ? 3 : core_free(); if (m->ncpu > VM_CPUS) m->ncpu = VM_CPUS;
    u32 a, d; u64 t0 = plat_ns(), c0, c1; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); c0 = (u64)d << 32 | a; while (plat_ns() - t0 < 50000000) ; u64 t1 = plat_ns(); __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); c1 = (u64)d << 32 | a; m->hz = (c1 - c0) * 1000 / ((t1 - t0) / 1000000) / 1000 * 1000; m->hz = (u64)((c1 - c0) * 1000000ull / ((t1 - t0) / 1000)); m->hz = m->hz / 100000 * 100000; m->tscoff = -c1;
    for (int i = 0; i < VM_CPUS; i++) { Vcpu *c = &m->cpu[i]; c->vm = m; c->id = i; c->sipi = -1; u8 *p = g + (7 + i * 4) * 4096; c->vmxon = p; c->vmcs = p + 4096; c->gdt = p + 8192; c->tss = p + 12288; for (int j = 0; j < 9; j++) c->lvt[j] = 0x10000; c->lvtt = 0x10000; c->svr = 0xFF; }
    m->fbw = w; m->fbh = h; m->fb = (m->ram - (u64)w * (u64)h * 4) & ~0x1FFFFFull; for (u64 g2 = m->fb; g2 < m->ram; g2 += 0x200000) memset(vm_mem(m, g2, 1), 0, 0x200000); u32 kn = 0, rn = 0, dn = 0; u8 *k = file(0, &kn), *r = file(1, &rn), *q; static u32 rootn; int f2 = fs_resolve("/tmp/fox/root.sqf", 0); if (f2 > 0 && !fs[f2].dir && fs[f2].len > 4096) q = file(2, &dn); else if (root) { q = root; dn = rootn; } else { q = root = file(2, &dn); rootn = dn; } if (!k || !r || !q) { drop(); return "its files couldn't be read"; }
    m->disk = q; m->diskn = dn; static const u8 mac[6] = {0x52, 0x54, 0, 0x77, 0, 2}; memcpy(m->mac, mac, 6); int y, mo, dd, hh, mi, s; rtc_date(&y, &mo, &dd); rtc_time(&hh, &mi, &s);
    fmt(cmd, sizeof cmd, "console=ttyS0 quiet pci=off acpi=off tsc=reliable panic=-1 tandem.date=%04d-%02d-%02dT%02d:%02d:%02d%s%s", y, mo, dd, hh, mi, s, url && *url ? " tandem.url=" : "", url && *url ? url : ""); vm_devices(m, cmd, sizeof cmd); vmx_memory(m); e = vmx_linux(m, k, kn, r, rn, cmd); int kf = fs_resolve("/tmp/fox/vmlinuz", 0), rf = fs_resolve("/tmp/fox/initrd.gz", 0); if (kf <= 0 || (u8 *)fs[kf].data != k) kfree(k); if (rf <= 0 || (u8 *)fs[rf].data != r) kfree(r); if (e) { drop(); return e; }
    m->running = m->ncpu; __sync_synchronize(); for (int i = 0; i < m->ncpu; i++) if (!core_lend(core, &m->cpu[i])) { m->running -= m->ncpu - i; if (!i) { drop(); return "the firmware didn't lend a processor core"; } m->ncpu = i; break; }
    began = plat_ns(); seen = 0; nlast = 0; lx = ly = -1; lb = 0; net_guest(1, m->mac); klog("firefox: starting, %d processors at %u MHz, %u MB", m->ncpu, (u32)(m->hz / 1000000), (u32)(m->ram >> 20)); return 0;
}
static void words(void) {                                                     /* what its Linux says goes to our log, line by line */
    static char l[200]; while (m && seen != m->conw) { char c = m->con[seen++ % sizeof m->con]; if (c == '\n' || nlast > 190) { l[nlast] = 0; if (nlast) klog("firefox: %s", l); nlast = 0; if (c == '\n') continue; } if ((u8)c >= 32) l[nlast++] = c; }
}
static int needs, run, waits, keep, room, saved; static void start_(Win *w);
static void end(void) { net_guest(0, 0); state = 0; words(); drop(); core_tidy(); redraw = 1; }
int fox_running(void) { return state == 1; } int fox_in(const u8 *f, int n) { return m && state == 1 ? vm_net_in(m, f, n) : 0; } int fox_out(u8 *f, int max) { return m && state == 1 ? vm_net_out(m, f, max) : 0; }
static void tick(Proc *p) {
    Win *w = win_get(p->win); if (saved && !run) {                                                      /* onto the disk, a bit at a time */
        static const char *const low[] = {"/tmp/fox/vmlinuz", "/tmp/fox/initrd.gz", "/tmp/fox/root.sqf"}; u8 *d[3]; u32 l[3]; int all = 1; for (int i = 0; i < 3; i++) { int f = fs_resolve(low[i], 0); if (f <= 0 || !fs[f].data) { all = 0; break; } d[i] = (u8 *)fs[f].data; l[i] = (u32)fs[f].len; }
        int q = all ? foxd_save(d, l, saved == 1) : -1; saved = q < 0 || q > 100 ? 0 : q + 2; redraw = 1; if (q < 0) { klog("firefox: could not be kept on the disk"); toast("Firefox can't be kept", "It works until you restart"); } if (q > 100) { toast("Firefox stays", "It is on this drive now"); }
    }
    if (w && !state && waits && !needs && !run && !saved) { waits = 0; start_(w); redraw = 1; } if (state == 1) { words(); if (m->stop && !m->running) { if (m->why) { fmt(why, sizeof why, "It stopped: %s", m->why); klog("firefox: %s (at %x%08x, reason %x, %x%08x)", m->why, (u32)(m->at >> 32), (u32)m->at, (u32)m->code, (u32)(m->addr >> 32), (u32)m->addr); } else scpy(why, "Firefox has ended.", sizeof why); end(); } }
    if (state == 2 && m && !m->running) end(); if (state == 2 && plat_ns() - stopped > 3000000000ull) { klog("firefox: a core doesn't come back"); state = 3; }
    if (!w || state != 1 || w->min) return;
    if (w == win_focused() && !launcher_open) {
        int x = mx - w->x - 1, y = my - w->y - 31, in = x >= 0 && y >= 0 && x < m->fbw && y < m->fbh; int b = in || lb ? ui_held() : 0; if (x < 0) x = 0; if (y < 0) y = 0; if (x >= m->fbw) x = m->fbw - 1; if (y >= m->fbh) y = m->fbh - 1;
        if ((in || lb) && (x != lx || y != ly || b != lb)) { vm_event(m, 1, 3, 0, x * 32767 / (m->fbw - 1)); vm_event(m, 1, 3, 1, y * 32767 / (m->fbh - 1)); if (b != lb) vm_event(m, 1, 1, 0x110, b); vm_event(m, 1, 0, 0, 0); lx = x; ly = y; lb = b; }
    }
    static u64 shown; u64 n = plat_ns(); if (n - shown > 16000000) { shown = n; redraw = 1; }
}
static char url_[300], got[160]; static int pct, nth, ln;
static void said(const char *s) { if (!memcmp(s, "part ", 5)) pct = katoi(s + 5); else if (!memcmp(s, "done ", 5)) { nth++; pct = 0; } else if (!memcmp(s, "err ", 4)) scpy(why, s + 4, sizeof why); redraw = 1; }
static void heard(void *x, const char *s, int n) { (void)x; for (; n--; s++) { if (*s == '\n') { got[ln] = 0; said(got); memset(got, 0, sizeof got); ln = 0; } else if (*s != '\r' && ln < (int)sizeof got - 1) got[ln++] = *s; } }
static void loaded(void *x, int code, const char *err) { (void)x; (void)code; run = 0; redraw = 1; if (nth == 3 && have()) { needs = 0; saved = keep; why[0] = 0; klog("firefox: its files are here"); return; } if (!why[0]) scpy(why, err ? err : "The download stopped. Try again.", sizeof why); klog("firefox: %s", why); }
static void load_(void) { char ip[16]; int f = prog_find("fetch", 0); if (run) return; why[0] = 0; ln = pct = nth = 0; memset(got, 0, sizeof got); waits = 1; if (net_online(ip) != 1) { scpy(why, "Tandem isn't online.", sizeof why); return; } if (f <= 0) { scpy(why, "/Programs/fetch is missing.", sizeof why); return; } run = prog_start(f, "-firefox", fs_resolve("/tmp", 0), heard, 0, loaded, -1); if (!run) scpy(why, prog_error(), sizeof why); redraw = 1; }
static void fx_open(Win *w, const char *a) {
    Proc *p = proc_get(w->pid); if (p) { p->tick = tick; p->state = 0; } w->st = w; if (state) return; why[0] = 0; int k = 0; if (a) for (; *a && k < 299; a++) if ((u8)*a > 32 && (u8)*a < 127) url_[k++] = *a; url_[k] = 0; needs = !have(); room = needs && foxd_room();
    int fw = W - 80, fh = H - 150; if (fw > 1280) fw = 1280; if (fh > 800) fh = 800; fw &= ~7; w->w = fw + 2; w->h = fh + 32; w->x = (W - w->w) / 2; w->y = 34; if (!needs && !run && !saved) start_(w);
}
static void start_(Win *w) { const char *e = begin(w->w - 2, w->h - 32, url_); if (e) { fmt(why, sizeof why, "Firefox can't start: %s.", e); klog("%s", why); } else state = 1;
}
static void fx_draw(Win *w, int ox, int oy, int cw, int ch) {
    if (!state && (needs || run || saved)) {
        char b[80]; int x = cw / 2, y = ch / 2 - 90; rect(ox, oy, cw, ch, 0xFAF7F2); hero(ox + x - 94, oy + y - 40, "Firefox", 0x35302B); textc(ox + x, oy + y + 40, "The real one, on a small Linux of its own. This is an experiment: it may freeze the computer, so save your work first.", 0x35302B);
        textc(ox + x, oy + y + 62, room ? "262 MB from GitHub. To keep it, Tandem adds a partition of 336 MB in unused space of this drive. Nothing else is changed." : "262 MB from GitHub. It stays until you restart: this drive has no unused space for it, or Tandem isn't installed on it.", 0x8A8494); if (saved) { fmt(b, sizeof b, "Putting it on this drive: %d%%. Don't turn off!", saved > 2 ? saved - 2 : 0); textc(ox + x, oy + y + 104, b, 0x35302B); } else if (run) { fmt(b, sizeof b, "Downloading, part %d of 3: %d%%", nth < 3 ? nth + 1 : 3, pct); textc(ox + x, oy + y + 104, b, 0x35302B); rrect(ox + x - 160, oy + y + 130, 320, 10, 5, 0xE6DED2); if (pct > 2) rrect(ox + x - 160, oy + y + 130, 320 * pct / 100, 10, 5, 0xE66000); }
        else { if (room) { button(w, ox, oy, x - 190, y + 98, 180, "Download and keep", 2, 1); button(w, ox, oy, x + 10, y + 98, 180, "Until I restart", 1, 0); } else button(w, ox, oy, x - 70, y + 98, 140, "Download", 1, 1); if (why[0]) textc(ox + x, oy + y + 146, why, 0xB3261E); } return;
    }
    if (state != 1) { rect(ox, oy, cw, ch, 0xFAF7F2); textc(ox + cw / 2, oy + ch / 2 - 20, why[0] ? why : "Firefox is ending...", 0x35302B); if (why[0]) textc(ox + cw / 2, oy + ch / 2 + 6, "Close this window and open it again to try once more.", 0x8A8494); return; }
    rect(ox, oy, cw, ch, 0x000000); if (plat_ns() - began < 12000000000ull) { static u32 any; u32 *q = (u32 *)vm_mem(m, m->fb + (u64)(m->fbh / 2) * (u64)m->fbw * 4, 4); any = q ? q[0] : 0; if (!(any & 0xFFFFFF)) { rect(ox, oy, cw, ch, 0xFAF7F2); textc(ox + cw / 2, oy + ch / 2 - 20, "Waking up Firefox...", 0x35302B); textc(ox + cw / 2, oy + ch / 2 + 6, "The real one, on a small Linux of its own.", 0x8A8494); return; } }
    for (int r = 0; r < m->fbh && r < ch; r++) { int y = oy + r; if (y < 0 || y >= H) continue; int x0 = ox < 0 ? -ox : 0, x1 = m->fbw < cw ? m->fbw : cw; if (ox + x1 > W) x1 = W - ox; while (x0 < x1) { u64 g = m->fb + ((u64)r * (u64)m->fbw + (u64)x0) * 4; int n = (int)((0x200000 - (g & 0x1FFFFF)) / 4); if (n > x1 - x0) n = x1 - x0; u8 *s = vm_mem(m, g, (u64)n * 4); if (!s) return; memcpy32(bb + y * W + ox + x0, s, (size_t)n); x0 += n; } }
}
static void fx_click(Win *w, int x, int y) { int id = hitat(w, x, y); if (state || !needs || run || (id != 1 && id != 2)) return; if (id == 2 && agent_input && !agent_full) { toast("This needs a person", "An agent tried to change the drive"); return; } keep = id == 2; load_(); } static void fx_drag(Win *w, int x, int y) { (void)w; (void)x; (void)y; }
static void fx_key(Win *w, int k) {                                           /* Tandem tells what was typed, not which key: found again on a US keyboard */
    (void)w; if (state != 1) return; static const char a[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ", b[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 "; int c = 0, sh = 0, ct = (k & K_CTRL) != 0; if (ct) k &= ~K_CTRL;
    static const struct { int k, s; } n[] = {{K_UP, 103}, {K_DOWN, 108}, {K_LEFT, 105}, {K_RIGHT, 106}, {K_DEL, 111}}; for (int i = 0; i < 5; i++) if (n[i].k == k) c = n[i].s; if (k >= K_F1 && k < K_F1 + 12) c = k - K_F1 < 10 ? 59 + k - K_F1 : 87 + k - K_F1 - 10;
    for (int i = 1; i < 58 && !c && k > 0 && k < 127; i++) if (a[i] == k) c = i; for (int i = 1; i < 58 && !c && k > 0 && k < 127; i++) if (b[i] == k) { c = i; sh = 1; } if (!c) return;
    int l[3], z = 0; if (ct) l[z++] = 29; if (sh) l[z++] = 42; l[z++] = c; for (int i = 0; i < z; i++) { vm_event(m, 0, 1, l[i], 1); vm_event(m, 0, 0, 0, 0); } while (z--) { vm_event(m, 0, 1, l[z], 0); vm_event(m, 0, 0, 0, 0); }
}
static void fx_close(Win *w) { (void)w; if (state == 1) { m->stop = 1; state = 2; stopped = plat_ns(); net_guest(0, 0); u64 t = plat_ns(); while (m->running && plat_ns() - t < 500000000) __asm__ volatile("pause"); if (!m->running) end(); } waits = 0; }
int fox_gaming(void) { Win *w = win_focused(); return state == 1 && w && !scmp(apps[w->app].key, "firefox"); }
void fox_register(void) { static const App a = {"firefox", "Firefox", 0xE66000, 900, 600, fx_open, fx_draw, fx_click, fx_drag, fx_key, fx_close, 0, 0}; if (!vmx_can() && napps < APP_FOREIGN) apps[napps++] = a; }
#else
int fox_running(void) { return 0; } int fox_in(const u8 *f, int n) { (void)f; (void)n; return 0; } int fox_out(u8 *f, int n) { (void)f; (void)n; return 0; } int fox_gaming(void) { return 0; } void fox_register(void) {}
#endif
