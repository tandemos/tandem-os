//! DOS: what INT 21h and its friends do. The files are Tandem's own; a program sees the folder it is in as drive C.
use crate::bios::Pc;
use crate::cpu::*;

#[derive(Clone, Copy, Default)] pub struct Info { pub id: u32, pub size: u32, pub dir: bool, pub name: [u8; 13], pub date: u16, pub time: u16 }
/// Where files come from. Paths look like `GAMES\DOOM.EXE`, in capitals, without a drive; the empty path is the folder itself.
pub trait Disk {
    fn find(&mut self, path: &[u8]) -> Option<Info>;
    fn list(&mut self, dir: &[u8], n: u32) -> Option<Info>;
    fn read(&mut self, id: u32, at: u32, b: &mut [u8]) -> usize;
    fn write(&mut self, id: u32, at: u32, b: &[u8]) -> usize;
    fn cut(&mut self, id: u32, len: u32) -> bool;
    fn make(&mut self, path: &[u8], dir: bool) -> Option<u32>;
    fn remove(&mut self, path: &[u8]) -> bool;
    fn rename(&mut self, from: &[u8], to: &[u8]) -> bool;
}
#[derive(Clone, Copy, Default, PartialEq)] enum Kind { #[default] Free, Con, Nul, File }
#[derive(Clone, Copy, Default)] struct File { kind: Kind, id: u32, pos: u32, size: u32, uses: u16 }
#[derive(Clone, Copy, Default)] struct Up { r: [u64; 16], seg: [u16; 6], psp: u16, dta: u32 }
#[derive(Clone, Copy, Default)] struct Xms { at: u32, len: u32, used: bool }
#[derive(Clone, Copy)] struct Path { b: [u8; 80], n: usize }
impl Path { fn s(&self) -> &[u8] { &self.b[..self.n] } }

pub struct Dos {
    psp: u16, dta: u32, files: [File; 64], up: [Up; 8], depth: usize, pub code: Option<u8>, cwd: Path, find: [(Path, [u8; 11], u8); 8], nfind: usize, err: u16, strat: u16, line: usize, half: u8,
    xms: [Xms; 32], mx: i32, my: i32, mb: u8, mrange: [i32; 4], mshow: i32, mdx: i32, mdy: i32, press: [(u16, u16, u16); 4], pub mouse_seen: bool, pub mickey: (i32, i32), pub asked: Option<u8>, mcall: (u16, u16, u16), mev: u16, incb: bool, stay: bool,
}
const HANDLES: u64 = 0x18; const TOPSEG: u16 = 0x9FC0; const FIRST: u16 = 0x0100;
fn up(c: u8) -> u8 { c.to_ascii_uppercase() }
/// A name as DOS keeps it in lists: eight letters and three, filled with spaces.
fn fcb(n: &[u8]) -> [u8; 11] { let mut o = [b' '; 11]; if n == b"." || n == b".." { o[..n.len()].copy_from_slice(n); return o; } let mut i = 0; let mut ext = false; for &c in n { match c { b'.' => { ext = true; i = 8; } b'*' => { let e = if ext { 11 } else { 8 }; while i < e { o[i] = b'?'; i += 1; } } _ => if i < if ext { 11 } else { 8 } { o[i] = up(c); i += 1; } } } o }
fn fits(p: &[u8; 11], n: &[u8; 11]) -> bool { p.iter().zip(n).all(|(a, b)| *a == b'?' || a == b) }
fn cname(n: &[u8; 13]) -> &[u8] { &n[..n.iter().position(|&c| c == 0).unwrap_or(13)] }

impl Default for Dos { fn default() -> Self { Self::new() } }
impl Dos {
    pub fn new() -> Dos {
        let e = Path { b: [0; 80], n: 0 };
        let mut d = Dos { psp: 0, dta: 0, files: [File::default(); 64], up: [Up::default(); 8], depth: 0, code: None, cwd: e, find: [(e, [0; 11], 0); 8], nfind: 0, err: 0, strat: 0, line: 0, half: 0, xms: [Xms::default(); 32], mx: 320, my: 100, mb: 0, mrange: [0, 639, 0, 199], mshow: -1, mdx: 0, mdy: 0, press: [(0, 0, 0); 4], mouse_seen: false, mickey: (0, 0), asked: None, mcall: (0, 0, 0), mev: 0, incb: false, stay: false };
        for (i, k) in [Kind::Con, Kind::Con, Kind::Con, Kind::Nul, Kind::Nul].iter().enumerate() { d.files[i] = File { kind: *k, uses: 1, ..Default::default() }; } d
    }

    // ---- memory: the chain of blocks every program walks
    fn mcb(p: &mut Pc, s: u16, last: bool, owner: u16, n: u16) { let a = (s as u64) << 4; p.b(a, &[if last { b'Z' } else { b'M' }]); p.w16(a + 1, owner); p.w16(a + 3, n); }
    fn alloc(&mut self, p: &mut Pc, want: u16, owner: u16) -> Result<u16, u16> {
        let (mut s, mut best, mut fit) = (FIRST, 0u16, None);
        loop {
            let a = (s as u64) << 4; let t = p.c.ram[a as usize]; if t != b'M' && t != b'Z' { return Err(0); } let mut n = p.r16(a + 3);
            if p.r16(a + 1) == 0 { while p.c.ram[a as usize] == b'M' { let q = ((s + n + 1) as u64) << 4; if p.r16(q + 1) != 0 { break; } n += p.r16(q + 3) + 1; let t = p.c.ram[q as usize]; p.b(a, &[t]); p.w16(a + 3, n); } best = best.max(n); if n >= want { match self.strat & 3 { 0 => { fit = Some((s, n)); break; } 1 => if fit.is_none_or(|(_, m)| n < m) { fit = Some((s, n)); }, _ => fit = Some((s, n)) } } }
            if p.c.ram[a as usize] == b'Z' { break; } s += n + 1;
        }
        let (s, n) = fit.ok_or(best)?; let a = (s as u64) << 4; let last = p.c.ram[a as usize] == b'Z';
        if n == want { p.w16(a + 1, owner); return Ok(s + 1); }
        if self.strat & 3 == 2 { let t = s + n - want; Self::mcb(p, s, false, 0, n - want - 1); Self::mcb(p, t, last, owner, want); return Ok(t + 1); }
        Self::mcb(p, s, false, owner, want); Self::mcb(p, s + want + 1, last, 0, n - want - 1); Ok(s + 1)
    }
    fn resize(p: &mut Pc, seg: u16, want: u16) -> Result<(), u16> {
        let s = seg.wrapping_sub(1); let a = (s as u64) << 4; let t = p.c.ram[a as usize]; if t != b'M' && t != b'Z' { return Err(0xFFFF); } let mut n = p.r16(a + 3); let own = p.r16(a + 1);
        while p.c.ram[a as usize] == b'M' && n < want { let q = ((s + n + 1) as u64) << 4; if p.r16(q + 1) != 0 { break; } n += p.r16(q + 3) + 1; let t = p.c.ram[q as usize]; p.b(a, &[t]); p.w16(a + 3, n); }
        if n < want { return Err(n); } if n > want { let last = p.c.ram[a as usize] == b'Z'; Self::mcb(p, s, false, own, want); Self::mcb(p, s + want + 1, last, 0, n - want - 1); } Ok(())
    }

