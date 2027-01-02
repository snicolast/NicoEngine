// The sea drawn anew in the place of a game's own (the switch fx_water, for a
// game that asks for it). An arcade board draws its sea as a flat picture,
// with small see-through tiles of waves laid over it that overlap one another
// and the picture itself: which of them shows changes from pixel to pixel and
// from frame to frame, and it flickers. The game says which of its pictures
// is the sea (WaterRule, its game_scene.h); here all of that is taken out and
// one surface goes in its place: a mesh about the eye, finer the nearer, that
// rises and falls with waves of the height the game's had, out to the
// horizon. The renderer lights it (render/shaders/water.glsl): the sky and,
// with ray tracing, the scenery mirrored in it, the sun's glitter, foam on
// the crests and round what stands in it.
//
// Nothing is simulated: where the water is follows from the place and the
// frame's number, so a frame made again is the same, and so is where each
// point was in the frame before (Vertex::moved, which the pictures between
// two frames go by). A point of the mesh is a point of the world: as the eye
// goes on the mesh goes with it, and the waves do not.
//
// Two steps, as blasts.h: take() removes the game's sea (its triangles shrink
// to points, in place), give() adds the new one at the end of the frame, in a
// view of its own lit as the world.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <vector>

#include "nico_frame.h"
#include "water_waves.h"

namespace nico {

struct WaterRule {
    uint32_t texture = 0;   // the picture of the game's sea, which every piece of it has (0: none, the game's own stays)
    uint32_t plane = 0;     // the model of its flat part: the sea is where that is, and at its height
    float metre = 1;        // the world's units in one
    float rate = 60;        // the game's frames in a second
    // What the game leaves on its sea goes with the new one (these pictures of
    // it, 0: no more): foam that lies on it, spray and wakes that rise from it
    uint32_t lies[4] = {}, rises[4] = {};
    // Its colours (0xBBGGRR): the water itself, and the sky it mirrors by the horizon and overhead
    uint32_t deep = 0x47340C, low = 0xC89C80, high = 0xF8DEB6;
};

class Water {
public:
    // `changed`: triangles whose positions need rechecking (one flag each)
    void take(Frame& f, const WaterRule& rule, std::span<uint8_t> changed = {}) {
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        on_ = false;
        far_.clear();
        if (!rule.texture || !world || rule.metre <= 0 || rule.rate <= 0) {
            known_ = false;
            return;
        }
        rule_ = rule;
        const Camera c = camera_of(*world);
        // The game's flat sea: as high as its piece nearest the eye is (the
        // corners of one kilometres away are only so exact)
        float nearest = 0, level = 0;
        bool seen = false;
        for (const Model& m : f.models) {
            if (m.id != rule.plane || m.view >= f.views.size() || f.views[m.view].layer != world->layer) continue;
            on_ = true;
            const Range& r = m.opaque.count ? m.opaque : m.translucent;
            for (uint32_t i = r.first; i < r.end() && i < f.vertices.size(); i++) {
                const float* p = f.vertices[i].pos;
                const float d = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
                if (seen && d >= nearest) continue;
                float w[3];
                c.to_world(p, w);
                nearest = d, level = w[1], seen = true;
                fog_ = f.material(f.vertices[i]).fog;
            }
        }
        if (!on_) {
            known_ = false;
            return;
        }
        // (told a frame again, made another way: from the same one before)
        if (!known_ || f.number != number_) {
            const uint64_t gone = known_ && f.number > number_ ? f.number - number_ : 0;
            const bool on = gone && gone < 30 && together(now_, c);
            before_ = on ? now_ : c, now_ = c;
            step_ = gone < 30 ? float(gone) : 0;
            // (all of it out of the picture, and the board drew none of it: where it was)
            flat_ = seen || (flat_ && on);
            // (it is flat and does not rise: what it moves by is the board's rounding)
            level_before_ = level_;
            if (seen && on && std::fabs(level - level_) < 0.5f * rule.metre) level_ += std::clamp(0.05f * (level - level_), -0.01f * rule.metre, 0.01f * rule.metre);
            else if (seen) level_ = level_before_ = level;
            number_ = f.number, known_ = true;
        } else now_ = c;
        // (round and round: nothing of it is as large as the frame's number)
        const double loop = WATER_LOOP * double(rule.rate);
        clock_ = float(std::fmod(double(number_), loop) / double(rule.rate));
        fogged_ = seen;
        for (const Model& m : f.models)
            if (m.view < f.views.size() && f.views[m.view].layer == world->layer)
                for (const Range* r : {&m.opaque, &m.translucent}) remove(f, *r, changed);
        if (flat_) afloat(f, world->layer, changed);
    }

