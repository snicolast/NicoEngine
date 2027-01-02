// Pair the corners of two Model 3 scenes after the builder has identified
// repeated models and tracked the camera. One history per builder.
#pragma once
#include "../builder_option.h"
#include "rigid_motion.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <future>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace model3_motion {

class VertexMotion {
    struct SameInstance { uint32_t operator()(uint32_t id) const { return id; } };
    enum class Layout { Vertices, Triangles, Polygons };

public:
    RigidMotion rigid;
    // Optional triangle correspondence. UINT32_MAX requests literal history.
    // A clear mask means still. The upper 29 bits name the previous triangle.
    bool keep_links = false;
    std::vector<uint32_t> links;
    struct Movement { size_t visible, total; };

    // Per builder. A launch override always wins, even on repeated setup.
    void prefer_triangle_index() { triangle_index_.prefer_enabled(); }
    void prefer_batch_triangles() { batch_triangles_.prefer_enabled(); }
    void prefer_fast_links() { fast_links_.prefer_enabled(); }
    void prefer_face_pages() { face_pages_.prefer_enabled(); }   // (it needs the triangle index)

    // Keep back faces in the same index so a face can turn into view.
    template<class Scene, class Instances, class Scenery, class History = SameInstance>
    Movement link_vertices(Scene& scene, const Instances& instances, const std::vector<uint64_t>& keys,
                           const std::vector<uint64_t>& backs, Scenery scenery, const History& history = {}) {
        const size_t drawn = scene.vertices.size();
        links.clear();
        if (keys.size() != drawn || backs.size() != scene.backs.size()) return unpaired(scene);
        const auto key_at = [&](size_t i) { return i < drawn ? keys[i] : backs[i - drawn]; };
        const size_t total = drawn + scene.backs.size();
        if (triangle_index_.enabled()) {
            if (!face_pages_.enabled() || !index_.build_pages(total, key_at))
                index_.build_triangles(total, key_at);
            // A validated triple has one instance and three consecutive keys.
            // Keep the per-corner path for a split face or an irregular frame.
            if (batch_triangles() && index_.triangles && indexed_triangles() && drawn % 3 == 0) {
                if (keep_links && fast_links())
                    return link_triangles<true, true>(scene, instances, keys, backs, scenery, history);
                return fast_links() ? link_triangles<true>(scene, instances, keys, backs, scenery, history)
                                    : link_triangles<false>(scene, instances, keys, backs, scenery, history);
            }
            return link<Layout::Triangles>(scene, instances, key_at, scenery, history);
        }
        index_.reset(total);
        return link<Layout::Vertices>(scene, instances, key_at, scenery, history);
    }

    // For large scenes with consecutive polygon corners (low three bits,
    // starting at zero). Supply visible keys followed by back keys. Reuse
    // the buffer next frame. Only the first corner goes in the index.
    template<class Scene, class Instances, class Scenery>
    Movement link_polygons(Scene& scene, const Instances& instances, std::vector<uint64_t>& keys, Scenery scenery) {
        if (keys.size() != scene.vertices.size() + scene.backs.size()) return unpaired(scene);
        // Size for the actual number of faces, even for partial meshes.
        index_.reset(std::count_if(keys.begin(), keys.end(), [](uint64_t k) { return (k & 7) == 0; }));
        const auto moving = link<Layout::Polygons>(scene, instances, [&](size_t i) { return keys[i]; }, scenery);
        previous_keys_.swap(keys);
        return moving;
    }

    bool batch_triangles() const { return batch_triangles_.enabled(); }

    // Opt in only when scenery is a pure classification of current vertex
    // data. The fast path writes prev after classification, once per corner.
    bool fast_links() const { return fast_links_.enabled(); }
    bool face_pages() const { return face_pages_.enabled(); }

