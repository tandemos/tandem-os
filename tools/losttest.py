#!/usr/bin/env python3
"""A drive with the bootloader but without Tandem: Clawd is confused. usage: losttest.py --arm|--uefi [picture folder]"""
import os, socket, subprocess, sys, tempfile, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl
mode = sys.argv[1]; P = sys.argv[2] if len(sys.argv) > 2 else None; D = tempfile.mkdtemp(dir="build"); bad = 0; buf = b""; s = None
f = "BOOTAA64" if mode == "--arm" else "BOOTX64"; subprocess.run([sys.executable, "tools/mkfat.py", D + "/disk.img", f"EFI/BOOT/{f}.EFI=build/ccl/{f}.EFI"], check=True, stdout=subprocess.DEVNULL)
def ok(n, v, more=b""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def rd(want, t=30, frm=0):
    global buf; e = time.time() + t
    while time.time() < e:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        if buf.find(want, frm) >= 0: return True
    return False
def pic(n):
    if P: agentctl.screenshot(f"{P}/{n}.png")
vm = subprocess.Popen(["./run.sh", mode, "--headless", "--installed"], env=dict(os.environ, TANDEM_DISK=D + "/disk.img"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    while not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), 2)
        except OSError: time.sleep(.2)
    s.settimeout(.3); ok("Clawd is alone and confused", rd(b"alone and confused", 90), buf)
    for i in range(4): time.sleep(2.6); pic(f"lost{i}")
    at = len(buf); s.sendall(b"m"); time.sleep(1); pic("lost-menu"); s.sendall(b"?"); ok("the menu works, and he can be visited", rd(b"visiting Clawd", 15, at), buf[at:]); time.sleep(1.5); pic("visit")
    s.sendall(b"x"); time.sleep(.6); at = len(buf); s.sendall(b"1"); ok("starting Tandem there finds him again", rd(b"alone and confused", 15, at), buf[at:]); s.sendall(b"r"); ok("R restarts", rd(b"CCL bootloader", 60, at), buf[at:])
finally: vm.kill(); vm.wait(); subprocess.run(["rm", "-r", D])
print("failed:", bad); sys.exit(bad > 0)
