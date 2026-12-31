// The Model 2 scene kit (model2/scene) without a game: display lists made at random, with every
// command a game's have, read by the kit and drawn by MAME's geometry engine and rasterizer
// (model2/reference). Each instance has to give the board's words bit for bit, and the whole list
// the board's polygons (scene_check.h). Then what a list says, one thing at a time, the 2D planes,
// and a picture with its three layers. A real game's lists are compared by board_check --scene.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "board_picture.h"
#include "../model2/world/pick.h"
#include "board_scene.h"
#include "bus.h"
#include "display_list.h"
#include "scene_check.h"
#include "sky_panorama.h"
#include "tile_planes.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

using model2::DrawList;
using Words = std::vector<uint32_t>;

uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }

struct Random {
    std::mt19937 g;
    explicit Random(uint32_t seed) : g(seed) {}
    uint32_t word() { return uint32_t(g()); }
    int upto(int n) { return int(g() % uint32_t(n)); }          // 0 to n - 1
    bool one_in(int n) { return upto(n) == 0; }
    float number(float lo, float hi) { return lo + (hi - lo) * float(g() % 100001) / 100000.0f; }
};

// What a model's strip is made of
void point(Words& w, float x, float y, float z) { w.insert(w.end(), {bits(x), bits(y), bits(z)}); }

void random_point(Words& w, Random& r) { point(w, r.number(-2, 2), r.number(-2, 2), r.number(-2, 2)); }

uint32_t random_attribute(Random& r) {
    const uint32_t kind = r.one_in(3) ? 2 : 1;                   // a triangle or a quad
    const uint32_t depth = r.one_in(12) ? 3 : uint32_t(r.upto(3));
    return kind | uint32_t(r.upto(4)) << 8 | depth << 10 | (r.word() & 0xFFFFF000u) | (r.word() & 0xFC);
}

// polygons: how many before the one that ends it; -1: a strip with no end but the count
Words random_model(Random& r, int polygons, bool ended) {
    Words w;
    random_point(w, r), random_point(w, r);
    for (int i = 0; i < polygons; i++) {
        const uint32_t a = random_attribute(r);
        w.push_back(a);
        random_point(w, r);                                      // its normal, any length
        random_point(w, r);
        random_point(w, r);                                      // (a triangle's three words nothing reads)
    }
    if (ended) w.insert(w.end(), {r.word() & ~3u, 0u, 0u, 0u});
    return w;
}

void matrix(Words& w, const float (&m)[12]) {
    w.push_back(0x0Bu << 23);
    for (float f : m) w.push_back(bits(f));
}

void random_matrix(Words& w, Random& r) {
    const float a = r.number(-3.2f, 3.2f), b = r.number(-3.2f, 3.2f), s = r.number(0.3f, 2);
    const float ca = std::cos(a) * s, sa = std::sin(a) * s, cb = std::cos(b), sb = std::sin(b);
    matrix(w, {ca, sa * sb, sa * cb, 0, cb * s, -sb * s, -sa, ca * sb, ca * cb,
               r.number(-6, 6), r.number(-6, 6), r.number(-2, 30)});
}

void window(Words& w, uint32_t command, const int (&v)[6][2]) {
    w.push_back(command << 23);
    for (const auto& p : v) w.push_back(uint32_t(p[0] & 0xFFF) << 16 | uint32_t(p[1] & 0xFFF));
}

struct Made {                                                    // a made-up polygon ROM and where its models are
    Words polygons = Words(0x40000, 0);
    std::vector<uint16_t> textures = std::vector<uint16_t>(0x20000);
    std::vector<uint32_t> models;
    explicit Made(Random& r) {
        for (uint16_t& t : textures) t = uint16_t(r.word());
        size_t at = 16;
        for (int i = 0; i < 60; i++) {
            const Words w = random_model(r, r.one_in(10) ? 0 : 1 + r.upto(40), true);
            models.push_back(uint32_t(at));
            std::copy(w.begin(), w.end(), polygons.begin() + std::ptrdiff_t(at));
            at += w.size() + size_t(r.upto(5));
        }
    }
};

uint32_t random_texture_address(Random& r) { return r.one_in(4) ? 0x800000u | (r.word() & 0xEFFF) : r.word() & 0x7FFFFF; }

