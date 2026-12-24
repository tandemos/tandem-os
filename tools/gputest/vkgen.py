#!/usr/bin/env python3
"""Writes kernel/compat/vkdefs.h: the layouts of the Vulkan structures Tandem knows, taken from the definitions in the ash crate (which are made from
   Khronos' own registry).  vkgen.py .../ash-0.38.0+1.3.281/src/vk > kernel/compat/vkdefs.h"""
import re, sys
d = sys.argv[1]; src = open(d + '/definitions.rs').read(); bits = open(d + '/bitflags.rs').read() + open(d + '/enums.rs').read() + open(d + '/feature_extensions.rs').read(); con = open(d + '/constants.rs').read()
WANT = """ApplicationInfo InstanceCreateInfo PhysicalDeviceProperties PhysicalDeviceProperties2 PhysicalDeviceFeatures2 QueueFamilyProperties2 PhysicalDeviceMemoryProperties PhysicalDeviceMemoryProperties2 FormatProperties FormatProperties2 ImageFormatProperties ExtensionProperties LayerProperties DeviceQueueCreateInfo DeviceCreateInfo
MemoryAllocateInfo MemoryRequirements MemoryRequirements2 BufferMemoryRequirementsInfo2 SubmitInfo BufferCreateInfo ImageCreateInfo ImageSubresource SubresourceLayout ImageViewCreateInfo BufferViewCreateInfo ShaderModuleCreateInfo SpecializationInfo SpecializationMapEntry PipelineShaderStageCreateInfo GraphicsPipelineCreateInfo ComputePipelineCreateInfo
PipelineVertexInputStateCreateInfo VertexInputBindingDescription VertexInputAttributeDescription PipelineInputAssemblyStateCreateInfo PipelineViewportStateCreateInfo PipelineRasterizationStateCreateInfo PipelineMultisampleStateCreateInfo PipelineDepthStencilStateCreateInfo PipelineColorBlendStateCreateInfo PipelineColorBlendAttachmentState PipelineDynamicStateCreateInfo
PipelineRenderingCreateInfo PipelineLayoutCreateInfo SamplerCreateInfo DescriptorSetLayoutCreateInfo DescriptorSetLayoutBinding DescriptorPoolCreateInfo DescriptorSetAllocateInfo DescriptorImageInfo DescriptorBufferInfo WriteDescriptorSet CopyDescriptorSet FramebufferCreateInfo RenderPassCreateInfo AttachmentDescription AttachmentReference SubpassDescription SubpassDependency
CommandPoolCreateInfo CommandBufferAllocateInfo CommandBufferBeginInfo FenceCreateInfo SemaphoreCreateInfo RenderPassBeginInfo RenderingInfo RenderingAttachmentInfo BufferCopy BufferImageCopy ImageCopy ImageBlit ClearAttachment ClearRect ClearValue ImageMemoryBarrier BufferMemoryBarrier MemoryBarrier DependencyInfo SubmitInfo2 CommandBufferSubmitInfo
Win32SurfaceCreateInfoKHR SurfaceCapabilitiesKHR SurfaceFormatKHR SwapchainCreateInfoKHR PresentInfoKHR BindBufferMemoryInfo BindImageMemoryInfo PushConstantRange DescriptorPoolSize Viewport ImageMemoryRequirementsInfo2 DrawIndirectCommand DrawIndexedIndirectCommand DispatchIndirectCommand PhysicalDeviceDynamicRenderingFeatures""".split()
u64s = {'DeviceSize', 'DeviceAddress', 'HWND', 'HINSTANCE', 'usize'}; hand = set(re.findall(r'(?:define_handle|handle_nondispatchable)!\(\s*(\w+)', src)); f64 = set(re.findall(r'vk_bitflags_wrapped!\((\w+), Flags64\)', open(d + '/bitflags.rs').read() + open(d + '/definitions.rs').read())) | set(re.findall(r'pub struct (\w+)\(pub\(crate\) Flags64\)', src + bits))
consts = {m[0]: int(m[1]) for m in re.findall(r'pub const (\w+): usize = (\d+);', con)}; done, out = set(), []
def ty(t):
    t = t.strip()
    if t.startswith('*'): return 'u64', '', 'pointer'
    m = re.match(r'\[(.+);\s*(\w+)\]$', t)
    if m: a, b, c = ty(m[1]); return a, f"[{m[2] if m[2].isdigit() else consts[m[2]]}]" + b, c
    t = re.sub(r"<.*>", '', t)
    if t in ('u32', 'i32', 'u8', 'u16', 'u64'): return t, '', ''
    if t == 'f32': return 'float', '', ''
    if t == 'c_char': return 'char', '', ''
    if t in u64s or t in hand or t in f64 or t.startswith('PFN_'): return 'u64', '', ''
    if re.search(r'pub (struct|union) ' + t + r"(<'a>)? \{", src): emit(t); return 'Vk' + t, '', ''
    return 'u32', '', ''                 # flags and enums
def emit(n):
    if n in done: return
    done.add(n); m = re.search(r'pub (struct|union) ' + n + r"(?:<'a>)? \{(.*?)\n\}", src, re.S)
    if not m: sys.exit('no ' + n)
    f = []
    for l in re.findall(r'pub (?:r#)?(\w+): (.*?),\n', m[2] + '\n'):
        if l[0] == '_marker': continue
        a, b, c = ty(l[1]); f.append(f"{a} {l[0]}{b};" + (' /* -> */' if c else ''))
    out.append(f"typedef {m[1]} {{ {' '.join(f)} }} Vk{n};")
for w in WANT: emit(w)
print("/* Tandem OS compat - layouts of Vulkan's structures. Made by tools/gputest/vkgen.py; pointers are 8-byte numbers, flags and names of things 4-byte numbers. */\n#pragma once\n" + '\n'.join(out))
