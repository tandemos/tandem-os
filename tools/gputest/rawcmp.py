# two raw RGBA pictures: a.raw b.raw width height out.ppm (both next to each other, and the differences)
import sys
a, b, w, h, o = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read(), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
if len(a) != w * h * 4 or len(b) != len(a): sys.exit(f"sizes: {len(a)} and {len(b)}, wanted {w * h * 4}")
m = [max(abs(a[i + k] - b[i + k]) for k in range(3)) for i in range(0, len(a), 4)]
n, big = sum(x > 2 for x in m), sum(x > 24 for x in m)
row = lambda p, y: b''.join(p[(y * w + x) * 4:(y * w + x) * 4 + 3] for x in range(w))
open(o, 'wb').write(b'P6 %d %d 255\n' % (w * 3, h) + b''.join(row(a, y) + row(b, y) + bytes(v for x in range(w) for v in [min(255, m[y * w + x] * 4)] * 3) for y in range(h)))
print(f"{w * h} pixels: {n} a bit different, {big} clearly"); sys.exit(big > w * h // 100 or len(set(b[i:i + 4] for i in range(0, len(b), 4))) < 20)
