// Which of the world's things cast the sun's shadow, told once for each thing.
//
// The renderer leaves out of the shadows whatever begins higher than 35 m over
// the ground round the camera (a canopy, a roof or a cloud over everything
// would put the whole picture in the dark). That ground is an estimate, and
// under a camera that flies it goes up and down with every roof and gully
// below, so in a city, where the upper part of a tower begins at just about
// that height, whole shadows came and went.
//
// Here each model that a game places in its world is judged when it is first
// seen, against the lowest ground of the last two seconds, and it keeps what
// it was told for as long as it is there: it casts a shadow, all of it, or it
// casts none. A thing is known by its model and where it is, so one that
// moves is followed. Small things that move (people, cars, machines) always
// cast one, however high they are: they never darken more than their own spot.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "nico_frame.h"

namespace nico {

// What a game says of its own world
struct CasterRule {
    float metre = 0;     // the world's units in one. 0: nothing is judged, the renderer goes by the height alone
    float under = 35;    // a thing casts a shadow if it begins less than this many metres over the ground
    // A roof the player comes to, far over the streets: the model (Model::id)
    // whose top it is. What stands on it, and its own block, cast their
    // shadows on it, `about` metres round its middle
    uint32_t roof = 0;
    float about = 40;
};

class SteadyCasters {
public:
    // Called with every frame, in order, once its models and materials are there
    void apply(Frame& f, const CasterRule& rule) {
        static const bool off = [] {
            const char* v = std::getenv("NICO_STEADY_CASTERS");   // (0: by the height alone, to compare)
            return v && !std::strcmp(v, "0");
        }();
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        if (off || !world || !(rule.metre > 0)) {
            forget();
            return;
        }
        follow_ground(f, *world, rule.metre);
        if (rule.roof) find_roof(f, *world, rule);
        const float limit = RENDERER_LIMIT * rule.metre, near_it = rule.metre;
        plain_.assign(f.materials.size(), NO_INDEX);
        dark_.assign(f.materials.size(), NO_INDEX);
        for (const Model& m : f.models) {
            if (m.view >= f.views.size() || m.opaque.count + m.culled.count == 0) continue;
            const View::Role role = f.views[m.view].role;
            if (role != View::Role::World && role != View::Role::WithWorld) continue;
            if (light(f, m)) continue;
            Known& k = known(f, m, *world, rule);
            // (only where the renderer would tell otherwise, or might)
            const float over = k.at[1] - world->ground;
            if (k.casts ? over + k.last_starts > limit - near_it : over + k.starts < limit + near_it) mark(f, m, k.casts);
        }
        if (f.number >= swept_ + 32 || f.number < swept_) sweep(f.number);
    }

    // For tests and tools
    size_t size() const {
        size_t n = 0;
        for (const auto& [id, list] : things_) n += list.size();
        return n;
    }
    float ground() const { return ground_; }

private:
    static constexpr float RENDERER_LIMIT = 35;       // metres (R3DRenderer: the shadow map's and the rays')
    static constexpr uint64_t WINDOW = 120, KEPT = 600, KEPT_MOVING = 30;   // frames
    struct Known {
        float at[3];         // the model's origin in the world
        float starts, last_starts;   // the lowest point of the model, and of the triangle that begins highest, over its origin
        uint64_t seen;
        bool casts, moves;
    };
    struct Measured {
        float low = 1e30f, high = -1e30f, last_low = -1e30f;   // heights over the camera
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};   // its box, in the view
        bool actor = false;
    };

    static float along(const float* p, const float* axis) { return p[0] * axis[0] + p[1] * axis[1] + p[2] * axis[2]; }

    // A shot, a flash: it casts nothing as it is
    static bool light(const Frame& f, const Model& m) {
        const Range& r = m.opaque.count ? m.opaque : m.culled;
        if (r.first >= f.vertices.size()) return true;
        const uint32_t of = f.vertices[r.first].material;
        return of < f.materials.size() && f.materials[of].is(Material::CastsNoShadow);
    }

    void forget() {
        things_.clear();
        low_.clear();
        has_roof_ = false;
    }

    // The lowest the ground was of late. A camera that jumps is in another place
    void follow_ground(const Frame& f, const View& w, float metre) {
        const bool jump = low_.empty() || f.number < number_ || f.number > number_ + 30 ||
                          std::hypot(w.eye[0] - eye_[0], w.eye[1] - eye_[1], w.eye[2] - eye_[2]) > 20 * metre;
        if (jump) low_.clear(), has_roof_ = false;
        memcpy(eye_, w.eye, sizeof(eye_));
        number_ = f.number;
        // (each kept only while no later one is as low: the first is the lowest)
        while (!low_.empty() && low_.back().ground >= w.ground) low_.pop_back();
        low_.push_back({f.number, w.ground});
        size_t old = 0;
        while (low_[old].number + WINDOW < f.number) old++;
        if (old) low_.erase(low_.begin(), low_.begin() + ptrdiff_t(old));
        ground_ = low_.front().ground;
    }

    // Where the roof is: once it is known, what is about it is judged again
    void find_roof(const Frame& f, const View& w, const CasterRule& rule) {
        for (const Model& m : f.models) {
            if (m.id != rule.roof || m.view >= f.views.size() || f.views[m.view].role != View::Role::World) continue;
            const float at[3] = {w.eye[0] + along(m.origin, w.world_axes), w.eye[1] + along(m.origin, w.world_axes + 3),
                                 w.eye[2] + along(m.origin, w.world_axes + 6)};
            if (has_roof_ && std::hypot(at[0] - roof_at_[0], at[1] - roof_at_[1], at[2] - roof_at_[2]) < 5 * rule.metre) return;
            const Measured b = measure(f, m, w);
            if (!(b.high > -1e29f)) continue;
            memcpy(roof_at_, at, sizeof(at));
            float mid[3];
            middle(b, w, mid);
            roof_[0] = mid[0], roof_[1] = w.eye[1] + b.high, roof_[2] = mid[2];
            has_roof_ = true;
            const float about = 2 * rule.about * rule.metre;
            for (auto& [id, list] : things_)
                std::erase_if(list, [&](const Known& k) { return std::hypot(k.at[0] - roof_[0], k.at[2] - roof_[2]) < about; });
            return;
        }
    }

