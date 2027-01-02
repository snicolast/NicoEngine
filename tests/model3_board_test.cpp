// The Model 3 board kit (model3/board) with a stand-in program in place of a
// game's build/gen: the frame's timeline and its interrupts, the devices the
// board decodes, the inputs, the security chip, the Real3D's memory as it is
// published, the 2D layers' copy, a game's hooks and the state its main menu
// goes back to (game_state.h).
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "board.h"
#include "fns.h"
#include "game_state.h"

using namespace model3;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

// What the stand-in program saw
uint32_t g_vblank_irqs = 0;
bool g_done = false;

// The state a main menu goes back to, as a game keeps it
HomeState g_home;
int g_kept = 0, g_homes = 0;

// The interrupt handler at 0xFFF00500 (MSR IP set): counts the VBlank
// interrupts and acknowledges everything pending. In the VBlank's it moves a
// 2D layer and then writes the tile that goes with it, some lines later (the
// interrupt comes in the last one): the copy of the layers has both or none.
// The second takes longer than the whole VBlank: the next frame begins all the same
constexpr uint32_t SCROLL = 0xF1180068, TILE = 0xF10FC000;
bool g_begun_in_handler = false;
void fn_FFF00500(Ctx& c) {
    ENTER(0xFFF00500);
    uint8_t pending = rd8(0xF0100018);
    if (pending & 0x02) {
        g_vblank_irqs++;
        const uint64_t frame = board_frame();
        wr32(SCROLL, g_vblank_irqs);
        for (int i = 0; i < (g_vblank_irqs == 2 ? 80 : 4); i++) {
            c.cycles += 5000;
            POLL(0xFFF00504);
        }
        wr32(TILE, g_vblank_irqs);
        if (board_frame() != frame) g_begun_in_handler = g_vblank_irqs == 2;
        else CHECK(g_vblank_irqs != 2);
    }
    wr8(0xF0100018, pending);
}

// The program waits for its next vblank, in the function of this stack
void wait_vblank(Ctx& c, uint32_t stack) {
    c.r[1] = stack;
    const uint64_t frame = board_frame();
    while (board_frame() == frame) {
        c.cycles += 5000;
        IDLE(0xFFF00108);
    }
}

// Kept in the main loop (called from 0x50, 0x109D8), changed all over, and put
// back at the main loop's wait: not at a wait one call deeper, nor at another function's
void home_state(Ctx& c) {
    constexpr uint32_t MAIN = 0x7FDF00, DEEPER = 0x7FDE00, TOP = 0x7FDFF0;
    auto frame_of = [](uint32_t at, uint32_t caller, uint32_t back) { wr32(at, caller), wr32(caller + 4, back); };
    wr32(TOP, 0);
    frame_of(MAIN, 0x7FDF80, 0x000109D8), frame_of(0x7FDF80, TOP, 0x00000050);
    frame_of(DEEPER, MAIN, 0x00011D80);
    c.r[1] = MAIN;
    CHECK((calls_now(c) == std::vector<uint32_t>{0x000109D8, 0x00000050}));
    CHECK(!g_home.go() && !g_home.kept() && !g_home.going());   // (nothing to go back to yet)
    wait_vblank(c, MAIN);
    CHECK(g_kept == 0);   // (nothing asked)

    c.r[14] = 77, c.f[14].d = 1.5;
    wr32(0x2000, 0x01020304), wr32(0xF1000100, 0xAAAA5555), wr32(0x8E000040, 0x55667788);
    g_home.keep();
    CHECK(g_home.keeping());
    wait_vblank(c, MAIN);
    CHECK(g_kept == 1 && g_home.kept() && !g_home.keeping() && g_homes == 0);

    c.r[14] = 78, c.f[14].d = 2.5;
    wr32(0x2000, 0), wr32(0xF1000100, 0), wr32(0xF1700000, 9), wr32(0x8E000040, 0);
    CHECK(g_home.go());
    wait_vblank(c, DEEPER);
    CHECK(g_homes == 0 && g_home.going() && c.r[14] == 78 && rd32(0x2000) == 0);
    wr32(0x7FDF84, 0x000109DC);   // (the same stack under another function)
    wait_vblank(c, MAIN);
    CHECK(g_homes == 0 && g_home.going());
    wr32(0x7FDF84, 0x000109D8);
    const uint64_t cycles = c.cycles;
    wait_vblank(c, MAIN);
    CHECK(g_homes == 1 && !g_home.going() && g_home.kept());
    CHECK(c.r[14] == 77 && c.f[14].d == 1.5 && c.r[1] == MAIN && c.cycles > cycles);
    CHECK(rd32(0x2000) == 0x01020304 && rd32(0xF1000100) == 0xAAAA5555 && rd32(0xF1700000) == 0 && rd32(0x8E000040) == 0x55667788);
    CHECK(rd32(0xF1000000) == 0xCAFEF00D);   // (as it was before it was kept, too)
    wr32(0x2000, 5);
    CHECK(g_home.go());   // (and as often as it is asked)
    wait_vblank(c, MAIN);
    CHECK(g_homes == 2 && rd32(0x2000) == 0x01020304);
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
    home_state(c);
    g_done = true;
}

