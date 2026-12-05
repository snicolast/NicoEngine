// What the keyboard, the mouse and a gamepad do to a cabinet's flight lever
// (the engine's lever module, modules/lever.h), with no game and no device:
// the keys, the mouse and the pads are made up here, and the game is one
// that says what Star Wars Trilogy says (the game it was first made for).
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "controls.h"
#include "lever.h"

using Lever = nico::lever::State;
using nico::lever::Pilot;
using nico::Pad;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

constexpr int KEY_SPACE = 0x20, KEY_CTRL = 0x11, KEY_LEFT = 0x25, KEY_UP = 0x26, KEY_RIGHT = 0x27, KEY_DOWN = 0x28, KEY_F2 = 0x71, KEY_F3 = 0x72;
constexpr int MOUSE_LEFT = 0x01, MOUSE_RIGHT = 0x02, MOUSE_MIDDLE = 0x04;

bool near(float a, float b, float by = 1e-4f) { return std::fabs(a - b) <= by; }

// What the game says: how wide its view is now, and as Star Wars Trilogy
// says it, the lever's whole travel takes the sight over 1 / 1.2 of the
// view, on a screen of 496 by 384
const std::vector<std::string> NAMES = {"Trigger", "Second trigger", "EVENT button"};

nico::lever::Seen S(float wide) {
    nico::lever::Seen s;
    s.wide = wide, s.travel = 1.2f, s.aspect = 496.0f / 384.0f;
    return s;
}

// Pads made up by hand
class Pads final : public nico::Devices {
public:
    Pad pads[PADS];
    const Pad& pad(int i) const override { return pads[i]; }
    void rumble(int, float, float, int) override {}
    void rumble_triggers(int, float, float, int) override {}
    bool joysticks(nico::Joysticks*) override { return false; }
};

struct Keys {
    std::set<int> down;
    std::function<bool(int)> held = [this](int vk) { return down.count(vk) != 0; };
};

void test_keyboard() {
    Pilot pilot;
    Keys keys;
    double t = 10;
    auto step = [&](double dt = 1.0 / 60) { return pilot.step(&keys.held, nullptr, nullptr, S(1.0f), t += dt); };

    // Nothing held: the cabinet at rest, the lever let go
    Lever d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f && !d.button[0] && !d.button[1] && !d.button[2]);
    CHECK(!d.coin[0] && !d.coin[1] && !d.start[0] && !d.start[1] && !d.test && !d.service && !d.press_coin && !d.press_start && d.pad == -1);
    CHECK(!d.pad_pressed[0] && !d.pad_pressed[1]);

    // The buttons are held as the keys are
    keys.down = {'5', '2', KEY_F2, KEY_SPACE, 'E'};
    d = step();
    CHECK(d.coin[0] && !d.coin[1] && !d.start[0] && d.start[1] && d.test && !d.service && d.button[0] && !d.button[1] && d.button[2]);
    keys.down = {'6', '1', KEY_F3, KEY_CTRL};
    d = step();
    CHECK(!d.coin[0] && d.coin[1] && d.start[0] && !d.start[1] && !d.test && d.service && !d.button[0] && d.button[1] && !d.button[2]);

    // The arrows hold the lever all the way over, at once, and let it go
    keys.down = {KEY_RIGHT};
    d = step();
    CHECK(d.x == 1.0f && d.y == 0.5f);
    keys.down = {KEY_LEFT, KEY_UP};
    d = step();
    CHECK(d.x == 0.0f && d.y == 0.0f);
    keys.down = {KEY_DOWN};
    d = step();
    CHECK(d.x == 0.5f && d.y == 1.0f);
    keys.down = {KEY_LEFT, KEY_RIGHT, KEY_DOWN, KEY_UP};   // (against each other: nowhere)
    d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f);
    keys.down.clear();
    d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f);

    // The mouse's buttons are the lever's too
    keys.down = {MOUSE_LEFT};
    CHECK(step().button[0] && !step().button[1] && !step().button[2]);
    keys.down = {MOUSE_RIGHT};
    d = step();
    CHECK(!d.button[0] && d.button[1] && !d.button[2]);
    keys.down = {MOUSE_MIDDLE};
    d = step();
    CHECK(!d.button[0] && !d.button[1] && d.button[2]);

    // The window behind another, or the game held: nothing is
    keys.down = {'5', '1', KEY_SPACE, KEY_CTRL, 'E', KEY_RIGHT, KEY_F2, KEY_F3, '6', '2', MOUSE_LEFT};
    d = pilot.step(nullptr, nullptr, nullptr, S(1.0f), t += 1.0 / 60);
    CHECK(!d.coin[0] && !d.coin[1] && !d.start[0] && !d.start[1] && !d.test && !d.service && !d.button[0] && !d.button[1] && !d.button[2]);
    CHECK(d.x == 0.5f && d.y == 0.5f);
}

