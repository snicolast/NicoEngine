// The 3D renderer's passes over the world (r3d_renderer.cpp): the sky's
// fields, the traced rays' structures, the shadow map, the cars' light
// probes, the world itself, its depth and what is see-through

#include "r3d_renderer_internal.h"
#include "shadow_history.h"

// How far the clouds of the drawn skies have drifted (sky_procedural.glsl):
// with the time since the first picture, whatever the game is at
static float clouds_drift() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count() * 0.005f;
}

// The panorama stores only the clouds. The composition still applies the
// game's scroll, sky colours, fades and light to it every frame.
void R3DRenderer::record_sky_fields(const Frame& f) {
    if (!sky_drawn_ && night_level_ < 0.004f && !(scene_ && scene_->open_sky)) return;
    const float drift = fixed_clouds_ ? 0.0f : clouds_drift();
    const auto [y0, rows] = sky_update_.next(sky_fields_.h, fixed_clouds_, drift);
    if (!rows) return;
    VkCommandBuffer cmd = f.cmd;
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
    f.draw(nico::profile::Pass::Sky, 3);
    vkCmdEndRendering(cmd);
    transition(cmd, sky_fields_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// Ray tracing: this image's world into the acceleration structure the 3D pass
// traces the sun shadows through. Before anything binds the 3D pass's
// descriptors, which may have to point at a new cut-out buffer
void R3DRenderer::record_ray_tracing(const Frame& f) {
    if (!rt_frame_ || !rt_world_) return;
    // the high level too: the cars' reflections (r3d.frag) see the canopies and roofs
    rt_.prepare(*scene_, scene_serial_, *rt_world_, interp_, shadow_up_, shadow_height_, 35.0f * metre_, true, actors_solid_,
                history_cast_ ? std::span<const R3DVertex>(history_->vertices) : std::span<const R3DVertex>());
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
    if (f.profile) f.profile->rt = rt_.upload_bytes();
    rt_.record(f.cmd);
    history_ray_ = history_cast_ && rt_.history_triangles() != 0;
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
        sr.renderArea = {{0, 0}, {shadow_map_.w, shadow_map_.h}};
        sr.layerCount = 1;
        sr.colorAttachmentCount = 1;
        sr.pColorAttachments = &none;
        sr.pDepthAttachment = &sd;
        vkCmdBeginRendering(cmd, &sr);
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &f.vertex_buffer, &zero);
        bind_r3d_sets(cmd, r3d_aux_shadow_set_, f.rigid_set);   // (the shadow map being drawn: a stand-in for it)
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, f.rigid_set ? rigid_.shadow : shadow_);
        VkViewport sv{0, 0, float(shadow_map_.w), float(shadow_map_.h), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &sv);
        VkRect2D ss{{0, 0}, {shadow_map_.w, shadow_map_.h}};
        vkCmdSetScissor(cmd, 0, 1, &ss);
        // The world, with what is drawn beside it in views of its own
        // (R3DViewport::casts). The cars drawn in viewports of their own (CAR: the player's,
        // the rivals near it) do not cast here: without ray tracing their shadow
        // is the game's own dark patch under each car, as in the arcade
        // (NICO_CAR_SHADOWMAP=1 casts them as well, to compare)
        static const bool cars = nico::env("NICO_CAR_SHADOWMAP") && atoi(nico::env("NICO_CAR_SHADOWMAP")) == 1;
        for (const R3DViewport& v : scene_->viewports) {
            if (!v.opaque_count || size_t(v.opaque_first) >= scene_->vertices.size()) continue;
            bool car = !v.casts && cars && (scene_->vertices[v.opaque_first].flags & R3D_CAR);
            if (!v.casts && !car) continue;
            ViewportPush pc{};
            memcpy(pc.proj, shadow_matrix_, 64);
            pc.params[3] = before;
            pc.quality[0] = 1.0f;   // opaque rules (alpha test), no MSAA coverage
            pc.quality[1] = aniso_;
            pc.quality[3] = interp_;   // sun.w = 0: no lighting, so no shadow lookup while drawing it
            // Shadow pass marker, and only casters up to this height above the ground
            for (int i = 0; i < 3; i++) pc.sun[i] = shadow_up_[i];
            pc.fog_color[0] = shadow_height_;
            pc.fog_color[1] = 35.0f * metre_;
            pc.fog_color[3] = -1.0f;
            vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof(pc), &pc);
            f.draw(nico::profile::Pass::Shadow, v.opaque_count, v.opaque_first);
            // (their back faces too: shadowmap_backs, r3d_uploads.cpp)
            if (v.casts && v.back_count && size_t(v.back_first) + v.back_count <= backs_uploaded_)
                f.draw(nico::profile::Pass::Shadow, v.back_count, uint32_t(vcount + v.back_first));
            // Keep the camera stream, resident geometry and rain offsets intact.
            Buffer& history_buffer = history_buffer_[vk_->slot()];
            if (v.world && history_cast_ &&
                (history_buffer.buffer || create_buffer(history_buffer,
                     sizeof(R3DVertex)*nico::sun_history::History::max_vertices,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT))) {
                const auto& held=history_->vertices;
                memcpy(history_buffer.mapped,held.data(),held.size()*sizeof(R3DVertex));
                if (f.rigid_set) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow_);
                vkCmdBindVertexBuffers(cmd,0,1,&history_buffer.buffer,&zero);
                f.draw(nico::profile::Pass::Shadow,uint32_t(held.size()));
                history_map_ = true;
                if (f.rigid_set) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, rigid_.shadow);
                vkCmdBindVertexBuffers(cmd,0,1,&f.vertex_buffer,&zero);
            }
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
    f.draw(nico::profile::Pass::Probe, 3);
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
    ri.pStencilAttachment = &da;   // the same image (the cars' patch: blob_pipe)
    vkCmdBeginRendering(cmd, &ri);

    if (vcount) {
        const auto opaque_pipe = f.rigid_set ? rigid_.opaque : opaque_;
        const auto prepass_pipe = f.rigid_set ? rigid_.prepass : opaque_prepass_;
        const auto shaded_pipe = f.rigid_set ? rigid_.shaded : opaque_shaded_;
        const auto translucent_pipe = f.rigid_set ? rigid_.translucent : translucent_;
        const auto depth_pipe = f.rigid_set ? rigid_.depth : trans_depth_;
        const auto blob_pipe = f.rigid_set ? rigid_.blob : blob_;
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &f.vertex_buffer, &zero);
        bind_r3d_sets(cmd, r3d_aux_opaque_set_, f.rigid_set);   // (the world depth is not readable yet: a stand-in)
        float sx = float(out_w) / lay.view_w, sy = float(out_h) / SCREEN_H;
        float widen = lay.view_w / SCREEN_W;
        const auto& vps = scene_->viewports;
        // The opaque surfaces' depth drawn first (prepass_pipe), unless
        // NICO_DEPTH_PREPASS=0 (debugging aid: every surface shaded as it
        // comes, as before)
        static const char* prepass_env = nico::env("NICO_DEPTH_PREPASS");
        const bool prepass = prepass_pipe && shaded_pipe && !(prepass_env && atoi(prepass_env) == 0);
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
                return split && world_here && v.with_world && (v.water || (!ao_with_world_ && !in_space));
            };
            // The smoke and the explosions of a view beside the world go in
            // after the occlusion too: it took each of their solid texels for
            // a thing of its own, and their middle came out full of black dots
            auto has_effects = [&](const R3DViewport& v) {
                const size_t end = std::min<size_t>(size_t(v.trans_first) + v.trans_count, scene_->vertices.size());
                for (size_t a = v.trans_first; a < end; a += 3)   // (they are in both lists: this one draws their see-through texels)
                    if (r3d_beside_effect(scene_->vertices[a].flags)) return true;
                return false;
            };
            uint64_t effects_after = 0;   // a bit for each of these views
            bool any_deferred = false;
            for (size_t k = i; k < j; k++) {
                any_deferred |= deferred(vps[k]);
                if (ao_on && world_here && k - i < 64 && vps[k].with_world && !deferred(vps[k]) && has_effects(vps[k])) effects_after |= 1ull << (k - i);
            }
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
                    vkCmdBindVertexBuffers(cmd, 0, 1, &f.vertex_buffer, &zero);
                    bind_r3d_sets(cmd, r3d_aux_set_, f.rigid_set);   // now with the world depth
                }
                if (step == 1 && !any_deferred && !effects_after) continue;
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass == 0 ? opaque_pipe : translucent_pipe);
                for (size_t k = i; k < j; k++) {
                    const R3DViewport& v = vps[k];
                    const bool after = step < 2 && k - i < 64 && (effects_after >> (k - i) & 1);
                    if (step < 2 && !after && (step == 1) != deferred(v)) continue;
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
                    pc.quality[1] = !after ? aniso_ : step == 0 ? -1.0f - aniso_ : -1001.0f - aniso_;   // (r3d.vert's never_drawn)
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
                    // its own (blob_pipe: blended once at each pixel, no depth first)
                    const std::vector<R3DVertex>& vs = scene_->vertices;
                    auto is_blob = [&](uint32_t i) {
                        const R3DVertex& x = vs[i];
                        return (x.flags & (R3D_WORLD | R3D_LUMINOUS | R3D_TEXTURED)) == (R3D_WORLD | R3D_LUMINOUS) &&
                               (x.color & 0x00FFFFFFu) == 0 && (x.color >> 24) < 255;
                    };
                    auto draw_runs = [&](VkPipeline other, VkPipeline blob, nico::profile::Pass kind) {
                        if (!v.world) {
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, other);
                            f.draw(kind, count, v.trans_first);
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
                                f.draw(here ? nico::profile::Pass::Blob : kind, b - a, a);
                            }
                            a = b;
                        }
                    };
                    if (pass == 1) {
                        ViewportPush pd = pc;
                        pd.quality[0] = -1000.0f;
                        vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                           0, sizeof(pd), &pd);
                        draw_runs(depth_pipe, VK_NULL_HANDLE, nico::profile::Pass::TransDepth);
                        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, translucent_pipe);
                    }
                    vkCmdPushConstants(cmd, r3d_layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                       sizeof(pc), &pc);
                    if (pass == 0) {
                        if (prepass) {   // its depth, then its colour where that depth is its own
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, prepass_pipe);
                            f.draw(nico::profile::Pass::OpaqueDepth, count, v.opaque_first);
                            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shaded_pipe);
                        }
                        f.draw(nico::profile::Pass::Opaque, count, v.opaque_first);
                        continue;
                    }
                    draw_runs(translucent_pipe, blob_pipe, nico::profile::Pass::Trans);
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, translucent_pipe);
                    // Our rain falls among the world's see-through surfaces
                    if (rain_here)
                        f.draw(nico::profile::Pass::Rain, uint32_t(rain_vertices_.size()), uint32_t(f.vcount + backs_uploaded_));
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
        f.draw(nico::profile::Pass::AO, 3);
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
        f.draw(nico::profile::Pass::AO, 3);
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
    f.draw(nico::profile::Pass::Alpha, 3);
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
