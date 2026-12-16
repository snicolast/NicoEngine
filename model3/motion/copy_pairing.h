// Match repeated instances before Motion Smooth links their vertices.
// A game may reorder its display list between frames. Order alone would
// then interpolate a counter element towards its neighbour.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace model3_motion {

using CopyRemap = std::unordered_map<uint32_t, uint32_t>;

// Resolve repeated paths without owning the game's history. A custom
// builder can recover models that changed path before applying the map.
template<class Instance, class Previous>
class CopyMatcher {
    struct Pair { float d; uint32_t a, b; };
    static constexpr uint32_t limit = 64;
    using Copies = std::vector<Instance*>;
    using Old = std::vector<const Previous*>;

    std::unordered_map<uint32_t, Copies> now_;
    std::unordered_map<uint32_t, Old> before_;
    std::vector<Pair> scratch_;
    enum class Mode { GameDefault, Reference, Fast };
    Mode mode_;

    // The original per-group storage for A/B runs.
    struct Reference {
        std::vector<uint32_t> key;
        std::vector<bool> paired, taken;
        std::unordered_set<uint32_t> used;
        Reference(size_t n, size_t m) : key(n), paired(n), taken(m) {}
        void remember(uint32_t k) { used.insert(k); }
        bool contains(uint32_t k) const { return used.count(k) != 0; }
    };

    // One assignment per current copy, including those with no old partner.
    // Only unmatched copies need to check which keys are already in use.
    struct Bounded {
        std::array<uint32_t, limit> key, used;
        std::array<bool, limit> paired{}, taken{};
        size_t count = 0;
        void remember(uint32_t k) { used[count++] = k; }
        bool contains(uint32_t k) const {
            return std::find(used.begin(), used.begin() + count, k) != used.begin() + count;
        }
    };

    template<class Assignments, class Mix>
    void match(uint32_t path, const Copies& copies, const Old& old, std::vector<Pair>& pairs,
               Assignments& out, Mix mix, CopyRemap& rekey) {
        // Keep insertion order and the same distance-only sort, including ties.
        for (uint32_t a = 0; a < copies.size(); ++a)
            for (uint32_t b = 0; b < old.size(); ++b) {
                float d = 0;
                for (int c = 0; c < 3; ++c) d += std::fabs(copies[a]->origin[c] - old[b]->origin[c]);
                // The list-order partner wins unless another is clearly closer.
                if (copies[a]->key == old[b]->key) d *= 0.5f;
                pairs.push_back({d, a, b});
            }
        std::sort(pairs.begin(), pairs.end(), [](const Pair& x, const Pair& y) { return x.d < y.d; });
        for (const Pair& p : pairs)
            if (!out.paired[p.a] && !out.taken[p.b]) {
                out.paired[p.a] = out.taken[p.b] = true;
                out.key[p.a] = old[p.b]->key;
                out.remember(old[p.b]->key);
            }
        uint32_t n = 0;
        for (uint32_t a = 0; a < copies.size(); ++a) {
            if (out.paired[a]) continue;
            uint32_t k;
            do k = mix(path, n++);
            while (out.contains(k));
            out.remember(k);
            out.key[a] = k;
        }
        for (uint32_t a = 0; a < copies.size(); ++a) {
            if (out.key[a] == copies[a]->key) continue;
            rekey[copies[a]->key] = out.key[a];
            copies[a]->key = out.key[a];
        }
    }

    static Mode setting() {
        const char* value = std::getenv("NICO_R3D_PAIR_COPIES");
        if (!value || !*value) return Mode::GameDefault;
        return std::strcmp(value, "1") == 0 ? Mode::Fast : Mode::Reference;
    }

public:
    CopyMatcher() : mode_(setting()) {}
    explicit CopyMatcher(bool fast) : mode_(fast ? Mode::Fast : Mode::Reference) {}

