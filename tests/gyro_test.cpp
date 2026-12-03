// A pad's gyroscope made into turns (input/gyro.h), with readings made up
// here: the drift learnt while the pad lies still, the turns left and up,
// the same with the pad held flat or upright, and a hand's tremor softened.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "gyro.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

constexpr uint64_t TICK = 5'000'000;   // a reading every 5 ms, as a DualSense over USB gives them (about)

bool near(float a, float b, float by = 1e-4f) { return std::fabs(a - b) <= by; }

// A pad that gives its readings at a steady pace
struct MadePad {
    nico::GyroTurn turn;
    uint64_t t = 1'000'000'000;
    float up[3] = {0, 9.81f, 0};   // the accelerometer at rest: gravity along y (the pad flat on a desk)
    // `n` readings of the gyroscope `w` (rad/s), each with the accelerometer at rest
    void run(int n, float wx, float wy, float wz) {
        for (int i = 0; i < n; i++) {
            turn.accel(up);
            const float w[3] = {wx, wy, wz};
            turn.gyro(w, t += TICK);
        }
    }
    void taken(float& left, float& upward) { turn.take(left, upward); }
};

}   // namespace

int main() {
    float left = 0, up = 0;

    // Flat on the desk with a drift: until it has lain still for half a
    // second the drift turns it; then it is learnt, and the pad is still
    {
        MadePad pad;
        pad.run(60, 0.0f, 0.02f, 0.0f);   // 0.3 seconds
        pad.taken(left, up);
        CHECK(!pad.turn.calibrated() && left > 0 && near(up, 0));
        pad.run(80, 0.0f, 0.02f, 0.0f);   // past half a second still
        CHECK(pad.turn.calibrated());
        pad.taken(left, up);
        pad.run(200, 0.0f, 0.02f, 0.0f);
        pad.taken(left, up);
        CHECK(near(left, 0) && near(up, 0));

        // Turned to the left around the room's up (y here): so many radians
        pad.run(100, 0.0f, 0.02f + 1.0f, 0.0f);   // 1 rad/s for half a second
        pad.taken(left, up);
        CHECK(near(left, 0.5f, 0.01f) && near(up, 0));
        // ... and to the right
        pad.run(100, 0.0f, 0.02f - 1.0f, 0.0f);
        pad.taken(left, up);
        CHECK(near(left, -0.5f, 0.01f));
        // Its front tilted up (around x), then down
        pad.run(40, 0.5f, 0.02f, 0.0f);
        pad.taken(left, up);
        CHECK(near(up, 0.1f, 0.005f) && near(left, 0));
        pad.run(40, -0.5f, 0.02f, 0.0f);
        pad.taken(left, up);
        CHECK(near(up, -0.1f, 0.005f));
        // Taken: nothing more until it turns again
        pad.taken(left, up);
        CHECK(left == 0 && up == 0);
        // A hand's tremor (a turn slower than 0.03 rad/s) moves it far less than a turn would
        pad.run(100, 0.0f, 0.02f + 0.01f, 0.0f);
        pad.taken(left, up);
        CHECK(left > 0 && left < 0.5f * 0.01f * 0.5f);
    }

    // Held upright (gravity along z): the turn to the left is around z now
    {
        MadePad pad;
        pad.up[0] = 0, pad.up[1] = 0, pad.up[2] = 9.81f;
        for (int i = 0; i < 400; i++) pad.turn.accel(pad.up);   // (gravity settles first)
        pad.run(150, 0, 0, 0);
        CHECK(pad.turn.calibrated());
        pad.taken(left, up);
        pad.run(100, 0.0f, 0.0f, 1.0f);
        pad.taken(left, up);
        CHECK(near(left, 0.5f, 0.01f) && near(up, 0));
        pad.run(100, 0.0f, 1.0f, 0.0f);   // (around its own y: no turn of the room's)
        pad.taken(left, up);
        CHECK(near(left, 0, 0.02f));
    }

    // Shaken: not still, so no drift is learnt from it
    {
        MadePad pad;
        for (int i = 0; i < 200; i++) {
            const float shaken[3] = {i % 2 ? 6.0f : -6.0f, 9.81f, 0};
            pad.turn.accel(shaken);
            const float w[3] = {0, 0.02f, 0};
            pad.turn.gyro(w, pad.t += TICK);
        }
        CHECK(!pad.turn.calibrated());
    }

    // A reading after a long gap (the pad asleep) or from before: not a turn
    {
        MadePad pad;
        pad.run(150, 0, 0, 0);
        pad.taken(left, up);
        const float w[3] = {0, 1.0f, 0};
        pad.turn.gyro(w, pad.t += 1'000'000'000);
        pad.turn.gyro(w, pad.t - TICK);
        pad.taken(left, up);
        CHECK(left == 0 && up == 0);
    }

    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("gyro_test: the drift learnt while still, turns left and up flat or upright, a tremor softened: all as expected\n");
    return 0;
}
