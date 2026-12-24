#!/usr/bin/env python3
"""Move and click the emulated USB pointers through QEMU, and check Tandem's cursor follows.
   python3 tools/pointertest.py        (needs run.sh --utm / --arm / --usb already at the desktop)"""
import json, os, socket, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl

class Qmp:
    def __init__(self):
        self.f = socket.create_connection((agentctl.HOST, agentctl.PORT + 2), timeout=5).makefile("rwb", 0)
        self.f.readline(); self.cmd("qmp_capabilities")
    def cmd(self, name, **a):
        self.f.write(json.dumps({"execute": name, "arguments": a}).encode() + b"\n")
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def abs(self, x, y, W, H):
        self.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": (v * 32767 + n // 2) // (n - 1)}} for a, v, n in (("x", x, W), ("y", y, H))])
    def rel(self, x, y):
        self.cmd("input-send-event", events=[{"type": "rel", "data": {"axis": a, "value": v}} for a, v in (("x", x), ("y", y))])
    def btn(self, down): self.cmd("input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": down}}])

def pos(): return agentctl.command("state")["result"]["mouse"]
def wait_ready(t=60, skip=True):
    """Listen only: anything sent while the firmware boots would be typed into its boot menu."""
    e = time.time() + t; buf = b""; s = None
    while time.time() < e and not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), timeout=2)
        except OSError: time.sleep(0.2)
    if not s: raise SystemExit("no VM is running")
    s.settimeout(0.5); menus = [(b"[ccl] menu:", b"1"), (b"TandemBoot: choose", b"\x1dboot 1\r\n")]   # once a menu is up, it is safe to answer it
    while time.time() < e:
        if menus and menus[0][0] in buf: time.sleep(0.2); s.sendall(menus.pop(0)[1])
        elif len(menus) > 1 and menus[1][0] in buf: menus.pop(0)
        try:
            d = s.recv(65536)
            if not d: raise SystemExit("the VM stopped")
            buf += d
        except socket.timeout: pass
        if b"Interactive Shell" in buf: break
        if b'"event":"ready"' in buf:
            s.close(); time.sleep(0.3)
            sys.stdout.write("".join(l + "\n" for l in buf.decode("latin-1").splitlines() if "UEFI-hosted" in l or "input:" in l))
            if skip: agentctl.command("setup skip"); time.sleep(0.2)       # nobody is there to answer the setup assistant
            return agentctl.command("state")["result"]
    sys.stdout.write(buf.decode("latin-1")[-2500:])
    raise SystemExit("Tandem never reached the desktop")

if __name__ == "__main__":
    st = wait_ready(); W, H = st["screen"]; bad = 0
    agentctl.command("open terminal"); time.sleep(0.6)                        # something to drag
    q = Qmp()
    def check(name, ok, *info):
        global bad
        bad += not ok; print("ok  " if ok else "FAIL", name, *info)
    for tx, ty in ((200, 150), (W - 150, H - 200), (5, 5)):
        q.abs(tx, ty, W, H); time.sleep(0.25); p = pos()
        check("tablet moves the cursor", abs(p[0] - tx) < 3 and abs(p[1] - ty) < 3, "want", tx, ty, "got", *p)
    if "--no-rel" not in sys.argv:
        q.abs(W // 2, H // 2, W, H); time.sleep(0.25); a = pos()
        for _ in range(10): q.rel(6, 4); time.sleep(0.02)
        time.sleep(0.25); p = pos(); check("mouse moves the cursor", p[0] > a[0] + 20 and p[1] > a[1] + 10, a, "->", p)
    w = [x for x in agentctl.command("windows")["result"] if x["focused"]][0]
    gx, gy = w["x"] + w["w"] // 2, w["y"] + 14
    q.abs(gx, gy, W, H); time.sleep(0.1); q.btn(True); time.sleep(0.1)
    for i in range(1, 9): q.abs(gx - i * 5, gy + i * 4, W, H); time.sleep(0.03)
    q.btn(False); time.sleep(0.25)
    n = [x for x in agentctl.command("windows")["result"] if x["id"] == w["id"]][0]
    check("dragging a title bar moves the window", (n["x"], n["y"]) != (w["x"], w["y"]), (w["x"], w["y"]), "->", (n["x"], n["y"]))
    sys.exit(bad > 0)
