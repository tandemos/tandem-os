#!/usr/bin/env python3
"""Quick check of the desktop, the built-in apps and the two games on a booted Tandem."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
shots = sys.argv[1]; bios = "--bios" in sys.argv; c = agentctl.command; bad = 0
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def wins(): return c("windows")["result"]
pt.wait_ready()
def ex(s): return str(c("exec " + s, 10).get("result", ""))
check("two inits run", "launchd" in ex("ps") and "tinit" in ex("ps"))
for w in wins(): c(f"close {w['id']}")
for a in ("terminal", "files", "notes", "settings", "activity", "agent", "sketch", "about"):
    r = c("open " + a); check("open " + a, r.get("ok"), r)
    for w in wins(): c(f"close {w['id']}")
if bios: check("BIOS says programs need UEFI", "no program" in ex("run x"), ex("run x"))
else:
    names = [a["key"] for a in c("apps")["result"] if any(k in a["key"].lower() or k in a["name"].lower() for k in ("pat", "hollow"))]
    check("the game is installed", len(names) >= 1, names)
    for k in names:
        big = 240 if k == "hollow" else 10      # the real game loads for minutes on an emulated processor
        r = c("open " + k, big); time.sleep(1.5); c("key enter", big); time.sleep(1); c("key right", big); time.sleep(.5)
        check(k + " runs", len(c("windows", big)["result"]) == 1, r)
        c("ping", big); agentctl.screenshot(f"{shots}/{k.split('.')[-1]}.png")
        for w in c("windows", big)["result"]: c(f"close {w['id']}", big)
    r = c("open files /Programs"); time.sleep(.4); agentctl.screenshot(shots + "/files.png"); check("Files shows /Programs", "hello.exe" in str(c(f"read {wins()[0]['id']}")), c(f"read {wins()[0]['id']}"))
check("still alive", c("ping").get("ok"))
sys.exit(bad > 0)
