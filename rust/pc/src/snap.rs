//! Freeze the whole computer, and wake it up again later, maybe on another kind of machine: every field is written by itself, in one fixed order.
use crate::bios::Pc;
use crate::cpu::Seg;
use crate::fpu::Num;

/// Goes over the fields in both directions: writing them out, or reading them back.
pub struct Io<'b> { pub b: &'b mut [u8], pub at: usize, pub save: bool }
impl Io<'_> {
    pub fn bytes(&mut self, v: &mut [u8]) { let e = self.at + v.len(); if e > self.b.len() { self.at = usize::MAX / 2; return; } if self.save { self.b[self.at..e].copy_from_slice(v); } else { v.copy_from_slice(&self.b[self.at..e]); } self.at = e; }
    pub fn ok(&self) -> bool { self.at <= self.b.len() }
}
pub trait Keep { fn io(&mut self, s: &mut Io); }
macro_rules! nums { ($($t:ty),*) => { $(impl Keep for $t { fn io(&mut self, s: &mut Io) { let mut b = self.to_le_bytes(); s.bytes(&mut b); *self = <$t>::from_le_bytes(b); } })* } }
nums!(u8, u16, u32, u64, i32, i64, f64);
impl Keep for bool { fn io(&mut self, s: &mut Io) { let mut b = *self as u8; b.io(s); *self = b != 0; } }
impl Keep for usize { fn io(&mut self, s: &mut Io) { let mut b = *self as u64; b.io(s); *self = b as usize; } }
impl<T: Keep, const N: usize> Keep for [T; N] { fn io(&mut self, s: &mut Io) { for x in self.iter_mut() { x.io(s); } } }
impl<T: Keep + Default> Keep for Option<T> { fn io(&mut self, s: &mut Io) { let mut b = self.is_some(); b.io(s); let mut v = self.take().unwrap_or_default(); v.io(s); if b { *self = Some(v); } } }
impl<A: Keep, B: Keep> Keep for (A, B) { fn io(&mut self, s: &mut Io) { self.0.io(s); self.1.io(s); } }
#[macro_export] macro_rules! keep { ($s:expr, $($f:expr),* $(,)?) => { $($crate::snap::Keep::io(&mut $f, $s);)* } }
impl Keep for Num { fn io(&mut self, s: &mut Io) { keep!(s, self.f, self.i); } }
impl Keep for Seg { fn io(&mut self, s: &mut Io) { keep!(s, self.sel, self.base, self.limit, self.acc, self.r, self.w, self.big, self.down, self.null, self.long, self.special); } }

pub const MAGIC: u32 = 0x3150_4354;                               // "TCP1"
impl Pc<'_> {
    /// Everything but the memory and the disks. Returns how many bytes, or 0 when it doesn't fit or isn't ours.
    pub fn freeze(&mut self, b: &mut [u8], save: bool) -> usize {
        let mut io = Io { b, at: 0, save }; let s = &mut io; let mut m = MAGIC; let mut n = self.c.ram.len() as u64; keep!(s, m, n); if m != MAGIC || n != self.c.ram.len() as u64 { return 0; }
        let c = &mut self.c;
        keep!(s, c.r, c.ip, c.seg, c.cpl, c.cf, c.of, c.af, c.zr, c.sr, c.pb, c.fl, c.cr0, c.cr2, c.cr3, c.cr4, c.cr8, c.efer, c.dr, c.tss32, c.star, c.lstar, c.fmask, c.kgs, c.apicbase, c.tsc, c.pat, c.sysenter, c.halted, c.hle);
        for t in [&mut c.gdt, &mut c.idt, &mut c.ldt, &mut c.tr_] { keep!(s, t.base, t.limit, t.sel); }
        let f = &mut c.fpu; keep!(s, f.st, f.top, f.used, f.cw, f.sw, f.mxcsr, f.xmm);
        c.bus.keep(s); keep!(s, self.vns, self.runs, self.drive, self.cdboot, self.wait); self.c.flush_tlb(); self.c.mode();
        if s.ok() { s.at } else { 0 }
    }
}
