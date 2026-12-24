#!/usr/bin/env python3
"""Starts the Linux beside Tandem and works with both. usage: besidetest.py --arm|--uefi [folder for pictures]   (needs tools/linux/get.sh)"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s: c("exec " + s).get("result", ""); bad = 0; slow = sys.argv[1] != "--arm"; P = sys.argv[2] if len(sys.argv) > 2 else None
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def until(f, t):
    e = time.time() + t
    while time.time() < e:
        r = f()
        if r: return r
        time.sleep(.4)
def win(k): return [w for w in c("windows")["result"] if k in w["title"]]
def look(k="Linux"): w = win(k); return c(f"read {w[0]['id']}")["result"] if w else ""
def lin(cmd, want, t=20): c("type " + cmd); c("key enter"); return until(lambda: want in look() and look(), t)
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    pt.wait_ready(110); time.sleep(1); ok("not running at first", "isn't running" in ex("linux status")); t = time.time(); c("open linux"); r = until(lambda: "beside" in ex("linux status"), 200 if slow else 40); ok("Linux starts beside Tandem (%.1f s)" % (time.time() - t), r, look())
    if P: time.sleep(1); agentctl.screenshot(P + "/lin1.png")
    r = lin("uname -a && echo sum $((6*7))", "sum 42"); ok("it answers", r and "riscv64" in r, look())
    ok("all three are there", "Linux" in ex("ps") and "Mach/XNU" in ex("ps") and "TK native" in ex("ps"), ex("ps"))
    lin("i=0; while [ $i -lt 30000 ]; do i=$((i+1)); done; echo busy-$((i/1000))", "~~", 1); t = time.time(); [c("state") for _ in range(10)]; d = (time.time() - t) / 10; ok("Tandem answers while Linux works (%.0f ms)" % (d * 1000), d < (1.5 if slow else .25), d); ok("and Linux finishes", until(lambda: "busy-30" in look().replace("busy-$", ""), 120 if slow else 25), look())
    c("open activity"); time.sleep(1.5)
    if P: agentctl.screenshot(P + "/lin2.png")
    [c(f"close {w['id']}") for w in c("windows")["result"]]; ok("closing the window leaves it running", "runs beside" in ex("linux status")); c("open linux"); time.sleep(1); ok("the same Linux is still there", "sum 42" in look(), look())
    r = lin("echo $((2**10)) > /tmp/a; sha256sum /tmp/a", "/tmp/a\n") or look(); ok("it still answers", "  /tmp/a" in r, r)
    c("type poweroff -f"); c("key enter"); ok("it can switch itself off", until(lambda: "isn't running" in ex("linux status"), 30), look()); ok("Tandem goes on", c("ping")["ok"]); ex("linux"); ok("and it starts again", until(lambda: "runs beside" in ex("linux status"), 200 if slow else 40)); ex("linux stop"); ok("linux stop", "isn't running" in ex("linux status"))
finally: vm.kill(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