// One command of a list, any of those a game sends
void random_command(Words& w, Random& r, const Made& made) {
    const uint32_t twin = r.one_in(3) ? 0x10 : 0;                // most commands have a second number that does the same
    const uint32_t eye = r.one_in(3) ? uint32_t(r.upto(4)) << 29 : 0;
    switch (r.upto(20)) {
    case 0: window(w, 0x03 | twin, {{r.upto(200) - 40, r.upto(200)}, {250 + r.upto(300), 250 + r.upto(300)},
                                    {248 + r.upto(9), 300}, {r.upto(500), r.upto(500)}, {100, -20}, {-30, 100}}); break;
    case 1: {                                                    // light settings, or some of them
        const int n = 1 + r.upto(32);
        w.insert(w.end(), {0x06u << 23, uint32_t(r.upto(32)) << 2, uint32_t(n)});
        for (int i = 0; i < n; i++) w.push_back(r.word()), w.push_back(bits(r.number(0, 4)));
        break;
    }
    case 2: w.push_back((0x07u | twin) << 23), w.push_back(r.word()); break;                            // mode
    case 3: w.push_back((0x08u | twin) << 23), w.push_back(r.one_in(2) ? 0 : r.word() & 0x0FFFFFFF); break;   // sort
    case 4: w.push_back((0x09u | twin) << 23), w.push_back(bits(r.number(100, 600))), w.push_back(bits(r.number(-600, 600))); break;
    case 5: w.push_back((0x0Au | twin) << 23); random_point(w, r); break;                               // light
    case 6: random_matrix(w, r); if (twin) w[w.size() - 13] |= twin << 23; break;
    case 7: w.push_back((0x0Cu | twin) << 23); point(w, r.number(-5, 5), r.number(-5, 5), r.number(1, 40)); break;
    case 8: w.push_back(0x16u << 23), w.push_back(bits(r.number(0, 3))); break;                         // detail
    case 9: {                                                    // the rasterizer's memory
        const int n = r.upto(60);
        w.insert(w.end(), {0x04u << 23, r.one_in(4) ? r.word() & 0x7FFF : 0x800000u | (r.word() & 0xFFFF), uint32_t(n)});
        for (int i = 0; i < n; i++) w.push_back(r.word());
        break;
    }
    case 10: {
        const int n = r.upto(20);
        w.insert(w.end(), {0x14u << 23, r.word() & 0x7FFF, uint32_t(n)});
        for (int i = 0; i < n; i++) w.push_back(r.word());
        break;
    }
    case 11: {                                                   // a model for the board's RAM, then the model
        const Words m = random_model(r, 1 + r.upto(8), true);
        const uint32_t at = (r.word() & 0x1FFF) | (r.one_in(2) ? 0x01000000u : 0);
        w.insert(w.end(), {(0x05u | twin) << 23, at, uint32_t(m.size())});
        w.insert(w.end(), m.begin(), m.end());
        w.insert(w.end(), {0x01u << 23 | eye, random_texture_address(r), random_texture_address(r), at, 0u});
        break;
    }
    case 12: {                                                   // polygons with no model
        w.insert(w.end(), {(0x02u | twin) << 23 | eye, random_texture_address(r), random_texture_address(r)});
        const auto placed = [&] { point(w, r.number(-900, 900), r.number(-900, 900), r.number(0.5f, 9)); };
        placed(), placed();
        for (int n = r.upto(6); n > 0; n--) {
            const uint32_t a = random_attribute(r);
            w.insert(w.end(), {a, r.word(), bits(r.number(0, 50))});
            placed();
            if (a & 1) placed();
        }
        w.push_back(r.word() & ~3u);
        break;
    }
    case 13: w.insert(w.end(), {0x10u << 23, r.word()}); break;  // a word nothing reads
    case 14: w.push_back(0); break;
    default: {                                                   // a model of the ROM
        const uint32_t links = r.one_in(3) ? 0 : r.one_in(3) ? uint32_t(1 + r.upto(12)) : 0xFFFF;
        w.insert(w.end(), {(0x01u | twin) << 23 | eye, random_texture_address(r), random_texture_address(r),
                           0x800000u | made.models[size_t(r.upto(int(made.models.size())))], links});
        break;
    }
    }
}

void test_random_lists() {
    Random r(20270101);
    const Made made(r);
    BoardVideo board(made.textures.data(), made.textures.size(), made.polygons.data(), made.polygons.size());
    model2::DisplayList kit(made.polygons.data(), made.polygons.size());
    SceneCheck check(made.textures, made.polygons);
    DrawList list;
    Words buffer(0x8000);
    for (int n = 0; n < 400; n++) {
        // a list in pieces about the buffer, each jumping to the next
        const uint32_t start = uint32_t(r.upto(4)) * 0x100;
        uint32_t at = start;
        for (uint32_t& w : buffer) w = r.word();
        for (int piece = 0; piece < 3; piece++) {
            Words w;
            const int commands = n == 0 ? 0 : 5 + r.upto(60);
            for (int i = 0; i < commands; i++) random_command(w, r, made);
            const uint32_t next = 0x2000u * uint32_t(piece + 1) + uint32_t(r.upto(0x100));
            w.push_back(piece < 2 ? 0x80000000u | next * 4 : (r.one_in(2) ? 0x0Fu : 0x1Fu) << 23);
            CHECK(at + w.size() < buffer.size());
            std::copy(w.begin(), w.end(), buffer.begin() + at);
            at = next;
        }
        const uint32_t clip = r.one_in(3) ? r.word() & 0xFF : 0xFF;
        board.m_bufferram = buffer.data();
        board.m_geo_read_start_address = start * 4;
        board.model2_3d_zclip_w(clip);
        check.watch(board);
        board.geo_parse();
        CHECK(kit.read(buffer.data(), buffer.size(), start * 4, list));
        list.z_clip = uint8_t(clip);
        CHECK(check.compare(board, list));
    }
    check.report();
    // the check has seen something of everything
    CHECK(check.objects > 5000 && check.polygons > 20000 && check.loose > 500 && check.models_in_ram > 200 &&
          check.textures_in_ram > 1000 && check.windows > 500 && check.objects_wrong == 0 && check.lists_wrong == 0);
    CHECK(kit.unknown == 0 && board.errors == 0);
}

