#!/usr/bin/env python3
"""A pretend Eilik on Tandem's USB (QEMU's usb-serial), which checks everything Tandem sends. No real robot is used. usage: eiliktest.py --arm|--uefi [folder for pictures]"""
import os, socket, struct, subprocess, sys, threading, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
P = agentctl.PORT + 9; c = agentctl.command; bad = 0; PIC = sys.argv[2] if len(sys.argv) > 2 else None
def ok(n, v, more=""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
LIM = {1: (1150, 1850), 2: (1150, 1850), 3: (1350, 1650), 4: (1300, 1700)}
ck = lambda b: 255 - sum(b) % 256
def frame(cmd, data): n = len(data) + 4; body = bytes([n & 255, n >> 8, cmd]) + bytes(data); return b"\xaa\xaa\xaa" + body + bytes([ck(body)])
class Robot(threading.Thread):
    def __init__(s): super().__init__(daemon=True); s.state = (0x1925B, 13, 0, 0xFE); s.pos = {1: 2260, 2: 808, 3: 1500, 4: 1500}; s.err = []; s.seen = {}; s.faces = set(); s.silent = False; s.last = None; s.lm = 0; s.go = True
    def run(s):
        while s.go:
            try: s.k = socket.create_connection(("127.0.0.1", P), 2); break
            except OSError: time.sleep(.3)
        buf = b""; s.k.settimeout(.2)
        while s.go:
            try: d = s.k.recv(4096)
            except TimeoutError: continue
            except OSError: return
            buf += d
            while len(buf) >= 5:
                if buf[:3] != b"\xaa\xaa\xaa": s.err.append("bad header"); buf = b""; break
                n = int.from_bytes(buf[3:5], "little")
                if len(buf) < n + 3: break
                f, buf = buf[:n + 3], buf[n + 3:]; cmd, data = f[5], f[6:-1]; s.seen[cmd] = s.seen.get(cmd, 0) + 1; s.last = cmd
                if ck(f[3:-1]) != f[-1]: s.err.append("bad checksum")
                if cmd not in (1, 0xA1, 0xA2, 0xA4, 0xA6): s.err.append(f"FORBIDDEN command {cmd:#x}")
                if cmd == 0xA6 and data != b"\0": s.err.append("A6 with a value other than 0")
                if cmd == 0xA4: s.faces.add(data); len(data) == 1024 or s.err.append("bad display size")
                if cmd == 0xA2:
                    t = time.monotonic()
                    if t - s.lm < .06: s.err.append(f"motor packets too fast: {t - s.lm:.3f}")
                    s.lm = t
                    for i in range(data[0]):
                        m, v = data[1 + i * 3], int.from_bytes(data[2 + i * 3:4 + i * 3], "little"); lo, hi = min(LIM[m][0], s.pos[m]), max(LIM[m][1], s.pos[m])
                        if not lo <= v <= hi: s.err.append(f"motor {m} out of range: {v}")
                        if abs(v - s.pos[m]) > 260: s.err.append(f"motor {m} jumped {s.pos[m]} to {v}")
                        s.pos[m] = v
                if s.silent: continue
                time.sleep(.004)
                if buf: s.err.append("sent before the answer")
                if cmd == 1: r = frame(1, b"\x94\xda4424\x0e\0H090" + struct.pack("<IIIB", *s.state) + bytes(9))
                elif cmd == 0xA1: r = frame(0xA1, bytes([4]) + b"".join(bytes([i]) + v.to_bytes(2, "little") for i, v in s.pos.items()))
                else: r = frame(cmd, [1])
                s.k.sendall(r)
def read(): w = [w for w in c("windows")["result"] if "Eilik" in w["title"]]; return c(f"read {w[0]['id']}")["result"] if w else ""
def button(i):
    for l in read().split("\n"):
        if l.startswith(f"control {i} at "): xy, _, wh = l.split(" at ")[1].partition(" size "); x, y = map(int, xy.split(",")); w, h = map(int, wh.split("x")); return x + w // 2, y + h // 2
def press(i): x, y = button(i); q.abs(x, y, W, H); time.sleep(.15); q.btn(True); time.sleep(.15); q.btn(False); time.sleep(.4)
def until(w, t=8):
    e = time.time() + t
    while time.time() < e:
        if w in read(): return True
        time.sleep(.2)
r = Robot(); r.start()
vm = subprocess.Popen(["./run.sh", sys.argv[1], "--headless"], env=dict(os.environ, QEMU_EXTRA=f"-chardev socket,id=e,host=127.0.0.1,port={P},server=on,wait=off -device usb-serial,bus=xhci.0,chardev=e"), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    st = pt.wait_ready(150); W, H = st["screen"]; q = pt.Qmp(); c("exec setup skip"); time.sleep(1); [c(f"close {w['id']}") for w in c("windows")["result"]]; c("open eilik"); time.sleep(1.5); ok("the app opens and sees him", "plugged in" in read(), read()); ok("nothing is sent before Connect", not r.seen, r.seen)
    x, y = button(1); c(f"click {x} {y}"); time.sleep(.6); ok("an agent can't connect", not r.seen, r.seen)
    r.state = (0x1925B, 2, 3, 0xFF); press(1); ok("a stuck Eilik is recognized", until("stuck in update mode"), read()); ok("and gets nothing but the question", set(r.seen) == {1}, r.seen); r.state = (0x3E9388, 1, 0, 0xFE); press(1); ok("another robot is refused", until("different robot model") and set(r.seen) == {1}, read())
    r.silent = True; press(1); ok("a silent device is left alone", until("didn't answer like Eilik") and set(r.seen) == {1}, read()); r.silent = False; r.state = (0x1925B, 13, 0, 0xFE)
    press(1); ok("connects", until("link 2") and until("Connected."), read()); time.sleep(3); n0 = r.seen.get(0xA4, 0); t = time.time(); time.sleep(4); fps = (r.seen.get(0xA4, 0) - n0) / (time.time() - t); ok(f"{fps:.1f} faces a second", fps > 5); ok("the arms came back from where they rest", all(LIM[i][0] <= v <= LIM[i][1] for i, v in r.pos.items()), r.pos)
    if PIC: agentctl.screenshot(PIC + "/eilik1.png")
    for i in (21, 22, 25, 27): press(i); time.sleep(1.2)
    ok(f"moods move and change him ({len(r.faces)} pictures)", len(r.faces) > (25 if sys.argv[1] == "--arm" else 12) and r.seen.get(0xA2, 0) > 40, (len(r.faces), r.seen)); press(11); time.sleep(.5); PIC and agentctl.screenshot(PIC + "/eilik2.png"); press(12); [q.cmd("send-key", keys=[{"type": "qcode", "data": k}]) or time.sleep(.1) for k in "clawd"]; time.sleep(1.5); PIC and agentctl.screenshot(PIC + "/eilik3.png")
    press(1); ok("lets him go", until("himself again"), read()); ok("arms back in the middle, his screen given back last", set(r.pos.values()) == {1500} and r.last == 0xA6, (r.pos, r.last)); press(1); until("Connected."); w = [w for w in c("windows")["result"] if "Eilik" in w["title"]][0]; time.sleep(1); c(f"close {w['id']}", 20); time.sleep(1); ok("closing the window lets him go too", r.last == 0xA6 and set(r.pos.values()) == {1500}, (r.pos, r.last)); ok("nothing forbidden, nothing too fast, nothing too far", not r.err, sorted(set(r.err))); ok("Tandem is fine", c("ping")["ok"])
finally: r.go = False; vm.kill(); vm.wait()
print("sent:", {hex(k): v for k, v in r.seen.items()}); print("failed:", bad); sys.exit(bad > 0)
