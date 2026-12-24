# 3D graphics: OpenGL, Vulkan and Metal

![A Windows program with Vulkan and a Mac program with Metal, running in Tandem](graphics.png)

Tandem has no drivers for graphics cards. A 3D engine of our own (`kernel/compat/gpu.c`) does a graphics chip's work on the processor, on all its
cores. Windows and Mac programs reach it through the system they were made for:

| | For | What there is |
|---|---|---|
| **OpenGL** | Windows programs | 1.1 with everything around it, and 2.0 to 3.3: GLSL shaders (1.10 to 3.30), vertex arrays, framebuffers, cube, 3D and array textures, decimals, shadows, uniform buffers, instances. Old and new calls can be mixed |
| **Vulkan** | Windows programs | reports 1.1: graphics and compute pipelines, SPIR-V shaders, descriptor sets, push constants, render passes and dynamic rendering, blits, indirect drawing, windows (`VK_KHR_swapchain`) |
| **Metal** | Mac programs | render, compute and blit encoders, `MTKView`, `CAMetalLayer`, vertex descriptors, stencil, blending, mipmaps, function constants, shaders as text (`newLibraryWithSource:`) |

Try them: **Clawd in Vulkan** and **Clawd in Metal** are in the dock and in Files → Programs. Their source is in `programs/win/vulkan.c` and `programs/mac/metal.m`.

## What isn't there

- **It isn't a graphics card.** It suits small scenes in a window, like the two Clawds. Big games won't run.
- Geometry and tessellation shaders, several samples for each pixel (MSAA), `barrier()` and shared memory in compute shaders, 64-bit numbers in shaders.
- Vulkan: input attachments, sparse memory, ray tracing. It hasn't passed Khronos' conformance tests.
- Metal: shaders that were compiled in advance (`default.metallib`). They are code for Apple's chips, and most App Store games have only those. No argument buffers, no MetalFX.
- Direct3D. A program that needs it says so.

A program that needs something missing gets an error the way the system defines it, and `log` says what it was.

## How it works

`slang.c` reads GLSL and Metal's language, `spirv.c` reads Vulkan's shaders. Both write the same simple instructions, which `gpu.c` runs for four pixels at
a time. `glapi2.c`, `vulkan.c` and `metal.h` are the three systems on top. No code from Khronos, Apple, Mesa or anyone else is in it.

Shaders come from programs, so nothing in them is believed: before one may run, every register, jump and slot is checked, and every read of memory or a
texture is checked while it runs. Drawing that takes longer than three seconds is stopped.

## Tests

They need a Mac, because its own graphics chip gives the right answers:

```bash
tools/gputest/run.sh        # shaders and 27 scenes: Metal's language and SPIR-V against Apple's Metal, number by number and pixel by pixel
tools/gputest/gl33.sh       # OpenGL 3.3 and 2.1 against the Mac's OpenGL
tools/gputest/vk.sh         # Clawd in Vulkan against MoltenVK (brew install molten-vk)
tools/gputest/metal.sh      # Clawd in Metal: the same program on macOS and in Tandem
tools/gputest/fuzz.sh 30    # damaged shaders and senseless drawings, with memory checks
tools/gputest/apifuzz.sh 30 # every Vulkan and OpenGL function with nonsense
```