struct TestGame : BoardGame {
    uint64_t vblanks = 0, screens = 0, stepped = 0;
    int closed = 0;
    bool order_ok = true;   // screen after vblank, before_pace after screen, for the same frame
    uint64_t last_vblank = 0, last_screen = 0;
    int layers_split = 0;   // copies of the 2D layers made between what moves one and its tiles
    bool read8(uint32_t a, uint8_t& v) override {
        if (a != 0xF0123456) return false;
        v = 0x5A;
        return true;
    }
    void vblank(uint64_t frame) override {
        vblanks++;
        last_vblank = frame;
    }
    void screen(uint64_t frame) override {
        screens++;
        order_ok = order_ok && frame == last_vblank && frame == board_shared().video_frame;
        const auto& v = board_shared().video_vram;
        layers_split += memcmp(&v[SCROLL - 0xF1000000], &v[TILE - 0xF1000000], 4) != 0;
        last_screen = frame;
    }
    // A scene of the game's own on frame 3: a vblank of its count and a 3D
    // frame of its own, published as the board's
    void before_pace(uint64_t frame) override {
        order_ok = order_ok && frame == last_screen;
        if (frame != 3) return;
        board_step_frame();
        stepped++;
        auto own = std::make_shared<R3DFrameState>();
        own->extra = std::make_shared<int>(42);
        board_publish(std::move(own));
        board_resync();
    }
    void closing_frame(R3DFrameState&) override { closed++; }
    void idle(Ctx& c) override {
        switch (g_home.at_wait(c)) {
        case HomeState::Did::Nothing: break;
        case HomeState::Did::Kept: g_kept++; break;
        case HomeState::Did::Home: g_homes++; break;
        }
    }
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
    CHECK(game.vblanks + game.stepped == board_frame());
    CHECK(game.screens == game.vblanks && game.stepped == 1 && game.order_ok);
    CHECK(g_vblank_irqs >= 4);   // (one of the six frames is the game's own scene's)
    CHECK(g_begun_in_handler && game.layers_split == 1);   // (that of the second, and no other)
    CHECK(game.closed == 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().r3d_mutex);
        auto& latest = board_shared().r3d_latest;
        // the game's own frame (before_pace), on the pages of the board's last
        CHECK(latest && latest->frame == 2 && latest->extra && *static_cast<const int*>(latest->extra.get()) == 42);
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
    {   // the device memory as it stands, and outside any page written
        uint8_t b[4] = {1, 1, 1, 1}, none[2] = {1, 1};
        board_read(0xF1000000, b, 4);
        board_read(0xF1700000, none, 2);
        CHECK(b[0] == 0xCA && b[1] == 0xFE && b[2] == 0xF0 && b[3] == 0x0D && none[0] == 0 && none[1] == 0);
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
