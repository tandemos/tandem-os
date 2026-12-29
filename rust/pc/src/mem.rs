//! Memory as the processor sees it: segments, pages, and the PC's address map.
use crate::cpu::{Cpu, Exc, Res, CR0_PG, CR0_WP, CR4_PAE, CR4_PSE, EFER_LMA, EFER_NXE};

/// Everything that is not plain memory: ports, the screen, interrupt chips.
pub trait Bus {
    fn inp(&mut self, port: u16, sz: u32) -> u32;
    fn out(&mut self, port: u16, sz: u32, v: u32);
    fn mmio_r(&mut self, a: u64, sz: u32) -> u64;
    fn mmio_w(&mut self, a: u64, sz: u32, v: u64);
    /// Is this address a device rather than memory? Only asked for the screen window and above the end of memory.
    fn is_mmio(&self, a: u64) -> bool;
}

pub const TLBN: usize = 1024;
#[derive(Clone, Copy)]
pub struct Tlb { pub r: u64, pub w: u64, pub x: u64, pub pa: u64 }
pub const NOTLB: Tlb = Tlb { r: !0, w: !0, x: !0, pa: 0 };

/// What an access is for.
#[derive(Clone, Copy, PartialEq)]
pub enum Acc { R, W, X }

impl<B: Bus> Cpu<'_, B> {
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    fn plain(&self, a: u64, sz: u32) -> bool { a + (sz as u64) <= self.ram.len() as u64 && !(0xA0000..0xC0000).contains(&a) }

    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn pr(&mut self, a: u64, sz: u32) -> u64 {
        if self.plain(a, sz) {
            let i = a as usize; let m = &self.ram;
            match sz {
                1 => m[i] as u64,
                2 => u16::from_le_bytes([m[i], m[i + 1]]) as u64,
                4 => u32::from_le_bytes(m[i..i + 4].try_into().unwrap()) as u64,
                _ => u64::from_le_bytes(m[i..i + 8].try_into().unwrap()),
            }
        } else if self.bus.is_mmio(a) { self.bus.mmio_r(a, sz) } else if a < 0x10_0000 && a + 8 <= self.ram.len() as u64 { let mut v = 0; for k in 0..sz as u64 { v |= (self.ram[(a + k) as usize] as u64) << (8 * k); } v } else { !0 >> (64 - 8 * sz) }
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn pw(&mut self, a: u64, sz: u32, v: u64) {
        if self.plain(a, sz) {
            let i = a as usize; let m = &mut self.ram;
            match sz {
                1 => m[i] = v as u8,
                2 => m[i..i + 2].copy_from_slice(&(v as u16).to_le_bytes()),
                4 => m[i..i + 4].copy_from_slice(&(v as u32).to_le_bytes()),
                _ => m[i..i + 8].copy_from_slice(&v.to_le_bytes()),
            }
        } else if self.bus.is_mmio(a) { self.bus.mmio_w(a, sz, v) } else if a < 0x10_0000 && a + 8 <= self.ram.len() as u64 { for k in 0..sz as u64 { self.ram[(a + k) as usize] = (v >> (8 * k)) as u8; } }
    }

    pub fn flush_tlb(&mut self) { self.tlb.fill(NOTLB); self.fpage = !0; }
    pub fn flush_page(&mut self, la: u64) { self.tlb[(la >> 12) as usize & (TLBN - 1)] = NOTLB; self.fpage = !0; }

    #[cold]
    fn pf(&mut self, la: u64, present: bool, acc: Acc, user: bool) -> Exc {
        self.cr2 = la;
        Exc::code(14, present as u32 | ((acc == Acc::W) as u32) << 1 | (user as u32) << 2 | ((acc == Acc::X && self.efer & EFER_NXE != 0) as u32) << 4)
    }

    /// Linear to physical address.
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn tr(&mut self, la: u64, acc: Acc, user: bool) -> Res<u64> {
        if self.cr0 & CR0_PG == 0 { return Ok(la & 0xFFFF_FFFF); }
        let t = &self.tlb[(la >> 12) as usize & (TLBN - 1)];
        let key = la >> 12 << 1 | user as u64;
        let hit = match acc { Acc::R => t.r, Acc::W => t.w, Acc::X => t.x };
        if hit == key { return Ok(t.pa | (la & 4095)); }
        self.walk(la, acc, user)
    }

    #[cold]
    #[inline(never)]
    fn walk(&mut self, la: u64, acc: Acc, user: bool) -> Res<u64> {
        let wide = self.cr4 & CR4_PAE != 0;
        let long = self.efer & EFER_LMA != 0;
        let (mut table, levels, bits, esz) = if long { (self.cr3 & 0x000F_FFFF_FFFF_F000, 4, 9, 8u32) } else if wide { (self.cr3 & 0xFFFF_FFE0, 3, 9, 8) } else { (self.cr3 & 0xFFFF_F000, 2, 10, 4) };
        let (mut us, mut rw, mut nx) = (true, true, false);
        let mut lv = levels;
        loop {
            lv -= 1;
            let shift = 12 + lv * bits;
            let idx = la >> shift & if !long && wide && lv == 2 { 3 } else { (1 << bits) - 1 };
            let at = table + idx * esz as u64;
            let e = self.pr(at, esz);
            if e & 1 == 0 { return Err(self.pf(la, false, acc, user)); }
            let pdpte = !long && wide && lv == 2;                  // these four have no rights in them
            if !pdpte { us &= e & 4 != 0; rw &= e & 2 != 0; nx |= wide && e >> 63 != 0 && self.efer & EFER_NXE != 0; }
            let big = lv > 0 && !pdpte && e & 0x80 != 0 && (wide || self.cr4 & CR4_PSE != 0) && lv < 3;
            if lv > 0 && !big {
                if !pdpte && e & 0x20 == 0 { self.pw(at, esz, e | 0x20); }
                table = e & if wide { 0x000F_FFFF_FFFF_F000 } else { 0xFFFF_F000 };
                continue;
            }
            let wok = rw || (!user && self.cr0 & CR0_WP == 0);
            if (user && !us) || (acc == Acc::W && !wok) || (acc == Acc::X && nx) { return Err(self.pf(la, true, acc, user)); }
            let dirty = acc == Acc::W || e & 0x40 != 0;
            let n = e | 0x20 | if acc == Acc::W { 0x40 } else { 0 };
            if n != e { self.pw(at, esz, n); }
            let mask = (1u64 << shift) - 1;
            let base = e & if wide { 0x000F_FFFF_FFFF_F000 } else { 0xFFFF_F000 } & !mask;
            let pa = base | (la & mask & !4095);
            let key = la >> 12 << 1 | user as u64;
            let t = &mut self.tlb[(la >> 12) as usize & (TLBN - 1)];
            *t = Tlb { r: key, w: if wok && dirty { key } else { !0 }, x: if nx { !0 } else { key }, pa };
            return Ok(pa | (la & 4095));
        }
    }

    /// Read linear memory. `sys` is for tables the processor reads by itself.
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn lr(&mut self, la: u64, sz: u32, sys: bool) -> Res<u64> {
        let user = !sys && self.cpl == 3;
        if self.cr0 & CR0_PG == 0 || (la & 4095) + sz as u64 <= 4096 { let p = self.tr(la, Acc::R, user)?; return Ok(self.pr(p, sz)); }
        let mut v = 0;
        for k in 0..sz as u64 { let p = self.tr(self.wrap(la.wrapping_add(k)), Acc::R, user)?; v |= self.pr(p, 1) << (8 * k); }
        Ok(v)
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn lw(&mut self, la: u64, sz: u32, v: u64, sys: bool) -> Res<()> {
        let user = !sys && self.cpl == 3;
        if self.cr0 & CR0_PG == 0 || (la & 4095) + sz as u64 <= 4096 { let p = self.tr(la, Acc::W, user)?; self.pw(p, sz, v); return Ok(()); }
        // both pages have to be writable before anything is written
        let last = self.wrap(la.wrapping_add(sz as u64 - 1)); self.tr(la, Acc::W, user)?; self.tr(last, Acc::W, user)?;
        for k in 0..sz as u64 { let p = self.tr(self.wrap(la.wrapping_add(k)), Acc::W, user)?; self.pw(p, 1, v >> (8 * k)); }
        Ok(())
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    fn wrap(&self, la: u64) -> u64 { if self.efer & EFER_LMA != 0 { la } else { la & 0xFFFF_FFFF } }

    /// Segment and offset to a linear address, with the checks the mode asks for.
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn lin(&mut self, seg: usize, off: u64, sz: u32, wr: bool) -> Res<u64> {
        let s = &self.seg[seg];
        if self.mode64 {
            let a = if seg >= 4 { off.wrapping_add(s.base) } else { off };
            if ((a as i64) << 16 >> 16) as u64 != a { return Err(Exc::code(if seg == 2 { 12 } else { 13 }, 0)); }
            return Ok(a);
        }
        let end = off + sz as u64 - 1;
        if end > s.limit as u64 || s.special {
            let bad = if s.null { true } else if s.down { off <= s.limit as u64 || end > if s.big { 0xFFFF_FFFF } else { 0xFFFF } } else { end > s.limit as u64 };
            if bad { return Err(Exc::code(if seg == 2 { 12 } else { 13 }, 0)); }
        }
        if (if wr { !s.w } else { !s.r }) && self.pe() { return Err(Exc::code(13, 0)); }
        Ok((s.base + off) & 0xFFFF_FFFF)
    }
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn rd(&mut self, seg: usize, off: u64, sz: u32) -> Res<u64> { let a = self.lin(seg, off, sz, false)?; self.lr(a, sz, false) }
    #[cfg_attr(not(target_arch = "x86"), inline(always))]
    pub fn wr(&mut self, seg: usize, off: u64, sz: u32, v: u64) -> Res<()> { let a = self.lin(seg, off, sz, true)?; self.lw(a, sz, v, false) }
}