void test_mouse() {
    // The lever for the sight to be where the mouse points: the middle is the
    // middle, the sight's travel a sixth short of the screen's, the lever's
    // whole travel and no more
    CHECK(nico::lever::lever_for_sight(0.5f, 1.0f, 1.2f) == 0.5f);
    CHECK(near(nico::lever::lever_for_sight(0.75f, 1.0f, 1.2f), 0.8f) && near(nico::lever::lever_for_sight(0.25f, 1.0f, 1.2f), 0.2f));
    CHECK(nico::lever::lever_for_sight(0.95f, 1.0f, 1.2f) == 1.0f && nico::lever::lever_for_sight(0.02f, 1.0f, 1.2f) == 0.0f && nico::lever::lever_for_sight(-3.0f, 1.0f, 1.2f) == 0.0f);
    // A wider view: the lever's travel is the whole of it
    CHECK(near(nico::lever::lever_for_sight(0.75f, 1.5f, 1.2f), 0.7f) && near(nico::lever::lever_for_sight(1.0f, 1.5f, 1.2f), 0.9f) && nico::lever::lever_for_sight(1.2f, 1.5f, 1.2f) == 1.0f);
    CHECK(near(nico::lever::lever_for_sight(0.75f, 0.5f, 1.2f), 0.8f) && near(nico::lever::lever_for_sight(0.75f, 9.0f, 1.2f), 0.6f));   // (1 to 3 times, as the game)

    Pilot pilot;
    Keys keys;
    double t = 10;
    float at[2] = {0.75f, 0.25f};
    Lever d = pilot.step(&keys.held, nullptr, at, S(1.0f), t += 1.0 / 60);
    CHECK(near(d.x, 0.8f) && near(d.y, 0.2f));
    // (across, the view's width counts; down, never)
    d = pilot.step(&keys.held, nullptr, at, S(1.5f), t += 1.0 / 60);
    CHECK(near(d.x, 0.7f) && near(d.y, 0.2f));
    // The arrows over it while held, both ways at once (up alone: straight
    // up); let go, the lever is back where the mouse points
    keys.down = {KEY_LEFT};
    d = pilot.step(&keys.held, nullptr, at, S(1.0f), t += 1.0 / 60);
    CHECK(d.x == 0.0f && d.y == 0.5f);
    keys.down = {KEY_UP};
    d = pilot.step(&keys.held, nullptr, at, S(1.0f), t += 1.0 / 60);
    CHECK(d.x == 0.5f && d.y == 0.0f);
    keys.down.clear();
    d = pilot.step(&keys.held, nullptr, at, S(1.0f), t += 1.0 / 60);
    CHECK(near(d.x, 0.8f) && near(d.y, 0.2f));
    // The mouse nowhere known: the lever stays where it was left
    d = pilot.step(&keys.held, nullptr, nullptr, S(1.0f), t += 1.0 / 60);
    CHECK(near(d.x, 0.8f) && near(d.y, 0.2f));
    // ... and through the game being held
    d = pilot.step(nullptr, nullptr, nullptr, S(1.0f), t += 1.0 / 60);
    CHECK(near(d.x, 0.8f) && near(d.y, 0.2f));

    // Mouse aim off: it is not read, nor are its buttons
    CHECK(pilot.set("mouse_aim", 0));
    at[0] = 0.5f, at[1] = 0.5f;
    keys.down = {MOUSE_LEFT, MOUSE_RIGHT, MOUSE_MIDDLE};
    d = pilot.step(&keys.held, nullptr, at, S(1.0f), t += 1.0 / 60);
    CHECK(near(d.x, 0.8f) && near(d.y, 0.2f) && !d.button[0] && !d.button[1] && !d.button[2]);
}

