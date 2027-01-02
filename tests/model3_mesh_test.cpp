// The complete kit builder on synthetic memory. No ROM, Vulkan, game or image I/O.
#include "r3d_scene.h"
#include "model3/placement_basis.h"
#include "model3/mesh_stream.h"
#include "real3d_memory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

uint32_t TexturePack::lookup(uint32_t, R3DTextureRam&) { std::abort(); }

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

using model3_mesh::Mode;
using model3_mesh::no_mesh;

static void put(std::vector<uint8_t>& rom, uint32_t at, uint32_t value) {
    std::memcpy(rom.data() + (at % VROM_WORDS) * 4, &value, 4);
}

static bool same_vertices(const std::vector<R3DVertex>& a, const std::vector<R3DVertex>& b) {
    return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * sizeof(R3DVertex)));
}

static int emit_policy(const char* value, const char* key = "NICO_R3D_DIRECT_EMIT") {
#ifdef _WIN32
    return _putenv_s(key, value);
#else
    return *value ? setenv(key, value, 1) : unsetenv(key);
#endif
}

static int copies(bool alpha, bool backs) {
    // The strip crosses the physical end of a small mirrored VROM.
    constexpr uint32_t at = 0x100000 + VROM_WORDS - 10;
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(at, &rom, alpha);
    put(rom, at + 1, normal(-1));  // use the live colour table
    put(rom, at + 4, 3 << 8);
    memory.cull(NODE_A + 2, 0x8000 | (1 << 7));   // different texture origins

    // Run the fast matcher against the reference on the same frames.
    auto pairing = [](const char* value) {
#ifdef _WIN32
        return _putenv_s("NICO_R3D_PAIR_COPIES", value);
#else
        return *value ? setenv("NICO_R3D_PAIR_COPIES", value, 1) : unsetenv("NICO_R3D_PAIR_COPIES");
#endif
    };
    CHECK(pairing("0") == 0);
    CHECK(!emit_policy("0"));
    R3DSceneBuilder direct, check, replay;
    CHECK(pairing("") == 0);
    CHECK(!emit_policy("1"));
    R3DSceneBuilder plain, fast_replay;
    CHECK(!direct.direct_emit() && fast_replay.direct_emit());
    CHECK(!emit_policy(""));
    CHECK(!fast_replay.fast_copy_pairing());
    direct.set_mesh_mode(Mode::Off);
    check.set_mesh_mode(Mode::Check);
    replay.set_mesh_mode(Mode::Replay);
    fast_replay.set_mesh_mode(Mode::Replay);
    for (auto* b : {&direct, &check, &replay, &fast_replay}) {
        b->set_vrom(rom.data(), rom.size());
        b->set_keep_backs(backs);
    }
    for (unsigned f = 1; f <= 4; ++f) {
        replay.prefer_fast_copy_pairing();  // Explicit 0 wins even after setup repeats.
        fast_replay.prefer_fast_copy_pairing();
        CHECK(!plain.fast_copy_pairing() && !replay.fast_copy_pairing() && fast_replay.fast_copy_pairing());
        // Swap the copies. The list must refer to the instances after motion pairing.
        memory.cullf(NODE_A + 5, f % 2 ? 0.f : 6.f);
        memory.cullf(NODE_B + 5, f % 2 ? 6.f : 0.f);
        memory.poly(0x403, f << 16);
        auto state = memory.state(f);
        R3DScene expected;
        direct.build(*state, expected);
        CHECK(direct.draw_list().draws.empty() && !direct.meshes().size());
        CHECK(expected.vertices.size() == 12 && expected.backs.size() == (backs ? 6u : 0u));
        CHECK((expected.vertices.front().color & 255) == f);
        CHECK(expected.vertices.front().tex != expected.vertices.back().tex);
        for (auto* b : {&check, &replay, &fast_replay}) {
            R3DScene actual;
            b->build(*state, actual);
            const auto& list = b->draw_list();
            CHECK(list.frame == f && list.draws.size() == 2 && list.mismatches == 0);
            CHECK(list.checked == (b == &check ? 2u : 0u));
            CHECK(b->meshes().size() == 1 && b->meshes().hits() == f * 2 - 1);
            CHECK(list.draws[0].mesh == 0 && list.draws[1].mesh == 0);
            CHECK(b->meshes()[0].end == at + 42 && b->meshes()[0].polygons.size() == 2);
            CHECK(b->meshes()[0].polygons[0].corners[0].pos[1] == -1.f);
            CHECK(actual.polygons == expected.polygons && actual.moving == expected.moving);
            CHECK(same_vertices(actual.vertices, expected.vertices) && same_vertices(actual.backs, expected.backs));
            for (const auto& d : list.draws) {
                CHECK(d.viewport == 0 && d.instance < 2);
                const auto& in = b->instances()[d.viewport][d.instance];
                const auto& ref = direct.instances()[d.viewport][d.instance];
                CHECK(in.key == ref.key && in.path == ref.path && in.model_end == ref.model_end);
                CHECK(in.start == at && in.origin[0] == d.matrix[12] && d.color_table == 0x400);
            }
        }
    }
    R3DFrameState empty;
    R3DScene out;
    replay.build(empty, out);
    CHECK(replay.draw_list().draws.empty() && replay.meshes().size() == 1);
    // Rebinding the same buffer is also an invalidation.
    put(rom, at + 8, coord(7));
    replay.set_vrom(rom.data(), rom.size());
    CHECK(!replay.meshes().size() && !replay.meshes().hits());
    replay.build(*memory.state(6), out);
    CHECK(replay.meshes()[0].polygons[0].corners[0].pos[1] == 7.f);
    return 0;
}

