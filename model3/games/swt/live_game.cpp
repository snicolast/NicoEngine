// Star Wars Trilogy running inside the engine (live_game.h). The game's
// emulator (its src/runtime and src/audio) is compiled as it is; this file
// stands where the game's own window does (its src/runtime/app.cpp): it
// starts the boards the way that file does for the cabinet's own game. The
// few things the emulator asks of whoever hosts it are in live_host.cpp.
//
// What the game's window adds for the PC is left out: the menus, the saved
// settings, the records and achievements, the mission select of its own. The
// game is the cabinet's: a coin and START. It is played with the keyboard,
// the mouse or a gamepad (live_lever.h).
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
#include "inputs.h"
#include "live_lever.h"
#include "options.h"
#include "ppc_rt.h"
#include "r3d_scene.h"
#include "r3d_screen.h"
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

nico::Devices* g_devices = nullptr;

Pilot g_pilot;
// A pad's vibration, as the game's own OPTIONS have it: off, low, medium (as
// it starts) or high, and the motors in the triggers at a share of that (its TRIGGER RUMBLE)
constexpr float VIBRATION[4] = {0.0f, 0.45f, 0.75f, 1.0f};
int g_vibration = 2, g_trigger_percent = 100;
// The sound boards' gains, 0..10: 5 is the cabinet's own
int g_volume = 5, g_music = 5;

// The settings that are not the pilot's own, with where each value is kept
template <class F>
void each_setting(F&& f) {
    using nico::Setting;
    auto level = [](const char* id, const char* label, int value, const char* hint) {
        Setting s;
        s.id = id, s.group = "Sound", s.label = label, s.kind = Setting::Kind::Level, s.value = value, s.initial = 5;
        s.least = 0, s.most = 10, s.step = 1, s.hint = hint;
        return s;
    };
    f(level("volume", "Sound", g_volume, "The lasers, the voices and the rest: 5 is as loud as the cabinet"), &g_volume);
    f(level("music", "Music", g_music, "The music board: 5 is as loud as the cabinet"), &g_music);
    Setting vibration;
    vibration.id = "pad_vibration", vibration.group = "Pad", vibration.label = "Vibration", vibration.kind = Setting::Kind::Choice;
    vibration.choices = {"Off", "Low", "Medium", "High"};
    vibration.value = g_vibration, vibration.initial = 2;
    vibration.hint = "What the lever feels and each shot, on the pad that flies";
    f(std::move(vibration), &g_vibration);
    Setting triggers;
    triggers.id = "pad_trigger_vibration", triggers.group = "Pad", triggers.label = "Trigger vibration", triggers.kind = Setting::Kind::Level;
    triggers.value = g_trigger_percent, triggers.initial = 100;
    triggers.least = 0, triggers.most = 100, triggers.step = 10, triggers.unit = "%";
    triggers.hint = "The triggers' own motors on each shot and reload, at a share of the vibration's strength";
    f(std::move(triggers), &g_trigger_percent);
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
        error = "The ROM in " + data_dir + " has no drive_program.bin (epr-21119, the lever's force feedback board).\n"
                "Without it the game stops at FAILED FEEDBACK LEVER INITIALIZE: build the game again from a complete swtrilgy.zip.";
        return false;
    }
    printf("ROM: %s\n", data_dir.c_str());

    // The sound board and the music board, with the game's own defaults (how loud: as set, live_set)
    g_sound.init(std::move(program), std::move(samples), &g_audio);
    if (g_sound.init_dsb(std::move(dsb_program), std::move(dsb_mpeg))) printf("[sound] music board ready\n");
    else printf("[sound] no music board (dsb_program / dsb_mpeg missing)\n");
    g_sound.set_volume(float(g_volume));
    g_sound.set_music_gain(float(g_music));
    Scsp::set_cubic(g_opt.cubic_samples);
    g_sound.set_rear_boost(g_opt.rear_boost);
    g_audio.set_speakers(AudioStream::Speakers(g_opt.speakers));

    g_ram = static_cast<uint8_t*>(calloc(RAM_SIZE + 8, 1));
    if (!g_ram) {
        error = "no memory for the game";
        return false;
    }
    // The cabinet's memory (operator settings, rankings): one of the engine's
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
    // The sight as big as the cabinet draws it: the game's own window draws
    // it smaller, and the emulator then takes the lever that much farther
    g_sight_scale = 1.0f;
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

void live_devices(nico::Devices* all) { g_devices = all; }

