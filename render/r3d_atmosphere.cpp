// The 3D renderer's world around the scene (r3d_renderer.cpp): the camera's
// pose, the sun on drawn skies, the weather and the lightning, and the
// atmosphere's uniform every pass reads

#include "r3d_renderer_internal.h"
#include "shadow_history.h"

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
        pose_cut_ = !a.valid || !b.valid || dot(d, d) > 10.0f * 10.0f * metre_ * metre_ || dot(a.axes + 6, b.axes + 6) < 0.9f ||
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
void R3DRenderer::update_atmosphere(VkCommandBuffer cmd, const ScreenLayout& lay, uint32_t target_w, uint32_t target_h) {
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
    if (history_ && (!w || !scene_->instances)) history_->clear();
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
                    target[i] = haze_sky_ * sky + (1.0f - haze_sky_) * haze[i];
                }
        }
        for (int i = 0; i < 3; i++) target[i] += (weather_.sky[i] - target[i]) * overcast;   // a grey sky
        for (int i = 0; i < 3; i++) haze_color_[i] += 0.05f * (target[i] - haze_color_[i]);
        for (int i = 0; i < 3; i++) u.haze[i] = haze_color_[i];
        u.haze[3] = w->clear_air ? 0.0f : haze_strength_;
        u.range[1] = std::max(w->scenery_far, 50.0f);
        u.range[0] = haze_start_ * u.range[1];   // the tint starts past the near scenery
        u.haze_look[0] = haze_most_, u.haze_look[1] = 1.0f / haze_reach_, u.haze_look[2] = haze_backdrop_, u.haze_look[3] = haze_low_;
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
        // (nor where the game's ambient light is that of a place without
        // daylight, set_painted_shadows: all its roof would shade; fading, for a
        // light that comes and goes)
        const float daylight = shadow_daylight_ > 0 ? std::clamp((w_ambient - shadow_daylight_) * 10.0f, 0.0f, 1.0f) : 1.0f;
        shadow_frame_ = shadow_strength_ > 0 && u.sun[3] > 0 && u.view[0] != 0 && u.view[1] != 0 && !indoors && daylight > 0;
        if (history_ && !shadow_frame_) history_->clear();
        if (shadow_frame_ && scene_->instances && nico::sun_history::mode()!=nico::sun_history::Mode::Off) {
            try {
                if (!history_) history_=std::make_shared<nico::sun_history::History>();
                history_->update(*scene_, *w, scene_serial_, u.view, u.sun, shadow_range_, metre_, pose_cut_);
                history_cast_ = nico::sun_history::mode()==nico::sun_history::Mode::Cast && !history_->vertices.empty();
            } catch (const std::bad_alloc&) {
                history_.reset();
            }
        }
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
            float texel = size / float(shadow_map_.w);
            float cx = std::floor((lo[0] + hi[0]) * 0.5f / texel) * texel, cy = std::floor((lo[1] + hi[1]) * 0.5f / texel) * texel;
            float zmin = lo[2], zmax = hi[2] + 400.0f * metre_, zr = zmax - zmin;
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
            u.shadow[0] = std::min(shadow_strength_, 1.0f) * depth * daylight * (1.0f + (std::min(weather_.sun, 1.0f) - 1.0f) * outdoor_);
            u.shadow[1] = 1.0f / float(shadow_map_.w);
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
                u.rt[3] = dlaa_.ready() ? sampling_.rotation() : 0.0f;
            }
        }
        // (2: what lies on the surface behind it, as the tyre tracks on the
        // sand, is not softened, r3d.frag)
        u.soft[0] = soft_particles_ ? 2.0f : 0.0f;
        u.soft[1] = 2.0f * metre_;
        // The dust's own motion vectors where it is dense, from 30% to 50% opacity (r3d.frag)
        u.dust_mv[0] = 1.0f;
        u.dust_mv[1] = 0.3f;
        u.dust_mv[2] = 0.5f;
        // (whether the world's depth can be read by what is see-through: record_world's split)
        u.dust_mv[3] = soft_particles_ || ao_strength_ > 0 || rt_gi_ ? 1.0f : 0.0f;
        // Light in the game's fog, with the distance haze: strength, brighter
        // upwards, drifting banks
        if (w_fog > 0) {
            u.mist[0] = w->clear_air ? 0.0f : std::min(haze_strength_, 1.0f);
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
        u.sunlight[2] = r3d_sun_gains(*w, sun_, u.sunlight[0], u.sunlight[1], weather_.fog * outdoor_, weather_.overcast * outdoor_, metre_,
                                      painted_shadow_ > 0, shadow_daylight_ > 0 ? std::clamp((w->ambient - shadow_daylight_) * 10.0f, 0.0f, 1.0f) : 1.0f);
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
    u.hud_info[1] = !front_low_shown_ ? 0.0f : front_low_once_ ? 2.0f : 1.0f;
    u.hud_info[2] = front_low_across_ / float(SCREEN_W);
    u.open_sky[1] = fill_gaps_ ? 1.0f : 0.0f;
    // Surface relief: detail only where it can be seen (it costs two more texture reads)
    u.relief[0] = relief_;
    u.relief[1] = relief_reach_;
    u.world_look[0] = metre_, u.world_look[1] = painted_shadow_;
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
    // (a game of cars, set_actors_solid: its other cars, among the world's
    // models that move, take the fill as well)
    u.mirror[1] = actors_solid_ ? 1.0f : 0.0f;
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
    if (vk_->in_flight() == 1) {
        memcpy(atmosphere_uniform_.mapped, &u, sizeof(u));
        return;
    }
    // The picture before may still be reading its own: in the GPU's order, then
    static_assert(sizeof(u) <= 65536 && sizeof(u) % 4 == 0, "vkCmdUpdateBuffer");
    vkCmdUpdateBuffer(cmd, atmosphere_uniform_.buffer, 0, sizeof(u), &u);
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_UNIFORM_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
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
    GiTune t{1.0f, 2.0f, 30.0f * metre_};
    if (env) sscanf(env, "%f,%f,%f", &t.strength, &t.rays, &t.reach);
    return t;
}

// Its rays keep the same spread in every image. (Turned every image for DLAA
// to average, as the sun shadows' are, the cars flickered: four rays each,
// and what one of them brings back differs too much from image to image.)
// NICO_GI_TURN: debugging aid, turned all the same
float R3DRenderer::gi_turn() const {
    static const bool turning = nico::env("NICO_GI_TURN") != nullptr;
    return dlaa_.ready() && turning ? sampling_.rotation() : 0.0f;
}
