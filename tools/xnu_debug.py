#!/usr/bin/env python3
"""xnu_debug.py - boot XNU through CCL in QEMU (UEFI, headless) and report what happened.

Restarts QEMU via run.sh --uefi --headless, picks menu entry 2 over serial, captures the
serial console, and if the CPU halts, symbolises the trap frame and stack with atos.
usage: python3 tools/xnu_debug.py [seconds]
"""
import os, re, socket, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KSYM = os.path.join(ROOT, "xnu/build/xnu.obj/RELEASE_X86_64/kernel.unstripped")
WAIT = float(sys.argv[1]) if len(sys.argv) > 1 else 90


def clean(b):
    return re.sub(r"\x1b\[[0-9;?]*[A-Za-z]|.\x08", "", b.decode("latin-1"))


class Mon:
    def __init__(self):
        self.s = socket.create_connection(("127.0.0.1", 4556)); self.s.settimeout(0.3); self.q("")

    def q(self, c):
        self.s.sendall((c + "\n").encode()); time.sleep(0.4); o = b""
        try:
            while True:
                d = self.s.recv(65536)
                if not d: break
                o += d
        except socket.timeout:
            pass
        return clean(o)

    def regs(self):
        t = self.q("info registers")
        r = {k: int(v, 16) for k, v in re.findall(r"\b(R[A-Z0-9]{1,2}|CR2)\s*=\s*([0-9a-f]+)", t)}
        r["HLT"] = "HLT=1" in t
        return r

    def qwords(self, addr, n):
        t = self.q("x /%dgx 0x%x" % (n, addr))
        return [int(x, 16) for x in re.findall(r"0x([0-9a-f]{16})", t.split("\n", 1)[-1])]


def sym(addrs):
    out = subprocess.run(["atos", "-o", KSYM, "-arch", "x86_64"] + [hex(a) for a in addrs], capture_output=True, text=True).stdout
    return out.splitlines()


subprocess.run("pkill -f 'qemu-system-.*build/tandem.iso'", shell=True)
time.sleep(1)
QLOG = os.path.join(ROOT, "build/qemu-reset.log")
if os.path.exists(QLOG): os.remove(QLOG)
env = dict(os.environ, QEMU_EXTRA="-no-reboot -d int,cpu_reset,guest_errors -D " + QLOG)
qemu = subprocess.Popen([os.path.join(ROOT, "run.sh"), "--uefi", "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
time.sleep(1.2)
s = socket.create_connection(("127.0.0.1", 4555)); s.settimeout(0.5)
buf, sent, t0 = b"", False, time.time()
mon = None
while time.time() - t0 < WAIT:
    try:
        c = s.recv(65536)
        if c: buf += c
    except socket.timeout:
        pass
    if not sent and b"menu: 1 Tandem" in buf:
        time.sleep(0.4); s.sendall(b"2"); sent = True
    if qemu.poll() is not None:
        break
    if sent and b"jumping to XNU" in buf and time.time() - t0 > 15:
        mon = mon or Mon()
        r = mon.regs()
        if r.get("HLT") and r.get("RFL", 0) & 0x200 == 0:
            time.sleep(2)
            r2 = mon.regs()
            if r2.get("RIP") == r.get("RIP"):
                break
log = clean(buf)
open(os.path.join(ROOT, "build/xnu-serial.log"), "w").write(log)
lines = [l for l in log.splitlines() if l.strip()]
i = max([k for k, l in enumerate(lines) if "jumping to XNU" in l] or [0])
print("---- serial after handoff (%d lines, full log in build/xnu-serial.log) ----" % (len(lines) - i))
print("\n".join(lines[i:][-70:]))
if qemu.poll() is not None:
    print("---- QEMU exited (triple fault / reset). Last CPU state before reset:")
    t = open(QLOG).read() if os.path.exists(QLOG) else ""
    blocks = t.split("CPU Reset")
    last = blocks[-1] if len(blocks) > 1 else t
    print("\n".join(last.splitlines()[:22]))
    rip = re.findall(r"RIP=([0-9a-f]{16})", last)
    if rip:
        a = int(rip[0], 16)
        print("  RIP", hex(a), sym([a])[0] if a >> 40 == 0xffffff else "")
    sys.exit(0)
mon = mon or Mon()
r = mon.regs()
print("---- cpu: RIP=%x RSP=%x CR2=%x halted=%s" % (r.get("RIP", 0), r.get("RSP", 0), r.get("CR2", 0), r.get("HLT")))
if r.get("RIP", 0) >> 40 == 0xffffff:
    addrs = [r["RIP"]]
    st = mon.qwords(r["RSP"], 8)
    frame_rip = [a for a in st if a >> 40 == 0xffffff][:1]
    rbp = r.get("RBP", 0)
    for _ in range(16):
        if rbp >> 40 != 0xffffff: break
        w = mon.qwords(rbp, 2)
        if len(w) < 2 or not w[1]: break
        addrs.append(w[1]); rbp = w[0]
    for a, l in zip(addrs + frame_rip, sym(addrs + frame_rip)):
        print("  %x  %s" % (a, l))
