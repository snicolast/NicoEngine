// A draw slot is local to this frame. Only its verified placement may
// survive a frame change. Never persist these keys in a Mod.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace nico::inspection {
enum class Source { lists, observations };

struct Key {
    Source source;
    uint64_t session, world, item;
    bool operator==(const Key&) const = default;
};

struct Hit {
    int slot = -1;                  // -1 means background
    std::optional<Key> key;         // empty for a frame-only pick
};

// Each kit decides which draw won the pixel. Resolve that slot through
// the same list or frame the viewport just displayed. Piece 0 is valid.
template<class Resolve>
Hit from_slot(Source source, uint64_t session, uint64_t world, int slot, size_t count, Resolve resolve) {
    if (slot < 0 || size_t(slot) >= count) return {};
    Hit result{slot, {}};
    if (session) {
        const std::optional<uint64_t> item = resolve(size_t(slot));
        if (item) result.key = Key{source, session, world, *item};
    }
    return result;
}
} // namespace nico::inspection
