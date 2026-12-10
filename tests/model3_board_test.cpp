// The Model 3 board kit (model3/board) with a stand-in program in place of a
// game's build/gen: the frame's timeline and its interrupts, the devices the
// board decodes, the inputs, the security chip, the Real3D's memory as it is
// published, the 2D layers' copy and a game's hooks.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "board.h"
#include "fns.h"

using namespace model3;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

// What the stand-in program saw
uint32_t g_vblank_irqs = 0;
bool g_done = false;

// The interrupt handler at 0xFFF00500 (MSR IP set): counts the VBlank
// interrupts and acknowledges everything pending
void fn_FFF00500(Ctx& c) {
    ENTER(0xFFF00500);
    uint8_t pending = rd8(0xF0100018);
    if (pending & 0x02) g_vblank_irqs++;
    wr8(0xF0100018, pending);
}

// The program: the board's devices, then frames with interrupts on
void fn_FFF00100(Ctx& c) {
    ENTER(0xFFF00100);
    // Step 2.x mirror of the system devices, and the inputs
    wr8(0xF0040000, 0x00);   // bank 0
    CHECK(rd8(0xFE040004) == 0xFE);   // coin 1 held (the test sets it)
    CHECK(rd8(0xF0040008) == 0xDF);
    wr8(0xF004003C, 2);               // ADC from channel 2
    CHECK(rd8(0xF004003C) == 0x33);
    CHECK(rd8(0xF004003C) == 0x44);
    // The MPC106 sees itself and the Real3D on the PCI bus
    wr32(0xFEC00000, 0x00000080);     // (little-endian device: config address of device 0)
    CHECK(rd32(0xFEE00000) == 0x57100200);
    // The security chip hands back the game's copy of its text
    const char* text = "ABCD";
    for (int i = 0; i < 4; i++) wr8(0x1000 + i, uint8_t(text[i]));
    wr8(0xF01A0010, 0);
    CHECK(rd8(0xF01A001C) == 0xFF);   // the first read after the address
    uint8_t second = rd8(0xF01A001C);   // each read of 0x1C moves on: bits 24-31, then 16-23
    CHECK(second == 'B' && rd8(0xF01A001D) == 'A');
    // A device the game decodes itself
    CHECK(rd8(0xF0123456) == 0x5A);
    // Real3D memory and the frame it closes
    wr32(0x8E000000, 0x11223344);
    wr8(0x88000003, 0);
    // The 2D layers
    wr32(0xF1000000, 0xCAFEF00D);
    // Interrupts on: the VBlank's arrive
    wr8(0xF0100014, 0x02);
    rt_mtmsr(c, 0x8000 | 0x40);   // EE, vectors at 0xFFF00000
    while (model3::board_frame() < 6) {
        c.cycles += 5000;
        POLL(0xFFF00104);
    }
    g_done = true;
}

struct TestGame : BoardGame {
    uint64_t vblanks = 0;
    int closed = 0;
    bool read8(uint32_t a, uint8_t& v) override {
        if (a != 0xF0123456) return false;
        v = 0x5A;
        return true;
    }
    void vblank(uint64_t) override { vblanks++; }
    void closing_frame(R3DFrameState&) override { closed++; }
};

}  // namespace

const FnEntry g_fn_table[] = {{0xFFF00100, fn_FFF00100}, {0xFFF00500, fn_FFF00500}};
const int g_fn_count = 2;

int main() {
    BoardConfig cfg;
    cfg.security_text = 0x1000;
    cfg.security_words = 2;
    BoardRoms roms;
    roms.crom.assign(0x800000, 0);
    static TestGame game;
    board_init(cfg, std::move(roms), &game, "");
    board_shared().realtime = false;
    board_set_fast(true);
    board_inputs().system = 0xFE;
    board_inputs().player[0] = 0xDF;
    board_inputs().adc[2] = 0x33;
    board_inputs().adc[3] = 0x44;
    board_run();   // the stand-in returns after a few frames

    CHECK(g_done);
    CHECK(board_frame() >= 6);
    CHECK(game.vblanks == board_frame());
    CHECK(g_vblank_irqs >= 5);
    CHECK(game.closed == 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().r3d_mutex);
        auto& latest = board_shared().r3d_latest;
        CHECK(latest && latest->frame == 1);
        if (latest) {
            auto it = latest->pages.find(0x8E00);
            CHECK(it != latest->pages.end());
            if (it != latest->pages.end()) {
                uint32_t w;
                memcpy(&w, it->second->data(), 4);
                CHECK(w == 0x44332211);   // device words are the little-endian view of the bytes written
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        auto& v = board_shared().video_vram;
        CHECK(v.size() == TILEGEN_SIZE && v[0] == 0xCA && v[3] == 0x0D);
    }
    if (g_failures) return 1;
    printf("model3 board: all checks passed\n");
    return 0;
}
