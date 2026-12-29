//! The BIOS: what a PC knows before any system starts. Its interrupts land on a special instruction in the ROM area, and the work happens here.
use crate::cpu::*;
use crate::dev::Dev;
use crate::mem::{Bus, Tlb};
use crate::vga::Pic;

/// What a program printed, for somebody who can't see the screen.
pub struct Said { b: [u8; 8192], pub n: usize }
impl Said { pub fn push(&mut self, c: u8) { if self.n < 8192 { self.b[self.n] = c; self.n += 1; } } pub fn text(&self) -> &[u8] { &self.b[..self.n] } }
pub struct Pc<'a> { pub block: bool, pub out: Said, pub c: Cpu<'a, Dev<'a>>, pub vns: u64, pub sec: u64, pub drive: u8, pub cdboot: bool, pub wait: Option<u8>, pub runs: u64, /** Billionths of a second in the PC's own time that eight instructions take. */ pub speed: u64, pub why: Option<&'static str>, pub logh: Option<fn(u8, u64)> }
const ROM: u64 = 0xF_0000;
/// What a key types, by scan code: plain and with shift.
const PLAIN: &[u8; 58] = b"\0\x1b1234567890-=\x08\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 "; const SHIFT: &[u8; 58] = b"\0\x1b!@#$%^&*()_+\x08\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

