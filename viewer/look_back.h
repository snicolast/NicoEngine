// A look back: the last seconds of a running game, kept in memory frame by
// frame, so that something seen to flicker can be told about after it
// happened (viewer_main.cpp's look_back, a key for who develops a game).
//
// Kept of each frame: the camera and, of every model of the world, what it
// is, where it is, how big, and how high over the ground (which decides
// whether it casts the sun's shadow). No vertices and no pictures. The
// report follows each copy from frame to frame and tells which were missing
// for a while and came back, though the camera was on the place where they
// stood, which went or came in full view, and whose shadow came and went.
//
// No window, no game: tests/look_back_test.cpp runs it by itself.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "nico_frame.h"

namespace viewer {

class LookBack {
public:
    struct Item {
        uint32_t id = 0, key = 0, triangles = 0;
        float origin[3] = {};  // where it is placed, in the world
        float at[3] = {};      // its middle, there too
        float radius = 0;      // around it
        float low = 0;         // its lowest point over the ground around the eye
    };
    struct Shot {
        uint64_t number = 0;
        float axes[9] = {}, eye[3] = {}, lens[4] = {}, view[4] = {};   // the world's view: its camera and its rectangle (x, y, w, h)
        float ground = 0;     // its height around the eye, as the renderer takes it for the shadows
        float wide = 1;       // how much wider than the game's own screen the picture was
        bool world = false;   // there was one
        std::vector<Item> items;
    };

    explicit LookBack(size_t frames = 600) : ring_(std::max<size_t>(frames, 2)) {}

    void clear() { count_ = 0; }
    size_t size() const { return std::min(count_, ring_.size()); }

    void take(const nico::Frame& f, float wide = 1) {
        if (count_ && f.number == last().number) return;
        if (count_ && f.number < last().number) clear();   // (a state loaded, another game)
        Shot& s = ring_[count_++ % ring_.size()];
        s.number = f.number;
        s.world = false;
        s.items.clear();
        s.wide = wide;
        for (const nico::View& v : f.views)
            if (v.role == nico::View::Role::World) {
                s.world = true;
                std::memcpy(s.axes, v.world_axes, sizeof(s.axes));
                std::memcpy(s.eye, v.eye, sizeof(s.eye));
                std::memcpy(s.lens, v.lens, sizeof(s.lens));
                const float r[4] = {v.x, v.y, v.w, v.h};
                std::memcpy(s.view, r, sizeof(r));
                s.ground = v.ground;
            }
        if (!s.world) return;
        for (const nico::Model& m : f.models) {
            if (m.view >= f.views.size() || !f.views[m.view].follows()) continue;
            const nico::View& v = f.views[m.view];
            // (a view of its own, a person's: with the world's camera where it does not say)
            const bool own = std::any_of(v.world_axes, v.world_axes + 9, [](float x) { return x != 0; });
            const float *axes = own ? v.world_axes : s.axes, *eye = own ? v.eye : s.eye;
            auto world = [&](const float* p, float* w) {
                for (int j = 0; j < 3; j++) w[j] = eye[j] + axes[3 * j] * p[0] + axes[3 * j + 1] * p[1] + axes[3 * j + 2] * p[2];
            };
            Item i;
            i.id = m.id, i.key = m.key;
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, low = 1e30f;
            for (nico::Range r : {m.opaque, m.translucent, m.culled}) {
                i.triangles += r.count / 3;
                // (some of a big one's are enough: this is done as the game plays)
                for (size_t k = r.first, step = 1 + r.count / 64; k < size_t(r.first) + r.count && k < f.vertices.size(); k += step) {
                    const float* p = f.vertices[k].pos;
                    for (int c = 0; c < 3; c++) lo[c] = std::min(lo[c], p[c]), hi[c] = std::max(hi[c], p[c]);
                    low = std::min(low, axes[3] * p[0] + axes[4] * p[1] + axes[5] * p[2]);
                }
            }
            if (!(lo[0] <= hi[0])) continue;   // (nothing to draw)
            float middle[3], r2 = 0;
            for (int c = 0; c < 3; c++) middle[c] = (lo[c] + hi[c]) / 2, r2 += (hi[c] - lo[c]) * (hi[c] - lo[c]) / 4;
            world(middle, i.at), world(m.origin, i.origin);
            i.radius = std::sqrt(r2);
            i.low = low + eye[1] - s.ground;
            s.items.push_back(i);
        }
    }

