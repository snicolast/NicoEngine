#include "dynamic_resolution.h"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

int main() {
    using Resolution = nico::DynamicResolution;
    using Extent = Resolution::Extent;
    const Extent hd{1920, 1080};
    Resolution r;
    // Without a budget only a forced capture can scale the input.
    r.observe(12.0);
    CHECK(r.extent(hd, hd, true).width == 1920);
    CHECK(r.extent(hd, hd, true, 0.6f).width == 1152);
    CHECK(r.extent(hd, hd, false, 0.6f).width == 1920);
    CHECK(r.extent(hd, hd, true, 1.2f).height == 1080);

    // The minimum rounds up independently on odd axes. An input already
    // at half the output or smaller cannot shrink any further.
    const Extent odd{1365, 769};
    auto d = r.extent({910, 513}, odd, true, 0.1f);
    CHECK(d.width == 683 && d.height == 385);
    d = r.extent({455, 256}, odd, true, 0.1f);
    CHECK(d.width == 455 && d.height == 256);
    CHECK(r.extent({1, 1}, {1, 1}, true, 0.1f).height == 1);

    r.set_budget(10.0f);
    r.extent(hd, hd, true);
    for (double t : {-1.0, 0.0, 201.0, 9.0}) r.observe(t);
    CHECK(r.share() == 1.0f);
    r.observe(200.0);
    CHECK(r.extent(hd, hd, true).width == 1766);
    for (int i = 0; i < 14; ++i) r.observe(8.0);
    CHECK(r.extent(hd, hd, true).width == 1766);
    r.observe(8.1);   // restarts the wait for 15 consecutive low samples
    for (int i = 0; i < 14; ++i) r.observe(8.0);
    CHECK(r.extent(hd, hd, true).width == 1766);
    r.observe(8.0);
    CHECK(r.extent(hd, hd, true).width == 1786);
    for (int i = 0; i < 12; ++i) r.observe(20.0);
    CHECK(r.extent(hd, hd, true).width == 1344);
    d = r.extent({910, 512}, {1365, 768}, true);
    CHECK(d.width == 683 && d.height == 384);
    for (int i = 0; i < 60; ++i) r.observe(2.0);
    CHECK(r.share() == 1.0f);

    // Separate views do not share scale or elapsed time. At 4K the
    // estimated fixed cost alone exceeds 85% of a 5 ms budget.
    Resolution other;
    other.set_budget(5.0f);
    other.extent({3840, 2160}, {3840, 2160}, true);
    other.observe(10.0);
    for (int i = 0; i < 30; ++i) other.observe(4.0);
    CHECK(other.extent({3840, 2160}, {3840, 2160}, true).width == 3533);
    CHECK(r.share() == 1.0f);
    other.set_budget(0.0f);
    CHECK(other.extent(hd, hd, true).width == 1920);
    return 0;
}
