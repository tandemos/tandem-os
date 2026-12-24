// shaders in.wgsl out  ->  out.spv (what Vulkan programs bring) and out.metal (the same for Apple's compiler).
fn main() {
    let a: Vec<String> = std::env::args().collect();
    for p in a[1..].chunks(2) {
        let src = std::fs::read_to_string(&p[0]).unwrap();
        let m = naga::front::wgsl::parse_str(&src).unwrap_or_else(|e| panic!("{}", e.emit_to_string(&src)));
        let i = naga::valid::Validator::new(naga::valid::ValidationFlags::all(), naga::valid::Capabilities::all()).validate(&m).unwrap_or_else(|e| panic!("{}: {:?}", p[0], e));
        let mut o = naga::back::spv::Options::default(); o.flags.remove(naga::back::spv::WriterFlags::ADJUST_COORDINATE_SPACE); o.flags.remove(naga::back::spv::WriterFlags::DEBUG);
        let w = naga::back::spv::write_vec(&m, &i, &o, None).unwrap(); let b: Vec<u8> = w.iter().flat_map(|x| x.to_le_bytes()).collect(); std::fs::write(format!("{}.spv", p[1]), b).unwrap();
        { let mut mo = naga::back::msl::Options::default(); mo.lang_version = (2, 4); mo.fake_missing_bindings = false;
            for e in &m.entry_points { let mut r = naga::back::msl::EntryPointResources::default(); for g in 0..8u8 { r.resources.insert(naga::ResourceBinding { group: 0, binding: g as u32 }, naga::back::msl::BindTarget { buffer: Some(g), texture: Some(g), sampler: Some(naga::back::msl::BindSamplerTarget::Resource(g)), mutable: true, ..Default::default() }); } r.sizes_buffer = Some(9); mo.per_entry_point_map.insert(e.name.clone(), r); } mo.zero_initialize_workgroup_memory = false;
            { let (s, _) = naga::back::msl::write_string(&m, &i, &mo, &Default::default()).unwrap(); std::fs::write(format!("{}.metal", p[1]), s).unwrap(); } }
    }
}
