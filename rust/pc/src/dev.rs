//! What sits on the board of a PC: interrupt chips, timer, keyboard and mouse, clock, disks.
use crate::mem::Bus;
use crate::vga::Vga;

#[derive(Default)] pub struct Pic { irr: u8, isr: u8, pub imr: u8, base: u8, icw: u8, rd: bool, auto: bool, icw4: bool }
impl Pic {
    fn next(&self) -> Option<u8> { let r = self.irr & !self.imr; if r == 0 { return None; } let n = r.trailing_zeros() as u8; if self.isr != 0 && self.isr.trailing_zeros() as u8 <= n { return None; } Some(n) }
    fn take(&mut self, n: u8) -> u8 { self.irr &= !(1 << n); if !self.auto { self.isr |= 1 << n; } self.base + n }
    fn out(&mut self, a: u16, v: u8) {
        if a == 0 { if v & 16 != 0 { self.icw = 1; self.icw4 = v & 1 != 0; self.imr = 0; self.isr = 0; self.irr = 0; self.auto = false; } else if v & 8 != 0 { if v & 2 != 0 { self.rd = v & 1 != 0; } } else if v & 0x20 != 0 { if v & 0x40 != 0 { self.isr &= !(1 << (v & 7)); } else if self.isr != 0 { self.isr &= self.isr - 1; } } }
        else { match self.icw { 1 => { self.base = v & 0xF8; self.icw = 2; } 2 => self.icw = if self.icw4 { 3 } else { 0 }, 3 => { self.auto = v & 2 != 0; self.icw = 0; } _ => self.imr = v } }
    }
    fn inp(&self, a: u16) -> u8 { if a == 1 { self.imr } else if self.rd { self.isr } else { self.irr } }
}
#[derive(Default, Clone, Copy)] struct Chan { rl: u32, mode: u8, acc: u8, whi: bool, lo: u8, t0: u64, latch: Option<u16>, half: bool, fired: u64 }
const HZ: u64 = 1_193_182;
impl Chan {
    fn n(&self) -> u64 { if self.rl == 0 { 65536 } else { self.rl as u64 } }
    fn ticks(&self, now: u64) -> u64 { ((now - self.t0.min(now)) as u128 * HZ as u128 / 1_000_000_000) as u64 }
    fn count(&self, now: u64) -> u16 { let t = self.ticks(now); let n = self.n(); match self.mode { 2 => (n - t % n) as u16, 3 => (n - t * 2 % n) as u16, _ => (n as i64 - t as i64) as u16 } }
    fn out(&self, now: u64) -> bool { let t = self.ticks(now); let n = self.n(); match self.mode { 2 => t % n != n - 1, 3 => t % n < n.div_ceil(2), _ => t >= n } }
}
#[derive(Default)] pub struct Atapi { feat: u8, cnt: u8, lba: [u8; 3], pub dev: u8, status: u8, err: u8, ctl: u8, pos: usize, len: usize, pkt: bool, left: u32, at: u32, sense: u8, irq: bool, wr: bool, hob: [u8; 4] }