impl<'a> Pc<'a> {
    pub fn new(ram: &'a mut [u8], tlb: &'a mut [Tlb], dev: Dev<'a>, font: &[u8]) -> Self {
        let mut p = Pc { block: false, out: Said { b: [0; 8192], n: 0 }, c: Cpu::new(ram, tlb, dev), vns: 0, sec: 1_000_000_000, drive: 0x80, cdboot: false, wait: None, runs: 0, speed: 48, why: None, logh: None }; p.c.bus.vga.start(); let n = p.c.ram.len() as u64;
        for i in 0..256u64 { let a = ROM + 0x1000 + i * 4; p.b(a, &[0x0F, 0x3F, i as u8, 0xCF]); p.w32(i * 4, 0xF000 << 16 | (0x1000 + i as u32 * 4)); }          // trap, iret
        p.b(ROM + 0x2000, &[0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF]); p.b(ROM + 0x2010, &[0x50, 0xB0, 0x20, 0xE6, 0xA0, 0xE6, 0x20, 0x58, 0xCF]);                       // interrupts nobody wants: say thanks, go on
        for i in 0..8 { if i > 1 { p.w32((8 + i) * 4, 0xF000_2000); } p.w32((0x70 + i) * 4, 0xF000_2010); }
        p.b(ROM + 0x2020, &[0x1E, 0x50, 0x6A, 0x40, 0x1F, 0x66, 0xFF, 0x06, 0x6C, 0, 0xCD, 0x1C, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0x1F, 0xCF]); p.w32(8 * 4, 0xF000_2020);          // the clock tick
        p.b(ROM + 0x2040, &[0x50, 0x0F, 0x3F, 0x09, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF]); p.w32(9 * 4, 0xF000_2040); p.b(ROM + 0x2060, &[0xCF]); p.w32(0x1C * 4, 0xF000_2060);
        p.b(ROM + 0x3000, &font[..4096]); for i in 0..256 * 8 { let v = font[i / 8 * 16 + i % 8 * 2] | font[i / 8 * 16 + i % 8 * 2 + 1]; p.c.ram[(ROM + 0x4000) as usize + i] = v; } p.w32(0x43 * 4, 0xF000_3000); p.w32(0x1F * 4, 0xF000_4400);
        p.b(ROM + 0xFFF0, &[0xEA, 0, 0x50, 0, 0xF0]); p.b(ROM + 0xFFF5, b"12/29/26\0\xFC"); p.b(ROM + 0x5000, &[0x0F, 0x3F, 0x19]); p.b(ROM + 0x5010, &[0xFB, 0xF4, 0xEB, 0xFD]);
        p.w16(0x413, 639); p.w16(0x410, 0x0021 | 4); p.w16(0x41A, 0x1E); p.w16(0x41C, 0x1E); p.w16(0x480, 0x1E); p.w16(0x482, 0x3E); p.w16(0x40E, 0x9FC0); p.b(0x9FC00, &[1]); p.w16(0x463, 0x3D4); p.w16(0x44A, 80); p.b(0x484, &[24]); p.w16(0x485, 16); p.b(0x449, &[3]); p.w16(0x44C, 4096); p.w16(0x460, 0x0D0E); p.b(0x475, &[!p.c.bus.hd.is_empty() as u8]);
        p.c.hle = true; p.c.r[SP] = 0x7C00; p.c.fl = F_IF; p.c.seg = [Seg::real(0); 6]; let _ = n; p
    }
    pub fn b(&mut self, a: u64, d: &[u8]) { self.c.ram[a as usize..a as usize + d.len()].copy_from_slice(d); }
    pub fn w16(&mut self, a: u64, v: u16) { self.b(a, &v.to_le_bytes()); } pub fn w32(&mut self, a: u64, v: u32) { self.b(a, &v.to_le_bytes()); }
    pub fn r16(&self, a: u64) -> u16 { u16::from_le_bytes(self.c.ram[a as usize..a as usize + 2].try_into().unwrap()) } pub fn r32(&self, a: u64) -> u32 { u32::from_le_bytes(self.c.ram[a as usize..a as usize + 4].try_into().unwrap()) }
    fn sa(&self, s: usize, o: u64) -> u64 { self.c.seg[s].base + (o & 0xFFFF) }
    fn go(&mut self, seg: u16, off: u16) { for i in [ES, DS, SS, CS] { self.c.seg[i] = Seg::real(if i == CS { seg } else { 0 }); } self.c.ip = off as u64; self.c.fpage = !0; }
    /// Start from the CD (the "no emulation" kind, like Tandem's own), or from a disk's first sector.
    pub fn boot(&mut self) -> Result<(), &'static str> {
        let cd = self.c.bus.cd;
        if cd.len() > 18 * 2048 && &cd[17 * 2048 + 1..17 * 2048 + 6] == b"CD001" && cd[17 * 2048 + 7..].starts_with(b"EL TORITO") {
            let at = |o: usize| u32::from_le_bytes(cd[o..o + 4].try_into().unwrap()) as usize; let cat = at(17 * 2048 + 0x47) * 2048; if cat + 64 > cd.len() || cd[cat] != 1 || cd[cat + 32] != 0x88 { return Err("This disc doesn't start by itself."); } if cd[cat + 33] & 15 != 0 { return Err("This disc starts like a floppy, which isn't supported."); }
            let seg = u16::from_le_bytes([cd[cat + 34], cd[cat + 35]]); let seg = if seg == 0 { 0x7C0 } else { seg }; let n = (u16::from_le_bytes([cd[cat + 38], cd[cat + 39]]) as usize).clamp(1, 1024) * 512; let lba = at(cat + 40) * 2048; if lba + n > cd.len() { return Err("This disc is damaged."); }
            let (lo, d) = ((seg as usize) << 4, &cd[lba..lba + n]); self.c.ram[lo..lo + n].copy_from_slice(d); self.drive = 0xE0; self.cdboot = true; self.c.r[DX] = 0xE0; if seg == 0x7C0 { self.go(0, 0x7C00); } else { self.go(seg, 0); } return Ok(());
        }
        let h = &self.c.bus.hd; if h.len() < 512 || h[510] != 0x55 || h[511] != 0xAA { return Err("There is nothing on this disk that can start."); }
        let s: [u8; 512] = h[..512].try_into().unwrap(); self.b(0x7C00, &s); self.drive = if self.c.bus.hd.len() <= 2_949_120 { 0 } else { 0x80 }; self.c.r[DX] = self.drive as u64; self.go(0, 0x7C00); Ok(())
    }
    /// Run until the machine's clock reaches `until` (nanoseconds) or `max` instructions are done.
    pub fn run(&mut self, until: u64, max: u64, dos: &mut dyn FnMut(&mut Pc<'a>, u8) -> bool) -> bool {
        let mut n = 0u64;
        while n < max && self.vns < until && self.why.is_none() {
            self.c.bus.time(self.vns); if self.vns >= self.sec { self.sec = self.vns + 1_000_000_000; self.c.bus.second(); } if self.c.bus.reset { self.why = Some("The computer restarted itself."); break; }
            if self.c.fl & F_IF != 0 && self.c.bus.pending() { if let Some(v) = self.c.bus.intr() { self.c.irq(v); } }
            if let Some(v) = self.wait { if !self.service(v, dos) { let t = self.c.bus.next(); self.vns = t.min(until); self.poke_irq(); continue; } }
            self.c.tsc = self.c.tsc.max(self.vns); let s = 2000; let stop = self.c.run(s); let did = (s - self.c.left.max(0)).max(1) as u64; n += did; self.runs += did; self.vns += (did * self.speed).div_ceil(8);
            match stop { Stop::Slice => {} Stop::Halt => { let t = self.c.bus.next(); if self.c.fl & F_IF == 0 { self.why = Some("The program stopped the computer."); break; } if !self.c.bus.pending() { self.vns = t.min(until).max(self.vns); } }
                Stop::Hle(v) => { self.service(v, dos); } Stop::Shutdown => { self.why = Some("The program crashed the computer."); } Stop::Unknown => { self.why = Some("This program uses something this computer doesn't have."); } }
        }
        self.why.is_none()
    }
    /// While a BIOS call waits for a key, interrupts go on.
    fn poke_irq(&mut self) { self.c.bus.time(self.vns); if self.c.bus.pending() { if let Some(v) = self.c.bus.intr() { let ip = self.c.ip; let ifl = self.c.fl; self.c.fl |= F_IF; self.c.irq(v); for _ in 0..400 { if self.c.ip == ip && self.c.seg[CS].sel == 0xF000 { break; } if let Stop::Hle(v) = self.c.run(1) { if v == 9 { self.int9(); } } } self.c.fl = ifl; } } }
    /// Do a call; false: it has to wait.
    fn service(&mut self, v: u8, dos: &mut dyn FnMut(&mut Pc<'a>, u8) -> bool) -> bool {
        if let Some(l) = self.logh { l(v, self.c.r[AX] & 0xFFFF | (self.c.r[BX] & 0xFFFF) << 16 | (self.c.r[DX] & 0xFFFF) << 32 | (self.c.seg[CS].sel as u64) << 48); } let mut done = true;
        for s in self.c.seg.iter_mut() { if s.base > 0xF_FFF0 { s.base = (s.sel as u64) << 4; } }              // left over from protected mode; the BIOS and DOS only know the first megabyte
        if v == 9 { self.int9(); } else if dos(self, v) { done = !core::mem::take(&mut self.block); } else { match v { 0x10 => self.int10(), 0x11 => { let e = self.r16(0x410); self.c.s(AX, 2, e as u64); } 0x12 => self.c.s(AX, 2, 639), 0x13 => self.int13(), 0x14 | 0x17 => self.c.r[AX] &= !0xFF00, 0x15 => self.int15(), 0x16 => done = self.int16(), 0x1A => self.int1a(),
            0x19 => { if let Err(e) = self.boot() { self.why = Some(e); } } 0x18 => self.why = Some("There is nothing on this disk that can start."), _ => {} } }
        self.wait = if done { None } else { Some(v) }; done
    }
    /// Change the flags the caller gets back.
    pub fn carry(&mut self, on: bool) { self.fbit(1, on); } pub fn fbit(&mut self, b: u8, on: bool) { let a = self.sa(SS, self.c.r[SP].wrapping_add(4)) as usize; self.c.ram[a] = self.c.ram[a] & !b | if on { b } else { 0 }; }
    /// Type a character the way a person at an American keyboard would. False: the keyboard is still busy.
    pub fn type_char(&mut self, ch: u8) -> bool {
        if !self.c.bus.keys_idle() { return false; } let ch = if ch == 10 { 13 } else { ch };
        for (t, sh) in [(PLAIN, false), (SHIFT, true)] { if let Some(k) = t.iter().position(|&x| x == ch && x != 0) { let k = k as u16; let b = &mut self.c.bus; if sh { b.key(0x2A, true); } b.key(k, true); b.key(k, false); if sh { b.key(0x2A, false); } return true; } } true
    }
    fn ah(&self) -> u8 { (self.c.r[AX] >> 8) as u8 } fn al(&self) -> u8 { self.c.r[AX] as u8 } fn sah(&mut self, v: u8) { self.c.r[AX] = self.c.r[AX] & !0xFF00 | (v as u64) << 8; }

    // ---- screen
    fn cursor(&mut self) { let pg = self.c.ram[0x462] as u64; let (x, y) = (self.c.ram[0x450 + 2 * pg as usize] as u16, self.c.ram[0x451 + 2 * pg as usize] as u16); let o = pg as u16 * (self.r16(0x44C) / 2) + y * self.r16(0x44A) + x; let v = &mut self.c.bus.vga; v.crt[14] = (o >> 8) as u8; v.crt[15] = o as u8; }
    fn cell(&mut self, pg: usize, x: usize, y: usize) -> usize { pg * self.r16(0x44C) as usize / 2 + y * self.r16(0x44A) as usize + x }
    fn scroll(&mut self, up: bool, n: usize, attr: u8, t: usize, l: usize, b: usize, r: usize) {
        let rows = b.saturating_sub(t) + 1; let n = if n == 0 || n > rows { rows } else { n }; let pg = self.c.ram[0x462] as usize;
        if self.c.bus.vga.pic() != Pic::Text { let h = self.r16(0x485) as usize; let (w, _) = self.c.bus.vga.size(); if self.c.bus.vga.pic() == Pic::Planes { let st = w / 8; for y in 0..rows * h { let y = if up { y } else { rows * h - 1 - y }; let src = if up { y + n * h } else { y.wrapping_sub(n * h) }; for x in l..=r.min(st - 1) { for p in 0..4 { let v = if src < rows * h { self.c.bus.vga.pl[p][(t * h + src) * st + x] } else if attr >> p & 1 != 0 { 255 } else { 0 }; self.c.bus.vga.pl[p][(t * h + y) * st + x] = v; } } } } return; }
        for i in 0..rows { let y = if up { t + i } else { b - i }; for x in l..=r { let to = self.cell(pg, x, y) & 0x7FFF; let v = if i + n < rows { let f = self.cell(pg, x, if up { y + n } else { y - n }) & 0x7FFF; (self.c.bus.vga.pl[0][f], self.c.bus.vga.pl[1][f]) } else { (32, attr) }; self.c.bus.vga.pl[0][to] = v.0; self.c.bus.vga.pl[1][to] = v.1; } }
    }
    fn glyph(&mut self, ch: u8, col: u8, x: usize, y: usize) {
        let h = self.r16(0x485) as usize; let v = &mut self.c.bus.vga; for r in 0..h { let g = self.c.ram[ROM as usize + if h == 8 { 0x4000 + ch as usize * 8 + r } else { 0x3000 + ch as usize * 16 + r.min(15) }];
            match v.pic() { Pic::Bytes => for i in 0..8 { let q = (y * h + r) * 320 + x * 8 + i; if q < 64000 { v.pl[q & 3][q & !3] = if g >> (7 - i) & 1 != 0 { col } else { 0 }; } }, Pic::Planes => { let st = v.crt[0x13] as usize * 2; let q = (y * h + r) * st + x; for p in 0..4 { let ink = if col >> p & 1 != 0 { g } else { 0 }; if q < 65536 { v.pl[p][q] = if col & 128 != 0 { v.pl[p][q] ^ ink } else { ink }; } } } _ => {} } }
    }
    pub fn tty(&mut self, ch: u8, col: u8) {
        let pg = self.c.ram[0x462] as usize; let (cols, rows) = (self.r16(0x44A) as usize, self.c.ram[0x484] as usize + 1); let (mut x, mut y) = (self.c.ram[0x450 + 2 * pg] as usize, self.c.ram[0x451 + 2 * pg] as usize);
        match ch { 7 => {} 8 => x = x.saturating_sub(1), 10 => y += 1, 13 => x = 0, _ => { if self.c.bus.vga.pic() == Pic::Text { let o = self.cell(pg, x, y) & 0x7FFF; self.c.bus.vga.pl[0][o] = ch; } else { self.glyph(ch, col, x, y); } x += 1; if x >= cols { x = 0; y += 1; } } }
        if y >= rows { let at = if self.c.bus.vga.pic() == Pic::Text { let o = self.cell(pg, 0, rows - 1) & 0x7FFF; self.c.bus.vga.pl[1][o] } else { 0 }; self.scroll(true, 1, at, 0, 0, rows - 1, cols - 1); y = rows - 1; } self.c.ram[0x450 + 2 * pg] = x as u8; self.c.ram[0x451 + 2 * pg] = y as u8; self.cursor();
    }
    fn int10(&mut self) {
        let (ah, al, bx, cx, dx) = (self.ah(), self.al(), self.c.r[BX] as u16, self.c.r[CX] as u16, self.c.r[DX] as u16); let pg = (bx >> 8) as usize & 7;
        match ah {
            0 => { let m = al & 127; self.c.bus.vga.set(m, al & 128 == 0); let (c, r, h, pgsz) = match m { 0 | 1 => (40, 25, 16, 2048), 4 | 5 | 0x0D | 0x13 => (40, 25, 8, 8192), 6 | 0x0E => (80, 25, 8, 16384), 0x0F | 0x10 => (80, 25, 14, 32768), 0x11 | 0x12 => (80, 30, 16, 0xA000), _ => (80, 25, 16, 4096) }; self.b(0x449, &[m]); self.w16(0x44A, c); self.b(0x484, &[r - 1]); self.w16(0x485, h); self.w16(0x44C, pgsz); self.b(0x450, &[0; 18]); self.cursor(); }
            1 => { self.w16(0x460, cx); let v = &mut self.c.bus.vga; v.crt[10] = (cx >> 8) as u8 & 0x3F; v.crt[11] = cx as u8 & 31; if v.crt[11] < 8 { v.crt[10] = v.crt[10] & 32 | (v.crt[10] & 31) * 2; v.crt[11] = v.crt[11] * 2 + 1; } } 2 => { self.c.ram[0x450 + 2 * pg] = dx as u8; self.c.ram[0x451 + 2 * pg] = (dx >> 8) as u8; self.cursor(); }
            3 => { let p = self.r16(0x450 + 2 * pg as u64); let c = self.r16(0x460); self.c.s(DX, 2, p as u64); self.c.s(CX, 2, c as u64); } 5 => { let o = al as u16 * (self.r16(0x44C) / if self.c.bus.vga.pic() == Pic::Text { 2 } else { 1 }); self.b(0x462, &[al & 7]); let v = &mut self.c.bus.vga; v.crt[12] = (o >> 8) as u8; v.crt[13] = o as u8; self.cursor(); }
            6 | 7 => { let mc = self.r16(0x44A) as usize - 1; let mr = self.c.ram[0x484] as usize; self.scroll(ah == 6, al as usize, (bx >> 8) as u8, (cx >> 8) as usize, cx as usize & 255, (dx as usize >> 8).min(mr), (dx as usize & 255).min(mc)); }
            8 => { let (x, y) = (self.c.ram[0x450 + 2 * pg] as usize, self.c.ram[0x451 + 2 * pg] as usize); let o = self.cell(pg, x, y) & 0x7FFF; let v = self.c.bus.vga.pl[0][o] as u64 | (self.c.bus.vga.pl[1][o] as u64) << 8; self.c.s(AX, 2, v); }
            9 | 10 => { let (x, y) = (self.c.ram[0x450 + 2 * pg] as usize, self.c.ram[0x451 + 2 * pg] as usize); if self.c.bus.vga.pic() == Pic::Text { for i in 0..cx as usize { let o = (self.cell(pg, x, y) + i) & 0x7FFF; self.c.bus.vga.pl[0][o] = al; if ah == 9 { self.c.bus.vga.pl[1][o] = bx as u8; } } } else { let cols = self.r16(0x44A) as usize; for i in 0..(cx as usize).min(cols) { self.glyph(al, bx as u8, x + i, y); } } }
            0x0C => { let (x, y) = (cx as usize, dx as usize); let v = &mut self.c.bus.vga; match v.pic() { Pic::Bytes => { let q = y * 320 + x; if q < 65536 { v.pl[q & 3][q & !3] = al; } } Pic::Planes => { let q = y * v.crt[0x13] as usize * 2 + x / 8; let b = 128 >> (x & 7); if q < 65536 { for p in 0..4 { let on = al >> p & 1 != 0; let o = v.pl[p][q]; v.pl[p][q] = if al & 128 != 0 { if on { o ^ b } else { o } } else if on { o | b } else { o & !b }; } } } _ => {} } }
            0x0D => { let (x, y) = (cx as usize, dx as usize); let v = &self.c.bus.vga; let mut r = 0; match v.pic() { Pic::Bytes => { let q = y * 320 + x; if q < 65536 { r = v.pl[q & 3][q & !3]; } } Pic::Planes => { let q = y * v.crt[0x13] as usize * 2 + x / 8; if q < 65536 { for p in 0..4 { r |= (v.pl[p][q] >> (7 - (x & 7)) & 1) << p; } } } _ => {} } self.c.r[AX] = self.c.r[AX] & !255 | r as u64; }
            0x0E => self.tty(al, bx as u8), 0x0F => { let v = self.c.ram[0x449] as u64 | (self.r16(0x44A) as u64) << 8; self.c.s(AX, 2, v); let p = self.c.ram[0x462] as u64; self.c.r[BX] = self.c.r[BX] & !0xFF00 | p << 8; }
            0x10 => match al { 0 => self.c.bus.vga.at[bx as usize & 31] = (bx >> 8) as u8, 1 => self.c.bus.vga.at[17] = (bx >> 8) as u8, 2 => { let a = self.sa(ES, dx as u64) as usize; for i in 0..17 { self.c.bus.vga.at[i] = self.c.ram[a + i]; } } 3 => { let v = &mut self.c.bus.vga; v.at[16] = v.at[16] & !8 | (bx as u8 & 1) << 3; } 0x10 => self.c.bus.vga.dac[bx as usize & 255] = [(dx >> 8) as u8 & 63, (cx >> 8) as u8 & 63, cx as u8 & 63], 0x12 => { let a = self.sa(ES, dx as u64) as usize; for i in 0..cx as usize { for k in 0..3 { self.c.bus.vga.dac[(bx as usize + i) & 255][k] = self.c.ram[a + 3 * i + k] & 63; } } } 0x15 => { let d = self.c.bus.vga.dac[bx as usize & 255]; self.c.s(DX, 2, (d[0] as u64) << 8); self.c.s(CX, 2, (d[1] as u64) << 8 | d[2] as u64); } 0x17 => { let a = self.sa(ES, dx as u64) as usize; for i in 0..cx as usize { for k in 0..3 { self.c.ram[a + 3 * i + k] = self.c.bus.vga.dac[(bx as usize + i) & 255][k]; } } } _ => {} },
            0x11 => match al { 0x12 | 2 => { self.w16(0x485, 8); self.b(0x484, &[49]); self.c.bus.vga.crt[9] = 0x47; } 0x14 | 4 => { self.w16(0x485, 16); self.b(0x484, &[24]); self.c.bus.vga.crt[9] = 0x4F; } 0x30 => { let h = self.r16(0x485); let r = self.c.ram[0x484]; self.c.s(CX, 2, h as u64); self.c.r[DX] = self.c.r[DX] & !255 | r as u64; let o = if matches!(bx >> 8, 3 | 4) { 0x4000 } else { 0x3000 } + if bx >> 8 == 4 { 0x400 } else { 0 }; let _ = self.c.load_seg(ES, 0xF000); self.c.s(BP, 2, o); } _ => {} },
            0x12 => if bx & 255 == 0x10 { self.c.s(BX, 2, 3); self.c.s(CX, 2, 9); } else if bx & 255 >= 0x30 { self.c.r[AX] = self.c.r[AX] & !255 | 0x12; },
            0x13 => { let a = self.sa(ES, self.c.r[BP]) as usize; let p = 2 * pg; let old = self.r16(0x450 + p as u64); self.w16(0x450 + p as u64, dx); let mut i = 0; for _ in 0..cx { let ch = self.c.ram[a + i]; i += 1; let at = if al & 2 != 0 { i += 1; self.c.ram[a + i - 1] } else { bx as u8 }; if !matches!(ch, 7 | 8 | 10 | 13) && self.c.bus.vga.pic() == Pic::Text { let (x, y) = (self.c.ram[0x450 + p] as usize, self.c.ram[0x451 + p] as usize); let o = self.cell(pg, x, y) & 0x7FFF; self.c.bus.vga.pl[1][o] = at; } self.tty(ch, at); } if al & 1 == 0 { self.w16(0x450 + p as u64, old); self.cursor(); } }
            0x1A => { self.c.r[AX] = self.c.r[AX] & !255 | 0x1A; if al == 0 { self.c.s(BX, 2, 8); } } 0x4F => self.vbe(al, bx, cx), _ => {}
        }
    }
    fn vbe(&mut self, al: u8, bx: u16, cx: u16) {
        const M: [(u16, u16, u16); 5] = [(0x112, 640, 480), (0x115, 800, 600), (0x118, 1024, 768), (0x141, 1280, 800), (0x142, 1280, 720)]; let di = self.sa(ES, self.c.r[DI]); let mut ok = true;
        match al {
            0 => { self.b(di, b"VESA"); self.w16(di + 4, 0x300); self.w32(di + 6, 0xF000_6000); self.w32(di + 10, 1); let (s, o) = (self.c.seg[ES].sel, self.c.r[DI] as u16); self.w32(di + 14, (s as u32) << 16 | (o + 0x40) as u32); self.w16(di + 18, 128); self.b(ROM + 0x6000, b"Tandem\0"); for (i, m) in M.iter().enumerate() { self.w16(di + 0x40 + 2 * i as u64, m.0); } self.w16(di + 0x40 + 2 * M.len() as u64, 0xFFFF); }
            1 => { if let Some(m) = M.iter().find(|m| m.0 == cx & 0x1FF) { for i in 0..256 { self.c.ram[di as usize + i] = 0; } let fb = self.fb(); self.w16(di, 0x9B); self.w16(di + 16, m.1 * 4); self.w16(di + 18, m.1); self.w16(di + 20, m.2); self.b(di + 22, &[8, 16, 1, 32, 1, 6, 0, 0, 1, 8, 16, 8, 8, 8, 0, 8, 24]); self.w32(di + 40, fb as u32); self.w16(di + 50, m.1 * 4); } else { ok = false; } }
            2 => { let n = bx & 0x1FF; if n < 0x100 { let a = self.c.r[AX]; self.c.r[AX] = n as u64; self.int10(); self.c.r[AX] = a; } else if let Some(m) = M.iter().find(|m| m.0 == n) { let fb = self.fb(); let v = &mut self.c.bus.vga; v.flat = true; v.fw = m.1 as usize; v.fh = m.2 as usize; v.fb = fb; let e = (fb as usize + v.fw * v.fh * 4).min(self.c.ram.len()); self.c.ram[fb as usize..e].fill(0); } else { ok = false; } }
            3 => { let v = &self.c.bus.vga; let m = if v.flat { M.iter().find(|m| m.1 as usize == v.fw && m.2 as usize == v.fh).map_or(3, |m| m.0) } else { v.mode as u16 }; self.c.s(BX, 2, m as u64); } _ => ok = false,
        }
        self.c.s(AX, 2, if ok { 0x4F } else { 0x14F });
    }
    /// The flat picture sits in the last 8 MB of memory, which programs are told is taken.
    fn fb(&self) -> u64 { (self.c.ram.len() as u64 - (8 << 20)) & !0xFFFFF }

    // ---- disks
    fn int13(&mut self) {
        let (ah, dl) = (self.ah(), self.c.r[DX] as u8); let cd = dl == 0xE0; let there = if cd { !self.c.bus.cd.is_empty() } else { dl == self.drive.min(0x80) && !self.c.bus.hd.is_empty() || dl == 0x80 && !self.c.bus.hd.is_empty() }; let size = self.c.bus.hd.len() as u64 / 512; let (heads, spt) = if dl < 0x80 { (2, if size > 2880 { 36 } else if size > 1440 { 18 } else { 9 }) } else { (255, 63) };
        if ah == 0 || ah == 1 { self.sah(0); return self.carry(false); } if !there { self.sah(1); return self.carry(true); }
        let mut e = 0u8;
        match ah {
            2 | 3 if !cd => { let (cx, dh) = (self.c.r[CX], self.c.r[DX] >> 8 & 255); let cyl = cx >> 8 & 255 | (cx & 0xC0) << 2; let lba = (cyl * heads + dh) * spt + (cx & 63).wrapping_sub(1); let a = self.sa(ES, self.c.r[BX]); let n = self.al() as u64; if !self.disk(false, ah == 3, lba, n, a) { e = 4; } }
            4 | 0x0D | 0x10 | 0x11 => {} 8 if !cd => { let c = (size / heads / spt).clamp(1, 1024) - 1; self.c.s(CX, 2, (c & 255) << 8 | (c >> 2 & 0xC0) | spt); self.c.s(DX, 2, (heads - 1) << 8 | 1); if dl < 0x80 { self.c.s(BX, 2, 4); } }
            0x15 => { self.sah(if dl < 0x80 { 1 } else { 3 }); self.c.s(CX, 2, size >> 16); self.c.s(DX, 2, size); return self.carry(false); } 0x41 => { self.c.s(BX, 2, 0xAA55); self.c.s(CX, 2, 1); self.sah(0x21); return self.carry(false); }
            0x42 | 0x43 => { let p = self.sa(DS, self.c.r[SI]); let n = self.r16(p + 2) as u64; let (o, s) = (self.r16(p + 4) as u64, self.r16(p + 6) as u64); let lba = self.r32(p + 8) as u64; if !self.disk(cd, ah == 0x43, lba, n, s * 16 + o) { e = 4; } } 0x44 | 0x47 => {}
            0x48 => { let p = self.sa(DS, self.c.r[SI]); let ss = if cd { 2048 } else { 512 }; let n = if cd { self.c.bus.cd.len() as u64 / 2048 } else { size }; self.w16(p, 26); self.w16(p + 2, 2); self.w32(p + 4, (n / 1008) as u32); self.w32(p + 8, 16); self.w32(p + 12, 63); self.w32(p + 16, n as u32); self.w32(p + 20, 0); self.w16(p + 24, ss); }
            0x4B => { let p = self.sa(DS, self.c.r[SI]); self.b(p, &[19, 0, 0xE0, 0]); for i in 4..19 { self.b(p + i, &[0]); } } _ => e = 1,
        }
        self.sah(e); self.b(0x441, &[e]); self.carry(e != 0);
    }
    fn disk(&mut self, cd: bool, wr: bool, lba: u64, n: u64, a: u64) -> bool {
        let ss = if cd { 2048 } else { 512 }; let (o, len) = ((lba * ss) as usize, (n * ss) as usize); let a = a as usize; if a + len > self.c.ram.len() { return false; }
        if cd { if wr || o + len > self.c.bus.cd.len() { return false; } self.c.ram[a..a + len].copy_from_slice(&self.c.bus.cd[o..o + len]); return true; }
        if o + len > self.c.bus.hd.len() { return false; } if wr { self.c.bus.hd[o..o + len].copy_from_slice(&self.c.ram[a..a + len]); self.c.bus.hdirty = true; } else { self.c.ram[a..a + len].copy_from_slice(&self.c.bus.hd[o..o + len]); } true
    }

    // ---- the rest
    fn int15(&mut self) {
        let top = self.fb(); let (ax, ah) = (self.c.r[AX] as u16, self.ah());
        match (ax, ah) {
            (0xE820, _) => { let i = self.c.r[BX] as u32; let t: [(u64, u64, u32); 5] = [(0, 0x9FC00, 1), (0x9FC00, 0x400, 2), (0xF0000, 0x10000, 2), (0x100000, top - 0x100000, 1), (top, 8 << 20, 2)]; if i as usize >= t.len() { return self.carry(true); } let e = t[i as usize]; let a = self.sa(ES, self.c.r[DI]); for (k, v) in [e.0 as u32, (e.0 >> 32) as u32, e.1 as u32, (e.1 >> 32) as u32, e.2].iter().enumerate() { self.w32(a + 4 * k as u64, *v); } self.c.s(AX, 4, 0x534D4150); self.c.s(CX, 4, 20); self.c.s(BX, 4, if i == 4 { 0 } else { i as u64 + 1 }); self.carry(false); }
            (0xE801, _) => { let k = (top / 1024 - 1024).min(15360); let m = if top > 16 << 20 { (top - (16 << 20)) >> 16 } else { 0 }; self.c.s(AX, 2, k); self.c.s(CX, 2, k); self.c.s(BX, 2, m); self.c.s(DX, 2, m); self.carry(false); } (_, 0x88) => { let k = (top / 1024 - 1024).min(64512); self.c.s(AX, 2, k); self.carry(false); }
            (_, 0x87) => { let g = self.sa(ES, self.c.r[SI]); let f = |s: &Self, o: u64| s.r16(g + o + 2) as u64 | (s.c.ram[(g + o + 4) as usize] as u64) << 16 | (s.c.ram[(g + o + 7) as usize] as u64) << 24; let (s, d) = (f(self, 16) as usize, f(self, 24) as usize); let n = (self.c.r[CX] as usize & 0xFFFF) * 2; let l = self.c.ram.len(); let ok = s + n <= l && d + n <= l; if ok { self.c.ram.copy_within(s..s + n, d); } self.sah(!ok as u8); self.carry(!ok); }
            (_, 0x86) => { self.vns += ((self.c.r[CX] & 0xFFFF) << 16 | self.c.r[DX] & 0xFFFF) * 1000; self.carry(false); } (_, 0x24) => { if ax == 0x2403 { self.c.s(BX, 2, 3); } else if ax == 0x2402 { self.c.r[AX] = self.c.r[AX] & !255 | 1; } self.sah(0); self.carry(false); }
            (_, 0xC0) => { self.b(ROM + 0x6100, &[8, 0, 0xFC, 1, 0, 0x70, 0, 0, 0, 0]); let _ = self.c.load_seg(ES, 0xF000); self.c.s(BX, 2, 0x6100); self.sah(0); self.carry(false); } _ => { self.sah(0x86); self.carry(true); }
        }
    }
    fn int1a(&mut self) { match self.ah() { 0 => { let t = self.r32(0x46C); self.c.s(DX, 2, t as u64); self.c.s(CX, 2, t as u64 >> 16); self.c.r[AX] &= !255; } 1 => { let t = (self.c.r[CX] as u32) << 16 | self.c.r[DX] as u32 & 0xFFFF; self.w32(0x46C, t); } 2 => { let m = self.c.bus.cmos; self.c.s(CX, 2, (m[4] as u64) << 8 | m[2] as u64); self.c.s(DX, 2, (m[0] as u64) << 8); self.carry(false); } 4 => { let m = self.c.bus.cmos; self.c.s(CX, 2, (m[0x32] as u64) << 8 | m[9] as u64); self.c.s(DX, 2, (m[8] as u64) << 8 | m[7] as u64); self.carry(false); } _ => self.carry(true) } }
    fn int9(&mut self) {
        let sc = self.c.bus.inp(0x60, 1) as u8; let mut f = self.c.ram[0x417]; if sc == 0xE0 { self.c.ram[0x496] |= 2; return; } let ext = self.c.ram[0x496] & 2 != 0; self.c.ram[0x496] &= !2; let k = sc & 127; let up = sc & 128 != 0;
        let b = match k { 0x36 if !ext => 1, 0x2A if !ext => 2, 0x1D => 4, 0x38 => 8, _ => 0 }; if b != 0 { f = if up { f & !b } else { f | b }; self.c.ram[0x417] = f; return; } if up { return; } if k == 0x3A { self.c.ram[0x417] ^= 64; return; } if k == 0x45 { self.c.ram[0x417] ^= 32; return; }
        let (sh, ct, al) = (f & 3 != 0, f & 4 != 0, f & 8 != 0); let mut s = k; let mut a = 0u8;
        match k { 1..=0x39 => { let c = PLAIN[k as usize]; a = if sh != (f & 64 != 0 && c.is_ascii_lowercase()) { SHIFT[k as usize] } else { c }; if al { a = 0; if (2..=13).contains(&k) { s = k + 0x76; } } else if ct { a = match c { b'a'..=b'z' => c - 96, 8 => 127, 13 => 10, b'[' => 27, b'\\' => 28, b']' => 29, b' ' => 32, _ => 0 }; } if ext { a = if k == 0x35 { b'/' } else { a }; } }
            0x3B..=0x44 => s = k + if al { 0x2D } else if ct { 0x23 } else if sh { 0x19 } else { 0 }, 0x57 | 0x58 => s = k + 0x2E, 0x47..=0x53 => { if !ext && (f & 32 != 0) != sh { a = b"789-456+1230."[k as usize - 0x47]; } else if ct { s = match k { 0x4B => 0x73, 0x4D => 0x74, 0x47 => 0x77, 0x4F => 0x75, 0x49 => 0x84, 0x51 => 0x76, _ => k }; } else if k == 0x4A { a = b'-'; } else if k == 0x4E { a = b'+'; } } _ => return }
        let t = self.r16(0x41C); let n = if t + 2 >= 0x3E { 0x1E } else { t + 2 }; if n != self.r16(0x41A) { self.w16(0x400 + t as u64, (s as u16) << 8 | a as u16); self.w16(0x41C, n); }
    }
    pub fn key_ready(&self) -> Option<u16> { let h = self.r16(0x41A); if h == self.r16(0x41C) { None } else { Some(self.r16(0x400 + h as u64)) } }
    pub fn key_take(&mut self) -> Option<u16> { let k = self.key_ready()?; let h = self.r16(0x41A); self.w16(0x41A, if h + 2 >= 0x3E { 0x1E } else { h + 2 }); Some(k) }
    fn int16(&mut self) -> bool { match self.ah() { 0 | 0x10 => match self.key_take() { Some(k) => { self.c.s(AX, 2, k as u64); true } None => false }, 1 | 0x11 => { match self.key_ready() { Some(k) => { self.c.s(AX, 2, k as u64); self.fbit(64, false); } None => self.fbit(64, true) } true } 2 | 0x12 => { let f = self.c.ram[0x417]; self.c.r[AX] = self.c.r[AX] & !255 | f as u64; true } 5 => { let k = self.c.r[CX] as u16; let t = self.r16(0x41C); let n = if t + 2 >= 0x3E { 0x1E } else { t + 2 }; if n != self.r16(0x41A) { self.w16(0x400 + t as u64, k); self.w16(0x41C, n); self.c.r[AX] &= !255; } else { self.c.r[AX] |= 1; } true } _ => true } }
}
