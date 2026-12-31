/* The Model 2 kit's world (model2/world/): lists put together into a world, alternatives, what is
 * drawn at a key and seen by a camera, the world's pieces found in a display list and its camera
 * with them, and the cracks between them closed. No ROM: made-up lists. */
#include "scenery.h"
#include "seams.h"
#include "view.h"
#include "weld.h"
#include "world.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using namespace model2::world;
using model2::DrawList;
using model2::Mesh;

static int failures = 0;

static void check(bool ok, const char *what)
{
  if (!ok) { printf("FAILED: %s\n", what); failures++; }
}

static Box cube(float half) { Box b; b.add({-half, -half, -half}); b.add({half, half, half}); return b; }
static Box sized(float x, float y, float z) { Box b; b.add({-x / 2, 0.f, -z / 2}); b.add({x / 2, y, z / 2}); return b; }
static Placement at(uint32_t model, float x, float z, float yaw = 0.f, uint64_t tag = 0)
{
  Placement p;
  p.model = model, p.pose = Pose::at({x, 0.f, z}, yaw), p.tag = tag;
  return p;
}
static bool has(const std::vector<int> &v, int i) { for (int x : v) if (x == i) return true; return false; }
static const Piece *find(const World &w, uint32_t model, float x)
{
  for (const Piece &in : w.pieces) if (in.place.model == model && std::fabs(in.place.pose.t.x - x) < 1e-4f) return &in;
  return nullptr;
}
static int index_of(const World &w, const Piece *in) { return in ? int(in - w.pieces.data()) : -1; }

static void boxes_and_poses()
{
  check(std::fabs(shared(cube(1), cube(1)) - 1.f) < 1e-6f, "a box shares all of itself");
  check(shared(cube(5), cube(0.5f)) < 0.01f, "a small thing in a big one: little of the big one");
  Box a = cube(1), b = cube(1);
  b.lo.x += 5, b.hi.x += 5;
  check(shared(a, b) == 0.f, "apart: nothing");
  Box flat;
  flat.add({-1, 0, -1}); flat.add({1, 0, 1});
  check(shared(flat, flat) > 0.99f, "a flat piece still has a place");

  const Pose quarter = Pose::at({10, 0, 0}, 3.14159265f / 2);
  const Vec3 p = quarter.apply({1, 0, 0});
  check(std::fabs(p.x - 10.f) < 1e-5f && std::fabs(p.z - 1.f) < 1e-5f, "a quarter turn: x to z (x' = x cos - z sin, z' = x sin + z cos)");
  const Box turned = placed(sized(4, 1, 2), quarter);
  check(std::fabs((turned.hi.x - turned.lo.x) - 2.f) < 1e-4f && std::fabs((turned.hi.z - turned.lo.z) - 4.f) < 1e-4f, "a turned box: its sides swapped");
}

static void kinds()
{
  Builder b;
  for (int k = 0; k < 6; k++) b.add(k, at(1, 0, 0), cube(1));      /* in every list */
  b.add(2, at(2, 10, 0), cube(1));                                    /* in one */
  for (int k : {0, 1, 4, 5}) b.add(k, at(3, 20, 0), cube(1));         /* leaves and comes back */
  b.add(1, at(4, 30, 0), Box());                                      /* no points: left out */
  b.add(3, at(1, 0, 0), cube(1));                                     /* the same twice in a list */
  const World w = b.build();
  check(w.pieces.size() == 3, "one piece per placement, an empty model left out");
  check(w.keys == 6, "the keys counted");
  const Piece *perm = find(w, 1, 0), *single = find(w, 2, 10), *ret = find(w, 3, 20);
  check(perm && perm->kind == Kind::Permanent && perm->keys.size() == 6, "permanent, each key once");
  check(single && single->kind == Kind::Single, "single");
  check(ret && ret->kind == Kind::Returns, "returns");
  check(ret && ret->at(4) && !ret->at(2) && ret->distance(2) == 1 && ret->distance(3) == 1, "keys and distances");

  check(w.find(2, {10.f, 0.f, 0.02f}) == index_of(w, single) && w.find(2, {10.2f, 0.f, 0.f}) < 0 && w.find(3, {10.f, 0.f, 0.f}) < 0, "find: a model where it stands, not a little off, not another model");

  Builder t;
  t.add(0, at(5, 0, 0, 0.f, 77), cube(1));
  t.add(1, at(5, 0, 0, 0.f, 77), cube(1));
  t.add(1, at(5, 0, 0, 0.f, 78), cube(1));
  check(t.build().pieces.size() == 2, "tags: the game's own words say which entry it is");
}