static int borrowed_corners() {
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(VROM_MODEL, &rom);
    // B comes first. Its discarded quad supplies corners to its last triangle.
    put(rom, VROM_MODEL, 0x340);
    put(rom, VROM_MODEL + 23, 7);
    put(rom, VROM_MODEL + 24, normal(-1) | 0x0e);
    // A starts at the second polygon and needs the corners left by B.
    memory.cull(NODE_A + 7, 0x01000000 | (VROM_MODEL + 23));
    R3DSceneBuilder replay;
    replay.set_mesh_mode(Mode::Replay);
    replay.set_vrom(rom.data(), rom.size());
    R3DScene out;
    replay.build(*memory.state(1), out);
    CHECK(out.vertices.size() == 6 && out.polygons == 2);
    CHECK(replay.draw_list().draws.size() == 2 && replay.draw_list().fallback == 1);
    CHECK(replay.draw_list().draws[1].mesh == no_mesh);
    CHECK(out.vertices[3].pos[0] == -1 && out.vertices[3].uv[0] == 0 && out.vertices[4].uv[0] == 1);
    CHECK(replay.meshes()[0].polygons[1].corners[0].nrm[0] == -1);

    // The same transition to RAM must carry the last corners too. A RAM edit
    // on the next build must be visible, even with an unchanged model address.
    memory.cull(NODE_A + 7, 0x01000000 | MODEL);
    memory.poly(MODEL, 7);
    memory.poly(MODEL + 1, normal(-1) | 6);
    memory.poly(MODEL + 6, 0x800000);
    for (unsigned f = 2; f <= 3; ++f) {
        memory.poly(MODEL + 4, f << 24);
        replay.build(*memory.state(f), out);
        CHECK(replay.draw_list().ram == 1 && replay.meshes().size() == 1);
        CHECK(out.vertices.size() == 6 && out.vertices[3].pos[0] == -1 && (out.vertices[3].color & 255) == f);
    }
    return 0;
}

// A quad, an inverted triangle, and a second copy of both. Cover a
// double-sided face turning over, kept backs and adapter edits.
static int resident_codes(bool two_sided) {
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(VROM_MODEL, &rom);
    if (two_sided) put(rom, VROM_MODEL + 24, normal(1) | 0x16);
    R3DSceneBuilder builder;
    builder.set_vrom(rom.data(), rom.size());
    builder.set_mesh_mode(Mode::Replay);
    builder.set_keep_backs(true);
    R3DScene scene;
    builder.capture_mesh_links(true);
    builder.build(*memory.state(1), scene);
    constexpr uint32_t inverted = (1u << 31) | 4u, second = 1u << 30;
    const std::vector<uint32_t> visible = two_sided
        ? std::vector<uint32_t>{0, second, inverted, 0, second, inverted}
        : std::vector<uint32_t>{0, second, 0, second};
    const std::vector<uint32_t> hidden = two_sided ? std::vector<uint32_t>{}
                                                    : std::vector<uint32_t>{inverted, inverted};
    CHECK(builder.face_codes() == visible && builder.back_codes() == hidden);
    nico::Frame frame;
    frame.vertices.resize(scene.vertices.size() + scene.backs.size());
    size_t i = 0;
    for (const auto* list : {&scene.vertices, &scene.backs})
        for (const auto& raw : *list) {
            auto& v = frame.vertices[i++];
            for (int k = 0; k < 3; ++k) {
                v.pos[k] = raw.pos[k];
                v.moved[k] = raw.pos[k] - raw.prev[k];
            }
        }
    model3_mesh::MeshStream stream;
    std::vector<uint8_t> changed(6);
    stream.attach(builder, scene, frame, true, changed);
    CHECK(frame.mesh && frame.mesh->triangles.size() == 6);
    auto old = frame.mesh;
    for (size_t j = 0; j < 6; ++j)
        CHECK(old->triangles[j].corner == (j < visible.size() ? visible[j] : inverted));
    frame.vertices[1].pos[0] += 1;
    frame.vertices.back().moved[2] += 1;
    changed[0] = changed[1] = changed[5] = 1;
    stream.attach(builder, scene, frame, true, changed);
    CHECK(frame.mesh && frame.mesh->triangles[0].corner == ~0u && frame.mesh->triangles[5].corner == ~0u);
    CHECK(frame.mesh->triangles[1].corner == second && old->triangles[0].corner == 0);
    stream.attach(builder, scene, frame, true);
    CHECK(frame.mesh && frame.mesh->triangles[0].corner == ~0u && frame.mesh->triangles[5].corner == ~0u);
    // A non-finite translation must not be reconstructed on the GPU,
    // even if the adapter made no edits. The second instance is valid.
    memory.cull(NODE_A + 5, 0x7fffffffu);
    builder.build(*memory.state(2), scene);
    CHECK(scene.vertices.size() + scene.backs.size() == frame.vertices.size());
    changed.assign(6, 0);
    stream.attach(builder, scene, frame, true, changed);
    CHECK(frame.mesh && frame.mesh->triangles.size() == 6);
    size_t literal = 0;
    for (const auto& tri : frame.mesh->triangles) {
        if (tri.corner == ~0u) ++literal;
        else {
            CHECK(tri.pose < frame.mesh->poses.size());
            for (float x : frame.mesh->poses[tri.pose].current) CHECK(std::isfinite(x));
        }
    }
    CHECK(literal == 3);
    builder.capture_mesh_links(false);
    builder.build(*memory.state(3), scene);
    CHECK(builder.face_codes().empty() && builder.back_codes().empty());
    return 0;
}

