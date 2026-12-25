#!/usr/bin/env python3
"""Builds Tandem's own games: games/catch.s -> clawd-catch.nes, games/spin.s -> clawd-spin.sfc. usage: emu_games.py OUTDIR"""
import math, os, struct, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, R + "/tools"); import emu_asm
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
def tile(rows): rows = [r.ljust(8, ".")[:8] for r in rows]; return bytes(sum((c in "#o") << 7 - i for i, c in enumerate(r)) for r in rows) + bytes(sum((c in "+o") << 7 - i for i, c in enumerate(r)) for r in rows)
FONT = {"A": "0E1111111F1111", "C": "0E11101010110E", "D": "1E11111111111E", "E": "1F10101E10101F", "G": "0E11101713110F", "H": "1111111F111111", "L": "1010101010101F", "M": "111B1515111111", "O": "0E11111111110E", "R": "1E11111E141211",
        "T": "1F040404040404", "V": "11111111110A04", "W": "11111115151B11", "0": "0E11131519110E", "1": "040C040404040E", "2": "0E11010204081F", "3": "1F02040201110E", "4": "02060A121F0202", "5": "1F101E0101110E", "6": "0608101E11110E", "7": "1F010204080808", "8": "0E11110E11110E", "9": "0E11110F01020C"}
c = bytearray(8192)
def put(n, b): c[n * 16:n * 16 + 16] = b
for k, v in FONT.items(): put(ord(k), bytes(int(v[i:i + 2], 16) << 2 for i in range(0, 14, 2)) + bytes(9))
put(1, tile(["", "", "", "...#", "", "", "", ""])); put(2, tile(["+.+..+.+", "++++++++"] + ["########"] * 6)); put(3, tile(["########", "###+####", "########", "######+#"] * 2)); put(4, tile(["", ".++.++..", "+++++++.", "+++++++.", ".+++++..", "..+++...", "...+....", ""]))
BIG = ["......####################......", "......####################......", "......####################......", "......###++##########++###......", "......###++##########++###......", "..########++##########++########" [:32], "..##############################"[:32], "..############################..",
       "..############################..", "......####################......", "......####################......", "......####################......", ".......##.##........##.##.......", ".......##.##........##.##.......", ".......##.##........##.##.......", "................................"]
BIG[5] = "..############################.."; BIG[6] = BIG[5]
for i in range(8): put(0x10 + i, tile([r[i % 4 * 8:i % 4 * 8 + 8] for r in BIG[i // 4 * 8:i // 4 * 8 + 8]]))
put(0x18, tile(["..####..", ".##+###.", "######+#", "#+######", "####+###", "##+####+", ".######.", "..####.."]))
p = emu_asm.run(open(R + "/games/catch.s").read()); assert len(p) == 16384
open(out + "/clawd-catch.nes", "wb").write(b"NES\x1a" + bytes([1, 1, 0, 0]) + bytes(8) + p + c)
# --- SNES: LoROM, 32 KB
s = open(R + "/games/spin.s").read(); C = {".": 0, "#": 1, "k": 2, "g": 3, "s": 4}
art = ["ssssssssssssssss", "ssssssssssssssss", "sss##########sss", "sss##########sss", "sss#k######k#sss", "sss#k######k#sss", "s##############s", "s##############s", "sss##########sss", "sss##########sss", "ssss#s#ss#s#ssss", "ssss#s#ss#s#ssss", "gggggggggggggggg", "gggggggggggggggg", "ssssssssssssssss", "ssssssssssssssss"]
rgb = [(20, 18, 40), (217, 119, 87), (20, 18, 24), (90, 160, 90), (60, 70, 140)] + [(0, 0, 0)] * 11
s += "pal: .dw " + ",".join(str(r >> 3 | g >> 3 << 5 | b >> 3 << 10) for r, g, b in rgb) + "\nclawd: .db " + ",".join(str(C[ch]) for r in art for ch in r)
s += "\ntable: .dw " + ",".join(f"{round(math.cos(a * math.pi / 128) * z) & 65535},{round(math.sin(a * math.pi / 128) * z) & 65535}" for z in (320, 192, 640, 384) for a in range(256))
s += "\n.fill $7FC0,0\n.text \"CLAWD SPIN           \"\n.db $20,$00,$05,$00,$01,$00,$00,$00,$00,$00,$00\n.fill $7FEA,0\n.dw nmi,irq,irq,irq,irq,irq,irq,irq,irq,reset,irq\n"
b = bytearray(emu_asm.run(s)); assert len(b) == 32768, len(b)
b[0x7FDC:0x7FE0] = b"\xff\xff\0\0"; k = sum(b) & 65535; b[0x7FDC:0x7FE0] = struct.pack("<HH", k ^ 65535, k); open(out + "/clawd-spin.sfc", "wb").write(b)
print("made clawd-catch.nes and clawd-spin.sfc")
