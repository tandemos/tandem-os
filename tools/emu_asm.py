#!/usr/bin/env python3
"""A small 6502 / 65816 assembler, for Tandem's own games (games/*.s). usage: emu_asm.py IN.s OUT
Lines: label: | op operand | .org N | .fill TO[,V] | .db ... | .dw ... | name = value | .m8 .m16 .x8 .x16 | ; comment
Operands: #v  a  a,x  a,y  (a,x)  (a),y  (a)  <v >v  a.l (24 bits)   forced: a.w"""
import re, sys
T = {}  # op -> {mode: code}
def add(op, **m): T.setdefault(op, {}).update(m)
for i, op in enumerate(("ora", "and", "eor", "adc", "sta", "lda", "cmp", "sbc")):
    b = i << 5; add(op, ix=b | 1, z=b | 5, a=b | 13, iy=b | 0x11, zx=b | 0x15, ay=b | 0x19, ax=b | 0x1D, l=b | 15, lx=b | 0x1F)
    if op != "sta": add(op, i=b | 9)
for i, op in enumerate(("asl", "rol", "lsr", "ror")): b = i << 5; add(op, z=b | 6, n=b | 10, a=b | 14, zx=b | 0x16, ax=b | 0x1E)
add("stx", z=0x86, a=0x8E); add("ldx", i=0xA2, z=0xA6, a=0xAE, ay=0xBE); add("sty", z=0x84, a=0x8C, zx=0x94); add("ldy", i=0xA0, z=0xA4, a=0xAC, zx=0xB4, ax=0xBC)
add("cpx", i=0xE0, z=0xE4, a=0xEC); add("cpy", i=0xC0, z=0xC4, a=0xCC); add("bit", z=0x24, a=0x2C, i=0x89); add("jmp", a=0x4C, ind=0x6C); add("jsr", a=0x20); add("jsl", l=0x22)
add("inc", z=0xE6, a=0xEE, zx=0xF6, ax=0xFE, n=0x1A); add("dec", z=0xC6, a=0xCE, zx=0xD6, ax=0xDE, n=0x3A); add("stz", z=0x64, a=0x9C, zx=0x74, ax=0x9E); add("rep", b=0xC2); add("sep", b=0xE2)
for l in "brk 0 php 8 clc 18 plp 28 sec 38 rti 40 pha 48 cli 58 rts 60 pla 68 sei 78 dey 88 txa 8a tya 98 txs 9a tay a8 tax aa clv b8 tsx ba iny c8 dex ca cld d8 inx e8 nop ea sed f8 phx da plx fa phy 5a ply 7a xce fb phb 8b plb ab phk 4b phd b pld 2b tcd 5b txy 9b tyx bb xba eb wai cb rtl 6b".split(" "): pass
S = "brk 0 php 8 clc 18 plp 28 sec 38 rti 40 pha 48 cli 58 rts 60 pla 68 sei 78 dey 88 txa 8a tya 98 txs 9a tay a8 tax aa clv b8 tsx ba iny c8 dex ca cld d8 inx e8 nop ea sed f8 phx da plx fa phy 5a ply 7a xce fb phb 8b plb ab phk 4b phd b pld 2b tcd 5b txy 9b tyx bb xba eb wai cb rtl 6b".split()
for a, b in zip(S[::2], S[1::2]): add(a, n=int(b, 16))
B = dict(zip("bpl bmi bvc bvs bcc bcs bne beq bra".split(), (0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0, 0x80)))
WM, WX = {"lda", "ora", "and", "eor", "adc", "cmp", "sbc", "bit"}, {"ldx", "ldy", "cpx", "cpy"}
def run(src):
    sym, out = {}, b""
    for last in (0, 1):
        out, pc, m, x, base = bytearray(), 0, 1, 1, None
        def val(e):
            e = e.strip()
            if e[0] == "<": return val(e[1:]) & 255
            if e[0] == ">": return val(e[1:]) >> 8 & 255
            t = re.sub(r"\$([0-9a-fA-F]+)", r"0x\1", e); t = re.sub(r"%([01]+)", r"0b\1", t)
            names = {k: v for k, v in sym.items()}
            try: return int(eval(t, {"__builtins__": {}}, names))
            except NameError:
                if last: raise
                return 0x7FFF
        def emit(*b):
            nonlocal pc
            out.extend(v & 255 for v in b); pc += len(b)
        for no, raw in enumerate(src.split("\n"), 1):
            l = re.sub(r";.*", "", raw).strip()
            try:
                while (g := re.match(r"(\w+):\s*", l)): sym[g[1]] = pc; l = l[g.end():]
                if not l: continue
                if (g := re.match(r"(\w+)\s*=\s*(.+)", l)): sym[g[1]] = val(g[2]); continue
                op, _, a = l.partition(" "); op = op.lower(); a = a.strip()
                if op == ".org": pc = val(a); continue
                if op == ".fill": t, _, v = a.partition(","); n = val(t) - len(out); assert n >= 0, "too much code"; emit(*[val(v) if v else 0] * n); continue
                if op == ".db": emit(*[val(q) for q in a.split(",")]); continue
                if op == ".text": emit(*a.strip('"').encode()); continue
                if op == ".dw":
                    for q in a.split(","): v = val(q); emit(v, v >> 8)
                    continue
                if op in (".m8", ".m16"): m = op == ".m8"; continue
                if op in (".x8", ".x16"): x = op == ".x8"; continue
                if op in B:
                    d = val(a) - pc - 2; assert not last or -128 <= d < 128, "branch too far"; emit(B[op], d); continue
                t = T[op]
                if not a or a.lower() == "a": emit(t["n"]); continue
                if a[0] == "#":
                    v = val(a[1:])
                    if "b" in t: emit(t["b"], v); continue
                    wide = op in WM and not m or op in WX and not x
                    emit(t["i"], v, *([v >> 8] if wide else [])); continue
                if (g := re.match(r"\((.+),\s*x\)$", a)): emit(t["ix"], val(g[1])); continue
                if (g := re.match(r"\((.+)\),\s*y$", a)): emit(t["iy"], val(g[1])); continue
                if (g := re.match(r"\((.+)\)$", a)): v = val(g[1]); emit(t["ind"], v, v >> 8); continue
                g = re.match(r"(.+?)(\.[wl])?(?:,\s*([xy]))?$", a); v = val(g[1]); i = g[3] or ""
                if g[2] == ".l": emit(t["l" + i], v, v >> 8, v >> 16); continue
                z = g[1].strip()[0] == "$" and len(g[1].strip()) <= 3 or re.match(r"^z_", g[1].strip())
                if z and not g[2] and "z" + i in t: emit(t["z" + i], v)
                else: emit(t["a" + i], v, v >> 8)
            except Exception as e: sys.exit(f"line {no}: {raw.strip()}: {e!r}")
    return bytes(out)
if __name__ == "__main__": open(sys.argv[2], "wb").write(run(open(sys.argv[1]).read()))
