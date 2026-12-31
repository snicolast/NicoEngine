// The Model 3 scene kit (model3/scene, docs/MODEL3_SCENE.md) on its own:
// moving walls, a floor changing detail and empty frames. A frame with
// no scene graph builds into an empty scene, again and again (the
// builder keeps tables from frame to frame), and the 2D layers of an empty
// memory compose into pictures with nothing drawn on them.
#include <cstdio>
#include <memory>
#include <vector>

#include "r3d_scene.h"
#include "tilegen.h"
#include "real3d_memory.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static void repeat_model(Memory& memory, uint32_t (&words)[42]) {
    for (unsigned i = 0; i < 20; ++i) {
        if (i != 19) words[24] &= ~4u;
        else words[24] |= 4;
        for (unsigned j = 0; j < 42; ++j) memory.poly(MODEL + 42 * i + j, words[j]);
    }
}

static int check_wall() {
    auto memory = test_frame();
    // Eight aligned models of 40 polygons to establish a tracked world.
    // The first quad extends eight units in depth along the camera path.
    memory.poly(MODEL + 11, coord(8));
    memory.poly(MODEL + 15, coord(8));
    uint32_t words[42];
    memcpy(words, memory.pages.at(0x9800)->data() + 4 * MODEL, sizeof(words));
    repeat_model(memory, words);
    R3DSceneBuilder builder;
    builder.set_keep_backs(true);
    R3DScene scene;
    auto build = [&](unsigned frame, float depth) {
        for (unsigned i = 0; i < 8; ++i) {
            const uint32_t node = 0x2000 + i * 0x20;
            memory.cull(node, 0x11);
            memory.cull(node + 3, 0x7fu << 12);
            memory.cullf(node + 4, depth);
            memory.cullf(node + 5, 4.0f * i);
            memory.cull(node + 7, 0x01000000 | MODEL);
            memory.cull(node + 8, i == 7 ? 0 : node + 0x20);
        }
        memory.cull(VIEWPORT + 2, 0x2000);
        builder.build(*memory.state(frame), scene);
    };
    build(12008, 26);
    build(12010, 20);
    CHECK(scene.vertices.size() == 960 && scene.backs.size() == 480);
    CHECK(!scene.viewports.empty() && scene.viewports[0].world && (scene.backs.back().flags & R3D_WORLD));
    const auto &near_edge = scene.vertices[0], &far_edge = scene.vertices[1];
    CHECK(near_edge.pos[2] == -20 && far_edge.pos[2] == -28);
    CHECK(near_edge.prev[2] == -26 && far_edge.prev[2] == -34);
    // One tick, a longer gap and a large cut keep the normal jump guard.
    build(12011, 14);
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == -14);
    build(12014, 9);
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == -9);
    build(12016, 2);
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == -2);
    return 0;
}

static int check_floor(bool keep_backs) {
    // Eight background models for camera tracking and a ninth panel that
    // changes mesh as it crosses 200 units. Its two meshes have different
    // corners. The front edge of the detailed one comes very close.
    auto memory = test_frame();
    uint32_t words[42];
    memcpy(words, memory.pages.at(0x9800)->data() + 4 * MODEL, sizeof(words));
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    constexpr uint32_t fine = 0x100000, coarse = fine + 64;
    memcpy(rom.data() + 64 * 4, words, sizeof(words));
    words[7] = words[19] = coord(-40);
    words[11] = words[15] = coord(40);
    memcpy(rom.data(), words, sizeof(words));
    repeat_model(memory, words);
    constexpr uint32_t table = 0x600;
    memory.cull(table, 0x01000000 | fine);
    for (int i = 1; i < 4; ++i) memory.cull(table + i, 0x01000000 | coarse);
    memory.cullf(LODS, 1.0f / 200);
    memory.cullf(LODS + 1, 1e6f);
    memory.cullf(LODS + 3, 1e6f);
    R3DSceneBuilder builder;
    if (keep_backs) builder.set_keep_backs(true);
    builder.set_vrom(rom.data(), rom.size());
    R3DScene scene;
    auto build = [&](unsigned frame, float depth, float offset = 0) {
        for (unsigned i = 0; i <= 8; ++i) {
            const uint32_t node = 0x2000 + i * 0x20;
            memory.cull(node, i == 8 ? 0x19 : 0x11);
            memory.cull(node + 3, i == 8 ? 0 : 0x7fu << 12);
            memory.cullf(node + 4, depth + (i == 8 ? offset : 0));
            memory.cullf(node + 5, 4.0f * i);
            memory.cull(node + 7, 0x01000000 | (i == 8 ? table : MODEL));
            memory.cull(node + 8, i == 8 ? 0 : node + 0x20);
        }
        memory.cull(VIEWPORT + 2, 0x2000);
        builder.build(*memory.state(frame), scene);
    };
    build(1, 208);
    CHECK(scene.vertices.size() == 966 && scene.vertices[0].pos[2] == -208);
    CHECK(scene.backs.empty() == !keep_backs);
    build(2, 192);
    CHECK(scene.vertices.size() >= 2 && scene.vertices[0].pos[2] == -152 && scene.vertices[0].prev[2] == -168);
    CHECK(scene.vertices[1].pos[2] == -232 && scene.vertices[1].prev[2] == -248);
    for (int i = 3; i <= 10; ++i) build(i, float(224 - 16 * i));
    // At depth 64 the near corner used to freeze, stretching the floor.
    CHECK(scene.vertices.size() >= 2 && scene.vertices[0].pos[2] == -24 && scene.vertices[0].prev[2] == -40);
    CHECK(scene.vertices[1].pos[2] == -104 && scene.vertices[1].prev[2] == -120);
    build(11, 48, 80);   // the game recycled this node
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == scene.vertices[0].pos[2]);
    build(12, 240);      // camera cut
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == scene.vertices[0].pos[2]);
    build(15, 192);      // stale history across a longer gap
    CHECK(!scene.vertices.empty() && scene.vertices[0].prev[2] == scene.vertices[0].pos[2]);
    return 0;
}

