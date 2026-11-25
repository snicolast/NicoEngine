#include "game_space.h"

#include <cstring>
#include <unordered_set>

#include "culling_ram.h"
#include "game_scene.h"

namespace {

// 3 x 4, column by column: the x, y, z axes, then the origin
struct Space {
    float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
};

Space mul(const Space& a, const Space& b) {
    Space r;
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 3; i++) r.m[c * 3 + i] = a.m[i] * b.m[c * 3] + a.m[3 + i] * b.m[c * 3 + 1] + a.m[6 + i] * b.m[c * 3 + 2] + (c == 3 ? a.m[9 + i] : 0.0f);
    return r;
}

// Matrix `index` of the viewport's (12 numbers: the translation, then rows 0 to 2: spec 4.1)
Space matrix(const R3DFrameState& state, uint32_t base, uint32_t index) {
    float w[12];
    for (uint32_t i = 0; i < 12; i++) w[i] = culling_ram::read_float(state, base + index * 12 + i);
    Space s;
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) s.m[col * 3 + row] = w[3 + row * 3 + col];
    s.m[9] = w[0], s.m[10] = w[1], s.m[11] = w[2];
    return s;
}

}  // namespace

bool camera_root(const R3DFrameState& state, uint32_t viewport, float origin[3], float axes[9]) {
    const uint32_t child = culling_ram::read(state, viewport + 2);
    const uint32_t root = child & 0xFFFFFF;
    if (!root || ((child >> 24) & 5) != 0 || !culling_ram::valid(root)) return false;   // (a node, not a model or a list)
    uint32_t w[10];
    for (uint32_t i = 0; i < 10; i++) w[i] = culling_ram::read(state, root + i);
    if ((w[0] & 3) == 0 || (w[0] & 0x10) || !(w[3] & 0xFFF)) return false;   // (no matrix of its own)
    const uint32_t base = culling_ram::read(state, viewport + 0x16) & 0xFFFFFF;
    // The Real3D's x ahead, y right, z down as the builder's x right, y up, z behind
    Space turn;
    const float c[12] = {0, 0, -1, 1, 0, 0, 0, -1, 0, 0, 0, 0};
    memcpy(turn.m, c, sizeof(c));
    const Space s = mul(mul(turn, matrix(state, base, 0)), matrix(state, base, w[3] & 0xFFF));
    memcpy(axes, s.m, 9 * sizeof(float));
    memcpy(origin, s.m + 9, 3 * sizeof(float));
    return true;
}

std::vector<uint32_t> below_camera_root(const R3DFrameState& state, uint32_t viewport) {
    float origin[3], axes[9];
    if (!camera_root(state, viewport, origin, axes)) return {};
    const uint32_t root = culling_ram::read(state, viewport + 2) & 0xFFFFFF;
    const uint32_t child = culling_ram::read(state, root + 7) & 0x07FFFFFF;
    if (culling_ram::read(state, root) & 0x08) return {};   // (a table of levels of detail: not a world's)
    std::vector<uint32_t> first, out;
    const uint32_t a = child & 0xFFFFFF;
    switch ((child >> 24) & 5) {
    case 0: first.push_back(a); break;
    case 4:
        for (uint32_t i = 0; i < 0x10000 && culling_ram::valid(a + i); i++) {
            const uint32_t e = culling_ram::read(state, a + i);
            if (!(e & 0x01000000) && (e & 0xFFFFFF)) first.push_back(e & 0xFFFFFF);
            if (e & 0x02000000) break;
        }
        break;
    default: break;
    }
    std::unordered_set<uint32_t> seen;
    for (uint32_t n : first)
        while (n && culling_ram::valid(n) && seen.insert(n).second && out.size() < 0x10000) {
            const uint32_t w0 = culling_ram::read(state, n);
            if ((w0 & 3) == 0) break;   // (a viewport reached as a node)
            out.push_back(n);
            const uint32_t sib = culling_ram::read(state, n + 8) & 0x1FFFFFF;
            n = (sib & 0x1000000) || ((w0 & 7) == 6 && !(w0 & 0x10000000)) ? 0 : sib;
        }
    return out;
}

void frame_game_space(const R3DFrameState& state, const R3DScene& scene, nico::Frame& out) {
    if (!game::CAMERA_ROOT) return;
    for (nico::View& v : out.views) {
        if (!v.follows() || v.role == nico::View::Role::Backdrop || v.source >= scene.viewports.size()) continue;
        v.game_space = camera_root(state, scene.viewports[v.source].node, v.game_origin, v.game_axes);
    }
}
