// The Model 3 board of the engine's kit (board.h). Taken from Star Wars
// Trilogy's emulator (its src/runtime/runtime.cpp, Step 2.1) and The Lost
// World's (Step 1.5: the 53C810, the CROM's layout, the plain memories' quick
// way, the 2D layers' pages copied only when written, the game's states),
// with what was each game's own left to the game (BoardGame) and nothing of
// Windows.
#include "board.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "fns.h"     // the game's recompiled program (build/gen): g_fn_table
#include "jtag.h"
#include "scsi53c810.h"
#include "security5881.h"

// ---- What the recompiled code shares with the board (ppc_rt.h) ----
Ctx g_ctx;
uint8_t* g_ram;
uint8_t g_trace_bits[512];
uint32_t g_recent_fn[64];
uint32_t g_recent_idx = 0;
bool g_fast_idle = false;   // with board_set_fast: idle loops skip to the next event
std::atomic<bool> g_idle_call{false};   // board_call_idle: idle loops call rt_idle

namespace model3 {

namespace {

BoardConfig g_cfg;
BoardRoms g_rom;
BoardGame g_no_game;
BoardGame* g_game = &g_no_game;
BoardInputs g_inputs;
BoardShared g_shared;
Eeprom93C46 g_eeprom;
Jtag g_jtag;
Ncr53c810 g_scsi;   // Step 1.x
std::vector<uint8_t> g_ram_buf;

uint64_t g_frame = 0;   // the game's vblanks
uint64_t FRAME_CYCLES = 0, LINE_CYCLES = 0;
constexpr uint32_t MSR_EE = 0x8000, MSR_IP = 0x40;

// Frame timeline (424 lines: 40 of VBlank, then 384 active)
constexpr uint32_t VBLANK_LINES = 40;
uint64_t g_frame_start = 0, g_next_phase = 0;
int g_phase = 0;              // 0 = VBlank start, 1 = end of VBlank, 2 = ping-pong flip, 3 = last line
uint8_t g_midi_ctrl = 0;      // sound board MIDI control port
int g_midi_pulses = 0;        // MIDI interrupts left in this VBlank
uint64_t g_midi_next = 0;

// Interrupt controller (0xF0100014 mask, 0xF0100018 status)
uint8_t g_irq_state = 0, g_irq_enable = 0;   // level-triggered, acknowledged by writing 0xF0100018
bool g_in_irq = false;
bool g_in_vblank_irq = false;   // ... and it is the VBlank's (last_frame_goes_on)
uint64_t g_irq_count[8] = {};

// Decrementer and time base (both tick every 4 cycles)
uint32_t g_dec_value = 0xFFFFFFFF;
uint64_t g_dec_base = 0;
bool g_dec_armed = false;
uint64_t g_dec_irqs = 0;
uint64_t g_tb_base = 0;

uint8_t g_adc_channel = 0;

// Real3D: a status bit toggles every frame (the ping-pong); the game uses it
// to know the chip has finished drawing
uint32_t g_real3d_status = 0xFFFFFFFD;   // CPU view: bit 1 = ping-pong
bool g_dma_irq = false;                  // non-maskable in the board's IRQ controller

// PCI configuration space (MPC106: its registers are folded onto the MPC105
// addresses, 0xF0800CF8 address and 0xF0C00CFC data, by io_addr)
std::map<uint32_t, uint32_t> g_pci_cfg;

// Device memory: 64 KB pages allocated on demand
std::unordered_map<uint32_t, std::vector<uint8_t>> g_dev;
std::vector<uint8_t> g_texture_fifo;     // the part not yet uploaded
std::unordered_set<uint32_t> g_r3d_dirty;   // pages touched since the last frame
uint32_t g_r3d_last_dirty = 0xFFFFFFFF;     // a page known to be in g_r3d_dirty
uint64_t g_r3d_frames = 0;
// The 2D layers' pages written since the last copy (video_snapshot), one bit each
uint32_t g_tilegen_dirty = (1u << TILEGEN_PAGES) - 1;
uint32_t g_tilegen_last = (1u << TILEGEN_PAGES) - 1;   // ... and those the last copy took
static_assert(TILEGEN_PAGES <= 32);

std::map<uint32_t, uint64_t> g_missing;   // called functions that do not exist
std::map<uint32_t, uint64_t> g_bad;       // untranslated instructions

// Pacing
double g_start = 0;     // board_seconds() of frame 0 at real speed
double g_wait = 0;      // seconds waited since the last frame (not the game's own time)
double g_last_vblank = 0;   // board_seconds() at the last vblank (the busy time)
std::atomic<bool> g_fast{false};

// The screen's refreshes the frames go by (board_by_refresh)
std::atomic<double> g_by_refresh{0};   // a second (0: the board's own clock)
std::mutex g_refresh_mutex;
std::condition_variable g_refresh_cv;
uint64_t g_refreshes = 0;        // those that came (g_refresh_mutex)
uint64_t g_refresh_used = 0;     // the one the last frame went with

// Checks: the board's timeline stood still, device reads logged
bool g_events_held = false;
std::vector<uint32_t>* g_read_log = nullptr;

uint32_t le32_at(const uint8_t* p) { return uint32_t(p[0]) | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }

bool step1() { return g_cfg.step < 20; }

uint8_t* dev_ptr(uint32_t a) {
    static uint32_t last_key = 0xFFFFFFFF;
    static uint8_t* last_page = nullptr;
    if ((a >> 16) != last_key) {
        auto& page = g_dev[a >> 16];
        if (page.empty()) page.assign(0x10000, 0);
        last_key = a >> 16;
        last_page = page.data();
    }
    return last_page + (a & 0xFFFF);
}

// The 2D layers' pages, marked as the game writes them
inline void mark_tilegen_dirty(uint32_t a) {
    uint32_t page = (a - 0xF1000000u) >> 16;   // (huge below the 2D layers)
    if (page < TILEGEN_PAGES) g_tilegen_dirty |= 1u << page;
}
// The game writes a Real3D page many times in a row: the set is only touched
// when the page changes
inline void mark_r3d_dirty(uint32_t page) {
    if (page == g_r3d_last_dirty) return;
    g_r3d_dirty.insert(page);
    g_r3d_last_dirty = page;
}

// The CROM. Step 2.x: the fixed CROM fills the top 8 MB (0xFF800000-
// 0xFFFFFFFF); below it, the 0xFF000000 window shows one 8 MB bank of the
// banked CROM, the inverted low nibble of system register 0x08. Step 1.x: the
// fixed CROM is smaller (2 MB: 0xFFE00000 up), the first 6 MB of the banked
// CROM fill the rest of the top 8 MB, and the window's bank is the inverted
// low three bits
const uint8_t* rom_ptr(uint32_t a) {
    if (step1()) {
        const uint32_t fixed = uint32_t(0 - std::min<size_t>(g_rom.crom.size(), 0x800000));
        if (a >= fixed && fixed) return &g_rom.crom[a - fixed];
        if (a >= 0xFF800000 && !g_rom.banked.empty()) return &g_rom.banked[(a - 0xFF800000) % g_rom.banked.size()];
        if (a >= 0xFF000000 && !g_rom.banked.empty()) {
            uint32_t bank = (~*dev_ptr(0xF0100008)) & 0x7;
            size_t off = size_t(bank) * 0x800000 + (a - 0xFF000000);
            return &g_rom.banked[off % g_rom.banked.size()];
        }
        return nullptr;
    }
    if (a >= 0xFF800000) return g_rom.crom.empty() ? nullptr : &g_rom.crom[(a - 0xFF800000) % g_rom.crom.size()];
    if (a >= 0xFF000000 && !g_rom.banked.empty()) {
        uint32_t bank = (~*dev_ptr(0xF0100008)) & 0xF;
        size_t off = size_t(bank) * 0x800000 + (a - 0xFF000000);
        return &g_rom.banked[off % g_rom.banked.size()];
    }
    return nullptr;
}

// Plain device memories, where nothing in dev_read8 / dev_write8 reacts to
// an access besides the dirty pages and the FIFO's stream: the Real3D's
// culling and polygon memories (0x8C, 0x8E, 0x98), the texture FIFO (0x94)
// and the 2D layers' memory and palette (below their registers at
// 0xF1180000). Whole halfwords and words go in and out at once there, byte
// for byte as the byte path would (and never through BoardGame::read8 /
// write8); n bytes from a, within one 64 KB page
enum class Plain { No, R3D, Fifo, Memory };
inline Plain plain_memory(uint32_t a, uint32_t n) {
    if ((a & 0xFFFF) > 0x10000 - n) return Plain::No;   // runs into the next page
    switch (a >> 24) {
    case 0x8C: case 0x8E: case 0x98: return Plain::R3D;
    case 0x94: return Plain::Fifo;
    case 0xF1: return a < 0xF1180000 ? Plain::Memory : Plain::No;
    default: return Plain::No;
    }
}

// Step 2.x boards decode the system devices (inputs, MIDI, backup RAM, system
// registers, RTC, security) at 0xFExxxxxx as a mirror of 0xF0xxxxxx; the
// MPC106's configuration registers sit inside that mirror
uint32_t io_addr(uint32_t a) {
    if ((a >> 24) != 0xFE || step1()) return a;
    if (a >= 0xFEC00000 && a < 0xFEE00000) return 0xF0800CF8 + (a & 3);   // MPC106 CONFIG_ADDR
    if (a >= 0xFEE00000 && a < 0xFEF00000) return 0xF0C00CFC + (a & 3);   // MPC106 CONFIG_DATA
    return 0xF0000000 | (a & 0x00FFFFFF);
}

uint32_t pci_read(uint32_t cfg) {
    uint32_t dev = (cfg >> 11) & 0x1F, reg = cfg & 0xFC;
    if (reg == 0 && step1()) {   // (no game of it was seen to ask for the bridge itself: none answers)
        if (dev == 0x0D) return 0x16C311DB;   // Real3D Pro-1000, Step 1.x
        if (dev == 0x0E) return 0x00011000;   // NCR 53C810
        return 0xFFFFFFFF;
    }
    if (reg == 0) {
        if (dev == 0x00) return 0x00021057;   // the bridge itself: Motorola MPC106
        if (dev == 0x0D) return 0x178611DB;   // Real3D Pro-1000, Step 2.x
        return 0xFFFFFFFF;                    // no device (no 53C810 on Step 2 boards)
    }
    auto it = g_pci_cfg.find(cfg & 0xFFFFFFFC);
    return it == g_pci_cfg.end() ? 0 : it->second;
}

void schedule(Ctx& c);
void r3d_flush();
void texture_port_word(uint32_t w);

// Real3D DMA device (0xC2000000). The game writes its 32-bit registers
// byte-reversed (a little-endian device): 0x00 source, 0x04 destination,
// 0x08 length in words (writing it runs the copy), 0x0C status (bit 0 IRQ
// pending), 0x0D IRQ acknowledge, 0x0E config (bit 0x80 byte-reverses each
// word, bit 0x01 raises the IRQ when done), 0x10 command, 0x14 its result
void r3d_dma_copy() {
    uint32_t src = le32_at(dev_ptr(0xC2000000)), dst = le32_at(dev_ptr(0xC2000004));
    uint32_t words = le32_at(dev_ptr(0xC2000008));
    uint8_t config = *dev_ptr(0xC200000E);
    rt_dma_copy(dst, src, words * 4, config & 0x80);
    if (config & 0x01) {
        *dev_ptr(0xC200000C) |= 0x01;
        g_dma_irq = true;
        g_ctx.next_event = g_ctx.cycles;
    }
}

void r3d_dma_command(uint32_t cmd) {
    uint32_t result = 0;
    if (cmd & 0x20000000) result = 0x16C311DB;   // ID command: the games expect the Step 1.x ID here
    // Real3D register read: the register is the swap of the CPU's view
    else if (cmd & 0x80000000) result = (cmd & 0x3F) == 0 ? bswap32(g_real3d_status) : 0;
    uint8_t* p = dev_ptr(0xC2000014);
    for (int i = 0; i < 4; i++) p[i] = uint8_t(result >> (8 * i));
}

// RTC-72421 at 0xF0140000: one digit per register, register n in the high
// byte of word n; the next byte reads 0x03 (battery). The clock runs on the
// game's time (host time at start + cycles), so the boot code's CPU speed
// measurement stays right at any emulation speed
uint8_t rtc_read(uint32_t a) {
    if ((a & 3) == 1) return 0x03;
    if (a & 3) return 0;
    static const time_t start = time(nullptr);
    time_t now = start + time_t(g_ctx.cycles / g_cfg.cpu_hz);
    struct tm t;
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    switch ((a >> 2) & 0xF) {
    case 0: return uint8_t(t.tm_sec % 10);
    case 1: return uint8_t(t.tm_sec / 10);
    case 2: return uint8_t(t.tm_min % 10);
    case 3: return uint8_t(t.tm_min / 10);
    case 4: return uint8_t(t.tm_hour % 10);
    case 5: return uint8_t(t.tm_hour / 10);
    case 6: return uint8_t(t.tm_mday % 10);
    case 7: return uint8_t(t.tm_mday / 10);
    case 8: return uint8_t((t.tm_mon + 1) % 10);
    case 9: return uint8_t((t.tm_mon + 1) / 10);
    case 10: return uint8_t(t.tm_year % 10);
    case 11: return uint8_t((t.tm_year % 100) / 10);
    case 12: return uint8_t(t.tm_wday);
    default: return 0;
    }
}

// Security chip (315-5881) at 0xF01A0000. With the game's key
// (BoardConfig::security_key) it is the whole chip (security5881.h): the
// game writes encrypted, often compressed, data into its RAM at 0xF0180000
// and reads it back clear through the data register (0x1C, the word's high
// byte first). Without one, it hands back text the game only compares: the
// game reads it through the data register (two bytes per word in its high
// half, low byte first) and compares it with the copy in its RAM, which is
// what is handed back. The first read after the address registers
// (0x10/0x14) are written returns 0xFFFF
Security5881 g_security5881;
uint16_t security_ram_word(uint32_t index) {   // (big-endian, a word every 4 bytes)
    if (index >= 0x8000) return 0;
    const uint8_t* p = dev_ptr(0xF0180000 + 4 * index);
    return uint16_t(p[0] << 8 | p[1]);
}
void security_wrote(uint32_t a) {
    const uint8_t* r = dev_ptr(0xF01A0000);
    if (a == 0xF01A0011) g_security5881.address_low(uint16_t(r[0x10] << 8 | r[0x11]));
    if (a == 0xF01A0013) g_security5881.address_high(uint16_t(r[0x12] << 8 | r[0x13]));
    if (a == 0xF01A0019) g_security5881.subkey(uint16_t(r[0x18] << 8 | r[0x19]));
}
bool g_security_first = true;
uint32_t g_security_pos = 0;
uint8_t security_read(uint32_t a) {
    static uint8_t word[4] = {0xFF, 0xFF, 0, 0};
    if (a == 0xF01A001C && g_cfg.security_key) {
        uint16_t v = g_security5881.data();
        word[0] = uint8_t(v >> 8), word[1] = uint8_t(v), word[2] = word[3] = 0;
    } else if (a == 0xF01A001C) {
        if (g_security_first || !g_cfg.security_text) {
            g_security_first = false;
            word[0] = word[1] = 0xFF;
        } else {
            uint32_t p = g_cfg.security_text + 2 * (g_security_pos++ % std::max<uint32_t>(g_cfg.security_words, 1));
            word[1] = rd8(p);       // byte stored first (bits 16-23)
            word[0] = rd8(p + 1);   // then bits 24-31
        }
    }
    if (a >= 0xF01A001C && a < 0xF01A0020) return word[a - 0xF01A001C];
    if (a < 0xF01A0004) return 0;   // status: ready
    return 0xFF;
}

uint8_t dev_read8(uint32_t a) {
    a = io_addr(a);
    uint8_t v;
    if (g_game->read8(a, v)) return v;
    if ((a >> 8) == 0xF01A00 && !step1()) return security_read(a);
    if (a == 0xF0100018) return g_irq_state;
    if (a == 0xF0100014) return g_irq_enable;
    if (a == 0xF010001C) return 0xFF;
    if (a == 0xF0100010 && !step1()) return g_jtag.read();
    if (a == 0xF0080000) return 0x00;   // MIDI data port
    if (a == 0xF0080004) return 0x83;   // MIDI control port
    if ((a >> 16) == 0xF014) return rtc_read(a);
    if (a == 0xF0040004) {
        bool bank1 = *dev_ptr(0xF0040000) & 0x01;   // the bank, chosen by writing 0xF0040000
        return bank1 ? uint8_t(0xDF | (g_eeprom.read_do() << 5)) : g_inputs.system.load();
    }
    if (a == 0xF0040008) return g_inputs.player[0].load();
    if (a == 0xF004000C) return g_inputs.player[1].load();
    if (a == 0xF0040018) return 0x7F;
    if (a == 0xF0040034) return 0x00;   // serial FIFO flags (no light gun board)
    if (a == 0xF004003C) {              // ADC: the channel auto-increments
        uint8_t adc = g_inputs.adc[g_adc_channel & 7].load();
        g_adc_channel++;
        return adc;
    }
    if (a > 0xF0040000 && a < 0xF0040040 && (a & 3) == 0) return 0xFF;   // unused inputs read as 1s
    if (a >= 0x84000000 && a < 0x84000004) return uint8_t(g_real3d_status >> (24 - 8 * (a & 3)));
    if (a >= 0xF0C00CFC && a < 0xF0C00D00) {
        uint32_t cfg = pci_read(le32_at(dev_ptr(0xF0800CF8)));
        return uint8_t(cfg >> (8 * (a - 0xF0C00CFC)));
    }
    if (a >= 0xC1000000 && a < 0xC1000100 && step1() && g_scsi.read8(a & 0xFF, v)) return v;
    return *dev_ptr(a);
}

void dev_write8(uint32_t a, uint8_t v) {
    a = io_addr(a);
    if (g_game->write8(a, v)) return;
    if (a >= 0xF01A0010 && a < 0xF01A0018) { g_security_first = true; g_security_pos = 0; }
    if ((a >> 8) == 0xC20000) {   // Real3D DMA registers
        if (a == 0xC200000D) {    // IRQ acknowledge
            if (v & 1) { *dev_ptr(0xC200000C) &= ~1; g_dma_irq = false; }
            return;
        }
        *dev_ptr(a) = v;
        if (a == 0xC200000B) r3d_dma_copy();
        if (a == 0xC2000013) r3d_dma_command(le32_at(dev_ptr(0xC2000010)));
        if (a == 0xC2000017) for (int i = 0; i < 4; i++) dev_ptr(0xC2000014)[i] = 0xFF;
        return;
    }
    if (a == 0xF0100014) { g_irq_enable = v; g_ctx.next_event = g_ctx.cycles; }
    if (a == 0xF0100018) g_irq_state &= ~v;   // acknowledge
    if (a == 0xF010000C && !step1()) g_jtag.write(v);
    if (a == 0xF1180010) g_irq_state &= ~v;   // tilegen IRQ acknowledge register (LE low byte)
    if (a == 0xF0080000) {                    // MIDI byte to the sound board
        g_irq_state &= ~0x40;
        g_game->midi(v);
    }
    if (a == 0xF0080004) {
        g_midi_ctrl = v;
        if (!(v & 0x20)) g_irq_state &= ~0x40;
    }
    if (a == 0xF0040000) g_eeprom.write_pins(v);
    if (a == 0xF004003C) g_adc_channel = v & 7;
    *dev_ptr(a) = v;
    mark_tilegen_dirty(a);
    if (g_cfg.security_key && (a >> 8) == 0xF01A00 && !step1()) security_wrote(a);
    if (a == 0xF0C00CFF)
        g_pci_cfg[le32_at(dev_ptr(0xF0800CF8)) & 0xFFFFFFFC] = le32_at(dev_ptr(0xF0C00CFC));
    if (a >= 0xC1000000 && a < 0xC1000100 && step1()) g_scsi.wrote8(a & 0xFF, v, dev_ptr(0xC1000000));
    // 0x94000000 is a texture FIFO: the whole stream is stored in order
    if ((a >> 24) == 0x94) g_texture_fifo.push_back(v);
    // 0x90000000: texture port, three words (source, header, trigger) per upload
    if ((a >> 24) == 0x90 && (a & 3) == 3) texture_port_word(le32_at(dev_ptr(a & ~3u)));
    uint32_t region = a >> 24;
    if (region == 0x8C || region == 0x8E || region == 0x98) mark_r3d_dirty(a >> 16);
    // Writing to the command port (0x88000000) closes the 3D frame
    if (a == 0x88000003) r3d_flush();
}

void texture_port_word(uint32_t w) {
    static uint32_t words[2];
    static int count = 0;
    if (count < 2) {
        words[count++] = w;
        return;
    }
    count = 0;   // the third write starts the upload; its data is ignored
    uint32_t src = words[0] & 0xFFFFFF, header = words[1];
    if (src >= 0x100000) {
        if (g_rom.vrom.empty()) return;
        size_t words_total = g_rom.vrom.size() / 4;
        size_t start = src % words_total;
        const uint16_t* p = reinterpret_cast<const uint16_t*>(g_rom.vrom.data() + start * 4);
        g_shared.texture_ram.upload_direct(header, p, (words_total - start) * 2);
    } else {
        // Polygon RAM source: the rest of it (at most 1M words), page by page
        // into a buffer kept between uploads. The device words are stored
        // little-endian, so their 16-bit halves are the texels in order
        static std::vector<uint16_t> buf;
        buf.resize((0x100000 - src) * 2);
        uint32_t byte = src * 4;   // into polygon RAM
        size_t done = 0;
        while (byte < 0x400000) {
            uint32_t page_end = (byte | 0xFFFF) + 1, n = std::min(page_end, 0x400000u) - byte;
            auto it = g_dev.find((0x98000000 + byte) >> 16);
            if (it == g_dev.end() || it->second.empty()) memset(buf.data() + done, 0, n);
            else memcpy(buf.data() + done, it->second.data() + (byte & 0xFFFF), n);
            done += n / 2;
            byte += n;
        }
        g_shared.texture_ram.upload_direct(header, buf.data(), buf.size());
    }
}

// When the game writes the command port the Real3D memory is published as an
// immutable frame (unchanged pages are shared) and the texture FIFO collected
// since the previous flush is applied to texture RAM
void r3d_flush() {
    auto state = std::make_shared<R3DFrameState>();
    state->flushed = state->time = board_seconds();
    state->vblank = g_frame;
    // At real speed the frame is dated by its vblank: the game finishes its
    // frames a few ms after the vblank, by a varying amount, and that jitter
    // would make the interpolated motion uneven
    if (g_shared.realtime && !g_fast) {
        double vblank = g_start + double(g_frame) / g_cfg.frame_hz;
        if (state->flushed >= vblank && state->flushed < vblank + 0.05) state->time = vblank;
    }
    {
        std::lock_guard<std::mutex> lock(g_shared.r3d_mutex);
        if (g_shared.r3d_latest) state->pages = g_shared.r3d_latest->pages;
    }
    for (uint32_t key : g_r3d_dirty)
        state->pages[key] = std::make_shared<const R3DPage>(*reinterpret_cast<const R3DPage*>(g_dev[key].data()));
    g_r3d_dirty.clear();
    g_r3d_last_dirty = 0xFFFFFFFF;
    state->frame = ++g_r3d_frames;
    size_t words = g_texture_fifo.size() / 4;
    if (words) {
        std::vector<uint32_t> fifo(words);
        memcpy(fifo.data(), g_texture_fifo.data(), words * 4);
        g_shared.texture_ram.upload_fifo(fifo);
        g_texture_fifo.erase(g_texture_fifo.begin(), g_texture_fifo.begin() + ptrdiff_t(words * 4));
    }
    g_game->closing_frame(*state);
    {
        std::lock_guard<std::mutex> lock(g_shared.r3d_mutex);
        g_shared.r3d_latest = std::move(state);
    }
    g_shared.r3d_cv.notify_all();
}

// The 2D layers' memory, copied on every vblank for whoever draws it (only
// the pages written since the last copy). The copy of the vblank before stays
// beside it: the two change places, and the older one gets what was written
// in both
void video_snapshot() {
    std::unique_lock<std::mutex> lock(g_shared.video_mutex);
    g_shared.video_vram.resize(TILEGEN_SIZE);
    if (g_shared.video_before.size() != TILEGEN_SIZE) g_shared.video_before = g_shared.video_vram;
    g_shared.video_before.swap(g_shared.video_vram);
    g_shared.video_before_frame = g_shared.video_frame;
    for (uint32_t p = 0; p < TILEGEN_PAGES; p++) {
        if (!(g_tilegen_dirty >> p & 1)) {
            if (g_tilegen_last >> p & 1) memcpy(&g_shared.video_vram[p << 16], &g_shared.video_before[p << 16], 0x10000);
            continue;
        }
        auto it = g_dev.find((0xF1000000u >> 16) + p);
        if (it == g_dev.end()) memset(&g_shared.video_vram[p << 16], 0, 0x10000);
        else memcpy(&g_shared.video_vram[p << 16], it->second.data(), 0x10000);
        g_shared.video_page_serial[p]++;
    }
    g_tilegen_last = g_tilegen_dirty;
    g_tilegen_dirty = 0;
    g_shared.video_frame = g_frame;
    lock.unlock();
    g_shared.video_ready.notify_all();
}

// One frame for each refresh of the screen: false when it goes by the clock.
// Refreshes that went by while the game was busy are not caught up with. With
// none coming each frame waits a frame's time over its own, and that much
// late the game goes on at its speed
bool pace_by_refresh() {
    std::unique_lock<std::mutex> lock(g_refresh_mutex);
    if (g_by_refresh <= 0) {
        g_refresh_used = g_refreshes;
        return false;
    }
    const double from = board_seconds(), frame = 1.0 / g_cfg.frame_hz;
    double due = g_start + double(g_frame) * frame;
    if (from > due + 0.25) {   // (far behind: on from now)
        g_start = from - double(g_frame) * frame;
        due = from;
    }
    const auto end = [] { return g_refreshes != g_refresh_used || g_by_refresh <= 0 || g_fast || g_shared.quit; };
    const bool came = g_refresh_cv.wait_for(lock, std::chrono::duration<double>(std::max(0.0, due + frame - from)), end) &&
                      g_refreshes != g_refresh_used;
    g_refresh_used = g_refreshes;
    lock.unlock();
    const double now = board_seconds();
    g_wait += std::max(0.0, now - from);
    if (came) g_start = now - double(g_frame) * frame;   // (the clock follows, to go back to it from here)
    return came || g_by_refresh > 0;
}

// Keeps the game at the cabinet's speed (a vblank every 1 / frame_hz)
void pace_frame() {
    if (pace_by_refresh()) return;
    double due = g_start + double(g_frame) / g_cfg.frame_hz;
    double now = board_seconds();
    if (now > due + 0.25) {   // far behind (a hitch, a debugger): carry on from now
        g_start = now - double(g_frame) / g_cfg.frame_hz;
        return;
    }
    if (due > now + 0.002) std::this_thread::sleep_for(std::chrono::duration<double>(due - now - 0.001));
    while (board_seconds() < due) std::this_thread::yield();
    g_wait += std::max(0.0, board_seconds() - now);
}

int fn_index(uint32_t pc) {
    int lo = 0, hi = g_fn_count - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_fn_table[mid].addr <= pc) { best = mid; lo = mid + 1; } else hi = mid - 1;
    }
    return best;
}

