// The Model 2 board kit (model2/board) without a program: the memory map of both boards, the
// shortcut that the recompiled code takes, the interrupts and timers, the sound board's UART,
// the players' inputs as each board gives them, the EEPROM, the battery's file, the geometry
// processor's program and FIFOs, and the display list. What a program sees when it runs on it
// is model2_board's (tests/model2_board/compare.py).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "bus.h"
#include "i960_rt.h"
#include "nvram.h"
#include "tgp_native.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

GenFn rt_lookup(uint32_t) { return nullptr; }   // no program: what its recompiled code would bring

namespace {

const std::string kFolder = "model2_board_test_data/";

uint8_t rom_byte(uint32_t at) { return uint8_t(at * 7 + (at >> 8) * 13 + 1); }
uint8_t data_byte(uint32_t at) { return uint8_t(at * 11 + (at >> 8) * 3 + 5); }

void write_file(const std::string& name, uint32_t size, uint8_t (*byte)(uint32_t)) {
    std::vector<char> v(size);
    for (uint32_t i = 0; i < size; i++) v[i] = char(byte(i));
    std::ofstream(kFolder + name, std::ios::binary).write(v.data(), std::streamsize(v.size()));
}

uint32_t word_of(uint8_t (*byte)(uint32_t), uint32_t at) {
    return uint32_t(byte(at)) | uint32_t(byte(at + 1)) << 8 | uint32_t(byte(at + 2)) << 16 | uint32_t(byte(at + 3)) << 24;
}

void power_on(Model2Kind kind) {
    Model2Board& b = bus_board();
    b.wiring = {};
    b.wiring.kind = kind;
    b.wiring.gun_range[0] = {100, 600, 30, 430};
    b.wiring.gun_range[1] = {90, 590, 20, 420};
    CHECK(bus_load((kFolder + "program.bin").c_str()));
}

// ---- Memory ----
void test_map(Model2Kind kind) {
    power_on(kind);
    const bool original = kind == Model2Kind::Original;
    CHECK(bus_read(0x1234, 4) == word_of(rom_byte, 0x1234));
    bus_write(0x1234, 0, 4);
    CHECK(bus_read(0x1234, 4) == word_of(rom_byte, 0x1234));   // ROM stays
    CHECK(bus_read(0x02000100, 4) == word_of(data_byte, 0x100));
    CHECK(bus_read(0x03FFFFF0, 4) == 0);                       // past the game's data ROM

    // 0x200000: 256 KB of RAM on the 2A; on the original 128 KB, then the program ROM again
    bus_write(0x00210000, 0x11223344, 4);
    CHECK(bus_read(0x00210000, 4) == 0x11223344);
    bus_write(0x00230000, 0x55667788, 4);
    CHECK(bus_read(0x00230000, 4) == (original ? word_of(rom_byte, 0x30000) : 0x55667788));
    CHECK(bus_ram(Ram::Board).size() == (original ? 0x20000u : 0x40000u));

    // The RAMs that are seen in several places
    const uint32_t mirrors[][2] = {{0x00900010, 0x00960010}, {0x01000020, 0x01100020}, {0x01000020, 0x01010020},
                                   {0x01080030, 0x01180030}, {0x12000040, 0x12200040}, {0x12400050, 0x12600050}};
    for (const auto& m : mirrors) {
        bus_write(m[1], 0xA5000000 | m[0], 4);
        CHECK(bus_read(m[0], 4) == (0xA5000000 | m[0]));
    }
    CHECK(bus_read(0x12400040, 4) != bus_read(0x12000040, 4));   // two texture RAMs
    CHECK(bus_read(0x01D00000, 4) == 0xFFFFFFFF);                // the battery RAM as new
    CHECK(bus_read(0x00700000, 4) == 0);                         // nothing there
    bus_write(0x00700000, 1, 4);

    // The recompiled code's shortcut gives what the map gives without it
    uint32_t state = 12345;
    auto dice = [&](uint32_t n) { state = state * 1103515245 + 12345; return (state >> 8) % n; };
    const uint32_t areas[] = {0x00000000, 0x001FFFF0, 0x0021FFF0, 0x0023FFF0, 0x00500000, 0x0050FFF8, 0x005FFFF0, 0x00900000,
                              0x0091FFF0, 0x01000000, 0x0100FFF0, 0x01080000, 0x010FFFF0, 0x01100000, 0x01800000, 0x01803FF0,
                              0x01810000, 0x0181BFF0, 0x01D00000, 0x02000000, 0x0200FFF0, 0x12000000, 0x123FFFF0, 0x12800000};
    for (int i = 0; i < 20000; i++) {
        const uint32_t a = areas[dice(sizeof areas / sizeof areas[0])] + dice(16), v = dice(1 << 24) * 251;
        auto bytes = [&](uint32_t at, int n) {
            uint32_t w = 0;
            for (int k = 0; k < n; k++) {
                const uint8_t*& page = rt_read_page[(at + uint32_t(k)) >> 16];
                const uint8_t* const kept = page;
                page = nullptr;
                w |= (bus_read(at + uint32_t(k), 1) & 0xFF) << (8 * k);
                page = kept;
            }
            return w;
        };
        switch (dice(6)) {
        case 0: CHECK(rd8(a) == bytes(a, 1)); break;
        case 1: CHECK(rd16(a) == bytes(a, 2)); break;
        case 2: CHECK(rd32(a) == bytes(a, 4)); break;
        case 3: if (rt_write_page[a >> 16]) { wr8(a, v); CHECK(bytes(a, 1) == (v & 0xFF)); } break;
        case 4: if (rt_write_page[a >> 16] && rt_write_page[(a + 1) >> 16]) { wr16(a, v); CHECK(bytes(a, 2) == (v & 0xFFFF)); } break;
        case 5: if (rt_write_page[a >> 16] && rt_write_page[(a + 3) >> 16]) { wr32(a, v); CHECK(bytes(a, 4) == v); } break;
        }
    }

    // The registers that only answer
    CHECK(bus_read(0x00980030, 4) == 0x48415400);                // the geometry processor's name
    bus_board().frames = 2;
    CHECK((bus_read(0x0098000C, 4) & 4) == 4);                   // which picture: every two frames
    bus_board().frames = 1;
    CHECK((bus_read(0x0098000C, 4) & 4) == 0);
    bus_write(0x10000000, 4, 4);                                 // and every frame, once the game asks for it
    CHECK(bus_read(0x10000000, 4) == 4 && (bus_read(0x0098000C, 4) & 4) == 4);
}

// ---- Interrupts and timers ----
struct Seen { int vblanks = 0; std::vector<uint8_t> sound; };

void test_time() {
    power_on(Model2Kind::CRX2A);
    Model2Board& b = bus_board();
    Seen seen;
    uint64_t clock = 0, notify = ~0ull;
    b.wiring.clock = &clock;
    b.wiring.notify = &notify;
    b.wiring.on_vblank = [](Model2Board&, void* s) { static_cast<Seen*>(s)->vblanks++; };
    b.wiring.on_vblank_ctx = &seen;
    b.wiring.on_sound_byte = [](Model2Board&, uint8_t v, void* s) { static_cast<Seen*>(s)->sound.push_back(v); };
    b.wiring.on_sound_ctx = &seen;

    // 57.52 pictures a second, 12.5 million instructions a second
    clock = b.next_event();
    CHECK(clock > 217000 && clock < 217500);
    b.advance(clock);
    CHECK(seen.vblanks == 1 && b.frames == 1 && !b.line(0));     // not enabled yet
    bus_write(0x00E80004, 0x0D, 4);                              // vblank and timers 0 and 1
    clock = b.next_event();
    b.advance(clock);
    CHECK(b.line(0) && bus_read(0x00E80000, 4) == 1);
    bus_write(0x00E80000, ~1u, 4);                               // acknowledged
    CHECK(!b.line(0) && b.dropped == 1);

    // A timer counts 25 MHz down, two an instruction, and tells the host when it ends
    bus_write(0x00F00000, 1000, 4);
    CHECK(notify == clock + 500);
    clock += 100;
    CHECK(bus_read(0x00F00000, 4) == 800);
    clock += 400;
    b.advance(clock);
    CHECK(b.line(2) && bus_read(0x00E80000, 4) == 4 && bus_read(0x00F00000, 4) == 0xFFFFF);
    bus_write(0x00F00008, 10, 4);                                // timer 2 is not enabled: it ends and says nothing
    clock += 5;
    b.advance(clock);
    CHECK(bus_read(0x00E80000, 4) == 4);

    // The UART to the sound board: mode, transmit on, and a byte every 320 microseconds
    bus_write(0x01C80002, 0x4E, 1);
    bus_write(0x00E80004, 0x400, 4);
    CHECK(!b.line(3));
    bus_write(0x01C80002, 0x01, 1);
    CHECK(b.line(3) && b.next_event() == clock);                 // ready: at the host's next look
    bus_write(0x00E80000, ~0x400u, 4);
    bus_write(0x01C80000, 0xA0, 1);
    CHECK(seen.sound == std::vector<uint8_t>{0xA0} && (bus_read(0x01C80002, 1) & 1) == 0 && !b.line(3));
    clock += Model2Board::UART_BYTE_INSNS;
    b.advance(clock);
    CHECK((bus_read(0x01C80002, 1) & 1) == 1 && b.line(3));
    CHECK(Model2Board::UART_BYTE_INSNS == 4000);
}

// ---- The players' inputs ----
void test_guns() {
    power_on(Model2Kind::CRX2A);
    Model2Board& b = bus_board();
    CHECK(b.gun[1] == 350 && b.gun[0] == 230 && b.gun[3] == 340 && b.gun[2] == 220);   // the middle, of each one's
    b.aim(0, 0.f, 0.f);
    CHECK(!b.offscreen[0] && b.gun[1] == 100 && b.gun[0] == 30);
    b.aim(0, 1.f, 1.f);
    CHECK(!b.offscreen[0] && b.gun[1] == 600 && b.gun[0] == 430);
    b.aim(1, 0.f, 1.f);
    CHECK(b.gun[3] == 90 && b.gun[2] == 420 && b.gun[1] == 600);
    for (const auto& off : {std::pair{-0.01f, 0.5f}, std::pair{0.5f, 1.01f}, std::pair{NAN, 0.5f}, std::pair{0.5f, NAN}}) {
        b.aim(0, off.first, off.second);
        CHECK(b.offscreen[0] && b.gun[1] == 100 && b.gun[0] == 30 && (b.offscreen_bits() & 3) == 1);
    }
    b.aim(0, 0.98f, 0.02f);                                      // near an edge is still on the screen
    CHECK((b.offscreen_bits() & 3) == 0);
    b.aim_side = 0.5f;                                           // a picture with half a screen more at each side
    b.aim(0, -0.1f, 0.5f);
    CHECK(!b.offscreen[0] && b.gun[1] == 50);
    b.aim(0, -0.5f, 0.5f);
    CHECK(!b.offscreen[0] && b.gun[1] == 0);                     // no lower than the gun board's 10 bits go
    b.aim(0, 1.5f, 0.5f);
    CHECK(!b.offscreen[0] && b.gun[1] == 850);
    b.aim(0, 1.51f, 0.5f);
    CHECK(b.offscreen[0]);
}

void test_io_chip() {
    power_on(Model2Kind::CRX2A);
    Model2Board& b = bus_board();
    b.in0 = uint8_t(~Model2Board::START1);
    b.in1 = uint8_t(~Model2Board::TRIGGER2);
    b.sw = 0x7F;
    CHECK(bus_read(0x01C00002, 1) == 0xEF && bus_read(0x01C00004, 1) == 0xFD && bus_read(0x01C0000C, 1) == 0x7F);
    b.aim(0, 1.f, 1.f);
    b.aim(1, 2.f, 0.f);
    const uint32_t expected[] = {430 & 0xFF, 430 >> 8, 600 & 0xFF, 600 >> 8, 20, 0, 90, 0, 0xFE};
    for (uint32_t i = 0; i < 9; i++) {
        bus_write(0x01C00014, i, 1);                             // which byte of the gun board
        CHECK(bus_read(0x01C00018, 1) == expected[i]);
    }
    bus_write(0x01C00010, 0xFE, 1);                              // port A as an output reads back
    bus_write(0x01C00000, 0x40, 1);
    CHECK(bus_read(0x01C00000, 1) == 0x40);
    CHECK(bus_read(0x01C00040, 4) == 0);                         // the original's I/O board is not here
}

void test_io_board() {
    power_on(Model2Kind::Original);
    Model2Board& b = bus_board();
    auto command = [&](uint8_t c) { bus_write(0x01C00040, c, 1); return bus_read(0x01C00040, 1) == 0 && bus_read(0x01C00042, 1) == 0x40; };
    b.in0 = uint8_t(~Model2Board::COIN1);
    b.in1 = uint8_t(~Model2Board::TRIGGER1);
    b.sw = 0x12, b.sw2 = 0x34, b.sw3 = 0x56;
    b.aim(0, 1.f, 1.f);
    b.aim(1, 2.f, 0.f);
    CHECK(bus_read(0x01C00010, 1) == 0);                         // nothing until the board is asked
    CHECK(command(1));
    CHECK(bus_read(0x01C00010, 1) == 0xFE && bus_read(0x01C00012, 1) == 0xFE && bus_read(0x01C00014, 1) == 0xFF);
    CHECK(bus_read(0x01C00016, 1) == 0x12 && bus_read(0x01C00018, 1) == 0x34 && bus_read(0x01C0001A, 1) == 0x56);
    const uint32_t expected[] = {430 & 0xFF, 430 >> 8, 600 & 0xFF, 600 >> 8, 20, 0, 90, 0, 0xFE};
    for (uint32_t i = 0; i < 9; i++) CHECK(bus_read(0x01C00100 + i * 2, 1) == expected[i]);
    // Its EEPROM: saved from the shared RAM, and loaded back into it
    for (uint32_t i = 0; i < 128; i++) bus_write(0x01C00200 + i * 2, i * 3, 1);
    CHECK(command(2) && b.eeprom.writes == 1 && b.eeprom.mem[1] == 0x0906);
    for (uint32_t i = 0; i < 128; i++) bus_write(0x01C00200 + i * 2, 0, 1);
    CHECK(command(3) && bus_read(0x01C00200 + 127 * 2, 1) == ((127 * 3) & 0xFF));
}

// ---- The EEPROM, bit by bit as the 2A's I/O chip drives it ----
void test_eeprom() {
    Eeprom93c46 e;
    auto bit = [&](bool di) { e.lines(di, false, true); e.lines(di, true, true); };
    auto idle = [&] { e.lines(false, false, false); };
    auto command = [&](int opcode, int address) {
        idle();
        e.lines(false, false, true);
        bit(true);
        for (int i = 1; i >= 0; i--) bit((opcode >> i) & 1);
        for (int i = 5; i >= 0; i--) bit((address >> i) & 1);
    };
    auto send = [&](unsigned v) { for (int i = 15; i >= 0; i--) bit((v >> i) & 1); idle(); };
    auto next = [&] { unsigned v = 0; for (int i = 0; i < 16; i++) { bit(false); v = v << 1 | (e.out() ? 1u : 0u); } return v; };
    CHECK(e.mem[5] == 0xFFFF);
    command(1, 5); send(0x1234);
    CHECK(e.mem[5] == 0xFFFF);                                   // no write before it is allowed
    command(0, 0x30); idle();
    command(1, 5); send(0x1234);
    command(1, 6); send(0xBEEF);
    CHECK(e.mem[5] == 0x1234 && e.mem[6] == 0xBEEF && e.writes == 2);
    command(2, 5);
    CHECK(!e.out());                                             // a zero first, then word after word
    CHECK(next() == 0x1234 && next() == 0xBEEF);
    idle();
    CHECK(e.out());
    command(3, 5); idle();
    CHECK(e.mem[5] == 0xFFFF);                                   // erased
    command(0, 0x10); send(0x5AA5);
    CHECK(e.mem[0] == 0x5AA5 && e.mem[63] == 0x5AA5);            // all at once
    command(0, 0x00); idle();
    command(1, 7); send(0x1111);
    CHECK(e.mem[7] == 0x5AA5);                                   // not allowed again
}

// ---- What the battery keeps ----
void test_nvram() {
    const std::string path = kFolder + "test.nv";
    std::filesystem::remove(path);
    power_on(Model2Kind::CRX2A);
    Nvram nv;
    nv.path = path;
    nv.id = {'T', 'E', 'S', 'T', '1', 0, 0, 0};
    nv.load();                                                   // there is none: as new
    CHECK(bus_read(0x01D00000, 4) == 0xFFFFFFFF);
    bus_write(0x01D00000, 0x01020304, 4);
    bus_board().eeprom.mem[3] = 0xABCD;
    nv.save();
    CHECK(std::filesystem::exists(path) && std::filesystem::file_size(path) == 8 + 128 + 0x4000);
    bus_write(0x01D03FFC, 0x05060708, 4);
    nv.save_later();
    nv.stop();
    power_on(Model2Kind::CRX2A);
    CHECK(bus_read(0x01D00000, 4) == 0xFFFFFFFF && bus_board().eeprom.mem[3] == 0xFFFF);
    Nvram other;                                                 // another game's file is not read
    other.path = path;
    other.id = {'O', 'T', 'H', 'E', 'R', 0, 0, 0};
    other.load();
    CHECK(bus_read(0x01D00000, 4) == 0xFFFFFFFF);
    Nvram again;
    again.path = path;
    again.id = nv.id;
    again.load();
    CHECK(bus_read(0x01D00000, 4) == 0x01020304 && bus_read(0x01D03FFC, 4) == 0x05060708 && bus_board().eeprom.mem[3] == 0xABCD);
}

// ---- The geometry processor and the display list ----
// Its program: takes a number and gives it back; takes an address and gives what its data ROM
// has there; and again
constexpr uint32_t move(uint32_t src, uint32_t dst) { return 0x07u << 26 | 7u << 18 | (6u << 6 | dst) << 9 | src; }
constexpr uint32_t kIn = 0x21, kOut = 0x22, kBank = 0x23, kA = 0x10, kX1 = 0x03;
const uint32_t kProgram[] = {
    move(kIn, kA), move(kA, kOut), move(kIn, kBank), move(kIn, kX1),
    0x07u << 26 | 7u << 18 | (4u << 6 | kA) << 9 | 0x080,        // from the bank, at x1
    move(kA, kOut), 0x2Fu << 26 | 0x16u << 20};
int g_native_runs = 0;

void test_tgp() {
    power_on(Model2Kind::Original);
    Model2Board& b = bus_board();
    auto upload = [&] {
        bus_write(0x00980000, 0x80000000, 4);
        for (uint32_t w : kProgram) bus_write(0x00884000, w, 4);
        bus_write(0x00980000, 0, 4);
    };
    upload();
    CHECK(b.tgp.boots == 1 && b.tgp.coprocnt == 7);
    CHECK(bus_read(0x00980004, 4) == 1);                         // nothing to take
    bus_write(0x00884000, 0x3F800000, 4);
    CHECK(bus_read(0x00980004, 4) == 0 && bus_read(0x00884000, 4) == 0x3F800000);
    bus_write(0x00884000, 0x800000, 4);
    bus_write(0x00884000, 0x12, 4);
    CHECK(bus_read(0x00884000, 4) == word_of(data_byte, 0x12 * 4));   // copro_data.bin, a word an address
    bus_write(0x00900040, 0xCAFEF00D, 4);
    bus_write(0x00884000, 0, 4);
    bus_read(0x00884000, 4);
    bus_write(0x00884000, 0x400000, 4);
    bus_write(0x00884000, 0x10, 4);
    CHECK(bus_read(0x00884000, 4) == 0xCAFEF00D);                // the buffer RAM, which both see
    CHECK(b.tgp.cpu.unimpl == 0 && b.tgp.empty_pops == 0);
    bus_read(0x00884000, 4);
    CHECK(b.tgp.empty_pops == 1);

    // A translated program is used only if it is the one uploaded, word for word
    static uint32_t words[7];
    std::memcpy(words, kProgram, sizeof words);
    static const TgpNative native{words, 7, [](Mb86233&) { g_native_runs++; return false; }};
    for (const bool same : {true, false}) {
        words[3] ^= same ? 0 : 1;
        power_on(Model2Kind::Original);
        b.wiring.tgp_native = &native;
        b.connect();
        g_native_runs = 0;
        upload();
        bus_write(0x00884000, 42, 4);
        CHECK(bus_read(0x00884000, 4) == 42);                    // (this one gives everything back to the interpreter)
        CHECK(b.tgp.native_ok == same && (g_native_runs > 0) == same);
    }

    // The display list, into the buffer RAM where the game says
    bus_write(0x00801008, 0x200, 4);
    bus_write(0x00804000, 0x12345678, 4);
    bus_write(0x00800010, 0x00000123, 4);                        // a command: its number is in the address
    CHECK(bus_read(0x00900200, 4) == 0x12345678 && bus_read(0x00900204, 4) == (1u << 23 | 0x123) && b.geo_writes == 2);
    CHECK(bus_read(0x00802008, 4) == 0x208);
}

}  // namespace

int main() {
    std::filesystem::create_directories(kFolder);
    write_file("program.bin", 0x40000, rom_byte);
    write_file("data.bin", 0x20000, data_byte);
    write_file("copro_data.bin", 0x400, data_byte);
    test_map(Model2Kind::CRX2A);
    test_map(Model2Kind::Original);
    test_time();
    test_guns();
    test_io_chip();
    test_io_board();
    test_eeprom();
    test_nvram();
    test_tgp();
    std::error_code ignored;
    std::filesystem::remove_all(kFolder, ignored);
    if (g_failures) { fprintf(stderr, "%d failures\n", g_failures); return 1; }
    printf("Model 2 board: all passed\n");
    return 0;
}
