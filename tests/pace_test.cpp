// Motion Smooth's clock (viewer/smooth_pace.h): frames as a game makes them
// and a screen sees them, and where each picture is drawn
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>
#include <array>
#include <vector>

#include "../model3/frame_delivery.h"
#include "smooth_check.h"
#include "smooth_pace.h"
#include "monitor_sync.h"
#include "refresh_clock.h"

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

// A game whose frames reach the viewer `latency` seconds after it made them,
// give or take up to `spread` of a frame, on a screen refreshing every
// `refresh`: pictures held, frames skipped and pictures that went back.
// `say_age`: the frames say how long ago they were ready (took's `age`)
struct Jitter {
    int same = 0, skipped = 0, back = 0;
};
static Jitter run_jitter(double rate, double refresh, double spread, bool say_age) {
    const double frame = 1.0 / rate, latency = 0.009;
    uint32_t seed = 12345;
    auto random = [&] { return double((seed = seed * 1664525u + 1013904223u) >> 8) / double(1u << 24); };
    std::vector<double> ready(4000);   // when each frame can be taken
    for (size_t k = 0; k < ready.size(); k++) ready[k] = double(k) * frame + latency + spread / 57.524 * random();
    SmoothPace p;
    Jitter out;
    double now = 0, last = 0;
    uint64_t taken = 0;
    for (int i = 0; i < 3000; i++) {
        now += refresh;
        p.step(refresh, 1.0 / 57.524);   // (the clock runs at the game's rate as said, whatever it really is)
        uint64_t made = 0;               // the newest there is by now
        while (made + 1 < ready.size() && ready[made + 1] <= now) made++;
        if (p.due()) {
            if (made != taken) {
                // (the frame before it, made but never taken: its vertices moved from there)
                p.took(made, made - 1, say_age ? now - ready[made] : -1.0);
                if (i > 200) out.skipped += taken && made - taken > 1;
                taken = made;
            } else {
                p.missed();
            }
        }
        const double shown = double(p.from) + p.between() * double(p.to - p.from);
        if (i > 200) out.same += shown - last < 1e-6, out.back += shown < last - 1e-6;
        last = shown;
    }
    return out;
}

