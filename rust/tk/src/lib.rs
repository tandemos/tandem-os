//! What Tandem's C code can call. kernel/pc.h has the other side of every function here.
#![no_std]
use core::{ffi::c_char, mem::size_of, ptr, slice};
use pc::{bios::Pc, dev::Dev, mem::{NOTLB, TLBN, Tlb}, vga::Vga};

unsafe extern "C" { fn rust_panic(msg: *const u8, n: u32) -> !; }
#[panic_handler]
fn panic(i: &core::panic::PanicInfo) -> ! { let (f, _) = i.location().map_or(("?", 0), |l| (l.file(), l.line())); unsafe { rust_panic(f.as_ptr(), f.len() as u32) } }

/// A whole PC and all it needs besides its memory. Big: it lives in memory the C side hands over.
#[repr(C, align(16))]
pub struct Box_ { pc: Option<Pc<'static>>, vga: Vga, tlb: [Tlb; TLBN], buf: [u8; 131072], font: [u8; 4096], msg: [u8; 100] }
type P = *mut Box_;
fn text(b: &mut [u8; 100], s: &str) -> *const c_char { let n = s.len().min(99); b[..n].copy_from_slice(&s.as_bytes()[..n]); b[n] = 0; b.as_ptr() as *const c_char }

#[unsafe(no_mangle)] pub extern "C" fn pc_size() -> u32 { size_of::<Box_>() as u32 }
/// Build a PC in `b` (pc_size bytes, 16-aligned). The memory, the disc and the disk stay the caller's and have to live as long as it does.
/// # Safety
/// Every pointer has to be good for its length.
#[unsafe(no_mangle)] pub unsafe extern "C" fn pc_make(b: P, ram: *mut u8, ramn: u32, cd: *const u8, cdn: u32, hd: *mut u8, hdn: u32, font: *const u8) {
    unsafe {
        ptr::write_bytes(b as *mut u8, 0, size_of::<Box_>()); ptr::write(&raw mut (*b).pc, None); let b: &'static mut Box_ = &mut *b; b.tlb.fill(NOTLB); b.font.copy_from_slice(slice::from_raw_parts(font, 4096));
        let cd: &'static [u8] = if cdn > 0 { slice::from_raw_parts(cd, cdn as usize) } else { &[] }; let hd: &'static mut [u8] = if hdn > 0 { slice::from_raw_parts_mut(hd, hdn as usize) } else { &mut [] };
        let d = Dev::new(&mut b.vga, &mut b.buf, cd, hd, ramn as u64); b.pc = Some(Pc::new(slice::from_raw_parts_mut(ram, ramn as usize), &mut b.tlb, d, &b.font));
    }
}
macro_rules! pc { ($b:expr) => { match unsafe { (*$b).pc.as_mut() } { Some(p) => p, None => return Default::default() } }; }
#[unsafe(no_mangle)] pub extern "C" fn pc_clock(b: P, y: u32, mo: u32, d: u32, h: u32, mi: u32, s: u32) { let p = match unsafe { (*b).pc.as_mut() } { Some(p) => p, None => return }; p.c.bus.clock(y, mo, d, h, mi, s); let t = ((h * 3600 + mi * 60 + s) as u64 * 1_193_182 / 65536) as u32; p.w32(0x46C, t); }
/// Start from the disc or the disk. 0, or why not.
#[unsafe(no_mangle)] pub extern "C" fn pc_boot(b: P) -> *const c_char { let r = match unsafe { (*b).pc.as_mut() } { Some(p) => p.boot(), None => Err("No computer") }; match r { Ok(()) => ptr::null(), Err(e) => text(unsafe { &mut (*b).msg }, e) } }
/// Run for `ns` nanoseconds of the PC's own time, or `max` instructions. 1: still running.
#[unsafe(no_mangle)] pub extern "C" fn pc_run(b: P, ns: u64, max: u64) -> i32 { let p = pc!(b); let u = p.vns + ns; p.run(u, max, &mut |_, _| false) as i32 }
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
