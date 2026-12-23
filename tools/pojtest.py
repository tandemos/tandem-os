#!/usr/bin/env python3
"""Checks poj and root. usage: pojtest.py KEYFILE --uefi|--arm   (build first with TANDEM_POJ=http://10.0.2.2:8123/)"""
import http.server, os, shutil, subprocess, sys, tempfile, threading, time
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(R); sys.path.insert(0, "tools")
import agentctl, pointertest as pt
c = agentctl.command; fails = 0
def ok(n, v, more=""):
    global fails; fails += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[:300], flush=True)
D = tempfile.mkdtemp(dir="build"); taps = [f"build/packages/{n}.tap" for n in ("snake", "clawdjump")]
def pack(): subprocess.run(["go", "run", ".", os.path.abspath(sys.argv[1]), D] + [os.path.abspath(t) for t in taps], cwd="tools/poj", check=True, stdout=subprocess.DEVNULL)
class H(http.server.SimpleHTTPRequestHandler):
    def __init__(s, *a, **k): super().__init__(*a, directory=D, **k)
    def log_message(s, *a): pass
h = http.server.ThreadingHTTPServer(("127.0.0.1", 8123), H); threading.Thread(target=h.serve_forever, daemon=True).start(); 
D = os.path.abspath(D); pack()
vm = subprocess.Popen(["./run.sh", sys.argv[2], "--headless"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
ex = lambda s, t=60: c("exec " + s, t).get("result", "")
K = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus", ">": "shift-dot"}
import socket
def typ(s):                                    # the computer's own keyboard, not an agent
    m = socket.create_connection(("127.0.0.1", int(os.environ.get("TANDEM_PORT", 4555)) + 1)); time.sleep(.2)
    for q in s: m.sendall(("sendkey " + K.get(q, q) + "\n").encode()); time.sleep(.15)
    time.sleep(.2); m.close()
try:
    pt.wait_ready(120)
    for i in range(30):
        if "Asking" in ex("nslookup localhost") or "online" in str(c("net")) or ex("poj list").count("snake"): break
        time.sleep(1)
    r = ex("poj list"); ok("the list", "snake" in r and "clawdjump" in r, r)
    r = ex("poj search bugs"); ok("searching", "clawdjump" in r and "snake" not in r, r)
    r = ex("poj install snake"); ok("installing", "Installed" in r and "\x02" not in r, r)
    ok("it is in the dock", "snake" in ex("apps")); ok("it is kept in /Packages", "snake.tap" in ex("ls /Packages"))
    c("open snake"); time.sleep(2); r = ex("poj remove snake"); ok("not removed while open", "Close" in r, r)
    for w in c("windows")["result"]:
        if w["app"] == "snake": c(f"close {w['id']}")
    c("open notes"); r = ex("poj install clawdjump"); ok("a second one", "Installed" in r, r)
    r = ex("poj remove snake"); ok("removing", "removed" in r and "snake" not in ex("apps"), r)
    c("open clawdjump"); time.sleep(1); ok("the other one still opens", any(w["app"] == "clawdjump" for w in c("windows")["result"])); 
    r = ex("poj install snake"); ok("installing again", "Installed" in r and "snake" in ex("apps"), r)
    r = ex("poj install nothing"); ok("an unknown name", "no package" in r, r)
    f = D + "/snake-1.0.tap"; b = bytearray(open(f, "rb").read()); b[-9] ^= 1; open(f, "wb").write(b)
    r = ex("poj install snake"); ok("a changed package is refused", "fingerprint" in r and "Installed" not in r, r)
    pack(); f = D + "/index.txt"; s = open(f).read(); open(f, "w").write(s.replace("|Snake|", "|Snoke|"))
    r = ex("poj install snake"); ok("a changed list is refused", "signed" in r and "Installed" not in r, r)
    # root
    r = ex("rm /etc/hosts"); ok("system folders are closed", "sudo" in r and "hosts" in ex("ls /etc"), r)
    r = ex("sudo rm /etc/hosts"); ok("an agent can't be root", "Only the person" in r and "hosts" in ex("ls /etc"), r)
    r = ex("mkdir /Accounts"); ok("nobody else makes /Accounts", "sudo" in r and "Accounts" not in ex("ls /"), r); r = ex("touch /System/x"); ok("nothing new in them", "sudo" in r, r)
    for w in c("windows")["result"]: c(f"close {w['id']}")
    c("open terminal"); time.sleep(1); typ("root\n"); time.sleep(.5); typ("abcd\n"); time.sleep(1); typ("abcd\n"); time.sleep(2)
    typ("touch /etc/mine\n"); time.sleep(1); ok("root by keyboard", "mine" in ex("ls /etc"), ex("ls /etc"))
    r = ex("rm /etc/mine"); ok("root isn't for agents meanwhile", "mine" in ex("ls /etc"), r)
    c("type rm /etc/mine"); typ("\n"); time.sleep(1); ok("what an agent typed isn't run as root", "mine" in ex("ls /etc"))
    typ("root off\n"); time.sleep(.5); typ("rm /etc/mine\n"); time.sleep(.5); ok("root off", "mine" in ex("ls /etc"))
    typ("sudo rm /etc/mine\n"); time.sleep(.5); typ("abce\n"); time.sleep(3); ok("a wrong password", "mine" in ex("ls /etc"))
    typ("sudo rm /etc/mine\n"); time.sleep(.5); typ("abcd\n"); time.sleep(2); ok("sudo with the right one", "mine" not in ex("ls /etc"))
    ok("the password isn't stored", "abcd" not in ex("cat /Accounts/root")); print(ex("gpu"))
finally: vm.kill(); vm.wait(); shutil.rmtree(D)
print("failed:", fails); sys.exit(fails > 0)
