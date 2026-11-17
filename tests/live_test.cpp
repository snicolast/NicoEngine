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
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "live_game.h"
#include "nico_frame.h"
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
void live_controls(const std::function<bool(int)>* held) { (held && (*held)('5') ? g_keys_given : g_keys_taken)++; }
std::vector<std::string> live_keys() { return {"5: coin"}; }
void live_stop() { g_stops++; }
}   // namespace game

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
    const std::function<bool(int)> held = [](int vk) { return vk == '5'; };

    // Not started: no frame, and nothing reaches the game
    nico::Frame f;
    f.number = 42;
    publish(test_frame().state(7));
    CHECK(!live->frame(false, f) && f.number == 42);
    live->hold(true);
    live->controls(&held);
    NoDevices devices;
    live->devices(&devices);
    live->stop();
    CHECK(g_holds == 0 && g_keys_given == 0 && g_stops == 0 && g_devices_calls == 0);
    publish(nullptr);

    // A game that cannot start says why, and is still not started
    std::string error;
    CHECK(!live->start("no_rom", "save", error) && error == "no ROM in no_rom" && g_starts == 0);
    CHECK(!live->frame(false, f) && f.number == 42);

    // Started, before the game has closed a frame: the 2D layers alone
    // (a game shows its first screens with them), the texture memory as it is
    CHECK(!live->set_texture_pack("live_test_no_such_folder", 64));
    error.clear();
    CHECK(live->start("data", "save", error) && error.empty() && g_starts == 1);
    CHECK(!live->start("data", "save", error) && !error.empty() && g_starts == 1);   // (once)
    vblank(3, 0);
    CHECK(live->frame(false, f));
    CHECK(f.number == 0 && f.views.empty() && f.vertices.empty() && f.screen_w == SCREEN_W && f.screen_h == SCREEN_H);
    CHECK(f.behind && f.behind->w == uint32_t(BACK_W) && f.behind->h == uint32_t(SCREEN_H) && f.behind->pixels.size() == size_t(BACK_W) * SCREEN_H);
    CHECK(f.over && f.over->w == uint32_t(SCREEN_W) && f.over->h == uint32_t(SCREEN_H) && f.over->pixels.size() == size_t(SCREEN_W) * SCREEN_H);
    CHECK(f.texels && f.texels->w == 2048 && f.texels->h == 2048 && f.texels->data.size() == size_t(2048) * 2048);
    const nico::Frame first = f;
    // Nothing new: no frame, and the one in hand is left alone
    f.number = 42;
    CHECK(!live->frame(false, f) && f.number == 42 && f.behind == first.behind);

    // The game closes a frame: its 3D, with the layers and the texture memory of before (not copies)
    publish(test_frame().state(4242));
    CHECK(live->frame(false, f));
    CHECK(f.number == 4242 && f.views.size() == 1 && f.models.size() == 2 && f.vertices.size() == 18 && f.polygons == 4);
    CHECK(f.behind == first.behind && f.over == first.over && f.texels == first.texels);
    CHECK(live->take_images().empty());
    CHECK(!live->frame(false, f));
    // The same frame asked for with the texture pack (there is none here): made again
    nico::Frame again;
    CHECK(live->frame(true, again) && again.number == 4242 && again.vertices.size() == 18 && again.behind == first.behind);
    CHECK(!live->frame(true, again));
    CHECK(live->frame(false, again) && !live->frame(false, again));
    // ... or for a picture of another width: made again, once
    live->wide(1.5f);
    CHECK(live->frame(false, again) && again.number == 4242 && again.vertices.size() == 18 && again.bands.empty());
    live->wide(1.5f);
    CHECK(!live->frame(false, again));
    live->wide(1.0f);
    CHECK(live->frame(false, again) && !live->frame(false, again));

    // A vblank with nothing new in 3D (the game draws at half the rate, or
    // only its 2D): new layers, the same 3D
    vblank(4, 0);
    CHECK(live->frame(false, f));
    CHECK(f.number == 4242 && f.vertices.size() == 18 && f.behind && f.behind != first.behind && f.over != first.over && f.texels == first.texels);
    const nico::Frame second = f;

    // The game writes to its texture memory: the frame's is another, with what was written
    std::mt19937 rng(5);
    std::vector<uint16_t> texels(size_t(2048) * 2048);
    for (uint16_t& t : texels) t = uint16_t(rng());
    g_texture_ram.load_all(texels);
    CHECK(live->frame(false, f));
    CHECK(f.texels && f.texels != first.texels && f.texels->data == texels && f.behind == second.behind && f.number == 4242);
    CHECK(first.texels->data != texels);   // (the frame of before keeps its own)
    CHECK(!live->frame(false, f));

    // Another frame of the game, the model moved: another frame here
    publish(test_frame(MODEL + 0x40).state(4243));
    CHECK(live->frame(false, f) && f.number == 4243 && f.models.size() == 2 && f.models[0].id == MODEL + 0x40);
    // The 3D gone (the game back to a screen of 2D alone): a frame with none
    publish(nullptr);
    CHECK(live->frame(false, f) && f.views.empty() && f.vertices.empty() && f.behind == second.behind);

    // While the game has nothing to show (its power-on screens, unseen) there is no frame
    g_shown = false;
    publish(test_frame().state(4250));
    vblank(9, 0);
    f.number = 42;
    CHECK(!live->frame(false, f) && f.number == 42);
    g_shown = true;
    CHECK(live->frame(false, f) && f.number == 4250 && f.behind != second.behind);

    // Holding, the devices, the controls and the end reach the game; it ends once
    live->hold(true);
    live->hold(false);
    live->devices(&devices);
    CHECK(g_devices_calls == 1 && g_devices_given == &devices);
    live->controls(&held);
    live->controls(nullptr);
    CHECK(g_holds == 1 && g_lets_go == 1 && g_keys_given == 1 && g_keys_taken == 1);
    live->stop();
    live->stop();
    CHECK(g_stops == 1);
    live->devices(nullptr);   // (stopped: the game is not told any more)
    CHECK(g_devices_calls == 1);
    publish(nullptr);
    if (g_failed) return 1;
    printf("live: a game's frames as it publishes them, its 2D layers and its texture memory all as expected\n");
    return 0;
}
