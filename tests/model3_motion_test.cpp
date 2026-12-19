// Model 3 motion without a renderer, game, or board.
#include "rigid_motion.h"
#include <cstdio>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    float matrix[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,7,1};
    CHECK(model3_motion::rigid_basis(matrix));
    matrix[0] = 2;
    CHECK(!model3_motion::rigid_basis(matrix));
    matrix[0] = 1;
    matrix[4] = 0.01f;   // shear, even though column lengths are close to one
    CHECK(!model3_motion::rigid_basis(matrix));

    model3_motion::RigidMotion motion;
    const float axes[] = {1,0,0, 0,1,0, 0,0,1};
    const float zero[] = {0,0,0};
    const float old[] = {5,0,-20};
    motion.begin_frame(10, false);
    motion.observe(1, 42, old, axes, axes, zero);
    CHECK(!motion.find(1));
    motion.begin_frame(12, true);
    CHECK(motion.travel_limit(-20, true) == 10);
    CHECK(motion.travel_limit(-20, false) == 5);
    CHECK(motion.travel_limit(20, true) == 10);
    CHECK(motion.travel_limit(20, false) == 5);
    for (float z : {-1.0f, -0.5f, -0.0f, 0.0f, 0.5f, 1.0f}) {
        CHECK(motion.travel_limit(z, true) == 0.5f);
        CHECK(motion.travel_limit(z, false) == 0.25f);
    }
    // As with max(1, fabs(z)), an unordered depth uses the minimum.
    CHECK(motion.travel_limit(std::numeric_limits<float>::quiet_NaN(), false) == 0.25f);

    // A new mesh and a camera turn. Its local (0,5,0) corner was (5,5,-20).
    const float turned[] = {0.96f,0.28f,0, -0.28f,0.96f,0, 0,0,1};
    const float now[] = {4.8f,1.4f,-20}, point[] = {3.4f,6.2f,-20};
    motion.observe(2, 42, now, turned, turned, zero);
    CHECK(motion.find(2) && !motion.find(1));
    float prev[3];
    motion.find(2)->apply(point, prev);
    CHECK(std::fabs(prev[0] - 5) < 1e-5f && std::fabs(prev[1] - 5) < 1e-5f && prev[2] == -20);
    motion.observe(3, 42, now, turned, axes, zero);  // not world-aligned
    CHECK(!motion.find(3));

    // Repeated frame, rewind, long gap, lost tracking and an empty scene.
    for (uint64_t frame : {12, 8, 11, 13}) {
        motion.begin_frame(frame, frame != 13);
        motion.observe(2, 42, now, turned, turned, zero);
        CHECK(!motion.find(2) && motion.travel_limit(-20, true) == 5);
    }
    motion.begin_frame(14, false);
    motion.begin_frame(15, true);
    motion.observe(2, 42, now, turned, turned, zero);
    CHECK(!motion.find(2));
    const float turn90[] = {0,1,0, -1,0,0, 0,0,1};
    const float rotated[] = {0,5,-20};
    motion.begin_frame(16, true);
    motion.observe(2, 42, rotated, turn90, turn90, zero);
    CHECK(!motion.find(2));  // too much rotation despite the same world origin
    return 0;
}
