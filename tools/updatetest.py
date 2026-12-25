#!/usr/bin/env python3
"""Updates a pretend Tandem 0.9 to this version, on an installed disk and on a live stick, from a server that also misbehaves.
usage: updatetest.py OUTDIR --arm|--usb [github] [quick]     quick: leaves out the servers that misbehave      github: update to the real latest release over HTTPS instead
Builds the 0.9 itself, in OUTDIR/src. build/tandem.iso is what it updates to."""
import hashlib, http.server, json, os, re, shutil, subprocess, sys, threading, time
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here)
out, mode, real = os.path.abspath(sys.argv[1]), sys.argv[2], "github" in sys.argv
top = os.path.dirname(here); src = out + "/src"; iso = open(top + "/build/tandem.iso", "rb").read(); mine = open(top + "/VERSION").read().strip()
import agentctl, pointertest as pt
c = agentctl.command; HD = out + "/disk.img"; bad = 0; vm = None; WEB = agentctl.PORT + 8
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def sh(x): return c("exec " + x)["result"]
plan = {"tag": "v" + mine, "body": iso, "digest": None, "cut": 0, "status": 200}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def do_GET(s):
        b = plan["body"]
        if s.path == "/latest":
            d = plan["digest"]; d = "sha256:" + hashlib.sha256(b).hexdigest() if d is None else d
            b = json.dumps({"tag_name": plan["tag"], "assets": [{"name": "SHA256SUMS", "size": 5, "digest": "x", "browser_download_url": "x"}, {"name": "tandem.iso", "size": len(b), "digest": d, "browser_download_url": f"http://10.0.2.2:{WEB}/tandem.iso"}]}).encode(); s.send_response(plan["status"])
        else: s.send_response(200)
        s.send_header("Content-Length", str(len(b))); s.end_headers()
        try: s.wfile.write(b[:len(b) - plan["cut"]] if s.path != "/latest" else b)
        except OSError: pass
def boot(*a, **k):
    global vm
    vm = subprocess.Popen(["./run.sh", mode, "--headless", *a], cwd=src, env=dict(os.environ, TANDEM_DISK=HD, **k), stdout=open(out + "/qemu.log", "a"), stderr=subprocess.STDOUT); ready()
def ready(again=False):
    global q, W, H_; W, H_ = pt.wait_ready(120)["screen"]
    if not again: q = pt.Qmp()                          # after a restart it is still connected
    for _ in range(60):
        if "10.0.2.15" in sh("ifconfig"): break
        time.sleep(.5)
