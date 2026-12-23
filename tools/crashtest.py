#!/usr/bin/env python3
"""Crashes Tandem on purpose and checks that the panic screen appears, moves, and says where it happened.
usage: crashtest.py OUTDIR --usb|--arm|--bios [mem]     mem: a bad memory access instead of an illegal instruction"""
import os, re, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
out, mode, mem = os.path.abspath(sys.argv[1]), sys.argv[2], "mem" in sys.argv; bad = 0
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
vm = subprocess.Popen(["./run.sh", *([] if mode == "--bios" else [mode]), "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    pt.wait_ready(120); r = agentctl.command("exec crash")["result"]; check("asks first", "crash now" in r, r)
    s = socket.create_connection((agentctl.HOST, agentctl.SERIAL)); s.settimeout(1); s.sendall(b"\x1dexec crash now" + (b" mem" if mem else b"") + b"\r\n")
    buf, e = b"", time.time() + 15
    while time.time() < e and not re.search(rb"PANIC: .*\n", buf):
        try: buf += s.recv(9999)
        except socket.timeout: pass
    m = re.search(r"PANIC: (.*)", buf.decode("latin-1")); check("says what happened", m, buf[-300:]); print("    ", m and m[1].strip())
    if m and mode != "--bios":
        o = int(re.search(r"\+([0-9a-f]+)", m[1])[1], 16); best = ("?", 0)
        for l in open("build/efi/%s.map" % ("aarch64" if mode == "--arm" else "x86_64")):
            k = re.match(r"\s*\d{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})", l)
            if k and best[1] < int(k[2], 16) - 0x140000000 <= o: best = (k[1], int(k[2], 16) - 0x140000000)
        print("     in", best[0])
        check("in the right place", best[0].startswith("run_line"), best)
    agentctl.screenshot(out + "/a.png"); time.sleep(.7); agentctl.screenshot(out + "/b.png")
    a, b = open(out + "/a.png", "rb").read(), open(out + "/b.png", "rb").read(); check("Clawd is crying", a != b and len(a) > 5000)
finally: vm.kill(); vm.wait()
sys.exit(bad > 0)