    // The frames kept, the oldest first
    std::vector<const Shot*> shots() const {
        std::vector<const Shot*> out;
        for (size_t i = count_ - size(); i < count_; i++) out.push_back(&ring_[i % ring_.size()]);
        return out;
    }

    struct Event {
        enum Kind { Back, Gone, Came, Shadow } kind = Back;
        uint32_t id = 0, key = 0, triangles = 0;
        uint64_t from = 0, to = 0;   // missing (Shadow: without it) from this frame, and there again in that one
        uint32_t seen = 0;           // of those, how many with its place in the picture
        bool side = false;           // in what a wide picture adds to the game's own, where the game may leave things out
        float x = 0, y = 0;          // where on the screen, as the game counts it
        float size = 0;              // how tall it is there
        float distance = 0;          // in metres
        float low = 0;               // in metres
    };
    struct Report {
        std::vector<Event> events;   // the ones that take the most of the picture first, kind by kind
        uint32_t cuts = 0;           // the camera somewhere else at once: nothing is followed over one
        uint32_t swaps = 0;          // models that gave way to another at the same place (nearer, farther: another detail)
        uint32_t skipped = 0;        // frames of the game never taken
        float ground = 0;            // the most the ground's height changed from a frame to the next, in metres...
        uint64_t ground_at = 0;      // ... and in which
    };

