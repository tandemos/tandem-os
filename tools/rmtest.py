#!/usr/bin/env python3
"""rm in a booted Tandem. usage: rmtest.py --arm|--uefi|--bios"""
import os, subprocess, sys, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
ex = lambda s, t=30: agentctl.command("exec " + s, t).get("result", ""); bad = 0; m = [] if sys.argv[1] == "--bios" else [sys.argv[1]]
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-300:], flush=True)
ls = lambda p="": ex(("ls /Users/clawd/T" + p)).split()
def fresh():
    ex("rm -rf /Users/clawd/T"); [ex(c) for c in ("mkdir /Users/clawd/T", "mkdir /Users/clawd/T/a", "mkdir /Users/clawd/T/a/b", "touch /Users/clawd/T/a/b/deep.txt", "touch /Users/clawd/T/one.txt", "touch /Users/clawd/T/two.txt", "touch /Users/clawd/T/keep.md")]
vm = subprocess.Popen(["./run.sh", *m, "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); ex("setup skip"); fresh(); r = ls(); ok("test files", len(r) >= 4, r)
    r = ex("rm /Users/clawd/T/a"); ok("a folder needs -r", "is a folder" in r and any("a" == x.strip("/") for x in ls()), r); r = ex("rm /Users/clawd/T/one.txt"); ok("a file", "one.txt" not in " ".join(ls()), r)
    r = ex("rm -rf ~/T/a"); ok("rm -rf", not any("a" == x.strip("/") for x in ls()) and not r.strip(), (r, ls())); fresh(); r = ex("rm /Users/clawd/T/*.txt"); ok("*.txt", "txt" not in " ".join(ls()) and "keep.md" in " ".join(ls()), (r, ls()))
    r = ex("rm /Users/clawd/T/nothing"); ok("says what isn't there", "not found" in r, r); r = ex("rm -f /Users/clawd/T/nothing"); ok("-f is quiet", not r.strip(), r); r = ex("rm -rq x"); ok("strange options", "no such option" in r, r)
    root = ex("ls /"); 
    for c in ("rm -rf /", "rm -rf /*", "rm -rf //", "rm -rf /Users/..", "rm -rf / --no-preserve-root", "rm --no-preserve-root -rf /*"): r = ex(c); ok(c, ex("ls /") == root, (r, ex("ls /")))
    print(r); r = ex("rm -rf /System"); ok("Tandem's own folders", "System" in ex("ls /"), r); r = ex("rm -rf ~"); ok("home itself stays", "where you live" in r and "clawd" in ex("ls /Users"), r); r = ex("rm -rf /Users"); ok("and the folder around it", "clawd" in ex("ls /Users"), r)
    ex("cd /Users/clawd/T"); ex("mkdir in"); ex("cd in"); r = ex("rm -rf /Users/clawd/T"); p = ex("pwd"); ok("deleting the folder you are in", "/T" not in p and p.strip().startswith("/"), p); ex("cd /Users/clawd"); ex("mkdir e"); ex("touch e/f"); r = ex("rmdir e"); ok("rmdir only takes empty ones", "not empty" in r, r); ex("rm e/f"); ex("rmdir e"); ok("and then takes it", "e" not in ex("ls").split(), ex("ls")); ok("Tandem is fine", agentctl.command("ping")["ok"])
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
