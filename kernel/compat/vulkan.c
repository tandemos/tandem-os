/* Tandem OS compat - Vulkan (vulkan-1.dll) for Windows programs. The drawing is done by the shared engine, gpu.c, and shaders come in through spirv.c.
 * Commands are written down in command buffers and done when they are submitted, a little at a time, so the desktop stays alive. Written from the Vulkan
 * specification; it is a useful part of it, not all of it, and hasn't passed the conformance tests. */
#include "win.h"
#include "gpu.h"
#include "vkdefs.h"
enum { VO_NONE, VO_INST, VO_PHYS, VO_DEV, VO_QUEUE, VO_MEM, VO_BUF, VO_IMG, VO_VIEW, VO_SMP, VO_MOD, VO_DSL, VO_POOL, VO_SET, VO_PL, VO_RP, VO_FB, VO_PIPE, VO_CPOOL, VO_CB, VO_FENCE, VO_SEM, VO_SURF, VO_SWAP, VO_CACHE, VO_BVIEW, VO_QPOOL, VO_EVENT };
#define NVO 16384
#define VH 0x7600000000ull
#define VOK 0u
#define VERR(n) ((u32)-(n))
typedef struct { u8 *h; u64 n, map; u64 ser; } VMem;                                   /* h: the memory as the engine sees it; map: where the program sees it, if it does */
typedef struct { u64 n, mem, off, ser; u32 usage; } VBuf;
typedef struct { GpTex t, st; u64 mem, off; u32 vf; u8 linear, cube, borrowed; } VImg;
typedef struct { u64 img; GpTex t, st; } VView;
typedef struct { u32 bind, type, count, first; } VLb;
typedef struct { int n, total; VLb b[32]; } VDsl;
typedef struct { u32 type; u64 buf, off, range, view, smp; } VDe;
typedef struct { u64 dsl, pool; int n; VDe d[]; } VSet;
typedef struct { int n; u64 dsl[8]; } VPl;
typedef struct { int ncol; u32 col[8], res[8], z; } VSub;
typedef struct { int nat, nsub; VkAttachmentDescription at[16]; VSub sub[8]; } VRp;
typedef struct { int n, w, h, layers; u64 v[16]; } VFb;
typedef struct { GpSh *vs, *fs; GpAttr at[32]; u8 atb[32]; int nat; u32 bstride[16]; u8 brate[16]; GpDraw d; u32 dyn; int compute; } VPipe;      /* d: everything that doesn't change */
typedef struct { u16 op; u16 n; u32 a[12]; u64 q[6]; u8 *b; } VCmd;                    /* b: things that need more room */
typedef struct { VCmd *c; int n, cap; u64 pool; u8 state, second; } VCb;
typedef struct { u64 hwnd; } VSurf;
typedef struct { u64 surf, img[4]; int n, next, w, h, mode; u64 due; } VSwap;
typedef struct { u8 kind; u8 on; u32 gen; void *p; } VO;
typedef struct { u64 pipe, cpipe, set[2][8]; u32 dyo[2][8][8]; u8 push[256]; u64 vb[16], voff[16], vsize[16], vstr[16], ib, ioff; int isz; VkViewport vp; VkRect2D sc; float bc[4], bias, bclamp, slope, lw; u32 sref[2], smask[2], swmask[2]; u32 cull, ff, topo, zt, zw, zf, stest, sops[2]; int has;
    u64 rp, fb; int sub; int nct; GpTex *ct[8]; int cl[8]; GpTex *zt_, *st_; int zl; VkRect2D area; int active; VkClearValue clr[16]; } VSt;
typedef struct { VO *o; int hint; u64 ser, phys, queue; int busy, si, ci, warned; int stk[4]; u64 stcb[4]; int depth; VSt st; GpBind vb, fb; u64 written[256]; int nwr; } VS;
static VS *vs(Guest *g) {
    if (g->vk) return g->vk; VS *s = kmalloc(sizeof *s); if (!s) return 0; memset(s, 0, sizeof *s); s->o = kmalloc(NVO * sizeof(VO)); if (!s->o) { kfree(s); return 0; } memset(s->o, 0, NVO * sizeof(VO)); s->hint = 1; g->vk = s; return s;
}
#define S (vs(g))
#define UN_ (void)g; (void)t
static u64 mkh(Guest *g, int kind, u32 size, void **p) { VS *s = S; *p = 0; if (!s) return 0; for (int k = 0; k < NVO - 1; k++) { int i = 1 + (s->hint - 1 + k) % (NVO - 1); if (s->o[i].kind) continue; void *q = kmalloc(size ? size : 8); if (!q) return 0; memset(q, 0, size ? size : 8); s->o[i].kind = (u8)kind; s->o[i].on = 0; s->o[i].p = q; s->o[i].gen = (s->o[i].gen + 1) & 0xFFF; s->hint = i + 1 < NVO ? i + 1 : 1; *p = q; return VH + (u64)(u32)i * 16 + ((u64)s->o[i].gen << 20); } return 0; }
static VO *vo(Guest *g, u64 h, int kind) { VS *s = g->vk; u64 i = (h - VH) >> 4 & 0xFFFF; if (!s || h < VH || h > VH + 0xFFFFFFFFull || i >= NVO || s->o[i].kind != kind || s->o[i].gen != ((h - VH) >> 20)) return 0; return &s->o[i]; }
static void *vp(Guest *g, u64 h, int kind) { VO *o = vo(g, h, kind); return o ? o->p : 0; }
static void cbclear(VCb *c) { for (int i = 0; i < c->n; i++) kfree(c->c[i].b); c->n = 0; c->state = 0; }
static void vfree(Guest *g, u64 h, int kind) {
    VO *o = vo(g, h, kind); if (!o) return; void *p = o->p;
    switch (kind) { case VO_MEM: { VMem *m = p; if (m->map) g_mfree(g, m->map); kfree(m->h); break; } case VO_IMG: { VImg *m = p; gt_drop(&m->t); gt_drop(&m->st); break; } case VO_PIPE: { VPipe *q = p; gpsh_free(q->vs); gpsh_free(q->fs); break; } case VO_CB: cbclear(p); kfree(((VCb *)p)->c); break; case VO_SWAP: { VSwap *w = p; for (int i = 0; i < w->n; i++) vfree(g, w->img[i], VO_IMG); break; } }
    kfree(p); o->p = 0; o->kind = 0;
}
void vk_free(Guest *g) { VS *s = g->vk; if (!s) return; for (int i = 1; i < NVO; i++) if (s->o[i].kind) vfree(g, VH + (u64)(u32)i * 16 + ((u64)s->o[i].gen << 20), s->o[i].kind); kfree(s->o); kfree(s); g->vk = 0; }
static int gin(Guest *g, u64 a, void *p, u32 n) { if (a && sp_get(&g->sp, a, p, n)) return 1; memset(p, 0, n); return 0; }
#define IN(T, v, a) T v; gin(g, a, &v, sizeof v)
#define OUT(a, v) sp_put(&g->sp, a, &(v), sizeof(v))
static void note(Guest *g, const char *f, ...) { char b[300]; va_list a; if (S && S->warned++ > 60) return; va_start(a, f); vfmt(b, sizeof b, f, a); va_end(a); klog("[%s] Vulkan: %s", g->name, b); }
#define V(n) static u64 v_##n(Guest *g, Thr *t)
static u64 give(Guest *g, u64 at, u64 h) { if (!h) return VERR(1); OUT(at, h); return VOK; }

/* ---------------------------------------------------------------- formats */
static int vfmt_(u32 f, int *st) {
    *st = 0; switch (f) { case 9: return GF_R8; case 13: return GF_R8UI; case 16: return GF_RG8; case 37: return GF_RGBA8; case 38: return GF_RGBA8N; case 41: return GF_RGBA8UI; case 43: return GF_RGBA8S; case 44: return GF_BGRA8; case 50: return GF_BGRA8S; case 51: return GF_RGBA8; case 57: return GF_RGBA8S; case 64: return GF_RGB10A2; case 70: return GF_R16; case 74: return GF_R16UI; case 76: return GF_R16F; case 77: return GF_RG16; case 83: return GF_RG16F; case 91: return GF_RGBA16; case 97: return GF_RGBA16F; case 98: return GF_R32UI; case 99: return GF_R32I; case 100: return GF_R32F; case 101: return GF_RG32UI; case 102: return GF_RG32I; case 103: return GF_RG32F; case 106: return GF_RGB32F; case 107: return GF_RGBA32UI; case 108: return GF_RGBA32I; case 109: return GF_RGBA32F; case 122: return GF_RG11B10F;
        case 124: case 125: case 126: return GF_D32F; case 127: *st = 2; return GF_S8; case 128: case 129: case 130: *st = 1; return GF_D32F; case 131: case 133: return GF_BC1; case 135: return GF_BC2; case 137: return GF_BC3; case 139: return GF_BC4; case 141: return GF_BC5; } return 0;
}
static int vattr(u32 f, GpAttr *a) {                             /* VkFormat of a vertex attribute */
    static const struct { u8 lo, n, w; } R[] = {{9, 1, 1}, {16, 2, 1}, {23, 3, 1}, {37, 4, 1}, {70, 1, 2}, {77, 2, 2}, {84, 3, 2}, {91, 4, 2}, {98, 1, 4}, {101, 2, 4}, {104, 3, 4}, {107, 4, 4}}; if (f == 44) { a->fmt = 10; a->n = 4; a->norm = 1; return 1; } if (f == 64 || f == 65) { a->fmt = f == 64 ? 9 : 11; a->n = 4; a->norm = 1; return 1; }
    for (int i = 11; i >= 0; i--) if (f >= R[i].lo) { u32 k = f - R[i].lo; a->n = R[i].n; if (R[i].w == 4) { if (k > 2) return 0; a->fmt = k == 0 ? 5 : k == 1 ? 6 : 0; a->isint = k < 2; return 1; } if (k > 6 || (k == 6 && R[i].w == 1)) return 0; if (k == 6) { a->fmt = 7; return 1; } a->fmt = (u8)((R[i].w == 1 ? 1 : 3) + (k & 1)); a->norm = k < 2; a->isint = k > 3; return 1; } return 0;
}

