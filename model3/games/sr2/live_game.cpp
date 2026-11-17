// Sega Rally 2 running inside the engine (live_game.h). The game's emulator
// (its src/runtime and src/audio) is compiled as it is; this file stands
// where the game's own window does (its src/runtime/app.cpp): it starts the
// boards the way that file does for the cabinet's own game. The few things
// the emulator asks of whoever hosts it are in live_host.cpp.
//
// What the game's window adds for the PC is left out: the menus, the saved
// settings, the records and achievements, the pads and the wheels. The game
// is the cabinet's: a coin and START.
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
#include "options.h"
#include "ppc_rt.h"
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

int adc(float v) { return std::clamp(int(std::lround(v)), 0, 255); }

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

// The keys of the game's own window (its src/runtime/app_input.cpp): 5 a
// coin and 1 START (6 and 2 the second pair), F2 TEST, F3 SERVICE; the
// arrows steer, accelerate and brake, A and Z shift up and down, V is VIEW
// CHANGE and Space the hand brake. The wheel turns over a third of a second
// and comes back by itself, faster
void live_controls(const std::function<bool(int)>* held) {
    Inputs& in = g_inputs;
    static double last = qpc_seconds();
    static float steer = 0;
    static bool up_was = false, down_was = false;
    double now = qpc_seconds();
    float dt = std::clamp(float(now - last), 0.0f, 0.05f);
    last = now;
    if (!held) {
        in.coin[0] = in.coin[1] = in.start[0] = in.start[1] = false;
        in.test = in.service = false;
        in.release_car();
        steer = 0;
        up_was = down_was = false;
        return;
    }
    auto down = [&](int vk) { return (*held)(vk); };
    in.coin[0] = down('5');
    in.start[0] = down('1');
    in.coin[1] = down('6');
    in.start[1] = down('2');
    in.test = down(VK_F2);
    in.service = down(VK_F3);
    int dir = int(down(VK_RIGHT)) - int(down(VK_LEFT));
    float target = float(dir);
    float rate = dir == 0 || (target > 0) != (steer > 0) ? 6.0f : 3.5f;
    steer += std::clamp(target - steer, -rate * dt, rate * dt);
    in.steer = adc(128.0f + 127.0f * steer);
    in.accel = down(VK_UP) ? 0xFF : 0;
    in.brake = down(VK_DOWN) ? 0xFF : 0;
    bool up = down('A'), dn = down('Z');
    if (up && !up_was) in.gear = std::min(int(in.gear) + 1, 4);
    if (dn && !down_was) in.gear = std::max(int(in.gear) - 1, 1);
    up_was = up, down_was = dn;
    in.view = down('V');
    in.handbrake = down(VK_SPACE);
}

std::vector<std::string> live_keys() {
    return {"5: coin   1: START   F2: TEST   F3: SERVICE", "Arrows: steer, accelerate, brake",
            "A Z: shift up, down   V: view   Space: hand brake"};
}

void live_stop() {
    // (the game's thread cannot be unwound: it parks itself at its next frame)
    g_quit = true;
    for (int i = 0; i < 100 && !g_parked; i++) Sleep(10);
    g_audio.stop();
    disk_flush();   // the cabinet's memory, if the game wrote to it
    if (g_timer_set) timeEndPeriod(1);
    g_timer_set = false;
}

}   // namespace game