static int viewports() {
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(VROM_MODEL, &rom);
    put(rom, VROM_MODEL + 6, 0x800401);   // opaque with texture alpha: both passes
    constexpr uint32_t second = VIEWPORT + 0x80;
    memory.cull(VIEWPORT, 3 << 3);
    memory.cull(VIEWPORT + 1, second);
    memory.cull(second + 1, 0x01000000);
    memory.cull(second + 2, NODE_B);
    memory.cull(second + 0x14, (496 * 4) | (384 * 4) << 16);
    memory.cull(second + 0x16, MATRICES);
    memory.cull(second + 0x17, LODS);
    CHECK(!emit_policy("unknown"));
    R3DSceneBuilder reference;
    CHECK(!emit_policy("1"));
    R3DSceneBuilder replay;
    CHECK(!emit_policy(""));
    CHECK(!reference.direct_emit() && replay.direct_emit());
    for (auto* b : {&reference, &replay}) {
        b->set_mesh_mode(Mode::Replay);
        b->set_vrom(rom.data(), rom.size());
        b->set_keep_backs(true);
    }
    R3DScene out, expected;
    for (unsigned f = 1; f <= 3; ++f) {
        const auto state = memory.state(f);
        reference.capture_mesh_links(f != 2);
        replay.capture_mesh_links(f != 2);
        replay.build(*state, out);
        reference.build(*state, expected);
        CHECK(reference.face_codes() == replay.face_codes() && reference.back_codes() == replay.back_codes());
        CHECK(replay.face_codes().size() * 3 == (f == 2 ? 0 : out.vertices.size()));
        CHECK(replay.back_codes().size() * 3 == (f == 2 ? 0 : out.backs.size()));
        CHECK(same_vertices(out.vertices, expected.vertices) && same_vertices(out.backs, expected.backs));
        CHECK(out.moving == expected.moving && out.viewports.size() == 2 && expected.viewports.size() == 2);
        for (size_t i = 0; i < 2; ++i) {
            const auto& a = out.viewports[i];
            const auto& b = expected.viewports[i];
            CHECK(a.opaque_first == b.opaque_first && a.opaque_count == b.opaque_count);
            CHECK(a.back_first == b.back_first && a.back_count == b.back_count);
            CHECK(a.trans_first == b.trans_first && a.trans_count == b.trans_count);
            const auto& list = replay.instances()[i];
            const auto& ref = reference.instances()[i];
            CHECK(list.size() == ref.size());
            for (size_t j = 0; j < list.size(); ++j) {
                CHECK(!std::memcmp(list[j].opaque, ref[j].opaque, sizeof(list[j].opaque)));
                CHECK(!std::memcmp(list[j].trans, ref[j].trans, sizeof(list[j].trans)));
                CHECK(!std::memcmp(list[j].back, ref[j].back, sizeof(list[j].back)));
            }
        }
    }
    CHECK(out.viewports.size() == 2 && out.viewports[0].build_index == 1);
    CHECK(out.viewports[0].opaque_count == 6 && out.viewports[0].trans_count == 6);
    CHECK(out.viewports[1].opaque_count == 12 && out.viewports[1].trans_count == 12);
    const auto& draws = replay.draw_list().draws;
    CHECK(draws.size() == 3 && draws[2].viewport == 1 && draws[2].instance == 0);
    CHECK(replay.meshes().size() == 1 && draws[0].mesh == draws[2].mesh);
    return 0;
}