// Lists and models with no sense at all, as the buffer RAM may hold while a game starts: they end where their
// memory does, for both, with the same objects
void test_noise() {
    Random r(29);
    std::vector<uint16_t> textures(0x1000);
    for (auto& t : textures) t = uint16_t(r.word());
    // numbers of any size, small whole ones, and commands
    const auto noise = [&] {
        const uint32_t w = r.word();
        return r.one_in(3) ? w & 0xFF : r.one_in(2) ? w & 0x0F80FFFFu : w & 0xBFFFFFFFu;
    };
    Words rom(0x400), buffer(0x8000);
    for (uint32_t& w : rom) w = noise();
    BoardVideo board(textures.data(), textures.size(), rom.data(), rom.size());
    model2::DisplayList kit(rom.data(), rom.size());
    uint64_t objects = 0, read = 0;
    board.on_object_ctx = &objects;
    board.on_object = [](const std::vector<uint32_t>&, void* ctx) { ++*static_cast<uint64_t*>(ctx); };
    DrawList list;
    model2::BoardWords words;
    for (int n = 0; n < 6000; n++) {
        if (n % 20 == 0) for (uint32_t& w : buffer) w = noise();
        if (r.one_in(2)) buffer[0x7F00 + r.upto(0x100)] = uint32_t(r.upto(32)) << 23;             // a command by the end
        const uint32_t start = r.one_in(2) ? r.word() & 0x1FFFC : (0x7FF0u + uint32_t(r.upto(16))) * 4;
        board.m_bufferram = buffer.data();
        board.m_geo_read_start_address = start;
        board.geo_parse();
        kit.read(buffer.data(), buffer.size(), start, list);
        for (const model2::Instance& i : list.instances) model2::board_words(i, list.setups[i.setup], words);
        read += list.instances.size();
        CHECK(read == objects);
    }
    CHECK(read > 1000);
}

// ---- What a list says, one thing at a time ----
void test_reading() {
    Words rom(0x100, 0);
    Words model;
    point(model, 1, 2, 3), point(model, 4, 5, 6);
    model.push_back(0x1u | 1u << 8 | 2u << 10);                  // a quad; the next takes P0(n-1) and P0(n); its farthest corner
    point(model, 0, 0, 1), point(model, 7, 8, 9), point(model, 10, 11, 12);
    model.push_back(0x2u | 3u << 8);                             // a triangle, with the depth of the one before
    point(model, 0, 1, 0), point(model, 13, 14, 15), point(model, 0, 0, 0);
    model.insert(model.end(), {0, 0, 0, 0});
    std::copy(model.begin(), model.end(), rom.begin() + 0x20);
    model2::DisplayList kit(rom.data(), rom.size());
    DrawList list;

    Words w;
    window(w, 0x03, {{8, 90}, {503, 473}, {256, 282}, {1, 2}, {-3, -4}, {5, 6}});
    matrix(w, {1, 0, 0, 0, 1, 0, 0, 0, 1, 100, 200, 300});
    w.insert(w.end(), {0x09u << 23, bits(500), bits(400), 0x0Au << 23, bits(0), bits(1), bits(0), 0x16u << 23, bits(0.5f), 0x07u << 23, 1});
    w.insert(w.end(), {0x06u << 23, 3u << 2, 1, 0x04030201, bits(2)});
    w.insert(w.end(), {0x01u << 23 | 2u << 29, 0x123, 0x456, 0x800020, 0});
    w.insert(w.end(), {0x0Cu << 23, bits(0), bits(0), bits(50), 0x08u << 23, 0x12345678});
    w.insert(w.end(), {0x04u << 23, 0x800010, 2, 0xABCD, 0x1234});
    w.insert(w.end(), {0x11u << 23, 0x800010, 0x456, 0x800020, 1});
    w.push_back(0x0Fu << 23);
    CHECK(kit.read(w.data(), w.size(), 0, list));
    CHECK(list.instances.size() == 2 && list.windows.size() == 2 && list.setups.size() == 1 && list.rams.size() == 2);
    if (list.instances.size() != 2 || list.windows.size() != 2 || list.rams.size() != 2) return;
    const model2::Instance &a = list.instances[0], &b = list.instances[1];
    CHECK(a.mesh == b.mesh && a.in_rom() && a.model == 0x800020 && a.links == 0xFFFFF && b.links == 1);
    CHECK(a.texture_points == 0x123 && a.texture_headers == 0x456 && b.texture_points == 0x800010);
    CHECK(a.window == 1 && a.center == 2 && b.center == 0 && !a.reverse && b.reverse && a.mode == 1);
    CHECK(a.matrix[0] == 1 && a.matrix[9] == 100 && a.matrix[10] == 200 && a.matrix[11] == 300 && b.matrix[11] == 50 && b.matrix[9] == 0);
    CHECK(a.focus[0] == 500 && a.focus[1] == 400 && a.light[1] == 1 && a.lod == 0.5f);
    CHECK(a.depth_adjust == 0 && b.depth_adjust == 0x12345600);
    CHECK(a.depth_before == 1e10f && b.depth_before == 312.0f);   // the first's last own depth: its quad's farthest corner, 12 + 300
    CHECK(a.ram == 0 && b.ram == 1 && list.rams[0]->texture[0x10] == 0 && list.rams[1]->texture[0x10] == 0xABCD && list.rams[1]->texture[0x11] == 0x1234);
    const model2::Setup& s = list.setups[a.setup];
    CHECK(s.shade[3].diffuse == 1 && s.shade[3].ambient == 2 && s.shade[3].specular_scale == 3 && s.shade[3].specular_control == 4 && s.lod[3] == 2);
    const model2::Window& v = list.windows[1];
    CHECK(v.viewport[0] == 8 && v.viewport[1] == 90 && v.viewport[2] == 503 && v.viewport[3] == 473 && v.center[0][0] == 256 && v.center[0][1] == 282);
    CHECK(v.center[2][0] == -3 && v.center[2][1] == -4);
    const model2::Mesh& m = *a.mesh;
    CHECK(m.faces.size() == 2 && m.points.size() == 5 && m.ended && m.words == model.size());
    if (m.faces.size() == 2) {
        CHECK(m.faces[0].v[0] == 1 && m.faces[0].v[1] == 0 && m.faces[0].v[2] == 2 && m.faces[0].v[3] == 3 && m.faces[0].corners() == 4);
        CHECK(m.faces[1].v[0] == 2 && m.faces[1].v[1] == 0 && m.faces[1].v[2] == 4 && m.faces[1].v[3] == 4 && m.faces[1].corners() == 3);
        CHECK(m.lo[0] == 1 && m.hi[0] == 13 && m.hi[2] == 15 && m.faces[0].normal[2] == 1);
    }

    // What was set stays for the next list, which starts with the window left open and a depth of its own
    const Words again = {0x01u << 23, 1, 2, 0x800020, 0, 0x0Fu << 23};
    CHECK(kit.read(again.data(), again.size(), 0, list));
    CHECK(list.instances.size() == 1 && list.windows.size() == 1 && list.windows[0].viewport[2] == 503 && list.rams.size() == 1);
    if (list.instances.size() == 1) {
        const model2::Instance& c = list.instances[0];
        CHECK(c.window == 0 && c.matrix[11] == 50 && c.focus[0] == 500 && c.mode == 1 && c.depth_adjust == 0x12345600 && c.depth_before == 1e10f);
        CHECK(list.rams[0]->texture[0x10] == 0xABCD && list.setups[c.setup].shade[3].ambient == 2);
    }

    // Lists nothing ends: one that jumps to itself, one that runs off the buffer, one with a count past its end
    const Words round = {0, 0x80000000u};
    CHECK(!kit.read(round.data(), round.size(), 0, list));
    const Words off = {0x01u << 23, 1, 2};
    CHECK(!kit.read(off.data(), off.size(), 0, list) && list.instances.size() == 1);
    for (const uint32_t command : {0x04u, 0x05u, 0x06u, 0x0Eu, 0x14u, 0x1Du}) {
        const Words cut = {command << 23, 0, 0xFFFFFFFFu, 1, 2, 3};
        CHECK(!kit.read(cut.data(), cut.size(), 0, list));
    }
    const Words loose = {0x02u << 23, 1, 2, 0, 0, bits(1), 0, 0, bits(2), 1u | 1u << 10, 0, 0, 0, 0, bits(3)};
    CHECK(!kit.read(loose.data(), loose.size(), 0, list) && list.loose.size() == 1 && list.loose[0].polygons == 1);
}

