/* The world's pieces (world.h) among what a display list has on screen (../scene/draw_list.h).
 *
 * A game places its scenery and its cars, doors and people alike, and by the time an object is in
 * a display list all it has is a model and a matrix. The world knows each piece's model and
 * place, so with the camera every object of the list can be told: this is the wall the map has
 * there, this one is not of the map. The camera is in the list too, multiplied into every
 * matrix, and a few pieces of the world are enough to have it back. */
#pragma once
#include "world.h"
#include "../scene/draw_list.h"
#include "../scene/mesh.h"
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace model2::world {

/* The box Builder::add wants of a model: around its points, but those that are no finite number
 * or farther than 1e5 */
Box box_of(const Mesh &mesh);

/* An object's matrix as a pose (its scale in it), and the way back: how the board takes one */
Pose pose_of(const Instance &object);
void matrix_of(const Pose &pose, float matrix[12]);

/* What a game's numbers for its models (Placement::model) are to the board: the three addresses
 * an object is drawn from. A game has them in a table of its own */
class Models
{
public:
  struct Model
  {
    uint32_t texture_points = 0, texture_headers = 0, model = 0;   /* as in Instance */
    bool operator==(const Model &o) const { return texture_points == o.texture_points && texture_headers == o.texture_headers && model == o.model; }
  };

  void add(uint32_t number, const Model &model);
  const Model *get(uint32_t number) const;                       /* null: none of that number */
  /* the numbers that are drawn as this object is, in the order they were added (a game's table
   * may have one model twice) */
  const std::vector<uint32_t> &numbers(const Instance &object) const;

private:
  struct Hash { size_t operator()(const Model &m) const; };
  std::unordered_map<uint32_t, Model> model_;
  std::unordered_map<Model, std::vector<uint32_t>, Hash> numbers_;
};

/* The window most of the game's objects are in: the scene's (a game's text and gauges have others) */
int scene_window(const DrawList &list);

/* The camera the list's scenery was placed with, the world into its space, from the list alone:
 * each object that may be a piece the game's list has at `key` gives the camera that would put it
 * where it is, and the right one is what most of them agree on. Returns how many of the world's
 * pieces agree on it: most of the list, where the game draws that key's scenery, and a few by
 * chance where it draws something else. 0, and to_camera as it was, when no two do */
int find_camera(const DrawList &list, const World &world, const Models &models, int key, int window, Pose &to_camera);

/* Each object of the list as the world's piece it is (World::pieces), or -1: the one of its model
 * that stands where it is, `within` this much. Where several do, the one turned most like it (a door shut
 * and open may be one model at one place), then the nearest, and of those just alike the one the
 * list of `key` has, a piece for each object while there are enough. Only the objects of `window`
 * that are the game's own (Instance::tag 0) can be one. A thing that is no scenery
 * now but stands where the world has one of its model is that piece too (a door that one key
 * has as scenery and another as a thing to shoot): Piece::at(key) tells them apart */
std::vector<int> find_pieces(const DrawList &list, const World &world, const Models &models, const Pose &to_camera, int key, int window, float within = 0.05f);

}  // namespace model2::world