pub struct Dev<'a> {
    pub vga: &'a mut Vga, pub pic: [Pic; 2], ch: [Chan; 3], p61: u8, pub now: u64,
    kq: [(u8, bool); 64], kh: usize, kt: usize, kcmd: u8, kcfg: u8, kout: u8, kaux: bool, kstat: bool, mcmd: u8, mon: bool, mid: u8, mrate: [u8; 3], kset: u8, kwait: u8,
    cmosi: u8, pub cmos: [u8; 128], pub ata: [Atapi; 2], pub buf: &'a mut [u8], pub cd: &'a [u8], pub hd: &'a mut [u8], pub hdirty: bool, pci: u32, lapic: [u32; 64], pub reset: bool, pub log: Option<fn(&str, u64, u64)>, pub memtop: u64, pub mbtn: u8,
    /// The line to Tandem: port E8 gives the next byte (0: nothing there), port E9 takes one.
    pub rx: [u8; 4096], pub rh: usize, pub rt: usize, pub tx: [u8; 16384], pub th: usize, pub tt: usize,
}
impl<'a> Dev<'a> {
    pub fn new(vga: &'a mut Vga, buf: &'a mut [u8], cd: &'a [u8], hd: &'a mut [u8], memtop: u64) -> Self {
        assert!(buf.len() >= 2 * 65536); let mut c = [0u8; 128]; c[0xA] = 0x26; c[0xB] = 2; c[0xD] = 0x80; let kb = (memtop / 1024).saturating_sub(1024).min(65535); c[0x15] = 0x80; c[0x16] = 2; c[0x17] = kb as u8; c[0x18] = (kb >> 8) as u8; c[0x30] = c[0x17]; c[0x31] = c[0x18]; let u = (memtop.saturating_sub(16 << 20) >> 16).min(65535); c[0x34] = u as u8; c[0x35] = (u >> 8) as u8; c[0x14] = 0x26; c[0x10] = 0x40;
        let mut d = Dev { vga, pic: Default::default(), ch: Default::default(), p61: 0, now: 0, kq: [(0, false); 64], kh: 0, kt: 0, kcmd: 0, kcfg: 0x65, kout: 0, kaux: false, kstat: false, mcmd: 0, mon: false, mid: 0, mrate: [0; 3], kset: 2, kwait: 0, cmosi: 0, cmos: c, ata: Default::default(), buf, cd, hd, hdirty: false, pci: 0, lapic: [0; 64], reset: false, log: None, memtop, mbtn: 0, rx: [0; 4096], rh: 0, rt: 0, tx: [0; 16384], th: 0, tt: 0 };
        for a in d.ata.iter_mut() { a.status = 0x50; a.sig(); }
        d.pic[0].base = 8; d.pic[1].base = 0x70; d.pic[0].imr = 0xB8; d.pic[1].imr = 0x8F; for i in 0..3 { d.ch[i] = Chan { mode: 3, acc: 3, ..Default::default() }; } d
    }
    pub fn tell(&mut self, s: &[u8]) -> usize { let mut k = 0; for &b in s { let n = (self.rh + 1) % 4096; if n == self.rt { break; } self.rx[self.rh] = b; self.rh = n; k += 1; } k }
    /// what the beeper plays now, in Hz; 0 is silence
    pub fn beeper(&self) -> u32 { if self.p61 & 3 == 3 && self.ch[2].mode & 3 == 3 { (HZ / self.ch[2].n()) as u32 } else { 0 } }
    pub fn hear(&mut self) -> Option<u8> { if self.tt == self.th { return None; } let v = self.tx[self.tt]; self.tt = (self.tt + 1) % 16384; Some(v) }
    pub fn keys_idle(&self) -> bool { self.kt == self.kh && !self.kstat }
    pub fn raise(&mut self, n: u8) { if n < 8 { self.pic[0].irr |= 1 << n; } else { self.pic[1].irr |= 1 << (n - 8); } }
    /// The interrupt the processor should take now.
    pub fn intr(&mut self) -> Option<u8> { if self.pic[1].next().is_some() { self.pic[0].irr |= 4; } else { self.pic[0].irr &= !4; } let n = self.pic[0].next()?; let v = self.pic[0].take(n); if n == 2 { let m = self.pic[1].next()?; return Some(self.pic[1].take(m)); } Some(v) }
    pub fn pending(&self) -> bool { self.pic[1].next().is_some() || self.pic[0].next().is_some() }
    /// Let time pass until `now` (nanoseconds).
    pub fn time(&mut self, now: u64) {
        self.now = now; let c = &mut self.ch[0]; let t = c.ticks(now); let n = c.n();
        if c.mode & 2 != 0 { let k = t / n; if k > c.fired { c.fired = k; self.raise(0); } } else if t >= n && c.fired == 0 { c.fired = 1; self.raise(0); }
        self.kbd();
    }
    /// When the timer rings next, so a sleeping processor can skip there.
    pub fn next(&self) -> u64 { let c = &self.ch[0]; let k = if c.mode & 2 != 0 { (c.fired + 1) * c.n() } else if c.fired == 0 { c.n() } else { return self.now + 10_000_000; }; (c.t0 + (k as u128 * 1_000_000_000 / HZ as u128) as u64 + 900).max(self.now + 1000) }

