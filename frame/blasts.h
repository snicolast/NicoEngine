// Explosions, hits and smoke drawn anew in the place of a game's own pictures
// of them (the switch fx_explosions, for a game that asks for it). An arcade
// board draws a blast as a flip-book: a flat picture or a ball of polygons
// that shows the next page every frame. The game says which of its pictures
// are such pages, of what and how far on (BlastRule, its game_scene.h); here
// each becomes the renderer's own, of the same age and size and at the same
// place: a ball of fire that swells, burns out and breaks up into soot, a
// puff of smoke. What the pages could not hold is added: sparks, burning
// pieces that trail smoke, torn metal, and smoke that stays a moment.
//
// Nothing is simulated: where every piece is follows from when its blast
// began and from a number of its own, so a frame made again is the same, and
// so is where each piece was in the frame before (Vertex::moved, which the
// pictures between two frames go by).
//
// Two steps: take() removes the game's pictures (their triangles shrink to
// points, in place), give() adds the new ones at the end of the frame, in a
// view of their own lit as the world. Between the two an adapter may tie the
// frame's vertices to whatever goes by their place.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <tuple>
#include <vector>

#include "nico_frame.h"

namespace nico {

// What one of a game's pictures is, of the flip-books it draws its blasts with
struct Blast {
    enum class Kind : uint8_t {
        None,
        Fire,     // an explosion
        Hit,      // a shot that lands: a small one, all sparks
        Smoke,    // a puff of smoke
        Embers,   // burning specks that fly out, each a small square of a model of them
    };
    Kind kind = Kind::None;
    uint8_t page = 0, pages = 1;   // which of its book, and how many that has
    uint8_t hold = 1;              // the frames each stays
    bool follows = false;          // other things are drawn with it too: it is this page only where the one before was
};

struct BlastRule {
    Blast (*of)(uint32_t texture) = nullptr;   // by the material's texture (none: the game's own pictures stay)
    float metre = 1;                           // the world's units in one
    float rate = 60;                           // the game's frames in a second (a page each, or as long as it stays)
};

class Blasts {
public:
    // `changed`: triangles whose positions need rechecking (one flag each)
    void take(Frame& f, const BlastRule& rule, std::span<uint8_t> changed = {}) {
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        on_ = rule.of && world && rule.metre > 0 && rule.rate > 0;
        embers_.clear();
        if (!on_) {
            tracks_.clear();
            known_ = false;
            return;
        }
        rule_ = rule, lens_ = std::max(std::fabs(world->lens[1]), 0.1f);
        // (told a frame again, made another way: from the same one before)
        if (!known_ || f.number != number_) {
            const uint64_t gone = known_ && f.number > number_ ? f.number - number_ : 0;
            const Camera c = camera_of(*world);
            before_ = gone && gone < 30 ? now_ : c, now_ = c;
            if (!gone || gone >= 30) tracks_.clear();
            step_ = gone < 30 ? float(gone) : 0;
            number_ = f.number, known_ = true;
            for (Track& t : tracks_) {
                t.size_before = t.size, std::copy_n(t.at, 3, t.was);
                if (!t.seen)
                    for (float& v : t.speed) v *= std::pow(0.95f, step_);
            }
        }
        for (Track& t : tracks_) t.seen = false;
        found_.clear();
        told_.assign(f.materials.size(), Told{});
        for (const Model& m : f.models) {
            if (m.view >= f.views.size() || !m.translucent.count) continue;
            const View& v = f.views[m.view];
            if (v.role != View::Role::WithWorld || v.layer != world->layer) continue;
            if (Found found; find(f, m, found)) {
                found.began = int64_t(number_) - found.page * found.hold;
                found.size = found.reach * (found.kind == Blast::Kind::Smoke ? 0.55f : found.kind == Blast::Kind::Hit ? 0.6f : found.flat ? 0.5f : 1.0f);
                now_.to_world(found.middle, found.at);
                if (found.follows && std::none_of(tracks_.begin(), tracks_.end(), [&](const Track& t) { return goes_on(t, found); })) continue;
                hide(f, m, found.kind, changed);
                if (found.kind == Blast::Kind::Embers) specks(f, m.translucent.first, m.translucent.first + m.translucent.count, found);
                else if (found.reach > 0) found_.push_back(found);
            }
        }
        follow();
        // (what the game shows no more goes on as it went, slower and slower)
        for (Track& t : tracks_)
            if (!t.seen)
                for (int k = 0; k < 3; k++) t.at[k] = t.was[k] + t.speed[k] * step_;
        for (Track& t : tracks_) t.age = std::clamp(float(int64_t(number_) - t.began) / float(std::max(t.frames - 1, 1)), 0.0f, 1.0f);
        settle();
        std::erase_if(tracks_, [&](const Track& t) { return over(t) && (t.kind != Blast::Kind::Fire || seconds(t) > life(t) + 1.8f); });
    }

