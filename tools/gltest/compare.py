import sys,zlib,struct
O=sys.argv[1]; N=256; Z=N*N*4; a=open(O+"/tandem.raw","rb").read(); b=open(O+"/mac.raw","rb").read(); print(len(a)//Z,len(b)//Z,"pictures",len(a)%Z)
names="smooth cube light nearest mipmap blend alpha+stencil fog lines texenv arrays lists clip texgen bitmaps flat two-sided types".split(); bad=0
def png(p,w,h,rows): c=lambda t,d: struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d)); open(p,"wb").write(b"\x89PNG\r\n\x1a\n"+c(b"IHDR",struct.pack(">IIBBBBB",w,h,8,6,0,0,0))+c(b"IDAT",zlib.compress(b"".join(b"\0"+r for r in rows)))+c(b"IEND",b""))
sheet=[]
for i in range(min(len(a),len(b))//Z):
    x=a[i*Z:i*Z+Z]; y=b[i*Z:i*Z+Z]; n=big=0; d=bytearray(Z)
    for k in range(0,Z,4):
        m=max(abs(x[k]-y[k]),abs(x[k+1]-y[k+1]),abs(x[k+2]-y[k+2])); d[k]=d[k+1]=d[k+2]=min(255,m*4); d[k+3]=255
        n+=m>6; big+=m>40
    ok=big/65536<.02 and n/65536<.04; bad+=not ok; print("PASS" if ok else "FAIL","%-14s differs a little %5.2f%%, clearly %5.2f%%"%(names[i],n/655.36,big/655.36))
    op=lambda s:b"".join(s[j:j+3]+b"\xff" for j in range(0,len(s),4))
    X,Y=op(x),op(y); sheet.append([X[r*N*4:r*N*4+N*4]+Y[r*N*4:r*N*4+N*4]+bytes(d[r*N*4:r*N*4+N*4]) for r in range(N-1,-1,-1)])
W=3; rows=[]
for i in range(0,len(sheet),W):
    g=sheet[i:i+W]
    while len(g)<W: g.append([bytes(N*12)]*N)
    rows+=[b"".join(q[r] for q in g) for r in range(N)]
png(O+"/sheet.png",N*3*W,len(rows),rows); print("failed:",bad); sys.exit(bad>0)