    // ---- keyboard and mouse
    fn kput(&mut self, v: u8, aux: bool) { let n = (self.kh + 1) % 64; if n != self.kt { self.kq[self.kh] = (v, aux); self.kh = n; } }
    fn kbd(&mut self) { if self.kstat || self.kt == self.kh { return; } if self.kwait > 0 { self.kwait -= 1; return; } let (v, a) = self.kq[self.kt]; self.kt = (self.kt + 1) % 64; self.kout = v; self.kaux = a; self.kstat = true; if a { if self.kcfg & 2 != 0 { self.raise(12); } } else if self.kcfg & 1 != 0 { self.raise(1); } }
    fn room(&self) -> usize { (self.kt + 63 - self.kh) % 64 }
    /// A key, as the scan code an old PC keyboard sends (0xE0xx for the grey ones).
    pub fn key(&mut self, code: u16, down: bool) { if self.room() < 4 { return; } if code > 0xFF { self.kput(0xE0, false); } self.kput(code as u8 & 0x7F | if down { 0 } else { 0x80 }, false); }
    pub fn mouse(&mut self, dx: i32, dy: i32, wheel: i32, buttons: u8) {
        if !self.mon || self.room() < 8 || (dx == 0 && dy == 0 && wheel == 0 && buttons == self.mbtn) { return; } self.mbtn = buttons; let (x, y) = (dx.clamp(-255, 255), (-dy).clamp(-255, 255));
        self.kput(8 | buttons & 7 | ((x < 0) as u8) << 4 | ((y < 0) as u8) << 5, true); self.kput(x as u8, true); self.kput(y as u8, true); if self.mid == 3 { self.kput((-wheel).clamp(-8, 7) as u8, true); }
    }
    fn mcmd(&mut self, v: u8) {
        if self.mcmd != 0 { if self.mcmd == 0xF3 { self.mrate = [self.mrate[1], self.mrate[2], v]; if self.mrate == [200, 100, 80] { self.mid = 3; } } self.mcmd = 0; self.kput(0xFA, true); return; }
        self.kput(0xFA, true); match v { 0xFF => { self.mon = false; self.mid = 0; self.kput(0xAA, true); self.kput(0, true); } 0xF2 => { let i = self.mid; self.kput(i, true); } 0xF4 => self.mon = true, 0xF5 | 0xF6 => self.mon = false, 0xF3 | 0xE8 => self.mcmd = v, 0xE9 => { self.kput(0, true); self.kput(2, true); self.kput(100, true); } 0xEB => { self.kput(8, true); self.kput(0, true); self.kput(0, true); } _ => {} }
    }
    fn kcommand(&mut self, v: u8) {
        if self.kcmd != 0 { if self.kcmd == 0xF0 && v == 0 { let s = self.kset; self.kput(0xFA, false); self.kput(s, false); } else { if self.kcmd == 0xF0 { self.kset = v; } self.kput(0xFA, false); } self.kcmd = 0; return; }
        match v { 0xEE => self.kput(0xEE, false), 0xED | 0xF3 | 0xF0 => { self.kcmd = v; self.kput(0xFA, false); } 0xF2 => { self.kput(0xFA, false); self.kput(0xAB, false); self.kput(0x41, false); } 0xFF => { self.kput(0xFA, false); self.kput(0xAA, false); } _ => self.kput(0xFA, false) }
    }

