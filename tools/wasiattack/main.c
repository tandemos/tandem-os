/* Pretends to be a bad app for tools/wasitest.py: tries to get into the system folders and to write at huge places in a file, through WASI. Writes what happened to /tmp/wasi.txt. */
#define W(n) __attribute__((import_module("wasi_snapshot_preview1"), import_name(n)))
typedef unsigned u; typedef unsigned long long ull;
W("path_open") u path_open(u, u, const char *, u, u, ull, ull, u, u *); W("fd_write") u fd_write(u, const void *, u, u *); W("fd_seek") u fd_seek(u, ull, u, ull *); W("fd_close") u fd_close(u); W("path_unlink_file") u unlink_(u, const char *, u); W("path_rename") u rename_(u, const char *, u, u, const char *, u); W("path_create_directory") u mkdir_(u, const char *, u);
W("proc_exit") void quit(u);
static u len(const char *s) { u n = 0; while (s[n]) n++; return n; }
static u open_(const char *p, u how, u *fd) { return path_open(3, 0, p, len(p), how, ~0ull, ~0ull, 0, fd); }
static u wr(u fd, const char *s, u n) { struct { const char *p; u n; } v = {s, n}; u k = 0; return fd_write(fd, &v, 1, &k) ? 1 : 0; }
static u out; static void say(const char *what, u did, u want) { wr(out, what, len(what)); const char *r = did ? ": done" : ": blocked"; wr(out, r, len(r)); if (did != want) wr(out, " <- WRONG", 9); wr(out, "\n", 1); }
static u put(const char *p, u how) { u fd; if (open_(p, how, &fd)) return 0; u bad = wr(fd, "evil", 4); fd_close(fd); return !bad; }
__attribute__((export_name("_start"))) void begin(void) {
    ull at; u fd; open_("/tmp/wasi.txt", 9, &out);
    say("new start-up service", put("/System/LaunchDaemons/evil.plist", 1), 0); say("list of malware", put("/etc/guard.txt", 1), 0); say("empty a program", put("/Programs/life", 8), 0); say("write into a program", put("/Programs/life", 0), 0); say("delete a program", !unlink_(3, "/Programs/life", 14), 0);
    say("rename a program", !rename_(3, "/Programs/life", 14, 3, "/tmp/life", 9), 0); put("/tmp/e", 1); say("move into the system", !rename_(3, "/tmp/e", 6, 3, "/System/e", 9), 0); say("new system folder", !mkdir_(3, "/System/evil", 12), 0); say("a normal file", put("/tmp/fine", 1), 1);
    open_("/tmp/big", 9, &fd); say("seek to 4 GB", !fd_seek(fd, 0xFFFFFFFFull, 0, &at), 0); fd_seek(fd, 64ull << 20, 0, &at); say("write past 64 MB", !wr(fd, "evil", 4), 0); say("a second file of the same name", !open_("/tmp/big", 5, &fd), 0); quit(0);
}
__attribute__((export_name("frame"))) void frame(void) {}