static int boundaries() {
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    model3_mesh::Cache cache;
    CHECK(cache.find_or_decode(VROM_MODEL) == no_mesh);
    auto memory = test_frame(VROM_MODEL, &rom);
    put(rom, VROM_MODEL + 29, 0);   // end marker instead of the triangle
    cache.bind(rom.data(), rom.size());
    CHECK(cache.find_or_decode(MODEL) == no_mesh && cache.size() == 0);
    CHECK(cache.find_or_decode(VROM_MODEL) == 0 && cache[0].end == VROM_MODEL + 23);
    put(rom, 0xfffff8, 0x40);
    put(rom, 0xfffffe, 0x800000);
    CHECK(cache.find_or_decode(0xfffff8) == no_mesh && cache.find_or_decode(0xffffff) == no_mesh);
    CHECK(cache.size() == 1);

    // Deliberately violate VROM immutability to exercise the checker. The
    // original path still wins and both stale references are marked unusable.
    R3DSceneBuilder check;
    check.set_mesh_mode(Mode::Check);
    check.set_vrom(rom.data(), rom.size());
    R3DScene out;
    check.build(*memory.state(1), out);
    CHECK(check.draw_list().checked == 2 && !check.draw_list().mismatches);
    put(rom, VROM_MODEL + 8, coord(-9));
    check.build(*memory.state(2), out);
    CHECK(check.draw_list().mismatches == 2 && check.draw_list().fallback == 2);
    CHECK(out.vertices.size() == 12 && out.vertices[6].pos[0] == -9);
    return 0;
}

// Change the environment only in this test process. Verify the same builder
// setup a game uses, including a frame that would print periodic counters.
static int policy(const char* value, Mode expected, bool diagnostics) {
#ifdef _WIN32
    CHECK(_putenv_s("NICO_R3D_MESH", value) == 0);
#else
    CHECK((*value ? setenv("NICO_R3D_MESH", value, 1) : unsetenv("NICO_R3D_MESH")) == 0);
#endif
    const auto options = model3_mesh::environment_options(Mode::Replay);
    CHECK(options.mode == expected && options.diagnostics == diagnostics);
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(VROM_MODEL, &rom);
    auto state = memory.state(120);
    R3DSceneBuilder builder;
    builder.set_vrom(rom.data(), rom.size());
    R3DScene out;
    if (!*value) {
        builder.build(*state, out);
        CHECK(builder.meshes().size() == 0 && builder.draw_list().draws.empty());
    }
    builder.set_mesh_default(Mode::Replay);
    builder.build(*state, out);
    CHECK(out.vertices.size() == 12);
    CHECK(builder.meshes().size() == (expected == Mode::Off ? 0u : 1u));
    CHECK(builder.draw_list().checked == (expected == Mode::Check ? 2u : 0u));
    CHECK(!builder.draw_list().mismatches);
    return 0;
}

// Two modules can choose different defaults in the same host. Setup may
// run again between frames and must preserve both history and overrides.
static int motion_policy(const char* value, bool plain, bool opted_in) {
#ifdef _WIN32
    CHECK(_putenv_s("NICO_R3D_MOTION_TRIANGLES", value) == 0);
#else
    CHECK((*value ? setenv("NICO_R3D_MOTION_TRIANGLES", value, 1) : unsetenv("NICO_R3D_MOTION_TRIANGLES")) == 0);
#endif
    std::vector<uint8_t> rom(VROM_WORDS * 4);
    auto memory = test_frame(VROM_MODEL, &rom);
    R3DSceneBuilder a, b;
    for (auto* builder : {&a, &b}) {
        builder->set_vrom(rom.data(), rom.size());
        builder->set_keep_backs(true);
    }
    for (unsigned f = 1; f <= 2; ++f) {
        b.prefer_triangle_index();
        b.prefer_direct_emit();
        b.prefer_batch_triangles();
        memory.cullf(NODE_A + 5, float(f));
        const auto state = memory.state(f);
        R3DScene x, y;
        b.build(*state, y);
        a.build(*state, x);
        CHECK(a.indexed_triangles() == plain && b.indexed_triangles() == opted_in);
        CHECK(x.moving == y.moving && (f == 1 || x.moving > 0));
        CHECK(same_vertices(x.vertices, y.vertices) && same_vertices(x.backs, y.backs));
    }
    return 0;
}

