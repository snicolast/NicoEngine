/* The kit's list of instances against the board's own work, list by list.
 *
 * For every display list, MAME's geometry engine makes its polygons (board_video.h) and the kit
 * reads the same list into instances (scene/display_list.h). Then:
 *  - each instance's words for the rasterizer, worked out from its mesh, matrix, light and lens
 *    (scene/board_words.h), have to be the ones the geometry engine gave it, bit for bit;
 *  - the whole list of instances, given to a second rasterizer in place of the display list,
 *    has to leave the same polygons in the same order of depth: windows, sort settings, loose
 *    polygons and the rasterizer's memory are all in the list too.
 * What a renderer draws from a DrawList is then what the board had, all of it. */
#pragma once
#include "board_video.h"
#include "board_words.h"
#include "draw_list.h"
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

struct SceneCheck
{
  uint64_t lists = 0, objects = 0, faces = 0, loose = 0, setups = 0, windows = 0, polygons = 0, most_objects = 0, most_polygons = 0;
  uint64_t models_in_ram = 0, textures_in_ram = 0, memories = 0;
  uint64_t objects_wrong = 0, lists_wrong = 0;   /* 0 when all is well */

  SceneCheck(const std::vector<uint16_t> &texture_rom, const std::vector<uint32_t> &polygon_rom);
  /* before board.geo_parse() */
  void watch(BoardVideo &board);
  /* after it, with the list the kit read of the same buffer RAM. What is wrong is printed, the
   * first times */
  bool compare(const BoardVideo &board, const model2::DrawList &list);
  void report() const;

private:
  void replay(const model2::DrawList &list);
  std::unique_ptr<BoardVideo> again_;
  std::vector<uint32_t> words_;       /* the board's, of all the objects */
  std::vector<size_t> ends_;          /* where each object's end */
  model2::BoardWords ours_;
};