void test_pad_sight() {
    Pilot pilot;
    Keys keys;
    Pads pads;
    double t = 10;
    auto step = [&](const float* at = nullptr, double dt = 1.0 / 60) { return pilot.step(&keys.held, &pads, at, S(1.0f), t += dt); };

    // No pad: none flies
    CHECK(step().pad == -1);
    Pad& pad = pads.pads[1];
    pad.connected = true;
    Lever d = step();
    CHECK(d.pad == 1 && d.x == 0.5f && d.y == 0.5f);

    // A stick inside its dead zone moves nothing
    pad.stick[0][0] = 0.14f;
    for (int i = 0; i < 30; i++) d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f);
    // Pushed half way, the sight moves, gently; and stays where it is left
    pad.stick[0][0] = 0.535f;   // (half its travel past the dead zone)
    d = step();
    const float slow = d.x - 0.5f;
    CHECK(slow > 0 && d.y == 0.5f);
    CHECK(near(slow, (0.3f * 0.5f + 0.7f * 0.25f) * 1.8f / 60, 1e-4f));
    pad.stick[0][0] = 0;
    const float left_at = d.x;
    for (int i = 0; i < 30; i++) d = step();
    CHECK(d.x == left_at && d.y == 0.5f);
    // All the way: 1.8 screen widths a second, and faster after a moment (up to 70% more)
    pad.stick[0][0] = -1.0f;
    d = step();
    const float fast = left_at - d.x;
    CHECK(near(fast, 1.8f / 60, 1e-4f) && fast > 3 * slow);
    float before = d.x;
    for (int i = 0; i < 8; i++) before = d.x, d = step();   // (a seventh of a second on)
    CHECK(before - d.x > fast * 1.02f && before - d.x <= fast * 1.7f + 1e-4f);
    for (int i = 0; i < 60; i++) d = step();
    CHECK(d.x == 0.0f);   // (no farther than the lever goes)
    // Up and down as many pixels as across, so more of the lever's travel
    pad.stick[0][0] = 0;
    for (int i = 0; i < 3; i++) d = step();   // (the speed-up is over once the stick is let go)
    pad.stick[1][1] = 1.0f;   // (the right stick too)
    d = step();
    CHECK(near(d.y - 0.5f, 1.8f / 60 * 496.0f / 384.0f, 1e-4f) && d.x == 0.0f);
    pad.stick[1][1] = 0;
    // A stick pressed: the sight back in the middle
    pad.pressed[Pad::RightStick] = true;
    d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f);
    pad.pressed[Pad::RightStick] = false;

    // The stick speed: each step about 19% faster, four of them twice as fast
    CHECK(pilot.set("pad_stick_speed", 9) && !pilot.set("pad_stick_speed", 0) && !pilot.set("pad_stick_speed", 11));
    pad.stick[0][0] = 1.0f;
    d = step();
    CHECK(near(d.x - 0.5f, 2 * 1.8f / 60, 1e-4f));
    pad.stick[0][0] = 0;
    CHECK(pilot.set("pad_stick_speed", 5));

    // The mouse and the pad: whichever moved last aims
    float at[2] = {0.25f, 0.75f};
    d = step(at);
    CHECK(near(d.x, 0.2f) && near(d.y, 0.8f));   // the mouse came
    pad.stick[0][0] = 1.0f;
    d = step(at);
    CHECK(d.x > 0.2f + 0.02f && near(d.y, 0.8f));   // the pad, from where the mouse left the sight
    pad.stick[0][0] = 0;
    const float pad_left = d.x;
    d = step(at);
    CHECK(d.x == pad_left);   // (the mouse lying still does not take it back)
    at[0] = 0.26f;
    d = step(at);
    CHECK(near(d.x, nico::lever::lever_for_sight(0.26f, 1.0f, 1.2f)));   // moved: it aims again

    // A long stop between two pictures moves the sight no more than a twentieth of a second does
    pad.stick[0][0] = 0.535f;
    pad.stick[0][1] = 0;
    d = step(at);
    const float from = d.x;
    d = step(at, 3.0);
    CHECK(near(d.x - from, (0.3f * 0.5f + 0.7f * 0.25f) * 1.8f * 0.05f, 1e-4f));
}