/* ---------------------------------------------------------------- the machine */
static const char *const IEXT[] = {"VK_KHR_surface", "VK_KHR_win32_surface", "VK_KHR_get_physical_device_properties2", "VK_EXT_debug_utils"};
static const char *const DEXT[] = {"VK_KHR_swapchain", "VK_KHR_maintenance1", "VK_KHR_get_memory_requirements2", "VK_KHR_bind_memory2", "VK_KHR_dynamic_rendering", "VK_KHR_synchronization2", "VK_KHR_depth_stencil_resolve", "VK_KHR_create_renderpass2", "VK_KHR_multiview", "VK_KHR_maintenance2"};
static u64 exts(Guest *g, u64 pn, u64 pp, const char *const *e, u32 n) { u32 have = 0; if (!pp) { OUT(pn, n); return VOK; } gin(g, pn, &have, 4); u32 k = have < n ? have : n; for (u32 i = 0; i < k; i++) { VkExtensionProperties x; memset(&x, 0, sizeof x); scpy(x.extension_name, e[i], 256); x.spec_version = 1; sp_put(&g->sp, pp + i * sizeof x, &x, sizeof x); } OUT(pn, k); return k < n ? 5 : VOK; }
V(EnumerateInstanceVersion) { u32 v = 1u << 22 | 1u << 12; OUT(A(0), v); return VOK; }
V(EnumerateInstanceExtensionProperties) { return exts(g, A(1), A(2), IEXT, 4); }
V(EnumerateDeviceExtensionProperties) { return exts(g, A(2), A(3), DEXT, 6); }
V(EnumerateLayers) { u32 z = 0; OUT(A(0), z); return VOK; }
V(EnumerateDeviceLayers) { u32 z = 0; OUT(A(1), z); return VOK; }
static u64 chkext(Guest *g, u64 list, u32 n, const char *const *e, int ne, Thr *t) { for (u32 i = 0; i < n && i < 100; i++) { char b[128]; u64 p = 0; gin(g, list + i * 8, &p, 8); g_s(g, t, p, b, 128); int ok = 0; for (int k = 0; k < ne; k++) if (!scmp(b, e[k])) ok = 1; if (!ok) { note(g, "the program needs %s, which isn't there yet", b); return VERR(7); } } return VOK; }
V(CreateInstance) { IN(VkInstanceCreateInfo, c, A(0)); void *p; if (c.enabled_layer_count) { note(g, "there are no layers"); return VERR(6); } u64 e = chkext(g, c.pp_enabled_extension_names, c.enabled_extension_count, IEXT, 4, t); if (e) return e; u64 h = mkh(g, VO_INST, 0, &p); if (!h) return VERR(1); S->phys = mkh(g, VO_PHYS, 0, &p); return give(g, A(2), h); }
V(DestroyInstance) { vfree(g, A(0), VO_INST); return 0; }
V(EnumeratePhysicalDevices) { u32 n = 0, one = 1; if (A(2)) { gin(g, A(1), &n, 4); if (n < 1) return 5; OUT(A(2), S->phys); } OUT(A(1), one); return VOK; }
static void props(VkPhysicalDeviceProperties *p) {
    memset(p, 0, sizeof *p); p->api_version = 1u << 22 | 1u << 12; p->driver_version = 1; p->vendor_id = 0x10005; p->device_id = 1; p->device_type = 4; scpy(p->device_name, "Tandem software renderer", 256); memcpy(p->pipeline_cache_uuid, "TandemOS-Clawd-1", 16); VkPhysicalDeviceLimits *l = &p->limits;
    l->max_image_dimension1_d = l->max_image_dimension2_d = l->max_image_dimension_cube = 8192; l->max_image_dimension3_d = 2048; l->max_image_array_layers = 2048; l->max_texel_buffer_elements = 65536; l->max_uniform_buffer_range = 1 << 24; l->max_storage_buffer_range = 1u << 28; l->max_push_constants_size = 256; l->max_memory_allocation_count = 4096; l->max_sampler_allocation_count = 4000; l->buffer_image_granularity = 1; l->max_bound_descriptor_sets = 8;
    l->max_per_stage_descriptor_samplers = l->max_per_stage_descriptor_uniform_buffers = l->max_per_stage_descriptor_storage_buffers = l->max_per_stage_descriptor_sampled_images = l->max_per_stage_descriptor_storage_images = 32; l->max_per_stage_descriptor_input_attachments = 0; l->max_per_stage_resources = 128; l->max_descriptor_set_samplers = l->max_descriptor_set_uniform_buffers = l->max_descriptor_set_storage_buffers = l->max_descriptor_set_sampled_images = l->max_descriptor_set_storage_images = 96; l->max_descriptor_set_uniform_buffers_dynamic = l->max_descriptor_set_storage_buffers_dynamic = 8;
    l->max_vertex_input_attributes = 32; l->max_vertex_input_bindings = 16; l->max_vertex_input_attribute_offset = 2047; l->max_vertex_input_binding_stride = 2048; l->max_vertex_output_components = 128; l->max_fragment_input_components = 128; l->max_fragment_output_attachments = 8; l->max_fragment_combined_output_resources = 8; l->max_compute_shared_memory_size = 16384;
    for (int i = 0; i < 3; i++) { l->max_compute_work_group_count[i] = 65535; l->max_compute_work_group_size[i] = 1024; } l->max_compute_work_group_invocations = 1024; l->sub_pixel_precision_bits = 8; l->sub_texel_precision_bits = 8; l->mipmap_precision_bits = 8; l->max_draw_indexed_index_value = 0xFFFFFFFE; l->max_draw_indirect_count = 65535; l->max_sampler_lod_bias = 16; l->max_sampler_anisotropy = 1; l->max_viewports = 1; l->max_viewport_dimensions[0] = l->max_viewport_dimensions[1] = 8192; l->viewport_bounds_range[0] = -16384; l->viewport_bounds_range[1] = 16383;
    l->min_memory_map_alignment = 64; l->min_texel_buffer_offset_alignment = 16; l->min_uniform_buffer_offset_alignment = 16; l->min_storage_buffer_offset_alignment = 16; l->min_texel_offset = -8; l->max_texel_offset = 7; l->min_interpolation_offset = -.5f; l->max_interpolation_offset = .5f; l->max_framebuffer_width = l->max_framebuffer_height = 8192; l->max_framebuffer_layers = 256; l->framebuffer_color_sample_counts = l->framebuffer_depth_sample_counts = l->framebuffer_stencil_sample_counts = l->framebuffer_no_attachments_sample_counts = 1; l->max_color_attachments = 8;
    l->sampled_image_color_sample_counts = l->sampled_image_integer_sample_counts = l->sampled_image_depth_sample_counts = l->sampled_image_stencil_sample_counts = l->storage_image_sample_counts = 1; l->max_sample_mask_words = 1; l->timestamp_period = 1; l->discrete_queue_priorities = 2; l->point_size_range[0] = 1; l->point_size_range[1] = 1024; l->line_width_range[0] = 1; l->line_width_range[1] = 64; l->point_size_granularity = l->line_width_granularity = .125f; l->optimal_buffer_copy_offset_alignment = l->optimal_buffer_copy_row_pitch_alignment = 4; l->non_coherent_atom_size = 1;
}
V(GetPhysicalDeviceProperties) { static VkPhysicalDeviceProperties p; props(&p); OUT(A(1), p); return 0; }
V(GetPhysicalDeviceProperties2) { static VkPhysicalDeviceProperties p; props(&p); OUT(A(1) + 16, p); return 0; }
static void feats(VkPhysicalDeviceFeatures *f) { memset(f, 0, sizeof *f); f->independent_blend = f->full_draw_index_uint32 = f->fill_mode_non_solid = f->wide_lines = f->large_points = f->depth_clamp = f->depth_bias_clamp = f->multi_draw_indirect = f->draw_indirect_first_instance = f->vertex_pipeline_stores_and_atomics = f->fragment_stores_and_atomics = f->shader_image_gather_extended = f->texture_compression_bc = 1; }
V(GetPhysicalDeviceFeatures) { VkPhysicalDeviceFeatures f; feats(&f); OUT(A(1), f); return 0; }
V(GetPhysicalDeviceFeatures2) { VkPhysicalDeviceFeatures f; feats(&f); OUT(A(1) + 16, f); u64 n = LD(A(1) + 8, 8); for (int i = 0; n && i < 20; i++) { u32 ty = (u32)LD(n, 4), one = 1; if (ty == 1000044003 || ty == 1000314007) OUT(n + 16, one); n = LD(n + 8, 8); } return 0; }
static void qfam(VkQueueFamilyProperties *q) { memset(q, 0, sizeof *q); q->queue_flags = 7; q->queue_count = 1; q->min_image_transfer_granularity.width = q->min_image_transfer_granularity.height = q->min_image_transfer_granularity.depth = 1; }
V(GetPhysicalDeviceQueueFamilyProperties) { u32 one = 1; if (A(2)) { VkQueueFamilyProperties q; qfam(&q); if ((u32)LD(A(1), 4)) OUT(A(2), q); } OUT(A(1), one); return 0; }
V(GetPhysicalDeviceQueueFamilyProperties2) { u32 one = 1; if (A(2)) { VkQueueFamilyProperties q; qfam(&q); if ((u32)LD(A(1), 4)) OUT(A(2) + 16, q); } OUT(A(1), one); return 0; }
static void mprops(VkPhysicalDeviceMemoryProperties *m) { memset(m, 0, sizeof *m); m->memory_type_count = 1; m->memory_types[0].property_flags = 1 | 2 | 4 | 8; m->memory_heap_count = 1; m->memory_heaps[0].size = 512u << 20; m->memory_heaps[0].flags = 1; }
V(GetPhysicalDeviceMemoryProperties) { VkPhysicalDeviceMemoryProperties m; mprops(&m); OUT(A(1), m); return 0; }
V(GetPhysicalDeviceMemoryProperties2) { VkPhysicalDeviceMemoryProperties m; mprops(&m); OUT(A(1) + 16, m); return 0; }
static VkFormatProperties fprops(u32 f) { int st, k = vfmt_(f, &st); GpAttr a; VkFormatProperties p = {0, 0, 0}; if (k) { p.linear_tiling_features = p.optimal_tiling_features = 1 | 1 << 14 | 1 << 15; if (!gf_int(k)) p.optimal_tiling_features |= 1 << 12; if (k == GF_D32F || st == 2) p.optimal_tiling_features |= 1 << 9; else if (gf_size(k) && k != GF_RGB32F) p.optimal_tiling_features |= 1 << 1 | 1 << 7 | (gf_int(k) ? 0 : 1 << 8) | 1 << 10 | 1 << 11; if (gf_size(k)) p.linear_tiling_features |= 1 << 10 | 1 << 11; } memset(&a, 0, sizeof a); if (vattr(f, &a)) p.buffer_features |= 1 << 6; return p; }
V(GetPhysicalDeviceFormatProperties) { VkFormatProperties p = fprops((u32)A(1)); OUT(A(2), p); return 0; }
V(GetPhysicalDeviceFormatProperties2) { VkFormatProperties p = fprops((u32)A(1)); OUT(A(2) + 16, p); return 0; }
V(GetPhysicalDeviceImageFormatProperties) { int st, f = vfmt_((u32)A(1), &st); VkImageFormatProperties p; memset(&p, 0, sizeof p); if (!f) return VERR(11); p.max_extent.width = 8192; p.max_extent.height = (u32)A(2) ? 8192 : 1; p.max_extent.depth = (u32)A(2) == 2 ? 2048 : 1; p.max_mip_levels = 14; p.max_array_layers = 2048; p.sample_counts = 1; p.max_resource_size = 512u << 20; OUT(A(6), p); return VOK; }
V(CreateDevice) { IN(VkDeviceCreateInfo, c, A(1)); void *p; u64 e = chkext(g, c.pp_enabled_extension_names, c.enabled_extension_count, DEXT, 10, t); if (e) return e; u64 h = mkh(g, VO_DEV, 0, &p); if (!h) return VERR(1); if (!S->queue) S->queue = mkh(g, VO_QUEUE, 0, &p); return give(g, A(3), h); }
V(DestroyDevice) { vfree(g, A(0), VO_DEV); return 0; }
V(GetDeviceQueue) { OUT(A(3), S->queue); return 0; }
V(GetDeviceQueue2) { OUT(A(2), S->queue); return 0; }
V(zero) { UN_; return 0; }