// Ping-pong flip line: tilegen register 0x08 (device word = LE bytes)
uint32_t flip_line() {
    uint32_t v = le32_at(dev_ptr(0xF1180008));
    return v ? v : 238;
}

// The VBlank's interrupt comes in the last line, and what it runs may go on
// past its end: L.A. Machineguns moves its 2D layers there, and then writes the
// tiles that go with it. The screen shows neither before the VBlank is over, so
// the copy of the layers made as it begins waits for the interrupt to be done:
// in between, they are moved with the tiles of before (its staff roll went back
// seven lines for a frame each time it scrolled by a tile, 2027-01-02). The
// whole of what the host does for a new frame waits with it, and nothing of the
// board's own timeline. No longer than the VBlank itself
bool last_frame_goes_on(const Ctx& c) {
    return g_phase == 0 && g_in_vblank_irq && c.cycles < g_next_phase + VBLANK_LINES * LINE_CYCLES;
}

void schedule(Ctx& c) {
    if (g_events_held) {
        c.next_event = ~0ull;
        return;
    }
    uint64_t n = g_next_phase;
    if (c.cycles >= n && last_frame_goes_on(c)) n += VBLANK_LINES * LINE_CYCLES;
    if (g_dec_armed) n = std::min(n, g_dec_base + uint64_t(g_dec_value) * 4);
    if (g_midi_pulses > 0) n = std::min(n, std::max(g_midi_next, c.cycles + 1));
    if (((g_irq_state & g_irq_enable) || g_dma_irq) && (c.msr & MSR_EE)) n = c.cycles;
    c.next_event = n;
}