    // Which index the last successful link_vertices call built for the next frame.
    bool indexed_triangles() const { return previous_.triangles && !previous_.vertices.empty(); }

private:
    model3::BuilderOption triangle_index_{"NICO_R3D_MOTION_TRIANGLES"};
    model3::BuilderOption batch_triangles_{"NICO_R3D_LINK_TRIPLES"};
    model3::BuilderOption face_pages_{"NICO_R3D_FACE_PAGES"};
    model3::BuilderOption fast_links_{"NICO_R3D_FAST_LINKS"};

    // Open addressing, keeping both tables' storage between builds. A key
    // used more than once always refers to the first vertex that had it.
    struct Index {
        static constexpr uint32_t empty = ~0u;
        std::vector<uint64_t> keys;
        std::vector<uint32_t> vertices;
        uint32_t mask = 0;
        bool triangles = false;

        // Nearby faces of one instance normally arrive together. One table
        // lookup covers a group of consecutive face numbers. Each face has
        // two independent slots, even if its first occurrence was a triangle.
        static constexpr unsigned shift = 7;
        static constexpr unsigned width = 1u << (shift - 2);
        using Page = std::array<uint32_t, width>;
        std::vector<Page> pages;
        bool paged = false;
        static uint32_t offset(uint64_t key) {
            return ((uint32_t(key) >> 2) & (width - 2)) | uint32_t((key & 7) == 3);
        }

        void reset(size_t count) {
            paged = false;
            triangles = false;
            size_t size = 1024;
            while (size < 2 * count) size *= 2;
            keys.resize(size);
            vertices.assign(size, empty);
            mask = uint32_t(size - 1);
        }

        uint32_t slot(uint64_t key) const {
            uint32_t at = uint32_t((key * 0x9E3779B97F4A7C15ull) >> 32) & mask;
            while (vertices[at] != empty && keys[at] != key) at = (at + 1) & mask;
            return at;
        }

        void insert(uint64_t key, uint32_t i) {
            const auto at = slot(key);
            if (vertices[at] == empty) {
                keys[at] = key;
                vertices[at] = i;
            }
        }

        // Preserve the full instance, pass and face key. Invalid triples
        // and sparse streams are rebuilt by the ordinary index.
        template<class KeyAt>
        bool build_pages(size_t count, KeyAt key_at) {
            if (!count || count % 3) return false;
            const size_t limit = count / 12 + 32;
            reset(limit);
            uint64_t last = ~uint64_t(0);
            uint32_t page = empty;
            size_t used = 0;
            for (size_t i = 0; i < count; i += 3) {
                const uint64_t key = key_at(i);
                const auto corner = key & 7;
                if ((corner != 0 && corner != 3) || key_at(i + 1) != key + 1 || key_at(i + 2) != key + 2)
                    return false;
                const uint64_t tag = key >> shift;
                if (tag != last) {
                    const auto at = slot(tag);
                    page = vertices[at];
                    if (page == empty) {
                        if (used == limit) return false;
                        if (used == pages.size()) pages.emplace_back();
                        vertices[at] = page = uint32_t(used++);
                        keys[at] = tag;
                        pages[page].fill(empty);
                    }
                    last = tag;
                }
                auto& first = pages[page][offset(key)];
                if (first == empty) first = uint32_t(i);
            }
            return paged = triangles = true;
        }

        // The kit emits 0,1,2 and optionally 3,4,5. Index each triple
        // separately: if a triangle and a quad share a key, corners 3..5
        // belong to the first quad, even when the triangle came first.
        template<class KeyAt>
        void build_triangles(size_t count, KeyAt key_at) {
            if (count && count % 3 == 0) {
                reset(count / 3);
                triangles = true;
                for (size_t i = 0; i < count; i += 3) {
                    const auto key = key_at(i);
                    const auto corner = key & 7;
                    if ((corner != 0 && corner != 3) || key_at(i + 1) != key + 1 || key_at(i + 2) != key + 2) {
                        triangles = false;
                        break;
                    }
                    insert(key, uint32_t(i));
                }
                if (triangles) return;
            }
            // Partial or reordered faces need the first occurrence of
            // each exact key. Discard any partially built triangle table.
            reset(count);
            for (size_t i = 0; i < count; ++i) insert(key_at(i), uint32_t(i));
        }

