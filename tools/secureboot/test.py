#!/usr/bin/env python3
"""Tries Tandem on a virtual PC with Secure Boot on. usage: test.py KEYFOLDER VIRT-FW-VARS SIGNED.iso NORMAL.iso [picture folder]"""
import os, re, shutil, socket, subprocess, sys, tempfile, threading, time
K, FW, signed, normal = sys.argv[1:5]; P = sys.argv[5] if len(sys.argv) > 5 else None; Q = "/opt/homebrew/share/qemu"; D = tempfile.mkdtemp(dir="build"); res = {}
subprocess.run([FW, "-i", Q + "/edk2-i386-vars.fd", "-o", D + "/nomok.fd", "--enroll-redhat", "--secure-boot"], check=True, capture_output=True)
subprocess.run([FW, "-i", D + "/nomok.fd", "-o", D + "/mok.fd", "--add-mok", "605dab50-e046-4300-abb6-3dd810dd8b23", K + "/secureboot.crt"], check=True, capture_output=True)
def broken(find, name):                                          # one letter changed inside a signed program
    b = bytearray(open(signed, "rb").read()); i = b.find(find); assert i > 0, find
    while i > 0: b[i] ^= 1; i = b.find(find)
    open(f"{D}/{name}.iso", "wb").write(b); return f"{D}/{name}.iso"
def run(name, iso, vars_, want, port, t=100, no=b""):
    v = f"{D}/{name}.fd"; shutil.copy(vars_, v)
    vm = subprocess.Popen(["qemu-system-x86_64", "-machine", "q35,smm=on", "-global", "driver=cfi.pflash01,property=secure,value=on", "-cpu", "Haswell-noTSX", "-m", "2048", "-vga", "std", "-display", "none", "-net", "none",
        "-drive", f"if=pflash,format=raw,readonly=on,file={Q}/edk2-x86_64-secure-code.fd", "-drive", f"if=pflash,format=raw,file={v}", "-cdrom", iso, "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on", "-monitor", f"tcp:127.0.0.1:{port + 1},server=on,wait=off"], stderr=subprocess.DEVNULL)
    buf = b""; e = time.time() + t; s = None; ok = False
    try:
        while not s and time.time() < e:
            try: s = socket.create_connection(("127.0.0.1", port), 2)
            except OSError: time.sleep(.2)
        s.settimeout(.5)
        while time.time() < e:
            try: buf += s.recv(65536)
            except socket.timeout: pass
            if want and want in buf: ok = True; break
        if not want: ok = no not in buf
        time.sleep(1)
        if P: m = socket.create_connection(("127.0.0.1", port + 1)); time.sleep(.3); m.sendall(f"screendump {os.path.abspath(P)}/sb-{name}.ppm\n".encode()); time.sleep(1.2); m.close()
    finally: vm.kill(); vm.wait()
    res[name] = ok; open(f"{D}/{name}.log", "wb").write(buf); print("PASS" if ok else "FAIL", name, "" if ok else re.sub(rb"\x1b\[[0-9;=]*[A-Za-z]", b"", buf)[-500:], flush=True)
T = [("trusted-key-starts-Tandem", signed, D + "/mok.fd", b'"event":"ready"', 0, 100, b""), ("unsigned-Tandem-is-refused", normal, D + "/nomok.fd", None, 10, 45, b"[ccl]"), ("without-the-key-it-asks", signed, D + "/nomok.fd", None, 20, 45, b"[ccl]"),
     ("changed-bootloader-is-refused", broken(b"the Tandem OS bootloader", "ccl"), D + "/mok.fd", None, 30, 45, b"[ccl]"), ("changed-kernel-is-refused", broken(b"Tandem agent protocol", "tk") if open(signed, "rb").read().find(b"Tandem agent protocol") > 0 else broken(b"Ooh, a cozy house game!", "tk"), D + "/mok.fd", None, 40, 60, b'"event":"ready"')]
th = [threading.Thread(target=run, args=(n, i, v, w, 7200 + p, t, no)) for n, i, v, w, p, t, no in T]; [x.start() for x in th]; [x.join() for x in th]
shutil.rmtree(D); print("failed:", sum(not v for v in res.values())); sys.exit(not all(res.values()))
