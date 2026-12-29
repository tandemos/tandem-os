#!/usr/bin/env python3
"""Destroys a chaos box (tools/chaos.sh) and checks that a fresh one is fine. usage: chaostest.py [picture folder]"""
import os, socket, subprocess, sys, time, hashlib
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
P = sys.argv[1] if len(sys.argv) > 1 else None; bad = 0; C = os.environ.get("CHAOS", "../tandem-chaos"); IMG = C + "/build/tandem-usb.img"; ex = lambda s: agentctl.command("exec " + s, 30).get("result", "")
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def start(): vm = subprocess.Popen(["tools/chaos.sh", "--headless"], env=dict(os.environ, TANDEM_PORT=str(agentctl.PORT)), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); pt.wait_ready(120); return vm
pic = lambda n: P and agentctl.screenshot(f"{P}/{n}.png"); h = lambda: hashlib.sha256(open(IMG, "rb").read()).hexdigest(); was = h(); vm = start()
try:
    ex("setup skip"); agentctl.command("open terminal"); r = ex("rm -rf /"); ok("rm -rf / is real here", "files of the system are gone" in r and "rm: 0 " not in r, r); time.sleep(2.5); pic("dying")
    s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), 5); s.settimeout(1); buf = b""; e = time.time() + 60
    while time.time() < e and b"alone and confused" not in buf:
        try: buf += s.recv(65536)
        except socket.timeout: pass
    ok("it restarts, and Clawd is alone", b"alone and confused" in buf, buf); time.sleep(3.5); pic("alone"); s.close()
finally: vm.kill(); vm.wait()
ok("the real image didn't change", h() == was); vm = start()
try: ok("a new box is whole again", "Users" in ex("ls /") and "Programs" in ex("ls /"), ex("ls /"))
finally: vm.kill(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