static void alternatives()
{
  Builder b;
  /* a door shut (keys 0-1) and open (keys 3-4) at one place; the same crate nudged 0.1 (keys 0-2
   * and 5); a desk inside a room, both everywhere; a lamp next to the door, everywhere */
  for (int k : {0, 1}) b.add(k, at(10, 0, 0), sized(2, 3, 0.2f));
  for (int k : {3, 4}) b.add(k, at(11, 0, 0.05f), sized(2, 3, 0.25f));
  for (int k : {0, 1, 2}) b.add(k, at(20, 50, 0), cube(1));
  b.add(5, at(20, 50.1f, 0), cube(1));
  for (int k = 0; k < 6; k++) b.add(k, at(30, 100, 0), sized(20, 5, 20)), b.add(k, at(31, 100, 2), sized(1, 1, 1));
  for (int k = 0; k < 6; k++) b.add(k, at(40, 2.5f, 0), sized(0.5f, 3, 0.5f));
  const World w = b.build();
  const int shut = index_of(w, find(w, 10, 0)), open = index_of(w, find(w, 11, 0));
  const int crate = index_of(w, find(w, 20, 50)), nudged = index_of(w, find(w, 20, 50.1f));
  const int room = index_of(w, find(w, 30, 100)), desk = index_of(w, find(w, 31, 100));
  const int lamp = index_of(w, find(w, 40, 2.5f));
  check(shut >= 0 && open >= 0 && has(w.pieces[size_t(shut)].alternatives, open), "a door shut and open: alternatives");
  check(crate >= 0 && nudged >= 0 && has(w.pieces[size_t(crate)].alternatives, nudged), "a copy nudged a little: alternatives");
  check(room >= 0 && w.pieces[size_t(room)].alternatives.empty() && w.pieces[size_t(desk)].alternatives.empty(), "a desk in a room: none");
  check(lamp >= 0 && w.pieces[size_t(lamp)].alternatives.empty(), "a lamp beside the door: none");
  /* clashes: a wall that stands into a room only other keys have (shares a fifth of the wall,
   * not half of the room): not an alternative, but out of place at the room's keys */
  {
    Builder c;
    for (int k : {0, 1}) c.add(k, at(50, 0, 0), sized(2, 3, 30));        /* the wall: keys 0-1 */
    for (int k : {2, 3}) c.add(k, at(51, -10, 0), sized(22, 3, 15));     /* the room, reaching into it: keys 2-3 */
    for (int k : {0, 1, 2, 3}) c.add(k, at(52, 0, 40), cube(1));          /* a cabinet away from both, everywhere but */
    c.add(4, at(53, 30, 0), cube(1));                                     /* one only key 4 has, standing alone */
    const World cw = c.build();
    const int wall = index_of(cw, find(cw, 50, 0)), room2 = index_of(cw, find(cw, 51, -10)), alone = index_of(cw, find(cw, 53, 30));
    check(wall >= 0 && room2 >= 0 && cw.pieces[size_t(wall)].alternatives.empty() && has(cw.pieces[size_t(wall)].clashes, room2), "a wall into a room of other keys: a clash, not an alternative");
    check(cw.clashes_at(wall, 2) && !cw.clashes_at(wall, 1) && !cw.clashes_at(alone, 2), "clashes_at: where the room is listed only; one alone fits in anywhere");
  }

  /* at key 1 the game shows the shut door: not the open one */
  std::vector<int> s = select(w, 1, nullptr);
  check(!has(s, open) && !has(s, shut), "key 1: the game's own door, the other not added");
  /* at key 2 neither list has a door: the nearer in keys (shut, 1 away; open, 1 away: the
   * first) and only one */
  s = select(w, 2, nullptr);
  check(has(s, shut) != has(s, open), "key 2: one door of the two");
  /* the crate: the game shows it at 0-2; at 3 the nearer copy is the first one (1 away) */
  s = select(w, 3, nullptr);
  check(has(s, crate) && !has(s, nudged), "key 3: the nearer copy only");
  s = select(w, 5, nullptr);
  check(!has(s, crate) && !has(s, nudged), "key 5: the game's copy, no other");
  s = select(w, 3, nullptr, {0, true});
  check(has(s, open) && has(s, room) && !has(s, shut), "with_own: the game's ones too; reach 0: no others");
  s = select(w, 5, nullptr, {1, false});
  check(has(s, open) && !has(s, shut), "reach 1: the door 1 away, not the one 4 away");
  s = select(w, 1, nullptr, {-1, false, false});
  check(has(s, open) && has(s, nudged) && !has(s, shut), "alternatives off: all the others, the game's own still out");
}

