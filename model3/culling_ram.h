// A word of a frame's culling RAM by its address (docs/real3d_spec.md 1 of
// the games: word addresses, low from 0 at 0x8C000000, high from 0x800000 at
// 0x8E000000, 0x4000 words a 64 KB page), the same in every game: their own
// readers of the memory are not (one game's are for its builder alone)
#pragma once
#include <cstdint>
#include <cstring>

#include "r3d_state.h"   // the game's this is compiled with

namespace culling_ram {

constexpr uint32_t PAGE_WORDS = 0x4000, LOW_PAGE = 0x8C00, HIGH_PAGE = 0x8E00;

inline bool valid(uint32_t a) {
    a &= 0xFFFFFF;
    return a < 0x100000 || (a >= 0x800000 && a < 0x840000);
}
// The page's key in R3DFrameState::pages, and the word in it
inline uint32_t page_of(uint32_t a, uint32_t& word) {
    a &= 0xFFFFFF;
    const bool high = a >= 0x800000;
    const uint32_t w = high ? a & 0x3FFFF : a;
    word = w % PAGE_WORDS;
    return (high ? HIGH_PAGE : LOW_PAGE) + w / PAGE_WORDS;
}
// 0 where the frame has no such page, or no such address
inline uint32_t read(const R3DFrameState& state, uint32_t a) {
    if (!valid(a)) return 0;
    uint32_t word;
    const auto it = state.pages.find(page_of(a, word));
    if (it == state.pages.end()) return 0;
    uint32_t v;
    memcpy(&v, it->second->data() + word * 4, 4);
    return v;
}
inline float read_float(const R3DFrameState& state, uint32_t a) {
    const uint32_t v = read(state, a);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

}  // namespace culling_ram
