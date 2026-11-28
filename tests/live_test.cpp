// A game running inside the engine (nico::Live, frame/source.h; the Model 3's
// is model3/live_source.cpp), without the game's ROM or a window: the game's
// own emulator and the engine's part of it are linked as they are, a game
// that only says it started stands where the one that starts the real game
// goes (games/<game>/live_game.cpp), and what a running game publishes (the
// memory of the Real3D as it closes a frame, the 2D layers of a vblank, its
// texture memory) is written here by hand. What is checked is what the
// viewer relies on: a frame comes when the game has something new and only
// then, it holds what the game published, and nothing is copied that did not
// change.
//
// The game itself running needs the ROM and a screen: that is tried by hand
// (docs/LIVE.md).
//
// Compiled once for each game that can run, inside that game's namespace
// (CMakeLists.txt, nico_model3_live).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "../common/fnv1a.h"
#include "game_packs.h"
#include "game_scene.h"
#include "image_io.h"
#include "live_game.h"
#ifdef NICO_GAME_TABLE
#include "nico_game_api.h"
#endif
#include "nico_frame.h"
#include "r3d_scene.h"
#include "real3d_memory.h"
#include "runtime.h"
#include "source.h"
#include "tilegen.h"

std::unique_ptr<nico::Live> make_live();

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

// ---- The game in the test's hands: it starts no thread ----
static int g_starts = 0, g_stops = 0, g_holds = 0, g_lets_go = 0, g_keys_given = 0, g_keys_taken = 0;
static nico::Devices* g_devices_given = nullptr;
static int g_devices_calls = 0;
static bool g_shown = true;

namespace game {
bool live_start(const std::string& data_dir, const std::string&, std::string& error) {
    if (data_dir == "no_rom") {
        error = "no ROM in " + data_dir;
        return false;
    }
    g_starts++;
    return true;
}
void live_hold(bool on) { (on ? g_holds : g_lets_go)++; }
bool live_shown() { return g_shown; }
void live_devices(nico::Devices* all) {
    g_devices_given = all;
    g_devices_calls++;
}
// (the real one tells the game's builder what the settings say: live_game.h)
static int g_before_builds = 0;
static float g_built_wide = 0;
nico::Lighting g_built_lit;
void live_before_build(R3DSceneBuilder&, float wide, nico::Lighting lit) { g_before_builds++, g_built_wide = wide, g_built_lit = lit; }
// (... and reads what the builder made of the frame: how many views, here)
static int g_after_builds = 0;
static size_t g_built_views = 0;
void live_after_build(const R3DScene& scene) {
    g_after_builds++;
    // (after its own build, and before the next one's)
    if (g_after_builds == g_before_builds) g_built_views = scene.viewports.size();
}
// (whether the game's skies are drawn anew: a player's choice)
static bool g_skies = false;
int g_builders = 0;   // (live_builder: once, when the game starts)
void live_builder(R3DSceneBuilder&, TexturePack&) { g_builders++; }
bool live_skies() { return g_skies; }
// (what the game placed by itself: one cone, and its table's words)
std::vector<nico::WorldObject> live_objects() {
    nico::WorldObject o;
    o.kind = "CONE", o.type = 7, o.place[0] = 1, o.track = 12, o.shown = true;
    return {o};
}
std::string live_report(const std::vector<uint32_t>&) { return "O 0 7 12\n"; }
// (the guns' sights: player 2's, a quarter across)
std::vector<nico::Sight> live_sights() {
    nico::Sight s;
    s.x = 0.25f, s.player = 1;
    return {s};
}
// (the mouse: where it was said to point when the controls were given, or nowhere)
static bool g_pointed = false;
static float g_pointer[2] = {0, 0};
void live_controls(const std::function<bool(int)>* held, const float* pointer) {
    (held && (*held)('5') ? g_keys_given : g_keys_taken)++;
    g_pointed = pointer != nullptr;
    if (pointer) g_pointer[0] = pointer[0], g_pointer[1] = pointer[1];
}
std::vector<std::string> live_keys() { return {"5: coin"}; }
static int g_loud = 5;
std::vector<nico::Setting> live_settings() {
    nico::Setting s;
    s.id = "volume", s.group = "Sound", s.label = "Sound", s.kind = nico::Setting::Kind::Level, s.value = g_loud, s.initial = 5, s.most = 10;
    return {s};
}
bool live_set(const std::string& id, int value) {
    if (id != "volume" || value < 0 || value > 10) return false;
    g_loud = value;
    return true;
}
// A page of its own once it has the devices: a row, and what it was last asked
static nico::Ask g_asked;
static int g_menu_reads = 0;
std::vector<std::string> live_pages() { return g_devices_given ? std::vector<std::string>{"Wheel"} : std::vector<std::string>{}; }
std::vector<nico::Row> live_rows(int page) {
    nico::Row r;
    r.label = "STEERING", r.value = "AXIS " + std::to_string(page);
    return {r};
}
nico::Prompt live_prompt() {
    nico::Prompt p;
    p.on = g_asked.what == nico::Ask::What::Change && g_asked.by != 0;
    p.title = "STEERING";
    return p;
}
void live_ask(const nico::Ask& what) { g_asked = what; }
std::vector<nico::Menu::Key> live_in_menu(bool in_front) {
    g_menu_reads++;
    return in_front ? std::vector<nico::Menu::Key>{nico::Menu::Key::Down} : std::vector<nico::Menu::Key>{};
}
void live_stop() { g_stops++; }
}   // namespace game