// The two planes of the picture over the 3D: a tile of the upper pair of
// layers over the first of two tiles of the lower one
static int check_planes() {
    std::vector<uint8_t> vram(TILEGEN_SIZE, 0);
    auto put = [&](uint32_t at, uint32_t v) { memcpy(&vram[at], &v, 4); };
    put(0x180020, 0x5500);   // layers A and B over the 3D, 4 bits a pixel
    put(0x180060, 0x80000000u), put(0x180068, 0x80000000u);
    for (uint32_t y = 0; y < 384; y++) put(0xF7000 + 4 * y, 0xFFFFFFFFu);
    for (uint32_t row = 0; row < 8; row++) put(2 * 32 + 4 * row, 0x11111111u), put(34 * 32 + 4 * row, 0x11111111u);
    put(0xF8000, 0x00010000u);            // A: the first tile, colour 1
    put(0xF8000 + 0x4000, 0x00110011u);   // B: the first two, colour 17
    put(0x100000, 0x8000), put(0x100000 + 4, 0x1F), put(0x100000 + 17 * 4, 0x7C00);
    const size_t n = size_t(SCREEN_W) * SCREEN_H;
    std::vector<uint32_t> back(size_t(BACK_W) * SCREEN_H), front(n), top(n, 0xDEADBEEF), under(n, 0xDEADBEEF);
    TileGen::Output out;
    out.back = back.data(), out.front = front.data(), out.front_top = top.data(), out.front_under = under.data();
    TileGen::compose(vram.data(), out);
    CHECK(top[3] == 0xFFFF0000u && top[11] == 0 && under[3] == 0xFF0000FFu && under[11] == 0xFF0000FFu && under[19] == 0);
    bool same = true;
    for (size_t i = 0; i < n; i++) same &= front[i] == (top[i] ? top[i] : under[i]);
    CHECK(same);
    return 0;
}

int main() {
    if (check_planes()) return 1;
    if (check_wall() || check_floor(false) || check_floor(true)) return 1;
    std::vector<uint8_t> vrom(0x10000, 0);
    R3DSceneBuilder builder;
    builder.set_vrom(vrom.data(), vrom.size());
    builder.set_keep_backs(true);
    for (uint64_t f = 1; f <= 3; f++) {
        R3DFrameState state;
        state.frame = f;
        R3DScene scene;
        builder.build(state, scene);
        CHECK(scene.vertices.empty());
        CHECK(scene.backs.empty());
        CHECK(scene.polygons == 0);
        CHECK(builder.instances().size() == scene.viewports.size());
    }

    std::vector<uint8_t> vram(TILEGEN_SIZE, 0);
    std::vector<uint32_t> back(size_t(BACK_W) * SCREEN_H, 0xDEADBEEF), front(size_t(SCREEN_W) * SCREEN_H, 0xDEADBEEF);
    TileGen::Output out;
    out.back = back.data();
    out.front = front.data();
    TileGen::compose(vram.data(), out);
    bool front_empty = true;
    for (uint32_t p : front) front_empty &= (p >> 24) == 0;
    CHECK(front_empty);   // (nothing above the 3D)
    bool back_written = true;
    for (uint32_t p : back) back_written &= p != 0xDEADBEEF;
    CHECK(back_written);

    printf("model3 scene kit: ok\n");
    return 0;
}