void exception(Ctx& c, uint32_t vector) {
    g_in_irq = true;
    c.srr0 = c.pc_hint;
    c.srr1 = c.msr;
    c.msr &= ~(MSR_EE | 0x4000u /*PR*/ | 0x30u /*IR/DR*/);
    rt_call(c, ((c.srr1 & MSR_IP) ? 0xFFF00000u : 0u) + vector);
    c.msr = c.srr1;   // rfi
    g_in_irq = false;
}

[[noreturn]] void park() {
    g_shared.parked = true;
    for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
}

// The start of each VBlank: a new frame
void vblank_start() {
    {   // the game thread's own time over the frame just ended, without the waits
        const double now = board_seconds();
        if (g_last_vblank > 0) {
            g_shared.busy_us += uint64_t(std::max(now - g_last_vblank - g_wait, 0.0) * 1e6);
            g_shared.busy_frames++;
        }
        g_last_vblank = now;
        g_wait = 0;
    }
    g_frame++;
    g_shared.frames = g_frame;
    g_frame_start = g_next_phase;
    g_game->vblank(g_frame);
    video_snapshot();
    g_game->screen(g_frame);
    if (g_shared.hold && !g_fast) {
        // (a run at full speed asked for meanwhile, behind a menu, goes on at once)
        const double from = board_seconds();
        while (g_shared.hold && !g_shared.quit && !g_fast) std::this_thread::sleep_for(std::chrono::milliseconds(4));
        g_wait += board_seconds() - from;
        g_start = board_seconds() - double(g_frame) / g_cfg.frame_hz;   // on at real speed, not catching up
    }
    g_game->before_pace(g_frame);
    if (g_shared.realtime && !g_fast) pace_frame();
    if (g_shared.quit) park();   // the host is closing: stand still until the process ends
    const double by_refresh = g_by_refresh;
    g_game->sound_frame(by_refresh > 0 && g_shared.realtime && !g_fast ? by_refresh : g_cfg.frame_hz);
    g_midi_pulses = (g_midi_ctrl & 0x20) ? 128 : 0;
}

}  // namespace