static void chains()
{
  /* a and b alternatives, b and c alternatives, a and c together in key 0: at key 0 the game has
   * a and c, b stays out; at key 1 (only b) a and c stay out */
  Builder bld;
  bld.add(0, at(1, 0, 0), sized(2, 2, 2));
  bld.add(0, at(3, 1.2f, 0), sized(2, 2, 2));
  bld.add(1, at(2, 0.6f, 0), sized(2, 2, 2));
  const World w = bld.build();
  const int a = index_of(w, find(w, 1, 0)), b = index_of(w, find(w, 2, 0.6f)), c = index_of(w, find(w, 3, 1.2f));
  check(has(w.pieces[size_t(a)].alternatives, b) && has(w.pieces[size_t(b)].alternatives, c) && !has(w.pieces[size_t(a)].alternatives, c), "a chain: a-b, b-c, not a-c");
  check(select(w, 0, nullptr).empty(), "key 0: b out");
  check(select(w, 1, nullptr).empty(), "key 1: a and c out");
  const std::vector<int> s = select(w, 2, nullptr);
  check(has(s, b) && !has(s, a) && !has(s, c), "key 2: b, 1 away, and so neither a nor c");
}

static void camera()
{
  Builder b;
  b.add(0, at(1, 0, 0), cube(1));
  b.add(1, at(2, 0, 20), cube(1));     /* ahead */
  b.add(1, at(3, 0, -20), cube(1));    /* behind */
  b.add(1, at(4, 18, 20), cube(1));    /* ahead, at the side of a 4:3 view, in a wide one */
  b.add(1, at(5, 0, 2000), cube(1));   /* past the far plane */
  const World w = b.build();
  Camera cam;                           /* at the origin, looking along +z */
  cam.far_z = 1000.f;
  cam.tan_x = 0.75f;
  std::vector<int> s = select(w, 0, &cam);
  check(has(s, index_of(w, find(w, 2, 0))) && !has(s, index_of(w, find(w, 3, 0))), "ahead in, behind out");
  check(!has(s, index_of(w, find(w, 4, 18))), "4:3: the side one out");
  check(!has(s, index_of(w, find(w, 5, 0))), "past the far plane: out");
  cam.tan_x = 1.f;
  s = select(w, 0, &cam);
  check(has(s, index_of(w, find(w, 4, 18))), "wide: the side one in");
  cam.to_camera = Pose::at({0, 0, 0}, 3.14159265f);   /* turned round */
  s = select(w, 0, &cam);
  check(has(s, index_of(w, find(w, 3, 0))) && !has(s, index_of(w, find(w, 2, 0))), "turned round: behind in, ahead out");
}

