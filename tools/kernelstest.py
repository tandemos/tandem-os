#!/usr/bin/env python3
"""All kernels in one Tandem: TK, Mach/XNU, Linux and TempleOS. usage: kernelstest.py --arm|--uefi [folder for pictures]"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
c = lambda s, t=30: agentctl.command(s, t); ex = lambda s, t=60: c("exec " + s, t).get("result", ""); bad = 0; P = sys.argv[2] if len(sys.argv) > 2 else None
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def shot(n): P and agentctl.screenshot(f"{P}/{n}.png")
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=dict(os.environ, QEMU_MEM=os.environ.get("QEMU_MEM", "3072")))
try:
    ok("starts", pt.wait_ready(150)); ex("setup skip"); time.sleep(1); [c(f"close {w['id']}") for w in c("windows")["result"]]
    r = ex("kernels"); ok("two kernels awake", "2 kernels awake" in r, r)
    t = time.time(); r = ex('holyc "%d\\n",6*7;', 90); ok(f"HolyC from Tandem, waking TempleOS up ({time.time() - t:.1f} s)", r.strip() == "42", r)
    t = time.time(); r = ex('holyc I64 i;for(i=0;i<5;i++)"%d ",i*i;'); ok(f"a loop ({time.time() - t:.1f} s)", "0 1 4 9 16" in r, r)
    r = ex('holyc Prnt("oops");'); ok("a mistake comes back as a message", "Undefined identifier" in r, r); r = ex('holyc "%s\\n","still here";'); ok("and it goes on", "still here" in r, r)
    ex("linux"); end = time.time() + 60
    while time.time() < end and "runs beside" not in ex("linux status"): time.sleep(1)
    r = ex("kernels"); ok("all four kernels awake", "4 kernels awake" in r, r); print(r)
    r = ex("ps"); ok("TempleOS is in the list of processes", "TempleOS" in r, r); r = ex("neofetch"); ok("neofetch knows", "TempleOS" in r, r)
    c("open temple"); time.sleep(3); shot("temple"); w = c("windows")["result"]; ok("its window opens", any("Temple" in q["title"] for q in w), w)
    for k in "\"Hello from Tandem\\n\";": c("key " + k)
    c("key enter"); time.sleep(4); shot("temple2"); ex("linux stop"); ex("temple stop"); r = ex("kernels"); ok("and asleep again", "2 kernels awake" in r, r); ok("Tandem is fine", c("ping")["ok"])
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
