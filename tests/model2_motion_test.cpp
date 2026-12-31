// Objects followed from one display list to the next (model2/motion): made-up lists, no ROM. What is checked is
// where each corner of an object was in the list before, against where this test put it.
#include "object_motion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;
#define CHECK(c) do { if (!(c)) { ++g_failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

using model2::ObjectMotion;
using Between = ObjectMotion::Between;

struct Matrix { float m[12]; };                                   // three axes in rows, then the origin

Matrix place(float degrees, float x, float y, float z) {          // turned about the up axis
    const float a = degrees * 3.14159265f / 180.f, c = std::cos(a), s = std::sin(a);
    return {{c, 0, -s, 0, 1, 0, s, 0, c, x, y, z}};
}

Matrix seen(const Matrix& camera, const Matrix& object) {         // an object's place, as the camera sees it
    Matrix r;
    for (int row = 0; row < 4; row++)
        for (int k = 0; k < 3; k++)
            r.m[3 * row + k] = object.m[3 * row] * camera.m[k] + object.m[3 * row + 1] * camera.m[3 + k]
                + object.m[3 * row + 2] * camera.m[6 + k] + (row == 3 ? camera.m[9 + k] : 0.f);
    return r;
}

struct Object { uint64_t what, shape; Matrix at; uint32_t faces; float box, fx, fy; };

// Each list as it was drawn, beside the motion that follows it
struct Lists {
    ObjectMotion motion;
    std::vector<Object> now, before;
    float fx = 300.f, fy = 320.f;
    bool boxes = true;                                            // by_objects; else by weights, as one that keeps polygons

    uint32_t object(uint64_t what, const Matrix& at, uint32_t faces = 6, float box = 1.f, uint64_t shape = 0) {
        motion.by_objects = boxes;
        motion.begin_object(what, shape ? shape : what, true, at.m, fx, fy);
        const float corners[6] = {-box, -box, -box, box, box, box};
        if (boxes) motion.whole(motion.object(), faces, corners);
        now.push_back({what, shape, at, faces, box, fx, fy});
        return motion.object();
    }
    std::vector<uint32_t> weights() const {
        std::vector<uint32_t> w;
        for (const Object& o : now) w.push_back(o.faces);
        return w;
    }
    void finish() { motion.finish(boxes ? nullptr : weights().data()); }
    void next() { motion.next(), before = now, now.clear(); }
    ObjectMotion::Turns turns() const {
        ObjectMotion::Turns t = motion.turns(boxes ? nullptr : weights().data());
        if (!boxes) std::fill(t.close.begin(), t.close.end(), char(1)); // (these lists have no cut)
        return t;
    }
    // where an object put a corner of its box, through its lens
    static void corner(const Object& o, int i, float* out) {
        const float p[3] = {i & 1 ? o.box : -o.box, i & 2 ? o.box : -o.box, i & 4 ? o.box : -o.box};
        for (int k = 0; k < 3; k++) out[k] = (p[0] * o.at.m[k] + p[1] * o.at.m[3 + k] + p[2] * o.at.m[6 + k] + o.at.m[9 + k]) * (k == 0 ? o.fx : k == 1 ? o.fy : 1.f);
    }
    // how far, in pixels, `matrix` puts the corners of the object from where `there` had them
    float off(const float* matrix, float box, const Object& there) const {
        float worst = 0.f;
        for (int i = 0; i < 8; i++) {
            const float p[3] = {i & 1 ? box : -box, i & 2 ? box : -box, i & 4 ? box : -box};
            float want[3], got[3];
            corner(there, i, want);
            for (int k = 0; k < 3; k++) got[k] = matrix[4 * k] * p[0] + matrix[4 * k + 1] * p[1] + matrix[4 * k + 2] * p[2] + matrix[4 * k + 3];
            for (int k = 0; k < 3; k++) worst = std::max(worst, std::fabs(got[k] - want[k]) / std::max(want[2], 1.f) * (k == 2 ? there.fx : 1.f));
        }
        return worst;
    }
    // the object is drawn between where `was` of the list before was and where it is
    bool follows(uint32_t o, size_t was) const {
        const Between b = motion.between(o, turns());
        return b.kind == Between::BETWEEN && off(b.was, now[o].box, before[was]) < 0.02f;
    }
};

