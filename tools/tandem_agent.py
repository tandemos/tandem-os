#!/usr/bin/env python3
"""Drive a Tandem computer over the network, as an agent it can trust with everything. Needs only Python.

  tandem_agent.py trust              lets this Mac take over every Tandem stick built here from now on (makes trust/AGENTS.TXT)
  tandem_agent.py distrust           ends that for sticks built from now on
  tandem_agent.py find               Tandem computers on this network
  tandem_agent.py shell "ls /"       a Tandem shell command, as root when it was handed everything
  tandem_agent.py do "open notes"    a desktop command: click X Y, type TEXT, key NAME, open APP, state ...
  tandem_agent.py shot FILE.png      a picture of the screen
  tandem_agent.py put FILE /tmp/x    copies a file there;  get /tmp/x FILE  brings one back
  tandem_agent.py kernel TKX64.EFI   starts a new kernel without a new stick
  tandem_agent.py mcp                an MCP server for Claude Code:  claude mcp add tandem -- python3 tools/tandem_agent.py mcp

--at ADDRESS picks the computer (or TANDEM_AT); without it, the only one that is found. The secret key stays in
~/.config/tandem/agent.key. Every call is signed with it, so nobody on the network can act for this Mac. What is sent isn't
encrypted: somebody who can listen in on the network could read it."""
import base64, fcntl, hashlib, http.client, json, os, re, secrets, socket, stat, struct, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); KEY = os.path.expanduser("~/.config/tandem/agent.key"); LIST = os.path.join(ROOT, "trust", "AGENTS.TXT")
# ---- Ed25519, from RFC 8032. Only signs, only on this Mac.
P = 2**255 - 19; Q = 2**252 + 27742317777372353535851937790883648493; D = -121665 * pow(121666, P - 2, P) % P
def _add(a, b):
    A = (a[1] - a[0]) * (b[1] - b[0]) % P; B = (a[1] + a[0]) * (b[1] + b[0]) % P; C = 2 * a[3] * b[3] * D % P; Z = 2 * a[2] * b[2] % P; E, F, G, H = B - A, Z - C, Z + C, B + A
    return E * F % P, G * H % P, F * G % P, E * H % P
