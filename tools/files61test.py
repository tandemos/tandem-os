#!/usr/bin/env python3
"""Java, Mac disk images and the Arcade in a booted Tandem. usage: files61test.py --arm|--uefi [folder for pictures] [--extra: the build has test-hfs.dmg, test-apfs.dmg, System3.dsk and a Mac ROM]"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s, t=30: c("exec " + s, t).get("result", ""); bad = 0; P = next((a for a in sys.argv[2:] if a[0] != "-"), None); extra = "--extra" in sys.argv; slow = sys.argv[1] != "--arm"
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-500:], flush=True)
def shot(n): P and agentctl.screenshot(f"{P}/{n}.png")
def shut(): [c(f"close {w['id']}") for w in c("windows")["result"]]
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); ex("setup skip"); time.sleep(1); shut()
    c("open arcade"); time.sleep(1); shot("arcade"); shut()
    ex("open /Programs/clawd-catch.nes"); time.sleep(3); c("key left"); time.sleep(.5); shot("nes"); w = c("windows")["result"]; ok("a NES game opens", any("clawd-catch" in q["title"] for q in w), w); shut()
    ex("open /Programs/clawd-spin.sfc"); time.sleep(3); shot("snes"); w = c("windows")["result"]; ok("a SNES game opens", any("clawd-spin" in q["title"] for q in w), w); shut()
    if extra:
        for f, v in (("test-hfs.dmg", "Test HFS+"), ("test-apfs.dmg", "Test APFS")):
            ex("open /Programs/" + f); time.sleep(1); r = ex("ls /Volumes"); ok(f + " opens", v in r, r); r = ex(f"cat /Volumes/{v.replace(' ', '?')}/Docs/LINUX.md") or ""
            shot(f); r = ex("eject " + v); ok("and is ejected", "ejected" in r and v not in ex("ls /Volumes"), r); shut()
        ex("open /Programs/System3.dsk"); time.sleep(20 if slow else 9); shot("mac"); ok("an old Macintosh starts", any("System3" in q["title"] for q in c("windows")["result"])); shut()
    t = time.time(); r = ex("java -jar /Programs/clawd.jar hi there", 230); ok(f"a .jar runs ({time.time() - t:.0f} s)", "ALL GOOD: Java 21" in r and "You said: hi there" in r, r); print(r)
    if not slow: ex("open /Programs/clawd.jar"); time.sleep(16); shot("java"); w = c("windows")["result"]; q = c(f"read {w[0]['id']}")["result"]; ok("and in a window", "ALL GOOD" in q, q)
    ok("Tandem is fine", c("ping")["ok"] and "isn't running" in ex("linux status"), ex("linux status"))
finally: vm.kill(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
