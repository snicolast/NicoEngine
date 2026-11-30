// Motion Smooth's clock (viewer/smooth_pace.h): frames as a game makes them
// and a screen sees them, and where each picture is drawn
#include <cmath>
#include <cstdio>
#include <array>
#include <vector>

#include "smooth_check.h"
#include "smooth_pace.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

using viewer::SmoothPace;

// A game making a frame every `frame` seconds and a screen refreshing every
// `refresh`: what each picture shows, in the game's frames (the frame before
// the one in hand plus how far between it is)
static std::vector<double> run(double frame, double refresh, int pictures, double late_every = 0) {
    SmoothPace p;
    std::vector<double> shown;
    double now = 0;
    uint64_t taken = 0;
    for (int i = 0; i < pictures; i++) {
        // the newest frame the game has made by now (one of them late now and then)
        uint64_t made = uint64_t(now / frame) + 1;
        if (late_every > 0 && made > 1 && made % uint64_t(late_every) == 0 && now - double(made - 1) * frame < 0.8 * frame) made--;
        p.step(refresh, frame);
        if (i == 0) p.step(-refresh, frame);   // (the first picture: no time before it)
        if (p.due()) {
            if (made != taken) taken = made, p.took(made);
            else p.missed();
        }
        shown.push_back(double(p.from) + p.between() * double(p.to - p.from));
        now += refresh;
    }
    return shown;
}

static void test_steady() {
    // 57.5 frames a second on a 60 Hz screen: each picture a little further
    // on than the one before, never back, never the same twice (once going)
    const double frame = 1.0 / 57.524;
    for (double hz : {60.0, 75.0, 120.0, 144.0, 240.0}) {
        const std::vector<double> s = run(frame, 1.0 / hz, 600);
        const double step = 57.524 / hz;
        int same = 0, back = 0, uneven = 0;
        for (size_t i = 20; i < s.size(); i++) {
            const double d = s[i] - s[i - 1];
            same += d < 1e-6;
            back += d < -1e-6;
            uneven += std::fabs(d - step) > 0.05;
        }
        CHECK(back == 0);
        CHECK(same == 0);
        CHECK(uneven == 0);
        if (back || same || uneven) printf("  at %.0f Hz: %d back, %d the same, %d uneven\n", hz, back, same, uneven);
    }
}

static void test_late() {
    // A frame late now and then: the picture holds (never goes back), then on
    const std::vector<double> s = run(1.0 / 57.524, 1.0 / 60.0, 600, 7);
    int back = 0, moved = 0;
    for (size_t i = 1; i < s.size(); i++) back += s[i] < s[i - 1] - 1e-6, moved += s[i] > s[i - 1] + 1e-6;
    CHECK(back == 0);
    CHECK(moved > 500);
}

static void test_hitch() {
    // A picture that took 0.3 seconds, of which the clock was told 0.1 (the
    // viewer's longest step): the game went 17 frames on meanwhile. The
    // clock catches up at the next frame taken, and after it each picture
    // goes from a frame to the next one or two, as before
    const double frame = 1.0 / 57.524, refresh = 1.0 / 120.0;
    SmoothPace p;
    double now = 0;
    uint64_t taken = 0;
    int wide = 0, behind = 0;
    for (int i = 0; i < 600; i++) {
        const double dt = i == 200 ? 0.3 : refresh;
        now += dt;
        p.step(std::min(dt, 0.1), frame);
        const uint64_t made = uint64_t(now / frame) + 1;
        if (p.due()) {
            if (made != taken) {
                taken = made, p.took(made);
                if (i > 210) wide += p.to - p.from > 2;
            } else {
                p.missed();
            }
        }
        if (i > 210) behind += double(made) - p.clock > 3.0;
    }
    CHECK(wide == 0);
    CHECK(behind == 0);
    if (wide || behind) printf("  after the hitch: %d frames taken far apart, %d pictures far behind\n", wide, behind);
}