/* ---------------------------------------------------------------- memory, buffers, pictures */
static u8 *mhost(VMem *m) { if (!m->h) { m->h = kmalloc((u32)m->n + 16); if (m->h) memset(m->h, 0, (u32)m->n); } return m->h; }
V(AllocateMemory) { IN(VkMemoryAllocateInfo, c, A(1)); VMem *m; if (!c.allocation_size || c.allocation_size > 512u << 20) return VERR(2); u64 h = mkh(g, VO_MEM, sizeof *m, (void **)&m); if (h) m->n = c.allocation_size; return give(g, A(3), h); }
V(FreeMemory) { vfree(g, A(1), VO_MEM); return 0; }
V(MapMemory) { VMem *m = vp(g, A(1), VO_MEM); u64 off = A(2); if (!m || off > m->n) return VERR(5); if (!m->map) { m->map = g_alloc(g, m->n + 4096); if (!m->map) return VERR(5); if (!mhost(m)) return VERR(1); sp_put(&g->sp, (m->map + 4095) & ~4095ull, m->h, m->n); } u64 a = ((m->map + 4095) & ~4095ull) + off; OUT(A(5), a); return VOK; }
V(UnmapMemory) { VMem *m = vp(g, A(1), VO_MEM); if (m && m->map) { if (mhost(m)) sp_get(&g->sp, (m->map + 4095) & ~4095ull, m->h, m->n); g_mfree(g, m->map); m->map = 0; } return 0; }
V(CreateBuffer) { IN(VkBufferCreateInfo, c, A(1)); VBuf *b; if (!c.size || c.size > 512u << 20) return VERR(2); u64 h = mkh(g, VO_BUF, sizeof *b, (void **)&b); if (h) { b->n = c.size; b->usage = c.usage; } return give(g, A(3), h); }
V(DestroyBuffer) { vfree(g, A(1), VO_BUF); return 0; }
static void breq(Guest *g, u64 b, u64 at) { VBuf *q = vp(g, b, VO_BUF); VkMemoryRequirements r = {q ? (q->n + 15) & ~15ull : 16, 16, 1}; OUT(at, r); }
V(GetBufferMemoryRequirements) { breq(g, A(1), A(2)); return 0; }
V(GetBufferMemoryRequirements2) { breq(g, LD(A(1) + 16, 8), A(2) + 16); return 0; }
static u64 bindb(Guest *g, u64 b, u64 m, u64 off) { VBuf *q = vp(g, b, VO_BUF); VMem *e = vp(g, m, VO_MEM); if (!q || !e || off > e->n || q->n > e->n - off) return VERR(2); q->mem = m; q->off = off; return VOK; }
V(BindBufferMemory) { return bindb(g, A(1), A(2), A(3)); }
V(BindBufferMemory2) { u64 r = VOK; for (u32 i = 0; i < (u32)A(1) && i < 4096; i++) { IN(VkBindBufferMemoryInfo, c, A(2) + i * sizeof c); u64 q = bindb(g, c.buffer, c.memory, c.memory_offset); if (q) r = q; } return r; }
V(CreateImage) {
    IN(VkImageCreateInfo, c, A(1)); VImg *m; int st, f = vfmt_(c.format, &st); if (!f || c.samples != 1 || c.image_type > 2) { note(g, "a picture with format %u, %u samples isn't there yet", c.format, c.samples); return VERR(11); } u64 h = mkh(g, VO_IMG, sizeof *m, (void **)&m); if (!h) return VERR(1); m->vf = c.format; m->linear = c.tiling == 1; m->cube = (c.flags & 16) != 0;
    if (!gt_make(&m->t, f, (int)c.extent.width, (int)c.extent.height, (int)c.extent.depth, (int)c.array_layers, (int)c.mip_levels) || (st == 1 && !gt_make(&m->st, GF_S8, (int)c.extent.width, (int)c.extent.height, 1, (int)c.array_layers, 1))) { vfree(g, h, VO_IMG); return VERR(2); } m->t.dim = (u8)(c.image_type + 1); return give(g, A(3), h);
}
V(DestroyImage) { vfree(g, A(1), VO_IMG); return 0; }
static void ireq(Guest *g, u64 i, u64 at) { VImg *q = vp(g, i, VO_IMG); VkMemoryRequirements r = {q ? q->linear ? (q->t.bytes + 15) & ~15u : 16 : 16, 16, 1}; OUT(at, r); }      /* only linear pictures live in the program's memory */
V(GetImageMemoryRequirements) { ireq(g, A(1), A(2)); return 0; }
V(GetImageMemoryRequirements2) { ireq(g, LD(A(1) + 16, 8), A(2) + 16); return 0; }
static u64 bindi(Guest *g, u64 i, u64 m, u64 off) { VImg *q = vp(g, i, VO_IMG); VMem *e = vp(g, m, VO_MEM); if (!q || !e || off > e->n) return VERR(2); q->mem = m; q->off = off; return VOK; }
V(BindImageMemory) { return bindi(g, A(1), A(2), A(3)); }
V(BindImageMemory2) { u64 r = VOK; for (u32 i = 0; i < (u32)A(1) && i < 4096; i++) { IN(VkBindImageMemoryInfo, c, A(2) + i * sizeof c); u64 q = bindi(g, c.image, c.memory, c.memory_offset); if (q) r = q; } return r; }
V(GetImageSubresourceLayout) { VImg *m = vp(g, A(1), VO_IMG); IN(VkImageSubresource, s, A(2)); VkSubresourceLayout l; memset(&l, 0, sizeof l); if (m && s.mip_level < (u32)m->t.levels) { l.row_pitch = gt_pitch(&m->t, (int)s.mip_level); l.array_pitch = l.depth_pitch = gt_slice(&m->t, (int)s.mip_level); l.offset = m->t.off[s.mip_level] + s.array_layer * l.array_pitch; l.size = l.array_pitch; } OUT(A(3), l); return 0; }
V(CreateImageView) {
    IN(VkImageViewCreateInfo, c, A(1)); VImg *m = vp(g, c.image, VO_IMG); VView *v; if (!m) return VERR(3); int L = (int)c.subresource_range.base_mip_level, B = (int)c.subresource_range.base_array_layer, nl = (int)c.subresource_range.level_count, na = (int)c.subresource_range.layer_count; if (nl < 0) nl = m->t.levels - L; if (na < 0) na = m->t.layers - B; if (L < 0 || B < 0 || nl < 1 || na < 1 || L + nl > m->t.levels || B + na > m->t.layers) return VERR(3);
    u64 h = mkh(g, VO_VIEW, sizeof *v, (void **)&v); if (!h) return VERR(1); v->img = c.image; for (int k = 0; k < 2; k++) { GpTex *s = k ? &m->st : &m->t, *d = k ? &v->st : &v->t; if (!s->px) continue; *d = *s; d->w = gt_w(s, L); d->h = gt_h(s, L); d->d = gt_d(s, L); d->levels = k ? 1 : nl; d->layers = na; for (int i = 0; i < d->levels; i++) d->off[i] = s->off[i + (k ? 0 : L)] + gt_slice(s, i + (k ? 0 : L)) * (u32)B; }
    static const u8 D[7] = {1, 2, 3, 4, 1, 2, 4}; v->t.dim = D[c.view_type < 7 ? c.view_type : 1]; int st, f = vfmt_(c.format, &st); if (f && gf_size(f) == gf_size(m->t.fmt) && f != GF_D32F && m->t.fmt != GF_D32F) v->t.fmt = f; u32 sw[4] = {c.components.r, c.components.g, c.components.b, c.components.a}; for (int i = 0; i < 4; i++) v->t.sw[i] = (u8)(sw[i] < 7 ? sw[i] == 0 || sw[i] == (u32)(3 + i) ? 0 : sw[i] : 0); { int any = v->t.sw[0] | v->t.sw[1] | v->t.sw[2] | v->t.sw[3]; (void)any; }
    if (c.subresource_range.aspect_mask == 4 && m->st.px) v->t = v->st; return give(g, A(3), h);
}
V(DestroyImageView) { vfree(g, A(1), VO_VIEW); return 0; }
V(CreateSampler) { IN(VkSamplerCreateInfo, c, A(1)); GpSmp *s; u64 h = mkh(g, VO_SMP, sizeof *s, (void **)&s); if (!h) return VERR(1); s->mag = c.mag_filter == 1; s->min = c.min_filter == 1; s->mip = (u8)(1 + (c.mipmap_mode & 1)); s->ws = (u8)(c.address_mode_u % 5); s->wt = (u8)(c.address_mode_v % 5); s->wr = (u8)(c.address_mode_w % 5); s->bias = c.mip_lod_bias; s->cmp = c.compare_enable != 0; s->func = (u8)(c.compare_op & 7); s->lod0 = c.min_lod; s->lod1 = c.max_lod; if (c.border_color == 2 || c.border_color == 3) s->border[3] = 1; if (c.border_color > 3) for (int i = 0; i < 4; i++) s->border[i] = 1; if (c.unnormalized_coordinates) note(g, "samplers that count pixels aren't there yet"); return give(g, A(3), h); }
V(DestroySampler) { vfree(g, A(1), VO_SMP); return 0; }

/* ---------------------------------------------------------------- shaders, pipelines, descriptors */
typedef struct { u32 n; u32 w[]; } VMod;
V(CreateShaderModule) { IN(VkShaderModuleCreateInfo, c, A(1)); VMod *m; if (c.code_size < 20 || c.code_size > 16u << 20) return VERR(3); u64 h = mkh(g, VO_MOD, (u32)c.code_size + 16, (void **)&m); if (!h) return VERR(1); m->n = (u32)c.code_size / 4; if (!gin(g, c.p_code, m->w, m->n * 4)) return VERR(3); return give(g, A(3), h); }
V(DestroyShaderModule) { vfree(g, A(1), VO_MOD); return 0; }
V(CreateDescriptorSetLayout) { IN(VkDescriptorSetLayoutCreateInfo, c, A(1)); VDsl *d; u64 h = mkh(g, VO_DSL, sizeof *d, (void **)&d); if (!h) return VERR(1); if (c.binding_count > 32) { note(g, "too many bindings in a descriptor set"); return VERR(3); } for (u32 i = 0; i < c.binding_count; i++) { IN(VkDescriptorSetLayoutBinding, b, c.p_bindings + i * sizeof b); if (b.descriptor_count > 1024) return VERR(3); d->b[d->n++] = (VLb){b.binding, b.descriptor_type, b.descriptor_count, 0}; if (b.p_immutable_samplers) note(g, "samplers inside a layout aren't there yet"); } for (int i = 1; i < d->n; i++) for (int k = i; k && d->b[k].bind < d->b[k - 1].bind; k--) { VLb q = d->b[k]; d->b[k] = d->b[k - 1]; d->b[k - 1] = q; } for (int i = 0; i < d->n; i++) { d->b[i].first = (u32)d->total; d->total += (int)d->b[i].count; } return give(g, A(3), h); }
V(DestroyDescriptorSetLayout) { vfree(g, A(1), VO_DSL); return 0; }
V(CreatePipelineLayout) { IN(VkPipelineLayoutCreateInfo, c, A(1)); VPl *p; if (c.set_layout_count > 8) return VERR(3); u64 h = mkh(g, VO_PL, sizeof *p, (void **)&p); if (!h) return VERR(1); p->n = (int)c.set_layout_count; gin(g, c.p_set_layouts, p->dsl, c.set_layout_count * 8); return give(g, A(3), h); }
V(DestroyPipelineLayout) { vfree(g, A(1), VO_PL); return 0; }
V(CreateDescriptorPool) { void *p; return give(g, A(3), mkh(g, VO_POOL, 0, &p)); }
static void dropsets(Guest *g, u64 pool) { VS *s = S; for (int i = 1; i < NVO; i++) if (s->o[i].kind == VO_SET && ((VSet *)s->o[i].p)->pool == pool) { kfree(s->o[i].p); s->o[i].p = 0; s->o[i].kind = 0; } }
V(DestroyDescriptorPool) { if (A(1)) dropsets(g, A(1)); vfree(g, A(1), VO_POOL); return 0; }
V(ResetDescriptorPool) { dropsets(g, A(1)); return VOK; }
V(AllocateDescriptorSets) { IN(VkDescriptorSetAllocateInfo, c, A(1)); for (u32 i = 0; i < c.descriptor_set_count && i < 4096; i++) { u64 l = LD(c.p_set_layouts + i * 8, 8); VDsl *d = vp(g, l, VO_DSL); VSet *s; if (!d) return VERR(3); u64 h = mkh(g, VO_SET, (u32)(sizeof *s + (u32)d->total * sizeof(VDe)), (void **)&s); if (!h) return VERR(1); s->dsl = l; s->pool = c.descriptor_pool; s->n = d->total; for (int k = 0; k < d->n; k++) for (u32 j = 0; j < d->b[k].count; j++) s->d[d->b[k].first + j].type = d->b[k].type; OUT(A(2) + i * 8, h); } return VOK; }
V(FreeDescriptorSets) { for (u32 i = 0; i < (u32)A(2) && i < 4096; i++) vfree(g, LD(A(3) + i * 8, 8), VO_SET); return VOK; }
static VDe *slotof(Guest *g, u64 set, u32 bind, u32 el) { VSet *s = vp(g, set, VO_SET); VDsl *d = s ? vp(g, s->dsl, VO_DSL) : 0; if (!d) return 0; for (int i = 0; i < d->n; i++) if (d->b[i].bind == bind) { u32 k = d->b[i].first + el; return k < (u32)s->n ? &s->d[k] : 0; } return 0; }
V(UpdateDescriptorSets) {
    for (u32 i = 0; i < (u32)A(1) && i < 65536; i++) { IN(VkWriteDescriptorSet, w, A(2) + i * sizeof w); for (u32 k = 0; k < w.descriptor_count && k < 1024; k++) { VDe *e = slotof(g, w.dst_set, w.dst_binding, w.dst_array_element + k); if (!e) break; if (w.descriptor_type >= 6 && w.descriptor_type <= 9) { IN(VkDescriptorBufferInfo, b, w.p_buffer_info + k * sizeof b); e->buf = b.buffer; e->off = b.offset; e->range = b.range; } else if (w.descriptor_type <= 3 || w.descriptor_type == 10) { IN(VkDescriptorImageInfo, m, w.p_image_info + k * sizeof m); if (w.descriptor_type <= 1) e->smp = m.sampler; if (w.descriptor_type) e->view = m.image_view; } } }
    for (u32 i = 0; i < (u32)A(3) && i < 65536; i++) { IN(VkCopyDescriptorSet, c, A(4) + i * sizeof c); for (u32 k = 0; k < c.descriptor_count && k < 1024; k++) { VDe *a = slotof(g, c.src_set, c.src_binding, c.src_array_element + k), *b = slotof(g, c.dst_set, c.dst_binding, c.dst_array_element + k); if (a && b) *b = *a; } } return 0;
}
static GpSh *stage(Guest *g, Thr *t, const VkPipelineShaderStageCreateInfo *c, int st) {
    VMod *m = vp(g, c->module, VO_MOD); char e[64]; u32 sp[128]; int ns = 0; if (!m) { note(g, "a shader module is missing"); return 0; } g_s(g, t, c->p_name, e, 64);
    if (c->p_specialization_info) { IN(VkSpecializationInfo, s, c->p_specialization_info); for (u32 i = 0; i < s.map_entry_count && ns < 126; i++) { IN(VkSpecializationMapEntry, q, s.p_map_entries + i * sizeof q); u32 v = 0; if (q.size <= 4 && q.offset + q.size <= s.data_size) gin(g, s.p_data + q.offset, &v, (u32)q.size); sp[ns++] = q.constant_id; sp[ns++] = v; } }
    GpSh *s = spirv_compile(m->w, (int)m->n, st, e, sp, ns); if (!s || s->err[0]) { note(g, "a %s shader can't be used: %s", st == 0 ? "vertex" : st == 1 ? "fragment" : "compute", s ? s->err : "no memory"); gpsh_free(s); return 0; } return s;
}
static u64 mkpipe(Guest *g, Thr *t, u64 at, u64 *out) {
    IN(VkGraphicsPipelineCreateInfo, c, at); VPipe *p; u64 h = mkh(g, VO_PIPE, sizeof *p, (void **)&p); *out = 0; if (!h) return VERR(1); GpDraw *d = &p->d;
    for (u32 i = 0; i < c.stage_count && i < 5; i++) { IN(VkPipelineShaderStageCreateInfo, s, c.p_stages + i * sizeof s); int st = s.stage == 1 ? 0 : s.stage == 16 ? 1 : -1; if (st < 0) { note(g, "geometry and tessellation shaders aren't there yet"); vfree(g, h, VO_PIPE); return VERR(13); } GpSh *q = stage(g, t, &s, st); if (!q) { vfree(g, h, VO_PIPE); return VERR(13); } if (st) p->fs = q; else p->vs = q; } if (!p->vs) { vfree(g, h, VO_PIPE); return VERR(13); }
    if (c.p_dynamic_state) { IN(VkPipelineDynamicStateCreateInfo, y, c.p_dynamic_state); for (u32 i = 0; i < y.dynamic_state_count && i < 64; i++) { u32 s = (u32)LD(y.p_dynamic_states + i * 4, 4); if (s < 9) p->dyn |= 1u << s; else if (s >= 1000267000 && s <= 1000267011) p->dyn |= 1u << (10 + s - 1000267000); } }
    IN(VkPipelineVertexInputStateCreateInfo, vi, c.p_vertex_input_state); for (u32 i = 0; i < vi.vertex_binding_description_count && i < 16; i++) { IN(VkVertexInputBindingDescription, b, vi.p_vertex_binding_descriptions + i * sizeof b); if (b.binding < 16) { p->bstride[b.binding] = b.stride; p->brate[b.binding] = (u8)b.input_rate; } }
    for (u32 i = 0; i < vi.vertex_attribute_description_count && i < 32; i++) { IN(VkVertexInputAttributeDescription, a, vi.p_vertex_attribute_descriptions + i * sizeof a); GpAttr *q = &p->at[p->nat]; if (!vattr(a.format, q) || a.binding > 15) { note(g, "vertex format %u isn't there yet", a.format); vfree(g, h, VO_PIPE); return VERR(11); } q->on = 1; q->loc = (i16)a.location; q->off = a.offset; p->atb[p->nat++] = (u8)a.binding; }
    IN(VkPipelineInputAssemblyStateCreateInfo, ia, c.p_input_assembly_state); d->topo = ia.topology < 6 ? (int)ia.topology : 3; if (ia.topology > 5) note(g, "this kind of drawing (%u) isn't there yet", ia.topology); d->restart = ia.primitive_restart_enable != 0;
    IN(VkPipelineRasterizationStateCreateInfo, rs, c.p_rasterization_state); d->cull = (int)rs.cull_mode & 3; d->ccw = rs.front_face == 0; d->wire = rs.polygon_mode == 1; d->zclamp = rs.depth_clamp_enable != 0; if (rs.depth_bias_enable) { d->bias = rs.depth_bias_constant_factor; d->slope = rs.depth_bias_slope_factor; d->biasclamp = rs.depth_bias_clamp; } d->lw = rs.line_width; if (rs.rasterizer_discard_enable) { gpsh_free(p->fs); p->fs = 0; }
    IN(VkPipelineViewportStateCreateInfo, vs_, c.p_viewport_state); if (vs_.p_viewports && !(p->dyn & 1)) { IN(VkViewport, v, vs_.p_viewports); d->vx = v.x; d->vy = v.y; d->vw = v.width; d->vh = v.height; d->z0 = v.min_depth; d->z1 = v.max_depth; } if (vs_.p_scissors && !(p->dyn & 2)) { IN(VkRect2D, r, vs_.p_scissors); d->sx0 = r.offset.x; d->sy0 = r.offset.y; d->sx1 = r.offset.x + (int)r.extent.width; d->sy1 = r.offset.y + (int)r.extent.height; }
    IN(VkPipelineMultisampleStateCreateInfo, ms, c.p_multisample_state); if (ms.rasterization_samples > 1) { note(g, "several samples for each pixel aren't there yet"); vfree(g, h, VO_PIPE); return VERR(3); }
    if (c.p_depth_stencil_state) { IN(VkPipelineDepthStencilStateCreateInfo, z, c.p_depth_stencil_state); d->ztest = z.depth_test_enable != 0; d->zwrite = z.depth_write_enable != 0; d->zfunc = (int)z.depth_compare_op & 7; d->stest = z.stencil_test_enable != 0; for (int k = 0; k < 2; k++) { VkStencilOpState *o = k ? &z.back : &z.front; *(k ? &d->sb : &d->sf) = (GpSten){(u8)(o->compare_op & 7), (u8)(o->fail_op & 7), (u8)(o->depth_fail_op & 7), (u8)(o->pass_op & 7), o->reference, o->compare_mask, o->write_mask}; } }
    if (c.p_color_blend_state) { IN(VkPipelineColorBlendStateCreateInfo, b, c.p_color_blend_state); memcpy(d->bc, b.blend_constants, 16); for (u32 i = 0; i < b.attachment_count && i < 8; i++) { IN(VkPipelineColorBlendAttachmentState, a, b.p_attachments + i * sizeof a); d->bl[i] = (GpBlend){a.blend_enable != 0, (u8)(a.src_color_blend_factor % 15), (u8)(a.dst_color_blend_factor % 15), (u8)(a.color_blend_op % 5), (u8)(a.src_alpha_blend_factor % 15), (u8)(a.dst_alpha_blend_factor % 15), (u8)(a.alpha_blend_op % 5), (u8)(a.color_write_mask & 15)}; } }
    d->vs = p->vs; d->fs = p->fs; d->ps = 1; *out = h; return VOK;
}
V(CreateGraphicsPipelines) { u64 r = VOK; for (u32 i = 0; i < (u32)A(2) && i < 1024; i++) { u64 h, e = mkpipe(g, t, A(3) + i * sizeof(VkGraphicsPipelineCreateInfo), &h); OUT(A(5) + i * 8, h); if (e) r = e; } return r; }
V(CreateComputePipelines) { u64 r = VOK; for (u32 i = 0; i < (u32)A(2) && i < 1024; i++) { IN(VkComputePipelineCreateInfo, c, A(3) + i * sizeof c); VPipe *p; GpSh *s = stage(g, t, &c.stage, 2); u64 h = s ? mkh(g, VO_PIPE, sizeof *p, (void **)&p) : 0; if (h) { p->vs = s; p->compute = 1; } else { gpsh_free(s); r = VERR(13); } OUT(A(5) + i * 8, h); } return r; }
V(DestroyPipeline) { vfree(g, A(1), VO_PIPE); return 0; }
V(CreatePipelineCache) { void *p; return give(g, A(3), mkh(g, VO_CACHE, 0, &p)); }
V(DestroyPipelineCache) { vfree(g, A(1), VO_CACHE); return 0; }
V(GetPipelineCacheData) { u64 z = 0; OUT(A(2), z); return VOK; }
V(CreateRenderPass) {
    IN(VkRenderPassCreateInfo, c, A(1)); VRp *r; if (c.attachment_count > 16 || c.subpass_count > 8) return VERR(3); u64 h = mkh(g, VO_RP, sizeof *r, (void **)&r); if (!h) return VERR(1); r->nat = (int)c.attachment_count; gin(g, c.p_attachments, r->at, c.attachment_count * sizeof *r->at); r->nsub = (int)c.subpass_count;
    for (u32 i = 0; i < c.subpass_count; i++) { IN(VkSubpassDescription, s, c.p_subpasses + i * sizeof s); VSub *q = &r->sub[i]; q->z = ~0u; q->ncol = s.color_attachment_count > 8 ? 8 : (int)s.color_attachment_count; for (int k = 0; k < q->ncol; k++) { IN(VkAttachmentReference, a, s.p_color_attachments + (u32)k * sizeof a); q->col[k] = a.attachment; } if (s.p_depth_stencil_attachment) { IN(VkAttachmentReference, a, s.p_depth_stencil_attachment); q->z = a.attachment; } if (s.input_attachment_count) note(g, "input attachments aren't there yet"); } return give(g, A(3), h);
}
V(DestroyRenderPass) { vfree(g, A(1), VO_RP); return 0; }
V(CreateFramebuffer) { IN(VkFramebufferCreateInfo, c, A(1)); VFb *f; if (c.attachment_count > 16) return VERR(3); u64 h = mkh(g, VO_FB, sizeof *f, (void **)&f); if (!h) return VERR(1); f->n = (int)c.attachment_count; gin(g, c.p_attachments, f->v, c.attachment_count * 8); f->w = (int)c.width; f->h = (int)c.height; f->layers = (int)c.layers; return give(g, A(3), h); }
V(DestroyFramebuffer) { vfree(g, A(1), VO_FB); return 0; }

