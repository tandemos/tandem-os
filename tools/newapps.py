#!/usr/bin/env python3
"""Clawdcraft and TandemVR in a booted Tandem. usage: newapps.py --arm|--uefi [folder for pictures]"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s, t=60: c("exec " + s, t).get("result", ""); bad = 0; P = sys.argv[2] if len(sys.argv) > 2 else None
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def shot(n):
    if P: agentctl.screenshot(f"{P}/{n}.png")
def shut(): [c(f"close {w['id']}") for w in c("windows")["result"]]
def keys(s, gap=.12): [(c("key " + k), time.sleep(gap)) for k in s.split()]
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); ex("setup skip"); time.sleep(1); shut()
    c("open craft"); time.sleep(2.5); shot("craft1"); w = c("windows")["result"]; ok("Clawdcraft opens", any("Clawdcraft" in q["title"] for q in w), w); keys("down down down x"); time.sleep(.5); keys("9 c c"); time.sleep(.3); shot("craft-build"); keys("up up up up w w w w w w"); time.sleep(1); shot("craft2"); shut(); time.sleep(.5)
    r = ex("ls /Users/clawd/Documents"); ok("the world is kept", "Clawdcraft.world" in r, r)
    c("open terminal"); time.sleep(.5); c("open dos"); time.sleep(.5); c("open temple"); time.sleep(3); c("open vr"); time.sleep(3); shot("vr1"); keys("right right right right right right right right"); time.sleep(.6); shot("vr2"); keys("f"); time.sleep(.6); shot("vr3"); keys("esc"); time.sleep(.6); shot("vr4"); ok("and back on the desktop", c("ping")["ok"])
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
