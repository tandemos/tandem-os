//! The software processor against a real Intel 386: github.com/SingleStepTests/80386, recorded from the chip.
//! usage: chip FOLDER [file prefix] [-v]
use pc::cpu::*;
use pc::mem::{Bus, NOTLB, TLBN};
use std::{collections::HashMap, io::Read, sync::Mutex, sync::atomic::*};

struct Dead;
impl Bus for Dead {
    fn inp(&mut self, _: u16, _: u32) -> u32 { !0 } fn out(&mut self, _: u16, _: u32, _: u32) {}
    fn mmio_r(&mut self, _: u64, _: u32) -> u64 { !0 } fn mmio_w(&mut self, _: u64, _: u32, _: u64) {} fn is_mmio(&self, _: u64) -> bool { false }
}
fn u32_(b: &[u8], o: usize) -> u32 { u32::from_le_bytes(b[o..o + 4].try_into().unwrap()) }
fn chunks(mut b: &[u8]) -> Vec<(&[u8], &[u8])> { let mut v = vec![]; while b.len() >= 8 { let n = u32_(b, 4) as usize; v.push((&b[..4], &b[8..8 + n])); b = &b[8 + n..]; } v }
fn regs(b: &[u8]) -> Vec<(usize, u32)> { let m = u32_(b, 0); let mut o = 4; (0..20).filter(|i| m >> i & 1 != 0).map(|i| { let v = u32_(b, o); o += 4; (i, v) }).collect() }
fn ram(b: &[u8]) -> Vec<(u32, u8)> { (0..u32_(b, 0) as usize).map(|i| (u32_(b, 4 + 5 * i), b[8 + 5 * i])).collect() }
const N: [&str; 20] = ["cr0", "cr3", "eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp", "cs", "ds", "es", "fs", "gs", "ss", "eip", "eflags", "dr6", "dr7"];
const GR: [usize; 8] = [AX, BX, CX, DX, SI, DI, BP, SP]; const SR: [usize; 6] = [CS, DS, ES, FS, GS, SS];
fn put<B: Bus>(c: &mut Cpu<B>, i: usize, v: u32) { match i { 2..=9 => c.r[GR[i - 2]] = v as u64, 10..=15 => c.seg[SR[i - 10]] = Seg::real(v as u16), 16 => c.ip = v as u64, 17 => { c.set_arith(v as u64); c.fl = v as u64 & 0x7700; } _ => {} } }
fn get<B: Bus>(c: &Cpu<B>, i: usize) -> u32 { match i { 2..=9 => c.r[GR[i - 2]] as u32, 10..=15 => c.seg[SR[i - 10]].sel as u32, 16 => c.ip as u32, 17 => c.flags() as u32 & 0xFFFF, _ => 0 } }

