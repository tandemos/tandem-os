// The shaders of vulkan.c. tools/gputest/vk.sh turns them into SPIR-V (vulkan-shaders.h).
struct Push { view: mat4x4<f32>, light: vec4<f32>, time: f32 };
var<push_constant> pc: Push;
struct Cube { place: vec4<f32>, size: vec4<f32>, color: vec4<f32> };
@group(0) @binding(0) var<storage, read_write> cubes: array<Cube, 128>;
fn hash(n: u32) -> f32 { var x = n * 747796405u + 2891336453u; x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u; return f32((x >> 22u) ^ x) / 4294967295.0; }
@compute @workgroup_size(32) fn move_cubes(@builtin(global_invocation_id) id: vec3<u32>) {
  let i = id.x; let f = f32(i); let ring = f32(i % 4u); let a = f * 0.196 + pc.time * (0.3 + ring * 0.12); let r = 3.4 + ring * 0.55;
  cubes[i].place = vec4<f32>(cos(a) * r, 0.2 + sin(a * 3.0 + pc.time) * 0.35 + ring * 0.5, sin(a) * r, a * 2.0); let s = 0.10 + 0.12 * hash(i); cubes[i].size = vec4<f32>(s, s, s, 0.0);
  let h = hash(i + 500u) * 6.0; cubes[i].color = vec4<f32>(clamp(abs(vec3<f32>(h, h - 2.0, h - 4.0) - 3.0 * floor(vec3<f32>(h, h + 4.0, h + 2.0) / 6.0)) - vec3<f32>(0.6), vec3<f32>(0.15), vec3<f32>(1.0)), 1.0);
}
struct Out { @builtin(position) pos: vec4<f32>, @location(0) normal: vec3<f32>, @location(1) color: vec3<f32>, @location(2) uv: vec2<f32> };
@vertex fn cube_vertex(@location(0) p: vec3<f32>, @location(1) n: vec3<f32>, @location(2) place: vec4<f32>, @location(3) size: vec4<f32>, @location(4) color: vec4<f32>) -> Out {
  let c = cos(place.w); let s = sin(place.w); let q = p * size.xyz; var o: Out; o.pos = pc.view * vec4<f32>(vec3<f32>(q.x * c + q.z * s, q.y, q.z * c - q.x * s) + place.xyz, 1.0); o.normal = vec3<f32>(n.x * c + n.z * s, n.y, n.z * c - n.x * s); o.color = color.rgb; o.uv = p.xy; return o; }
@fragment fn cube_fragment(i: Out) -> @location(0) vec4<f32> { let d = max(dot(normalize(i.normal), normalize(pc.light.xyz)), 0.0); return vec4<f32>(i.color * (0.3 + 0.8 * d), 1.0); }
struct Floor { fog: vec4<f32>, scale: f32 };
@group(0) @binding(1) var tiles: texture_2d<f32>;
@group(0) @binding(2) var smooth_: sampler;
@group(0) @binding(3) var<uniform> look: Floor;
@vertex fn floor_vertex(@builtin(vertex_index) k: u32) -> Out { let p = vec2<f32>(f32(k & 1u), f32(k >> 1u)) * 2.0 - 1.0; var o: Out; o.pos = pc.view * vec4<f32>(p.x * 14.0, -1.3, p.y * 14.0, 1.0); o.normal = vec3<f32>(0.0, 1.0, 0.0); o.color = vec3<f32>(1.0); o.uv = p * 14.0; return o; }
@fragment fn floor_fragment(i: Out) -> @location(0) vec4<f32> { let c = textureSample(tiles, smooth_, i.uv * look.scale); let r = length(i.uv); let shade = mix(0.35, 1.0, smoothstep(0.8, 2.2, r)); return vec4<f32>(mix(c.rgb * shade, look.fog.rgb, smoothstep(5.0, 13.0, r)), 1.0); }