/* a model's box is around its points; what is no number, or absurdly far, is left out of it */
static void model_boxes()
{
  /* two points, a triangle (normal, a point, 3 unused words), a quad (normal, two points), the end */
  const float nan = std::nanf("");
  const std::vector<float> f = {
    0, 0, 0,   1, 0, 0,
    0, /*attr*/ 0, 0, 1, /*normal*/ 0, 2, 0, /*point*/ 99, 99, 99, /*unused*/
    0, /*attr*/ 0, 0, 1, 1, 1, -3, /*point*/ -1, 0, 5, /*point*/
    0, /*attr*/ 0, 0, 1, 0, 3e7f, 0, /*point*/ nan, 0, 0, /*point*/
    0, /*attr: the end*/ 0, 0, 0,
  };
  std::vector<uint32_t> w(f.size());
  std::memcpy(w.data(), f.data(), f.size() * 4);
  w[6] = 2, w[16] = 3, w[26] = 3;
  const Mesh mesh = model2::read_mesh(w.data(), w.size(), 0);
  const Box b = box_of(mesh);
  check(mesh.faces.size() == 3 && !b.empty() && b.lo.x == -1.f && b.hi.x == 1.f && b.hi.y == 2.f && b.lo.z == -3.f && b.hi.z == 5.f, "a box: the points of a triangle and a quad, a triangle's unused words and absurd points left out");
  check(box_of(Mesh()).empty(), "a model with no points: no box");
}

/* poses: one after another, and back */
static void poses()
{
  const Pose a = Pose::at({3, -2, 7}, 0.7f), b = Pose::at({-1, 4, 2}, -2.1f);
  const Vec3 p{0.3f, 1.5f, -2.f}, q = times(a, b).apply(p), r = a.apply(b.apply(p)), back = a.inverse().apply(a.apply(p)), too = a.back(a.apply(p));
  check(std::fabs(q.x - r.x) + std::fabs(q.y - r.y) + std::fabs(q.z - r.z) < 1e-5f, "a after b");
  check(std::fabs(back.x - p.x) + std::fabs(back.y - p.y) + std::fabs(back.z - p.z) < 1e-5f && std::fabs(too.x - p.x) + std::fabs(too.y - p.y) + std::fabs(too.z - p.z) < 1e-5f, "and back");
  model2::Instance object;
  matrix_of(a, object.matrix);
  check(turn_apart(pose_of(object), a) == 0.f && pose_of(object).t.z == 7.f && object.matrix[2] == a.r[2][0] && object.matrix[6] == a.r[0][2], "the board's matrix: the turn by columns");
  object.scale = 0.5f;
  check(pose_of(object).t.z == 3.5f && pose_of(object).r[1][1] == 0.5f, "an object's scale is in its pose");
}

/* A made-up stage on the screen: the pieces of the game's list, things that are none, other
 * windows, all under a camera nothing says; and the camera and the pieces found again */
