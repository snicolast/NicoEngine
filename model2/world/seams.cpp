#include "seams.h"
#include "weld.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace model2::world {

Seams close_seams(const World &world, const std::function<const Mesh *(uint32_t model)> &mesh_of, float gap)
{
  Seams out;
  const size_t n = world.pieces.size();
  out.mesh.resize(n);
  std::vector<const Mesh *> own(n, nullptr);
  std::vector<Vec3> points;
  std::vector<uint32_t> shape;   /* each piece one */
  for (size_t i = 0; i < n; i++)
  {
    const Mesh *mesh = mesh_of(world.pieces[i].place.model);
    if (!mesh || mesh->faces.empty()) continue;   /* (with no face its two points are nothing's corners) */
    own[i] = mesh;
    for (const std::array<float, 3> &p : mesh->points) points.push_back(world.pieces[i].place.pose.apply({p[0], p[1], p[2]})), shape.push_back(uint32_t(i));
  }
  const std::vector<Vec3> was = points;
  const auto dressings = [&](uint32_t a, uint32_t b) {
    const std::vector<int> &c = world.pieces[a].clashes;
    return std::find(c.begin(), c.end(), int(b)) != c.end();
  };
  out.corners = points.size();
  out.moved = weld(points, gap, &shape, dressings);
  if (!out.moved) return out;
  for (size_t i = 0, first = 0; i < n; first += own[i] ? own[i]->points.size() : 0, i++)
  {
    if (!own[i]) continue;
    const auto moved = [&](size_t k) { return std::memcmp(&points[first + k], &was[first + k], sizeof(Vec3)) != 0; };
    bool any = false;
    for (size_t k = 0; k < own[i]->points.size() && !any; k++) any = moved(k);
    if (!any) continue;
    const Pose &pose = world.pieces[i].place.pose;
    /* a pose that is more than a turn and a move would not bring a corner back to where it was */
    bool turn = true;
    auto mesh = std::make_shared<Mesh>(*own[i]);
    for (size_t k = 0; k < mesh->points.size() && turn; k++)
    {
      std::array<float, 3> &p = mesh->points[k];
      const Vec3 same = pose.back(was[first + k]);
      turn = std::fabs(same.x - p[0]) < 0.1f * gap && std::fabs(same.y - p[1]) < 0.1f * gap && std::fabs(same.z - p[2]) < 0.1f * gap;
      if (!turn || !moved(k)) continue;
      const Vec3 now = pose.back(points[first + k]);
      p = {now.x, now.y, now.z};
      mesh->lo[0] = std::min(mesh->lo[0], now.x), mesh->lo[1] = std::min(mesh->lo[1], now.y), mesh->lo[2] = std::min(mesh->lo[2], now.z);
      mesh->hi[0] = std::max(mesh->hi[0], now.x), mesh->hi[1] = std::max(mesh->hi[1], now.y), mesh->hi[2] = std::max(mesh->hi[2], now.z);
    }
    if (!turn) continue;
    out.mesh[i] = std::move(mesh), out.joined++;
  }
  return out;
}

}  // namespace model2::world