/* ---------------------------------------------------------------- writing commands down */
enum { C_PIPE, C_SETS, C_PUSH, C_VB, C_IB, C_VP, C_SC, C_BC, C_BIAS, C_LW, C_SREF, C_SMASK, C_SWMASK, C_BEGIN, C_NEXT, C_ENDRP, C_RENDER, C_DRAW, C_IDX, C_INDIR, C_RUN, C_RUNIND, C_B2B, C_B2T, C_T2B, C_T2T, C_BLIT, C_CLRC, C_CLRZ, C_CLRA, C_FILL, C_EXEC, C_DYN, C_NOP };
V(CreateCommandPool) { void *p; return give(g, A(3), mkh(g, VO_CPOOL, 0, &p)); }
static void eachcb(Guest *g, u64 pool, int del) { VS *s = S; for (int i = 1; i < NVO; i++) if (s->o[i].kind == VO_CB && ((VCb *)s->o[i].p)->pool == pool) { if (del) vfree(g, VH + (u64)(u32)i * 16 + ((u64)s->o[i].gen << 20), VO_CB); else cbclear(s->o[i].p); } }
V(DestroyCommandPool) { if (A(1)) eachcb(g, A(1), 1); vfree(g, A(1), VO_CPOOL); return 0; }
V(ResetCommandPool) { eachcb(g, A(1), 0); return VOK; }
V(AllocateCommandBuffers) { IN(VkCommandBufferAllocateInfo, c, A(1)); for (u32 i = 0; i < c.command_buffer_count && i < 4096; i++) { VCb *b; u64 h = mkh(g, VO_CB, sizeof *b, (void **)&b); if (!h) return VERR(1); b->pool = c.command_pool; b->second = c.level == 1; OUT(A(2) + i * 8, h); } return VOK; }
V(FreeCommandBuffers) { for (u32 i = 0; i < (u32)A(2) && i < 4096; i++) vfree(g, LD(A(3) + i * 8, 8), VO_CB); return 0; }
V(BeginCommandBuffer) { VCb *b = vp(g, A(0), VO_CB); if (!b) return VERR(3); cbclear(b); b->state = 1; return VOK; }
V(EndCommandBuffer) { VCb *b = vp(g, A(0), VO_CB); if (!b) return VERR(3); b->state = 2; return VOK; }
V(ResetCommandBuffer) { VCb *b = vp(g, A(0), VO_CB); if (b) cbclear(b); return VOK; }
static VCmd *cmd(Guest *g, Thr *t, int op, u32 blob) {
    static VCmd none; VCb *b = vp(g, A(0), VO_CB); memset(&none, 0, sizeof none); none.op = C_NOP; if (!b || b->state != 1) return &none; if (b->n == b->cap) { int n = b->cap ? b->cap * 2 : 64; VCmd *q = n <= 1 << 20 ? kmalloc((u32)n * sizeof *q) : 0; if (!q) { note(g, "too many commands"); return &none; } if (b->c) memcpy(q, b->c, (u32)b->n * sizeof *q); kfree(b->c); b->c = q; b->cap = n; }
    VCmd *c = &b->c[b->n++]; memset(c, 0, sizeof *c); c->op = (u16)op; if (blob) { c->b = kmalloc(blob); if (!c->b) { c->op = C_NOP; return &none; } memset(c->b, 0, blob); } return c;
}
#define CMD(o_, blob) VCmd *c = cmd(g, t, o_, blob); if (c->op == C_NOP) return 0
#define FX(i) t->c.x[i].f[0]
V(CmdBindPipeline) { CMD(C_PIPE, 0); c->a[0] = (u32)A(1); c->q[0] = A(2); return 0; }
V(CmdBindDescriptorSets) { u32 f = (u32)A(3), n = (u32)A(4), nd = (u32)A(6); if (f > 7 || n > 8 - f || nd > 64) return 0; CMD(C_SETS, n * 8 + nd * 4 + 8); c->a[0] = (u32)A(1); c->a[1] = f; c->a[2] = n; c->a[3] = nd; gin(g, A(5), c->b, n * 8); if (nd) gin(g, A(7), c->b + n * 8, nd * 4); return 0; }
V(CmdPushConstants) { u32 o = (u32)A(3), n = (u32)A(4); if (o > 256 || n > 256 - o || !n) return 0; CMD(C_PUSH, n); c->a[0] = o; c->a[1] = n; gin(g, A(5), c->b, n); return 0; }
static u64 vbufs(Guest *g, Thr *t, u64 sz, u64 st) { u32 f = (u32)A(1), n = (u32)A(2); if (f > 15 || n > 16 - f || !n) return 0; CMD(C_VB, n * 32); c->a[0] = f; c->a[1] = n; gin(g, A(3), c->b, n * 8); gin(g, A(4), c->b + n * 8, n * 8); if (sz) gin(g, sz, c->b + n * 16, n * 8); else memset(c->b + n * 16, 255, n * 8); if (st) gin(g, st, c->b + n * 24, n * 8); else memset(c->b + n * 24, 255, n * 8); return 0; }
V(CmdBindVertexBuffers) { return vbufs(g, t, 0, 0); }
V(CmdBindVertexBuffers2) { return vbufs(g, t, A(5), A(6)); }
V(CmdBindIndexBuffer) { CMD(C_IB, 0); c->q[0] = A(1); c->q[1] = A(2); c->a[0] = (u32)A(3) == 1 ? 4 : (u32)A(3) == 1000265000 ? 1 : 2; return 0; }
V(CmdSetViewport) { if ((u32)A(1)) return 0; CMD(C_VP, sizeof(VkViewport)); gin(g, A(3), c->b, sizeof(VkViewport)); return 0; }
V(CmdSetViewportWithCount) { CMD(C_VP, sizeof(VkViewport)); gin(g, A(2), c->b, sizeof(VkViewport)); return 0; }
V(CmdSetScissor) { if ((u32)A(1)) return 0; CMD(C_SC, sizeof(VkRect2D)); gin(g, A(3), c->b, sizeof(VkRect2D)); return 0; }
V(CmdSetScissorWithCount) { CMD(C_SC, sizeof(VkRect2D)); gin(g, A(2), c->b, sizeof(VkRect2D)); return 0; }
V(CmdSetBlendConstants) { CMD(C_BC, 16); gin(g, A(1), c->b, 16); return 0; }
V(CmdSetDepthBias) { float f[3] = {FX(1), FX(2), FX(3)}; CMD(C_BIAS, 0); memcpy(c->a, f, 12); return 0; }
V(CmdSetLineWidth) { float f = FX(1); CMD(C_LW, 0); memcpy(c->a, &f, 4); return 0; }
V(CmdSetStencilReference) { CMD(C_SREF, 0); c->a[0] = (u32)A(1); c->a[1] = (u32)A(2); return 0; }
V(CmdSetStencilCompareMask) { CMD(C_SMASK, 0); c->a[0] = (u32)A(1); c->a[1] = (u32)A(2); return 0; }
V(CmdSetStencilWriteMask) { CMD(C_SWMASK, 0); c->a[0] = (u32)A(1); c->a[1] = (u32)A(2); return 0; }
#define DY(n, k) V(n) { CMD(C_DYN, 0); c->a[0] = k; c->a[1] = (u32)A(1); return 0; }
DY(CmdSetCullMode, 0) DY(CmdSetFrontFace, 1) DY(CmdSetPrimitiveTopology, 2) DY(CmdSetDepthTestEnable, 6) DY(CmdSetDepthWriteEnable, 7) DY(CmdSetDepthCompareOp, 8) DY(CmdSetStencilTestEnable, 10)
V(CmdBeginRenderPass) { IN(VkRenderPassBeginInfo, b, A(1)); u32 n = b.clear_value_count > 16 ? 16 : b.clear_value_count; CMD(C_BEGIN, 16 * sizeof(VkClearValue)); c->q[0] = b.render_pass; c->q[1] = b.framebuffer; memcpy(c->a, &b.render_area, 16); if (n) gin(g, b.p_clear_values, c->b, n * sizeof(VkClearValue)); return 0; }
V(CmdNextSubpass) { CMD(C_NEXT, 0); (void)c; return 0; }
V(CmdEndRenderPass) { CMD(C_ENDRP, 0); (void)c; return 0; }
typedef struct { int n; VkRenderingAttachmentInfo a[10]; } VRend;
V(CmdBeginRendering) { IN(VkRenderingInfo, r, A(1)); CMD(C_RENDER, sizeof(VRend)); VRend *q = (VRend *)(void *)c->b; memcpy(c->a, &r.render_area, 16); c->a[4] = r.flags; q->n = r.color_attachment_count > 8 ? 8 : (int)r.color_attachment_count; for (int i = 0; i < q->n; i++) gin(g, r.p_color_attachments + (u32)i * sizeof q->a[0], &q->a[i], sizeof q->a[0]); if (r.p_depth_attachment) gin(g, r.p_depth_attachment, &q->a[8], sizeof q->a[0]); if (r.p_stencil_attachment) gin(g, r.p_stencil_attachment, &q->a[9], sizeof q->a[0]); return 0; }
V(CmdDraw) { CMD(C_DRAW, 0); for (int i = 0; i < 4; i++) c->a[i] = (u32)A(1 + i); return 0; }
V(CmdDrawIndexed) { CMD(C_IDX, 0); for (int i = 0; i < 5; i++) c->a[i] = (u32)A(1 + i); return 0; }
V(CmdDrawIndirect) { CMD(C_INDIR, 0); c->q[0] = A(1); c->q[1] = A(2); c->a[0] = (u32)A(3); c->a[1] = (u32)A(4); return 0; }
V(CmdDrawIndexedIndirect) { CMD(C_INDIR, 0); c->q[0] = A(1); c->q[1] = A(2); c->a[0] = (u32)A(3); c->a[1] = (u32)A(4); c->a[2] = 1; return 0; }
V(CmdDispatch) { CMD(C_RUN, 0); for (int i = 0; i < 3; i++) c->a[i] = (u32)A(1 + i); return 0; }
V(CmdDispatchBase) { CMD(C_RUN, 0); for (int i = 0; i < 3; i++) { c->a[3 + i] = (u32)A(1 + i); c->a[i] = (u32)A(4 + i); } return 0; }
V(CmdDispatchIndirect) { CMD(C_RUNIND, 0); c->q[0] = A(1); c->q[1] = A(2); return 0; }
static u64 copies(Guest *g, Thr *t, int op, u64 a, u64 b, u32 n, u64 p, u32 z, u32 filter) { if (!n || n > 4096) return 0; CMD(op, n * z); c->q[0] = a; c->q[1] = b; c->a[0] = n; c->a[1] = filter; gin(g, p, c->b, n * z); return 0; }
V(CmdCopyBuffer) { return copies(g, t, C_B2B, A(1), A(2), (u32)A(3), A(4), sizeof(VkBufferCopy), 0); }
V(CmdCopyBufferToImage) { return copies(g, t, C_B2T, A(1), A(2), (u32)A(4), A(5), sizeof(VkBufferImageCopy), 0); }
V(CmdCopyImageToBuffer) { return copies(g, t, C_T2B, A(1), A(3), (u32)A(4), A(5), sizeof(VkBufferImageCopy), 0); }
V(CmdCopyImage) { return copies(g, t, C_T2T, A(1), A(3), (u32)A(5), A(6), sizeof(VkImageCopy), 0); }
V(CmdBlitImage) { return copies(g, t, C_BLIT, A(1), A(3), (u32)A(5), A(6), sizeof(VkImageBlit), (u32)A(7)); }
V(CmdClearColorImage) { u32 n = (u32)A(4); if (n > 64) return 0; CMD(C_CLRC, 16 + n * sizeof(VkImageSubresourceRange)); c->q[0] = A(1); c->a[0] = n; gin(g, A(3), c->b, 16); gin(g, A(5), c->b + 16, n * sizeof(VkImageSubresourceRange)); return 0; }
V(CmdClearDepthStencilImage) { u32 n = (u32)A(4); if (n > 64) return 0; CMD(C_CLRZ, 16 + n * sizeof(VkImageSubresourceRange)); c->q[0] = A(1); c->a[0] = n; gin(g, A(3), c->b, 8); gin(g, A(5), c->b + 16, n * sizeof(VkImageSubresourceRange)); return 0; }
V(CmdClearAttachments) { u32 n = (u32)A(1), m = (u32)A(3); if (!n || !m || n > 16 || m > 256) return 0; CMD(C_CLRA, n * sizeof(VkClearAttachment) + m * sizeof(VkClearRect)); c->a[0] = n; c->a[1] = m; gin(g, A(2), c->b, n * sizeof(VkClearAttachment)); gin(g, A(4), c->b + n * sizeof(VkClearAttachment), m * sizeof(VkClearRect)); return 0; }
V(CmdFillBuffer) { CMD(C_FILL, 0); c->q[0] = A(1); c->q[1] = A(2); c->q[2] = A(3); c->a[0] = (u32)A(4); return 0; }
V(CmdUpdateBuffer) { u64 n = A(3); if (n > 65536 || !n) return 0; CMD(C_FILL, (u32)n); c->q[0] = A(1); c->q[1] = A(2); c->q[2] = n; gin(g, A(4), c->b, (u32)n); return 0; }
V(CmdExecuteCommands) { u32 n = (u32)A(1); if (n > 1024) return 0; for (u32 i = 0; i < n; i++) { u64 h = LD(A(2) + i * 8, 8); CMD(C_EXEC, 0); c->q[0] = h; } return 0; }