    // ---- names
    fn path(&self, p: &Pc, seg: u64, off: u64) -> Path { let mut raw = [0u8; 128]; let mut n = 0; while n < 127 { let c = p.c.ram[(seg + ((off + n as u64) & 0xFFFF)) as usize]; if c == 0 { break; } raw[n] = c; n += 1; } self.full(&raw[..n]) }
    fn full(&self, mut s: &[u8]) -> Path {
        if s.len() > 1 && s[1] == b':' { s = &s[2..]; } let mut o = Path { b: [0; 80], n: 0 }; if !matches!(s.first(), Some(b'\\' | b'/')) { o = self.cwd; }
        for w in s.split(|c| *c == b'\\' || *c == b'/') { if w.is_empty() || w == b"." { continue; } if w == b".." { o.n = o.b[..o.n].iter().rposition(|&c| c == b'\\').unwrap_or(0); continue; }
            if o.n + w.len().min(12) + 1 > 79 { break; } if o.n > 0 { o.b[o.n] = b'\\'; o.n += 1; } let mut k = 0; let dot = w.iter().rposition(|&c| c == b'.'); for (i, &c) in w.iter().enumerate() { if c == b' ' { continue; } if let Some(d) = dot { if (i < d && k >= 8) || i > d + 3 { continue; } if i == d { k = 8; } } else if k >= 8 { break; } o.b[o.n] = up(c); o.n += 1; k += 1; } }
        o
    }
    fn split(q: &Path) -> (Path, [u8; 11]) { let i = q.s().iter().rposition(|&c| c == b'\\'); let mut d = *q; d.n = i.unwrap_or(0); (d, fcb(&q.s()[i.map_or(0, |i| i + 1)..])) }