// ---- The board's own API (board.h) ----
void board_init(const BoardConfig& config, BoardRoms roms, BoardGame* game, const std::string& eeprom_path) {
    g_cfg = config;
    if (!roms.crom.empty()) g_rom = std::move(roms);   // (none given: those put in board_roms() already)
    g_game = game ? game : &g_no_game;
    g_ram_buf.assign(RAM_SIZE, 0);
    g_ram = g_ram_buf.data();
    FRAME_CYCLES = uint64_t(double(g_cfg.cpu_hz) / g_cfg.frame_hz);
    LINE_CYCLES = FRAME_CYCLES / 424;
    if (!eeprom_path.empty()) g_eeprom.load(eeprom_path);
    g_shared.video_vram.assign(TILEGEN_SIZE, 0);
    g_shared.video_before.clear();
    g_security5881.reset(g_cfg.security_key, security_ram_word);
}

void board_run() {
    Ctx& c = g_ctx;
    c.msr = MSR_IP;
    c.next_event = 0;
    c.spr[287] = g_cfg.pvr;   // PVR
    g_start = board_seconds();
    int i = fn_index(g_cfg.boot);
    if (i < 0 || g_fn_table[i].addr != g_cfg.boot) {
        fprintf(stderr, "[board] the program has no function at the reset vector %08X\n", g_cfg.boot);
        return;
    }
    g_fn_table[i].fn(c);
    rt_call(c, c.lr);   // the boot code's jump to the program in RAM
    fprintf(stderr, "[board] the main program returned (unexpected)\n");
}