    // `wide`: how much wider than the game's screen the picture is. `whole`:
    // for a camera that leaves the game's, fine all round and not only where
    // the game's looks
    void give(Frame& f, float wide = 1, bool whole = false) {
        if (!on_) return;
        size_t last = f.views.size();
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        if (!world) return;
        for (size_t i = 0; i < f.views.size(); i++)
            if (f.views[i].layer == world->layer) last = i;
        View v = *world;
        v.role = View::Role::WithWorld;
        v.translucent = v.culled = Range{};
        v.source = NO_INDEX;
        Material m;
        m.flags = Material::InWorld | Material::CastsNoShadow | Material::with(Material::Surface::Water);
        m.texture = packed(rule_.low) | packed(rule_.high) << 16;
        m.fog = fog_;
        m.specular = step_ / rule_.rate;   // (how long ago the frame before was)
        f.materials.push_back(m);
        material_ = uint32_t(f.materials.size() - 1);
        color_ = 0xFF000000u | rule_.deep;
        for (int k = 0; k < 3; k++) up_[k] = now_.axes[3 + k];
        corners_.clear();
        if (flat_) mesh(*world, wide, whole);
        v.opaque = {uint32_t(f.vertices.size()), uint32_t(corners_.size() + far_.size())};
        // (the frame's storage goes round: to grow it copies all of it, so never by as much as this needs)
        if (const size_t need = f.vertices.size() + v.opaque.count; f.vertices.capacity() < need) f.vertices.reserve(need + need / 4);
        for (const uint32_t c : corners_) f.vertices.push_back(points_[c].at);
        for (const Vertex& x : far_) {
            Vertex& y = f.vertices.emplace_back(x);
            y.material = material_, y.color = color_, y.shade = clock_;
            std::copy_n(up_, 3, y.normal);
        }
        f.views.insert(f.views.begin() + ptrdiff_t(last) + 1, v);
        for (Model& o : f.models)
            if (o.view > last) o.view++;
        if (f.starfield > last + 1) f.starfield++;
    }

    bool on() const { return on_; }
    float level() const { return level_; }   // of the game's flat sea, in the world's units

