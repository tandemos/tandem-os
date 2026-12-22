#!/usr/bin/env python3
"""find_tandem.py - list the Tandem computers broadcasting on this network, and how to connect to each.

Needs nothing but Python. Anything that knows Bonjour finds them too: dns-sd -B _mcp._tcp"""
import socket, struct, sys, time, urllib.request


def name(d, i):
    out, end, hops = [], None, 0
    while d[i]:
        if d[i] >= 0xC0:
            hops += 1
            if hops > 20: raise ValueError("bad name")
            end = end or i + 2
            i = (d[i] & 63) << 8 | d[i + 1]
            continue
        out.append(d[i + 1:i + 1 + d[i]].decode("utf-8", "replace")); i += 1 + d[i]
    return ".".join(out), end or i + 1


def parse(d):
    """-> {instance: (address, port, path)}"""
    qd, an, ns, ar = struct.unpack(">HHHH", d[4:12]); i = 12; srv, txt, addr = {}, {}, {}
    for _ in range(qd): i = name(d, i)[1] + 4
    for _ in range(an + ns + ar):
        n, i = name(d, i); ty, _, _, l = struct.unpack(">HHIH", d[i:i + 10]); i += 10
        if ty == 33: srv[n] = (struct.unpack(">H", d[i + 4:i + 6])[0], name(d, i + 6)[0])
        elif ty == 1 and l == 4: addr[n] = socket.inet_ntoa(d[i:i + 4])
        elif ty == 16:
            j, kv = i, {}
            while j < i + l: k, _, v = d[j + 1:j + 1 + d[j]].decode("utf-8", "replace").partition("="); kv[k] = v; j += 1 + d[j]
            txt[n] = kv
        i += l
    return {n.split("._mcp._tcp")[0]: (addr.get(h, h), p, txt[n].get("path", "/mcp")) for n, (p, h) in srv.items() if txt.get(n, {}).get("os") == "Tandem"}


def find(seconds=2.0, to=("224.0.0.251", 5353)):
    q = struct.pack(">HHHHHH", 7, 0, 1, 0, 0, 0) + b"\x04_mcp\x04_tcp\x05local\0" + struct.pack(">HH", 12, 1)
    found, end = {}, time.time() + seconds
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255); s.settimeout(0.3); s.sendto(q, to); again = time.time() + seconds / 2
        while time.time() < end:
            if again and time.time() > again: s.sendto(q, to); again = 0
            try: found.update(parse(s.recvfrom(9000)[0]))
            except socket.timeout: pass
            except (ValueError, IndexError, struct.error): pass
    try:                                               # one started here by run.sh, which the network can't see
        with urllib.request.urlopen("http://127.0.0.1:4777/", timeout=2) as r:
            if r.read(18) == b"This is Tandem OS ": found["Tandem OS (this computer)"] = ("127.0.0.1", 4777, "/mcp")
    except OSError: pass
    return found


if __name__ == "__main__":
    f = find()
    for n, (a, p, path) in f.items():
        print(f"{n}\n  claude mcp add --transport http tandem http://{a}:{p}{path}")
    if not f: print("No Tandem found. It has to be on the same network, with Broadcast on in Agent Bridge."); sys.exit(1)
