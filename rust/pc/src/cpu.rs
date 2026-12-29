//! An x86 processor: real mode, protected mode and long mode, written from Intel's manuals.
//! Every instruction either finishes or changes nothing, so a page fault can always be tried again.
use crate::fpu::Fpu;
use crate::mem::{Acc, Bus, NOTLB, TLBN, Tlb};

pub const CR0_PE: u64 = 1; pub const CR0_WP: u64 = 1 << 16; pub const CR0_PG: u64 = 1 << 31;
pub const CR4_PSE: u64 = 1 << 4; pub const CR4_PAE: u64 = 1 << 5;
pub const EFER_SCE: u64 = 1; pub const EFER_LME: u64 = 1 << 8; pub const EFER_LMA: u64 = 1 << 10; pub const EFER_NXE: u64 = 1 << 11;
pub const F_TF: u64 = 1 << 8; pub const F_IF: u64 = 1 << 9; pub const F_DF: u64 = 1 << 10; pub const F_NT: u64 = 1 << 14; pub const F_RF: u64 = 1 << 16;
pub const F_AC: u64 = 1 << 18; pub const F_ID: u64 = 1 << 21;
pub const AX: usize = 0; pub const CX: usize = 1; pub const DX: usize = 2; pub const BX: usize = 3; pub const SP: usize = 4; pub const BP: usize = 5; pub const SI: usize = 6; pub const DI: usize = 7;
pub const ES: usize = 0; pub const CS: usize = 1; pub const SS: usize = 2; pub const DS: usize = 3; pub const FS: usize = 4; pub const GS: usize = 5;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Exc { pub vec: u8, pub err: Option<u32> }
impl Exc {
    pub fn code(vec: u8, err: u32) -> Exc { Exc { vec, err: Some(err) } }
    pub fn plain(vec: u8) -> Exc { Exc { vec, err: None } }
}
pub type Res<T> = Result<T, Exc>;
pub const UD: Exc = Exc { vec: 6, err: None };
fn gp(e: u32) -> Exc { Exc::code(13, e) }

#[derive(Clone, Copy, Debug)]
pub struct Seg { pub sel: u16, pub base: u64, pub limit: u32, pub acc: u8, pub r: bool, pub w: bool, pub big: bool, pub down: bool, pub null: bool, pub long: bool, pub special: bool }
impl Seg {
    pub const fn real(sel: u16) -> Seg { Seg { sel, base: (sel as u64) << 4, limit: 0xFFFF, acc: 0x93, r: true, w: true, big: false, down: false, null: false, long: false, special: false } }
    fn desc(sel: u16, d: u64) -> Seg {
        let mut limit = (d & 0xFFFF | d >> 32 & 0xF0000) as u32; if d >> 55 & 1 != 0 { limit = limit << 12 | 0xFFF; }
        let acc = (d >> 40) as u8; let code = acc & 8 != 0; let down = !code && acc & 4 != 0;
        Seg { sel, base: d >> 16 & 0xFF_FFFF | d >> 32 & 0xFF00_0000, limit, acc, r: !code || acc & 2 != 0, w: !code && acc & 2 != 0, big: d >> 54 & 1 != 0, down, null: false, long: d >> 53 & 1 != 0, special: down }
    }
    fn dpl(&self) -> u8 { self.acc >> 5 & 3 }
}
#[derive(Clone, Copy, Default, Debug)]
pub struct Table { pub base: u64, pub limit: u32, pub sel: u16 }

#[derive(Clone, Copy, PartialEq)] enum Task { Jump, Call, Return }
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Stop { Slice, Halt, Hle(u8), Shutdown, Unknown }

pub struct Cpu<'a, B: Bus> {
    pub r: [u64; 16], pub ip: u64, pub seg: [Seg; 6], pub cpl: u8, pub mode64: bool,
    pub cf: bool, pub of: bool, pub af: bool, pub zr: u64, pub sr: i64, pub pb: u8, pub fl: u64,
    pub cr0: u64, pub cr2: u64, pub cr3: u64, pub cr4: u64, pub cr8: u64, pub efer: u64, pub dr: [u64; 8],
    pub gdt: Table, pub idt: Table, pub ldt: Table, pub tr_: Table, pub tss32: bool,
    pub star: u64, pub lstar: u64, pub fmask: u64, pub kgs: u64, pub apicbase: u64, pub tsc: u64, pub pat: u64, pub sysenter: [u64; 3],
    pub fpu: Fpu, pub ram: &'a mut [u8], pub bus: B, pub tlb: &'a mut [Tlb],
    pub fpage: u64, pub fpa: u64, pub left: i32, pub halted: bool, pub hle: bool, pub last: Option<Exc>, pub lastip: u64,
    // the instruction being decoded
    pub os: u32, pub az: u32, pub rex: u8, pub rexp: bool, pub ov: Option<u8>, pub rep: u8, pub start: u64,
    pub md: u8, pub rg: usize, pub rm: usize, pub mem: bool, pub ms: usize, pub mo: u64, pub lock: bool,
}

#[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn mask(sz: u32) -> u64 { !0u64 >> (64 - 8 * sz) }
#[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn sx(v: u64, sz: u32) -> i64 { let s = 64 - 8 * sz; (v << s) as i64 >> s }

