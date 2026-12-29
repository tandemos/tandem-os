#!/usr/bin/env python3
"""DOS programs in a booted Tandem. usage: dostest.py --arm|--uefi [folder for pictures]"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s, t=60: c("exec " + s, t).get("result", ""); bad = 0; P = sys.argv[2] if len(sys.argv) > 2 else None; slow = sys.argv[1] != "--arm"
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def shot(n):
    if P: agentctl.screenshot(f"{P}/{n}.png")
def shut(): [c(f"close {w['id']}") for w in c("windows")["result"]]
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); ex("setup skip"); time.sleep(1); shut()
    r = ex("dos -t /Programs/test16.com"); ok("16 bits: files, memory, clock", r.count(" ok") == 11 and "FAILED" not in r, r); r = ex("dos -t /Programs/test32.com"); ok("32 bits, above the first megabyte", "right" in r, r)
    r = ex("dos list"); ok("the games are there", "DOOM" in r and "FLAPPY" in r, r); c("open dos"); time.sleep(1); shot("dos-home"); shut()
    for g, t in (("shell", 2), ("flappy", 2), ("tetris", 3), ("invaders", 2), ("blocks", 3), ("doom", 9)):
        r = ex("dos play " + g, 90); time.sleep(t * (6 if slow else 1)); shot("dos-" + g); w = c("windows")["result"]; ok(g + " opens", len(w) == 1 and w[0]["title"] != "DOS", (r, w))
        if g == "shell":
            for k in "ver": c("key " + k)
            c("key enter"); time.sleep(2); shot("dos-shell2")
        if g == "doom":
            for k in ("enter", "enter", "enter"): c("key " + k); time.sleep(1.5)
            time.sleep(3)
            for k in ("up",) * 12 + ("x",) * 3: c("key " + k); time.sleep(.12)
            shot("doom-play")
        shut()
    r = ex("mem"); ok("Tandem is fine", c("ping")["ok"], r)
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