// The cabinet's controls (live_lever.h has what does what), and what the
// lever feels back: the game's force feedback goes to the pad that flies as
// vibration, with a jolt of its own for each shot, as in the game's own window
void live_controls(const std::function<bool(int)>* held, const float* pointer) {
    const bool flying = held != nullptr;
    const Lever& d = g_pilot.step(held, flying ? g_devices : nullptr, pointer, g_wide_applied, qpc_seconds());
    Inputs& in = g_inputs;
    PlayerInputs& p = in.p[0];
    p.coin = d.coin[0], in.p[1].coin = d.coin[1];
    p.start = d.start[0], in.p[1].start = d.start[1];
    in.test = d.test, in.service = d.service;
    p.trigger = d.trigger, p.offscreen = d.second, p.event = d.event;
    // (the game's own: it knows which way up the lever is in a duel)
    if (flying) set_player_aim(0, d.x, d.y);
    if (d.press_coin) press_coin();
    if (d.press_start) press_start();
    if (flying) join_update();   // (a pad's coin and START stay down for a moment)
    const float shake = std::min(1.0f, g_ffb_shake.exchange(0.0f) * 2.5f);
    const float strength = VIBRATION[std::clamp(g_vibration, 0, 3)];
    if (d.pad >= 0 && g_devices && strength > 0) {
        // (the triggers as the game's own window has them: a kick in the right one
        // on each shot, a softer one in the left on a reload)
        const float triggers = strength * float(std::clamp(g_trigger_percent, 0, 100)) / 100.0f;
        if (d.pad_fired) {
            g_devices->rumble(d.pad, strength * 0.2f, strength * 0.5f, 70);
            if (triggers > 0) g_devices->rumble_triggers(d.pad, 0.0f, triggers, 90);
        } else if (d.pad_second) {
            g_devices->rumble(d.pad, strength * 0.35f, 0.0f, 50);
            if (triggers > 0) g_devices->rumble_triggers(d.pad, triggers * 0.8f, 0.0f, 70);
        }
        if (shake > 0.08f) g_devices->rumble(d.pad, strength * shake, strength * 0.6f * shake, 60);
    }
}

std::vector<std::string> live_keys() { return g_pilot.lines(); }

// (no page of its own)
std::vector<std::string> live_pages() { return {}; }
std::vector<nico::Row> live_rows(int) { return {}; }
nico::Prompt live_prompt() { return {}; }
void live_ask(const nico::Ask&) {}
std::vector<nico::Menu::Key> live_in_menu(bool) { return {}; }

// As the game's own window before it builds a frame: the game is told how
// wide the picture is (it widens what it keeps of the scene, and the lever
// takes the sight to the sides of it), the builder how much the game widened
// its view by, and what the game is at
void live_before_build(R3DSceneBuilder& b, float wide, nico::Lighting) {
    g_wide_view = wide;
    b.set_fov_widened(g_wide_applied);
    b.set_view_wide(std::max(1.0f, wide));
    r3d_set_swt_duel(g_swt_duel);
    r3d_set_swt_stage(g_swt_top_state);
}
void live_after_build(const R3DScene&) {}
void live_builder(R3DSceneBuilder&, TexturePack&) {}
bool live_skies() { return false; }
std::vector<nico::Sight> live_sights() { return {}; }

std::vector<nico::WorldObject> live_objects() { return {}; }
std::string live_report(const std::vector<uint32_t>&) { return {}; }

// The sound first, then the keyboard's page, the mouse's and the pad's, its vibration before the rest
std::vector<nico::Setting> live_settings() {
    std::vector<nico::Setting> out, pad;
    each_setting([&](nico::Setting s, const int*) { (s.group == "Pad" ? pad : out).push_back(std::move(s)); });
    for (nico::Setting& s : g_pilot.settings()) {
        if (s.group == "Pad" && !pad.empty()) {
            for (nico::Setting& p : pad) out.push_back(std::move(p));
            pad.clear();
        }
        out.push_back(std::move(s));
    }
    return out;
}

bool live_set(const std::string& id, int value) {
    if (g_pilot.set(id, value)) return true;
    bool done = false;
    each_setting([&](const nico::Setting& s, int* where) {
        if (s.id != id || !s.takes(value)) return;
        *where = value;
        done = true;
        if (id == "volume") g_sound.set_volume(float(value));
        if (id == "music") g_sound.set_music_gain(float(value));
    });
    return done;
}

void live_stop() {
    // (the game's thread cannot be unwound: it parks itself at its next frame)
    g_quit = true;
    for (int i = 0; i < 100 && !g_parked; i++) Sleep(10);
    g_devices = nullptr;
    g_audio.stop();
    disk_flush();   // the cabinet's memory, if the game wrote to it
    if (g_timer_set) timeEndPeriod(1);
    g_timer_set = false;
}

}   // namespace game
