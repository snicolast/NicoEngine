/* A sky kept as a panorama of tiles, seen through the camera's lens.
 *
 * A game of this board may have a stage's sky as a panorama wider than a map of the tile chip, and
 * stream the part of it in view to one of the back planes, which it scrolls with the camera's
 * heading. A plane scrolls at the panorama's own scale whatever the lens: the sky seems dragged
 * along by the camera, and stays as it is while the camera zooms. Here the whole panorama is on a
 * cylinder around the camera, far away: it turns and zooms as the scenery does, reaches the edges
 * of a wide picture with nothing stretched, and may be filtered.
 *
 * Where the panorama is in the ROM, and where the camera looks, is the game's to say. */
#pragma once
#include <cstdint>
#include <vector>

namespace model2 {

struct SkyPanorama
{
  static constexpr int WIDTH = 1024, HEIGHT = 512;            /* pixels; once around the cylinder it comes several times */
  static constexpr int TILES_ACROSS = WIDTH / 8, TILES_DOWN = HEIGHT / 8;

  /* The panorama's tiles, TILES_ACROSS x TILES_DOWN words as a map has them (tile_planes.h), row
   * by row, and the characters they are of. The picture is made again only when one of them
   * changed since the last time; its colours are looked up as it is drawn */
  void load(const uint16_t *tiles, const uint16_t *char_ram);

  /* The camera of the moment */
  struct View
  {
    double middle = 0.0;            /* the panorama's x in the middle of the picture (any turn of it) */
    double focus = 1.0;             /* the lens: pixels of the picture a radian */
    double horizon = 0.0;           /* the picture's row of the horizon, and the panorama's */
    double panorama_horizon = 0.0;
    double scale = 1.0;             /* the panorama's pixels a radian */
    bool smooth = false;            /* filtered, for a sky bigger than its pixels */
    int side = 0;                   /* pixels at each side of the board's picture it is drawn over too */
  };
  void look(const View &view);
  /* what is above the panorama, 0xffRRGGBB: its first FADE rows fade into it */
  uint32_t above = 0xff000000u;
  static constexpr int FADE = 32;

  /* a line of the picture, `out` its first pixel of the board's own: from out[-side] on */
  void draw(uint32_t *out, int y, const uint32_t *pens) const;

private:
  std::vector<uint16_t> m_picture;  /* WIDTH x HEIGHT numbers of colours */
  uint64_t m_made_of = 0;
  struct Column { int x, next; uint32_t part; float reach; };   /* the panorama's x and the next one, how much of that, and how far the ray goes to the cylinder */
  std::vector<Column> m_columns;
  std::vector<float> m_rise;        /* each row's height over the horizon, in the panorama's pixels */
  float m_horizon = 0.f;
  bool m_smooth = false;
  int m_side = 0;
};

}  // namespace model2
