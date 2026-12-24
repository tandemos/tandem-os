// Clawd in Metal: an ordinary MetalKit program. Runs on a real Mac as well.  metal --test > picture.raw draws one picture without a window, to compare the two.
#import <Cocoa/Cocoa.h>
#import <MetalKit/MetalKit.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static NSString *const SRC = @""
"#include <metal_stdlib>\nusing namespace metal;\n"
"struct VertexIn { float3 pos [[attribute(0)]]; float3 normal [[attribute(1)]]; };\n"
"struct Box { float4x4 model; float4 color; };\n"
"struct Uniforms { float4x4 viewProj; float3 light; float time; };\n"
"struct VertexOut { float4 pos [[position]]; float3 normal; float3 world; float4 color [[flat]]; };\n"
"vertex VertexOut box_vertex(VertexIn in [[stage_in]], constant Uniforms &u [[buffer(1)]], const device Box *boxes [[buffer(2)]], uint id [[instance_id]]) {\n"
"    VertexOut o; float4 w = boxes[id].model * float4(in.pos, 1.0); o.pos = u.viewProj * w; o.world = w.xyz;\n"
"    o.normal = (boxes[id].model * float4(in.normal, 0.0)).xyz; o.color = boxes[id].color; return o; }\n"
"fragment float4 box_fragment(VertexOut in [[stage_in]], constant Uniforms &u [[buffer(0)]]) {\n"
"    float3 n = normalize(in.normal), l = normalize(u.light); float d = saturate(dot(n, l)); float rim = pow(1.0 - saturate(n.z), 3.0);\n"
"    return float4(in.color.rgb * (0.35 + 0.75 * d) + rim * 0.12, 1.0); }\n"
"struct GroundOut { float4 pos [[position]]; float2 uv; };\n"
"vertex GroundOut ground_vertex(uint vid [[vertex_id]], constant Uniforms &u [[buffer(1)]]) {\n"
"    const float2 q[4] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, 1) }; GroundOut o; float2 p = q[vid] * 7.0;\n"
"    o.pos = u.viewProj * float4(p.x, -1.35, p.y, 1.0); o.uv = p; return o; }\n"
"fragment float4 ground_fragment(GroundOut in [[stage_in]], texture2d<float> sand [[texture(0)]], constant Uniforms &u [[buffer(0)]]) {\n"
"    constexpr sampler s(filter::linear, mip_filter::linear, address::repeat); float4 c = sand.sample(s, in.uv * 0.35);\n"
"    float r = length(in.uv); float shadow = smoothstep(0.7, 1.9, length(in.uv * float2(0.8, 1.3))); float wave = 0.5 + 0.5 * sin(r * 3.0 - u.time * 2.0);\n"
"    float3 col = mix(c.rgb, float3(0.25, 0.55, 0.75) + 0.12 * wave, smoothstep(3.6, 4.2, r)); return float4(col * mix(0.45, 1.0, shadow), 1.0); }\n"
"kernel void make_sand(texture2d<float, access::write> out [[texture(0)]], uint2 p [[thread_position_in_grid]]) {\n"
"    uint h = p.x * 374761393u + p.y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; float n = float((h ^ (h >> 16)) & 255u) / 255.0;\n"
"    float3 c = float3(0.93, 0.82, 0.60) * (0.88 + 0.12 * n); if (((p.x >> 4) ^ (p.y >> 4)) & 1) c *= 0.95; out.write(float4(c, 1.0), p); }\n";
typedef struct { float m[16]; } Mat;
typedef struct { Mat model; float color[4]; } Box;
typedef struct { Mat viewProj; float light[4]; float time, pad[3]; } Uniforms;       // float3 takes 16 bytes in Metal, then the time
static Mat mul(Mat a, Mat b) { Mat r; for (int c = 0; c < 4; c++) for (int k = 0; k < 4; k++) { r.m[c * 4 + k] = 0; for (int i = 0; i < 4; i++) r.m[c * 4 + k] += a.m[i * 4 + k] * b.m[c * 4 + i]; } return r; }
static Mat place(float x, float y, float z, float sx, float sy, float sz) { Mat r = {{sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0, x, y, z, 1}}; return r; }
static Mat turnY(float a) { float c = cosf(a), s = sinf(a); Mat r = {{c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1}}; return r; }
static Mat turnX(float a) { float c = cosf(a), s = sinf(a); Mat r = {{1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, 0, 1}}; return r; }
static Mat lens(float aspect) { float f = 1.7f, n = .1f, r = 60; Mat m = {{f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, r / (n - r), -1, 0, 0, r * n / (n - r), 0}}; return m; }