// ---- The 2D planes ----
constexpr uint16_t STRIPES = 3 << 7 | 16;                        // (a tile's number and its colours, 3, share bits)

struct Planes {
    std::vector<uint16_t> tile = std::vector<uint16_t>(0x8000, 0), chars = std::vector<uint16_t>(0x40000, 0);
    std::vector<uint32_t> pens = std::vector<uint32_t>(0x1000), behind, front;
    model2::TilePlanes planes;
    Planes() {
        for (uint32_t i = 0; i < 0x1000; i++) pens[i] = 0xFF000000u | i;
        // tile n (1 to 15): all of colour n; STRIPES: each pixel's own column, 0 at the left
        for (uint32_t t = 1; t < 16; t++) std::fill_n(chars.begin() + t * 16, 16, uint16_t(t * 0x1111));
        for (uint32_t y = 0; y < 8; y++) chars[STRIPES * 16 + y * 2] = 0x0123, chars[STRIPES * 16 + y * 2 + 1] = 0x4567;
        planes.tile_ram = tile.data(), planes.char_ram = chars.data(), planes.pens = pens.data();
        behind.resize(size_t(model2::TilePlanes::WIDTH) * model2::TilePlanes::HEIGHT);
        front = behind;
    }
    void fill(int plane, uint16_t value) { std::fill_n(tile.begin() + plane * 0x1000, 0x1000, value); }
    void draw() { planes.behind(behind.data()), planes.in_front(front.data()); }
    static size_t at(int x, int y) { return size_t(y) * model2::TilePlanes::WIDTH + size_t(x); }
    uint32_t back(int x, int y) const { return behind[at(x, y)] & 0xFFF; }
    uint32_t over(int x, int y) const { return front[at(x, y)]; }
};

