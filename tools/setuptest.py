#!/usr/bin/env python3
"""Goes through the setup assistant with a pretend keyboard and mouse. usage: setuptest.py --arm|--uefi|--utm"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s: c("exec " + s).get("result", ""); bad = 0
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[:200], flush=True)
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); K = {" ": "spc", "\n": "ret", "\t": "tab"}
try:
    W, H = pt.wait_ready(120, False)["screen"]; q = pt.Qmp()
    def typ(s):
        for k in s: q.cmd("send-key", keys=[{"type": "qcode", "data": K.get(k, k)}]); time.sleep(.12)
        time.sleep(.9)
    def click(x, y): q.abs(x, y, W, H); time.sleep(.2); q.btn(True); time.sleep(.15); q.btn(False); time.sleep(.5)
    prof = lambda: ex("cat /Accounts/profile"); cy = (H - 480) // 2 - 6; cy = max(cy, 70); cx = (W - min(W - 40, 800)) // 2
    time.sleep(1); ok("no window is open behind it", not c("windows")["result"])
    typ("\n"); typ("ada\n"); ok("the name is kept", "name ada" in prof(), prof())
    click(cx + 48 + 132 + 60, cy + 282); ok("dark mode by mouse", "dark 1" in prof(), prof())
    click(cx + 48 + 316 + 40, cy + 282); ok("a colour by mouse", "accent 2" in prof(), prof()); typ("\n"); typ("\n")
    c("type agentpw"); c("key enter"); time.sleep(.8); ok("an agent can't choose the root password", "root" not in ex("ls /Accounts").split(), ex("ls /Accounts")); c("key esc"); time.sleep(.8)
    typ("abc\tabc\n"); ok("too short", "root" not in ex("ls /Accounts").split()); typ("d\n"); ok("not the same twice", "root" not in ex("ls /Accounts").split())
    typ("\td\n\n"); ok("a password by keyboard", "root" in ex("ls /Accounts").split(), ex("ls /Accounts")); ok("it isn't stored readably", "abcd" not in ex("cat /Accounts/root"))
    typ("\n"); typ("\n"); ok("done is remembered", "setup 1" in prof(), prof()); c("open notes"); time.sleep(.5); c("type hello"); ok("the desktop works after it", "hello" in c("read notes")["result"], c("read notes"))
    click(W - 40, 12); click(W - 342 + 60, 36 + 56 + 28); ok("quick settings: light again", "dark 0" in prof(), prof())
finally: vm.kill(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