    // A game can opt in during setup without overriding a launch setting.
    void prefer_fast() {
        if (mode_ == Mode::GameDefault) mode_ = Mode::Fast;
    }
    bool fast() const { return mode_ == Mode::Fast; }

    // Updates instance keys in place. Each entry maps an original key
    // directly to its replacement, including when two copies swap.
    template<class Mix>
    void match_paths(std::vector<std::vector<Instance>>& viewports, const std::vector<Previous>& previous,
                     CopyRemap& rekey, Mix mix) {
        // Reuse lists but drop long-dead paths when changing stages.
        if (now_.size() > 4096) now_.clear();
        if (before_.size() > 4096) before_.clear();
        for (auto& [path, list] : now_) list.clear();
        for (auto& [path, list] : before_) list.clear();
        rekey.clear();
        for (auto& list : viewports)
            for (Instance& in : list) now_[in.path].push_back(&in);
        for (const Previous& p : previous) before_[p.path].push_back(&p);

        for (auto& [path, copies] : now_) {
            if (copies.empty()) continue;
            auto it = before_.find(path);
            if (it == before_.end() || it->second.empty()) continue;
            const Old& old = it->second;
            if (copies.size() == 1 && old.size() == 1) continue;
            if (copies.size() > limit || old.size() > limit) continue;
            if (fast()) {
                scratch_.clear();
                Bounded assigned;
                match(path, copies, old, scratch_, assigned, mix, rekey);
            } else {
                std::vector<Pair> pairs;
                Reference assigned(copies.size(), old.size());
                match(path, copies, old, pairs, assigned, mix, rekey);
            }
        }
    }
};

inline void remap_copy_runs(std::vector<uint64_t>& keys, const CopyRemap& rekey) {
    // Adjacent corners usually share the high word. Look it up once per
    // run, always using the original id, even when two ids swap places.
    size_t i = 0;
    while (i < keys.size()) {
        const uint32_t id = uint32_t(keys[i] >> 32);
        const auto it = rekey.find(id);
        if (it == rekey.end()) {
            do ++i; while (i < keys.size() && uint32_t(keys[i] >> 32) == id);
        } else {
            const uint64_t high = uint64_t(it->second) << 32;
            do {
                keys[i] = high | uint32_t(keys[i]);
                ++i;
            } while (i < keys.size() && uint32_t(keys[i] >> 32) == id);
        }
    }
}

// The usual builder owns the history and two separate vertex streams.
template<class Instance>
class CopyPairing {
    struct Previous {
        uint32_t key, path;
        float origin[3];
    };
    using Keys = std::vector<uint64_t>;
    CopyMatcher<Instance, Previous> matcher_;
    std::vector<Previous> previous_;
    CopyRemap rekey_;

    void remap(Keys& keys) const {
        if (!fast()) {
            for (uint64_t& k : keys) {
                auto it = rekey_.find(uint32_t(k >> 32));
                if (it != rekey_.end()) k = uint64_t(it->second) << 32 | (k & 0xFFFFFFFFull);
            }
            return;
        }
        remap_copy_runs(keys, rekey_);
    }

public:
    CopyPairing() = default;
    explicit CopyPairing(bool fast) : matcher_(fast) {}
    void prefer_fast() { matcher_.prefer_fast(); }
    bool fast() const { return matcher_.fast(); }

    // Once per build, including empty frames. Both key lists carry the
    // instance id in the high word, and polygon and corner in the low word.
    template<class Mix>
    void pair(std::vector<std::vector<Instance>>& viewports, Keys& visible, Keys& backs, Mix mix) {
        matcher_.match_paths(viewports, previous_, rekey_, mix);
        if (!rekey_.empty()) {
            remap(visible);
            remap(backs);
        }
        previous_.clear();
        for (const auto& list : viewports)
            for (const Instance& in : list)
                previous_.push_back({in.key, in.path, {in.origin[0], in.origin[1], in.origin[2]}});
    }
};

}  // namespace model3_motion
