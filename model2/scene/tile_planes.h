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
 *  - character RAM: tiles of 4 bits a pixel, 32 bytes each; colour 0 of a tile lets through.
 *
 * As they are it draws the board's picture. What a port adds to it is asked for: a picture wider
 * than the board's (`side`), a sky seen through the camera's lens (`sky`), and which pixels are of
 * a tile it has a better picture for (`tags`). */
#pragma once
#include <cstddef>
#include <cstdint>

namespace model2 {

struct SkyPanorama;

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

  /* A picture wider than the board's: behind() draws `side` pixels more at each side of it, which
   * must be there in `out` (from out[-side] on). A plane that scrolls across is stretched over all
   * of it (a sky, which the game streams to its map: there is no more of it beyond the screen),
   * and with stretch_all every plane is; the others keep their size and leave the sides alone */
  int side = 0;
  bool stretch_all = false;
  /* The back pair's place taken by this sky (sky_panorama.h), as far out as it was told to look */
  const SkyPanorama *sky = nullptr;

  /* The picture behind the 3D, all of it, and in front of it, 0 where nothing is. Rows `stride`
   * pixels apart. Lines [first, last) alone, for a picture shared out among threads: each line is
   * its own */
  void behind(uint32_t *out, int stride = WIDTH, int first = 0, int last = HEIGHT) const;
  void in_front(uint32_t *out, int stride = WIDTH, int first = 0, int last = HEIGHT) const { in_front(out, stride, first, last, {}); }

  /* Better pictures for some tiles of the front pair (a HUD in high resolution). in_front() draws
   * the board's pixels all the same and says, in the same layout, which of them are of what:
   *  - tagged: 0, or tile_tag() of a tile with a tag. A transparent pixel of such a tile has it
   *    too, with TAG_UNDER when there is something under it;
   *  - cells: 0, or 1 + the cell (plane << 12 | its place in the map) of the last tile there, even
   *    where it is transparent: to find out what a game shows and where */
  struct Tags
  {
    const uint32_t *tags = nullptr;     /* for the 0x2000 cells of planes 0 and 1: the tile's tag, 1 to 0xffff and TAG_OWN, or 0 */
    uint32_t *tagged = nullptr;
    uint32_t *cells = nullptr;
  };
  void in_front(uint32_t *out, int stride, int first, int last, const Tags &tags) const;

  /* a pixel of a map, whatever its priority: its colour's number */
  uint16_t index(int plane, int x, int y) const;

private:
  enum Tiles { WITHOUT_PRIORITY, WITH_PRIORITY };
  struct How { bool see_through, any_priority; Tiles tiles; };
  struct Line { uint32_t *out, *tagged = nullptr, *cells = nullptr; const uint32_t *tags = nullptr; };
  void draw(int plane, How how, int y, const Line &line) const;
  void run(const Line &line, int plane, int x, int end, int sx, int sy, How how) const;
  bool stretched(int plane) const;
};

/* Tags::tagged: bits 0-15 the tag, 16-18 and 19-21 the pixel's x and y in its tile, 22-29 the
 * tile's colours. TAG_OWN is the port's, passed on as it is */
constexpr uint32_t TAG_UNDER = 1u << 30, TAG_OWN = 1u << 31;
inline uint32_t tile_tag(uint32_t tag, int x, int y, uint32_t colours)
{
  return tag | uint32_t(x) << 16 | uint32_t(y) << 19 | (colours & 0xff) << 22;
}

/* The number of the colour of a tile's pixel: `tile` a map's word, x and y in the tile */
inline uint16_t tile_index(const uint16_t *char_ram, uint16_t tile, int x, int y)
{
  const uint16_t word = char_ram[size_t(tile & 0x3fff) * 16 + size_t(y) * 2 + size_t(x >> 2)];
  return uint16_t(((tile >> 7) & 0xff) << 4 | ((word >> (12 - 4 * (x & 3))) & 15));
}

/* The 0x1000 colours of the tiles as they are on the screen, from the palette (0x1000 words),
 * the colour translation RAM (0x6000 words) and the board's gamma */
void tile_pens(const uint16_t *palette, const uint16_t *colorxlat, uint32_t *pens);

/* What the board's output makes of a level of each colour (MAME's m_gamma_table) */
uint8_t output_level(uint8_t v);

}  // namespace model2