bool run_board_thread() {
#ifdef _WIN32
    HANDLE t = CreateThread(nullptr, 512u << 20,
                            [](LPVOID) -> DWORD { board_run(); return 0; }, nullptr,
                            STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) return false;
    CloseHandle(t);
    return true;
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, size_t(512) << 20);
    pthread_t t;
    bool ok = pthread_create(&t, &attr, [](void*) -> void* { board_run(); return nullptr; }, nullptr) == 0;
    pthread_attr_destroy(&attr);
    if (ok) pthread_detach(t);
    return ok;
#endif
}

BoardInputs& board_inputs() { return g_inputs; }
BoardRoms& board_roms() { return g_rom; }
BoardShared& board_shared() { return g_shared; }
Eeprom93C46& board_eeprom() { return g_eeprom; }
uint8_t board_written(uint32_t a) { return *dev_ptr(io_addr(a)); }
uint64_t board_frame() { return g_frame; }
double board_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void board_set_fast(bool fast) {
    if (g_fast && !fast) g_start = board_seconds() - double(g_frame) / g_cfg.frame_hz;
    g_fast = fast;
    g_fast_idle = fast;
}

void board_by_refresh(double hz) {
    {
        std::lock_guard<std::mutex> lock(g_refresh_mutex);
        g_by_refresh = hz;
    }
    if (hz <= 0) g_refresh_cv.notify_one();   // (a frame that waits for one goes by the clock)
}

