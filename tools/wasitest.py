#!/usr/bin/env python3
"""Checks what WASI apps may do. Copy tools/wasiattack to apps/ and build before starting Tandem."""
import os,sys,time
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import agentctl, pointertest as pt
c=agentctl.command; ex=lambda s:c("exec "+s,30).get("result",""); pt.wait_ready(90); print(c("open wasiattack")); time.sleep(3); r=ex("cat /tmp/wasi.txt"); print(r)
ok=r.count("blocked")==11 and "WRONG" not in r and "life" in ex("ls /Programs"); print("PASS" if ok else "FAIL","WASI apps stay out of the system"); sys.exit(not ok)
