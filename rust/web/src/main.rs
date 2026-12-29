//! The engine as a program that stays in memory: Tandem starts it once, it fills in one address, and from then on Tandem calls that.
#![feature(uefi_std)]
mod engine;
use core::{alloc::{GlobalAlloc, Layout}, arch::global_asm, ffi::c_void, ptr::null_mut, sync::atomic::{AtomicPtr, AtomicUsize, Ordering::Relaxed}};
use engine::*;

/// what goes in and out; the same as in kernel/web.c
#[repr(C)] pub struct Args { op: u32, w: u32, h: u32, id: u32, x: f32, y: f32, page: *mut Page, p: *mut u8, n: usize, q: *const u8, m: usize, ret: i64 }
#[repr(C)] struct Api { magic: u32, version: u32, call: extern "C" fn(*mut Args) -> i32, used: extern "C" fn() -> usize }

/* ---- memory: pieces of a few sizes, cut from blocks of 1 MB; big ones straight from the firmware */
struct Mem; #[global_allocator] static MEM: Mem = Mem; static mut FREE: [*mut u8; 64] = [null_mut(); 64]; static mut AT: usize = 0; static mut END: usize = 0; static USED: AtomicUsize = AtomicUsize::new(0);
unsafe fn pages(n: usize) -> *mut u8 { unsafe { let Some(b) = std::os::uefi::env::boot_services() else { return null_mut() }; let f: extern "efiapi" fn(u32, u32, usize, *mut u64) -> usize = core::mem::transmute(*(b.as_ptr() as *const usize).add(5)); let mut a = 0u64; if f(0, 4, n, &mut a) != 0 { return null_mut(); } USED.fetch_add(n * 4096, Relaxed); a as *mut u8 } }
unsafe fn unpages(p: *mut u8, n: usize) { unsafe { if let Some(b) = std::os::uefi::env::boot_services() { let f: extern "efiapi" fn(u64, usize) -> usize = core::mem::transmute(*(b.as_ptr() as *const usize).add(6)); f(p as u64, n); USED.fetch_sub(n * 4096, Relaxed); } } }
fn class(l: &Layout) -> Option<(usize, usize)> { let n = l.size().max(l.align()).max(16); if n > 32768 || l.align() > 4096 { return None; } let p = n.next_power_of_two(); let k = p.trailing_zeros() as usize; if l.align() <= 16 && n <= p / 4 * 3 && p >= 64 { Some((k * 2, p / 4 * 3)) } else { Some((k * 2 + 1, p)) } }
unsafe impl GlobalAlloc for Mem {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 { unsafe {
        let Some((c, n)) = class(&l) else { return pages(l.size().div_ceil(4096)) };
        let f = FREE[c]; if !f.is_null() { FREE[c] = *(f as *mut *mut u8); return f; }
        let al = if l.align() > 16 { n } else { 16 }; let mut a = (AT + al - 1) & !(al - 1); if a + n > END { let p = pages(256); if p.is_null() { return p; } AT = p as usize; END = AT + (1 << 20); a = AT; } AT = a + n; a as *mut u8
    } }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) { unsafe { match class(&l) { None => unpages(p, l.size().div_ceil(4096)), Some((c, _)) => { *(p as *mut *mut u8) = FREE[c]; FREE[c] = p; } } } }
}