    // `metre`: the world's units in one. `caster`: what is higher over the ground than so many metres casts no shadow
    Report report(float metre = 1, float caster = 35) const {
        Report out;
        if (!(metre > 0)) metre = 1;
        constexpr uint64_t FORGET = 180;   // (frames away before a copy is taken for another)
        constexpr uint32_t LASTS = 8;      // (what is there for less is a spark, a shot: they come and go by nature)
        struct Track {
            Event e;
            float origin[3] = {}, at[3] = {}, speed[3] = {}, radius = 0;
            uint64_t last = 0, first = 0, dark = 0;   // seen in, begun in, casting no shadow since (0: it casts)
            uint32_t frames = 0, unseen = 0;          // it was there; it was not, with its place in the picture
            bool cast = false, in_picture = false, came = false, over = false;
        };
        std::vector<Track> tracks;
        std::unordered_map<uint32_t, std::vector<size_t>> by_id;
        const std::vector<const Shot*> all = shots();
        const Shot* before = nullptr;
        std::vector<size_t> on;    // the track each model goes on with (SIZE_MAX: none)
        std::vector<bool> taken;   // the tracks that have theirs
        auto distance2 = [](const float* a, const float* b) {
            return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
        };
        // Where a place of the world is on the screen, into the event; false: not in the picture
        auto look = [&](const Shot& s, const float* w, float radius, Event& e) {
            float p[3] = {};
            for (int j = 0; j < 3; j++)
                for (int k = 0; k < 3; k++) p[k] += s.axes[3 * j + k] * (w[j] - s.eye[j]);
            if (-p[2] <= 0.1f * metre) return false;
            const float nx = (s.lens[0] * p[0] + s.lens[2] * p[2]) / -p[2], ny = (s.lens[1] * p[1] + s.lens[3] * p[2]) / -p[2];
            if (std::fabs(nx) > 0.97f * std::max(s.wide, 1.0f) || std::fabs(ny) > 0.97f) return false;
            e.distance = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) / metre;
            e.x = s.view[0] + (nx + 1) / 2 * s.view[2], e.y = s.view[1] + (ny + 1) / 2 * s.view[3];
            e.size = std::fabs(s.lens[1]) * radius / -p[2] * s.view[3];
            e.side = std::fabs(nx) > 1;
            return true;
        };
        auto tell = [&](const Track& t, typename Event::Kind kind, uint64_t from, uint64_t to, uint32_t seen) {
            Event e = t.e;
            e.kind = kind, e.from = from, e.to = to, e.seen = seen;
            out.events.push_back(e);
        };
        // (there for a while, and gone from the picture for good)
        auto close = [&](const Track& t) {
            if (!t.over && t.in_picture && t.unseen > 2) tell(t, Event::Gone, t.last + 1, 0, t.unseen);
        };
        for (const Shot* s : all) {
            const uint64_t now = s->number;
            if (before) {
                const uint64_t steps = now - before->number;
                out.skipped += uint32_t(steps - 1);
                float turn = 0;
                for (int k = 0; k < 9; k++) turn += s->axes[k] * before->axes[k];
                // (more than 20 degrees, or 8 metres, in a frame of the game)
                const float leap = 8 * metre * float(steps);
                if (!s->world || !before->world || turn < 1 + 2 * 0.94f || distance2(s->eye, before->eye) > leap * leap) {
                    out.cuts += s->world && before->world;
                    for (const Track& t : tracks) close(t);
                    tracks.clear(), by_id.clear();
                    before = nullptr;
                } else if (const float up = std::fabs(s->ground - before->ground) / metre; up > out.ground) {
                    out.ground = up, out.ground_at = now;
                }
            }
            if (!s->world) continue;
            // Each model to the nearest copy of it that was about there
            on.assign(s->items.size(), SIZE_MAX);
            taken.assign(tracks.size(), false);
            size_t met = 0;
            for (const Item& i : s->items) {
                const float reach = std::max({0.75f * metre, 0.01f * std::sqrt(distance2(i.at, s->eye))});
                size_t best = SIZE_MAX;
                float least = 1e30f;
                for (size_t n : by_id[i.id]) {
                    const Track& t = tracks[n];
                    if (taken[n] || t.over || now - t.last > FORGET) continue;
                    const float gap = float(now - t.last);
                    const float now_at[3] = {t.origin[0] + t.speed[0] * gap, t.origin[1] + t.speed[1] * gap, t.origin[2] + t.speed[2] * gap};
                    const float slack = reach + 0.5f * (gap - 1) * std::sqrt(t.speed[0] * t.speed[0] + t.speed[1] * t.speed[1] + t.speed[2] * t.speed[2]);
                    if (const float d2 = distance2(now_at, i.origin); d2 < slack * slack && d2 < least) best = n, least = d2;
                }
                if (best == SIZE_MAX) continue;
                on[size_t(&i - s->items.data())] = best, taken[best] = true;
                met += before && tracks[best].last == before->number;
            }
            // (a cut the camera's place does not tell: the world began again from another)
            if (before && 2 * met < std::min(before->items.size(), s->items.size())) {
                out.cuts++;
                for (const Track& t : tracks) close(t);
                tracks.clear(), by_id.clear();
                std::fill(on.begin(), on.end(), SIZE_MAX);
                before = nullptr;
            }
            const size_t old = tracks.size();
            for (const Item& i : s->items) {
                size_t best = on[size_t(&i - s->items.data())];
                if (best == SIZE_MAX) {
                    best = tracks.size();
                    by_id[i.id].push_back(best);
                    tracks.emplace_back().first = now;
                } else if (Track& t = tracks[best]; t.last < before->number && t.unseen) {
                    tell(t, Event::Back, t.last + 1, now, t.unseen);   // (with the place it was missed at)
                }
                Track& t = tracks[best];
                if (t.frames)
                    for (int k = 0; k < 3; k++) t.speed[k] = (i.origin[k] - t.origin[k]) / float(now - t.last);
                std::memcpy(t.origin, i.origin, sizeof(t.origin));
                std::memcpy(t.at, i.at, sizeof(t.at));
                t.radius = i.radius;
                t.e.id = i.id, t.e.key = i.key, t.e.triangles = i.triangles, t.e.low = i.low / metre;
                t.last = now, t.unseen = 0, t.frames++;
                t.in_picture = look(*s, i.at, i.radius, t.e);
                if (t.frames == 1) t.came = before && t.in_picture;
                if (i.low > caster * metre) {
                    if (!t.dark) t.dark = now;
                } else {
                    if (t.dark && t.cast && t.in_picture) tell(t, Event::Shadow, t.dark, now, 0);
                    t.dark = 0, t.cast = true;
                }
            }
            // What is not there, though its place is in the picture
            for (size_t n = 0; n < old; n++) {
                Track& t = tracks[n];
                if (t.last == now || t.over) continue;
                if (now - t.last > FORGET) {
                    close(t);
                    t.over = true;
                    continue;
                }
                const float gap = float(now - t.last);
                const float w[3] = {t.at[0] + t.speed[0] * gap, t.at[1] + t.speed[1] * gap, t.at[2] + t.speed[2] * gap};
                if (t.last == before->number) {
                    if (t.frames <= LASTS) {   // (a spark, a shot)
                        t.over = true;
                        continue;
                    }
                    // Another model begun right there: the same thing, in another detail
                    const float about = std::max(2 * metre, 0.5f * t.radius);
                    for (size_t b = tracks.size(); b-- > 0 && !t.over && tracks[b].first + 2 >= now;) {
                        Track& other = tracks[b];
                        if (other.last != now || b == n || distance2(other.at, w) > about * about) continue;
                        t.over = true, other.came = false;
                        out.swaps++;
                    }
                    if (t.over) continue;
                }
                Event e = t.e;
                if (look(*s, w, t.radius, e)) {
                    if (!t.unseen) t.e = e;
                    t.unseen++;
                }
            }
            before = s;
        }
        for (const Track& t : tracks) close(t);
        for (const Track& t : tracks)
            if (t.came && t.frames > LASTS) tell(t, Event::Came, 0, t.first, 0);
        std::stable_sort(out.events.begin(), out.events.end(), [](const Event& a, const Event& b) {
            return a.kind != b.kind ? a.kind < b.kind : a.size > b.size;
        });
        return out;
    }