// What the live adapter sends beside the vertices. A launch value wins over
// the game, and only the meshes can also be checked.
static bool live_options() {
    auto set = [](const char* name, const char* value) {
#ifdef _WIN32
        return _putenv_s(name, value) == 0;
#else
        return (*value ? setenv(name, value, 1) : unsetenv(name)) == 0;
#endif
    };
    bool ok = true;
    for (const char* value : {"", "0", "1", "check", "unknown"}) {
        ok &= set("NICO_R3D_RESIDENT", value) && set("NICO_R3D_INSTANCES", value);
        R3DSceneBuilder plain, game;
        for (int i = 0; i < 2; ++i) game.prefer_resident_meshes(), game.prefer_placements();
        const bool one = !std::strcmp(value, "1"), check = !std::strcmp(value, "check"), unset = !*value;
        ok &= plain.resident_meshes() == (one || check) && plain.placements() == one;
        ok &= game.resident_meshes() == (unset || one || check) && game.placements() == (unset || one);
    }
    return set("NICO_R3D_RESIDENT", "") && set("NICO_R3D_INSTANCES", "") && ok;
}

// Compare both trackers on the same draw lists. Include repeated models,
// display-list key changes, missing frames, a cut and an empty title screen.
static int world_history() {
    auto mode = [](const char* value) {
#ifdef _WIN32
        return _putenv_s("NICO_R3D_WORLD_COMPACT", value);
#else
        return *value ? setenv("NICO_R3D_WORLD_COMPACT", value, 1) : unsetenv("NICO_R3D_WORLD_COMPACT");
#endif
    };
    auto policy = [](bool expected_plain, bool expected_game) {
        R3DSceneBuilder plain, game;
        game.prefer_compact_world();
        game.prefer_compact_world();
        return plain.compact_world() == expected_plain && game.compact_world() == expected_game;
    };
    CHECK(mode("0") == 0 && policy(false, false));
    CHECK(mode("1") == 0 && policy(true, true));
    CHECK(mode("unknown") == 0 && policy(false, false));
    CHECK(mode("") == 0 && policy(false, true));
    CHECK(live_options());

    R3DWorldTracker reference, compact;
    CHECK(mode("0") == 0);  // Changing the environment after construction has no effect.
    compact.prefer_compact_history();
    CHECK(mode("") == 0);
    CHECK(!reference.compact_history() && compact.compact_history());

    bool tracked = false, faded = false, ground = false, actor = false;
    for (unsigned f = 0; f < 22; ++f) {
        std::vector<std::vector<R3DInstance>> lists(2);
        R3DScene a;
        a.frame = f * 2 + (f >= 10 ? 125 : 0);
        a.viewports.resize(2);
        auto& view = a.viewports[1];
        // 64 of 127 distinct scenery keys survive the first expansion.
        // Keep the shot continuous so the distant additions have to fade.
        const unsigned count = f == 12 ? 2 : f == 0 ? 65 : f == 5 ? 40 : 129;
        view.opaque_count = 3 * count;
        view.trans_first = view.opaque_count;
        view.trans_count = view.back_count = 3 * count;
        a.vertices.resize(6 * count);
        a.backs.resize(3 * count);
        for (unsigned i = 0; i < count; ++i) {
            R3DInstance in{};
            in.key = (i == 0 ? 0u : i == 1 ? ~0u : i) ^ (f >= 3 ? 0x10000u : 0);
            if (i == 80) --in.key;   // a repeated instance key keeps the last placement
            in.model_end = i % 53 + (f >= 14 ? 200u : 0);
            in.axes[0] = i == 1 ? -1.f : 1.f;
            in.axes[4] = in.axes[8] = 1;
            in.origin[0] = float(i * 5) - float(f) - (f >= 8 ? 375.f : 0.f);
            in.origin[2] = -40;
            in.polygons = 10;
            in.opaque[0] = in.trans[0] = in.back[0] = 3 * i;
            in.opaque[1] = in.trans[1] = in.back[1] = 3 * (i + 1);
            lists[1].push_back(in);
            for (unsigned j = 0; j < 3; ++j) {
                auto& vertex = a.vertices[3 * i + j];
                vertex.pos[0] = float(i + j);
                vertex.pos[1] = -17;
                vertex.pos[2] = -float(i % 8);
                vertex.nrm[1] = 1;
                vertex.flags = 5;
            }
        }
        R3DScene b = a;
        const bool ok = reference.track(lists, a);
        reference.prefer_compact_history();  // Too late, including after a cut.
        CHECK(!reference.compact_history());
        compact.prefer_compact_history();    // Repeated setup must preserve history.
        CHECK(compact.track(lists, b) == ok);
        tracked |= ok;
        for (size_t i = 0; i < a.viewports.size(); ++i) {
            const auto& x = a.viewports[i];
            const auto& y = b.viewports[i];
            CHECK(x.world == y.world);
            CHECK(!std::memcmp(x.world_axes, y.world_axes, sizeof(x.world_axes)));
            CHECK(!std::memcmp(x.camera, y.camera, sizeof(x.camera)));
            CHECK(!std::memcmp(&x.ground, &y.ground, sizeof(float)));
            CHECK(!std::memcmp(&x.scenery_far, &y.scenery_far, sizeof(float)));
        }
        CHECK(view.world == (f != 12));
        ground |= view.ground == -17;
        for (size_t i = 0; i < a.vertices.size(); ++i) {
            CHECK(a.vertices[i].flags == b.vertices[i].flags);
            actor |= (a.vertices[i].flags & R3D_ACTOR) != 0;
            faded |= (a.vertices[i].flags >> R3D_FADE_IN_SHIFT) != 0;
        }
        for (size_t i = 0; i < a.backs.size(); ++i) CHECK(a.backs[i].flags == b.backs[i].flags);
    }
    CHECK(tracked);
    CHECK(ground);
    CHECK(faded);
    CHECK(actor);
    return 0;
}

