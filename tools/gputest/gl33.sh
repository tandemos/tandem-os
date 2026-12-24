#!/bin/bash
# OpenGL 3.3 and 2.1 with shaders: the scenes of gl33.h in Tandem (as a Windows program) and with this Mac's own OpenGL, compared.
cd "$(dirname "$0")/../.."; O=build/gputest; mkdir -p $O; [ "$1" = quick ] || tools/compat-host/build.sh || exit 1
clang --target=x86_64-pc-windows-gnu -O2 -w -ffreestanding -fno-builtin -mno-stack-arg-probe -c tools/gputest/gl33win.c -o $O/gl33.obj && tools/winlink.py $O/gl33.exe windows $O/gl33.obj && clang -O1 -w tools/gputest/gl33mac.c -framework OpenGL -o $O/gl33mac || exit 1
$O/gl33mac > $O/ga.raw 2> $O/gl33mac.log; cat $O/gl33mac.log; build/compat-host -ms 50000 $O/gl33.exe > $O/gb.raw 2> $O/gl33.log; echo "Tandem: exit $?"; tail -${2:-12} $O/gl33.log | cut -c1-260
python3 - $O <<'P'
import sys
O = sys.argv[1]; N = 160; Z = N * N * 4; a = open(O + '/ga.raw', 'rb').read(); b = open(O + '/gb.raw', 'rb').read(); bad = 0; rows = []; n = len(a) // Z
if len(b) != len(a): print('sizes', len(a) // Z, len(b) / Z); bad = 1
for s in range(min(n, len(b) // Z)):
    p, q = a[s * Z:s * Z + Z], b[s * Z:s * Z + Z]; m = [max(abs(p[i + k] - q[i + k]) for k in range(3)) for i in range(0, Z, 4)]; d, g = sum(x > 3 for x in m), sum(x > 24 for x in m); col = len(set(q[i:i + 4] for i in range(0, Z, 4))); f = g > 90 or d > 900 or col < 2; bad += f
    print('BAD ' if f else 'ok  ', ('3.3 scene %2d' % s) if s < 12 else ('2.1 scene %2d' % (s - 12)), '%5d a bit different, %5d clearly' % (d, g))
    for y in range(N - 1, -1, -2): rows.append(b''.join(p[(y * N + x) * 4:(y * N + x) * 4 + 3] for x in range(0, N, 2)) + b''.join(q[(y * N + x) * 4:(y * N + x) * 4 + 3] for x in range(0, N, 2)) + bytes(min(255, m[y * N + x] * 4) for x in range(0, N, 2) for _ in range(3)))
c = 4; h = N // 2; cols = [b''.join(rows[(k * c + j) * h + y] if (k * c + j) * h + y < len(rows) else bytes(h * 9) for j in range(c)) for k in range((min(n, len(b) // Z) + c - 1) // c) for y in range(h)]
open(O + '/gl33.ppm', 'wb').write(b'P6 %d %d 255\n' % (h * 3 * c, len(cols)) + b''.join(cols)); print(n, 'pictures,', bad, 'bad'); sys.exit(bad != 0)
P
