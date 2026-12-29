//! The x87 number stack. Numbers are kept as 64-bit floats, plus the whole number they came from when there was one,
//! because old programs copy 64-bit whole numbers through here and every bit has to survive.
use crate::cpu::{Cpu, Res, UD, mask, AX};
use crate::mem::Bus;
use libm as m;

#[derive(Clone, Copy, Debug)]
pub struct Num { pub f: f64, pub i: Option<i64> }
const Z: Num = Num { f: 0.0, i: None };
pub struct Fpu { pub st: [Num; 8], pub top: usize, pub used: u8, pub cw: u16, pub sw: u16, pub mxcsr: u32, pub xmm: [[u64; 2]; 16] }
impl Default for Fpu { fn default() -> Self { Self::new() } }
impl Fpu {
    pub const fn new() -> Fpu { Fpu { st: [Z; 8], top: 0, used: 0, cw: 0x37F, sw: 0, mxcsr: 0x1F80, xmm: [[0; 2]; 16] } }
    fn at(&self, i: usize) -> usize { (self.top + i) & 7 }
    fn get(&mut self, i: usize) -> Num { let k = self.at(i); if self.used >> k & 1 == 0 { self.sw |= 0x41; return Num { f: f64::NAN, i: None }; } self.st[k] }
    fn set(&mut self, i: usize, n: Num) { let k = self.at(i); self.st[k] = n; self.used |= 1 << k; }
    fn push(&mut self, n: Num) { self.top = (self.top + 7) & 7; if self.used >> self.top & 1 != 0 { self.sw |= 0x241; } self.set(0, n); }
    fn pop(&mut self) { self.used &= !(1 << self.top); self.top = (self.top + 1) & 7; }
    pub fn status(&self) -> u16 { self.sw & 0xC7FF | (self.top as u16) << 11 }
    pub fn tags(&self) -> u16 { let mut t = 0; for i in 0..8 { let v = if self.used >> i & 1 == 0 { 3 } else { let n = self.st[i]; if n.f == 0.0 { 1 } else if !n.f.is_normal() { 2 } else { 0 } }; t |= v << (2 * i); } t }
    fn cc(&mut self, c3: bool, c2: bool, c1: bool, c0: bool) { self.sw = self.sw & !0x4700 | (c3 as u16) << 14 | (c2 as u16) << 10 | (c1 as u16) << 9 | (c0 as u16) << 8; }
    fn cmp(&mut self, a: f64, b: f64) { if a.is_nan() || b.is_nan() { self.sw |= 1; self.cc(true, true, false, true); } else { self.cc(a == b, false, false, a < b); } }
    fn round(&self, v: f64) -> f64 { match self.cw >> 10 & 3 { 0 => { let r = m::rint(v); if r == 0.0 { m::copysign(0.0, v) } else { r } } 1 => m::floor(v), 2 => m::ceil(v), _ => m::trunc(v) } }
    /// What the precision setting leaves of a result.
    fn prec(&self, v: f64) -> f64 { if self.cw >> 8 & 3 == 0 { v as f32 as f64 } else { v } }
    fn to_int(&mut self, n: Num, bits: u32) -> i64 {
        if let Some(i) = n.i { let k = 64 - bits; if i << k >> k == i { return i; } }
        let v = self.round(n.f); let lim = m::ldexp(1.0, bits as i32 - 1);
        if !(v >= -lim && v < lim) { self.sw |= 1; return i64::MIN >> (64 - bits); }
        if v != n.f { self.sw |= 0x20; } v as i64
    }
}
fn n(f: f64) -> Num { Num { f, i: None } }
fn int(i: i64) -> Num { Num { f: i as f64, i: Some(i) } }