impl<'a, B: Bus> Cpu<'a, B> {
    pub fn new(ram: &'a mut [u8], tlb: &'a mut [Tlb], bus: B) -> Self {
        assert!(tlb.len() == TLBN); tlb.fill(NOTLB);
        Cpu { r: [0; 16], ip: 0, seg: [Seg::real(0); 6], cpl: 0, mode64: false, cf: false, of: false, af: false, zr: 1, sr: 1, pb: 1, fl: 0,
            cr0: 0x10, cr2: 0, cr3: 0, cr4: 0, cr8: 0, efer: 0, dr: [0, 0, 0, 0, 0, 0, 0xFFFF0FF0, 0x400], gdt: Table::default(), idt: Table { base: 0, limit: 0x3FF, sel: 0 }, ldt: Table::default(), tr_: Table::default(), tss32: true,
            star: 0, lstar: 0, fmask: 0, kgs: 0, apicbase: 0xFEE0_0900, tsc: 0, pat: 0x0007_0406_0007_0406, sysenter: [0; 3],
            fpu: Fpu::new(), ram, bus, tlb, fpage: !0, fpa: 0, left: 0, halted: false, hle: true, last: None, lastip: 0,
            os: 2, az: 2, rex: 0, rexp: false, ov: None, rep: 0, start: 0, md: 0, rg: 0, rm: 0, mem: false, ms: 0, mo: 0, lock: false }
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn pe(&self) -> bool { self.cr0 & CR0_PE != 0 }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn lma(&self) -> bool { self.efer & EFER_LMA != 0 }
    fn iopl(&self) -> u8 { (self.fl >> 12 & 3) as u8 }

    // ---- flags
    pub fn flags(&self) -> u64 {
        self.fl | 2 | self.cf as u64 | ((self.pb.count_ones() & 1 == 0) as u64) << 2 | (self.af as u64) << 4 | ((self.zr == 0) as u64) << 6 | ((self.sr < 0) as u64) << 7 | (self.of as u64) << 11
    }
    pub fn set_arith(&mut self, f: u64) { self.cf = f & 1 != 0; self.pb = (f & 4 == 0) as u8; self.af = f & 16 != 0; self.zr = (f & 64 == 0) as u64; self.sr = if f & 128 != 0 { -1 } else { 1 }; self.of = f & 2048 != 0; }
    /// For popf and iret: `m` says which of the other flags may change.
    pub fn set_flags(&mut self, f: u64, m: u64) {
        self.set_arith(f); let was = self.fl; self.fl = self.fl & !m | f & m & 0x3F_7700;
        if self.fl & F_IF != 0 && was & F_IF == 0 && self.left > 2 { self.left = 2; }
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn szp(&mut self, r: u64, sz: u32) { self.zr = r; self.sr = sx(r, sz); self.pb = r as u8; }
    fn cond(&self, c: u8) -> bool {
        let v = match c >> 1 & 7 { 0 => self.of, 1 => self.cf, 2 => self.zr == 0, 3 => self.cf || self.zr == 0, 4 => self.sr < 0, 5 => self.pb.count_ones() & 1 == 0, 6 => (self.sr < 0) != self.of, _ => self.zr == 0 || (self.sr < 0) != self.of };
        v != (c & 1 != 0)
    }

    // ---- registers
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn g(&self, i: usize, sz: u32) -> u64 {
        if sz == 1 { return if i >= 4 && i < 8 && !self.rexp { self.r[i - 4] >> 8 & 255 } else { self.r[i] & 255 }; }
        self.r[i] & mask(sz)
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn s(&mut self, i: usize, sz: u32, v: u64) {
        match sz {
            1 => if i >= 4 && i < 8 && !self.rexp { let q = &mut self.r[i - 4]; *q = *q & !0xFF00 | (v & 255) << 8 } else { let q = &mut self.r[i]; *q = *q & !255 | v & 255 },
            2 => { let q = &mut self.r[i]; *q = *q & !0xFFFF | v & 0xFFFF }
            4 => self.r[i] = v & 0xFFFF_FFFF,
            _ => self.r[i] = v,
        }
    }

    // ---- reading the instruction
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn f8(&mut self) -> Res<u8> {
        let ip = self.ip;
        if ip.wrapping_sub(self.start) >= 15 { return Err(gp(0)); }
        let la = if self.mode64 { ip } else { if ip > self.seg[CS].limit as u64 { return Err(gp(0)); } (self.seg[CS].base + ip) & 0xFFFF_FFFF };
        self.ip = ip.wrapping_add(1);
        if la >> 12 == self.fpage { return Ok(self.ram[(self.fpa | la & 4095) as usize]); }
        self.fslow(la)
    }
    #[cold] fn fslow(&mut self, la: u64) -> Res<u8> {
        let pa = self.tr(la, Acc::X, self.cpl == 3)?; let pg = pa & !4095;
        if pg + 4096 <= self.ram.len() as u64 && !self.bus.is_mmio(pg) { self.fpage = la >> 12; self.fpa = pg; }
        Ok(self.pr(pa, 1) as u8)
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn fimm(&mut self, sz: u32) -> Res<u64> {
        let la = if self.mode64 { self.ip } else { (self.seg[CS].base + self.ip) & 0xFFFF_FFFF };
        if la >> 12 == self.fpage && (la & 4095) + sz as u64 <= 4096 && self.ip.wrapping_sub(self.start) + sz as u64 <= 15 && (self.mode64 || self.ip + sz as u64 - 1 <= self.seg[CS].limit as u64) {
            let i = (self.fpa | la & 4095) as usize; let mut v = 0; for k in 0..sz as usize { v |= (self.ram[i + k] as u64) << (8 * k); }
            self.ip = self.ip.wrapping_add(sz as u64); return Ok(v);
        }
        let mut v = 0; for k in 0..sz { v |= (self.f8()? as u64) << (8 * k); } Ok(v)
    }
    /// An immediate of the operand's size (never more than 4 bytes), sign extended.
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn immz(&mut self, sz: u32) -> Res<u64> { let n = sz.min(4); let v = self.fimm(n)?; Ok(sx(v, n) as u64 & mask(sz)) }
    fn imm8s(&mut self, sz: u32) -> Res<u64> { Ok(self.f8()? as i8 as i64 as u64 & mask(sz)) }

    /// ModR/M and what follows. `il`: how many bytes of the instruction come after it (an address relative to the instruction counts from its end).
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn modrm(&mut self, il: u32) -> Res<()> {
        let b = self.f8()?; self.md = b; self.rg = (b >> 3 & 7) as usize | (self.rex as usize & 4) << 1; let md = b >> 6; let m = (b & 7) as usize;
        if md == 3 { self.mem = false; self.rm = m | (self.rex as usize & 1) << 3; return Ok(()); }
        self.mem = true; self.rm = m; self.ea(md, m, il)
    }
    fn ea(&mut self, md: u8, m: usize, il: u32) -> Res<()> {
        let mut seg = DS; let mut o: u64;
        if self.az == 2 {
            let (bx, bp, si, di) = (self.r[BX], self.r[BP], self.r[SI], self.r[DI]);
            o = match m { 0 => bx.wrapping_add(si), 1 => bx.wrapping_add(di), 2 => { seg = SS; bp.wrapping_add(si) } 3 => { seg = SS; bp.wrapping_add(di) } 4 => si, 5 => di, 6 => if md == 0 { self.fimm(2)? } else { seg = SS; bp }, _ => bx };
            if md == 1 { o = o.wrapping_add(self.f8()? as i8 as u64); } else if md == 2 { o = o.wrapping_add(self.fimm(2)?); }
            o &= 0xFFFF;
        } else {
            let mut riprel = false;
            if m == 4 {
                let s = self.f8()?; let i = (s >> 3 & 7) as usize | (self.rex as usize & 2) << 2; let b = (s & 7) as usize | (self.rex as usize & 1) << 3;
                if b & 7 == 5 && md == 0 { o = sx(self.fimm(4)?, 4) as u64; } else { o = self.r[b]; if b == SP || b == BP { seg = SS; } }
                if i != 4 { o = o.wrapping_add(self.r[i] << (s >> 6)); }
            } else if m == 5 && md == 0 { o = sx(self.fimm(4)?, 4) as u64; riprel = self.mode64; }
            else { o = self.r[m | (self.rex as usize & 1) << 3]; if m == BP && self.rex & 1 == 0 { seg = SS; } }
            if md == 1 { o = o.wrapping_add(self.f8()? as i8 as u64); } else if md == 2 { o = o.wrapping_add(sx(self.fimm(4)?, 4) as u64); }
            if riprel { o = o.wrapping_add(self.ip).wrapping_add(il as u64); }
            if self.az == 4 { o &= 0xFFFF_FFFF; }
        }
        self.ms = match self.ov { Some(s) => s as usize, None => seg }; self.mo = o; Ok(())
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn rme(&mut self, sz: u32) -> Res<u64> { if self.mem { self.rd(self.ms, self.mo, sz) } else { Ok(self.g(self.rm, sz)) } }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn wme(&mut self, sz: u32, v: u64) -> Res<()> { if self.mem { self.wr(self.ms, self.mo, sz, v) } else { self.s(self.rm, sz, v); Ok(()) } }

    // ---- the stack
    fn spsz(&self) -> u32 { if self.mode64 { 8 } else if self.seg[SS].big { 4 } else { 2 } }
    pub fn push(&mut self, sz: u32, v: u64) -> Res<()> { let z = self.spsz(); let n = self.r[SP].wrapping_sub(sz as u64) & mask(z); self.wr(SS, n, sz, v)?; self.setsp(z, n); Ok(()) }
    pub fn pop(&mut self, sz: u32) -> Res<u64> { let z = self.spsz(); let o = self.r[SP] & mask(z); let v = self.rd(SS, o, sz)?; self.setsp(z, o.wrapping_add(sz as u64)); Ok(v) }
    fn setsp(&mut self, z: u32, v: u64) { if z == 2 { self.r[SP] = self.r[SP] & !0xFFFF | v & 0xFFFF } else { self.r[SP] = v & mask(z) } }
    /// Take a selector off the stack: only 16 bits are read, whatever the size.
    fn popseg(&mut self, sz: u32) -> Res<u16> { let z = self.spsz(); let o = self.r[SP] & mask(z); let v = self.rd(SS, o, 2)?; self.setsp(z, o.wrapping_add(sz as u64)); Ok(v as u16) }
    /// Push a selector: a 32-bit push writes only 16 bits of it on real chips, but moves by 4.
    fn pushseg(&mut self, sel: u16) -> Res<()> { let (o, z) = (self.os, self.spsz()); let n = self.r[SP].wrapping_sub(o as u64) & mask(z); self.wr(SS, n, if o == 4 { 2 } else { o }, sel as u64)?; self.setsp(z, n); Ok(()) }

    // ---- arithmetic
    #[cfg_attr(not(target_arch = "x86"), inline(always))] pub fn alu(&mut self, op: u8, a: u64, b: u64, sz: u32) -> u64 {
        let m = mask(sz); let t = 8 * sz - 1; let c = self.cf as u64;
        let r = match op & 7 {
            0 | 2 => { let r = a.wrapping_add(b).wrapping_add(if op == 2 { c } else { 0 }) & m; self.cf = ((a & b) | ((a | b) & !r)) >> t & 1 != 0; self.of = ((a ^ r) & (b ^ r)) >> t & 1 != 0; self.af = (a ^ b ^ r) & 16 != 0; r }
            3 | 5 | 7 => { let r = a.wrapping_sub(b).wrapping_sub(if op == 3 { c } else { 0 }) & m; self.cf = ((!a & b) | ((!a | b) & r)) >> t & 1 != 0; self.of = ((a ^ b) & (a ^ r)) >> t & 1 != 0; self.af = (a ^ b ^ r) & 16 != 0; r }
            1 => { self.logic(); a | b } 4 => { self.logic(); a & b } _ => { self.logic(); a ^ b }
        };
        self.szp(r, sz); r
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn logic(&mut self) { self.cf = false; self.of = false; self.af = false; }
    fn incdec(&mut self, a: u64, sz: u32, dec: bool) -> u64 { let c = self.cf; let r = self.alu(if dec { 5 } else { 0 }, a, 1, sz); self.cf = c; r }
    fn shift(&mut self, op: u8, a: u64, n: u32, sz: u32) -> u64 {
        let w = 8 * sz; let m = mask(sz); let c = n & if sz == 8 { 63 } else { 31 }; if c == 0 { return a; }
        let top = |v: u64| v >> (w - 1) & 1 != 0;
        match op {
            0 => { let k = c % w; let r = if k == 0 { a } else { (a << k | a >> (w - k)) & m }; self.cf = r & 1 != 0; self.of = top(r) != self.cf; r }
            1 => { let k = c % w; let r = if k == 0 { a } else { (a >> k | a << (w - k)) & m }; self.cf = top(r); self.of = top(r) != (r >> (w - 2) & 1 != 0); r }
            2 => { let mut v = a as u128 | (self.cf as u128) << w; let k = c % (w + 1); let mm = (1u128 << (w + 1)) - 1; if k > 0 { v = (v << k | v >> (w + 1 - k)) & mm; } self.cf = v >> w & 1 != 0; let r = v as u64 & m; self.of = top(r) != self.cf; r }
            3 => { let mut v = a as u128 | (self.cf as u128) << w; let k = c % (w + 1); let mm = (1u128 << (w + 1)) - 1; if k > 0 { v = (v >> k | v << (w + 1 - k)) & mm; } self.cf = v >> w & 1 != 0; let r = v as u64 & m; self.of = top(r) != (r >> (w - 2) & 1 != 0); r }
            4 | 6 => { let v = (a as u128) << c; self.cf = v >> w & 1 != 0 || (sz == 1 && c & 7 == 0 && a & 1 != 0); let r = v as u64 & m; self.of = top(r) != self.cf; self.af = false; self.szp(r, sz); r }
            5 => { self.cf = c <= w && a >> (c - 1) & 1 != 0 || (sz == 1 && c & 7 == 0 && top(a)); let r = if c >= w { 0 } else { a >> c }; self.of = top(a) && c == 1 || c != 1 && top(r) != (r >> (w - 2) & 1 != 0); self.af = false; self.szp(r, sz); r }
            _ => { let s = sx(a, sz); self.cf = s >> (c - 1).min(63) & 1 != 0; let r = (s >> c) as u64 & m; self.of = false; self.af = false; self.szp(r, sz); r }
        }
    }
    fn shd(&mut self, left: bool, a: u64, b: u64, n: u32, sz: u32) -> u64 {
        let w = 8 * sz; let c = n & if sz == 8 { 63 } else { 31 }; if c == 0 { return a; }
        let m = mask(sz); let r;
        if left { let v = (a as u128) << (2 * w) | (b as u128) << w | b as u128; r = (v >> (2 * w - c)) as u64 & m; self.cf = v >> (3 * w - c) & 1 != 0; }        // 16 bits by more than 16: the bits that come in repeat
        else { let v = a as u128 | (b as u128) << w | if sz == 2 { (b as u128) << 32 } else { 0 }; r = (v >> c) as u64 & m; self.cf = v >> (c - 1) & 1 != 0; }
        self.of = (a ^ r) >> (w - 1) & 1 != 0; self.af = false; self.szp(r, sz); r
    }
    fn mul(&mut self, sz: u32, b: u64, signed: bool) {
        let a = self.g(AX, sz); let w = 8 * sz;
        let p = if signed { (sx(a, sz) as i128 * sx(b, sz) as i128) as u128 } else { a as u128 * b as u128 }; let lo = p as u64 & mask(sz); let hi = (p >> w) as u64 & mask(sz);
        if sz == 1 { self.s(AX, 2, p as u64); } else { self.s(AX, sz, lo); self.s(DX, sz, hi); }
        self.cf = if signed { hi != (sx(lo, sz) >> 63) as u64 & mask(sz) } else { hi != 0 }; self.of = self.cf; self.af = false; self.szp(lo, sz);
    }
    fn div(&mut self, sz: u32, b: u64, signed: bool) -> Res<()> {
        let de = Exc::plain(0); if b == 0 { return Err(de); } let w = 8 * sz;
        let n = if sz == 1 { self.g(AX, 2) as u128 } else { (self.g(DX, sz) as u128) << w | self.g(AX, sz) as u128 };
        let (q, r) = if signed {
            let sh = 128 - 2 * w; let n = (n << sh) as i128 >> sh; let d = sx(b, sz) as i128; let q = n.wrapping_div(d); if q > (1i128 << (w - 1)) - 1 || q < -(1i128 << (w - 1)) || (n == i128::MIN && d == -1) { return Err(de); } (q as u64, n.wrapping_rem(d) as u64)
        } else { let d = b as u128; let (q, r) = if n >> 64 == 0 { ((n as u64 / b) as u128, n as u64 % b) } else { (n / d, (n % d) as u64) }; if q > mask(sz) as u128 { return Err(de); } (q as u64, r) };
        if sz == 1 { self.s(AX, 2, q & 255 | (r & 255) << 8); } else { self.s(AX, sz, q); self.s(DX, sz, r); } Ok(())
    }
    fn imul2(&mut self, a: u64, b: u64, sz: u32) -> u64 { let p = sx(a, sz) as i128 * sx(b, sz) as i128; let r = p as u64 & mask(sz); self.cf = p != sx(r, sz) as i128; self.of = self.cf; self.af = false; self.szp(r, sz); r }

    // ---- segments and tables
    fn gdt_at(&self, sel: u16) -> Res<u64> { let t = if sel & 4 != 0 { &self.ldt } else { &self.gdt }; if (sel | 7) as u32 > t.limit || (sel & 4 != 0 && self.ldt.sel & !3 == 0) { return Err(gp((sel & !3) as u32)); } Ok(t.base.wrapping_add((sel & !7) as u64)) }
    fn desc(&mut self, sel: u16) -> Res<u64> { let a = self.gdt_at(sel)?; self.lr(a, 8, true) }
    fn accessed(&mut self, sel: u16, d: u64) -> Res<()> { if d >> 40 & 1 == 0 { let a = self.gdt_at(sel)?; self.lw(a + 5, 1, d >> 40 & 255 | 1, true)?; } Ok(()) }
    pub fn load_seg(&mut self, i: usize, sel: u16) -> Res<()> {
        if !self.pe() { let s = &mut self.seg[i]; s.sel = sel; s.base = (sel as u64) << 4; s.null = false; s.special = s.down; s.r = true; s.w = true; return Ok(()); }
        let e = (sel & !3) as u32;
        if sel & !3 == 0 {
            if i == SS && !(self.mode64 && self.cpl != 3 && sel & 3 == self.cpl as u16) { return Err(gp(0)); }
            let keep = self.seg[i].base; self.seg[i] = Seg { sel, base: if self.lma() { keep } else { 0 }, limit: 0, acc: 0, r: true, w: true, big: false, down: false, null: true, long: false, special: true }; return Ok(());
        }
        let d = self.desc(sel)?; let mut s = Seg::desc(sel, d); let rpl = (sel & 3) as u8;
        if s.acc & 0x10 == 0 { return Err(gp(e)); }
        if i == SS { if rpl != self.cpl || s.dpl() != self.cpl || !s.w { return Err(gp(e)); } if s.acc & 0x80 == 0 { return Err(Exc::code(12, e)); } }
        else { if !s.r || (s.acc & 0xC != 0xC && s.dpl() < rpl.max(self.cpl)) { return Err(gp(e)); } if s.acc & 0x80 == 0 { return Err(Exc::code(11, e)); } }
        self.accessed(sel, d)?; s.acc |= 1; self.seg[i] = s; Ok(())
    }
    pub fn mode(&mut self) { self.mode64 = self.lma() && self.seg[CS].long; self.fpage = !0; }
    fn set_cs(&mut self, sel: u16, d: u64, cpl: u8) -> Res<()> { self.accessed(sel, d)?; let mut s = Seg::desc(sel & !3 | cpl as u16, d); s.acc |= 1; self.seg[CS] = s; self.cpl = cpl; self.mode(); Ok(()) }
    fn code_ok(&mut self, sel: u16, d: u64) -> Res<()> {
        let e = (sel & !3) as u32; let a = (d >> 40) as u8; let dpl = a >> 5 & 3; let rpl = (sel & 3) as u8;
        if a & 0x18 != 0x18 || if a & 4 != 0 { dpl > self.cpl } else { rpl > self.cpl || dpl != self.cpl } { return Err(gp(e)); }
        if a & 0x80 == 0 { return Err(Exc::code(11, e)); } Ok(())
    }
    /// Far jump or call.
    fn far(&mut self, sel: u16, off: u64, call: bool) -> Res<()> {
        let os = self.os; let ret = self.ip;
        if !self.pe() {
            if off > self.seg[CS].limit as u64 { return Err(gp(0)); }
            if call { let c = self.seg[CS].sel; self.push(os, c as u64)?; self.push(os, ret)?; }
            let s = &mut self.seg[CS]; s.sel = sel; s.base = (sel as u64) << 4; self.ip = off; self.mode(); return Ok(());
        }
        if sel & !3 == 0 { return Err(gp(0)); }
        let d = self.desc(sel)?; let a = (d >> 40) as u8;
        if a & 0x10 != 0 {
            self.code_ok(sel, d)?;
            let long = self.lma() && d >> 53 & 1 != 0; let lim = Seg::desc(sel, d).limit as u64; if !long && off > lim { return Err(gp(0)); }
            if call { let c = self.seg[CS].sel; self.push(os, c as u64)?; self.push(os, ret)?; }
            let cpl = self.cpl; self.set_cs(sel, d, cpl)?; self.ip = off; return Ok(());
        }
        let e = (sel & !3) as u32; let ty = a & 15; let rpl = (sel & 3) as u8; let how = if call { Task::Call } else { Task::Jump };
        if a >> 5 & 3 >= self.cpl.max(rpl) { if ty == 9 { return self.task(sel, how); } if ty == 5 && a & 0x80 != 0 { return self.task((d >> 16) as u16, how); } }
        if (ty != 4 && ty != 12) || (self.lma() && ty == 4) || a >> 5 & 3 < self.cpl.max(rpl) { return Err(gp(e)); }
        if a & 0x80 == 0 { return Err(Exc::code(11, e)); }
        let wide = ty == 12; let mut to = d & 0xFFFF | if wide { d >> 32 & 0xFFFF_0000 } else { 0 }; let cs = (d >> 16) as u16; let n = (d >> 32 & 31) as u64;
        if self.lma() { let at = self.gdt_at(sel)?; to |= self.lr(at + 8, 4, true)? << 32; }
        if cs & !3 == 0 { return Err(gp(0)); }
        let cd = self.desc(cs)?; let ca = (cd >> 40) as u8; let dpl = ca >> 5 & 3; if ca & 0x18 != 0x18 || dpl > self.cpl { return Err(gp((cs & !3) as u32)); } if ca & 0x80 == 0 { return Err(Exc::code(11, (cs & !3) as u32)); }
        let z = if self.lma() { 8 } else if wide { 4 } else { 2 }; let oldcs = self.seg[CS].sel;
        if call && ca & 4 == 0 && dpl < self.cpl {
            let (oss, osp) = (self.seg[SS].sel, self.r[SP]); let mut args = [0u64; 32]; if z != 8 { for i in 0..n { args[i as usize] = self.rd(SS, (osp + i * z as u64) & mask(self.spsz()), z)?; } }
            self.stack_for(dpl, 0)?; let c = self.set_cs(cs, cd, dpl); c?;
            self.push(z, oss as u64)?; self.push(z, osp)?; if z != 8 { for i in (0..n).rev() { self.push(z, args[i as usize])?; } }
        } else { let cpl = self.cpl; self.set_cs(cs, cd, cpl)?; }
        if call { self.push(z, oldcs as u64)?; self.push(z, ret)?; }
        self.ip = to; Ok(())
    }
    /// Leave this task for another, the way a 386 does it by itself: everything goes into one state segment and comes out of the other.
    fn task(&mut self, sel: u16, how: Task) -> Res<()> {
        let e = (sel & !3) as u32; if sel & 4 != 0 || self.lma() { return Err(gp(e)); } let at = self.gdt_at(sel)?; let d = self.lr(at, 8, true)?; let a = (d >> 40) as u8; let back = how == Task::Return;
        if a & 0x1F != if back { 11 } else { 9 } { return Err(if back { Exc::code(10, e) } else { gp(e) }); } if a & 0x80 == 0 { return Err(Exc::code(11, e)); }
        let n = Seg::desc(sel, d); if n.limit < 103 || !self.tss32 { return Err(Exc::code(10, e)); } let (o, nb) = (self.tr_, n.base); let mut f = self.flags(); if back { f &= !F_NT; }
        let rs: [usize; 8] = [AX, CX, DX, BX, SP, BP, SI, DI]; self.lw(o.base + 32, 4, self.ip, true)?; self.lw(o.base + 36, 4, f, true)?; for (i, r) in rs.iter().enumerate() { let v = self.r[*r]; self.lw(o.base + 40 + 4 * i as u64, 4, v, true)?; } for i in 0..6 { let v = self.seg[i].sel as u64; self.lw(o.base + 72 + 4 * i as u64, 2, v, true)?; }
        if how == Task::Jump || back { let q = self.gdt.base + (o.sel & !7) as u64 + 5; let b = self.lr(q, 1, true)?; self.lw(q, 1, b & !2, true)?; } if !back { self.lw(at + 5, 1, a as u64 | 2, true)?; } if how == Task::Call { self.lw(nb, 2, o.sel as u64, true)?; }
        let cr3 = self.lr(nb + 28, 4, true)?; let ip = self.lr(nb + 32, 4, true)?; let mut f = self.lr(nb + 36, 4, true)?; let mut v = [0u64; 8]; for (i, r) in v.iter_mut().enumerate() { *r = self.lr(nb + 40 + 4 * i as u64, 4, true)?; } let mut s = [0u16; 6]; for (i, r) in s.iter_mut().enumerate() { *r = self.lr(nb + 72 + 4 * i as u64, 2, true)? as u16; } let ldt = self.lr(nb + 96, 2, true)? as u16;
        self.tr_ = Table { base: nb, limit: n.limit, sel }; self.cr0 |= 8; if self.cr0 & CR0_PG != 0 && cr3 != self.cr3 { self.cr3 = cr3; self.flush_tlb(); } if how == Task::Call { f |= F_NT; } self.set_flags(f, !0); for (i, r) in rs.iter().enumerate() { self.r[*r] = v[i]; } self.ip = ip;
        self.ldt = Table { base: 0, limit: 0, sel: ldt }; if ldt & !3 != 0 { let d = self.lr(self.gdt.base + (ldt & !7) as u64, 8, true)?; let g = Seg::desc(ldt, d); self.ldt = Table { base: g.base, limit: g.limit, sel: ldt }; }
        let cd = self.desc(s[CS])?; let ca = (cd >> 40) as u8; if ca & 0x18 != 0x18 { return Err(Exc::code(10, (s[CS] & !3) as u32)); } self.set_cs(s[CS], cd, (s[CS] & 3) as u8)?; for i in [SS, ES, DS, FS, GS] { self.load_seg(i, s[i])?; } Ok(())
    }
    /// The stack a more privileged level uses, from the task state segment.
    fn stack_for(&mut self, dpl: u8, ist: u8) -> Res<()> {
        let b = self.tr_.base;
        if self.lma() { let sp = self.lr(b + if ist > 0 { 28 + 8 * ist as u64 } else { 4 + 8 * dpl as u64 }, 8, true)?; self.r[SP] = sp; self.seg[SS] = Seg { sel: dpl as u16, base: 0, limit: !0, acc: 0x93 | dpl << 5, r: true, w: true, big: true, down: false, null: true, long: false, special: true }; self.cpl = dpl; return Ok(()); }
        let (sp, ss) = if self.tss32 { (self.lr(b + 4 + 8 * dpl as u64, 4, true)?, self.lr(b + 8 + 8 * dpl as u64, 2, true)? as u16) } else { (self.lr(b + 2 + 4 * dpl as u64, 2, true)?, self.lr(b + 4 + 4 * dpl as u64, 2, true)? as u16) };
        let old = self.cpl; self.cpl = dpl; if let Err(e) = self.load_seg(SS, ss) { self.cpl = old; return Err(Exc::code(10, e.err.unwrap_or(0))); } self.r[SP] = sp; self.fpage = !0; Ok(())
    }
    /// Return from a far call or an interrupt to `sel:off`, maybe to a less privileged level.
    fn far_ret(&mut self, sel: u16, off: u64, z: u32, drop: u64, iret: Option<u64>) -> Res<()> {
        if sel & !3 == 0 { return Err(gp(0)); }
        let e = (sel & !3) as u32; let rpl = (sel & 3) as u8; let d = self.desc(sel)?; let a = (d >> 40) as u8; let dpl = a >> 5 & 3;
        if a & 0x18 != 0x18 || rpl < self.cpl || if a & 4 != 0 { dpl > rpl } else { dpl != rpl } { return Err(gp(e)); } if a & 0x80 == 0 { return Err(Exc::code(11, e)); }
        let old = self.cpl; let outer = rpl > old || (iret.is_some() && self.mode64);
        if !self.mode64 { let sz = self.spsz(); let n = self.r[SP].wrapping_add(drop); self.setsp(sz, n); } else { self.r[SP] = self.r[SP].wrapping_add(drop); }
        let ns = if outer { let sp = self.pop(z)?; let ss = self.pop(z)? as u16; Some((sp, ss)) } else { None };
        self.set_cs(sel, d, rpl)?; self.ip = off;
        if let Some((sp, ss)) = ns {
            if self.lma() && ss & !3 == 0 && rpl != 3 { self.seg[SS] = Seg { sel: ss, base: 0, limit: !0, acc: 0x93, r: true, w: true, big: true, down: false, null: true, long: false, special: true }; } else { self.load_seg(SS, ss)?; }
            let k = self.spsz(); self.setsp(k, sp.wrapping_add(if iret.is_none() { drop } else { 0 }));
            if rpl > old { for i in [ES, DS, FS, GS] { let s = &self.seg[i]; if !s.null && s.acc & 0xC != 0xC && s.dpl() < rpl { let b = s.base; self.seg[i] = Seg { sel: 0, base: b, limit: 0, acc: 0, r: true, w: true, big: false, down: false, null: true, long: false, special: true }; } } }
        }
        if let Some(f) = iret { let mut m = F_TF | F_NT | F_DF | if z > 2 { F_RF | F_AC | F_ID } else { 0 }; if old <= self.iopl() { m |= F_IF; } if old == 0 { m |= 0x3000; } self.set_flags(f, m); }
        Ok(())
    }
    fn iret(&mut self) -> Res<()> {
        let z = self.os;
        if !self.pe() { let ip = self.pop(z)?; let cs = self.pop(z)? as u16; let f = self.pop(z)?; if ip > 0xFFFF { return Err(gp(0)); } self.load_seg(CS, cs)?; self.ip = ip; self.set_flags(f, 0x7700 | if z == 4 { F_RF | F_AC | F_ID } else { 0 }); self.fpage = !0; return Ok(()); }
        if self.fl & F_NT != 0 { if self.lma() { return Err(gp(0)); } let s = self.lr(self.tr_.base, 2, true)? as u16; return self.task(s, Task::Return); }
        let ip = self.pop(z)?; let cs = self.pop(z)? as u16; let f = self.pop(z)?; self.far_ret(cs, ip, z, 0, Some(f))
    }
    /// Enter an interrupt handler. `soft`: from an INT instruction, which has to be allowed to.
    pub fn interrupt(&mut self, vec: u8, err: Option<u32>, soft: bool) -> Res<()> {
        let f = self.flags(); let ip = self.ip; let cs = self.seg[CS].sel; let v = vec as u64;
        if !self.pe() {
            if v * 4 + 3 > self.idt.limit as u64 { return Err(gp(0)); }
            let e = self.lr(self.idt.base + v * 4, 4, true)?; self.push(2, f)?; self.push(2, cs as u64)?; self.push(2, ip)?; self.fl &= !(F_IF | F_TF | F_AC);
            let s = &mut self.seg[CS]; s.sel = (e >> 16) as u16; s.base = (e >> 16) << 4; self.ip = e & 0xFFFF; self.fpage = !0; return Ok(());
        }
        let ec = (v * 8 + 2) as u32 | !soft as u32; let lma = self.lma(); let w = if lma { 16 } else { 8 };
        if v * w + w - 1 > self.idt.limit as u64 { return Err(gp(ec)); }
        let g = self.lr(self.idt.base + v * w, 8, true)?; let a = (g >> 40) as u8; let ty = a & 0x1F;
        if ty == 5 && !lma && a & 0x80 != 0 && !(soft && a >> 5 & 3 < self.cpl) { self.task((g >> 16) as u16, Task::Call)?; if let Some(e) = err { self.push(4, e as u64)?; } return Ok(()); }
        if !(ty == 14 || ty == 15 || (!lma && (ty == 6 || ty == 7))) || (soft && a >> 5 & 3 < self.cpl) { return Err(gp(ec)); } if a & 0x80 == 0 { return Err(Exc::code(11, ec)); }
        let mut to = g & 0xFFFF | if ty & 8 != 0 { g >> 32 & 0xFFFF_0000 } else { 0 }; if lma { to |= self.lr(self.idt.base + v * w + 8, 4, true)? << 32; }
        let sel = (g >> 16) as u16; if sel & !3 == 0 { return Err(gp(!soft as u32)); } let d = self.desc(sel)?; let ca = (d >> 40) as u8; let dpl = ca >> 5 & 3; let x = (sel & !3) as u32 | !soft as u32;
        if ca & 0x18 != 0x18 || dpl > self.cpl { return Err(gp(x)); } if ca & 0x80 == 0 { return Err(Exc::code(11, x)); }
        let ncpl = if ca & 4 != 0 { self.cpl } else { dpl }; let (oss, osp) = (self.seg[SS].sel, self.r[SP]); let ist = if lma { (g >> 32 & 7) as u8 } else { 0 };
        let z = if lma { 8 } else if ty & 8 != 0 { 4 } else { 2 }; let inner = ncpl < self.cpl;
        if inner || ist > 0 { self.stack_for(ncpl, ist)?; } if lma { self.r[SP] &= !15; }
        self.set_cs(sel, d, ncpl)?;
        if inner || lma { self.push(z, oss as u64)?; self.push(z, osp)?; } self.push(z, f)?; self.push(z, cs as u64)?; self.push(z, ip)?; if let Some(e) = err { self.push(z, e as u64)?; }
        self.ip = to; self.fl &= !(F_TF | F_NT | F_RF); if ty & 1 == 0 { self.fl &= !F_IF; } Ok(())
    }
    fn raise(&mut self, e: Exc) -> bool {
        self.last = Some(e); self.lastip = self.ip; let mut e = e;
        for _ in 0..3 {
            let (r, ip, seg, cpl) = (self.r, self.ip, self.seg, self.cpl); let err = if self.pe() { e.err } else { None };
            match self.interrupt(e.vec, err, false) { Ok(()) => return true, Err(n) => {
                self.r = r; self.ip = ip; self.seg = seg; self.cpl = cpl; self.mode();
                if e.vec == 8 { return false; }
                let bad = |v: u8| matches!(v, 0 | 10..=13); e = if (bad(e.vec) && bad(n.vec)) || (e.vec == 14 && (bad(n.vec) || n.vec == 14)) { Exc::code(8, 0) } else { n };
            } }
        }
        false
    }
    /// An interrupt from outside, when the processor is willing.
    pub fn irq(&mut self, vec: u8) { self.halted = false; let (r, seg, cpl, ip) = (self.r, self.seg, self.cpl, self.ip); if let Err(e) = self.interrupt(vec, None, false) { self.r = r; self.seg = seg; self.cpl = cpl; self.ip = ip; self.mode(); self.raise(e); } }

    // ---- control registers
    pub fn set_cr(&mut self, i: usize, v: u64) -> Res<()> {
        match i {
            0 => { if v & CR0_PG != 0 && v & CR0_PE == 0 { return Err(gp(0)); } let was = self.cr0; self.cr0 = v & 0xE005_003F | 0x10;
                if (was ^ v) & CR0_PG != 0 { if v & CR0_PG != 0 && self.efer & EFER_LME != 0 { if self.cr4 & CR4_PAE == 0 { self.cr0 = was; return Err(gp(0)); } self.efer |= EFER_LMA; } else if v & CR0_PG == 0 { self.efer &= !EFER_LMA; } }
                self.flush_tlb(); self.mode(); }
            2 => self.cr2 = v, 3 => { self.cr3 = v; self.flush_tlb(); } 4 => { self.cr4 = v; self.flush_tlb(); } 8 => self.cr8 = v & 15, _ => return Err(UD),
        } Ok(())
    }
    fn rdmsr(&mut self, i: u32) -> Res<u64> { Ok(match i { 0x10 => self.tsc, 0x1B => self.apicbase, 0xFE | 0x17 | 0x8B | 0x1A0 | 0xCE | 0x2FF | 0x179 | 0x17A => 0, 0x174..=0x176 => self.sysenter[(i - 0x174) as usize], 0x277 => self.pat, 0x200..=0x26F => 0, 0xC000_0080 => self.efer, 0xC000_0081 => self.star, 0xC000_0082 => self.lstar, 0xC000_0083 => 0, 0xC000_0084 => self.fmask, 0xC000_0100 => self.seg[FS].base, 0xC000_0101 => self.seg[GS].base, 0xC000_0102 => self.kgs, _ => return Err(gp(0)) }) }
    fn wrmsr(&mut self, i: u32, v: u64) -> Res<()> { match i { 0x10 => self.tsc = v, 0x1B => self.apicbase = v, 0x174..=0x176 => self.sysenter[(i - 0x174) as usize] = v, 0x277 => self.pat = v, 0x8B | 0x1A0 | 0x2FF | 0x200..=0x26F | 0xC000_0083 | 0x179 | 0x17A => {} 0xC000_0080 => { self.efer = v & (EFER_SCE | EFER_LME | EFER_NXE) | self.efer & EFER_LMA; self.flush_tlb(); } 0xC000_0081 => self.star = v, 0xC000_0082 => self.lstar = v, 0xC000_0084 => self.fmask = v, 0xC000_0100 => self.seg[FS].base = v, 0xC000_0101 => self.seg[GS].base = v, 0xC000_0102 => self.kgs = v, _ => return Err(gp(0)) } Ok(()) }
    fn cpuid(&mut self) {
        let (a, c) = (self.r[AX] as u32, self.r[CX] as u32); let _ = c;
        let (a, b, c, d): (u32, u32, u32, u32) = match a {
            0 => (4, 0x646E6154, 0x20554350, 0x50206D65),                       // "Tandem PC"-ish: who made this processor
            1 => (0x0000_0663, 0x0001_0800, 1 << 23, 1 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 6 | 1 << 8 | 1 << 9 | 1 << 13 | 1 << 15 | 1 << 16 | 1 << 24),
            0x8000_0000 => (0x8000_0008, 0, 0, 0), 0x8000_0001 => (0, 0, 1, 1 << 11 | 1 << 20 | 1 << 29), 0x8000_0008 => (0x3024, 0, 0, 0),
            0x8000_0002..=0x8000_0004 => { let s = b"Tandem software processor, 16, 32 and 64 bits  \0"; let o = (a - 0x8000_0002) as usize * 16; let w = |k: usize| u32::from_le_bytes(s[o + k..o + k + 4].try_into().unwrap()); (w(0), w(4), w(8), w(12)) }
            _ => (0, 0, 0, 0),
        };
        self.r[AX] = a as u64; self.r[BX] = b as u64; self.r[CX] = c as u64; self.r[DX] = d as u64;
    }
    fn priv0(&self) -> Res<()> { if self.cpl != 0 { Err(gp(0)) } else { Ok(()) } }
    fn io_ok(&mut self, port: u16, sz: u32) -> Res<()> {
        if !self.pe() || self.cpl <= self.iopl() { return Ok(()); } if !self.tss32 { return Err(gp(0)); }
        let b = self.tr_.base; let m = self.lr(b + 102, 2, true)? + port as u64 / 8; if m + 1 > self.tr_.limit as u64 { return Err(gp(0)); }
        let v = self.lr(b + m, 2, true)?; if v >> (port & 7) & ((1 << sz) - 1) != 0 { return Err(gp(0)); } Ok(())
    }
    fn inp(&mut self, port: u16, sz: u32) -> Res<u64> { self.io_ok(port, sz)?; self.left = self.left.min(1); Ok(self.bus.inp(port, sz) as u64) }
    fn outp(&mut self, port: u16, sz: u32, v: u64) -> Res<()> { self.io_ok(port, sz)?; self.left = self.left.min(1); self.bus.out(port, sz, v as u32); Ok(()) }

    // ---- moving on
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn jmp(&mut self, to: u64, os: u32) -> Res<()> { let t = to & mask(os); if !self.mode64 && t > self.seg[CS].limit as u64 { return Err(gp(0)); } self.ip = t; Ok(()) }
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn rel(&mut self, d: i64) -> Res<()> { let os = if self.mode64 { 8 } else { self.os }; self.jmp(self.ip.wrapping_add(d as u64), os) }

    // ---- strings
    fn string(&mut self, op: u8) -> Res<()> {
        let sz = if op & 1 == 0 { 1 } else if op < 0x70 { self.os.min(4) } else { self.os }; let am = mask(self.az); let step = if self.fl & F_DF != 0 { (sz as u64).wrapping_neg() } else { sz as u64 };
        let src = self.ov.map_or(DS, |s| s as usize); let port = self.r[DX] as u16; if op < 0x70 { self.io_ok(port, sz)?; }
        let mut first = true;
        loop {
            if self.rep != 0 && self.r[CX] & am == 0 { return Ok(()); }
            if !first { self.left -= 1; if self.left <= 0 { self.ip = self.start; return Ok(()); } } first = false;      // the rest of it next time
            let (si, di) = (self.r[SI] & am, self.r[DI] & am);
            if self.rep != 0 && (op == 0xA4 || op == 0xA5 || op == 0xAA || op == 0xAB) && step == sz as u64 { let n = self.bulk(op, sz, src, si, di)?; if n > 0 { continue; } }
            let (mut us, mut ud) = (false, false);
            match op & !1 {
                0xA4 => { let v = self.rd(src, si, sz)?; self.wr(ES, di, sz, v)?; us = true; ud = true; }
                0xA6 => { let a = self.rd(src, si, sz)?; let b = self.rd(ES, di, sz)?; self.alu(7, a, b, sz); us = true; ud = true; }
                0xAA => { let v = self.g(AX, sz.max(2)) & mask(sz); self.wr(ES, di, sz, v)?; ud = true; }
                0xAC => { let v = self.rd(src, si, sz)?; let q = self.r[AX]; if sz == 1 { self.r[AX] = q & !255 | v; } else { self.s(AX, sz, v); } us = true; }
                0xAE => { let a = self.r[AX] & mask(sz); let b = self.rd(ES, di, sz)?; self.alu(7, a, b, sz); ud = true; }
                0x6C => { let la = self.lin(ES, di, sz, true)?; self.tr(la, Acc::W, self.cpl == 3)?; let v = self.bus.inp(port, sz) as u64; self.wr(ES, di, sz, v)?; ud = true; }
                _ => { let v = self.rd(src, si, sz)?; self.bus.out(port, sz, v as u32); us = true; }
            }
            let az = self.az; if us { self.s(SI, az, si.wrapping_add(step)); } if ud { self.s(DI, az, di.wrapping_add(step)); }
            if self.rep == 0 { return Ok(()); }
            let c = self.r[CX].wrapping_sub(1) & am; self.s(CX, az, c);
            if matches!(op & !1, 0xA6 | 0xAE) && (self.zr == 0) != (self.rep == 0xF3) { return Ok(()); }
        }
    }
    /// Copy or fill as much as fits in the pages involved, in one go.
    fn bulk(&mut self, op: u8, sz: u32, src: usize, si: u64, di: u64) -> Res<u64> {
        let am = mask(self.az); let mov = op < 0xA8; let cnt = self.r[CX] & am; let z = sz as u64; if cnt < 4 { return Ok(0); }
        let d = self.lin(ES, di, sz, true)?; let mut n = ((4096 - (d & 4095)) / z).min(cnt).min((am - di) / z); let mut s = 0; if mov { s = self.lin(src, si, sz, false)?; n = n.min((4096 - (s & 4095)) / z).min((am - si) / z); } if n < 4 { return Ok(0); }
        if self.lin(ES, di + (n - 1) * z, sz, true).is_err() || (mov && self.lin(src, si + (n - 1) * z, sz, false).is_err()) { return Ok(0); }        // the slow way finds out exactly where it ends
        let user = self.cpl == 3; let dp = self.tr(d, Acc::W, user)?; let len = n * z; let end = self.ram.len() as u64;
        if dp + len > end || self.bus.is_mmio(dp & !4095) { return Ok(0); }
        if mov { let sp = self.tr(s, Acc::R, user)?; if sp + len > end || self.bus.is_mmio(sp & !4095) || (dp > sp && dp < sp + len) { return Ok(0); } self.ram.copy_within(sp as usize..(sp + len) as usize, dp as usize); let az = self.az; self.s(SI, az, si + len); }
        else { let v = self.r[AX].to_le_bytes(); for c in self.ram[dp as usize..(dp + len) as usize].chunks_exact_mut(sz as usize) { c.copy_from_slice(&v[..sz as usize]); } }
        let az = self.az; self.s(DI, az, di + len); self.s(CX, az, cnt - n); self.left -= (n / 16) as i32; Ok(n)
    }

    /// Run up to `n` instructions.
    pub fn run(&mut self, n: i32) -> Stop {
        if self.halted { return Stop::Halt; }
        self.left = n;
        while self.left > 0 {
            self.left -= 1; self.tsc = self.tsc.wrapping_add(1);
            let (ip, sp, tf) = (self.ip, self.r[SP], self.fl & F_TF); self.start = ip;
            match self.step() {
                Ok(None) => if tf != 0 && !self.raise(Exc::plain(1)) { return Stop::Shutdown; },
                Ok(Some(s)) => return s,
                Err(e) => { self.ip = ip; self.r[SP] = sp; if !self.raise(e) { return Stop::Shutdown; } }
            }
        }
        Stop::Slice
    }

    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn step(&mut self) -> Res<Option<Stop>> {
        let m64 = self.mode64; let mut opp = false; let mut app = false; self.ov = None; self.rep = 0; self.rex = 0; self.rexp = false; self.lock = false;
        let mut op;
        loop {
            op = self.f8()?;
            match op {
                0x26 | 0x2E | 0x36 | 0x3E => if !m64 { self.ov = Some(op >> 3 & 3) }, 0x64 => self.ov = Some(4), 0x65 => self.ov = Some(5), 0x66 => opp = true, 0x67 => app = true, 0xF0 => self.lock = true, 0xF2 | 0xF3 => self.rep = op,
                0x40..=0x4F if m64 => { self.rex = op & 15; self.rexp = true; op = self.f8()?; if matches!(op, 0x26 | 0x2E | 0x36 | 0x3E | 0x64..=0x67 | 0xF0 | 0xF2 | 0xF3 | 0x40..=0x4F) { self.rex = 0; self.rexp = false; self.ip = self.ip.wrapping_sub(1); continue; } break; }
                _ => break,
            }
        }
        if m64 { self.os = if self.rex & 8 != 0 { 8 } else if opp { 2 } else { 4 }; self.az = if app { 4 } else { 8 }; }
        else { let b = self.seg[CS].big; self.os = if b != opp { 4 } else { 2 }; self.az = if b != app { 4 } else { 2 }; }
        let os = self.os; let bsz = if op & 1 == 0 { 1 } else { os }; let stk = if m64 { if opp { 2 } else { 8 } } else { os };
        if self.lock { self.lock_ok(op)?; }
        match op {
            0x00..=0x3F if op & 7 < 6 => {
                let k = op >> 3;
                match op & 7 {
                    0 | 1 => { self.modrm(0)?; let a = self.rme(bsz)?; let b = self.g(self.rg, bsz); if k == 7 { self.alu(7, a, b, bsz); } else { if self.mem { self.wcheck(bsz)?; } let r = self.alu(k, a, b, bsz); self.wme(bsz, r)?; } }
                    2 | 3 => { self.modrm(0)?; let b = self.rme(bsz)?; let a = self.g(self.rg, bsz); let r = self.alu(k, a, b, bsz); if k != 7 { let g = self.rg; self.s(g, bsz, r); } }
                    _ => { let b = self.immz(bsz)?; let a = self.r[AX] & mask(bsz); let r = self.alu(k, a, b, bsz); if k != 7 { if bsz == 1 { self.r[AX] = self.r[AX] & !255 | r; } else { self.s(AX, bsz, r); } } }
                }
            }
            0x06 | 0x0E | 0x16 | 0x1E if !m64 => { let s = self.seg[(op >> 3) as usize].sel; self.pushseg(s)?; }
            0x07 | 0x17 | 0x1F if !m64 => { let v = self.popseg(os)?; self.load_seg((op >> 3) as usize, v)?; if op == 0x17 { self.shadow(); } }
            0x27 | 0x2F if !m64 => { let a = self.r[AX] as u8; let c = self.cf; let mut r = a; let mut nc = false; let sub = op == 0x2F; let oa = self.af;
                if a & 15 > 9 || oa { r = if sub { r.wrapping_sub(6) } else { r.wrapping_add(6) }; nc = c || if sub { a < 6 } else { a > 0xF9 }; self.af = true; } else { self.af = false; }
                if a > 0x99 || c { r = if sub { r.wrapping_sub(0x60) } else { r.wrapping_add(0x60) }; nc = true; } self.cf = nc; self.szp(r as u64, 1); self.r[AX] = self.r[AX] & !255 | r as u64; }
            0x37 | 0x3F if !m64 => { let v = self.r[AX] as u16; let adj = v & 15 > 9 || self.af; let mut n = v; if adj { n = if op == 0x37 { v.wrapping_add(0x106) } else { v.wrapping_sub(0x106) }; } self.af = adj; self.cf = adj; n &= 0xFF0F; self.s(AX, 2, n as u64); }
            0x40..=0x4F => { let i = (op & 7) as usize; let a = self.g(i, os); let r = self.incdec(a, os, op & 8 != 0); self.s(i, os, r); }
            0x50..=0x57 => { let v = self.r[(op & 7) as usize | (self.rex as usize & 1) << 3]; self.push(stk, v & mask(stk))?; }
            0x58..=0x5F => { let v = self.pop(stk)?; self.s((op & 7) as usize | (self.rex as usize & 1) << 3, stk, v); }
            0x60 if !m64 => { let sp = self.r[SP]; let z = self.spsz(); let n = sp.wrapping_sub(8 * os as u64) & mask(z); if z == 2 || !self.pe() { for i in 0..8u64 { self.lin(SS, sp.wrapping_sub((i + 1) * os as u64) & mask(z), os, true)?; } } for i in 0..8 { let v = if i == SP { sp } else { self.r[i] }; self.push(os, v)?; } self.setsp(z, n); }
            0x61 if !m64 => { let mut t = [0u64; 8]; for i in (0..8).rev() { t[i] = self.pop(os)?; } for i in 0..8 { if i != SP { self.s(i, os, t[i]); } } }
            0x62 if !m64 => { self.modrm(0)?; if !self.mem { return Err(UD); } let l = sx(self.rme(os)?, os); let o = self.mo; self.mo = o.wrapping_add(os as u64) & mask(self.az); let h = sx(self.rme(os)?, os); let v = sx(self.g(self.rg, os), os); if v < l || v > h { return Err(Exc::plain(5)); } }
            0x63 if m64 => { self.modrm(0)?; let v = sx(self.rme(4.min(os))?, 4.min(os)) as u64; let g = self.rg; self.s(g, os, v); }
            0x63 => { if !self.pe() { return Err(UD); } self.modrm(0)?; let a = self.rme(2)?; let b = self.g(self.rg, 2); let up = a & 3 < b & 3; if up { self.wme(2, a & !3 | b & 3)?; } self.zr = !up as u64; }
            0x68 => { let v = self.immz(stk)?; self.push(stk, v)?; }
            0x6A => { let v = self.imm8s(stk)?; self.push(stk, v)?; }
            0x69 | 0x6B => { self.modrm(if op == 0x6B { 1 } else { os.min(4) })?; let a = self.rme(os)?; let b = if op == 0x6B { self.imm8s(os)? } else { self.immz(os)? }; let r = self.imul2(a, b, os); let g = self.rg; self.s(g, os, r); }
            0x6C..=0x6F | 0xA4..=0xA7 | 0xAA..=0xAF => { self.string(op)?; if op < 0x70 { self.left = self.left.min(1); } }
            0x70..=0x7F => { let d = self.f8()? as i8; if self.cond(op & 15) { self.rel(d as i64)?; } }
            0x80..=0x83 => {
                if op == 0x82 && m64 { return Err(UD); }
                self.modrm(if op == 0x81 { os.min(4) } else { 1 })?; let k = self.md >> 3 & 7; let b = match op { 0x81 => self.immz(os)?, 0x83 => self.imm8s(os)?, _ => self.f8()? as u64 };
                let a = self.rme(bsz)?; if k == 7 { self.alu(7, a, b, bsz); } else { if self.mem { self.wcheck(bsz)?; } let r = self.alu(k, a, b, bsz); self.wme(bsz, r)?; }
            }
            0x84 | 0x85 => { self.modrm(0)?; let a = self.rme(bsz)?; let b = self.g(self.rg, bsz); self.alu(4, a, b, bsz); }
            0x86 | 0x87 => { self.modrm(0)?; let a = self.rme(bsz)?; let g = self.rg; let b = self.g(g, bsz); self.wme(bsz, b)?; self.s(g, bsz, a); }
            0x88 | 0x89 => { self.modrm(0)?; let v = self.g(self.rg, bsz); self.wme(bsz, v)?; }
            0x8A | 0x8B => { self.modrm(0)?; let v = self.rme(bsz)?; let g = self.rg; self.s(g, bsz, v); }
            0x8C => { self.modrm(0)?; let i = (self.md >> 3 & 7) as usize; if i > 5 { return Err(UD); } let v = self.seg[i].sel as u64; if self.mem { self.wme(2, v)?; } else { self.wme(os, v)?; } }
            0x8D => { self.modrm(0)?; if !self.mem { return Err(UD); } let (g, v) = (self.rg, self.mo); self.s(g, os, v); }
            0x8E => { self.modrm(0)?; let i = (self.md >> 3 & 7) as usize; if i > 5 || i == CS { return Err(UD); } let v = self.rme(2)? as u16; self.load_seg(i, v)?; if i == SS { self.shadow(); } }
            0x8F => { let sp = self.r[SP]; let v = self.pop(stk)?; self.modrm(0)?; if self.md >> 3 & 7 != 0 { self.r[SP] = sp; return Err(UD); } self.wme(stk, v)?; }
            0x90 if self.rex & 1 == 0 => {}
            0x90..=0x97 => { let i = (op & 7) as usize | (self.rex as usize & 1) << 3; let (a, b) = (self.g(AX, os), self.g(i, os)); self.s(AX, os, b); self.s(i, os, a); }
            0x98 => { let h = os / 2; let v = sx(self.r[AX], h) as u64; self.s(AX, os, v); }
            0x99 => { let v = (sx(self.r[AX], os) >> 63) as u64; self.s(DX, os, v); }
            0x9A if !m64 => { let o = self.fimm(os)?; let s = self.fimm(2)? as u16; self.far(s, o, true)?; }
            0x9B => {}
            0x9C => { let f = self.flags() & !(F_RF | 1 << 17); self.push(stk, f)?; }
            0x9D => { let f = self.pop(stk)?; let mut m = F_TF | F_DF | F_NT | if stk > 2 { F_AC | F_ID } else { 0 }; if self.cpl <= self.iopl() { m |= F_IF; } if self.cpl == 0 { m |= 0x3000; } self.set_flags(f, m); }
            0x9E => { let a = self.r[AX] >> 8 & 0xD5; let o = self.of; self.set_arith(a); self.of = o; }
            0x9F => { let f = self.flags() & 0xD7; self.r[AX] = self.r[AX] & !0xFF00 | f << 8; }
            0xA0..=0xA3 => { let o = self.fimm(self.az)?; let s = self.ov.map_or(DS, |s| s as usize); if op < 0xA2 { let v = self.rd(s, o, bsz)?; if bsz == 1 { self.r[AX] = self.r[AX] & !255 | v; } else { self.s(AX, bsz, v); } } else { let v = self.r[AX] & mask(bsz); self.wr(s, o, bsz, v)?; } }
            0xA8 | 0xA9 => { let b = self.immz(bsz)?; let a = self.r[AX] & mask(bsz); self.alu(4, a, b, bsz); }
            0xB0..=0xB7 => { let v = self.f8()? as u64; self.s((op & 7) as usize | (self.rex as usize & 1) << 3, 1, v); }
            0xB8..=0xBF => { let v = self.fimm(os)?; self.s((op & 7) as usize | (self.rex as usize & 1) << 3, os, v); }
            0xC0 | 0xC1 | 0xD0..=0xD3 => { self.modrm((op < 0xD0) as u32)?; let n = if op < 0xD0 { self.f8()? as u32 } else if op < 0xD2 { 1 } else { self.r[CX] as u32 & 255 }; let a = self.rme(bsz)?; if self.mem { self.wcheck(bsz)?; } let r = self.shift(self.md >> 3 & 7, a, n, bsz); self.wme(bsz, r)?; }
            0xC2 | 0xC3 => { let n = if op == 0xC2 { self.fimm(2)? } else { 0 }; let t = self.pop(stk)?; let z = self.spsz(); let sp = self.r[SP].wrapping_add(n); self.setsp(z, sp); self.jmp(t, stk)?; }
            0xC4 | 0xC5 if !m64 => { self.modrm(0)?; if !self.mem { return Err(UD); } let v = self.rme(os)?; let g = self.rg; self.mo = self.mo.wrapping_add(os as u64) & mask(self.az); let s = self.rme(2)? as u16; self.load_seg(if op == 0xC4 { ES } else { DS }, s)?; self.s(g, os, v); }
            0xC6 | 0xC7 => { self.modrm(if op == 0xC6 { 1 } else { os.min(4) })?; if self.md >> 3 & 7 != 0 { return Err(UD); } let v = self.immz(bsz)?; self.wme(bsz, v)?; }
            0xC8 => { let n = self.fimm(2)?; let lv = self.f8()? & 31; let z = self.spsz(); let bp = self.r[BP]; self.push(stk, bp & mask(stk))?; let fr = self.r[SP]; if lv > 0 { let mut b = bp; for _ in 1..lv { b = b.wrapping_sub(stk as u64); let v = self.rd(SS, b & mask(z), stk)?; self.push(stk, v)?; } self.push(stk, fr & mask(stk))?; } let sp = self.r[SP].wrapping_sub(n) & mask(z); self.lin(SS, sp, 1, true)?; self.s(BP, stk, fr); self.setsp(z, sp); }
            0xC9 => { let z = self.spsz(); let bp = self.r[BP]; self.setsp(z, bp); let v = self.pop(stk)?; self.s(BP, stk, v); }
            0xCA | 0xCB => { let n = if op == 0xCA { self.fimm(2)? } else { 0 }; let o = self.pop(os)?; let s = self.pop(os)? as u16; if !self.pe() { if o > self.seg[CS].limit as u64 { return Err(gp(0)); } let z = self.spsz(); let sp = self.r[SP].wrapping_add(n); self.setsp(z, sp); self.load_seg(CS, s)?; self.ip = o; self.fpage = !0; } else { self.far_ret(s, o, os, n, None)?; } }
            0xCC => return self.int_(3), 0xCD => { let v = self.f8()?; return self.int_(v); }
            0xCE if !m64 => if self.of { return self.int_(4); },
            0xCF => self.iret()?,
            0xD4 if !m64 => { let b = self.f8()?; if b == 0 { self.szp(0, 1); self.cf = false; self.of = false; self.af = false; return Err(Exc::plain(0)); } let a = self.r[AX] as u8; self.s(AX, 2, ((a / b) as u64) << 8 | (a % b) as u64); self.logic(); self.szp((a % b) as u64, 1); }
            0xD5 if !m64 => { let b = self.f8()?; let v = self.r[AX] as u16; let p = (v >> 8) as u8; let q = p.wrapping_mul(b) as u64; let r = self.alu(0, q, v as u64 & 255, 1); self.s(AX, 2, r); }
            0xD6 if !m64 => { let v = if self.cf { 255 } else { 0 }; self.r[AX] = self.r[AX] & !255 | v; }
            0xD7 => { let o = self.r[BX].wrapping_add(self.r[AX] & 255) & mask(self.az); let v = self.rd(self.ov.map_or(DS, |s| s as usize), o, 1)?; self.r[AX] = self.r[AX] & !255 | v; }
            0xD8..=0xDF => { if self.cr0 & 0xC != 0 { return Err(Exc::plain(7)); } self.modrm(0)?; self.esc(op)?; }
            0xE0..=0xE3 => { let d = self.f8()? as i8 as i64; let az = self.az; let mut c = self.r[CX] & mask(az); if op != 0xE3 { c = c.wrapping_sub(1) & mask(az); } let go = match op { 0xE0 => c != 0 && self.zr != 0, 0xE1 => c != 0 && self.zr == 0, 0xE2 => c != 0, _ => c == 0 }; if go { self.rel(d)?; } if op != 0xE3 { self.s(CX, az, c); } }
            0xE4..=0xE7 | 0xEC..=0xEF => { let z = bsz.min(4); let p = if op < 0xE8 { self.f8()? as u16 } else { self.r[DX] as u16 }; if op & 2 == 0 { let v = self.inp(p, z)?; if z == 1 { self.r[AX] = self.r[AX] & !255 | v & 255; } else { self.s(AX, z, v); } } else { let v = self.r[AX] & mask(z); self.outp(p, z, v)?; } }
            0xE8 => { let d = sx(self.immz(if m64 { 4 } else { os })?, if m64 { 4 } else { os }); let ret = self.ip; self.rel(d)?; self.push(if m64 { 8 } else { os }, ret)?; }
            0xE9 => { let z = if m64 { 4 } else { os }; let d = sx(self.immz(z)?, z); self.rel(d)?; }
            0xEA if !m64 => { let o = self.fimm(os)?; let s = self.fimm(2)? as u16; self.far(s, o, false)?; }
            0xEB => { let d = self.f8()? as i8; self.rel(d as i64)?; }
            0xF1 => return self.int_(1),
            0xF4 => { self.priv0()?; self.halted = true; return Ok(Some(Stop::Halt)); }
            0xF5 => self.cf = !self.cf, 0xF8 => self.cf = false, 0xF9 => self.cf = true, 0xFC => self.fl &= !F_DF, 0xFD => self.fl |= F_DF,
            0xFA => { if self.pe() && self.cpl > self.iopl() { return Err(gp(0)); } self.fl &= !F_IF; }
            0xFB => { if self.pe() && self.cpl > self.iopl() { return Err(gp(0)); } if self.fl & F_IF == 0 { self.fl |= F_IF; self.left = self.left.min(1); } }
            0xF6 | 0xF7 => {
                let b0 = { let ip = self.ip; let b = self.f8()?; self.ip = ip; b }; let k = b0 >> 3 & 7; self.modrm(if k < 2 { bsz.min(4) } else { 0 })?; let a = self.rme(bsz)?;
                match k { 0 | 1 => { let b = self.immz(bsz)?; self.alu(4, a, b, bsz); } 2 => self.wme(bsz, !a & mask(bsz))?, 3 => { if self.mem { self.wcheck(bsz)?; } let r = self.alu(5, 0, a, bsz); self.wme(bsz, r)?; } 4 => self.mul(bsz, a, false), 5 => self.mul(bsz, a, true), 6 => self.div(bsz, a, false)?, _ => self.div(bsz, a, true)? }
            }
            0xFE | 0xFF => {
                self.modrm(0)?; let k = self.md >> 3 & 7; if op == 0xFE && k > 1 { return Err(UD); }
                match k {
                    0 | 1 => { let a = self.rme(bsz)?; if self.mem { self.wcheck(bsz)?; } let r = self.incdec(a, bsz, k == 1); self.wme(bsz, r)?; }
                    2 | 4 => { let z = if m64 { 8 } else { os }; let t = self.rme(z)?; let ret = self.ip; self.jmp(t, z)?; if k == 2 { self.push(z, ret)?; } }
                    3 | 5 => { if !self.mem { return Err(UD); } let o = self.rme(os)?; self.mo = self.mo.wrapping_add(os as u64) & mask(self.az); let s = self.rme(2)? as u16; self.far(s, o, k == 3)?; }
                    6 => { let v = self.rme(stk)?; self.push(stk, v)?; } _ => return Err(UD),
                }
            }
            0x0F => return self.two(),
            _ => return Err(UD),
        }
        Ok(None)
    }
    fn shadow(&mut self) { if self.left < 1 { self.left = 1; } }
    /// Make sure a result can be written before any flag changes.
    #[cfg_attr(not(target_arch = "x86"), inline(always))] fn wcheck(&mut self, sz: u32) -> Res<()> { let la = self.lin(self.ms, self.mo, sz, true)?; if self.cr0 & CR0_PG != 0 { let u = self.cpl == 3; self.tr(la, Acc::W, u)?; } Ok(()) }
    fn int_(&mut self, v: u8) -> Res<Option<Stop>> { self.interrupt(v, None, true)?; self.last = Some(Exc::plain(v)); Ok(None) }
    /// LOCK is only allowed on some instructions, and only when they write to memory.
    #[cold] fn lock_ok(&mut self, op: u8) -> Res<()> {
        let ip = self.ip; let (o2, md) = if op == 0x0F { let a = self.f8()?; (a, self.f8()?) } else { (0, self.f8()?) }; self.ip = ip; let k = md >> 3 & 7;
        let ok = match op { 0x00..=0x3F if op & 7 < 2 => op >> 3 != 7, 0x80..=0x83 => k != 7, 0x86 | 0x87 => true, 0xF6 | 0xF7 => k == 2 || k == 3, 0xFE | 0xFF => k < 2, 0x0F => match o2 { 0xAB | 0xB3 | 0xBB | 0xB0 | 0xB1 | 0xC0 | 0xC1 | 0xC7 => true, 0xBA => k > 4, _ => false }, _ => false };
        if ok && md >> 6 != 3 { Ok(()) } else { Err(UD) }
    }

    fn two(&mut self) -> Res<Option<Stop>> {
        let os = self.os; let m64 = self.mode64; let op = self.f8()?; let bsz = if op & 1 == 0 { 1 } else { os }; let stk = if m64 { 8 } else { os };
        match op {
            0x00 => { if !self.pe() { return Err(UD); } self.modrm(0)?; let k = self.md >> 3 & 7;
                match k { 0 | 1 => { let v = if k == 0 { self.ldt.sel } else { self.tr_.sel } as u64; if self.mem { self.wme(2, v)? } else { self.wme(os, v)? } }
                    2 | 3 => { self.priv0()?; let s = self.rme(2)? as u16; let e = (s & !3) as u32; if s & !3 == 0 { if k == 3 { return Err(gp(0)); } self.ldt = Table { base: 0, limit: 0, sel: s }; return Ok(None); } if s & 4 != 0 { return Err(gp(e)); }
                        let d = self.desc(s)?; let ty = d >> 40 & 0x1F; let sg = Seg::desc(s, d); let mut base = sg.base; if self.lma() { let a = self.gdt_at(s)?; base |= self.lr(a + 8, 4, true)? << 32; }
                        if k == 2 { if ty != 2 { return Err(gp(e)); } if d >> 47 & 1 == 0 { return Err(Exc::code(11, e)); } self.ldt = Table { base, limit: sg.limit, sel: s }; } else { if ty != 9 && ty != 1 { return Err(gp(e)); } if d >> 47 & 1 == 0 { return Err(Exc::code(11, e)); } let a = self.gdt_at(s)?; self.lw(a + 5, 1, d >> 40 & 255 | 2, true)?; self.tr_ = Table { base, limit: sg.limit, sel: s }; self.tss32 = ty == 9; } }
                    4 | 5 => { let s = self.rme(2)? as u16; let ok = s & !3 != 0 && match self.desc(s) { Ok(d) => { let g = Seg::desc(s, d); let vis = g.acc & 0xC == 0xC && g.acc & 0x18 == 0x18 || g.dpl() >= self.cpl.max((s & 3) as u8); g.acc & 0x10 != 0 && vis && if k == 4 { g.r } else { g.w } } Err(_) => false }; self.zr = !ok as u64; } _ => return Err(UD) } }
            0x01 => { self.modrm(0)?; let k = self.md >> 3 & 7;
                if !self.mem { match self.md { 0xF8 if m64 => { self.priv0()?; let g = self.seg[GS].base; self.seg[GS].base = self.kgs; self.kgs = g; return Ok(None); } 0xF9 => { let t = self.tsc; self.r[AX] = t & 0xFFFF_FFFF; self.r[DX] = t >> 32; self.r[CX] = 0; return Ok(None); } _ => {} } if k != 4 && k != 6 { return Err(UD); } }
                match k { 0 | 1 => { let t = if k == 0 { self.gdt } else { self.idt }; let am = mask(self.az); self.wme(2, t.limit as u64)?; self.mo = self.mo.wrapping_add(2) & am; self.wme(if m64 { 8 } else { 4 }, if os == 2 && !m64 { t.base & 0xFF_FFFF } else { t.base })?; }
                    2 | 3 => { self.priv0()?; let am = mask(self.az); let limit = self.rme(2)? as u32; self.mo = self.mo.wrapping_add(2) & am; let mut base = self.rme(if m64 { 8 } else { 4 })?; if os == 2 && !m64 { base &= 0xFF_FFFF; } let t = Table { base, limit, sel: 0 }; if k == 2 { self.gdt = t; } else { self.idt = t; } }
                    4 => { let v = self.cr0; if self.mem { self.wme(2, v)? } else { self.wme(os, v)? } } 6 => { self.priv0()?; let v = self.rme(2)?; let n = self.cr0 & !0xE | v & 0xF | self.cr0 & 1; self.set_cr(0, n)?; } 7 => { self.priv0()?; let a = if m64 { self.mo } else { self.seg[self.ms].base.wrapping_add(self.mo) & 0xFFFF_FFFF }; self.flush_page(a); } _ => return Err(UD) } }
            0x02 | 0x03 => { if !self.pe() { return Err(UD); } self.modrm(0)?; let s = self.rme(2)? as u16; self.zr = 1; if s & !3 != 0 { if let Ok(d) = self.desc(s) { let g = Seg::desc(s, d); let sys = g.acc & 0x10 == 0; let ty = g.acc & 15; let vis = g.acc & 0x1C == 0x1C || g.dpl() >= self.cpl.max((s & 3) as u8); let ok = vis && (!sys || if op == 2 { matches!(ty, 1..=5 | 9 | 11 | 12) } else { matches!(ty, 1 | 2 | 3 | 9 | 11) }); if ok { let r = self.rg; self.s(r, os, if op == 2 { d >> 32 & 0x00F0_FF00 } else { g.limit as u64 }); self.zr = 0; } } } }
            0x05 if m64 => { if self.efer & EFER_SCE == 0 { return Err(UD); } self.r[CX] = self.ip; self.r[11] = self.flags() & !F_RF; let s = (self.star >> 32) as u16; self.ip = self.lstar; let f = self.flags() & !self.fmask; self.set_flags(f, !0); self.flat(s & !3, 0); }
            0x07 if m64 => { self.priv0()?; let f = self.r[11]; self.ip = self.r[CX]; let s = (self.star >> 48) as u16; let long = os == 8; if !long { self.ip &= 0xFFFF_FFFF; } self.set_flags(f, !0); self.flat(if long { s + 16 | 3 } else { s | 3 }, 3); if !long { self.seg[CS].long = false; self.seg[CS].big = true; self.mode(); } self.seg[SS].sel = s + 8 | 3; }
            0x06 => { self.priv0()?; self.cr0 &= !8; } 0x08 | 0x09 => self.priv0()?, 0x0B => return Err(UD),
            0x0D | 0x18..=0x1F => { self.modrm(0)?; }
            0x20 | 0x22 => { self.priv0()?; let b = self.f8()?; let c = (b >> 3 & 7) as usize | (self.rex as usize & 4) << 1; let r = (b & 7) as usize | (self.rex as usize & 1) << 3; let z = if m64 { 8 } else { 4 }; if op == 0x22 { let v = self.r[r] & mask(z); self.set_cr(c, v)?; } else { let v = match c { 0 => self.cr0, 2 => self.cr2, 3 => self.cr3, 4 => self.cr4, 8 => self.cr8, _ => return Err(UD) }; self.s(r, z, v); } }
            0x21 | 0x23 => { self.priv0()?; let b = self.f8()?; let d = (b >> 3 & 7) as usize; let r = (b & 7) as usize | (self.rex as usize & 1) << 3; let z = if m64 { 8 } else { 4 }; if op == 0x23 { self.dr[d] = self.r[r] & mask(z); } else { let v = self.dr[d]; self.s(r, z, v); } }
            0x30 => { self.priv0()?; let v = self.r[AX] & 0xFFFF_FFFF | self.r[DX] << 32; self.wrmsr(self.r[CX] as u32, v)?; }
            0x31 => { let t = self.tsc; self.r[AX] = t & 0xFFFF_FFFF; self.r[DX] = t >> 32; }
            0x32 => { self.priv0()?; let v = self.rdmsr(self.r[CX] as u32)?; self.r[AX] = v & 0xFFFF_FFFF; self.r[DX] = v >> 32; }
            0x3F if self.hle && !self.pe() && self.lin_ip() >= 0xF_0000 && self.lin_ip() < 0x10_0000 => { let n = self.f8()?; return Ok(Some(Stop::Hle(n))); }
            0x40..=0x4F => { self.modrm(0)?; let v = self.rme(os)?; let g = self.rg; let v = if self.cond(op & 15) { v } else { self.g(g, os) }; self.s(g, os, v); }
            0x77 => {}
            0x80..=0x8F => { let z = if m64 { 4 } else { os }; let d = sx(self.immz(z)?, z); if self.cond(op & 15) { self.rel(d)?; } }
            0x90..=0x9F => { self.modrm(0)?; let v = self.cond(op & 15) as u64; self.wme(1, v)?; }
            0xA0 | 0xA8 => { let s = self.seg[if op == 0xA0 { FS } else { GS }].sel; if m64 { self.push(8, s as u64)?; } else { self.pushseg(s)?; } }
            0xA1 | 0xA9 => { let v = self.popseg(stk)?; self.load_seg(if op == 0xA1 { FS } else { GS }, v)?; }
            0xA2 => self.cpuid(),
            0xA3 | 0xAB | 0xB3 | 0xBB | 0xBA => {
                self.modrm((op == 0xBA) as u32)?; let (k, n) = if op == 0xBA { let k = self.md >> 3 & 7; if k < 4 { return Err(UD); } (k & 3, self.f8()? as u64) } else { (op >> 3 & 3, self.g(self.rg, os)) };
                let w = 8 * os as u64; if self.mem && op != 0xBA { let o = (sx(n, os) >> (os.trailing_zeros() + 3)) * os as i64; self.mo = self.mo.wrapping_add(o as u64) & mask(self.az); }
                let a = self.rme(os)?; let b = 1u64 << (n & (w - 1)); if k != 0 { let r = match k { 1 => a | b, 2 => a & !b, _ => a ^ b }; self.wme(os, r)?; } self.cf = a & b != 0;
            }
            0xA4 | 0xA5 | 0xAC | 0xAD => { self.modrm((op & 1 == 0) as u32)?; let n = if op & 1 == 0 { self.f8()? as u32 } else { self.r[CX] as u32 & 255 }; let a = self.rme(os)?; let b = self.g(self.rg, os); if self.mem { self.wcheck(os)?; } let r = self.shd(op < 0xA8, a, b, n, os); self.wme(os, r)?; }
            0xAE => { self.modrm(0)?; let k = self.md >> 3 & 7; if !self.mem { if k >= 5 { return Ok(None); } return Err(UD); } match k { 0 => self.fxsave()?, 1 => self.fxrstor()?, 2 => { let v = self.rme(4)?; self.fpu.mxcsr = v as u32; } 3 => { let v = self.fpu.mxcsr as u64; self.wme(4, v)?; } 7 => {} _ => return Err(UD) } }
            0xAF => { self.modrm(0)?; let b = self.rme(os)?; let g = self.rg; let a = self.g(g, os); let r = self.imul2(a, b, os); self.s(g, os, r); }
            0xB0 | 0xB1 => { self.modrm(0)?; let a = self.rme(bsz)?; if self.mem { self.wcheck(bsz)?; } let c = self.r[AX] & mask(bsz); let n = self.g(self.rg, bsz); self.alu(7, c, a, bsz); if a == c { self.wme(bsz, n)?; } else if bsz == 1 { self.r[AX] = self.r[AX] & !255 | a; } else { self.s(AX, bsz, a); } }
            0xB2 | 0xB4 | 0xB5 => { self.modrm(0)?; if !self.mem { return Err(UD); } let v = self.rme(os)?; let g = self.rg; self.mo = self.mo.wrapping_add(os as u64) & mask(self.az); let s = self.rme(2)? as u16; self.load_seg(match op { 0xB2 => SS, 0xB4 => FS, _ => GS }, s)?; self.s(g, os, v); }
            0xB6 | 0xB7 | 0xBE | 0xBF => { self.modrm(0)?; let z = 1 + (op & 1) as u32; let v = self.rme(z)?; let g = self.rg; self.s(g, os, if op >= 0xBE { sx(v, z) as u64 } else { v }); }
            0xB8 if self.rep == 0xF3 => { self.modrm(0)?; let v = self.rme(os)?; let g = self.rg; self.s(g, os, v.count_ones() as u64); self.logic(); self.szp(v, os); self.pb = 1; self.sr = 1; }
            0xBC | 0xBD => { self.modrm(0)?; let v = self.rme(os)?; let g = self.rg; self.logic(); self.szp(v, os); if v != 0 { self.s(g, os, if op == 0xBC { v.trailing_zeros() } else { 63 - v.leading_zeros() } as u64); } }
            0xC0 | 0xC1 => { self.modrm(0)?; let a = self.rme(bsz)?; let g = self.rg; let b = self.g(g, bsz); if self.mem { self.wcheck(bsz)?; } let r = self.alu(0, a, b, bsz); if self.mem { self.wme(bsz, r)?; self.s(g, bsz, a); } else { self.s(g, bsz, a); self.wme(bsz, r)?; } }
            0xC3 => { self.modrm(0)?; if !self.mem { return Err(UD); } let v = self.g(self.rg, os); self.wme(os, v)?; }
            0xC7 => { self.modrm(0)?; if !self.mem || self.md >> 3 & 7 != 1 || os == 8 { return Err(UD); } let a = self.rme(8)?; let c = self.r[AX] & 0xFFFF_FFFF | self.r[DX] << 32; if a == c { let n = self.r[BX] & 0xFFFF_FFFF | self.r[CX] << 32; self.wme(8, n)?; } else { self.wme(8, a)?; self.r[AX] = a & 0xFFFF_FFFF; self.r[DX] = a >> 32; } let z = a == c; let f = self.flags() & !64 | (z as u64) << 6; self.set_arith(f); }
            0xC8..=0xCF => { let i = (op & 7) as usize | (self.rex as usize & 1) << 3; let v = if os == 8 { self.r[i].swap_bytes() } else { (self.r[i] as u32).swap_bytes() as u64 }; self.s(i, os.max(4), v); }
            _ => return Err(UD),
        }
        Ok(None)
    }
    fn lin_ip(&self) -> u64 { self.seg[CS].base.wrapping_add(self.ip) }
    fn flat(&mut self, sel: u16, cpl: u8) { let b = Seg { sel, base: 0, limit: !0, acc: 0x9B | cpl << 5, r: true, w: false, big: false, down: false, null: false, long: true, special: false }; self.seg[CS] = b; self.seg[SS] = Seg { sel: sel + 8, acc: 0x93 | cpl << 5, w: true, big: true, long: false, ..b }; self.cpl = cpl; self.mode(); }
}
