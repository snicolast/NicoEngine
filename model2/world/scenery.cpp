#include "scenery.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace model2::world {

Box box_of(const Mesh &mesh)
{
  Box box;
  for (const std::array<float, 3> &p : mesh.points)
    if (std::all_of(p.begin(), p.end(), [](float f) { return std::isfinite(f) && std::fabs(f) <= 1e5f; })) box.add({p[0], p[1], p[2]});
  return box;
}

Pose pose_of(const Instance &object)
{
  Pose p;
  float m[12];
  for (int i = 0; i < 12; i++) m[i] = object.scale != 1.f ? object.matrix[i] * object.scale : object.matrix[i];
  for (int k = 0; k < 3; k++)
    for (int c = 0; c < 3; c++) p.r[k][c] = m[3 * c + k];
  p.t = {m[9], m[10], m[11]};
  return p;
}

void matrix_of(const Pose &pose, float matrix[12])
{
  for (int k = 0; k < 3; k++)
    for (int c = 0; c < 3; c++) matrix[3 * c + k] = pose.r[k][c];
  matrix[9] = pose.t.x, matrix[10] = pose.t.y, matrix[11] = pose.t.z;
}

size_t Models::Hash::operator()(const Model &m) const
{
  uint64_t h = 1469598103934665603ull;
  for (uint32_t w : {m.texture_points, m.texture_headers, m.model}) h = (h ^ w) * 1099511628211ull;
  return size_t(h ^ h >> 32);
}

void Models::add(uint32_t number, const Model &model)
{
  if (!model_.emplace(number, model).second) return;
  numbers_[model].push_back(number);
}

const Models::Model *Models::get(uint32_t number) const
{
  const auto it = model_.find(number);
  return it == model_.end() ? nullptr : &it->second;
}

const std::vector<uint32_t> &Models::numbers(const Instance &object) const
{
  static const std::vector<uint32_t> none;
  const auto it = numbers_.find(Model{object.texture_points, object.texture_headers, object.model});
  return it == numbers_.end() ? none : it->second;
}

int scene_window(const DrawList &list)
{
  uint32_t count[256] = {};
  for (const Instance &in : list.instances) count[in.window] += in.tag == 0;
  return int(std::max_element(count, count + 256) - count);
}

int find_camera(const DrawList &list, const World &world, const Models &models, int key, int window, Pose &to_camera)
{
  constexpr size_t MOST = 256;   /* pairs looked at: far more than it takes */
  if (key < 0 || size_t(key) >= world.lists.size()) return 0;
  const std::vector<int> &own = world.lists[size_t(key)];
  /* each object with each piece of its model. A model that stands in many places pairs each of
   * its objects with each of them, and one pair of each is right: those come last */
  struct Pair { size_t object; int piece; size_t doubt; };
  std::vector<Pair> pairs;
  std::unordered_map<uint32_t, std::vector<int>> standing;
  for (int i : own) standing[world.pieces[size_t(i)].place.model].push_back(i);
  std::unordered_map<uint32_t, size_t> drawn;
  const auto each = [&](auto visit) {
    for (size_t i = 0; i < list.instances.size(); i++)
    {
      const Instance &in = list.instances[i];
      if (in.tag != 0 || int(in.window) != window) continue;
      for (uint32_t number : models.numbers(in))
        if (const auto at = standing.find(number); at != standing.end()) visit(i, number, at->second);
    }
  };
  each([&](size_t, uint32_t number, const std::vector<int> &) { drawn[number]++; });
  each([&](size_t i, uint32_t number, const std::vector<int> &places) {
    for (int piece : places) pairs.push_back({i, piece, places.size() * drawn[number]});
  });
  std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.doubt < b.doubt; });
  if (pairs.size() > MOST) pairs.resize(MOST);
  std::vector<Pose> camera;
  for (const Pair &p : pairs) camera.push_back(times(pose_of(list.instances[p.object]), world.pieces[size_t(p.piece)].place.pose.inverse()));
  /* two cameras agree when they are no farther from each other than what rounding makes of one */
  const auto agree = [](const Pose &a, const Pose &b) {
    return turn_apart(a, b) < 0.002f && apart(a.t, b.t) < 0.02f + 5e-5f * std::max({std::fabs(a.t.x), std::fabs(a.t.y), std::fabs(a.t.z)});
  };
  /* (one piece drawn twice, or one object where two pieces stand, is one that agrees) */
  std::vector<size_t> piece_seen(world.pieces.size(), 0), object_seen(list.instances.size(), 0);
  size_t best = 0;
  int most = 0;
  double least = 0.;
  for (size_t i = 0; i < camera.size(); i++)
  {
    int of_pieces = 0, of_objects = 0;
    double spread = 0.;
    for (size_t j = 0; j < camera.size(); j++)
    {
      if (!agree(camera[i], camera[j])) continue;
      size_t &p = piece_seen[size_t(pairs[j].piece)], &o = object_seen[pairs[j].object];
      of_pieces += p != i + 1, of_objects += o != i + 1;
      p = o = i + 1;
      spread += apart(camera[i].t, camera[j].t);
    }
    const int n = std::min(of_pieces, of_objects);
    /* (as many: the one in the middle of them, not one from a thing a little off its place) */
    if (n > most || (n == most && spread < least)) most = n, best = i, least = spread;
  }
  if (most < 2) return 0;
  to_camera = camera[best];
  return most;
}

std::vector<int> find_pieces(const DrawList &list, const World &world, const Models &models, const Pose &to_camera, int key, int window, float within)
{
  /* differences no bigger than these are one turn, and one place, worked out twice */
  constexpr float SAME_TURN = 0.01f, SAME_PLACE = 0.005f;
  std::vector<int> out(list.instances.size(), -1);
  std::vector<uint8_t> taken(world.pieces.size(), 0);
  const Pose to_world = to_camera.inverse();
  for (size_t i = 0; i < out.size(); i++)
  {
    const Instance &in = list.instances[i];
    if (in.tag != 0 || int(in.window) != window) continue;
    const Pose before = pose_of(in);
    Pose place = times(to_world, before);
    place.t = to_camera.back(before.t);
    std::tuple<float, float, bool, bool> best;   /* its turn's difference, how far, not of key's list, another object's already */
    for (uint32_t number : models.numbers(in))
      for (auto it = std::lower_bound(world.by_model.begin(), world.by_model.end(), std::make_pair(number, -1)); it != world.by_model.end() && it->first == number; ++it)
      {
        const Piece &piece = world.pieces[size_t(it->second)];
        const float d = apart(piece.place.pose.t, place.t);
        if (!(d <= within)) continue;
        const std::tuple<float, float, bool, bool> is{std::max(turn_apart(piece.place.pose, place), SAME_TURN), std::max(d, SAME_PLACE), !piece.at(key), taken[size_t(it->second)] != 0};
        if (out[i] < 0 || is < best) out[i] = it->second, best = is;
      }
    if (out[i] >= 0) taken[size_t(out[i])] = 1;
  }
  return out;
}

}  // namespace model2::world
