// The 3D renderer's start-up (r3d_renderer.cpp): its Vulkan buffers and
// images, init, the descriptor sets and the pipelines (made again when the
// samples change)

#include "r3d_renderer_internal.h"
#include "pipeline_build.h"

#include "ao.frag.h"
#include "ao_rt.frag.h"
#include "ao_apply.frag.h"
#include "ao_history.frag.h"
#include "car_probe.frag.h"
#include "car_probe_rt.frag.h"
#include "alpha_taa.frag.h"
#include "bloom.frag.h"
#include "compose.frag.h"
#include "compose.vert.h"
#include "r3d.frag.h"
#include "r3d_rt.frag.h"
#include "r3d.vert.h"
#include "r3d_rt.vert.h"
#include "rays.frag.h"
#include "sky_fields.frag.h"

namespace {

VkShaderModule make_module(VkDevice dev, const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes;
    ci.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    if (VkResult r = vkCreateShaderModule(dev, &ci, nullptr, &m); r != VK_SUCCESS)
        fprintf(stderr, "[vulkan] vkCreateShaderModule failed (%d)\n", int(r));
    return m;
}

}  // namespace

bool R3DRenderer::create_buffer(Buffer& b, size_t size, VkBufferUsageFlags usage, bool device_local) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (VkResult r = vkCreateBuffer(dev_, &bi, nullptr, &b.buffer); r != VK_SUCCESS) {
        fprintf(stderr, "[vulkan] vkCreateBuffer of %zu bytes failed (%d)\n", size, int(r));
        return false;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev_, b.buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    // The GPU's own memory the host can write (the BAR: 256 MB on most discrete
    // GPUs, all of it with resizable BAR or on an integrated GPU) saves it a
    // trip over the bus for every read of what is drawn from this buffer
    VkResult r = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (device_local) {
        ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, host | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (ai.memoryTypeIndex != UINT32_MAX) r = vkAllocateMemory(dev_, &ai, nullptr, &b.memory);
        b.device_local = r == VK_SUCCESS;
    }
    if (r != VK_SUCCESS) {
        ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, host);
        if (ai.memoryTypeIndex == UINT32_MAX) {
            fprintf(stderr, "[vulkan] no host-visible memory for a buffer of %zu bytes (types %x)\n", size,
                    req.memoryTypeBits);
            return false;
        }
        if (r = vkAllocateMemory(dev_, &ai, nullptr, &b.memory); r != VK_SUCCESS) {
            fprintf(stderr, "[vulkan] vkAllocateMemory of %llu bytes for a buffer failed (%d)\n",
                    (unsigned long long)req.size, int(r));
            return false;
        }
    }
    vkBindBufferMemory(dev_, b.buffer, b.memory, 0);
    vkMapMemory(dev_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped);
    b.size = size;
    return true;
}

void R3DRenderer::destroy_buffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(dev_, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(dev_, b.memory, nullptr);
    b = Buffer{};
}

bool R3DRenderer::create_image(Image& img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage,
                               VkImageAspectFlags aspect, VkSampleCountFlagBits samples) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {w, h, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = samples;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    if (VkResult r = vkCreateImage(dev_, &ii, nullptr, &img.image); r != VK_SUCCESS) {
        fprintf(stderr, "[vulkan] vkCreateImage %ux%u format %d usage %x failed (%d)\n", w, h, int(format), usage,
                int(r));
        return false;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev_, img.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) {
        fprintf(stderr, "[vulkan] no device-local memory for a %ux%u image format %d (types %x)\n", w, h,
                int(format), req.memoryTypeBits);
        return false;
    }
    if (VkResult r = vkAllocateMemory(dev_, &ai, nullptr, &img.memory); r != VK_SUCCESS) {
        fprintf(stderr, "[vulkan] vkAllocateMemory of %llu bytes for a %ux%u image failed (%d)\n",
                (unsigned long long)req.size, w, h, int(r));
        return false;
    }
    if (vkBindImageMemory(dev_, img.image, img.memory, 0) != VK_SUCCESS) return false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {aspect, 0, 1, 0, 1};
    if (vkCreateImageView(dev_, &vi, nullptr, &img.view) != VK_SUCCESS) return false;
    img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    img.w = w;
    img.h = h;
    return true;
}

void R3DRenderer::destroy_image(Image& img) {
    if (img.view) vkDestroyImageView(dev_, img.view, nullptr);
    if (img.alpha_view) vkDestroyImageView(dev_, img.alpha_view, nullptr);
    if (img.attach_view) vkDestroyImageView(dev_, img.attach_view, nullptr);
    if (img.image) vkDestroyImage(dev_, img.image, nullptr);
    if (img.memory) vkFreeMemory(dev_, img.memory, nullptr);
    img = Image{};
}

void R3DRenderer::transition(VkCommandBuffer cmd, Image& img, VkImageLayout to, VkImageAspectFlags aspect) {
    if (img.layout == to) return;
    vk_image_barrier(cmd, img.image, img.layout, to, img.barrier_aspect ? img.barrier_aspect : aspect);
    img.layout = to;
}

bool R3DRenderer::create_shadow_map(Image& image) {
    const uint32_t size = nico::shadow_map_size(shadow_quality_);
    if (!create_image(image, size, size, VK_FORMAT_D32_SFLOAT,
                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT)) {
        destroy_image(image);
        return false;
    }
    printf("[video] shadow map %ux%u\n", size, size);
    return true;
}