        uint32_t find(uint64_t key) const {
            if (vertices.empty()) return empty;
            if (!paged) return vertices[slot(key)];
            if ((key & 7) != 0 && (key & 7) != 3) return empty;
            const uint32_t page = vertices[slot(key >> shift)];
            return page == empty ? empty : pages[page][offset(key)];
        }

        // The previous index is read-only during a pass. Cache misses too.
        struct Cursor {
            const Index& index;
            uint64_t last = ~uint64_t(0);
            const Page* page = nullptr;
            uint32_t find(uint64_t key) {
                if (!index.paged) return index.vertices[index.slot(key)];
                const uint64_t tag = key >> shift;
                if (tag != last) {
                    last = tag;
                    const uint32_t pos = index.vertices[index.slot(tag)];
                    page = pos == empty ? nullptr : &index.pages[pos];
                }
                return page ? (*page)[offset(key)] : empty;
            }
        };
    };

    // Neighbouring corners usually share one lookup. Cache the actual
    // key since a turn or a rigid transform can skip individual corners.
    struct TriangleLookup {
        uint64_t last = ~uint64_t(0);
        uint32_t first = Index::empty;

        uint32_t find(const Index& previous, uint64_t key) {
            // The previous frame may have needed the full index, even
            // when the current one is regular (and vice versa).
            if (!previous.triangles) return previous.find(key);
            const auto corner = uint32_t(key & 7);
            if (corner >= 6) return Index::empty;
            const auto offset = corner % 3;
            const auto base = key - offset;
            if (base != last) {
                first = previous.find(base);
                last = base;
            }
            return first == Index::empty ? Index::empty : first + offset;
        }
    };

    Index index_, previous_;
    bool polygons_ = false;
    std::vector<uint64_t> previous_keys_;
    std::vector<std::array<float, 3>> positions_, next_positions_;
    std::unordered_map<uint32_t, std::array<float, 9>> axes_, previous_axes_;
    std::unordered_set<uint32_t> spinning_;

    // A builder may have removed geometry without its matching keys.
    // Display this frame as-is and never pair through the broken history.
    template<class Scene>
    Movement unpaired(Scene& scene) {
        previous_.vertices.clear();
        previous_axes_.clear();
        rigid = {};
        for (auto* list : {&scene.vertices, &scene.backs})
            for (auto& v : *list) std::memcpy(v.prev, v.pos, sizeof(v.pos));
        return {};
    }

    template<class Instances, class History>
    void check_turns(const Instances& instances, const History& history) {
        axes_.clear();
        spinning_.clear();
        for (const auto& list : instances)
            for (const auto& in : list) {
                auto& a = axes_[in.key];
                std::memcpy(a.data(), in.axes, 9 * sizeof(float));
                const auto it = previous_axes_.find(history(in.key));
                if (it == previous_axes_.end()) continue;
                // Blending corners across a turn over 30 degrees folds faces.
                float trace = 0;
                for (int i = 0; i < 9; ++i) trace += a[i] * it->second[i];
                if (trace < 1.0f + 2.0f * 0.866f) spinning_.insert(in.key);
            }
        previous_axes_.swap(axes_);
    }

    template<bool write_on_reject = false, class Vertex>
    bool use_previous(Vertex& v, const float* p, bool world) const {
        const float dx = p[0] - v.pos[0], dy = p[1] - v.pos[1], dz = p[2] - v.pos[2];
        const float limit = rigid.travel_limit(v.pos[2], world);
        if (dx * dx + dy * dy + dz * dz > limit * limit) {
            if constexpr (write_on_reject) std::memcpy(v.prev, v.pos, sizeof(v.pos));
            return false;
        }
        std::memcpy(v.prev, p, sizeof(v.prev));
        return dx != 0 || dy != 0 || dz != 0;
    }