/* ---------------------------------------------------------------- doing them */
static u8 *bufp(Guest *g, u64 h, u64 *n) {                        /* a buffer as the engine sees it, brought up to date once for every piece of work */
    VBuf *b = vp(g, h, VO_BUF); VMem *m = b ? vp(g, b->mem, VO_MEM) : 0; *n = 0; if (!m || !mhost(m) || b->off > m->n || b->n > m->n - b->off) return 0; if (m->map && b->ser != S->ser) sp_get(&g->sp, ((m->map + 4095) & ~4095ull) + b->off, m->h + b->off, b->n); b->ser = S->ser; *n = b->n; return m->h + b->off;
}
static void wrote(Guest *g, u64 h) { VS *s = S; for (int i = 0; i < s->nwr; i++) if (s->written[i] == h) return; if (s->nwr < 256) s->written[s->nwr++] = h; }
static VImg *imgp(Guest *g, u64 h, int wr) { VImg *m = vp(g, h, VO_IMG); if (m && m->linear) { VMem *e = vp(g, m->mem, VO_MEM); if (e && mhost(e) && m->off <= e->n && m->t.bytes <= e->n - m->off) { if (e->map && !wr) sp_get(&g->sp, ((e->map + 4095) & ~4095ull) + m->off, e->h + m->off, m->t.bytes); if (!wr) memcpy(m->t.px, e->h + m->off, m->t.bytes); else wrote(g, h); } } return m; }
static void writeback(Guest *g) {                                /* what was written into memory that the program looks at */
    VS *s = S; for (int i = 0; i < s->nwr; i++) { VBuf *b = vp(g, s->written[i], VO_BUF); if (b) { VMem *m = vp(g, b->mem, VO_MEM); if (m && m->map && m->h) sp_put(&g->sp, ((m->map + 4095) & ~4095ull) + b->off, m->h + b->off, b->n); continue; } VImg *q = vp(g, s->written[i], VO_IMG); VMem *m = q ? vp(g, q->mem, VO_MEM) : 0; if (m && mhost(m) && m->n >= q->off + q->t.bytes) { memcpy(m->h + q->off, q->t.px, q->t.bytes); if (m->map) sp_put(&g->sp, ((m->map + 4095) & ~4095ull) + q->off, m->h + q->off, q->t.bytes); } } s->nwr = 0;
}
static void binds(Guest *g, const GpSh *s, GpBind *b, int bp) {
    VS *v = S; VSt *q = &v->st; memset(b->buf, 0, sizeof b->buf); memset(b->tex, 0, sizeof b->tex); memset(b->smp, 0, sizeof b->smp);
    for (int i = 0; i < s->nres; i++) { const Gres *r = &s->res[i]; if (r->kind == GR_PUSH) { b->buf[r->slot] = (GpBuf){q->push, 256}; continue; } if (r->set < 0 || r->set > 7) continue; u64 sh = q->set[bp][r->set]; VSet *st = vp(g, sh, VO_SET); VDsl *d = st ? vp(g, st->dsl, VO_DSL) : 0; if (!d) continue; int dy = 0; for (int k = 0; k < d->n && d->b[k].bind < (u32)r->bind; k++) if (d->b[k].type == 8 || d->b[k].type == 9) dy += (int)d->b[k].count;
        for (int k = 0; k < r->count && r->slot + k < GP_FIX; k++) { VDe *e = slotof(g, sh, (u32)r->bind, (u32)k); if (!e) break; int sl = r->slot + k;
            if (r->kind == GR_UBO || r->kind == GR_SSBO) { u64 n, off = e->off; u8 *p = bufp(g, e->buf, &n); if (e->type >= 8 && e->type <= 9 && dy + k < 8) off += q->dyo[bp][r->set][dy + k]; if (!p || off > n) continue; n -= off; if (e->range < n) n = e->range; b->buf[sl] = (GpBuf){p + off, n}; if (r->kind == GR_SSBO && s->writes) wrote(g, e->buf); }
            else { if (r->kind != GR_SMP) { VView *w = vp(g, e->view, VO_VIEW); if (w && imgp(g, w->img, 0)) { b->tex[sl] = &w->t; if (r->kind == GR_IMG && s->writes) imgp(g, w->img, 1); } } if (r->kind != GR_IMG) { const GpSmp *m = vp(g, e->smp, VO_SMP); if (m) b->smp[sl] = m; } } } }
}
static void target(Guest *g, VSt *q, int i, u64 view, int depth) { VView *w = vp(g, view, VO_VIEW); if (!w || !vp(g, w->img, VO_IMG)) return; imgp(g, w->img, 1); if (!depth) { q->ct[i] = &w->t; q->cl[i] = 0; } else { q->zt_ = w->t.fmt == GF_D32F ? &w->t : 0; q->st_ = w->st.px ? &w->st : w->t.fmt == GF_S8 ? &w->t : 0; q->zl = 0; } }
static void clr(GpTex *x, int layer, const VkClearValue *v, int depth, const VkRect2D *r) { float f[4] = {0, 0, 0, 0}; if (depth == 1) f[0] = v->depth_stencil.depth; else if (depth == 2) memcpy(f, &v->depth_stencil.stencil, 4); else memcpy(f, v, 16); if (x) gp_clear(x, 0, layer, f, 15, r->offset.x, r->offset.y, r->offset.x + (int)r->extent.width, r->offset.y + (int)r->extent.height); }
static void subpass(Guest *g, VSt *q, int k, u32 *seen) {
    VRp *r = vp(g, q->rp, VO_RP); VFb *f = vp(g, q->fb, VO_FB); memset(q->ct, 0, sizeof q->ct); q->zt_ = q->st_ = 0; q->nct = 0; q->sub = k; if (!r || !f || k >= r->nsub) return; VSub *s = &r->sub[k]; q->nct = s->ncol;
    for (int i = 0; i < s->ncol; i++) { u32 a = s->col[i]; if (a >= (u32)f->n || a >= (u32)r->nat) continue; target(g, q, i, f->v[a], 0); if (!(*seen >> a & 1) && r->at[a].load_op == 1) clr(q->ct[i], 0, &q->clr[a], 0, &q->area); *seen |= 1u << a; } if (s->z < (u32)f->n && s->z < (u32)r->nat) { target(g, q, 0, f->v[s->z], 1); if (!(*seen >> s->z & 1)) { if (r->at[s->z].load_op == 1) clr(q->zt_, 0, &q->clr[s->z], 1, &q->area); if (r->at[s->z].stencil_load_op == 1) clr(q->st_, 0, &q->clr[s->z], 2, &q->area); } *seen |= 1u << s->z; }
}
static void draw(Guest *g, u32 count, u32 inst, u32 first, int bv, u32 bi, int indexed) {
    VS *v = S; VSt *q = &v->st; VPipe *p = vp(g, q->pipe, VO_PIPE); static GpDraw d; char err[256]; if (!p || p->compute || !q->active) { note(g, "a drawing without a pipeline"); return; } if (count > 50000000 || inst > 10000000) return; d = p->d; binds(g, p->vs, &v->vb, 0); d.vb = &v->vb; if (p->fs) { binds(g, p->fs, &v->fb, 0); d.fb = &v->fb; }
    for (int i = 0; i < p->nat; i++) { d.at[i] = p->at[i]; int b = p->atb[i]; u64 n; u8 *h = bufp(g, q->vb[b], &n); d.at[i].stride = q->vstr[b] != ~0ull ? (u32)q->vstr[b] : p->bstride[b]; d.at[i].step = p->brate[b]; if (h && q->voff[b] <= n) { d.at[i].buf = h + q->voff[b]; d.at[i].blen = n - q->voff[b]; } } d.nat = p->nat; d.first = (int)first; d.count = (int)count; d.ninst = (int)inst; d.basei = (int)bi; d.basev = bv;
    if (indexed) { u64 n; u8 *h = bufp(g, q->ib, &n); if (!h || q->ioff > n) { note(g, "an index buffer is missing"); return; } d.idx = h + q->ioff; d.ilen = n - q->ioff; d.isz = q->isz; } else d.restart = 0;
    if (p->dyn & 1 || p->dyn >> 13 & 1) { d.vx = q->vp.x; d.vy = q->vp.y; d.vw = q->vp.width; d.vh = q->vp.height; d.z0 = q->vp.min_depth; d.z1 = q->vp.max_depth; } if (p->dyn & 2 || p->dyn >> 14 & 1) { d.sx0 = q->sc.offset.x; d.sy0 = q->sc.offset.y; d.sx1 = q->sc.offset.x + (int)q->sc.extent.width; d.sy1 = q->sc.offset.y + (int)q->sc.extent.height; }
    if (p->dyn & 4) d.lw = q->lw; if (p->dyn & 8) { d.bias = q->bias; d.biasclamp = q->bclamp; d.slope = q->slope; } if (p->dyn & 16) memcpy(d.bc, q->bc, 16); if (p->dyn & 64) { d.sf.rmask = q->smask[0]; d.sb.rmask = q->smask[1]; } if (p->dyn & 128) { d.sf.wmask = q->swmask[0]; d.sb.wmask = q->swmask[1]; } if (p->dyn & 256) { d.sf.ref = q->sref[0]; d.sb.ref = q->sref[1]; }
    if (p->dyn >> 10 & 1) d.cull = (int)q->cull & 3; if (p->dyn >> 11 & 1) d.ccw = q->ff == 0; if (p->dyn >> 12 & 1 && q->topo < 6) d.topo = (int)q->topo; if (p->dyn >> 16 & 1) d.ztest = q->zt != 0; if (p->dyn >> 17 & 1) d.zwrite = q->zw != 0; if (p->dyn >> 18 & 1) d.zfunc = (int)q->zf & 7; if (p->dyn >> 20 & 1) d.stest = q->stest != 0;
    d.ncol = q->nct; for (int i = 0; i < q->nct; i++) d.col[i] = q->ct[i]; d.z = q->zt_; d.st = q->st_; if (!d.z) d.ztest = 0; if (!d.st) d.stest = 0; int ax = q->area.offset.x, ay = q->area.offset.y; if (d.sx0 < ax) d.sx0 = ax; if (d.sy0 < ay) d.sy0 = ay; if (d.sx1 > ax + (int)q->area.extent.width) d.sx1 = ax + (int)q->area.extent.width; if (d.sy1 > ay + (int)q->area.extent.height) d.sy1 = ay + (int)q->area.extent.height; d.end = plat_ns() + 3000000000ull; if (!gp_draw(&d, err)) note(g, "%s", err);
}
static void cpreg(Guest *g, const VkBufferImageCopy *r, u64 buf, u64 img, int out) {
    u64 n; u8 *h = bufp(g, buf, &n); VImg *m = imgp(g, img, 0); if (!h || !m) return; GpTex *x = r->image_subresource.aspect_mask == 4 && m->st.px ? &m->st : &m->t; int lv = (int)r->image_subresource.mip_level, bk = gf_block(x->fmt), z = bk ? bk : gf_size(x->fmt), q = bk ? 4 : 1, half = m->vf == 124; if (lv < 0 || lv >= x->levels) return;
    int X = r->image_offset.x, Y = r->image_offset.y, Z = r->image_offset.z, W_ = (int)r->image_extent.width, H_ = (int)r->image_extent.height, D_ = (int)r->image_extent.depth, L = (int)r->image_subresource.layer_count, B = (int)r->image_subresource.base_array_layer; if (L < 0) L = x->layers - B; if (X < 0 || Y < 0 || Z < 0 || W_ < 1 || H_ < 1 || D_ < 1 || B < 0 || L < 1 || X > gt_w(x, lv) - W_ || Y > gt_h(x, lv) - H_ || Z > gt_d(x, lv) - D_ || B > x->layers - L || X % q || Y % q) { note(g, "a copy reaches outside of a picture"); return; } if (half) { note(g, "copying 16-bit depth isn't there yet"); return; }
    u64 rw = r->buffer_row_length ? r->buffer_row_length : (u32)W_, rh = r->buffer_image_height ? r->buffer_image_height : (u32)H_, pitch = (rw + (u32)q - 1) / (u32)q * (u32)z, slice = pitch * ((rh + (u32)q - 1) / (u32)q); u32 row = (u32)(W_ + q - 1) / (u32)q * (u32)z;
    for (int l = 0; l < L * D_; l++) for (int y = 0; y < (H_ + q - 1) / q; y++) { u64 at = r->buffer_offset + (u64)(u32)l * slice + (u64)(u32)y * pitch; if (at > n || row > n - at) return; u8 *p = gt_at(x, lv, L > 1 ? B + l : B + Z + l) + (u32)(Y / q + y) * gt_pitch(x, lv) + (u32)(X / q) * (u32)z; if (out) memcpy(h + at, p, row); else memcpy(p, h + at, row); }
    if (out) wrote(g, buf); else imgp(g, img, 1);
}
static void blit(Guest *g, const VkImageBlit *b, u64 sh, u64 dh, int smooth) {
    VImg *s = imgp(g, sh, 0), *d = imgp(g, dh, 0); if (!s || !d) return; GpTex *a = &s->t, *c = &d->t; int sl = (int)b->src_subresource.mip_level, dl = (int)b->dst_subresource.mip_level; if (sl >= a->levels || dl >= c->levels || !gf_size(a->fmt) || !gf_size(c->fmt)) return; int sw = gt_w(a, sl), sh_ = gt_h(a, sl), dw = gt_w(c, dl), dh_ = gt_h(c, dl), L = (int)b->dst_subresource.layer_count; float sx0 = (float)b->src_offsets[0].x, sy0 = (float)b->src_offsets[0].y, sx1 = (float)b->src_offsets[1].x, sy1 = (float)b->src_offsets[1].y; int dx0 = b->dst_offsets[0].x, dy0 = b->dst_offsets[0].y, dx1 = b->dst_offsets[1].x, dy1 = b->dst_offsets[1].y; if (dx0 == dx1 || dy0 == dy1) return; int xa = dx0 < dx1 ? dx0 : dx1, xb = dx0 < dx1 ? dx1 : dx0, ya = dy0 < dy1 ? dy0 : dy1, yb = dy0 < dy1 ? dy1 : dy0; if (xa < 0 || ya < 0 || xb > dw || yb > dh_) return; int za = gf_size(a->fmt), zc = gf_size(c->fmt);
    for (int l = 0; l < L; l++) { int A_ = (int)b->src_subresource.base_array_layer + l, B_ = (int)b->dst_subresource.base_array_layer + l; if (A_ >= a->layers || B_ >= c->layers) return; const u8 *P = gt_at(a, sl, A_); u8 *Q = gt_at(c, dl, B_);
        for (int y = ya; y < yb; y++) for (int x = xa; x < xb; x++) { float u = sx0 + ((float)x + .5f - (float)dx0) * (sx1 - sx0) / (float)(dx1 - dx0), v = sy0 + ((float)y + .5f - (float)dy0) * (sy1 - sy0) / (float)(dy1 - dy0); float o[4] = {0, 0, 0, 0}; Rg r[4]; if (!smooth) { int X = (int)u, Y = (int)v; X = X < 0 ? 0 : X >= sw ? sw - 1 : X; Y = Y < 0 ? 0 : Y >= sh_ ? sh_ - 1 : Y; gf_load(a->fmt, P + (u32)(Y * sw + X) * (u32)za, r, 0); for (int k = 0; k < 4; k++) o[k] = r[k].F[0]; } else { u -= .5f; v -= .5f; int X = (int)(u + 1) - 1, Y = (int)(v + 1) - 1; float fu = u - (float)X, fv = v - (float)Y; for (int j = 0; j < 4; j++) { int xx = X + (j & 1), yy = Y + (j >> 1); xx = xx < 0 ? 0 : xx >= sw ? sw - 1 : xx; yy = yy < 0 ? 0 : yy >= sh_ ? sh_ - 1 : yy; gf_load(a->fmt, P + (u32)(yy * sw + xx) * (u32)za, r, 0); float w = (j & 1 ? fu : 1 - fu) * (j >> 1 ? fv : 1 - fv); for (int k = 0; k < 4; k++) o[k] += r[k].F[0] * w; } } gf_store(c->fmt, Q + (u32)(y * dw + x) * (u32)zc, o); } } imgp(g, dh, 1);
}
static void ranges(Guest *g, u64 img, const u8 *b, u32 n, int depth) { VImg *m = imgp(g, img, 0); if (!m) return; const VkImageSubresourceRange *r = (const VkImageSubresourceRange *)(const void *)(b + 16); float f[4], s[4] = {0, 0, 0, 0}; memcpy(f, b, 16); if (depth) { memcpy(s, b + 4, 4); f[1] = f[2] = f[3] = 0; } for (u32 i = 0; i < n; i++) { u32 nl = r[i].level_count == ~0u ? (u32)m->t.levels : r[i].level_count, na = r[i].layer_count == ~0u ? (u32)(m->t.layers * m->t.d) : r[i].layer_count; for (u32 l = 0; l < nl && r[i].base_mip_level + l < (u32)m->t.levels; l++) for (u32 a = 0; a < na && r[i].base_array_layer + a < (u32)(m->t.layers * gt_d(&m->t, (int)(r[i].base_mip_level + l))); a++) { if (!depth || r[i].aspect_mask & 2) gp_clear(&m->t, (int)(r[i].base_mip_level + l), (int)(r[i].base_array_layer + a), f, 15, 0, 0, 1 << 20, 1 << 20); if (depth && r[i].aspect_mask & 4 && m->st.px && !l) gp_clear(&m->st, 0, (int)(r[i].base_array_layer + a), s, 15, 0, 0, 1 << 20, 1 << 20); } } imgp(g, img, 1); }
static u32 seen_;
static void doit(Guest *g, VCmd *c) {
    VS *v = S; VSt *q = &v->st; char err[256];
    switch (c->op) {
    case C_PIPE: if (c->a[0] == 1) q->cpipe = c->q[0]; else q->pipe = c->q[0]; return;
    case C_SETS: { int bp = c->a[0] == 1; const u64 *s = (const u64 *)(const void *)c->b; const u32 *dy = (const u32 *)(const void *)(c->b + c->a[2] * 8); u32 at = 0; for (u32 i = 0; i < c->a[2]; i++) { u32 k = c->a[1] + i; q->set[bp][k] = s[i]; VSet *x = vp(g, s[i], VO_SET); VDsl *d = x ? vp(g, x->dsl, VO_DSL) : 0; int n = 0; for (int j = 0; d && j < d->n; j++) if (d->b[j].type == 8 || d->b[j].type == 9) for (u32 e = 0; e < d->b[j].count; e++) { u32 o = at < c->a[3] ? dy[at] : 0; at++; if (n < 8) q->dyo[bp][k][n++] = o; } } return; }
    case C_PUSH: memcpy(q->push + c->a[0], c->b, c->a[1]); return; case C_VB: { const u64 *p = (const u64 *)(const void *)c->b; u32 n = c->a[1]; for (u32 i = 0; i < n; i++) { u32 k = c->a[0] + i; q->vb[k] = p[i]; q->voff[k] = p[n + i]; q->vsize[k] = p[2 * n + i]; q->vstr[k] = p[3 * n + i]; } return; } case C_IB: q->ib = c->q[0]; q->ioff = c->q[1]; q->isz = (int)c->a[0]; return;
    case C_VP: memcpy(&q->vp, c->b, sizeof q->vp); return; case C_SC: memcpy(&q->sc, c->b, sizeof q->sc); return; case C_BC: memcpy(q->bc, c->b, 16); return; case C_BIAS: { float f[3]; memcpy(f, c->a, 12); q->bias = f[0]; q->bclamp = f[1]; q->slope = f[2]; return; } case C_LW: memcpy(&q->lw, c->a, 4); return;
    case C_SREF: case C_SMASK: case C_SWMASK: { u32 *w = c->op == C_SREF ? q->sref : c->op == C_SMASK ? q->smask : q->swmask; if (c->a[0] & 1) w[0] = c->a[1]; if (c->a[0] & 2) w[1] = c->a[1]; return; } case C_DYN: { u32 x = c->a[1]; switch (c->a[0]) { case 0: q->cull = x; break; case 1: q->ff = x; break; case 2: q->topo = x; break; case 6: q->zt = x; break; case 7: q->zw = x; break; case 8: q->zf = x; break; case 10: q->stest = x; break; } return; }
    case C_BEGIN: q->rp = c->q[0]; q->fb = c->q[1]; memcpy(&q->area, c->a, 16); memcpy(q->clr, c->b, sizeof q->clr); q->active = 1; seen_ = 0; subpass(g, q, 0, &seen_); return; case C_NEXT: subpass(g, q, q->sub + 1, &seen_); return; case C_ENDRP: q->active = 0; return;
    case C_RENDER: { VRend *r = (VRend *)(void *)c->b; memcpy(&q->area, c->a, 16); q->active = 1; memset(q->ct, 0, sizeof q->ct); q->zt_ = q->st_ = 0; q->nct = r->n; int resume = c->a[4] & 4; for (int i = 0; i < r->n; i++) { target(g, q, i, r->a[i].image_view, 0); if (r->a[i].load_op == 1 && !resume) clr(q->ct[i], 0, &r->a[i].clear_value, 0, &q->area); } if (r->a[8].image_view) { target(g, q, 0, r->a[8].image_view, 1); if (r->a[8].load_op == 1 && !resume) clr(q->zt_, 0, &r->a[8].clear_value, 1, &q->area); } if (r->a[9].image_view) { GpTex *z = q->zt_; target(g, q, 0, r->a[9].image_view, 1); if (!r->a[8].image_view) q->zt_ = 0; else q->zt_ = z; if (r->a[9].load_op == 1 && !resume) clr(q->st_, 0, &r->a[9].clear_value, 2, &q->area); } else q->st_ = 0; return; }
    case C_DRAW: draw(g, c->a[0], c->a[1], c->a[2], 0, c->a[3], 0); return; case C_IDX: draw(g, c->a[0], c->a[1], c->a[2], (int)c->a[3], c->a[4], 1); return;
    case C_INDIR: { u64 n; u8 *h = bufp(g, c->q[0], &n); u32 z = c->a[2] ? 20 : 16; for (u32 i = 0; h && i < c->a[0]; i++) { u64 at = c->q[1] + (u64)i * c->a[1]; u32 w[5] = {0}; if (at > n || z > n - at) return; memcpy(w, h + at, z); if (c->a[2]) draw(g, w[0], w[1], w[2], (int)w[3], w[4], 1); else draw(g, w[0], w[1], w[2], 0, w[3], 0); } return; }
    case C_RUN: case C_RUNIND: { VPipe *p = vp(g, q->cpipe, VO_PIPE); u32 G[3] = {c->a[0], c->a[1], c->a[2]}, B[3] = {c->a[3], c->a[4], c->a[5]}; if (!p || !p->compute) { note(g, "a calculation without a pipeline"); return; } if (c->op == C_RUNIND) { u64 n; u8 *h = bufp(g, c->q[0], &n); if (!h || c->q[1] > n || n - c->q[1] < 12) return; memcpy(G, h + c->q[1], 12); B[0] = B[1] = B[2] = 0; } binds(g, p->vs, &v->vb, 1); if (!gp_compute(p->vs, &v->vb, G, B, plat_ns() + 3000000000ull, err)) note(g, "%s", err); return; }
    case C_B2B: { u64 n, m; u8 *a = bufp(g, c->q[0], &n), *b = bufp(g, c->q[1], &m); const VkBufferCopy *r = (const VkBufferCopy *)(const void *)c->b; for (u32 i = 0; a && b && i < c->a[0]; i++) if (r[i].src_offset <= n && r[i].size <= n - r[i].src_offset && r[i].dst_offset <= m && r[i].size <= m - r[i].dst_offset) memmove(b + r[i].dst_offset, a + r[i].src_offset, r[i].size); wrote(g, c->q[1]); return; }
    case C_B2T: for (u32 i = 0; i < c->a[0]; i++) cpreg(g, (const VkBufferImageCopy *)(const void *)c->b + i, c->q[0], c->q[1], 0); return; case C_T2B: for (u32 i = 0; i < c->a[0]; i++) cpreg(g, (const VkBufferImageCopy *)(const void *)c->b + i, c->q[1], c->q[0], 1); return;
    case C_T2T: { VImg *a = imgp(g, c->q[0], 0), *b = imgp(g, c->q[1], 0); const VkImageCopy *r = (const VkImageCopy *)(const void *)c->b; if (!a || !b || gf_size(a->t.fmt) != gf_size(b->t.fmt) || !gf_size(a->t.fmt)) { note(g, "copying between these pictures isn't there yet"); return; } int z = gf_size(a->t.fmt); for (u32 i = 0; i < c->a[0]; i++, r++) { int s = (int)r->src_subresource.mip_level, d = (int)r->dst_subresource.mip_level, w = (int)r->extent.width, h = (int)r->extent.height, L = (int)(r->src_subresource.layer_count > r->extent.depth ? r->src_subresource.layer_count : r->extent.depth); if (s >= a->t.levels || d >= b->t.levels || w < 1 || h < 1 || r->src_offset.x < 0 || r->src_offset.y < 0 || r->dst_offset.x < 0 || r->dst_offset.y < 0 || r->src_offset.x > gt_w(&a->t, s) - w || r->src_offset.y > gt_h(&a->t, s) - h || r->dst_offset.x > gt_w(&b->t, d) - w || r->dst_offset.y > gt_h(&b->t, d) - h) { note(g, "a copy reaches outside of a picture"); continue; } for (int l = 0; l < L; l++) { int A_ = (int)r->src_subresource.base_array_layer + r->src_offset.z + l, B_ = (int)r->dst_subresource.base_array_layer + r->dst_offset.z + l; if (A_ < 0 || B_ < 0 || A_ >= a->t.layers * gt_d(&a->t, s) || B_ >= b->t.layers * gt_d(&b->t, d)) break; for (int y = 0; y < h; y++) memmove(gt_at(&b->t, d, B_) + (u32)((r->dst_offset.y + y) * gt_w(&b->t, d) + r->dst_offset.x) * (u32)z, gt_at(&a->t, s, A_) + (u32)((r->src_offset.y + y) * gt_w(&a->t, s) + r->src_offset.x) * (u32)z, (u32)(w * z)); } } imgp(g, c->q[1], 1); return; }
    case C_BLIT: for (u32 i = 0; i < c->a[0]; i++) blit(g, (const VkImageBlit *)(const void *)c->b + i, c->q[0], c->q[1], c->a[1] == 1); return; case C_CLRC: ranges(g, c->q[0], c->b, c->a[0], 0); return; case C_CLRZ: ranges(g, c->q[0], c->b, c->a[0], 1); return;
    case C_CLRA: { const VkClearAttachment *a = (const VkClearAttachment *)(const void *)c->b; const VkClearRect *r = (const VkClearRect *)(const void *)(c->b + c->a[0] * sizeof *a); for (u32 i = 0; i < c->a[0]; i++) for (u32 k = 0; k < c->a[1]; k++) { if (a[i].aspect_mask & 1 && a[i].color_attachment < (u32)q->nct) clr(q->ct[a[i].color_attachment], (int)r[k].base_array_layer, &a[i].clear_value, 0, &r[k].rect); if (a[i].aspect_mask & 2) clr(q->zt_, (int)r[k].base_array_layer, &a[i].clear_value, 1, &r[k].rect); if (a[i].aspect_mask & 4) clr(q->st_, (int)r[k].base_array_layer, &a[i].clear_value, 2, &r[k].rect); } return; }
    case C_FILL: { u64 n; u8 *h = bufp(g, c->q[0], &n); if (!h || c->q[1] > n) return; u64 k = c->q[2] > n - c->q[1] ? n - c->q[1] : c->q[2]; if (c->b) memcpy(h + c->q[1], c->b, k); else memset32((u32 *)(void *)(h + (c->q[1] & ~3ull)), c->a[0], k / 4); wrote(g, c->q[0]); return; }
    }
}
/* one step of the queue's work: 1 if all of it is done. The place is kept, so the caller can come back */
static int steps(Guest *g, u64 cb) {
    VS *s = S; if (!s->depth) { s->depth = 1; s->stcb[0] = cb; s->stk[0] = 0; memset(&s->st, 0, sizeof s->st); s->st.lw = 1; } u64 t0 = plat_ns();
    while (s->depth) { VCb *b = vp(g, s->stcb[s->depth - 1], VO_CB); int *k = &s->stk[s->depth - 1]; if (!b || *k >= b->n) { s->depth--; continue; } VCmd *c = &b->c[(*k)++]; if (c->op == C_EXEC) { if (s->depth < 4) { s->stcb[s->depth] = c->q[0]; s->stk[s->depth++] = 0; } } else doit(g, c); if (plat_ns() - t0 > 12000000) return 0; } return 1;
}
typedef struct { u8 set; } VF;
static u64 submit(Guest *g, Thr *t, int two) {
    VS *s = S; if (s->busy && s->busy != t->id + 1) return block(t); if (!s->busy) { s->busy = t->id + 1; s->si = s->ci = s->depth = 0; s->ser++; } t->act = ACT_RET; u32 n = (u32)A(1);
    while ((u32)s->si < n) { u32 nc; u64 cb = 0; if (two) { IN(VkSubmitInfo2, b, A(2) + (u32)s->si * sizeof b); nc = b.command_buffer_info_count; if ((u32)s->ci < nc) { IN(VkCommandBufferSubmitInfo, q, b.p_command_buffer_infos + (u32)s->ci * sizeof q); cb = q.command_buffer; } } else { IN(VkSubmitInfo, b, A(2) + (u32)s->si * sizeof b); nc = b.command_buffer_count; if ((u32)s->ci < nc) cb = LD(b.p_command_buffers + (u32)s->ci * 8, 8); } if ((u32)s->ci >= nc) { s->si++; s->ci = 0; continue; } if (!steps(g, cb)) { t->act = ACT_RETRY; return 0; } s->ci++; }
    writeback(g); s->busy = 0; VF *f = vp(g, A(3), VO_FENCE); if (f) f->set = 1; return VOK;
}
V(QueueSubmit) { return submit(g, t, 0); }
V(QueueSubmit2) { return submit(g, t, 1); }
V(CreateFence) { IN(VkFenceCreateInfo, c, A(1)); VF *f; u64 h = mkh(g, VO_FENCE, sizeof *f, (void **)&f); if (h) f->set = c.flags & 1; return give(g, A(3), h); }
V(DestroyFence) { vfree(g, A(1), VO_FENCE); return 0; }
V(ResetFences) { for (u32 i = 0; i < (u32)A(1) && i < 4096; i++) { VF *f = vp(g, LD(A(2) + i * 8, 8), VO_FENCE); if (f) f->set = 0; } return VOK; }
V(GetFenceStatus) { VF *f = vp(g, A(1), VO_FENCE); (void)t; return f && f->set ? VOK : 1; }
V(WaitForFences) { u32 n = (u32)A(1), k = 0; for (u32 i = 0; i < n && i < 4096; i++) { VF *f = vp(g, LD(A(2) + i * 8, 8), VO_FENCE); if (!f || f->set) k++; } if (k == n || (k && !(u32)A(3))) { t->act = ACT_RET; return VOK; } u64 ns = A(4); if (!ns || (t->b0 && ns < 1ull << 62 && g_ms() > t->b0 + ns / 1000000)) { t->act = ACT_RET; return 2; } return block(t); }
V(CreateSemaphore) { void *p; return give(g, A(3), mkh(g, VO_SEM, 0, &p)); }
V(DestroySemaphore) { vfree(g, A(1), VO_SEM); return 0; }
V(CreateEvent) { void *p; return give(g, A(3), mkh(g, VO_EVENT, 0, &p)); }
V(DestroyEvent) { vfree(g, A(1), VO_EVENT); return 0; }
V(CreateQueryPool) { void *p; return give(g, A(3), mkh(g, VO_QPOOL, 0, &p)); }
V(DestroyQueryPool) { vfree(g, A(1), VO_QPOOL); return 0; }
V(GetQueryPoolResults) { u64 n = A(4), p = A(5); static const u8 z[256]; for (u64 i = 0; i < n && i < 1 << 20; i += 256) sp_put(&g->sp, p + i, z, n - i < 256 ? n - i : 256); return VOK; }