// A tile drawn eighty times over under a camera that goes on leaves thousands
// of places behind: both trackers keep the same of them, also as the frames
// are numbered again from farther back, or skipped
static int world_places() {
    R3DWorldTracker reference, compact;
    compact.prefer_compact_history();
    CHECK(!reference.compact_history() && compact.compact_history());
    uint32_t seed = 7;
    auto some = [&](float most) { return most * float((seed = seed * 1664525u + 1013904223u) >> 16) / 65536.0f; };
    unsigned faded = 0;
    for (unsigned f = 0; f < 420; ++f) {
        std::vector<std::vector<R3DInstance>> lists(1);
        R3DScene a;
        a.frame = f < 200 ? 1000 + f : f < 300 ? 1000 + f - 60 : f < 360 ? 1000 + f + 30 : 5000 + 3 * f;
        a.viewports.resize(1);
        auto& view = a.viewports[0];
        const float along = 7.3f * float(f);
        auto add = [&](uint32_t model, uint32_t key, float x, float y, float z) {
            R3DInstance in{};
            in.key = key, in.model_end = model, in.polygons = 10;
            in.axes[0] = in.axes[4] = in.axes[8] = 1;
            in.origin[0] = x, in.origin[1] = y, in.origin[2] = z;
            const uint32_t first = uint32_t(a.vertices.size());
            in.opaque[0] = first, in.opaque[1] = first + 3;
            for (unsigned j = 0; j < 3; ++j) {
                auto& v = a.vertices.emplace_back();
                v.pos[0] = x + float(j), v.pos[1] = y, v.pos[2] = z;
                v.nrm[1] = 1;
            }
            lists[0].push_back(in);
        };
        // (buildings that stand still, seen or not; the tiles go with the camera, and some jump)
        for (unsigned i = 0; i < 120; ++i)
            if ((i + f / 9) % 7) add(100 + i % 50, 1000 + i, float(i % 12) * 90 - 500, 0, 25.0f * float(i) + along - 2500);
        for (unsigned i = 0; i < 81 && (f < 240 || f > 250); ++i)
            add(9, 5000 + i + (f % 50 == 0 ? 500 : 0), float(i % 9) * 100 - 400 + some(f % 3 ? 1.0f : 9.0f), -20, float(i / 9) * -100 + some(6));
        view.opaque_count = uint32_t(a.vertices.size());
        R3DScene b = a;
        CHECK(reference.track(lists, a) == compact.track(lists, b));
        CHECK(!std::memcmp(a.viewports[0].camera, b.viewports[0].camera, sizeof(view.camera)));
        for (size_t i = 0; i < a.vertices.size(); ++i) {
            CHECK(a.vertices[i].flags == b.vertices[i].flags);
            faded += (a.vertices[i].flags >> R3D_FADE_IN_SHIFT) != 0;
        }
    }
    CHECK(faded > 100);
    return 0;
}

static int scene_policy() {
    const char* links = "NICO_R3D_FAST_LINKS";
    CHECK(!emit_policy("", links));
    const char* triples = "NICO_R3D_LINK_TRIPLES";
    CHECK(!emit_policy("") && !emit_policy("", triples));
    R3DSceneBuilder plain, game;
    CHECK(!plain.direct_emit() && !plain.batch_triangles());
    CHECK(!emit_policy("0") && !emit_policy("1", triples));
    CHECK(!emit_policy("0", links));
    R3DSceneBuilder staged;
    CHECK(!staged.direct_emit() && staged.batch_triangles());
    CHECK(!emit_policy("1") && !emit_policy("0", triples));
    CHECK(!emit_policy("1", links));
    R3DSceneBuilder corners;
    CHECK(corners.direct_emit() && !corners.batch_triangles());
    CHECK(!emit_policy("unknown") && !emit_policy("unknown", triples));
    CHECK(!emit_policy("unknown", links));
    R3DSceneBuilder invalid;
    CHECK(!emit_policy("", links));
    CHECK(!emit_policy("") && !emit_policy("", triples));
    for (auto* b : {&game, &staged, &corners, &invalid}) {
        b->prefer_direct_emit();
        b->prefer_batch_triangles();
        b->prefer_fast_links();
        b->prefer_direct_emit();
        b->prefer_batch_triangles();
        b->prefer_fast_links();
    }
    CHECK(game.fast_links() && !plain.fast_links() && !staged.fast_links());
    CHECK(corners.fast_links() && !invalid.fast_links());
    CHECK(game.direct_emit() && game.batch_triangles());
    CHECK(!plain.direct_emit() && !plain.batch_triangles());
    CHECK(!staged.direct_emit() && staged.batch_triangles());
    CHECK(corners.direct_emit() && !corners.batch_triangles());
    CHECK(!invalid.direct_emit() && !invalid.batch_triangles());
    return 0;
}

