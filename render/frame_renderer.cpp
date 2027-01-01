#include "frame_renderer.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

#include "frame_scene.h"
#include "nico_game_api.h"
#include "screen_2d.h"

namespace nico {

namespace {
constexpr uint32_t NOTHING_BEHIND = 0xFF23272Du;   // where a frame has no picture behind its views (opaque)
constexpr uint32_t TEXTURE_SIDE = 2048;            // the texture memory the shaders read: the Model 3's

uint64_t picture_hash(const Image& image) {
    uint64_t h = 0xcbf29ce484222325ull;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001b3ull; };
    mix(uint64_t(image.w)), mix(uint64_t(image.h));
    // (a word at a time: the sheet is tens of megabytes)
    size_t i = 0;
    for (; i + 8 <= image.rgba.size(); i += 8) {
        uint64_t v;
        memcpy(&v, &image.rgba[i], 8);
        mix(v);
    }
    for (; i < image.rgba.size(); i++) mix(image.rgba[i]);
    return h ? h : 1;
}
}

bool Renderer::init(VkPresenter& presenter, int msaa, float max_aspect) {
    if (!r3d_.init(presenter, 1.0f, msaa, 8)) return false;
    max_aspect_ = max_aspect;
    r3d_.set_max_aspect(max_aspect);
    r3d_.set_pixel_aspect(1.0f);
    // (the ends of a frame's bands go out to the sides: show)
    r3d_.set_hud_edges(true);
    r3d_.set_hud_band(false);
    set_extras(Extras{});
    r3d_.set_interpolation(1.0f);
    r3d_.set_back_shift(0.0f, false);
    // (no drawn skies yet)
    text_cells_.assign(size_t(TEXT_ROW_TEXELS) * TEXT_ROWS, 0u);
    sky_coords_.assign(size_t(SKY_COORDS_W) * SKY_COORDS_H, 0u);
    return true;
}

// (a game asks for the weather by the same numbers as the presets)
static_assert(std::size(R3DWeather::NAMES) == NICO_WEATHER_STORM + 1 && NICO_WEATHER_SUNNY == 0);

void Renderer::set_game_weather(int weather) {
    if (weather == game_weather_) return;
    game_weather_ = weather;
    set_extras(extras_, look_);
}

void Renderer::set_extras(const Extras& extras, const Look& look) {
    extras_ = extras, look_ = look;
    const ExtraLevels l = levels_of(extras, look);
    r3d_.set_distance_haze(l.haze);
    r3d_.set_haze_look(l.haze_most, l.haze_start, l.haze_reach, l.haze_sky, l.haze_backdrop, l.haze_low);
    r3d_.set_bloom(l.bloom);
    r3d_.set_picture(l.saturation, l.gamma);
    r3d_.set_ambient_occlusion(draws_occlusion(extras, ray_queries()) ? 1.0f : l.occlusion);
    r3d_.set_sun(l.sun);
    r3d_.set_self_lit(l.self_lit);
    r3d_.set_hdr_tone(l.hdr_knee, l.hdr_least);
    r3d_.set_sky_glow(l.sky_glow);
    r3d_.set_contrast(l.contrast);
    r3d_.set_metre(l.metre);
    r3d_.set_shadow_look(l.shadow_depth, l.shadow_range, l.shadow_indoors);
    r3d_.set_painted_shadows(l.painted_shadow, l.shadow_daylight);
    r3d_.set_occlusion_look(l.ao_radius, l.ao_low, l.ao_high, l.ao_traced, l.ao_actors);
    r3d_.set_occlusion_reach(l.ao_share, l.ao_most, l.ao_traced_cap, l.ao_with_world);
    r3d_.set_relief(l.relief, l.relief_reach);
    r3d_.set_actors_solid(l.actors_solid);
    r3d_.set_alpha_through_dlaa(l.alpha_dlaa);
    r3d_.set_lamp_turns(l.lamp_turns);
    r3d_.set_ray_counts(l.ao_rays, l.shadow_rays);
    r3d_.set_shadows(l.shadows);
    r3d_.set_car_light(l.car_probes, l.car_shadows);
    r3d_.set_ray_tracing(l.ray_tracing);
    r3d_.set_soft_particles(l.soft);
    r3d_.set_hdr(l.hdr);
    r3d_.set_rim_light(l.rim);
    r3d_.set_modern_torch(l.torch);
    r3d_.set_night_sky(l.night_sky);
    r3d_.set_fixed_clouds(extras.fixed_clouds);
    r3d_.set_night_lights(l.night_lights);
    r3d_.set_dark_ahead(l.dark_ahead);
    r3d_.set_space_backdrop(l.space_backdrop);
    r3d_.set_space_look(l.space_look);
    r3d_.set_glow_light(l.glow_light);
    r3d_.set_glossy_black(l.glossy_black);
    r3d_.set_sand(l.sand);
    r3d_.set_fill_gaps(l.fill_gaps);
    r3d_.set_light_shafts(l.shafts ? 1.0f : 0.0f);
    // (weather 0: the game's, as it asks for one: set_game_weather; none, its
    // own light, R3DWeather::preset's default)
    r3d_.set_weather(R3DWeather::preset(l.weather > 0 ? l.weather - 1 : game_weather_));
    r3d_.set_rain(l.rain);
    r3d_.set_lightning(l.lightning);
    r3d_.set_reflections(l.reflections);
    r3d_.set_global_illumination(l.bounced);
    r3d_.set_sharpen(l.sharpen);
    r3d_.set_smooth_2d(l.smooth_2d);
    r3d_.set_fxaa(l.fxaa);
    // (the frame on screen too: a player who turns the shadows on in the pause menu)
    if (stand_sun(scene_, look_, stands_sun(extras_, look_))) r3d_.set_scene(&scene_);
}

