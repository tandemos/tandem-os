#!/usr/bin/env python3
"""Checks that Tandem survives firmware crashes. Needs a build made with TANDEM_DEFS=-DTEST_FAULT=<bits> (see plat_efi.c).
usage: steptest.py OUTDIR --usb|--uefi BITS"""
import os, re, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl
out, mode, bits = os.path.abspath(sys.argv[1]), sys.argv[2], int(sys.argv[3]); bad = 0
os.makedirs(out, exist_ok=True); os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
N = ["startup drive", "firmware mice", "USB device", "apps and programs", "looking for USB devices", "network card", "waiting", "keyboard"]
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
vm = subprocess.Popen(["./run.sh", mode, "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    s = None
    while not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL)); s.settimeout(1)
        except OSError: time.sleep(.2)
    buf, e, shot = b"", time.time() + 150, 0
    while time.time() < e and b'"ready"' not in buf and b"PANIC" not in buf:
        try: buf += s.recv(9999)
        except socket.timeout: pass
        if not shot and b"files:" in buf or not shot and b"apps:" in buf or not shot and b"skipped: apps" in buf: time.sleep(4); agentctl.screenshot(out + "/report.png"); shot = 1
    t0 = time.time()
    while time.time() - t0 < 8:
        try: buf += s.recv(9999)
        except socket.timeout: pass
    t = buf.decode("latin-1"); open(out + "/serial.txt", "w").write(t); check("reaches the desktop", '"ready"' in t, t[-600:])
    for i, n in enumerate(N[:8]):
        if bits >> i & 1: m = re.search("skipped: " + n + ".*", t); check("skips: " + n, m); print("    ", m and m[0].strip())
    s.close(); agentctl.screenshot(out + "/desktop.png")
    if not bits & 128:
        r = agentctl.command("exec hardware")["result"]; check("still answers, and lists what it skipped", "Skipped because" in r, r[-300:])
finally: vm.kill(); vm.wait()
sys.exit(bad > 0)