#ifdef NICO_GAME_TABLE
// A game that gives its table (api/nico_game_api.h, version 2 on): the same
// game, through plain C. Played with no module of the engine's (the host's
// own are tried by tests/game_table_test.cpp): the keys reach it through the
// host, as a game reads them
namespace table {
static const NicoHost* g_host = nullptr;
static int start(const NicoHost* host, char* error, size_t size) {
    std::string why;
    if (!game::live_start(host->data_dir, host->save_dir, why)) {
        snprintf(error, size, "%s", why.c_str());
        return 0;
    }
    g_host = host;
    return 1;
}
static void hold(int on) { game::live_hold(on != 0); }
static int shown() { return game::live_shown(); }
static void stop() { game::live_stop(); }
static void controls(const NicoControls* now) {
    const std::function<bool(int)> keys = [](int vk) { return g_host->key_down(g_host->self, vk) != 0; };
    game::live_controls(now->keys_held ? &keys : nullptr, nullptr);
}
static size_t key_help(const char** lines, size_t most) {
    if (most) lines[0] = "5: coin";
    return 1;
}
static std::string g_id, g_group, g_label;   // (the setting's words, as long as the call)
static size_t setting_count() { return game::live_settings().size(); }
static int setting(size_t index, NicoSetting* out) {
    const std::vector<nico::Setting> all = game::live_settings();
    if (index >= all.size()) return 0;
    const nico::Setting& s = all[index];
    g_id = s.id, g_group = s.group, g_label = s.label;
    *out = NicoSetting{};
    out->id = g_id.c_str(), out->group = g_group.c_str(), out->label = g_label.c_str();
    out->kind = NICO_SETTING_LEVEL;
    out->value = s.value, out->least = s.least, out->most = s.most, out->step = s.step, out->initial = s.initial;
    out->hint = out->unit = "";
    return 1;
}
static int set(const char* id, int value) { return game::live_set(id, value); }
static const NicoGameInfo INFO = {NICO_GAME_API_VERSION, "Made Up", "test", "", "", "model3"};
static const NicoGame TABLE = {&INFO, start, hold, shown, stop, 0, controls, nullptr, key_help, setting_count, setting, set, nullptr, nullptr, nullptr, nullptr};
}   // namespace table
extern "C" const NicoGame* nico_game_entry(void) { return &table::TABLE; }
#endif

// Devices with nothing plugged in
class NoDevices final : public nico::Devices {
public:
    const nico::Pad& pad(int) const override { return none_; }
    void rumble(int, float, float, int) override {}
    void rumble_triggers(int, float, float, int) override {}
    bool joysticks(nico::Joysticks*) override { return false; }

private:
    nico::Pad none_;
};

