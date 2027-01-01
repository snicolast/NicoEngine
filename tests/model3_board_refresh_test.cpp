// The Model 3 board's frames by a screen's refreshes (board_by_refresh): one
// for each that comes, its sound as long as it lasts, on by the clock when
// none does, and by the board's own clock before and after.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

#include "board.h"
#include "fns.h"

using namespace model3;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

std::atomic<bool> g_done{false};

// The program: nothing but vblanks going by
void fn_FFF00100(Ctx& c) {
    ENTER(0xFFF00100);
    while (!g_done) {
        c.cycles += 5000;
        POLL(0xFFF00104);
    }
}

struct TestGame : BoardGame {
    std::atomic<double> sound_hz{0};
    void sound_frame(double hz) override { sound_hz = hz; }
};

void sleep(double seconds) { std::this_thread::sleep_for(std::chrono::duration<double>(seconds)); }
uint64_t frames() { return board_shared().frames; }

}  // namespace

const FnEntry g_fn_table[] = {{0xFFF00100, fn_FFF00100}};
const int g_fn_count = 1;

int main() {
    BoardRoms roms;
    roms.crom.assign(0x800000, 0);
    static TestGame game;
    board_init({}, std::move(roms), &game, "");
    std::thread board([] { board_run(); });

    // Its own clock (a busy computer may be late, and catches up: never fast)
    sleep(0.2);
    uint64_t from = frames();
    double at = board_seconds();
    sleep(0.5);
    double own = double(frames() - from) / (board_seconds() - at);
    CHECK(own > 40 && own < 65 && game.sound_hz == 57.524);

    // By the refreshes: one each, however far apart they come (within the
    // frame's time it waits over its own)
    board_by_refresh(58);
    board_refreshed();
    sleep(0.012);   // (on its last frame by the clock, or the first by this)
    from = frames();
    int came = 0;
    for (int i = 0; i < 40; i++) {
        board_refreshed();
        came++;
        sleep(0.012);   // (faster than the board's own clock: only the refreshes can do it)
    }
    const int made = int(frames() - from);
    CHECK(made >= came - 2 && made <= came + 4);   // (a busy computer: one that came late)
    CHECK(game.sound_hz == 58);

    // None: on by the clock, at its speed
    sleep(0.1);
    from = frames(), at = board_seconds();
    sleep(0.5);
    own = double(frames() - from) / (board_seconds() - at);
    CHECK(own > 40 && own < 65);

    // Its own clock again, whether or not refreshes are still said
    board_by_refresh(0);
    sleep(0.1);
    from = frames(), at = board_seconds();
    for (int i = 0; i < 100; i++) board_refreshed(), sleep(0.004);
    own = double(frames() - from) / (board_seconds() - at);
    CHECK(own > 40 && own < 65 && game.sound_hz == 57.524);

    // Held, then on: still one each
    board_by_refresh(57.5);
    board_shared().hold = true;
    sleep(0.1);
    from = frames();
    board_refreshed();
    sleep(0.05);
    CHECK(frames() == from);
    board_shared().hold = false;
    sleep(0.05);
    from = frames();
    for (int i = 0; i < 20; i++) board_refreshed(), sleep(0.012);
    CHECK(int(frames() - from) >= 18 && int(frames() - from) <= 24);

    g_done = true;
    board.join();
    if (g_failures) return 1;
    printf("model3 board by the screen's refreshes: a frame each, on by the clock without them, and back to its own: all as expected\n");
    return 0;
}