void Renderer::add_images(std::vector<Image>&& images) {
    std::vector<Image> textures;
    for (Image& image : images) {
        if (image.use == Image::Use::Texture) {
            textures.push_back(std::move(image));
        } else if (image.use == Image::Use::Letters) {
            // (the same sheet again, from another source of the same game: the card has it)
            const uint64_t hash = picture_hash(image);
            if (hash != letters_ && image.w > 0 && image.h > 0 && image.rgba.size() >= size_t(image.w) * size_t(image.h) * 4) {
                r3d_.set_text_atlas(image.w, image.h, image.rgba);
                letters_ = hash;
            }
        } else if (image.slot && image.w > 0 && image.h > 0 && image.rgba.size() >= size_t(image.w) * size_t(image.h) * 4) {
            auto had = screen_.find(image.slot);
            if (had != screen_.end() && had->second.w == image.w && had->second.h == image.h && had->second.rgba == image.rgba) continue;
            slots_.forget(image.slot);   // (another picture under that number: sent when next placed)
            for (uint32_t& sky : sky_pictures_)
                if (sky == image.slot) sky = 0;
            screen_[image.slot] = std::move(image);
        }
    }
    if (!textures.empty()) r3d_.add_replacements(textures);
}

void Renderer::shutdown() {
    if (play_checked_)
        std::fprintf(stderr, "[direct scene] checked %llu scenes, mismatches %u\n",
                     static_cast<unsigned long long>(play_checked_), unsigned(play_failed_));
    texels_.reset();
    r3d_.shutdown();
}

void Renderer::show(const Frame& frame) {
    // (a game's drawn shadows: not under the ones the renderer traces)
    frame_to_scene(frame, scene_, !traces_shadows(extras_, ray_queries()), look_.shadow_daylight > 0);
    submit_scene(frame);
}

bool Renderer::show_game(const Frame& base, const Options& options, const Layout& layout) {
    static const int mode = [] {
        // (on unless told otherwise: only a player's program comes here)
        const char* value = std::getenv("NICO_R3D_DIRECT_SCENE");
        if (!value || !*value) return 1;
        return !std::strcmp(value, "check") ? 2 : !std::strcmp(value, "1") ? 1 : 0;
    }();
    if (!mode || play_failed_) return false;
    const bool drawn = !traces_shadows(extras_, ray_queries()), daylight = look_.shadow_daylight > 0;
    if (!play_to_scene(base, options, scene_, drawn, daylight)) return false;
    if (mode == 2) {
        Frame shown;
        to_show(base, options, layout, shown);
        shown.mesh = base.mesh;
        R3DScene reference;
        frame_to_scene(shown, reference, drawn, daylight);
        ++play_checked_;
        if (!same_play_geometry(scene_, reference)) {
            play_failed_ = true;
            std::fprintf(stderr, "[direct scene] mismatch at %llu, disabled\n",
                         static_cast<unsigned long long>(base.number));
            return false;
        }
    }
    submit_scene(base);
    return true;
}