static void on_screen()
{
  std::mt19937 dice(20261231);
  const auto number = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(dice); };
  const auto one_of = [&](int n) { return int(dice() % uint32_t(n)); };
  Models models;
  for (uint32_t n = 0; n < 60; n++) models.add(n, {0x1000 + n * 16, 0x2000 + n * 4, 0x00800000 + n * 0x100});
  models.add(60, *models.get(7));   /* (one the table has twice) */
  models.add(7, {1, 2, 3});         /* (a number is one model's: the first) */
  check(models.get(7)->model == 0x00800700 && !models.get(61), "models: by number");
  int cameras = 0, wrong = 0, missed = 0;
  constexpr int STAGES = 200;
  for (int s = 0; s < STAGES; s++)
  {
    /* the stage: three lists of pieces, some of one model, some a row of the very same thing */
    Builder build;
    std::vector<Placement> all;
    const int row = 2 + one_of(12);
    for (int k = 0; k < 40; k++)
    {
      Placement p;
      p.model = uint32_t(k < row ? 3 : one_of(61));
      p.pose = Pose::at({k < row ? 4.f * float(k) : number(-200, 200), number(-5, 20), number(-200, 200)}, k < row || one_of(2) ? 0.f : number(-3, 3));
      if (k < row) p.pose.t.y = 0.f, p.pose.t.z = 30.f;
      p.pose.t.x += 700.f;   /* (far from the world's middle, where all is less exact) */
      all.push_back(p);
    }
    for (int key = 0; key < 3; key++)
      for (size_t i = 0; i < all.size(); i++)
        if (i < size_t(row) || (i + size_t(key)) % 3) build.add(key, all[i], cube(1));
    const World w = build.build();
    /* the camera: turned about two axes */
    Pose tilt;
    const float a = number(-0.4f, 0.4f);
    tilt.r[1][1] = std::cos(a), tilt.r[1][2] = std::sin(a), tilt.r[2][1] = -std::sin(a), tilt.r[2][2] = std::cos(a);
    const Pose camera = times(times(tilt, Pose::at({}, number(-3, 3))), Pose::at({number(-150, 150) - 700.f, number(-10, 0), number(-150, 150)}));
    const int key = one_of(3);
    DrawList list;
    std::vector<int> is;
    const auto draw = [&](uint32_t model, const Pose &pose, int window, uint32_t tag, int piece) {
      model2::Instance &in = list.instances.emplace_back();
      const Models::Model &m = *models.get(model);
      in.texture_points = m.texture_points, in.texture_headers = m.texture_headers, in.model = m.model;
      in.window = uint8_t(window), in.tag = tag;
      matrix_of(pose, in.matrix);
      if (one_of(4) == 0)   /* some with a scale of a port's: the same place on the screen, nearer and smaller */
      {
        in.scale = 0.5f;
        for (float &f : in.matrix) f *= 2.f;
      }
      is.push_back(piece);
    };
    for (int i : w.lists[size_t(key)])
      if (one_of(5))   /* (not all of it: what is off the screen may be left out) */
        draw(w.pieces[size_t(i)].place.model, times(camera, w.pieces[size_t(i)].place.pose), 1, 0, i);
    const size_t of_the_world = is.size();
    for (int n = one_of(4); n > 0; n--)   /* pieces the game has as things of its own, pushed a little off their place */
    {
      const Placement &from = w.pieces[size_t(w.lists[size_t(key)][size_t(row + n)])].place;
      Pose moved = from.pose;
      moved.t.x += number(0.1f, 0.7f);
      draw(from.model, times(camera, moved), 1, 0, -1);
    }
    for (int n = one_of(int(of_the_world)); n > 0; n--)   /* cars and people: the same models too, anywhere */
      draw(uint32_t(one_of(60)), times(camera, Pose::at({number(-200, 200), number(30, 40), number(-200, 200)}, number(-3, 3))), 1, 0, -1);
    const int i = w.lists[size_t(key)][0];
    draw(w.pieces[size_t(i)].place.model, times(camera, w.pieces[size_t(i)].place.pose), 0, 0, -1);    /* in another window */
    draw(w.pieces[size_t(i)].place.model, times(camera, w.pieces[size_t(i)].place.pose), 1, 77, -1);   /* a port's own */
    for (size_t k = is.size(); k > 1; k--)
    {
      const size_t o = dice() % k;
      std::swap(is[k - 1], is[o]), std::swap(list.instances[k - 1], list.instances[o]);
    }
    const int window = scene_window(list);
    Pose found;
    if (window != 1 || !find_camera(list, w, models, key, window, found)) continue;
    const Vec3 x = found.t, y = camera.t;
    if (turn_apart(found, camera) > 1e-3f || std::fabs(x.x - y.x) + std::fabs(x.y - y.y) + std::fabs(x.z - y.z) > 0.005f) continue;
    cameras++;
    const std::vector<int> pieces = find_pieces(list, w, models, found, key, window);
    for (size_t k = 0; k < is.size(); k++) missed += is[k] >= 0 && pieces[k] != is[k], wrong += is[k] < 0 && pieces[k] >= 0;
  }
  check(cameras == STAGES, "the camera found from the list alone, in every made-up stage");
  check(missed == 0, "every piece found among what is drawn");
  check(wrong == 0, "and nothing else taken for one");
  if (cameras != STAGES || missed || wrong) printf("  %d cameras of %d, %d pieces missed, %d wrong\n", cameras, STAGES, missed, wrong);
  /* two pieces of one model in one place, as games' lists have: each object is one of them. But an
   * object drawn twice is one piece twice */
  {
    Builder build;
    build.add(0, at(1, 5, 5), cube(1));
    build.add(0, at(1, 5.01f, 5), cube(1));
    build.add(0, at(1, 5, 5, 0.f, 9), cube(1));
    build.add(0, at(2, 9, 5), cube(1));
    const World w = build.build();
    DrawList list;
    for (int i : {0, 2, 1, 3, 3})
    {
      model2::Instance &in = list.instances.emplace_back();
      const Models::Model &m = *models.get(w.pieces[size_t(i)].place.model);
      in.texture_points = m.texture_points, in.texture_headers = m.texture_headers, in.model = m.model;
      matrix_of(w.pieces[size_t(i)].place.pose, in.matrix);
    }
    check(w.pieces.size() == 4 && find_pieces(list, w, models, Pose(), 0, 0) == std::vector<int>({0, 2, 1, 3, 3}), "twins in one place: a piece for each object, and one drawn twice is one piece twice");
  }
  /* one model at one place, turned two ways (a door shut and open), then a little beside it, and
   * the first again as another key's list words it */
  {
    Builder build;
    build.add(0, at(5, 1, 1, 0.f, 1), cube(1));
    build.add(1, at(5, 1, 1, 1.5f, 2), cube(1));
    build.add(1, at(5, 1.03f, 1, 1.5f, 3), cube(1));
    build.add(2, at(5, 1, 1, 0.f, 4), cube(1));
    const World w = build.build();
    const auto piece = [&](const Pose &pose, int key) {
      DrawList list;
      model2::Instance &in = list.instances.emplace_back();
      in.texture_points = models.get(5)->texture_points, in.texture_headers = models.get(5)->texture_headers, in.model = models.get(5)->model;
      matrix_of(pose, in.matrix);
      return find_pieces(list, w, models, Pose(), key, 0)[0];
    };
    check(piece(Pose::at({1, 0, 1}, 0.001f), 0) == 0 && piece(Pose::at({1, 0, 1}, 1.49f), 0) == 1 && piece(Pose::at({1.03f, 0, 1}, 1.49f), 0) == 2, "one model at one place: the piece turned as the object is, and the nearest");
    check(piece(Pose::at({1, 0, 1}), 2) == 3, "two pieces that are one thing: the one the key's list has");
    check(piece(Pose::at({1.2f, 0, 1}), 0) < 0, "none where none stands");
  }
  /* a list with nothing of the world's in it, or with one piece only: no camera */
  Builder build;
  build.add(0, at(1, 5, 5), cube(1));
  build.add(0, at(2, 9, 5), cube(1));
  const World w = build.build();
  DrawList list;
  Pose camera = Pose::at({1, 2, 3});
  check(!find_camera(list, w, models, 0, 0, camera) && !find_camera(list, w, models, 9, 0, camera), "an empty list, a key of no list: no camera");
  list.instances.emplace_back();
  list.instances[0].texture_points = 0x1010, list.instances[0].texture_headers = 0x2004, list.instances[0].model = 0x00800100;
  matrix_of(Pose::at({0, 0, 9}), list.instances[0].matrix);
  check(!find_camera(list, w, models, 0, 0, camera) && camera.t.z == 3.f, "one piece alone: no camera, and the caller's as it was");
  list.instances.push_back(list.instances[0]);
  check(!find_camera(list, w, models, 0, 0, camera), "one piece drawn twice is one piece");
  DrawList one;
  one.instances.push_back(list.instances[0]);
  build.add(0, at(1, 5.01f, 5), cube(1));
  check(!find_camera(one, build.build(), models, 0, 0, camera), "one object where two pieces of its model stand is one object");
  list.instances[1].texture_points = 0x1020, list.instances[1].texture_headers = 0x2008, list.instances[1].model = 0x00800200;
  matrix_of(Pose::at({4, 0, 9}), list.instances[1].matrix);
  check(find_camera(list, w, models, 0, 0, camera) == 2 && std::fabs(camera.t.x + 5.f) < 1e-5f && std::fabs(camera.t.z - 4.f) < 1e-5f, "two of them: a camera, and two agree");
}