fn main() {
    let a: Vec<String> = std::env::args().collect(); let verbose = a.iter().any(|x| x == "-v"); let dir = &a[1]; let pre = a.get(2).filter(|x| *x != "-v").cloned().unwrap_or_default();
    let csv = std::fs::read_to_string(format!("{dir}/80386.csv")).unwrap(); let col = csv.lines().next().unwrap().split(',').position(|x| x == "f_umask").unwrap();
    let mut und: HashMap<String, u32> = HashMap::new(); for l in csv.lines().skip(1) { let mut f = vec![String::new()]; let mut q = false; for ch in l.chars() { match ch { '"' => q = !q, ',' if !q => f.push(String::new()), _ => f.last_mut().unwrap().push(ch) } } if let Some(m) = f.get(col).filter(|x| !x.is_empty()) { let k = if f[4].is_empty() { f[0].clone() } else { format!("{}.{}", f[0], f[4]) }; und.insert(k, u32::from_str_radix(m.trim_start_matches("0x"), 16).unwrap()); } }
    let revoked = std::fs::read_to_string(format!("{dir}/revocation_list.txt")).unwrap();
    let mut files: Vec<_> = std::fs::read_dir(format!("{dir}/v1_ex_real_mode")).unwrap().map(|f| f.unwrap().path()).filter(|p| p.to_string_lossy().ends_with(".gz") && p.file_name().unwrap().to_string_lossy().starts_with(&pre)).collect(); files.sort();
    let next = AtomicUsize::new(0); let (tests, bad) = (AtomicUsize::new(0), AtomicUsize::new(0)); let out = Mutex::new(vec![]);
    std::thread::scope(|s| for _ in 0..4 { s.spawn(|| {
        let mut mem = vec![0u8; 16 << 20]; let mut tlb = vec![NOTLB; TLBN];
        while let Some(p) = files.get(next.fetch_add(1, Ordering::Relaxed)) {
            let mut b = vec![]; flate2::read::GzDecoder::new(std::fs::File::open(p).unwrap()).read_to_end(&mut b).unwrap();
            let name = p.file_name().unwrap().to_string_lossy().replace(".MOO.gz", ""); let mut key = name.clone(); while key.len() > 2 && (key.starts_with("66") || key.starts_with("67")) && !key.starts_with("66.") { key = key[2..].into(); }
            let mask = und.get(&key).copied().unwrap_or(0xFFFF); let (mut n, mut f) = (0, 0); let mut first = String::new();
            for (t, d) in chunks(&b) { if t != b"TEST" { continue; }
                let cs = chunks(&d[4..]); let find = |k: &[u8]| cs.iter().find(|c| c.0 == k).map(|c| c.1); let (ini, fin) = (chunks(find(b"INIT").unwrap()), chunks(find(b"FINA").unwrap()));
                if let Some(h) = find(b"HASH") { let h: String = h.iter().map(|x| format!("{x:02x}")).collect(); if revoked.contains(&h) { continue; } }
                // a scale without an index is undefined, and only the 386 does something with it
                let i = &find(b"BYTS").unwrap()[4..]; let mut o = 0; let mut a32 = false; while matches!(i[o], 0x26 | 0x2E | 0x36 | 0x3E | 0x64..=0x67 | 0xF0 | 0xF2 | 0xF3) { a32 |= i[o] == 0x67; o += 1; } if i[o] == 0x0F { o += 1; }
                if a32 && o + 2 < i.len() && i[o + 1] >> 6 != 3 && i[o + 1] & 7 == 4 && i[o + 2] >> 3 & 7 == 4 && i[o + 2] >> 6 != 0 { continue; }
                for (k, v) in &ini { if *k == b"RAM " { for (a, x) in ram(v) { mem[a as usize & 0xFFFFFF] = x; } } }
                let mut c = Cpu::new(&mut mem, &mut tlb, Dead); c.hle = false; let mut want = [0u32; 20];
                for (k, v) in &ini { if *k == b"RG32" { for (i, x) in regs(v) { put(&mut c, i, x); want[i] = x; } } } for (k, v) in &fin { if *k == b"RG32" { for (i, x) in regs(v) { want[i] = x; } } }
                let ip = c.ip; let mut stop = Stop::Slice; for _ in 0..70000 { stop = c.run(1); if stop != Stop::Slice || c.ip != ip || c.last.is_some() { break; } }
                if stop != Stop::Halt { c.ip += 1; }
                let mut e = String::new(); for i in 2..18 { let m = if i == 17 { mask } else if i == 9 && key == "61" { 0xFFFF } else { !0 }; let (g, w) = (get(&c, i) & m, want[i] & m); if g != w { e += &format!(" {}={g:x} not {w:x}", N[i]); } }
                let exc = find(b"EXCP").map(|x| (x[0], u32_(x, 1))); if exc.map(|x| x.0) != c.last.map(|x| x.vec) { e += &format!(" exception {:?} not {:?}", c.last, exc); }
                for (k, v) in &fin { if *k == b"RAM " { for (a, x) in ram(v) { let m = match exc { Some((_, f)) if a == f => mask as u8, Some((_, f)) if a == f + 1 => (mask >> 8) as u8, _ => 255 }; let g = c.ram[a as usize & 0xFFFFFF]; if (g ^ x) & m != 0 { e += &format!(" [{a:x}]={g:x} not {x:x}"); } } } }
                n += 1; if !e.is_empty() { f += 1; if f <= if verbose { 6 } else { 1 } { let nm = find(b"NAME").map(|x| String::from_utf8_lossy(&x[4..]).to_string()).unwrap_or_default(); first += &format!("\n     #{} {nm}: {}", u32_(d, 0), &e[..e.len().min(300)]); } }
            }
            tests.fetch_add(n, Ordering::Relaxed); bad.fetch_add(f, Ordering::Relaxed); if f > 0 { out.lock().unwrap().push((f, format!("{name}: {f} of {n} differ (undefined flags {:04x}){first}", !mask & 0xFFFF))); }
        }
    }); });
    let mut o = out.into_inner().unwrap(); o.sort_by(|a, b| b.0.cmp(&a.0)); for (_, l) in &o { println!("{l}"); }
    println!("{} tests in {} files, {} differ, in {} files", tests.into_inner(), files.len(), bad.into_inner(), o.len());
}
