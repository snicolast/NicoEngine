// The Model 3 board kit (model3/board) as a Step 1.5 board, with a stand-in
// program: the CROM's layout, the PCI bus without the 0xFE mirror, the
// 53C810's copies, the plain memories' quick way and the 2D layers' pages
// copied only when written, and what a game adds for its saved states (its
// own calls, the program's waits for the vblank, the devices' memory saved
// and put back).
#include <cstdio>
#include <cstring>

#include "board.h"
#include "fns.h"

using namespace model3;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

bool g_done = false;
uint64_t g_serial_before[TILEGEN_PAGES], g_serial_after[TILEGEN_PAGES];

void le32(uint32_t a, uint32_t v) {   // a word as a little-endian device stores it
    for (int i = 0; i < 4; i++) wr8(a + i, uint8_t(v >> (8 * i)));
}

void wait_frames(Ctx& c, uint64_t n) {
    const uint64_t to = board_frame() + n;
    while (board_frame() < to) {
        c.cycles += 5000;
        IDLE(0xFFF00104);
    }
}

void fn_FFF00100(Ctx& c) {
    ENTER(0xFFF00100);
    // The CROM: the fixed 2 MB at the top, the banked CROM's first 6 MB below
    // them, and the 0xFF000000 window on bank (~register 0x08) & 7
    CHECK(rd32(0xFFFFFFFC) == 0xF1F2F3F4);
    CHECK(rd8(0xFFE00000) == 0xF0);
    CHECK(rd8(0xFF800000) == 0xB0 && rd8(0xFFDFFFFF) == 0xB0);
    wr8(0xF0100008, 0xFE);   // bank 1
    CHECK(rd8(0xFF000000) == 0xB1);
    wr8(0xF0100008, 0xF7);   // bank 8: only the low three bits, bank 0
    CHECK(rd8(0xFF000000) == 0xB0);
    // No mirror of the system devices at 0xFExxxxxx on Step 1.x
    wr8(0xF0040000, 0x00);
    CHECK(rd8(0xF0040004) == 0xFE);
    CHECK(rd8(0xFE040004) == 0x00);
    // The PCI bus: the Real3D (Step 1.x's ID) and the 53C810
    le32(0xF0800CF8, 0x80006800);   // device 0x0D
    CHECK(rd8(0xF0C00CFC) == 0xDB && rd8(0xF0C00CFF) == 0x16);
    le32(0xF0800CF8, 0x80007000);   // device 0x0E
    CHECK(rd8(0xF0C00CFC) == 0x00 && rd8(0xF0C00CFD) == 0x10 && rd8(0xF0C00CFE) == 0x01);
    // No security chip, no JTAG chain: plain device memory
    CHECK(rd8(0xF01A001C) == 0x00);
    // The 53C810: a SCRIPTS program (little-endian words) of one Memory Move,
    // 16 bytes of RAM to polygon RAM, then INT
    for (int i = 0; i < 16; i++) wr8(0x2000 + i, uint8_t(0x10 + i));
    le32(0x3000, 0xC0000010), le32(0x3004, 0x00002000), le32(0x3008, 0x98000100);
    le32(0x300C, 0x98080000), le32(0x3010, 0x12345678);
    le32(0xC100002C, 0x00003000);   // DSP: its last byte starts the program
    CHECK(rd32(0x98000100) == 0x10111213 && rd32(0x9800010C) == 0x1C1D1E1F);
    CHECK((rd8(0xC1000014) & 0x01) != 0);   // ISTAT.DIP: the INT came
    CHECK((rd8(0xC100000C) & 0x04) != 0);   // DSTAT.SIR, cleared by reading it
    CHECK((rd8(0xC1000014) & 0x01) == 0);
    CHECK(rd32(0xC1000030) == 0x78563412);   // DSPS: the INT's word
    // The plain memories' quick way: halfwords and words, as the bytes would be
    wr32(0x8C000010, 0xA1B2C3D4);
    wr16(0x8C000014, 0xE5F6);
    CHECK(rd8(0x8C000010) == 0xA1 && rd8(0x8C000013) == 0xD4 && rd16(0x8C000014) == 0xE5F6);
    wr32(0x94000000, 0x01020304);   // the texture FIFO's stream
    // The 2D layers: a vblank later only the page written was copied again
    wait_frames(c, 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        memcpy(g_serial_before, board_shared().video_page_serial, sizeof g_serial_before);
    }
    wr32(0xF1020000, 0xCAFEF00D);
    wait_frames(c, 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        memcpy(g_serial_after, board_shared().video_page_serial, sizeof g_serial_after);
        CHECK(board_shared().video_vram[0x20000] == 0xCA && board_shared().video_vram[0x20003] == 0x0D);
        // ... and the vblank before's are still there, as they were
        CHECK(board_shared().video_before_frame + 1 == board_shared().video_frame);
        CHECK(board_shared().video_before.size() == TILEGEN_SIZE && board_shared().video_before[0x20000] == 0);
    }
    // Another page, and nothing: both have what was written in the vblanks between
    wr32(0xF1030000, 0x0BADF00D);
    wait_frames(c, 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        CHECK(board_shared().video_vram[0x20000] == 0xCA && board_shared().video_vram[0x30000] == 0x0B);
        CHECK(board_shared().video_before[0x20000] == 0xCA && board_shared().video_before[0x30000] == 0);
    }
    wait_frames(c, 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        CHECK(board_shared().video_vram[0x20000] == 0xCA && board_shared().video_vram[0x30000] == 0x0B);
        CHECK(board_shared().video_before[0x20000] == 0xCA && board_shared().video_before[0x30000] == 0x0B);
    }
    // A call the game answers, and one nobody does
    rt_call(c, 0x00001234);
    rt_call(c, 0x00005678);
    // The game's states: its hook at the wait for the vblank saves the
    // devices' memory, then they change, then it puts them back
    board_call_idle(true);
    wait_frames(c, 1);
    wr32(0xF1000000, 0x11111111);
    wr32(0x98000100, 0x22222222);
    board_call_idle(true);
    wait_frames(c, 1);
    CHECK(rd32(0xF1000000) == 0x00000000);
    CHECK(rd32(0x98000100) == 0x10111213);
    wait_frames(c, 1);
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        CHECK(board_shared().video_vram[0] == 0);
    }
    g_done = true;
}

