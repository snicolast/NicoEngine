/* What the game on the board (model2/board) has on screen: its display list read at the vblanks
 * the board would start on it, with the registers that go with it. */
#pragma once
#include "display_list.h"
#include "model2_board.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace model2 {

struct BoardScene
{
  /* what the models are painted with and what they are made of, as romtool.py takes them from
   * the ROM set, filled up with zeros to a power of two: an address past it comes round */
  std::vector<uint16_t> texture_rom;
  std::vector<uint32_t> polygon_rom;
  std::unique_ptr<DisplayList> display;
  DrawList list;              /* the last one read */
  uint64_t lists = 0, unfinished = 0;

  /* textures.bin and polygons.bin of a folder (with its final separator). False without them */
  bool load(const std::string &folder);
  /* to be called at every vblank (Wiring::on_vblank). True when `list` is a new one */
  bool vblank(const Model2Board &b);
};

/* what the board's registers say of a list */
void take_registers(const Model2Board &b, DrawList &list);

}  // namespace model2
