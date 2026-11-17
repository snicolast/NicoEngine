// Sega Rally 2's steering wheel inside the engine (live_wheel.h)
#include "live_wheel.h"

#include <utility>

#include "gamepad.h"   // (the game's: what its wheel says to a menu)
#include "wheel.h"

namespace game {

namespace {

nico::Devices* g_devices = nullptr;
bool g_on = false;

// The game's own wheel code as the one the engine's devices tell of the joysticks
class Wheels final : public nico::Joysticks {
public:
    void added(uint32_t id) override { wheels_added(id); }
    void removed(uint32_t id) override { wheels_removed(id); }
    bool owns(uint32_t id) const override { return wheel_is_ours(id); }
} g_wheels;

// The game's text is Latin-1 and only its degree sign is past ASCII; the
// engine's is plain
std::string plain(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) == 0xB0) out += " deg";
        else out += static_cast<unsigned char>(c) < 0x80 ? c : '?';
    }
    return out;
}

std::vector<std::string> plain(const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    for (const std::string& l : lines) out.push_back(plain(l));
    return out;
}

}   // namespace

const char* const WHEEL_PAGE = "Wheel";

bool wheel_devices(nico::Devices* all) {
    if (g_devices == all) return g_on;
    if (g_devices && g_on) {
        g_devices->joysticks(nullptr);
        wheels_shutdown();
        g_on = false;
    }
    g_devices = all;
    if (all && all->joysticks(&g_wheels)) {
        wheels_init();
        g_on = true;
    }
    return g_on;
}

WheelNow wheel_drive(bool driving) {
    WheelNow now;
    if (!g_on) return now;
    std::vector<PadKey> none;   // (not in a menu)
    wheels_poll(driving, false, none);
    const WheelState& w = wheel_state();
    now.connected = w.connected;
    now.steer = w.steer, now.gas = w.gas, now.brake = w.brake;
    now.view = w.view, now.handbrake = w.handbrake;
    now.shift_up = w.shift_up, now.shift_down = w.shift_down, now.coin = w.coin, now.start = w.start;
    now.gear = w.gear;
    return now;
}

std::vector<nico::Menu::Key> wheel_in_menu(bool in_front) {
    std::vector<nico::Menu::Key> out;
    if (!g_on) return out;
    std::vector<PadKey> keys;
    wheels_poll(in_front, true, keys);
    using Key = nico::Menu::Key;
    for (const PadKey k : keys) {
        switch (k) {
        case PadKey::Up: out.push_back(Key::Up); break;
        case PadKey::Down: out.push_back(Key::Down); break;
        case PadKey::Left: out.push_back(Key::Left); break;
        case PadKey::Right: out.push_back(Key::Right); break;
        case PadKey::Accept: out.push_back(Key::Accept); break;
        case PadKey::Back: out.push_back(Key::Back); break;
        case PadKey::TabPrev: out.push_back(Key::PrevPage); break;
        case PadKey::TabNext: out.push_back(Key::NextPage); break;
        default: break;   // (START, and the pad's Y: nothing of this menu's)
        }
    }
    return out;
}

bool wheel_page_on() { return g_on; }

std::vector<nico::Row> wheel_page() {
    std::vector<nico::Row> out;
    if (!g_on) return out;
    for (const WheelRow& r : wheel_rows()) {
        nico::Row row;
        row.group = plain(r.group), row.label = plain(r.label), row.value = plain(r.value), row.hint = plain(r.hint);
        row.fill = r.fill;
        row.meter = r.meter == 1 ? nico::Row::Meter::Turn : r.meter == 2 ? nico::Row::Meter::Travel : r.meter == 3 ? nico::Row::Meter::Button : nico::Row::Meter::None;
        row.live = r.live;
        out.push_back(std::move(row));
    }
    return out;
}

nico::Prompt wheel_page_prompt() {
    nico::Prompt out;
    if (!g_on) return out;
    const WheelPrompt p = wheel_prompt();
    if (!p.on) return out;
    out.on = true;
    out.kicker = plain(p.kicker), out.title = plain(p.title), out.action = plain(p.action), out.hint = plain(p.hint);
    out.step = p.step, out.steps = p.steps;
    out.progress = p.progress, out.time_left = p.time_left;
    out.moving = plain(p.moving);
    if (p.done_age >= 0) out.done = plain(p.done), out.note = plain(p.note);   // (what was taken, for as long as the game shows it)
    out.lines = plain(p.lines), out.choices = plain(p.choices);
    return out;
}

void wheel_page_ask(const nico::Ask& what) {
    if (!g_on) return;
    switch (what.what) {
    case nico::Ask::What::Change: wheel_row_input(what.row, what.by < 0 ? -1 : 1); break;
    case nico::Ask::What::Clear: wheel_row_clear(what.row); break;
    case nico::Ask::What::Choose:
        // (not while it shows what it just took: the game's code would stop
        // counting that moment and leave its window up, listening to nothing.
        // The moment is a second long and goes by itself)
        if (const WheelPrompt p = wheel_prompt(); p.on && p.done_age < 0) wheel_prompt_choose(what.by);
        break;
    case nico::Ask::What::Stop: wheel_listen_cancel(); break;
    }
}

}   // namespace game
