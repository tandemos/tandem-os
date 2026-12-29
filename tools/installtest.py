#!/usr/bin/env python3
"""Installs Tandem on an empty disk in a virtual machine, starts from it, and checks that files survive.
usage: installtest.py OUTDIR --utm|--arm|--usb|--uefi [next|order|mac] [4096]     (starts its own machines; TANDEM_PORT picks the ports)
  next: install into free space on a disk with other systems, and check that nothing else on it changed
  order: the firmware's boot order, on the disk that "next keep" leaves in OUTDIR
  mac: the same on a disk made by macOS, which then checks it (needs a Mac)
  4096: on a disk with 4096-byte blocks, like the ones in T2 Macs"""
import hashlib, os, re, struct, subprocess, sys, tempfile, time, uuid, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agentctl, pointertest as pt
out, mode = os.path.abspath(sys.argv[1]), sys.argv[2]
c = agentctl.command; HD, OTHER = out + "/target.img", out + "/bystander.img"; bad = 0; vm = None
SEC = 4096 if "4096" in sys.argv else 512; MB = (1 << 20) // SEC; ESP, FIL0, SLOT = MB, 257 * MB, 64 * MB
if SEC == 4096: os.environ["TANDEM_DISKDEV"] = "nvme,serial=tandem,logical_block_size=4096,physical_block_size=4096"
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
def check(n, ok, *i):
    global bad; bad += not ok; print("PASS" if ok else "FAIL", n, *([] if ok else i), flush=True)
def sh(x): return c("exec " + x)["result"]
def boot(*a):
    global vm, q, W, H
    e = dict(os.environ, TANDEM_DISK=HD, QEMU_EXTRA=f"-drive if=none,id=by,format=raw,file={OTHER} -device virtio-blk-pci,drive=by" + (" -device qemu-xhci,id=tx -device usb-tablet,bus=tx.0" if mode == "--uefi" and "--installed" not in a else ""))
    vm = subprocess.Popen(["./run.sh", mode, "--headless", *a], env=e, stdout=open(out + "/qemu.log", "a"), stderr=subprocess.STDOUT)
    W, H = pt.wait_ready(120)["screen"]; q = pt.Qmp()
