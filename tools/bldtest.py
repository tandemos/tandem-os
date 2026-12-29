#!/usr/bin/env python3
"""The Bootloader Desktop on a drive without Tandem, next to one that has it: look around, then put Tandem back. usage: bldtest.py --arm|--uefi [picture folder] [full]"""
import hashlib, os, socket, subprocess, sys, tempfile, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl, pointertest as pt
mode = sys.argv[1]; P = sys.argv[2] if len(sys.argv) > 2 else None; D = tempfile.mkdtemp(dir="build"); bad = 0; buf = b""; s = None; slow = mode != "--arm"; HD = D + "/disk.img"; RE = "build/tandem-usb.img"
f = "BOOTX64" if slow else "BOOTAA64"; open(D + "/note.txt", "w").write("a file of mine\n" * 3); big = D + "/room"; open(big, "wb").truncate((60 if "full" in sys.argv else 260) << 20)
subprocess.run([sys.executable, "tools/mkfat.py", HD, f"EFI/BOOT/{f}.EFI=build/ccl/{f}.EFI", f"NOTE.TXT={D}/note.txt", f"ROOM.BIN={big}"], check=True, stdout=subprocess.DEVNULL)
FULL = "full" in sys.argv
if not FULL:                                                                 # delete ROOM.BIN from the FAT16 disk: now there is room
    import struct; b = bytearray(open(HD, "rb").read()); spc, rsv, nf, nroot = b[13], *struct.unpack_from("<HBH", b, 14); fsz = struct.unpack_from("<H", b, 22)[0]; r = (rsv + nf * fsz) * 512
    e = next(i for i in range(r, r + nroot * 32, 32) if b[i:i + 11] == b"ROOM    BIN"); cl = struct.unpack_from("<H", b, e + 26)[0]; b[e] = 0xE5
    while 2 <= cl < 0xFFF0:
        nx = struct.unpack_from("<H", b, rsv * 512 + cl * 2)[0]
        for k in range(nf): struct.pack_into("<H", b, (rsv + k * fsz) * 512 + cl * 2, 0)
        cl = nx
    open(HD, "wb").write(b)
def ok(n, v, more=b""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-400:], flush=True)
def rd(want, t=30, frm=0):
    global buf; e = time.time() + t
    while time.time() < e:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        if buf.find(want, frm) >= 0: return True
    return False
def pic(n):
    if P: agentctl.screenshot(f"{P}/{n}.png")
def key(b, w=.5): s.sendall(b); time.sleep(w * (2 if slow else 1))
def typed(t): [key(bytes([ch]), .06) for ch in t.encode()]; key(b"\r", .7)
h = lambda p: hashlib.sha256(open(p, "rb").read()).hexdigest(); was = h(RE)
extra = f"-drive if=none,id=resc,format=raw,file={RE},snapshot=on -device virtio-blk-pci,drive=resc"; vm = subprocess.Popen(["./run.sh", mode, "--headless", "--installed"], env=dict(os.environ, TANDEM_DISK=HD, QEMU_EXTRA=extra), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    while not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), 2)
        except OSError: time.sleep(.2)
    s.settimeout(.3); ok("Clawd is alone", rd(b"alone and confused", 90), buf); at = len(buf); ok("and builds a desktop by himself", rd(b"bootloader desktop. Tandem is gone", 60, at), buf); time.sleep(2.5); pic("bld0")
    key(b"3"); typed("help"); typed("whereami"); typed("ls"); typed("cat note.txt"); typed("drives"); typed("rm -rf /"); pic("bld-term"); key(b"\x1b", 2.5)
    key(b"2"); key(b"\r"); pic("bld-files"); key(b"\x1b", 2.5); key(b"4", 1); pic("bld-snake"); key(b"\x1b", 2.5); key(b"5"); pic("bld-diary"); key(b"\x1b", 2.5); ok("the windows open", all(x in buf + (rd(b"diary", 2) and buf or b"") for x in (b"opened Terminal", b"opened Files", b"opened Snake", b"opened Clawd's diary")), buf[at:])
    q = pt.Qmp(); at = len(buf); W, H = (1280, 800) if slow else (1024, 768); W, H = [int(x) for x in open(agentctl.screenshot(D + "/s.ppm") or D + "/s.ppm", "rb").read(20).split()[1:3]] if False else (W, H)
    from struct import unpack
    agentctl.screenshot(D + "/s.png"); W, H = unpack(">II", open(D + "/s.png", "rb").read(24)[16:24]); x, y = (W - (7 * 66 + 14)) // 2 + 12 + 27, H - 84 + 36
    q.abs(x, y, W, H); time.sleep(.8); pic("bld-mouse"); q.btn(True); time.sleep(.3); q.btn(False); ok("the mouse works", rd(b"opened Put Tandem back", 10, at), buf[at:]); time.sleep(.6); pic("bld-fix")
    at = len(buf); key(b"\r", .1); time.sleep(.5); pic("bld-copy")
    if FULL: ok("a full drive: says it didn't work", rd(b"could not be put back", 60, at), buf[at:]); time.sleep(1); pic("bld-full"); vm.kill(); vm.wait(); raw = open(HD, "rb").read(); ok("and leaves no kernel that looks whole", (b"TKX64   EFI" if slow else b"TKAA64  EFI") not in raw); raise SystemExit(bad > 0)
    ok("puts Tandem back", rd(b"Tandem is back", 400, at), buf[at:]); time.sleep(1.5); pic("bld-back")
    at = len(buf); key(b"\r"); ok("and Tandem starts", rd(b'"event":"ready"', 120, at), buf[at:]); ok("Clawd remembers something", b"something happened. He isn" in buf[at:], buf[at:]); s.close(); time.sleep(.5); time.sleep(2.5); pic("bld-tandem"); time.sleep(4); pic("bld-tired"); agentctl.command("click %d %d" % (W // 2, H // 2 + 80)); time.sleep(14); pic("bld-tired2"); r = agentctl.command("exec linux status", 30).get("result", ""); ok("with everything it had, Linux too", "isn't running" in r, r); ok("from the repaired drive", "Tandem" in agentctl.command("exec uname -a", 30).get("result", ""))
finally:
    vm.kill(); vm.wait()
    if FULL: subprocess.run(["rm", "-r", D])
ok("the other drive wasn't changed", h(RE) == was); a = b"a file of mine\n" * 3; raw = open(HD, "rb").read(); ok("my own file is still there", a in raw); ok("and the note he left himself is gone", b"DEJAVU  TXT" not in raw); subprocess.run(["rm", "-r", D])
print("failed:", bad); sys.exit(bad > 0)
