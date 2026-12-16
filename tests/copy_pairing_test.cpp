// Repeated models, including interleaved visible and hidden corners.
#include "copy_pairing.h"
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct Instance {
    uint32_t key, path;
    float origin[3];
    bool operator==(const Instance&) const = default;
};
using Views = std::vector<std::vector<Instance>>;
using Keys = std::vector<uint64_t>;
using Pairing = model3_motion::CopyPairing<Instance>;
static uint32_t mix(uint32_t path, uint32_t n) { return path + n; }
static uint64_t corner(uint32_t id, uint32_t low) { return uint64_t(id) << 32 | low; }

static int swaps(bool fast) {
    Pairing pairing(fast);
    Views v{{{0, 7, {1}}, {~0u, 7, {9}}}, {{3, 8, {5}}}};
    Keys keys, backs;
    pairing.pair(v, keys, backs, mix);
    v = {{{0, 7, {9}}, {~0u, 7, {1}}}, {{3, 8, {5}}}};
    keys = {corner(0, 0), corner(0, ~0u), corner(~0u, 8), corner(3, 9), corner(0, 12)};
    backs = {corner(~0u, 3), corner(0, 4), corner(0, 5)};
    pairing.pair(v, keys, backs, mix);
    CHECK(v[0][0].key == ~0u && v[0][1].key == 0 && v[1][0].key == 3);
    CHECK(keys == Keys({corner(~0u, 0), corner(~0u, ~0u), 8, corner(3, 9), corner(~0u, 12)}));
    CHECK(backs == Keys({3, corner(~0u, 4), corner(~0u, 5)}));

    // After a cut, a lone copy keeps its own key. New copies skip the
    // occupied keys when the group grows and the old one is drawn last.
    v.clear();
    pairing.pair(v, keys, backs, mix);
    v = {{{7, 7, {9}}}};
    pairing.pair(v, keys, backs, mix);
    CHECK(v[0][0].key == 7);
    v = {{{11, 7, {1}}, {12, 7, {2}}, {13, 7, {9}}}};
    keys = {corner(11, 1), corner(12, 2), corner(13, 3)};
    backs.clear();
    pairing.pair(v, keys, backs, mix);
    CHECK(keys == Keys({corner(8, 1), corner(9, 2), corner(7, 3)}));
    // The closer copy at 9 loses to the list-order partner at 2 because
    // the latter's distance is halved (4 / 2 versus 3).
    v = {{{9, 7, {6}}}};
    keys.clear();
    backs = {corner(9, 0)};
    pairing.pair(v, keys, backs, mix);
    CHECK(v[0][0].key == 9 && backs[0] == corner(9, 0));
    return 0;
}

static int limits(bool fast) {
    Pairing pairing(fast);
    Views v(1);
    Keys keys, backs;
    auto frame = [&](uint32_t n, uint32_t offset) {
        v[0].clear();
        keys.clear();
        for (uint32_t i = 0; i < n; ++i) {
            v[0].push_back({offset + i, 42, {float(i)}});
            keys.push_back(corner(offset + i, i));
        }
        pairing.pair(v, keys, backs, mix);
    };
    frame(64, 0);
    frame(64, 100);
    CHECK(keys.front() == 0 && keys.back() == corner(63, 63));
    frame(65, 200);
    CHECK(keys.front() == corner(200, 0) && keys.back() == corner(264, 64));
    frame(64, 300);
    CHECK(keys.front() == corner(300, 0) && keys.back() == corner(363, 63));
    return 0;
}

static int compare() {
    Pairing reference(false), fast(true);
    // Tied distances, repeated keys and changing group sizes over multiple
    // viewports. Pass the same unmodified input to both histories.
    uint32_t seed = 42;
    auto next = [&] { return seed = seed * 1664525u + 1013904223u; };
    for (unsigned f = 0; f < 240; ++f) {
        Views a(3);
        Keys visible, hidden;
        for (uint32_t p = 0; p < (f == 2 ? 4100u : 11u); ++p) {
            uint32_t n = f == 2 ? 1u : next() % 18;
            for (uint32_t i = 0; i < n; ++i) {
                uint32_t k = p * 128 + next() % 24;
                a[p % 3].push_back({k, p * 128, {float(next() % 5), float(next() % 4), 0}});
                uint32_t count = next() % 23;
                for (uint32_t c = 0; c < count; ++c)
                    (i % 3 ? visible : hidden).push_back(corner(k, next()));
            }
        }
        auto b = a;
        auto v = visible, h = hidden;
        reference.pair(a, visible, hidden, mix);
        fast.pair(b, v, h, mix);
        CHECK(a == b && visible == v && hidden == h);
    }
    return 0;
}

// A custom builder owns the previous fields and may complete the map
// before applying it to its single stream of visible and hidden corners.
static int custom_history(bool fast) {
    struct Previous {
        uint32_t key, path, model;
        float origin[3];
    };
    model3_motion::CopyMatcher<Instance, Previous> matcher(fast);
    std::vector<Previous> old{{0, 7, 100, {1}}, {~0u, 7, 100, {9}}, {4, 8, 200, {3}}};
    Views v{{{0, 7, {9}}, {~0u, 7, {1}}}, {{6, 9, {3}}}};
    model3_motion::CopyRemap remap{{13, 14}};
    matcher.match_paths(v, old, remap, mix);
    CHECK(remap.size() == 2 && remap.at(0) == ~0u && remap.at(~0u) == 0);
    CHECK(v[0][0].key == ~0u && v[0][1].key == 0 && v[1][0].key == 6);
    remap[v[1][0].key] = old[2].key;
    Keys ids{corner(0, 1), corner(0, 2), corner(~0u, 3), corner(6, 4), corner(0, 5)};
    model3_motion::remap_copy_runs(ids, remap);
    CHECK(ids == Keys({corner(~0u, 1), corner(~0u, 2), 3, corner(4, 4), corner(~0u, 5)}));
    old.clear();
    matcher.match_paths(v, old, remap, mix);
    CHECK(remap.empty());
    return 0;
}

static bool mode(const char* s, bool plain, bool opted_in) {
#ifdef _WIN32
    if (_putenv_s("NICO_R3D_PAIR_COPIES", s)) return false;
#else
    if (*s ? setenv("NICO_R3D_PAIR_COPIES", s, 1) : unsetenv("NICO_R3D_PAIR_COPIES")) return false;
#endif
    Pairing a, b;
    b.prefer_fast();
    b.prefer_fast();
    return a.fast() == plain && b.fast() == opted_in;
}

int main() {
    CHECK(mode("", false, true));
    Pairing game, forced_reference(false);
    CHECK(mode("0", false, false));
    game.prefer_fast();
    forced_reference.prefer_fast();
    CHECK(game.fast() && !forced_reference.fast());
    CHECK(mode("1", true, true));
    Pairing existing;
    CHECK(mode("invalid", false, false) && existing.fast());
    if (custom_history(false) || custom_history(true)) return 1;
    return swaps(false) || swaps(true) || limits(false) || limits(true) || compare();
}