    static void middle(const Measured& b, const View& w, float* mid) {
        const float c[3] = {(b.lo[0] + b.hi[0]) / 2, (b.lo[1] + b.hi[1]) / 2, (b.lo[2] + b.hi[2]) / 2};
        for (int k = 0; k < 3; k++) mid[k] = w.eye[k] + along(c, w.world_axes + 3 * k);
    }

    static Measured measure(const Frame& f, const Model& m, const View& w) {
        Measured b;
        const float* up = w.world_axes + 3;
        for (const Range* r : {&m.opaque, &m.culled})
            for (uint32_t i = r->first; i + 2 < r->first + r->count && i + 2 < f.vertices.size(); i += 3) {
                const Vertex* t = &f.vertices[i];
                // (a face that is not drawn is left as a point)
                if (!memcmp(t[0].pos, t[1].pos, sizeof(t[0].pos)) && !memcmp(t[0].pos, t[2].pos, sizeof(t[0].pos))) continue;
                float low = 1e30f;
                for (int k = 0; k < 3; k++) {
                    const float h = along(t[k].pos, up);
                    low = std::min(low, h), b.high = std::max(b.high, h);
                    for (int c = 0; c < 3; c++) b.lo[c] = std::min(b.lo[c], t[k].pos[c]), b.hi[c] = std::max(b.hi[c], t[k].pos[c]);
                }
                b.low = std::min(b.low, low), b.last_low = std::max(b.last_low, low);
                if (t->material < f.materials.size() && f.materials[t->material].is(Material::Actor)) b.actor = true;
            }
        return b;
    }

    Known& known(const Frame& f, const Model& m, const View& w, const CasterRule& rule) {
        const float at[3] = {w.eye[0] + along(m.origin, w.world_axes), w.eye[1] + along(m.origin, w.world_axes + 3),
                             w.eye[2] + along(m.origin, w.world_axes + 6)};
        std::vector<Known>& list = things_[m.id];
        Known* same = nullptr;
        float nearest = 25 * rule.metre * rule.metre;   // (squared: 5 m)
        for (Known& k : list) {
            const float x = k.at[0] - at[0], y = k.at[1] - at[1], z = k.at[2] - at[2], d = x * x + y * y + z * z;
            if (d < nearest) nearest = d, same = &k;
        }
        if (same) {
            memcpy(same->at, at, sizeof(at));
            same->seen = f.number;
            return *same;
        }
        const Measured b = measure(f, m, w);
        Known k{};
        memcpy(k.at, at, sizeof(at));
        k.seen = f.number;
        if (!(b.high > -1e29f)) {   // (nothing of it there to judge yet: asked again next time)
            nothing_ = k;
            nothing_.casts = true, nothing_.starts = nothing_.last_starts = -1e30f;
            return nothing_;
        }
        const float over = w.eye[1] - at[1];
        k.starts = b.low + over, k.last_starts = b.last_low + over;
        k.moves = b.actor;
        const float size = std::hypot(b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]);
        const float low = w.eye[1] + b.low, under = rule.under * rule.metre;
        k.casts = low - ground_ < under || (b.actor && size < 30 * rule.metre);
        if (!k.casts && has_roof_) {
            float mid[3];
            middle(b, w, mid);
            k.casts = std::hypot(mid[0] - roof_[0], mid[2] - roof_[2]) < rule.about * rule.metre && low < roof_[1] + under &&
                      low > roof_[1] - under;
        }
        list.push_back(k);
        return list.back();
    }

    void mark(Frame& f, const Model& m, bool casts) {
        std::vector<uint32_t>& made = casts ? plain_ : dark_;
        for (const Range* r : {&m.opaque, &m.culled})
            for (uint32_t i = r->first; i < r->first + r->count && i < f.vertices.size(); i++) {
                uint32_t& of = f.vertices[i].material;
                if (of >= made.size()) continue;   // (marked already: two models share a range)
                if (made[of] == NO_INDEX) {
                    Material to = f.materials[of];
                    // (what has a rule of its own keeps it)
                    if (!to.is(Material::Particle | Material::SurfaceBits))
                        to.flags |= Material::with(casts ? Material::Surface::UnclippedCaster : Material::Surface::Overhead);
                    if (to.flags == f.materials[of].flags) made[of] = of;
                    else made[of] = uint32_t(f.materials.size()), f.materials.push_back(to);
                }
                of = made[of];
            }
    }

    void sweep(uint64_t number) {
        swept_ = number;
        for (auto it = things_.begin(); it != things_.end();) {
            std::erase_if(it->second, [&](const Known& k) { return k.seen + (k.moves ? KEPT_MOVING : KEPT) < number || k.seen > number; });
            it = it->second.empty() ? things_.erase(it) : std::next(it);
        }
    }

    struct Low {
        uint64_t number;
        float ground;
    };
    std::unordered_map<uint32_t, std::vector<Known>> things_;
    std::vector<Low> low_;
    std::vector<uint32_t> plain_, dark_;   // each material's own, made to cast whole and to cast nothing
    Known nothing_{};
    float ground_ = 0, eye_[3] = {}, roof_[3] = {}, roof_at_[3] = {};
    uint64_t number_ = 0, swept_ = 0;
    bool has_roof_ = false;
};

}   // namespace nico
