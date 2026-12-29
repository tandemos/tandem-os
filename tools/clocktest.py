#!/usr/bin/env python3
"""A computer whose clock says 1970. usage: clocktest.py --arm|--uefi|--utm online|offline|good   ("online" needs the internet; TANDEM_PORT for several at once)"""
import datetime as dt, os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
mode, how = sys.argv[1:3]; bad = 0; env = dict(os.environ)
if how != "good": env["QEMU_EXTRA"] = "-rtc base=1970-01-01T00:10:00"
if how == "offline": env["TANDEM_L2"] = str(agentctl.PORT + 5)
ex = lambda s, t=30: agentctl.command("exec " + s, t).get("result", "")
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", mode, how + ":", n, "" if v else repr(more)[-400:], flush=True)
def off(r):                                                  # seconds between Tandem's time and ours
    try: return abs((dt.datetime.strptime(r[:19], "%Y-%m-%d %H:%M:%S") - dt.datetime.now(dt.timezone.utc).replace(tzinfo=None)).total_seconds())
    except ValueError: return 1e12
vm = subprocess.Popen(["./run.sh", mode, "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
try:
    ok("starts", pt.wait_ready(150)); end = time.time() + (40 if how == "online" else 0); r = ex("date")
    while time.time() < end and "internet time" not in r: time.sleep(1); r = ex("date")
    print("    " + r.strip().replace("\n", " | "))
    if how == "online":
        ok("gets the time from the internet", "internet time" in r and off(r) < 5, r); time.sleep(5); r = ex("date"); ok("and it keeps running", off(r) < 5, r)
        r = ex("fetch https://example.com", 60); ok("https works", "Example Domain" in r, r)
    elif how == "offline": ok("not 1970, and says it is a guess", "guess" in r and "1970" not in r and off(r) < 40 * 86400, r)
    else: ok("a good clock is left alone", "wrong" not in r and off(r) < 5, r)
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