/* ---------------------------------------------------------------- windows */
static u32 *area(Guest *g, u64 surf, int *cw, int *ch, int *x, int *y, int *w, int *h, int *n) { VSurf *s = vp(g, surf, VO_SURF); if (!s || s->hwnd < 0x10000) return 0; return wu_area(g, (int)((s->hwnd - 0x10000) / 4), cw, ch, x, y, w, h, n); }
V(CreateWin32Surface) { IN(VkWin32SurfaceCreateInfoKHR, c, A(1)); VSurf *s; u64 h = mkh(g, VO_SURF, sizeof *s, (void **)&s); if (h) s->hwnd = c.hwnd; return give(g, A(3), h); }
V(DestroySurface) { vfree(g, A(1), VO_SURF); return 0; }
V(GetSurfaceSupport) { u32 one = 1; OUT(A(3), one); return VOK; }
V(one) { UN_; return 1; }
V(GetSurfaceCapabilities) { VkSurfaceCapabilitiesKHR c; int cw, ch, x, y, w, h, n; memset(&c, 0, sizeof c); if (!area(g, A(1), &cw, &ch, &x, &y, &w, &h, &n)) return VERR(1000000000); c.min_image_count = 2; c.max_image_count = 4; c.current_extent.width = c.min_image_extent.width = c.max_image_extent.width = (u32)w; c.current_extent.height = c.min_image_extent.height = c.max_image_extent.height = (u32)h; c.max_image_array_layers = 1; c.supported_transforms = c.current_transform = 1; c.supported_composite_alpha = 1; c.supported_usage_flags = 0x1F; OUT(A(2), c); return VOK; }
V(GetSurfaceFormats) { static const u32 f[4] = {44, 50, 37, 43}; u32 n = 4, have = 0; if (A(3)) { gin(g, A(2), &have, 4); if (have < n) n = have; for (u32 i = 0; i < n; i++) { VkSurfaceFormatKHR q = {f[i], 0}; sp_put(&g->sp, A(3) + i * 8, &q, 8); } } OUT(A(2), n); return A(3) && have < 4 ? 5 : VOK; }
V(GetSurfacePresentModes) { static const u32 m[3] = {2, 1, 0}; u32 n = 3, have = 0; if (A(3)) { gin(g, A(2), &have, 4); if (have < n) n = have; sp_put(&g->sp, A(3), m, n * 4); } OUT(A(2), n); return A(3) && have < 3 ? 5 : VOK; }
V(CreateSwapchain) {
    IN(VkSwapchainCreateInfoKHR, c, A(1)); VSwap *w; int st, f = vfmt_(c.image_format, &st); if (!f || c.image_extent.width < 1 || c.image_extent.height < 1) return VERR(3); u64 h = mkh(g, VO_SWAP, sizeof *w, (void **)&w); if (!h) return VERR(1); w->surf = c.surface; w->mode = (int)c.present_mode; w->w = (int)c.image_extent.width; w->h = (int)c.image_extent.height; int n = c.min_image_count < 2 ? 2 : c.min_image_count > 4 ? 4 : (int)c.min_image_count;
    for (int i = 0; i < n; i++) { VImg *m; u64 q = mkh(g, VO_IMG, sizeof *m, (void **)&m); if (!q || !gt_make(&m->t, f, w->w, w->h, 1, 1, 1)) { vfree(g, h, VO_SWAP); return VERR(2); } m->vf = c.image_format; w->img[w->n++] = q; } return give(g, A(3), h);
}
V(DestroySwapchain) { vfree(g, A(1), VO_SWAP); return 0; }
V(GetSwapchainImages) { VSwap *w = vp(g, A(1), VO_SWAP); u32 have = 0; if (!w) return VERR(3); u32 n = (u32)w->n; if (A(3)) { gin(g, A(2), &have, 4); if (have < n) n = have; sp_put(&g->sp, A(3), w->img, n * 8); } OUT(A(2), n); return A(3) && have < (u32)w->n ? 5 : VOK; }
static u64 acquire(Guest *g, u64 swap, u64 fence, u64 out) { VSwap *w = vp(g, swap, VO_SWAP); int cw, ch, x, y, W_, H_, n; if (!w || !area(g, w->surf, &cw, &ch, &x, &y, &W_, &H_, &n)) return VERR(1000000000); if (W_ != w->w || H_ != w->h) return VERR(1000001004); u32 i = (u32)w->next; w->next = (w->next + 1) % w->n; OUT(out, i); VF *f = vp(g, fence, VO_FENCE); if (f) f->set = 1; return VOK; }
V(AcquireNextImage) { return acquire(g, A(1), A(4), A(5)); }
V(AcquireNextImage2) { return acquire(g, LD(A(1) + 16, 8), LD(A(1) + 40, 8), A(2)); }
V(QueuePresent) {
    IN(VkPresentInfoKHR, p, A(1)); u64 res = VOK; VSwap *first = 0;
    for (u32 i = 0; i < p.swapchain_count && i < 8; i++) { VSwap *w = vp(g, LD(p.p_swapchains + i * 8, 8), VO_SWAP); u32 k = (u32)LD(p.p_image_indices + i * 4, 4); int cw, ch, x, y, W_, H_, n; u32 *px; if (!w) return VERR(3); if (!first) first = w; if (t->b0) continue; VImg *m = k < (u32)w->n ? vp(g, w->img[k], VO_IMG) : 0; if (!m || !(px = area(g, w->surf, &cw, &ch, &x, &y, &W_, &H_, &n))) { res = VERR(1000001004); continue; } if (W_ != w->w || H_ != w->h) res = VERR(1000001004); int f = m->t.fmt, bgra = f == GF_BGRA8 || f == GF_BGRA8S, rgba = f == GF_RGBA8 || f == GF_RGBA8S;
        for (int j = 0; j < w->h && j < H_; j++) { if (y + j < 0 || y + j >= ch) continue; const u32 *s = (const u32 *)(const void *)(m->t.px + (u32)(j * w->w) * (u32)gf_size(f)); u32 *d = px + (y + j) * cw + x; for (int q = 0; q < w->w && q < W_ && x + q < cw; q++) if (x + q >= 0) { u32 v; if (bgra) v = s[q]; else if (rgba) v = (s[q] & 0xFF00) | (s[q] & 255) << 16 | (s[q] >> 16 & 255); else { Rg r[4]; gf_load(f, m->t.px + (u32)(j * w->w + q) * (u32)gf_size(f), r, 0); float o[4] = {r[0].F[0], r[1].F[0], r[2].F[0], 1}; gf_store(GF_BGRA8, (u8 *)&v, o); } d[q] = v & 0xFFFFFF; } } gw_present(g, n); u64 now = g_ms(); w->due = w->due + 16 > now ? w->due + 16 : now; if (p.p_results) { u32 r = (u32)res; OUT(p.p_results + i * 4, r); } }
    if (first && first->mode >= 2 && g_ms() < first->due) return block(t); t->act = ACT_RET; return res;
}
#define E(n) {"vk" #n, v_##n}
#define E2(n, x) {"vk" #n, v_##n}, {"vk" #n x, v_##n}
#define Z(n) {"vk" #n, v_zero}
V(GetProc) { char b[128]; g_s(g, t, A(1), b, 128); if (!g_sym(vk_syms, b)) return 0; return win_fn(g, b); }
const Sym vk_syms[] = {
    {"vkGetInstanceProcAddr", v_GetProc}, {"vkGetDeviceProcAddr", v_GetProc}, E(EnumerateInstanceVersion), E(EnumerateInstanceExtensionProperties), E(EnumerateDeviceExtensionProperties), {"vkEnumerateInstanceLayerProperties", v_EnumerateLayers}, {"vkEnumerateDeviceLayerProperties", v_EnumerateDeviceLayers}, E(CreateInstance), E(DestroyInstance), E(EnumeratePhysicalDevices), E(GetPhysicalDeviceProperties), E2(GetPhysicalDeviceProperties2, "KHR"), E(GetPhysicalDeviceFeatures), E2(GetPhysicalDeviceFeatures2, "KHR"), E(GetPhysicalDeviceQueueFamilyProperties), E2(GetPhysicalDeviceQueueFamilyProperties2, "KHR"), E(GetPhysicalDeviceMemoryProperties), E2(GetPhysicalDeviceMemoryProperties2, "KHR"), E(GetPhysicalDeviceFormatProperties), E2(GetPhysicalDeviceFormatProperties2, "KHR"), E(GetPhysicalDeviceImageFormatProperties),
    E(CreateDevice), E(DestroyDevice), E(GetDeviceQueue), E(GetDeviceQueue2), Z(DeviceWaitIdle), Z(QueueWaitIdle), E(AllocateMemory), E(FreeMemory), E(MapMemory), E(UnmapMemory), Z(FlushMappedMemoryRanges), Z(InvalidateMappedMemoryRanges), E(CreateBuffer), E(DestroyBuffer), E(GetBufferMemoryRequirements), E2(GetBufferMemoryRequirements2, "KHR"), E(BindBufferMemory), E2(BindBufferMemory2, "KHR"), E(CreateImage), E(DestroyImage), E(GetImageMemoryRequirements), E2(GetImageMemoryRequirements2, "KHR"), E(BindImageMemory), E2(BindImageMemory2, "KHR"), E(GetImageSubresourceLayout), E(CreateImageView), E(DestroyImageView), E(CreateSampler), E(DestroySampler),
    E(CreateShaderModule), E(DestroyShaderModule), E(CreateDescriptorSetLayout), E(DestroyDescriptorSetLayout), E(CreatePipelineLayout), E(DestroyPipelineLayout), E(CreateDescriptorPool), E(DestroyDescriptorPool), E(ResetDescriptorPool), E(AllocateDescriptorSets), E(FreeDescriptorSets), E(UpdateDescriptorSets), E(CreateGraphicsPipelines), E(CreateComputePipelines), E(DestroyPipeline), E(CreatePipelineCache), E(DestroyPipelineCache), E(GetPipelineCacheData), Z(MergePipelineCaches), E(CreateRenderPass), E(DestroyRenderPass), E(CreateFramebuffer), E(DestroyFramebuffer),
    E(CreateCommandPool), E(DestroyCommandPool), E(ResetCommandPool), Z(TrimCommandPool), Z(TrimCommandPoolKHR), E(AllocateCommandBuffers), E(FreeCommandBuffers), E(BeginCommandBuffer), E(EndCommandBuffer), E(ResetCommandBuffer), E(CmdBindPipeline), E(CmdBindDescriptorSets), E(CmdPushConstants), E(CmdBindVertexBuffers), E2(CmdBindVertexBuffers2, "EXT"), E(CmdBindIndexBuffer), E(CmdSetViewport), E2(CmdSetViewportWithCount, "EXT"), E(CmdSetScissor), E2(CmdSetScissorWithCount, "EXT"), E(CmdSetBlendConstants), E(CmdSetDepthBias), E(CmdSetLineWidth), Z(CmdSetDepthBounds), E(CmdSetStencilReference), E(CmdSetStencilCompareMask), E(CmdSetStencilWriteMask), E2(CmdSetCullMode, "EXT"), E2(CmdSetFrontFace, "EXT"), E2(CmdSetPrimitiveTopology, "EXT"), E2(CmdSetDepthTestEnable, "EXT"), E2(CmdSetDepthWriteEnable, "EXT"), E2(CmdSetDepthCompareOp, "EXT"), E2(CmdSetStencilTestEnable, "EXT"),
    E(CmdBeginRenderPass), E(CmdNextSubpass), E(CmdEndRenderPass), E2(CmdBeginRendering, "KHR"), {"vkCmdEndRendering", v_CmdEndRenderPass}, {"vkCmdEndRenderingKHR", v_CmdEndRenderPass}, E(CmdDraw), E(CmdDrawIndexed), E(CmdDrawIndirect), E(CmdDrawIndexedIndirect), E(CmdDispatch), E2(CmdDispatchBase, "KHR"), E(CmdDispatchIndirect), E(CmdCopyBuffer), E(CmdCopyBufferToImage), E(CmdCopyImageToBuffer), E(CmdCopyImage), E(CmdBlitImage), E(CmdClearColorImage), E(CmdClearDepthStencilImage), E(CmdClearAttachments), E(CmdFillBuffer), E(CmdUpdateBuffer), E(CmdExecuteCommands), Z(CmdPipelineBarrier), Z(CmdPipelineBarrier2), Z(CmdPipelineBarrier2KHR), Z(CmdSetEvent), Z(CmdResetEvent), Z(CmdWaitEvents), Z(CmdBeginQuery), Z(CmdEndQuery), Z(CmdResetQueryPool), Z(CmdWriteTimestamp), Z(CmdCopyQueryPoolResults),
    E(QueueSubmit), E2(QueueSubmit2, "KHR"), E(CreateFence), E(DestroyFence), E(ResetFences), E(GetFenceStatus), E(WaitForFences), E(CreateSemaphore), E(DestroySemaphore), E(CreateEvent), E(DestroyEvent), Z(SetEvent), Z(ResetEvent), Z(GetEventStatus), E(CreateQueryPool), E(DestroyQueryPool), E(GetQueryPoolResults), {"vkCreateWin32SurfaceKHR", v_CreateWin32Surface}, {"vkGetPhysicalDeviceWin32PresentationSupportKHR", v_one}, {"vkDestroySurfaceKHR", v_DestroySurface}, {"vkGetPhysicalDeviceSurfaceSupportKHR", v_GetSurfaceSupport}, {"vkGetPhysicalDeviceSurfaceCapabilitiesKHR", v_GetSurfaceCapabilities}, {"vkGetPhysicalDeviceSurfaceFormatsKHR", v_GetSurfaceFormats}, {"vkGetPhysicalDeviceSurfacePresentModesKHR", v_GetSurfacePresentModes},
    {"vkCreateSwapchainKHR", v_CreateSwapchain}, {"vkDestroySwapchainKHR", v_DestroySwapchain}, {"vkGetSwapchainImagesKHR", v_GetSwapchainImages}, {"vkAcquireNextImageKHR", v_AcquireNextImage}, {"vkAcquireNextImage2KHR", v_AcquireNextImage2}, {"vkQueuePresentKHR", v_QueuePresent}, Z(CreateDebugUtilsMessengerEXT), Z(DestroyDebugUtilsMessengerEXT), Z(SetDebugUtilsObjectNameEXT), Z(CmdBeginDebugUtilsLabelEXT), Z(CmdEndDebugUtilsLabelEXT), Z(CmdInsertDebugUtilsLabelEXT), {0, 0}
};
