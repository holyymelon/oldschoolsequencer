// ossbench FWSC MS KEYS RAMOUT: the firmware run headless for MS ms with fm1-live's key script, the RAM dumped.
// SPDX-License-Identifier: GPL-3.0-only
// FM1_STRICT: as an FM-1 is timed (the interpreter, the flash cache); else the JIT.
use fm1_core::Bus;
use fm1_soc::{machine, machine::RAM_SIZE, RAM_BASE};
fn main() {
    let a: Vec<String> = std::env::args().collect();
    let pkg = std::fs::read(&a[1]).expect("fwsc");
    let ms: u64 = a[2].parse().unwrap();
    let st = fm1_soc::stock_from_package(&pkg, None).expect("package");
    let strict = std::env::var_os("FM1_STRICT").is_some();
    let o = machine::Options { jit: !strict, strict, sfc: true, ..Default::default() };
    let mut m = machine::Machine::from_stock(st, &o);
    fm1_soc::script::queue(&mut m.soc, a[3].trim());
    let t = std::time::Instant::now();
    // OSS_SERIES=MS: every MS, the worst render of the window (hb_nv.stats, reset) and its overruns
    let every: u64 = std::env::var("OSS_SERIES").ok().and_then(|v| v.parse().ok()).unwrap_or(0);
    let st_at = 0x01c7_c04cu32 + 2084;
    let (mut next, mut over0, mut miss0) = (every, 0u32, 0u64);
    // OSS_PROF=FILE (from OSS_PROF_FROM ms): where each core spends its cycles, by PC (in chunks of 64 instructions)
    let prof = std::env::var("OSS_PROF").ok();
    let pfrom: u64 = std::env::var("OSS_PROF_FROM").ok().and_then(|v| v.parse().ok()).unwrap_or(1500);
    let mut h0: std::collections::HashMap<u32, u64> = Default::default();
    let mut h1: std::collections::HashMap<u32, u64> = Default::default();
    // OSS_POKE=ADDR:BYTE,...: bytes written once the module runs (1.5 s in)
    let mut pokes: Vec<(u32, u8)> = std::env::var("OSS_POKE").ok().map(|v| v.split(',').filter(|x| !x.is_empty()).map(|x| {
        let (a, b) = x.split_once(':').unwrap(); (u32::from_str_radix(a.trim_start_matches("0x"), 16).unwrap(), b.parse().unwrap()) }).collect()).unwrap_or_default();
    while m.soc.periph.ms() < ms {
        if !pokes.is_empty() && m.soc.periph.ms() >= 1500 {
            for (a, b) in pokes.drain(..) { let w = m.soc.read32(a & !3); let sh = (a & 3) * 8; m.soc.write32(a & !3, (w & !(0xff << sh)) | ((b as u32) << sh)); eprintln!("poked {a:08x} = {b}"); }
        }
        if prof.is_some() && m.soc.periph.ms() >= pfrom {
            let c0 = m.soc.periph.cycles;
            if let Err(e) = m.run(64) { eprintln!("halt: {e}"); break; }
            let d = m.soc.periph.cycles - c0;
            *h0.entry(m.cpu.pc).or_insert(0) += d;
            if let Some(c1) = &m.cpu1 { *h1.entry(c1.pc).or_insert(0) += d; }
        } else if let Err(e) = m.run(20_000) { eprintln!("halt: {e}"); break; }
        if every > 0 && m.soc.periph.ms() >= next {
            let worst = m.soc.read32(st_at + 8);
            let over = m.soc.read32(st_at + 16);
            let mi = m.soc.xip_cache.as_ref().map_or(0, |c| c.misses);
            println!("{:6} ms worst {:5.1} % overruns +{} xip misses {} ({:.1} % of the time)", next, worst as f64 * 100.0 / 139296.0, over.wrapping_sub(over0),
                     mi - miss0, (mi - miss0) as f64 * 300.0 * 100.0 / (every as f64 * 240_000.0));
            miss0 = mi;
            over0 = over;
            m.soc.write32(st_at + 8, 0);
            next += every;
        }
    }
    eprintln!("{} ms in {:.1} s; starved halves: {}", m.soc.periph.ms(), t.elapsed().as_secs_f64(), m.soc.refill.starved);
    eprintln!("hb_active {:08x}", m.soc.read32(0x01c1_11c0));
    if let Some(p) = &prof {
        let mut out = String::new();
        for (core, h) in [(0, &h0), (1, &h1)] { for (pc, w) in h.iter() { out += &format!("{core} {pc:08x} {w}\n"); } }
        std::fs::write(p, out).unwrap();
    }
    let bytes: Vec<u8> = (0..RAM_SIZE as u32 / 4).flat_map(|i| m.soc.read32(RAM_BASE + 4 * i).to_le_bytes()).collect();
    std::fs::write(&a[4], bytes).unwrap();
}