    // ---- programs
    /// Put a program in memory. `tail` is what comes after its name.
    fn load(&mut self, p: &mut Pc, d: &mut dyn Disk, q: &Path, tail: &[u8], env: u16, only: Option<(u64, bool)>) -> Result<(), u16> {
        let f = d.find(q.s()).ok_or(2u16)?; if f.dir { return Err(5); } let mut h = [0u8; 28]; let k = d.read(f.id, 0, &mut h); let w = |o: usize| u16::from_le_bytes([h[o], h[o + 1]]) as u32; let exe = k == 28 && (&h[..2] == b"MZ" || &h[..2] == b"ZM");
        if let Some((pb, true)) = only { let at = p.r16(pb) as u32; let rel = p.r16(pb + 2); let (o, n) = if exe { (w(8) * 16, w(4) * 512 - if w(2) > 0 { 512 - w(2) } else { 0 } - w(8) * 16) } else { (0, f.size) }; self.slurp(p, d, f.id, o, (at as u64) << 4, n); if exe { Self::fix(p, d, f.id, w(6), w(24), at as u16, rel); } return Ok(()); }
        // its surroundings: PATH, and where it came from
        let es = self.alloc(p, 32, 1).map_err(|_| 8u16)?; let e0 = (es as u64) << 4; for i in 0..512 { p.c.ram[e0 as usize + i] = 0; } let mut n = 0u64;
        if env != 0 { let s = (env as u64) << 4; while n < 380 && (p.r16(s + n) != 0) { let c = p.c.ram[(s + n) as usize]; p.b(e0 + n, &[c]); n += 1; } n += 1; } else { let v: &[u8] = b"PATH=C:\\\0COMSPEC=C:\\COMMAND.COM\0TEMP=C:\\\0BLASTER=\0"; p.b(e0, &v[..v.len() - 9]); n = v.len() as u64 - 9; } n += 1; p.w16(e0 + n, 1); p.b(e0 + n + 2, b"C:\\"); p.b(e0 + n + 5, q.s());
        let (img, off, min, max) = if exe { let o = w(8) * 16; let t = w(4) * 512 - if w(2) > 0 { 512 - w(2) } else { 0 }; (t.min(f.size).saturating_sub(o), o, w(10), w(12)) } else { (f.size, 0, 0, 0xFFFF) }; if !exe && f.size > 65280 { return Err(8); }
        let need = 16 + img.div_ceil(16) + if exe { min } else { 64 }; let big = match self.alloc(p, 0xFFFF, 1) { Ok(_) => 0xFFFF, Err(b) => b as u32 }; if need > big { let _ = self.free(p, es); return Err(8); } let want = (16 + img.div_ceil(16) + max).min(big).max(need) as u16;
        let ps = self.alloc(p, want, 1).map_err(|_| 8u16)?; let a = (ps as u64) << 4; for (i, s) in [(es, ps), (ps, ps)] { p.w16(((i - 1) as u64) << 4 | 1, s); } let m = ((ps - 1) as u64) << 4; let nm = Self::split(q).1; for i in 0..8 { p.b(m + 8 + i, &[if nm[i as usize] == b' ' { 0 } else { nm[i as usize] }]); }
        self.slurp(p, d, f.id, off, a + 256, img); let base = ps + 16; if exe { Self::fix(p, d, f.id, w(6), w(24), base, base); }
        let parent = self.psp; for i in 0..256 { p.c.ram[a as usize + i] = 0; } p.b(a, &[0xCD, 0x20]); p.w16(a + 2, ps + want); p.b(a + 5, &[0x9A, 0xF0, 0xFE, 0x1D, 0xF0]); for (i, v) in [0x22u64, 0x23, 0x24].iter().enumerate() { let x = p.r32(v * 4); p.w32(a + 10 + 4 * i as u64, x); } p.w16(a + 0x16, if parent == 0 { ps } else { parent });
        for i in 0..20u64 { let v = if parent != 0 { p.c.ram[(((parent as u64) << 4) + HANDLES + i) as usize] } else if i < 5 { i as u8 } else { 255 }; p.b(a + HANDLES + i, &[v]); if parent != 0 && v != 255 { self.files[v as usize & 63].uses += 1; } } p.w16(a + 0x2C, es); p.w16(a + 0x32, 20); p.w16(a + 0x34, 0x18); p.w16(a + 0x36, ps); p.b(a + 0x50, &[0xCD, 0x21, 0xCB]);
        let t = tail.len().min(126); p.b(a + 0x80, &[t as u8]); p.b(a + 0x81, &tail[..t]); p.b(a + 0x81 + t as u64, &[13]); let mut fc = [b' '; 11]; for (i, wd) in tail.split(|c| *c == b' ').filter(|w| !w.is_empty()).take(2).enumerate() { fc = fcb(wd); p.b(a + 0x5D + 16 * i as u64, &fc); } let _ = fc;
        let (ss, sp, cs, ip) = if exe { (base.wrapping_add(w(14) as u16), w(16) as u16, base.wrapping_add(w(22) as u16), w(20) as u16) } else { let top = ((want as u32 * 16).min(0x10000) - 2) as u16; p.w16(a + top as u64, 0); (ps, top, ps, 0x100) };
        if let Some((pb, false)) = only { p.w16(((ss as u64) << 4) + sp.wrapping_sub(2) as u64, 0); p.w16(pb + 14, sp.wrapping_sub(2)); p.w16(pb + 16, ss); p.w16(pb + 18, ip); p.w16(pb + 20, cs); self.psp = ps; return Ok(()); }
        self.psp = ps; self.dta = (ps as u32) << 16 | 0x80; let c = &mut p.c; c.r = [0; 16]; for i in [ES, DS] { c.seg[i] = Seg::real(ps); } c.seg[SS] = Seg::real(ss); c.seg[CS] = Seg::real(cs); c.r[SP] = sp as u64; c.ip = ip as u64; c.r[DX] = ps as u64; c.r[CX] = 255; c.r[SI] = ip as u64; c.r[DI] = sp as u64; c.r[BP] = 0x91C; c.fl = F_IF; c.fpage = !0; Ok(())
    }
    fn slurp(&mut self, p: &mut Pc, d: &mut dyn Disk, id: u32, off: u32, to: u64, n: u32) { let e = (to + n as u64).min(p.c.ram.len() as u64); d.read(id, off, &mut p.c.ram[to as usize..e as usize]); }
    fn fix(p: &mut Pc, d: &mut dyn Disk, id: u32, n: u32, at: u32, base: u16, rel: u16) { let mut b = [0u8; 512]; let mut i = 0; while i < n { let k = (n - i).min(128); d.read(id, at + 4 * i, &mut b[..k as usize * 4]); for e in b[..k as usize * 4].chunks(4) { let a = ((base.wrapping_add(u16::from_le_bytes([e[2], e[3]]))) as u64) * 16 + u16::from_le_bytes([e[0], e[1]]) as u64; let v = p.r16(a); p.w16(a, v.wrapping_add(rel)); } i += k; } }
    fn free(&mut self, p: &mut Pc, seg: u16) -> Result<(), u16> { let a = (seg.wrapping_sub(1) as u64) << 4; if !matches!(p.c.ram[a as usize], b'M' | b'Z') { return Err(9); } p.w16(a + 1, 0); Ok(()) }
    /// Start DOS with a program, given as a path on its drive.
    pub fn start(&mut self, p: &mut Pc, d: &mut dyn Disk, name: &[u8], tail: &[u8]) -> Result<(), &'static str> {
        Self::mcb(p, FIRST, true, 0, TOPSEG - FIRST - 1); p.w16(0xA00 - 2, FIRST); p.c.ram[0xA00..0xA40].fill(0); p.b(0xA00 + 0x22, b"\xFF\xFF\xFF\xFF\x04\x80\0\0\0\0NUL     "); p.b(0xF_6200, &[0x0F, 0x3F, 0xF0, 0xCB]); p.w32(0x33 * 4, 0xF000_1000 + 0x33 * 4); p.b(0xF_6210, &[0x0F, 0x3F, 0xF1, 0xCB]);
        let q = self.full(name); let i = q.s().iter().rposition(|&c| c == b'\\'); self.cwd = q; self.cwd.n = i.unwrap_or(0); self.load(p, d, &q, tail, 0, None).map_err(|e| if e == 8 { "This program is too big for DOS." } else { "This program can't be read." })
    }
    fn quit(&mut self, p: &mut Pc, code: u8, keep: Option<u16>) {
        let me = self.psp; let a = (me as u64) << 4; self.code = Some(code); self.stay = keep.is_some(); if keep.is_none() { for i in 0..20u64 { let h = p.c.ram[(a + HANDLES + i) as usize]; if h != 255 { self.shut(h as usize & 63); } } let mut s = FIRST; loop { let m = (s as u64) << 4; if !matches!(p.c.ram[m as usize], b'M' | b'Z') { break; } if p.r16(m + 1) == me { p.w16(m + 1, 0); } if p.c.ram[m as usize] == b'Z' { break; } s += p.r16(m + 3) + 1; } } else if let Some(k) = keep { let _ = Self::resize(p, me, k); }
        for (i, v) in [0x22u64, 0x23, 0x24].iter().enumerate() { let x = p.r32(a + 10 + 4 * i as u64); p.w32(v * 4, x); }
        if self.depth == 0 { p.why = Some(""); return; } self.depth -= 1; let u = self.up[self.depth]; self.psp = u.psp; self.dta = u.dta; p.c.r = u.r; for i in 0..6 { if i != CS { p.c.seg[i] = Seg::real(u.seg[i]); } } p.c.seg[CS] = Seg::real(u.seg[CS]); p.c.ip = 0x1000 + 0x21 * 4 + 3; p.c.fpage = !0; p.carry(false);
    }

    // ---- files
    fn shut(&mut self, i: usize) { let f = &mut self.files[i]; if f.uses > 0 { f.uses -= 1; if f.uses == 0 && i > 4 { f.kind = Kind::Free; } } }
    fn slot(&self, p: &Pc, h: u16) -> Option<usize> { let a = (self.psp as u64) << 4; let n = p.r16(a + 0x32); if h >= n { return None; } let t = ((p.r16(a + 0x36) as u64) << 4) + p.r16(a + 0x34) as u64; let v = p.c.ram[(t + h as u64) as usize]; if v == 255 { None } else { Some(v as usize & 63) } }
    fn bind(&mut self, p: &mut Pc, i: usize) -> Result<u16, u16> { let a = (self.psp as u64) << 4; let n = p.r16(a + 0x32); let t = ((p.r16(a + 0x36) as u64) << 4) + p.r16(a + 0x34) as u64; for h in 0..n { if p.c.ram[(t + h as u64) as usize] == 255 { p.b(t + h as u64, &[i as u8]); return Ok(h); } } Err(4) }
    fn open(&mut self, p: &mut Pc, d: &mut dyn Disk, q: &Path, make: bool) -> Result<u16, u16> {
        let leaf = Self::split(q).1; let kind = match &leaf[..8] { b"CON     " => Kind::Con, b"NUL     " | b"PRN     " | b"AUX     " | b"LPT1    " | b"COM1    " | b"EMMXXXX0" => Kind::Nul, _ => Kind::File }; if &leaf[..8] == b"EMMXXXX0" { return Err(2); }
        let mut f = File { kind, uses: 1, ..Default::default() }; if kind == Kind::File { match d.find(q.s()) { Some(i) if i.dir => return Err(5), Some(i) => { f.id = i.id; f.size = i.size; if make { if !d.cut(i.id, 0) { return Err(5); } f.size = 0; } } None if make => f.id = d.make(q.s(), false).ok_or(3u16)?, None => return Err(if d.find(Self::split(q).0.s()).is_none() { 3 } else { 2 }) } }
        let i = (5..64).find(|&i| self.files[i].kind == Kind::Free).ok_or(4u16)?; self.files[i] = f; self.bind(p, i)
    }
    /// Read from a file, or a line from the keyboard. Err(0xFFFF): has to wait.
    fn read(&mut self, p: &mut Pc, d: &mut dyn Disk, i: usize, a: u64, n: u32) -> Result<u32, u16> {
        match self.files[i].kind { Kind::File => { let f = self.files[i]; let e = (a + n as u64).min(p.c.ram.len() as u64); let k = d.read(f.id, f.pos, &mut p.c.ram[a as usize..e as usize]) as u32; self.files[i].pos += k; Ok(k) } Kind::Nul => Ok(0), Kind::Free => Err(6),
            Kind::Con => { while let Some(k) = p.key_ready() { let c = k as u8; p.key_take(); match c { 13 => { p.tty(13, 7); p.tty(10, 7); let b = a + self.line as u64; p.b(b, &[13]); if self.line as u32 + 1 < n { p.b(b + 1, &[10]); } let k = (self.line as u32 + 2).min(n); self.line = 0; return Ok(k); } 8 => if self.line > 0 { self.line -= 1; p.tty(8, 7); p.tty(32, 7); p.tty(8, 7); }, 0 => {} _ => if (self.line as u32) + 2 < n { p.b(a + self.line as u64, &[c]); self.line += 1; p.tty(c, 7); } } } Err(0xFFFF) } }
    }
    fn write(&mut self, p: &mut Pc, d: &mut dyn Disk, i: usize, a: u64, n: u32) -> Result<u32, u16> {
        match self.files[i].kind { Kind::Con => { for k in 0..n as u64 { let c = p.c.ram[((a + k) as usize).min(p.c.ram.len() - 1)]; self.say(p, c); } Ok(n) } Kind::Nul => Ok(n), Kind::Free => Err(6),
            Kind::File => { let f = self.files[i]; if n == 0 { return if d.cut(f.id, f.pos) { self.files[i].size = f.pos; Ok(0) } else { Err(5) }; } let e = (a + n as u64).min(p.c.ram.len() as u64); let k = d.write(f.id, f.pos, &p.c.ram[a as usize..e as usize]) as u32; let f = &mut self.files[i]; f.pos += k; f.size = f.size.max(f.pos); Ok(k) } }
    }
    fn say(&mut self, p: &mut Pc, c: u8) { if c == 9 { loop { p.tty(32, 7); if p.c.ram[0x450] & 7 == 0 { break; } } } else { p.tty(c, 7); } p.out.push(c); }
    fn found(&mut self, p: &mut Pc, d: &mut dyn Disk) -> Result<(), u16> {
        let a = ((self.dta >> 16) as u64) * 16 + (self.dta & 0xFFFF) as u64; let s = p.c.ram[a as usize] as usize & 7; let (dir, pat, at) = self.find[s]; let mut n = p.r32(a + 1); let sub = dir.n > 0;
        if at & 8 != 0 { return Err(18); }
        loop {
            let mut f = Info::default(); if sub && n < 2 { f.dir = true; f.name[..n as usize + 1].copy_from_slice(&b".."[..n as usize + 1]); f.date = 0x5D21; } else { f = d.list(dir.s(), if sub { n - 2 } else { n }).ok_or(18u16)?; } n += 1;
            if (f.dir && at & 16 == 0) || !fits(&pat, &fcb(cname(&f.name))) { continue; }
            p.w32(a + 1, n); p.b(a + 21, &[if f.dir { 16 } else { 32 }]); p.w16(a + 22, f.time); p.w16(a + 24, f.date); p.w32(a + 26, if f.dir { 0 } else { f.size }); p.b(a + 30, &f.name); return Ok(());
        }
    }

    /// One call. False: it isn't ours.
    pub fn int(&mut self, p: &mut Pc, v: u8, d: &mut dyn Disk) -> bool {
        if p.wait.is_none() { self.incb = false; }
        match v {
            0x20 => self.quit(p, 0, None), 0x21 => self.int21(p, d), 0x27 => { let k = (p.c.r[DX] as u16).div_ceil(16); self.quit(p, 0, Some(k)); } 0x28 => {} 0x29 => { let c = p.c.r[AX] as u8; self.say(p, c); } 0x2F => self.int2f(p), 0x33 => self.int33(p), 0xF0 => self.xms(p), 0xF1 => {} 0x22..=0x24 => { if v == 0x24 { p.c.r[AX] = p.c.r[AX] & !255 | 3; } else { self.quit(p, 0, None); } } 0x67 => p.c.s(AX, 2, 0x8400), _ => return false,
        } true
    }
    fn int21(&mut self, p: &mut Pc, d: &mut dyn Disk) {
        let (ax, bx, cx, dx) = (p.c.r[AX] as u16, p.c.r[BX] as u16, p.c.r[CX] as u16, p.c.r[DX] as u16); let (ah, al) = ((ax >> 8) as u8, ax as u8); let (ds, es) = (p.c.seg[DS].base, p.c.seg[ES].base); let dsdx = ds + dx as u64; self.asked = Some(ah);
        let mut r: Result<(), u16> = Ok(()); let setal = |p: &mut Pc, v: u8| p.c.r[AX] = p.c.r[AX] & !255 | v as u64; macro_rules! ax { ($v:expr) => { p.c.s(AX, 2, $v as u64) }; }
        macro_rules! key { ($echo:expr) => { if self.half != 0 { let h = self.half; self.half = 0; setal(p, h); } else { match p.key_take() { None => { p.block = true; return; } Some(k) => { let c = k as u8; if c == 0 || c == 0xE0 { self.half = (k >> 8) as u8; setal(p, 0); } else { if $echo { self.say(p, c); } setal(p, c); } } } } }; }
        match ah {
            0 => return self.quit(p, 0, None), 1 => { key!(true); } 7 | 8 => { key!(false); } 2 => { self.say(p, dx as u8); setal(p, dx as u8); } 3..=5 => {}
            6 => if dx as u8 == 255 { if self.half != 0 { let h = self.half; self.half = 0; setal(p, h); p.fbit(64, false); } else { match p.key_take() { None => { setal(p, 0); p.fbit(64, true); } Some(k) => { let c = k as u8; if c == 0 { self.half = (k >> 8) as u8; } setal(p, c); p.fbit(64, false); } } } } else { self.say(p, dx as u8); setal(p, dx as u8); },
            9 => { let mut a = dsdx; for _ in 0..65536 { let c = p.c.ram[a as usize]; if c == b'$' { break; } self.say(p, c); a += 1; } setal(p, b'$'); }
            0x0A => { let max = p.c.ram[dsdx as usize] as u32; if max == 0 { return; } loop { let Some(k) = p.key_take() else { p.block = true; return }; let c = k as u8; match c { 13 => { p.b(dsdx + 1, &[self.line as u8]); p.b(dsdx + 2 + self.line as u64, &[13]); self.line = 0; p.tty(13, 7); break; } 8 => if self.line > 0 { self.line -= 1; for c in [8, 32, 8] { p.tty(c, 7); } }, 0 => {} _ => if (self.line as u32) + 1 < max { p.b(dsdx + 2 + self.line as u64, &[c]); self.line += 1; self.say(p, c); } } } }
            0x0B => setal(p, if p.key_ready().is_some() || self.half != 0 { 255 } else { 0 }),
            0x0C => { if !self.incb { while p.key_take().is_some() {} self.half = 0; self.incb = true; } match al { 1 => { key!(true); } 7 | 8 => { key!(false); } 6 => setal(p, 0), _ => {} } }
            0x0D | 0x2E | 0x54 | 0x68 => if ah == 0x54 { setal(p, 0); }, 0x0E => setal(p, 26), 0x19 => setal(p, 2), 0x1A => self.dta = (p.c.seg[DS].sel as u32) << 16 | dx as u32, 0x2F => { let v = self.dta; let _ = p.c.load_seg(ES, (v >> 16) as u16); p.c.s(BX, 2, v as u64); }
            0x11 | 0x12 | 0x0F | 0x10 | 0x13..=0x17 | 0x21..=0x24 | 0x27 | 0x28 => setal(p, 255), 0x29 => { let mut a = ds + p.c.r[SI] as u16 as u64; while p.c.ram[a as usize] == b' ' { a += 1; } let s = a; while p.c.ram[a as usize] > b' ' && a - s < 12 { a += 1; } let n = fcb(&p.c.ram[s as usize..a as usize]); let t = es + p.c.r[DI] as u16 as u64; p.b(t, &[0]); p.b(t + 1, &n); let v = (a - ds) as u16; p.c.s(SI, 2, v as u64); setal(p, 0); }
            0x25 => { let s = p.c.seg[DS].sel; p.w32(al as u64 * 4, (s as u32) << 16 | dx as u32); } 0x35 => { let v = p.r32(al as u64 * 4); let _ = p.c.load_seg(ES, (v >> 16) as u16); p.c.s(BX, 2, v as u64); }
            0x26 | 0x55 => { let s = (self.psp as usize) << 4; let t = (dx as usize) << 4; p.c.ram.copy_within(s..s + 256, t); if ah == 0x55 { self.psp = dx; } }
            0x2A => { let c = p.c.bus.cmos; let u = |v: u8| ((v >> 4) * 10 + (v & 15)) as u64; let (y, m, dd) = (u(c[0x32]) * 100 + u(c[9]), u(c[8]), u(c[7])); p.c.s(CX, 2, y); p.c.s(DX, 2, m << 8 | dd); let (yy, mm) = if m < 3 { (y - 1, m + 12) } else { (y, m) }; setal(p, ((dd + 13 * (mm + 1) / 5 + yy + yy / 4 - yy / 100 + yy / 400 + 6) % 7) as u8); }
            0x2C => { let c = p.c.bus.cmos; let u = |v: u8| ((v >> 4) * 10 + (v & 15)) as u64; p.c.s(CX, 2, u(c[4]) << 8 | u(c[2])); let h = p.vns / 10_000_000 % 100; p.c.s(DX, 2, u(c[0]) << 8 | h); } 0x2B | 0x2D => setal(p, 0),
            0x30 => { ax!(0x0005); p.c.s(BX, 2, 0xFF00); p.c.s(CX, 2, 0); } 0x31 => return self.quit(p, al, Some(dx)), 0x33 => match al { 0 => p.c.r[DX] &= !255, 5 => p.c.r[DX] = p.c.r[DX] & !255 | 3, 6 => { p.c.s(BX, 2, 5); p.c.s(DX, 2, 0); } _ => {} }, 0x34 => { let _ = p.c.load_seg(ES, 0xA0); p.c.s(BX, 2, 0x3E); }
            0x36 => { ax!(64); p.c.s(BX, 2, 4096); p.c.s(CX, 2, 512); p.c.s(DX, 2, 16384); } 0x37 => { setal(p, 0); p.c.r[DX] = p.c.r[DX] & !255 | b'/' as u64; } 0x38 => { if dx != 0xFFFF { for i in 0..34 { p.b(dsdx + i, &[0]); } p.b(dsdx + 2, b"$\0\0\0\0,\0.\0-\0:\0\0\x02"); } p.c.s(BX, 2, 1); ax!(1); }
            0x39 => { let q = self.path(p, ds, dx as u64); r = if d.find(q.s()).is_some() { Err(5) } else { d.make(q.s(), true).map(|_| ()).ok_or(3) }; } 0x3A | 0x41 => { let q = self.path(p, ds, dx as u64); r = match d.find(q.s()) { None => Err(2), Some(f) if f.dir != (ah == 0x3A) => Err(5), Some(_) => if d.remove(q.s()) { Ok(()) } else { Err(5) } }; } 0x3B => { let q = self.path(p, ds, dx as u64); r = if q.n == 0 || d.find(q.s()).is_some_and(|f| f.dir) { self.cwd = q; Ok(()) } else { Err(3) }; }
            0x3C | 0x5B | 0x3D => { let q = self.path(p, ds, dx as u64); r = if ah == 0x5B && d.find(q.s()).is_some() { Err(80) } else { self.open(p, d, &q, ah != 0x3D) }.map(|h| ax!(h)); }
            0x5A => { let mut q = self.path(p, ds, dx as u64); let n = q.n; let t = (p.vns / 1000) as u32; if n + 9 < 80 { if n > 0 { q.b[q.n] = b'\\'; q.n += 1; } for i in 0..8 { q.b[q.n] = b'A' + (t >> (4 * i) & 15) as u8; q.n += 1; } } let k = q.n - if n > 0 { n + 1 } else { 0 }; let mut a = dsdx; while p.c.ram[a as usize] != 0 { a += 1; } let nm = q; p.b(a, &nm.b[nm.n - k..nm.n]); p.b(a + k as u64, &[0]); r = self.open(p, d, &q, true).map(|h| ax!(h)); }
            0x6C => { let q = self.path(p, ds, p.c.r[SI] & 0xFFFF); let have = d.find(q.s()).is_some(); let (e, n) = (dx & 15, dx >> 4 & 15); r = if have { match e { 1 => self.open(p, d, &q, false).map(|h| (h, 1)), 2 => self.open(p, d, &q, true).map(|h| (h, 3)), _ => Err(80) } } else if n == 1 { self.open(p, d, &q, true).map(|h| (h, 2)) } else { Err(2) }.map(|(h, c)| { ax!(h); p.c.s(CX, 2, c); }); }
            0x3E => r = match self.slot(p, bx) { Some(i) => { self.shut(i); let a = (self.psp as u64) << 4; let t = ((p.r16(a + 0x36) as u64) << 4) + p.r16(a + 0x34) as u64; p.b(t + bx as u64, &[255]); Ok(()) } None => Err(6) },
            0x3F | 0x40 => { r = match self.slot(p, bx) { None => Err(6), Some(i) => if ah == 0x3F { self.read(p, d, i, dsdx, cx as u32) } else { self.write(p, d, i, dsdx, cx as u32) } }.map(|n| ax!(n)); if r == Err(0xFFFF) { p.block = true; return; } }
            0x42 => r = match self.slot(p, bx) { None => Err(6), Some(i) => { let f = &mut self.files[i]; let o = ((cx as u32) << 16 | dx as u32) as i32 as i64; let b = match al { 0 => 0, 1 => f.pos as i64, _ => f.size as i64 }; let v = b + o; if v < 0 { Err(25) } else { f.pos = v as u32; ax!(v); p.c.s(DX, 2, v as u64 >> 16); Ok(()) } } },
            0x43 => { let q = self.path(p, ds, dx as u64); r = d.find(q.s()).ok_or(2).map(|f| if al == 0 { let v = if f.dir { 16 } else { 32 }; p.c.s(CX, 2, v); ax!(v); }); }
            0x44 => match al { 0 => r = match self.slot(p, bx) { None => Err(6), Some(i) => { let v = match self.files[i].kind { Kind::Con => 0x80D3u64, Kind::Nul => 0x80C4, _ => 2 }; p.c.s(DX, 2, v); ax!(v); Ok(()) } }, 1 => {} 6 | 7 => r = match self.slot(p, bx) { None => Err(6), Some(i) => { let v = match self.files[i].kind { Kind::Con => p.key_ready().is_some(), Kind::File => self.files[i].pos < self.files[i].size, _ => true }; setal(p, if v { 255 } else { 0 }); Ok(()) } }, 8 => ax!(1), 9 | 10 => p.c.s(DX, 2, 0), 0xE => setal(p, 0), _ => r = Err(1) },
            0x45 | 0x46 => r = match self.slot(p, bx) { None => Err(6), Some(i) => { self.files[i].uses += 1; if ah == 0x45 { self.bind(p, i).map(|h| ax!(h)) } else { if let Some(o) = self.slot(p, cx) { self.shut(o); } let a = (self.psp as u64) << 4; let t = ((p.r16(a + 0x36) as u64) << 4) + p.r16(a + 0x34) as u64; if cx < p.r16(a + 0x32) { p.b(t + cx as u64, &[i as u8]); Ok(()) } else { Err(4) } } } },
            0x47 => { let c = self.cwd; let a = ds + p.c.r[SI] as u16 as u64; p.b(a, &c.b[..c.n]); p.b(a + c.n as u64, &[0]); ax!(0x100); } 0x48 => r = match self.alloc(p, bx, self.psp) { Ok(s) => { ax!(s); Ok(()) } Err(b) => { p.c.s(BX, 2, b as u64); Err(8) } }, 0x49 => { let s = p.c.seg[ES].sel; r = self.free(p, s); } 0x4A => { let s = p.c.seg[ES].sel; r = Self::resize(p, s, bx).map_err(|b| if b == 0xFFFF { 9 } else { p.c.s(BX, 2, b as u64); 8 }); }
            0x4B => { let q = self.path(p, ds, dx as u64); let pb = es + bx as u64; if al == 3 { r = self.load(p, d, &q, b"", 0, Some((pb, true))); } else if self.depth >= 8 { r = Err(8); } else {
                let mut u = Up { r: p.c.r, seg: [0; 6], psp: self.psp, dta: self.dta }; for i in 0..6 { u.seg[i] = p.c.seg[i].sel; } let t = p.r32(pb + 2); let ta = ((t >> 16) as u64) * 16 + (t & 0xFFFF) as u64; let n = p.c.ram[ta as usize].min(126) as usize; let mut tail = [0u8; 126]; tail[..n].copy_from_slice(&p.c.ram[ta as usize + 1..ta as usize + 1 + n]); let mut env = p.r16(pb); if env == 0 { env = p.r16(((self.psp as u64) << 4) + 0x2C); }
                match self.load(p, d, &q, &tail[..n], env, if al == 1 { Some((pb, false)) } else { None }) { Ok(()) => { if al == 0 { self.up[self.depth] = u; self.depth += 1; self.code = None; return; } } Err(e) => r = Err(e) } } }
            0x4C => return self.quit(p, al, None), 0x4D => { let c = self.code.unwrap_or(0) as u16 | if self.stay { 0x300 } else { 0 }; ax!(c); }
            0x4E => { let q = self.path(p, ds, dx as u64); let (dir, pat) = Self::split(&q); let raw = { let mut n = 0; while p.c.ram[(dsdx + n) as usize] != 0 && n < 100 { n += 1; } if n > 0 { p.c.ram[(dsdx + n - 1) as usize] } else { 0 } }; let _ = raw; self.nfind = (self.nfind + 1) & 7; self.find[self.nfind] = (dir, pat, cx as u8); let a = ((self.dta >> 16) as u64) * 16 + (self.dta & 0xFFFF) as u64; p.b(a, &[self.nfind as u8]); p.w32(a + 1, 0); r = if dir.n > 0 && !d.find(dir.s()).is_some_and(|f| f.dir) { Err(3) } else { self.found(p, d) }; }
            0x4F => r = self.found(p, d), 0x50 => self.psp = bx, 0x51 | 0x62 => p.c.s(BX, 2, self.psp as u64), 0x52 => { let _ = p.c.load_seg(ES, 0x90); p.c.s(BX, 2, 0x100); }
            0x56 => { let q = self.path(p, ds, dx as u64); let t = self.path(p, es, p.c.r[DI] & 0xFFFF); r = if d.find(q.s()).is_none() { Err(2) } else if d.find(t.s()).is_some() { Err(5) } else if d.rename(q.s(), t.s()) { Ok(()) } else { Err(5) }; } 0x57 => if al == 0 { p.c.s(CX, 2, 0x6000); p.c.s(DX, 2, 0x5D9D); },
            0x58 => match al { 0 => ax!(self.strat), 1 => self.strat = bx & 3, 2 => setal(p, 0), _ => r = Err(1) }, 0x59 => { ax!(self.err); p.c.s(BX, 2, 0x0101); p.c.s(CX, 2, 0); } 0x60 => { let q = self.path(p, ds, p.c.r[SI] & 0xFFFF); let a = es + p.c.r[DI] as u16 as u64; p.b(a, b"C:\\"); p.b(a + 3, &q.b[..q.n]); p.b(a + 3 + q.n as u64, &[0]); }
            0x65 => match al { 0x20 => p.c.r[DX] = p.c.r[DX] & !255 | up(dx as u8) as u64, 0x21 => for i in 0..cx as u64 { let c = up(p.c.ram[(dsdx + i) as usize]); p.b(dsdx + i, &[c]); }, 0x22 => { let mut a = dsdx; while p.c.ram[a as usize] != 0 { let c = up(p.c.ram[a as usize]); p.b(a, &[c]); a += 1; } } _ => r = Err(1) },
            0x66 => { p.c.s(BX, 2, 437); p.c.s(DX, 2, 437); } 0x67 => { let a = (self.psp as u64) << 4; if bx > 20 { if p.r16(a + 0x32) < bx { r = self.alloc(p, bx.div_ceil(16), self.psp).map_err(|_| 8).map(|s| { let (o, n) = (((p.r16(a + 0x36) as u64) << 4) + p.r16(a + 0x34) as u64, p.r16(a + 0x32) as u64); for i in 0..bx as u64 { let v = if i < n { p.c.ram[(o + i) as usize] } else { 255 }; p.b(((s as u64) << 4) + i, &[v]); } p.w16(a + 0x32, bx); p.w16(a + 0x34, 0); p.w16(a + 0x36, s); }); } } }
            0x71 => { ax!(0x7100); p.carry(true); return; } 0xFF => {} _ => { setal(p, 0); }
        }
        if ah >= 0x39 && !matches!(ah, 0x4D | 0x50..=0x55 | 0x59 | 0x62) { if let Err(e) = r { self.err = e; ax!(e); } p.carry(r.is_err()); }
    }
    fn int2f(&mut self, p: &mut Pc) { match p.c.r[AX] as u16 { 0x4300 => p.c.r[AX] = p.c.r[AX] & !255 | 0x80, 0x4310 => { let _ = p.c.load_seg(ES, 0xF000); p.c.s(BX, 2, 0x6200); } 0x1600 | 0x160A => { if p.c.r[AX] as u8 == 0 { p.c.r[AX] &= !255; } } 0x1680 => p.vns += 1_000_000, _ => {} } }

    // ---- memory above the first megabyte: handles to blocks, and a call that copies
    fn xtop(p: &Pc) -> u32 { p.c.ram.len() as u32 - (8 << 20) }
    fn xgap(&self, p: &Pc, want: u32) -> (Option<u32>, u32, u32) { let mut at = 0x11_0000; let mut best = (None, 0, 0); loop { let next = self.xms.iter().filter(|x| x.used && x.len > 0 && x.at >= at).min_by_key(|x| x.at); let e = next.map_or(Self::xtop(p), |x| x.at); let n = e.saturating_sub(at); best.2 += n; if n >= want && best.0.is_none() { best.0 = Some(at); } best.1 = best.1.max(n); match next { Some(x) => at = x.at + x.len, None => return best } } }
    fn xms(&mut self, p: &mut Pc) {
        let (ah, dx) = ((p.c.r[AX] >> 8) as u8, p.c.r[DX] as u16 as usize); let mut e = 0u8;
        match ah { 0 => { p.c.s(AX, 2, 0x300); p.c.s(BX, 2, 0x301); p.c.s(DX, 2, 1); return; } 1..=6 => {} 7 => {} 8 | 0x88 => { let (_, b, t) = self.xgap(p, 0); if ah == 8 { p.c.s(AX, 2, (b >> 10).min(65535) as u64); p.c.s(DX, 2, (t >> 10).min(65535) as u64); } else { p.c.s(AX, 4, b as u64 >> 10); p.c.s(DX, 4, t as u64 >> 10); p.c.s(CX, 4, Self::xtop(p) as u64 - 1); } p.c.r[BX] &= !255; return; }
            9 | 0x89 => { let kb = if ah == 9 { dx as u64 } else { p.c.r[DX] & 0xFFFF_FFFF }; let len = (kb << 10).min(1 << 31) as u32; match (self.xgap(p, len.max(1)).0, self.xms.iter().position(|x| !x.used)) { (Some(at), Some(i)) => { self.xms[i] = Xms { at, len, used: true }; p.c.s(DX, 2, i as u64 + 1); } (None, _) => e = 0xA0, _ => e = 0xA1 } }
            0x0A | 0x0C..=0x0F | 0x8E | 0x8F => { let i = dx.wrapping_sub(1); if i >= 32 || !self.xms[i].used { e = 0xA2; } else { match ah { 0x0A => self.xms[i].used = false, 0x0C => { let a = self.xms[i].at; p.c.s(DX, 2, a as u64 >> 16); p.c.s(BX, 2, a as u64); } 0x0E | 0x8E => { p.c.s(BX, 2, 32); let k = self.xms[i].len >> 10; if ah == 0x0E { p.c.s(DX, 2, k as u64); } else { p.c.s(DX, 4, k as u64); } } 0x0F | 0x8F => { let want = ((if ah == 0x0F { p.c.r[BX] & 0xFFFF } else { p.c.r[BX] & 0xFFFF_FFFF }) << 10).min(1 << 31) as u32; let o = self.xms[i]; if want <= o.len { self.xms[i].len = want; } else { self.xms[i].used = false; match self.xgap(p, want).0 { Some(at) => { let l = o.len as usize; p.c.ram.copy_within(o.at as usize..o.at as usize + l, at as usize); self.xms[i] = Xms { at, len: want, used: true }; } None => { self.xms[i].used = true; e = 0xA0; } } } } _ => {} } } }
            0x0B => { let a = p.c.seg[DS].base + p.c.r[SI] as u16 as u64; let n = p.r32(a) as u64; let w = |h: u16, o: u32| -> Option<u64> { if h == 0 { Some((o >> 16) as u64 * 16 + (o & 0xFFFF) as u64) } else { let x = self.xms.get(h as usize - 1).filter(|x| x.used)?; if o as u64 + n > x.len as u64 { None } else { Some(x.at as u64 + o as u64) } } }; let (s, t) = (w(p.r16(a + 4), p.r32(a + 6)), w(p.r16(a + 10), p.r32(a + 12))); match (s, t) { (Some(s), Some(t)) if s + n <= p.c.ram.len() as u64 && t + n <= p.c.ram.len() as u64 => { if (0xA0000..0xC0000).contains(&t) || (0xA0000..0xC0000).contains(&s) { for k in 0..n { let v = p.c.pr(s + k, 1); p.c.pw(t + k, 1, v); } } else { p.c.ram.copy_within(s as usize..(s + n) as usize, t as usize); } } (None, _) => e = 0xA3, _ => e = 0xA5 } }
            _ => e = 0x80 }
        p.c.s(AX, 2, (e == 0) as u64); p.c.r[BX] = p.c.r[BX] & !255 | e as u64;
    }

    // ---- the mouse
    /// Where Tandem's pointer is, in the program's picture, and which buttons are down.
    pub fn point(&mut self, p: &mut Pc, x: i32, y: i32, w: i32, h: i32, b: u8, dx: i32, dy: i32) {
        self.mdx += dx; self.mdy += dy; let r = self.mrange; let vw = if w == 320 { 640 } else { w }; let nx = (x * vw / w.max(1)).clamp(r[0], r[1]); let ny = if h == 400 { y / 2 } else { y }.clamp(r[2], r[3]); let mut ev = ((nx, ny) != (self.mx, self.my)) as u16; self.mx = nx; self.my = ny;
        for i in 0..2 { let (o, n) = (self.mb >> i & 1, b >> i & 1); if o != n { let k = if n != 0 { i } else { i + 2 }; let c = self.press[k].0.wrapping_add(1); self.press[k] = (c, nx as u16, ny as u16); ev |= if n != 0 { 2 } else { 4 } << (2 * i); } } self.mb = b;
        if ev & self.mcall.0 != 0 && self.mev == 0 && p.wait.is_none() && !p.c.pe() && p.c.fl & F_IF != 0 && p.c.seg[CS].sel < 0xF000 { self.mev = ev; self.callback(p); }
    }
    /// Call the program's own mouse routine, by way of a few instructions put in the ROM area that keep the registers.
    fn callback(&mut self, p: &mut Pc) { let (m, s, o) = self.mcall; let a = 0xF_6300; let mut c = [0u8; 40]; let mut n = 0; let mut e = |b: &[u8]| { c[n..n + b.len()].copy_from_slice(b); n += b.len(); }; let w = |v: u16| v.to_le_bytes(); e(&[0x60, 0x1E, 0x06, 0xB8]); e(&w(self.mev & m)); e(&[0xBB]); e(&w(self.mb as u16)); e(&[0xB9]); e(&w(self.mx as u16)); e(&[0xBA]); e(&w(self.my as u16)); e(&[0xBE]); e(&w(self.mdx as u16)); e(&[0xBF]); e(&w(self.mdy as u16)); e(&[0x9A]); e(&w(o)); e(&w(s)); e(&[0x07, 0x1F, 0x61, 0xCF]); p.b(a, &c); let f = p.c.flags(); let (cs, ip) = (p.c.seg[CS].sel, p.c.ip); let ok = p.c.push(2, f).and_then(|_| p.c.push(2, cs as u64)).and_then(|_| p.c.push(2, ip)); if ok.is_ok() { p.c.seg[CS] = Seg::real(0xF000); p.c.ip = 0x6300; p.c.fpage = !0; p.c.halted = false; } self.mev = 0; }
    fn int33(&mut self, p: &mut Pc) {
        let (ax, bx, cx, dx) = (p.c.r[AX] as u16, p.c.r[BX] as u16, p.c.r[CX] as u16, p.c.r[DX] as u16); self.mouse_seen = true;
        match ax { 0 | 0x21 => { let (w, h) = p.c.bus.vga.size(); self.mrange = [0, if w == 320 { 639 } else { w as i32 - 1 }, 0, if h == 400 { 199 } else { h as i32 - 1 }]; self.mshow = -1; self.mcall = (0, 0, 0); p.c.s(AX, 2, 0xFFFF); p.c.s(BX, 2, 2); } 1 => self.mshow = (self.mshow + 1).min(0), 2 => self.mshow -= 1, 3 => { p.c.s(BX, 2, self.mb as u64); p.c.s(CX, 2, self.mx as u64); p.c.s(DX, 2, self.my as u64); }
            4 => { self.mx = cx as i16 as i32; self.my = dx as i16 as i32; } 5 | 6 => { let k = (bx as usize & 1) + if ax == 6 { 2 } else { 0 }; let v = self.press[k]; self.press[k].0 = 0; p.c.s(AX, 2, self.mb as u64); p.c.s(BX, 2, v.0 as u64); p.c.s(CX, 2, v.1 as u64); p.c.s(DX, 2, v.2 as u64); } 7 | 8 => { let k = (ax as usize - 7) * 2; let (a, b) = (cx as i16 as i32, dx as i16 as i32); self.mrange[k] = a.min(b); self.mrange[k + 1] = a.max(b); }
            0x0B => { p.c.s(CX, 2, self.mdx as u64); p.c.s(DX, 2, self.mdy as u64); self.mdx = 0; self.mdy = 0; } 0x0C | 0x14 => { let o = self.mcall; self.mcall = (cx, p.c.seg[ES].sel, dx); if ax == 0x14 { p.c.s(CX, 2, o.0 as u64); let _ = p.c.load_seg(ES, o.1); p.c.s(DX, 2, o.2 as u64); } } 0x15 => p.c.s(BX, 2, 64), 0x1B => { p.c.s(BX, 2, 50); p.c.s(CX, 2, 50); p.c.s(DX, 2, 50); } 0x24 => { p.c.s(BX, 2, 0x800); p.c.s(CX, 2, 0x400); } _ => {} }
    }
    /// Should an arrow be drawn, and where in the picture?
    pub fn arrow(&self, w: usize) -> Option<(i32, i32)> { if self.mshow == 0 { Some((if w == 320 { self.mx / 2 } else { self.mx }, self.my)) } else { None } }
}
