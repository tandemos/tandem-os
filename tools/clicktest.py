#!/usr/bin/env python3
"""Click 40 times in Bubbles (one new bubble per click) and count how many arrive."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
c = agentctl.command; st = pt.wait_ready(); W, H = st["screen"]; q = pt.Qmp()
for w in c("windows")["result"]: c(f"close {w['id']}")
c("open bubbles"); time.sleep(1); w = c("windows")["result"][0]; gap = float(sys.argv[1]) if len(sys.argv) > 1 else 0.12
for i in range(40):
    q.abs(w["x"] + 60 + i * 11, w["y"] + 60 + i * 37 % 250, W, H); time.sleep(gap); q.btn(True); time.sleep(gap); q.btn(False); time.sleep(gap)
time.sleep(1.5); t = c("windows")["result"][0]["title"]; n = int(t.split("- ")[1]) - 8 if "- " in t else 0
print(("PASS" if n == 40 else "FAIL"), n, "of 40 clicks arrived"); sys.exit(n != 40)