def stop(): vm.kill(); vm.wait(); time.sleep(.5)
def press(x, y): q.abs(x, y, W, H_); time.sleep(.2); q.btn(True); time.sleep(.2); q.btn(False); time.sleep(.5)
def ctl(app, i, fresh=True):
    if fresh:
        for w in c("windows")["result"]: c(f"close {w['id']}")
        c("open " + app); time.sleep(.6)
    read = lambda: {int(m[0]): (int(m[1]) + int(m[3]) // 2, int(m[2]) + int(m[4]) // 2) for m in re.findall(r"control (\d+) at (\d+),(\d+) size (\d+)x(\d+)", c("read " + app)["result"])}
    m = read()
    if i not in m and 105 in m: c("click %d %d" % m[105]); time.sleep(.5); m = read()      # Settings > Updates
    return m[i]
def status(): return sh("update").splitlines()[0]
def wait(*words, t=150):
    e = time.time() + t
    while time.time() < e:
        s = status()
        if any(w in s for w in words): return s
        time.sleep(.5)
    return "timeout: " + s
def settle(): 
    while "Asking" in (s := status()): time.sleep(.4)
    return s
def find(): sh("update check"); time.sleep(.3); return settle()
def disk():
    h = hashlib.sha256(); f = open(HD, "rb"); f.seek(0); h.update(f.read(257 << 20)); return h.hexdigest()      # everything but the files partition
def update():
    press(*ctl("settings", 60)); e = time.time() + 120; n = 0; f = time.time() + 6
    while "available" in status() and time.time() < f: time.sleep(.1)
    if "available" in status(): press(*ctl("settings", 60))                                       # a notice was in the way of the first click
    while time.time() < e and n < 3:
        s = status()
        if "Writing" in s: n += 1; agentctl.screenshot(out + f"/writing-{n}.png"); time.sleep(.6)
        elif any(w in s for w in ("ready", "damaged", "lost", "isn't a")): break
        else: time.sleep(.2)
    return wait("ready", "damaged", "lost", "isn't a", "fit", "gone")
def restart(want):
    s = threading.Thread(target=lambda: press(*ctl("settings", 60))); s.start(); s.join(); ready(True); v = sh("uname -a"); check(f"restarts as {want}", f"tandem {want}" in v, v)

shutil.copytree(top, src, dirs_exist_ok=True, ignore=shutil.ignore_patterns("build", ".git", "xnu", "tandem-disk.img", "mine", "suite.log")); os.makedirs(src + "/programs/mine", exist_ok=True); open(src + "/programs/mine/A file of mine.txt", "w").write("Clawd was here\n" * 3000)
e = dict(os.environ, TANDEM_VERSION="0.9"); e.pop("TANDEM_UPDATE_API", None)
if not real: e["TANDEM_UPDATE_API"] = f"http://10.0.2.2:{WEB}/latest"; threading.Thread(target=http.server.ThreadingHTTPServer(("127.0.0.1", WEB), H).serve_forever, daemon=True).start()
subprocess.run(["./build.sh"], cwd=src, env=e, check=True, stdout=open(out + "/build.log", "w"), stderr=subprocess.STDOUT)
if real: j = json.loads(subprocess.check_output(["curl", "-fsS", "https://api.github.com/repos/tandemos/tandem-os/releases/latest"])); mine = j["tag_name"][1:]
try:
    # ---- installed
    open(HD, "wb").truncate(1 << 30); boot("--disk"); rows = sh("disks").splitlines(); press(*ctl("install", 10 + [k for k, r in enumerate(rows) if "1.0 GB" in r][0]))
    for k in "erase": q.cmd("send-key", keys=[{"type": "qcode", "data": k}]); time.sleep(.15)
    press(*ctl("install", 4, False))
    e = time.time() + 60
    while "Installed." not in sh("disks") and time.time() < e: time.sleep(.5)
    stop(); boot("--installed"); check("starts as 0.9", "tandem 0.9" in sh("uname -a"), sh("uname -a")); sh("mkdir /Mine"); sh("sync")
    if not real and "quick" not in sys.argv:
        before = disk()
        for name, ch, want in (("the same version", {"tag": "v0.9"}, "newest"), ("an older version", {"tag": "v0.8.9"}, "newest"), ("a strange version", {"tag": "v1; rm"}, "strange"), ("no checksum", {"digest": ""}, "can't be checked"), ("a busy server", {"status": 403}, "busy"), ("a broken server", {"status": 500}, "answered 500")):
            old = dict(plan); plan.update(ch); s = find(); check("handles " + name, want in s and "available" not in s, s); plan.update(old)
        for name, ch, want in (("a wrong checksum", {"digest": "sha256:" + "0" * 64}, "damaged"), ("a cut-off download", {"cut": 3 << 20}, "lost"), ("something that isn't Tandem", {"body": os.urandom(3 << 20)}, "isn't a")):
            old = dict(plan); plan.update(ch); s = find(); check("offers it", "available" in s, s); s = update(); check("refuses " + name, want in s, s); plan.update(old)
        check("nothing was written by any of those", disk() == before)
    s = find(); check("finds the new version", f"Version {mine} is available" in s, s); agentctl.screenshot(out + "/1-found.png")
    c("click %d %d" % ctl("settings", 60)); time.sleep(1); s = status(); check("an agent can't start it", "available" in s, s)
    t = time.time(); s = update(); check(f"updates the disk ({time.time() - t:.0f} s)", "ready" in s, s); agentctl.screenshot(out + "/2-ready.png")
    agentctl.screenshot(out + "/screen-ready.png"); c("key x"); time.sleep(.5)
    restart(mine); check("a program of mine is still there", sh("cat \"/Programs/A file of mine.txt\"").count("was here") > 5 or "A file of mine" in sh("ls /Programs"), sh("ls /Programs")); check("the files are still there", "Mine" in sh("ls /"), sh("ls /")); check("and are still saved", sh("sync").strip() == "saved"); stop()
    # ---- a live stick
    ST = out + "/stick.img"; shutil.copy(src + "/build/tandem.iso", ST); os.truncate(ST, 256 << 20)     # sticks are bigger than what is on them
    boot(TANDEM_STICK=ST); s = find(); check("a live stick finds it too", "available" in s, s); s = update(); check("updates the stick", "ready" in s, s); c("key x"); time.sleep(.5); restart(mine); check("my program is still on the stick", "A file of mine" in sh("ls /Programs"), sh("ls /Programs"))
    if not real: s = find(); check("the new version checks by itself against GitHub, not the test server", "newest" in s or "available" in s or "GitHub" in s, s)
finally:
    if vm and vm.poll() is None: stop()
    for f in (HD, out + "/stick.img"):
        if os.path.exists(f): os.remove(f)
sys.exit(bad > 0)
