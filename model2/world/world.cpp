#include "world.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <tuple>

namespace model2::world {

void Box::add(const Vec3 &p)
{
  lo.x = std::min(lo.x, p.x), lo.y = std::min(lo.y, p.y), lo.z = std::min(lo.z, p.z);
  hi.x = std::max(hi.x, p.x), hi.y = std::max(hi.y, p.y), hi.z = std::max(hi.z, p.z);
}

static float share_of(const Box &a, const Box &b, float flat, bool smaller)
{
  if (a.empty() || b.empty()) return 0.f;
  const float alo[3] = {a.lo.x, a.lo.y, a.lo.z}, ahi[3] = {a.hi.x, a.hi.y, a.hi.z};
  const float blo[3] = {b.lo.x, b.lo.y, b.lo.z}, bhi[3] = {b.hi.x, b.hi.y, b.hi.z};
  double va = 1.0, vb = 1.0, both = 1.0;
  for (int k = 0; k < 3; k++)
  {
    float a0 = alo[k], a1 = ahi[k], b0 = blo[k], b1 = bhi[k];
    if (a1 - a0 < flat) { const float m = (a0 + a1) * 0.5f; a0 = m - flat * 0.5f, a1 = m + flat * 0.5f; }
    if (b1 - b0 < flat) { const float m = (b0 + b1) * 0.5f; b0 = m - flat * 0.5f, b1 = m + flat * 0.5f; }
    const float l = std::max(a0, b0), h = std::min(a1, b1);
    if (h <= l) return 0.f;
    both *= h - l, va *= a1 - a0, vb *= b1 - b0;
  }
  return float(both / (smaller ? std::min(va, vb) : std::max(va, vb)));
}

float shared(const Box &a, const Box &b, float flat) { return share_of(a, b, flat, false); }
float shared_smaller(const Box &a, const Box &b, float flat) { return share_of(a, b, flat, true); }

Vec3 Pose::apply(const Vec3 &p) const
{
  return {r[0][0] * p.x + r[0][1] * p.y + r[0][2] * p.z + t.x,
          r[1][0] * p.x + r[1][1] * p.y + r[1][2] * p.z + t.y,
          r[2][0] * p.x + r[2][1] * p.y + r[2][2] * p.z + t.z};
}

Vec3 Pose::back(const Vec3 &p) const
{
  const float d[3] = {p.x - t.x, p.y - t.y, p.z - t.z};
  return {r[0][0] * d[0] + r[1][0] * d[1] + r[2][0] * d[2],
          r[0][1] * d[0] + r[1][1] * d[1] + r[2][1] * d[2],
          r[0][2] * d[0] + r[1][2] * d[1] + r[2][2] * d[2]};
}

Pose Pose::at(const Vec3 &t, float yaw)
{
  Pose p;
  const float c = std::cos(yaw), s = std::sin(yaw);
  p.r[0][0] = c, p.r[0][2] = -s;
  p.r[2][0] = s, p.r[2][2] = c;
  p.t = t;
  return p;
}

Pose Pose::inverse() const
{
  Pose p;
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) p.r[i][j] = r[j][i];
  p.t = back({});
  return p;
}

Pose times(const Pose &a, const Pose &b)
{
  Pose out;
  const auto row = [&](int k, float t) { return t + a.r[k][0] * b.t.x + a.r[k][1] * b.t.y + a.r[k][2] * b.t.z; };
  for (int k = 0; k < 3; k++)
    for (int c = 0; c < 3; c++) out.r[k][c] = a.r[k][0] * b.r[0][c] + a.r[k][1] * b.r[1][c] + a.r[k][2] * b.r[2][c];
  out.t = {row(0, a.t.x), row(1, a.t.y), row(2, a.t.z)};
  return out;
}

float turn_apart(const Pose &a, const Pose &b)
{
  float most = 0.f;
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) most = std::max(most, std::fabs(a.r[i][j] - b.r[i][j]));
  return most;
}

Box placed(const Box &model, const Pose &pose)
{
  Box out;
  if (model.empty()) return out;
  for (int i = 0; i < 8; i++) out.add(pose.apply(model.corner(i)));
  return out;
}

bool Piece::at(int key) const { return std::binary_search(keys.begin(), keys.end(), key); }

