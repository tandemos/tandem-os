#!/usr/bin/env python3
"""agentctl - drive Tandem OS from the host.

Tandem OS listens for agent commands on its COM1 serial port. run.sh tells QEMU to expose
COM1 as TCP 127.0.0.1:4555 and the QEMU monitor as 127.0.0.1:4556 (used for screenshots).

  python3 tools/agentctl.py state
  python3 tools/agentctl.py open terminal
  python3 tools/agentctl.py type 'launchctl list\\n'
  python3 tools/agentctl.py exec ps
  python3 tools/agentctl.py screenshot shot.png
"""
import json, os, socket, struct, sys, time, zlib

HOST = os.environ.get("TANDEM_HOST", "127.0.0.1")
PORT = int(os.environ.get("TANDEM_PORT", "4555"))
SERIAL = int(os.environ.get("TANDEM_SERIAL_PORT", PORT))
MONITOR = int(os.environ.get("TANDEM_MONITOR_PORT", PORT + 1))


def command(cmd, timeout=None):
    """Send one command line, return the parsed JSON reply."""
    timeout = timeout or (25.0 if cmd.startswith("exec ") else 6.0)   # programs may run for up to 15 s
    with socket.create_connection((HOST, SERIAL), timeout=timeout) as s:
        s.settimeout(0.3)
        # 0x1D (Ctrl-]) frames an agent line: UEFI-hosted builds receive serial input through the
        # firmware keyboard, and use the prefix to tell agent commands from typing. Bare-metal ignores it.
        s.sendall(b"\x1d" + (cmd.strip() + "\r\n").encode("latin-1", "replace"))
        buf, end = b"", time.time() + timeout
        while time.time() < end:
            try:
                chunk = s.recv(65536)
                if not chunk:
                    break
                buf += chunk
            except socket.timeout:
                pass
            for line in buf.split(b"\n"):
                line = line.strip()
                if line.startswith(b'{"ok"'):
                    try:
                        return json.loads(line.decode("latin-1"))
                    except json.JSONDecodeError:
                        pass
    raise TimeoutError("no reply from Tandem OS (is QEMU running via run.sh?)")


def _png(w, h, rgb):
    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def screenshot(path):
    """Grab the screen through the QEMU monitor and save it as PNG."""
    ppm = path + ".ppm"
    with socket.create_connection((HOST, MONITOR), timeout=5) as s:
        s.settimeout(1)
        try:
            s.recv(4096)
        except socket.timeout:
            pass
        s.sendall(f"screendump {os.path.abspath(ppm)}\n".encode())
        time.sleep(0.8)
    for _ in range(20):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 100:
            break
        time.sleep(0.2)
    data = open(ppm, "rb").read()
    parts, i = [], 0
    while len(parts) < 4:
        while data[i:i + 1].isspace():
            i += 1
        j = i
        while not data[j:j + 1].isspace():
            j += 1
        parts.append(data[i:j]); i = j
    w, h = int(parts[1]), int(parts[2])
    rgb = data[i + 1:i + 1 + w * h * 3]
    open(path, "wb").write(_png(w, h, rgb))
    os.remove(ppm)
    return path


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(1)
    if sys.argv[1] == "screenshot":
        print(screenshot(sys.argv[2] if len(sys.argv) > 2 else "tandem.png"))
        sys.exit(0)
    reply = command(" ".join(sys.argv[1:]).replace("\\n", "\\n"))
    r = reply.get("result", reply.get("error"))
    print(r if isinstance(r, str) else json.dumps(r, indent=2))
    sys.exit(0 if reply.get("ok") else 1)