void test_planes() {
    Planes p;
    // Plane 3 hidden by the mask, then where the mask gives it 8 pixels
    p.fill(0, 0), p.fill(2, 2), p.fill(3, 3);
    p.draw();
    CHECK(p.back(0, 0) == 2 && p.back(495, 383) == 2 && p.over(0, 0) == 0);
    p.tile[0x6800 + 10 * 4 + 1] = 0x4000;                       // line 10, x 136 to 143
    p.draw();
    CHECK(p.back(135, 10) == 2 && p.back(136, 10) == 3 && p.back(143, 10) == 3 && p.back(144, 10) == 2 && p.back(136, 11) == 2);
    // Plane 0 lets through where its tile is colour 0, and its colour bits count
    p.fill(0, 0);
    p.tile[(5 << 6) | 7] = STRIPES;                             // the tile at (56, 40)
    p.draw();
    CHECK(p.back(56, 40) == 2 && p.back(57, 40) == 0x31 && p.back(63, 47) == 0x37 && p.back(64, 40) == 2);
    // Scrolled: across to the right, down upwards; and each line its own
    p.tile[0x5000] = 4, p.tile[0x5004] = 3;
    p.draw();
    CHECK(p.back(61, 40) == 0x31 && p.back(60, 37) == 2 && p.back(61, 36) == 2 && p.back(61, 37) == 0x31 && p.back(61, 45) == 2);
    p.tile[0x5000] = 0x8000, p.tile[0x4000 + 38] = 20, p.tile[0x5004] = 0;
    p.draw();
    CHECK(p.back(57, 40) == 0x31 && p.back(77, 40) == 2);
    p.tile[0x4000 + 40] = 20;
    p.draw();
    CHECK(p.back(57, 40) == 2 && p.back(77, 40) == 0x31 && p.back(57, 41) == 0x31);
    p.tile[0x5000] = 0;
    // With priority: in front of the 3D and not behind it
    p.tile[(5 << 6) | 7] |= 0x8000;
    p.draw();
    CHECK(p.back(57, 40) == 2 && p.over(57, 40) == (0xFF000000u | 0x31) && p.over(56, 40) == 0);
    // Off
    p.tile[0x5004] = 0x8000;
    p.draw();
    CHECK(p.over(57, 40) == 0);
    // The back pair's tiles with priority: behind (whole) and again in front, or behind only
    p.fill(2, 0x8000 | 2);
    p.draw();
    CHECK(p.back(0, 0) == 2 && p.over(0, 0) == (0xFF000000u | 2));
    p.planes.back_pair_behind = true;
    p.draw();
    CHECK(p.back(0, 0) == 2 && p.over(0, 0) == 0);
    p.planes.back_pair_behind = false;
    // Split by a line: the pair's second above line 100 and its first from there on, or the other way
    p.fill(2, 2);
    p.tile[0x5006] = uint16_t(0x2000 | ((-100) & 0x3FF));
    p.draw();
    CHECK(p.back(0, 99) == 3 && p.back(0, 100) == 2);
    p.tile[0x5006] = uint16_t(0x2000 | ((-100) & 0x1FF));
    p.draw();
    CHECK(p.back(0, 99) == 2 && p.back(0, 100) == 3);
    // ... and by a column
    p.tile[0x5006] = 0x4000, p.tile[0x5002] = 200;
    p.draw();
    CHECK(p.back(199, 5) == 3 && p.back(200, 5) == 2);
    p.tile[0x5002] = 0x200 | 200;
    p.draw();
    CHECK(p.back(199, 5) == 2 && p.back(200, 5) == 3);
    // (split, a tile with priority is not drawn behind unless the back pair stays there)
    p.fill(2, 0x8000 | 2);
    p.draw();
    CHECK(p.back(199, 5) == 0 && p.over(199, 5) == (0xFF000000u | 2) && p.back(200, 5) == 3);
    p.planes.back_pair_behind = true;
    p.draw();
    CHECK(p.back(199, 5) == 2 && p.over(199, 5) == 0);

    // The tiles' colours: each colour's level through the translation RAM and the board's output
    std::vector<uint16_t> palette(0x1000), translation(0x6000);
    for (int i = 0; i < 32; i++) translation[size_t(0x40 + i * 0x100)] = uint16_t(i * 8), translation[size_t(0x2040 + i * 0x100)] = 255, translation[size_t(0x4040 + i * 0x100)] = 64;
    palette[1] = 31, palette[2] = 16;
    std::vector<uint32_t> pens(0x1000);
    model2::tile_pens(palette.data(), translation.data(), pens.data());
    CHECK(pens[0] == 0xFF00FF00u && pens[1] == (0xFF00FF00u | uint32_t((248 - 64) * 255 / 191) << 16) && pens[2] == (0xFF00FF00u | uint32_t((128 - 64) * 255 / 191) << 16));
}