static void test_jitter() {
    // Frames made on a thread of their own (LiveSource::ahead) and ready up
    // to 0.4 of a frame apart from where they would be, on a 111 Hz screen
    // (The Lost World on Sergi's PC, 2026-11-30). Saying when each was ready,
    // the clock keeps them about halfway between taken at the last moment (a
    // picture held) and put aside for a newer (a frame skipped): a few of
    // each in 2800 pictures, where without it there are about 80. Also with
    // a game a little faster or slower than its rate. Never a picture back
    const Jitter blind = run_jitter(57.524, 1.0 / 111.0, 0.4, false);
    CHECK(blind.same > 40 && blind.skipped > 40);
    for (double rate : {57.524, 57.2, 57.9})
        for (double hz : {111.0, 144.0, 240.0}) {
            const Jitter j = run_jitter(rate, 1.0 / hz, 0.4, true);
            CHECK(j.same < 10 && j.skipped < 10 && j.back == 0);
            if (j.same >= 10 || j.skipped >= 10 || j.back)
                printf("  a game at %.2f Hz on a %.0f Hz screen: %d pictures held, %d frames skipped, %d back\n", rate, hz, j.same,
                       j.skipped, j.back);
        }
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

static void test_tiles() {
    std::mutex mutex;
    std::condition_variable ready;
    uint64_t frame = 10;
    {
        Model3LayerWindow window(mutex, &ready);
        window.composing = std::async(std::launch::async, [&] {
            auto lock = window.snapshot(frame, 10);
            return double(frame);
        });
        CHECK(window.composing.wait_for(std::chrono::seconds(0)) == std::future_status::timeout);
        {
            std::lock_guard<std::mutex> lock(mutex);
            frame = 11;
        }
        ready.notify_all();
        CHECK(window.composing.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
        window.finish();
        CHECK(window.composing.get() == 11);
    }
    {
        // A snapshot published before the task starts is already available.
        Model3LayerWindow window(mutex, &ready);
        auto lock = window.snapshot(frame, 10);
        CHECK(lock.owns_lock() && frame == 11);
    }
    {
        // The board can pause without publishing another vblank.
        Model3LayerWindow window(mutex, &ready);
        window.composing = std::async(std::launch::async, [&] {
            auto lock = window.snapshot(frame, 11);
            return double(frame);
        });
        window.finish();
        CHECK(window.composing.get() == 11);
    }

    // A background sampled at the start or end of a step must appear at
    // the same position throughout that step, with no double advance.
    const float start = model3_back_motion(10, 11, 10, 11, true);
    const float end = model3_back_motion(10, 11, 11, 12, true);
    CHECK(start == 1 && end == -1);
    for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        CHECK(100 + 4 * nico::Frame::back_shift(start, t) == 104 + 4 * nico::Frame::back_shift(end, t));
    }
    CHECK(model3_back_motion(10, 12, 10, 12, false) == 2);
    CHECK(model3_back_motion(10, 12, 11, 13, true) == -2);
    CHECK(model3_back_motion(10, 11, 11, 12, false) == 0);
    CHECK(model3_back_motion(10, 11, 10, 12, true) == 0);
    CHECK(model3_back_motion(10, 11, 11, 11, true) == 0);
    CHECK(model3_back_motion(10, 11, 12, 13, true) == 0);
    CHECK(model3_back_motion(0, 1, 1, 2, true) == 0);
    CHECK(model3_back_motion(10, 10, 11, 11, true) == 0);
}

static void test_delivery() {
    Model3FrameDelivery delivery;
    CHECK(!delivery.ordered());
    nico::Frame next, out;
    auto publish = [&](uint64_t number, double ready, int layer = 0) {
        next.number = number;
        next.number_before = number - 1;
        next.ready = ready;
        next.fade = float(layer);
        delivery.publish(next);
    };

    // Original mode: only the newest. A miss leaves the picture in hand alone.
    publish(1, 0);
    publish(2, 0.017);
    CHECK(delivery.take(out) && out.number == 2);
    CHECK(!delivery.take(out) && out.number == 2);

    // Motion Smooth: each in its turn, however long it waited. The layers made
    // again replace the scene's own and make it no younger
    delivery.smooth(true);
    CHECK(delivery.ordered());
    publish(3, 0.030);
    publish(3, 0.036, 1);
    publish(4, 0.047);
    publish(4, 0.050, 2);
    CHECK(delivery.pending());
    CHECK(delivery.take(out) && out.number == 3 && out.fade == 1 && out.ready == 0.030);
    publish(5, 0.064);
    CHECK(delivery.take(out) && out.number == 4 && out.fade == 2 && out.ready == 0.047);
    CHECK(delivery.take(out) && out.number == 5);
    CHECK(!delivery.take(out) && !delivery.pending());

    // Three wait, no more: the oldest goes. Frames the worker missed are none
    for (uint64_t k : {6, 7, 9, 10}) publish(k, 0.017 * double(k));
    CHECK(delivery.take(out) && out.number == 7);
    CHECK(delivery.take(out) && out.number == 9);
    CHECK(delivery.take(out) && out.number == 10);
    CHECK(!delivery.take(out));

    // Another run, or a state loaded: what waits is of before
    publish(11, 0.2), publish(12, 0.22), publish(4, 0.24);
    CHECK(delivery.take(out) && out.number == 4 && !delivery.take(out));

    // Rebuilding the same 3D frame cancels the old pairing. Settings,
    // pause and switching Motion Smooth off also discard the older ones.
    publish(14, 0.190), publish(15, 0.204);
    CHECK(delivery.pending());
    next.number = next.number_before = 15;
    next.ready = 0.205;
    delivery.publish(next);
    CHECK(!delivery.pending() && delivery.take(out) && out.number == 15 && out.ready == 0.204);
    publish(16, 0.220), publish(17, 0.235), publish(18, 0.250);
    delivery.discard_previous();
    CHECK(!delivery.pending() && delivery.take(out) && out.number == 18);
    publish(19, 0.266), publish(20, 0.283);
    CHECK(delivery.pending());
    delivery.smooth(false);
    CHECK(!delivery.ordered());
    CHECK(delivery.take(out) && out.number == 20);
    CHECK(!delivery.take(out));
}

// The whole of it: a worker that takes the newest of the game's frames and
// `work` seconds over each (and a good deal more over some), the frames waiting
// their turn, and a card that draws `hz` pictures a second. Each picture is as
// far on from the one before as the time between them, or nearly
struct Turns {
    double off = 0;       // how far from it (root mean square, in the game's frames)
    double held = 0;      // the part of the pictures that hardly moved
    double behind = 0;    // how far the pictures are behind the game
    int back = 0, missed = 0;   // pictures gone back; frames the worker never made
};
static Turns run_turns(double work, double spread, double hz) {
    const double frame = 1.0 / 57.524;
    uint32_t seed = 4321;
    auto random = [&] { return double((seed = seed * 1664525u + 1013904223u) >> 8) / double(1u << 24); };
    Model3FrameDelivery delivery;
    delivery.smooth(true);
    SmoothPace p;
    p.in_turn = true;
    nico::Frame made, hand;
    Turns out;
    double now = 0, busy = 0, last = 0;   // `busy`: when the worker ends the frame it is on
    uint64_t on_it = 0, done = 0;
    int pictures = 0;
    for (int i = 0; i < int(40 * hz); i++) {
        now += 1.0 / hz;
        for (;;) {   // (the worker, up to now)
            if (on_it) {
                if (busy > now) break;
                made.number = on_it, made.number_before = done, made.ready = busy;
                delivery.publish(made);
                done = on_it, on_it = 0;
            }
            uint64_t newest = uint64_t(busy / frame);
            if (newest <= done) newest = done + 1;
            const double start = std::max(busy, double(newest) * frame);
            if (start > now) break;
            out.missed += done && newest > done + 1;
            on_it = newest, busy = start + work + spread * (random() - 0.5) + (random() > 0.97 ? 1.5 * spread : 0);
        }
        p.step(1.0 / hz, frame);
        if (p.due()) {
            bool got = delivery.take(hand);
            while (got && p.passed(hand.number) && delivery.take(hand)) {}
            if (got) p.took(hand.number, hand.number_before, now - hand.ready);
            else p.missed();
        }
        const double shown = double(p.from) + p.between() * double(p.to - p.from), step = 57.524 / hz;
        if (i > int(4 * hz)) {
            const double d = shown - last;
            out.off += (d - step) * (d - step), out.held += d < 0.25 * step, out.back += d < -1e-6;
            out.behind += now / frame - shown, pictures++;
        }
        last = shown;
    }
    out.off = std::sqrt(out.off / pictures), out.held /= pictures, out.behind /= pictures;
    return out;
}

static void test_turns() {
    // L.A. Machineguns 2027-01-02: its heaviest scenes take the worker about
    // as long as a frame of the game lasts, and some far longer. Taken as they
    // came, one picture in fifty was held and others jumped two frames. Also on
    // a card that draws fewer pictures than the game makes frames
    for (double hz : {120.0, 60.0, 40.0, 30.0})
        for (double work : {0.008, 0.0125, 0.0155, 0.018, 0.021})
            for (double spread : {0.001, 0.008}) {
                const Turns t = run_turns(work, spread, hz);
                const bool good = t.off < 0.12 && t.held < 0.01 && !t.back && t.behind < 4.5;
                CHECK(good);
                CHECK(work < 0.0175 || t.missed > 10);   // (what there is to be smooth over)
                if (!good)
                    printf("  %.1f ms a frame (+-%.1f) at %.0f Hz: %.3f off, %.1f%% held, %d back, %.1f behind, %d missed\n", work * 1e3,
                           spread * 500, hz, t.off, 100 * t.held, t.back, t.behind, t.missed);
            }
    // With frames in time the picture is no farther behind than it has to be:
    // the work and about a frame and a third (as with the newest taken)
    const Turns easy = run_turns(0.008, 0.001, 120);
    CHECK(easy.behind < 2.0);
}

// Motion Smooth's clock follows the refreshes, not the moments the program
// wakes up at: on a fixed refresh, and where the pictures come at another rate
static void test_refresh_clock() {
    for (double hz : {59.94, 60., 75., 120., 144., 240.}) {
        viewer::RefreshClock c;
        const double tick = 1.0 / hz;
        CHECK(c.step(tick, hz) == tick);
        // Woken up early and late by a third of a refresh: even steps
        double expected = 0, actual = 0;
        for (int i = 0; i < 2000; ++i) {
            const double dt = tick * (i % 2 ? 1.35 : 0.65);
            const double d = c.step(dt, hz);
            CHECK(c.locked && std::abs(d - tick) < 0.06 * tick);
            expected += dt;
            actual += d;
            CHECK(std::abs(expected - actual) < tick);
        }
        // One picture late, the next ones early (the queue filled again): no
        // step of two refreshes, none that stands still, and the time is right after
        for (const double dt : {2.25, 0.4, 0.4, 0.95}) {
            const double d = c.step(dt * tick, hz);
            CHECK(d > 0.7 * tick && d < 1.3 * tick);
        }
        for (int i = 0; i < 40; ++i) c.step(tick, hz);
        CHECK(std::abs(c.error) < 0.01 * tick);
        // A long stop is given back at once, all but a refresh and a half
        CHECK(c.step(std::min(8 * tick, 0.099), hz) > std::min(8 * tick, 0.099) - 1.51 * tick);
        CHECK(c.step(0.1, hz) == 0.1 && !c.locked);
        CHECK(c.step(tick, 0) == tick && !c.locked);
        c.step(tick, hz);
        CHECK(c.step(tick * 1.1, hz * 0.8) == tick * 1.1);
        c.reset();
        CHECK(c.error == 0 && !c.locked);
    }
    // The screen a little slower or faster than Windows says, for ten
    // minutes: no jump, and the clock does not drift from the time
    for (const auto& [screen, said] : {std::pair{119.88, 120.}, {59.94, 60.}, {143.86, 144.}, {120.012, 120.}, {60., 59.}}) {
        viewer::RefreshClock c;
        c.step(1 / screen, said);
        double shown = 0, elapsed = 0;
        for (int i = 0; i < int(screen * 600); ++i) {
            const double dt = (1.0 + (i % 2 ? 0.2 : -0.2)) / screen;
            const double d = c.step(dt, said);
            elapsed += dt, shown += d;
            CHECK(c.locked && std::abs(d * screen - 1.0) < 0.1);
            CHECK(std::abs(elapsed - shown) < 0.5 / screen);
        }
    }
    // Slower than the screen, then back at its rate, with a picture late now and then
    viewer::RefreshClock c;
    double shown = 0, elapsed = 0;
    for (int i = 0; i < 10000; ++i) {
        const double dt = i % 50 == 0 ? 0.023 : i < 5000 ? 0.012 : 0.008;
        double d = c.step(dt, 120);
        elapsed += dt;
        shown += d;
        CHECK(d >= 0 && std::abs(elapsed - shown) < 0.025);
        if (i == 4999) CHECK(!c.locked);
    }
    for (int i = 0; i < 1000; ++i) c.step(1.0/120, 120);
    CHECK(c.locked);
}

// Sync to monitor: which screens a game of 57.524 frames a second may go by,
// and the rate there really is
static void test_monitor_sync() {
    const double game = 57.524;
    // (a screen of `hz` that Windows gives as `said`, woken up to early or late by `off` of a refresh)
    auto run = [&](nico::MonitorSync& m, double& now, double hz, double said, int pictures, double off = 0, int miss = 0) {
        double got = 0;
        for (int i = 1; i <= pictures; i++) {
            now += (miss && i % miss == 0 ? 2 : 1) / hz;
            got = m.step(now + (i % 2 ? off : -off) / hz, true, said, game);
        }
        return got;
    };
    for (auto [hz, said] : {std::pair{57.5, 57.0}, {57.5, 58.0}, {57.0, 57.0}, {58.0, 58.0}, {57.524, 57.524}}) {
        nico::MonitorSync m;
        double now = 100;
        CHECK(run(m, now, hz, said, 20) == 0);   // (not measured yet)
        CHECK(std::abs(run(m, now, hz, said, 200) - hz) < 0.01 && m.on);
        CHECK(std::abs(run(m, now, hz, said, 400, 0.3) - hz) < 0.5 && m.on);   // (uneven wake-ups)
        CHECK(run(m, now, hz, said, 400, 0, 50) > 0);    // a picture late now and then
        CHECK(run(m, now, hz, said, 400, 0, 2) == 0);    // a graphics card that does not keep up: its own clock
        CHECK(run(m, now, hz, said, 600) > 0);
        // A menu opened and closed: on again with the second picture. A stop is not measured
        CHECK(m.step(now += 1 / hz, false, said, game) == 0 && !m.on);
        now += 5;
        CHECK(run(m, now, hz, said, 1) > 0);
        now += 3;
        CHECK(std::abs(run(m, now, hz, said, 1) - hz) < 0.5);
        // Another screen: measured anew, and its own clock on one of another rate
        CHECK(run(m, now, 60, 60, 300) == 0);
    }
    for (double hz : {50., 56., 59.94, 60., 115.05, 120., 144.}) {
        nico::MonitorSync m;
        double now = 1;
        CHECK(run(m, now, hz, hz, 500) == 0);
    }
    // Vsync turned off in the driver: thousands of pictures a second, and the game not with them
    nico::MonitorSync m;
    double now = 1;
    CHECK(run(m, now, 57.5, 58, 200) > 0);
    int given = 0;
    for (int i = 0; i < 1000; i++) given += m.step(now += 0.0005, true, 58, game) > 0;
    CHECK(given < 30 && !m.on);
    CHECK(m.step(now += 0.01, true, 0, game) == 0);   // (no rate known)

    CHECK(nico::MonitorSync::turn(1) == 0 && nico::MonitorSync::turn(2) == 0 && nico::MonitorSync::turn(3) == 1 && nico::MonitorSync::turn(6) == 4);
}

int main() {
    test_monitor_sync();
    test_refresh_clock();
    test_tiles();
    test_delivery();
    test_turns();
    test_basics();
    test_steady();
    test_late();
    test_hitch();
    test_jitter();
    test_check();
    if (g_failed) {
        printf("pace: %d failed\n", g_failed);
        return 1;
    }
    printf("pace: steady at 60 to 240 Hz, a frame late now and then, a long picture caught up, frames ready unevenly kept in step, the clock's rules and F9's check all as expected\n");
    return 0;
}
