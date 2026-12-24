struct L { pos: vec3<f32>, k: f32, m: mat3x3<f32>, n: array<vec4<f32>, 3>, i: vec2<i32>, u: u32 };
@group(0) @binding(0) var<storage, read> inp: array<vec2<f32>, 256>;
@group(0) @binding(1) var<storage, read_write> out: array<f32, 16384>;
@group(0) @binding(2) var<uniform> l: array<L, 2>;
var<private> cnt: i32 = 3;
const T = array<f32, 6>(1.0, 2.5, -3.0, 4.0, 0.5, 8.0);
fn put(id: u32, k: u32, v: f32) { out[id * 64u + k] = v; }
fn collatz(n: i32) -> i32 { var x = n; var c = 0; loop { if (x <= 1) { break; } if ((x & 1) == 0) { x = x / 2; } else { x = x * 3 + 1; } c++; if (c > 200) { return -1; } } return c; }
fn sw(i: i32, a: f32) -> f32 { switch i % 6 { case 0: { return a; } case 1, 2: { return 5.0; } case 3: { if (a > 0.0) { return 1.0; } } default: { cnt += 2; } } return f32(cnt); }
fn swap(a: ptr<function, f32>, b: ptr<function, f32>) { let t = *a; *a = *b; *b = t; }
fn noise(p: vec2<f32>) -> f32 { var v = 0.0; var a = 0.5; var q = p; for (var i = 0; i < 4; i++) { v += a * sin(q.x + cos(q.y)); q = mat2x2<f32>(1.6, 1.2, -1.2, 1.6) * q; a *= 0.5; } return v; }
@compute @workgroup_size(8, 4, 1) fn t(@builtin(global_invocation_id) g: vec3<u32>, @builtin(local_invocation_index) li: u32, @builtin(workgroup_id) wg: vec3<u32>, @builtin(local_invocation_id) lid: vec3<u32>) {
  let id = g.x + g.y * 32u; var a = inp[id].x; var b = inp[id].y; let i = i32(id); let v = vec3<f32>(a, b, 1.0);
  put(id, 0u, f32(li + wg.x * 100u + lid.y * 1000u)); put(id, 1u, f32(collatz(i))); put(id, 2u, sw(i, a)); put(id, 3u, noise(vec2<f32>(a, b)));
  swap(&a, &b); put(id, 4u, a - 2.0 * b); swap(&a, &b);
  put(id, 5u, (l[1].m * v).y); put(id, 6u, (v * l[0].m).x); put(id, 7u, l[i % 2].m[i % 3][(i / 2) % 3]); put(id, 8u, l[id % 2u].n[id % 3u].z); put(id, 9u, dot(l[0].pos, v) + l[1].k); put(id, 10u, f32(l[1].i.y) + f32(l[0].u & 255u));
  var t = T; t[i % 6] = a; put(id, 11u, t[(i + 1) % 6] + t[i % 6]); var m = l[0].m; m[i % 3] = v; m[1][i % 3] = 7.0; put(id, 12u, determinant(m)); put(id, 13u, transpose(m)[2].x);
  put(id, 14u, select(a, b, a < b)); put(id, 15u, select(vec3<f32>(1.0, 2.0, 3.0), v, v > vec3<f32>(0.0)).x); put(id, 16u, f32(all(v > vec3<f32>(0.0)))); put(id, 17u, f32(any(v < vec3<f32>(-1.0))));
  put(id, 18u, normalize(v).y); put(id, 19u, length(cross(v, vec3<f32>(1.0, 2.0, 3.0)))); put(id, 20u, reflect(v, normalize(vec3<f32>(1.0, 1.0, 0.0))).x); put(id, 21u, refract(normalize(v), vec3<f32>(0.0, 0.0, -1.0), 0.8).y); put(id, 22u, faceForward(v, v, vec3<f32>(1.0)).x);
  put(id, 23u, smoothstep(-1.0, 1.5, a)); put(id, 24u, mix(a, b, 0.3)); put(id, 25u, clamp(a, -0.5, 0.5)); put(id, 26u, step(a, b)); put(id, 27u, a - b * trunc(a / b)); put(id, 28u, fract(a) + floor(b) + ceil(a) + round(b * 3.0)); put(id, 29u, atan2(a, b)); put(id, 30u, exp(a * 0.4) + log(abs(b) + 0.1)); put(id, 31u, inverseSqrt(abs(a) + 1.0) + sqrt(abs(b)));
  put(id, 32u, f32((i * 37) % 11) + f32(-i / 5)); put(id, 33u, f32((id * 2654435761u) >> 20u)); put(id, 34u, f32(countOneBits(id) + reverseBits(id) / 65536u)); put(id, 35u, f32(firstLeadingBit(id + 1u)) + f32(firstTrailingBit(id + 1u))); put(id, 36u, f32(extractBits(id, 2u, 4u)) + f32(insertBits(id, 3u, 1u, 2u))); put(id, 37u, f32((i << 2u) ^ (i >> 1u) | 5) + f32(~i)); put(id, 38u, f32(bitcast<u32>(a) >> 22u)); put(id, 39u, f32(min(i, 40)) + f32(max(id, 9u)) + f32(abs(-i)) + f32(sign(a)));
  let p = pack4x8unorm(vec4<f32>(a, b, 0.5, 1.0)); put(id, 40u, f32(p & 0xFFFFu)); put(id, 41u, unpack4x8unorm(p).z + unpack2x16snorm(id * 7919u).x); put(id, 42u, unpack2x16float(pack2x16float(vec2<f32>(a, b))).y); put(id, 43u, f32(a > 0.0 && (b > 0.0 || a > 1.0)));
  var s = 0.0; for (var y = 0; y < 4; y++) { for (var x = 0; x < 4; x++) { if (x == y) { continue; } if (x + y > i % 7) { break; } s += f32(x * 3 + y) * a; } } put(id, 44u, s); var w = 0; while (w * w < i) { w++; } put(id, 45u, f32(w));
  put(id, 46u, tanh(a) + sinh(b * 0.5) + cosh(a * 0.5)); put(id, 47u, asin(clamp(a, -1.0, 1.0)) + acos(clamp(b, -1.0, 1.0)) + atan(a)); put(id, 48u, fma(a, b, 2.0)); put(id, 49u, exp2(a) + log2(abs(b) + 1.0)); var q = vec4<f32>(a, b, 1.0, 2.0); q = q.wzyx * 2.0; q.y += 3.0; put(id, 50u, q.y - q.w); put(id, 51u, distance(vec2<f32>(a, b), vec2<f32>(1.0, 2.0))); put(id, 52u, dot(vec3<f32>(vec3<i32>(i, 2, 3) * vec3<i32>(1, i, 2)), vec3<f32>(1.0)));
}