/* seams: corners that nearly meet become one point */
static void welds()
{
  const float gap = 0.01f;
  std::vector<Vec3> p = {
      {10.f, 0.f, 5.f}, {10.004f, 0.f, 5.f},                        /* two walls' corners 4 mm apart */
      {10.f, 3.f, 5.f}, {10.f, 3.f, 5.f}, {10.006f, 3.f, 5.f},      /* one of them shared by two faces */
      {20.f, 0.f, 0.f}, {20.f, 0.f, 0.f},                           /* the very same place: joined already */
      {30.f, 0.f, 0.f}, {30.008f, 0.f, 0.f}, {30.016f, 0.f, 0.f},   /* a row wider than the gap */
      {40.f, 0.f, 0.f}, {40.02f, 0.f, 0.f},                         /* apart */
  };
  const std::vector<Vec3> was = p;
  const size_t moved = weld(p, gap);
  check(moved == 5, "the corners that nearly meet move, and no other");
  check(std::fabs(p[0].x - 10.002f) < 1e-5f && p[0].x == p[1].x, "two corners meet at their middle");
  check(p[2].x == p[3].x && p[3].x == p[4].x && std::fabs(p[2].x - 10.003f) < 1e-5f, "a place two faces share counts once");
  check(p[5].x == was[5].x && p[6].x == was[6].x, "the same place is left as it is");
  check(p[7].x == was[7].x && p[8].x == was[8].x && p[9].x == was[9].x, "a row of near points is not one point");
  check(p[10].x == was[10].x && p[11].x == was[11].x, "points apart stay apart");
  /* a strip 4 mm wide next to a wall's corner: its two sides stay two */
  std::vector<Vec3> thin = {{1.f, 0.f, 0.f}, {1.004f, 0.f, 0.f}, {1.002f, 0.001f, 0.f}, {5.f, 0.f, 0.f}, {5.003f, 0.f, 0.f}};
  const std::vector<uint32_t> shape = {7, 7, 8, 7, 9};
  const std::vector<Vec3> thin_was = thin;
  check(weld(thin, gap, &shape) == 2, "with shapes, only what joins two of them moves");
  check(thin[0].x == thin_was[0].x && thin[1].x == thin_was[1].x && thin[2].x == thin_was[2].x, "a shape's own corners are never joined");
  check(thin[3].x == thin[4].x, "corners of two shapes meet");
  /* two dressings of one wall 4 mm apart are left where they are; with the next wall's corner
   * between them, the three meet */
  const auto dressings = [](uint32_t a, uint32_t b) { return (a == 1 && b == 2) || (a == 2 && b == 1); };
  std::vector<Vec3> two = {{1.f, 0.f, 0.f}, {1.004f, 0.f, 0.f}, {5.f, 0.f, 0.f}, {5.004f, 0.f, 0.f}, {5.002f, 0.001f, 0.f}};
  const std::vector<uint32_t> whose = {1, 2, 1, 2, 3};
  const std::vector<Vec3> two_was = two;
  check(weld(two, gap, &whose, dressings) == 3, "shapes kept apart are joined only through another");
  check(two[0].x == two_was[0].x && two[1].x == two_was[1].x, "two dressings of one thing are not joined");
  check(two[2].x == two[3].x && two[3].x == two[4].x && two[2].y == two[4].y, "but meet where a third piece meets both");
  std::vector<Vec3> one = {{1.f, 2.f, 3.f}};
  check(weld(one, gap) == 0 && weld(p, 0.f) == 0, "nothing to join");
}