// What a port adds to the board's picture: wider, some lines alone, better pictures' tags, a sky through the lens
void test_planes_extras() {
    constexpr int W = model2::TilePlanes::WIDTH, H = model2::TilePlanes::HEIGHT, SIDE = 60, ACROSS = W + 2 * SIDE + 8;
    Planes p;
    p.fill(0, 0), p.fill(2, 2), p.fill(3, 3);
    p.tile[(5 << 6) | 7] = STRIPES, p.tile[(5 << 6) | 0] = 1;    // tiles at (56, 40) and (0, 40)
    std::vector<uint32_t> wide(size_t(ACROSS) * H, 7);
    const auto at = [&](int x, int y) { return wide[size_t(y) * ACROSS + size_t(4 + SIDE + x)]; };
    p.planes.side = SIDE;
    p.planes.behind(wide.data() + 4 + SIDE, ACROSS);
    // Nothing scrolls: the board's picture in the middle, the sides empty (the first colour), past them untouched
    CHECK(at(-SIDE, 40) == p.pens[0] && at(-1, 40) == p.pens[0] && at(0, 40) == p.pens[1] && at(57, 40) == p.pens[0x31]);
    CHECK(at(W - 1, 0) == p.pens[2] && at(W, 0) == p.pens[0] && at(W + SIDE - 1, H - 1) == p.pens[0]);
    CHECK(at(-SIDE - 1, 40) == 7 && at(W + SIDE, 40) == 7);
    // The back pair scrolls: over all of the picture, with the front one as it was on it
    p.tile[0x5002] = 1;
    p.planes.behind(wide.data() + 4 + SIDE, ACROSS);
    CHECK(at(-SIDE, 40) == p.pens[2] && at(W + SIDE - 1, 40) == p.pens[2] && at(0, 40) == p.pens[1] && at(-1, 40) == p.pens[2] && at(57, 40) == p.pens[0x31]);
    // Every plane: the front one stretched too, its ends at the picture's
    p.planes.stretch_all = true;
    p.planes.behind(wide.data() + 4 + SIDE, ACROSS);
    CHECK(at(-SIDE, 40) == p.pens[1] && at(-SIDE + 8, 40) == p.pens[1] && at(-SIDE + 10, 40) == p.pens[2]);
    // Lines alone, in any order: the same picture
    std::vector<uint32_t> parts(wide.size(), 7);
    for (const int from : {200, 0, 100}) p.planes.behind(parts.data() + 4 + SIDE, ACROSS, from, from == 200 ? H : from + 100);
    CHECK(parts == wide);
    p.planes.side = 0, p.planes.stretch_all = false;

    // Tags: the pixels of a tile that has a better picture, those it lets through too, and the cells
    p.fill(0, 0x8000), p.fill(1, 0);
    p.tile[(5 << 6) | 7] = 0x8000 | STRIPES, p.tile[(6 << 6) | 7] = 0x8000 | STRIPES;
    std::vector<uint32_t> tags(0x2000, 0), tagged(p.front.size(), 7), cells(p.front.size(), 7);
    tags[(5 << 6) | 7] = 0x1234 | model2::TAG_OWN;
    p.planes.in_front(p.front.data(), W, 0, H, {tags.data(), tagged.data(), cells.data()});
    const auto tag_at = [&](int x, int y) { return tagged[Planes::at(x, y)]; };
    CHECK(tag_at(59, 42) == (model2::tile_tag(0x1234, 3, 2, STRIPES >> 7) | model2::TAG_OWN) && p.over(59, 42) == p.pens[0x33]);
    CHECK((tag_at(59, 42) & 0xFFFF) == 0x1234 && (tag_at(59, 42) >> 16 & 7) == 3 && (tag_at(59, 42) >> 19 & 7) == 2 && (tag_at(59, 42) >> 22 & 0xFF) == 3);
    CHECK(tag_at(56, 40) == (model2::tile_tag(0x1234, 0, 0, 3) | model2::TAG_OWN) && p.over(56, 40) == 0); // (nothing under it)
    CHECK(tag_at(59, 48) == 0 && tag_at(0, 0) == 0);
    CHECK(cells[Planes::at(56, 40)] == ((5u << 6) | 7) + 1 && cells[Planes::at(8, 0)] == 2);
    // ... over what plane 1 has, where the mask gives plane 0 nothing to say of it: split, both in one place
    p.fill(1, 0x8000 | 1);
    p.tile[0x6000 + 40 * 4] = 0x0100;                            // line 40, x 56 to 63: plane 1's
    p.planes.in_front(p.front.data(), W, 0, H, {tags.data(), tagged.data(), cells.data()});
    CHECK(p.over(57, 40) == p.pens[1] && tag_at(57, 40) == 0 && cells[Planes::at(57, 40)] == 0x1000 + ((5u << 6) | 7) + 1 && tag_at(57, 41) != 0);
    p.tile[0x6000 + 40 * 4] = 0;
    // UNDER: a tile that lets through over a pixel already there (the back pair's, in front here)
    p.fill(2, 0x8000 | 2);
    p.planes.in_front(p.front.data(), W, 0, H, {tags.data(), tagged.data(), nullptr});
    CHECK(p.over(56, 40) == p.pens[2] && tag_at(56, 40) == (model2::tile_tag(0x1234, 0, 0, 3) | model2::TAG_OWN | model2::TAG_UNDER));
    CHECK(tag_at(57, 40) == (model2::tile_tag(0x1234, 1, 0, 3) | model2::TAG_OWN));
    // With nothing asked for, the same picture
    const std::vector<uint32_t> asked = p.front;
    p.planes.in_front(p.front.data());
    CHECK(p.front == asked);
    CHECK(p.planes.index(0, 59, 42) == 0x33 && p.planes.index(0, 59 + 512, 42 - 512) == 0x33 && p.planes.index(2, 0, 0) == 2);

    // The sky: 1024 pixels of panorama, each tile across a colour of its own, the horizon at its row 256
    constexpr int ACROSS_T = model2::SkyPanorama::TILES_ACROSS, DOWN_T = model2::SkyPanorama::TILES_DOWN;
    std::vector<uint16_t> tiles(size_t(ACROSS_T) * DOWN_T);
    for (int y = 0; y < DOWN_T; y++) for (int x = 0; x < ACROSS_T; x++) tiles[size_t(y * ACROSS_T + x)] = uint16_t(x << 7 | (y < 32 ? 1 : 2));
    std::vector<uint16_t> chars = p.chars;                       // (a tile's number has bits of its colours: 1 and 2 of each)
    for (size_t t = 0; t < 0x4000; t++) if ((t & 0x7F) == 1 || (t & 0x7F) == 2) std::fill_n(chars.begin() + t * 16, 16, uint16_t((t & 0x7F) * 0x1111));
    model2::SkyPanorama sky;
    std::vector<uint32_t> line(size_t(W) + 2 * SIDE, 7);
    sky.draw(line.data() + SIDE, 0, p.pens.data());              // (nothing loaded yet: nothing drawn)
    CHECK(line[SIDE] == 7);
    sky.load(tiles.data(), chars.data());
    model2::SkyPanorama::View view;
    view.middle = 500.0, view.focus = 1000.0, view.scale = 500.0, view.horizon = 192.0, view.panorama_horizon = 256.0, view.side = SIDE;
    sky.look(view);
    sky.above = 0xFF123456u;
    const auto colour = [&](int x, int y) { sky.draw(line.data() + SIDE, y, p.pens.data()); return line[size_t(SIDE + x)]; };
    for (const int x : {-SIDE, 0, 200, 247, 248, 300, W + SIDE - 1}) {
        const double bearing = std::atan((x + 0.5 - W / 2) / 1000.0), there = 500.0 + 500.0 * bearing;
        CHECK(colour(x, 200) == p.pens[size_t(int(there) >> 3) << 4 | 2]);  // under the horizon
        CHECK(colour(x, 180) == p.pens[size_t(int(there) >> 3) << 4 | 1]);  // over it
    }
    view.middle = 500.0 + 3 * 1024.0;                            // whole turns: the same
    const std::vector<uint32_t> before = line;
    sky.look(view), colour(0, 180);
    CHECK(line == before);
    // A wide lens and a low horizon: above the panorama its colour, and the panorama fading into it
    view.focus = 250.0, view.horizon = 300.0, view.side = 0;
    sky.look(view);
    CHECK(colour(248, 0) == 0xFF123456u && colour(248, 171) == 0xFF123456u && colour(248, 200) == p.pens[size_t(500 >> 3) << 4 | 1]);
    const uint32_t fading = colour(248, 180);                    // the panorama's row 17
    CHECK(fading != 0xFF123456u && fading != p.pens[size_t(500 >> 3) << 4 | 1] && fading >> 24 == 0xFF);
    // Filtered: between two tiles, a colour between theirs
    view.focus = 4000.0, view.horizon = 192.0, view.middle = 504.0, view.smooth = true;
    sky.look(view);
    const uint32_t left = p.pens[62 << 4 | 2], right = p.pens[63 << 4 | 2], mid = colour(248, 200);
    CHECK(colour(200, 200) == left && colour(296, 200) == right && mid > left && mid < right);
    // Its tiles change: the picture too. And it takes the back pair's place in the picture
    std::fill(tiles.begin(), tiles.end(), uint16_t(3));
    sky.load(tiles.data(), chars.data());
    p.fill(0, 0), p.fill(1, 0), p.fill(2, 2), p.tile[(5 << 6) | 7] = STRIPES, p.tile[0x5006] = 0x8000;
    p.planes.sky = &sky;
    p.planes.behind(p.behind.data());
    CHECK(p.back(0, 200) == 3 && p.back(57, 40) == 0x31 && p.back(56, 40) == 3);
}