/// 80-bit numbers in memory: 64 bits of digits, then sign and exponent.
pub fn from80(man: u64, se: u16) -> Num {
    let neg = se >> 15 != 0; let e = (se & 0x7FFF) as i32; let s = |v: f64| if neg { -v } else { v };
    if e == 0x7FFF { return n(if man << 1 == 0 { s(f64::INFINITY) } else { f64::NAN }); } if man == 0 { return n(s(0.0)); }
    let sh = 16383 + 63 - e;                                                     // man * 2^-sh
    if (0..64).contains(&sh) && (sh == 0 || man << (64 - sh) == 0) { let v = man >> sh; if v < 1 << 63 || (neg && v == 1 << 63) { return int(if neg { (v as i64).wrapping_neg() } else { v as i64 }); } }
    n(s(m::ldexp(man as f64, -sh)))
}
pub fn to80(x: Num) -> (u64, u16) {
    if let Some(i) = x.i { if i == 0 { return (0, 0); } let a = i.unsigned_abs(); let z = a.leading_zeros(); return (a << z, (if i < 0 { 0x8000 } else { 0 }) | (16383 + 63 - z) as u16); }
    let b = x.f.to_bits(); let sg = (b >> 48 & 0x8000) as u16; let e = (b >> 52 & 0x7FF) as i32; let f = b & ((1 << 52) - 1);
    if e == 0x7FF { return (1 << 63 | f << 11, sg | 0x7FFF); } if e == 0 { if f == 0 { return (0, sg); } let z = f.leading_zeros(); return (f << z, sg | (16383 - 1022 - 52 + 63 - z as i32) as u16); }
    (1 << 63 | f << 11, sg | (e - 1023 + 16383) as u16)
}

