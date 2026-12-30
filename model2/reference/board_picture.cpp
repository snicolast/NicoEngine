// license:BSD-3-Clause
// copyright-holders:R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels
/* The order things are drawn in is MAME's (model2_v.cpp, screen_update). */
#include "board_picture.h"
#include "bus.h"
#include <cstdio>

void BoardPicture::start(const std::vector<uint16_t> &texture_rom, const std::vector<uint32_t> &polygon_rom)
{
  video = std::make_unique<BoardVideo>(texture_rom.data(), texture_rom.size(), polygon_rom.data(), polygon_rom.size());
  picture.assign(size_t(WIDTH) * HEIGHT, 0);
  front_ = picture;
  for (auto &t : texture_ram_) t.assign(0x80000, 0);
  luma_.assign(0x8000, 0);
}

bool BoardPicture::vblank(const Model2Board &b)
{
  video->m_bufferram = reinterpret_cast<const uint32_t *>(bus_ram(Ram::Buffer).data());
  video->m_geo_read_start_address = b.geo_read_start;
  video->model2_3d_zclip_w(b.zclip);
  video->horizontal_sync_w(b.xhout);
  video->vertical_sync_w(b.xvout);
  if (!b.list_starts()) return false;
  video->geo_parse();
  return true;
}

void BoardPicture::draw()
{
  const auto words = [](Ram r) { return reinterpret_cast<const uint16_t *>(bus_ram(r).data()); };
  uint32_t pens[0x1000];
  model2::tile_pens(words(Ram::Palette), words(Ram::ColorXlat), pens);
  model2::TilePlanes planes;
  planes.tile_ram = words(Ram::Tile);
  planes.char_ram = words(Ram::Char);
  planes.pens = pens;
  planes.back_pair_behind = back_pair_behind;
  planes.behind(picture.data());

  /* the program writes the textures and the luma table a half word and a byte of each word; MAME
   * keeps them close together (tex0_w, lumaram_w) */
  for (int s = 0; s < 2; s++)
  {
    const uint8_t *raw = bus_ram(s ? Ram::Texture1 : Ram::Texture0).data();
    for (size_t i = 0; i < 0x40000; i++, raw += 8)
      texture_ram_[s][i] = uint32_t(raw[0]) | uint32_t(raw[1]) << 8 | uint32_t(raw[4]) << 16 | uint32_t(raw[5]) << 24;
  }
  const std::vector<uint8_t> &luma = bus_ram(Ram::Luma);
  for (size_t i = 0; i < luma_.size(); i++) luma_[i] = luma[i * 4];
  video->m_palram = words(Ram::Palette);
  video->m_colorxlat = words(Ram::ColorXlat);
  video->m_textureram0 = texture_ram_[0].data();
  video->m_textureram1 = texture_ram_[1].data();
  video->m_lumaram = luma_.data();
  video->render_polygons();
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++)
      if (video->filled()[size_t(y) * 512 + x]) picture[size_t(y) * WIDTH + x] = video->drawn()[size_t(y) * 512 + x];

  planes.in_front(front_.data());
  for (size_t i = 0; i < picture.size(); i++) if (front_[i]) picture[i] = front_[i];
}

bool BoardPicture::save(const std::string &path) const
{
  constexpr uint32_t row = (WIDTH * 3 + 3) & ~3, size = 54 + row * HEIGHT;
  std::vector<uint8_t> out(size, 0);
  const auto put = [&](size_t at, uint32_t v, int n) { for (int i = 0; i < n; i++) out[at + i] = uint8_t(v >> (8 * i)); };
  out[0] = 'B', out[1] = 'M';
  put(2, size, 4), put(10, 54, 4), put(14, 40, 4), put(18, WIDTH, 4), put(22, HEIGHT, 4), put(26, 1, 2), put(28, 24, 2), put(34, row * HEIGHT, 4);
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++) put(54 + size_t(HEIGHT - 1 - y) * row + size_t(x) * 3, picture[size_t(y) * WIDTH + x], 3);
  FILE *f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
  return std::fclose(f) == 0 && ok;
}
