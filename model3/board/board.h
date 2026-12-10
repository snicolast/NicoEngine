// The Model 3 board of a game in the engine's kit (docs/MODEL3_BOARD.md):
// what runs a game's recompiled program (tools/model3, build/gen) on PC.
// Memory and its devices, the interrupts, the frame's timeline, the
// decrementer and time base, the Real3D's memory as the renderer reads it,
// the 2D layers' memory, the EEPROM, the security chip, the JTAG chain, the
// inputs as the I/O board gives them and the game thread itself.
//
// A game says how its board is (BoardConfig) and what it adds (BoardGame: a
// device of its own, what happens at each vblank, the bytes it sends the
// sound board). Nothing here names a game.
//
// Steps 2.0 and 2.1 for now (the PowerPC 603e, the MPC106 bridge, the
// Real3D DMA); Step 1.x comes when a game of it moves onto the kit.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "eeprom.h"
#include "ppc_rt.h"
#include "r3d_memory.h"

namespace model3 {

struct BoardConfig {
    int step = 21;                      // 20 (Step 2.0) or 21 (Step 2.1)
    uint64_t cpu_hz = 166666667;        // 166 MHz (2.1), 166 MHz too on 2.0
    uint32_t pvr = 0x00071202;          // PowerPC 603ev: the boot code wants more than 0x00070000
    uint32_t boot = 0xFFF00100;         // where the CPU starts (the reset vector)
    // The security chip (315-5881): the text it hands back, read from the
    // game's own RAM where the game keeps the copy it compares it with
    // (0: the game has no security chip). `security_words` halfwords, in turn
    uint32_t security_text = 0;
    uint32_t security_words = 0x38;
    double frame_hz = 57.524;           // Model 3 refresh rate
};

// What a game adds to the board. Every call comes from the game thread.
struct BoardGame {
    virtual ~BoardGame() = default;
    // A device byte the board does not decode by itself, before the board
    // looks: true if the game answered it (and `v` holds the byte)
    virtual bool read8(uint32_t /*a*/, uint8_t& /*v*/) { return false; }
    // A device byte written: true if the game took it (the board then does
    // nothing more with it). Addresses are folded onto 0xF0xxxxxx
    virtual bool write8(uint32_t /*a*/, uint8_t /*v*/) { return false; }
    // A byte to the sound board (the MIDI port at 0xF0080000)
    virtual void midi(uint8_t /*v*/) {}
    // The start of each VBlank (the game's frame `frame` begins), before the
    // sound runs: the game's own work for the frame (its outputs, its marks)
    virtual void vblank(uint64_t /*frame*/) {}
    // The frame's 2D layers are copied (BoardShared::video_vram): what the
    // game decides from what is on the screen (the end of a run at full
    // speed, board_set_fast), before the board stands still for the host (hold)
    virtual void screen(uint64_t /*frame*/) {}
    // After the hold, before the board waits for the frame's time: a game
    // may keep the board here a while, running a scene of its own
    // (board_step_frame, board_publish), then board_resync
    virtual void before_pace(uint64_t /*frame*/) {}
    // The sound boards run one frame (seconds = 1 / frame_hz)
    virtual void sound_frame(double /*frame_hz*/) {}
    // A 3D frame was closed: the game may add to it before it is published
    virtual void closing_frame(R3DFrameState& /*state*/) {}
    // A function the game asked to hear about (rt_hook_function) was entered
    virtual void entered(Ctx& /*c*/, uint32_t /*fn*/) {}
};

// The I/O board's inputs as the game reads them, active low (0xFF = none).
// Set by whoever hosts the game (its controls), read by the game thread.
struct BoardInputs {
    // 0xF0040004 bank 0: bit 0 coin 1, 1 coin 2, 2 test, 3 service, 4 start 1, 5 start 2
    std::atomic<uint8_t> system{0xFF};
    // 0xF0040008 and 0xF004000C: each player's buttons (what each bit is, the game's)
    std::atomic<uint8_t> player[2] = {0xFF, 0xFF};
    // The ADC's eight channels (0xF004003C): guns, levers, wheels; 0x80 = centre
    std::atomic<uint8_t> adc[8] = {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80};
};

// The ROMs, as tools/model3/romtool.py writes them to the game's data/
struct BoardRoms {
    std::vector<uint8_t> crom;      // crom.bin: the fixed CROM (8 MB on Step 2.x)
    std::vector<uint8_t> banked;    // banked_crom.bin: 8 MB banks (may be empty)
    std::vector<uint8_t> vrom;      // vrom.bin: textures the texture port reads
};

// What the board gives whoever hosts it (the renderer's side, the menus):
// read from other threads
struct BoardShared {
    // The last closed 3D frame, behind its mutex; the condition variable is
    // notified (after the mutex is released) when it changes
    std::mutex r3d_mutex;
    std::shared_ptr<const R3DFrameState> r3d_latest;
    std::condition_variable r3d_cv;
    R3DTextureRam texture_ram;
    // The 2D layers' memory (tilegen, 0xF1000000) of the frame on screen
    std::mutex video_mutex;
    std::vector<uint8_t> video_vram;
    uint64_t video_frame = 0;
    // Pacing and stopping
    std::atomic<bool> realtime{true};   // keep the game at the cabinet's speed
    std::atomic<bool> hold{false};      // the game stands still while set (menus)
    std::atomic<bool> quit{false}, parked{false};   // ask, then wait for the park
    std::atomic<uint64_t> frames{0};    // the game's vblanks so far
    // The game thread's own time (not its waits) summed over `busy_frames`
    // frames, in microseconds: whoever reads them may take them back to 0
    std::atomic<uint64_t> busy_us{0}, busy_frames{0};
};

// The 2D layers' memory the renderer reads: the layers, their palette and the
// tile generator's registers (0xF1180000)
constexpr uint32_t TILEGEN_SIZE = 0x190000;

// Sets up the board. The game's RAM and devices start cleared. `roms` are
// moved in; with none (an empty crom) the board keeps those put in
// board_roms() before.
void board_init(const BoardConfig& config, BoardRoms roms, BoardGame* game, const std::string& eeprom_path);
// Runs the game's program on the calling thread from the reset vector; it
// returns only if the program does (which a game never does). The caller
// gives it a big stack (the recompiled code calls deeply: run_board_thread)
void board_run();
// Starts board_run on a thread of its own with a 512 MB stack
bool run_board_thread();

BoardInputs& board_inputs();
BoardRoms& board_roms();    // the board's ROMs (the host may read them, or fill them before board_init)
BoardShared& board_shared();
Eeprom93C46& board_eeprom();
// What the game last wrote to a device byte (lamps, outputs)
uint8_t board_written(uint32_t a);
uint64_t board_frame();     // the game's vblanks (game thread)
// Seconds of the steady clock, from its own origin (on Windows the
// QueryPerformanceCounter's, so a host's clock and the frames' times agree)
double board_seconds();

// Runs at full speed with nothing paced (a check, a boot run through). Any
// thread: a board held by its host (BoardShared::hold) goes on at once
void board_set_fast(bool fast);

// For a game's own scene in BoardGame::before_pace (game thread): the next
// vblank of the game's count and its 2D layers' copy, as the board makes them
void board_step_frame();
// A 3D frame of the game's own published as the board's are (its pages are
// the last frame's, its number the next): the game sets its times and `extra`
void board_publish(std::shared_ptr<R3DFrameState> state);
// The pacing goes on from now, without catching up (after a while away)
void board_resync();
// Device memory as it stands, without what reading the devices does (dumps)
void board_read(uint32_t a, void* out, size_t n);

// Checks of one function run alone (game thread): while held, nothing
// happens on the board's timeline (no vblank, no interrupt)
void board_hold_events(bool held);
// Every device read the program makes is appended to `log` as (address,
// size in bytes, value) triples, while set (null: none)
void board_log_reads(std::vector<uint32_t>* log);
// The diagnostic report (missing functions, untranslated instructions, interrupts)
void board_report();

}  // namespace model3
