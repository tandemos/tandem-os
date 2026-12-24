#!/usr/bin/env python3
"""Check that Linux, Windows and Mac programs run inside a booted Tandem (start one with ./run.sh first)."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
shots = sys.argv[1] if len(sys.argv) > 1 else "."
c = agentctl.command
bad = 0
def check(n, ok, *i):
    global bad
    bad += not ok
    print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def wins(): return c("windows")["result"]
def wait(title, t=6):
    end = time.time() + t
    while time.time() < end:
        for w in wins():
            if title in w["title"]: return w
        time.sleep(0.2)
def ex(s): return c("exec " + s, 30).get("result", "")
if not pt.wait_ready(): sys.exit("Tandem did not start")
try: q = pt.Qmp() if hasattr(pt, "Qmp") else pt.QMP()
except Exception as e: sys.exit(f"no QMP: {e}")
st = c("state")["result"]; W, H = st["screen"]
if "--agent-mouse" in sys.argv:           # machines whose firmware has no pointer QEMU can move
    class AM:
        p = (0, 0); d = None
        def abs(self, x, y, W, H):
            self.p = (x, y)
        def btn(self, down):
            if down: self.d = self.p
            elif self.d == self.p: c("click %d %d" % self.p)
            else: c("drag %d %d %d %d" % (*self.d, *self.p))
    q = AM()
def click(x, y):
    q.abs(x, y, W, H); time.sleep(0.12); q.btn(True); time.sleep(0.12); q.btn(False); time.sleep(0.25)
for f, n in (("hello-linux", "Linux"), ("hello.exe", "Windows"), ("hello-mac", "macOS")):
    r = ex(f"run {f}")
    check(f"{f} runs", f"real {n} program" in r and "[669 1229 1754 2262]" in r and "Nice to meet you" in r, r)
print(r)
for w in wins(): c(f"close {w['id']}")
def geo(w): return (w.get("x"), w.get("y")) if "x" in w else tuple(w["rect"][:2])
c("open paint"); w = wait("Tandem Paint"); check("Paint.exe opens a window", bool(w), wins())
if w:
    x, y = geo(w); x += 1; y += 31
    click(x + 50, y + 45)
    q.abs(x + 60, y + 150, W, H); time.sleep(.1); q.btn(True)
    for i in range(20): q.abs(x + 60 + i * 10, y + 150 + (i % 5) * 20, W, H); time.sleep(.03)
    q.btn(False); time.sleep(.2)
    click(x + 230, y + 30)
    q.abs(x + 330, y + 130, W, H); time.sleep(.1); q.btn(True); time.sleep(.1); q.abs(x + 480, y + 260, W, H); time.sleep(.15); q.btn(False)
    click(x + 500, y + 52); c("type !"); time.sleep(.6)
    check("Paint reacts to typing", bool(wait("my drawing!")), wins())
c("open bubbles"); w = wait("Bubbles"); check("Bubbles.app opens a window", bool(w), wins())
if w:
    c(f"move {w['id']} 620 300"); time.sleep(.3)
    click(620 + 200, 300 + 130); click(620 + 260, 300 + 180)
    check("Bubbles reacts to clicks", bool(wait("Bubbles - 10")), wins())
agentctl.screenshot(shots + "/gui.png")
c("open life"); w = wait("Terminal"); time.sleep(1.5)
check("life runs in a Terminal", "generation" in str(c(f"read {w['id']}")), c(f"read {w['id']}"))
agentctl.screenshot(shots + "/life.png")
c("key q") if False else c("type q"); time.sleep(.5)
def until(text, t=20):
    end = time.time() + t
    while time.time() < end and text not in str(c(f"read {w['id']}")): time.sleep(.3)
until("clawd@tandem"); c("type run hello.exe\\n"); until("your name?"); c("type Clawd\\n"); until("Nice to meet you, Clawd")
check("typing reaches a program", "Nice to meet you, Clawd" in str(c(f"read {w['id']}")), c(f"read {w['id']}"))
agentctl.screenshot(shots + "/term.png")
for w in wins(): c(f"close {w['id']}")
def colours(p):                              # how many different colours a picture has in the middle of the screen
    d = open(p, "rb").read()
    if d[:4] == b"\x89PNG":
        import subprocess, tempfile
        t = tempfile.mktemp(".bmp"); subprocess.run(["sips", "-s", "format", "bmp", p, "--out", t], capture_output=True); d = open(t, "rb").read()
    return len(set(d[i:i + 3] for i in range(len(d) // 3, len(d) * 2 // 3, 999)))
for app, title in (("vulkan", "Clawd in Vulkan"), ("metal", "Clawd in Metal")):      # the 3D engine: shaders, on the real machine's cores
    c("open " + app); w = wait(title, 15); check(f"{title} opens a window", bool(w), wins())
    if w:
        time.sleep(4); a = shots + f"/{app}.png"; agentctl.screenshot(a); time.sleep(1); b = shots + f"/{app}2.png"; agentctl.screenshot(b)
        check(f"{title} draws and moves", open(a, "rb").read() != open(b, "rb").read() and colours(a) > 25, colours(a)); c(f"close {w['id']}"); time.sleep(.5)
time.sleep(1)
check("programs close with their windows", not wins() and "Paint.exe" not in ex("ps"), wins(), ex("ps"))
sys.exit(1 if bad else 0)
