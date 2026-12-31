// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
#include "tile_planes.h"
#include <algorithm>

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

/* the pixels x to end of a line, from the map's (sx, sy) on */
void TilePlanes::run(uint32_t *out, int plane, int x, int end, int sx, int sy, How how) const
{
  sx &= 511, sy &= 511;
  const uint16_t *row = tile_ram + ((plane << 12) | ((sy >> 3) << 6));
  while (x < end)
  {
    const uint16_t tile = row[sx >> 3];
    int n = std::min(8 - (sx & 7), end - x);
    if (how.any_priority || (tile >> 15) == (how.tiles == WITH_PRIORITY ? 1 : 0))
    {
      const uint16_t *line = char_ram + size_t(tile & 0x3fff) * 16 + (sy & 7) * 2;
      const uint32_t bits = uint32_t(line[0]) << 16 | line[1];
      const uint32_t *pen = pens + (((tile >> 7) & 0xff) << 4);
      for (int i = 0; i < n; i++)
        if (const uint32_t v = (bits >> (28 - 4 * ((sx & 7) + i))) & 15; v || !how.see_through) out[x + i] = pen[v];
    }
    x += n, sx = (sx + n) & 511;
  }
}

void TilePlanes::draw(uint32_t *out, int stride, int plane, How how) const
{
  const uint16_t across = tile_ram[0x5000 + plane], down = tile_ram[0x5004 + plane];
  const uint16_t control = tile_ram[0x5004 + (plane & 2)];
  if (down & 0x8000) return;   /* off */
  const bool by_line = across & 0x8000;
  const uint16_t *line_scroll = tile_ram + 0x4000 + 0x200 * plane;

  if (control & 0x6000)
  {
    /* the pair split by a line or a column: the first of it draws both */
    if (plane & 1) return;
    const bool by_row = ((control >> 13) & 3) == 1;
    const int cut = (-down) & 0x1ff;
    for (int y = 0; y < HEIGHT; y++)
    {
      const uint16_t scroll = by_line ? line_scroll[y] : across;
      const int h = scroll & 0x1ff;
      uint32_t *to = out + ptrdiff_t(y) * stride;
      if (by_row)
      {
        const int which = plane ^ ((-down) & 0x200 ? 0 : 1) ^ (y >= cut ? 1 : 0);
        run(to, which, 0, WIDTH, -h, y + down, how);
      }
      else
      {
        const int which = plane ^ (scroll & 0x200 ? 0 : 1), at = std::min(h, WIDTH);
        run(to, which, 0, at, -h, y + down, how);
        run(to, which ^ 1, at, WIDTH, at - h, y + down, how);
      }
    }
    return;
  }

  how.any_priority |= !how.see_through;   /* (the chip's plain mode draws all of a plane that hides what is behind) */
  const uint16_t *mask = tile_ram + (plane & 2 ? 0x6800 : 0x6000);
  for (int y = 0; y < HEIGHT; y++)
  {
    const int sx = -int(by_line ? line_scroll[y] : across);
    for (int x = 0; x < WIDTH;)
    {
      /* the mask's bit of these 8 pixels: 0 the pair's first plane, 1 its window */
      const auto mine = [&](int at) { return ((mask[y * 4 + (at >> 7)] >> (15 - ((at & 127) >> 3))) & 1) == (plane & 1); };
      if (!mine(x)) { x += 8; continue; }
      int end = x + 8;
      while (end < WIDTH && mine(end)) end += 8;
      run(out + ptrdiff_t(y) * stride, plane, x, std::min(end, WIDTH), sx + x, y + down, how);
      x = end;
    }
  }
}

void TilePlanes::behind(uint32_t *out, int stride) const
{
  for (int y = 0; y < HEIGHT; y++) std::fill_n(out + ptrdiff_t(y) * stride, WIDTH, pens[0]);
  for (int plane = 3; plane >= 2; plane--) draw(out, stride, plane, {false, back_pair_behind, WITHOUT_PRIORITY});
  for (int plane = 1; plane >= 0; plane--) draw(out, stride, plane, {true, false, WITHOUT_PRIORITY});
}

void TilePlanes::in_front(uint32_t *out, int stride) const
{
  for (int y = 0; y < HEIGHT; y++) std::fill_n(out + ptrdiff_t(y) * stride, WIDTH, 0u);
  for (int plane = back_pair_behind ? 1 : 3; plane >= 0; plane--) draw(out, stride, plane, {true, false, WITH_PRIORITY});
}

}  // namespace model2