// ---- A picture, from the board's RAMs ----
void test_picture() {
    const std::string folder = "model2_scene_test_data/";
    std::filesystem::create_directory(folder);
    Words rom(0x40, 0);
    Words model;                                                 // a square of 2 x 2 facing the camera
    point(model, -1, 1, 0), point(model, 1, 1, 0);
    model.push_back(0x1u | 2u << 8 | 1u << 10 | 1u << 17);
    point(model, 0, 0, 1), point(model, -1, -1, 0), point(model, 1, -1, 0);
    model.insert(model.end(), {0, 0, 0, 0});
    std::copy(model.begin(), model.end(), rom.begin() + 0x10);
    const auto save = [&](const char* name, const void* data, size_t n) {
        std::ofstream(folder + name, std::ios::binary).write(static_cast<const char*>(data), std::streamsize(n));
    };
    std::vector<uint16_t> textures(0x30, 0);
    textures[0x20 + 3] = 5 << 6;                                 // a header with no texture: colour 5 of the polygons
    save("polygons.bin", rom.data(), rom.size() * 4);
    save("textures.bin", textures.data(), textures.size() * 2);
    save("program.bin", rom.data(), 16);

    Model2Board& b = bus_board();
    b.wiring = {};
    CHECK(bus_load((folder + "program.bin").c_str()));
    model2::BoardScene scene;
    CHECK(!scene.load(folder + "not_there/"));
    CHECK(scene.load(folder) && scene.texture_rom.size() == 0x40 && scene.polygon_rom.size() == 0x40);
    BoardPicture picture;
    picture.start(scene.texture_rom, scene.polygon_rom);

    // the colours: every level straight through the translation RAM; the polygons' 5: red, the tiles' 1 and 2
    for (uint32_t i = 0; i < 32; i++)
        for (uint32_t c = 0; c < 3; c++)
            for (uint32_t luma = 0; luma < 0x80; luma++) bus_write(0x01810000 + c * 0x4000 + (i * 0x100 + luma) * 2, i * 8 + 7, 2);
    bus_write(0x01800000 + (0x1000 + 5) * 2, 0x001F, 2);
    bus_write(0x01800000 + 1 * 2, 0x03E0, 2), bus_write(0x01800000 + 2 * 2, 0x7C00, 2);
    for (uint32_t i = 0; i < 16; i++) bus_write(0x01080000 + 32 + i * 2, 0x1111, 2), bus_write(0x01080000 + 64 + i * 2, 0x2222, 2);
    for (uint32_t i = 0; i < 0x1000; i++) bus_write(0x01000000 + 0x4000 + i * 2, 1, 2);          // plane 2: green
    for (uint32_t i = 0; i < 64; i++) bus_write(0x01000000 + ((24 << 6) + i) * 2, 0x8002, 2);   // plane 0: a blue line, y 192 to 199, in front

    Words w;
    window(w, 0x03, {{8, 90}, {503, 473}, {256, 282}, {256, 282}, {256, 282}, {256, 282}});
    matrix(w, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 10});
    w.insert(w.end(), {0x09u << 23, bits(500), bits(500), 0x0Au << 23, bits(0), bits(0), bits(1)});
    w.insert(w.end(), {0x06u << 23, 0, 1, 0x0000FF00, bits(0)});                                // all ambient light
    w.insert(w.end(), {0x01u << 23, 0, 0x20, 0x800010, 0, 0x0Fu << 23});
    for (size_t i = 0; i < w.size(); i++) bus_write(0x00900400 + uint32_t(i) * 4, w[i], 4);
    b.geo_read_start = 0x400, b.zclip = 0xFF;
    b.xhout = uint16_t(-92), b.xvout = uint16_t(-41);            // (8, 90) is the picture's corner
    b.videocontrol = 1, b.frames = 1;
    CHECK(!scene.vblank(b) && !picture.vblank(b));               // 30 a second: not on odd frames
    b.frames = 2;
    CHECK(scene.vblank(b) && picture.vblank(b) && scene.list.instances.size() == 1);
    CHECK(scene.list.origin[0] == -8 && scene.list.origin[1] == 90);
    picture.draw();
    const uint32_t red = 0xFFFF0000u, green = 0xFF00FF00u, blue = 0xFF0000FFu;
    // the square: x 256 - 8 -+ 50, y (384 - 282 + 90) -+ 50, the blue line over its middle
    const auto at = [&](int x, int y) { return picture.picture[size_t(y) * BoardPicture::WIDTH + size_t(x)] | 0x000000u; };
    const auto like = [](uint32_t a, uint32_t c) {
        for (int s = 0; s < 24; s += 8) if (std::abs(int((a >> s) & 255) - int((c >> s) & 255)) > 80 && ((c >> s) & 255) == 255) return false;
        return true;
    };
    CHECK(like(at(0, 0), green) && at(0, 0) == at(495, 383) && at(197, 160) == at(0, 0) && at(298, 160) == at(0, 0));
    CHECK(like(at(198, 142), red) && at(198, 142) == at(297, 241) && at(198, 142) != at(0, 0) && at(248, 141) == at(0, 0) && at(248, 242) == at(0, 0));
    CHECK(like(at(248, 192), blue) && at(248, 192) == at(0, 199) && at(248, 191) == at(198, 142) && at(248, 200) == at(198, 142));
    CHECK(picture.save(folder + "picture.bmp") && std::filesystem::file_size(folder + "picture.bmp") == 54 + 496 * 3 * 384);
    CHECK(picture.object_at(248, 150) == -1); // no ownership requested
    const auto without = picture.picture;
    picture.video->record_objects = true;
    b.frames = 4;
    CHECK(scene.vblank(b) && picture.vblank(b));
    CHECK(picture.object_at(248, 150) == -1); // never pick last frame
    picture.draw();
    CHECK(without == picture.picture);
    CHECK(picture.object_at(248, 150) == 0 && picture.object_at(198, 142) == 0);
    CHECK(picture.object_at(197, 160) == -1 && picture.object_at(248, 192) == -1);
    CHECK(picture.object_at(-1, 150) == -1 && picture.object_at(496, 384) == -1);
    // A later window covers the nearer copy, even with the same mesh and colour.
    w.pop_back();
    window(w, 0x03, {{8, 90}, {503, 473}, {256, 282}, {256, 282}, {256, 282}, {256, 282}});
    matrix(w, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 20});
    w.insert(w.end(), {0x01u << 23, 0, 0x20, 0x800010, 0, 0x0Fu << 23});
    for (size_t i = 0; i < w.size(); i++) bus_write(0x00900400 + uint32_t(i) * 4, w[i], 4);
    b.frames = 6;
    CHECK(scene.vblank(b) && picture.vblank(b) && scene.list.instances.size() == 2);
    picture.draw();
    CHECK(picture.object_at(248, 150) == 0 && picture.object_at(248, 180) == 1);
    CHECK(picture.object_at(248, 192) == -1);
    model2::world::World world;
    world.id = 3;
    world.pieces.resize(2);
    std::vector<int> pieces{1, 0};
    auto click = [&](int y) {
        return model2::world::pick_piece(world, 7, scene.list, pieces, picture.object_at(248, y));
    };
    CHECK(click(150).key && click(150).key->item == 1);
    const auto h = click(180);
    CHECK(h.slot == 1 && h.key && h.key->item == 0 && h.key->world == 3 && h.key->session == 7);
    CHECK(!click(192).key && click(192).slot == -1);
    pieces[1] = -1;
    CHECK(!click(180).key && click(180).slot == 1); // actor over scenery
    pieces.pop_back();
    CHECK(!click(150).key); // incomplete mapping
    // Next frame contains no object. No stale pixel may survive.
    bus_write(0x00900400, 0x0Fu << 23, 4);
    b.frames = 8;
    CHECK(picture.vblank(b));
    picture.draw();
    CHECK(picture.object_at(248, 150) == -1);
    std::error_code gone;
    std::filesystem::remove_all(folder, gone);
}

}  // namespace

int main() {
    test_random_lists();
    test_noise();
    test_reading();
    test_planes();
    test_planes_extras();
    test_picture();
    if (g_failures) { fprintf(stderr, "%d failed\n", g_failures); return 1; }
    printf("all passed\n");
    return 0;
}