    // Both indices contain complete triangles. Share the history lookup,
    // but keep the scenery test, distance limit and movement count per corner.
    template<bool fast, bool collect = false, class Scene, class Instances, class Scenery, class History>
    Movement link_triangles(Scene& scene, const Instances& instances, const std::vector<uint64_t>& keys,
                            const std::vector<uint64_t>& backs, Scenery scenery, const History& history = {}) {
        check_turns(instances, history);
        const size_t drawn = keys.size();
        next_positions_.resize(drawn + backs.size());
        if constexpr (collect) links.assign((drawn + backs.size()) / 3, ~0u);
        // (from a triangle's first corner to another's: each corner is told by
        // what was there before, and no other's answer)
        auto process = [&](auto& vertices, const std::vector<uint64_t>& ids, size_t base, size_t from, size_t to) {
            Index::Cursor cursor{previous_};
            size_t moved = 0;
            uint32_t last = 0;
            uint64_t remap = 0;
            bool spin = false;
            const Transform* transform = nullptr;
            for (size_t i = from; i < to; i += 3) {
                auto key = ids[i];
                const auto instance = uint32_t(key >> 32);
                if (i == from || instance != last) {
                    last = instance;
                    remap = uint64_t(history(instance) ^ instance) << 32;
                    spin = spinning_.count(instance) != 0;
                    transform = rigid.find(instance);
                }
                key ^= remap;
                if constexpr (fast) {
                    if (!spin && transform) {
                        // A rigid world corner never reads keyed history. Only
                        // look up the triangle if an actor needs it as well.
                        const bool world[] = {
                            scenery(vertices[i]), scenery(vertices[i + 1]), scenery(vertices[i + 2])
                        };
                        const auto was = world[0] && world[1] && world[2] ? Index::empty : cursor.find(key);
                        for (size_t c = 0; c < 3; ++c) {
                            auto& v = vertices[i + c];
                            std::memcpy(next_positions_[base + i + c].data(), v.pos, sizeof(v.pos));
                            if (world[c]) {
                                transform->apply(v.pos, v.prev);
                                moved += std::memcmp(v.pos, v.prev, sizeof(v.pos)) != 0;
                            } else if (was != Index::empty) {
                                moved += use_previous<true>(v, positions_[was + c].data(), false);
                            } else {
                                std::memcpy(v.prev, v.pos, sizeof(v.pos));
                            }
                        }
                        continue;
                    }
                }
                const auto was = spin ? Index::empty : cursor.find(key);
                uint32_t mask = 0;
                for (size_t c = 0; c < 3; ++c) {
                    auto& v = vertices[i + c];
                    // Keep next frame's history while the vertex is in cache.
                    std::memcpy(next_positions_[base + i + c].data(), v.pos, sizeof(v.pos));
                    if constexpr (fast) {
                        // No transform here. A miss or a turn stays in place.
                        if (was == Index::empty) {
                            std::memcpy(v.prev, v.pos, sizeof(v.pos));
                        } else {
                            const bool active = use_previous<true>(v, positions_[was + c].data(), scenery(v));
                            moved += active;
                            if constexpr (collect) mask |= uint32_t(active) << c;
                        }
                    } else {
                        std::memcpy(v.prev, v.pos, sizeof(v.pos));
                        if (spin) continue;
                        const bool world = scenery(v);
                        if (transform && world) {
                            transform->apply(v.pos, v.prev);
                            moved += std::memcmp(v.pos, v.prev, sizeof(v.pos)) != 0;
                        } else if (was != Index::empty) {
                            moved += use_previous(v, positions_[was + c].data(), world);
                        }
                    }
                }
                if constexpr (collect)
                    links[(base + i) / 3] = mask ? (uint32_t(was / 3) << 3) | mask : 0;
            }
            return moved;
        };
        auto part = [&](size_t from, size_t to) {   // of the two lists, one after the other
            Movement m{};
            if (from < drawn) m.visible = process(scene.vertices, keys, 0, from, std::min(to, drawn));
            m.total = m.visible;
            if (to > drawn) m.total += process(scene.backs, backs, drawn, std::max(from, drawn) - drawn, to - drawn);
            return m;
        };
        // A heavy scene's are linked in parts beside each other (fast_links
        // promises that `scenery` only looks at the corner it is given)
        const size_t total = drawn + backs.size();
        constexpr size_t PARTS = 3, ENOUGH = 60000;   // (fewer are done sooner than a thread starts)
        Movement moving{};
        if (!fast || total < ENOUGH) {
            moving = part(0, total);
        } else {
            const size_t each = total / (3 * PARTS) * 3;
            std::array<std::future<Movement>, PARTS - 1> others;
            for (size_t k = 1; k < PARTS; ++k)
                others[k - 1] = std::async(std::launch::async, part, k * each, k + 1 == PARTS ? total : (k + 1) * each);
            moving = part(0, each);
            for (auto& other : others) {
                const Movement m = other.get();
                moving.visible += m.visible, moving.total += m.total;
            }
        }
        std::swap(previous_, index_);
        positions_.swap(next_positions_);
        return moving;
    }

