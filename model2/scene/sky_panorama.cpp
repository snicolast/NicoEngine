#include "sky_panorama.h"
#include "tile_planes.h"
#include <algorithm>
#include <cmath>

namespace model2 {

namespace {
/* a to b by w / 256, two channels at a time */
inline uint32_t mix(uint32_t a, uint32_t b, uint32_t w)
{
  const uint32_t rb = (((a & 0xff00ffu) * (256 - w) + (b & 0xff00ffu) * w) >> 8) & 0xff00ffu;
  const uint32_t g = (((a & 0x00ff00u) * (256 - w) + (b & 0x00ff00u) * w) >> 8) & 0x00ff00u;
  return rb | g;
}

/* in 1/256 of a pixel, kept positive so that cutting it rounds down */
inline int fixed(float v, float half)
{
  constexpr float BIAS = 1048576.f;
  return int(v * 256.f - half + BIAS) - int(BIAS);
}
}  // namespace

void SkyPanorama::load(const uint16_t *tiles, const uint16_t *char_ram)
{
  uint64_t key = 1469598103934665603ull;
  const auto add = [&](uint64_t v) { key = (key ^ v) * 1099511628211ull; };
  std::vector<bool> used(0x4000, false);
  for (int i = 0; i < TILES_ACROSS * TILES_DOWN; i++) used[tiles[i] & 0x3fff] = true, add(tiles[i]);
  for (size_t c = 0; c < used.size(); c++)
    for (size_t i = 0; used[c] && i < 16; i++) add(char_ram[c * 16 + i]);
  if (key == m_made_of && !m_picture.empty()) return;
  m_made_of = key;
  m_picture.resize(size_t(WIDTH) * HEIGHT);
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++)
      m_picture[size_t(y) * WIDTH + size_t(x)] = tile_index(char_ram, tiles[(y >> 3) * TILES_ACROSS + (x >> 3)], x & 7, y & 7);
}

void SkyPanorama::look(const View &view)
{
  m_side = std::max(view.side, 0), m_smooth = view.smooth, m_horizon = float(view.panorama_horizon);
  const float half = m_smooth ? 128.f : 0.f;
  m_columns.resize(size_t(TilePlanes::WIDTH + 2 * m_side));
  for (size_t i = 0; i < m_columns.size(); i++)
  {
    /* the column's ray: its bearing from the middle, and how far it goes to the cylinder (1 / cos) */
    const double a = (double(int(i) - m_side) + 0.5 - TilePlanes::WIDTH / 2) / view.focus, x = view.middle + view.scale * std::atan(a);
    const int at = fixed(float(x - WIDTH * std::floor(x / WIDTH)), half);
    Column &c = m_columns[i];
    c.x = (at >> 8) & (WIDTH - 1), c.next = (c.x + 1) & (WIDTH - 1), c.part = uint32_t(at & 255);
    c.reach = float(1.0 / std::sqrt(1.0 + a * a));
  }
  m_rise.resize(TilePlanes::HEIGHT);
  for (size_t y = 0; y < m_rise.size(); y++) m_rise[y] = float((view.horizon - (double(y) + 0.5)) * (view.scale / view.focus));
}

void SkyPanorama::draw(uint32_t *out, int row, const uint32_t *pens) const
{
  if (m_picture.empty() || m_columns.empty()) return;
  const float rise = m_rise[size_t(row)], horizon = m_horizon, half = m_smooth ? 128.f : 0.f;
  const uint16_t *picture = m_picture.data();
  const bool smooth = m_smooth;
  const uint32_t over = above;
  out -= m_side;
  for (const Column &c : m_columns)
  {
    const float y = horizon - rise * c.reach;
    if (y <= 0.f) { *out++ = over; continue; }
    const int at = fixed(y, half);
    const uint16_t *line = picture + size_t(std::clamp(at >> 8, 0, HEIGHT - 1)) * WIDTH;
    uint32_t colour = pens[line[c.x]];
    if (smooth)
    {
      const uint16_t *next = picture + size_t(std::clamp((at >> 8) + 1, 0, HEIGHT - 1)) * WIDTH;
      colour = 0xff000000u | mix(mix(colour, pens[line[c.next]], c.part), mix(pens[next[c.x]], pens[next[c.next]], c.part), uint32_t(at & 255));
    }
    *out++ = y >= float(FADE) ? colour : 0xff000000u | mix(over, colour, uint32_t(y * (256.f / float(FADE))));
  }
}

}  // namespace model2