    std::string text(float metre, size_t most = 40) const {
        const Report r = report(metre);
        const std::vector<const Shot*> all = shots();
        std::string out;
        char line[256];
        auto add = [&](const char* format, auto... values) {
            snprintf(line, sizeof(line), format, values...);
            out += line;
        };
        if (all.empty()) return "Nothing kept yet\n";
        add("Frames %llu to %llu: %zu kept, %u of the game's never taken, %u camera cuts, %u models swapped for another detail, "
            "the ground's height changed by %.1f m at most in a frame (%llu)\n",
            (unsigned long long)all.front()->number, (unsigned long long)all.back()->number, all.size(), r.skipped, r.cuts, r.swaps, double(r.ground), (unsigned long long)r.ground_at);
        static constexpr const char* TITLES[] = {
            "Missing for a while with their place in the picture, then back",
            "Gone from the picture, and not back",
            "Come into the picture from nowhere",
            "Without the sun's shadow for a while (too high over the ground), then with it again",
        };
        for (int kind = 0; kind < 4; kind++) {
            size_t total = 0, told = 0;
            for (const Event& e : r.events) total += e.kind == kind;
            add("\n%s: %zu\n", TITLES[kind], total);
            for (const Event& e : r.events) {
                if (e.kind != kind || told++ >= most) continue;
                add("  0x%06X copy %08X, %u triangles, %.0f m away, %.0f tall at %.0f, %.0f%s, %.0f m over the ground: ", e.id, e.key, e.triangles,
                    double(e.distance), double(e.size), double(e.x), double(e.y), e.side ? " (outside the game's own picture)" : "", double(e.low));
                if (kind == Event::Gone) add("from frame %llu\n", (unsigned long long)e.from);
                else if (kind == Event::Came) add("in frame %llu\n", (unsigned long long)e.to);
                else add("frames %llu to %llu (%llu)\n", (unsigned long long)e.from, (unsigned long long)(e.to - 1), (unsigned long long)(e.to - e.from));
            }
            if (total > most) add("  ... and %zu more\n", total - most);
        }
        out += "\nEach frame: number, models of the world, the eye, the ground around it\n";
        for (const Shot* s : all)
            add("  %llu %zu  %.2f %.2f %.2f  %.2f\n", (unsigned long long)s->number, s->items.size(), double(s->eye[0]), double(s->eye[1]),
                double(s->eye[2]), double(s->ground));
        return out;
    }

    // All that is kept, for a tool: "NLB1", then of each frame its
    // numbers (number, axes, eye, lens, view, ground, wide), how many items, and them
    std::string raw() const {
        std::string out = "NLB1";
        auto put = [&](const void* p, size_t n) { out.append(static_cast<const char*>(p), n); };
        for (const Shot* s : shots()) {
            const uint32_t n = uint32_t(s->items.size());
            put(&s->number, 8), put(s->axes, 36), put(s->eye, 12), put(s->lens, 16), put(s->view, 16), put(&s->ground, 4), put(&s->wide, 4), put(&n, 4);
            put(s->items.data(), n * sizeof(Item));
        }
        return out;
    }

private:
    const Shot& last() const { return ring_[(count_ - 1) % ring_.size()]; }

    std::vector<Shot> ring_;
    size_t count_ = 0;
};

}   // namespace viewer