impl<B: Bus> Cpu<'_, B> {
    fn mem_at(&mut self, d: u64, sz: u32) -> Res<u64> { let o = self.mo.wrapping_add(d) & mask(self.az); self.rd(self.ms, o, sz) }
    fn put_at(&mut self, d: u64, sz: u32, v: u64) -> Res<()> { let o = self.mo.wrapping_add(d) & mask(self.az); self.wr(self.ms, o, sz, v) }
    fn arith(&mut self, k: u8, a: Num, b: Num) -> Num {
        if let (Some(x), Some(y)) = (a.i, b.i) { let r = match k { 0 => x.checked_add(y), 1 => x.checked_mul(y), 4 => x.checked_sub(y), 5 => y.checked_sub(x), _ => None }; if let Some(r) = r { if r != 0 { return int(r); } } }
        let (a, b) = (a.f, b.f); let (q, d) = if k == 7 { (b, a) } else { (a, b) }; if k >= 6 && d == 0.0 && q != 0.0 && q.is_finite() { self.fpu.sw |= 4; }
        let v = match k { 0 => a + b, 1 => a * b, 4 => a - b, 5 => b - a, _ => q / d }; n(self.fpu.prec(v))
    }
    fn env_out(&mut self, w: u64) -> Res<()> { let e = [self.fpu.cw, self.fpu.status(), self.fpu.tags(), 0, 0, 0, 0]; for (i, v) in e.iter().enumerate() { let x = if w == 4 && i < 3 { 0xFFFF_0000 } else { 0 } | *v as u64; self.put_at(i as u64 * w, w as u32, x)?; } Ok(()) }
    fn env_in(&mut self, w: u64) -> Res<()> { let c = self.mem_at(0, 2)? as u16; let s = self.mem_at(w, 2)? as u16; let t = self.mem_at(2 * w, 2)? as u16; let f = &mut self.fpu; f.cw = c; f.sw = s; f.top = (s >> 11 & 7) as usize; f.used = 0; for i in 0..8 { if t >> (2 * i) & 3 != 3 { f.used |= 1 << i; } } Ok(()) }
    pub fn fxsave(&mut self) -> Res<()> {
        let h = [self.fpu.cw as u64 | (self.fpu.status() as u64) << 16 | (self.fpu.used as u64) << 32, 0, 0, self.fpu.mxcsr as u64 | 0xFFFF << 32]; for (i, v) in h.iter().enumerate() { self.put_at(8 * i as u64, 8, *v)?; }
        for i in 0..8 { let k = self.fpu.at(i); let (a, b) = to80(self.fpu.st[k]); self.put_at(32 + 16 * i as u64, 8, a)?; self.put_at(40 + 16 * i as u64, 8, b as u64)?; }
        for i in 0..if self.mode64 { 16 } else { 8 } { let x = self.fpu.xmm[i]; self.put_at(160 + 16 * i as u64, 8, x[0])?; self.put_at(168 + 16 * i as u64, 8, x[1])?; } Ok(())
    }
    pub fn fxrstor(&mut self) -> Res<()> {
        let h = self.mem_at(0, 8)?; let mx = self.mem_at(24, 4)? as u32; let f = &mut self.fpu; f.cw = h as u16; f.sw = (h >> 16) as u16; f.top = (f.sw >> 11 & 7) as usize; f.used = (h >> 32) as u8; f.mxcsr = mx;
        for i in 0..8 { let a = self.mem_at(32 + 16 * i as u64, 8)?; let b = self.mem_at(40 + 16 * i as u64, 2)? as u16; let k = self.fpu.at(i); self.fpu.st[k] = from80(a, b); }
        for i in 0..if self.mode64 { 16 } else { 8 } { self.fpu.xmm[i] = [self.mem_at(160 + 16 * i as u64, 8)?, self.mem_at(168 + 16 * i as u64, 8)?]; } Ok(())
    }
    /// D8 to DF: everything for the number stack.
    pub fn esc(&mut self, op: u8) -> Res<()> {
        let k = self.md >> 3 & 7; let i = (self.md & 7) as usize;
        if self.mem {
            match (op, k) {
                (0xD8 | 0xDA | 0xDC | 0xDE, _) => { let b = match op { 0xD8 => n(f32::from_bits(self.rme(4)? as u32) as f64), 0xDA => int(self.rme(4)? as i32 as i64), 0xDC => n(f64::from_bits(self.rme(8)?)), _ => int(self.rme(2)? as i16 as i64) }; let a = self.fpu.get(0); if k == 2 || k == 3 { self.fpu.cmp(a.f, b.f); if k == 3 { self.fpu.pop(); } } else { let r = self.arith(k, a, b); self.fpu.set(0, r); } }
                (0xD9, 0) => { let v = f32::from_bits(self.rme(4)? as u32) as f64; self.fpu.push(n(v)); }
                (0xDD, 0) => { let v = f64::from_bits(self.rme(8)?); self.fpu.push(n(v)); }
                (0xDB, 0) => { let v = self.rme(4)? as i32 as i64; self.fpu.push(int(v)); }
                (0xDF, 0) => { let v = self.rme(2)? as i16 as i64; self.fpu.push(int(v)); }
                (0xDF, 5) => { let v = self.rme(8)? as i64; self.fpu.push(int(v)); }
                (0xD9, 2 | 3) => { let v = self.fpu.get(0).f as f32; self.wme(4, v.to_bits() as u64)?; if k == 3 { self.fpu.pop(); } }
                (0xDD, 2 | 3) => { let v = self.fpu.get(0).f; self.wme(8, v.to_bits())?; if k == 3 { self.fpu.pop(); } }
                (0xDB | 0xDF | 0xDD, 1) | (0xDB | 0xDF, 2 | 3) | (0xDF, 7) => {
                    let mut a = self.fpu.get(0); let (sz, b) = match (op, k) { (0xDB, _) => (4, 32), (0xDF, 7) | (0xDD, 1) => (8, 64), _ => (2, 16) };
                    if k == 1 && a.i.is_none() { a.f = m::trunc(a.f); } let v = self.fpu.to_int(a, b); self.wme(sz, v as u64)?; if k != 2 { self.fpu.pop(); }
                }
                (0xDB, 5) => { let a = self.mem_at(0, 8)?; let b = self.mem_at(8, 2)? as u16; self.fpu.push(from80(a, b)); }
                (0xDB, 7) => { let (a, b) = to80(self.fpu.get(0)); self.put_at(8, 2, b as u64)?; self.put_at(0, 8, a)?; self.fpu.pop(); }
                (0xDF, 4) => { let mut v = 0i64; for j in (0..9).rev() { let b = self.mem_at(j, 1)? as i64; v = v * 100 + (b >> 4) * 10 + (b & 15); } if self.mem_at(9, 1)? & 128 != 0 { v = -v; } self.fpu.push(int(v)); }
                (0xDF, 6) => { let a = self.fpu.get(0); let v = self.fpu.to_int(a, 64); let mut u = v.unsigned_abs(); for j in 0..9 { let d = u % 100; u /= 100; self.put_at(j, 1, d / 10 << 4 | d % 10)?; } self.put_at(9, 1, if v < 0 { 128 } else { 0 })?; self.fpu.pop(); }
                (0xD9, 5) => { self.fpu.cw = self.rme(2)? as u16; } (0xD9, 7) => { let v = self.fpu.cw as u64; self.wme(2, v)?; } (0xDD, 7) => { let v = self.fpu.status() as u64; self.wme(2, v)?; }
                (0xD9, 4) => { let w = self.os.min(4) as u64; self.env_in(w)?; } (0xD9, 6) => { let w = self.os.min(4) as u64; self.env_out(w)?; }
                (0xDD, 6) => { let w = self.os.min(4) as u64; self.env_out(w)?; for j in 0..8 { let q = self.fpu.at(j); let (a, b) = to80(self.fpu.st[q]); self.put_at(7 * w + 10 * j as u64, 8, a)?; self.put_at(7 * w + 10 * j as u64 + 8, 2, b as u64)?; } self.fninit(); }
                (0xDD, 4) => { let w = self.os.min(4) as u64; self.env_in(w)?; for j in 0..8 { let a = self.mem_at(7 * w + 10 * j as u64, 8)?; let b = self.mem_at(7 * w + 10 * j as u64 + 8, 2)? as u16; let q = self.fpu.at(j); self.fpu.st[q] = from80(a, b); } }
                _ => return Err(UD),
            }
            return Ok(());
        }
        match (op, k) {
            (0xD8, 2 | 3) | (0xDC, 2 | 3) => { let (a, b) = (self.fpu.get(0).f, self.fpu.get(i).f); self.fpu.cmp(a, b); if k == 3 { self.fpu.pop(); } }
            (0xD8, _) => { let (a, b) = (self.fpu.get(0), self.fpu.get(i)); let r = self.arith(k, a, b); self.fpu.set(0, r); }
            (0xDE, 3) => { if i != 1 { return Err(UD); } let (a, b) = (self.fpu.get(0).f, self.fpu.get(1).f); self.fpu.cmp(a, b); self.fpu.pop(); self.fpu.pop(); }
            (0xDC | 0xDE, 0 | 1 | 4..=7) => { let (a, b) = (self.fpu.get(i), self.fpu.get(0)); let k = if k >= 4 { k ^ 1 } else { k }; let r = self.arith(k, a, b); self.fpu.set(i, r); if op == 0xDE { self.fpu.pop(); } }
            (0xD9, 0) => { let v = self.fpu.get(i); self.fpu.push(v); } (0xD9, 1) => { let (a, b) = (self.fpu.get(0), self.fpu.get(i)); self.fpu.set(0, b); self.fpu.set(i, a); } (0xD9, 2) => {}
            (0xDD, 0) => { let q = self.fpu.at(i); self.fpu.used &= !(1 << q); } (0xDF, 0) => { let q = self.fpu.at(i); self.fpu.used &= !(1 << q); self.fpu.pop(); }
            (0xDD, 2 | 3) => { let v = self.fpu.get(0); self.fpu.set(i, v); if k == 3 { self.fpu.pop(); } }
            (0xDD, 4 | 5) => { let (a, b) = (self.fpu.get(0).f, self.fpu.get(i).f); self.fpu.cmp(a, b); if k == 5 { self.fpu.pop(); } }
            (0xDA, 5) if i == 1 => { let (a, b) = (self.fpu.get(0).f, self.fpu.get(1).f); self.fpu.cmp(a, b); self.fpu.pop(); self.fpu.pop(); }
            (0xDA | 0xDB, 0..=3) => { let c = match k { 0 => self.cf, 1 => self.zr == 0, 2 => self.cf || self.zr == 0, _ => self.pb.count_ones() & 1 == 0 }; if c == (op == 0xDA) { let v = self.fpu.get(i); self.fpu.set(0, v); } }
            (0xDB | 0xDF, 5 | 6) => { let (a, b) = (self.fpu.get(0).f, self.fpu.get(i).f); let nan = a.is_nan() || b.is_nan(); self.set_arith(if nan { 0x45 } else if a == b { 0x40 } else { (a < b) as u64 }); if op == 0xDF { self.fpu.pop(); } }
            (0xDB, 4) => match i { 2 => self.fpu.sw &= 0x7F00, 3 => self.fninit(), _ => {} },
            (0xDF, 4) if i == 0 => { let v = self.fpu.status() as u64; self.s(AX, 2, v); }
            (0xD9, 4..=7) => self.d9(self.md)?,
            _ => return Err(UD),
        }
        Ok(())
    }
    fn fninit(&mut self) { let f = &mut self.fpu; f.cw = 0x37F; f.sw = 0; f.used = 0; f.top = 0; }
    fn d9(&mut self, b: u8) -> Res<()> {
        use core::f64::consts as c; let a = if matches!(b, 0xE8..=0xEE | 0xF6 | 0xF7) { Z } else { self.fpu.get(0) }; let x = a.f; let f = &mut self.fpu;
        match b {
            0xE0 => f.set(0, Num { f: -x, i: a.i.and_then(|v| if v == 0 { None } else { v.checked_neg() }) }), 0xE1 => f.set(0, Num { f: x.abs(), i: a.i.and_then(|v| v.checked_abs()) }), 0xE4 => f.cmp(x, 0.0),
            0xE5 => { let e = f.used >> f.top & 1 == 0; f.sw &= !0x41; let s = x.is_sign_negative(); let (c3, c2, c0) = if e { (true, false, true) } else if x.is_nan() { (false, false, true) } else if x.is_infinite() { (false, true, true) } else if x == 0.0 { (true, false, false) } else { (false, true, false) }; f.cc(c3, c2, s && !e, c0); }
            0xE8 => f.push(int(1)), 0xE9 => f.push(n(c::LOG2_10)), 0xEA => f.push(n(c::LOG2_E)), 0xEB => f.push(n(c::PI)), 0xEC => f.push(n(c::LOG10_2)), 0xED => f.push(n(c::LN_2)), 0xEE => f.push(n(0.0)),
            0xF0 => f.set(0, n(m::expm1(x * c::LN_2))), 0xF1 => { let y = f.get(1).f; f.set(1, n(y * m::log2(x))); f.pop(); } 0xF9 => { let y = f.get(1).f; f.set(1, n(y * m::log1p(x) * c::LOG2_E)); f.pop(); }
            0xF2 => { f.set(0, n(m::tan(x))); f.push(int(1)); f.sw &= !0x400; } 0xF3 => { let y = f.get(1).f; f.set(1, n(m::atan2(y, x))); f.pop(); }
            0xF4 => { if x == 0.0 || !x.is_finite() { f.set(0, n(if x == 0.0 { f64::NEG_INFINITY } else { f64::INFINITY })); f.push(a); } else { let e = m::ilogb(x); f.set(0, int(e as i64)); f.push(n(m::scalbn(x, -e))); } }
            0xF5 | 0xF8 => { let y = f.get(1).f; let q = if b == 0xF8 { m::trunc(x / y) } else { m::rint(x / y) }; let r = if b == 0xF8 { m::fmod(x, y) } else { m::remainder(x, y) }; f.set(0, n(r)); let q = m::fmod(m::fabs(q), 8.0) as u32; f.cc(q & 2 != 0, false, q & 1 != 0, q & 4 != 0); }
            0xF6 => f.top = (f.top + 7) & 7, 0xF7 => f.top = (f.top + 1) & 7, 0xFA => f.set(0, n(f.prec(m::sqrt(x)))), 0xFB => { f.set(0, n(m::sin(x))); f.push(n(m::cos(x))); f.sw &= !0x400; }
            0xFC => { let r = f.round(x); f.set(0, Num { f: r, i: a.i }); } 0xFD => { let y = m::trunc(f.get(1).f).clamp(-40000.0, 40000.0) as i32; f.set(0, n(m::ldexp(x, y))); } 0xFE => { f.set(0, n(m::sin(x))); f.sw &= !0x400; } 0xFF => { f.set(0, n(m::cos(x))); f.sw &= !0x400; }
            _ => return Err(UD),
        }
        Ok(())
    }
}