void test_pad_lever() {
    Pilot pilot;
    Keys keys;
    Pads pads;
    double t = 10;
    auto step = [&](const float* at = nullptr) { return pilot.step(&keys.held, &pads, at, S(1.0f), t += 1.0 / 60); };
    CHECK(pilot.set("pad_sticks", 1) && !pilot.set("pad_sticks", 2));
    Pad& pad = pads.pads[0];
    pad.connected = true;
    step();

    // The stick is the lever: it swings over in a sixth of a second, not at once
    pad.stick[0][0] = 1.0f;
    Lever d = step();
    CHECK(near(d.x, 0.5f + 3.0f / 60) && d.y == 0.5f);
    for (int i = 0; i < 8; i++) d = step();
    CHECK(near(d.x, 0.5f + 9 * 3.0f / 60, 1e-3f));
    for (int i = 0; i < 4; i++) d = step();
    CHECK(d.x == 1.0f);
    // Held half way, the lever is less than half way (gentle near the middle), and stays
    pad.stick[0][0] = 0, pad.stick[0][1] = -0.55f;
    for (int i = 0; i < 30; i++) d = step();
    const float half = (0.55f - 0.15f) / (0.95f - 0.15f);
    CHECK(d.x == 0.5f && near(d.y, 0.5f - 0.5f * half * (0.2f + 0.8f * half), 1e-4f));
    // Let go, it is back in the middle
    pad.stick[0][1] = 0;
    for (int i = 0; i < 12; i++) d = step();
    CHECK(d.x == 0.5f && d.y == 0.5f);

    // The mouse aims: a stick at rest does not take the lever back to the middle
    float at[2] = {0.75f, 0.5f};
    d = step(at);
    CHECK(near(d.x, 0.8f));
    for (int i = 0; i < 12; i++) d = step(at);
    CHECK(near(d.x, 0.8f));
    // ... until it is pushed: then the lever goes to where the stick is, from where it was
    pad.stick[0][0] = -1.0f;
    d = step(at);
    CHECK(near(d.x, 0.8f - 3.0f / 60));
    // The pad unplugged with the lever in its hands: let go
    for (int i = 0; i < 20; i++) d = step(at);
    CHECK(d.x == 0.0f);
    pad.connected = false;
    d = step(at);
    CHECK(d.pad == -1 && d.x == 0.5f && d.y == 0.5f);
}

