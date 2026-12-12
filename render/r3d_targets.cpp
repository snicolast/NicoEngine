// The 3D renderer's antialiasing (MSAA, DLAA and DLSS, changed while
// running) and the images it draws into (r3d_renderer.cpp)

#include "r3d_renderer_internal.h"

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
