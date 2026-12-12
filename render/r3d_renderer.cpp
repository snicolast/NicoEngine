#include "r3d_renderer.h"
#include "pipeline_build.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "nico_frame.h"   // sides_out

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
#include "switches.h"

namespace {

constexpr size_t TEXT_CELLS_BYTES = TEXT_ROW_TEXELS * TEXT_ROWS * 4;
constexpr size_t SKY_COORDS_BYTES = size_t(SKY_COORDS_W) * SKY_COORDS_H * 4;

struct ViewportPush {
    float proj[16];
    float sun[4];
    float fog_color[4];
    float params[4];    // ambient, fog density, fog start, interpolation of the previous image
    float quality[4];   // MSAA samples (negative: translucent pass; fraction: DLAA alpha noise seed),
                        // max anisotropic taps
};
static_assert(sizeof(ViewportPush) <= 128, "push constant budget");

// Uniform block of atmosphere.glsl
struct AtmosphereUniform {
    float axes[12];
    float camera[4];
    float sun[4];
    float view[4];
    float haze[4];
    float range[4];
    float backdrop[4];
    float scroll_fog[4];
    float scroll_rect[4];
    float shadow_matrix[16];
    float shadow[4];
    float soft[4];
    float mist[4];
    float sunlight[4];
    float spot[4];
    float spot_color[4];
    float spot_fog[4];
    float gi[4];
    float mirror[4];
    float rt[4];
    float dust_mv[4];
    float car_probe[4];
    float car_box[48];
    float car_shadow[4];
    float looks[4];
    float sky_sun[4];
    // The weather (r3d_weather.h, r3d_rain.h): rain x amount; wind x, z drift;
    // the lightning's flash, its channel and the weather's grey over the sky
    float rain[4];
    float wind[4];
    float bolt[4];
    float bolt_light[4];
    float bolt_seg[R3DRenderer::BOLT_SEGMENTS * 4];
    float weather[4];
    float tone[4];   // x: the contrast curve's share (set_contrast); y: fogged scenery's glow (sky_glow_share)
    float spot2[4];  // the other player's lamp (set_lamp_turns): as spot (z 0: none)
    float surfaces[4];   // x: night lights on (set_night_lights); y, z: the dark ahead's distance and amount (set_dark_ahead, R3DScene::dark_far)
    // The world in space (R3DViewport::space): x how far past what it shadows a
    // caster may be in the shadow map's depth (0: any), y the sun rays' reach
    // (0: SUN_RANGE), z hulls toned to the films' grey (set_space_look)
    float space[4];
    // x: the full glow of a dark scene, y: the films' grade (set_space_look),
    // z: 1 = the renderer's space drawn behind (set_space_backdrop; compose.frag)
    float space_look[4];
    // The renderer's space in place of the game's star field (R3DScene::star_axes):
    // its axes in view space (w of the first: 1 = drawn), its viewport's
    // projection (as view) and its rectangle in the 3D image (fractions)
    float stars[12];
    float stars_view[4];
    float stars_rect[4];
    float glow[R3DScene::MAX_GLOWS * 12];   // the lights of what glows (R3DScene::glows): an end + radius, the other + strength, colour
    float glow_info[4];   // x how many; y glossy black (set_glossy_black), z sand (set_sand)
    // The HUD's bands as they are (R3DScene::hud_bands; compose.frag), where
    // the composition's three cannot be them: rows y0, y1, columns left,
    // right; how many rows lower each right end goes, four to a vec4; x of
    // hud_info how many (0: the three, or none)
    float hud_band[R3DScene::MAX_HUD_BANDS * 4];
    float hud_band_down[R3DScene::MAX_HUD_BANDS];
    float hud_info[4];
    // x: 1 = a sky with clouds in the place of the sky dome the game left out
    // (R3DScene::open_sky), in the world viewport's rectangle (open_sky_rect,
    // fractions of the 3D image) and of its colours (top, horizon, haze);
    // y: 1 = the thin gaps between pieces of scenery filled (set_fill_gaps)
    float open_sky[4];
    float open_sky_rect[4];
    float open_sky_colour[12];
    // Surface relief (set_relief): x how far the textures' slopes tilt the
    // light (0: off), y the distance where it has faded out (view units)
    float relief[4];
    // Things fixed about the camera with casters of their own (R3DScene::
    // casters: a cockpit): x 1 = their sun shadows traced through them, y
    // how much their traced occlusion darkens them (0: none)
    float fixed_things[4];
};

// The cars, stands and poles are a few units big, so the map covers little
// ground at a fine texel (at 220 units and 2048 texels the shadows without
// ray tracing were blotchy and thin ones vanished)
constexpr uint32_t SHADOW_SIZE = 4096;   // shadow map, square
// The shadow map's casters include the world's polygons turned away from the
// camera (R3DScene::backs), as the traced shadows' do: left out, about half
// the scenery cast no shadow, and as the camera turned the hills' and
// cliffs' sides came and went, their shadows sweeping over the road in
// chunks (GitHub issue #131). Uploaded after the scene's vertices.
// NICO_SHADOWMAP_BACKS=0: as before
bool shadowmap_backs() {
    static const bool on = !(nico::env("NICO_SHADOWMAP_BACKS") && atoi(nico::env("NICO_SHADOWMAP_BACKS")) == 0);
    return on;
}
// The 3D pass's depth, with a stencil for the cars' patch (blob_)
constexpr VkFormat DEPTH_STENCIL = VK_FORMAT_D32_SFLOAT_S8_UINT;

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

// Push constants of compose.frag (layout(push_constant) uniform Compose), in
// its order; what each field means is documented there
struct R3DRenderer::ComposePush {
    float scale[2], offset[2], sight1[2], sight2[2], window[2], layer2d[2], filter2d[2], sharpen[2];
    float hud[4], sky[4], effects[4], bands[4];
};

ScreenLayout compute_layout(float win_w, float win_h, float max_aspect, float px_aspect) {
    ScreenLayout l{};
    l.px_aspect = px_aspect > 0 ? px_aspect : 1.0f;
    // (in Model 3 pixels: a window's width counts px_aspect times fewer of them)
    float aspect = win_h > 0 ? win_w / win_h / l.px_aspect : 4.0f / 3.0f;
    float max_w = SCREEN_H * std::max(max_aspect / l.px_aspect, float(SCREEN_W) / SCREEN_H);
    l.view_w = std::clamp(SCREEN_H * aspect, float(SCREEN_W), max_w);
    l.scale = std::min(win_w / (l.view_w * l.px_aspect), win_h / SCREEN_H);
    l.ox = (win_w - l.view_w * l.scale * l.px_aspect) / 2;
    l.oy = (win_h - SCREEN_H * l.scale) / 2;
    l.game_x0 = (l.view_w - SCREEN_W) / 2;
    l.hud_x = nico::sides_out(float(SCREEN_W), float(SCREEN_H), l.view_w);
    return l;
}

// Whether the vertices may go to the GPU's own memory (debugging aid:
// NICO_VERTICES_SYSTEM_MEMORY keeps them in the system's, to compare)
static bool vertices_in_gpu() {
    static const bool system_only = nico::env("NICO_VERTICES_SYSTEM_MEMORY") != nullptr;
    return !system_only;
}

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
    vkBindImageMemory(dev_, img.image, img.memory, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {aspect, 0, 1, 0, 1};
    vkCreateImageView(dev_, &vi, nullptr, &img.view);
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
    // The drawn skies' clouds, drawn a strip per picture (record_sky_fields)
    if (!create_image(sky_fields_, SKY_FIELDS_W, SKY_FIELDS_H, VK_FORMAT_R8G8B8A8_UNORM,
                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | sampled, VK_IMAGE_ASPECT_COLOR_BIT))
        return false;
    // What the GPU reads every image (the vertices, several times a frame)
    // goes to its own memory when there is some the host can write
    // (NICO_VERTICES_SYSTEM_MEMORY: the system's, to compare)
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

    // Clear the texture RAM and the 2D layers once
    if (!create_image(shadow_map_, SHADOW_SIZE, SHADOW_SIZE, VK_FORMAT_D32_SFLOAT,
                      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT))
        return false;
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
        for (VkDescriptorSet s : {r3d_aux_set_, r3d_aux_opaque_set_, r3d_aux_shadow_set_, r3d_aux_probe_set_}) {
            put(s, 0, nearest_, s == r3d_aux_shadow_set_ ? blank_depth_.view : shadow_map_.view);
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

// The highest MSAA level the GPU has (for colour, depth and stencil), not above `samples`
VkSampleCountFlagBits R3DRenderer::msaa_level(int samples) const {
    const VkPhysicalDeviceLimits& l = vk_->limits();
    VkSampleCountFlags counts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts &
                                l.framebufferStencilSampleCounts;
    VkSampleCountFlagBits level = VK_SAMPLE_COUNT_1_BIT;
    for (int s = 2; s <= std::min(samples, 8); s *= 2)
        if (counts & s) level = VkSampleCountFlagBits(s);
    return level;
}

bool R3DRenderer::start_dlaa(int dlss_mode, int dlss_model) {
    if (!dlaa_.init(vk_->instance(), vk_->gpu(), dev_)) return false;
    const int mode = std::clamp(dlss_mode, 0, dlss::MODE_COUNT - 1);
    upscale_ = dlss::MODE_SCALE[mode];   // QUALITY two thirds of the size each way ... ULTRA PERFORMANCE a third
    jitter_phases_ = uint32_t(8.0f * upscale_ * upscale_ + 0.5f);
    VkPhysicalDeviceProperties gpu;
    vkGetPhysicalDeviceProperties(vk_->gpu(), &gpu);
    const bool fp8 = dlss::has_fp8(gpu.deviceName);
    dlss_preset_ = dlss::preset_for(mode, dlss_model, fp8);
    // (dynamic_resolution(); before configure: dlss_bridge.dll. NICO_NO_DYNRES: debugging aid, never)
    dlaa_.set_dynamic(nico::env("NICO_NO_DYNRES") == nullptr);
    dlaa_.configure(mode, dlss_preset_);
    dlss_mode_ = mode, dlss_model_ = dlss_model;
    printf("[dlaa] mode %d (3D %.0f%% of the size), preset %c (%s, FP8 %s), %u jitter phases\n", mode,
           100.0f / upscale_, char('A' + dlss_preset_ - 1), dlss_model ? "chosen" : "auto", fp8 ? "yes" : "no",
           jitter_phases_);
    return true;
}

// The antialiasing changed while running: the world's pipelines and its
// targets depend on the sample count and on whether DLAA takes motion
// vectors, so both are made again (between pictures: nothing in flight)
void R3DRenderer::apply_pending() {
    if (!pending_aa_.on) return;
    const PendingAa want = pending_aa_;
    pending_aa_.on = false;
    const bool dlss_on = dlss_mode_ >= 0;
    if (want.dlss < 0 && !dlss_on && !fxaa_fallback_) {   // MSAA to MSAA: only if its samples change
        if (want.msaa == msaa_wanted_) return;
        msaa_wanted_ = want.msaa;
        if (msaa_level(want.msaa) == samples_) return;
    } else if (want.dlss >= 0 && dlss_on && want.dlss == dlss_mode_ && want.model == dlss_model_) {
        msaa_wanted_ = want.msaa;   // (DLSS as it is: for when it is left)
        return;
    } else {
        // DLSS on, off, or in another mode or model: NGX's feature is made
        // for one size and one model, so it is started again
        vkDeviceWaitIdle(dev_);
        dlaa_.shutdown();
        upscale_ = 1.0f, jitter_phases_ = 8, dlss_preset_ = 0, dlss_mode_ = -1;
        fxaa_fallback_ = want.dlss >= 0 && !start_dlaa(want.dlss, want.model) && fxaa_without_dlss_;
        if (want.dlss >= 0 && !dlaa_.ready())
            printf("[video] DLAA/DLSS not available on %s: %s\n", vk_->device_name().c_str(),
                   fxaa_fallback_ ? "FXAA" : "MSAA");
        msaa_wanted_ = want.msaa;
        jitter_index_ = 0;
    }
    vkDeviceWaitIdle(dev_);
    samples_ = dlaa_.ready() || fxaa_fallback_ ? VK_SAMPLE_COUNT_1_BIT : msaa_level(msaa_wanted_);
    destroy_pipelines();
    if (!create_pipelines(false)) fprintf(stderr, "[vulkan] could not make the pipelines again (MSAA %dx)\n", int(samples_));
    destroy_image(color_);   // ensure_targets makes every target again
    repeat_frame_.reset();   // (record_repeat: nothing of the old targets to compose again)
    repeat_push_.reset();
    if (dlaa_.ready())
        printf("[video] antialiasing NVIDIA %s\n", dlss_mode_ == 0   ? "DLAA"
                                                   : dlss_mode_ == 1 ? "DLSS QUALITY"
                                                   : dlss_mode_ == 2 ? "DLSS BALANCED"
                                                   : dlss_mode_ == 3 ? "DLSS PERFORMANCE"
                                                                     : "DLSS ULTRA PERFORMANCE");
    else if (fxaa_fallback_)
        printf("[video] antialiasing FXAA\n");
    else
        printf("[video] antialiasing MSAA %dx\n", int(samples_));
}

// w, h: the 3D image as drawn; up_w, up_h: as DLSS hands it on (the same but with DLSS upscaling)
void R3DRenderer::ensure_targets(uint32_t w, uint32_t h, uint32_t up_w, uint32_t up_h) {
    if (color_.image && color_.w == w && color_.h == h && (!dlaa_out_.image || (dlaa_out_.w == up_w && dlaa_out_.h == up_h)))
        return;
    vkDeviceWaitIdle(dev_);
    destroy_image(color_);
    destroy_image(color_ms_);
    destroy_image(depth_);
    destroy_image(motion_);
    destroy_image(dlaa_out_);
    destroy_image(alpha_out_);
    destroy_image(alpha_history_);
    destroy_image(dlaa_alpha_);
    for (Image* img : {&glow_, &glow_ms_, &bloom_a_, &bloom_b_, &bloom_c_, &depth_resolved_, &ao_, &diff_a_, &diff_b_, &rays_a_, &rays_b_,
                       &ao_hist_[0], &ao_hist_[1], &ao_meta_[0], &ao_meta_[1]})
        destroy_image(*img);
    ao_hist_valid_ = false;
    create_image(color_, w, h, VK_FORMAT_R16G16B16A16_SFLOAT,
                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    VkImageViewCreateInfo avi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    avi.image = color_.image;
    avi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    avi.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    avi.components = {VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ONE};
    avi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCreateImageView(dev_, &avi, nullptr, &color_.alpha_view);
    if (samples_ != VK_SAMPLE_COUNT_1_BIT)
        create_image(color_ms_, w, h, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT, samples_);
    bool dlaa = motion_pass_;
    create_image(depth_, w, h, DEPTH_STENCIL,
                 VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT, samples_);
    // The world's depth, kept after its opaque surfaces (sample 0 of it with
    // MSAA, a copy without) for the ambient occlusion and the soft particles;
    // and the raw occlusion
    create_image(depth_resolved_, w, h, DEPTH_STENCIL,
                 VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                 VK_IMAGE_ASPECT_DEPTH_BIT);
    // With a stencil (the cars' patch, blob_): the views above read the depth,
    // these draw into both; layout changes cover both aspects
    for (Image* img : {&depth_, &depth_resolved_}) {
        VkImageViewCreateInfo dvi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        dvi.image = img->image;
        dvi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        dvi.format = DEPTH_STENCIL;
        dvi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1};
        vkCreateImageView(dev_, &dvi, nullptr, &img->attach_view);
        img->barrier_aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    depth_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    // The occlusion at half resolution (one pixel in four): ao_apply.frag
    // brings it back to full size along the depth edges. (Its colour: the
    // bounced light of the global illumination)
    create_image(ao_, (w + 1) / 2, (h + 1) / 2, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                 VK_IMAGE_ASPECT_COLOR_BIT);
    {
        VkDescriptorImageInfo src[2] = {
            {nearest_, depth_resolved_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {nearest_, ao_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet aw[2];
        for (int i = 0; i < 2; i++) {
            aw[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            aw[i].dstSet = ao_set_;
            aw[i].dstBinding = uint32_t(i);
            aw[i].descriptorCount = 1;
            aw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            aw[i].pImageInfo = &src[i];
        }
        vkUpdateDescriptorSets(dev_, 2, aw, 0, nullptr);
        // ... and for the soft particles in the 3D pass (once it is readable:
        // before that the pass binds r3d_aux_opaque_set_, with a stand-in)
        VkWriteDescriptorSet dw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        dw.dstSet = r3d_aux_set_;
        dw.dstBinding = 1;
        dw.descriptorCount = 1;
        dw.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        dw.pImageInfo = &src[0];
        vkUpdateDescriptorSets(dev_, 1, &dw, 0, nullptr);
    }
    if (dlaa) {
        create_image(motion_, w, h, VK_FORMAT_R16G16_SFLOAT,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        // (transfer: NGX clears it itself, VUID-vkCmdClearColorImage-image-00002)
        create_image(dlaa_out_, up_w, up_h, VK_FORMAT_R16G16B16A16_SFLOAT,
                     VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT);
        create_image(alpha_out_, up_w, up_h, VK_FORMAT_R8_UNORM,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT);
        create_image(alpha_history_, up_w, up_h, VK_FORMAT_R8_UNORM,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        alpha_history_valid_ = false;
        create_image(dlaa_alpha_, up_w, up_h, VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT);
        VkDescriptorImageInfo alpha_info[3] = {{linear_, color_.alpha_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                       {nearest_, motion_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                       {linear_, alpha_history_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet alpha_writes[3];
        for (uint32_t i = 0; i < 3; i++) {
            alpha_writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            alpha_writes[i].dstSet = alpha_set_;
            alpha_writes[i].dstBinding = i;
            alpha_writes[i].descriptorCount = 1;
            alpha_writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            alpha_writes[i].pImageInfo = &alpha_info[i];
        }
        vkUpdateDescriptorSets(dev_, 3, alpha_writes, 0, nullptr);
    }
    // The traced occlusion gathered over time (ao_history.frag): it follows
    // each surface by the motion vectors, so only where they are drawn
    if (dlaa && rt_.ready()) {
        for (int k = 0; k < 2; k++) {
            create_image(ao_hist_[k], (w + 1) / 2, (h + 1) / 2, VK_FORMAT_R16G16B16A16_SFLOAT,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
            create_image(ao_meta_[k], (w + 1) / 2, (h + 1) / 2, VK_FORMAT_R16G16_SFLOAT,
                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        }
        for (int k = 0; k < 2; k++) {   // (k: the history written; the other one read)
            const VkImageLayout ro = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkDescriptorImageInfo gather[5] = {{nearest_, depth_resolved_.view, ro}, {nearest_, ao_.view, ro},
                                               {nearest_, motion_.view, ro}, {nearest_, ao_hist_[1 - k].view, ro},
                                               {nearest_, ao_meta_[1 - k].view, ro}};
            VkDescriptorImageInfo gathered[2] = {{nearest_, depth_resolved_.view, ro}, {nearest_, ao_hist_[k].view, ro}};
            VkWriteDescriptorSet hw[7];
            for (uint32_t i = 0; i < 7; i++) {
                hw[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                hw[i].dstSet = i < 5 ? ao_gather_sets_[k] : ao_gathered_sets_[k];
                hw[i].dstBinding = i < 5 ? i : i - 5;
                hw[i].descriptorCount = 1;
                hw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                hw[i].pImageInfo = i < 5 ? &gather[i] : &gathered[i - 5];
            }
            vkUpdateDescriptorSets(dev_, 7, hw, 0, nullptr);
        }
    }
    // Bloom: glow written by the 3D pass, then reduced to a quarter and blurred
    const VkImageUsageFlags target = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    create_image(glow_, w, h, VK_FORMAT_R8G8B8A8_UNORM, target, VK_IMAGE_ASPECT_COLOR_BIT);
    if (samples_ != VK_SAMPLE_COUNT_1_BIT)
        create_image(glow_ms_, w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT, samples_);
    for (Image* img : {&bloom_a_, &bloom_b_, &bloom_c_})
        create_image(*img, std::max(1u, w / 4), std::max(1u, h / 4), VK_FORMAT_R8G8B8A8_UNORM, target,
                     VK_IMAGE_ASPECT_COLOR_BIT);
    {
        VkDescriptorImageInfo src[6] = {{linear_, glow_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, bloom_a_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, bloom_b_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, bloom_c_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, bloom_a_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, bloom_c_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet bw[6];
        for (int i = 0; i < 6; i++) {
            bw[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            bw[i].dstSet = i < 4 ? bloom_sets_[i] : compose_fx_set_;
            bw[i].dstBinding = i < 4 ? 0 : i == 4 ? 0 : 3;
            bw[i].descriptorCount = 1;
            bw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bw[i].pImageInfo = &src[i];
        }
        vkUpdateDescriptorSets(dev_, 6, bw, 0, nullptr);
    }
    // Diffusion: the picture behind the HUD and its blur, a quarter of the size
    for (Image* img : {&diff_a_, &diff_b_})
        create_image(*img, std::max(1u, w / 4), std::max(1u, h / 4), VK_FORMAT_R8G8B8A8_UNORM, target,
                     VK_IMAGE_ASPECT_COLOR_BIT);
    {
        VkDescriptorImageInfo src[3] = {{linear_, diff_a_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, diff_b_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, diff_a_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet dw[3];
        for (int i = 0; i < 3; i++) {
            dw[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            dw[i].dstSet = i < 2 ? diff_sets_[i] : compose_fx_set_;
            dw[i].dstBinding = i < 2 ? 0 : 2;
            dw[i].descriptorCount = 1;
            dw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            dw[i].pImageInfo = &src[i];
        }
        vkUpdateDescriptorSets(dev_, 3, dw, 0, nullptr);
    }
    // Light shafts: the mask and its smear, a quarter of the size
    for (Image* img : {&rays_a_, &rays_b_})
        create_image(*img, std::max(1u, w / 4), std::max(1u, h / 4), VK_FORMAT_R8G8B8A8_UNORM, target,
                     VK_IMAGE_ASPECT_COLOR_BIT);
    {
        VkDescriptorImageInfo src[2] = {{linear_, rays_a_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                        {linear_, rays_b_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet rw[2];
        for (int i = 0; i < 2; i++) {
            rw[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            rw[i].dstSet = i == 0 ? rays_set_ : compose_fx_set_;
            rw[i].dstBinding = i == 0 ? 0 : 4;
            rw[i].descriptorCount = 1;
            rw[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            rw[i].pImageInfo = &src[i];
        }
        vkUpdateDescriptorSets(dev_, 2, rw, 0, nullptr);
    }
    composed_view_ = VK_NULL_HANDLE;
    composed_alpha_ = VK_NULL_HANDLE;
    if (dlaa_.ready()) bind_scene_image(dlaa_out_.view, alpha_dlaa_ ? dlaa_alpha_.view : alpha_out_.view);
    else bind_scene_image(color_.view, color_.alpha_view);
    VkDescriptorImageInfo infos[3] = {
        {linear_, color_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {nearest_, front_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {nearest_, back_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    VkWriteDescriptorSet w3[3];
    for (uint32_t i = 1; i < 3; i++) {
        w3[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w3[i].dstSet = compose_set_;
        w3[i].dstBinding = i;
        w3[i].descriptorCount = 1;
        w3[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w3[i].pImageInfo = &infos[i];
    }
    vkUpdateDescriptorSets(dev_, 2, w3 + 1, 0, nullptr);
}

// Bindings 0 and 7 of the composition: the plain 3D image or the DLAA output,
// and its alpha
void R3DRenderer::bind_scene_image(VkImageView view, VkImageView alpha) {
    if (view == composed_view_ && alpha == composed_alpha_) return;
    VkDescriptorImageInfo info[2] = {{linear_, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                     {linear_, alpha, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet w[2];
    for (int i = 0; i < 2; i++) {
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[i].dstSet = compose_set_;
        w[i].dstBinding = i ? 7 : 0;
        w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[i].pImageInfo = &info[i];
    }
    if (composed_view_) vkDeviceWaitIdle(dev_);   // the previous frame may still be reading it
    vkUpdateDescriptorSets(dev_, 2, w, 0, nullptr);
    composed_view_ = view;
    composed_alpha_ = alpha;
}

void R3DRenderer::set_layers(const uint32_t* back, const uint32_t* front) {
    uint8_t* dst = static_cast<uint8_t*>(layer_staging_.mapped);
    memcpy(dst, back, BACK_W * SCREEN_H * 4);
    memcpy(dst + BACK_W * SCREEN_H * 4, front, SCREEN_W * SCREEN_H * 4);
    layers_dirty_ = true;
    // Average colour of each row of the back layer, for the horizon colour
    // (over the 200 columns past each side it always had, as before the
    // margin grew for ultrawide views)
    constexpr int AVG_FROM = BACK_MARGIN - 200, AVG_TO = BACK_MARGIN + SCREEN_W + 200;
    for (int y = 0; y < SCREEN_H; y++) {
        float sum[3] = {0, 0, 0}, n = 0;
        for (int x = AVG_FROM; x < AVG_TO; x += 2) {
            uint32_t p = back[y * BACK_W + x];
            float a = float(p >> 24);
            if (a < 128) continue;
            sum[0] += float((p >> 16) & 255) / a;   // premultiplied
            sum[1] += float((p >> 8) & 255) / a;
            sum[2] += float(p & 255) / a;
            n++;
        }
        for (int i = 0; i < 3; i++) back_rows_[y * 4 + i] = sum[i];
        back_rows_[y * 4 + 3] = n;
    }
    {   // how bright the backdrop is on the whole (a snowfield's pale sky is all bright)
        double l = 0, n = 0;
        for (int y = 0; y < SCREEN_H; y++) {
            l += 0.2126 * back_rows_[y * 4] + 0.7152 * back_rows_[y * 4 + 1] + 0.0722 * back_rows_[y * 4 + 2];
            n += back_rows_[y * 4 + 3];
        }
        back_luma_ = n > 0 ? float(l / n) : 0.0f;
    }
    // Nothing but black (or nothing at all) behind the 3D image in the 4:3
    // area: where the night sky may show (The Lost World's night at the trailer)
    bool black = true;
    for (int y = 0; y < SCREEN_H && black; y++)
        for (int x = BACK_MARGIN; x < BACK_MARGIN + SCREEN_W; x++)
            if (back[y * BACK_W + x] & 0xFFFFFF) {
                black = false;
                break;
            }
    back_black_ = black;
}

void R3DRenderer::set_text_cells(const uint32_t* cells) {
    memcpy(static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4, cells,
           TEXT_CELLS_BYTES);
}

void R3DRenderer::set_sky_coords(const uint32_t* coords) {
    memcpy(static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4 + TEXT_CELLS_BYTES, coords,
           SKY_COORDS_BYTES);
    // Whether some pixel shows a drawn sky (compose.frag, sky_layer: one
    // that is taken, with blue's top bit): only then are its clouds drawn
    const size_t pixels = size_t(SKY_COORDS_W) * SCREEN_H;
    size_t i = 0;
    while (i < pixels && (coords[i] & 0x80000080u) != 0x80000080u) i++;
    sky_drawn_ = i < pixels;
}

// (the motion is solved here, once the frame's layers, scene and shift are
// all in)
void R3DRenderer::set_back_shift(float frames, bool camera) {
    back_shift_ = frames;
    back_shift_camera_ = camera;
    solve_sky_motion();
}

// The motion of the back layers for the frame fed last (SkyMotion), with the
// world camera's turn from the previous 3D frame when the one drawn is of
// the same frame and the game's scale is known; its texels go to the sky
// coordinates' last two rows (update_sky_motion)
void R3DRenderer::solve_sky_motion() {
    if (!sky_motion_.pending()) return;
    const R3DViewport* w = nullptr;
    if (scene_)
        for (const R3DViewport& v : scene_->viewports)
            if (v.world) w = &v;
    refresh_pose(w);
    const bool camera = back_shift_camera_ && back_turn_ > 0 && !pose_cut_ && pose_now_.valid && pose_prev_.valid;
    float turn[2] = {0, 0};
    if (camera) {   // yaw and pitch of the camera's forward axis (the world's -z in view space)
        auto yaw = [](const float* a) { return std::atan2(-a[2], -a[8]); };
        auto pitch = [](const float* a) { return std::asin(std::clamp(-a[5], -1.0f, 1.0f)); };
        const float dyaw = std::remainder(yaw(pose_now_.axes) - yaw(pose_prev_.axes), 6.2831853f);
        turn[0] = back_turn_ * dyaw;
        turn[1] = -back_turn_ * (pitch(pose_now_.axes) - pitch(pose_prev_.axes));
    }
    sky_motion_.solve(camera, turn[0], turn[1]);
    sky_motion_serial_++;
    layers_dirty_ = true;
}

// x on the sky coordinates' row SCREEN_H + 1, y on the next (compose.frag)
void R3DRenderer::update_sky_motion() {
    solve_sky_motion();
    if (!layers_dirty_) return;
    uint8_t* rows = static_cast<uint8_t*>(layer_staging_.mapped) + (BACK_W + SCREEN_W) * SCREEN_H * 4 + TEXT_CELLS_BYTES;
    for (int axis = 0; axis < 2; axis++)
        memcpy(rows + size_t(SCREEN_H + 1 + axis) * SKY_COORDS_W * 4, sky_motion_.texels() + axis * SkyMotion::ROWS,
               size_t(SkyMotion::ROWS) * 4);
}

void R3DRenderer::set_text_atlas(int w, int h, const std::vector<uint8_t>& rgba) {
    if (rgba.empty()) return;
    upload_slot(compose_set_, 5, overlay_sampler_, 0, w, h, rgba);
}

void R3DRenderer::set_sight_picture(int player, int w, int h, const std::vector<uint8_t>& rgba) {
    player &= 1;
    sight_picture_[player] = !rgba.empty() && w > 0 && h > 0;
    if (sight_picture_[player]) upload_slot(compose_set_, 8, overlay_sampler_, uint32_t(player), w, h, rgba, true, &sight_images_);
}

void R3DRenderer::upload_texture_rows(const std::vector<uint16_t>& rows, int y0, int y1) {
    memcpy(static_cast<uint8_t*>(texture_staging_.mapped) + size_t(y0) * 2048 * 2, rows.data(), rows.size() * 2);
    if (tex_y0_ >= tex_y1_) {
        tex_y0_ = y0;
        tex_y1_ = y1;
    } else {
        tex_y0_ = std::min(tex_y0_, y0);
        tex_y1_ = std::max(tex_y1_, y1);
    }
}

// A picture into a slot of a descriptor set (a pack's texture, a picture
// placed on the screen, a drawn sky). Its image is made now; its copy, mip
// chain and the slot itself wait for the start of the next picture's commands
// (flush_uploads), when the picture before is over, rather than the GPU
// stopping for each one. A batch that grows past UPLOAD_BATCH (a whole pack at
// once) goes out right away in one submit instead, rather than holding that
// much staging memory.
constexpr size_t UPLOAD_BATCH = 64 << 20;

void R3DRenderer::upload_slot(VkDescriptorSet set, uint32_t binding, VkSampler sampler, uint32_t slot, int w, int h,
                              const std::vector<uint8_t>& rgba, bool replace, std::unordered_map<uint32_t, Image>* held) {
    uint32_t mips = 1;
    while ((std::max(w, h) >> mips) > 0) mips++;
    Image img;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = mips;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(dev_, &ii, nullptr, &img.image) != VK_SUCCESS) return;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev_, img.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vk_->find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(dev_, &ai, nullptr, &img.memory) != VK_SUCCESS) {
        vkDestroyImage(dev_, img.image, nullptr);
        return;
    }
    vkBindImageMemory(dev_, img.image, img.memory, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = ii.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1};
    vkCreateImageView(dev_, &vi, nullptr, &img.view);
    img.w = uint32_t(w);
    img.h = uint32_t(h);

    Upload u{.img = img, .staging = {}, .mips = mips, .set = set, .binding = binding, .slot = slot, .sampler = sampler,
             .replace = replace, .held = held};
    if (!create_buffer(u.staging, rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        destroy_image(u.img);
        return;
    }
    memcpy(u.staging.mapped, rgba.data(), rgba.size());
    uploads_.push_back(u);
    upload_bytes_ += rgba.size();
    if (upload_bytes_ >= UPLOAD_BATCH) {
        vk_->run_once([&](VkCommandBuffer cmd) { record_pending_uploads(cmd); });   // (it waits for the queue)
        bind_pending_uploads(true);
    }
}

// The copies of the waiting pictures and their mip chains (each level a
// filtered blit of the previous one), ready to be sampled
void R3DRenderer::record_pending_uploads(VkCommandBuffer cmd) {
    for (Upload& u : uploads_) {
        Image& img = u.img;
        auto barrier = [&](uint32_t level, VkImageLayout from, VkImageLayout to) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            b.oldLayout = from;
            b.newLayout = to;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = img.image;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                                 nullptr, 0, nullptr, 1, &b);
        };
        barrier(0, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {img.w, img.h, 1};
        vkCmdCopyBufferToImage(cmd, u.staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        for (uint32_t l = 1; l < u.mips; l++) {
            barrier(l - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            barrier(l, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l - 1, 0, 1};
            blit.srcOffsets[1] = {int32_t(std::max(1u, img.w >> (l - 1))), int32_t(std::max(1u, img.h >> (l - 1))), 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1};
            blit.dstOffsets[1] = {int32_t(std::max(1u, img.w >> l)), int32_t(std::max(1u, img.h >> l)), 1};
            vkCmdBlitImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, img.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            barrier(l - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        barrier(u.mips - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
}

// Their slots, once the commands that copy them are recorded or done. What
// they replace (and their staging) may still be in use by the picture in
// flight unless the GPU is idle: freed at the next picture
void R3DRenderer::bind_pending_uploads(bool idle) {
    for (Upload& u : uploads_) {
        VkDescriptorImageInfo info{u.sampler, u.img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        wr.dstSet = u.set;
        wr.dstBinding = u.binding;
        wr.dstArrayElement = u.slot;
        wr.descriptorCount = 1;
        wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr.pImageInfo = &info;
        vkUpdateDescriptorSets(dev_, 1, &wr, 0, nullptr);
        if (u.replace) {
            std::unordered_map<uint32_t, Image>& held = u.held ? *u.held : overlay_images_;
            auto old = held.find(u.slot);
            if (old != held.end()) spent_images_.push_back(old->second);
            held[u.slot] = u.img;
        } else {
            replacements_.push_back(u.img);
        }
        spent_staging_.push_back(u.staging);
    }
    uploads_.clear();
    upload_bytes_ = 0;
    if (idle) free_spent();
}

void R3DRenderer::free_spent() {
    for (Image& img : spent_images_) destroy_image(img);
    for (Buffer& b : spent_staging_) destroy_buffer(b);
    spent_images_.clear();
    spent_staging_.clear();
}

// At the start of a picture's commands the one before is over (one picture
// in flight): what it left spent is freed, and the waiting pictures go out
void R3DRenderer::flush_uploads(VkCommandBuffer cmd) {
    free_spent();
    if (uploads_.empty()) return;
    record_pending_uploads(cmd);
    bind_pending_uploads(false);
}

void R3DRenderer::add_replacements(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(r3d_set_, 1, replace_sampler_, src.slot, src.w, src.h, src.rgba);
}

void R3DRenderer::add_overlays(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, true);
}

void R3DRenderer::add_sky_pictures(const std::vector<RgbaImage>& images) {
    for (const RgbaImage& src : images)
        upload_slot(compose_set_, 3, overlay_sampler_, src.slot, src.w, src.h, src.rgba, true);
}

// The background layers continue beside the 4:3 area only while the 3D
// scene is widened too; a small 3D window (camera effects) keeps black sides
bool R3DRenderer::back_layer_extended() const {
    if (!scene_ || scene_->viewports.empty()) return true;
    int scene_priority = scene_->viewports.front().priority;
    for (const R3DViewport& v : scene_->viewports)
        if (v.priority == scene_priority && v.x <= 0.5f && v.w >= SCREEN_W - 0.5f) return true;
    return false;
}

// Scroll fog (spec 7.4): from the lowest priority that has any, the viewport
// with the strongest scroll fog. It is drawn only when a viewport with the
// same fog colour actually fogs something.
static const R3DViewport* scroll_fog_viewport(const std::vector<R3DViewport>& vps) {
    const R3DViewport* best = nullptr;
    for (const R3DViewport& v : vps) {   // sorted by priority
        if (best && v.priority != best->priority) break;
        if (v.scroll_fog > 0 && (!best || v.scroll_fog > best->scroll_fog)) best = &v;
    }
    if (!best) return nullptr;
    auto same = [&](const float* c) { return c[0] == best->fog_color[0] && c[1] == best->fog_color[1] && c[2] == best->fog_color[2]; };
    for (const R3DViewport& v : vps) {
        bool spot = v.fog_attenuation > 0 && (v.spot_fog_color[0] + v.spot_fog_color[1] + v.spot_fog_color[2]) > 0;
        if (same(v.fog_color) && (v.fog_density > 0 || v.fog_start > 0 || v.scroll_attenuation > 0 || spot)) return best;
    }
    return nullptr;
}

// The world viewport's camera in the latest game frame and the one before,
// once per scene given; whether it cut to another shot between them (a jump
// of the camera, a sudden turn)
void R3DRenderer::refresh_pose(const R3DViewport* w) {
    if (pose_serial_ != scene_serial_) {
        pose_serial_ = scene_serial_;
        pose_prev_ = pose_now_;
        pose_now_.valid = w != nullptr;
        if (w) {
            memcpy(pose_now_.axes, w->world_axes, sizeof(pose_now_.axes));
            memcpy(pose_now_.camera, w->camera, sizeof(pose_now_.camera));
            float sl = std::sqrt(w->sun[0] * w->sun[0] + w->sun[1] * w->sun[1] + w->sun[2] * w->sun[2]);
            for (int i = 0; i < 3; i++) pose_now_.sun[i] = sl > 0 ? w->sun[i] / sl : 0;
        }
        const WorldPose &a = pose_prev_, &b = pose_now_;
        auto dot = [](const float* p, const float* q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
        float d[3] = {b.camera[0] - a.camera[0], b.camera[1] - a.camera[1], b.camera[2] - a.camera[2]};
        pose_cut_ = !a.valid || !b.valid || dot(d, d) > 10.0f * 10.0f || dot(a.axes + 6, b.axes + 6) < 0.9f ||
                    dot(a.axes + 3, b.axes + 3) < 0.9f;
    }
}

// ... and between them, as the scenery is drawn (the interpolation); as in
// the latest frame after a cut
R3DRenderer::WorldPose R3DRenderer::world_pose(const R3DViewport* w) {
    refresh_pose(w);
    const WorldPose &a = pose_prev_, &b = pose_now_;
    auto dot = [](const float* p, const float* q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
    if (pose_cut_ || interp_ >= 1.0f) return b;
    WorldPose p = b;
    float t = interp_;
    for (int i = 0; i < 9; i++) p.axes[i] = a.axes[i] + (b.axes[i] - a.axes[i]) * t;
    for (int i = 0; i < 3; i++) p.camera[i] = a.camera[i] + (b.camera[i] - a.camera[i]) * t;
    for (int i = 0; i < 3; i++) p.sun[i] = a.sun[i] + (b.sun[i] - a.sun[i]) * t;
    for (float* v : {p.axes, p.axes + 3, p.axes + 6, p.sun}) {   // back to unit length
        float l = std::sqrt(dot(v, v));
        if (l > 0)
            for (int i = 0; i < 3; i++) v[i] /= l;
    }
    return p;
}

// The sun drawn in the drawn skies and its light shafts (view space, unit
// length). A game's sky is a picture that it scrolls as the camera turns,
// though not always as far as the 3D world turns (The Lost World: looking up
// at the brachiosaurs the clouds swing from side to side while the game's
// light, high above, hardly moves). So the sun starts where the game's light
// comes from and then goes with the clouds, by the scroll of the row it is on
// (sky_motion.h); back to the game's light after a cut, where there is no
// drawn sky, or once it has gone well outside the picture
void R3DRenderer::step_sky_sun(const WorldPose& pose, const float view[4], float view_w, float out[3]) {
    const float* L = pose.sun;
    const bool seen = view[0] != 0 && view[1] != 0 && view_w > 0;
    const bool in_front = L[2] < -0.05f && seen;
    float light_uv[2] = {};
    if (in_front) {
        light_uv[0] = (view[0] * L[0] / -L[2] - view[2]) * 0.5f + 0.5f;
        light_uv[1] = (view[1] * L[1] / -L[2] - view[3]) * 0.5f + 0.5f;
    }
    if (pose_cut_) sky_sun_carried_ = false;
    if (sky_sun_serial_ != sky_motion_serial_) {   // once per frame of the skies
        sky_sun_serial_ = sky_motion_serial_;
        sky_sun_rate_[0] = sky_sun_rate_[1] = 0;
        if (sky_sun_carried_ && seen) {
            const int row = std::clamp(int(sky_sun_uv_[1] * SCREEN_H), 0, SCREEN_H - 1);
            const SkyMotion::Row mx = sky_motion_.row(row, 0), my = sky_motion_.row(row, 1);
            if (mx.known) {   // the picture moves left as its scroll goes up
                sky_sun_uv_[0] -= mx.move / view_w;
                sky_sun_uv_[1] -= my.move / float(SCREEN_H);
                sky_sun_rate_[0] = -mx.velocity / view_w;
                sky_sun_rate_[1] = -my.velocity / float(SCREEN_H);
            }
            float outside = std::max({-sky_sun_uv_[0], sky_sun_uv_[0] - 1.0f, -sky_sun_uv_[1], sky_sun_uv_[1] - 1.0f});
            sky_sun_carried_ = mx.known && outside < 0.5f;
        } else {
            sky_sun_carried_ = false;
        }
        if (!sky_sun_carried_ && in_front) {
            sky_sun_carried_ = true;
            sky_sun_uv_[0] = light_uv[0];
            sky_sun_uv_[1] = light_uv[1];
        }
    }
    if (!sky_sun_carried_ || !seen) {
        memcpy(out, L, sizeof(float) * 3);
        return;
    }
    // Between frames moved on like the sky (set_back_shift)
    const float x = (sky_sun_uv_[0] + sky_sun_rate_[0] * back_shift_) * 2.0f - 1.0f;
    const float y = (sky_sun_uv_[1] + sky_sun_rate_[1] * back_shift_) * 2.0f - 1.0f;
    float d[3] = {(x + view[2]) / view[0], (y + view[3]) / view[1], -1.0f};
    float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    for (int i = 0; i < 3; i++) out[i] = d[i] / l;
}

static float lightning_hash(uint32_t k) {
    k ^= k >> 16;
    k *= 0x7FEB352Du;
    k ^= k >> 15;
    k *= 0x846CA68Bu;
    k ^= k >> 16;
    return float(k & 0xFFFFFF) / float(0x1000000);
}

// The lightning at a game time in seconds: every 4 seconds a strike happens
// (three times out of four) at a random moment, so they come every 5 or 6
// seconds on average, irregularly. A strike flickers three times and dies away; its
// channel shows while it flickers.
struct LightningStrike {
    float flash = 0;   // brightness of the light (0 most of the time)
    float bolt = 0;    // brightness of the visible channel
    int id = -1;       // which strike (seeds its shape and place)
};

static LightningStrike lightning_strike(float time) {
    const float SLOT = 4.0f;
    LightningStrike s;
    int slot = int(std::floor(time / SLOT));
    for (int k = slot - 1; k <= slot; k++) {
        if (k < 0 || lightning_hash(uint32_t(k) * 2u) > 0.75f) continue;
        float t = time - (float(k) + 0.75f * lightning_hash(uint32_t(k) * 2u + 1u)) * SLOT;
        if (t < 0 || t > 2.5f) continue;
        auto pulse = [&](float at, float width, float height) {
            float x = (t - at) / width;
            return height * std::exp(-x * x);
        };
        float f = pulse(0.0f, 0.04f, 0.7f) + pulse(0.16f, 0.05f, 0.4f) + pulse(0.30f, 0.06f, 0.65f);
        float bolt = t < 0.6f ? std::max(std::min(f / 0.4f, 1.0f), 0.35f * (1.0f - t / 0.6f)) : 0.0f;
        if (t > 0.30f) f += 0.25f * std::exp(-(t - 0.30f) / 0.4f);
        if (f > s.flash) s.flash = f, s.bolt = bolt, s.id = k;
    }
    return s;
}

// The channel of a strike, in directions around the camera: azimuth (from
// the strike's own, radians) and elevation at both ends of each segment. A
// main channel zigzags from the clouds down to the horizon, with a few
// shorter branches off it. Returns the number of main segments.
static int lightning_channel(int id, float* seg, int& count) {
    uint32_t seed = uint32_t(id) * 7919u + 17u;
    auto rnd = [&]() { return lightning_hash(seed++); };
    const int MAIN = 12;
    float az = 0, top = 0.55f + 0.25f * rnd();
    float points[MAIN + 1][2];
    for (int i = 0; i <= MAIN; i++) {   // even steps down, each a little longer or shorter
        float jitter = i > 0 && i < MAIN ? (rnd() - 0.5f) * 0.6f : 0.0f;
        points[i][0] = az;
        points[i][1] = top * (1.0f - (float(i) + jitter) / float(MAIN));
        az += (rnd() - 0.5f) * 0.07f;
    }
    count = 0;
    for (int i = 0; i < MAIN; i++, count++) {
        float* s = seg + count * 4;
        s[0] = points[i][0], s[1] = points[i][1], s[2] = points[i + 1][0], s[3] = points[i + 1][1];
    }
    for (int b = 0; b < 3 && count + 4 <= R3DRenderer::BOLT_SEGMENTS; b++) {
        int from = 1 + int(rnd() * 5.0f);
        float bx = points[from][0], by = points[from][1];
        float side = rnd() < 0.5f ? -1.0f : 1.0f;
        for (int i = 0; i < 4; i++, count++) {
            float nx = bx + side * (0.03f * rnd() - 0.004f), ny = by - (0.015f + 0.035f * rnd());
            float* s = seg + count * 4;
            s[0] = bx, s[1] = by, s[2] = nx, s[3] = ny;
            bx = nx, by = std::max(ny, 0.0f);
        }
    }
    return MAIN;
}

// The weather (r3d_weather.h), once per game frame: the shown one moves
// towards the one asked for over a few seconds, and it shows only outdoors
// in daylight, with a backdrop behind the world (not in the caves, the
// corridors or the night, where the backdrop is black). A roof over the
// camera (r3d_shelter.h: the buildings, whose backdrop may still be the sky)
// stops the rain alone
void R3DRenderer::step_weather(const R3DScene& scene) {
    // With rain, lightning and the weather all off (as for a game that never
    // asks for them) nothing is looked for: the game's light stays as it is
    if (!lightning_ && rain_.level() == 0 && weather_target_.neutral() && weather_.neutral(0.002f)) {
        weather_ = weather_target_;
        shelter_.clear();
        outdoor_ = 0;
        rain_.set_sheltered(false);
        rain_.set_forced(0);
        return;
    }
    const R3DViewport* w = nullptr;
    for (const R3DViewport& v : scene.viewports)
        if (v.world) w = &v;
    if (w) {
        size_t first = std::min<size_t>(w->opaque_first, scene.vertices.size());
        size_t count = std::min<size_t>(w->opaque_count, scene.vertices.size() - first);
        shelter_.step(scene.vertices.data() + first, count, w->world_axes);
    } else {
        shelter_.clear();
    }
    static const bool debug = nico::env("NICO_SHELTER_LOG") != nullptr;   // debugging aid
    if (debug && w)
        printf("[shelter] %d/%d rays covered%s\n", shelter_.last_hits(), R3DShelter::RAYS,
               shelter_.sheltered() ? ", sheltered" : "");
    bool sheltered = shelter_.sheltered();
    // Under a roof only the rain stops (and the world it wets): the storm's
    // light, its grey sky, its fog and its lightning stay, seen through a door
    // or a window as outside (they went too, and a shed's door showed a
    // sunny day)
    float outdoor = w && !back_black_ && w->sun_intensity > 0.15f ? 1.0f : 0.0f;
    outdoor_ += 0.02f * (outdoor - outdoor_);
    rain_.set_sheltered(sheltered);
    const float k = 0.01f;   // about four seconds to change
    R3DWeather& a = weather_;
    const R3DWeather& b = weather_target_;
    auto ease = [&](float& x, float to) { x += k * (to - x); };
    ease(a.sun, b.sun);
    ease(a.ambient, b.ambient);
    ease(a.overcast, b.overcast);
    ease(a.fog, b.fog);
    ease(a.rain, b.rain);
    ease(a.storm, b.storm);
    for (int i = 0; i < 3; i++) ease(a.sky[i], b.sky[i]), ease(a.fog_color[i], b.fog_color[i]);
    rain_.set_forced(sheltered ? 0.0f : a.rain * outdoor_);
}

void R3DRenderer::weather_light(const R3DViewport& v, float& sun, float& ambient, float& fog_density,
                                float fog_color[4]) const {
    sun = v.sun_intensity;
    ambient = v.ambient;
    fog_density = v.fog_density;
    for (int i = 0; i < 3; i++) fog_color[i] = v.fog_color[i];
    fog_color[3] = v.fog_ambient;
    if (!v.world || outdoor_ <= 0.001f) return;
    const R3DWeather& wx = weather_;
    sun *= 1.0f + (wx.sun - 1.0f) * outdoor_;
    ambient *= 1.0f + (wx.ambient - 1.0f) * outdoor_;
    // The weather's fog where it is thicker than the game's, taking its colour
    // as it does (the game's fog colour times its own ambient)
    float fog = wx.fog * outdoor_;
    if (fog > fog_density) {
        float t = fog_density > 0 ? 1.0f - fog_density / fog : 1.0f;
        for (int i = 0; i < 3; i++) fog_color[i] = v.fog_color[i] * v.fog_ambient * (1 - t) + wx.fog_color[i] * t;
        fog_color[3] = 1;
        fog_density = fog;
    }
}

// Atmosphere parameters for this frame (atmosphere.glsl)
void R3DRenderer::update_atmosphere(const ScreenLayout& lay, uint32_t target_w, uint32_t target_h) {
    AtmosphereUniform u{};
    rt_frame_ = rt_ao_ = rt_gi_ = false;
    sun_light_ = 0;
    u.backdrop[0] = 1.0f / float(target_w);
    u.backdrop[1] = 1.0f / float(target_h);
    // The original scroll fog, laid over the 2D layers behind the 3D image
    const R3DViewport* sf = scene_ && !scene_->viewports.empty() ? scroll_fog_viewport(scene_->viewports) : nullptr;
    if (sf) {
        for (int i = 0; i < 3; i++) u.scroll_fog[i] = sf->fog_color[i] * sf->fog_ambient;
        u.scroll_fog[3] = sf->scroll_fog;
        // Its rectangle in the 3D image, widened like the viewport when it fills the screen
        bool full = sf->x <= 0.5f && sf->w >= SCREEN_W - 0.5f;
        float x0 = full ? 0.0f : sf->x + lay.game_x0, w = full ? lay.view_w : sf->w;
        u.scroll_rect[0] = x0 / lay.view_w;
        u.scroll_rect[1] = sf->y / SCREEN_H;
        u.scroll_rect[2] = (x0 + w) / lay.view_w;
        u.scroll_rect[3] = (sf->y + sf->h) / SCREEN_H;
    }
    const R3DViewport* w = nullptr;
    if (scene_)   // the sun direction is also used by the sky's sun
        for (const R3DViewport& v : scene_->viewports)
            if (v.world) w = &v;
    WorldPose pose = world_pose(w);
    if (w) {
        // Game time (about 57.5 frames per second), so a replay drifts the same way
        float time = (float(scene_->frame % 100000) + interp_) / 57.5f;
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < 3; i++) u.axes[k * 4 + i] = pose.axes[k * 3 + i];
        u.camera[0] = pose.camera[0];
        u.camera[1] = pose.camera[1];
        u.camera[2] = pose.camera[2];
        u.camera[3] = time;
        // The game's light and fog with the weather's
        float w_sun, w_ambient, w_fog, w_fog_color[4];
        weather_light(*w, w_sun, w_ambient, w_fog, w_fog_color);
        const float overcast = weather_.overcast * outdoor_;
        u.weather[0] = overcast;
        for (int i = 0; i < 3; i++) u.weather[1 + i] = weather_.sky[i];
        for (int i = 0; i < 3; i++) u.sun[i] = pose.sun[i];
        u.sun[3] = w_sun;
        static const char* force_sun = nico::env("NICO_FOG_SUN");   // debugging aid: "x,y,z" in view space
        if (force_sun) {
            float f[3] = {0, 0, -1};
            sscanf(force_sun, "%f,%f,%f", &f[0], &f[1], &f[2]);
            float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
            for (int i = 0; i < 3; i++) u.sun[i] = f[i] / fl;
            u.sun[3] = 1;
        }
        // Projection as used for the world viewport (widened when it fills the screen)
        bool full = w->x <= 0.5f && w->w >= SCREEN_W - 0.5f;
        float widen = full ? lay.view_w / SCREEN_W : 1.0f;
        u.view[0] = w->proj[0] / widen;
        u.view[1] = w->proj[5];
        u.view[2] = w->proj[8] / widen;
        u.view[3] = w->proj[9];
        // The sun of the drawn skies, and where its light shafts stream from
        step_sky_sun(pose, u.view, lay.view_w, u.sky_sun);
        if (force_sun) memcpy(u.sky_sun, u.sun, sizeof(float) * 3);
        const float* S = u.sky_sun;
        if (S[2] < -0.05f && u.sun[3] > 0 && u.view[0] != 0 && u.view[1] != 0) {
            sun_uv_[0] = (u.view[0] * S[0] / -S[2] - u.view[2]) * 0.5f + 0.5f;
            sun_uv_[1] = (u.view[1] * S[1] / -S[2] - u.view[3]) * 0.5f + 0.5f;
            // Fades out as it goes far outside the picture
            float out = std::max({-sun_uv_[0], sun_uv_[0] - 1.0f, -sun_uv_[1], sun_uv_[1] - 1.0f, 0.0f});
            sun_light_ = u.sun[3] * std::clamp(1.0f - out / 0.6f, 0.0f, 1.0f);
        }

        // Distance haze. Horizon colour: a pale haze, tinted by the back
        // layer just above the horizon (where a level view direction meets
        // the screen), which is the sky or the painted far landscape
        float haze[3] = {0.60f, 0.66f, 0.64f};
        float target[3] = {haze[0], haze[1], haze[2]};
        const float* up = pose.axes + 3;
        if (std::fabs(up[1]) > 0.2f && u.view[0] != 0 && u.view[1] != 0) {
            float ndc_y = (up[2] - up[0] * u.view[2] / u.view[0]) * u.view[1] / up[1] - u.view[3];
            int row = int((ndc_y * 0.5f + 0.5f) * SCREEN_H);
            float sum[3] = {0, 0, 0}, n = 0;
            for (int y = std::max(row - 48, 0); y < std::min(row - 4, SCREEN_H); y++) {
                for (int i = 0; i < 3; i++) sum[i] += back_rows_[y * 4 + i];
                n += back_rows_[y * 4 + 3];
            }
            if (n > 500)
                for (int i = 0; i < 3; i++) {
                    float sky = sum[i] / n;
                    sky += (u.scroll_fog[i] - sky) * u.scroll_fog[3];
                    target[i] = 0.3f * sky + 0.7f * haze[i];
                }
        }
        for (int i = 0; i < 3; i++) target[i] += (weather_.sky[i] - target[i]) * overcast;   // a grey sky
        for (int i = 0; i < 3; i++) haze_color_[i] += 0.05f * (target[i] - haze_color_[i]);
        for (int i = 0; i < 3; i++) u.haze[i] = haze_color_[i];
        u.haze[3] = haze_strength_;
        u.range[1] = std::max(w->scenery_far, 50.0f);
        u.range[0] = 0.1f * u.range[1];   // the tint starts past the near scenery
        u.range[2] = 0.6f;          // desaturation
        u.range[3] = back_layer_extended() ? 1.0f : 0.0f;   // (haze_appears: where the 2D layer behind is)
        u.backdrop[2] = lay.game_x0 / lay.view_w;
        u.backdrop[3] = SCREEN_W / lay.view_w;

        // World up and the camera's height above the ground: what may cast
        // sun shadows (the shadow map, the traced ones)
        for (int i = 0; i < 3; i++) shadow_up_[i] = pose.axes[3 + i];
        shadow_height_ = pose.camera[1] - w->ground;
        if (w->space) {   // no ground: every thing casts shadows, and space has no haze
            shadow_height_ = -1e9f;
            u.haze[3] = 0;
            u.space[1] = 600.0f;   // (a ship shadows what is near it, not a planet far behind)
            u.space[2] = space_look_ ? 1.0f : 0.0f;
        }
        // Ray tracing: the ambient occlusion through the world (all of it)
        if (ray_tracing_ >= 2 && rt_.ready() && ao_strength_ > 0) {
            rt_frame_ = rt_ao_ = true;
            rt_world_ = w;
        }
        // ... and the global illumination: the sun's light bounced off it
        // (where there is a sun)
        if (gi_ && ray_tracing_ >= 1 && rt_.ready() && u.sun[3] > 0) {
            rt_frame_ = rt_gi_ = true;
            rt_world_ = w;
        }
        // Sun shadows: an orthographic view from the sun covering what the
        // camera sees up to the shadows' reach (set_shadow_look), plus whatever stands between it and the sun
        // (not indoors: a small world under a roof has no sun. How small is
        // the game's, set_shadow_look: 0, none is)
        bool indoors = w->scenery_far > 0 && w->scenery_far < shadow_indoors_ && !w->space;
        shadow_frame_ = shadow_strength_ > 0 && u.sun[3] > 0 && u.view[0] != 0 && u.view[1] != 0 && !indoors;
        if (shadow_frame_) {
            const float* L = u.sun;   // towards the sun (view space)
            float sun_up[3] = {0, 1, 0};   // any axis not parallel to the sun
            if (std::fabs(L[1]) > 0.95f) sun_up[0] = 1, sun_up[1] = 0;
            auto cross = [](const float* a, const float* b, float* o) {
                o[0] = a[1] * b[2] - a[2] * b[1];
                o[1] = a[2] * b[0] - a[0] * b[2];
                o[2] = a[0] * b[1] - a[1] * b[0];
            };
            float X[3], Y[3];
            cross(sun_up, L, X);
            float xl = std::sqrt(X[0] * X[0] + X[1] * X[1] + X[2] * X[2]);
            for (float& v : X) v /= xl;
            cross(L, X, Y);
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            for (float z : {1.0f, shadow_range_})
                for (float nx : {-1.0f, 1.0f})
                    for (float ny : {-1.0f, 1.0f}) {
                        float p[3] = {z * (nx + u.view[2]) / u.view[0], z * (ny + u.view[3]) / u.view[1], -z};
                        float l[3] = {p[0] * X[0] + p[1] * X[1] + p[2] * X[2], p[0] * Y[0] + p[1] * Y[1] + p[2] * Y[2],
                                      p[0] * L[0] + p[1] * L[1] + p[2] * L[2]};
                        for (int i = 0; i < 3; i++) lo[i] = std::min(lo[i], l[i]), hi[i] = std::max(hi[i], l[i]);
                    }
            // Square, on whole texels, so the shadows do not crawl as the camera turns
            float size = std::max(hi[0] - lo[0], hi[1] - lo[1]);
            float texel = size / float(SHADOW_SIZE);
            float cx = std::floor((lo[0] + hi[0]) * 0.5f / texel) * texel, cy = std::floor((lo[1] + hi[1]) * 0.5f / texel) * texel;
            float zmin = lo[2], zmax = hi[2] + 400.0f, zr = zmax - zmin;
            float* m = shadow_matrix_;   // column-major
            for (int i = 0; i < 3; i++) {
                m[i * 4 + 0] = X[i] * 2.0f / size;
                m[i * 4 + 1] = Y[i] * 2.0f / size;
                m[i * 4 + 2] = L[i] / zr;
                m[i * 4 + 3] = 0;
            }
            m[12] = -cx * 2.0f / size;
            m[13] = -cy * 2.0f / size;
            m[14] = -zmin / zr;
            m[15] = 1;
            memcpy(u.shadow_matrix, m, sizeof(u.shadow_matrix));
            // (How much of the sun's light is cut is the game's, set_shadow_look. All of it
            // unless it says so; 0.75 at first: beside the arcade, whose shadow under the car
            // is black, the sun's shadows were faint, more so with the light the global
            // illumination puts back into them. NICO_SHADOW_DEPTH: debugging aid)
            static const float depth_tried = nico::env("NICO_SHADOW_DEPTH") ? float(atof(nico::env("NICO_SHADOW_DEPTH"))) : -1.0f;
            const float depth = depth_tried >= 0 ? depth_tried : shadow_depth_;
            // (fainter under the weather's clouds)
            u.shadow[0] = std::min(shadow_strength_, 1.0f) * depth * (1.0f + (std::min(weather_.sun, 1.0f) - 1.0f) * outdoor_);
            u.shadow[1] = 1.0f / float(SHADOW_SIZE);
            u.shadow[2] = 2.5f * texel;   // normal offset
            u.shadow[3] = 1.5f * texel / zr;   // depth bias
            u.space[0] = w->space ? 600.0f / zr : 0.0f;   // in space, ships shadow only what is close to them
            // Ray tracing: the same shadows traced through the world instead (no map drawn)
            if (ray_tracing_ >= 1 && rt_.ready()) {
                rt_frame_ = true;
                rt_world_ = w;
                static const bool split = nico::env("NICO_RT_SPLIT");   // debugging aid: traced left, shadow map right
                shadow_frame_ = split;
                u.rt[0] = split ? 2.0f : 1.0f;
                // A little more than the real sun's 0.27 degrees: softer edges. Only
                // the penumbra traces them all (r3d.frag traced_shadow): 4 left its
                // edges grainy, 16 grade them smoothly; the game's count (set_ray_counts)
                u.rt[1] = 0.016f;
                static const bool probe_alone = nico::env("NICO_SHADOW_FOUR") != nullptr;   // debugging aid: every pixel its own four rim rays
                static const char* sun_env = nico::env("NICO_SHADOW_RAYS");   // debugging aid: instead of the game's count
                const float sun_rays = float(sun_env ? std::clamp(atoi(sun_env), 4, 64) : sun_rays_);
                // (.5: debugging; .25: the rays inside the disc every pixel's own. Shared
                // across blocks of 2x2 pixels, they need DLAA to tell the pixels apart again)
                static const bool disc_shared = !nico::env("NICO_SHADOW_DISC_ALONE");   // debugging aid
                u.rt[2] = sun_rays + (probe_alone ? 0.5f : dlaa_.ready() && disc_shared ? 0.0f : 0.25f);
                // With DLAA the spread of the rays turns every image, and DLAA averages them
                float golden = float(jitter_index_) * 0.618034f;
                u.rt[3] = dlaa_.ready() ? golden - std::floor(golden) : 0.0f;
            }
        }
        // (2: what lies on the surface behind it, as the tyre tracks on the
        // sand, is not softened, r3d.frag)
        u.soft[0] = soft_particles_ ? 2.0f : 0.0f;
        u.soft[1] = 2.0f;
        // The dust's own motion vectors where it is dense, from 30% to 50% opacity (r3d.frag)
        u.dust_mv[0] = 1.0f;
        u.dust_mv[1] = 0.3f;
        u.dust_mv[2] = 0.5f;
        // Light in the game's fog, with the distance haze: strength, brighter
        // upwards, drifting banks
        if (w_fog > 0) {
            u.mist[0] = std::min(haze_strength_, 1.0f);
            u.mist[1] = 0.45f;
            u.mist[2] = 0.12f;
            static const char* tune = nico::env("NICO_MIST");   // debugging aid: "upwards,banks"
            if (tune) sscanf(tune, "%f,%f", &u.mist[1], &u.mist[2]);
        }
        // Lightning in a dark grey fog (The Lost World's rainy forest): the
        // fog lights up for a moment, so the trees stand out against it
        float fc[3], lo = 1, hi = 0;
        for (int i = 0; i < 3; i++) {
            fc[i] = w_fog_color[i] * w_fog_color[3];
            lo = std::min(lo, fc[i]);
            hi = std::max(hi, fc[i]);
        }
        float luma = 0.2126f * fc[0] + 0.7152f * fc[1] + 0.0722f * fc[2];
        LightningStrike strike;
        // A storm: the game's own rain (Material::Rain, the game_scene.h hook
        // rain), its dark grey fog, or the weather's storm
        bool grey_fog = w_fog > 0.003f && luma > 0.05f && luma < 0.4f && hi - lo < 0.08f;
        bool storm = weather_.storm * outdoor_ > 0.5f;
        if (lightning_ && (grey_fog || storm || rain_.game_rain() > 0.5f)) strike = lightning_strike(time);
        static const char* force_flash = nico::env("NICO_FLASH");   // debugging aid: fixed brightness, channel shown
        if (force_flash) strike.flash = float(atof(force_flash)), strike.bolt = 1, strike.id = 1;
        u.mist[3] = strike.flash;
        if (strike.id >= 0 && strike.flash > 0.005f) {
            // Where it strikes: picked when it begins, a little to either side
            // of where the camera looks then, and kept for the whole strike
            if (strike.id != bolt_id_ || force_flash) {   // (NICO_FLASH: kept where the camera looks)
                if (strike.id != bolt_id_) strikes_++;   // its thunder (strikes)
                bolt_id_ = strike.id;
                const float* a = w->world_axes;
                float yaw = std::atan2(-a[8], -a[2]);   // the view direction in the world frame
                bolt_azimuth_ = yaw + (lightning_hash(uint32_t(strike.id) * 31u + 5u) - 0.5f) * 1.6f;
                if (force_flash) bolt_azimuth_ = yaw;   // in the middle of the picture, to judge it
                bolt_main_ = lightning_channel(strike.id, bolt_seg_, bolt_count_);
            }
            // The channel only where the fog or the weather's grey sky hides the backdrop (painted foliage elsewhere)
            u.bolt[0] = grey_fog || storm || force_flash ? strike.bolt : 0.0f;
            u.bolt[1] = float(bolt_count_);
            u.bolt[2] = bolt_azimuth_;
            u.bolt[3] = float(bolt_main_);
            memcpy(u.bolt_seg, bolt_seg_, sizeof(u.bolt_seg));
            // Its light comes from the clouds above it
            float el = 0.6f;
            float d[3] = {std::cos(el) * std::cos(bolt_azimuth_), std::sin(el), std::cos(el) * std::sin(bolt_azimuth_)};
            for (int i = 0; i < 3; i++)
                u.bolt_light[i] = w->world_axes[i] * d[0] + w->world_axes[3 + i] * d[1] + w->world_axes[6 + i] * d[2];
        }
        u.rain[0] = rain_.amount();
        R3DRain::wind(time, u.wind);
    } else {
        shadow_frame_ = false;
    }
    u.soft[2] = hdr_ ? 1.0f : 0.0f;
    // HDR tone curve (compose.frag): where the roll-off of the highlights
    // starts, and the least exposure a bright scene is given: the game's
    // (set_hdr_tone). NICO_TONE=knee,min to compare instead
    static float tone[2] = {0, 0};
    static const bool tone_read = [] {
        if (const char* e = nico::env("NICO_TONE")) sscanf(e, "%f,%f", &tone[0], &tone[1]);
        return true;
    }();
    (void)tone_read;
    u.soft[3] = tone[0] > 0 ? tone[0] : hdr_knee_;
    u.sunlight[3] = tone[1] > 0 ? tone[1] : hdr_least_;
    // SUN: more contrast in clear outdoor scenes (r3d_sun_gains)
    // (not in space: its light is the films' look, set_space_look)
    if (w && !w->space)
        u.sunlight[2] = r3d_sun_gains(*w, sun_, u.sunlight[0], u.sunlight[1], weather_.fog * outdoor_, weather_.overcast * outdoor_);
    u.mirror[3] = reflections_ ? 1.0f : 0.0f;   // r3d.frag: ray traced reflections on the cars
    // r3d.frag: the rim light on the world's actors, the spotlight as a modern torch
    u.looks[0] = w && rim_ ? 0.6f : 0.0f;
    u.looks[1] = modern_torch_ ? 1.0f : 0.0f;
    u.looks[3] = self_lit_;   // r3d.frag: self-lit polygons without a fixed shade
    u.sky_sun[3] = sky_glow_;   // compose.frag, glow mode: the sky's glow away from the sun
    u.tone[0] = contrast_;
    // r3d.frag: fogged scenery glows as the fogged sky behind it does (the
    // bloom's glow mode, record_bloom). The sky glowed from a lower
    // brightness and twice as much as the scenery in front of it, so a tree
    // the fog hid, the very colour of the sky, glowed less: after the blur
    // the sky's glow spilt over its outline (a light halo) and the tree stood
    // out darker than the fog around it (a silhouette). NICO_FOG_GLOW=0: as before
    static const bool fog_glow = !(nico::env("NICO_FOG_GLOW") && atoi(nico::env("NICO_FOG_GLOW")) == 0);
    u.tone[1] = fog_glow && w && bloom_strength_ > 0 ? sky_glow_share() : 0.0f;
    // The night sky: a dim world on a black backdrop gets one. It comes and
    // goes gradually, so a frame or two of another backdrop (a fade, a flash)
    // cannot make it blink
    const bool night = w && night_sky_ && back_black_ && w->sun_intensity < 0.25f && w->ambient < 0.25f;
    night_level_ += 0.06f * ((night ? 1.0f : 0.0f) - night_level_);
    if (!night_sky_) night_level_ = 0;
    u.looks[2] = night_level_;
    // The renderer's own space in place of the game's star field (set_space_backdrop),
    // turning with it (eased between the game's frames), and the look of the
    // films where the world is in space (set_space_look)
    const R3DViewport* sv = nullptr;
    if (scene_ && space_backdrop_)
        for (const R3DViewport& v : scene_->viewports)
            if (v.stars) sv = &v;
    if (sv) {
        if (star_serial_ != scene_serial_) {
            star_serial_ = scene_serial_;
            memcpy(star_prev_, star_valid_ ? star_now_ : scene_->star_axes, sizeof(star_prev_));
            memcpy(star_now_, scene_->star_axes, sizeof(star_now_));
            star_valid_ = true;
        }
        const float t = std::clamp(interp_, 0.0f, 1.0f);
        for (int k = 0; k < 3; k++) {
            float a[3], l = 0;
            for (int i = 0; i < 3; i++) {
                a[i] = star_prev_[k * 3 + i] + (star_now_[k * 3 + i] - star_prev_[k * 3 + i]) * t;
                l += a[i] * a[i];
            }
            l = l > 0 ? 1.0f / std::sqrt(l) : 0.0f;
            for (int i = 0; i < 3; i++) u.stars[k * 4 + i] = a[i] * l;
        }
        u.stars[3] = 1.0f;
        const bool full = sv->x <= 0.5f && sv->w >= SCREEN_W - 0.5f;
        const float widen = full ? lay.view_w / SCREEN_W : 1.0f;
        u.stars_view[0] = sv->proj[0] / widen;
        u.stars_view[1] = sv->proj[5];
        u.stars_view[2] = sv->proj[8] / widen;
        u.stars_view[3] = sv->proj[9];
        const float x0 = full ? 0.0f : sv->x + lay.game_x0, sw = full ? lay.view_w : sv->w;
        u.stars_rect[0] = x0 / lay.view_w;
        u.stars_rect[1] = sv->y / SCREEN_H;
        u.stars_rect[2] = (x0 + sw) / lay.view_w;
        u.stars_rect[3] = (sv->y + sv->h) / SCREEN_H;
        u.space_look[2] = 1.0f;
    } else {
        star_valid_ = false;
    }
    if (space_look_ && w && w->space) u.space_look[0] = u.space_look[1] = 1.0f;
    // The world viewport's spotlight (spec 7.1), applied to the game world:
    // this frame's, or the lamps of the players taking turns with it
    // (set_lamp_turns), the second in spot2
    LampTurns::Lamp lamps[2];
    int lamp_count = 0;
    if (w && w->spot_radius[0] > 0 && w->spot_radius[1] > 0) {
        for (int i = 0; i < 2; i++)
            lamps[0].centre[i] = w->spot_center[i], lamps[0].radius[i] = w->spot_radius[i];
        lamp_count = 1;
    }
    if (w && lamp_turns_on_) {
        const bool lit = lamp_count > 0 && w->spot_color[0] + w->spot_color[1] + w->spot_color[2] > 0;
        lamp_turns_.feed(scene_->frame, lit, w->spot_center, w->spot_radius);
        lamp_count = lit || lamp_count == 0 ? lamp_turns_.lamps(lamps) : lamp_count;
    }
    if (lamp_count > 1) {
        u.spot2[0] = lamps[1].centre[0];
        u.spot2[1] = lamps[1].centre[1];
        u.spot2[2] = 1.0f / lamps[1].radius[0];
        u.spot2[3] = 1.0f / lamps[1].radius[1];
    }
    if (lamp_count > 0) {
        u.spot[0] = lamps[0].centre[0];
        u.spot[1] = lamps[0].centre[1];
        u.spot[2] = 1.0f / lamps[0].radius[0];
        u.spot[3] = 1.0f / lamps[0].radius[1];
        for (int i = 0; i < 3; i++) {
            u.spot_color[i] = w->spot_color[i];
            u.spot_fog[i] = w->spot_fog_color[i] * w->fog_attenuation * w->fog_color[i];
        }
        u.spot_color[3] = w->spot_start;
        u.spot_fog[3] = w->spot_extent;
    }
    // The renderer's own rules for marked surfaces, and the dark ahead: eased
    // in and out (a few frames without it, as the game builds the next
    // stretch, cannot make it blink), its distance eased towards the frame's
    u.surfaces[0] = night_lights_ ? 1.0f : 0.0f;
    if (scene_ && hud_to_corners()) {
        const int n = std::min<int>(int(scene_->hud_bands.size()), R3DScene::MAX_HUD_BANDS);
        for (int i = 0; i < n; i++) {
            const R3DScene::HudBand& b = scene_->hud_bands[size_t(i)];
            float* o = u.hud_band + i * 4;
            o[0] = b.y0, o[1] = b.y1, o[2] = b.left, o[3] = b.right;
            u.hud_band_down[i] = b.down;
        }
        u.hud_info[0] = float(n);
    }
    u.open_sky[1] = fill_gaps_ ? 1.0f : 0.0f;
    // Surface relief: detail only where it can be seen (it costs two more texture reads)
    u.relief[0] = relief_;
    u.relief[1] = relief_reach_;
    // The fixed things' own shadows and occlusion: with the traced sun
    // shadows, and with the traced occlusion as strong as the world's
    const bool fixed_casters = rt_frame_ && scene_ && scene_->casters && !scene_->casters->empty();
    u.fixed_things[0] = fixed_casters && u.rt[0] > 0 ? 1.0f : 0.0f;
    u.fixed_things[1] = fixed_casters && rt_ao_ ? std::min(ao_strength_, 1.0f) * 0.85f : 0.0f;
    if (w && scene_ && scene_->open_sky) {   // only inside the world's viewport (a letterboxed one too)
        u.open_sky[0] = 1.0f;
        const bool full = w->x <= 0.5f && w->w >= SCREEN_W - 0.5f;
        const float x0 = full ? 0.0f : w->x + lay.game_x0, ww = full ? lay.view_w : w->w;
        u.open_sky_rect[0] = x0 / lay.view_w;
        u.open_sky_rect[1] = w->y / SCREEN_H;
        u.open_sky_rect[2] = (x0 + ww) / lay.view_w;
        u.open_sky_rect[3] = (w->y + w->h) / SCREEN_H;
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < 3; i++) u.open_sky_colour[k * 4 + i] = scene_->open_sky_colours[k * 3 + i];
    }
    u.glow_info[1] = glossy_black_ ? 1.0f : 0.0f;
    u.glow_info[2] = sand_ ? 1.0f : 0.0f;
    {   // the lights of what glows (R3DScene::glows)
        const int n = glow_light_ && scene_ ? std::min<int>(int(scene_->glows.size()), R3DScene::MAX_GLOWS) : 0;
        for (int i = 0; i < n; i++) {
            const R3DScene::Glow& g = scene_->glows[size_t(i)];
            float* o = u.glow + i * 12;
            o[0] = g.a[0], o[1] = g.a[1], o[2] = g.a[2], o[3] = g.radius;
            o[4] = g.b[0], o[5] = g.b[1], o[6] = g.b[2], o[7] = g.strength;
            o[8] = g.color[0], o[9] = g.color[1], o[10] = g.color[2], o[11] = 0;
        }
        u.glow_info[0] = float(n);
    }
    {
        const float ahead = dark_ahead_ && w && scene_ ? scene_->dark_far : 0.0f;   // (not `far`: a word of windows.h)
        dark_amount_ += std::clamp((ahead > 0 ? 1.0f : 0.0f) - dark_amount_, -0.03f, 0.03f);
        if (ahead > 0) dark_far_ = dark_far_ > 0 ? dark_far_ + 0.1f * (ahead - dark_far_) : ahead;
        if (dark_amount_ <= 0) dark_far_ = 0;
        u.surfaces[1] = dark_amount_ > 0 ? dark_far_ : 0.0f;
        u.surfaces[2] = dark_amount_;
    }
    // Fill light on the player's car where the traced bounce is not there
    // (r3d.frag; NICO_CAR_FILL=without,with to compare, 0 = none)
    // (0.3 matched the arcade's Lancer at the start, but on the Corolla's
    // side in the shade its whites came out brighter than the arcade's)
    static float car_fill[2] = {0.2f, 0.1f};
    static const bool fill_read = [] {
        if (const char* e = nico::env("NICO_CAR_FILL")) sscanf(e, "%f,%f", &car_fill[0], &car_fill[1]);
        return true;
    }();
    (void)fill_read;
    u.gi[0] = car_fill[0];
    u.mirror[0] = car_fill[1];
    if (rt_gi_ && gi_tune().strength > 0) {   // the player's car's and the dust's share of the global illumination (r3d.frag, r3d.vert)
        u.gi[1] = gi_tune().strength;
        u.gi[2] = 2.0f * gi_tune().rays;   // the car's rays: four
        u.gi[3] = gi_tune().reach;
    }
    // The cars' light probes: only where something tells sun from shade (the
    // traced shadows, or the shadow map)
    car_probe_cars_ = 0;
    if (w && car_probes_on_ && (shadow_frame_ || u.rt[0] > 0.0f)) car_boxes(u.car_box, u.car_probe, &u.axes[4]);
    // ... and their sun shadows pixel by pixel on top (NICO_CAR_SHADOW=0: the probes' alone)
    static const bool car_shadow = !(nico::env("NICO_CAR_SHADOW") && atoi(nico::env("NICO_CAR_SHADOW")) == 0);
    u.car_shadow[0] = w && car_shadow && car_shadows_on_ && (shadow_frame_ || u.rt[0] > 0.0f) ? 1.0f : 0.0f;
    // The car in the shade (r3d.frag): how much of the fill it keeps, of the
    // sheen on its paint (that mirrors the sky as much as the sun: without it
    // the shaded car looked matt), and the light of the open sky the sun's
    // loss leaves (a share of the sun as ambient: with the game's own ambient
    // alone, 0.26 on FOREST, a white car in the shade came out a muddy grey,
    // darker than the road beside it). NICO_CAR_SHADE="fill,sheen,sky" (0.6,0.2,0.15)
    static float shade_keep[3] = {0.6f, 0.2f, 0.15f};
    static const bool shade_read = [] {
        if (const char* e = nico::env("NICO_CAR_SHADE")) sscanf(e, "%f,%f,%f", &shade_keep[0], &shade_keep[1], &shade_keep[2]);
        return true;
    }();
    (void)shade_read;
    u.car_shadow[1] = std::clamp(shade_keep[0], 0.0f, 1.0f);
    u.car_shadow[2] = std::clamp(shade_keep[1], 0.0f, 1.0f);
    u.car_shadow[3] = std::clamp(shade_keep[2], 0.0f, 1.0f);
    memcpy(atmosphere_uniform_.mapped, &u, sizeof(u));
}

// What every pass of a frame needs
struct R3DRenderer::Frame {
    VkCommandBuffer cmd;
    VkExtent2D extent;       // the window
    ScreenLayout lay;        // placement of the game screen in it
    uint32_t out_w, out_h;   // internal 3D resolution: what is drawn this image
    uint32_t full_w, full_h; // ... and the targets' size: the same, or larger with dynamic resolution
                             // (the image in their top left corner)
    uint32_t up_w, up_h;     // what DLSS makes of it (the same as full, but with DLSS upscaling)
    size_t vcount;           // vertices of the scene
    float before;            // motion vectors: how far back the previously displayed image was
    float jitter_x, jitter_y, alpha_seed;   // DLAA: sub-pixel shift and alpha-test noise seed
};

// Texture RAM rows, 2D layers and the scene's vertices changed since the last frame
void R3DRenderer::record_uploads(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const size_t vcount = f.vcount;
    // Uploads
    if (tex_y0_ < tex_y1_) {
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.bufferOffset = VkDeviceSize(tex_y0_) * 2048 * 2;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageOffset = {0, tex_y0_, 0};
        c.imageExtent = {2048, uint32_t(tex_y1_ - tex_y0_), 1};
        vkCmdCopyBufferToImage(cmd, texture_staging_.buffer, texture_ram_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, texture_ram_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        tex_y0_ = tex_y1_ = 0;
    }
    update_sky_motion();
    if (layers_dirty_) {
        Image* imgs[2] = {&back_, &front_};
        for (int i = 0; i < 2; i++) {
            transition(cmd, *imgs[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(i) * BACK_W * SCREEN_H * 4;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageExtent = {imgs[i]->w, SCREEN_H, 1};
            vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, imgs[i]->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            transition(cmd, *imgs[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        transition(cmd, text_cells_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy c{};
        c.bufferOffset = VkDeviceSize(BACK_W + SCREEN_W) * SCREEN_H * 4;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {text_cells_.w, text_cells_.h, 1};
        vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, text_cells_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, text_cells_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        transition(cmd, sky_coords_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        c.bufferOffset += TEXT_CELLS_BYTES;
        c.imageExtent = {sky_coords_.w, sky_coords_.h, 1};
        vkCmdCopyBufferToImage(cmd, layer_staging_.buffer, sky_coords_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        transition(cmd, sky_coords_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        layers_dirty_ = false;
    }
    const size_t nbacks = vcount && shadowmap_backs() ? scene_->backs.size() : 0;
    size_t total = vcount + nbacks + rain_vertices_.size();
    if (total * sizeof(R3DVertex) > vertices_.size) {
        vkDeviceWaitIdle(dev_);
        destroy_buffer(vertices_);
        create_buffer(vertices_, total * sizeof(R3DVertex) * 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices_in_gpu());
    }
    if (vcount) memcpy(vertices_.mapped, scene_->vertices.data(), vcount * sizeof(R3DVertex));
    if (nbacks)
        memcpy(static_cast<R3DVertex*>(vertices_.mapped) + vcount, scene_->backs.data(), nbacks * sizeof(R3DVertex));
    backs_uploaded_ = nbacks;
    // Our rain (fx_rain) after them
    R3DVertex* mapped = static_cast<R3DVertex*>(vertices_.mapped);
    if (!rain_vertices_.empty())
        memcpy(mapped + vcount + nbacks, rain_vertices_.data(), rain_vertices_.size() * sizeof(R3DVertex));
    // The game's own rain (Material::Rain) fades out as ours comes in. Its
    // colours come from the scene (the buffer is write-combined memory, slow
    // to read back)
    const float keep = 1.0f - rain_.amount();
    if (vcount && keep < 1.0f)
        for (uint32_t first : rain_.game_streaks())
            for (uint32_t k = first; k < first + 3 && k < vcount; k++) {
                uint32_t color = scene_->vertices[k].color;
                uint32_t alpha = uint32_t(float(color >> 24) * keep);
                mapped[k].color = (color & 0xFFFFFFu) | (alpha << 24);
            }
}

// Global illumination: the rays for every pixel of the half-size image (16
// times as many for each block of 4x4 put together, ao_apply.frag) and how
// far they reach: two, 30 units (the walls, the banks and the trees beside
// the road). (A HIGH level, four rays reaching 60 units, cost a lot more on
// the graphics card for little to see: dropped, GitHub issue #14.)
// NICO_GI="strength,rays,reach": debugging aid (a negative strength shows the
// bounced light alone)
R3DRenderer::GiTune R3DRenderer::gi_tune() const {
    static const char* env = nico::env("NICO_GI");
    GiTune t{1.0f, 2.0f, 30.0f};
    if (env) sscanf(env, "%f,%f,%f", &t.strength, &t.rays, &t.reach);
    return t;
}

// Its rays keep the same spread in every image. (Turned every image for DLAA
// to average, as the sun shadows' are, the cars flickered: four rays each,
// and what one of them brings back differs too much from image to image.)
// NICO_GI_TURN: debugging aid, turned all the same
float R3DRenderer::gi_turn() const {
    static const bool turning = nico::env("NICO_GI_TURN") != nullptr;
    float turn = float(jitter_index_) * 0.618034f;
    return dlaa_.ready() && turning ? turn - std::floor(turn) : 0.0f;
}

// How far the clouds of the drawn skies have drifted (sky_procedural.glsl):
// with the time since the first picture, whatever the game is at
static float clouds_drift() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() * 0.005f;
}

// The drawn skies' clouds into their panorama (sky_fields.frag): a strip of
// SKY_FIELDS_ROWS rows per picture, the whole of it when the last strip is
// from too long ago (the first time, or when no drawn sky showed for a
// while). The clouds drift about a layer pixel every three seconds, so the
// strips drawn in turn over the panorama's 32 pictures differ by far less
// than a pixel. Nothing is drawn while no drawn sky shows
void R3DRenderer::record_sky_fields(const Frame& f) {
    // (the night sky: too faint to show below that; the open sky in the place of a sky dome)
    if (!sky_drawn_ && night_level_ < 0.004f && !(scene_ && scene_->open_sky)) return;
    VkCommandBuffer cmd = f.cmd;
    const float drift = clouds_drift();
    // (a layer pixel is 1/64 of the drift's unit: sky_procedural.glsl)
    const bool all = sky_fields_drift_ < 0.0f || drift - sky_fields_drift_ > 1.0f / 64.0f;
    uint32_t y0 = all ? 0 : sky_fields_row_;
    uint32_t rows = all ? sky_fields_.h : SKY_FIELDS_ROWS;
    sky_fields_row_ = (y0 + rows) % sky_fields_.h;
    sky_fields_drift_ = drift;
    transition(cmd, sky_fields_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    a.imageView = sky_fields_.view;
    a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;   // the other strips stay
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, int32_t(y0)}, {sky_fields_.w, rows}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &a;
    vkCmdBeginRendering(cmd, &ri);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, sky_fields_pipe_);
    VkViewport whole{0, 0, float(sky_fields_.w), float(sky_fields_.h), 0, 1};   // uv over the whole panorama
    vkCmdSetViewport(cmd, 0, 1, &whole);
    vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
    float sp[4] = {drift, 0, 0, 0};
    vkCmdPushConstants(cmd, sky_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(sp), sp);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
    transition(cmd, sky_fields_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// Ray tracing: this image's world into the acceleration structure the 3D pass
// traces the sun shadows through. Before anything binds the 3D pass's
// descriptors, which may have to point at a new cut-out buffer
void R3DRenderer::record_ray_tracing(const Frame& f) {
    if (!rt_frame_ || !rt_world_) return;
    // the high level too: the cars' reflections (r3d.frag) see the canopies and roofs
    rt_.prepare(*scene_, scene_serial_, *rt_world_, interp_, shadow_up_, shadow_height_, 35.0f, true, actors_solid_);
    // Things fixed about the camera that shade one another (R3DScene::casters:
    // a cockpit): where their casters stand in this image
    float fixed_m[12];
    for (int i = 0; i < 12; i++) fixed_m[i] = scene_->casters_was[i] + (scene_->casters_m[i] - scene_->casters_was[i]) * interp_;
    rt_.set_fixed(scene_->casters, fixed_m);
    if (rt_.generation() != rt_generation_) {
        rt_generation_ = rt_.generation();
        VkDescriptorBufferInfo cut{rt_.cutouts(), 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = r3d_set_;
        w.dstBinding = 7;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w.pBufferInfo = &cut;
        vkUpdateDescriptorSets(dev_, 1, &w, 0, nullptr);
    }
    rt_.record(f.cmd);
}

void R3DRenderer::record_shadows(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const size_t vcount = f.vcount;
    const float before = f.before;
    // Sun shadows: the opaque game world drawn from the sun, depth only
    if (shadow_frame_ && vcount) {
        transition(cmd, shadow_map_, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        VkRenderingAttachmentInfo none{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};   // no colour image
        VkRenderingAttachmentInfo sd{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        sd.imageView = shadow_map_.view;
        sd.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        sd.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        sd.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        sd.clearValue.depthStencil = {0.0f, 0};
        VkRenderingInfo sr{VK_STRUCTURE_TYPE_RENDERING_INFO};
        sr.renderArea = {{0, 0}, {SHADOW_SIZE, SHADOW_SIZE}};
        sr.layerCount = 1;
        sr.colorAttachmentCount = 1;
        sr.pColorAttachments = &none;
        sr.pDepthAttachment = &sd;
        vkCmdBeginRendering(cmd, &sr);
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vertices_.buffer, &zero);
        bind_r3d_sets(cmd, r3d_aux_shadow_set_);   // (the shadow map being drawn: a stand-in for it)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow_);
        VkViewport sv{0, 0, float(SHADOW_SIZE), float(SHADOW_SIZE), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &sv);
        VkRect2D ss{{0, 0}, {SHADOW_SIZE, SHADOW_SIZE}};
        vkCmdSetScissor(cmd, 0, 1, &ss);
        // The world. The cars drawn in viewports of their own (CAR: the player's,
        // the rivals near it) do not cast here: without ray tracing their shadow
        // is the game's own dark patch under each car, as in the arcade
        // (NICO_CAR_SHADOWMAP=1 casts them as well, to compare)
        static const bool cars = nico::env("NICO_CAR_SHADOWMAP") && atoi(nico::env("NICO_CAR_SHADOWMAP")) == 1;
        for (const R3DViewport& v : scene_->viewports) {
            if (!v.opaque_count || size_t(v.opaque_first) >= scene_->vertices.size()) continue;
            bool car = !v.world && cars && (scene_->vertices[v.opaque_first].flags & R3D_CAR);
            if (!v.world && !car) continue;
            ViewportPush pc{};
            memcpy(pc.proj, shadow_matrix_, 64);
            pc.params[3] = before;
            pc.quality[0] = 1.0f;   // opaque rules (alpha test), no MSAA coverage
            pc.quality[1] = aniso_;
            pc.quality[3] = interp_;   // sun.w = 0: no lighting, so no shadow lookup while drawing it
            // Shadow pass marker, and only casters up to this height above the ground
            for (int i = 0; i < 3; i++) pc.sun[i] = shadow_up_[i];
            pc.fog_color[0] = shadow_height_;
            pc.fog_color[1] = 35.0f;
            pc.fog_color[3] = -1.0f;
            vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(pc), &pc);
            vkCmdDraw(cmd, v.opaque_count, 1, v.opaque_first, 0);
            // (the world's back faces too: shadowmap_backs)
            if (v.world && v.back_count && size_t(v.back_first) + v.back_count <= backs_uploaded_)
                vkCmdDraw(cmd, v.back_count, 1, uint32_t(vcount + v.back_first), 0);
        }
        vkCmdEndRendering(cmd);
        transition(cmd, shadow_map_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
}

// The game world and HUD into color_ (and glow_, motion_, depth_)
// Light probes on the cars (not in the original): the cars drawn in viewports
// of their own (CAR: the player's, the rivals near it) took none of the
// world's sun shadows, and drove into the shade of the trees as bright as in
// the open. Each car's box this image, from its solid polygons as they are
// drawn (between the game frames too): along its length (the longer way
// across the world's up), across it and up, for car_probe.frag to place its
// probes on and r3d.frag to read them back. box: CAR_PROBE_CARS x 3 vec4
// (atmosphere.glsl car_box), probe: car_probe; up: the world's up (view space).
// NICO_CAR_PROBE="sun,sky": how much of each the cars take (1,0.35; 0 = off);
// NICO_CAR_PROBE_TAU=S: how long the probes take to settle (0.1 s; 0 = at once)
void R3DRenderer::car_boxes(float* box, float* probe, const float* up) {
    static float take[2] = {1.0f, 0.35f};   // the sky only partly: a rock or wall to one side hides little of it
    static const bool read = [] {
        if (const char* e = nico::env("NICO_CAR_PROBE")) {
            take[1] = 0.0f;
            sscanf(e, "%f,%f", &take[0], &take[1]);
        }
        return true;
    }();
    (void)read;
    static const float tau = nico::env("NICO_CAR_PROBE_TAU") ? float(atof(nico::env("NICO_CAR_PROBE_TAU"))) : 0.1f;
    probe[0] = 0.0f;
    if (!scene_ || (take[0] <= 0.0f && take[1] <= 0.0f)) return;
    float ul = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (ul < 1e-6f) return;
    const float U[3] = {up[0] / ul, up[1] / ul, up[2] / ul};
    auto cross = [](const float* a, const float* b, float* o) {
        o[0] = a[1] * b[2] - a[2] * b[1];
        o[1] = a[2] * b[0] - a[0] * b[2];
        o[2] = a[0] * b[1] - a[1] * b[0];
    };
    auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    auto normalise = [](float* v) {
        float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 1e-9f) v[0] /= l, v[1] /= l, v[2] /= l;
    };
    // Two directions across the world's up, to find each car's length in
    float A[3], B[3];
    const float other[3] = {std::fabs(U[0]) < 0.9f ? 1.0f : 0.0f, std::fabs(U[0]) < 0.9f ? 0.0f : 1.0f, 0.0f};
    cross(U, other, A);
    normalise(A);
    cross(U, A, B);
    // How far this image's probes move the stored ones: the same share each
    // second whatever the frame rate
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    float dt = car_probe_time_ > 0 ? float(std::clamp(now - car_probe_time_, 0.0, 0.25)) : 0.0f;
    car_probe_time_ = now;
    float ease = tau > 0.0f ? 1.0f - std::exp(-dt / tau) : 1.0f;
    for (int i = 0; i < CAR_PROBE_CARS * 12; i++) box[i] = 0.0f;
    for (int c = 0; c < CAR_PROBE_CARS; c++) box[c * 12] = box[c * 12 + 1] = box[c * 12 + 2] = 1e6f;   // (nowhere)
    int count = 0;
    bool taken[CAR_PROBE_CARS] = {};
    const std::vector<R3DVertex>& vs = scene_->vertices;
    for (const R3DViewport& v : scene_->viewports) {
        if (v.world || v.opaque_count < 3 || size_t(v.opaque_first) + v.opaque_count > vs.size()) continue;
        if (!(vs[v.opaque_first].flags & R3D_CAR)) continue;
        // Its corners as drawn this image, their middle and their spread across the world's up
        auto at = [&](const R3DVertex& x, float* p) {
            for (int k = 0; k < 3; k++) p[k] = x.prev[k] + (x.pos[k] - x.prev[k]) * interp_;
        };
        double mean[3] = {0, 0, 0};
        for (uint32_t i = v.opaque_first; i < v.opaque_first + v.opaque_count; i++) {
            float p[3];
            at(vs[i], p);
            for (int k = 0; k < 3; k++) mean[k] += p[k];
        }
        float m[3];
        for (int k = 0; k < 3; k++) m[k] = float(mean[k] / double(v.opaque_count));
        // Its place: the one it had (seen within the last two game frames), or
        // a free one. A frame names no viewport node (the game's does): a car
        // is the one whose middle was nearest, within a car's length
        int slot = -1;
        float nearest = CAR_SLOT_REACH * CAR_SLOT_REACH;
        for (int c = 0; c < CAR_PROBE_CARS; c++) {
            const CarSlot& cs = car_slots_[c];
            if (!cs.used || taken[c] || scene_->frame - cs.frame > 2) continue;
            float d[3] = {m[0] - cs.middle[0], m[1] - cs.middle[1], m[2] - cs.middle[2]};
            if (dot(d, d) < nearest) nearest = dot(d, d), slot = c;
        }
        bool fresh = slot < 0;
        for (int c = 0; c < CAR_PROBE_CARS && slot < 0; c++)
            if (!taken[c] && (!car_slots_[c].used || scene_->frame - car_slots_[c].frame > 2)) slot = c;
        if (slot < 0) continue;   // (more cars than places)
        taken[slot] = true;
        double saa = 0, sab = 0, sbb = 0;
        for (uint32_t i = v.opaque_first; i < v.opaque_first + v.opaque_count; i++) {
            float p[3];
            at(vs[i], p);
            float d[3] = {p[0] - m[0], p[1] - m[1], p[2] - m[2]};
            double a = dot(d, A), b = dot(d, B);
            saa += a * a, sab += a * b, sbb += b * b;
        }
        float angle = 0.5f * float(std::atan2(2.0 * sab, saa - sbb));
        float F[3] = {A[0] * std::cos(angle) + B[0] * std::sin(angle), A[1] * std::cos(angle) + B[1] * std::sin(angle),
                      A[2] * std::cos(angle) + B[2] * std::sin(angle)};
        normalise(F);
        CarSlot& cs = car_slots_[slot];
        if (!fresh && dot(F, cs.forward) < 0.0f) F[0] = -F[0], F[1] = -F[1], F[2] = -F[2];
        for (int k = 0; k < 3; k++) cs.middle[k] = m[k];
        cs.frame = scene_->frame;
        cs.used = true;
        for (int k = 0; k < 3; k++) cs.forward[k] = F[k];
        float S[3];
        cross(F, U, S);
        normalise(S);
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (uint32_t i = v.opaque_first; i < v.opaque_first + v.opaque_count; i++) {
            float p[3];
            at(vs[i], p);
            float d[3] = {p[0] - m[0], p[1] - m[1], p[2] - m[2]};
            float e[3] = {dot(d, F), dot(d, S), dot(d, U)};
            for (int k = 0; k < 3; k++) lo[k] = std::min(lo[k], e[k]), hi[k] = std::max(hi[k], e[k]);
        }
        float mid[3] = {0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2])};
        float* b = box + slot * 12;
        for (int k = 0; k < 3; k++) b[k] = m[k] + F[k] * mid[0] + S[k] * mid[1] + U[k] * mid[2];
        b[3] = 0.5f * (hi[0] - lo[0]);
        for (int k = 0; k < 3; k++) b[4 + k] = F[k];
        b[7] = 0.5f * (hi[1] - lo[1]);
        b[8] = 0.5f * (hi[2] - lo[2]);
        b[9] = fresh ? 1.0f : ease;   // (a car just come: its probes as they are)
        count = std::max(count, slot + 1);
    }
    car_probe_cars_ = count;
    probe[0] = float(count);
    probe[1] = std::max(take[0], 0.0f);
    probe[2] = std::max(take[1], 0.0f);
    float turn = float(car_probe_images_++) * 0.618034f;
    probe[3] = turn - std::floor(turn);
}

// The cars' light probes, taken after the shadow map (car_probe.frag): one
// texel for each slice of each car, blended over what was stored there
void R3DRenderer::record_car_probes(const Frame& f) {
    if (!car_probe_cars_ || !car_probe_pass_) return;
    VkCommandBuffer cmd = f.cmd;
    transition(cmd, car_probe_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo at{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    at.imageView = car_probe_.view;
    at.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {car_probe_.w, car_probe_.h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &at;
    vkCmdBeginRendering(cmd, &ri);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, car_probe_pass_);
    bind_r3d_sets(cmd, r3d_aux_probe_set_);
    VkViewport pv{0, 0, float(car_probe_.w), float(car_probe_.h), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &pv);
    VkRect2D pr{{0, 0}, {car_probe_.w, car_probe_.h}};
    vkCmdSetScissor(cmd, 0, 1, &pr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
    transition(cmd, car_probe_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void R3DRenderer::record_world(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const ScreenLayout& lay = f.lay;
    const uint32_t out_w = f.out_w, out_h = f.out_h;
    const size_t vcount = f.vcount;
    const float before = f.before, jitter_x = f.jitter_x, jitter_y = f.jitter_y, alpha_seed = f.alpha_seed;
    const bool corners = hud_to_corners();
    // 3D pass
    bool msaa = samples_ != VK_SAMPLE_COUNT_1_BIT;
    color_.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // contents are cleared every frame
    color_ms_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    motion_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    transition(cmd, color_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (msaa) transition(cmd, color_ms_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (motion_pass_) transition(cmd, motion_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    glow_.layout = glow_ms_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    transition(cmd, glow_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (msaa) transition(cmd, glow_ms_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(cmd, depth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    VkRenderingAttachmentInfo cas[3] = {{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO},
                                        {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO},
                                        {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}};
    VkRenderingAttachmentInfo& ca = cas[0];
    cas[1].imageView = motion_pass_ ? motion_.view : VK_NULL_HANDLE;
    cas[1].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    cas[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    cas[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ca.imageView = msaa ? color_ms_.view : color_.view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    // The ambient occlusion splits the 3D pass in two: the first part must keep everything
    bool ao_on = (ao_strength_ > 0 || rt_gi_) && scene_ &&
                 std::any_of(scene_->viewports.begin(), scene_->viewports.end(), [](const R3DViewport& v) { return v.world; });
    // Soft particles need the world's depth too, so they split it as well
    bool split = ao_on || (soft_particles_ && scene_ &&
                           std::any_of(scene_->viewports.begin(), scene_->viewports.end(),
                                       [](const R3DViewport& v) { return v.world; }));
    ca.storeOp = msaa && !split ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    if (msaa) {   // samples are averaged into the single-sample image at the end of the pass
        ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        ca.resolveImageView = color_.view;
        ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    ca.clearValue.color = {{0, 0, 0, 0}};
    cas[2] = ca;   // bloom source, cleared to no glow
    cas[2].imageView = msaa ? glow_ms_.view : glow_.view;
    if (msaa) cas[2].resolveImageView = glow_.view;
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    da.imageView = depth_.attach_view;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    da.storeOp = motion_pass_ || split ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    if (split && msaa) {   // sample 0 of the depth, readable without multisampling
        transition(cmd, depth_resolved_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        da.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        da.resolveImageView = depth_resolved_.attach_view;
        da.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }
    da.clearValue.depthStencil = {0.0f, 0};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {out_w, out_h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 3;
    ri.pColorAttachments = cas;
    ri.pDepthAttachment = &da;
    ri.pStencilAttachment = &da;   // the same image (the cars' patch: blob_)
    vkCmdBeginRendering(cmd, &ri);

    if (vcount) {
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vertices_.buffer, &zero);
        bind_r3d_sets(cmd, r3d_aux_opaque_set_);   // (the world depth is not readable yet: a stand-in)
        float sx = float(out_w) / lay.view_w, sy = float(out_h) / SCREEN_H;
        float widen = lay.view_w / SCREEN_W;
        const auto& vps = scene_->viewports;
        // The opaque surfaces' depth drawn first (opaque_prepass_), unless
        // NICO_DEPTH_PREPASS=0 (debugging aid: every surface shaded as it
        // comes, as before)
        static const char* prepass_env = nico::env("NICO_DEPTH_PREPASS");
        const bool prepass = opaque_prepass_ && opaque_shaded_ && !(prepass_env && atoi(prepass_env) == 0);
        size_t i = 0;
        bool first_priority = true;
        while (i < vps.size()) {
            size_t j = i;
            while (j < vps.size() && vps[j].priority == vps[i].priority) j++;
            if (!first_priority) {   // each priority starts with a cleared depth buffer
                VkClearAttachment clr{VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, {}};
                clr.clearValue.depthStencil = {0.0f, 0};
                VkClearRect rect{{{0, 0}, {out_w, out_h}}, 0, 1};
                vkCmdClearAttachments(cmd, 1, &clr, 1, &rect);
            }
            first_priority = false;
            bool world_here = false;
            for (size_t k = i; k < j; k++) world_here |= vps[k].world;
            // The views drawn with the world's camera beside it go in after
            // the ambient occlusion where the game says so (set_occlusion_reach:
            // Star Wars Trilogy's walkers and troopers on the ground, which it
            // darkened too much); they keep the sun's shadows. Not in space
            bool in_space = false;
            for (size_t k = i; k < j; k++) in_space |= vps[k].world && vps[k].space;
            auto deferred = [&](const R3DViewport& v) {
                return !ao_with_world_ && split && world_here && !in_space && v.with_world;
            };
            bool any_deferred = false;
            for (size_t k = i; k < j; k++) any_deferred |= deferred(vps[k]);
            // Steps: opaque, the occlusion (then the opaque surfaces deferred), translucent
            for (int step = 0; step < 3; step++) {
                int pass = step == 2 ? 1 : 0;
                // Between the opaque and the translucent surfaces of the world:
                // the ambient occlusion, from its depth (the HUD clears it later)
                if (step == 1 && split && world_here) {
                    const R3DViewport* w = nullptr;
                    for (size_t k = i; k < j; k++)
                        if (vps[k].world) w = &vps[k];
                    vkCmdEndRendering(cmd);
                    if (gpu_times_ && !gpu_ao_marked_) gpu_time_mark(cmd, GPU_AO_FROM);
                    record_world_depth(f, *w, msaa, ao_on);
                    if (gpu_times_ && !gpu_ao_marked_) gpu_time_mark(cmd, GPU_AO_TO);
                    gpu_ao_marked_ = true;
                    // The 3D pass goes on where it was; the world depth stays
                    // readable (no resolve into it any more this frame)
                    VkRenderingAttachmentInfo again[3] = {cas[0], cas[1], cas[2]};
                    VkRenderingAttachmentInfo dagain = da;
                    for (auto& a : again) a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                    dagain.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                    dagain.resolveMode = VK_RESOLVE_MODE_NONE;
                    dagain.resolveImageView = VK_NULL_HANDLE;
                    VkRenderingInfo rag = ri;
                    rag.pColorAttachments = again;
                    rag.pDepthAttachment = &dagain;
                    rag.pStencilAttachment = &dagain;
                    vkCmdBeginRendering(cmd, &rag);
                    vkCmdBindVertexBuffers(cmd, 0, 1, &vertices_.buffer, &zero);
                    bind_r3d_sets(cmd, r3d_aux_set_);   // now with the world depth
                }
                if (step == 1 && !any_deferred) continue;
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass == 0 ? opaque_ : translucent_);
                for (size_t k = i; k < j; k++) {
                    const R3DViewport& v = vps[k];
                    if (step < 2 && (step == 1) != deferred(v)) continue;
                    if (v.stars && space_backdrop_) continue;   // the renderer's own space instead (compose.frag)
                    uint32_t count = pass == 0 ? v.opaque_count : v.trans_count;
                    const bool rain_here = pass == 1 && v.world && !rain_vertices_.empty();
                    if (!count && !rain_here) continue;
                    // Full-screen viewports are widened (wider horizontal field of
                    // view, same vertical one); smaller ones keep their 4:3 place
                    bool full = v.x <= 0.5f && v.w >= SCREEN_W - 0.5f;
                    float vx = full ? 0.0f : v.x + lay.game_x0, vw = full ? lay.view_w : v.w;
                    // A small viewport of the HUD (a rev counter's needle)
                    // goes with its side of the 2D HUD. A full-screen one
                    // with a side is drawn that far to it, whatever the 2D
                    // shows (a HUD's 3D at the sides of the screen, which
                    // its builder put in a viewport of its own)
                    if (full ? hud_edges_ : corners) vx += float(v.side) * lay.hud_x;
                    VkViewport viewport{vx * sx + jitter_x, v.y * sy + jitter_y, vw * sx, v.h * sy, 0.0f, 1.0f};
                    vkCmdSetViewport(cmd, 0, 1, &viewport);
                    int32_t x0 = std::max(0, int32_t(vx * sx)), y0 = std::max(0, int32_t(v.y * sy));
                    VkRect2D sc{{x0, y0},
                                {std::min(out_w - uint32_t(x0), uint32_t(vw * sx + 0.5f)),
                                 std::min(out_h - uint32_t(y0), uint32_t(v.h * sy + 0.5f))}};
                    vkCmdSetScissor(cmd, 0, 1, &sc);
                    ViewportPush pc{};
                    memcpy(pc.proj, v.proj, 64);
                    if (full) {
                        pc.proj[0] /= widen;
                        pc.proj[8] /= widen;
                    }
                    pc.sun[0] = v.sun[0];
                    pc.sun[1] = v.sun[1];
                    pc.sun[2] = v.sun[2];
                    // The --light-gain knob: more light on the sun and on the ambient. It lands here
                    // rather than in the push block because that block is exactly 128 bytes,
                    // the guaranteed minimum, and there is no room left in it.
                    // (the game's light and fog with the weather's, weather_light)
                    float sun, ambient, fog_density;
                    weather_light(v, sun, ambient, fog_density, pc.fog_color);
                    pc.sun[3] = sun * light_gain_;
                    pc.params[0] = ambient * light_gain_;
                    pc.params[1] = fog_density;
                    pc.params[2] = v.fog_start;
                    pc.params[3] = before;
                    pc.quality[0] = pass == 0 ? float(samples_) + alpha_seed : -float(samples_);
                    pc.quality[1] = aniso_;
                    // DLSS upscaling (and dynamic resolution): textures as sharp as the picture shown needs
                    pc.quality[2] = float(out_w) / float(std::max(f.up_w, 1u));
                    pc.quality[3] = interp_;
                    // Translucent surfaces that are not effects (a whole model made
                    // see-through, like the Carnotaurus' camouflage): only the
                    // nearest one shows at each pixel, as on the Real3D (spec 7.2),
                    // so their depth goes first. Fire, smoke and other texture-alpha
                    // or luminous effects keep blending in list order.
                    // The world's see-through surfaces go in runs: the game's
                    // dark patch under each car (its shadow) with pipelines of
                    // its own (blob_: blended once at each pixel, no depth first)
                    const std::vector<R3DVertex>& vs = scene_->vertices;
                    auto is_blob = [&](uint32_t i) {
                        const R3DVertex& x = vs[i];
                        return (x.flags & (R3D_WORLD | R3D_LUMINOUS | R3D_TEXTURED)) == (R3D_WORLD | R3D_LUMINOUS) &&
                               (x.color & 0x00FFFFFFu) == 0 && (x.color >> 24) < 255;
                    };
                    auto draw_runs = [&](VkPipeline other, VkPipeline blob) {
                        if (!v.world) {
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, other);
                            vkCmdDraw(cmd, count, 1, v.trans_first, 0);
                            return;
                        }
                        uint32_t end = std::min<uint32_t>(v.trans_first + count, uint32_t(vs.size()));
                        for (uint32_t a = v.trans_first; a < end;) {
                            bool here = is_blob(a);
                            uint32_t b = a + 3;
                            while (b < end && is_blob(b) == here) b += 3;
                            b = std::min(b, end);
                            if (VkPipeline p = here ? blob : other) {
                                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
                                vkCmdDraw(cmd, b - a, 1, a, 0);
                            }
                            a = b;
                        }
                    };
                    if (pass == 1) {
                        ViewportPush pd = pc;
                        pd.quality[0] = -1000.0f;
                        vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                           0, sizeof(pd), &pd);
                        draw_runs(trans_depth_, VK_NULL_HANDLE);
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, translucent_);
                    }
                    vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof(pc), &pc);
                    if (pass == 0) {
                        if (prepass) {   // its depth, then its colour where that depth is its own
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, opaque_prepass_);
                            vkCmdDraw(cmd, count, 1, v.opaque_first, 0);
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, opaque_shaded_);
                        }
                        vkCmdDraw(cmd, count, 1, v.opaque_first, 0);
                        continue;
                    }
                    draw_runs(translucent_, blob_);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, translucent_);
                    // Our rain falls among the world's see-through surfaces
                    if (rain_here)
                        vkCmdDraw(cmd, uint32_t(rain_vertices_.size()), 1, uint32_t(f.vcount + backs_uploaded_), 0);
                }
            }
            i = j;
        }
    }
    vkCmdEndRendering(cmd);
    transition(cmd, color_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd, glow_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// Between the opaque and the translucent surfaces of the world: its depth
// made readable (soft particles, ambient occlusion) and, with ao_on, the
// ambient occlusion computed from it and multiplied into the colour so far.
// Called with no rendering in progress; the caller resumes the 3D pass.
void R3DRenderer::record_world_depth(const Frame& f, const R3DViewport& w, bool msaa, bool ao_on) {
    VkCommandBuffer cmd = f.cmd;
    const ScreenLayout& lay = f.lay;
    const uint32_t out_w = f.out_w, out_h = f.out_h;
    const float jitter_x = f.jitter_x, jitter_y = f.jitter_y, alpha_seed = f.alpha_seed;
    float sx = float(out_w) / lay.view_w, sy = float(out_h) / SCREEN_H;
    float widen = lay.view_w / SCREEN_W;
    if (!msaa) {   // a copy of the depth (with MSAA its sample 0 was resolved)
        transition(cmd, depth_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        depth_resolved_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        transition(cmd, depth_resolved_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        copy.extent = {out_w, out_h, 1};
        vkCmdCopyImage(cmd, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, depth_resolved_.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(cmd, depth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    Image& dsrc = depth_resolved_;
    transition(cmd, dsrc, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    if (ao_on) {
    bool full = w.x <= 0.5f && w.w >= SCREEN_W - 0.5f;
    float vx = full ? 0.0f : w.x + lay.game_x0, vw = full ? lay.view_w : w.w;
    // 12 units, or less in a small world: Hoth's base (nearly everything
    // within 52 units) was all occluded, dark, and its lights' glow then
    // stood out as white blots
    // (and gentler there: between close walls everything is occluded, and
    // the stormtroopers went grey)
    // Sega Rally 2 (far ~570 units, the stands and the cars a few units
    // big): 12 units darkened whole stretches of road under the stands, and
    // its few rays left them grainy
    // (A game of other sizes says its share and its most: set_occlusion_reach.
    // Star Wars Trilogy's ground has 4% and 12: Hoth's base, nearly all
    // within 52 units, came out all occluded, dark, its lights' glow white blots)
    float ao_radius = w.scenery_far > 0 ? std::clamp(ao_share_ * w.scenery_far, 1.5f, ao_most_) : ao_most_;
    float ao_gain = w.scenery_far > 0 ? std::clamp(w.scenery_far / 250.0f, 0.2f, 1.0f) : 1.0f;
    // (A game that names its radius has it everywhere, at full strength: set_occlusion_look)
    if (ao_look_radius_ > 0) ao_radius = ao_look_radius_, ao_gain = 1.0f;
    static const bool rt_split = nico::env("NICO_RT_SPLIT") != nullptr;   // debugging aid: traced left, shadow map right
    // The game's count of rays (set_ray_counts)
    static const char* ao_env = nico::env("NICO_AO_RAYS");   // debugging aid: instead of the game's count
    static const bool ao_all = nico::env("NICO_AO_ALL_RAYS") != nullptr;   // debugging aid: no probing rays first (ao.frag)
    const float ao_rays = float(ao_env ? std::clamp(atoi(ao_env), 1, 64) : ao_rays_) + (ao_all ? 0.5f : 0.0f);
    // Gathered over time (ao_history.frag), where the motion vectors are
    // drawn (DLAA, DLSS): each image traces a fifth of the game's rays (3 at
    // least: with 2 the edges of the leaves flickered), a different part of them in each image, and the history holds
    // the others: the shading of all of them and more, at the cost of a few.
    // (Once an image: a second world viewport traces them all.) Debugging
    // aids: NICO_AO_OVER_TIME=0, every ray in every image as before;
    // NICO_AO_IMAGE_RAYS, how many each image; NICO_AO_IMAGES, the most
    // images a texel gathers (16); NICO_AO_SHOW_HISTORY=1, how many each
    // texel holds in place of the occlusion (dark where it is short)
    static const char* over_env = nico::env("NICO_AO_OVER_TIME");
    static const char* per_env = nico::env("NICO_AO_IMAGE_RAYS");
    static const char* images_env = nico::env("NICO_AO_IMAGES");
    static const char* show_env = nico::env("NICO_AO_SHOW_HISTORY");
    const bool over_time = rt_ao_ && motion_pass_ && !msaa && ao_history_ && ao_hist_[0].image && !gpu_ao_marked_ &&
                           !(over_env && atoi(over_env) == 0);
    const int all_rays = int(ao_rays);
    const int per_image = std::clamp(per_env ? atoi(per_env) : (all_rays + 4) / 5, std::min(per_env ? 1 : 3, all_rays), std::min(all_rays, 63));
    if (over_time) ao_image_ = ao_image_ % 840 + 1;   // (840: a whole number of rounds of the parts, 1 to 8 of them)
    const float ao_over = over_time ? float(ao_image_) + float(per_image) / 64.0f : 0.0f;
    const GiTune gi = gi_tune();
    // The occlusion fades with the fog actually drawn, the weather's included
    float ao_sun, ao_ambient, ao_fog, ao_fog_color[4];
    weather_light(w, ao_sun, ao_ambient, ao_fog, ao_fog_color);
    float ap[32] = {w.proj[0] / (full ? widen : 1.0f), w.proj[5], w.proj[8] / (full ? widen : 1.0f),
                    w.proj[9], vx * sx + jitter_x, w.y * sy + jitter_y, vw * sx, w.h * sy,
                    ao_radius, std::min(ao_strength_, 1.0f) * 0.85f * ao_gain, ao_fog, w.fog_start,
                    alpha_seed, 0.12f * float(out_h), rt_ao_ ? ao_rays : 0.0f, rt_split ? 1.0f : 0.0f,
                    rt_gi_ ? gi.strength : 0.0f, rt_gi_ ? gi.rays : 0.0f, gi.reach, gi_turn(),
                    ao_ambient * light_gain_, float(out_w), float(out_h), ao_over,
                    shadow_up_[0], shadow_up_[1], shadow_up_[2], shadow_height_,
                    ao_look_low_, ao_look_high_, ao_look_traced_, (ao_look_actors_ ? 1.0f : 0.0f) + (ao_traced_cap_ ? 2.0f : 0.0f)};
    auto fullscreen = [&](VkPipeline pipe, Image& target, VkImageView view, uint32_t tw, uint32_t th, VkDescriptorSet set) {
        VkRenderingAttachmentInfo at{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        at.imageView = view;
        at.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        at.loadOp = &target == &ao_ ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
        at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ar{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ar.renderArea = {{0, 0}, {tw, th}};
        ar.layerCount = 1;
        ar.colorAttachmentCount = 1;
        ar.pColorAttachments = &at;
        vkCmdBeginRendering(cmd, &ar);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ao_layout_, 0, 1, &set, 0, nullptr);
        if (rt_.ready())   // the traced ambient occlusion's rays (the layout always has the set)
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ao_layout_, 1, 1, &r3d_set_, 0, nullptr);
        VkViewport fv{0, 0, float(tw), float(th), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &fv);
        VkRect2D fr{{0, 0}, {tw, th}};
        vkCmdSetScissor(cmd, 0, 1, &fr);
        vkCmdPushConstants(cmd, ao_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ap), ap);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
    };
    ao_.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
    transition(cmd, ao_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    fullscreen(ao_pass_, ao_, ao_.view, (out_w + 1) / 2, (out_h + 1) / 2, ao_set_);
    transition(cmd, ao_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkDescriptorSet apply_set = ao_set_;
    if (over_time) {   // this image's rays into the history (ao_history.frag)
        const int k = ao_hist_k_ ^ 1;   // written now; the other one holds the last image's
        Image &hist = ao_hist_[k], &meta = ao_meta_[k];
        transition(cmd, motion_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        for (Image* img : {&ao_hist_[1 - k], &ao_meta_[1 - k]})
            if (img->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) transition(cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        hist.layout = meta.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
        transition(cmd, hist, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        transition(cmd, meta, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        const uint32_t hw = (out_w + 1) / 2, hh = (out_h + 1) / 2;
        VkRenderingAttachmentInfo at[2] = {{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO},
                                           {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}};
        for (int i = 0; i < 2; i++) {
            at[i].imageView = i ? meta.view : hist.view;
            at[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            at[i].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            at[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        }
        VkRenderingInfo ar{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ar.renderArea = {{0, 0}, {hw, hh}};
        ar.layerCount = 1;
        ar.colorAttachmentCount = 2;
        ar.pColorAttachments = at;
        vkCmdBeginRendering(cmd, &ar);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ao_history_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ao_layout_, 0, 1, &ao_gather_sets_[k], 0, nullptr);
        VkViewport hv{0, 0, float(hw), float(hh), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &hv);
        VkRect2D hr{{0, 0}, {hw, hh}};
        vkCmdSetScissor(cmd, 0, 1, &hr);
        static const float images = float(images_env ? std::clamp(atoi(images_env), 1, 1000) : 16);
        // (How much a surface's distance may differ from the last image's and
        // still be the same surface: a tenth. It changes as the camera moves
        // towards it, which the motion vectors do not say; a surface uncovered,
        // behind a post or a car, is mostly much farther)
        const float hp[8] = {float(out_w), float(out_h), ao_hist_valid_ ? ao_prev_w_ : float(out_w),
                             ao_hist_valid_ ? ao_prev_h_ : float(out_h), images, ao_hist_valid_ ? 0.0f : 1.0f, 0.1f,
                             show_env && atoi(show_env) != 0 ? 1.0f : 0.0f};
        vkCmdPushConstants(cmd, ao_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(hp), hp);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        transition(cmd, hist, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        transition(cmd, meta, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        transition(cmd, motion_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);   // (the 3D pass goes on drawing into it)
        ao_hist_k_ = k;
        ao_hist_valid_ = true;
        ao_prev_w_ = float(out_w), ao_prev_h_ = float(out_h);
        apply_set = ao_gathered_sets_[k];
    } else if (!gpu_ao_marked_) {
        ao_hist_valid_ = false;   // (of another time when it comes back)
    }
    // Multiplied into the colour as drawn so far (the opaque world)
    Image& ctarget = msaa ? color_ms_ : color_;
    fullscreen(ao_apply_, ctarget, ctarget.view, out_w, out_h, apply_set);
    // ... and into the glow: what the occlusion darkens glows less (Hoth's
    // base: its pale walls, darkened, still glowed in full as white blots)
    Image& gtarget = msaa ? glow_ms_ : glow_;
    fullscreen(ao_apply_glow_, gtarget, gtarget.view, out_w, out_h, apply_set);
    } else if (!gpu_ao_marked_) {
        ao_hist_valid_ = false;   // no occlusion this image
    }
}

// The alpha with DLAA over time (alpha_taa.frag) into alpha_out_, which the
// composition reads, then copied to alpha_history_ for the next image
void R3DRenderer::record_alpha(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    if (alpha_history_.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
        transition(cmd, alpha_history_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    alpha_out_.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
    transition(cmd, alpha_out_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = alpha_out_.view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {alpha_out_.w, alpha_out_.h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    vkCmdBeginRendering(cmd, &ri);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, alpha_taa_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, alpha_layout_, 0, 1, &alpha_set_, 0, nullptr);
    VkViewport v{0, 0, float(alpha_out_.w), float(alpha_out_.h), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &v);
    VkRect2D sc{{0, 0}, {alpha_out_.w, alpha_out_.h}};
    vkCmdSetScissor(cmd, 0, 1, &sc);
    // The new value weighs a tenth: about ten images of history. (The 3D
    // image in the top left part of its targets: dynamic resolution)
    float p[8] = {1.0f / float(f.full_w), 1.0f / float(f.full_h), alpha_history_valid_ ? 0.0f : 1.0f, 0.1f,
                  float(f.out_w) / float(f.full_w), float(f.out_h) / float(f.full_h), 0.0f, 0.0f};
    vkCmdPushConstants(cmd, alpha_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(p), p);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
    transition(cmd, alpha_out_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(cmd, alpha_history_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy c{};
    c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.extent = {alpha_out_.w, alpha_out_.h, 1};
    vkCmdCopyImage(cmd, alpha_out_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, alpha_history_.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    transition(cmd, alpha_history_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd, alpha_out_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    alpha_history_valid_ = true;
}

void R3DRenderer::record_dlaa(const Frame& f) {
    VkCommandBuffer cmd = f.cmd;
    const uint32_t out_w = f.out_w, out_h = f.out_h;
    const float jitter_x = f.jitter_x, jitter_y = f.jitter_y;
    // DLAA: colour, depth and motion vectors in, anti-aliased image out
    if (dlaa_.ready()) {
        transition(cmd, depth_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
        transition(cmd, motion_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        dlaa_out_.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
        transition(cmd, dlaa_out_, VK_IMAGE_LAYOUT_GENERAL);
        bool ok = dlaa_.evaluate(cmd, {color_.image, color_.view, VK_FORMAT_R16G16B16A16_SFLOAT},
                                 {depth_.image, depth_.view, DEPTH_STENCIL},
                                 {motion_.image, motion_.view, VK_FORMAT_R16G16_SFLOAT},
                                 {dlaa_out_.image, dlaa_out_.view, VK_FORMAT_R16G16B16A16_SFLOAT}, f.full_w, f.full_h,
                                 f.up_w, f.up_h, jitter_x, jitter_y, false, 0, out_w, out_h);
        transition(cmd, dlaa_out_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        // Its alpha separately: where the 3D image is partly transparent the
        // 2D background shows through, and a jittered alpha would make every
        // edge against it shimmer (the car turning on the car select screen).
        // By the plain filter over time, or, where the game asks for it
        // (set_alpha_through_dlaa), by DLAA again: the filter's edge is not
        // DLAA's, softer where DLSS enlarges the image, and scenery the fog
        // has made the colour of the fogged picture behind it showed its
        // outline, a dark pixel beside a light one
        if (ok && alpha_dlaa_) {
            dlaa_alpha_.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
            transition(cmd, dlaa_alpha_, VK_IMAGE_LAYOUT_GENERAL);
            ok = dlaa_.evaluate(cmd, {color_.image, color_.alpha_view, VK_FORMAT_R16G16B16A16_SFLOAT},
                                {depth_.image, depth_.view, DEPTH_STENCIL},
                                {motion_.image, motion_.view, VK_FORMAT_R16G16_SFLOAT},
                                {dlaa_alpha_.image, dlaa_alpha_.view, VK_FORMAT_R8G8B8A8_UNORM}, f.full_w, f.full_h,
                                f.up_w, f.up_h, jitter_x, jitter_y, false, 1, out_w, out_h);
            transition(cmd, dlaa_alpha_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            alpha_history_valid_ = false;   // (the filter's history is of another time when it comes back)
            if (ok) bind_scene_image(dlaa_out_.view, dlaa_alpha_.view);
        } else if (ok) {
            record_alpha(f);
            bind_scene_image(dlaa_out_.view, alpha_out_.view);
        }
        if (!ok) bind_scene_image(color_.view, color_.alpha_view);   // stopped working: plain image from now on
    }
}

// The composition's push constants for this frame
// The HUD goes to the corners of a widescreen window while whoever gives the
// frames says it has ends that do (set_hud_band) and where they part
// (set_hud_splits): which screens of a game have such a HUD is not the
// renderer's to tell
bool R3DRenderer::hud_to_corners() const {
    return hud_edges_ && hud_band_ &&
           (hud_split_[0] > 0 || hud_split_[1] > 0 || hud_split_[2] > 0 || (scene_ && !scene_->hud_bands.empty()));
}

// Sega Rally 2: between a stage's START!! card and the race the game shows,
// for a few frames, the race's HUD over leftovers (a black band and brown
// streaks across the whole screen) with no game world behind yet. A black
// picture instead, as the fade it comes out of: while the HUD's labels are up
// (as high-resolution text) and the scene has no game world.
// NICO_SHOW_BETWEEN: as the game draws it, to compare
bool R3DRenderer::hud_between_screens() const {
    static const bool show = nico::env("NICO_SHOW_BETWEEN") != nullptr;
    if (show || !hud_over_picture_) return false;
    return !scene_ || std::none_of(scene_->viewports.begin(), scene_->viewports.end(), [](const R3DViewport& v) { return v.world; });
}

R3DRenderer::ComposePush R3DRenderer::compose_push(const Frame& f) const {
    static_assert(sizeof(ComposePush) == 128, "compose.frag push constant block (128: all a device must take)");
    const VkExtent2D extent = f.extent;
    const ScreenLayout& lay = f.lay;
    float W = float(extent.width), H = float(extent.height);
    bool extend_back = back_layer_extended();
    const bool corners = hud_to_corners();
    ComposePush pc{.scale = {lay.view_w * lay.scale * lay.px_aspect / W, SCREEN_H * lay.scale / H},
                   .offset = {lay.ox / W, lay.oy / H},
                   // (none in the reduced passes: placed for the composition itself, place_sights)
                   .sight1 = {-1, -1},
                   .sight2 = {-1, -1},
                   .window = {W, H},
                   .layer2d = {lay.game_x0 / lay.view_w, SCREEN_W / lay.view_w},
                   .filter2d = {smooth_2d_ ? 1.0f : 0.0f, lay.scale},
                   .sharpen = {sharpen_, fxaa() ? 1.0f : 0.0f},
                   .hud = {corners ? lay.hud_x : 0.0f, hdr_ ? 1.0f : 0.0f,
                           overlay_brightness_, extend_back ? 1.0f : 0.0f},
                   .sky = {back_shift_, 0, sun_ > 0 && weather_.overcast * outdoor_ < 0.5f ? 1.0f : 0.0f, hud_between_screens() ? 4.0f : 0.0f},
                   .effects = {bloom_strength_, saturation_, gamma_, 0},
                   // w: the HUD's splits, in 2-pixel steps, one per byte (top left, top right, bottom);
                   // y: the rows its bands end and begin at, likewise (top right, top left, bottom)
                   // (x: nothing, the block's last four floats start there; compose.frag says why)
                   .bands = {0,
                             corners ? float(hud_rows_[0] / 2 | (hud_rows_[1] / 2) << 8 | (hud_rows_[2] / 2) << 16) : 0.0f,
                             0,   // (z: place_sights)
                             corners ? float(hud_split_[0] / 2 | (hud_split_[1] / 2) << 8 | (hud_split_[2] / 2) << 16)
                                     : 0.0f}};
    return pc;
}

// The guns' sights where they are now: a fraction of the game's 4:3 screen to window pixels
void R3DRenderer::place_sights(const ScreenLayout& lay, ComposePush& pc) const {
    for (int p = 0; p < 2; p++) {
        float* at = p ? pc.sight2 : pc.sight1;
        at[0] = at[1] = -1;
        if (!sight_visible_[p]) continue;
        at[0] = lay.ox + (lay.game_x0 + sight_x_[p] * SCREEN_W) * lay.scale * lay.px_aspect;
        at[1] = lay.oy + sight_y_[p] * SCREEN_H * lay.scale;
    }
    pc.bands[2] = (sight_picture_[0] ? 1.0f : 0.0f) + (sight_picture_[1] ? 2.0f : 0.0f);
}

// The reduced passes (glow, light shaft mask, diffusion) see the whole 3D
// view in their own target, without sky glow
R3DRenderer::ComposePush R3DRenderer::reduced(const ComposePush& pc, const Image& to) {
    ComposePush p = pc;
    p.scale[0] = p.scale[1] = 1;
    p.offset[0] = p.offset[1] = 0;
    p.filter2d[1] = float(to.h) / SCREEN_H;
    p.sky[1] = 0;
    return p;
}

// Starts rendering into a quarter-size image (light shafts, diffusion)
void R3DRenderer::begin_quarter(VkCommandBuffer cmd, Image& to, VkAttachmentLoadOp load) {
    to.layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
    transition(cmd, to, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo ra{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ra.imageView = to.view;
    ra.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ra.loadOp = load;
    ra.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri2{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri2.renderArea = {{0, 0}, {to.w, to.h}};
    ri2.layerCount = 1;
    ri2.colorAttachmentCount = 1;
    ri2.pColorAttachments = &ra;
    vkCmdBeginRendering(cmd, &ri2);
    VkViewport rv{0, 0, float(to.w), float(to.h), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &rv);
    VkRect2D rr{{0, 0}, {to.w, to.h}};
    vkCmdSetScissor(cmd, 0, 1, &rr);
}

// How much the sky glows behind the game world (record_bloom's glow mode;
// r3d.frag gives the same to the fog in front of it). The sky glows less
// than fire: it is large and only its brightest part counts. A sky that is
// bright all over (Hoth's pale sky over the snow) has no bright part to pick
// out: its glow would wash the whole picture white. (Not where the game has
// all of its sky glow, set_sky_glow at 1: the fade goes as that share grows
// from 0.2)
float R3DRenderer::sky_glow_share() const {
    const float bright_sky = std::max(std::clamp((0.8f - back_luma_) / 0.3f, 0.0f, 1.0f), (sky_glow_ - 0.2f) / 0.8f);
    return 0.6f * bright_sky;
}

void R3DRenderer::record_bloom(const Frame& f, const ComposePush& pc) {
    VkCommandBuffer cmd = f.cmd;
    // Bloom: the glow reduced to a quarter of the size, then blurred across and down
    if (bloom_strength_ > 0) {
        struct Step {
            int source;   // bloom_sets_ index
            Image* from;
            Image* to;
            float mode, spread;
        } steps[5] = {{0, &glow_, &bloom_a_, 0, 0},
                      {1, &bloom_a_, &bloom_b_, 1, 2.0f},
                      // the tight glow, kept in bloom_c_: the halo hugging lasers and engines
                      {2, &bloom_b_, &bloom_c_, 2, 2.0f},
                      // A second, wider round: the glow spreads across the screen
                      {3, &bloom_c_, &bloom_b_, 1, 5.0f},
                      {2, &bloom_b_, &bloom_a_, 2, 5.0f}};
        bool world = scene_ && std::any_of(scene_->viewports.begin(), scene_->viewports.end(),
                                           [](const R3DViewport& v) { return v.world; });
        // The sky's glow (sky_glow_share), only behind the game world: title
        // and menu screens are 2D pictures
        float sky_glow = world ? sky_glow_share() : 0.0f;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_);
        for (const Step& st : steps) {
            st.to->layout = VK_IMAGE_LAYOUT_UNDEFINED;   // fully rewritten
            transition(cmd, *st.to, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            VkRenderingAttachmentInfo ba{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            ba.imageView = st.to->view;
            ba.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ba.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            ba.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo bi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            bi.renderArea = {{0, 0}, {st.to->w, st.to->h}};
            bi.layerCount = 1;
            bi.colorAttachmentCount = 1;
            bi.pColorAttachments = &ba;
            vkCmdBeginRendering(cmd, &bi);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_layout_, 0, 1, &bloom_sets_[st.source], 0,
                                    nullptr);
            VkViewport bv{0, 0, float(st.to->w), float(st.to->h), 0, 1};
            vkCmdSetViewport(cmd, 0, 1, &bv);
            VkRect2D br{{0, 0}, {st.to->w, st.to->h}};
            vkCmdSetScissor(cmd, 0, 1, &br);
            // (the glow: its top left part drawn, with dynamic resolution)
            const float spread = st.from == &glow_ ? float(f.out_w) / float(f.full_w) : st.spread;
            float bp[4] = {1.0f / float(st.from->w), 1.0f / float(st.from->h), st.mode, spread};
            vkCmdPushConstants(cmd, bloom_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bp), bp);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            if (st.mode == 0 && sky_glow > 0) {
                // The sky as the composition shows it (the game's or its replacement,
                // with the fogs, minus what the 3D covers): its brightest part
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_glow_);
                bind_compose_sets(cmd, compose_fx_inner_set_);   // (bloom_a_ being drawn: a stand-in for it)
                ComposePush gp = reduced(pc, *st.to);
                gp.sky[1] = sky_glow;   // glow mode
                vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(gp), &gp);
                vkCmdDraw(cmd, 3, 1, 0, 0);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_);
            }
            vkCmdEndRendering(cmd);
            transition(cmd, *st.to, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    } else {
        for (Image* img : {&bloom_a_, &bloom_c_})   // bound, though not read
            if (img->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) transition(cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

void R3DRenderer::record_light_shafts(const Frame& f, const ComposePush& pc, bool shafts) {
    VkCommandBuffer cmd = f.cmd;
    if (shafts) {
        // The visible sky around the sun (the composition in mask mode)...
        begin_quarter(cmd, rays_a_, VK_ATTACHMENT_LOAD_OP_CLEAR);   // cleared: the mask pass adds onto it
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_glow_);
        bind_compose_sets(cmd, compose_fx_inner_set_);   // (stand-ins: the mask reads none of them)
        ComposePush mp = reduced(pc, rays_a_);
        mp.sky[3] = 1;   // mask mode
        vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(mp), &mp);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        transition(cmd, rays_a_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        // ... smeared towards the sun
        begin_quarter(cmd, rays_b_, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, rays_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_layout_, 0, 1, &rays_set_, 0, nullptr);
        float rp[4] = {sun_uv_[0], sun_uv_[1], 0.5f * std::min(rays_strength_, 2.0f) * sun_light_, 0};
        vkCmdPushConstants(cmd, bloom_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rp), rp);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        transition(cmd, rays_b_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    } else if (rays_b_.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        transition(cmd, rays_b_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);   // bound, though not read
    }
}

void R3DRenderer::record_diffusion(const Frame& f, const ComposePush& pc) {
    VkCommandBuffer cmd = f.cmd;
    // Diffusion (BLOOM): the picture behind the HUD, then blurred across and down
    if (bloom_strength_ > 0) {
        begin_quarter(cmd, diff_a_, VK_ATTACHMENT_LOAD_OP_CLEAR);   // cleared: the scene pass adds onto it
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_glow_);
        bind_compose_sets(cmd, compose_fx_inner_set_);   // (diff_a_ being drawn: a stand-in for it)
        ComposePush dp = reduced(pc, diff_a_);
        dp.sky[3] = 3;       // scene mode
        dp.effects[0] = 0;   // (no diffusion of the diffusion)
        vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(dp), &dp);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        transition(cmd, diff_a_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_);
        for (int pass = 0; pass < 2; pass++) {
            Image& to = pass == 0 ? diff_b_ : diff_a_;
            begin_quarter(cmd, to, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_layout_, 0, 1, &diff_sets_[pass], 0,
                                    nullptr);
            float bp[4] = {1.0f / float(to.w), 1.0f / float(to.h), pass == 0 ? 1.0f : 2.0f, 3.0f};
            vkCmdPushConstants(cmd, bloom_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(bp), bp);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            transition(cmd, to, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    } else if (diff_a_.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        transition(cmd, diff_a_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);   // bound, though not read
    }
}

void R3DRenderer::record_exposure(const Frame& f, const ComposePush& pc) {
    VkCommandBuffer cmd = f.cmd;
    // HDR lighting: the 3D image's average brightness, eased into exposure_
    if (hdr_) {
        transition(cmd, exposure_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);   // keeps its value
        VkRenderingAttachmentInfo ea{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        ea.imageView = exposure_.view;
        ea.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ea.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        ea.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo er{VK_STRUCTURE_TYPE_RENDERING_INFO};
        er.renderArea = {{0, 0}, {1, 1}};
        er.layerCount = 1;
        er.colorAttachmentCount = 1;
        er.pColorAttachments = &ea;
        vkCmdBeginRendering(cmd, &er);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_measure_);
        bind_compose_sets(cmd, compose_fx_measure_set_);   // (exposure_ being drawn: stand-ins)
        VkViewport ev{0, 0, 1, 1, 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &ev);
        VkRect2D eb{{0, 0}, {1, 1}};
        vkCmdSetScissor(cmd, 0, 1, &eb);
        ComposePush ep = pc;
        ep.sky[3] = 2;   // measure mode
        ep.sky[1] = scene_ ? scene_->exposure_average : 0.0f;   // (a scene that says its own)
        vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ep), &ep);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        transition(cmd, exposure_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

void R3DRenderer::record_compose(const Frame& f, const ComposePush& pc, VkImageView target) {
    VkCommandBuffer cmd = f.cmd;
    const VkExtent2D extent = f.extent;
    // Composition into the swapchain image
    VkRenderingAttachmentInfo ta{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ta.imageView = target;
    ta.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ta.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    ta.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ti{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ti.renderArea = {{0, 0}, extent};
    ti.layerCount = 1;
    ti.colorAttachmentCount = 1;
    ti.pColorAttachments = &ta;
    vkCmdBeginRendering(cmd, &ti);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_);
    bind_compose_sets(cmd, compose_fx_set_);
    VkViewport full{0, 0, float(extent.width), float(extent.height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &full);
    VkRect2D all{{0, 0}, extent};
    vkCmdSetScissor(cmd, 0, 1, &all);
    vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
}

// A frame, pass by pass (each one in its own function above)
void R3DRenderer::record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
    apply_pending();
    // Placement in the window (widescreen or 4:3) and internal 3D resolution
    Frame f{};
    f.cmd = cmd;
    f.extent = extent;
    {   // (in the part of the window set_area gave, inside the window)
        const float W = float(extent.width), H = float(extent.height);
        const bool part = area_[2] >= 1 && area_[3] >= 1 && W > 1 && H > 1;
        const float x = part ? std::clamp(area_[0], 0.0f, W - 1) : 0, y = part ? std::clamp(area_[1], 0.0f, H - 1) : 0;
        const float w = part ? std::clamp(area_[2], 1.0f, W - x) : W, h = part ? std::clamp(area_[3], 1.0f, H - y) : H;
        f.lay = compute_layout(w, h, max_aspect_, px_aspect_);
        f.lay.hud_x = std::clamp((SCREEN_H * sides_reach_ - SCREEN_W) / 2, 0.0f, f.lay.game_x0);   // (set_sides_reach)
        f.lay.ox += x;
        f.lay.oy += y;
    }
    f.up_w = std::max(1u, uint32_t(f.lay.view_w * f.lay.scale * f.lay.px_aspect * supersample_));
    f.up_h = std::max(1u, uint32_t(SCREEN_H * f.lay.scale * supersample_));
    f.full_w = upscale_ > 1.0f ? std::max(1u, uint32_t(float(f.up_w) / upscale_ + 0.5f)) : f.up_w;
    f.full_h = upscale_ > 1.0f ? std::max(1u, uint32_t(float(f.up_h) / upscale_ + 0.5f)) : f.up_h;
    {   // (once per size: the 3D's own resolution, RENDER SCALE / --scale)
        static uint32_t logged_w = 0, logged_h = 0;
        if (f.full_w != logged_w || f.full_h != logged_h) {
            logged_w = f.full_w, logged_h = f.full_h;
            printf("[video] 3D drawn at %ux%u (scale %.2f)\n", f.full_w, f.full_h, supersample_);
        }
    }
    ensure_targets(f.full_w, f.full_h, f.up_w, f.up_h);
    // Always timed: out/slow.log notes the slowest image of a slow second
    // (worst_gpu_frame); NICO_GPU_TIME also prints the averages
    if (!gpu_times_) {
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = GPU_MARKS;
        vkCreateQueryPool(dev_, &qi, nullptr, &gpu_times_);
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(vk_->gpu(), &props);
        timestamp_period_ = props.limits.timestampPeriod;
    }
    // (the image before: its time decides the size of this one)
    gpu_time_report(drawn_w_ ? drawn_w_ : f.full_w, drawn_h_ ? drawn_h_ : f.full_h);
    // Dynamic resolution: this image drawn in the top left part of the
    // targets. (The height from the width's share: the same shape, for the
    // passes that take one share for both.) Never below what DLSS takes:
    // half of its output each way (NGX's dynamic minimum, the same for DLAA
    // made as QUALITY; a smaller part is refused, 0xBAD00005, and DLSS stops
    // for good), nor below 70% of the full size. DLSS PERFORMANCE and ULTRA
    // PERFORMANCE are there already: always the full size
    {
        const uint32_t min_w = std::min(f.full_w, (f.up_w + 1) / 2), min_h = std::min(f.full_h, (f.up_h + 1) / 2);
        dyn_min_ = std::max(float(min_w) / float(f.full_w), 0.7f);
        dyn_fixed_ms_ = std::max(1.0, 2.0 * double(f.up_w) * double(f.up_h) / (2560.0 * 1440.0));
        // (NICO_DYNRES_SCALE=F: debugging aid, always that share, to look at a smaller image)
        static const float forced = nico::env("NICO_DYNRES_SCALE") ? float(atof(nico::env("NICO_DYNRES_SCALE"))) : 0.0f;
        static const bool off = nico::env("NICO_NO_DYNRES") != nullptr;
        if (forced > 0.0f && !off && dlaa_.dynamic_resolution() && motion_pass_)
            dyn_scale_ = std::clamp(forced, float(min_w) / float(f.full_w), 1.0f);   // (down to DLSS's own minimum)
        else if (!dynamic_resolution()) dyn_scale_ = 1.0f;
        else dyn_scale_ = std::clamp(dyn_scale_, dyn_min_, 1.0f);
        f.out_w = std::clamp(uint32_t(float(f.full_w) * dyn_scale_ + 0.5f), min_w, f.full_w);
        f.out_h = std::clamp(uint32_t(float(f.full_h) * float(f.out_w) / float(f.full_w) + 0.5f), min_h, f.full_h);
        drawn_w_ = f.out_w, drawn_h_ = f.out_h;
    }
    gpu_ao_marked_ = false;
    if (gpu_times_) {
        vkCmdResetQueryPool(cmd, gpu_times_, 0, GPU_MARKS);
        gpu_time_mark(cmd, GPU_START);
    }
    f.vcount = scene_ ? scene_->vertices.size() : 0;
    // Our rain, in the world viewport's view space, after the scene's vertices
    rain_vertices_.clear();
    if (scene_)
        for (const R3DViewport& v : scene_->viewports)
            if (v.world && v.proj[5] != 0) {
                float time = (float(scene_->frame % 100000) + interp_) / 57.5f;
                rain_.build(v, time, 2.0f / (std::fabs(v.proj[5]) * float(f.out_h)), rain_vertices_);
            }
    flush_uploads(cmd);
    record_uploads(f);
    update_atmosphere(f.lay, f.out_w, f.out_h);

    // Motion vectors point to where each surface was in the previously
    // displayed image: the same game frame part way back, or the previous
    // game frame (extrapolated backwards when it was itself interpolated)
    float before = scene_serial_ != drawn_serial_ ? drawn_interp_ - 1.0f : drawn_interp_;
    drawn_serial_ = scene_serial_;
    drawn_interp_ = interp_;
    // DLAA: the image is shifted by a different sub-pixel amount each frame
    // (Halton 2,3 over 8 phases; when DLSS upscales 8 for each pixel it makes:
    // jitter_phases_) so it can gather detail between pixels
    float jitter_x = 0, jitter_y = 0, alpha_seed = 0;
    if (dlaa_.ready()) {
        auto halton = [](uint32_t i, uint32_t base) {
            float digit = 1, r = 0;
            for (; i; i /= base) {
                digit /= float(base);
                r += digit * float(i % base);
            }
            return r;
        };
        uint32_t phase = uint32_t(jitter_index_++ % jitter_phases_) + 1;
        jitter_x = halton(phase, 2) - 0.5f;
        jitter_y = halton(phase, 3) - 0.5f;
        // Alpha-tested edges (foliage): noise threshold that changes every frame
        float golden = float(jitter_index_) * 0.618034f;
        alpha_seed = 0.01f + 0.98f * (golden - std::floor(golden));
    }
    f.before = before;
    f.jitter_x = jitter_x;
    f.jitter_y = jitter_y;
    f.alpha_seed = alpha_seed;

    record_sky_fields(f);   // (its time counts with the uploads')
    if (gpu_times_) gpu_time_mark(cmd, GPU_UPLOADS);
    record_ray_tracing(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_RT);
    record_shadows(f);
    record_car_probes(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_SHADOWS);
    record_world(f);
    if (gpu_times_ && !gpu_ao_marked_) {   // no occlusion pass this frame: it took no time
        gpu_time_mark(cmd, GPU_AO_FROM);
        gpu_time_mark(cmd, GPU_AO_TO);
    }
    if (gpu_times_) gpu_time_mark(cmd, GPU_WORLD);
    record_dlaa(f);
    if (gpu_times_) gpu_time_mark(cmd, GPU_DLAA);
    ComposePush pc = compose_push(f);
    record_bloom(f, pc);
    // Light shafts: the visible sky around the sun, then smeared towards it
    // (timed with the bloom)
    const bool shafts = rays_strength_ > 0 && sun_light_ > 0;
    pc.effects[3] = shafts ? 1.0f : 0.0f;
    record_light_shafts(f, pc, shafts);
    if (gpu_times_) gpu_time_mark(cmd, GPU_BLOOM);
    record_diffusion(f, pc);
    if (gpu_times_) gpu_time_mark(cmd, GPU_DIFFUSION);
    record_exposure(f, pc);
    if (gpu_times_) gpu_time_mark(cmd, GPU_EXPOSURE);
    place_sights(f.lay, pc);
    record_compose(f, pc, target);
    if (gpu_times_) {
        gpu_time_mark(cmd, GPU_COMPOSE);
        gpu_pending_ = true;
    }
    repeat_frame_ = std::make_shared<Frame>(f);
    repeat_push_ = std::make_shared<ComposePush>(pc);
}

void R3DRenderer::record_repeat(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
    if (!repeat_frame_ || !repeat_push_ || extent.width != repeat_frame_->extent.width || extent.height != repeat_frame_->extent.height) {
        record(cmd, target, extent);
        return;
    }
    // Everything the composition reads is as the last record() left it,
    // with the pictures uploaded since
    flush_uploads(cmd);
    Frame f = *repeat_frame_;
    f.cmd = cmd;
    ComposePush pc = *repeat_push_;
    place_sights(f.lay, pc);
    record_compose(f, pc, target);
}

// The previous frame is done (one frame in flight): its times are added up
void R3DRenderer::gpu_time_report(uint32_t out_w, uint32_t out_h) {
    if (!gpu_times_ || !gpu_pending_) return;
    uint64_t t[GPU_MARKS];
    if (vkGetQueryPoolResults(dev_, gpu_times_, 0, GPU_MARKS, sizeof(t), t, 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;
    auto ms = [&](uint32_t from, uint32_t to) { return double(t[to] - t[from]) * timestamp_period_ * 1e-6; };
    double total = ms(GPU_START, GPU_COMPOSE);
    update_dynamic_scale(total);
    if (total > gpu_worst_ms_ && total < 1000.0) {
        char text[320];
        snprintf(text, sizeof(text),
                 "gpu %.1f ms: uploads %.1f rt build %.1f shadows %.1f 3D+AO %.1f DLAA %.1f bloom %.1f, %zu traced triangles",
                 total, ms(GPU_START, GPU_UPLOADS), ms(GPU_UPLOADS, GPU_RT), ms(GPU_RT, GPU_SHADOWS),
                 ms(GPU_SHADOWS, GPU_WORLD), ms(GPU_WORLD, GPU_DLAA), ms(GPU_DLAA, GPU_BLOOM),
                 rt_frame_ ? rt_.triangles() : size_t(0));
        std::lock_guard<std::mutex> lock(gpu_worst_mutex_);
        gpu_worst_ms_ = total;
        gpu_worst_ = text;
    }
    // Debugging aid: NICO_GPU_LOG=file, a line per image (the game frame being
    // drawn when it is read, one image later; ms: whole, traced structure, 3D,
    // occlusion, DLAA; polygons)
    static FILE* each = nico::env("NICO_GPU_LOG") ? fopen(nico::env("NICO_GPU_LOG"), "w") : nullptr;
    if (each)
        fprintf(each, "%llu %.2f %.2f %.2f %.2f %.2f %zu\n", (unsigned long long)(scene_ ? scene_->frame : 0), total,
                ms(GPU_UPLOADS, GPU_RT), ms(GPU_SHADOWS, GPU_AO_FROM) + ms(GPU_AO_TO, GPU_WORLD), ms(GPU_AO_FROM, GPU_AO_TO),
                ms(GPU_WORLD, GPU_DLAA), scene_ ? scene_->polygons : size_t(0));
    for (uint32_t i = 0; i < GPU_MARKS; i++) {
        const double pass = i ? ms(i - 1, i) : total;
        gpu_recent_[i] = gpu_recent_[i] == 0 ? pass : gpu_recent_[i] * 0.95 + pass * 0.05;
    }
    recent_w_ = out_w, recent_h_ = out_h;
    static const bool print = nico::env("NICO_GPU_TIME");
    if (!print) return;
    for (uint32_t i = 1; i < GPU_MARKS; i++) gpu_sum_[i] += ms(i - 1, i);
    gpu_sum_[0] += ms(GPU_START, GPU_COMPOSE);   // the whole frame
    if (++gpu_frames_ < 300) return;
    auto avg = [&](uint32_t i) { return gpu_sum_[i] / gpu_frames_; };
    // The 3D pass runs from the shadows to its end, around the occlusion
    double world = avg(GPU_AO_FROM) + avg(GPU_WORLD);
    printf("[gpu] ms/image %ux%u: total %.2f | uploads %.2f  rt build %.2f  shadows %.2f  3D %.2f  AO %.2f  "
           "DLAA %.2f  bloom %.2f  diffusion %.2f  exposure %.2f  compose %.2f  (%zu traced triangles)\n",
           out_w, out_h, avg(0), avg(GPU_UPLOADS), avg(GPU_RT), avg(GPU_SHADOWS), world, avg(GPU_AO_TO), avg(GPU_DLAA),
           avg(GPU_BLOOM), avg(GPU_DIFFUSION), avg(GPU_EXPOSURE), avg(GPU_COMPOSE),
           rt_frame_ ? rt_.triangles() : size_t(0));
    // ... and what the traced structure took: built anew for a new game
    // frame, refitted for an image between two, kept for one like the last;
    // and the CPU's share (sorting or moving its triangles)
    const R3DRayTracer::Work w = rt_.take_work();
    if (w.builds + w.refits + w.kept)
        printf("[gpu] rt: %u builds, %u refits, %u kept in %d images; CPU %.2f ms per image\n", w.builds, w.refits, w.kept, gpu_frames_,
               w.cpu_ms / double(w.builds + w.refits + w.kept));
    fflush(stdout);
    std::fill(std::begin(gpu_sum_), std::end(gpu_sum_), 0.0);
    gpu_frames_ = 0;
}

// Dynamic resolution: with DLAA / DLSS and a time between images to keep
// to. NICO_NO_DYNRES: debugging aid, always the full size
bool R3DRenderer::dynamic_resolution() const {
    static const bool off = nico::env("NICO_NO_DYNRES") != nullptr;
    return !off && gpu_budget_ms_ > 0.0f && dlaa_.dynamic_resolution() && motion_pass_;
}

// The share of the 3D drawn next, from the time the graphics card took for
// the last image (The Lost World's own, as it is). Near the end of the time
// there is (90% of it) down towards what should take 80%, at most 8% a step
// (a single slow image, the graphics card busy with something else for a
// moment, would otherwise send it straight to the smallest size for a dozen
// images); back up a step at a time once there is room, never to where the
// estimate is over 85%. The estimate: what does not change with the size
// (DLAA's own share, the traced structure, the composition: some 2 ms at
// 1440p, more as the picture shown grows: dyn_fixed_ms_) plus the rest as
// the pixels drawn. Never below 70% each way (half the pixels), nor below
// what DLSS takes (dyn_min_, record)
void R3DRenderer::update_dynamic_scale(double gpu_ms) {
    if (nico::env("NICO_DYNRES_SCALE")) return;   // (fixed: record)
    if (!dynamic_resolution() || gpu_ms <= 0.0 || gpu_ms > 200.0) return;
    const double budget = gpu_budget_ms_, fixed = dyn_fixed_ms_;
    const float MIN_SCALE = dyn_min_;
    double per_pixel = std::max(gpu_ms - fixed, 0.5) / (double(dyn_scale_) * dyn_scale_);   // at the full size
    auto estimate = [&](float s) { return fixed + per_pixel * s * s; };
    if (gpu_ms > 0.9 * budget) {
        float s = float(std::sqrt(std::max(0.8 * budget - fixed, 0.1) / per_pixel));
        dyn_scale_ = std::clamp(std::clamp(s, dyn_scale_ - 0.08f, dyn_scale_ - 0.02f), MIN_SCALE, 1.0f);
        dyn_calm_ = 0;
        return;
    }
    if (gpu_ms > 0.8 * budget) {
        dyn_calm_ = 0;
        return;
    }
    if (dyn_scale_ < 1.0f && ++dyn_calm_ >= 15) {
        float s = std::min(dyn_scale_ + 0.01f, 1.0f);
        if (estimate(s) < 0.85 * budget) dyn_scale_ = s;
    }
}

std::string R3DRenderer::recent_gpu() {
    const double* g = gpu_recent_;
    char text[400];
    snprintf(text, sizeof(text),
             "gpu ms/image %ux%u: total %.2f | uploads %.2f  rt build %.2f  shadows %.2f  3D %.2f  AO %.2f  DLAA %.2f  "
             "bloom %.2f  diffusion %.2f  exposure %.2f  compose %.2f  (%zu traced triangles)",
             recent_w_, recent_h_, g[0], g[GPU_UPLOADS], g[GPU_RT], g[GPU_SHADOWS], g[GPU_AO_FROM] + g[GPU_WORLD], g[GPU_AO_TO],
             g[GPU_DLAA], g[GPU_BLOOM], g[GPU_DIFFUSION], g[GPU_EXPOSURE], g[GPU_COMPOSE], rt_frame_ ? rt_.triangles() : size_t(0));
    return text;
}

std::string R3DRenderer::worst_gpu_frame() {
    std::lock_guard<std::mutex> lock(gpu_worst_mutex_);
    std::string text = gpu_worst_;
    gpu_worst_.clear();
    gpu_worst_ms_ = 0;
    return text;
}

void R3DRenderer::gpu_time_mark(VkCommandBuffer cmd, uint32_t index) {
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, gpu_times_, index);
}

void R3DRenderer::shutdown() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_);
    destroy_pipelines();
    for (Upload& u : uploads_) destroy_image(u.img), destroy_buffer(u.staging);
    uploads_.clear();
    free_spent();
    dlaa_.shutdown();
    rt_.shutdown();
    if (gpu_times_) vkDestroyQueryPool(dev_, gpu_times_, nullptr);
    for (Image* img : {&texture_ram_, &back_, &front_, &text_cells_, &sky_coords_, &sky_fields_, &color_, &color_ms_, &depth_, &motion_, &dlaa_out_, &alpha_out_, &alpha_history_,
                        &glow_, &glow_ms_, &bloom_a_, &bloom_b_, &bloom_c_, &depth_resolved_, &ao_, &ao_hist_[0], &ao_hist_[1], &ao_meta_[0], &ao_meta_[1], &shadow_map_, &exposure_, &diff_a_, &diff_b_, &rays_a_, &rays_b_, &blank_color_, &blank_depth_, &car_probe_})
        destroy_image(*img);
    for (Image& img : replacements_) destroy_image(img);
    for (auto& [slot, img] : overlay_images_) destroy_image(img);
    for (auto& [slot, img] : sight_images_) destroy_image(img);
    for (Buffer* b : {&texture_staging_, &layer_staging_, &vertices_, &atmosphere_uniform_}) destroy_buffer(*b);
}
