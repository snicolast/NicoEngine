/* The cracks between a world's pieces, closed (weld.h): each piece whose corners move gets a
 * model of its own, the same faces with those corners where the next piece's are. Done once for
 * a world, which is then drawn with these instead of the game's models. */
#pragma once
#include "world.h"
#include "../scene/mesh.h"
#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

namespace model2::world {

struct Seams
{
  std::vector<std::shared_ptr<const Mesh>> mesh;   /* for each of World::pieces: its own, or null (its model's is right as it is) */
  size_t corners = 0, moved = 0, joined = 0;       /* looked at, moved, and pieces with a model of their own */
};

/* mesh_of: a model's mesh by the game's number for it; null leaves its pieces as they are. Corners
 * nearer than `gap` become one, but not two of one piece (a poster's dark edge is a face a little
 * bigger behind it) nor of two that are each other's other dressing (Piece::clashes) */
Seams close_seams(const World &world, const std::function<const Mesh *(uint32_t model)> &mesh_of, float gap = 0.01f);

}  // namespace model2::world
