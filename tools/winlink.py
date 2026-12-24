#!/usr/bin/env python3
"""Link clang-made COFF objects into a Windows program without needing any Windows SDK.
   winlink.py out.exe console|windows obj...
Makes one short import record per undefined function, picking the DLL from the lists below."""
import os, re, struct, subprocess, sys, tempfile
USER = """BeginPaint CreateWindowExA CreateWindowExW DefWindowProcA DefWindowProcW DestroyWindow DispatchMessageA DispatchMessageW DrawTextA EndPaint FillRect FrameRect GetClientRect GetDC GetDlgItem GetKeyState GetAsyncKeyState GetMessageA GetMessageW GetSysColorBrush GetWindowTextA GetWindowTextW InvalidateRect KillTimer LoadCursorA LoadIconA MessageBoxA MessageBoxW MoveWindow PeekMessageA PostMessageA PostQuitMessage RegisterClassA RegisterClassExA RegisterClassExW ReleaseCapture ReleaseDC SendMessageA SetCapture SetFocus SetTimer SetWindowTextA ShowWindow TranslateMessage UpdateWindow wsprintfA DialogBoxIndirectParamA EndDialog SetDlgItemTextA GetDlgItemTextA""".split()
GDI = """BitBlt CreateCompatibleBitmap CreateCompatibleDC CreateDIBSection CreateFontA CreatePen CreateSolidBrush DeleteDC DeleteObject Ellipse GetStockObject LineTo MoveToEx Polygon Rectangle RoundRect SelectObject SetBkMode SetBkColor SetPixel SetTextColor StretchDIBits TextOutA""".split()
KERNEL = """ExitProcess GetModuleHandleA GetStdHandle WriteFile WriteConsoleA ReadFile GetTickCount Sleep CreateFileA CloseHandle GetLastError CreateThread WaitForSingleObject InitializeCriticalSection EnterCriticalSection LeaveCriticalSection GetCommandLineA SetConsoleTextAttribute GetProcAddress LoadLibraryA CreateEventA SetEvent RaiseException AddVectoredExceptionHandler QueryPerformanceCounter QueryPerformanceFrequency FindFirstFileA FindNextFileA FindClose VirtualAlloc GetConsoleMode DeleteFileA MoveFileA CopyFileA CreateDirectoryA""".split()
def dll(n): return "vulkan-1.dll" if re.match("vk[A-Z]", n) else "OPENGL32.dll" if re.match("gl[A-Z]|wgl", n) and not n.startswith("glu") else "GLU32.dll" if n.startswith("glu") else "GDI32.dll" if n in ("SwapBuffers", "ChoosePixelFormat", "SetPixelFormat") else "USER32.dll" if n in USER else "GDI32.dll" if n in GDI else "KERNEL32.dll" if n in KERNEL else "msvcrt.dll"
out, sub, objs = sys.argv[1], sys.argv[2], sys.argv[3:]
here = os.path.dirname(os.path.abspath(__file__))
und, defs = set(), set()
def syms(p):
    d = open(p, "rb").read(); so, n = struct.unpack_from("<II", d, 8); st = so + n * 18; i = 0
    while i < n:
        e = d[so + i * 18: so + i * 18 + 18]; v, sec = struct.unpack_from("<Ih", e, 8); cl, aux = e[16], e[17]
        nm = e[:8].rstrip(b"\0") if e[:4] != b"\0\0\0\0" else d[st + struct.unpack_from("<I", e, 4)[0]:].split(b"\0", 1)[0]
        if cl == 2: (und if sec == 0 and v == 0 else defs).add(nm.decode())
        i += 1 + aux
for o in objs: syms(o)
with tempfile.TemporaryDirectory() as t:
    mem = []
    for s in sorted({u[6:] if u.startswith("__imp_") else u for u in und - defs}):
        if s in defs or s in ("__ImageBase",): continue
        body = s.encode() + b"\0" + dll(s).encode() + b"\0"
        mem.append((s, dll(s), struct.pack("<HHHHIIHH", 0, 0xFFFF, 0, 0x8664, 0, len(body), 0, 1 << 2) + body))
    def member(name, data): return ("%-16s%-12s%-6s%-6s%-8s%-10d`\n" % (name + "/", 0, 0, 0, 0, len(data))).encode() + data + (b"\n" if len(data) & 1 else b"")
    names = b"".join(b"__imp_" + s.encode() + b"\0" + s.encode() + b"\0" for s, _, _ in mem)
    at, offs, body = 8 + 60 + 4 + 8 * len(mem) + len(names), [], b""
    at += at & 1
    for s, d, x in mem:
        offs += [at + len(body)] * 2
        body += member(d[:15], x)
    lib = os.path.join(t, "imports.lib")
    open(lib, "wb").write(b"!<arch>\n" + member("", struct.pack(">I%dI" % len(offs), len(offs), *offs) + names) + body)
    r = subprocess.run([os.path.join(here, "lld.sh"), "link", "/nologo", "/out:" + out, "/subsystem:" + sub, "/entry:start", "/nodefaultlib", "/opt:ref", *objs, lib])
sys.exit(r.returncode)
