// Motion Smooth's clock (viewer/smooth_pace.h): frames as a game makes them
// and a screen sees them, and where each picture is drawn
#include <cmath>
#include <cstdio>
#include <vector>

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
    p.stop();
    CHECK(!p.on && p.between() == 1.0f && p.due());
}

int main() {
    test_basics();
    test_steady();
    test_late();
    if (g_failed) {
        printf("pace: %d failed\n", g_failed);
        return 1;
    }
    printf("pace: steady at 60 to 240 Hz, a frame late now and then, the clock's rules all as expected\n");
    return 0;
}
