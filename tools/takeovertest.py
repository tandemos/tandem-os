#!/usr/bin/env python3
"""Tests handing the whole computer to an agent, and taking it back. Start Tandem first: TANDEM_PORT=4960 ./run.sh --arm --headless
usage: TANDEM_PORT=4960 takeovertest.py [picture folder]"""
import http.client, json, os, socket, subprocess, sys, tempfile, threading, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); H = tempfile.mkdtemp(); os.environ["HOME"] = H      # a key of its own
import tandem_agent as T
PORT = int(os.environ.get("TANDEM_PORT", 4960)); AT = f"127.0.0.1:{PORT + 3}"; P = sys.argv[1] + "/k" if len(sys.argv) > 1 else None; bad = 0
def ready():
    e = time.time() + 60; b = b""; s = None
    while time.time() < e and b'"event":"ready"' not in b:
        try:
            if not s: s = socket.create_connection(("127.0.0.1", PORT), 2); s.settimeout(1)
            b += s.recv(65536)
        except OSError: time.sleep(.3)
    s.close(); time.sleep(.4)
A = lambda *a: subprocess.run([sys.executable, "tools/agentctl.py", *a], capture_output=True, text=True, timeout=30)
def shot(n): P and A("screenshot", f"{P}{n}.png")
def ok(n,v,*i):
    global bad; bad+=not v; print("PASS" if v else "FAIL",n,*([] if v else i),flush=True)
def q(*l):
    m=socket.create_connection(("127.0.0.1",PORT + 1),3)
    for c in l: m.sendall(c.encode()+b"\n"); time.sleep(.12)
    m.close()
def mouse(x,y):                                  # the real mouse, through the VM's tablet
    s=socket.create_connection(("127.0.0.1",PORT + 2),3); s.settimeout(3); s.recv(4096)
    def c(o): s.sendall(json.dumps(o).encode()+b"\n"); time.sleep(.12); s.recv(65536)
    c({"execute":"qmp_capabilities"}); c({"execute":"input-send-event","arguments":{"events":[{"type":"abs","data":{"axis":"x","value":int(x*32767/1023)}},{"type":"abs","data":{"axis":"y","value":int(y*32767/767)}}]}})
    for d in (True,False): c({"execute":"input-send-event","arguments":{"events":[{"type":"btn","data":{"down":d,"button":"left"}}]}}); time.sleep(.1)
    s.close()
ready(); A("click","512","468"); time.sleep(1.5)
t=T.Tandem(AT); r={}
th=threading.Thread(target=lambda: r.update(a=t.tool("tandem_shell",command="whoami"))); th.start(); time.sleep(2.2); shot(1)
A("click","620","453"); time.sleep(.5); ok("an agent's click on the question doesn't count","a" not in r)
mouse(620,453); th.join(8); ok("handed over by a real click", "a" in r and not r["a"][1], r); time.sleep(.5); shot(2)
ok("writes a file", t.put(bytes(range(256))*400,"/tmp/big")=="102400 bytes"); ok("reads it back", t.get("/tmp/big")==bytes(range(256))*400)
def sh(c): x=t.tool("tandem_shell",command=c); return x[0].get("text","")
x=sh("echo hi > /System/takeover.txt"); y=sh("cat /System/takeover.txt"); ok("root without a password", "hi" in y, x, y); print("   sudo:",sh("sudo rm /System/takeover.txt")[:80])
# attacks on the session
def raw(h,b=b'{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"tandem_shell","arguments":{"command":"whoami"}}}'):
    c=http.client.HTTPConnection("127.0.0.1",PORT + 3,timeout=9); c.request("POST","/mcp",b,{"Content-Type":"application/json",**h}); z=c.getresponse(); d=z.read(); c.close(); return z.status,d
b=b'{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"tandem_shell","arguments":{"command":"whoami"}}}'; sg=lambda n,b,sid=None: {"Mcp-Session-Id":t.sid,"X-Tandem-Key":t.pub.hex(),"X-Tandem-Count":str(n),"X-Tandem-Signature":T.sign(t.k,t.pub,f"tandem-agent-1\n{sid or t.sid}\n{n}\n".encode()+b).hex()}
ok("a stolen session alone is worthless", raw({"Mcp-Session-Id":t.sid})[0]==401); g=sg(t.n+1,b); ok("the real one still works", raw(g)[0]==200); ok("sent again: refused", raw(g)[0]==401); t.n+=1
ok("changed on the way: refused", raw(sg(t.n+1,b),b.replace(b"whoami",b"reboot"))[0]==401); k2=os.urandom(32); p2=T.public(k2); h=sg(t.n+1,b); h["X-Tandem-Key"]=p2.hex(); h["X-Tandem-Signature"]=T.sign(k2,p2,f"tandem-agent-1\n{t.sid}\n{t.n+1}\n".encode()+b).hex(); ok("another key: refused", raw(h)[0]==401)
# an ordinary agent must not make itself trusted
print("   COM1 agent:",A("exec","echo x > /Accounts/agents").stdout.strip()[:120]); ok("trust list can't be written by others", T.public(t.k).hex() in t.get("/Accounts/agents").decode())
t2=T.Tandem(AT); ok("remembered: comes back without a question", "text" in t2.tool("tandem_shell",command="date")[0])
q("sendkey esc"); time.sleep(.3); q("sendkey esc"); time.sleep(.6); shot(3)
try: e=t2.tool("tandem_shell",command="date"); e=str(e)
except RuntimeError as x: e=str(x)
ok("Esc Esc ends it", "ended" in e or "404" in e, e); t3=T.Tandem(AT); e=str(t3.tool("tandem_shell",command="date")); ok("and it can't come straight back","took control back" in e,e)
print("failed:", bad); sys.exit(bad > 0)