_y = 4 * pow(5, P - 2, P) % P; _x2 = (_y * _y - 1) * pow(D * _y * _y + 1, P - 2, P) % P; _x = pow(_x2, (P + 3) // 8, P)
if (_x * _x - _x2) % P: _x = _x * pow(2, (P - 1) // 4, P) % P
if _x & 1: _x = P - _x
G = (_x, _y, 1, _x * _y % P)
def _mul(s, p):
    r = (0, 1, 1, 0)
    while s:
        if s & 1: r = _add(r, p)
        p = _add(p, p); s >>= 1
    return r
def _pack(p): z = pow(p[2], P - 2, P); x, y = p[0] * z % P, p[1] * z % P; return (y | (x & 1) << 255).to_bytes(32, "little")
def _expand(k): h = hashlib.sha512(k).digest(); a = int.from_bytes(h[:32], "little"); return a & (1 << 254) - 8 | 1 << 254, h[32:]
def public(k): return _pack(_mul(_expand(k)[0], G))
def sign(k, pub, m):
    a, pre = _expand(k); r = int.from_bytes(hashlib.sha512(pre + m).digest(), "little") % Q; R = _pack(_mul(r, G)); h = int.from_bytes(hashlib.sha512(R + pub + m).digest(), "little") % Q
    return R + ((r + h * a) % Q).to_bytes(32, "little")
def key():
    if not os.path.exists(KEY):
        os.makedirs(os.path.dirname(KEY), mode=0o700, exist_ok=True); f = os.open(KEY, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600); os.write(f, secrets.token_bytes(32).hex().encode()); os.close(f)
    if stat.S_IMODE(os.stat(KEY).st_mode) & 0o77: sys.exit(f"{KEY} can be read by others. Fix it with: chmod 600 {KEY}")
    return bytes.fromhex(open(KEY).read().strip())
def me(): n = re.sub(r"[^A-Za-z0-9 .-]", " ", os.environ.get("TANDEM_AGENT_NAME") or "Claude")[:30]; return n
# ---- finding it: multicast DNS
def find(wait=1.5):
    q = struct.pack(">6H", 0, 0, 1, 0, 0, 0) + b"\4_mcp\4_tcp\5local\0" + struct.pack(">HH", 12, 0x8001); s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1); s.settimeout(.2); out = {}
    for r in range(2):
        try: s.sendto(q, ("224.0.0.251", 5353))
        except OSError: return out
        e = time.time() + wait / 2
        while time.time() < e:
            try: b, a = s.recvfrom(4096)
            except OSError: continue
            m = re.search(rb"Tandem OS [0-9a-f]{4}", b)
            if m: out[a[0]] = m[0].decode()
    return out
class Tandem:
    def __init__(self, at=None):
        if not at:
            f = find(); at = list(f)[0] if len(f) == 1 else sys.exit("No Tandem found on this network." if not f else "More than one Tandem: pick one with --at " + " or ".join(f"{a} ({n})" for a, n in f.items()))
        self.host, _, p = at.partition(":"); self.port = int(p or 4777); self.k = key(); self.pub = public(self.k); self.n = 0; self.sid = None
        # one connection for all commands: it is kept in a file, and only one command at a time uses it
        self.f = open(os.path.join(os.path.dirname(KEY), f"session-{re.sub('[^0-9A-Za-z.]', '-', at)}.json"), "a+", opener=lambda p, fl: os.open(p, fl, 0o600)); e = time.time() + 2
        while self.f:                                                          # somebody else, an MCP server for example, may be using it all the time: then take a connection of our own
            try: fcntl.flock(self.f, fcntl.LOCK_EX | fcntl.LOCK_NB); self.f.seek(0); break
            except OSError:
                if time.time() > e: self.f = None
                else: time.sleep(.1)
        try: o = json.loads(self.f.read() if self.f else ""); self.sid, self.n = o["sid"], o["n"]; self.rpc("tools/list", {}, 10); self.info = o["info"]
        except (ValueError, KeyError, RuntimeError, OSError): self.hello()
    def hello(self): self.sid = None; self.n = 0; self.info = self.rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": me()}})["result"]; self.keep()
    def keep(self):
        if not self.f: return
        self.f.seek(0); self.f.truncate(); self.f.write(json.dumps({"sid": self.sid, "n": self.n, "info": self.info})); self.f.flush()
    def rpc(self, method, params, wait=75):
        body = json.dumps({"jsonrpc": "2.0", "id": self.n + 1, "method": method, "params": params}).encode(); h = {"Content-Type": "application/json", "Accept": "application/json"}
        if self.sid:
            self.n += 1; hasattr(self, "info") and self.keep(); h["Mcp-Session-Id"] = self.sid; h["X-Tandem-Key"] = self.pub.hex(); h["X-Tandem-Count"] = str(self.n); h["X-Tandem-Signature"] = sign(self.k, self.pub, f"tandem-agent-1\n{self.sid}\n{self.n}\n".encode() + body).hex()
        c = http.client.HTTPConnection(self.host, self.port, timeout=wait); c.request("POST", "/mcp", body, h); r = c.getresponse(); b = r.read(); c.close()
        if r.status != 200: raise RuntimeError(f"Tandem said {r.status}: {b.decode(errors='replace').strip()}")
        self.sid = r.getheader("Mcp-Session-Id") or self.sid; return json.loads(b)
    def tool(self, name, **a):
        r = self.rpc("tools/call", {"name": name, "arguments": a}); r = r.get("result") or {"content": [{"type": "text", "text": r["error"]["message"]}], "isError": True}
        return r["content"][0], r.get("isError", False)
    def text(self, name, **a):
        c, bad = self.tool(name, **a)
        if bad: raise RuntimeError(c.get("text", "it didn't work"))
        return c.get("text", "")
    def put(self, data, path):
        for i in range(0, max(1, len(data)), 45000): r = self.text("tandem_write", path=path, base64=base64.b64encode(data[i:i + 45000]).decode(), append=i > 0)
        return r
    def get(self, path):
        o = b""
        while 1:
            n, _, b = self.text("tandem_read", path=path, offset=len(o)).partition(" "); o += base64.b64decode(b)
            if len(o) >= int(n) or not b: return o
def mcp(at):
    t = None
    for l in sys.stdin:
        try: m = json.loads(l)
        except ValueError: continue
        if "id" not in m: continue
        try:
            if m["method"] == "ping": r = {"result": {}}
            else:
                t = t or Tandem(at)
                if m["method"] == "initialize": r = {"result": t.info}
                else:
                    try: r = t.rpc(m["method"], m.get("params") or {})
                    except (OSError, RuntimeError) as e:
                        if m["method"] != "tools/call" or "404" not in str(e) and not isinstance(e, OSError): raise
                        t.hello(); r = t.rpc(m["method"], m.get("params") or {})                 # Tandem was started again
            r = {k: r[k] for k in ("result", "error") if k in r}
        except (Exception, SystemExit) as e: r = {"error": {"code": -32000, "message": str(e)}}
        print(json.dumps({"jsonrpc": "2.0", "id": m["id"], **r}), flush=True)
def main():
    a = sys.argv[1:]; at = os.environ.get("TANDEM_AT")
    if "--at" in a: i = a.index("--at"); at = a[i + 1]; del a[i:i + 2]
    w = a[0] if a else "help"
    if w == "trust":
        os.makedirs(os.path.dirname(LIST), exist_ok=True); l = f"{public(key()).hex()} {me()} on {socket.gethostname().split('.')[0]}\n"; old = open(LIST).read() if os.path.exists(LIST) else ""
        if l.split()[0] not in old: open(LIST, "a").write(l)
        print("This Mac may take over every Tandem built here from now on, without asking first.\nBuild it and write the stick: ./build.sh, then sudo tools/stick-update.sh\nOn that computer, Esc twice always takes control back.")
    elif w == "distrust": os.path.exists(LIST) and os.remove(LIST); print("Sticks built from now on trust nobody. Older ones: Settings, Agents.")
    elif w == "find": print("\n".join(f"{n}  {i}" for i, n in find().items()) or "No Tandem found on this network.")
    elif w == "mcp": mcp(at)
    elif w in ("shell", "do", "shot", "put", "get", "kernel") and len(a) > 1:
        t = Tandem(at)
        if w == "shell": print(t.text("tandem_shell", command=" ".join(a[1:])))
        if w == "do": print(t.text("tandem_command", command=" ".join(a[1:])))
        if w == "shot": c, bad = t.tool("tandem_screenshot"); sys.exit(c.get("text")) if bad else open(a[1], "wb").write(base64.b64decode(c["data"]))
        if w == "put": print(t.put(open(a[1], "rb").read(), a[2]))
        if w == "get": open(a[2], "wb").write(t.get(a[1]))
        if w == "kernel":
            print(t.put(open(a[1], "rb").read(), "/tmp/k"))
            try: print(t.text("tandem_shell", command="startkernel /tmp/k"))
            except OSError: print("It's starting the new kernel. Wi-Fi has to be joined again.")
    else: print(__doc__)
if __name__ == "__main__":
    try: main()
    except (RuntimeError, OSError) as e: sys.exit(str(e))
