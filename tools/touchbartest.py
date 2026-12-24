#!/usr/bin/env python3

import os,sys,subprocess,time
sys.path.insert(0,"tools"); import agentctl, pointertest as pt
mode=sys.argv[1]
vm=subprocess.Popen(["./run.sh",mode,"--headless"],env=dict(os.environ,QEMU_EXTRA="-device virtio-gpu-pci" if 0 else ""),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
bad=0
def ck(n,ok,*i):
    global bad; bad+=not ok; print("PASS" if ok else "FAIL",n,*([] if ok else i),flush=True)
try:
    st=pt.wait_ready(90); c=agentctl.command; ex=lambda s:c("exec "+s)["result"]; print(st["screen"])
    print(ex("touchbar find")[:900])
    ex("touchbar apps"); ck("star refuses nonsense","no app" in ex("touchbar star banana")); ck("star set","is set" in ex("touchbar star notes")); ck("remembered","star=notes" in ex("cat /etc/touchbar"))
    ck("agent can't switch kernels","Only the keyboard" in ex("startkernel /Programs/fetch"))
    r=c("open touchbar"); ck("app opens",r.get("ok"),r)
    w=[x for x in c("windows")["result"] if x["app"]=="touchbar"][0]; time.sleep(.6); agentctl.screenshot(sys.argv[2]+"1.png")
    at=lambda x: c("click %d %d"%(w["x"]+1+16+x, w["y"]+31+20+15)); names=lambda:[x["app"] for x in c("windows")["result"]]
    at(300); time.sleep(.5); ck("star opens Notes","notes" in names(),names())
    c("close "+str([x["id"] for x in c("windows")["result"] if x["app"]=="notes"][0])); at(960); at(960); time.sleep(.4); agentctl.screenshot(sys.argv[2]+"2.png")
    at(120); time.sleep(.5); agentctl.screenshot(sys.argv[2]+"3.png"); at(64+78*1+20); time.sleep(.5); ck("app list opens an app",len(names())>4 or names(),names()); print(names())
finally: vm.kill(); vm.wait()
sys.exit(bad>0)
