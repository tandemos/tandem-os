#!/usr/bin/env python3
"""Tandem as a server: settings from outside, a site from a drive next to it, and a web server that strangers can't confuse. usage: servetest.py --arm|--uefi [picture]"""
import http.client, json, os, socket, subprocess, sys, threading, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
P = agentctl.PORT + 8; bad = 0; c = agentctl.command; ex = lambda s: c("exec " + s, 40).get("result", "")
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def get(p, m="GET"):
    h = http.client.HTTPConnection("127.0.0.1", P, timeout=10); h.request(m, p); r = h.getresponse(); return r.status, dict(r.getheaders()), r.read()
def raw(b, wait=3):
    s = socket.create_connection(("127.0.0.1", P), 5); s.settimeout(wait); s.sendall(b); o = b""
    try:
        while (x := s.recv(4096)): o += x
    except OSError: pass
    s.close(); return o
D = "/tmp" if not os.path.isdir("build") else "build/site-test"; os.makedirs(D + "/sub dir", exist_ok=True); open(D + "/index.html", "w").write("<h1>From the folder</h1>"); big = os.urandom(3_000_000); open(D + "/big.bin", "wb").write(big); open(D + "/sub dir/a&b.txt", "w").write("hi"); open(D + "/style.css", "w").write("b{}")
x = f"-drive if=none,id=site,format=raw,readonly=on,file=fat:ro:{D} -device usb-storage,bus=xhci.0,drive=site -smbios type=11,value=tandem:serve=8080,value=tandem:site=1,value=tandem:headless=yes,value=tandem:run=mkdir\\ /Ran"
x = x.replace("tandem:run=mkdir\\ /Ran", "tandem:run=neofetch")
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], env=dict(os.environ, TANDEM_FWD=str(P), QEMU_EXTRA=x), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    ok("starts", pt.wait_ready(150)); e = time.time() + 60; s = 0
    while time.time() < e and not s:
        try: s = get("/health")[0]
        except OSError: time.sleep(.5)
    r = get("/health"); ok("/health", r[0] == 200 and json.loads(r[2])["status"] == "ok", r); r = get("/"); ok("the folder's own page", r[2] == b"<h1>From the folder</h1>" and "text/html" in r[1]["Content-Type"], r)
    t = time.time(); r = get("/big.bin"); ok(f"3 MB arrive whole ({3 / (time.time() - t):.1f} MB/s)", r[2] == big, (r[0], len(r[2]))); r = get("/sub%20dir"); ok("folders end in /", r[0] == 301 and r[1]["Location"] == "/sub dir/" or r[1].get("Location") == "/sub%20dir/", r); r = get("/sub%20dir/"); ok("a folder is listed, names made safe", b"a&amp;b.txt" in r[2] and b"a%26b.txt" in r[2], r); ok("and its files open", get("/sub%20dir/a%26b.txt")[2] == b"hi")
    r = get("/", "HEAD"); ok("HEAD", r[0] == 200 and r[2] == b"" and r[1]["Content-Length"] == "24", r); ok("POST is refused", get("/", "POST")[0] == 405); ok("nothing there: 404", get("/nope")[0] == 404)
    for p in ("/../../Accounts/profile", "/..%2f..%2fAccounts", "/%2e%2e/%2e%2e/etc/guard.txt", "//etc", "/.hidden", "/%", "/%zz", "/index.html/x", "/a%00b"): r = raw(f"GET {p} HTTP/1.1\r\n\r\n".encode()); ok("stays inside: " + p, b" 404 " in r[:20], r[:200])
    ok("nonsense", b" 400 " in raw(b"\x00\xff\x16\x03\r\n\r\n")[:20]); ok("a line without end", b" 431 " in raw(b"GET /" + b"a" * 5000)[:20]); ok("no protocol", b" 400 " in raw(b"GET /\r\n\r\n")[:20])
    idle = [socket.create_connection(("127.0.0.1", P), 5) for _ in range(20)]; time.sleep(.5); ok("20 silent visitors don't block it", get("/health")[0] == 200); time.sleep(12); [s.close() for s in idle]
    cs = []
    for _ in range(20): cs.append(socket.create_connection(("127.0.0.1", P), 5)); time.sleep(.03)      # QEMU itself lets only one wait at the door
    [s.sendall(b"GET /big.bin HTTP/1.1\r\n\r\n") for s in cs]; res = [0] * 20
    def rx(i):
        cs[i].settimeout(20); o = b""
        while (x := cs[i].recv(65536)): o += x
        res[i] = o.endswith(big)
    th = [threading.Thread(target=rx, args=(i,)) for i in range(20)]; t = time.time(); [x.start() for x in th]; [x.join() for x in th]; ok(f"20 visitors get 3 MB each at once ({60 / (time.time() - t):.0f} MB/s)", all(res), res)
    n = 0; t = time.time()
    while time.time() - t < 5: n += get("/health")[0] == 200
    ok(f"{n / 5:.0f} answers a second", n > 20); m = get("/metrics")[2].decode(); ok("/metrics", "tandem_http_requests_total" in m, m); ok("status", "Serving /Users/clawd/Sites" in ex("serve status"), ex("serve status")); ok("an agent can't open another folder", "Only a person" in ex("serve / 9000"), ex("serve / 9000"))
    if len(sys.argv) > 2: agentctl.screenshot(sys.argv[2])
    ok("Tandem is fine", c("ping")["ok"])
finally: vm.kill(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
