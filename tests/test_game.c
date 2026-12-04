/* A game's module made up for the engine's tests (tests/game_module_test.cpp):
 * a library in plain C that exports nico_game_entry, as a game's own
 * nico_<id>.dll does, and gives the tables of game API version 6. Its one
 * frame is made by hand: a view, a triangle, its material and its model,
 * and a picture of its pack. It starts and stops when told, and counts what
 * it was told (test_game_counts), so the test sees the engine's side of it.
 *
 * Built again with TEST_API_VERSION (a module of another version, which the
 * engine refuses) and with TEST_NO_ENTRY (a library that is no game's). */
#define NICO_GAME_MODULE
#include "nico_game_api.h"

#include <string.h>

#ifndef TEST_API_VERSION
#define TEST_API_VERSION NICO_GAME_API_VERSION
#endif

#if defined(_WIN32)
#define TEST_EXPORT __declspec(dllexport)
#else
#define TEST_EXPORT __attribute__((visibility("default")))
#endif

#ifndef TEST_NO_ENTRY

/* What the engine did with it: sources made and closed, live frames made and
 * closed, starts, stops, frames given */
static int g_counts[8];
enum { SOURCES, SOURCES_CLOSED, LIVES, LIVES_CLOSED, STARTS, STOPS, FRAMES, OPENED };

TEST_EXPORT const int* test_game_counts(void) { return g_counts; }

static const NicoGameInfo INFO = {TEST_API_VERSION, "Test Game", "test", "TestGame", "TestGame.exe", "none"};

static NicoVertex g_vertices[3];
static NicoMaterial g_material;
static NicoView g_view;
static NicoModel g_model;
static uint8_t g_rgba[2 * 2 * 4];
static NicoImage g_image;
static int g_image_given;

/* The one frame there is, made by hand */
static void make_frame(uint64_t number, NicoFrameView* out) {
    int i;
    memset(g_vertices, 0, sizeof g_vertices);
    for (i = 0; i < 3; i++) {
        g_vertices[i].pos[0] = (float)(i == 1);
        g_vertices[i].pos[1] = (float)(i == 2);
        g_vertices[i].pos[2] = -5.0f;
        g_vertices[i].material = 0;
        g_vertices[i].shade = 1.0f;
        g_vertices[i].source = NICO_NO_INDEX;
    }
    memset(&g_material, 0, sizeof g_material);
    g_material.flags = NICO_MAT_TEXTURED;
    g_material.texture = 0x1234;
    g_material.replacement = 7;
    memset(&g_view, 0, sizeof g_view);
    g_view.role = NICO_VIEW_WORLD;
    g_view.w = 496;
    g_view.h = 384;
    g_view.opaque.first = 0;
    g_view.opaque.count = 3;
    g_view.source = NICO_NO_INDEX;
    memset(&g_model, 0, sizeof g_model);
    g_model.id = 0xABCDEF;
    g_model.polygons = 1;
    g_model.axes[0] = g_model.axes[4] = g_model.axes[8] = 1.0f;
    g_model.opaque.count = 3;

    memset(out, 0, sizeof *out);
    out->number = number;
    out->screen_w = 496;
    out->screen_h = 384;
    out->polygons = 1;
    out->vertex_count = 3;
    out->vertices = g_vertices;
    out->material_count = 1;
    out->materials = &g_material;
    out->view_count = 1;
    out->views = &g_view;
    out->model_count = 1;
    out->models = &g_model;
    g_image_given = 0;
}

static size_t give_image(const NicoImage** out) {
    if (g_image_given) {
        if (out) *out = NULL;
        return 0;
    }
    memset(g_rgba, 0xFF, sizeof g_rgba);
    g_image.slot = 7;
    g_image.w = 2;
    g_image.h = 2;
    g_image.rgba = g_rgba;
    g_image.use = NICO_IMAGE_TEXTURE;
    g_image_given = 1;
    if (out) *out = &g_image;
    return 1;
}

/* ---- Its snapshots ---- */

static NicoSource g_source;
static int g_source_open;

static void source_close(void* self) {
    (void)self;
    g_counts[SOURCES_CLOSED]++;
}
static int source_load_data(void* self, const char* dir, char* note, size_t size) {
    (void)self, (void)dir;
    if (note && size) note[0] = 0;
    return 1;
}
static int source_open(void* self, const char* path, char* error, size_t size) {
    (void)self;
    if (!path || !strstr(path, "snap")) {
        static const char why[] = "not a snapshot of the test game";
        if (error && size) {
            const size_t n = sizeof why - 1 < size - 1 ? sizeof why - 1 : size - 1;
            memcpy(error, why, n);
            error[n] = 0;
        }
        return 0;
    }
    g_source_open = 1;
    g_counts[OPENED]++;
    return 1;
}
static void source_frame(void* self, int pack_textures, int pack_screen, NicoFrameView* out) {
    (void)self, (void)pack_textures, (void)pack_screen;
    if (!out) return;
    if (!g_source_open) {
        memset(out, 0, sizeof *out);
        return;
    }
    make_frame(1, out);
}
static size_t source_take_images(void* self, const NicoImage** out) {
    (void)self;
    return give_image(out);
}

static const NicoSource* new_source(void) {
    memset(&g_source, 0, sizeof g_source);
    g_source.self = &g_source;
    g_source.close = source_close;
    g_source.load_data = source_load_data;
    g_source.open = source_open;
    g_source.frame = source_frame;
    g_source.take_images = source_take_images;
    g_source_open = 0;
    g_counts[SOURCES]++;
    return &g_source;
}

/* ---- The game running ---- */

static NicoLiveFrames g_live;
static uint64_t g_live_number;

static void live_close(void* self) {
    (void)self;
    g_counts[LIVES_CLOSED]++;
}
static int live_frame(void* self, int pack_textures, int pack_screen, NicoFrameView* out) {
    (void)self, (void)pack_textures, (void)pack_screen;
    if (!out) return 0;
    make_frame(++g_live_number, out);
    g_counts[FRAMES]++;
    return 1;
}
static size_t live_take_images(void* self, const NicoImage** out) {
    (void)self;
    return give_image(out);
}
static const char* live_times(void* self) {
    (void)self;
    return "made by hand";
}

static const NicoLiveFrames* new_live_frames(void) {
    memset(&g_live, 0, sizeof g_live);
    g_live.self = &g_live;
    g_live.close = live_close;
    g_live.frame = live_frame;
    g_live.take_images = live_take_images;
    g_live.times = live_times;
    g_live_number = 100;
    g_counts[LIVES]++;
    return &g_live;
}

static int game_start(const NicoHost* host, char* error, size_t size) {
    (void)error, (void)size;
    if (!host || host->api_version < 6) return 0;
    g_counts[STARTS]++;
    return 1;
}
static void game_stop(void) { g_counts[STOPS]++; }

static NicoGame g_game;

TEST_EXPORT const NicoGame* nico_game_entry(void) {
    memset(&g_game, 0, sizeof g_game);
    g_game.info = &INFO;
    g_game.start = game_start;
    g_game.stop = game_stop;
    g_game.new_source = new_source;
    g_game.new_live_frames = new_live_frames;
    g_game.extras = 1;
    return &g_game;
}

#else

/* A library that is no game's: something else it exports */
TEST_EXPORT int test_not_a_game(void) { return 1; }

#endif
