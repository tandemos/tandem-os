#!/usr/bin/env python3
"""Checks Tandem Guard in a running Tandem that has guardattack.exe in /Programs. guardtest.py SCREENSHOT.png"""
import hashlib,os,sys,time
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import agentctl, pointertest as pt
c=agentctl.command; ex=lambda s:c("exec "+s,30).get("result",""); bad=0
def ck(n,ok,*i):
    global bad; bad+=not ok; print("PASS" if ok else "FAIL",n,*([] if ok else i),flush=True)
pt.wait_ready(90); r=ex("run guardattack.exe"); print(r); ck("the attack is stopped",r.count("blocked")==8 and "WRONG" not in r,r); ck("the program it wanted is still there","life" in ex("ls /Programs"))
for t,p in (("abc","/tmp/a"),("x"*55,"/tmp/b"),("y"*64,"/tmp/c")): ex("echo %s > %s"%(t,p)); f=ex("cat "+p); h=ex("guard hash "+p).strip(); ck("SHA-256 of %d letters"%len(t),h in (hashlib.sha256(x.encode()).hexdigest() for x in (t,t+"\n",f)),h)
for f in ("life","hello-linux","Paint.exe"): ck("SHA-256 of "+f,ex("guard hash /Programs/"+f).strip()==hashlib.sha256(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),"../build/programs",f),"rb").read()).hexdigest())
r=ex("guard scan"); ck("a clean system has no findings","Nothing found" in r,r)
ex("guard test"); r=ex("guard scan"); ck("the test virus is found","MALWARE" in r and "virus-test.txt" in r,r); ck("and in quarantine","virus-test.txt" in ex("guard list") and "virus" not in ex("ls /tmp")); ck("agents can't put it back","Only a person" in ex("guard restore 1"))
h=ex("guard hash /Programs/hello-linux").strip(); ck("normal program starts","Linux" in ex("run hello-linux")); ex("echo %s Test-Trojan > /etc/guard.txt"%h); r=ex("run hello-linux"); ck("a program on the list doesn't start","Test-Trojan" in r and "Nice to meet" not in r,r); ck("other programs still do","Windows" in ex("run hello.exe"))
c("open guard"); time.sleep(1.2); w=[x for x in c("windows")["result"] if x["app"]=="guard"]; ck("the app opens",bool(w)); c("click %d %d"%(w[0]["x"]+1+w[0]["w"]-100,w[0]["y"]+31+66)); time.sleep(1.5); agentctl.screenshot(sys.argv[1]); print("failed:",bad); sys.exit(bad>0)
