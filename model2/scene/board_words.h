/* What the board makes of an instance.
 *
 * The words the geometry processor hands the rasterizer for one object (the object's first
 * three words, the strip's two first points, then each polygon's attributes, light, texture
 * detail and its own points, all placed by the matrix and through the lens), worked out from a
 * mesh and an instance alone: each point placed once, each face lit from its normal. It is the
 * board's arithmetic step by step, so the words are the board's bit for bit. That is the proof
 * that a mesh and an instance hold all the board had (reference/scene_check.h), and it is what
 * a renderer's shader has to do. */
#pragma once
#include "draw_list.h"
#include "mesh.h"
#include <array>
#include <cstdint>
#include <vector>

namespace model2 {

struct BoardWords
{
  std::vector<uint32_t> words;
  std::vector<uint32_t> lights;                 /* which of `words` hold a polygon's light (bits 15 to 22; bit 23: seen from behind),
                                                 * for a port that lights them its own way */
  std::vector<std::array<float, 3>> placed;     /* the mesh's points before the camera (not yet through the lens) */
};

void board_words(const Instance &in, const Setup &setup, BoardWords &out);

}  // namespace model2
