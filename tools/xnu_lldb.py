#!/usr/bin/env python3
"""xnu_lldb.py - boot XNU through CCL in QEMU and stop in lldb at a kernel function.

usage: python3 tools/xnu_lldb.py SYMBOL [extra lldb commands...]
e.g.   python3 tools/xnu_lldb.py panic "frame variable"
Starts QEMU (UEFI, headless, gdbstub on :1234), picks CCL entry 2 over serial, waits for
the handoff, then attaches lldb with XNU's symbols, sets a hardware breakpoint and prints
a backtrace when it hits.
"""
import os, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KSYM = os.path.join(ROOT, "xnu/build/xnu.obj/RELEASE_X86_64/kernel.unstripped")
sym = sys.argv[1] if len(sys.argv) > 1 else "panic"
extra = sys.argv[2:]

addr = None
for line in subprocess.run(["nm", KSYM], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3 and p[2] in ("_" + sym, sym):
        addr = p[0]; break
if not addr:
    raise SystemExit(f"symbol {sym} not found")

subprocess.run("pkill -f 'qemu-system-.*build/tandem.iso'", shell=True)
time.sleep(1)
qemu = subprocess.Popen([os.path.join(ROOT, "run.sh"), "--uefi", "--headless"], env=dict(os.environ, QEMU_EXTRA="-s"),
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
time.sleep(1.2)
s = socket.create_connection(("127.0.0.1", 4555)); s.settimeout(0.3)
buf, sent, t0 = b"", False, time.time()
while time.time() - t0 < 90:
    try:
        c = s.recv(65536)
        if c: buf += c
    except socket.timeout:
        pass
    if not sent and b"menu: 1 Tandem" in buf:
        time.sleep(0.4); s.sendall(b"2"); sent = True
    if b"jumping to XNU" in buf:
        break
else:
    raise SystemExit("never saw the XNU handoff")
print(f"handoff seen; attaching lldb, hardware breakpoint on {sym} @ 0x{addr}", flush=True)
cmds = ["target create " + KSYM, "gdb-remote 1234", f"breakpoint set -a 0x{addr} -H", "continue", "bt 30"] + extra + ["process kill"]
args = ["lldb", "-b"]
for c in cmds:
    args += ["-o", c]
out = subprocess.run(args, capture_output=True, text=True, timeout=300).stdout
s.close()
keep = out[out.find("(lldb) continue"):] if "(lldb) continue" in out else out
print("\n".join(l for l in keep.splitlines() if l.strip()))
qemu.wait(timeout=10) if qemu.poll() is None else None
