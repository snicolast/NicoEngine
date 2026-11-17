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
#include "inputs.h"
#include "live_drive.h"
#include "options.h"
#include "ppc_rt.h"
#include "runtime.h"   // (and with it the game's sound: src/audio)
#include "wheel.h"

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

// The engine's devices, and the game's own wheel code as the one they tell of the joysticks
nico::Devices* g_devices = nullptr;
bool g_wheels_on = false;
class Wheels final : public nico::Joysticks {
public:
    void added(uint32_t id) override { wheels_added(id); }
    void removed(uint32_t id) override { wheels_removed(id); }
    bool owns(uint32_t id) const override { return wheel_is_ours(id); }
} g_wheels;

Driver g_driver;
// A pad's vibration at the game's own default strength (its OPTIONS, VIBRATION: MEDIUM)
constexpr float VIBRATION = 0.75f;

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

    // The sound board and the music board, with the game's own defaults
    g_sound.init(std::move(program), std::move(samples), &g_audio);
    if (g_sound.init_dsb(std::move(dsb_program), std::move(dsb_mpeg))) printf("[sound] music board ready\n");
    else printf("[sound] no music board (dsb_program / dsb_mpeg missing)\n");
    g_sound.set_volume(g_opt.volume);
    g_sound.set_music_gain(g_opt.music);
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
    if (g_devices == all) return;
    if (g_devices && g_wheels_on) {
        g_devices->joysticks(nullptr);
        wheels_shutdown();
        g_wheels_on = false;
    }
    g_devices = all;
    if (all && all->joysticks(&g_wheels)) {
        wheels_init();
        g_wheels_on = true;
    }
}

// The cabinet's controls (live_drive.h has what does what), and what the
// car feels back: the game's force feedback goes to the wheel by itself
// (the emulator's runtime.cpp to wheel.cpp) and to the pad that drives as
// vibration, as in the game's own window
void live_controls(const std::function<bool(int)>* held) {
    const bool driving = held != nullptr;
    WheelNow wheel;
    if (g_wheels_on) {
        std::vector<PadKey> menu;   // (what the wheel's buttons say to a menu: there is none here)
        wheels_poll(driving, false, menu);
        const WheelState& w = wheel_state();
        wheel.connected = w.connected;
        wheel.steer = w.steer, wheel.gas = w.gas, wheel.brake = w.brake;
        wheel.view = w.view, wheel.handbrake = w.handbrake;
        wheel.shift_up = w.shift_up, wheel.shift_down = w.shift_down, wheel.coin = w.coin, wheel.start = w.start;
        wheel.gear = w.gear;
    }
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
    // The shakes of the force feedback and what the triggers feel, since they were last taken
    const float shake = std::min(1.0f, g_ffb_shake.exchange(0.0f) * 2.5f);
    const float left = g_trigger_rumble[0].exchange(0.0f), right = g_trigger_rumble[1].exchange(0.0f);
    if (d.pad >= 0 && g_devices) {
        if (shake > 0.08f) g_devices->rumble(d.pad, VIBRATION * shake, VIBRATION * 0.6f * shake, 60);
        if (left > 0.05f || right > 0.05f) g_devices->rumble_triggers(d.pad, VIBRATION * left, VIBRATION * right, 60);
    }
}

std::vector<std::string> live_keys() {
    return {"5: coin   1: START   F2: TEST   F3: SERVICE", "Arrows: steer, accelerate, brake",
            "A Z: shift up, down   V: view   Space: hand brake",
            "Pad: left stick, RT LT (or A B), RB LB shift,", "  Y view, X hand brake, BACK coin, START",
            "Wheel: as set up in the game (save\\wheel.ini)"};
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
