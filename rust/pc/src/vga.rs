//! A VGA card: text, the 16-colour planes and 256 colours, plus one big flat picture for VESA modes.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Pic { Text, Planes, Bytes, Cga, Flat }
pub struct Vga {
    pub mode: u8, pub pl: [[u8; 65536]; 4], pub lat: [u8; 4], pub seq: [u8; 8], pub gc: [u8; 16], pub at: [u8; 32], pub crt: [u8; 32], pub dac: [[u8; 3]; 256],
    si: u8, gi: u8, ai: u8, aflip: bool, ci: u8, dr: u16, dw: u16, dstate: u8, pub misc: u8, pel: u8, tick: u8, pub flat: bool, pub fw: usize, pub fh: usize, pub fb: u64,
}
const EGA: [u8; 16] = [0, 1, 2, 3, 4, 5, 0x14, 7, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F];
impl Vga {
    /// Starts in 80 by 25 text. `self` is big, so it is made in place.
    pub fn start(&mut self) { self.fb = 0xE000_0000; self.set(3, true); }
    pub fn set(&mut self, m: u8, clear: bool) {
        self.mode = m; self.flat = false; self.seq = [3, 0, 15, 0, 6, 0, 0, 0]; self.gc = [0; 16]; self.gc[8] = 255; self.gc[7] = 15; self.crt = [0; 32]; self.pel = 255; self.misc = 0x67; self.lat = [0; 4]; self.aflip = false;
        for i in 0..32 { self.at[i] = if i < 16 { i as u8 } else { 0 }; } self.at[18] = 15;
        for (i, d) in self.dac.iter_mut().enumerate() { *d = pal(i, m == 0x13); }
        match m {
            0x13 => { self.seq[4] = 14; self.gc[5] = 0x40; self.gc[6] = 5; self.crt[0x13] = 40; self.crt[0x14] = 0x40; self.crt[0x17] = 0xA3; self.crt[9] = 0x41; }
            0x0D..=0x12 => { self.gc[6] = 5; self.crt[0x13] = if m == 0x0D { 20 } else { 40 }; self.crt[0x17] = 0xE3; if m != 0x11 { self.at[..16].copy_from_slice(&EGA); } if m == 0x0D || m == 0x0E { self.at[..16].copy_from_slice(&[0, 1, 2, 3, 4, 5, 6, 7, 16, 17, 18, 19, 20, 21, 22, 23]); } }
            4..=6 => { self.gc[6] = 15; self.gc[5] = 0x30; self.crt[0x13] = 40; if m != 6 { let c = [0, 11, 13, 15]; for (i, v) in c.iter().enumerate() { self.at[i] = EGA[*v]; } } else { self.at[1] = 0x3F; } }
            _ => { self.gc[6] = 14; self.gc[5] = 0x10; self.crt[0x13] = if m < 2 { 20 } else { 40 }; self.at[..16].copy_from_slice(&EGA); self.at[16] = 12; self.crt[9] = 0x4F; self.crt[10] = 13; self.crt[11] = 14; }
        }
        self.crt[1] = if m < 2 { 39 } else { 79 };
        if clear { for p in self.pl.iter_mut() { p.fill(0); } if self.pic() == Pic::Text { for i in 0..32768 { self.pl[0][i] = 32; self.pl[1][i] = 7; } } }
    }
    pub fn keep(&mut self, s: &mut crate::snap::Io) { for p in self.pl.iter_mut() { s.bytes(p); } keep!(s, self.mode, self.lat, self.seq, self.gc, self.at, self.crt, self.dac, self.si, self.gi, self.ai, self.aflip, self.ci, self.dr, self.dw, self.dstate, self.misc, self.pel, self.tick, self.flat, self.fw, self.fh, self.fb); self.dr %= 768; self.dw %= 768; }
    pub fn pic(&self) -> Pic { if self.flat { Pic::Flat } else if self.gc[6] & 1 == 0 { Pic::Text } else if self.gc[5] & 0x40 != 0 { Pic::Bytes } else if self.gc[5] & 0x20 != 0 || self.mode == 6 { Pic::Cga } else { Pic::Planes } }
    pub fn size(&self) -> (usize, usize) { match self.pic() { Pic::Flat => (self.fw, self.fh), Pic::Text => (if self.crt[1] < 50 { 320 } else { 640 }, 400), Pic::Bytes => if self.lines() > 200 && self.crt[9] & 31 == 0 { (320, self.lines().min(480)) } else { (320, self.lines().clamp(200, 240)) }, Pic::Cga => (if self.mode == 6 { 640 } else { 320 }, 200), Pic::Planes => (match self.mode { 0x0D => 320, _ => 640 }, match self.mode { 0x0D | 0x0E => 200, 0x0F | 0x10 => 350, _ => 480 }) } }
    fn lines(&self) -> usize { let v = self.crt[0x12] as usize | (self.crt[7] as usize & 2) << 7 | (self.crt[7] as usize & 64) << 3; if v == 0 { return 200; } (v + 1) / if self.crt[9] & 0x9F == 0 { 1 } else { 2 } }
    fn off(&self, a: u32) -> Option<usize> { match self.gc[6] >> 2 & 3 { 0 => Some(a as usize & 0xFFFF), 1 => if a < 0x1_0000 { Some(a as usize) } else { None }, 2 => if (0x1_0000..0x1_8000).contains(&a) { Some(a as usize & 0x7FFF) } else { None }, _ => if a >= 0x1_8000 { Some(a as usize & 0x7FFF) } else { None } } }
    /// `a` counts from A0000.
    pub fn rd(&mut self, a: u32) -> u8 {
        let Some(o) = self.off(a) else { return 255 };
        if self.seq[4] & 8 != 0 { return self.pl[o & 3][o & !3]; }
        if self.gc[5] & 0x10 != 0 || self.pic() == Pic::Text || self.pic() == Pic::Cga { return self.pl[o & 1][o >> 1]; }
        for i in 0..4 { self.lat[i] = self.pl[i][o]; }
        if self.gc[5] & 8 == 0 { return self.lat[self.gc[4] as usize & 3]; }
        let mut r = 255; for i in 0..4 { if self.gc[7] >> i & 1 != 0 { r &= !(self.lat[i] ^ if self.gc[2] >> i & 1 != 0 { 255 } else { 0 }); } } r
    }
    pub fn wr(&mut self, a: u32, v: u8) {
        let Some(o) = self.off(a) else { return }; let m = self.seq[2];
        if self.seq[4] & 8 != 0 { if m >> (o & 3) & 1 != 0 { self.pl[o & 3][o & !3] = v; } return; }
        if self.gc[5] & 0x10 != 0 || self.pic() == Pic::Text || self.pic() == Pic::Cga { self.pl[o & 1][o >> 1] = v; return; }
        let g = self.gc; let rot = v.rotate_right(g[3] as u32 & 7); let full = |b: u8| if b & 1 != 0 { 255u8 } else { 0 };
        for i in 0..4 { if m >> i & 1 == 0 { continue; }
            let (s, bm) = match g[5] & 3 { 1 => { self.pl[i][o] = self.lat[i]; continue; } 2 => (full(v >> i), g[8]), 3 => (full(g[0] >> i), g[8] & rot), _ => (if g[1] >> i & 1 != 0 { full(g[0] >> i) } else { rot }, g[8]) };
            let l = self.lat[i]; let r = match g[3] >> 3 & 3 { 0 => s, 1 => s & l, 2 => s | l, _ => s ^ l }; self.pl[i][o] = r & bm | l & !bm;
        }
    }
    pub fn inp(&mut self, p: u16) -> u8 { match p {
        0x3C0 => self.ai, 0x3C1 => self.at[self.ai as usize & 31], 0x3C2 => 0x70, 0x3C4 => self.si, 0x3C5 => self.seq[self.si as usize & 7], 0x3C6 => self.pel, 0x3C7 => self.dstate, 0x3C8 => (self.dw / 3) as u8,
        0x3C9 => { let v = self.dac[self.dr as usize / 3 & 255][self.dr as usize % 3]; self.dr = (self.dr + 1) % 768; v } 0x3CC => self.misc, 0x3CE => self.gi, 0x3CF => self.gc[self.gi as usize & 15], 0x3D4 | 0x3B4 => self.ci, 0x3D5 | 0x3B5 => self.crt[self.ci as usize & 31],
        0x3DA | 0x3BA => { self.aflip = false; self.tick = self.tick.wrapping_add(1); if self.tick & 31 < 4 { 9 } else { self.tick & 1 } } _ => 255 } }
    pub fn out(&mut self, p: u16, v: u8) { match p {
        0x3C0 => { if self.aflip { let i = self.ai as usize & 31; self.at[i] = v; } else { self.ai = v; } self.aflip = !self.aflip; } 0x3C2 => self.misc = v, 0x3C4 => self.si = v, 0x3C5 => self.seq[self.si as usize & 7] = v, 0x3C6 => self.pel = v,
        0x3C7 => { self.dr = v as u16 * 3; self.dstate = 3; } 0x3C8 => { self.dw = v as u16 * 3; self.dstate = 0; } 0x3C9 => { self.dac[self.dw as usize / 3 & 255][self.dw as usize % 3] = v & 63; self.dw = (self.dw + 1) % 768; }
        0x3CE => self.gi = v, 0x3CF => self.gc[self.gi as usize & 15] = v, 0x3D4 | 0x3B4 => self.ci = v, 0x3D5 | 0x3B5 => { let i = self.ci as usize & 31; if i < 8 && self.crt[0x11] & 128 != 0 { return; } self.crt[i] = v; } _ => {} } }
    fn rgb(&self, i: u8) -> u32 { let c = self.dac[(i & self.pel) as usize]; let e = |v: u8| ((v & 63) as u32) << 2 | (v as u32 & 63) >> 4; e(c[0]) << 16 | e(c[1]) << 8 | e(c[2]) }
    fn ink(&self, i: u8) -> u32 { let a = self.at[i as usize & 15] & 63; self.rgb(if self.at[16] & 128 != 0 { a & 15 | self.at[20] << 4 } else { a | (self.at[20] & 12) << 4 }) }
    /// Draw the whole picture, `w` colours a line. `ram` holds the flat picture. `blink`: is the cursor showing now?
    pub fn draw(&self, ram: &[u8], font: &[u8], px: &mut [u32], w: usize, blink: bool) {
        let (sw, sh) = self.size(); let start = (self.crt[12] as usize) << 8 | self.crt[13] as usize; let step = self.crt[0x13] as usize * 2;
        let mut ink = [0u32; 16]; for (i, c) in ink.iter_mut().enumerate() { *c = self.ink(i as u8); }
        for (y, line) in px.chunks_exact_mut(w).take(sh).enumerate() { match self.pic() {
            Pic::Flat => { let o = self.fb as usize + y * sw * 4; for (x, d) in line.iter_mut().take(sw).enumerate() { *d = ram.get(o + 4 * x..o + 4 * x + 4).map_or(0, |b| u32::from_le_bytes([b[0], b[1], b[2], 0])); } }
            Pic::Text => { let h = (self.crt[9] as usize & 31) + 1; let cur = (self.crt[14] as usize) << 8 | self.crt[15] as usize; let cols = sw / 8;
                for x in 0..cols { let o = (start + y / h * step + x) & 0x7FFF; let (c, a) = (self.pl[0][o] as usize, self.pl[1][o]); let fy = y % h; let g = font[c * 16 + if h == 8 { fy * 2 } else { fy.min(15) }];
                    let on = o == cur && blink && self.crt[10] & 32 == 0 && fy >= (self.crt[10] & 31) as usize && fy <= (self.crt[11] & 31) as usize; let (f, b) = (ink[a as usize & 15], ink[(a >> 4 & if self.at[16] & 8 != 0 { 7 } else { 15 }) as usize]); for i in 0..8 { line[x * 8 + i] = if on || g >> (7 - i) & 1 != 0 { f } else { b }; } } }
            Pic::Bytes => { let o = start * if self.seq[4] & 8 != 0 { 4 } else { 1 }; let dbl = self.crt[0x14] & 0x40 != 0; for (x, d) in line.iter_mut().take(sw).enumerate() { *d = if self.seq[4] & 8 != 0 { let q = o + y * 320 + x; self.rgb(self.pl[q & 3][q & 0xFFFC]) } else { let q = start + y * step + x / 4; self.rgb(self.pl[x & 3][if dbl { q * 4 } else { q } & 0xFFFF]) }; } }
            Pic::Cga => { for (x, d) in line.iter_mut().take(sw).enumerate() { let bpp = if sw == 640 { 1 } else { 2 }; let q = (y & 1) * 0x2000 + y / 2 * 80 + x * bpp / 8; let b = self.pl[q & 1][q >> 1]; *d = ink[(b >> (8 - bpp - x * bpp % 8) & ((1 << bpp) - 1)) as usize]; } }
            Pic::Planes => for x in 0..sw / 8 { let o = (start + y * step + x) & 0xFFFF; let p = [self.pl[0][o], self.pl[1][o], self.pl[2][o], self.pl[3][o]]; for i in 0..8 { let s = 7 - i; let c = p[0] >> s & 1 | (p[1] >> s & 1) << 1 | (p[2] >> s & 1) << 2 | (p[3] >> s & 1) << 3; line[x * 8 + i] = ink[(c & self.at[18]) as usize]; } }
        } }
    }
}
/// The colours a VGA starts with.
fn pal(i: usize, many: bool) -> [u8; 3] {
    if !many { let b = |h: usize, l: usize| ((i >> h & 1) * 42 + (i >> l & 1) * 21) as u8; return [b(2, 5), b(1, 4), b(0, 3)]; }
    match i {
        0..=15 => { let h = if i > 7 { 21 } else { 0 }; let mut c = [(i >> 2 & 1) as u8 * 42 + h, (i >> 1 & 1) as u8 * 42 + h, (i & 1) as u8 * 42 + h]; if i == 6 { c[1] = 21; } c }
        16..=31 => [[0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63][i - 16]; 3],
        32..=247 => { let k = i - 32; let top = [63u8, 28, 16][k / 72]; let low = [[0u8, 31, 45], [0, 14, 20], [0, 8, 11]][k / 72][k % 72 / 24]; let s = k % 24; let up = |n: usize| low + ((top - low) as usize * n / 4) as u8; let ch = |p: usize| { let q = (s + p) % 24; match q { 0..=4 => up(4 - q.min(4)), 5..=12 => low, 13..=16 => up(q - 12), _ => top } };
            // blue first, then through red, yellow, green, cyan
            let r = ch(16); let g = ch(8); let b = ch(0); let f = |q: usize| match q { 0..=8 => top, 9..=12 => up(12 - q), 13..=20 => low, _ => up(q - 20) }; let _ = (r, g, b); [f((s + 24 - 8 + 4) % 24), f((s + 24 - 16 + 4) % 24), f((s + 4) % 24)] }
        _ => [0; 3],
    }
}