static int scenery_links() {
    R3DScene s;
    s.viewports.emplace_back();
    s.viewports[0].world = true;
    s.viewports[0].node = 1;
    s.viewports[0].world_axes[0] = s.viewports[0].world_axes[4] = s.viewports[0].world_axes[8] = 1;
    std::vector<std::vector<R3DInstance>> lists(1);
    R3DInstance prop{};
    prop.start = model3_mesh::first_vrom;
    prop.origin[2] = -50;
    prop.axes[2] = -1;
    prop.axes[4] = prop.axes[6] = 1;
    SceneryLinks links;
    auto advance = [&](bool tracked = true) {
        ++s.frame;
        s.viewports[0].camera[0] += 2;
        for (auto& list : lists)
            for (auto& in : list) in.origin[0] -= 2;
        links.update(s, lists, tracked);
    };
    auto step = [&](uint32_t key, bool tracked = true, bool twice = false) {
        prop.origin[0] = -s.viewports[0].camera[0];
        prop.key = key;
        lists[0] = {prop};
        if (twice) lists[0].push_back(prop);
        advance(tracked);
        return links(key);
    };
    CHECK(step(1, false) == 1);
    CHECK(step(2) == 1 && links(400) == 400);
    CHECK(step(3) == 2);
    prop.origin[1] += 2;   // farther than it may move in a frame
    CHECK(step(4) == 4);
    prop.axes[2] = 1;      // turned round
    prop.axes[6] = -1;
    CHECK(step(5) == 5);
    CHECK(step(6, true, true) == 5 && step(7) == 6);
    ++s.frame;             // the worker missed one
    CHECK(step(80) == 7);
    s.frame += 4;          // ... or too many
    CHECK(step(8) == 8);
    CHECK(step(9, false) == 9);
    ++s.viewports[0].node;
    CHECK(step(10) == 10);
    s.viewports[0].world = false;
    CHECK(step(11) == 11);
    s.viewports[0].world = true;
    CHECK(step(12) == 12 && step(13) == 12);
    prop.start = 42;       // a model of the board's own memory
    prop.polygons = 8;
    CHECK(step(14) == 14 && step(15) == 14);
    prop.polygons = 9;
    CHECK(step(16) == 16);

    // Copies that stand still and swap their keys
    auto at = [&](uint32_t key, float x, float y) {
        R3DInstance in = prop;
        in.key = key, in.origin[0] = x - s.viewports[0].camera[0], in.origin[1] = y;
        return in;
    };
    lists[0] = {at(20, 0, 0), at(21, 5, 0), at(22, 9, 0)};
    advance();
    lists[0] = {at(21, 0, 0), at(23, 5, 0), at(22, 9, 0)};
    advance();
    CHECK(links(21) == 20 && links(23) == 21 && links(22) == 22);

    // In a viewport beside the world, or going to it from the world's own
    s.viewports.emplace_back();
    s.viewports[1].build_index = 1;
    s.viewports[1].priority = s.viewports[0].priority;
    lists.resize(2);
    lists[0] = {at(30, 5, 0)};
    lists[1] = {at(31, 0, 0)};
    advance();
    lists[0].clear();
    lists[1] = {at(32, 0, 0), at(33, 5, 0)};
    advance();
    CHECK(links(32) == 31 && links(33) == 30);
    s.viewports[1].priority = s.viewports[0].priority + 1;   // the HUD's
    lists[1] = {at(34, 0, 0), at(35, 5, 0)};
    advance();
    CHECK(links(34) == 34 && links(35) == 35);
    lists[1].clear();

    // One that moves: the nearest that nobody else is, if there is no doubt
    links.set_reach(10);
    lists[0] = {at(40, 0, 0), at(41, 30, 0), at(42, 50, 0)};
    advance();
    lists[0] = {at(43, 3, 0), at(41, 33, 0), at(44, 80, 0)};
    advance();
    CHECK(links(43) == 40 && links(41) == 41 && links(44) == 44);
    lists[0] = {at(45, 7, 0), at(41, 9, 0)};
    advance();
    CHECK(links(45) == 43 && links(41) == 41);
    lists[0] = {at(46, 8, 0)};
    advance();
    CHECK(links(46) == 46);   // it can be either
    // ... and as much farther as it had frames to do it in
    lists[0] = {at(50, 0, 0)};
    advance();
    lists[0] = {at(51, 8, 0)};
    advance();
    CHECK(links(51) == 51);
    lists[0] = {at(52, 16, 0)};
    ++s.frame;
    advance();
    CHECK(links(52) == 51);
    return 0;
}

