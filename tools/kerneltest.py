#!/usr/bin/env python3

import os,sys,subprocess,time,threading,http.server,functools
sys.path.insert(0,"tools"); import agentctl, pointertest as pt
mode,efi,port=sys.argv[1],sys.argv[2],int(sys.argv[3])
class H(http.server.SimpleHTTPRequestHandler):
    def log_message(s,*a): pass
srv=http.server.ThreadingHTTPServer(("127.0.0.1",port),functools.partial(H,directory="build/efi")); threading.Thread(target=srv.serve_forever,daemon=True).start()
vm=subprocess.Popen(["./run.sh",mode,"--headless"],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
try:
    pt.wait_ready(90); c=agentctl.command; ex=lambda s:c("exec "+s)["result"]; time.sleep(5); q=pt.Qmp()
    for rnd in range(3):
        print(ex(f"fetch -o /tmp/k http://10.0.2.2:{port}/{efi}")); c("open terminal"); time.sleep(1)
        for ch in "startkernel /tmp/k\n":
            q.cmd("send-key",keys=[{"type":"qcode","data":{" ":"spc","/":"slash","\n":"ret"}.get(ch,ch)}]); time.sleep(.09)
        st=pt.wait_ready(90); time.sleep(6); print("round",rnd,"up again, uptime",c("state")["result"]["uptime_s"], ex("ifconfig").splitlines()[1][:30], c("state")["result"]["mouse"]); q.abs(300,300,*st["screen"]); time.sleep(.4); print("mouse",pt.pos())
finally: vm.kill(); vm.wait()