void test_pad_buttons() {
    Pilot pilot;
    Keys keys;
    Pads pads;
    double t = 10;
    auto step = [&] { return pilot.step(&keys.held, &pads, nullptr, S(1.0f), t += 1.0 / 60); };
    Pad& first = pads.pads[0];
    Pad& other = pads.pads[2];
    first.connected = other.connected = true;
    Lever d = step();
    CHECK(d.pad == 0 && !d.button[0] && !d.button[1] && !d.button[2]);

    // The right trigger past a third, or A: the trigger. Pulled just now: once
    first.trigger[1] = 0.3f;
    CHECK(!step().button[0]);
    first.trigger[1] = 0.4f;
    d = step();
    CHECK(d.button[0] && d.pad_pressed[0] && !d.button[1] && !d.pad_pressed[1]);
    d = step();
    CHECK(d.button[0] && !d.pad_pressed[0]);
    first.trigger[1] = 0;
    CHECK(!step().button[0]);
    first.down[Pad::South] = true;
    d = step();
    CHECK(d.button[0] && d.pad_pressed[0]);
    first.down[Pad::South] = false;
    // The left trigger, or B: the second trigger; X: the EVENT button
    first.trigger[0] = 1.0f;
    d = step();
    CHECK(d.button[1] && d.pad_pressed[1] && !d.button[0] && !d.pad_pressed[0]);
    CHECK(!step().pad_pressed[1]);
    first.trigger[0] = 0;
    CHECK(!step().button[1]);
    first.down[Pad::East] = first.down[Pad::West] = true;
    d = step();
    CHECK(d.button[1] && d.pad_pressed[1] && d.button[2]);
    first.down[Pad::East] = first.down[Pad::West] = false;
    CHECK(!step().button[1]);

    // The keyboard's trigger is no pull of the pad's
    keys.down = {KEY_SPACE};
    d = step();
    CHECK(d.button[0] && !d.pad_pressed[0]);
    keys.down.clear();

    // Another pad's buttons and sticks do nothing, but its coin and START work
    other.trigger[1] = 1.0f, other.down[Pad::South] = true, other.stick[0][0] = 1.0f;
    d = step();
    CHECK(!d.button[0] && !d.pad_pressed[0] && d.x == 0.5f);
    other.trigger[1] = 0, other.down[Pad::South] = false, other.stick[0][0] = 0;
    other.pressed[Pad::Back] = true;
    d = step();
    CHECK(d.press_coin && !d.press_start && !d.coin[0]);
    other.pressed[Pad::Back] = false;
    first.pressed[Pad::Start] = true;
    d = step();
    CHECK(!d.press_coin && d.press_start && !d.start[0]);
    first.pressed[Pad::Start] = false;
    d = step();
    CHECK(!d.press_coin && !d.press_start);

    // A control given to a trigger is pressed when the trigger is pulled past half, once
    CHECK(pilot.set("pad_coin", Pad::LeftTrigger) && pilot.set("pad_second", -1));
    other.trigger[0] = 0.6f;
    CHECK(step().press_coin && !step().press_coin);
    other.trigger[0] = 0;
    step();

    // The game held with a trigger pulled: no pull when it goes on
    first.trigger[1] = 1.0f;
    other.trigger[0] = 1.0f;
    d = pilot.step(nullptr, &pads, nullptr, S(1.0f), t += 1.0 / 60);
    CHECK(!d.button[0] && !d.pad_pressed[0] && !d.press_coin && d.pad == -1);
    d = step();
    CHECK(d.button[0] && !d.pad_pressed[0] && !d.press_coin && d.pad == 0);
    first.trigger[1] = 0;
    step();
    first.trigger[1] = 1.0f;
    CHECK(step().pad_pressed[0]);

    // The pad that flies unplugged: the next one does
    first.connected = false;
    other.trigger[0] = 0, other.trigger[1] = 1.0f;
    d = step();
    CHECK(d.pad == 2 && d.button[0]);
}

