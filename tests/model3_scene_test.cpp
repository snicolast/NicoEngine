// The Model 3 scene kit (model3/scene, docs/MODEL3_SCENE.md) on its own: a
// frame with no scene graph builds into an empty scene, again and again (the
// builder keeps tables from frame to frame), and the 2D layers of an empty
// memory compose into pictures with nothing drawn on them.
#include <cstdio>
#include <memory>
#include <vector>

#include "r3d_scene.h"
#include "tilegen.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

int main() {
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

    if (g_failures) return 1;
    printf("model3 scene kit: ok\n");
    return 0;
}
