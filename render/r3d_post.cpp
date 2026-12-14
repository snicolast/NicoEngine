// The 3D renderer after the 3D (r3d_renderer.cpp): DLAA/DLSS, the HUD's
// place, the guns' sights, bloom, light shafts, diffusion, exposure and the
// composition with the 2D layers

#include "r3d_renderer_internal.h"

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
            f.draw(nico::profile::Pass::Bloom, 3);
            if (st.mode == 0 && sky_glow > 0) {
                // The sky as the composition shows it (the game's or its replacement,
                // with the fogs, minus what the 3D covers): its brightest part
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, compose_glow_);
                bind_compose_sets(cmd, compose_fx_inner_set_);   // (bloom_a_ being drawn: a stand-in for it)
                ComposePush gp = reduced(pc, *st.to);
                gp.sky[1] = sky_glow;   // glow mode
                vkCmdPushConstants(cmd, compose_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(gp), &gp);
                f.draw(nico::profile::Pass::Bloom, 3);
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
        f.draw(nico::profile::Pass::Shafts, 3);
        vkCmdEndRendering(cmd);
        transition(cmd, rays_a_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        // ... smeared towards the sun
        begin_quarter(cmd, rays_b_, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, rays_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bloom_layout_, 0, 1, &rays_set_, 0, nullptr);
        float rp[4] = {sun_uv_[0], sun_uv_[1], 0.5f * std::min(rays_strength_, 2.0f) * sun_light_, 0};
        vkCmdPushConstants(cmd, bloom_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rp), rp);
        f.draw(nico::profile::Pass::Shafts, 3);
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
        f.draw(nico::profile::Pass::Diffusion, 3);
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
            f.draw(nico::profile::Pass::Diffusion, 3);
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
        f.draw(nico::profile::Pass::Exposure, 3);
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
    f.draw(nico::profile::Pass::Compose, 3);
    vkCmdEndRendering(cmd);
}
