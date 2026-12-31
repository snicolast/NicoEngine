/* Motion between two display lists, by objects: what it takes to draw the 3D again between two
 * of a game's frames, each object as a whole.
 *
 * A game of this board draws one list of objects a frame, each a model placed by a matrix. While
 * a list is read, every object gets a key (what it is, and which copy of it: several of one
 * model). Once the list is complete, each copy follows the copy of the previous list nearest to
 * it. between() then gives, for an object, the matrix that put the points of its model where they
 * were in the previous list: a renderer draws each corner part of the way from there to where it
 * is now.
 *
 * An object that turned on its own since the previous list (a wheel) is not blended corner by
 * corner, which would fold it: it keeps this list's shape, turned back by the camera's turn, and
 * travels with its origin. The camera's turn is the one most of the scenery shares.
 *
 * A matrix is 12 floats as the board's geometry processor has them (3 axes in rows, then the
 * origin), a lens two focus lengths. Nothing here knows of a display list or of polygons: a
 * renderer that also follows polygons one by one can be built on it, and gives the weights (how
 * many polygons of each object it kept). */
#pragma once
#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace model2 {

struct ObjectMotion
{
  /* a point as the camera sees it: x and y through the lens (times the focus), z its depth */
  struct Point { float x = 0, y = 0, z = 0; };

  /* ---- while a list is read ---- */
  /* An object starts: what it is (its addresses), its shape (the address of its faces alone, 0 for
   * none), its matrix and the lens (fx, fy). placed false: its points are given as they are, with
   * no matrix */
  void begin_object(uint64_t what, uint64_t shape, bool placed, const float *matrix, float fx, float fy);
  /* the present object's number, counted from 0 as begin_object came */
  uint32_t object() const { return m_objects.empty() ? 0 : uint32_t(m_objects.size() - 1); }
  /* With by_objects (set before a list is read) no polygon is needed: whole() gives how many faces
   * an object's model has and their box in the model's space (least x, y, z, most x, y, z). The
   * objects then weigh by their faces, or by what weigh() gives them before finish() (those that
   * are seen), and are near where they were by their boxes' corners */
  bool by_objects = false;
  void whole(uint32_t object, uint32_t faces, const float *box);
  void weigh(uint32_t object, uint32_t weight) { if (object < m_objects.size()) m_objects[object].weight = weight; }
  /* the object is a fixed piece of the stage's scenery (model2/world), known by its model and
   * place: never part of the vehicle the players ride in */
  void mark_world(uint32_t object) { if (object < m_objects.size()) m_objects[object].world = true; }
  bool world(uint32_t object) const { return object < m_objects.size() && m_objects[object].world; }
  /* The vehicle the players ride in (objects within COCKPIT of the camera that stay there from one
   * list to the next) may shake a frame one way and the next the other: its pillars are then seen
   * double. With this its objects are drawn at the average of their places in this list and the
   * previous one */
  bool steady_cockpit = false;
  static constexpr float COCKPIT = 4.f;
  /* The list is complete: each copy of an object follows the copy of the previous list nearest to
   * it or, with none of the same textures there, the nearest one of the same shape left over (smoke
   * whose pictures follow one another, a car that turns white when shot). weights: one for each
   * object, for a list not read by_objects (none: all 0) */
  void finish(const uint32_t *weights = nullptr);
  /* the list about to be replaced: its objects' places, for the next one */
  void next();

  /* ---- between two lists ---- */
  /* how the camera turned since the previous list (the turn most of the scenery shares, by
   * weight), which objects turned on their own by more than 10 degrees, and which are near enough
   * to where they were to be blended (not a camera cut) */
  struct Turns
  {
    float camera[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    bool found = false;           /* objects of the previous list followed (not a cut) */
    std::vector<char> spins;
    std::vector<char> close;      /* by the objects' boxes with by_objects; else all 0, for the caller to fill */
  };
  Turns turns(const uint32_t *weights = nullptr) const;
  /* An object's motion: every corner of it moves by one rule, and that rule is a matrix, from a
   * point of the model (as the object's matrix takes it) to where its corner was, through the
   * lens. BETWEEN: a corner is drawn t of the way from `was` of its point to where it is now.
   * STEADY: from `was` of it to `to` of it, at the list's own moment (t 1) too. NOW: where it is.
   * A matrix here: 3 rows (x and y through the lens, z) of 4 (the point's x, y, z and 1).
   * was_own: `was` is its own place in the previous list, whatever the kind: with NOW, one it is
   * not drawn moving from, too far or out of sight */
  struct Between { enum { NOW, BETWEEN, STEADY } kind = NOW; float was[12] = {}, to[12] = {}; bool was_own = false; };
  Between between(uint32_t object, const Turns &turns) const;

  /* The up axis and the x axis most of this list's objects share by weight (the scenery's), as the
   * camera sees them; false with no object placed by a matrix. With `near_up`, the up axis is one
   * within 5 degrees of it (false when none is) */
  bool scenery_axes(const uint32_t *weights, float up[3], float x[3], const float *near_up = nullptr) const;

  size_t objects() const { return m_objects.size(); }
  uint64_t object_key(uint32_t object) const { return object < m_objects.size() ? m_objects[object].key : 0; }
  /* this list's objects, a line each */
  void dump_objects(FILE *f) const;

protected:
  /* from a corner as it is now to where the object `by` of this list would have put it in the
   * previous one (3 rows of 4); false when `by` was not there */
  bool carried(int by, float *map) const;
  int carrier(uint32_t object) const { return object < m_carrier.size() ? m_carrier[object] : -1; }

  struct ObjectPlace
  {
    uint64_t what, shape, key;
    float axes[9];                /* the matrix's 3 x 3, the camera's turn in it */
    Point origin;                 /* as the corners have it, through the lens */
    float fx, fy;
    bool placed;
    /* steady_cockpit: the place it is drawn at (the same as axes and origin for all else), and
     * what it takes to know it: how it moved since the previous list, and whether it shook */
    bool steady = false;
    float steady_axes[9] = {};
    Point steady_origin{};
    float moved[3] = {};
    bool moved_known = false, shook = false;
    bool world = false;           /* mark_world() */
    uint32_t faces = 0, weight = 0;   /* whole(), weigh() */
    float box[6] = {};
  };
  std::vector<ObjectPlace> m_objects;
  std::unordered_map<uint64_t, uint32_t> m_copies;
  std::unordered_map<uint64_t, ObjectPlace> m_prev_objects;
  /* the previous list's copies of each object (a vehicle's four wheels, a row of trees): a copy
   * follows the one nearest to it there, not the one drawn in the same turn, which changes as they
   * pass each other or as new ones come in */
  std::unordered_map<uint64_t, std::vector<const ObjectPlace *>> m_prev_copies;
  /* each object's carrier (finish): the object it moves with when it has nothing of its own to
   * follow, or -1 */
  std::vector<int> m_carrier;
};

}  // namespace model2