/* ---- a stack of its own (the firmware's has 128 KB, a deep page needs more), and a way out when the engine gives up on a page */
#[unsafe(no_mangle)] static mut WEB_SP: usize = 0;
#[cfg(target_arch = "aarch64")] global_asm!(r#"
.globl web_enter
web_enter:
 sub sp, sp, #176
 stp x19, x20, [sp]
 stp x21, x22, [sp, #16]
 stp x23, x24, [sp, #32]
 stp x25, x26, [sp, #48]
 stp x27, x28, [sp, #64]
 stp x29, x30, [sp, #80]
 stp d8, d9, [sp, #96]
 stp d10, d11, [sp, #112]
 stp d12, d13, [sp, #128]
 stp d14, d15, [sp, #144]
 mov x9, sp
 adrp x10, WEB_SP
 str x9, [x10, :lo12:WEB_SP]
 mov sp, x2
 mov x8, x0
 mov x0, x1
 blr x8
 mov w0, #0
 b 1f
.globl web_bail
web_bail:
 mov w0, #1
1: adrp x10, WEB_SP
 ldr x9, [x10, :lo12:WEB_SP]
 mov sp, x9
 ldp x19, x20, [sp]
 ldp x21, x22, [sp, #16]
 ldp x23, x24, [sp, #32]
 ldp x25, x26, [sp, #48]
 ldp x27, x28, [sp, #64]
 ldp x29, x30, [sp, #80]
 ldp d8, d9, [sp, #96]
 ldp d10, d11, [sp, #112]
 ldp d12, d13, [sp, #128]
 ldp d14, d15, [sp, #144]
 add sp, sp, #176
 ret
"#);
#[cfg(target_arch = "x86_64")] global_asm!(r#"
.globl web_enter
web_enter:
 push rbx
 push rbp
 push rdi
 push rsi
 push r12
 push r13
 push r14
 push r15
 sub rsp, 168
 movaps [rsp], xmm6
 movaps [rsp+16], xmm7
 movaps [rsp+32], xmm8
 movaps [rsp+48], xmm9
 movaps [rsp+64], xmm10
 movaps [rsp+80], xmm11
 movaps [rsp+96], xmm12
 movaps [rsp+112], xmm13
 movaps [rsp+128], xmm14
 movaps [rsp+144], xmm15
 mov [rip+WEB_SP], rsp
 mov rsp, r8
 sub rsp, 32
 mov rax, rcx
 mov rcx, rdx
 call rax
 xor eax, eax
 jmp 2f
.globl web_bail
web_bail:
 mov eax, 1
2: mov rsp, [rip+WEB_SP]
 movaps xmm6, [rsp]
 movaps xmm7, [rsp+16]
 movaps xmm8, [rsp+32]
 movaps xmm9, [rsp+48]
 movaps xmm10, [rsp+64]
 movaps xmm11, [rsp+80]
 movaps xmm12, [rsp+96]
 movaps xmm13, [rsp+112]
 movaps xmm14, [rsp+128]
 movaps xmm15, [rsp+144]
 add rsp, 168
 pop r15
 pop r14
 pop r13
 pop r12
 pop rsi
 pop rdi
 pop rbp
 pop rbx
 ret
"#);
unsafe extern "C" { fn web_enter(f: extern "C" fn(*mut c_void), a: *mut c_void, top: usize) -> i32; fn web_bail() -> !; }
const STACK: usize = 16 << 20; static TOP: AtomicUsize = AtomicUsize::new(0); static WHY: AtomicPtr<String> = AtomicPtr::new(null_mut());

static mut FILES: Vec<(Vec<u8>, char)> = Vec::new(); static mut FONTS: Option<Fonts> = None;
unsafe fn put(a: &mut Args, s: &str) { unsafe { if a.n == 0 { return; } let mut k = 0; for b in s.bytes() { if k + 1 >= a.n { break; } *a.p.add(k) = b; k += 1; } *a.p.add(k) = 0; a.ret = k as i64; } }
unsafe fn take<'a>(p: *const u8, n: usize) -> &'a [u8] { unsafe { if n == 0 { &[] } else { core::slice::from_raw_parts(p, n) } } }
#[allow(static_mut_refs)] extern "C" fn work(p: *mut c_void) { unsafe {
    let a = &mut *(p as *mut Args); a.ret = 0;
    match a.op {
        1 => FILES.push((take(a.p, a.n).to_vec(), char::from(a.id as u8))),
        2 => { if FONTS.is_none() { FONTS = Some(Fonts::new(core::mem::take(&mut FILES))); } let h = String::from_utf8_lossy(take(a.p, a.n)); let u = String::from_utf8_lossy(take(a.q, a.m)); a.page = Box::into_raw(Box::new(Page::new(&h, &u, a.w, a.h, FONTS.as_ref().unwrap()))); a.ret = 1; }
        3 => if let Some((id, u)) = (*a.page).wants() { a.id = id; put(a, &u); if u.len() + 1 > a.n { a.ret = 0; (*a.page).give(id, None); a.id = 0; } } else { a.id = 0; }
        4 => (*a.page).give(a.id, if a.h == 1 { Some(take(a.p, a.n)) } else { None }),
        5 => { (*a.page).layout(); a.ret = (*a.page).height() as i64; }
        6 => { let (w, h) = (a.w as usize, a.h as usize); if a.n < w * h * 4 { return; } let b = core::slice::from_raw_parts_mut(a.p, w * h * 4); (*a.page).paint(b); for c in b.chunks_exact_mut(4) { let k = 255 - c[3]; let (r, g, l) = (c[0].saturating_add(k), c[1].saturating_add(k), c[2].saturating_add(k)); c[0] = l; c[1] = g; c[2] = r; c[3] = 0; } a.ret = 1; }
        7 => { (*a.page).scroll(a.y as f64); a.ret = (*a.page).scrolled() as i64; }
        8 => { let l = (*a.page).link(a.x, a.y); put(a, l.as_deref().unwrap_or("")); }
        9 => { let t = (*a.page).title(); put(a, t.trim()); }
        10 => { (*a.page).size(a.w, a.h); (*a.page).layout(); a.ret = (*a.page).height() as i64; }
        11 => { drop(Box::from_raw(a.page)); a.page = null_mut(); }
        12 => { let w = WHY.load(Relaxed); put(a, if w.is_null() { "" } else { &*w }); }
        13 => a.ret = (*a.page).waiting() as i64,
        _ => a.ret = -1,
    }
} }
extern "C" fn call(a: *mut Args) -> i32 { unsafe { web_enter(work, a as *mut c_void, TOP.load(Relaxed)) } }      // 1: the engine gave up; that page is lost, the rest goes on
extern "C" fn used() -> usize { USED.load(Relaxed) }

fn main() { unsafe {
    let bs = std::os::uefi::env::boot_services().unwrap().as_ptr() as *const usize; let me = std::os::uefi::env::image_handle().as_ptr();
    #[repr(C)] struct Guid(u32, u16, u16, [u8; 8]); let g = Guid(0x5B1B31A1, 0x9562, 0x11d2, [0x8E, 0x3F, 0, 0xA0, 0xC9, 0x69, 0x72, 0x3B]); let hp: extern "efiapi" fn(*mut c_void, *const Guid, *mut *mut u8) -> usize = core::mem::transmute(*bs.add(19)); let mut li = null_mut();
    if hp(me, &g, &mut li) != 0 { return; } let api = *(li.add(56) as *const *mut Api); if api.is_null() || (*api).magic != 0x57454231 { return; }
    let s = pages(STACK / 4096); if s.is_null() { return; } TOP.store((s as usize + STACK) & !15, Relaxed);
    std::panic::set_hook(Box::new(|i| { let s = Box::new(format!("{i}")); WHY.store(Box::into_raw(s), Relaxed); web_bail() }));
    (*api).call = call; (*api).used = used; (*api).version = 1;
} }