void board_refreshed() {
    {
        std::lock_guard<std::mutex> lock(g_refresh_mutex);
        g_refreshes++;
    }
    g_refresh_cv.notify_one();
}

void board_step_frame() {
    g_frame++;
    g_shared.frames = g_frame;
    video_snapshot();
}

void board_publish(std::shared_ptr<R3DFrameState> state) {
    state->frame = ++g_r3d_frames;
    {
        std::lock_guard<std::mutex> lock(g_shared.r3d_mutex);
        if (g_shared.r3d_latest) state->pages = g_shared.r3d_latest->pages;
        g_shared.r3d_latest = std::move(state);
    }
    g_shared.r3d_cv.notify_all();
}

void board_resync() { g_start = board_seconds() - double(g_frame) / g_cfg.frame_hz; }

void board_read(uint32_t a, void* out, size_t n) {
    uint8_t* o = static_cast<uint8_t*>(out);
    while (n) {
        const size_t run = std::min<size_t>(n, 0x10000 - (a & 0xFFFF));
        auto it = g_dev.find(a >> 16);
        if (it == g_dev.end()) memset(o, 0, run);
        else memcpy(o, it->second.data() + (a & 0xFFFF), run);
        o += run, a += uint32_t(run), n -= run;
    }
}

void board_hold_events(bool held) {
    g_events_held = held;
    if (held) g_ctx.next_event = ~0ull;
    else schedule(g_ctx);
}

void board_log_reads(std::vector<uint32_t>* log) { g_read_log = log; }

void board_report() {
    printf("[board] frames %llu, cycles %llu, decrementer interrupts %llu\n", (unsigned long long)g_frame,
           (unsigned long long)g_ctx.cycles, (unsigned long long)g_dec_irqs);
    printf("[board] interrupts by bit:");
    for (int i = 0; i < 8; i++) printf(" %llu", (unsigned long long)g_irq_count[i]);
    printf("\n[board] functions called but not recompiled: %zu, untranslated instructions met: %zu\n",
           g_missing.size(), g_bad.size());
    for (auto& [addr, n] : g_missing) printf("  missing %08X  x%llu\n", addr, (unsigned long long)n);
    for (auto& [addr, n] : g_bad) printf("  bad     %08X  x%llu\n", addr, (unsigned long long)n);
    if (step1()) g_scsi.report();
}

void board_call_idle(bool on) { g_idle_call = on; }
bool board_in_interrupt() { return g_in_irq; }

void board_save_memory(BoardMemory& out) {
    out.pages.clear();
    out.shared.clear();
    // A Real3D page not written since the last frame closed is the one that
    // frame holds (only the game thread writes them; r3d_flush copies the dirty ones)
    const R3DFrameState* latest = g_shared.r3d_latest.get();
    for (auto& [key, page] : g_dev) {
        uint32_t region = key >> 8;
        if (latest && (region == 0x8C || region == 0x8E || region == 0x98) && !g_r3d_dirty.count(key))
            if (auto it = latest->pages.find(key); it != latest->pages.end()) {
                out.shared.emplace_back(key, it->second);
                continue;
            }
        out.pages.emplace_back(key, std::vector<uint8_t>(page.begin(), page.end()));
    }
    g_shared.texture_ram.copy_all(out.texture);
}

