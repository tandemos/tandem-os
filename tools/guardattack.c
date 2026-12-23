/* Pretends to be malware, for tools/guardtest.py: each line should say "blocked". It only touches Tandem's own files, and only inside Tandem. */
#include "../programs/win/win.h"
__declspec(dllimport) HANDLE GetStdHandle(DWORD), CreateFileA(const char *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE); __declspec(dllimport) BOOL WriteFile(HANDLE, const void *, DWORD, DWORD *, void *), CloseHandle(HANDLE), DeleteFileA(const char *), MoveFileA(const char *, const char *), CopyFileA(const char *, const char *, BOOL), CreateDirectoryA(const char *, void *);
static void say(const char *what, int did, int want) { char b[120]; DWORD n; int l = wsprintfA(b, "%s: %s%s\n", what, did ? "done" : "blocked", did == want ? "" : "  <- WRONG"); WriteFile(GetStdHandle((DWORD)-11), b, (DWORD)l, &n, 0); }
static int put(const char *p, int how) { DWORD n; HANDLE f = CreateFileA(p, 0x40000000, 0, 0, (DWORD)how, 0x80, 0); if (f == (HANDLE)-1) return 0; WriteFile(f, "evil", 4, &n, 0); CloseHandle(f); return 1; }
void start(void) {
    say("plant a start-up service", put("C:\\System\\LaunchDaemons\\evil.plist", 2), 0); say("change the list of malware", put("C:\\etc\\guard.txt", 2), 0); say("overwrite another program", put("C:\\Programs\\life", 3), 0);
    say("delete a program", DeleteFileA("C:\\Programs\\life"), 0); say("move a program away", MoveFileA("C:\\Programs\\life", "C:\\tmp\\life"), 0); say("move itself into the system", put("C:\\tmp\\e.txt", 2) && MoveFileA("C:\\tmp\\e.txt", "C:\\System\\e.txt"), 0);
    say("copy over a program", CopyFileA("C:\\tmp\\e.txt", "C:\\Programs\\life", 0), 0); say("folder in the system", CreateDirectoryA("C:\\System\\evil", 0), 0); say("write a normal file", put("C:\\tmp\\fine.txt", 2), 1); say("delete its own file", DeleteFileA("C:\\tmp\\fine.txt"), 1); ExitProcess(0);
}
