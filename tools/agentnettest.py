#!/usr/bin/env python3
"""Checks the agent broadcast on a booted Tandem: discovery, permission, the MCP server, and hostile input.
run.sh forwards the agent port to TANDEM_PORT+3; TANDEM_L2 gives raw network frames for the discovery part."""
import base64, json, os, http.client, socket, struct, sys, threading, time, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
from find_tandem import parse
shots = sys.argv[1]; c = agentctl.command; P = agentctl.PORT + 3; bad = 0
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def http_(method, path, body=None, head={}, t=60):
    h = http.client.HTTPConnection("127.0.0.1", P, timeout=t); h.request(method, path, body, head); r = h.getresponse(); d = r.read(); h.close(); return r.status, dict(r.getheaders()), d
class Agent:
    def __init__(s, name): s.n = 0; s.sid = None; r, h, d = s.raw("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": name, "version": "1"}}); s.sid = h["Mcp-Session-Id"]; s.info = json.loads(d)["result"]
    def raw(s, m, p=None):
        s.n += 1; h = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
        if s.sid: h["Mcp-Session-Id"] = s.sid
        return http_("POST", "/mcp", json.dumps({"jsonrpc": "2.0", "id": s.n, "method": m, "params": p or {}}), h)
    def tool(s, name, **a): r = json.loads(s.raw("tools/call", {"name": name, "arguments": a})[2]); return r.get("result", r)
def bg(f): out = []; t = threading.Thread(target=lambda: out.append(f()), daemon=True); t.start(); return t, out
def text(r): return r["content"][0].get("text", "") if "content" in r else str(r)

l2 = os.environ.get("TANDEM_L2"); wire = None
if l2: wire = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); wire.bind(("127.0.0.1", int(l2) + 1)); wire.settimeout(0.3)
def mdns(seconds):                                     # announcements seen on the wire: [(ttl, udp payload, dest port)]
    out, end = [], time.time() + seconds
    while time.time() < end:
        try: f = wire.recv(4000)
        except socket.timeout: continue
        if len(f) > 42 and f[12:14] == b"\x08\0" and f[23] == 17 and struct.unpack(">H", f[34:36])[0] == 5353: out.append((f[22], f[42:14 + struct.unpack(">H", f[16:18])[0]], struct.unpack(">H", f[36:38])[0]))
    return out
def frame(payload, sport, dst="224.0.0.251"):
    u = struct.pack(">HHHH", sport, 5353, 8 + len(payload), 0) + payload; ip = bytearray(struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(u), 1, 0, 255, 17, 0, socket.inet_aton("10.0.9.77"), socket.inet_aton(dst)))
    s = sum(struct.unpack(">10H", ip)); s = (s & 65535) + (s >> 16); ip[10:12] = struct.pack(">H", ~(s + (s >> 16)) & 65535)
    wire.sendto(b"\x01\x00\x5e\x00\x00\xfb" + b"\x52\x54\x00\xaa\xbb\xcc" + b"\x08\0" + bytes(ip) + u, ("127.0.0.1", int(l2)))
Q = struct.pack(">HHHHHH", 9, 0, 1, 0, 0, 0) + b"\x04_mcp\x04_tcp\x05local\0" + struct.pack(">HH", 12, 1)