// What the game's thread does as it closes a frame, and at each vblank
static void publish(std::shared_ptr<const R3DFrameState> state) {
    std::lock_guard<std::mutex> lock(g_r3d_mutex);
    g_r3d_latest = std::move(state);
}
static void vblank(uint64_t frame, uint8_t fill) {
    std::lock_guard<std::mutex> lock(g_video_mutex);
    g_video_vram.assign(TILEGEN_SIZE, fill);
    g_video_frame = frame;
}

int live_test_main() {
    std::unique_ptr<nico::Live> live = make_live();
    CHECK(live != nullptr);
    if (!live) return 1;
    CHECK(live->keys().size() == 1 && live->keys()[0] == "5: coin");
    // What a player may set of the game is the game's to say, before it starts too
    CHECK(live->settings().size() == 1 && live->settings()[0].id == "volume" && live->settings()[0].value == 5);
    CHECK(live->set("volume", 8) && live->settings()[0].value == 8 && !live->set("volume", 11) && !live->set("music", 3) && live->settings()[0].value == 8);
    const std::function<bool(int)> held = [](int vk) { return vk == '5'; };

    // Not started: no frame, and nothing reaches the game but the devices,
    // which a menu's pages of the game's own are about
    nico::Frame f;
    f.number = 42;
    publish(test_frame().state(7));
    CHECK(!live->frame({}, f) && f.number == 42);
    live->hold(true);
    live->controls(&held);
    NoDevices devices;
    CHECK(live->pages().empty());
    live->devices(&devices);
    live->stop();
#ifdef NICO_GAME_TABLE
    CHECK(g_holds == 0 && g_keys_given == 0 && g_stops == 0 && g_devices_calls == 0);   // (the devices are the engine's host's)
#else
    CHECK(g_holds == 0 && g_keys_given == 0 && g_stops == 0 && g_devices_calls == 1 && g_devices_given == &devices);
#endif
    CHECK(live->objects().empty() && live->report().empty() && live->sights().empty());   // (no game: nothing of its memory)
#ifndef NICO_GAME_TABLE
    // Those pages are the game's to say: their names, their rows, its window, what is asked of it and what its devices say to a menu
    CHECK(live->pages() == std::vector<std::string>{"Wheel"});
    CHECK(live->rows(3).size() == 1 && live->rows(3)[0].label == "STEERING" && live->rows(3)[0].value == "AXIS 3");
    CHECK(!live->prompt().on);
    live->ask({nico::Ask::What::Change, 0, 4, -1});
    CHECK((game::g_asked == nico::Ask{nico::Ask::What::Change, 0, 4, -1}) && live->prompt().on && live->prompt().title == "STEERING");
    live->ask({nico::Ask::What::Stop, 0, 0, 0});
    CHECK(!live->prompt().on);
    CHECK(live->in_menu(true) == std::vector<nico::Menu::Key>{nico::Menu::Key::Down} && live->in_menu(false).empty() && game::g_menu_reads == 2);
#else
    // (a table has no pages of the game's own yet)
    CHECK(live->pages().empty() && !live->prompt().on && live->in_menu(true).empty() && game::g_menu_reads == 0);
#endif
    publish(nullptr);

    // A game that cannot start says why, and is still not started
    std::string error;
    CHECK(!live->start("no_rom", "save", error) && error == "no ROM in no_rom" && g_starts == 0 && game::g_builders == 0);
    CHECK(!live->frame({}, f) && f.number == 42);

    // Started, before the game has closed a frame: the 2D layers alone
    // (a game shows its first screens with them), the texture memory as it is
    CHECK(!live->set_texture_pack("live_test_no_such_folder", 64));
    error.clear();
    CHECK(live->start("data", "save", error) && error.empty() && g_starts == 1);
    CHECK(!live->start("data", "save", error) && !error.empty() && g_starts == 1 && game::g_builders == 1);   // (once)
    vblank(3, 0);
    CHECK(live->frame({}, f));
    CHECK(f.number == 0 && f.views.empty() && f.vertices.empty() && f.screen_w == SCREEN_W && f.screen_h == SCREEN_H);
    CHECK(f.behind && f.behind->w == uint32_t(BACK_W) && f.behind->h == uint32_t(SCREEN_H) && f.behind->pixels.size() == size_t(BACK_W) * SCREEN_H);
    CHECK(f.over && f.over->w == uint32_t(SCREEN_W) && f.over->h == uint32_t(SCREEN_H) && f.over->pixels.size() == size_t(SCREEN_W) * SCREEN_H);
    CHECK(f.texels && f.texels->w == 2048 && f.texels->h == 2048 && f.texels->data.size() == size_t(2048) * 2048);
    CHECK(game::g_before_builds == 0);   // (no 3D: nothing was built)
    const nico::Frame first = f;
    // Nothing new: no frame, and the one in hand is left alone
    f.number = 42;
    CHECK(!live->frame({}, f) && f.number == 42 && f.behind == first.behind);

    // The game closes a frame: its 3D, with the layers and the texture memory of before (not copies)
    publish(test_frame().state(4242));
    CHECK(live->frame({}, f));
    CHECK(f.number == 4242 && f.views.size() == 1 && f.models.size() == 2 && f.vertices.size() == 18 && f.polygons == 4);
    CHECK(f.behind == first.behind && f.over == first.over && f.texels == first.texels);
    CHECK(live->take_images().empty());
    CHECK(!live->frame({}, f));
    // (the game was asked how its builder is to be set, once, before the build)
    CHECK(game::g_before_builds == 1);
    // (... and given what the builder made of it, once, after)
    CHECK(game::g_after_builds == 1 && game::g_built_views == 1);
    // What the game placed by itself is the game's to say; a report is its
    // words, then the memory of the frame in hand, as the game wrote it
    CHECK(live->objects().size() == 1 && live->objects()[0].kind == "CONE" && live->objects()[0].track == 12);
#ifdef NICO_GAME_TABLE
    CHECK(live->sights().empty());   // (the sights are the gun module's: this game has none)
#else
    CHECK(live->sights().size() == 1 && live->sights()[0].player == 1 && live->sights()[0].x == 0.25f);
#endif
    {
        const std::string report = live->report();
        CHECK(report.rfind("O 0 7 12\n", 0) == 0 && report.find("frame 4242") != std::string::npos && report.find("model 0x000400") != std::string::npos);
    }
    // The same frame asked for with the texture pack (there is none here): made again
    nico::Frame again;
    CHECK(live->frame(nico::PackUse::all(), again) && again.number == 4242 && again.vertices.size() == 18 && again.behind == first.behind);
    CHECK(!live->frame(nico::PackUse::all(), again));
    CHECK(game::g_before_builds == 2 && game::g_after_builds == 2);   // (each time it is built)
    CHECK(live->frame({}, again) && !live->frame({}, again));
    // ... or for a picture of another width: made again, once
    live->wide(1.5f);
    CHECK(live->frame({}, again) && again.number == 4242 && again.vertices.size() == 18);
    // (nothing of the screen is a HUD's but The Lost World's top rows, which are one while their middle is empty)
    CHECK(again.bands.size() == (strcmp(game::ID, "lw") == 0 ? 1u : 0u));
    CHECK(game::g_built_wide == 1.5f);   // (the game is told how wide, with the builder)
    live->wide(1.5f);
    CHECK(!live->frame({}, again));
    live->wide(1.0f);
    CHECK(live->frame({}, again) && !live->frame({}, again));
    // ... or for a renderer that adds other light: made again, once, and the game is told it with the builder
    CHECK(game::g_built_lit == nico::Lighting{});
    live->lighting({true, true});
    CHECK(live->frame({}, again) && !live->frame({}, again) && game::g_built_lit == (nico::Lighting{true, true}));
    live->lighting({true, true});
    CHECK(!live->frame({}, again));
    live->lighting({});
    CHECK(live->frame({}, again) && game::g_built_lit == nico::Lighting{});

    // A setting of the game's changed: the same frame again, made with it,
    // once. One that was not taken: nothing
    CHECK(live->set("volume", 3) && live->frame({}, again) && again.number == 4242 && again.vertices.size() == 18 && !live->frame({}, again));
    CHECK(!live->set("volume", 11) && !live->set("dust", 1) && !live->frame({}, again));
    CHECK(game::g_before_builds == 8);   // (a build each time one was made: for the pack, twice, for the width, twice, for the light, twice, and this)
    // The game's skies drawn anew or not, a player's choice: the 2D of the
    // same vblank is made again with it said, once, and with nothing set
    // since it stays (there is no sky in this picture: no frame has any)
    CHECK(again.behind == first.behind && !again.skies);
    game::g_skies = true;
    CHECK(live->set("volume", 3) && live->frame({}, again) && again.behind && again.behind != first.behind && !again.skies);
    const auto with_skies = again.behind;
    CHECK(live->set("volume", 3) && live->frame({}, again) && again.behind == with_skies && !live->frame({}, again));
    game::g_skies = false;
    CHECK(live->set("volume", 3) && live->frame({}, again) && again.behind != with_skies && !live->frame({}, again));

    // A vblank with nothing new in 3D (the game draws at half the rate, or
    // only its 2D): new layers, the same 3D
    vblank(4, 0);
    CHECK(live->frame({}, f));
    CHECK(f.number == 4242 && f.vertices.size() == 18 && f.behind && f.behind != first.behind && f.over != first.over && f.texels == first.texels);
    const nico::Frame second = f;

    // The game writes to its texture memory: the frame's is another, with what was written
    std::mt19937 rng(5);
    std::vector<uint16_t> texels(size_t(2048) * 2048);
    for (uint16_t& t : texels) t = uint16_t(rng());
    g_texture_ram.load_all(texels);
    CHECK(live->frame({}, f));
    CHECK(f.texels && f.texels != first.texels && f.texels->data == texels && f.behind == second.behind && f.number == 4242);
    CHECK(first.texels->data != texels);   // (the frame of before keeps its own)
    CHECK(!live->frame({}, f));

    // Another frame of the game, the model moved: another frame here
    publish(test_frame(MODEL + 0x40).state(4243));
    CHECK(live->frame({}, f) && f.number == 4243 && f.models.size() == 2 && f.models[0].id == MODEL + 0x40);
    // The 3D gone (the game back to a screen of 2D alone): a frame with none
    publish(nullptr);
    CHECK(live->frame({}, f) && f.views.empty() && f.vertices.empty() && f.behind == second.behind);

    // While the game has nothing to show (its power-on screens, unseen) there is no frame
    g_shown = false;
    publish(test_frame().state(4250));
    vblank(9, 0);
    f.number = 42;
    CHECK(!live->frame({}, f) && f.number == 42);
    g_shown = true;
    CHECK(live->frame({}, f) && f.number == 4250 && f.behind != second.behind);

#if NICO_GAME_PACKS
    // The pack's letters: a vblank whose layers show one the pack has a
    // drawing of. Asked for with the pack, the frame names it and its cell
    // is left out of the picture; without, the picture is the board's
    {
        namespace fs = std::filesystem;
        const fs::path dir = "live_test_pack";
        std::error_code ignored;
        fs::remove_all(dir, ignored);
        fs::create_directories(dir / "text");
        std::vector<uint8_t> vram(TILEGEN_SIZE, 0);
        auto put = [&](uint32_t at, uint32_t v) { memcpy(&vram[at], &v, 4); };
        put(0x180000 + 0x60, 0x80000000u);          // layer A on, over the 3D image, 4 bits a pixel
        put(0x180000 + 0x20, 1u << 8 | 1u << 12);
        for (int y = 0; y < SCREEN_H; y++) put(0xF7000 + 4 * uint32_t(y), 0xFFFF0000u);
        put(0x100000, 0x8000), put(0x100000 + 0x10 * 4, 0x8000), put(0x100000 + 0x11 * 4, 0x001F);
        memset(&vram[32 * 32], 0x11, 32);                 // pattern 32: all colour 1 (red)
        put(0xF8000 + (5 * 32 + 5) * 4, 0x10u << 16);     // ... in the cell 10, 5
        FILE* glyphs = fopen((dir / "text" / "glyphs.txt").string().c_str(), "w");
        CHECK(glyphs != nullptr);
        if (glyphs) {
            fprintf(glyphs, "%x %016llx 7 1 1 0\n", 32u, (unsigned long long)fnv1a_bytes(&vram[32 * 32], 32));
            fclose(glyphs);
        }
        const std::vector<uint8_t> sheet(size_t(16) * 16 * 4, 255);
        CHECK(png_save((dir / "text" / "atlas.png").string(), 16, 16, sheet.data()));
        CHECK(live->set_texture_pack(dir.string(), 64));
        {
            std::lock_guard<std::mutex> lock(g_video_mutex);
            g_video_vram = vram;
            g_video_frame = 10;
        }
        const size_t cell = size_t(40) * SCREEN_W + 80;
        CHECK(live->frame({}, f) && f.letters.empty() && f.over && f.over->pixels[cell] == 0xFFFF0000u && live->take_images().empty());
        const nico::Frame board = f;
        CHECK(live->frame(nico::PackUse::all(), f) && f.letters.size() == 1 && f.over && f.over != board.over && f.over->pixels[cell] == 0);
        if (f.letters.size() == 1) CHECK(f.letters[0].x == 80 && f.letters[0].y == 40 && f.letters[0].glyph == 7 && f.letters[0].top == 0xFFFF0000u && f.letters[0].edge == 0);
        std::vector<nico::Image> images = live->take_images();
        CHECK(images.size() == 1 && images[0].use == nico::Image::Use::Letters && images[0].w == 16 && images[0].rgba.size() == sheet.size());
        CHECK(!live->frame(nico::PackUse::all(), f));
        // (the next vblank: drawn again with them, the sheet not given again)
        {
            std::lock_guard<std::mutex> lock(g_video_mutex);
            g_video_frame = 11;
        }
        const std::shared_ptr<const nico::Picture> was = f.over;
        CHECK(live->frame(nico::PackUse::all(), f) && f.letters.size() == 1 && f.over != was && live->take_images().empty());
        CHECK(live->frame({}, f) && f.letters.empty() && f.over->pixels[cell] == 0xFFFF0000u);
        // Each half of the pack by itself, the frame made again as what is asked of the pack changes
        CHECK(live->frame({.textures = true}, f) && f.letters.empty() && f.over->pixels[cell] == 0xFFFF0000u && !live->frame({.textures = true}, f));
        CHECK(live->frame({.screen = true}, f) && f.letters.size() == 1 && f.over->pixels[cell] == 0 && !live->frame({.screen = true}, f));
        CHECK(live->frame(nico::PackUse::all(), f) && f.letters.size() == 1);
        fs::remove_all(dir, ignored);
    }
#endif

    // Holding, the devices, the controls and the end reach the game; it ends once
    live->hold(true);
    live->hold(false);
    live->devices(&devices);
#ifndef NICO_GAME_TABLE
    CHECK(g_devices_calls == 2 && g_devices_given == &devices);
#endif
    live->controls(&held);
    CHECK(!game::g_pointed);   // (nobody said where the mouse points)
    live->controls(nullptr);
    CHECK(g_holds == 1 && g_lets_go == 1 && g_keys_given == 1 && g_keys_taken == 1);
#ifdef NICO_GAME_TABLE
    // (where the mouse points is the gun module's, the host's: this game has none)
    live->pointer(0.25f, 1.5f);
    live->controls(&held);
    CHECK(!game::g_pointed && g_keys_given == 2);
    live->stop();
    live->stop();
    CHECK(g_stops == 1);
#else
    // Where the mouse points goes with the controls given next, and only with those
    live->pointer(0.25f, 1.5f);
    live->controls(&held);
    CHECK(game::g_pointed && game::g_pointer[0] == 0.25f && game::g_pointer[1] == 1.5f);
    live->controls(&held);
    CHECK(!game::g_pointed && g_keys_given == 3);
    live->stop();
    live->stop();
    CHECK(g_stops == 1);
    live->devices(nullptr);   // (stopped: the game is not told any more, and its devices are not read for a menu)
    CHECK(g_devices_calls == 2 && live->in_menu(true).empty() && game::g_menu_reads == 2);
#endif
    publish(nullptr);
    if (g_failed) return 1;
    printf("live: a game's frames as it publishes them, its 2D layers, a pack's letters in them and its texture memory all as expected\n");
    return 0;
}