/* a wall (a quad and a triangle over it) along x, from its middle */
static Mesh wall(float length)
{
  Mesh m;
  m.points = {{-length / 2, 0, 0}, {-length / 2, 3, 0}, {length / 2, 0, 0}, {length / 2, 3, 0}, {0, 4, 0}};
  model2::Face quad, top;
  quad.v[0] = 1, quad.v[1] = 0, quad.v[2] = 2, quad.v[3] = 3, quad.attr = 3;
  top.v[0] = 3, top.v[1] = 1, top.v[2] = top.v[3] = 4, top.attr = 2;
  m.faces = {quad, top};
  for (const auto &p : m.points)
    for (int k = 0; k < 3; k++) m.lo[k] = std::min(m.lo[k], p[size_t(k)]), m.hi[k] = std::max(m.hi[k], p[size_t(k)]);
  return m;
}

/* the cracks between a world's pieces */
static void seams()
{
  const float quarter = 3.14159265f / 2;
  const Mesh ten = wall(10.f), dots = [] { Mesh m; m.points = {{0, 0, 0}, {5, 0, 0}}; return m; }();
  const auto mesh_of = [&](uint32_t model) -> const Mesh * { return model == 1 || model == 3 ? &ten : model == 2 ? &dots : nullptr; };
  Builder b;
  const Box box = box_of(ten);
  b.add(0, at(1, 0, 0), box);                      /* 0: x from -5 to 5 */
  b.add(0, at(1, 10.006f, 0), box);                /* 1: the next one, 6 mm on */
  b.add(0, at(1, 15.004f, 5.004f, quarter), box);  /* 2: round the corner, along z, a little off */
  b.add(0, at(1, 60, 0), box);                     /* 3: away from all */
  b.add(1, at(3, 60.004f, 0), box);                /* 4: its other dressing, never with it */
  b.add(0, at(2, 5, 0), cube(1));                  /* 5: no faces: two points in the crack that are nothing's */
  b.add(0, at(9, -5.002f, 0), cube(1));            /* 6: a model nobody knows */
  const World w = b.build();
  const Seams s = close_seams(w, mesh_of);
  check(s.mesh.size() == 7 && s.mesh[0] && s.mesh[1] && s.mesh[2] && s.joined == 3, "the three walls that nearly meet get models of their own");
  check(!s.mesh[3] && !s.mesh[4] && !s.mesh[5] && !s.mesh[6], "one alone, its other dressing, points of no face and an unknown model do not");
  check(s.corners == 25 && s.moved == 8, "eight corners of the 25 move");
  if (!s.mesh[0] || !s.mesh[1] || !s.mesh[2]) return;
  const auto there = [&](int piece, int point) { const auto &p = s.mesh[size_t(piece)]->points[size_t(point)]; return w.pieces[size_t(piece)].place.pose.apply({p[0], p[1], p[2]}); };
  const auto apart = [](const Vec3 &p, const Vec3 &q) { return std::fabs(p.x - q.x) + std::fabs(p.y - q.y) + std::fabs(p.z - q.z); };
  check(apart(there(0, 2), there(1, 0)) < 1e-5f && apart(there(0, 3), there(1, 1)) < 1e-5f, "the first wall's end is the second's start");
  check(apart(there(1, 2), there(2, 0)) < 1e-5f && apart(there(1, 3), there(2, 1)) < 1e-5f, "round the corner too");
  check(s.mesh[0]->points[0] == ten.points[0] && s.mesh[0]->points[4] == ten.points[4] && s.mesh[0]->faces.size() == 2 && s.mesh[0]->faces[0].v[2] == 2, "what does not move is as it was, and the faces are the same");
  check(s.mesh[0]->hi[0] > ten.hi[0] && s.mesh[0]->lo[0] == ten.lo[0], "its box has the new corners");
  check(close_seams(w, mesh_of, 0.001f).joined == 0, "a narrower gap: nothing meets");
  /* a pose that stretches: its corners cannot be brought back, so it is left as it is */
  Builder c;
  Placement wide = at(1, 0, 0);
  wide.pose.r[0][0] = 2.f;
  c.add(0, wide, box);
  c.add(0, at(1, 15.004f, 0), box);
  const Seams t = close_seams(c.build(), mesh_of);
  check(!t.mesh[0] && t.mesh[1], "a piece with more than a turn and a move is left as it is");
}

int main()
{
  boxes_and_poses();
  kinds();
  alternatives();
  chains();
  camera();
  model_boxes();
  poses();
  on_screen();
  welds();
  seams();
  if (failures) { printf("%d failed\n", failures); return 1; }
  printf("model2 world: all passed\n");
  return 0;
}
