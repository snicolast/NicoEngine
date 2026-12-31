// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
#include "tile_planes.h"
#include "sky_panorama.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace model2 {

uint8_t output_level(uint8_t v) { return uint8_t(std::max((double(v) - 64.0) * 255.0 / 191.0, 0.0)); }

void tile_pens(const uint16_t *palette, const uint16_t *colorxlat, uint32_t *pens)
{
  uint32_t level[3][32];
  for (int c = 0; c < 3; c++)
    for (int i = 0; i < 32; i++) level[c][i] = output_level(uint8_t(colorxlat[0x2000 * c + 0x40 + i * 0x100]));
  for (int i = 0; i < 0x1000; i++)
  {
    const uint16_t c = palette[i];
    pens[i] = 0xff000000u | level[0][c & 31] << 16 | level[1][(c >> 5) & 31] << 8 | level[2][(c >> 10) & 31];
  }
}

uint16_t TilePlanes::index(int plane, int x, int y) const
{
  x &= 511, y &= 511;
  return tile_index(char_ram, tile_ram[(plane << 12) | ((y >> 3) << 6) | (x >> 3)], x & 7, y & 7);
}

/* the pixels x to end of a line, from the map's (sx, sy) on */
void TilePlanes::run(const Line &to, int plane, int x, int end, int sx, int sy, How how) const
{
  sx &= 511, sy &= 511;
  const int row = (plane << 12) | ((sy >> 3) << 6);
  while (x < end)
  {
    const int cell = row | (sx >> 3);
    const uint16_t tile = tile_ram[cell];
    int n = std::min(8 - (sx & 7), end - x);
    if (how.any_priority || (tile >> 15) == (how.tiles == WITH_PRIORITY ? 1 : 0))
    {
      const uint16_t *line = char_ram + size_t(tile & 0x3fff) * 16 + (sy & 7) * 2;
      const uint32_t bits = uint32_t(line[0]) << 16 | line[1];
      const uint32_t colours = (tile >> 7) & 0xff;
      const uint32_t *pen = pens + (colours << 4);
      const uint32_t tag = to.tagged && to.tags && plane < 2 ? to.tags[cell] : 0;
      for (int i = 0; i < n; i++)
      {
        const uint32_t v = (bits >> (28 - 4 * ((sx & 7) + i))) & 15;
        const bool drawn = v || !how.see_through;
        if (to.tagged && (drawn || tag))
          to.tagged[x + i] = (tag ? tile_tag(tag, (sx & 7) + i, sy & 7, colours) : 0) | (!drawn && to.out[x + i] ? TAG_UNDER : 0);
        if (drawn) to.out[x + i] = pen[v];
      }
      if (to.cells) std::fill_n(to.cells + x, n, uint32_t(cell) + 1);
    }
    x += n, sx = (sx + n) & 511;
  }
}

/* a line of a plane, the board's width */
void TilePlanes::draw(int plane, How how, int y, const Line &to) const
{
  const uint16_t across = tile_ram[0x5000 + plane], down = tile_ram[0x5004 + plane];
  const uint16_t control = tile_ram[0x5004 + (plane & 2)];
  if (down & 0x8000) return;   /* off */
  const uint16_t scroll = across & 0x8000 ? tile_ram[0x4000 + 0x200 * plane + y] : across;

  if (control & 0x6000)
  {
    /* the pair split by a line or a column: the first of it draws both */
    if (plane & 1) return;
    const int h = scroll & 0x1ff;
    if (((control >> 13) & 3) == 1)
    {
      const int cut = (-down) & 0x1ff, which = plane ^ ((-down) & 0x200 ? 0 : 1) ^ (y >= cut ? 1 : 0);
      run(to, which, 0, WIDTH, -h, y + down, how);
    }
    else
    {
      const int which = plane ^ (scroll & 0x200 ? 0 : 1), at = std::min(h, WIDTH);
      run(to, which, 0, at, -h, y + down, how);
      run(to, which ^ 1, at, WIDTH, at - h, y + down, how);
    }
    return;
  }

  how.any_priority |= !how.see_through;   /* (the chip's plain mode draws all of a plane that hides what is behind) */
  const uint16_t *mask = tile_ram + (plane & 2 ? 0x6800 : 0x6000) + y * 4;
  /* the mask's bit of these 8 pixels: 0 the pair's first plane, 1 its window */
  const auto mine = [&](int x) { return ((mask[x >> 7] >> (15 - ((x & 127) >> 3))) & 1) == (plane & 1); };
  for (int x = 0; x < WIDTH;)
  {
    if (!mine(x)) { x += 8; continue; }
    int end = x + 8;
    while (end < WIDTH && mine(end)) end += 8;
    run(to, plane, x, std::min(end, WIDTH), x - int(scroll), y + down, how);
    x = end;
  }
}

/* (scrolled by lines, or as a whole by some pixels) */
bool TilePlanes::stretched(int plane) const { return stretch_all || (tile_ram[0x5000 + plane] & 0x81ff); }

void TilePlanes::behind(uint32_t *out, int stride, int first, int last) const
{
  const int across = WIDTH + 2 * side;
  /* the board's x for each pixel of the wider picture */
  std::vector<int> column(side > 0 ? size_t(across) : 0);
  for (size_t i = 0; i < column.size(); i++)
    column[i] = int(std::floor(float(WIDTH) * 0.5f + (float(int(i) - side) + 0.5f - float(WIDTH) * 0.5f) * (float(WIDTH) / float(across))));
  for (int y = first; y < last; y++)
  {
    uint32_t *line = out + ptrdiff_t(y) * stride;
    std::fill_n(line - side, across, pens[0]);
    if (sky) sky->draw(line, y, pens);
    for (int plane = sky ? 1 : 3; plane >= 0; plane--)
    {
      const How how = plane >= 2 ? How{false, back_pair_behind, WITHOUT_PRIORITY} : How{true, false, WITHOUT_PRIORITY};
      if (side <= 0 || !stretched(plane)) { draw(plane, how, y, {line}); continue; }
      uint32_t own[WIDTH] = {};   /* (0 where the plane has nothing: a colour has its alpha) */
      draw(plane, how, y, {own});
      for (int i = 0; i < across; i++)
        if (const uint32_t c = own[column[size_t(i)]]) line[i - side] = c;
    }
  }
}

void TilePlanes::in_front(uint32_t *out, int stride, int first, int last, const Tags &tags) const
{
  for (int y = first; y < last; y++)
  {
    const ptrdiff_t at = ptrdiff_t(y) * stride;
    const Line line{out + at, tags.tagged ? tags.tagged + at : nullptr, tags.cells ? tags.cells + at : nullptr, tags.tags};
    for (uint32_t *to : {line.out, line.tagged, line.cells}) if (to) std::fill_n(to, WIDTH, 0u);
    for (int plane = back_pair_behind ? 1 : 3; plane >= 0; plane--) draw(plane, {true, false, WITH_PRIORITY}, y, line);
  }
}

}  // namespace model2
