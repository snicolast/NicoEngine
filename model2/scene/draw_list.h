/* A Model 2 frame as a list of what there is on screen: the models, each with the matrix that
 * places it before the camera, its light and its lens.
 *
 * That is what a game hands the board, object by object, in its display list. The board's
 * geometry processor turns it at once into placed and lit polygons, and the models and their
 * matrices are gone. Here they are kept: what a renderer of today draws from, and what the
 * engine needs to know what each thing is.
 *
 * Plain records with the board's own numbers: no game and no renderer in them. display_list.h
 * fills one in; board_words.h says what the board would make of it. */
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace model2 {

struct Mesh;

/* The light of one of the board's 32 texture settings */
struct Shade
{
  float diffuse = 0.f, ambient = 0.f;
  uint32_t specular_control = 0;
  float specular_scale = 0.f;
};

/* What a game sets now and then and many instances share */
struct Setup
{
  Shade shade[32];
  float lod[32] = {};   /* texture detail factors */
};

/* One of the board's windows: a part of the screen with its own centres (vanishing points).
 * A game opens them one after another, and what is in a later one is drawn over all that is in
 * the ones before. Coordinates as the rasterizer has them: y grows upwards, and the picture
 * starts at DrawList::origin */
struct Window
{
  int16_t viewport[4] = {0, 0, 0, 0};   /* first x, first y, last x, last y */
  int16_t center[4][2] = {};            /* x, y of each */
};

/* The rasterizer's own memory, which a game may write between two objects */
struct RasterRam
{
  uint16_t texture[0x10000] = {};   /* texture corners and texture headers, where an address has bit 23 */
  uint8_t log[0x8000] = {};         /* the table that turns a distance into texture detail */
};

struct Instance
{
  const Mesh *mesh = nullptr;    /* its model (mesh.h) */
  uint32_t model = 0;            /* the model's address as the game gave it (bit 23: polygon ROM; bit 24, or neither: the board's RAM) */
  uint32_t links = 0;            /* no more of its polygons than this */
  uint32_t texture_points = 0;   /* where its polygons' texture corners begin (bit 23: RasterRam, else the texture ROM) */
  uint32_t texture_headers = 0;  /* and their texture headers */
  uint32_t command = 0;          /* the word the object begins with for the rasterizer */
  float matrix[12] = {};         /* model to camera as the board has it: p' = (m0 m3 m6 | m1 m4 m7 | m2 m5 m8) p + (m9 m10 m11) */
  float light[3] = {};           /* towards the light, in the camera's space */
  float focus[2] = {};           /* the lens: x and y of the placed point times these */
  float lod = 0.f;               /* texture detail by distance */
  uint32_t setup = 0;            /* DrawList::setups */
  uint32_t ram = 0;              /* DrawList::rams: the rasterizer's memory as it was for this object */
  uint8_t mode = 0;              /* bit 0: with specular light; bit 1: the normals worked out from the corners, not the model's */
  uint8_t window = 0;            /* DrawList::windows */
  uint8_t center = 0;            /* which of the window's centres */
  bool reverse = false;
  int32_t depth_adjust = 0;      /* the board's sort setting (zsort mode) */
  float depth_before = 0.f;      /* the sort depth of the last polygon before it: one of its own may take it ("as the polygon before") */
  /* a port's own, as display_list.h never sets them */
  float scale = 1.f;             /* the whole matrix drawn this much smaller */
  uint32_t tag = 0;              /* the port's word for it; 0: the game's own list has it */

  bool in_rom() const { return (model & 0x01800000) == 0x00800000; }
};

/* Polygons a game sends with no model: already placed, lit and through the lens. They take
 * their turn among the instances, which says who is in front when two have one sort depth */
struct Loose
{
  uint32_t before = 0;           /* how many of DrawList::instances come before them */
  uint32_t first_word = 0, words = 0;   /* DrawList::loose_words: as the rasterizer takes them (board_words.h) */
  uint32_t polygons = 0;
  uint32_t ram = 0;              /* the rest: as Instance's */
  uint8_t window = 0, center = 0;
  bool reverse = false;
  int32_t depth_adjust = 0;
  float depth_before = 0.f;
};

struct DrawList
{
  std::vector<Instance> instances;
  std::vector<Loose> loose;
  std::vector<uint32_t> loose_words;
  std::vector<Setup> setups;
  std::vector<Window> windows;   /* the first: the one left open by the list before */
  std::vector<std::shared_ptr<const RasterRam>> rams;
  std::vector<std::shared_ptr<const Mesh>> ram_meshes;   /* the models of the board's RAM, alive while the list is */
  /* the board's registers (model2_board.h) when the list was read */
  int16_t origin[2] = {0, 0};    /* where a window's 0, 0 is: the picture's x = x + origin[0], its y (downwards) = 384 - y + origin[1] */
  uint8_t z_clip = 0xff;         /* no polygon with a corner nearer than 1 / (this + 1) is drawn; 0xff: no limit */

  void clear() { instances.clear(), loose.clear(), loose_words.clear(), setups.clear(), windows.clear(), rams.clear(), ram_meshes.clear(); }
};

}  // namespace model2
