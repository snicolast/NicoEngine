// Scratch tables for a single frame of world tracking. Rows stay together
// for the camera and fade passes. Only the indices are probed. Keys include
// zero and UINT32_MAX, so the empty marker belongs to the index, not the key.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define NICO_PLACES_SSE2 1
#endif

namespace model3_world {

// Where the copies of one model stood in the world lately, the newest frame
// first. A tile of the ground drawn eighty times over, each time somewhere
// else, leaves ten thousand of them in two seconds, and each new one is
// looked for among them all: the three coordinates stay apart, to go through
// them four at a time.
class PlaceList {
    std::vector<float> at_[3];
    std::vector<uint64_t> frame_;
    std::vector<float> fade_;

public:
    static constexpr float SAME = 4.0f;   // two places nearer than this are one (the three differences added up)

    size_t size() const { return frame_.size(); }
    size_t capacity() const { return frame_.capacity(); }
    bool empty() const { return frame_.empty(); }
    void clear() {
        for (auto& axis : at_) axis.clear();
        frame_.clear(), fade_.clear();
    }
    uint64_t frame(size_t i) const { return frame_[i]; }
    float fade(size_t i) const { return fade_[i]; }
    void push(const float place[3], uint64_t frame, float fade) {
        for (int k = 0; k < 3; k++) at_[k].push_back(place[k]);
        frame_.push_back(frame), fade_.push_back(fade);
    }
    // The first of [from, to) nearer to `place` than `reach`, or `to`
    size_t first_near(const float place[3], float reach, size_t from, size_t to) const {
        const float *x = at_[0].data(), *y = at_[1].data(), *z = at_[2].data();
        size_t i = from;
#ifdef NICO_PLACES_SSE2
        const __m128 px = _mm_set1_ps(place[0]), py = _mm_set1_ps(place[1]), pz = _mm_set1_ps(place[2]);
        const __m128 near4 = _mm_set1_ps(reach), sign = _mm_set1_ps(-0.0f);
        for (; i + 4 <= to; i += 4) {
            const __m128 dx = _mm_andnot_ps(sign, _mm_sub_ps(_mm_loadu_ps(x + i), px));
            const __m128 dy = _mm_andnot_ps(sign, _mm_sub_ps(_mm_loadu_ps(y + i), py));
            const __m128 dz = _mm_andnot_ps(sign, _mm_sub_ps(_mm_loadu_ps(z + i), pz));
            if (_mm_movemask_ps(_mm_cmplt_ps(_mm_add_ps(_mm_add_ps(dx, dy), dz), near4))) break;
        }
#endif
        for (; i < to; i++)
            if (std::fabs(x[i] - place[0]) + std::fabs(y[i] - place[1]) + std::fabs(z[i] - place[2]) < reach) return i;
        return to;
    }
    // Whether any is from the last `memory` frames
    bool lately(uint64_t now, uint64_t memory) const {
        for (const uint64_t frame : frame_)
            if (now - frame <= memory) return true;
        return false;
    }
    // Those of `before` from the last `memory` frames, but for the places
    // this list has. Each of them was looked for among those ahead of it as
    // it was kept, save the ones its newest frame drew: only these are
    // compared with one another
    void keep(const PlaceList& before, uint64_t now, uint64_t memory) {
        const size_t drawn = size();
        for (size_t i = 0; i < before.size(); i++) {
            if (now - before.frame_[i] > memory) continue;
            const float place[3] = {before.at_[0][i], before.at_[1][i], before.at_[2][i]};
            const size_t to = before.frame_[i] == before.frame_[0] ? size() : drawn;
            if (first_near(place, SAME, 0, to) == to) push(place, before.frame_[i], before.fade_[i]);
        }
    }
};

template<class T>
class FrameTable {
    using Row = std::pair<uint32_t, T>;
    static constexpr bool is_list = requires(T& t) { t.clear(); t.size(); t.capacity(); };
    std::vector<Row> rows_;
    std::vector<uint32_t> slots_;
    size_t used_ = 0;

    size_t slot(uint32_t key) const {
        const size_t mask = slots_.size() - 1;
        size_t i = size_t((uint64_t(key) * 0x9e3779b97f4a7c15ull) >> 32) & mask;
        while (slots_[i] && rows_[slots_[i] - 1].first != key) i = (i + 1) & mask;
        return i;
    }

public:
    // No erases within a frame. Keep the scratch storage across frames,
    // but do not strand a large list at each row as the draw order changes.
    void clear() {
        if constexpr (is_list) {
            rows_.resize(used_);
            for (auto& row : rows_) {
                auto& list = row.second;
                if (list.size() < list.capacity() / 2) list = T{};
                else list.clear();
            }
        }
        used_ = 0;
        std::fill(slots_.begin(), slots_.end(), 0u);
    }
    size_t size() const { return used_; }
    auto begin() const { return rows_.begin(); }
    auto end() const { return rows_.begin() + used_; }
    auto find(uint32_t key) const {
        uint32_t i = used_ ? slots_[slot(key)] : 0;
        return i ? begin() + (i - 1) : end();
    }
    size_t count(uint32_t key) const { return find(key) != end(); }
    T& operator[](uint32_t key) {
        if (used_ * 2 >= slots_.size()) {
            slots_.assign(std::max<size_t>(64, slots_.size() * 2), 0u);
            for (size_t i = 0; i < used_; ++i) slots_[slot(rows_[i].first)] = uint32_t(i + 1);
        }
        auto& index = slots_[slot(key)];
        if (!index) {
            if (used_ == rows_.size()) rows_.emplace_back();
            Row& row = rows_[used_];
            row.first = key;
            if constexpr (!is_list) row.second = {};
            index = uint32_t(++used_);
        }
        return rows_[index - 1].second;
    }
};
}  // namespace model3_world