void Renderer::submit_scene(const Frame& frame) {
    stand_sun(scene_, look_, stands_sun(extras_, look_));
    r3d_.set_scene(&scene_);
    int splits[3], rows[3];
    r3d_.set_hud_band(bands_to_splits(frame, splits, rows) || !scene_.hud_bands.empty());
    r3d_.set_hud_splits(splits, rows);
    // How the picture behind scrolled, once per frame of it, for its motion
    // between frames (set_between); a frame that does not say: nothing moves
    if (frame.behind_scroll != scroll_) {
        scroll_ = frame.behind_scroll;
        static const std::vector<int32_t> none(size_t(SCREEN_H) * 3, -1);
        const bool rows = scroll_ && scroll_->rows.size() >= size_t(SCREEN_H) * 3;
        r3d_.set_sky_rows(rows ? scroll_->number : 0, rows ? scroll_->rows.data() : none.data());
    }
    behind_moves_ = frame.behind_scroll ? frame.behind_moves : 0.0f;
    r3d_.set_back_turn(frame.behind_turn);
    if (frame.texels != texels_) {
        // Compare with the last snapshot staged here. The producer can
        // advance by several frames while this renderer is busy.
        const auto& next = frame.texels;
        if (next && next->w == TEXTURE_SIDE && next->h == TEXTURE_SIDE &&
            next->data.size() == size_t(TEXTURE_SIDE) * TEXTURE_SIDE) {
            r3d_.upload_texture_snapshot(next->data, texels_ ? &texels_->data : nullptr);
            texels_ = next;
        } else {
            texels_.reset();
        }
    }
    // The pictures the frame places: the ones the card has not, sent to a slot
    placed_.clear();
    for (const Placed& p : frame.placed) {
        if (screen_.count(p.image)) placed_.push_back(p.image);
        if (p.segments && screen_.count(p.segments)) placed_.push_back(p.segments);   // (a bar graph's segment map)
    }
    slots_.place(placed_, fresh_);
    for (const auto& [image, slot] : fresh_) {
        std::vector<Image> one(1);
        Image& kept = screen_[image];
        one[0] = std::move(kept);
        one[0].slot = slot;
        r3d_.add_overlays(one);
        kept = std::move(one[0]);
        kept.slot = image;
    }
    r3d_.set_overlay_brightness(frame.fade);
    sharp_to_cells(frame, [&](uint32_t image) { return slots_.slot_of(image); }, cells_);
    // The drawn skies' own pictures, each to its sky's slot
    bool new_skies = frame.skies != skies_;
    if (frame.skies)
        for (size_t k = 0; k < frame.skies->skies.size() && k < size_t(SKY_SLOTS); k++) {
            const uint32_t image = frame.skies->skies[k].image;
            auto kept = screen_.find(image);
            if (!image || sky_pictures_[k] == image || kept == screen_.end()) continue;
            std::vector<Image> one(1);
            one[0] = std::move(kept->second);
            one[0].slot = SKY_FIRST_SLOT + uint32_t(k);
            r3d_.add_sky_pictures(one);
            kept->second = std::move(one[0]);
            kept->second.slot = image;
            sky_pictures_[k] = image;
            new_skies = true;
        }
    // (a new frame of the game: the skies' step since the one before is
    // worked out again, if only to be none)
    // (the two planes of the picture over the views, where a HUD's ends go out from over one that stays)
    const bool planes = !frame.bands.empty() && frame.over_upper && frame.over_lower;
    const std::shared_ptr<const Picture>& over = planes ? frame.over_upper : frame.over;
    const std::shared_ptr<const Picture> lower = planes ? frame.over_lower : nullptr;
    if (!layers_sent_ || frame.behind != behind_ || over != over_ || lower != over_lower_ || cells_ != text_cells_ || new_skies ||
        frame.number != layers_number_) {
        behind_ = frame.behind, over_ = over, over_lower_ = lower;
        layers_number_ = frame.number;
        if (new_skies) {
            skies_ = frame.skies;
            fit_skies(skies_.get(), [&](int k) { return sky_pictures_[k] == skies_->skies[size_t(k)].image; }, sky_coords_);
        }
        text_cells_.swap(cells_);
        fit_behind(behind_.get(), NOTHING_BEHIND, back_);
        fit_over(over_.get(), front_);
        r3d_.set_text_cells(text_cells_.data());
        r3d_.set_sky_coords(sky_coords_.data());
        r3d_.set_layers(back_.data(), front_.data());
        if (lower) fit_over(lower.get(), front_low_);
        r3d_.set_front_low(lower ? front_low_.data() : nullptr, frame.over_lower_once, frame.over_lower_across);
        layers_sent_ = true;
    }
}

Layout Renderer::layout(float win_w, float win_h) const {
    ScreenLayout s = compute_layout(win_w, win_h, max_aspect_, 1.0f);
    return {s.view_w, s.scale, s.px_aspect, s.ox, s.oy, s.game_x0, s.hud_x};
}

}   // namespace nico
