/* The whole picture of a frame as the board would put it out, drawn by the reference (MAME's
 * 3D, board_video.h, between the kit's 2D planes): slow and with nothing of a PC edition. */
#pragma once
#include "board_scene.h"
#include "board_video.h"
#include "tile_planes.h"
#include <memory>
#include <string>
#include <vector>

struct BoardPicture
{
  static constexpr int WIDTH = BoardVideo::WIDTH, HEIGHT = BoardVideo::HEIGHT;

  bool back_pair_behind = false;            /* TilePlanes' */
  std::unique_ptr<BoardVideo> video;
  std::vector<uint32_t> picture;            /* WIDTH x HEIGHT, 0xffRRGGBB */

  /* the ROMs as BoardScene has them; they stay the caller's */
  void start(const std::vector<uint16_t> &texture_rom, const std::vector<uint32_t> &polygon_rom);
  /* at every vblank (Wiring::on_vblank): the list, when the board starts on one */
  bool vblank(const Model2Board &b);
  /* the picture, from the RAMs as they are now and the last list */
  void draw();
  /* The front tiles cover the 3D object even when their colour matches it. */
  int object_at(int x, int y) const {
    if (!video || x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT || front_[size_t(y) * WIDTH + x]) return -1;
    return video->object_at(x, y);
  }
  /* `picture` as a file any viewer opens (24-bit BMP) */
  bool save(const std::string &path) const;

private:
  std::vector<uint32_t> texture_ram_[2], front_;
  std::vector<uint8_t> luma_;
};
