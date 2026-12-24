#!/usr/bin/env python3
"""What an app needs from Tandem and doesn't get. wasmimports.py app.wasm"""
import re,sys,os
d=open(sys.argv[1],"rb").read(); i=8
def u():
    global i; r=s=0
    while 1:
        b=d[i]; i+=1; r|=(b&127)<<s; s+=7
        if b<128: return r
need=[]
while i<len(d):
    k=d[i]; i+=1; n=u(); e=i+n
    if k==2:
        for _ in range(u()):
            n=u(); m=d[i:i+n].decode(); i+=n; n=u(); f=d[i:i+n].decode(); i+=n; t=d[i]; i+=1
            if t==0: u(); need.append((m,f))
            elif t==1: i+=1; fl=u(); u(); fl&1 and u()
            elif t==2: fl=u(); u(); fl&1 and u()
            else: i+=2
    i=e
have=set(re.findall(r'\{"([A-Za-z0-9_]+)", *[hwn]_',open(os.path.join(os.path.dirname(os.path.abspath(__file__)),"../kernel/quadhost.c")).read()))
print(len(need),"functions, missing:",[m+"."+f for m,f in need if f not in have] or "none")
