#!/usr/bin/env python3
"""Is there sound, and is it the right one? Records the virtual sound card into a file and looks for the notes. usage: soundtest.py --arm|--usb [folder]"""
import math, os, struct, subprocess, sys, tempfile, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
mode = sys.argv[1]; D = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp(dir="build"); W = D + "/out.wav"; bad = 0; ex = lambda s, t=30: agentctl.command("exec " + s, t).get("result", "")
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-300:], flush=True)
def samples(): b = open(W, "rb").read()[44:]; n = len(b) // 4; return [x[0] for x in struct.iter_unpack("<hh", b[:n * 4])]
def power(s, hz): k = 2 * math.cos(2 * math.pi * hz / 48000); a = b = 0; 
def goertzel(s, hz):
    k = 2 * math.cos(2 * math.pi * hz / 48000); a = b = 0.0
    for x in s: a, b = x + k * a - b, a
    return math.sqrt(max(a * a + b * b - k * a * b, 0)) / max(len(s), 1)
def loudest(s, notes): p = {n: goertzel(s, n) for n in notes}; return max(p, key=p.get), p
vm = subprocess.Popen(["./run.sh", mode, "--headless"], env=dict(os.environ, QEMU_EXTRA=f"-audiodev wav,id=snd,path={W},out.frequency=48000 -device intel-hda -device hda-output,audiodev=snd"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    pt.wait_ready(150); time.sleep(4); r = ex("sound"); ok("finds the sound card", "Intel HD Audio" in r, r); s = samples(); ok("plays when Tandem starts", s and max(map(abs, s)) > 1500, (len(s), max(map(abs, s or [0]))))
    N = [262, 330, 392, 440, 523, 659, 784, 880]; got = []
    for n, hz in (("a4", 440), ("c5", 523), ("g5", 784)):
        at = len(samples()); ex(f"sound play {n} 32"); time.sleep(1.6); s = samples()[at:][-24000:] if False else samples()[at:]; s = s[len(s) // 3: len(s) // 3 + 9600]; got.append((hz, loudest(s, N)[0]))
        time.sleep(1.5)
    ok("the notes are the right ones", all(a == b for a, b in got), got); ex("sound mute"); time.sleep(.6); at = len(samples()); ex("sound test"); time.sleep(1.2); s = samples()[at + 4800:]; ok("mute is silent", s and max(map(abs, s)) == 0, max(map(abs, s or [0]))); time.sleep(2); ex("sound 3"); time.sleep(.8)
    at = len(samples()); t = time.time(); time.sleep(3); n = len(samples()) - at; d = time.time() - t; ok("keeps time (%.0f samples a second)" % (n / d), abs(n / d - 48000) < 4000, n / d); ok("the volume is remembered", "Volume 3" in ex("sound") and "volume 3" in ex("cat /Accounts/profile"), ex("cat /Accounts/profile"))
finally: vm.terminate(); vm.wait()
print("failed:", bad); sys.exit(bad > 0)