static void test_basics() {
    SmoothPace p;
    CHECK(p.due() && p.between() == 1.0f);
    p.took(100);   // the first: from the frame before it
    CHECK(p.on && p.from == 99 && p.to == 100 && p.between() == 0.0f && !p.due());
    p.step(0.5, 1.0);
    CHECK(std::fabs(p.between() - 0.5f) < 1e-6f && !p.due());
    p.step(0.6, 1.0);
    CHECK(p.due() && p.between() == 1.0f);
    p.took(101);   // taken when due: the clock carries on past it
    CHECK(p.from == 100 && p.to == 101 && std::fabs(p.between() - 0.1f) < 1e-5f);
    p.step(1.0, 1.0);
    p.missed();    // due, none came: the next starts where the picture is
    p.step(0.5, 1.0);
    p.took(103);   // two frames on: the picture goes over both
    CHECK(p.from == 101 && p.to == 103 && p.between() == 0.0f);
    p.step(1.0, 1.0);
    CHECK(std::fabs(p.between() - 0.5f) < 1e-6f);
    p.took(103);   // the same again (a game started anew): from the frame before
    CHECK(p.from == 102 && p.to == 103);
    p.step(1.0, 1.0);
    p.took(106, 105);   // 104 and 105 made but never taken: its vertices moved from 105
    CHECK(p.from == 105 && p.to == 106 && p.between() == 0.0f);
    p.step(0.5, 1.0);
    p.took(107, 0);     // not said: from the one taken before it
    CHECK(p.from == 106 && p.to == 107);
    p.stop();
    CHECK(!p.on && p.between() == 1.0f && p.due());
}

// F9's check (viewer/smooth_check.h): each moving vertex drawn from where a
// vertex of the frame before was, or not, by model
static void test_check() {
    const std::vector<std::array<float, 3>> before = {{0, 0, -10}, {1, 0, -10}, {0, 1, -10}, {500.25f, -3, -800}};
    nico::Frame now;
    auto add = [&](float x, float y, float z, float mx, float my, float mz) {
        nico::Vertex& v = now.vertices.emplace_back();
        v.pos[0] = x, v.pos[1] = y, v.pos[2] = z;
        v.moved[0] = mx, v.moved[1] = my, v.moved[2] = mz;
    };
    add(0.5f, 0, -10, 0.5f, 0, 0);            // from the first: found
    add(1.25f, 0.5f, -9, 0.25f, 0.5f, 1);     // from the second: found (and far for its distance)
    add(0, 1, -10, 0, 0, 0);                  // still
    add(500.5f, -3, -801, 0.25f, 0, -1);      // from the fourth, far away: found despite the rounding
    add(3, 3, -10, 0.5f, 0.5f, 0);            // from nowhere
    add(0, 0, -2, 0, 0, 0.5f);                // from nowhere, and far for its distance
    now.models.resize(2);
    now.models[0].opaque = {0, 3};
    now.models[1].opaque = {3, 3};
    const viewer::MotionCheck c = viewer::check_motion(now, before);
    CHECK(c.vertices == 6 && c.moving == 5 && c.lost == 2 && c.jumped == 2);
    CHECK(c.worst.size() == 1 && c.worst[0].model == 1 && c.worst[0].lost == 2 && c.worst[0].moving == 3);
    CHECK(c.worst[0].pos[0] == 3 && c.worst[0].from[0] == 2.5f);
    // Nothing before (the first frame): every moving vertex from nowhere
    CHECK(viewer::check_motion(now, {}).lost == 5);
}

int main() {
    test_basics();
    test_steady();
    test_late();
    test_hitch();
    test_check();
    if (g_failed) {
        printf("pace: %d failed\n", g_failed);
        return 1;
    }
    printf("pace: steady at 60 to 240 Hz, a frame late now and then, a long picture caught up, the clock's rules and F9's check all as expected\n");
    return 0;
}
