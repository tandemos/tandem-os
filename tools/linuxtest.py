#!/usr/bin/env python3
"""Starts Linux from CCL's menu and types a command there. usage: linuxtest.py --arm|--uefi [picture.png]   (build with TANDEM_LINUX=1)"""
import os, re, socket, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); buf = b""; s = None; end = time.time() + 105; step = 0; ok = 0
try:
    while time.time() < end and not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), timeout=2)
        except OSError: time.sleep(.2)
    s.settimeout(.5)
    while time.time() < end:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        if step == 0 and b"[ccl] menu:" in buf and b"default 1" in buf:
            m = re.search(rb"(\d) Linux", buf); print("menu:", buf[buf.index(b"[ccl] menu:"):].split(b"\n")[0].decode()[:200])
            if not m: break
            if len(sys.argv) > 2: s.sendall(b"\x1b[B"); time.sleep(.5); agentctl.screenshot(sys.argv[2])
            s.sendall(m[1]); step = 1; t0 = time.time()
        if step == 1 and b"LINUX-IS-UP" in buf: print("up after %.1f s:" % (time.time() - t0), re.search(rb"LINUX-IS-UP [^\r\n]*", buf)[0].decode()); time.sleep(1); s.sendall(b"echo sum $((6*7)) && uname -a\n"); step = 2
        if step == 2 and b"sum 42" in buf and buf.count(b"SMP") > 1: print(re.findall(rb"\nLinux \S+ [^\r\n]*", buf)[-1].decode().strip()); time.sleep(1); len(sys.argv) > 3 and agentctl.screenshot(sys.argv[3]); ok = 1; break
finally: vm.kill(); vm.wait()
print("PASS Linux starts from CCL" if ok else "FAIL " + buf.decode("latin-1")[-1500:]); sys.exit(not ok)
