#!/usr/bin/env python3
"""Networking checks on a booted Tandem. It downloads its test programs (build/nettest, see testall.sh) over the network."""
import hashlib, http.server, os, random, sys, threading, time, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
shots = sys.argv[1]; c = agentctl.command; bad = 0
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def ex(s, t=40): return str(c("exec " + s, t).get("result", ""))
def term(cmd, t=110):                      # in a Terminal window, until the prompt comes back
    c("open terminal " + cmd); end = time.time() + t; r = ""
    w = [x for x in c("windows")["result"] if x["focused"]][0]["id"]
    while time.time() < end:
        r = c(f"read {w}")["result"]
        if r.rstrip().split("\n")[-1].count("clawd@tandem") and r.count("clawd@tandem") > 1: break
        time.sleep(0.4)
    c(f"close {w}")
    return r
def web(want, t=40):
    end = time.time() + t; r = ""
    while time.time() < end:
        w = [x for x in c("windows")["result"] if x["app"] == "web"]
        r = c(f"read {w[0]['id']}")["result"] if w else ""
        if want.lower() in r.lower() and "Loading" not in r: break
        time.sleep(0.4)
    return w[0], r
blob = random.Random(5).randbytes(512 << 10 if "--slow" in sys.argv else 5 << 20); digest = hashlib.sha256(blob).hexdigest()
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        b = open("build/nettest/" + os.path.basename(self.path), "rb").read() if self.path.startswith("/bin/") else blob if self.path == "/big" else b"<title>Local</title><h1>Hello Tandem</h1><p>caf\xc3\xa9 &amp; <a href='two?x=1'>second page</a><script>bad()</script>" if self.path == "/" else b"<h2>Page two</h2>"
        self.send_response(200); self.send_header("Content-Type", "text/html; charset=utf-8"); self.send_header("Content-Length", str(len(b))); self.send_header("X-Sum", hashlib.sha256(b).hexdigest()); self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); port = srv.server_address[1]
threading.Thread(target=srv.serve_forever, daemon=True).start()
me = f"http://10.0.2.2:{port}"
pt.wait_ready()
for _ in range(60):
    if "automatic" in ex("ifconfig"): break
    time.sleep(0.25)
check("gets an address by DHCP", "10.0.2.15" in ex("ifconfig"), ex("ifconfig"))
r = ex("ping -c 2 10.0.2.2"); check("ping", "2 received" in r, r)
r = ex("nslookup localhost"); check("nslookup", "127.0.0.1" in r, r)
r = ex("ping -c 1 127.0.0.1"); check("ping itself", "1 received" in r, r)
pick = [a for a in sys.argv[2:] if not a.startswith("--")]
systems = pick[0].split(",") if pick else ["nettest-linux", "nettest.exe", "nettest-mac"]
for p in systems:
    r = term(f"fetch -o /tmp/{p} {me}/bin/{p}"); check(f"downloads {p}", "saved" in r, r)
    r = term(f"/tmp/{p} {me}/big"); n = r.count("PASS")
    if n != 5: open(f"{shots}/{p}-failed.txt", "w").write(r)            # nettest-mac crashed once in Go's runtime (24 December 2026) and never again in 87 tries
    check(f"{p}: {n} of 5 socket checks", n == 5 and "FAIL" not in r, r)
    print("     ", [l for l in r.splitlines() if "download" in l])
c(f"open web {me}/"); w, r = web("Hello Tandem")
check("Web shows a page", "Hello Tandem" in r and "second page" in r and "bad()" not in r and f"{me}/two?x=1" in r, r)
if "--internet" in sys.argv:
    r = ex("fetch -i https://en.wikipedia.org/wiki/Unikernel"); check("HTTPS with a real site", "200" in r and "TLS 1." in r, r[:300])
    r = ex("fetch https://wrong.host.badssl.com/"); check("a wrong certificate is refused", "certificate isn't valid" in r, r[:300])
    r = ex("fetch https://self-signed.badssl.com/"); check("a self-signed certificate is refused", "certificate isn't valid" in r, r[:300])
    r = ex("nslookup no-such-name-tandem.example"); check("unknown names are reported", "no such name" in r, r)
    c(f"close {w['id']}"); c("open web https://en.wikipedia.org/wiki/Unikernel"); w, r = web("library operating"); check("Web shows Wikipedia over HTTPS", "library operating system" in r.lower() or "unikernel" in r.lower(), r[:300])
agentctl.screenshot(shots + "/web.png")
fwd = os.environ.get("TANDEM_FWD")
if fwd:
    c("open terminal serve 8080 /Users/clawd"); time.sleep(1.5)
    try: b = urllib.request.urlopen(f"http://127.0.0.1:{fwd}/Welcome.txt" if False else f"http://127.0.0.1:{fwd}/Desktop/Welcome.txt", timeout=10).read().decode(); check("another computer can open a page Tandem serves", "Tandem" in b, b[:200])
    except Exception as e: check("another computer can open a page Tandem serves", False, e)
    agentctl.screenshot(shots + "/serve.png")
check("still alive", c("ping").get("ok"))
sys.exit(bad > 0)