void R3DRenderer::bind_shadow_map() {
    // The depth pass itself always reads a stand-in, never its own attachment.
    VkDescriptorImageInfo info{nearest_, shadow_map_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    for (VkDescriptorSet set : {r3d_aux_set_, r3d_aux_opaque_set_, r3d_aux_probe_set_}) {
        write.dstSet = set;
        vkUpdateDescriptorSets(dev_, 1, &write, 0, nullptr);
    }
}

void R3DRenderer::apply_shadow_map(VkCommandBuffer cmd) {
    Image next;
    if (!create_shadow_map(next)) {
        shadow_quality_ = shadow_map_.w == nico::shadow_map_size(nico::ShadowMapQuality::High)
                            ? nico::ShadowMapQuality::High : nico::ShadowMapQuality::Performance;
        fprintf(stderr, "[video] keeping the %ux%u shadow map\n", shadow_map_.w, shadow_map_.h);
        return;
    }
    // Only on a setting change. Finish any readers before replacing their descriptors.
    vkDeviceWaitIdle(dev_);
    std::swap(next, shadow_map_);
    transition(cmd, shadow_map_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    bind_shadow_map();
    destroy_image(next);
}

bool R3DRenderer::init(VkPresenter& vk, float supersample, int msaa, int aniso, bool dlaa, int dlss_mode, int dlss_model) {
    vk_ = &vk;
    dev_ = vk.device();
    supersample_ = std::clamp(supersample, 0.5f, 4.0f);
    aniso_ = float(std::clamp(aniso, 0, 16));
    // DLAA does the anti-aliasing itself from aliased single-sample input
    if (dlaa && start_dlaa(dlss_mode, dlss_model)) msaa = 1;
    // (no DLSS on this GPU, not an RTX or no NGX: MSAA as asked, or where the
    // owner said so FXAA over one sample, far cheaper than MSAA on an old GPU)
    else if (dlaa && fxaa_without_dlss_) msaa = 1, fxaa_fallback_ = true;
    msaa_wanted_ = msaa;
    samples_ = msaa_level(msaa);
    const VkPhysicalDeviceLimits& limits = vk.limits();
    // The texture pack and the 2D replacements are arrays of images indexed
    // per polygon: they need the descriptor indexing features
    if (!vk.descriptor_indexing()) {
        fprintf(stderr, "[vulkan] this GPU lacks the descriptor indexing features the renderer needs (see above)\n");
        return false;
    }

    const VkImageUsageFlags sampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!create_image(texture_ram_, 2048, 2048, VK_FORMAT_R16_UINT, sampled, VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    if (!create_image(back_, BACK_W, SCREEN_H, VK_FORMAT_B8G8R8A8_UNORM, sampled, VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    if (!create_image(front_, SCREEN_W, SCREEN_H, VK_FORMAT_B8G8R8A8_UNORM, sampled, VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    if (!create_buffer(texture_staging_, 2048 * 2048 * 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return false;
    if (!create_image(text_cells_, TEXT_ROW_TEXELS, TEXT_ROWS, VK_FORMAT_B8G8R8A8_UNORM,
                      sampled, VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    if (!create_image(sky_coords_, SKY_COORDS_W, SKY_COORDS_H, VK_FORMAT_B8G8R8A8_UNORM, sampled,
                      VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    if (!create_buffer(layer_staging_, (BACK_W + SCREEN_W) * SCREEN_H * 4 + TEXT_CELLS_BYTES + SKY_COORDS_BYTES,
                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
        return false;
    // A new panorama needs a full draw even when the clouds are fixed.
    sky_update_ = {};
    if (!create_image(sky_fields_, SKY_FIELDS_W, SKY_FIELDS_H, VK_FORMAT_R8G8B8A8_UNORM,
                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | sampled, VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    // What the GPU reads every image (the vertices, several times a frame)
    // goes to its own memory when there is some the host can write
    // (NICO_VERTICES_SYSTEM_MEMORY: the system's, to compare)
    vertex_upload_.invalidate();
    if (!create_buffer(vertices_, 8u << 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices_in_gpu())) return false;
    if (!create_buffer(atmosphere_uniform_, sizeof(AtmosphereUniform), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true))
        return false;
    memset(atmosphere_uniform_.mapped, 0, sizeof(AtmosphereUniform));
    {   // (and how much of the GPU's memory the CPU can write: 256 MB without resizable BAR)
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(vk.gpu(), &mp);
        VkDeviceSize bar = 0;
        const VkMemoryPropertyFlags writable = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mp.memoryTypes[i].propertyFlags & writable) == writable)
                bar = std::max(bar, mp.memoryHeaps[mp.memoryTypes[i].heapIndex].size);
        printf("[vulkan] vertices in %s memory (the CPU can write %llu MB of the GPU's)\n",
               vertices_.device_local ? "the GPU's own" : "system", (unsigned long long)(bar >> 20));
    }

    shadow_quality_ = nico::shadow_map_default(nico::env("NICO_SHADOW_MAP_SIZE"));
    if (!create_shadow_map(shadow_map_)) return false;
    if (!create_image(exposure_, 1, 1, VK_FORMAT_R16_SFLOAT,
                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    if (!create_image(blank_color_, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, sampled, VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    if (!create_image(blank_depth_, 1, 1, VK_FORMAT_D32_SFLOAT, sampled, VK_IMAGE_ASPECT_DEPTH_BIT)) return false;
    if (!create_image(car_probe_, CAR_PROBE_CARS * CAR_PROBES, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                      VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    vk.run_once([&](VkCommandBuffer cmd) {
        transition(cmd, shadow_map_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        // The stand-ins: no glow, nothing near (reverse Z: 0 is the far end)
        transition(cmd, blank_depth_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        VkClearDepthStencilValue far_away{0.0f, 0};
        VkImageSubresourceRange depth_range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vkCmdClearDepthStencilImage(cmd, blank_depth_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far_away, 1,
                                    &depth_range);
        transition(cmd, blank_depth_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        VkClearColorValue start{};
        start.float32[0] = std::log(0.17f);   // a typical scene: exposure 1
        VkImageSubresourceRange one{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        transition(cmd, exposure_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(cmd, exposure_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &start, 1, &one);
        transition(cmd, exposure_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        VkClearColorValue zero{};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        for (Image* img : {&texture_ram_, &back_, &front_, &text_cells_, &sky_coords_, &sky_fields_, &blank_color_}) {
            transition(cmd, *img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdClearColorImage(cmd, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            transition(cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        VkClearColorValue open{};   // the cars' probes: all the sun, all the sky, until taken
        open.float32[0] = open.float32[1] = open.float32[2] = open.float32[3] = 1.0f;
        transition(cmd, car_probe_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(cmd, car_probe_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &open, 1, &range);
        transition(cmd, car_probe_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(dev_, &si, nullptr, &nearest_);
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    vkCreateSampler(dev_, &si, nullptr, &linear_);
    // Replacement textures: trilinear + anisotropic, repeating (mirroring is done in the shader)
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    si.anisotropyEnable = vk.anisotropy() ? VK_TRUE : VK_FALSE;
    si.maxAnisotropy = vk.anisotropy() ? std::min(16.0f, limits.maxSamplerAnisotropy) : 1.0f;
    si.maxLod = VK_LOD_CLAMP_NONE;
    vkCreateSampler(dev_, &si, nullptr, &replace_sampler_);
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    vkCreateSampler(dev_, &si, nullptr, &overlay_sampler_);
    // The sky panorama wraps around the camera (x), from horizon to zenith (y)
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.anisotropyEnable = VK_FALSE;
    si.maxAnisotropy = 1.0f;
    si.maxLod = 0.0f;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    vkCreateSampler(dev_, &si, nullptr, &sky_sampler_);

    // Ray tracing, when the GPU has it: its acceleration structure is built once
    // empty here, so the descriptors always point at a valid one
    if (rt_.init(vk)) printf("[video] ray tracing available (sun shadows)\n");

    // Descriptor sets: texture RAM for the 3D pass; 3D image + two 2D layers for composition;
    // both also see the atmosphere parameters
    // (what the traced rays need is also the vertex shader's: it traces the
    // light of each puff of dust, r3d.vert)
    const VkShaderStageFlags rt_stages = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT;
    // Texture pack slots: as many as the GPU allows in one shader stage, up to
    // TEXTURE_SLOTS (Intel drivers allow few without update-after-bind)
    const bool uab = vk.update_after_bind();
    {
        VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &p12;
        vkGetPhysicalDeviceProperties2(vk.gpu(), &p2);
        const VkPhysicalDeviceLimits& l = p2.properties.limits;
        uint64_t limit = uab ? std::min({p12.maxPerStageDescriptorUpdateAfterBindSamplers,
                                         p12.maxPerStageDescriptorUpdateAfterBindSampledImages,
                                         p12.maxDescriptorSetUpdateAfterBindSamplers,
                                         p12.maxDescriptorSetUpdateAfterBindSampledImages,
                                         p12.maxPerStageUpdateAfterBindResources})
                             : std::min({l.maxPerStageDescriptorSamplers, l.maxPerStageDescriptorSampledImages,
                                         l.maxDescriptorSetSamplers, l.maxDescriptorSetSampledImages,
                                         l.maxPerStageResources});
        // (16: room for the stage's other textures, buffers and attachments)
        texture_slots_ = uint32_t(std::clamp<int64_t>(int64_t(limit) - 16, 2, TEXTURE_SLOTS));
        if (texture_slots_ < TEXTURE_SLOTS)
            printf("[video] texture pack limited to %u images by the GPU (%s limit %llu)\n", texture_slots_,
                   uab ? "update-after-bind" : "descriptor", (unsigned long long)limit);
    }
    // (the sun shadow map and the world depth, once 4 and 5: set 1, r3d_aux_layout_)
    VkDescriptorSetLayoutBinding b0[5] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, rt_stages},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, texture_slots_, rt_stages},
        {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, rt_stages},
        {6, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, rt_stages},   // ray tracing: the world
        {7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, rt_stages},   // ray tracing: cut-out triangles
    };
    const uint32_t r3d_bindings = rt_.ready() ? 5 : 3;
    // Replacement slots are filled while earlier frames may still be in flight
    const VkDescriptorBindingFlags pending =
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    VkDescriptorBindingFlags bflags[5] = {
        0, pending | (uab ? VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT : 0u), 0, 0, 0};
    VkDescriptorSetLayoutBindingFlagsCreateInfo bfi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    bfi.bindingCount = r3d_bindings;
    bfi.pBindingFlags = bflags;
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.pNext = &bfi;
    li.flags = uab ? VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT : 0u;
    li.bindingCount = r3d_bindings;
    li.pBindings = b0;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &r3d_set_layout_);
    li.flags = 0;
    li.pNext = nullptr;
    // 5: high-resolution text atlas (only bound when there is one), 6: text cells,
    // 7: alpha of the 3D image (in red), 9: backdrop replacement coordinates,
    // 8: the players' own sight pictures (only bound when there is one),
    // 10: the drawn skies' clouds (sky_fields_)
    // (the bloom, exposure, diffusion, tight bloom and light shafts: set 1, compose_fx_layout_)
    VkDescriptorSetLayoutBinding cb[11];
    for (uint32_t i = 0; i < 3; i++)
        cb[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[3] = {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, PICTURE_SLOTS, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[4] = {4, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[5] = {5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[6] = {6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[7] = {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[8] = {9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[9] = {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2, VK_SHADER_STAGE_FRAGMENT_BIT};
    cb[10] = {10, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorBindingFlags cflags[11] = {0, 0, 0, pending, 0, pending, 0, 0, 0, pending, 0};
    bfi.bindingCount = 11;
    bfi.pBindingFlags = cflags;
    li.pNext = &bfi;
    li.bindingCount = 11;
    li.pBindings = cb;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &compose_set_layout_);
    li.pNext = nullptr;
    // The second sets (issue #158 of the game): images that some pass draws into
    VkDescriptorSetLayoutBinding fxb[5];
    for (uint32_t i = 0; i < 5; i++)
        fxb[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    li.bindingCount = 4;   // shadow map, world depth, the cars' light probes, the 2D layer behind
    li.pBindings = fxb;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &r3d_aux_layout_);
    li.bindingCount = 5;   // bloom, exposure, diffusion, tight bloom, light shafts
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &compose_fx_layout_);
    // Bloom passes: one source image each
    li.bindingCount = 1;
    li.pBindings = cb;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &bloom_set_layout_);
    // Ambient occlusion: world depth and the raw occlusion; over time
    // (ao_history.frag) also the motion vectors and the history to read
    li.bindingCount = 5;
    li.pBindings = fxb;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &ao_set_layout_);
    li.pBindings = cb;
    // The alpha over time with DLAA: jittered alpha, motion vectors, history
    li.bindingCount = 3;
    vkCreateDescriptorSetLayout(dev_, &li, nullptr, &alpha_set_layout_);

    VkDescriptorPoolSize ps[4] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 85 + texture_slots_ + PICTURE_SLOTS},   // (the occlusion's five sets: 5 each)
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1},
    };
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = 23;
    if (uab) pi.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pi.poolSizeCount = rt_.ready() ? 4 : 2;
    pi.pPoolSizes = ps;
    vkCreateDescriptorPool(dev_, &pi, nullptr, &pool_);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &r3d_set_layout_;
    vkAllocateDescriptorSets(dev_, &ai, &r3d_set_);
    ai.pSetLayouts = &compose_set_layout_;
    vkAllocateDescriptorSets(dev_, &ai, &compose_set_);
    ai.pSetLayouts = &bloom_set_layout_;
    for (VkDescriptorSet& s : bloom_sets_) vkAllocateDescriptorSets(dev_, &ai, &s);
    for (VkDescriptorSet& s : diff_sets_) vkAllocateDescriptorSets(dev_, &ai, &s);
    vkAllocateDescriptorSets(dev_, &ai, &rays_set_);
    ai.pSetLayouts = &ao_set_layout_;
    vkAllocateDescriptorSets(dev_, &ai, &ao_set_);
    for (VkDescriptorSet& s : ao_gather_sets_) vkAllocateDescriptorSets(dev_, &ai, &s);
    for (VkDescriptorSet& s : ao_gathered_sets_) vkAllocateDescriptorSets(dev_, &ai, &s);
    ai.pSetLayouts = &alpha_set_layout_;
    vkAllocateDescriptorSets(dev_, &ai, &alpha_set_);
    ai.pSetLayouts = &r3d_aux_layout_;
    for (VkDescriptorSet* s : {&r3d_aux_set_, &r3d_aux_opaque_set_, &r3d_aux_shadow_set_, &r3d_aux_probe_set_})
        vkAllocateDescriptorSets(dev_, &ai, s);
    ai.pSetLayouts = &compose_fx_layout_;
    for (VkDescriptorSet* s : {&compose_fx_set_, &compose_fx_inner_set_, &compose_fx_measure_set_})
        vkAllocateDescriptorSets(dev_, &ai, s);
    {   // The second sets: the stand-ins until the images exist (ensure_targets)
        auto put = [&](VkDescriptorSet set, uint32_t binding, VkSampler sampler, VkImageView view) {
            VkDescriptorImageInfo info{sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet sw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            sw.dstSet = set;
            sw.dstBinding = binding;
            sw.descriptorCount = 1;
            sw.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            sw.pImageInfo = &info;
            vkUpdateDescriptorSets(dev_, 1, &sw, 0, nullptr);
        };
        bind_shadow_map();
        put(r3d_aux_shadow_set_, 0, nearest_, blank_depth_.view);
        for (VkDescriptorSet s : {r3d_aux_set_, r3d_aux_opaque_set_, r3d_aux_shadow_set_, r3d_aux_probe_set_}) {
            put(s, 1, nearest_, blank_depth_.view);
            put(s, 2, nearest_, s == r3d_aux_probe_set_ ? blank_color_.view : car_probe_.view);
            put(s, 3, linear_, back_.view);   // (haze_appears)
        }
        for (VkDescriptorSet s : {compose_fx_set_, compose_fx_inner_set_, compose_fx_measure_set_}) {
            put(s, 0, linear_, blank_color_.view);
            put(s, 1, nearest_, s == compose_fx_measure_set_ ? blank_color_.view : exposure_.view);
            put(s, 2, linear_, blank_color_.view);
            put(s, 3, linear_, blank_color_.view);
            put(s, 4, linear_, blank_color_.view);
        }
    }

    VkDescriptorImageInfo tex{nearest_, texture_ram_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = r3d_set_;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &tex;
    vkUpdateDescriptorSets(dev_, 1, &w, 0, nullptr);
    if (rt_.ready()) {
        VkAccelerationStructureKHR tlas = rt_.tlas();
        VkWriteDescriptorSetAccelerationStructureKHR as{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
        as.accelerationStructureCount = 1;
        as.pAccelerationStructures = &tlas;
        VkWriteDescriptorSet aw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        aw.pNext = &as;
        aw.dstSet = r3d_set_;
        aw.dstBinding = 6;
        aw.descriptorCount = 1;
        aw.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        vkUpdateDescriptorSets(dev_, 1, &aw, 0, nullptr);
        VkDescriptorBufferInfo cut{rt_.cutouts(), 0, VK_WHOLE_SIZE};
        aw.pNext = nullptr;
        aw.dstBinding = 7;
        aw.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        aw.pBufferInfo = &cut;
        vkUpdateDescriptorSets(dev_, 1, &aw, 0, nullptr);
        rt_generation_ = rt_.generation();
    }
    w.dstBinding = 0;
    VkDescriptorBufferInfo atmosphere_info{atmosphere_uniform_.buffer, 0, sizeof(AtmosphereUniform)};
    VkWriteDescriptorSet fw[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (int i = 0; i < 2; i++) {
        fw[i].dstSet = i == 0 ? r3d_set_ : compose_set_;
        fw[i].dstBinding = i == 0 ? 2 : 4;
        fw[i].descriptorCount = 1;
        fw[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        fw[i].pBufferInfo = &atmosphere_info;
    }
    vkUpdateDescriptorSets(dev_, 2, fw, 0, nullptr);
    VkDescriptorImageInfo cells{nearest_, text_cells_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    w.dstSet = compose_set_;
    w.dstBinding = 6;
    w.pImageInfo = &cells;
    vkUpdateDescriptorSets(dev_, 1, &w, 0, nullptr);
    VkDescriptorImageInfo sky{nearest_, sky_coords_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    w.dstBinding = 9;
    w.pImageInfo = &sky;
    vkUpdateDescriptorSets(dev_, 1, &w, 0, nullptr);
    VkDescriptorImageInfo fields{sky_sampler_, sky_fields_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    w.dstBinding = 10;
    w.pImageInfo = &fields;
    vkUpdateDescriptorSets(dev_, 1, &w, 0, nullptr);

    VkPushConstantRange pr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ViewportPush)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkDescriptorSetLayout r3d_sets[2] = {r3d_set_layout_, r3d_aux_layout_};
    pli.setLayoutCount = 2;
    pli.pSetLayouts = r3d_sets;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pr;
    vkCreatePipelineLayout(dev_, &pli, nullptr, &r3d_layout_);
    VkPushConstantRange cpr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ComposePush)};
    VkDescriptorSetLayout compose_sets[2] = {compose_set_layout_, compose_fx_layout_};
    pli.pSetLayouts = compose_sets;
    pli.pPushConstantRanges = &cpr;
    vkCreatePipelineLayout(dev_, &pli, nullptr, &compose_layout_);
    pli.setLayoutCount = 1;
    VkPushConstantRange bpr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    pli.pSetLayouts = &bloom_set_layout_;
    pli.pPushConstantRanges = &bpr;
    vkCreatePipelineLayout(dev_, &pli, nullptr, &bloom_layout_);
    pli.setLayoutCount = 0;   // the sky panorama: push constants only (the drift, in 16 bytes as well)
    vkCreatePipelineLayout(dev_, &pli, nullptr, &sky_layout_);
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &alpha_set_layout_;
    VkPushConstantRange tpr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32};   // (its texel size and the share drawn)
    pli.pPushConstantRanges = &tpr;
    vkCreatePipelineLayout(dev_, &pli, nullptr, &alpha_layout_);
    pli.pPushConstantRanges = &bpr;
    VkPushConstantRange apr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128};   // (ao_common.glsl: eight vec4)
    // Traced, the ambient occlusion also sees the 3D pass's set (the world's rays)
    VkDescriptorSetLayout ao_sets[2] = {ao_set_layout_, r3d_set_layout_};
    pli.setLayoutCount = rt_.ready() ? 2 : 1;
    pli.pSetLayouts = ao_sets;
    pli.pPushConstantRanges = &apr;
    vkCreatePipelineLayout(dev_, &pli, nullptr, &ao_layout_);

    return create_pipelines(true);
}

// The composition's sets: the main one and, as set 1, the bloom / exposure /
// diffusion images (or stand-ins for the one a pass draws into)
void R3DRenderer::bind_compose_sets(VkCommandBuffer cmd, VkDescriptorSet fx) {
    VkDescriptorSet sets[2] = {compose_set_, fx};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_layout_, 0, 2, sets, 0, nullptr);
}

// The 3D pass's sets: the main one and, as set 1, the shadow map and the world
// depth (or stand-ins where they are being drawn or not readable yet)
void R3DRenderer::bind_r3d_sets(VkCommandBuffer cmd, VkDescriptorSet aux) {
    VkDescriptorSet sets[2] = {r3d_set_, aux};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, r3d_layout_, 0, 2, sets, 0, nullptr);
}

VkPipeline R3DRenderer::make_pipeline(const PipelineDesc& d) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, d.vs, "main"};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, d.fs, "main"};
    const VkBool32 prepass = VK_TRUE;
    const VkSpecializationMapEntry prepass_entry{0, 0, sizeof(VkBool32)};
    const VkSpecializationInfo prepass_info{1, &prepass_entry, sizeof(VkBool32), &prepass};
    if (d.prepass) stages[1].pSpecializationInfo = &prepass_info;

    VkVertexInputBindingDescription binding{0, sizeof(R3DVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[10] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(R3DVertex, pos)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(R3DVertex, nrm)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(R3DVertex, uv)},
        {3, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(R3DVertex, color)},
        {4, 0, VK_FORMAT_R32_UINT, offsetof(R3DVertex, tex)},
        {5, 0, VK_FORMAT_R32_UINT, offsetof(R3DVertex, flags)},
        {6, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(R3DVertex, shade)},
        {7, 0, VK_FORMAT_R32_UINT, offsetof(R3DVertex, replace)},
        {8, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(R3DVertex, prev)},
        {9, 0, VK_FORMAT_R32_UINT, offsetof(R3DVertex, surface)},
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    if (d.vertex_input) {
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = 10;
        vi.pVertexAttributeDescriptions = attrs;
    }
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vps.viewportCount = vps.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;   // facing is decided on the CPU with the face normal
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = d.samples;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = d.depth;
    ds.depthWriteEnable = d.depth_write;
    ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;   // reverse Z
    if (d.once) {   // passes where the stencil is still 0 and marks it: one blend per pixel (per sample)
        ds.stencilTestEnable = VK_TRUE;
        ds.front.failOp = VK_STENCIL_OP_KEEP;
        ds.front.passOp = VK_STENCIL_OP_INCREMENT_AND_CLAMP;
        ds.front.depthFailOp = VK_STENCIL_OP_KEEP;
        ds.front.compareOp = VK_COMPARE_OP_EQUAL;
        ds.front.compareMask = ds.front.writeMask = 0xFF;
        ds.front.reference = 0;
        ds.back = ds.front;
    }
    VkPipelineColorBlendAttachmentState cbas[3]{};
    VkPipelineColorBlendAttachmentState& cba = cbas[0];
    cba.colorWriteMask = 0xF;
    // Motion vectors: written by the opaque pass; translucent surfaces keep what
    // is behind, except the dust where it is dense (its own laid over it by its
    // w, r3d.frag; 0 for the rest). As Sega Rally 2's own renderer
    // (The opaque colour after their depth, opaque_shaded_, writes them with
    // no depth writes; so does a pass of its own with no depth at all:
    // ao_history's second target)
    cbas[1].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT;
    if (d.blend && !d.depth_write) {
        cbas[1].blendEnable = VK_TRUE;
        cbas[1].srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        cbas[1].dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cbas[1].colorBlendOp = VK_BLEND_OP_ADD;
        cbas[1].srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        cbas[1].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cbas[1].alphaBlendOp = VK_BLEND_OP_ADD;
    }
    if (d.blend) {
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    if (d.additive) {   // colour = colour + output (the sky's glow added to the bloom)
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cba.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    if (d.ease > 0) {   // colour moves a fraction of the way towards the output (the exposure)
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_CONSTANT_ALPHA;
        cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    }
    if (d.multiply) {   // colour = colour * output (ambient occlusion); alpha kept
        cba.blendEnable = VK_TRUE;
        cba.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        cba.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
        cba.colorBlendOp = VK_BLEND_OP_ADD;
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    }
    // Without the motion image (DLAA off) its slot is there with no image: it
    // takes the colour's blend, as every slot must where the GPU has no
    // independentBlend (all the same, or the pipeline is invalid: issue #158)
    if (!d.motion || !vk_->independent_blend()) cbas[1] = cba;
    // Bloom source: blended like the colour. With it the motion slot is always
    // there (without an image when DLAA is off)
    cbas[2] = cba;
    if (d.depth_only)
        for (auto& c : cbas) c.colorWriteMask = 0;
    uint32_t attachments = d.glow ? 3 : d.motion ? 2 : 1;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = attachments;
    cb.blendConstants[3] = d.ease;
    cb.pAttachments = cbas;
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;

    VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    VkFormat formats[3] = {d.color, d.motion ? VK_FORMAT_R16G16_SFLOAT : VK_FORMAT_UNDEFINED, VK_FORMAT_R8G8B8A8_UNORM};
    rend.colorAttachmentCount = attachments;
    rend.pColorAttachmentFormats = formats;
    rend.depthAttachmentFormat = !d.depth ? VK_FORMAT_UNDEFINED : d.stencil ? DEPTH_STENCIL : VK_FORMAT_D32_SFLOAT;
    rend.stencilAttachmentFormat = d.depth && d.stencil ? DEPTH_STENCIL : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.pNext = &rend;
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vps;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = d.layout;
    VkPipeline p = VK_NULL_HANDLE;
    if (VkResult r = vkCreateGraphicsPipelines(dev_, vk_->pipeline_cache(), 1, &gp, nullptr, &p); r != VK_SUCCESS)
        fprintf(stderr, "[vulkan] vkCreateGraphicsPipelines failed (%d)\n", int(r));
    return p;
}

bool R3DRenderer::create_pipelines(bool startup) {
    const auto start = std::chrono::steady_clock::now();
    // The shaders' own number (FNV-1a of their SPIR-V, and below of what else
    // the pipelines are made for): the presenter knows by it whether the file
    // of compiled pipelines is for them
    uint64_t shaders = 1469598103934665603ull;
    auto mix = [&](const void* data, size_t bytes) {
        for (size_t i = 0; i < bytes; i++) shaders = (shaders ^ static_cast<const uint8_t*>(data)[i]) * 1099511628211ull;
    };
    auto load = [&](const uint32_t* spv, size_t bytes) {
        mix(spv, bytes);
        return make_module(dev_, spv, bytes);
    };
    VkShaderModule r3d_vs = rt_.ready() ? load(spv_r3d_rt_vert, sizeof(spv_r3d_rt_vert))
                                        : load(spv_r3d_vert, sizeof(spv_r3d_vert));
    // With ray queries the 3D pass can also trace the sun shadows
    VkShaderModule r3d_fs = rt_.ready() ? load(spv_r3d_rt_frag, sizeof(spv_r3d_rt_frag))
                                        : load(spv_r3d_frag, sizeof(spv_r3d_frag));
    VkShaderModule c_vs = load(spv_compose_vert, sizeof(spv_compose_vert));
    VkShaderModule c_fs = load(spv_compose_frag, sizeof(spv_compose_frag));
    VkShaderModule b_fs = load(spv_bloom_frag, sizeof(spv_bloom_frag));
    VkShaderModule rays_fs = load(spv_rays_frag, sizeof(spv_rays_frag));
    VkShaderModule ao_fs = rt_.ready() ? load(spv_ao_rt_frag, sizeof(spv_ao_rt_frag))
                                       : load(spv_ao_frag, sizeof(spv_ao_frag));
    VkShaderModule aoa_fs = load(spv_ao_apply_frag, sizeof(spv_ao_apply_frag));
    VkShaderModule aoh_fs = load(spv_ao_history_frag, sizeof(spv_ao_history_frag));
    VkShaderModule alpha_fs = load(spv_alpha_taa_frag, sizeof(spv_alpha_taa_frag));
    VkShaderModule sky_fs = load(spv_sky_fields_frag, sizeof(spv_sky_fields_frag));
    VkShaderModule probe_fs = rt_.ready() ? load(spv_car_probe_rt_frag, sizeof(spv_car_probe_rt_frag))
                                          : load(spv_car_probe_frag, sizeof(spv_car_probe_frag));
    bool motion = motion_pass_ = dlaa_.ready();
    uint32_t made_for[2] = {uint32_t(samples_), motion ? 1u : 0u};
    mix(made_for, sizeof(made_for));
    const bool kept = vk_->pipelines_kept(shaders);
    // The world: 3D geometry into the HDR image, with the motion and glow slots
    PipelineDesc world{.vs = r3d_vs, .fs = r3d_fs, .layout = r3d_layout_, .color = VK_FORMAT_R16G16B16A16_SFLOAT,
                       .depth = true, .depth_write = true, .vertex_input = true, .samples = samples_,
                       .motion = motion, .glow = true, .stencil = true};
    // Their depth first (what decides it only: r3d.frag's DEPTH_PREPASS),
    // then their colour where the depth is theirs, without writing it: each
    // pixel shaded once, its nearest surface. Drawn the other way, every
    // surface was shaded as it came and traced its rays to the sun, and in a
    // jungle most of them, leaves behind leaves, were then drawn over
    PipelineDesc prepass = world;
    prepass.depth_only = true;
    prepass.prepass = true;
    PipelineDesc shaded = world;
    shaded.depth_write = false;
    PipelineDesc translucent = world;
    translucent.depth_write = false;
    translucent.blend = true;
    PipelineDesc trans_depth = world;
    trans_depth.depth_only = true;
    // The game's dark patch under each car (its shadow), made of several
    // shapes laid over each other: blended over one another they came out
    // nearly black. It is blended once at each pixel instead, with the
    // stencil: the first of it to pass the depth test takes the pixel and
    // marks it (blob_). (It was done with its depth drawn first a hair
    // farther, but where the patch lay within that hair of the road the road
    // won, the patch blended twice there and flickering black streaks crossed it)
    PipelineDesc blob = translucent;
    blob.once = true;
    // Full-screen passes: a triangle over the target, no vertex input
    compose_format_ = vk_->swap_format();
    PipelineDesc compose{.vs = c_vs, .fs = c_fs, .layout = compose_layout_, .color = compose_format_};
    PipelineDesc blur{.vs = c_vs, .fs = b_fs, .layout = bloom_layout_, .color = VK_FORMAT_R8G8B8A8_UNORM};
    PipelineDesc rays = blur;
    rays.fs = rays_fs;
    // A twentieth of the way per frame: the eye adapts over about a second
    PipelineDesc measure = compose;
    measure.color = VK_FORMAT_R16_SFLOAT;
    measure.ease = 0.05f;
    PipelineDesc glow = compose;
    glow.color = VK_FORMAT_R8G8B8A8_UNORM;
    glow.additive = true;
    struct Job {
        VkPipeline* out;
        const char* name;
        PipelineDesc desc;
    };
    const Job jobs[] = {
        {&opaque_, "opaque", world},
        {&opaque_prepass_, "opaque_prepass", prepass},
        {&opaque_shaded_, "opaque_shaded", shaded},
        {&translucent_, "translucent", translucent},
        {&trans_depth_, "trans_depth", trans_depth},
        {&blob_, "blob", blob},
        {&shadow_, "shadow", {.vs = r3d_vs, .fs = r3d_fs, .layout = r3d_layout_, .color = VK_FORMAT_UNDEFINED,
                              .depth = true, .depth_write = true, .vertex_input = true}},
        {&compose_, "compose", compose},
        {&bloom_, "bloom", blur},
        {&rays_, "rays", rays},
        {&compose_measure_, "compose_measure", measure},
        {&compose_glow_, "compose_glow", glow},
        {&ao_pass_, "ao", {.vs = c_vs, .fs = ao_fs, .layout = ao_layout_, .color = VK_FORMAT_R16G16B16A16_SFLOAT}},
        {&ao_apply_, "ao_apply", {.vs = c_vs, .fs = aoa_fs, .layout = ao_layout_, .color = VK_FORMAT_R16G16B16A16_SFLOAT,
                                  .samples = samples_, .multiply = true}},
        {&ao_apply_glow_, "ao_apply_glow", {.vs = c_vs, .fs = aoa_fs, .layout = ao_layout_, .color = VK_FORMAT_R8G8B8A8_UNORM,
                                            .samples = samples_, .multiply = true}},
        // Its second target holds the images gathered and distance.
        {&ao_history_, "ao_history", {.vs = c_vs, .fs = aoh_fs, .layout = ao_layout_, .color = VK_FORMAT_R16G16B16A16_SFLOAT,
                                      .motion = true}},
        {&alpha_taa_, "alpha_taa", {.vs = c_vs, .fs = alpha_fs, .layout = alpha_layout_, .color = VK_FORMAT_R8_UNORM}},
        {&sky_fields_pipe_, "sky_fields", {.vs = c_vs, .fs = sky_fs, .layout = sky_layout_, .color = VK_FORMAT_R8G8B8A8_UNORM}},
        // The cars' light probes blend over the stored ones.
        {&car_probe_pass_, "car_probe", {.vs = c_vs, .fs = probe_fs, .layout = r3d_layout_,
                                         .color = VK_FORMAT_R16G16B16A16_SFLOAT, .blend = true}},
    };
    constexpr size_t count = std::size(jobs);
    // Each job writes a different handle. The presenter creates a normal
    // Vulkan pipeline cache (the driver synchronizes its shared use).
    auto build = [&](size_t i) { *jobs[i].out = make_pipeline(jobs[i].desc); };
    if (startup) {
        const char* setting = nico::env("NICO_PIPELINE_THREADS");
        const unsigned limit = setting ? unsigned(std::max(0, atoi(setting))) : 0;
        size_t shown = 0;
        const unsigned threads = nico::build_pipelines(count, limit, build, [&](size_t done) {
            // show_wait uploads a whole image and waits for the queue. Keep
            // the spinner for quick builds and redraw only when the bar moves.
            if (!kept && done > shown && done < count) {
                vk_->show_wait("Compiling shaders", float(done) / float(count));
                shown = done;
            } else {
                vk_->poll_wait();
            }
        });
        if (shown) vk_->show_wait();
        const auto elapsed = std::chrono::steady_clock::now() - start;
        printf("[vulkan] %zu pipelines in %.1f ms (threads %u, cache %s)\n",
               count, std::chrono::duration<double, std::milli>(elapsed).count(), threads, kept ? "matched" : "unmatched");
    } else {
        // Rebuilding at a frame boundary after an MSAA change.
        for (size_t i = 0; i < count; ++i) build(i);
    }
    for (auto m : {r3d_vs, r3d_fs, c_vs, c_fs, b_fs, rays_fs, ao_fs, aoa_fs, aoh_fs, alpha_fs, sky_fs, probe_fs}) vkDestroyShaderModule(dev_, m, nullptr);
    // Name the ones missing, so a report says which pass this GPU could not build
    bool ok = true;
    for (const auto& job : jobs)
        if (!*job.out) {
            fprintf(stderr, "[vulkan] no %s pipeline%s\n", job.name, rt_.ready() ? " (ray tracing on)" : "");
            ok = false;
        }
    return ok;
}

void R3DRenderer::destroy_pipelines() {
    for (VkPipeline* p : {&opaque_, &opaque_prepass_, &opaque_shaded_, &translucent_, &blob_, &trans_depth_, &shadow_, &compose_measure_, &compose_, &bloom_,
                          &rays_, &compose_glow_, &ao_pass_, &ao_apply_, &ao_apply_glow_, &ao_history_, &alpha_taa_,
                          &sky_fields_pipe_, &car_probe_pass_})
        if (*p) vkDestroyPipeline(dev_, *p, nullptr), *p = VK_NULL_HANDLE;
}