def stop(): vm.kill(); vm.wait(); time.sleep(.5)
def controls(): return {int(m[0]): (int(m[1]) + int(m[3]) // 2, int(m[2]) + int(m[4]) // 2) for m in re.findall(r"control (\d+) at (\d+),(\d+) size (\d+)x(\d+)", c("read install")["result"])}
def press(x, y): q.abs(x, y, W, H); time.sleep(.2); q.btn(True); time.sleep(.2); q.btn(False); time.sleep(.6)
def keys(s):
    for k in s: q.cmd("send-key", keys=[{"type": "qcode", "data": k}]); time.sleep(.15)
    time.sleep(.4)
def pick():                                             # the target's Choose button; the list also has the bystander and the boot drive
    for w in c("windows")["result"]: c(f"close {w['id']}")
    c("open install"); time.sleep(.6)
    rows = sh("disks").splitlines(); i = [k for k, r in enumerate(rows) if "2.1 GB" in r][0]
    return rows, 10 + i
def gpt(path):
    f = open(path, "rb"); size = os.path.getsize(path) // SEC; r = []
    for at in (1, size - 1):
        f.seek(at * SEC); h = bytearray(f.read(92))
        if h[:8] != b"EFI PART": return None
        want = struct.unpack_from("<I", h, 16)[0]; h[16:20] = b"\0" * 4; my, alt, lo, hi = struct.unpack_from("<QQQQ", h, 24); el, n, sz, ec = struct.unpack_from("<QIII", h, 72)
        f.seek(el * SEC); e = f.read(n * sz)
        if zlib.crc32(h) != want or zlib.crc32(e) != ec or my != at or alt != size - at or hi >= size - 1 - 16384 // SEC: return None
        r.append([struct.unpack_from("<QQ", e, i * 128 + 32) for i in range(n) if any(e[i * 128:i * 128 + 16])])
    return r[0] if r[0] == r[1] else None
def slots():                                            # {slot: save number}
    f = open(HD, "rb"); r = {}
    for i in (0, 1):
        f.seek((FIL0 + i * SLOT) * SEC); h = f.read(20)
        if h[:8] == b"TANDFILE": r[i] = struct.unpack_from("<I", h, 12)[0]
    return r

def macdisk():
    """a disk macOS made, with free space macOS made: Tandem goes next to it, and macOS checks it afterwards"""
    R = lambda *a: subprocess.run(a, capture_output=True, text=True); dmg = out + "/mac.dmg"; mnt = tempfile.mkdtemp()     # macOS won't mount on a folder of some external drives
    if os.path.exists(dmg): os.remove(dmg)
    def attach():
        r = R("hdiutil", "attach", "-nobrowse", "-mountpoint", mnt, dmg).stdout; global store; store = re.search(r"(/dev/disk\d+s\d+)\s+(Apple_APFS|7C3457EF)", r)[1]; return re.search(r"/dev/disk\d+", store)[0]
    R("hdiutil", "create", "-size", "3g", "-layout", "GPTSPUD", "-fs", "APFS", "-volname", "MacTest", dmg); d = attach()
    for i in range(20): open(f"{mnt}/file{i}", "wb").write(os.urandom(5 << 20))
    sums = [hashlib.sha256(open(f"{mnt}/file{i}", "rb").read()).hexdigest() for i in range(20)]
    r = R("diskutil", "apfs", "resizeContainer", store, "1500m"); check("macOS made room", r.returncode == 0, r.stdout[-300:], r.stderr); R("hdiutil", "detach", d)
    os.rename(dmg, HD); boot("--disk"); rows = []
    for w in c("windows")["result"]: c(f"close {w['id']}")
    c("open install"); time.sleep(.6); rows = sh("disks").splitlines(); press(*controls()[10 + [k for k, r in enumerate(rows) if "3.2 GB" in r][0]]); k = controls(); agentctl.screenshot(out + "/m1.png")
    check("offered next to a real macOS partition", 6 in k and any("macOS" in r for r in rows), rows, k); press(*k[6]); t = time.time(); s = ""
    while time.time() - t < 120 and "Installed." not in s and "failed" not in s: time.sleep(.5); s = sh("disks")
    check("installs", "Installed." in s, s); stop(); boot("--installed"); s = sh("disks"); check("Tandem starts", "Running from an installed disk" in s, s); sh("mkdir /Kept"); sh("sync"); stop()
    os.rename(HD, dmg); d = attach()
    check("every file is the same", sums == [hashlib.sha256(open(f"{mnt}/file{i}", "rb").read()).hexdigest() for i in range(20)])
    r = R("diskutil", "verifyDisk", d); print(r.stdout); check("macOS says the partition table is fine", r.returncode == 0 and "appears to be OK" in r.stdout, r.stdout, r.stderr)
    r = R("diskutil", "verifyVolume", store); check("macOS says its volume is fine", r.returncode == 0, r.stdout[-400:]); print(R("diskutil", "list", d).stdout)
    R("hdiutil", "detach", d); os.remove(dmg)

def nextto():
    """a disk with four partitions, a small gap and a big one"""
    G = lambda s: uuid.UUID(s).bytes_le; size = 3072 * MB; parts = [("C12A7328-F81F-11D2-BA4B-00A0C93EC93B", 1, 200), ("7C3457EF-0000-11AA-AA11-00306543ECAC", 201, 900), ("0FC63DAF-8483-4772-8E79-3D69D8477DE4", 1111, 400), ("EBD0A0A2-B9E5-4433-87C0-68B6B72699C7", 2511, 560)]
    global gpts
    def make(full=False, spoil=False):
        ent = bytearray(16384); dg = uuid.uuid4().bytes_le; last = size - 2 - 16384 // SEC
        for i, (t, at, n) in enumerate(parts):
            if full and i == 2: n = 1300
            if spoil and i == 2: at -= 50           # overlaps the one before
            struct.pack_into("<16s16sQQQ", ent, i * 128, G(t), uuid.uuid4().bytes_le, at * MB, (at + n) * MB - 1, i << 60); ent[i * 128 + 56:i * 128 + 64] = "Sys".encode("utf-16-le") + bytes([48 + i, 0])
        with open(HD, "wb") as f:
            f.truncate(size * SEC); m = bytearray(512); struct.pack_into("<BBBBBBBBII", m, 446, 0, 0, 2, 0, 0xEE, 255, 255, 255, 1, size - 1); m[510:] = b"\x55\xaa"; m[:4] = b"MBR!"; f.write(m)
            for my, alt, el in ((1, size - 1, 2), (size - 1, 1, size - 1 - 16384 // SEC)):
                h = bytearray(92); struct.pack_into("<8sIIIIQQQQ16sQIII", h, 0, b"EFI PART", 0x10000, 92, 0, 0, my, alt, 2 + 16384 // SEC, last, dg, el, 128, 128, zlib.crc32(ent)); struct.pack_into("<I", h, 16, zlib.crc32(h)); f.seek(el * SEC); f.write(ent); f.seek(my * SEC); f.write(h)
            for _, at, n in parts:                      # recognisable contents at both ends of every partition, and in the gaps' edges
                f.seek((at << 20)); f.write(os.urandom(3 << 20)); f.seek((at + n - 3) << 20); f.write(os.urandom(3 << 20))
        return ent, dg
    def digest(ranges):
        r = []; f = open(HD, "rb")
        for a, z in ranges:
            f.seek(a); h = hashlib.sha256()
            while f.tell() < z: h.update(f.read(min(1 << 22, z - f.tell())))
            r.append(h.hexdigest())
        return r
    GAP = 1511 * MB; e16 = 16384 // SEC
    rest = [(0, SEC), ((2 + e16) * SEC, GAP * SEC), ((GAP + 384 * MB) * SEC, (size - 1 - e16) * SEC)]
    def offered():
        boot("--disk"); rows, b = [], None
        for w in c("windows")["result"]: c(f"close {w['id']}")
        c("open install"); time.sleep(.6); rows = sh("disks").splitlines(); press(*controls()[10 + [k for k, r in enumerate(rows) if "3.2 GB" in r][0]]); return rows, controls()
    make(full=True); rows, k = offered(); check("not offered when there's no room", 6 not in k and 4 in k, k, rows); agentctl.screenshot(out + "/n1-full.png"); stop()
    make(spoil=True); rows, k = offered(); check("not offered when partitions overlap", 6 not in k and 4 in k, k, rows); stop()
    ent, dg = make(); before = digest(rest)
    rows, k = offered(); check("offered when there is free space", 6 in k and any("macOS" in r and "Linux" in r and "1.0 GB unused" in r for r in rows), k, rows); agentctl.screenshot(out + "/n2-offer.png")
    c("click %d %d" % k[6]); time.sleep(.5); check("an agent can't start it", 6 in controls() and gpt(HD) and len(gpt(HD)) == 4)
    press(*k[6]); t = time.time(); s = ""
    while time.time() - t < 240 and "Installed." not in s and "failed" not in s: time.sleep(.5); s = sh("disks")
    check("installs", "Installed." in s, s); agentctl.screenshot(out + "/n3-done.png"); stop()
    check("NOT ONE BYTE of the rest of the disk changed", digest(rest) == before)
    f = open(HD, "rb"); f.seek(2 * SEC); e = f.read(16384); f.seek(SEC); h = f.read(92)
    check("the other partitions are listed exactly as before", e[:512] == ent[:512] and h[56:72] == dg and not any(e[768:]))
    g = gpt(HD); check("both partition tables are valid and the same", g and g[4:] == [(GAP, GAP + 256 * MB - 1), (GAP + 256 * MB, GAP + 384 * MB - 1)], g)
    boot("--installed"); s = sh("disks"); check("starts through the boot menu entry", "Running from an installed disk" in s, s)
    sh("mkdir /Kept"); r = sh("sync"); stop(); check("saving leaves the rest alone too", r.strip() == "saved" and digest(rest) == before)
    with open(HD, "r+b") as f: f.seek(2 * SEC); f.write(b"\0" * 4096)   # power lost while the main table was being written
    boot("--installed"); s = sh("ls /"); check("starts from the backup table, with the files", "Kept" in s, s); stop()

def bootorder():
    """the firmware's boot order; needs the disk that 'next keep' leaves in OUTDIR"""
    # ---- the firmware's boot order
    def ctl(k): w = [w for w in c("windows")["result"] if k in w["title"].lower()]; return {int(m[0]): (int(m[1]) + int(m[3]) // 2, int(m[2]) + int(m[4]) // 2) for m in re.findall(r"control (\d+) at (\d+),(\d+) size (\d+)x(\d+)", c(f"read {w[0]['id']}")["result"])} if w else {}
    order = lambda: [l for l in sh("bootorder").splitlines() if l[:1].isdigit()]; top = lambda: "this Tandem" in order()[0]; end = lambda: "this Tandem" in order()[-1]
    def settings():
        for w in c("windows")["result"]: c(f"close {w['id']}")
        c("open settings"); time.sleep(.8); c("click %d %d" % ctl("settings")[105]); time.sleep(.5); return ctl("settings")
    boot("--installed"); sh("setup skip"); o = order(); check("lists the firmware's systems", len(o) > 1 and any("this Tandem" in l for l in o), o); was = sorted(l.split(". ", 1)[1] for l in o)
    r = sh("bootorder first"); check("an agent can't change it in the Terminal", "keyboard" in r and order() == o, r)
    t = time.time(); k = {}; already = top()          # some firmware puts a new entry first by itself: then there is nothing to ask yet
    while time.time() - t < (45 if already else 90) and not k: time.sleep(1); k = ctl("boot order")
    check("doesn't ask when it's first already" if already else "it asks by itself", not k if already else 1 in k and 2 in k, c("windows")["result"], order())
    if k: agentctl.screenshot(out + "/n5-ask.png"); c("click %d %d" % k[1]); time.sleep(.5); check("an agent can't answer", order() == o, order()); press(*k[1]); check("one click, and Tandem is first", top(), order()); agentctl.screenshot(out + "/n6-done.png")
    k = settings(); check("Settings has the switch", 62 in k, k); agentctl.screenshot(out + "/n4-settings.png"); b = order(); c("click %d %d" % k[62]); time.sleep(.6); check("an agent can't click it", order() == b, order())
    press(*k[62]); check("the switch puts it last", end() and not top(), order()); press(*k[62]); check("and first again", top(), order()); same = sorted(l.split(". ", 1)[1] for l in order()); check("no system got lost", same == was, same, was)
    sh("sync"); stop(); os.environ["TANDEM_ORDER"] = "1"; boot("--installed"); check("the firmware starts Tandem first, by its own order", top(), order()); k = settings(); press(*k[62]); check("last again", end(), order()); sh("sync"); stop(); del os.environ["TANDEM_ORDER"]
    boot("--installed"); check("another system is first now", not top(), order()); time.sleep(45 if mode == "--uefi" else 22); k = ctl("boot order"); check("now it asks" if already else "and it never asks again", 1 in k if already else not k, c("windows")["result"])
    if k: press(*k[1]); check("one click, and Tandem is first", top(), order())
    stop()

try:
    if "mac" in sys.argv: open(OTHER, "wb").truncate(700 << 20); macdisk(); raise SystemExit(bad > 0)
    if "order" in sys.argv: bootorder(); raise SystemExit(bad > 0)
    if "next" in sys.argv: open(OTHER, "wb").truncate(700 << 20); nextto(); raise SystemExit(bad > 0)
    with open(OTHER, "wb") as f: f.write(os.urandom(1 << 20)); f.truncate(700 << 20)
    byst = zlib.crc32(open(OTHER, "rb").read())
    with open(HD, "wb") as f: f.write(b"precious" * 9000); f.truncate(2 << 30)
    precious = open(HD, "rb").read(1 << 20)
    clean = lambda: open(HD, "rb").read(1 << 20) == precious
    # ---- live
    boot("--disk")
    rows, b = pick(); check("lists the disks, and doesn't call a used one empty", any("NVMe SSD, 2.1 GB: has something" in r for r in rows), rows)
    check("knows which drive it started from", any("running from this one" in r for r in rows) and "live" in rows[-1], rows)
    agentctl.screenshot(out + "/1-list.png")
    c("click %d %d" % controls()[b]); time.sleep(.4); check("an agent can't choose a disk", 4 not in controls(), controls())
    press(*controls()[b]); k = controls(); check("a person can", 4 in k, k)
    press(*k[4]); check("nothing happens without typing ERASE", 4 in controls() and clean())
    c("type ERASE"); c("key E"); press(*k[4]); check("an agent can't type ERASE", 4 in controls() and clean())
    keys("eras"); press(*k[4]); check("nor is half of it enough", 4 in controls() and clean())
    keys("erase"); agentctl.screenshot(out + "/2-confirm.png"); sh("disks")
    c("click %d %d" % k[4]); time.sleep(.5); check("an agent can't press the button after a person typed it", 4 in controls() and clean())
    q.abs(*k[4], W, H); time.sleep(.2); q.btn(True); time.sleep(.05); q.btn(False); t = time.time(); shot = 0
    while time.time() - t < 240:
        s = sh("disks")
        m = re.search(r"Installing: (\d+)%", s)
        if m and int(m[1]) < 40 and not shot: shot = 1; r = c("reboot"); check("refuses to restart while installing", not r["ok"], r); agentctl.screenshot(out + "/3-writing.png")
        if "Installed." in s or "failed" in s: break
        time.sleep(.5)
    check(f"installs ({time.time() - t:.0f} s)", "Installed." in s, s); agentctl.screenshot(out + "/4-done.png")
    check("the partition table is valid", gpt(HD) == [(ESP, FIL0 - 1), (FIL0, FIL0 + 2 * SLOT - 1)], gpt(HD))
    img = open("build/iso/EFI/CCL.IMG", "rb").read(); f = open(HD, "rb"); f.seek(ESP * SEC); cp = f.read(len(img)); check("the copy is exact", cp == img if SEC == 512 else cp[4096:] == img[4096:])
    stop()
    # ---- installed
    boot("--installed"); s = sh("disks"); check("starts from the disk", "Running from an installed disk" in s, s)
    check("programs came along", "hello.exe" in sh("ls /Programs"), sh("ls /Programs"))
    sh("cd /Users/clawd/Documents"); c("style KDE"); sh("mkdir /Projects")
    c("open terminal"); time.sleep(.3); c("type cd /Projects\\necho first version > plan.txt\\nrm /Users/clawd/Documents/ideas.txt\\n"); time.sleep(.5)
    r = sh("sync"); check("saves", r.strip() == "saved", r)
    c("type echo second version > plan.txt\\n"); a = slots(); t = time.time()
    while slots() == a and time.time() - t < 30: time.sleep(.5)
    time.sleep(1); check("saves by itself", slots() != a, a); agentctl.screenshot(out + "/5-installed.png")
    stop()                                              # like pulling the plug
    boot("--installed"); r = sh("cat /Projects/plan.txt"); check("files survive a power cut", r.strip() == "second version", r)
    r = sh("ls /Users/clawd/Documents"); check("deleted files stay deleted", "ideas" not in r and "agents.txt" in r, r)
    check("settings survive", c("state")["result"]["style"] == "KDE", c("state"))
    c("open terminal"); time.sleep(.3); c("type cd /Projects\\necho third version > plan.txt\\n"); time.sleep(.4)
    try: c("poweroff")
    except (TimeoutError, OSError): pass
    vm.wait(30); time.sleep(.5); s = slots(); check("saves when it's turned off", len(s) == 2, s)
    # ---- a damaged save
    new = max(s, key=s.get)
    with open(HD, "r+b") as f: f.seek((FIL0 + new * SLOT) * SEC + 4096 + 300); f.write(b"\xff" * 64)
    boot("--installed"); r = sh("cat /Projects/plan.txt"); check("a damaged save falls back to the one before", r.strip() == "second version", r)
    sh("mkdir /Again"); sh("sync"); s2 = slots(); check("and the good one isn't overwritten", s2[1 - new] == s[1 - new] and s2[new] >= s[new], s, s2)
    stop()
    # ---- update from the stick
    with open(HD, "r+b") as f: f.seek(ESP * SEC + (8 << 20)); f.write(b"\0" * (4 << 20))
    boot("--disk"); rows, b = pick(); check("recognises an installed Tandem", any("2.1 GB: has Tandem" in r for r in rows), rows)
    check("the live desktop ignores the disk's files", "/Projects" not in sh("ls /") and "Projects" not in sh("ls /"), sh("ls /"))
    press(*controls()[b]); k = controls(); agentctl.screenshot(out + "/6-update.png")
    c("click %d %d" % k[5]); time.sleep(.5); check("an agent can't update it", 5 in controls())
    press(*k[5]); t = time.time()
    while time.time() - t < 240 and "Installed." not in sh("disks"): time.sleep(.5)
    f = open(HD, "rb"); f.seek(ESP * SEC); check("updates", f.read(len(img))[4096:] == img[4096:])
    stop(); boot("--installed"); r = sh("cat /Projects/plan.txt") + sh("ls /"); check("and keeps the files", "second version" in r and "Again" in r, r)
    check("other disks were left alone", zlib.crc32(open(OTHER, "rb").read()) == byst)
finally:
    if vm and vm.poll() is None: stop()
    for p in (HD, OTHER) if not {"keep", "order"} & set(sys.argv) else ():
        if os.path.exists(p): os.remove(p)
sys.exit(bad > 0)
