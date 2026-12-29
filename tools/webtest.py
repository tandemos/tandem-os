#!/usr/bin/env python3
"""Pages as they look, in the Web app. usage: webtest.py --arm|--usb folder address...   Pictures of every page go to the folder. Needs the internet."""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
mode, D = sys.argv[1:3]; c = lambda s, t=60: agentctl.command(s, t); ex = lambda s: c("exec " + s).get("result", ""); os.makedirs(D, exist_ok=True); vm = subprocess.Popen(["./run.sh", mode, "--headless"], env=dict(os.environ, QEMU_MEM=os.environ.get("QEMU_MEM", "3072")), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    W, H = pt.wait_ready(150)["screen"]; c("click %d %d" % (W // 2, H // 2 + 80))
    for _ in range(60):
        if "10.0." in ex("ifconfig"): break
        time.sleep(.5)
    for i, u in enumerate(sys.argv[3:]):
        for w in c("windows")["result"]: c(f"close {w['id']}")
        t = time.time(); c("open web " + u); time.sleep(.5); w = [w for w in c("windows")["result"] if w["app"] == "web"][0]; c(f"maximize {w['id']}"); s = ""
        while time.time() - t < 90:
            r = c(f"read {w['id']}").get("result", ""); s = r.splitlines()[2] if r.count("\n") > 2 else ""
            if " KB in " in s or "Couldn't" in s: break
            time.sleep(.5)
        t1 = time.time() - t; time.sleep(12); agentctl.screenshot(f"{D}/web{i}.png"); print("%s: %s | %.1f s | alive %s" % (u, s, t1, c("ping")["ok"]), flush=True)
finally: vm.kill(); vm.wait()
