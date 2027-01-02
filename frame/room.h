// Room for the long lists that are filled again for every frame (a frame's
// vertices). Memory costs nothing when it is set aside and a good deal the
// first time it is written to: a list that grew by what each frame was short
// of was new memory from end to end every time a scene got a little heavier,
// and took twice as long to fill. One that has grown large is given far more
// than it asks for, and pays only for what each frame adds.
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace nico {

// What was in the list is not kept when it has to grow
template <class T>
void make_room(std::vector<T>& list, size_t need, size_t least = 3u << 17) {
    constexpr size_t LARGE = 1u << 15;
    if (list.capacity() >= need) return;
    std::vector<T>().swap(list);   // (never both at once)
    list.reserve(need < LARGE ? need * 2 : std::max(need + need / 2, least));
}

}   // namespace nico