int Piece::distance(int key) const
{
  const auto it = std::lower_bound(keys.begin(), keys.end(), key);
  int best = 1 << 30;
  if (it != keys.end()) best = *it - key;
  if (it != keys.begin()) best = std::min(best, key - *(it - 1));
  return best;
}

bool World::clashes_at(int i, int key) const
{
  if (i < 0 || size_t(i) >= pieces.size()) return true;
  for (int j : pieces[size_t(i)].clashes)
    if (pieces[size_t(j)].at(key)) return true;
  return false;
}

float apart(const Vec3 &a, const Vec3 &b) { return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z)}); }

int World::find(uint32_t model, const Vec3 &place, float within) const
{
  int best = -1;
  float best_d = within;
  for (auto it = std::lower_bound(by_model.begin(), by_model.end(), std::make_pair(model, -1)); it != by_model.end() && it->first == model; ++it)
    if (const float d = apart(pieces[size_t(it->second)].place.pose.t, place); d <= best_d) best_d = d, best = it->second;
  return best;
}

void Builder::add(int key, const Placement &place, const Box &model_box)
{
  if (key < 0 || model_box.empty()) return;
  m_entries.push_back({key, place, model_box});
}

World Builder::build(const BuildOptions &options) const
{
  World w;
  w.id = 1469598103934665603ull;
  for (const Entry &e : m_entries)
  {
    uint32_t words[2 + 12];
    words[0] = uint32_t(e.key), words[1] = e.place.model;
    std::memcpy(words + 2, &e.place.pose, sizeof(float) * 12);
    for (uint32_t x : words) w.id = (w.id ^ x) * 1099511628211ull;
    w.id = (w.id ^ e.place.tag) * 1099511628211ull;
  }
  /* one piece per placement: the same tag (or, untagged, the same model and pose) */
  std::map<std::tuple<uint32_t, uint64_t, std::vector<uint8_t>>, int> index;
  for (const Entry &e : m_entries)
  {
    std::vector<uint8_t> pose;
    if (e.place.tag == 0)
    {
      pose.resize(sizeof e.place.pose);
      std::memcpy(pose.data(), &e.place.pose, sizeof e.place.pose);
    }
    const auto key = std::make_tuple(e.place.model, e.place.tag, std::move(pose));
    auto it = index.find(key);
    if (it == index.end())
    {
      it = index.emplace(key, int(w.pieces.size())).first;
      Piece in;
      in.place = e.place;
      in.box = placed(e.model_box, e.place.pose);
      w.pieces.push_back(std::move(in));
    }
    w.pieces[size_t(it->second)].keys.push_back(e.key);
    w.keys = std::max(w.keys, e.key + 1);
    if (e.key >= 0)
    {
      if (w.lists.size() <= size_t(e.key)) w.lists.resize(size_t(e.key) + 1);
      std::vector<int> &list = w.lists[size_t(e.key)];
      if (std::find(list.begin(), list.end(), it->second) == list.end()) list.push_back(it->second);
    }
  }
  for (Piece &in : w.pieces)
  {
    std::sort(in.keys.begin(), in.keys.end());
    in.keys.erase(std::unique(in.keys.begin(), in.keys.end()), in.keys.end());
    in.kind = in.keys.size() == 1 ? Kind::Single : in.keys.back() - in.keys.front() + 1 == int(in.keys.size()) ? Kind::Permanent : Kind::Returns;
  }
  for (size_t i = 0; i < w.pieces.size(); i++) w.by_model.push_back({w.pieces[i].place.model, int(i)});
  std::sort(w.by_model.begin(), w.by_model.end());
  /* alternatives (much the same place) and clashes (in each other's place at all), no key with
   * both */
  for (size_t i = 0; i < w.pieces.size(); i++)
    for (size_t j = i + 1; j < w.pieces.size(); j++)
    {
      Piece &a = w.pieces[i], &b = w.pieces[j];
      if (shared_smaller(a.box, b.box) < options.clash_share) continue;
      std::vector<int> both;
      std::set_intersection(a.keys.begin(), a.keys.end(), b.keys.begin(), b.keys.end(), std::back_inserter(both));
      if (!both.empty()) continue;
      a.clashes.push_back(int(j));
      b.clashes.push_back(int(i));
      if (shared(a.box, b.box) < options.alternative_share) continue;
      a.alternatives.push_back(int(j));
      b.alternatives.push_back(int(i));
    }
  return w;
}

}  // namespace model2::world