void board_load_memory(const BoardMemory& memory) {
    for (auto& [key, page] : g_dev) memset(page.data(), 0, page.size());
    for (auto& [key, page] : memory.pages) memcpy(dev_ptr(key << 16), page.data(), std::min<size_t>(page.size(), 0x10000));
    for (auto& [key, page] : memory.shared) memcpy(dev_ptr(key << 16), page->data(), 0x10000);
    for (auto& [key, page] : g_dev)
        if ((key >> 8) == 0x8C || (key >> 8) == 0x8E || (key >> 8) == 0x98) g_r3d_dirty.insert(key);
    g_r3d_last_dirty = 0xFFFFFFFF;
    g_tilegen_dirty = (1u << TILEGEN_PAGES) - 1;
    g_texture_fifo.clear();
    g_shared.texture_ram.load_all(memory.texture);
}

uint8_t board_midi_control() { return g_midi_ctrl; }
void board_set_midi_control(uint8_t v) { g_midi_ctrl = v; }

}  // namespace model3

using namespace model3;

// ---- What the recompiled code calls (ppc_rt.h) ----
void rt_print_recent() {
    fprintf(stderr, "  recent functions:");
    for (int i = 0; i < 16; i++) fprintf(stderr, " %08X", g_recent_fn[(g_recent_idx - 16 + i) & 63]);
    fprintf(stderr, "\n");
}

void rt_trace(Ctx& c, uint32_t fn) { g_game->entered(c, fn); }
void rt_idle(Ctx& c) { g_game->idle(c); }

static void log_read(uint32_t a, uint32_t size, uint32_t v) {
    if (g_read_log) g_read_log->insert(g_read_log->end(), {a, size, v});
}
uint8_t rt_rd8_slow(uint32_t a) {
    if (auto p = rom_ptr(a)) return *p;
    uint8_t v = dev_read8(a);
    log_read(a, 1, v);
    return v;
}
uint16_t rt_rd16_slow(uint32_t a) {
    if (auto p = rom_ptr(a)) return uint16_t(p[0] << 8 | p[1]);
    uint16_t v;
    if (plain_memory(a, 2) != Plain::No) {
        const uint8_t* p = dev_ptr(a);
        v = uint16_t(p[0] << 8 | p[1]);
    } else {
        v = uint16_t(dev_read8(a) << 8 | dev_read8(a + 1));
    }
    log_read(a, 2, v);
    return v;
}
uint32_t rt_rd32_slow(uint32_t a) {
    if (auto p = rom_ptr(a)) return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3];
    uint32_t v;
    if (plain_memory(a, 4) != Plain::No) {
        uint32_t w;
        memcpy(&w, dev_ptr(a), 4);
        v = bswap32(w);
    } else {
        v = uint32_t(dev_read8(a)) << 24 | dev_read8(a + 1) << 16 | dev_read8(a + 2) << 8 | dev_read8(a + 3);
    }
    log_read(a, 4, v);
    return v;
}
// Stores outside RAM and below the devices usually mean a bad pointer: the
// first ones are told, with the functions that led to them
static void wild_write(uint32_t a, uint32_t v) {
    static int told = 0;
    if (a >= RAM_SIZE && a < 0x80000000u && told < 8) {
        told++;
        fprintf(stderr, "[board] write outside RAM %08X = %08X (pc ~%08X, frame %llu)\n", a, v, g_ctx.pc_hint,
                (unsigned long long)g_frame);
        rt_print_recent();
    }
}