    // ---- disks: a hard disk on the first cable, the CD drive on the second
    fn ata_irq(&mut self, c: usize) { self.ata[c].irq = true; if self.ata[c].ctl & 2 == 0 { self.raise(14 + c as u8); } }
    fn there(&self, c: usize) -> bool { self.ata[c].dev & 16 == 0 && if c == 0 { !self.hd.is_empty() } else { !self.cd.is_empty() } }
    fn ata_in(&mut self, c: usize, r: u16, sz: u32) -> u32 {
        if r != 6 && !self.there(c) { return 0; } let a = &mut self.ata[c];
        match r { 0 => { let mut v = 0; for i in 0..sz as usize { v |= (self.buf[c * 65536 + (a.pos + i & 65535)] as u32) << (8 * i); } a.pos += sz as usize; if a.pos >= a.len && a.status & 8 != 0 && !a.wr { self.refill(c); } v }
            1 => a.err as u32, 2 => a.cnt as u32, 3..=5 => a.lba[r as usize - 3] as u32, 6 => a.dev as u32 | 0xA0, _ => { if r == 7 { a.irq = false; } a.status as u32 } }
    }
    fn data(&mut self, c: usize, n: usize) { let a = &mut self.ata[c]; a.pos = 0; a.len = n; a.status = 0x58; if c == 1 { a.lba[1] = n as u8; a.lba[2] = (n >> 8) as u8; a.cnt = 2; } self.ata_irq(c); }
    fn done(&mut self, c: usize) { let a = &mut self.ata[c]; a.status = 0x50; a.wr = false; if c == 1 { a.cnt = 3; } self.ata_irq(c); }
    fn fail(&mut self, c: usize, key: u8) { let a = &mut self.ata[c]; a.sense = key; a.err = if c == 1 { key << 4 } else { 4 }; a.status = 0x51; a.left = 0; a.wr = false; a.cnt = 3; self.ata_irq(c); }
    /// The next sectors of a read.
    fn refill(&mut self, c: usize) {
        let ss = if c == 1 { 2048 } else { 512 }; let a = &mut self.ata[c]; if a.left == 0 { a.status = 0x50; if c == 1 { self.done(1); } return; }
        let n = a.left.min(if c == 1 { 16 } else { 1 }) as usize; let o = a.at as usize * ss; let src: &[u8] = if c == 1 { self.cd } else { self.hd }; let b = &mut self.buf[c * 65536..c * 65536 + n * ss]; b.fill(0); if o < src.len() { let k = b.len().min(src.len() - o); b[..k].copy_from_slice(&src[o..o + k]); } a.at += n as u32; a.left -= n as u32; self.data(c, n * ss);
    }
    fn packet(&mut self) {
        let p: [u8; 12] = self.buf[65536..65536 + 12].try_into().unwrap(); let be = |o: usize| u32::from_be_bytes(p[o..o + 4].try_into().unwrap()); let secs = (self.cd.len() / 2048) as u32; let b = &mut self.buf[65536..]; b[..64].fill(0);
        match p[0] { 0 | 0x1B | 0x1E | 0x35 | 0x2B => self.done(1), 3 => { b[0] = 0x70; b[2] = self.ata[1].sense; b[7] = 10; self.ata[1].sense = 0; let n = (p[4] as usize).min(18); self.data(1, n); }
            0x12 => { b[0] = 5; b[1] = 128; b[3] = 0x21; b[4] = 31; b[8..36].copy_from_slice(b"TANDEM  CD-ROM          1.0 "); let n = (p[4] as usize).min(36); self.data(1, n); }
            0x25 => { b[..4].copy_from_slice(&(secs - 1).to_be_bytes()); b[4..8].copy_from_slice(&2048u32.to_be_bytes()); self.data(1, 8); }
            0x28 | 0xA8 => { let n = if p[0] == 0x28 { u16::from_be_bytes([p[7], p[8]]) as u32 } else { be(6) }; if be(2).saturating_add(n) > secs { return self.fail(1, 5); } self.ata[1].at = be(2); self.ata[1].left = n; if n == 0 { self.done(1) } else { self.refill(1) } }
            0x43 => { b[1] = 18; b[2] = 1; b[3] = 1; b[5] = 0x14; b[6] = 1; b[13] = 0x14; b[14] = 0xAA; b[16..20].copy_from_slice(&secs.to_be_bytes()); let n = (u16::from_be_bytes([p[7], p[8]]) as usize).min(20); self.data(1, n); }
            0x4A => { b[1] = 6; b[2] = 4; b[4] = 0; b[5] = 2; self.data(1, 8); } 0x51 => { b[1] = 32; b[2] = 14; b[3] = 1; b[4] = 1; b[5] = 1; b[6] = 1; self.data(1, 34); } 0x46 => { b[3] = 4; b[7] = 8; self.data(1, 8); } 0x5A => { b[1] = 6; self.data(1, 8); } _ => self.fail(1, 5) }
    }
    fn ident(&mut self, c: usize) {
        let secs = (self.hd.len() / 512) as u32; let b = &mut self.buf[c * 65536..c * 65536 + 512]; b.fill(0); let mut w = |i: usize, v: u16| b[2 * i..2 * i + 2].copy_from_slice(&v.to_le_bytes());
        w(0, if c == 1 { 0x8580 } else { 0x40 }); w(1, (secs / 1008).min(16383) as u16); w(3, 16); w(6, 63); w(47, 1); w(49, 0x200); w(53, 1); w(54, (secs / 1008).min(16383) as u16); w(55, 16); w(56, 63); w(80, 0x7E); if c == 0 { w(60, secs as u16); w(61, (secs >> 16) as u16); w(83, 1 << 10 | 1 << 14); w(86, 1 << 10); w(100, secs as u16); w(101, (secs >> 16) as u16); }
        let name: &[u8; 40] = if c == 1 { b"Tandem CD drive                         " } else { b"Tandem disk                             " }; for i in 0..20 { w(27 + i, u16::from_be_bytes([name[2 * i], name[2 * i + 1]])); } for i in 0..10 { w(10 + i, 0x3030); } for i in 0..4 { w(23 + i, 0x3120); }
        let a = &mut self.ata[c]; a.left = 0; a.pos = 0; a.len = 512; a.status = 0x58; self.ata_irq(c);
    }
    fn ata_out(&mut self, c: usize, r: u16, sz: u32, v: u32) {
        if r == 6 { self.ata[c].dev = v as u8; return; } if !self.there(c) { return; } let a = &mut self.ata[c];
        match r {
            0 => { for i in 0..sz as usize { self.buf[c * 65536 + (a.pos + i & 65535)] = (v >> (8 * i)) as u8; } a.pos += sz as usize; if a.pos < a.len { return; }
                if a.pkt { a.pkt = false; self.packet(); } else if a.wr { let o = a.at as usize * 512; if o + 512 <= self.hd.len() { self.hd[o..o + 512].copy_from_slice(&self.buf[..512]); self.hdirty = true; } a.at += 1; a.left -= 1; a.pos = 0; if a.left == 0 { self.done(c); } else { self.ata_irq(c); } } }
            1 => a.feat = v as u8, 2 => { a.hob[3] = a.cnt; a.cnt = v as u8; } 3..=5 => { a.hob[r as usize - 3] = a.lba[r as usize - 3]; a.lba[r as usize - 3] = v as u8; }
            _ => { let v = v as u8; a.err = 0; a.irq = false; match (v, c) {
                (0xA0, 1) => { a.pkt = true; a.pos = 0; a.len = 12; a.status = 0x58; a.cnt = 1; } (0xA1, 1) | (0xEC, 0) => self.ident(c), (0x08, _) => { a.status = if c == 1 { 0 } else { 0x50 }; a.sig(); } (0xEC, 1) | (0x20, 1) => { a.sig(); a.err = 4; a.status = 0x51; self.ata_irq(c); }
                (0x20 | 0x21 | 0x30 | 0x31 | 0x24 | 0x34 | 0xC4 | 0xC5 | 0x29 | 0x39, 0) => { let ext = matches!(v, 0x24 | 0x34 | 0x29 | 0x39); let n = a.cnt as u32 | if ext { (a.hob[3] as u32) << 8 } else { 0 }; a.left = if n == 0 { if ext { 65536 } else { 256 } } else { n };
                    let l = a.lba[0] as u32 | (a.lba[1] as u32) << 8 | (a.lba[2] as u32) << 16; a.at = if ext { l | (a.hob[0] as u32) << 24 } else if a.dev & 64 != 0 { l | (a.dev as u32 & 15) << 24 } else { ((l >> 8) * 16 + (a.dev as u32 & 15)) * 63 + (l & 255).wrapping_sub(1) };
                    if (a.at as usize + a.left as usize) * 512 > self.hd.len() { a.err = 16; a.status = 0x51; self.ata_irq(c); } else if v & 0x10 != 0 || v == 0xC5 { a.wr = true; a.pos = 0; a.len = 512; a.status = 0x58; } else { self.refill(0); } }
                (0xE7 | 0xEA | 0x91 | 0xEF | 0xC6 | 0xE0..=0xE3 | 0x40 | 0x10, _) => self.done(c), _ => { a.err = 4; a.status = 0x51; self.ata_irq(c); } } }
        }
    }
    fn bcd(v: u8) -> u8 { v / 10 << 4 | v % 10 }
    pub fn clock(&mut self, y: u32, mo: u32, d: u32, h: u32, mi: u32, s: u32) { let c = &mut self.cmos; c[0] = Self::bcd(s as u8); c[2] = Self::bcd(mi as u8); c[4] = Self::bcd(h as u8); c[7] = Self::bcd(d as u8); c[8] = Self::bcd(mo as u8); c[9] = Self::bcd((y % 100) as u8); c[0x32] = Self::bcd((y / 100) as u8); }
    /// The clock moves on by a second.
    pub fn second(&mut self) { let un = |v: u8| (v >> 4) * 10 + (v & 15); let c = &mut self.cmos; for (i, top) in [(0usize, 60u8), (2, 60), (4, 24)] { let v = un(c[i]) + 1; if v < top { c[i] = Self::bcd(v); return; } c[i] = 0; }
        let (m, y) = (un(c[8]), un(c[9])); let days = match m { 2 => if y % 4 == 0 { 29 } else { 28 }, 4 | 6 | 9 | 11 => 30, _ => 31 }; let d = un(c[7]) + 1; if d <= days { c[7] = Self::bcd(d); return; } c[7] = 1; if m < 12 { c[8] = Self::bcd(m + 1); } else { c[8] = 1; c[9] = Self::bcd((y + 1) % 100); } }
    /// Every field, for freezing. The memory of the screen and the disk cables is part of it.
    pub fn keep(&mut self, s: &mut crate::snap::Io) {
        for p in self.pic.iter_mut() { keep!(s, p.irr, p.isr, p.imr, p.base, p.icw, p.rd, p.auto, p.icw4); } for c in self.ch.iter_mut() { keep!(s, c.rl, c.mode, c.acc, c.whi, c.lo, c.t0, c.latch, c.half, c.fired); }
        keep!(s, self.p61, self.now, self.kq, self.kh, self.kt, self.kcmd, self.kcfg, self.kout, self.kaux, self.kstat, self.mcmd, self.mon, self.mid, self.mrate, self.kset, self.kwait, self.cmosi, self.cmos, self.pci, self.lapic, self.mbtn);
        for a in self.ata.iter_mut() { keep!(s, a.feat, a.cnt, a.lba, a.dev, a.status, a.err, a.ctl, a.pos, a.len, a.pkt, a.left, a.at, a.sense, a.irq, a.wr, a.hob); } s.bytes(&mut self.buf[..131072]); self.vga.keep(s);
        self.kh %= 64; self.kt %= 64; for a in self.ata.iter_mut() { a.pos &= 0xFFFF; a.len &= 0x1FFFF; }
    }
    fn in8(&mut self, p: u16) -> u8 { match p {
        0x20 | 0x21 => self.pic[0].inp(p & 1), 0xA0 | 0xA1 => self.pic[1].inp(p & 1),
        0x40..=0x42 => { let now = self.now; let c = &mut self.ch[p as usize & 3]; let v = c.latch.unwrap_or_else(|| c.count(now)); match c.acc { 1 => { c.latch = None; v as u8 } 2 => { c.latch = None; (v >> 8) as u8 } _ => { c.half = !c.half; if c.half { if c.latch.is_none() { c.latch = Some(v); } v as u8 } else { c.latch = None; (v >> 8) as u8 } } } }
        0x60 => { let v = self.kout; if self.kstat { self.kstat = false; self.kwait = 1; } v } 0x64 => { let s = 0x14 | self.kstat as u8 | (self.kstat && self.kaux) as u8 * 32; if !self.kstat { self.kwait = 0; self.kbd(); } s }
        0x61 => { let o = self.ch[2].out(self.now) as u8; self.p61 & 15 | ((self.now / 15000) as u8 & 1) << 4 | o << 5 } 0x71 => { let i = self.cmosi as usize & 127; if i == 0xA { 0x26 | if self.now % 1_000_000_000 < 200_000 { 0x80 } else { 0 } } else { self.cmos[i] } } 0x70 => self.cmosi, 0x92 => 2, 0xE8 => { if self.rt == self.rh { return 0; } let v = self.rx[self.rt]; self.rt = (self.rt + 1) % 4096; v } 0x3B0..=0x3DF => self.vga.inp(p), 0x3F6 => self.ata_in(0, 8, 1) as u8, 0x376 => self.ata_in(1, 8, 1) as u8, _ => 255 } }
    fn out8(&mut self, p: u16, v: u8) { match p {
        0x20 | 0x21 => self.pic[0].out(p & 1, v), 0xA0 | 0xA1 => self.pic[1].out(p & 1, v),
        0x43 => { let i = (v >> 6) as usize; let now = self.now; if i == 3 { for k in 0..3 { if v >> (k + 1) & 1 != 0 && v & 32 == 0 { let c = &mut self.ch[k]; c.latch = Some(c.count(now)); } } return; } let c = &mut self.ch[i]; if v >> 4 & 3 == 0 { if c.latch.is_none() { c.latch = Some(c.count(now)); } } else { c.acc = v >> 4 & 3; c.mode = v >> 1 & 7; if c.mode > 5 { c.mode &= 3; } c.whi = false; c.half = false; c.latch = None; c.t0 = now; c.fired = 1; } }
        0x40..=0x42 => { let now = self.now; let c = &mut self.ch[p as usize & 3]; let r = match c.acc { 1 => v as u32, 2 => (v as u32) << 8, _ => { if !c.whi { c.lo = v; c.whi = true; return; } c.whi = false; c.lo as u32 | (v as u32) << 8 } }; c.rl = r; c.t0 = now; c.fired = 0; }
        0x60 => { let k = self.kset; let _ = k; match self.kcfg2() { 0x60 => { self.kcfg = v; self.lapic[63] = 0; } 0xD4 => { self.lapic[63] = 0; self.mcmd(v); } 0xD1 => { self.lapic[63] = 0; if v & 1 == 0 { self.reset = true; } } 0xD2 => { self.lapic[63] = 0; self.kput(v, false); } 0xD3 => { self.lapic[63] = 0; self.kput(v, true); } _ => self.kcommand(v) } self.kbd(); }
        0xE9 => { let n = (self.th + 1) % 16384; if n != self.tt { self.tx[self.th] = v; self.th = n; } }
        0x64 => { match v { 0x20 => { let c = self.kcfg; self.kput(c, false); } 0x60 | 0xD1..=0xD4 => self.lapic[63] = v as u32, 0xA7 => self.kcfg |= 32, 0xA8 => self.kcfg &= !32, 0xA9 | 0xAB => self.kput(0, false), 0xAA => self.kput(0x55, false), 0xAD => self.kcfg |= 16, 0xAE => self.kcfg &= !16, 0xD0 => self.kput(3, false), 0xFE => self.reset = true, _ => {} } self.kwait = 0; self.kbd(); }
        0x61 => { if v & 1 != 0 && self.p61 & 1 == 0 { self.ch[2].t0 = self.now; } self.p61 = v; } 0x70 => self.cmosi = v & 127, 0x71 => { let i = self.cmosi as usize; if i > 0xD { self.cmos[i] = v; } } 0x92 => if v & 1 != 0 { self.reset = true; }, 0x3B0..=0x3DF => self.vga.out(p, v), 0x3F6 | 0x376 => { let c = (p == 0x376) as usize; let a = &mut self.ata[c]; if v & 4 != 0 { a.sig(); a.err = 1; } a.ctl = v; a.status = 0x50; } _ => {} } }
    fn kcfg2(&self) -> u32 { self.lapic[63] }
}
impl Atapi { fn sig(&mut self) { self.cnt = 1; self.lba = [1, 0x14, 0xEB]; self.pkt = false; self.wr = false; self.left = 0; self.len = 0; self.dev = 0; } }
impl Bus for Dev<'_> {
    fn inp(&mut self, p: u16, sz: u32) -> u32 {
        let v = match p { 0x1F0..=0x1F7 if p == 0x1F0 || sz == 1 => self.ata_in(0, p & 7, sz), 0x170..=0x177 if p == 0x170 || sz == 1 => self.ata_in(1, p & 7, sz), 0xCF8 if sz == 4 => self.pci, 0xCFC..=0xCFF => self.pci_rd() >> (8 * (p & 3)), _ => { let mut v = 0; for i in 0..sz { v |= (self.in8(p.wrapping_add(i as u16)) as u32) << (8 * i); } v } };
        if let Some(l) = self.log { l("in", p as u64, v as u64); } v
    }
    fn out(&mut self, p: u16, sz: u32, v: u32) {
        if let Some(l) = self.log { l("out", p as u64, v as u64); }
        match p { 0x1F0..=0x1F7 if p == 0x1F0 || sz == 1 => self.ata_out(0, p & 7, sz, v), 0x170..=0x177 if p == 0x170 || sz == 1 => self.ata_out(1, p & 7, sz, v), 0xCF8 if sz == 4 => self.pci = v, 0xCFC..=0xCFF => {} _ => for i in 0..sz { self.out8(p.wrapping_add(i as u16), (v >> (8 * i)) as u8); } }
    }
    fn is_mmio(&self, a: u64) -> bool { (0xA0000..0xC0000).contains(&a) || a >= self.memtop }
    fn mmio_r(&mut self, a: u64, sz: u32) -> u64 {
        if (0xA0000..0xC0000).contains(&a) { let mut v = 0; for i in 0..sz { v |= (self.vga.rd((a - 0xA0000) as u32 + i) as u64) << (8 * i); } return v; }
        if a & !0xFFF == 0xFEE0_0000 { let r = (a & 0xFFF) as usize; return match r { 0x20 => 0, 0x30 => 0x50014, 0x300 => self.lapic[0x30] as u64 & !(1 << 12), _ => self.lapic[(r >> 4).min(62)] as u64 }; } !0 >> (64 - 8 * sz)
    }
    fn mmio_w(&mut self, a: u64, sz: u32, v: u64) {
        if (0xA0000..0xC0000).contains(&a) { for i in 0..sz { self.vga.wr((a - 0xA0000) as u32 + i, (v >> (8 * i)) as u8); } return; }
        if a & !0xFFF == 0xFEE0_0000 { let r = ((a & 0xFFF) as usize >> 4).min(62); self.lapic[r] = v as u32; }
    }
}
impl Dev<'_> {
    /// A small board: a bridge, a bridge to the old bus with the disk controller, and the VGA card.
    fn pci_rd(&self) -> u32 { if self.pci >> 31 == 0 || self.pci >> 16 & 0xFF != 0 { return !0; } let (d, f, r) = (self.pci >> 11 & 31, self.pci >> 8 & 7, self.pci & 0xFC);
        let (id, class) = match (d, f) { (0, 0) => (0x1237_8086, 0x0600_0002), (1, 0) => (0x7000_8086, 0x0601_0000), (1, 1) => (0x7010_8086, 0x0101_8000), (2, 0) => (0x1111_1234, 0x0300_0002), _ => return !0 }; match r { 0 => id, 4 => 0x0200_0003, 8 => class, 0xC => if d == 1 && f == 0 { 0x80_0000 } else { 0 }, _ => 0 } }
}