// A street of boxes and what is on it, the camera turning 2 degrees a list and moving on
Matrix camera_at(int n) { return place(2.f * float(n), 0.1f * float(n), 0.f, 0.3f * float(n)); }
void street(Lists& l, int n) {
    for (int k = 0; k < 8; k++) l.object(0x100 + uint64_t(k), seen(camera_at(n), place(0.f, -14.f + 4.f * float(k), 0.f, 30.f)));
}

void test_followed() {
    for (const bool boxes : {true, false}) {
        Lists l;
        l.boxes = boxes;
        for (int n = 0; n < 3; n++) {
            if (n) l.next();
            street(l, n);
            const Matrix car = seen(camera_at(n), place(5.f * float(n), 3.f + 0.4f * float(n), 0.f, 18.f));
            l.object(0x200, car);
            l.object(0x300, seen(car, place(40.f * float(n), 1.f, -1.f, 0.f)), 6, 0.3f);           // a wheel
            l.object(0x400 + uint64_t(n), seen(car, place(0.f, 0.f, 2.f, 0.f)), 1, 0.5f);          // smoke: another object in each list
            l.finish();
            if (!n) CHECK(!l.turns().found && l.motion.between(0, l.turns()).kind == Between::NOW); // (nothing before the first)
        }
        const ObjectMotion::Turns t = l.turns();
        CHECK(t.found && l.motion.objects() == 11);
        for (uint32_t o = 0; o < 9; o++) CHECK(l.follows(o, o) && !t.spins[o] && l.motion.between(o, t).was_own);
        // the camera's turn: 2 degrees about the up axis
        const Matrix turn = place(2.f, 0, 0, 0);
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) CHECK(std::fabs(t.camera[3 * i + j] - turn.m[3 * j + i]) < 1e-5f); // (from the old axes to the new)
        // the wheel: turned 47 degrees, so its shape of now, turned back as the camera did, on its hub of then
        CHECK(t.spins[9]);
        const Between wheel = l.motion.between(9, t);
        Object then = l.now[9];
        for (int a = 0; a < 3; a++)
            for (int k = 0; k < 3; k++) then.at.m[3 * a + k] = t.camera[k] * l.now[9].at.m[3 * a] + t.camera[3 + k] * l.now[9].at.m[3 * a + 1] + t.camera[6 + k] * l.now[9].at.m[3 * a + 2];
        std::copy(l.before[9].at.m + 9, l.before[9].at.m + 12, then.at.m + 9);
        CHECK(wheel.kind == Between::BETWEEN && l.off(wheel.was, 0.3f, then) < 0.02f);
        // the smoke, in no list before: it goes with the car, as if it had been over it all along
        const Matrix car = seen(camera_at(1), place(5.f, 3.4f, 0.f, 18.f));
        then = l.now[10], then.at = seen(car, place(0.f, 0.f, 2.f, 0.f));
        const Between smoke = l.motion.between(10, t);
        CHECK(smoke.kind == Between::BETWEEN && !smoke.was_own && l.off(smoke.was, 0.5f, then) < 0.05f);
        CHECK(l.motion.between(11, t).kind == Between::NOW);      // no such object
    }
}

