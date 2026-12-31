// The kit's find_pieces() or the renderer supplies one piece number per
// submitted object, -1 for a non-scenery draw. No nearest-box fallback.
#pragma once
#include "world.h"
#include "../scene/draw_list.h"
#include "../../frame/viewport_pick.h"
#include <span>

namespace model2::world {
inline nico::inspection::Hit pick_piece(const World& world, uint64_t session, const DrawList& list,
                                        std::span<const int> pieces, int slot) {
    return nico::inspection::from_slot(nico::inspection::Source::lists, session, world.id, slot,
        list.instances.size(), [&](size_t i) -> std::optional<uint64_t> {
            if (pieces.size() != list.instances.size()) return {};
            const int piece = pieces[i];
            if (piece < 0 || size_t(piece) >= world.pieces.size()) return {};
            return uint64_t(piece);
        });
}
} // namespace model2::world