    void give(Frame& f) {
        if (!on_ || (tracks_.empty() && embers_.empty())) return;
        size_t last = f.views.size();
        const View* world = nullptr;
        for (const View& v : f.views)
            if (v.role == View::Role::World) world = &v;
        if (!world) return;
        for (size_t i = 0; i < f.views.size(); i++)
            if (f.views[i].layer == world->layer) last = i;
        quads_.clear();
        materials_ = &f.materials;
        up_[0] = now_.axes[3], up_[1] = now_.axes[4], up_[2] = now_.axes[5];
        for (const Track& t : tracks_) {
            if (t.within) continue;
            if (!over(t)) picture(t);
            if (t.kind == Blast::Kind::Fire || t.kind == Blast::Kind::Hit) pieces(t);
        }
        for (const Ember& e : embers_) spark(e.at, e.was, e.way, e.size, 0.0f, 2.4f, tint(1, 0.8f, 0.45f), e.seed);
        light(f);
        if (quads_.empty()) return;
        // Far to near: each is drawn over what is behind it
        order_.resize(quads_.size());
        for (uint32_t i = 0; i < order_.size(); i++) order_[i] = i;
        std::sort(order_.begin(), order_.end(), [&](uint32_t a, uint32_t b) { return quads_[a].depth > quads_[b].depth || (quads_[a].depth == quads_[b].depth && a < b); });
        View v = *world;
        v.role = View::Role::WithWorld;
        v.opaque = v.culled = Range{};
        v.translucent = {uint32_t(f.vertices.size()), uint32_t(quads_.size() * 6)};
        v.source = NO_INDEX;
        // (the frame's storage goes round: to grow it copies all of it, so never by as much as this needs)
        if (const size_t need = f.vertices.size() + quads_.size() * 6; f.vertices.capacity() < need) f.vertices.reserve(need + need / 4);
        for (uint32_t i : order_)
            for (int k : {0, 1, 2, 0, 2, 3}) f.vertices.push_back(quads_[i].corner[k]);
        f.views.insert(f.views.begin() + ptrdiff_t(last) + 1, v);
        for (Model& m : f.models)
            if (m.view > last) m.view++;
        if (f.starfield > last + 1) f.starfield++;
    }

    // The blasts known now, for tests and tools
    struct Track {
        Blast::Kind kind;
        bool flat = false, seen = true;
        int pages = 1, hold = 1, frames = 1;   // (`frames` in all)
        int64_t began = 0;         // the frame of its first page: its own clock, whatever the game shows of it from then on
        int64_t told = 0;          // the same, by the last of its pages seen
        float at[3], was[3];       // its middle in the world, now and in the frame before
        float speed[3] = {};       // ...and how far it goes in a frame
        float size = 0, size_before = 0;   // how far its fire reaches
        float age = 0;             // 0 to 1 of its book
        float fog = 0;
        uint32_t seed = 0;
        bool known = false;    // of a frame before: how it is drawn is settled
        bool within = false;   // part of another fire, which is drawn for both
        bool after = false;    // one of a chain, on top of another a moment older: less of a flash, fewer pieces, less smoke
        bool followed = false; // and another came on top of it before its smoke rose: that one leaves it
        float order[3] = {};   // where the first of its chain is: they are drawn in the order they came, whatever way the eye goes
    };
    const std::vector<Track>& tracks() const { return tracks_; }

private:
    struct Camera {
        float axes[9], eye[3];
        void to_world(const float* p, float* w) const {
            for (int k = 0; k < 3; k++) w[k] = eye[k] + p[0] * axes[3 * k] + p[1] * axes[3 * k + 1] + p[2] * axes[3 * k + 2];
        }
        void to_view(const float* w, float* p) const {
            for (int k = 0; k < 3; k++) p[k] = (w[0] - eye[0]) * axes[k] + (w[1] - eye[1]) * axes[3 + k] + (w[2] - eye[2]) * axes[6 + k];
        }
        void turn(const float* w, float* p) const {
            for (int k = 0; k < 3; k++) p[k] = w[0] * axes[k] + w[1] * axes[3 + k] + w[2] * axes[6 + k];
        }
    };
    struct Found {
        Blast::Kind kind = Blast::Kind::None;
        int page = 0, pages = 1;
        bool flat = false;
        float middle[3] = {}, was[3] = {}, reach = 0, fog = 0;
        int hold = 1;
        bool follows = false;
        int64_t began = 0;
        float at[3] = {}, size = 0;
    };
    struct Ember {
        float at[3], was[3], way[3], size;
        uint32_t seed;
    };
    struct Quad {
        float depth;
        Vertex corner[4];
    };
    // The parts r3d.frag's explosion() draws, in the texture word's low bits;
    // Ours: smoke lit as a cloud in daylight, and all of it soft by its own
    // size; Faint: a fireball with little of a flash
    enum Part : uint32_t { Fireball = 0, Spark = 1, Puff = 2, Shard = 3, Ours = 4, Faint = 8 };
    static constexpr float QUAD = 1.4f;   // the fireball's square over its radius