void test_copies() {
    // Four of one model, drawn the other way round: each follows itself. One more at the edge takes nobody's place
    Lists l;
    for (int k = 0; k < 4; k++) l.object(0x500, place(0.f, -6.f + 4.f * float(k), 0.f, 25.f));
    l.finish();
    std::vector<uint64_t> keys;
    for (uint32_t k = 0; k < 4; k++) keys.push_back(l.motion.object_key(k));
    l.next();
    l.object(0x500, place(0.f, -10.3f, 0.f, 25.f));               // the new one comes first
    for (int k = 3; k >= 0; k--) l.object(0x500, place(0.f, -6.3f + 4.f * float(k), 0.f, 25.f));
    l.finish();
    for (uint32_t k = 0; k < 4; k++) CHECK(l.follows(k + 1, 3 - k) && l.motion.object_key(k + 1) == keys[3 - k]);
    CHECK(std::find(keys.begin(), keys.end(), l.motion.object_key(0)) == keys.end());

    // A row going away from the camera, one point on the screen: told apart by their depth
    Lists row;
    for (int k = 0; k < 4; k++) row.object(0x600, place(0.f, 0.f, 0.f, 10.f + 4.f * float(k)));
    row.finish(), row.next();
    for (int k = 3; k >= 0; k--) row.object(0x600, place(0.f, 0.f, 0.f, 9.5f + 4.f * float(k)));
    row.finish();
    for (uint32_t k = 0; k < 4; k++) CHECK(row.follows(k, 3 - k));

    // The two faces of a sign, in one place, turned from each other
    Lists sign;
    sign.object(0x700, place(0.f, 0.f, 0.f, 20.f)), sign.object(0x700, place(180.f, 0.f, 0.f, 20.f));
    sign.finish(), sign.next();
    sign.object(0x700, place(181.f, 0.1f, 0.f, 20.f)), sign.object(0x700, place(1.f, 0.1f, 0.f, 20.f));
    sign.finish();
    CHECK(sign.follows(0, 1) && sign.follows(1, 0));

    // Other textures on the same shape (white for a list): still the same object, near it alone
    Lists white;
    white.object(0x800, place(0.f, 2.f, 0.f, 20.f), 6, 1.f, 0x80), white.object(0x900, place(0.f, -8.f, 0.f, 20.f), 6, 1.f, 0x90);
    white.finish(), white.next();
    white.object(0x801, place(0.f, 2.2f, 0.f, 20.f), 6, 1.f, 0x80), white.object(0x901, place(0.f, 9.f, 0.f, 20.f), 6, 1.f, 0x90);
    white.finish();
    CHECK(white.follows(0, 0) && !white.motion.between(1, white.turns()).was_own);
}

void test_cut() {
    Lists l;
    for (int k = 0; k < 8; k++) l.object(0x100 + uint64_t(k), place(0.f, -14.f + 4.f * float(k), 0.f, 30.f));
    l.finish(), l.next();
    for (int k = 0; k < 8; k++) l.object(0x100 + uint64_t(k), place(90.f, 20.f - 9.f * float(k), 5.f, 80.f + 6.f * float(k)));
    l.finish();
    // drawn where they are; and where each was is still told
    for (uint32_t o = 0; o < 8; o++) {
        const Between b = l.motion.between(o, l.turns());
        CHECK(b.kind == Between::NOW && b.was_own && l.off(b.was, 1.f, l.before[o]) < 0.02f);
    }
    // Something new and far from all else has nothing to go by; points given with no matrix neither
    Lists alone;
    alone.object(0x100, place(0.f, 0.f, 0.f, 30.f)), alone.finish(), alone.next();
    alone.object(0x100, place(1.f, 0.2f, 0.f, 30.f)), alone.object(0x999, place(0.f, 40.f, 0.f, 60.f));
    alone.motion.begin_object(0xabc, 0, false, place(0.f, 0.f, 0.f, 0.f).m, 300.f, 320.f);
    alone.finish();
    const ObjectMotion::Turns t = alone.turns();
    CHECK(alone.follows(0, 0) && alone.motion.between(1, t).kind == Between::NOW && !alone.motion.between(1, t).was_own);
    CHECK(alone.motion.between(2, t).kind == Between::NOW && !alone.motion.between(2, t).was_own);
}

void test_lens() {
    // A zoom: where it was is through the lens of then
    Lists l;
    street(l, 0), l.finish(), l.next();
    l.fx = 330.f, l.fy = 352.f;
    street(l, 1), l.finish();
    for (uint32_t o = 0; o < 8; o++) CHECK(l.follows(o, o));
}