void test_settings() {
    Pilot pilot;
    pilot.name_buttons(NAMES);
    const std::vector<nico::Setting> all = pilot.settings();
    std::set<std::string> ids;
    int keys = 0, fixed = 0, mouse = 0, pad = 0;
    for (const nico::Setting& s : all) {
        CHECK(ids.insert(s.id).second);   // (each its own name)
        CHECK(s.value == s.initial && s.takes(s.value));
        CHECK(s.hint.size() <= 86);   // (a line of the menu)
        if (s.group == "Keyboard") keys++, fixed += s.fixed;
        else if (s.group == "Mouse") mouse++;
        else if (s.group == "Pad") pad++;
    }
    CHECK(all.size() == size_t(keys + mouse + pad) && keys == 13 && fixed == 4 && mouse == 1 && pad == 9);
    // Set by its id; one that is always the same, or a value it cannot have, is not
    CHECK(pilot.set("key_fire", 'F') && pilot.controls.key[nico::lever::Controls::First] == 'F');
    CHECK(!pilot.set("key_test", 'T') && !pilot.set("key_coin_2", '7') && !pilot.set("key_nothing", 'A') && !pilot.set("key_fire", 256));
    CHECK(pilot.set("pad_fire_2", -1) && pilot.set("pad_event", Pad::North) && !pilot.set("pad_event", Pad::INPUTS));
    CHECK(!pilot.set("pad_left", Pad::Left));   // (a pad moves the lever with its sticks)
    CHECK(pilot.set("mouse_aim", 0) && !pilot.set("mouse_aim", 2));
    for (const nico::Setting& s : pilot.settings()) {
        if (s.id == "key_fire") CHECK(s.value == 'F' && s.initial == 0x20);
        if (s.id == "pad_fire_2") CHECK(s.value == -1 && s.initial == Pad::South);
        if (s.id == "pad_event") CHECK(s.value == Pad::North);
        if (s.id == "mouse_aim") CHECK(s.value == 0 && s.initial == 1);
    }
    // The key given is the one that works
    Keys held;
    held.down = {'F'};
    CHECK(pilot.step(&held.held, nullptr, nullptr, S(1.0f), 1.0).button[0]);
    held.down = {KEY_SPACE};
    CHECK(!pilot.step(&held.held, nullptr, nullptr, S(1.0f), 2.0).button[0]);
    // What the keys are, as they are now
    const std::vector<std::string> lines = pilot.lines();
    CHECK(lines.size() == 5);   // (the mouse's line is gone with it)
    CHECK(lines[2].find("F: Trigger") != std::string::npos && lines[2].find("Ctrl: Second trigger") != std::string::npos);
    CHECK(lines[3].find("RT Trigger") != std::string::npos && lines[3].find("RT or") == std::string::npos);
    CHECK(lines[3].find("Y EVENT") != std::string::npos);
    Pilot fresh;
    fresh.name_buttons(NAMES);
    CHECK(fresh.lines().size() == 6 && fresh.lines()[3].find("Mouse") == 0);
    CHECK(fresh.lines()[4].find("move the sight, RT or A Trigger") != std::string::npos);
    CHECK(fresh.set("pad_sticks", 1) && fresh.lines()[4].find("are the lever") != std::string::npos);

    // A lever with fewer buttons: the others are not listed, never held, and
    // what a player set of them is kept all the same (another game's may have them)
    Pilot two;
    two.name_buttons({"Fire", ""});
    CHECK(two.buttons() == 2);
    int listed = 0;
    for (const nico::Setting& s : two.settings()) {
        CHECK(s.id != "key_event" && s.id != "pad_event");
        if (s.id == "key_second") CHECK(s.label == "Button 2");
        listed++;
    }
    CHECK(listed == 21);
    CHECK(two.set("key_event", 'Q'));
    held.down = {'Q', MOUSE_MIDDLE};
    CHECK(!two.step(&held.held, nullptr, nullptr, S(1.0f), 3.0).button[2]);
    // ... and a game that names none: none at all
    Pilot none;
    none.name_buttons({});
    held.down = {KEY_SPACE, MOUSE_LEFT};
    CHECK(none.buttons() == 0 && !none.step(&held.held, nullptr, nullptr, S(1.0f), 4.0).button[0]);
    // A game whose mouse does not aim (travel 0): the lever stays where it is
    nico::lever::Seen still = S(1.0f);
    still.travel = 0;
    float at[2] = {0.9f, 0.1f};
    held.down.clear();
    const Lever d = fresh.step(&held.held, nullptr, at, still, 5.0);
    CHECK(d.x == 0.5f && d.y == 0.5f);
}

}   // namespace

int main() {
    test_keyboard();
    test_mouse();
    test_pad_sight();
    test_pad_lever();
    test_pad_buttons();
    test_settings();
    if (g_failed) return 1;
    printf("lever: the keyboard, the mouse and a pad on a cabinet's lever, its buttons, and their settings all as expected\n");
    return 0;
}
