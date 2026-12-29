#!/bin/bash
# Gets TempleOS (by Terry A. Davis, public domain) and freezes it just after it started, for "holyc" and the TempleOS window. Takes about three minutes.
# In the frozen system a small program waits for HolyC from Tandem on port E8, and sends what it printed to port E9.
set -euo pipefail; cd "$(dirname "$0")/.."; W=${1:-build/temple}; mkdir -p temple "$W"; SUM=5d0fc944e5d89c155c0fc17c148646715bc1db6fa5750c0b913772cfec19ba26
[ -f temple/TEMPLE.ISO ] || curl -fL -o temple/TEMPLE.ISO https://templeos.org/Downloads/TempleOS.ISO
[ "$(shasum -a 256 temple/TEMPLE.ISO | cut -c1-64)" = $SUM ] || { echo "temple/TEMPLE.ISO isn't the TempleOS 5.03 we know"; exit 1; }
(cd rust && cargo build --release -q -p pctest); P=rust/target/release/pcrun; export AT=1
unset LOAD TELL TYPE; SAVE=$W/1 $P temple/TEMPLE.ISO 82 $W/1.ppm 512                                                    # starts, up to its first question
LOAD=$W/1 SAVE=$W/2 TYPE=$'n\x02n\x02\n' $P temple/TEMPLE.ISO 13 $W/2.ppm 512                                          # no, don't install; no tour
# a "faster" processor from here: the first task still has the whole Bible to read, for its autocomplete
LOAD=$W/2 SAVE=$W/3 SPEED=8 TELL=$'"%d is alive\\n",6*7;\n\x01' TYPE=$'U0 T(I64 x){U8 b[4096],*s,*p;I64 n=0,c,z;while(!Bt(&sys_run_level,RLf_ADAM_SERVER))Sleep(99);DocTermNew;while(TRUE){c=InU8(0xE8);if(!c)Sleep(5);else if(c==1){b[n]=0;n=0;DocClear;try ExePutS(b);catch PutExcept;s=DocSave(DocPut,&z);p=s;while(z-->0)OutU8(0xE9,*p++);Free(s);OutU8(0xE9,4);}else if(n<4095)b[n++]=c;}}\n\x02Spawn(&T,NULL,"Tandem",,Fs);DocClear;\n' \
  $P temple/TEMPLE.ISO 60 $W/3.ppm 512 | tee $W/log
grep -q "42 is alive" $W/log || { echo "TempleOS didn't answer; look at $W/3.ppm"; exit 1; }
gzip -9 -n -c $W/3 > temple/TEMPLE.GZ; rm -f $W/1 $W/2 $W/3; ls -l temple