@interface Renderer : NSObject <MTKViewDelegate>
@property(strong) id<MTLDevice> device;
@property(strong) id<MTLCommandQueue> queue;
@property(strong) id<MTLRenderPipelineState> boxes, ground;
@property(strong) id<MTLDepthStencilState> depth;
@property(strong) id<MTLBuffer> cube, cubeIndex, instances;
@property(strong) id<MTLTexture> sand;
@property float time, angle, tilt;
@property int count;
@end
@implementation Renderer
- (instancetype)initWithDevice:(id<MTLDevice>)d color:(MTLPixelFormat)color {
    if (!(self = [super init])) return nil;
    _device = d; _queue = [d newCommandQueue]; _tilt = .35f;
    NSError *e = nil; id<MTLLibrary> lib = [d newLibraryWithSource:SRC options:nil error:&e];
    if (!lib) { NSLog(@"shaders: %@", e.localizedDescription); return nil; }
    MTLRenderPipelineDescriptor *p = [[MTLRenderPipelineDescriptor alloc] init];
    p.vertexFunction = [lib newFunctionWithName:@"box_vertex"]; p.fragmentFunction = [lib newFunctionWithName:@"box_fragment"];
    p.colorAttachments[0].pixelFormat = color; p.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    MTLVertexDescriptor *v = [MTLVertexDescriptor vertexDescriptor];
    v.attributes[0].format = MTLVertexFormatFloat3; v.attributes[0].offset = 0; v.attributes[0].bufferIndex = 0;
    v.attributes[1].format = MTLVertexFormatFloat3; v.attributes[1].offset = 12; v.attributes[1].bufferIndex = 0; v.layouts[0].stride = 24;
    p.vertexDescriptor = v; _boxes = [d newRenderPipelineStateWithDescriptor:p error:&e];
    if (!_boxes) { NSLog(@"pipeline: %@", e.localizedDescription); return nil; }
    p.vertexDescriptor = nil; p.vertexFunction = [lib newFunctionWithName:@"ground_vertex"]; p.fragmentFunction = [lib newFunctionWithName:@"ground_fragment"];
    _ground = [d newRenderPipelineStateWithDescriptor:p error:&e]; if (!_ground) { NSLog(@"pipeline: %@", e.localizedDescription); return nil; }
    MTLDepthStencilDescriptor *z = [MTLDepthStencilDescriptor new]; z.depthCompareFunction = MTLCompareFunctionLess; z.depthWriteEnabled = YES; _depth = [d newDepthStencilStateWithDescriptor:z];
    float vs[24][6]; unsigned short ix[36]; int n = 0;
    for (int f = 0; f < 6; f++) { int a = f / 2, b = (a + 1) % 3, c = (a + 2) % 3; float s = f & 1 ? -1 : 1; for (int k = 0; k < 4; k++) { float *q = vs[f * 4 + k]; memset(q, 0, 24); q[a] = s * .5f; q[b] = (k & 1 ? .5f : -.5f) * s; q[c] = k & 2 ? .5f : -.5f; q[3 + a] = s; } unsigned short t[6] = {0, 1, 2, 2, 1, 3}; for (int k = 0; k < 6; k++) ix[n++] = (unsigned short)(f * 4 + t[k]); }
    _cube = [d newBufferWithBytes:vs length:sizeof vs options:MTLResourceStorageModeShared]; _cubeIndex = [d newBufferWithBytes:ix length:sizeof ix options:MTLResourceStorageModeShared]; _instances = [d newBufferWithLength:sizeof(Box) * 32 options:MTLResourceStorageModeShared];
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:128 height:128 mipmapped:YES]; t.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; _sand = [d newTextureWithDescriptor:t];
    id<MTLComputePipelineState> cp = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"make_sand"] error:&e]; id<MTLCommandBuffer> cb = [_queue commandBuffer]; id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:cp]; [ce setTexture:_sand atIndex:0]; [ce dispatchThreadgroups:MTLSizeMake(16, 16, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)]; [ce endEncoding];
    id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder]; [be generateMipmapsForTexture:_sand]; [be endEncoding]; [cb commit];
    return self;
}
- (void)add:(Mat)m r:(float)r g:(float)g b:(float)b { Box *x = (Box *)_instances.contents + _count++; x->model = m; x->color[0] = r; x->color[1] = g; x->color[2] = b; x->color[3] = 1; }
- (void)clawd {
    float t = _time, hop = fabsf(sinf(t * 2.5f)) * .25f; _count = 0; Mat body = mul(turnY(sinf(t * .8f) * .7f), place(0, hop, 0, 1, 1, 1));
    [self add:mul(body, place(0, 0, 0, 2.2f, 1.5f, 1)) r:.85f g:.46f b:.34f];
    for (int s = -1; s <= 1; s += 2) {
        [self add:mul(body, place(s * 1.35f, .1f + .15f * sinf(t * 5 + s), 0, .5f, .4f, .8f)) r:.85f g:.46f b:.34f]; [self add:mul(body, place(s * .55f, .25f, .52f, .2f, .42f, .06f)) r:.08f g:.07f b:.07f];
        for (int k = 0; k < 2; k++) [self add:mul(body, place(s * (.35f + k * .5f), -1.0f + .08f * sinf(t * 8 + k * 3 + s), 0, .26f, .6f, .6f)) r:.78f g:.40f b:.29f]; }
}
- (void)encode:(id<MTLCommandBuffer>)cb pass:(MTLRenderPassDescriptor *)rp aspect:(float)aspect {
    [self clawd]; Uniforms u; u.viewProj = mul(lens(aspect), mul(place(0, .1f, -6, 1, 1, 1), mul(turnX(_tilt), turnY(_angle)))); u.light[0] = .5f; u.light[1] = 1; u.light[2] = .8f; u.light[3] = 0; u.time = _time; memcpy((char *)&u + 76, &u.time, 4);
    id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:rp]; [en setDepthStencilState:_depth]; [en setFrontFacingWinding:MTLWindingCounterClockwise];
    [en setRenderPipelineState:_ground]; [en setVertexBytes:&u length:sizeof u atIndex:1]; [en setFragmentBytes:&u length:sizeof u atIndex:0]; [en setFragmentTexture:_sand atIndex:0]; [en drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [en setRenderPipelineState:_boxes]; [en setCullMode:MTLCullModeBack]; [en setVertexBuffer:_cube offset:0 atIndex:0]; [en setVertexBuffer:_instances offset:0 atIndex:2];
    [en drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:36 indexType:MTLIndexTypeUInt16 indexBuffer:_cubeIndex indexBufferOffset:0 instanceCount:_count]; [en endEncoding];
}
- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size { }
- (void)drawInMTKView:(MTKView *)view {
    MTLRenderPassDescriptor *rp = view.currentRenderPassDescriptor; if (!rp) return; _time += 1.0f / view.preferredFramesPerSecond;
    id<MTLCommandBuffer> cb = [_queue commandBuffer]; [self encode:cb pass:rp aspect:(float)(view.drawableSize.width / view.drawableSize.height)]; [cb presentDrawable:view.currentDrawable]; [cb commit];
}
@end
@interface Stage : MTKView
@property(strong) Renderer *renderer;
@end
@implementation Stage
- (BOOL)acceptsFirstResponder { return YES; }
- (void)mouseDown:(NSEvent *)e { }
- (void)mouseDragged:(NSEvent *)e { static NSPoint last; NSPoint p = e.locationInWindow; if (last.x != 0 && fabs(p.x - last.x) < 60) { self.renderer.angle += (p.x - last.x) * .01; float t = self.renderer.tilt - (p.y - last.y) * .01; self.renderer.tilt = t < 0 ? 0 : t > 1.4f ? 1.4f : t; } last = p; }
- (void)keyDown:(NSEvent *)e { if ([e.characters isEqualToString:@" "]) self.paused = !self.paused; }
@end
@interface App : NSObject <NSApplicationDelegate>
@property(strong) NSWindow *window;
@property(strong) Renderer *renderer;
@end
@implementation App
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); if (!d) { NSLog(@"no Metal here"); [NSApp terminate:nil]; return; }
    NSRect r = NSMakeRect(0, 0, 480, 340); self.window = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO]; self.window.title = @"Clawd in Metal";
    Stage *v = [[Stage alloc] initWithFrame:r device:d]; v.colorPixelFormat = MTLPixelFormatBGRA8Unorm; v.depthStencilPixelFormat = MTLPixelFormatDepth32Float; v.clearColor = MTLClearColorMake(.55, .78, .92, 1); v.preferredFramesPerSecond = 30;
    self.renderer = [[Renderer alloc] initWithDevice:d color:v.colorPixelFormat]; if (!self.renderer) { [NSApp terminate:nil]; return; } v.renderer = self.renderer; v.delegate = self.renderer;
    self.window.contentView = v; [self.window makeFirstResponder:v]; [self.window center]; [self.window makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; NSLog(@"%@", d.name);
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
@end
static int test(void) {
    id<MTLDevice> d = MTLCreateSystemDefaultDevice(); Renderer *r = [[Renderer alloc] initWithDevice:d color:MTLPixelFormatRGBA8Unorm]; if (!r) return 1; enum { W = 240, H = 160 }; r.time = 1.3f; r.angle = .4f;
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO]; t.usage = MTLTextureUsageRenderTarget; id<MTLTexture> c = [d newTextureWithDescriptor:t]; t.pixelFormat = MTLPixelFormatDepth32Float; t.storageMode = MTLStorageModePrivate; id<MTLTexture> z = [d newTextureWithDescriptor:t];
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor]; rp.colorAttachments[0].texture = c; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore; rp.colorAttachments[0].clearColor = MTLClearColorMake(.55, .78, .92, 1); rp.depthAttachment.texture = z; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1;
    __block int done = 0; id<MTLCommandBuffer> cb = [r.queue commandBuffer]; [r encode:cb pass:rp aspect:(float)W / H]; [cb addCompletedHandler:^(id<MTLCommandBuffer> b) { done = 1; }]; [cb commit]; [cb waitUntilCompleted];
    static unsigned char px[W * H * 4]; [c getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0]; fwrite(px, 1, sizeof px, stdout); return !done;
}
int main(int argc, const char **argv) { @autoreleasepool {
    if (argc > 1 && !strcmp(argv[1], "--test")) return test();
    NSApplication *a = [NSApplication sharedApplication]; static App *d; d = [App new]; a.delegate = d; [a setActivationPolicy:NSApplicationActivationPolicyRegular]; [a run]; } return 0; }