    template<Layout layout, class Scene, class Instances, class KeyAt, class Scenery, class History = SameInstance>
    Movement link(Scene& scene, const Instances& instances, KeyAt key_at, Scenery scenery, const History& history = {}) {
        check_turns(instances, history);
        const size_t drawn = scene.vertices.size(), total = drawn + scene.backs.size();
        constexpr bool polygons = layout == Layout::Polygons;
        if (polygons_ != polygons) {
            previous_.vertices.clear();
            polygons_ = polygons;
        }
        Movement moving{};
        TriangleLookup triangle;
        uint32_t last = 0;
        uint64_t remap = 0;
        bool spin = false;
        const Transform* transform = nullptr;
        for (size_t i = 0; i < total; ++i) {
            auto& v = i < drawn ? scene.vertices[i] : scene.backs[i - drawn];
            std::memcpy(v.prev, v.pos, sizeof(v.pos));
            uint64_t key = key_at(i);
            const uint32_t corner = polygons ? uint32_t(key & 7) : 0;
            if constexpr (layout != Layout::Triangles) {
                if (corner == 0) index_.insert(key, uint32_t(i));
            }
            const auto instance = uint32_t(key >> 32);
            if (i == 0 || instance != last) {
                last = instance;
                remap = uint64_t(history(instance) ^ instance) << 32;
                spin = spinning_.count(instance) != 0;
                transform = rigid.find(instance);
            }
            key ^= remap;
            if (spin) continue;
            const bool world = scenery(v);
            auto moved = [&] {
                ++moving.total;
                if (i < drawn) ++moving.visible;
            };
            if (transform && world) {
                transform->apply(v.pos, v.prev);
                if (std::memcmp(v.pos, v.prev, sizeof(v.pos)) != 0) moved();
                continue;
            }
            const auto was = layout == Layout::Triangles ? triangle.find(previous_, key)
                                                         : previous_.find(key - corner);
            if (was == Index::empty) continue;
            const size_t j = size_t(was) + corner;
            if constexpr (polygons) {
                // A quad may now be a triangle, or be followed by another face.
                if (j >= previous_keys_.size() || previous_keys_[j] != key) continue;
            }
            if (use_previous(v, positions_[j].data(), world)) moved();
        }
        std::swap(previous_, index_);
        positions_.resize(total);
        for (size_t i = 0; i < drawn; ++i) std::memcpy(positions_[i].data(), scene.vertices[i].pos, 3 * sizeof(float));
        for (size_t i = 0; i < scene.backs.size(); ++i)
            std::memcpy(positions_[drawn + i].data(), scene.backs[i].pos, 3 * sizeof(float));
        return moving;
    }
};

}   // namespace model3_motion
