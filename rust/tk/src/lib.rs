//! What Tandem's C code can call. kernel/pc.h has the other side of every function here.
#![no_std]
use core::{ffi::c_char, mem::size_of, ptr, slice};
use pc::{bios::Pc, dev::Dev, dos::{Disk, Dos, Info}, mem::{NOTLB, TLBN, Tlb}, vga::Vga};

unsafe extern "C" { fn rust_panic(msg: *const u8, n: u32) -> !; }
#[panic_handler]
fn panic(i: &core::panic::PanicInfo) -> ! { let (f, _) = i.location().map_or(("?", 0), |l| (l.file(), l.line())); unsafe { rust_panic(f.as_ptr(), f.len() as u32) } }

/// A whole PC and all it needs besides its memory. Big: it lives in memory the C side hands over.
#[repr(C, align(16))]
pub struct Box_ { pc: Option<Pc<'static>>, vga: Vga, tlb: [Tlb; TLBN], buf: [u8; 131072], font: [u8; 4096], msg: [u8; 100], dos: Option<Dos>, root: i32 }
type P = *mut Box_;
fn text(b: &mut [u8; 100], s: &str) -> *const c_char { let n = s.len().min(99); b[..n].copy_from_slice(&s.as_bytes()[..n]); b[n] = 0; b.as_ptr() as *const c_char }

#[unsafe(no_mangle)] pub extern "C" fn pc_size() -> u32 { size_of::<Box_>() as u32 }
/// Build a PC in `b` (pc_size bytes, 16-aligned). The memory, the disc and the disk stay the caller's and have to live as long as it does.
/// # Safety
/// Every pointer has to be good for its length.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_make(b: P, ram: *mut u8, ramn: u32, cd: *const u8, cdn: u32, hd: *mut u8, hdn: u32, font: *const u8) {
    unsafe {
        ptr::write_bytes(b as *mut u8, 0, size_of::<Box_>()); ptr::write(&raw mut (*b).pc, None); ptr::write(&raw mut (*b).dos, None); let b: &'static mut Box_ = &mut *b; b.tlb.fill(NOTLB); b.font.copy_from_slice(slice::from_raw_parts(font, 4096));
        let cd: &'static [u8] = if cdn > 0 { slice::from_raw_parts(cd, cdn as usize) } else { &[] }; let hd: &'static mut [u8] = if hdn > 0 { slice::from_raw_parts_mut(hd, hdn as usize) } else { &mut [] };
        let d = Dev::new(&mut b.vga, &mut b.buf, cd, hd, ramn as u64); b.pc = Some(Pc::new(slice::from_raw_parts_mut(ram, ramn as usize), &mut b.tlb, d, &b.font));
    }
}
macro_rules! pc { ($b:expr) => { match unsafe { (*$b).pc.as_mut() } { Some(p) => p, None => return Default::default() } }; }
#[unsafe(no_mangle)] pub extern "C" fn pc_clock(b: P, y: u32, mo: u32, d: u32, h: u32, mi: u32, s: u32) { let p = match unsafe { (*b).pc.as_mut() } { Some(p) => p, None => return }; p.c.bus.clock(y, mo, d, h, mi, s); let t = ((h * 3600 + mi * 60 + s) as u64 * 1_193_182 / 65536) as u32; p.w32(0x46C, t); }
/// Start from the disc or the disk. 0, or why not.
#[unsafe(no_mangle)] pub extern "C" fn pc_boot(b: P) -> *const c_char { let r = match unsafe { (*b).pc.as_mut() } { Some(p) => p.boot(), None => Err("No computer") }; match r { Ok(()) => ptr::null(), Err(e) => text(unsafe { &mut (*b).msg }, e) } }
/// Run for `ns` nanoseconds of the PC's own time, or `max` instructions. 1: still running.
#[unsafe(no_mangle)] pub extern "C" fn pc_run(b: P, ns: u64, max: u64) -> i32 { let p = pc!(b); let u = p.vns + ns; let b = unsafe { &mut *b }; let p = b.pc.as_mut().unwrap(); let mut d = Files(b.root); match b.dos.as_mut() { Some(dos) => p.run(u, max, &mut |p, v| dos.int(p, v, &mut d)) as i32, None => p.run(u, max, &mut |_, _| false) as i32 } }
#[unsafe(no_mangle)] pub extern "C" fn pc_why(b: P) -> *const c_char { let w = match unsafe { (*b).pc.as_ref() } { Some(p) => p.why.unwrap_or(""), None => "" }; text(unsafe { &mut (*b).msg }, w) }
#[unsafe(no_mangle)] pub extern "C" fn pc_time(b: P) -> u64 { pc!(b).vns }
#[unsafe(no_mangle)] pub extern "C" fn pc_count(b: P) -> u64 { pc!(b).runs }
#[unsafe(no_mangle)] pub extern "C" fn pc_key(b: P, code: u32, down: i32) { if let Some(p) = unsafe { (*b).pc.as_mut() } { p.c.bus.key(code as u16, down != 0); } }
/// Type one character; 0: try again in a moment.
#[unsafe(no_mangle)] pub extern "C" fn pc_type(b: P, ch: u32) -> i32 { pc!(b).type_char(ch as u8) as i32 }
#[unsafe(no_mangle)] pub extern "C" fn pc_mouse(b: P, dx: i32, dy: i32, wheel: i32, buttons: u32) { if let Some(p) = unsafe { (*b).pc.as_mut() } { p.c.bus.mouse(dx, dy, wheel, buttons as u8); } }
/// # Safety
/// `s` has to hold `n` bytes.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_tell(b: P, s: *const u8, n: u32) -> u32 { let p = pc!(b); p.c.bus.tell(unsafe { slice::from_raw_parts(s, n as usize) }) as u32 }
#[unsafe(no_mangle)] pub extern "C" fn pc_beeper(b: P) -> u32 { match unsafe { (*b).pc.as_mut() } { Some(p) => p.c.bus.beeper(), None => 0 } }
#[unsafe(no_mangle)] pub extern "C" fn pc_hear(b: P) -> i32 { let p = match unsafe { (*b).pc.as_mut() } { Some(p) => p, None => return -1 }; p.c.bus.hear().map_or(-1, |v| v as i32) }
/// The size of the picture: width in the low half, height above it.
#[unsafe(no_mangle)] pub extern "C" fn pc_screen(b: P) -> u32 { let (w, h) = pc!(b).c.bus.vga.size(); w as u32 | (h as u32) << 16 }
/// # Safety
/// `px` has to hold `stride` times the picture's height colours, and `stride` can't be less than its width.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_draw(b: P, px: *mut u32, stride: u32, blink: i32) { if let Some(p) = unsafe { (*b).pc.as_ref() } { let (w, h) = p.c.bus.vga.size(); if w <= stride as usize { p.c.bus.vga.draw(p.c.ram, unsafe { &(*b).font }, unsafe { slice::from_raw_parts_mut(px, stride as usize * h) }, stride as usize, blink != 0); } } }
#[unsafe(no_mangle)] pub extern "C" fn pc_dirty(b: P) -> i32 { let p = pc!(b); core::mem::take(&mut p.c.bus.hdirty) as i32 }
/// Wake up a frozen PC: "TPC1", how long the state is, the state, then the pages of memory that aren't empty, each after its number. 1: it worked.
/// # Safety
/// `f` has to hold `n` bytes. The PC's memory has to be all zero.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_wake(b: P, f: *mut u8, n: u32) -> i32 {
    let p = pc!(b); let f = unsafe { slice::from_raw_parts_mut(f, n as usize) }; if f.len() < 8 || &f[..4] != b"TPC1" { return 0; } let k = u32::from_le_bytes([f[4], f[5], f[6], f[7]]) as usize; if k > f.len() - 8 { return 0; } let (st, pages) = f[8..].split_at_mut(k);
    for g in pages.chunks_exact(4100) { let i = u32::from_le_bytes([g[0], g[1], g[2], g[3]]) as usize; match i.checked_mul(4096).and_then(|a| p.c.ram.get_mut(a..a + 4096)) { Some(d) => d.copy_from_slice(&g[4..]), None => return 0 } }
    (p.freeze(st, false) == k) as i32
}

