// A game's program kept as it is and put back later, in the same run: its
// CPU's registers, its RAM and the devices' memory (board.h, BoardMemory).
// What makes it possible: the recompiled code keeps the whole CPU in Ctx, and
// the PC's own stack only mirrors the program's calls. So a state taken at one
// of the program's waits for the vblank (an idle loop, BoardGame::idle) can be
// put back at any later pass through a wait with the same calls under it:
// usually its main loop's. The time goes on, and so do the buttons and the
// cabinet's settings chip. The sound board's memory is the game's to keep
// beside it (SoundBoard::save_state, GameState::sound).
//
// HomeState is what a game's main menu needs of it: the program kept as it was
// before its player began, and back there when they leave the game half way,
// without starting the program again.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

#include "board.h"
#include "ppc_rt.h"

namespace model3 {

struct GameState {
    std::vector<uint32_t> calls;   // where it was taken: calls_now()
    Ctx ctx{};
    std::vector<uint8_t> ram;
    BoardMemory memory;
    uint8_t midi_control = 0;
    std::vector<uint8_t> sound;    // the game's own to fill and to put back
};

// The return addresses on the program's stack, the innermost first
std::vector<uint32_t> calls_now(const Ctx& c);
// Both on the game's thread, at one of the program's waits and never inside an
// interrupt (board_in_interrupt). put_state: false, with nothing changed, at a
// wait with other calls under it than the one it was taken at
void take_state(const Ctx& c, GameState& out);
bool put_state(Ctx& c, const GameState& state);

class HomeState {
public:
    // Any thread: the program is kept, in the place of what was kept before, at its next wait
    void keep();
    // Any thread: it goes back to what was kept, at the next wait with the same
    // calls under it. false: nothing was ever kept
    bool go();
    bool kept() const { return kept_; }
    bool keeping() const { return asked_ == Keep; }
    bool going() const { return asked_ == Go; }

    // From BoardGame::idle, which comes while either is asked. What was done:
    // the game then takes, or puts back, what it keeps itself (state().sound)
    enum class Did { Nothing, Kept, Home };
    Did at_wait(Ctx& c);
    GameState& state() { return state_; }

private:
    enum Asked { None, Keep, Go };
    void done();

    std::atomic<Asked> asked_{None};
    std::atomic<bool> kept_{false};
    GameState state_;   // (the game's thread's)
};

}   // namespace model3
