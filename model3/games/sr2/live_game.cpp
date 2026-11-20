// Sega Rally 2 running inside the engine (live_game.h). The game's emulator
// (its src/runtime and src/audio) is compiled as it is; this file stands
// where the game's own window does (its src/runtime/app.cpp): it starts the
// boards the way that file does for the cabinet's own game. The few things
// the emulator asks of whoever hosts it are in live_host.cpp.
//
// What the game's window adds for the PC is left out: the menus, the saved
// settings, the records and achievements. The game is the cabinet's: a coin
// and START. It is played with the keyboard, a gamepad or a steering wheel
// (live_drive.h).
#include "live_game.h"

#include <windows.h>

#include <mmsystem.h>   // timeBeginPeriod

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "disk_writer.h"
#include "eeprom.h"
#include "game_hooks.h"
#include "inputs.h"
#include "live_drive.h"
#include "live_wheel.h"
#include "options.h"
#include "pack2d.h"
#include "pad_rumble.h"
#include "ppc_rt.h"
#include "r3d_dust.h"
#include "runtime.h"   // (and with it the game's sound: src/audio)

extern Options g_opt;   // live_host.cpp: the cabinet as its EEPROM says

namespace game {

namespace {

// As the game's own load_rom, but a file that is missing is told to the caller
bool rom_file(const char* name, std::vector<uint8_t>& out) { return load_rom(name, out, false) && !out.empty(); }

bool g_timer_set = false;

// (a build for where there is no ROM: CMakeLists.txt)
#ifdef NICO_LIVE_STANDIN
constexpr bool STANDIN = true;
#else
constexpr bool STANDIN = false;
#endif

// The engine's devices (the wheel among them is the game's own code's: live_wheel.h)
nico::Devices* g_devices = nullptr;

Driver g_driver;
// A pad's vibration, as the game's own OPTIONS have it: off, low, medium (as
// it starts) or high, and the motors in the triggers at a share of that
constexpr float VIBRATION[4] = {0.0f, 0.45f, 0.75f, 1.0f};
int g_vibration = 2, g_trigger_percent = 100;
// The sound boards' gains, 0..10: 5 is the cabinet's own
int g_volume = 5, g_music = 5;
// The dust behind the wheels: 0 the arcade's flat fans, 1 the game's own
// program's clouds and stones (its DUST: ENHANCED, as it starts)
int g_dust = 1;
// How far ahead, in metres, the course's spectators, cameramen and signs are
// put in the scene (the game's own program's OBJECT DISTANCE, 250 as it
// starts; the cabinet's is 100: game_hooks.cpp)
int g_objects = 250;
// SELECT COURSE (practice) with the game's own program's fifth card, FOREST,
// the stage the ROM has but no select reaches (on as it starts: game_hooks.cpp)
int g_forest = 1;
// The game's own program's TELEMETRY (EXPERIENCE > EXPERIMENTAL): the player's
// car sent by UDP to this PC, for SimHub, motion rigs and dashboards
// (its runtime/telemetry.h), at the port its settings start with. Off as it starts
int g_telemetry = 0;

// What the hooks of the game's own program read (game_hooks.cpp): as set here
void apply_options() {
    g_opt.object_distance = g_objects;
    g_opt.forest = g_forest != 0;
    g_opt.telemetry = g_telemetry != 0;   // (the socket opens or closes at the next frame)
}

// The settings that are not the driver's own, with where each value is kept
template <class F>
void each_setting(F&& f) {
    using nico::Setting;
    auto level = [](const char* id, const char* group, const char* label, int value, int initial, int most, int step, const char* unit, const char* hint) {
        Setting s;
        s.id = id, s.group = group, s.label = label, s.kind = Setting::Kind::Level, s.value = value, s.initial = initial;
        s.least = 0, s.most = most, s.step = step, s.unit = unit, s.hint = hint;
        return s;
    };
    f(level("volume", "Sound", "Sound", g_volume, 5, 10, 1, "", "The engine, the co-driver and the rest: 5 is as loud as the cabinet"), &g_volume);
    f(level("music", "Sound", "Music", g_music, 5, 10, 1, "", "The music board: 5 is as loud as the cabinet"), &g_music);
    // (on the page of the renderer's extras, render/extras.h: it is one more of the picture's)
    Setting dust;
    dust.id = "dust", dust.group = "Effects", dust.label = "Dust", dust.kind = Setting::Kind::Choice;
    dust.choices = {"Original", "Enhanced"};
    dust.value = g_dust, dust.initial = 1;
    dust.hint = "Clouds that hang over the road and stones from the wheels, or the arcade's flat fans";
    f(std::move(dust), &g_dust);
    Setting objects = level("object_distance", "Effects", "Object distance", g_objects, 250, 250, 50, " m",
                            "How far ahead the spectators, cameramen and signs appear: 100 m is the cabinet's");
    objects.least = 100;
    f(std::move(objects), &g_objects);
    Setting forest;
    forest.id = "forest", forest.group = "Game", forest.label = "Forest", forest.kind = Setting::Kind::Choice;
    forest.choices = {"Off", "On"};
    forest.value = g_forest, forest.initial = 1;
    forest.hint = "A fifth course in practice: the stage the ROM has but no select reaches";
    f(std::move(forest), &g_forest);
    Setting telemetry;
    telemetry.id = "telemetry", telemetry.group = "Game", telemetry.label = "Telemetry", telemetry.kind = Setting::Kind::Choice;
    telemetry.choices = {"Off", "On"};
    telemetry.value = g_telemetry, telemetry.initial = 0;
    telemetry.hint = "The car sent by UDP (port 20777) to SimHub, motion rigs and dashboards";
    f(std::move(telemetry), &g_telemetry);
    Setting vibration;
    vibration.id = "pad_vibration", vibration.group = "Pad", vibration.label = "Vibration", vibration.kind = Setting::Kind::Choice;
    vibration.choices = {"Off", "Low", "Medium", "High"};
    vibration.value = g_vibration, vibration.initial = 2;
    vibration.hint = "What the car feels, on the pad that drives";
    f(std::move(vibration), &g_vibration);
    f(level("pad_trigger_vibration", "Pad", "Trigger vibration", g_trigger_percent, 100, 100, 10, "%",
            "The triggers' own motors, at a share of the vibration's strength"),
      &g_trigger_percent);
}

}   // namespace

bool live_start(const std::string& data_dir, const std::string& save_dir, std::string& error) {
    if (STANDIN) {
        error = "this build has a stand-in where the game's recompiled program goes (NICO_LIVE_STANDIN): it can start no game";
        return false;
    }
    // The ROM, as the game's build left it in its data folder
    g_data_dir = data_dir;
    std::vector<uint8_t> program, samples, dsb_program, dsb_mpeg;
    if (!rom_file("crom.bin", g_crom)) {
        error = "No crom.bin in " + data_dir + ".\nIt is one of the files the game's build extracts from your own ROM (build.bat, or the launcher).";
        return false;
    }
    rom_file("banked_crom.bin", g_banked);
    rom_file("vrom.bin", g_vrom);
    rom_file("drive_program.bin", g_drive_rom);
    rom_file("sound_program.bin", program);
    rom_file("sound_samples.bin", samples);
    rom_file("dsb_program.bin", dsb_program);
    rom_file("dsb_mpeg.bin", dsb_mpeg);
    if (g_drive_rom.empty()) {
        error = "The ROM in " + data_dir + " has no drive_program.bin (epr-21119, the force feedback board).\n"
                "Without it the game stops at FAILED FEEDBACK LEVER INITIALIZE: build the game again from a complete srally2.zip.";
        return false;
    }
    printf("ROM: %s\n", data_dir.c_str());

    // The sound board and the music board, with the game's own defaults (how loud: as set, live_set)
    g_sound.init(std::move(program), std::move(samples), &g_audio);
    if (g_sound.init_dsb(std::move(dsb_program), std::move(dsb_mpeg))) printf("[sound] music board ready\n");
    else printf("[sound] no music board (dsb_program / dsb_mpeg missing)\n");
    g_sound.set_volume(float(g_volume));
    g_sound.set_music_gain(float(g_music));
    apply_options();
    // (the 2D pictures' "when" lines read the game's RAM: FOREST's start screen)
    Pack2D::set_ram_reader([](uint32_t addr) { return rd32(addr); });
    Scsp::set_cubic(g_opt.cubic_samples);
    g_sound.set_rear_boost(g_opt.rear_boost);
    g_audio.set_speakers(AudioStream::Speakers(g_opt.speakers));

    g_ram = static_cast<uint8_t*>(calloc(RAM_SIZE + 8, 1));
    if (!g_ram) {
        error = "no memory for the game";
        return false;
    }
    // The cabinet's memory (operator settings, records): one of the engine's
    // own, so the game's own program keeps the one it has
    CreateDirectoryA(save_dir.c_str(), nullptr);
    g_eeprom.load(save_dir + "/eeprom.bin", false);

    timeBeginPeriod(1);
    g_timer_set = true;
    QueryPerformanceFrequency(&g_qpf);
    QueryPerformanceCounter(&g_start_time);
    g_realtime = true;
    g_audio.start();
    // The cabinet's game from its SEGA logo: nothing held, its attract as it
    // is, the power-on screens gone through unseen and silent
    g_hold = false;
    g_skip_attract = false;
    g_boot_skip = g_fast_idle = !g_opt.show_boot;
    g_sound.set_dsp_enabled(!g_boot_skip);
    g_sound.set_muted(g_boot_skip);
    // The game's code uses the original CPU's stack as memory and nests many
    // calls: it runs on a thread with 512 MB of stack, as in the game
    HANDLE thread = CreateThread(nullptr, 512u << 20, game_thread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread) {
        error = "the game's thread could not be started";
        g_audio.stop();
        return false;
    }
    CloseHandle(thread);
    return true;
}

void live_hold(bool on) { g_hold = on; }

bool live_shown() { return !g_boot_skip; }

// The devices: the pads are the engine's to read, for every game; the wheel
// is read by the game's own code (its src/runtime/wheel.cpp, compiled as it
// is), which is told of the joysticks by the engine's devices
void live_devices(nico::Devices* all) {
    g_devices = all;
    wheel_devices(all);
}

// The cabinet's controls (live_drive.h has what does what), and what the
// car feels back: the game's force feedback goes to the wheel by itself
// (the emulator's runtime.cpp to wheel.cpp) and to the pad that drives as
// vibration, as in the game's own window
void live_controls(const std::function<bool(int)>* held, const float*) {
    const bool driving = held != nullptr;
    const WheelNow wheel = wheel_drive(driving);
    const Drive& d = g_driver.step(held, driving ? g_devices : nullptr, wheel, g_car_select, qpc_seconds());
    Inputs& in = g_inputs;
    in.coin[0] = d.coin[0], in.coin[1] = d.coin[1];
    in.start[0] = d.start[0], in.start[1] = d.start[1];
    in.test = d.test, in.service = d.service;
    in.steer = d.steer, in.accel = d.accel, in.brake = d.brake;
    in.gear = d.gear;
    in.view = d.view, in.handbrake = d.handbrake;
    if (d.press_coin) press_coin();
    if (d.press_start) press_start();
    if (driving) press_update();   // (a pad's coin and START stay down for a moment)
    // What the pad's motors and its triggers feel since they were last taken:
    // the game's own program works it out from the player's car (pad_rumble.cpp)
    const float low = g_pad_motor[0].exchange(0.0f), high = g_pad_motor[1].exchange(0.0f);
    const float left = g_trigger_rumble[0].exchange(0.0f), right = g_trigger_rumble[1].exchange(0.0f);
    const float strength = VIBRATION[std::clamp(g_vibration, 0, 3)], triggers = strength * float(g_trigger_percent) / 100.0f;
    if (d.pad >= 0 && g_devices && strength > 0) {
        if (low > 0.08f || high > 0.08f) g_devices->rumble(d.pad, strength * low, strength * high, 60);
        if (triggers * left > 0.05f || triggers * right > 0.05f) g_devices->rumble_triggers(d.pad, triggers * left, triggers * right, 60);
    }
}

std::vector<std::string> live_keys() {
    std::vector<std::string> lines = g_driver.lines();
    lines.push_back("Wheel: as set up in the options or in the game (save\\wheel.ini)");
    return lines;
}

// The wheel's page of a menu, the only one the game keeps by itself (live_wheel.h)
std::vector<std::string> live_pages() { return wheel_page_on() ? std::vector<std::string>{WHEEL_PAGE} : std::vector<std::string>{}; }

std::vector<nico::Row> live_rows(int page) { return page == 0 ? wheel_page() : std::vector<nico::Row>{}; }

nico::Prompt live_prompt() { return wheel_page_prompt(); }

void live_ask(const nico::Ask& what) {
    if (what.page == 0) wheel_page_ask(what);
}

std::vector<nico::Menu::Key> live_in_menu(bool in_front) { return wheel_in_menu(in_front); }

// (said each time: a snapshot's frame built in between turns the remade dust
// off, game_scene.h. Going from one to the other the builder starts it anew)
// FOREST (its race, by the round the game keeps at 0x22CF48: the course's id
// and 6 times the kind, FOREST's id 1) lit with more ambient light, and its
// road's shadows painted with a grey colour left out where the renderer casts
// the sun's: R3DSceneBuilder::set_forest, as the game's own window tells it
void live_before_build(R3DSceneBuilder& b, float, nico::Lighting lit) {
    r3d_set_sr2_dust(g_dust != 0);
    const uint32_t round = rd32(0x22CF48);
    b.set_forest(round < 18 && round % 6 == 1, lit.sun, lit.shadows);
}

// SELECT COURSE's FOREST card, as the game's own window has it (its app.cpp):
// a copy of DESERT's card in VROM no one uses (game_hooks.cpp), with the
// picture and the name band of the game's res/forest/card.png, its PROTOTYPE
// badge over it
void live_builder(R3DSceneBuilder& b, TexturePack& pictures) {
    b.set_own_models(SR2_OWN_VROM);
    b.set_own_pictures(&pictures);
    b.own_texture(0x04F00100, {"res/forest/card.png", 0.0f, 2.0f / 3.0f, true, "res/forest/prototype.png"});
    b.own_texture(0x02F80100, {"res/forest/card.png", 2.0f / 3.0f, 1.0f, true, "res/forest/prototype.png"});
}
void live_after_build(const R3DScene&) {}
bool live_skies() { return false; }

// The sound first, then the keyboard's page and the pad's, its vibration before its buttons
std::vector<nico::Setting> live_settings() {
    std::vector<nico::Setting> out, pad;
    each_setting([&](nico::Setting s, const int*) { (s.group == "Pad" ? pad : out).push_back(std::move(s)); });
    for (nico::Setting& s : g_driver.settings()) {
        if (s.group == "Pad" && !pad.empty()) {
            for (nico::Setting& p : pad) out.push_back(std::move(p));
            pad.clear();
        }
        out.push_back(std::move(s));
    }
    return out;
}

bool live_set(const std::string& id, int value) {
    if (g_driver.set(id, value)) return true;
    bool done = false;
    each_setting([&](const nico::Setting& s, int* where) {
        if (s.id != id || !s.takes(value)) return;
        *where = value;
        done = true;
        if (id == "volume") g_sound.set_volume(float(value));
        if (id == "music") g_sound.set_music_gain(float(value));
    });
    if (done) apply_options();   // (the game thread's next frame)
    return done;
}

void live_stop() {
    // (the game's thread cannot be unwound: it parks itself at its next frame)
    g_quit = true;
    for (int i = 0; i < 100 && !g_parked; i++) Sleep(10);
    live_devices(nullptr);   // (the wheel let go, its motor with it)
    g_audio.stop();
    disk_flush();   // the cabinet's memory, if the game wrote to it
    if (g_timer_set) timeEndPeriod(1);
    g_timer_set = false;
}

}   // namespace game