void rt_wr8_slow(uint32_t a, uint8_t v) {
    wild_write(a, v);
    dev_write8(a, v);
}
// A store to plain memory (plain_memory), as its bytes in memory order
static void plain_write(uint32_t a, const uint8_t* bytes, uint32_t n, Plain kind) {
    memcpy(dev_ptr(a), bytes, n);
    if (kind == Plain::R3D) mark_r3d_dirty(a >> 16);
    else if (kind == Plain::Memory) mark_tilegen_dirty(a);
    else if (kind == Plain::Fifo) g_texture_fifo.insert(g_texture_fifo.end(), bytes, bytes + n);
}
void rt_wr16_slow(uint32_t a, uint16_t v) {
    wild_write(a, v);
    const uint8_t bytes[2] = {uint8_t(v >> 8), uint8_t(v)};
    if (Plain kind = plain_memory(a, 2); kind != Plain::No) return plain_write(a, bytes, 2, kind);
    dev_write8(a, bytes[0]);
    dev_write8(a + 1, bytes[1]);
}
void rt_wr32_slow(uint32_t a, uint32_t v) {
    wild_write(a, v);
    const uint8_t bytes[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
    if (Plain kind = plain_memory(a, 4); kind != Plain::No) return plain_write(a, bytes, 4, kind);
    for (int i = 0; i < 4; i++) dev_write8(a + i, bytes[i]);
}

// Block copy for the Real3D DMA. Plain memories (RAM, ROM, the Real3D pages
// and the texture FIFO) are copied in runs that stay inside one 64 KB page,
// with the same side effects as the byte path (dirty pages, the FIFO's
// stream); registers and ports go through rd/wr so their side effects stay
// exact. `swap` reverses the bytes of each 32-bit word, word by word in
// address order, so overlapping RAM copies give what the per-word copy gave
void rt_dma_copy(uint32_t dst, uint32_t src, uint32_t n, bool swap) {
    if (swap) n &= ~3u;
    while (n) {
        uint32_t run = std::min(n, 0x10000 - (src & 0xFFFF));
        run = std::min(run, 0x10000 - (dst & 0xFFFF));
        if (swap) run &= ~3u;   // a word that straddles a page goes the slow way
        const uint8_t* sp = nullptr;
        if (src < RAM_SIZE) sp = g_ram + src;
        else if (src >= 0xFF000000) sp = rom_ptr(src);
        uint8_t* dp = nullptr;
        uint32_t region = dst >> 24;
        bool r3d = region == 0x8C || region == 0x8E || region == 0x98, fifo = region == 0x94;
        if (dst < RAM_SIZE) dp = g_ram + dst;
        else if (r3d || fifo) dp = dev_ptr(dst);
        if (!sp || !dp || !run) {   // a device: as the chip would, one byte (or word) at a time
            if (swap) {
                wr32(dst, bswap32(rd32(src)));
                dst += 4, src += 4, n -= 4;
            } else {
                wr8(dst, rd8(src));
                dst++, src++, n--;
            }
            continue;
        }
        if (swap) {
            for (uint32_t i = 0; i < run; i += 4) {
                uint8_t b0 = sp[i], b1 = sp[i + 1], b2 = sp[i + 2], b3 = sp[i + 3];
                dp[i] = b3, dp[i + 1] = b2, dp[i + 2] = b1, dp[i + 3] = b0;
            }
        } else {
            memmove(dp, sp, run);   // RAM to RAM may overlap
        }
        if (dst >= RAM_SIZE) {
            if (r3d) mark_r3d_dirty(dst >> 16);
            if (fifo) g_texture_fifo.insert(g_texture_fifo.end(), dp, dp + run);
        }
        dst += run, src += run, n -= run;
    }
}

void rt_call(Ctx& c, uint32_t addr) {
    if (g_game->call(c, addr)) return;
    if (addr == 0 && g_frame > 0) {   // a null function pointer (the cabinet restarts)
        static int told = 0;
        if (told++ < 3) {
            fprintf(stderr, "[board] call to address 0 (frame %llu, lr=%08X, r3=%08X)\n", (unsigned long long)g_frame,
                    c.lr, c.r[3]);
            rt_print_recent();
        }
    }
    int i = fn_index(addr);
    if (i >= 0 && g_fn_table[i].addr == addr) {
        g_fn_table[i].fn(c);
        return;
    }
    if (g_missing[addr]++ == 0) {
        fprintf(stderr, "[board] call to %08X, not recompiled (from ~%08X)\n", addr, c.pc_hint);
        rt_print_recent();
        g_game->missing(addr, c.pc_hint);
    }
}

void rt_bad(Ctx&, uint32_t addr) {
    if (g_bad[addr]++ == 0) fprintf(stderr, "[board] untranslated instruction at %08X\n", addr);
}

void rt_sc(Ctx& c, uint32_t addr) {
    c.pc_hint = addr;
    exception(c, 0xC00);
}

void rt_event(Ctx& c) {
    while (c.cycles >= g_next_phase && !last_frame_goes_on(c)) {
        switch (g_phase) {
        case 0:   // start of VBlank: a new frame
            vblank_start();
            g_phase = 1;
            g_next_phase = g_frame_start + VBLANK_LINES * LINE_CYCLES;
            break;
        case 1:   // end of VBlank
            g_irq_state |= 0x0D;
            g_midi_pulses = 0;
            g_phase = 2;
            g_next_phase = g_frame_start + (VBLANK_LINES + std::min<uint32_t>(383, flip_line())) * LINE_CYCLES;
            break;
        case 2:   // Real3D ping-pong flip (line set in tilegen register 0x08)
            g_real3d_status ^= 0x00000002;
            g_phase = 3;
            g_next_phase = g_frame_start + (VBLANK_LINES + 383) * LINE_CYCLES;
            break;
        case 3:   // start of the last active line: VBlank interrupt
            g_irq_state |= 0x02;
            g_phase = 0;
            g_next_phase = g_frame_start + FRAME_CYCLES;
            break;
        }
    }
    // MIDI interrupts while the sound board wants commands (during VBlank)
    if (g_midi_pulses > 0 && (g_midi_ctrl & 0x20) && (g_irq_enable & 0x40) && !(g_irq_state & 0x40) &&
        c.cycles >= g_midi_next) {
        g_irq_state |= 0x40;
        g_midi_pulses--;
        g_midi_next = c.cycles + 1000;
    }
    if (!g_in_irq && (c.msr & MSR_EE)) {
        if (g_dec_armed && c.cycles >= g_dec_base + uint64_t(g_dec_value) * 4) {
            g_dec_armed = false;
            g_dec_irqs++;
            exception(c, 0x900);
        }
        uint8_t pend = g_irq_state & g_irq_enable;
        if (pend || g_dma_irq) {
            for (int i = 0; i < 8; i++) if (pend & (1 << i)) g_irq_count[i]++;
            g_in_vblank_irq = pend & 0x02;
            exception(c, 0x500);
            g_in_vblank_irq = false;
        }
    }
    schedule(c);
}

uint32_t rt_mfspr(Ctx& c, uint32_t spr) {
    switch (spr) {
    case 22: return g_dec_value - uint32_t((c.cycles - g_dec_base) / 4);
    case 268: return uint32_t((c.cycles - g_tb_base) / 4);
    case 269: return uint32_t(((c.cycles - g_tb_base) / 4) >> 32);
    default: return c.spr[spr];
    }
}

void rt_mtspr(Ctx& c, uint32_t spr, uint32_t v) {
    if (spr == 22) {
        g_dec_value = v;
        g_dec_base = c.cycles;
        g_dec_armed = !(v & 0x80000000u);
        schedule(c);
        return;
    }
    if (spr == 284) {   // TBL: only used to reset it to 0
        g_tb_base = c.cycles - uint64_t(v) * 4;
        return;
    }
    c.spr[spr] = v;
}

void rt_mtmsr(Ctx& c, uint32_t v) {
    c.msr = v;
    schedule(c);
}

void rt_lswi(Ctx& c, uint32_t ea, int rd, int nb) {
    int r = rd - 1, i = 0;
    while (nb > 0) {
        if (i == 0) { r = (r + 1) & 31; c.r[r] = 0; }
        c.r[r] |= uint32_t(rd8(ea++)) << (24 - i);
        i = (i + 8) & 31;
        nb--;
    }
}

void rt_stswi(Ctx& c, uint32_t ea, int rs, int nb) {
    int r = rs - 1, i = 0;
    while (nb > 0) {
        if (i == 0) r = (r + 1) & 31;
        wr8(ea++, uint8_t(c.r[r] >> (24 - i)));
        i = (i + 8) & 31;
        nb--;
    }
}