struct TestGame : BoardGame {
    int calls = 0, idles = 0;
    uint32_t missed = 0;
    BoardMemory saved;
    bool call(Ctx&, uint32_t addr) override {
        if (addr != 0x00001234) return false;
        calls++;
        return true;
    }
    void missing(uint32_t addr, uint32_t) override {
        if (!missed) missed = addr;   // (the first: the boot's return to 0 comes after)
    }
    void idle(Ctx&) override {
        if (idles++ == 0) board_save_memory(saved);
        else board_load_memory(saved);
        board_call_idle(false);
    }
};

}  // namespace

const FnEntry g_fn_table[] = {{0xFFF00100, fn_FFF00100}};
const int g_fn_count = 1;

int main() {
    BoardConfig cfg;
    cfg.step = 15;
    cfg.cpu_hz = 100000000;
    cfg.pvr = 0;
    BoardRoms roms;
    roms.crom.assign(0x200000, 0xF0);
    roms.crom[0x1FFFFC] = 0xF1, roms.crom[0x1FFFFD] = 0xF2, roms.crom[0x1FFFFE] = 0xF3, roms.crom[0x1FFFFF] = 0xF4;
    roms.banked.assign(0x2000000, 0);
    for (size_t bank = 0; bank < 4; bank++) memset(&roms.banked[bank * 0x800000], int(0xB0 + bank), 0x800000);
    static TestGame game;
    board_init(cfg, std::move(roms), &game, "");
    board_shared().realtime = false;
    board_set_fast(true);
    board_inputs().system = 0xFE;
    board_run();

    CHECK(g_done);
    CHECK(game.calls == 1 && game.missed == 0x00005678);
    CHECK(game.idles == 2);
    CHECK(game.saved.texture.size() == 2048 * 2048);
    for (uint32_t p = 0; p < TILEGEN_PAGES; p++)
        CHECK(g_serial_after[p] == g_serial_before[p] + (p == 2 ? 1 : 0));
    {
        std::lock_guard<std::mutex> lock(board_shared().r3d_mutex);
        CHECK(!board_shared().r3d_latest);   // (no 3D frame closed)
    }
    if (g_failures) return 1;
    printf("model3 board, Step 1.5: all checks passed\n");
    return 0;
}