st = pt.wait_ready(); W, H = st["screen"]; q = pt.Qmp()
def press(x, y): q.abs(x, y, W, H); time.sleep(.15); q.btn(True); time.sleep(.15); q.btn(False); time.sleep(.3)
ALLOW, DENY = (W // 2 + 102, H // 2 + 69), (W // 2 - 103, H // 2 + 69)
for _ in range(80):
    if "http://tandem-" in str(c("exec broadcast")): break
    time.sleep(.25)
if wire:
    a = mdns(3); f = parse(a[0][1]) if a else {}
    check("announces itself when it gets online", any(v == ("10.0.9.15", 4777, "/mcp") for v in f.values()) and a[0][0] == 255, a[:1], f)
    frame(Q, 5353); a = [x for x in mdns(1.5) if x[2] == 5353]; check("answers a Bonjour search", bool(a and parse(a[0][1])), a[:1])
    wire.sendto(b"\xff" * 6 + b"\x52\x54\x00\xaa\xbb\xcc\x08\x06" + struct.pack(">HHBBH6s4s6s4s", 1, 0x800, 6, 4, 1, b"\x52\x54\x00\xaa\xbb\xcc", socket.inet_aton("10.0.9.77"), b"\0" * 6, socket.inet_aton("10.0.9.15")), ("127.0.0.1", int(l2)))
    frame(Q, 40000); a = [x for x in mdns(1.5) if x[2] == 40000]; check("answers find_tandem.py", bool(a and a[0][1][:2] == b"\0\x09" and parse(a[0][1])), a[:1])
    for k in range(300): r = bytearray(Q + os.urandom(k % 60)); r[4 + k % (len(r) - 4)] ^= 1 << k % 8; frame(bytes(r), 5353)
    frame(Q[:12] + b"\xc0\x0c" + b"\0\x0c\0\1", 5353); mdns(.5); check("shrugs off 300 damaged searches", c("ping")["ok"])

s, h, d = http_("GET", "/"); check("explains itself to a browser", s == 200 and b"claude mcp add" in d, s, d)
a = Agent("Test agent"); check("an agent can say hello", a.info["serverInfo"]["name"] == "tandem-os", a.info)
t = json.loads(a.raw("tools/list")[2])["result"]["tools"]; check("lists its tools", len(t) == 6, t)
th, out = bg(lambda: a.tool("tandem_command", command="say I am in")); time.sleep(1.8)
agentctl.screenshot(shots + "/ask.png")
check("nothing happens before permission", not out, out)
c("click %d %d" % ALLOW); time.sleep(.6); check("an agent can't press Allow for itself", not out, out)
c("key enter"); time.sleep(.4); check("the keyboard can't either", not out, out)
press(*ALLOW); th.join(5); check("a person pressing Allow lets it in", out and "isError" not in out[0], out)
r = a.tool("tandem_shell", command="uname -a"); check("runs a command", "andem" in text(r), r)
r = json.loads(text(a.tool("tandem_state"))); check("reads the desktop state", r["screen"] == [W, H], r)
t0 = time.time(); r = a.tool("tandem_screenshot")["content"][0]; p = base64.b64decode(r["data"]); dt = time.time() - t0
open(shots + "/net.png", "wb").write(p); i, idat, okc = 8, b"", p[:8] == b"\x89PNG\r\n\x1a\n"
while i < len(p): l, ty = struct.unpack(">I4s", p[i:i + 8]); okc &= zlib.crc32(p[i + 4:i + 8 + l]) == struct.unpack(">I", p[i + 8 + l:i + 12 + l])[0]; idat += p[i + 8:i + 8 + l] if ty == b"IDAT" else b""; i += 12 + l
check(f"takes a screenshot ({len(p) >> 10} KB in {dt:.1f} s)", okc and len(zlib.decompress(idat)) == (W * 3 + 1) * H)
c("open notes"); a.tool("tandem_command", command='type caf\u00e9 "quoted" \\ line\nsecond'); r = text(a.tool("tandem_command", command="read notes")); check("types text with quotes and line breaks", '"quoted" \\ line\nsecond' in r, r[-200:])
r = a.tool("tandem_command", command="nonsense"); check("reports errors", r.get("isError"), r)

def status(**k): return http_("POST", "/mcp", k.get("body", "{}"), k.get("head", {}))[0]
call = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "tandem_state"}})
check("a stolen-looking session id is refused", status(body=call, head={"Mcp-Session-Id": "0" * 32}) == 404 and status(body=call) == 404)
check("web pages can't reach it", status(body=call, head={"Mcp-Session-Id": a.sid, "Origin": "http://evil.example"}) == 403)
junk = [b"", b"\0" * 5000, b"POST /mcp HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n", b"POST /mcp HTTP/1.1\r\nContent-Length: -5\r\n\r\n{}", b"GET " + b"A" * 70000, b"POST /mcp HTTP/1.1\r\nContent-Length: 30000\r\n\r\n" + b"[" * 30000]
for b in ['{"id":1,"method":"', '{"id":1,"method":"tools/call","params":{"name":"tandem_command","arguments":{"command":"\\u12"}}}', '{"id":{},"method":1}', '[]', '"', '{"a":' * 900, '{"id":1,"method":"initialize","params":{"clientInfo":{"name":"' + "x" * 9000 + '"}}}']: junk.append(b"POST /mcp HTTP/1.1\r\nMcp-Session-Id: %s\r\nContent-Length: %d\r\n\r\n" % (a.sid.encode(), len(b)) + b.encode())
for j in junk:
    try:
        with socket.create_connection(("127.0.0.1", P), 3) as k: k.settimeout(.5); k.sendall(j); k.recv(999)
    except OSError: pass
idle = [socket.create_connection(("127.0.0.1", P)) for _ in range(20)]; time.sleep(11.5); [k.close() for k in idle]
check("survives hostile requests and 20 silent connections", "andem" in text(a.tool("tandem_shell", command="uname -a")))

b = Agent("Stranger"); th, out = bg(lambda: b.tool("tandem_state")); time.sleep(1.8); press(*DENY); th.join(5)
check("Don't allow refuses it", out and out[0].get("isError"), out); check("and it isn't asked again", b.tool("tandem_state").get("isError") and Agent("Stranger 2").tool("tandem_state").get("isError"))
check("the allowed agent still works", "isError" not in a.tool("tandem_state"))
c("close notes"); w = c("open agent")["result"]; time.sleep(.5); agentctl.screenshot(shots + "/bridge.png"); r = str(c("exec broadcast")); check("shows who is connected", "Test agent" in r and "Stranger" not in r, r)
if wire: print("     waiting in the mailbox:", len(mdns(.7)))              # screenshots came over this wire too: with a full mailbox the goodbye would be lost
c("exec broadcast off"); time.sleep(.5)
if wire: a_ = [x for x in mdns(1) if x[2] == 5353]; check("says goodbye when switched off", any(b"\x00\x0c\x00\x01\x00\x00\x00\x00" in x[1] for x in a_), a_[:1])
try: s = http_("GET", "/", t=4)[0]
except OSError: s = 0
check("off means off", s == 0, s)
c("exec broadcast on"); time.sleep(1)
check("switching it on again forgets old agents", a.raw("tools/list")[0] == 404)
check("still alive", c("ping")["ok"]); sys.exit(bad > 0)
