#include "board_scene.h"
#include "bus.h"
#include "rom_file.h"
#include <bit>
#include <cstring>

namespace model2 {

template <class Word> static bool load_words(const std::string &path, std::vector<Word> &out)
{
  std::vector<uint8_t> file;
  if (!rom_file::read(path, file) || file.empty()) return false;
  out.assign(std::bit_ceil((file.size() + sizeof(Word) - 1) / sizeof(Word)), 0);
  std::memcpy(out.data(), file.data(), file.size());
  return true;
}

bool BoardScene::load(const std::string &folder)
{
  if (!load_words(folder + "textures.bin", texture_rom) || !load_words(folder + "polygons.bin", polygon_rom)) return false;
  display = std::make_unique<DisplayList>(polygon_rom.data(), polygon_rom.size());
  list.clear();
  lists = unfinished = 0;
  return true;
}

void take_registers(const Model2Board &b, DrawList &list)
{
  /* MAME's horizontal_sync_w and vertical_sync_w, but for its 130: with it a full-screen window
   * begins a line above the picture and leaves the last line out (reference/board_video.cpp) */
  list.origin[0] = int16_t(84 + int16_t(b.xhout));
  list.origin[1] = int16_t(131 + int16_t(b.xvout));
  list.z_clip = uint8_t(b.zclip);
}

bool BoardScene::vblank(const Model2Board &b)
{
  if (!b.list_starts()) return false;
  const std::vector<uint8_t> &ram = bus_ram(Ram::Buffer);
  if (!display->read(reinterpret_cast<const uint32_t *>(ram.data()), ram.size() / 4, b.geo_read_start, list)) unfinished++;
  take_registers(b, list);
  lists++;
  return true;
}

}  // namespace model2