    // How high the water is over the middle of its waves at a place of the
    // world and a moment (metres and seconds), seen from `away` metres: a wave
    // too short for the mesh there is left to the light on it
    static float height(float x, float z, float seconds, float away) { return heights(x, z, seconds, 0, away).now; }
    // And `step` seconds before too, for little more than the one
    struct Heights {
        float now = 0, before = 0;
    };
    static Heights heights(float x, float z, float seconds, float step, float away) {
        Heights h;
        const float round = seconds / float(WATER_LOOP), back = step / float(WATER_LOOP);
        for (const Wave& w : WAVES) {
            const float t = std::clamp((away / w.length - 4) / 5, 0.0f, 1.0f), left = 1 - t * t * (3 - 2 * t);
            if (left <= 0) continue;
            const float on = (w.x * x + w.z * z) / w.length, along = (w.x * z - w.z * x) / w.length;
            const float group = 1 + float(WATER_GROUP) * sine(on / float(WATER_GROUP_LONG) + along / float(WATER_GROUP_WIDE) - w.groups * round);
            const float high = left * w.height * group, phase = on + float(WATER_BEND) * sine(along / float(WATER_BEND_LONG)) - w.times * round;
            h.now += high * (2 * up_to_one(sine(phase)) - float(WATER_MEAN));
            // (the group, slow as it is, as it is now)
            if (step > 0) h.before += high * (2 * up_to_one(sine(phase + w.times * back)) - float(WATER_MEAN));
        }
        if (step <= 0) h.before = h.now;
        return h;
    }

private:
    struct Wave {
        float x, z, length, height, times, groups;
    };
#define NICO_WATER_WAVE(x, z, length, height, times) {float(x), float(z), float(length), float(height), float(times), float(int((times) / (2 * WATER_GROUP_LONG) + 0.5))},
    static constexpr Wave WAVES[] = {WATER_WAVES(NICO_WATER_WAVE)};
#undef NICO_WATER_WAVE
    // The sine of so many turns, and e^(s - 1) from -1 to 1: to a thousandth,
    // many times a point and thousands of points a frame
    static float sine(float turns) {
        const float u = 2 * (turns - std::floor(turns)) - 1, y = -4 * u * (1 - std::fabs(u));
        return y * (0.775f + 0.225f * std::fabs(y));
    }
    static float up_to_one(float s) { return 0.36787944f * (1 + s * (1 + s * (0.5f + s * (0.16666667f + s * (0.04166667f + s * 0.00953f))))); }
    struct Camera {
        float axes[9], eye[3];
        void to_world(const float* p, float* w) const {
            for (int k = 0; k < 3; k++) w[k] = eye[k] + p[0] * axes[3 * k] + p[1] * axes[3 * k + 1] + p[2] * axes[3 * k + 2];
        }
        void to_view(const float* w, float* p) const {
            const float d[3] = {w[0] - eye[0], w[1] - eye[1], w[2] - eye[2]};
            for (int k = 0; k < 3; k++) p[k] = d[0] * axes[k] + d[1] * axes[3 + k] + d[2] * axes[6 + k];
        }
    };
    static Camera camera_of(const View& v) {
        Camera c;
        memcpy(c.axes, v.world_axes, sizeof(c.axes)), memcpy(c.eye, v.eye, sizeof(c.eye));
        if (c.axes[3] * c.axes[3] + c.axes[4] * c.axes[4] + c.axes[5] * c.axes[5] < 0.25f) {   // (axes not known: the camera's own)
            const float own[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            memcpy(c.axes, own, sizeof(own)), memset(c.eye, 0, sizeof(c.eye));
        }
        return c;
    }
    // Whether the camera went from one to the other, and did not cut to it
    bool together(const Camera& a, const Camera& b) const {
        float went = 0, turn = 0;
        for (int k = 0; k < 3; k++) went += (a.eye[k] - b.eye[k]) * (a.eye[k] - b.eye[k]), turn += a.axes[6 + k] * b.axes[6 + k];
        return went < 400 * rule_.metre * rule_.metre && turn > 0.8f;
    }
    static uint32_t packed(uint32_t c) { return (c & 0xFF) >> 3 << 11 | (c >> 8 & 0xFF) >> 2 << 5 | (c >> 16 & 0xFF) >> 3; }

    // The game's own sea out of the frame: its triangles at one point. What
    // is not level of it (a band that rises at the horizon and hides the
    // foot of what stands there) is drawn as the new sea is, where it was
    void remove(Frame& f, const Range& r, std::span<uint8_t> changed) {
        const uint32_t end = uint32_t(std::min<size_t>(r.end(), f.vertices.size()));
        auto sea = [&](uint32_t i) {
            const Material& m = f.material(f.vertices[i]);
            return m.is(Material::Textured) && m.texture == rule_.texture;
        };
        if (r.first + 3 > end || (!sea(r.first) && !sea(end - 3))) return;   // (a model is all of it, or none: few have any)
        for (uint32_t i = r.first; i + 2 < end; i += 3) {
            if (!sea(i)) continue;
            if (!fogged_) fog_ = f.material(f.vertices[i]).fog, fogged_ = true;
            float w[3][3], low = 1e30f, high = -1e30f;
            for (uint32_t k = 0; k < 3; k++) now_.to_world(f.vertices[i + k].pos, w[k]), low = std::min(low, w[k][1]), high = std::max(high, w[k][1]);
            if (high - low > 20 * rule_.metre && !twice(f, i))
                for (uint32_t k = 0; k < 3; k++) {
                    Vertex& x = far_.emplace_back(f.vertices[i + k]);
                    x.uv[0] = w[k][0] / rule_.metre, x.uv[1] = w[k][2] / rule_.metre;
                    x.source = NO_INDEX;
                    // (it stands still; a game tells a piece of it from the frame before's only now and then)
                    float was[3];
                    before_.to_view(w[k], was);
                    for (int n = 0; n < 3; n++) x.moved[n] = x.pos[n] - was[n];
                }
            for (uint32_t k = i + 1; k < i + 3; k++) memcpy(f.vertices[k].pos, f.vertices[i].pos, 12), memcpy(f.vertices[k].moved, f.vertices[i].moved, 12);
            if (i / 3 < changed.size()) changed[i / 3] = 1;
        }
    }
    // What the game leaves on its sea, put on the new one: foam that lies on
    // it laid on its waves, spray and wakes lifted by them (the nearer the
    // water the more: what flew up is the air's)
    void afloat(Frame& f, int layer, std::span<uint8_t> changed) {
        kinds_.assign(f.materials.size(), 0);
        bool any = false;
        for (size_t i = 0; i < f.materials.size(); i++) {
            const Material& m = f.materials[i];
            if (!m.is(Material::Textured) || !m.texture) continue;
            if (std::ranges::find(rule_.lies, m.texture) != std::end(rule_.lies)) kinds_[i] = 1, any = true;
            else if (std::ranges::find(rule_.rises, m.texture) != std::end(rule_.rises)) kinds_[i] = 2, any = true;
        }
        if (!any) return;
        const float metre = rule_.metre, step = step_ / rule_.rate;
        auto kind_of = [&](uint32_t i) -> uint8_t { return f.vertices[i].material < kinds_.size() ? kinds_[f.vertices[i].material] : uint8_t(0); };
        auto place = [&](const Range& r) {
            const uint32_t end = uint32_t(std::min<size_t>(r.end(), f.vertices.size()));
            if (r.first + 3 > end || (!kind_of(r.first) && !kind_of(end - 3))) return;   // (few models have any: as in remove)
            for (uint32_t i = r.first; i + 2 < end; i += 3) {
                const uint8_t kind = kind_of(i);
                if (!kind) continue;
                float w[3][3], low = 1e30f, high = -1e30f;
                for (uint32_t k = 0; k < 3; k++) now_.to_world(f.vertices[i + k].pos, w[k]), low = std::min(low, w[k][1] - level_), high = std::max(high, w[k][1] - level_);
                if (low < -metre || low > (kind == 1 ? 2 : 6) * metre || (kind == 1 && high > 2 * metre)) continue;   // (not of the sea)
                for (uint32_t k = 0; k < 3; k++) {
                    Vertex& x = f.vertices[i + k];
                    const float away = std::sqrt(x.pos[0] * x.pos[0] + x.pos[1] * x.pos[1] + x.pos[2] * x.pos[2]) / metre;
                    const float up = (w[k][1] - level_) / metre, over = float(WATER_OVER);
                    const auto [rise, rose] = heights(w[k][0] / metre, w[k][2] / metre, clock_, step, away);
                    float to, was;
                    // (a little over it, as the two are cut in triangles each its own way)
                    if (kind == 1) to = over + rise + 0.05f + 0.002f * away - up, was = to - rise + rose;
                    else {
                        const float share = std::clamp((6 - up) / 3, 0.0f, 1.0f);
                        to = share * (over + rise - ROOT), was = share * (over + rose - ROOT);
                    }
                    for (int n = 0; n < 3; n++) {
                        x.pos[n] += to * metre * now_.axes[3 + n];
                        x.moved[n] += to * metre * now_.axes[3 + n] - was * metre * before_.axes[3 + n];
                    }
                }
                if (i / 3 < changed.size()) changed[i / 3] = 1;
            }
        };
        for (const Model& m : f.models)
            if (m.view < f.views.size() && f.views[m.view].layer == layer) place(m.opaque), place(m.translucent);
    }
    // (a board draws a see-through picture in two goes, its solid texels and the others: one of them will do)
    bool twice(const Frame& f, uint32_t i) const {
        for (size_t k = 0; k + 2 < far_.size(); k += 3)
            if (!memcmp(far_[k].pos, f.vertices[i].pos, 12) && !memcmp(far_[k + 1].pos, f.vertices[i + 1].pos, 12) && !memcmp(far_[k + 2].pos, f.vertices[i + 2].pos, 12)) return true;
        return false;
    }

    // ---- The mesh: rings about the point under the eye, each cut in
    // sectors of the world's own directions. A ring is as deep as a share of
    // its distance, so a piece of it is about as large in the picture wherever
    // it is; past the last waves the rings grow quickly to the horizon
    static constexpr int SECTORS = 128, AROUND = 8, ALONG = 6;   // (and how many of each to a block)
    static constexpr float ROOT = 0.4f;                          // metres over the game's flat sea its spray and wakes start at
    static constexpr float SHORE = 260, HORIZON = 3000;          // metres: no wave lifts the mesh past the first; where it ends
    struct Point {
        Vertex at;
        bool made = false;
    };
    void mesh(const View& world, float wide, bool whole) {
        const float metre = rule_.metre, high = std::max(std::fabs(now_.eye[1] - level_) / metre - float(WATER_OVER), 1.0f);
        rings_.clear();
        for (float r = 0; r < HORIZON;) {
            rings_.push_back(r);
            const float away = std::sqrt(r * r + high * high);
            r += r > SHORE ? r * 0.5f : std::max((away < 40 ? 0.05f : 0.08f) * away, 0.6f);
        }
        while ((rings_.size() - 1) % ALONG) rings_.push_back(rings_.back() * 1.2f);
        points_.assign(rings_.size() * SECTORS, Point{});
        // What the picture shows, and a little more (the eye turns between two frames)
        const float across = world.lens[0] != 0 ? std::max(wide, 1.0f) * 1.15f / std::fabs(world.lens[0]) : 4, down = world.lens[1] != 0 ? 1.15f / std::fabs(world.lens[1]) : 4;
        const float off[2] = {world.lens[0] != 0 ? world.lens[2] / world.lens[0] : 0, world.lens[1] != 0 ? world.lens[3] / world.lens[1] : 0};
        auto shown = [&](int ring, int sector) {
            int out[5] = {};
            for (int k = 0; k < 8; k++) {
                const float* to = WAY[((sector + (k & 1) * AROUND) % SECTORS)];
                // (the block's far side is a chord: a little farther out, to hold its arc)
                const float r = rings_[size_t(ring + (k >> 1 & 1) * ALONG)] * (k & 2 ? 1.02f : 1.0f);
                float w[3] = {now_.eye[0] + to[0] * r * metre, level_ + (k & 4 ? 1.6f : -0.2f) * metre, now_.eye[2] + to[1] * r * metre}, p[3];
                now_.to_view(w, p);
                const float z = -p[2], x = p[0] - off[0] * z, y = p[1] - off[1] * z;
                out[0] += z < 0, out[1] += x > across * z, out[2] += x < -across * z, out[3] += y > down * z, out[4] += y < -down * z;
            }
            return std::none_of(std::begin(out), std::end(out), [](int n) { return n == 8; });
        };
        for (int ring = 0; ring + ALONG < int(rings_.size()); ring += ALONG)
            for (int sector = 0; sector < SECTORS; sector += AROUND) {
                // (a block out of the picture is one piece, for a tool that looks from elsewhere)
                const int around = whole || shown(ring, sector) ? 1 : AROUND, along = around == 1 ? 1 : ALONG;
                for (int a = 0; a < ALONG; a += along)
                    for (int s = 0; s < AROUND; s += around) {
                        const uint32_t p[4] = {point(ring + a, sector + s), point(ring + a, sector + s + around), point(ring + a + along, sector + s + around),
                                               point(ring + a + along, sector + s)};
                        if (ring + a > 0)   // (at the middle the other one is all of it)
                            for (int k : {0, 1, 2}) corners_.push_back(p[k]);
                        for (int k : {0, 2, 3}) corners_.push_back(p[k]);
                    }
            }
    }
    // Which of the points it is, made when first asked for
    uint32_t point(int ring, int sector) {
        sector %= SECTORS;
        const uint32_t which = uint32_t(ring * SECTORS + sector);
        Point& p = points_[which];
        if (p.made) return which;
        p.made = true;
        const float metre = rule_.metre, r = rings_[size_t(ring)], *to = WAY[sector];
        const float x = now_.eye[0] / metre + to[0] * r, z = now_.eye[2] / metre + to[1] * r, up = now_.eye[1] - level_;
        const float away = std::sqrt(r * r + up * up / (metre * metre)), step = step_ / rule_.rate;
        const float over = float(WATER_OVER);
        const Heights h = heights(x, z, clock_, step, away);
        float w[3] = {x * metre, level_ + (over + h.now) * metre, z * metre}, was[3];
        now_.to_view(w, p.at.pos);
        w[1] = level_before_ + (over + h.before) * metre;
        before_.to_view(w, was);
        for (int k = 0; k < 3; k++) p.at.moved[k] = p.at.pos[k] - was[k], p.at.normal[k] = up_[k];
        p.at.uv[0] = x, p.at.uv[1] = z;
        p.at.color = color_, p.at.shade = clock_, p.at.material = material_;
        return which;
    }
    struct Ways {
        float at[SECTORS][2];
        Ways() {
            for (int k = 0; k < SECTORS; k++) {
                const float a = 6.2831853f * float(k) / float(SECTORS);
                at[k][0] = std::cos(a), at[k][1] = std::sin(a);
            }
        }
        const float* operator[](int k) const { return at[k]; }
    };
    inline static const Ways WAY;

    WaterRule rule_;
    bool on_ = false, known_ = false;
    bool flat_ = false;     // whether how high it is is known
    bool fogged_ = false;   // and its fog, this frame
    uint64_t number_ = 0;
    Camera now_{}, before_{};
    float step_ = 0;   // the frames since the one before
    float level_ = 0, level_before_ = 0, fog_ = 0, clock_ = 0;
    float up_[3] = {0, 1, 0};
    uint32_t material_ = 0, color_ = 0;
    std::vector<uint8_t> kinds_;
    std::vector<float> rings_;
    std::vector<Point> points_;
    std::vector<uint32_t> corners_;   // the mesh's triangles, as points of it
    std::vector<Vertex> far_;
};

}   // namespace nico
