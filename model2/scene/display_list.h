/* A game's display list, read into a list of instances (draw_list.h).
 *
 * At each frame's start the board's geometry processor goes through the commands the program
 * left in the buffer RAM: matrices, lights, windows and "draw this model". This reads the same
 * commands and does what they say, but where the board would place a model's polygons it notes
 * down the model with the matrix, light and lens it has at that moment. Most of what a command
 * sets stays from one list to the next, so every list the board would start has to be read.
 *
 * The commands are the ones of the geometry program in the original's and the 2A-CRX's own ROM,
 * as MAME has them (model2_v.cpp, BSD-3-Clause, LICENSE-MAME.txt; reference/board_video.cpp is
 * MAME's code). Two of them move data no game of these boards has been seen to use (0x0d, and
 * 0x1d's program): they are gone through and counted in `unknown`. */
#pragma once
#include "draw_list.h"
#include "mesh.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace model2 {

class DisplayList
{
public:
  /* The polygon ROM, a power of two of words. It stays the caller's, and so does what a
   * DrawList names in it: this object has to live as long as the lists it filled in */
  DisplayList(const uint32_t *polygon_rom, size_t polygon_words);

  /* Reads the list that starts at byte `start` of the buffer RAM (`words` of 32 bits) into
   * `out`, whatever was in it. False when the list did not end: the buffer or the board's
   * limit of 0x8000 commands ended it */
  bool read(const uint32_t *buffer_ram, size_t words, uint32_t start, DrawList &out);

  /* the models found so far, each read once */
  const MeshCache &meshes() const { return rom_meshes_; }

  uint64_t unknown = 0;   /* commands with something this does not do */

private:
  struct Reader;
  void object(Reader &in, uint32_t opcode, DrawList &out);
  void direct(Reader &in, uint32_t opcode, DrawList &out);
  void raster_write(uint32_t &address, uint16_t v);
  uint32_t setup(DrawList &out);
  uint32_t ram(DrawList &out);
  const Mesh *mesh(uint32_t model, DrawList &out);

  uint32_t polygon_mask_;
  MeshCache rom_meshes_;

  /* what the commands set, kept from one list to the next */
  Setup setup_;
  bool setup_changed_ = true;
  float matrix_[12] = {}, light_[3] = {}, focus_[2] = {}, lod_ = 0.f;
  uint32_t mode_ = 0;
  int32_t depth_adjust_ = 0;
  Window window_;
  float depth_ = 0.f;                        /* the last polygon's, for those that take it; a list starts very far */
  std::vector<uint32_t> polygon_ram_[2];     /* 0x8000 words each: 0 the slow one, 1 the fast one */
  struct RamMesh { std::shared_ptr<const Mesh> mesh; uint64_t list = 0; };
  std::unordered_map<uint32_t, RamMesh> ram_meshes_;   /* by address, until something is written there */
  std::shared_ptr<RasterRam> raster_;
  bool raster_given_ = false;                /* a DrawList has it: the next write makes another */
  uint64_t lists_ = 0;
};

/* The sort depth the board is left with after an instance (Instance::depth_before of the next) */
float depth_after(const Instance &in);

}  // namespace model2
