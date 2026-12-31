// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
/* The board's 2D planes (Sega's System 24 tile chip): what is behind the 3D and in front of it.
 *
 * Four maps of 64 x 64 tiles of 8 x 8 pixels, in two pairs: the front pair (planes 0 and 1) and
 * the back pair (2 and 3), each a plane that scrolls and its "window", which takes its place
 * where a mask says, or past a line or a column. After MAME's segaic24.cpp (segas24_tile_device,
 * BSD-3-Clause, LICENSE-MAME.txt), written per line instead of from MAME's cached maps; the
 * rules are the same:
 *  - tile RAM 0x0000-0x3fff: the maps, planes 0 to 3; a word is priority (bit 15), colour (bits
 *    7-14) and tile (bits 0-13);
 *  - 0x4000: each line's scroll, 0x5000: scroll across, 0x5004: scroll down and control, 0x6000
 *    and 0x6800: the pairs' masks (4 words a line, a bit for each 8 pixels);
 *  - character RAM: tiles of 4 bits a pixel, 32 bytes each; colour 0 of a tile lets through. */
#pragma once
#include <cstddef>
#include <cstdint>

namespace model2 {

struct TilePlanes
{
  static constexpr int WIDTH = 496, HEIGHT = 384;

  const uint16_t *tile_ram = nullptr;   /* 0x8000 words */
  const uint16_t *char_ram = nullptr;   /* 0x40000 words */
  const uint32_t *pens = nullptr;       /* 0x1000 colours, 0xffRRGGBB (tile_pens) */
  /* The board draws the back pair behind all, then the front pair, then the 3D, then every tile
   * with priority of any plane: as MAME has it. A game's picture may say otherwise of the back
   * pair (its tiles with priority in front of the 3D, and of the front pair's text without):
   * with this on both back planes stay behind, whatever their tiles' priority */
  bool back_pair_behind = false;

  /* The picture behind the 3D, all of it, and in front of it, 0 where nothing is. Rows `stride`
   * pixels apart */
  void behind(uint32_t *out, int stride = WIDTH) const;
  void in_front(uint32_t *out, int stride = WIDTH) const;

private:
  enum Tiles { WITHOUT_PRIORITY, WITH_PRIORITY };
  struct How { bool see_through, any_priority; Tiles tiles; };
  void draw(uint32_t *out, int stride, int plane, How how) const;
  void run(uint32_t *out, int plane, int x, int end, int sx, int sy, How how) const;
};

/* The 0x1000 colours of the tiles as they are on the screen, from the palette (0x1000 words),
 * the colour translation RAM (0x6000 words) and the board's gamma */
void tile_pens(const uint16_t *palette, const uint16_t *colorxlat, uint32_t *pens);

/* What the board's output makes of a level of each colour (MAME's m_gamma_table) */
uint8_t output_level(uint8_t v);

}  // namespace model2