void test_cockpit() {
    // What the players ride in shakes a little one way and the other, right at the camera
    for (const bool steady : {false, true}) {
        Lists l;
        l.motion.steady_cockpit = steady;
        for (int n = 0; n < 3; n++) {
            if (n) l.next();
            street(l, n);
            l.object(0x500, place(0.f, n & 1 ? 0.004f : -0.004f, -0.5f, 2.f), 6, 0.4f);
            const uint32_t wall = l.object(0x501, place(0.f, n & 1 ? 0.004f : -0.004f, 0.5f, 2.f), 6, 0.4f);
            l.motion.mark_world(wall);                            // the same, but scenery: never held
            l.finish();
        }
        const Between b = l.motion.between(8, l.turns());
        CHECK(l.motion.world(9) && !l.motion.world(8) && l.follows(9, 9));
        if (!steady) { CHECK(l.follows(8, 8)); continue; }
        Object middle = l.now[8];
        middle.at.m[9] = 0.f;                                     // the average of one side and the other
        CHECK(b.kind == Between::STEADY && l.off(b.was, 0.4f, middle) < 0.02f && l.off(b.to, 0.4f, middle) < 0.02f);
    }
}

void test_camera() {
    // A big vehicle turning on its own around the camera outweighs the street: it is taken for the camera's turn,
    // unless the street is known for scenery
    for (const bool known : {false, true}) {
        Lists l;
        for (int n = 0; n < 2; n++) {
            if (n) l.next();
            street(l, n);
            l.object(0x200, place(-6.f * float(n), 0.f, 0.f, 3.f), 500, 2.f);
            for (uint32_t k = 0; known && k < 8; k++) l.motion.mark_world(k);
            l.finish();
        }
        const ObjectMotion::Turns t = l.turns();
        const float across = std::fabs(t.camera[2]);              // the sine of the turn
        CHECK(std::fabs(across - std::sin((known ? 2.f : 6.f) * 3.14159265f / 180.f)) < 1e-4f);
    }
    // weigh() has the last word: 1 face seen of the vehicle's 500
    Lists l;
    for (int n = 0; n < 2; n++) {
        if (n) l.next();
        street(l, n);
        l.motion.weigh(l.object(0x200, place(-6.f * float(n), 0.f, 0.f, 3.f), 500, 2.f), 1);
        l.finish();
    }
    CHECK(std::fabs(std::fabs(l.turns().camera[2]) - std::sin(2.f * 3.14159265f / 180.f)) < 1e-4f);
}

void test_axes() {
    Lists l;
    street(l, 5);                                                 // the camera turned 10 degrees
    l.object(0x200, Matrix{{0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 20}}, 100);  // and a big thing lying on its side
    l.finish();
    float up[3], x[3];
    const Matrix camera = camera_at(5);
    CHECK(l.motion.scenery_axes(nullptr, up, x) && std::fabs(up[0] - 1.f) < 1e-5f);
    const float near_up[3] = {0.02f, 0.9998f, 0.f};               // told which way is up
    CHECK(l.motion.scenery_axes(nullptr, up, x, near_up) && std::fabs(up[1] - 1.f) < 1e-5f);
    CHECK(std::fabs(x[0] - camera.m[0]) < 1e-5f && std::fabs(x[2] - camera.m[2]) < 1e-5f);
    const float nowhere[3] = {0.f, 0.f, 1.f};
    CHECK(!l.motion.scenery_axes(nullptr, up, x, nowhere));
    CHECK(!ObjectMotion().scenery_axes(nullptr, up, x));
}

}  // namespace

int main() {
    test_followed();
    test_copies();
    test_cut();
    test_lens();
    test_cockpit();
    test_camera();
    test_axes();
    if (g_failures) { fprintf(stderr, "%d failed\n", g_failures); return 1; }
    printf("all passed\n");
    return 0;
}
