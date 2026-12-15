// Scratch tables for a single frame of world tracking. Rows stay together
// for the camera and fade passes. Only the indices are probed. Keys include
// zero and UINT32_MAX, so the empty marker belongs to the index, not the key.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace model3_world {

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