static int placement_basis() {
    using model3_world::PlacementBasis;
    model3_mesh::DrawList draws;
    R3DViewport view{};
    view.build_index = 0;
    view.world_axes[0] = view.world_axes[4] = view.world_axes[8] = 1;
    view.camera[0] = 12;
    float camera[3] = {7, 0, 0};
    model3_mesh::Draw aligned{};
    aligned.mesh = aligned.viewport = 0;
    aligned.matrix[0] = 0.9999f;
    aligned.matrix[5] = aligned.matrix[10] = 1;
    aligned.matrix[8] = 0.0001f;
    draws.draws.assign(8, aligned);
    draws.draws.back().viewport = 1;
    CHECK(!PlacementBasis(draws, camera, view).calibrated);
    draws.draws.back().viewport = 0;
    auto other = aligned;
    other.matrix[8] = -0.0001f;
    draws.draws.push_back(other);
    PlacementBasis basis(draws, camera, view);
    CHECK(basis.calibrated);
    R3DInstance item{};
    item.origin[0] = 2.5f;
    item.origin[2] = 25000;
    model3_world::PlacementSample p{};
    basis.measure(aligned, item, p);
    CHECK(std::abs(p.xyz[0] - 7) < 0.001f && std::abs(p.xyz[2] - 25000) < 0.01f);
    CHECK(std::abs(p.axes[6]) < 0.00001f && std::abs(p.scale[0] - 1) < 0.00001f);
    const auto* m = basis.display;
    CHECK(std::abs(m[0]*p.xyz[0] + m[6]*p.xyz[2] + m[9] - 14.5f) < 0.001f);
    draws.draws.insert(draws.draws.end(), 7, other);
    CHECK(!PlacementBasis(draws, camera, view).calibrated);

    // A small tracker rotation can miss a unanimous precise matrix.
    // Sixteen copies of one model cannot recover the camera by themselves.
    view.world_axes[2] = -.005f;
    view.world_axes[6] = .005f;
    std::vector<R3DInstance> items(16);
    draws.draws.assign(items.size(), aligned);
    for (unsigned i=0; i<items.size(); ++i) {
        draws.draws[i].instance = i;
        items[i].start = 0x120000;
        items[i].model_end = 0x130000;
    }
    CHECK(!PlacementBasis(draws, camera, view, items).calibrated);
    for (unsigned i=0; i<8; ++i) items[i].start += i;
    CHECK(!PlacementBasis(draws, camera, view).calibrated);
    PlacementBasis recovered(draws,camera,view,items);
    CHECK(recovered.calibrated);
    recovered.measure(aligned, item, p);
    CHECK(std::abs(p.xyz[0] - 7) < .001f && std::abs(p.xyz[2] - 25000) < .01f);
    // Duplicate votes, a split vote, and a 50:50 tie.
    draws.draws.back().matrix[8] = -.0001f;
    CHECK(!PlacementBasis(draws, camera, view, items).calibrated);
    for (unsigned i=8; i<16; ++i) {
        items[i].start += i;
        draws.draws[i].matrix[8] = -.0001f;
    }
    CHECK(!PlacementBasis(draws, camera, view, items).calibrated);
    draws.draws.back().viewport = 1;
    CHECK(PlacementBasis(draws, camera, view, items).calibrated);
    view.world_axes[2] = -.02f;
    CHECK(!PlacementBasis(draws, camera, view, items).calibrated);
    return 0;
}

int main() {
    if (placement_basis()) return 1;
    if (scene_policy()) return 1;
    if (policy("off", Mode::Off, false) || policy("check", Mode::Check, true) ||
        policy("replay", Mode::Replay, true) || policy("unknown", Mode::Off, false) ||
        policy("", Mode::Replay, false)) return 1;
    for (bool alpha : {false, true})
        for (bool backs : {false, true})
            if (copies(alpha, backs)) return 1;
    if (resident_codes(false) || resident_codes(true)) return 1;
    if (borrowed_corners() || viewports() || boundaries()) return 1;
    if (motion_policy("0", false, false) || motion_policy("1", true, true) ||
        motion_policy("unknown", false, false) || motion_policy("", false, true)) return 1;
    if (scenery_links() || world_history() || world_places()) return 1;
    std::puts("model3 meshes: ok");
    return 0;
}