    // A row of numbers of a blast's own, the same every time
    struct Row {
        uint32_t s;
        float f() {
            s = hash(s);
            return float(s >> 8) / 16777216.0f;
        }
        float r(float a, float b) { return a + (b - a) * f(); }
        void way(float* d) {
            const float z = r(-1, 1), a = r(0, 6.2831853f), c = std::sqrt(std::max(0.0f, 1 - z * z));
            d[0] = c * std::cos(a), d[1] = z, d[2] = c * std::sin(a);
        }
    };
    static uint32_t hash(uint32_t x) {
        x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu, x ^= x >> 16;
        return x;
    }
    static float size_of(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
    static void cross(const float* a, const float* b, float* c) {
        c[0] = a[1] * b[2] - a[2] * b[1], c[1] = a[2] * b[0] - a[0] * b[2], c[2] = a[0] * b[1] - a[1] * b[0];
    }
    static void unit(float* v) {
        const float n = size_of(v);
        if (n > 1e-9f)
            for (int k = 0; k < 3; k++) v[k] /= n;
    }
    static uint32_t tint(float r, float g, float b, float a = 1) {
        auto c = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return c(r) | c(g) << 8 | c(b) << 16 | c(a) << 24;
    }
    static Camera camera_of(const View& v) {
        Camera c;
        memcpy(c.axes, v.world_axes, sizeof(c.axes)), memcpy(c.eye, v.eye, sizeof(c.eye));
        if (size_of(c.axes) < 0.5f) {   // (axes not known: the camera's own)
            const float own[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            memcpy(c.axes, own, sizeof(own)), memset(c.eye, 0, sizeof(c.eye));
        }
        return c;
    }

    float seconds(const Track& t) const { return float(int64_t(number_) - t.began) / rule_.rate; }
    static constexpr float RISES = 0.2f;   // of its life: when its smoke first shows
    float life(const Track& t) const { return float(t.frames) / rule_.rate; }
    bool over(const Track& t) const { return int64_t(number_) - t.began >= t.frames; }

    // What the game's picture on a triangle is, by its first corner. The
    // game's books are gone through once for each material of the frame
    // (told_), not for each of the hundreds of triangles that have it
    Blast page_of(const Frame& f, uint32_t vertex) {
        const uint32_t i = f.vertices[vertex].material;
        if (i >= told_.size()) return {};
        Told& told = told_[i];
        if (!told.known) {
            const Material& m = f.materials[i];
            constexpr uint32_t IS = Material::Textured | Material::SeeThrough | Material::SelfLit;
            told.page = (m.flags & (IS | Material::InWorld)) == IS ? rule_.of(m.texture) : Blast{};
            told.known = true;
        }
        return told.page;
    }

    // Whether a model is a page of a blast, and where and how large that is
    bool find(const Frame& f, const Model& m, Found& out) {
        const uint32_t from = m.translucent.first, end = uint32_t(std::min<size_t>(size_t(from) + m.translucent.count, f.vertices.size()));
        // (its first and last triangles say it: few models have any)
        if (end < from + 3 || (page_of(f, from).kind == Blast::Kind::None && page_of(f, end - 3).kind == Blast::Kind::None)) return false;
        uint32_t count = 0;
        for (uint32_t i = from; i + 2 < end; i += 3) {
            const Blast b = page_of(f, i);
            if (b.kind == Blast::Kind::None || (out.kind != Blast::Kind::None && b.kind != out.kind)) continue;
            // (a ball of fire may have a page of another moment at its heart: the latest counts)
            if (!count) out.kind = b.kind, out.fog = f.materials[f.vertices[i].material].fog;
            if (!count || b.page > out.page) out.page = b.page, out.follows = b.follows;
            out.pages = b.pages, out.hold = std::max<int>(b.hold, 1);
            for (uint32_t k = i; k < i + 3; k++)
                for (int j = 0; j < 3; j++) out.middle[j] += f.vertices[k].pos[j], out.was[j] += f.vertices[k].pos[j] - f.vertices[k].moved[j];
            count += 3;
        }
        if (!count) return false;
        for (int j = 0; j < 3; j++) out.middle[j] /= float(count), out.was[j] /= float(count);
        for (uint32_t i = from; i < end; i++) {
            if (page_of(f, i - (i - from) % 3).kind != out.kind) continue;
            float d[3];
            for (int j = 0; j < 3; j++) d[j] = f.vertices[i].pos[j] - out.middle[j];
            out.reach = std::max(out.reach, size_of(d));
        }
        out.flat = count <= 8 * 3 || out.kind == Blast::Kind::Hit;
        return true;
    }

    // Each speck of a model of them: its square's middle, flying from the model's
    void specks(const Frame& f, uint32_t from, uint32_t end, const Found& all) {
        end = uint32_t(std::min<size_t>(end, f.vertices.size()));
        for (uint32_t i = from; i + 5 < end; i += 6) {
            if (page_of(f, i).kind != all.kind) continue;
            Ember e{};
            for (uint32_t k = i; k < i + 6; k++)
                for (int j = 0; j < 3; j++) e.at[j] += f.vertices[k].pos[j] / 6, e.was[j] += (f.vertices[k].pos[j] - f.vertices[k].moved[j]) / 6;
            for (int j = 0; j < 3; j++) e.way[j] = e.at[j] - all.middle[j];
            const float out = size_of(e.way);
            float side[3];
            for (int j = 0; j < 3; j++) side[j] = f.vertices[i + 1].pos[j] - f.vertices[i].pos[j];
            const float across = size_of(side);
            unit(e.way);
            for (float& w : e.way) w *= std::min(out, across * 2.2f);   // (how long its streak is)
            e.size = across * 0.16f, e.seed = i;
            embers_.push_back(e);
        }
    }

    // The game's own picture out of the frame: its triangles at one point,
    // the copies of its solid texels (the opaque list's) too
    void hide(Frame& f, const Model& m, Blast::Kind kind, std::span<uint8_t> changed) {
        for (const Range* r : {&m.opaque, &m.translucent})
            for (uint32_t i = r->first; i + 2 < r->end() && i + 2 < f.vertices.size(); i += 3) {
                if (page_of(f, i).kind != kind) continue;
                for (uint32_t k = i + 1; k < i + 3; k++) memcpy(f.vertices[k].pos, f.vertices[i].pos, 12), memcpy(f.vertices[k].moved, f.vertices[i].moved, 12);
                if (i / 3 < changed.size()) changed[i / 3] = 1;
            }
    }

    // The blasts of this frame are those of the frame before, or new ones. A
    // blast goes on by its own clock from the first time it is seen: a board
    // leaves a page out for a frame, or drops a whole book to make room for
    // another's, and a fire that is not there for a frame, or never ends, is a
    // flicker in the middle of a chain of them
    bool goes_on(const Track& t, const Found& a) const {
        return t.kind == a.kind && t.pages == a.pages && std::abs(t.told - a.began) <= a.hold && away(t.at, a.at) < std::max(3 * rule_.metre, a.size);
    }
    void follow() {
        // (the nearest first: two that began together are not taken for one another)
        pairs_.clear();
        for (uint32_t a = 0; a < found_.size(); a++)
            for (uint32_t i = 0; i < tracks_.size(); i++) {
                const Found& n = found_[a];
                const Track& o = tracks_[i];
                if (!goes_on(o, n)) continue;
                const bool other = (int64_t(number_) - o.began) / o.hold != n.page;   // (not the page it should be at)
                pairs_.push_back({away(o.at, n.at) + ((o.flat != n.flat) + 0.5f * other) * rule_.metre, a, i});
            }
        std::sort(pairs_.begin(), pairs_.end(), [](const Pair& a, const Pair& b) { return std::tie(a.apart, a.found, a.track) < std::tie(b.apart, b.found, b.track); });
        for (const Pair& p : pairs_) {
            Found& a = found_[p.found];
            if (a.kind == Blast::Kind::None || tracks_[p.track].seen) continue;
            see(tracks_[p.track], a);
            a.kind = Blast::Kind::None;
        }
        for (const Found& a : found_) {
            if (a.kind == Blast::Kind::None || a.follows) continue;
            // (the same picture drawn over itself: once is enough)
            if (std::any_of(tracks_.begin(), tracks_.end(), [&](const Track& o) {
                    return o.seen && o.kind == a.kind && o.pages == a.pages && o.flat == a.flat && std::abs(o.told - a.began) <= a.hold && away(o.at, a.at) < 0.05f * a.size;
                }))
                continue;
            Track t{};
            t.kind = a.kind, t.flat = a.flat, t.pages = a.pages, t.hold = a.hold, t.frames = a.pages * a.hold, t.began = a.began;
            // Where it was: as its triangles say (it is the first time it is seen)
            before_.to_world(a.was, t.was);
            // (they do not, or by those of another picture: it stood still)
            if (!memcmp(a.was, a.middle, sizeof(a.was)) || away(t.was, a.at) > 2 * rule_.metre) memcpy(t.was, a.at, sizeof(t.was));
            t.seed = hash(uint32_t(a.began) * 7919u + uint32_t(tracks_.size()) * 104729u + uint32_t(a.kind));
            t.size_before = a.size;
            see(t, a);
            tracks_.push_back(t);
        }
    }
    static float away(const float* a, const float* b) {
        const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        return size_of(d);
    }
    void see(Track& t, const Found& a) const {
        for (int k = 0; k < 3; k++) {
            t.speed[k] = step_ > 0 ? (a.at[k] - t.was[k]) / step_ : 0;
            t.at[k] = a.at[k];
        }
        t.size = a.size, t.seen = true, t.fog = a.fog, t.told = a.began;
        if (std::abs(a.began - t.began) > 3 + t.hold) t.began = a.began;   // (the game held it, or hurried it on)
    }

    // A game draws one fire with several pictures: a ball and a flat one of the
    // same moment in the same place are one here, and so are those of several
    // things that blow up at once. A fire on top of one that burns already is
    // the next of a chain
    void settle() {
        for (Track& t : tracks_) {
            if (t.kind != Blast::Kind::Fire || t.known) continue;
            t.known = true;
            memcpy(t.order, t.at, sizeof(t.order));
            for (Track& o : tracks_) {
                if (&o == &t) break;   // (those known before it, and so older or as old)
                if (o.kind != t.kind || o.within || over(o)) continue;
                const float apart = away(t.at, o.at);
                if (std::abs(o.began - t.began) <= 4 && apart < (o.flat != t.flat ? 0.6f : 0.3f) * std::max(o.size, t.size)) t.within = true;
                if (t.within) break;
                if (apart > 1.3f * std::max(o.size, t.size)) continue;
                if (seconds(o) < RISES * life(o)) o.followed = true;
                // (a chain that runs along a road is many, one behind another)
                if (!t.after && away(t.at, o.order) < 2.5f * std::max(o.size, t.size)) memcpy(t.order, o.order, sizeof(t.order));
                t.after = true;
            }
        }
    }

    // How much is left to see of a cloud `half` wide: one that is about the eye
    // would hide all the rest, and cost a screen each time it is drawn over
    // another. Whole up to `whole` of the screen's height, gone at `gone`
    float clear_of_eye(const float* at, float half, float whole, float gone) const {
        const float d = std::max(size_of(at), 1e-3f), tall = half * lens_ / d;
        return std::clamp((d / rule_.metre - 0.8f) / 3.0f, 0.0f, 1.0f) * std::clamp((gone - tall) / (gone - whole), 0.0f, 1.0f);
    }

    // ---- What is drawn ----
    uint32_t material(uint32_t part, uint32_t seed, float size, float fog) {
        Material m;
        m.flags = Material::Particle | Material::InWorld | Material::NoShadow | Material::CastsNoShadow | Material::with(Material::ParticleKind::Fire);
        m.texture = part | Ours | (seed & 0xFFFFu) << 8;
        m.specular = size, m.fog = fog;
        materials_->push_back(m);
        return uint32_t(materials_->size() - 1);
    }
    // Four corners about `at`: `across` and `down` from it to its sides
    void put(const float* at, const float* was, const float* across, const float* down, const float* normal, float u0, float u1, float v, uint32_t m, float age, uint32_t color) {
        Quad& q = quads_.emplace_back();
        q.depth = -at[2];
        const float uv[4][2] = {{u0, -v}, {u1, -v}, {u1, v}, {u0, v}}, s[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int c = 0; c < 4; c++) {
            Vertex& x = q.corner[c];
            for (int k = 0; k < 3; k++) {
                x.pos[k] = at[k] + across[k] * s[c][0] + down[k] * s[c][1];
                x.moved[k] = at[k] - was[k];
                x.normal[k] = normal[k];
            }
            x.uv[0] = uv[c][0], x.uv[1] = uv[c][1];
            x.color = color, x.material = m, x.shade = age;
        }
    }
    // A square turned to the eye, upright in the world
    void facing(const float* at, const float* was, float half, float uv, uint32_t m, float age, uint32_t color) {
        if (at[2] > -1e-3f * rule_.metre) return;
        float eye[3] = {-at[0], -at[1], -at[2]}, across[3], down[3];
        unit(eye);
        cross(up_, eye, across);
        if (size_of(across) < 1e-3f) across[0] = 1, across[1] = across[2] = 0;
        unit(across);
        cross(eye, across, down);
        for (int k = 0; k < 3; k++) across[k] *= half, down[k] *= half;
        put(at, was, across, down, eye, -uv, uv, uv, m, age, color);
    }
    // A streak from its head back along `way` (as long as that is)
    void spark(const float* at, const float* was, const float* way, float half, float age, float bright, uint32_t color, uint32_t seed, float fog = 0) {
        if (at[2] > -0.05f * rule_.metre) return;
        float eye[3] = {-at[0], -at[1], -at[2]}, side[3], mid[3], before[3], along[3];
        unit(eye);
        cross(way, at, side);
        if (size_of(side) < 1e-6f * rule_.metre) cross(up_, eye, side);
        unit(side);
        // (at least about a pixel wide: a thinner one flickers)
        const float w = std::max(half, -at[2] * 0.0012f);
        for (int k = 0; k < 3; k++) along[k] = way[k] * 0.5f, side[k] *= w, mid[k] = at[k] - along[k], before[k] = was[k] - along[k];
        put(mid, before, along, side, eye, 0, 1, 1, material(Spark, seed, bright, fog), age, color);
    }

    // The game's picture, drawn anew
    void picture(const Track& t) {
        float at[3], was[3];
        now_.to_view(t.at, at), before_.to_view(t.was, was);
        if (t.kind == Blast::Kind::Smoke) {
            // (light at first, darker as it thins out, as the game's pages)
            const float half = t.size * 1.45f, thin = clear_of_eye(at, half, 1.5f, 4.0f), grey = 0.66f + (0.26f - 0.66f) * std::sqrt(t.age);
            if (thin < 0.02f) return;
            facing(at, was, half, 1, material(Puff, t.seed, t.size, t.fog), 0.08f + 0.86f * t.age, tint(grey, grey, grey * 1.02f, 0.85f * thin));
            return;
        }
        // The fire of the pages grows with their polygons or in the picture
        // itself; the renderer's by its age: its square goes by both
        Row row{t.seed};
        const float grow = 1 - std::pow(1 - std::clamp(t.age * 2.8f, 0.0f, 1.0f), 3.0f), drawn = 0.3f + 0.65f * grow + 0.12f * t.age;
        // (as near as a ball's front: what blew up stands in its middle)
        const float nearer = 1 - std::min(0.7f * t.size / std::max(size_of(at), 1e-3f), 0.5f);
        for (int k = 0; k < 3; k++) at[k] *= nearer, was[k] *= nearer;
        const float half = nearer * (t.flat ? t.size * row.r(1.05f, 1.35f) : t.size * row.r(1.1f, 1.3f) / drawn), warm = row.f() * row.f();
        // (a hit has no soot: it burns down to its sparks)
        if (t.kind == Blast::Kind::Hit) {
            const float left = half * (1 - 0.75f * t.age * t.age);
            facing(at, was, left * QUAD, QUAD, material(Fireball, t.seed, left, t.fog), 0.12f + t.age * 0.4f, tint(1, 0.86f, 0.6f, std::min(1.0f, (1 - t.age) * 4)));
            return;
        }
        const size_t made = quads_.size();
        facing(at, was, half * QUAD, QUAD, material(Fireball | (t.after ? Faint : 0u), t.seed, half, t.fog), t.age, tint(1, 1 - 0.12f * warm, 1 - 0.3f * warm));
        float first[3];
        now_.to_view(t.order, first);
        if (quads_.size() > made) quads_.back().depth = -first[2] - rule_.metre;
    }

    // Where a piece thrown from a blast is `s` seconds after: out along `way`
    // at `v` radii a second, slowed by the air, down with its weight
    void thrown(const Track& t, bool then, const float* way, float v, float drag, float fall, float s, float* out, float* speed = nullptr) const {
        s = std::max(s, 0.0f);
        const float size = then ? t.size_before : t.size, slow = (1 - std::exp(-drag * s)) / drag, left = std::exp(-drag * s);
        const Camera& c = then ? before_ : now_;
        float w[3];
        for (int k = 0; k < 3; k++) w[k] = (then ? t.was : t.at)[k] + way[k] * v * size * slow;
        w[1] -= 0.5f * fall * rule_.metre * s * s;
        c.to_view(w, out);
        if (!speed) return;
        float d[3] = {way[0] * v * size * left, way[1] * v * size * left - fall * rule_.metre * s, way[2] * v * size * left};
        c.turn(d, speed);
    }

    // What flies out of a blast, and the smoke it leaves
    void pieces(const Track& t) {
        const bool hit = t.kind == Blast::Kind::Hit;
        const float s = seconds(t), before = s - step_ / rule_.rate, metre = rule_.metre;
        Row row{t.seed ^ 0x5A5A5A5Au};
        float at[3], was[3], way[3], speed[3];
        // Sparks: thin and fast, white hot to yellow
        for (int i = 0, n = hit ? 7 : 16; i < n; i++) {
            row.way(way);
            const float v = hit ? row.r(5, 14) : row.r(2.5f, 8.0f), lives = hit ? row.r(0.12f, 0.32f) : row.r(0.3f, 0.75f), hue = row.f(), size = row.r(0.012f, 0.026f);
            const uint32_t seed = row.s;
            if (s >= lives) continue;
            thrown(t, false, way, v, 1.8f, 3.5f, s, at, speed), thrown(t, true, way, v, 1.8f, 3.5f, before, was);
            for (float& x : speed) x *= 0.065f;
            spark(at, was, speed, t.size * size * (hit ? 2 : 1), s / lives, 2.8f, tint(1, 0.78f + 0.14f * hue, 0.45f + 0.2f * hue), seed, t.fog);
        }
        if (hit) return;
        // Burning pieces that fall, trailing smoke
        for (int i = 0, n = t.after ? 1 : 5; i < n; i++) {
            row.way(way);
            way[1] = std::fabs(way[1]) * 0.8f + 0.2f;
            const float v = row.r(1.2f, 2.8f), lives = row.r(0.8f, 1.5f), hue = row.f();
            const uint32_t seed = row.s;
            if (s < lives) {
                thrown(t, false, way, v, 0.9f, 7, s, at, speed), thrown(t, true, way, v, 0.9f, 7, before, was);
                for (float& x : speed) x *= 0.035f;
                spark(at, was, speed, t.size * 0.03f, s / lives, 2.0f, tint(1, 0.55f + 0.15f * hue, 0.25f), seed, t.fog);
            }
            constexpr float EVERY = 0.055f, LASTS = 0.7f;
            for (int k = std::max(0, int((s - LASTS) / EVERY)); k * EVERY < std::min(s, lives * 0.8f); k++) {
                const float from = float(k) * EVERY, age = (s - from) / LASTS;
                if (age >= 1) continue;
                thrown(t, false, way, v, 0.9f, 7, from, at), thrown(t, true, way, v, 0.9f, 7, from, was);
                const float size = t.size * (0.13f + 0.24f * age), thin = clear_of_eye(at, size, 0.5f, 1.2f);
                if (thin < 0.02f) continue;
                facing(at, was, size, 1, material(Puff, hash(seed + uint32_t(k)), size, t.fog), age, tint(0.36f, 0.35f, 0.34f, 0.6f * thin * (1 - from / lives)));
            }
        }
        // Torn metal, turning over, red hot at first
        for (int i = 0; i < 6; i++) {
            row.way(way);
            way[1] = std::fabs(way[1]);
            const float v = row.r(1.0f, 3.2f), lives = row.r(0.9f, 1.6f), size = t.size * row.r(0.025f, 0.07f), turn = row.r(0, 6.28f), spin = row.r(5, 15) * (row.f() < 0.5f ? -1 : 1), grey = row.r(0.22f, 0.45f);
            float axis[3];
            row.way(axis);
            const uint32_t seed = row.s;
            if (s >= lives) continue;
            thrown(t, false, way, v, 0.5f, 9.8f, s, at), thrown(t, true, way, v, 0.5f, 9.8f, before, was);
            if (at[2] > -0.1f * metre) continue;
            // (a plate whose plane holds its axis and turns about it)
            float a[3], e1[3], e2[3], along[3], normal[3];
            now_.turn(axis, a);
            const float other[3] = {std::fabs(a[1]) < 0.9f ? 0.0f : 1.0f, std::fabs(a[1]) < 0.9f ? 1.0f : 0.0f, 0};
            cross(a, other, e1), unit(e1), cross(a, e1, e2);
            const float c = std::cos(turn + spin * s), n1 = std::sin(turn + spin * s), k = size * std::min(1.0f, (lives - s) * 5);
            for (int j = 0; j < 3; j++) along[j] = (e1[j] * c + e2[j] * n1) * k, normal[j] = e2[j] * c - e1[j] * n1, a[j] *= k * (0.35f + 0.6f * float(seed & 255) / 255.0f);
            put(at, was, along, a, normal, -1, 1, 1, material(Shard, seed, std::max(0.0f, 1 - s / 0.8f), t.fog), s / lives, tint(grey, grey * 1.01f, grey * 1.05f));
        }
        // Smoke that rises from where the fire was and stays a moment
        for (int i = 0, n = (t.after ? 3 : 5) - (t.followed ? 3 : 0); i < n; i++) {
            row.way(way);
            const float late = life(t) * row.r(RISES, 0.45f), lives = row.r(1.0f, 1.7f), aside = row.r(0.2f, 0.9f), size = row.r(0.55f, 0.9f), grey = row.r(0.28f, 0.46f), rise = row.r(0.8f, 1.8f) * metre;
            const uint32_t seed = row.s;
            const float age = (s - late) / lives;
            if (age <= 0 || age >= 1) continue;
            auto place = [&](bool then, float sec, float* out) {
                float w[3];
                sec = std::max(sec - late, 0.0f);
                for (int k = 0; k < 3; k++) w[k] = (then ? t.was : t.at)[k] + way[k] * (then ? t.size_before : t.size) * aside * (1 + sec);
                w[1] += rise * sec;
                (then ? before_ : now_).to_view(w, out);
            };
            place(false, s, at), place(true, before, was);
            const float half = t.size * size * (1 + 0.9f * age), thin = clear_of_eye(at, half * 1.3f, 0.7f, 1.6f);
            if (thin < 0.02f) continue;
            facing(at, was, half * 1.3f, 1, material(Puff, seed, half, t.fog), age, tint(grey, grey * 0.98f, grey * 0.96f, 0.6f * thin));
        }
    }

    // The light of the young fires on what is near them (Frame::glows). Those
    // near one another are one light, which each comes into and leaves little by
    // little: a light for each came and went with every fire of a chain
    void light(Frame& f) {
        lamps_.clear();
        for (const Track& t : tracks_) {
            if (t.within || t.kind != Blast::Kind::Fire || t.age > 0.55f) continue;
            const float burns = std::min(1.0f, float(int64_t(number_) - t.began + 1) / 5) * (1 - t.age / 0.55f);
            if (burns <= 0) continue;
            auto l = std::find_if(lamps_.begin(), lamps_.end(), [&](const Lamp& o) { return away(o.first, t.at) < std::max(4.5f * rule_.metre, 1.5f * t.size); });
            if (l == lamps_.end()) l = lamps_.insert(l, Lamp{}), memcpy(l->first, t.at, sizeof(l->first));
            for (int k = 0; k < 3; k++) l->at[k] += t.at[k] * burns;
            l->sum += burns, l->squares += burns * burns, l->size += t.size * burns, l->dark *= 1 - 0.85f * burns;
        }
        for (Lamp& l : lamps_) {
            for (float& x : l.at) x /= l.sum;
            float at[3];
            now_.to_view(l.at, at);
            l.size /= l.sum, l.how = (1 - l.dark) * l.size / std::max(size_of(at), rule_.metre);
        }
        std::sort(lamps_.begin(), lamps_.end(), [](const Lamp& a, const Lamp& b) { return a.how > b.how; });
        const size_t room = Frame::MAX_GLOWS - std::min(f.glows.size(), Frame::MAX_GLOWS);
        const float least = lamps_.size() > room ? lamps_[room].how : 0;   // (the first with no room for it: those near it are faint)
        for (size_t i = 0; i < std::min(room, lamps_.size()); i++) {
            const Lamp& l = lamps_[i];
            Frame::Glow& g = f.glows.emplace_back();
            now_.to_view(l.at, g.a);
            memcpy(g.b, g.a, sizeof(g.b));
            const float burns = l.squares / l.sum;
            g.color[0] = 1, g.color[1] = 0.42f + 0.3f * burns, g.color[2] = 0.12f + 0.3f * burns * burns;
            g.radius = std::max(l.size, 0.5f * rule_.metre) * 1.6f;
            g.strength = 1.3f * (1 - l.dark) * std::clamp((l.how - least) / (0.3f * l.how), 0.0f, 1.0f);
        }
    }
    struct Lamp {
        float first[3] = {}, at[3] = {};
        float sum = 0, squares = 0, size = 0, dark = 1, how = 0;
    };
    struct Pair {
        float apart;
        uint32_t found, track;
    };

    BlastRule rule_;
    struct Told {
        Blast page;
        bool known = false;
    };
    std::vector<Told> told_;   // by the frame's material: page_of()
    bool on_ = false, known_ = false;
    uint64_t number_ = 0;
    float step_ = 0;   // the frames since the one before
    float lens_ = 1;   // View::lens, up and down
    float up_[3] = {0, 1, 0};
    Camera now_{}, before_{};
    std::vector<Track> tracks_;
    std::vector<Found> found_;
    std::vector<Pair> pairs_;
    std::vector<Lamp> lamps_;
    std::vector<Ember> embers_;
    std::vector<Quad> quads_;
    std::vector<uint32_t> order_;
    std::vector<Material>* materials_ = nullptr;
};

}   // namespace nico