/// How long eight instructions take in the PC's own time, in nanoseconds: 8 is a fast PC, 800 a slow one.
#[unsafe(no_mangle)] pub extern "C" fn pc_speed(b: P, v: u32) { if let Some(p) = unsafe { (*b).pc.as_mut() } { p.speed = v.max(1) as u64; } }

// ---- DOS, on Tandem's files (kernel/dos.c)
#[repr(C)] #[derive(Default)] pub struct Found { id: u32, size: u32, dir: u32, name: [u8; 16] }
unsafe extern "C" {
    fn dosf_find(root: i32, p: *const u8, n: u32, o: *mut Found) -> i32; fn dosf_list(root: i32, p: *const u8, n: u32, i: u32, o: *mut Found) -> i32;
    fn dosf_read(id: u32, at: u32, b: *mut u8, n: u32) -> u32; fn dosf_write(id: u32, at: u32, b: *const u8, n: u32) -> u32; fn dosf_cut(id: u32, n: u32) -> i32;
    fn dosf_make(root: i32, p: *const u8, n: u32, dir: i32) -> i32; fn dosf_remove(root: i32, p: *const u8, n: u32) -> i32; fn dosf_rename(root: i32, a: *const u8, an: u32, b: *const u8, bn: u32) -> i32;
}
struct Files(i32);
fn info(f: Found) -> Info { let mut i = Info { id: f.id, size: f.size, dir: f.dir != 0, date: 0x5D9D, time: 0x6000, ..Default::default() }; i.name[..12].copy_from_slice(&f.name[..12]); i }
impl Disk for Files {
    fn find(&mut self, p: &[u8]) -> Option<Info> { let mut f = Found::default(); (unsafe { dosf_find(self.0, p.as_ptr(), p.len() as u32, &mut f) } != 0).then(|| info(f)) }
    fn list(&mut self, p: &[u8], n: u32) -> Option<Info> { let mut f = Found::default(); (unsafe { dosf_list(self.0, p.as_ptr(), p.len() as u32, n, &mut f) } != 0).then(|| info(f)) }
    fn read(&mut self, id: u32, at: u32, b: &mut [u8]) -> usize { unsafe { dosf_read(id, at, b.as_mut_ptr(), b.len() as u32) as usize } }
    fn write(&mut self, id: u32, at: u32, b: &[u8]) -> usize { unsafe { dosf_write(id, at, b.as_ptr(), b.len() as u32) as usize } }
    fn cut(&mut self, id: u32, n: u32) -> bool { unsafe { dosf_cut(id, n) != 0 } }
    fn make(&mut self, p: &[u8], dir: bool) -> Option<u32> { let r = unsafe { dosf_make(self.0, p.as_ptr(), p.len() as u32, dir as i32) }; (r > 0).then_some(r as u32) }
    fn remove(&mut self, p: &[u8]) -> bool { unsafe { dosf_remove(self.0, p.as_ptr(), p.len() as u32) != 0 } }
    fn rename(&mut self, a: &[u8], b: &[u8]) -> bool { unsafe { dosf_rename(self.0, a.as_ptr(), a.len() as u32, b.as_ptr(), b.len() as u32) != 0 } }
}
/// Start a DOS program. `root` is the folder it sees as drive C, `name` its path there. 0, or why not.
/// # Safety
/// `name` and `tail` have to hold that many bytes.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_dos(b: P, root: i32, name: *const u8, nn: u32, tail: *const u8, tn: u32) -> *const c_char {
    let b = unsafe { &mut *b }; let Some(p) = b.pc.as_mut() else { return c"No computer".as_ptr() }; b.root = root; b.dos = Some(Dos::new()); let (n, t) = unsafe { (slice::from_raw_parts(name, nn as usize), slice::from_raw_parts(tail, tn as usize)) };
    match b.dos.as_mut().unwrap().start(p, &mut Files(root), n, t) { Ok(()) => ptr::null(), Err(e) => text(&mut b.msg, e) }
}
/// Where the pointer is in the program's picture, how far it moved, and which buttons are down.
#[unsafe(no_mangle)] pub extern "C" fn pc_point(b: P, x: i32, y: i32, dx: i32, dy: i32, buttons: u32) { let b = unsafe { &mut *b }; if let (Some(p), Some(d)) = (b.pc.as_mut(), b.dos.as_mut()) { let (w, h) = p.c.bus.vga.size(); d.point(p, x, y, w as i32, h as i32, buttons as u8, dx, dy); } }
/// What the program printed so far, up to 8000 letters. Taken away when it is read.
/// # Safety
/// `o` has to hold `max` bytes.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_said(b: P, o: *mut u8, max: u32) -> u32 { let p = pc!(b); let t = p.out.text(); let n = t.len().min(max as usize); unsafe { ptr::copy_nonoverlapping(t.as_ptr(), o, n); } p.out.n = 0; n as u32 }
