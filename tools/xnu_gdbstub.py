#!/usr/bin/env python3
"""xnu_gdbstub.py - catch an XNU kernel function in QEMU via the GDB remote protocol (no lldb/gdb).

usage: python3 tools/xnu_gdbstub.py SYMBOL [SYMBOL...]
Boots XNU through CCL (UEFI, headless, gdbstub on :1234), sets hardware breakpoints on the
symbols, and when one hits prints the registers and a symbolised frame-pointer backtrace.
"""
import os, re, socket, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KSYM = os.path.join(ROOT, "xnu/build/xnu.obj/RELEASE_X86_64/kernel.unstripped")
watch = None
if len(sys.argv) > 2 and sys.argv[1] == "--watch":
    watch = int(sys.argv[2], 16); syms = sys.argv[3:] or ["kernel_trap"]
else:
    syms = sys.argv[1:] or ["panic"]

table = {}
for line in subprocess.run(["nm", KSYM], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3:
        table[p[2].lstrip("_")] = int(p[0], 16)
addrs = {s: table[s] for s in syms if s in table}
if not addrs:
    raise SystemExit("none of the symbols were found")


class Gdb:
    def __init__(self, port=1234):
        self.s = socket.create_connection(("127.0.0.1", port))
        self.s.settimeout(None)

    def _recv_packet(self):
        data = b""
        while True:
            c = self.s.recv(1)
            if c == b"$":
                break
        while True:
            c = self.s.recv(1)
            if c == b"#":
                self.s.recv(2)
                break
            data += c
        self.s.sendall(b"+")
        return data.decode("latin-1")

    def cmd(self, body):
        chk = sum(body.encode()) & 0xFF
        self.s.sendall(b"$" + body.encode() + b"#%02x" % chk)
        while True:
            a = self.s.recv(1)
            if a == b"+":
                break
        return self._recv_packet()

    def regs(self):
        h = self.cmd("g")
        names = ["rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "rsp"] + ["r%d" % i for i in range(8, 16)] + ["rip"]
        return {n: struct.unpack("<Q", bytes.fromhex(h[i * 16:(i + 1) * 16]))[0] for i, n in enumerate(names)}

    def mem(self, a, n):
        h = self.cmd("m%x,%x" % (a, n))
        return bytes.fromhex(h) if not h.startswith("E") else b""


def atos(addrs_):
    out = subprocess.run(["atos", "-o", KSYM, "-arch", "x86_64"] + [hex(a) for a in addrs_], capture_output=True, text=True).stdout
    return out.splitlines()


subprocess.run("pkill -f 'qemu-system-.*build/tandem.iso'", shell=True)
time.sleep(1)
subprocess.Popen([os.path.join(ROOT, "run.sh"), "--uefi", "--headless"], env=dict(os.environ, QEMU_EXTRA="-s"),
                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
time.sleep(1.2)
ser = socket.create_connection(("127.0.0.1", 4555)); ser.settimeout(0.3)
buf, sent, t0 = b"", False, time.time()
while time.time() - t0 < 90:
    try:
        c = ser.recv(65536)
        if c: buf += c
    except socket.timeout:
        pass
    if not sent and b"menu: 1 Tandem" in buf:
        time.sleep(0.4); ser.sendall(b"2"); sent = True
    if b"jumping to XNU" in buf:
        break
g = Gdb()
g.cmd("?")
for s, a in addrs.items():
    r = g.cmd("Z1,%x,1" % a)
    print(f"hw breakpoint {s} @ {a:#x}: {r or 'OK'}")
if watch:
    print("write watchpoint @ %#x: %s" % (watch, g.cmd("Z2,%x,4" % watch) or "OK"))
    normal = set()
    for i in range(20000):
        g.s.sendall(b"$c#63")
        while g.s.recv(1) != b"+":
            pass
        stop = g._recv_packet()
        rr = g.regs()
        val = struct.unpack("<I", g.mem(watch, 4) or b"\0\0\0\0")[0]
        if rr["rip"] in normal and (val & 0x80000000):
            continue
        where = atos([rr["rip"]])[0]
        print(f"  hit {i}: rip={rr['rip']:#x} value now {val:#010x}  {where}", flush=True)
        if "vm_page_insert_internal" in where:
            normal.add(rr["rip"])
        if rr["rip"] in addrs.values():
            break
    g.cmd("D"); sys.exit(0)
print("continuing...", flush=True)
g.s.sendall(b"$c#63")
while g.s.recv(1) != b"+":
    pass
stop = g._recv_packet()
r = g.regs()
hit = [s for s, a in addrs.items() if a == r["rip"]]
print(f"stopped ({stop[:3]}) at rip={r['rip']:#x} {hit}")
print("  " + "  ".join(f"{k}={v:#x}" for k, v in r.items() if k in ("rdi", "rsi", "rdx", "rcx", "rsp", "rbp")))
frames = [r["rip"], struct.unpack("<Q", g.mem(r["rsp"], 8) or b"\0" * 8)[0]]
rbp = r["rbp"]
for _ in range(24):
    m = g.mem(rbp, 16)
    if len(m) < 16: break
    nb, ret = struct.unpack("<QQ", m)
    if ret >> 40 != 0xffffff: break
    frames.append(ret); rbp = nb
for a, l in zip(frames, atos(frames)):
    print(f"  {a:#x}  {l}")
if hit == ["kernel_trap"]:
    st = g.mem(r["rdi"], 216)
    if len(st) == 216:
        names = ["rdi","rsi","rdx","r10","r8","r9","cr2","r15","r14","r13","r12","r11","rbp","rbx","rcx","rax"]
        v = dict(zip(names, struct.unpack("<16Q", st[:128])))
        trapno = struct.unpack_from("<H", st, 144)[0]
        err, frip = struct.unpack_from("<QQ", st, 160)
        print(f"  trap {trapno:#x} err {err:#x} at {frip:#x} {atos([frip])[0]}")
        print("  " + "  ".join(f"{k}={x:#x}" for k, x in v.items()))
        for nm in ("r15", "rbx", "r12", "r13", "r14"):
            a = v[nm]
            if a >> 40 == 0xffffff:
                m = g.mem(a, 64)
                print(f"  [{nm} {a:#x}] " + " ".join(m[i:i+8][::-1].hex() for i in range(0, len(m), 8)))
# control registers via the QEMU monitor (VM is stopped at the breakpoint)
mon = socket.create_connection(("127.0.0.1", 4556)); mon.settimeout(0.5)
time.sleep(0.3)
try: mon.recv(65536)
except socket.timeout: pass
mon.sendall(b"info registers\n"); time.sleep(0.8); mo = b""
try:
    while True:
        d = mon.recv(65536)
        if not d: break
        mo += d
except socket.timeout: pass
mt = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]|.\x08", "", mo.decode("latin-1"))
print("  " + " ".join(re.findall(r"CR2=[0-9a-f]+|CR3=[0-9a-f]+", mt)))
# serial output since the handoff
try:
    while True:
        c = ser.recv(65536)
        if not c: break
        buf += c
except socket.timeout:
    pass
tail = re.sub(rb"\x1b\[[0-9;?]*[A-Za-z]", b"", buf).decode("latin-1").splitlines()
print("---- last serial lines ----")
print("\n".join(l for l in tail[-12:] if l.strip()))
g.cmd("D")
