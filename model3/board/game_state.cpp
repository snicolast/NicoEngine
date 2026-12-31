#include "game_state.h"

#include <cstring>

namespace model3 {

std::vector<uint32_t> calls_now(const Ctx& c) {
    constexpr size_t MOST = 32;
    std::vector<uint32_t> calls;
    uint32_t sp = c.r[1];
    while (sp && sp < RAM_SIZE - 8 && calls.size() < MOST) {
        const uint32_t caller = rd32(sp);
        if (caller <= sp || caller >= RAM_SIZE - 8) break;
        calls.push_back(rd32(caller + 4));
        sp = caller;
    }
    return calls;
}

void take_state(const Ctx& c, GameState& out) {
    out.calls = calls_now(c);
    out.ctx = c;
    out.ram.assign(g_ram, g_ram + RAM_SIZE);
    board_save_memory(out.memory);
    out.midi_control = board_midi_control();
    out.sound.clear();
}

bool put_state(Ctx& c, const GameState& state) {
    if (state.ram.size() != RAM_SIZE || c.r[1] != state.ctx.r[1] || calls_now(c) != state.calls) return false;
    const uint64_t cycles = c.cycles, next_event = c.next_event;   // (the time goes on)
    c = state.ctx;
    c.cycles = cycles, c.next_event = next_event;
    memcpy(g_ram, state.ram.data(), RAM_SIZE);
    board_load_memory(state.memory);
    board_set_midi_control(state.midi_control);
    return true;
}

void HomeState::keep() {
    asked_ = Keep;
    board_call_idle(true);
}

bool HomeState::go() {
    if (!kept_) return false;
    asked_ = Go;
    board_call_idle(true);
    return true;
}

void HomeState::done() {
    asked_ = None;
    board_call_idle(false);
}

HomeState::Did HomeState::at_wait(Ctx& c) {
    if (asked_ == None || board_in_interrupt()) return Did::Nothing;
    if (asked_ == Keep) {
        take_state(c, state_);
        kept_ = true;
        done();
        return Did::Kept;
    }
    if (!put_state(c, state_)) return Did::Nothing;   // (a loading screen's own loop: again at the next wait)
    done();
    return Did::Home;
}

}   // namespace model3
