#!/usr/bin/env python3
"""Tests the boot menu with a disk full of pretend systems. usage: ccltest.py --arm|--uefi|--usb [picture folder]"""
import os, re, socket, subprocess, sys, tempfile, time
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, "tools"); import agentctl
mode = sys.argv[1]; arm = mode == "--arm"; P = sys.argv[2] if len(sys.argv) > 2 else None; A = "aa64" if arm else "x64"; D = tempfile.mkdtemp(dir="build"); bad = 0
subprocess.run(["clang", f"--target={'aarch64' if arm else 'x86_64'}-unknown-windows", "-ffreestanding", "-fshort-wchar", "-fno-stack-protector", "-mno-stack-arg-probe", "-fno-builtin", "-O2", "-w", "-c", "tools/ccl/fake.c", "-o", D + "/f.o"], check=True)
subprocess.run(["tools/lld.sh", "link", "-subsystem:efi_application", "-entry:efi_main", "-nodefaultlib", f"-machine:{'arm64' if arm else 'x64'}", f"-out:{D}/f.efi", D + "/f.o"], check=True)
f = D + "/f.efi"; subprocess.run([sys.executable, "tools/mkfat.py", D + "/disk.img", f"EFI/Microsoft/Boot/bootmgfw.efi={f}", f"EFI/ubuntu/shim{A}.efi={f}", f"EFI/fedora/grub{A}.efi={f}", f"EFI/MyOwnOS/grub{A}.efi={f}", f"System/Library/CoreServices/boot.efi={f}", f"tools/memtest.efi={f}"], check=True, stdout=subprocess.DEVNULL)
def ok(n, v, more=b""):
    global bad; bad += not v; print("PASS" if v else "FAIL", n, "" if v else repr(more)[-500:], flush=True)
env = dict(os.environ, DISK="1", TANDEM_DISK=D + "/disk.img"); vm = subprocess.Popen(["./run.sh", mode, "--headless"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL); s = None; buf = b""
def rd(want, t=30, frm=0):
    global buf; e = time.time() + t
    while time.time() < e:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        i = buf.find(want, frm)
        if i >= 0: return i
    return -1
def key(b, w=.35): s.sendall(b); time.sleep(w)
def menu(frm=0, t=90): i = rd(b"[ccl] menu:", t, frm); rd(b" s\r", 3, i); return i, buf[i:].split(b"\r")[0].decode("latin-1")
UP, DOWN, RIGHT, LEFT = b"\x1b[A", b"\x1b[B", b"\x1b[C", b"\x1b[D"
def pic(n):
    if P: agentctl.screenshot(f"{P}/{n}.png")
try:
    while not s:
        try: s = socket.create_connection((agentctl.HOST, agentctl.SERIAL), 2)
        except OSError: time.sleep(.2)
    s.settimeout(.3); i, m = menu(); print("    ", m); num = lambda n: re.search(r"(\d+) " + re.escape(n) + ",", m)
    ok("finds every system", all(num(x) for x in ("Tandem OS", "macOS", "Windows", "Ubuntu", "Fedora", "MyOwnOS")), m); key(RIGHT, 1); pic("menu1")
    for n, p in (("Windows", b"\\EFI\\Microsoft\\Boot\\bootmgfw.efi"), ("Ubuntu", b"\\EFI\\ubuntu\\shim" + A.encode() + b".efi"), ("macOS", b"\\System\\Library\\CoreServices\\boot.efi")):
        at = len(buf); key(num(n)[1].encode(), .2); j = rd(b"HELLO-FROM", 12, at); time.sleep(.5); rd(b"~", .5); ok("starts " + n, j >= 0 and p.lower() in buf[j:j + 200].lower(), buf[at:]); time.sleep(3.6)
    key(b"c", .8); pic("custom1"); key(RIGHT); key(RIGHT)                            # starts by itself: the second one
    key(DOWN); key(RIGHT); key(DOWN); key(DOWN); key(RIGHT); key(DOWN); key(RIGHT); key(RIGHT); key(DOWN); key(DOWN); key(b"\r"); [key(b"\x08", .05) for _ in range(5)]; key(b"My computer", .5); key(b"\r")      # wait 5, blue, ocean, a title
    k = int(num("Windows")[1]); [key(DOWN, .15) for _ in range(k)]; key(RIGHT); key(DOWN); key(b"r"); [key(b"\x08", .05) for _ in range(12)]; key(b"Penguin land", .5); key(b"\r", .6); pic("custom2"); key(b"f", 2.5); pic("menu2")
    at = len(buf); n = len(re.findall(r"\d+ ", m)); [key(LEFT, .2) for _ in range(1)]; pic("restart"); key(b"\r"); i, m2 = menu(at); print("    ", m2)
    ok("remembers hiding", i >= 0 and "Windows" not in m2, m2); ok("remembers the new name", "Penguin land" in m2 and "Ubuntu" not in m2, m2); ok("remembers which one starts, and the time", re.search(r"default 2 in 5 s", m2), m2)
    time.sleep(1.2); pic("menu3"); at = len(buf); key(b"1", .2); j = rd(b'"event":"ready"', 60, at); ok("and Tandem still starts", j >= 0, buf[at:])
finally: vm.kill(); vm.wait(); subprocess.run(["rm", "-r", D])
print("failed:", bad); sys.exit(bad > 0)
