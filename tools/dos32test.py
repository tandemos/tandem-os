#!/usr/bin/env python3
"""DOS programs on the old 32-bit Tandem, on a BIOS PC. usage: dos32test.py [folder for pictures]"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s, t=60: c("exec " + s, t).get("result", ""); bad = 0; P = sys.argv[1] if len(sys.argv) > 1 else None
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
vm = subprocess.Popen(["./run.sh", "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); r = ex("uname -a"); ok("it is the 32-bit one", "i386" in r or "i686" in r or "x86" in r, r)
    r = ex("dos -t /Programs/test16.com"); ok("16 bits", r.count(" ok") == 11 and "FAILED" not in r, r); r = ex("dos -t /Programs/test32.com"); ok("32 bits", "right" in r, r)
    ex("dos /Programs/FLPYBIRD.COM"); time.sleep(5); w = c("windows")["result"]; ok("Floppy Bird opens", any("FLPY" in q["title"].upper() for q in w), w)
    if P: agentctl.screenshot(f"{P}/dos32.png")
    ok("Tandem is fine", c("ping")["ok"])
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
