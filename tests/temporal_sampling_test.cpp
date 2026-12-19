#include "temporal_sampling.h"

#include <cmath>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main() {
    nico::TemporalSampling view;
    CHECK(view.upscale() == 1.0f && view.phases() == 8);
    CHECK(view.rotation() == 0.0f);

    // Motion history advances without DLSS too. The sample sequence does not.
    const auto first = view.advance(1, 0.25f, false);
    CHECK(first.before == 0.0f && first.jitter_x == 0.0f && first.jitter_y == 0.0f && first.alpha_seed == 0.0f);
    CHECK(view.rotation() == 0.0f);
    const auto a = view.advance(1, 0.75f, true);
    CHECK(a.before == 0.25f && a.jitter_x == 0.0f);
    CHECK(std::abs(a.jitter_y + 1.0f / 6.0f) < 1e-6f);
    CHECK(view.rotation() == 0.618034f);
    CHECK(a.alpha_seed == 0.01f + 0.98f * view.rotation());
    const auto b = view.advance(2, 0.5f, true);
    CHECK(b.before == -0.25f && b.jitter_x == -0.25f);
    CHECK(std::abs(b.jitter_y - 1.0f / 6.0f) < 1e-6f);
    const auto turn = view.rotation();
    CHECK(view.advance(2, 0.875f, false).before == 0.5f && view.rotation() == turn);

    // An AA change restarts jitter, independently of scene interpolation.
    view.set_upscale(1.5f);
    view.reset_jitter();
    CHECK(view.rotation() == 0.0f);
    const auto c = view.advance(5, 1.0f, true);
    CHECK(c.before == -0.125f && c.jitter_x == a.jitter_x && c.jitter_y == a.jitter_y);
    CHECK(view.input_size(1365) == 910 && view.input_size(768) == 512);

    const float ratios[] = {1.0f, 1.5f, 1.0f / 0.58f, 2.0f, 3.0f};
    const unsigned phases[] = {8, 18, 24, 32, 72};
    for (unsigned mode = 0; mode < 5; ++mode) {
        nico::TemporalSampling other;
        other.set_upscale(ratios[mode]);
        CHECK(other.phases() == phases[mode] && other.input_size(1) == 1);
        const auto start = other.advance(0, 1.0f, true);
        CHECK(start.before == 1.0f);
        for (unsigned i = 1; i < phases[mode]; ++i) {
            const auto step = other.advance(i, 1.0f, true);
            CHECK(step.jitter_x != start.jitter_x || step.jitter_y != start.jitter_y);
            CHECK(step.alpha_seed >= 0.01f && step.alpha_seed <= 0.99f);
        }
        const auto wrap = other.advance(90, 1.0f, true);
        CHECK(wrap.jitter_x == start.jitter_x && wrap.jitter_y == start.jitter_y);
        CHECK(wrap.alpha_seed != start.alpha_seed);
    }
    CHECK(view.rotation() == 0.618034f);
    return 0;
}
