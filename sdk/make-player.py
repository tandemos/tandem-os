#!/usr/bin/env python3
"""One web page with a Tandem app in it, to play without Tandem: make-player.py [APP.TAP] OUT.html (without an app: a player you drop .tap files on)
OUT.js: only the script, for a page of a website with <canvas id=c data-tap=FILE.TAP>, <button id=play> and <p id=say>."""
import base64, os, re, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); t = open(R + '/build/ccl/font.h').read(); t = t[t.index('{'):]; font = bytes(int(x, 0) & 255 for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', t)[:4096])
p = open(R + '/sdk/player.html').read().replace('@FONT@', base64.b64encode(font).decode())
if len(sys.argv) > 2: p = p.replace('TAP="@TAP@"', 'TAP="' + base64.b64encode(open(sys.argv[1], 'rb').read()).decode() + '"')
if sys.argv[-1].endswith('.js'): p = p[p.index('<script>') + 8:p.index('</script>')].strip() + '\n'
open(sys.argv[-1], 'w').write(p); print(sys.argv[-1], len(p) // 1024, 'KiB')
