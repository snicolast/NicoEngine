// What the keyboard, a gamepad and a steering wheel do to Sega Rally 2's
// cabinet inside the engine (model3/games/sr2/live_drive.h), with no game
// and no device: the keys, the pads and the wheel are made up here.
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "controls.h"
#include "live_drive.h"

using game::Drive;
using game::Driver;
using game::WheelNow;
using nico::Pad;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

constexpr int KEY_SPACE = 0x20, KEY_LEFT = 0x25, KEY_UP = 0x26, KEY_RIGHT = 0x27, KEY_DOWN = 0x28, KEY_F2 = 0x71, KEY_F3 = 0x72;

// Pads made up by hand, and what was asked of their motors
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
    Driver driver;
    Keys keys;
    const WheelNow no_wheel;
    double t = 10;
    auto step = [&](double dt = 1.0 / 60) { return driver.step(&keys.held, nullptr, no_wheel, -1, t += dt); };

    // Nothing held: the cabinet at rest, in first gear
    Drive d = step();
    CHECK(d.steer == 128 && d.accel == 0 && d.brake == 0 && d.gear == 1 && !d.view && !d.handbrake);
    CHECK(!d.coin[0] && !d.coin[1] && !d.start[0] && !d.start[1] && !d.test && !d.service && !d.press_coin && !d.press_start && d.pad == -1);

    // The buttons are held as the keys are
    keys.down = {'5', '2', KEY_F2, 'V', KEY_SPACE, KEY_UP};
    d = step();
    CHECK(d.coin[0] && !d.coin[1] && !d.start[0] && d.start[1] && d.test && !d.service && d.view && d.handbrake && d.accel == 255 && d.brake == 0);
    keys.down = {'6', '1', KEY_F3, KEY_DOWN};
    d = step();
    CHECK(!d.coin[0] && d.coin[1] && d.start[0] && !d.start[1] && !d.test && d.service && !d.view && !d.handbrake && d.accel == 0 && d.brake == 255);

    // The wheel turns over about a third of a second, and comes back faster
    keys.down = {KEY_RIGHT};
    d = step();
    CHECK(d.steer > 128 && d.steer < 150);
    int before = d.steer;
    for (int i = 0; i < 10; i++) {
        d = step();
        CHECK(d.steer > before);
        before = d.steer;
    }
    for (int i = 0; i < 20; i++) d = step();
    CHECK(d.steer == 255);
    keys.down.clear();
    int frames = 0;
    while (driver.step(&keys.held, nullptr, no_wheel, -1, t += 1.0 / 60).steer != 128 && frames < 100) frames++;
    CHECK(frames >= 8 && frames <= 11);   // (6 a second: a sixth of a second)
    keys.down = {KEY_LEFT};
    for (int i = 0; i < 30; i++) d = step();
    CHECK(d.steer == 1);
    // (a long stop between two pictures moves it no more than a twentieth of a second does)
    keys.down.clear();
    d = step();
    for (int i = 0; i < 30; i++) d = step();
    keys.down = {KEY_RIGHT};
    d = step(5.0);
    CHECK(d.steer > 128 && d.steer <= 128 + int(127 * 6.0f * 0.05f) + 1);
    keys.down.clear();

    // The shifter: one gear a press, first to fourth
    for (int want : {2, 3, 4, 4}) {
        keys.down = {'A'};
        d = step();
        CHECK(d.gear == want);
        d = step();   // (held: no more)
        CHECK(d.gear == want);
        keys.down.clear();
        step();
    }
    for (int want : {3, 2, 1, 1}) {
        keys.down = {'Z'};
        d = step();
        CHECK(d.gear == want);
        keys.down.clear();
        step();
    }

    // The window behind another: nothing held, the wheel straight, the shifter where it was
    keys.down = {'A'};
    step();
    keys.down = {KEY_RIGHT, KEY_UP, '5', 'V'};
    for (int i = 0; i < 5; i++) step();
    d = driver.step(nullptr, nullptr, no_wheel, -1, t += 1.0 / 60);
    CHECK(d.steer == 128 && d.accel == 0 && !d.coin[0] && !d.view && d.gear == 2);
    // ... and back: the wheel starts from the centre again
    d = step();
    CHECK(d.steer > 128 && d.steer < 150 && d.accel == 255);
}

void test_select_car() {
    // SELECT CAR: a car a press, the wheel put in the next car's band for a
    // moment and then back at the centre
    static constexpr int BAND[6] = {0x20, 0x50, 0x65, 0x9A, 0xAF, 0xE0};
    Driver driver;
    Keys keys;
    const WheelNow no_wheel;
    double t = 3;
    int car = 2;
    auto step = [&](double dt = 1.0 / 60) { return driver.step(&keys.held, nullptr, no_wheel, car, t += dt); };
    CHECK(step().steer == 128);
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == BAND[3]);
    CHECK(step(0.05).steer == BAND[3]);
    CHECK(step(0.1).steer == 128);   // (0.1 s later: let go, still held)
    car = 3;                          // (the game took it)
    CHECK(step(0.1).steer == 128);   // (held: it repeats after 0.45 s, not before)
    CHECK(step(0.25).steer == BAND[4]);
    car = 4;
    CHECK(step(0.15).steer == 128);
    CHECK(step(0.15).steer == BAND[5]);   // (and every 0.25 s from then on)
    car = 5;
    keys.down.clear();
    CHECK(step(0.2).steer == 128);
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == BAND[5]);   // (the last car: it stays)
    keys.down.clear();
    step(0.2);
    // Pressed again before the game has taken the last one: one car more all the same
    car = 2;
    keys.down = {KEY_LEFT};
    CHECK(step().steer == BAND[1]);
    keys.down.clear();
    step(0.02);
    keys.down = {KEY_LEFT};
    CHECK(step(0.02).steer == BAND[0]);
    keys.down.clear();
    step(0.3);
    // With the hidden pair, as the game lays the cars out: the next place's
    // car and its band (here made up: eight places, the pair in the middle)
    static constexpr int CAR_AT[8] = {0, 1, 2, 6, 7, 3, 4, 5};
    driver.cars.places = [] { return 8; };
    driver.cars.car_at = [](int place) { return CAR_AT[place]; };
    driver.cars.place_of = [](int c) {
        for (int place = 0; place < 8; place++)
            if (CAR_AT[place] == c) return place;
        return 0;
    };
    driver.cars.band_centre = [](int place) { return 0x10 + 0x20 * place; };
    car = 2;
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == 0x70);   // (place 3: the Celica)
    keys.down.clear();
    step(0.3);
    car = 6;
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == 0x90);
    keys.down.clear();
    step(0.3);
    car = 5;
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == 0xF0);   // (the last place: it stays)
    // Out of SELECT CAR the arrows turn the wheel again
    keys.down.clear();
    step(0.3);
    car = -1;
    keys.down = {KEY_LEFT};
    Drive d = step();
    CHECK(d.steer < 128 && d.steer > 110);

    // NAME ENTRY: a letter a press, a short push past the wheel's free spin and back
    keys.down.clear();
    step(0.3);
    driver.naming = true;
    keys.down = {KEY_RIGHT};
    CHECK(step().steer == 128 + 55);
    CHECK(step(0.05).steer == 128 + 55);
    CHECK(step(0.05).steer == 128);
    CHECK(step(0.2).steer == 128);    // (held: again after 0.35 s)
    CHECK(step(0.1).steer == 128 + 55);
    keys.down = {KEY_LEFT};
    CHECK(step(0.1).steer == 128 - 55);
    keys.down.clear();
    CHECK(step(0.1).steer == 128);
    driver.naming = false;
    keys.down = {KEY_LEFT};
    d = step();
    CHECK(d.steer < 128 && d.steer > 110);
}

void test_pad_select() {
    // SELECT CAR and NAME ENTRY on a pad: a car or a letter a press, on the
    // cross or the stick past half way, not the stick's angle
    static constexpr int BAND[6] = {0x20, 0x50, 0x65, 0x9A, 0xAF, 0xE0};
    Driver driver;
    Pads pads;
    const WheelNow no_wheel;
    Keys keys;
    double t = 5;
    int car = 2;
    auto step = [&](double dt = 1.0 / 60) { return driver.step(&keys.held, &pads, no_wheel, car, t += dt); };
    Pad& pad = pads.pads[0];
    pad.connected = true;
    pad.stick[0][0] = 0.3f;                 // (under half way: nothing, and no turning either)
    CHECK(step().steer == 128);
    pad.stick[0][0] = 0.6f;
    CHECK(step().steer == BAND[3]);
    CHECK(step(0.15).steer == 128);
    pad.stick[0][0] = 0.4f;                 // (between a third and half: still held, repeats)
    CHECK(step(0.35).steer == BAND[3]);     // (the game has not taken it: the same car again)
    pad.stick[0][0] = 0;
    step(0.3);
    car = 3;
    pad.down[Pad::Left] = true;             // the cross
    CHECK(step().steer == BAND[2]);
    pad.down[Pad::Left] = false;
    step(0.3);
    car = -1;
    driver.naming = true;
    pad.down[Pad::Right] = true;
    CHECK(step().steer == 128 + 55);
    pad.down[Pad::Right] = false;
    CHECK(step(0.1).steer == 128);
    driver.naming = false;
    pad.stick[0][0] = 0.51f;                // out of them, the stick steers again
    CHECK(step().steer == int(std::lround(128 + 127 * 0.5f)));
}

void test_pad() {
    CHECK(game::stick_steer(0) == 0 && game::stick_steer(0.039f) == 0 && game::stick_steer(-0.039f) == 0);
    CHECK(game::stick_steer(0.98f) == 1 && game::stick_steer(1) == 1 && game::stick_steer(-1) == -1);
    CHECK(std::fabs(game::stick_steer(0.51f) - 0.5f) < 1e-5f);   // (straight: the wheel's angle as the stick's)
    CHECK(std::fabs(game::stick_steer(-0.275f) + 0.25f) < 1e-5f);
    for (float x = -1; x < 1; x += 0.01f) CHECK(game::stick_steer(x) <= game::stick_steer(x + 0.01f) && game::stick_steer(-x) == -game::stick_steer(x));
    CHECK(game::pedal(0, false) == 0 && game::pedal(0.03f, false) == 0 && game::pedal(0.5f, false) == 0.5f && game::pedal(1.5f, false) == 1);
    CHECK(game::pedal(0, true) == 1 && game::pedal(0.2f, true) == 1);

    Driver driver;
    Keys keys;
    Pads pads;
    const WheelNow no_wheel;
    double t = 0;
    auto step = [&] { return driver.step(&keys.held, &pads, no_wheel, -1, t += 1.0 / 60); };

    // No pad plugged in: nothing of them
    pads.pads[1].stick[0][0] = 1, pads.pads[1].down[Pad::South] = true, pads.pads[1].pressed[Pad::Start] = true;
    Drive d = step();
    CHECK(d.pad == -1 && d.steer == 128 && d.accel == 0 && !d.press_start);

    // The first one plugged in drives
    pads.pads[1].connected = true;
    pads.pads[1].pressed[Pad::Start] = false;
    d = step();
    CHECK(d.pad == 1 && d.steer == 255 && d.accel == 255 && d.brake == 0);
    Pad& pad = pads.pads[1];
    pad = Pad{};
    pad.connected = true;
    pad.stick[0][0] = -0.51f;
    pad.trigger[0] = 0.25f, pad.trigger[1] = 0.5f;
    d = step();
    CHECK(d.steer == int(std::lround(128 - 127 * 0.5f)) && d.brake == 64 && d.accel == 128);
    pad.trigger[0] = 0, pad.trigger[1] = 0.02f;   // (a trigger that does not come back all the way)
    pad.down[Pad::East] = true;
    d = step();
    CHECK(d.accel == 0 && d.brake == 255);
    pad.down[Pad::East] = false;
    pad.stick[0][0] = 0.03f, pad.stick[0][1] = 1, pad.stick[1][0] = 1;   // (only the left stick, across)
    d = step();
    CHECK(d.steer == 128 && d.brake == 0);
    pad.stick[0][1] = pad.stick[1][0] = 0;

    // Shifting: once for each press, whatever is held
    pad.pressed[Pad::RightShoulder] = pad.down[Pad::RightShoulder] = true;
    CHECK(step().gear == 2);
    pad.pressed[Pad::RightShoulder] = false;
    CHECK(step().gear == 2);
    pad.down[Pad::RightShoulder] = false;
    pad.pressed[Pad::LeftShoulder] = true;
    CHECK(step().gear == 1);
    CHECK(step().gear == 1);   // (no lower than first)
    pad.pressed[Pad::LeftShoulder] = false;
    // The view and the hand brake, held
    pad.down[Pad::North] = true;
    d = step();
    CHECK(d.view && !d.handbrake);
    pad.down[Pad::North] = false, pad.down[Pad::West] = true;
    d = step();
    CHECK(!d.view && d.handbrake);
    pad.down[Pad::West] = false;
    // A coin and START, when they are pressed and not while they are held
    pad.pressed[Pad::Back] = pad.down[Pad::Back] = true;
    d = step();
    CHECK(d.press_coin && !d.press_start && !d.coin[0]);
    pad.pressed[Pad::Back] = false;
    CHECK(!step().press_coin);
    pad.down[Pad::Back] = false;
    pad.pressed[Pad::Start] = true;
    d = step();
    CHECK(d.press_start && !d.press_coin && !d.start[0]);
    pad.pressed[Pad::Start] = false;
    CHECK(!step().press_start);

    // A second pad does not drive, but its BACK and START count
    Pad& other = pads.pads[3];
    other.connected = true;
    other.stick[0][0] = 1, other.trigger[1] = 1, other.down[Pad::West] = true, other.pressed[Pad::RightShoulder] = true;
    other.pressed[Pad::Back] = true;
    d = step();
    CHECK(d.pad == 1 && d.steer == 128 && d.accel == 0 && !d.handbrake && d.gear == 1 && d.press_coin && !d.press_start);
    other.pressed[Pad::Back] = false, other.pressed[Pad::Start] = true;
    CHECK(step().press_start);
    // The driver's pad unplugged: the next one drives
    pad.connected = false;
    other.pressed[Pad::Start] = other.pressed[Pad::RightShoulder] = false;
    d = step();
    CHECK(d.pad == 3 && d.steer == 255 && d.accel == 255 && d.handbrake);
    other = Pad{};
    other.connected = true;

    // With the keyboard: the stronger steering of the two, the pedal pressed the most
    keys.down = {KEY_LEFT, KEY_UP};
    for (int i = 0; i < 40; i++) d = step();
    CHECK(d.steer == 1 && d.accel == 255);
    other.stick[0][0] = 0.5f;
    other.trigger[0] = 0.5f;
    d = step();
    CHECK(d.steer == 1 && d.accel == 255 && d.brake == 128);   // (the keyboard's full lock is the stronger)
    keys.down.clear();
    for (int i = 0; i < 20; i++) d = step();
    CHECK(d.steer > 128);   // (the keyboard's wheel back at the centre: the stick's)
    keys.down = {'V'};
    CHECK(step().view);

    // The window behind another, or the game held: the pads give nothing
    other.stick[0][0] = 1, other.trigger[1] = 1, other.pressed[Pad::Back] = true;
    d = driver.step(nullptr, &pads, no_wheel, -1, t += 1.0 / 60);
    CHECK(d.pad == -1 && d.steer == 128 && d.accel == 0 && !d.press_coin && !d.view);
}

void test_wheel() {
    Driver driver;
    Keys keys;
    Pads pads;
    WheelNow wheel;
    double t = 0;
    auto step = [&] { return driver.step(&keys.held, &pads, wheel, -1, t += 1.0 / 60); };

    // A wheel that is not there gives nothing
    wheel.steer = 1, wheel.gas = 1, wheel.coin = true, wheel.gear = 3;
    Drive d = step();
    CHECK(d.steer == 128 && d.accel == 0 && !d.press_coin && d.gear == 1);

    wheel = WheelNow{};
    wheel.connected = true;
    wheel.steer = -0.5f, wheel.gas = 0.25f, wheel.brake = 1;
    d = step();
    CHECK(d.steer == int(std::lround(128 - 63.5f)) && d.accel == 64 && d.brake == 255 && d.gear == 1 && d.pad == -1);
    wheel.steer = 1, wheel.gas = wheel.brake = 0;
    CHECK(step().steer == 255);
    wheel.steer = 0;

    // The paddles: a gear a press
    wheel.shift_up = true;
    CHECK(step().gear == 2);
    CHECK(step().gear == 3);   // (the game's wheel code says "pressed" for one reading only: another press)
    wheel.shift_up = false;
    wheel.shift_down = true;
    CHECK(step().gear == 2);
    wheel.shift_down = false;
    // An H shifter: where the stick is, neutral too; a paddle from neutral goes to second as in the game
    wheel.gear = 4;
    CHECK(step().gear == 4);
    wheel.gear = 0;
    CHECK(step().gear == 0);
    wheel.gear = -1, wheel.shift_up = true;
    CHECK(step().gear == 2);
    wheel.shift_up = false;
    wheel.gear = 7;   // (nothing the cabinet has)
    CHECK(step().gear == 4);
    wheel.gear = -1;
    CHECK(step().gear == 4);   // (no H shifter: the gear it was in)

    // Its buttons
    wheel.view = true, wheel.handbrake = true, wheel.coin = true;
    d = step();
    CHECK(d.view && d.handbrake && d.press_coin && !d.press_start);
    wheel.view = wheel.handbrake = wheel.coin = false;
    wheel.start = true;
    d = step();
    CHECK(!d.view && !d.handbrake && !d.press_coin && d.press_start);
    wheel.start = false;

    // With the keyboard: the stronger steering of the two
    wheel.steer = -0.25f;
    keys.down = {KEY_RIGHT};
    for (int i = 0; i < 40; i++) d = step();
    CHECK(d.steer == 255);
    keys.down.clear();
    for (int i = 0; i < 20; i++) d = step();
    CHECK(d.steer == int(std::lround(128 - 127 * 0.25f)));

    // With a pad as well: the wheel's steering unless the pad's is the stronger, each pedal the most of the two
    pads.pads[0].connected = true;
    pads.pads[0].stick[0][0] = 1;
    pads.pads[0].trigger[1] = 0.5f;
    wheel.steer = -0.25f, wheel.gas = 0.75f;
    d = step();
    CHECK(d.pad == 0 && d.steer == 255 && d.accel == int(std::lround(255 * 0.75f)));
    pads.pads[0].stick[0][0] = 0;
    CHECK(step().steer == int(std::lround(128 - 127 * 0.25f)));

    // Held or behind another window: nothing of it, the shifter where it was
    wheel.steer = 1, wheel.gas = 1, wheel.coin = true;
    d = driver.step(nullptr, &pads, wheel, -1, t += 1.0 / 60);
    CHECK(d.steer == 128 && d.accel == 0 && !d.press_coin && d.gear == 4);
}

// The controls a player gave other keys and buttons to, through the settings a menu lists
void test_controls() {
    using nico::Setting;
    Driver driver;
    const std::vector<Setting> all = driver.settings();
    auto of = [](const std::vector<Setting>& list, const char* id) {
        for (const Setting& s : list)
            if (s.id == id) return s;
        return Setting{};
    };
    // Every control on the keyboard's page and the pad's, with the keys and buttons it starts with
    CHECK(all.size() == 10 + 4 + 1 + 8 + 2);
    int keys_n = 0, pads_n = 0, fixed_n = 0;
    for (const Setting& s : all) {
        CHECK(s.takes(s.value) && s.value == s.initial && !s.label.empty() && (s.group == "Keyboard" || s.group == "Pad"));
        CHECK((s.group == "Keyboard") == (s.kind == Setting::Kind::Key) && s.fixed == (s.id == "key_coin_2" || s.id == "key_start_2" || s.id == "key_test" || s.id == "key_service"));
        keys_n += s.kind == Setting::Kind::Key, pads_n += s.kind == Setting::Kind::PadInput, fixed_n += s.fixed;
        for (const Setting& o : all) CHECK(&o == &s || o.id != s.id);
    }
    CHECK(keys_n == 14 && pads_n == 10 && fixed_n == 4);
    CHECK(of(all, "key_left").value == KEY_LEFT && of(all, "key_right").value == KEY_RIGHT && of(all, "key_accelerate").value == KEY_UP && of(all, "key_brake").value == KEY_DOWN);
    CHECK(of(all, "key_shift_up").value == 'A' && of(all, "key_shift_down").value == 'Z' && of(all, "key_view").value == 'V' && of(all, "key_hand_brake").value == KEY_SPACE);
    CHECK(of(all, "key_coin").value == '5' && of(all, "key_start").value == '1' && of(all, "key_coin_2").value == '6' && of(all, "key_start_2").value == '2');
    CHECK(of(all, "key_test").value == KEY_F2 && of(all, "key_service").value == KEY_F3);
    CHECK(of(all, "pad_steering").kind == Setting::Kind::Choice && of(all, "pad_steering").value == 0 && of(all, "pad_steering").choices.size() == 3);
    CHECK(of(all, "pad_accelerate").value == Pad::RightTrigger && of(all, "pad_accelerate_2").value == Pad::South && of(all, "pad_brake").value == Pad::LeftTrigger &&
          of(all, "pad_brake_2").value == Pad::East);
    CHECK(of(all, "pad_shift_up").value == Pad::RightShoulder && of(all, "pad_shift_down").value == Pad::LeftShoulder && of(all, "pad_view").value == Pad::North &&
          of(all, "pad_hand_brake").value == Pad::West && of(all, "pad_coin").value == Pad::Back && of(all, "pad_start").value == Pad::Start);
    CHECK(of(all, "pad_left").id.empty() && of(all, "pad_right").id.empty());   // (a pad steers with a stick or its cross)
    const std::vector<std::string> first = driver.lines();
    CHECK(first.size() == 6 && first[0] == "5: coin   1: START   F2: TEST   F3: SERVICE" && first[1] == "Left Right: steer   Up: accelerate   Down: brake");
    CHECK(first[2] == "A Z: shift up, down   V: view   Space: hand brake" && first[3] == "Pad: left stick, RT or A accelerate, LT or B brake,");
    CHECK(first[4] == "  RB LB shift, Y view, X hand brake," && first[5] == "  BACK coin, START START");

    // Set by its id: only a value it may have, never one that is always the same, nothing that is no setting
    CHECK(!driver.set("key_test", 'T') && !driver.set("key_coin_2", '7') && !driver.set("key_brake", 256) && !driver.set("pad_view", Pad::INPUTS) &&
          !driver.set("pad_steering", 3) && !driver.set("volume", 3) && !driver.set("", 0));
    CHECK(driver.settings()[3].value == KEY_DOWN && driver.lines() == first);
    CHECK(driver.set("key_left", 'J') && driver.set("key_right", 'L') && driver.set("key_accelerate", 'I') && driver.set("key_brake", 'K') &&
          driver.set("key_shift_up", 'U') && driver.set("key_shift_down", 'O') && driver.set("key_view", 'P') && driver.set("key_hand_brake", 'H') &&
          driver.set("key_coin", '9') && driver.set("key_start", '0'));
    CHECK(of(driver.settings(), "key_brake").value == 'K' && of(driver.settings(), "key_brake").initial == KEY_DOWN);

    // The keys they are now, and no longer the ones they were
    Keys keys;
    const WheelNow no_wheel;
    double t = 10;
    Pads pads;
    auto step = [&](double dt = 1.0 / 60) { return driver.step(&keys.held, &pads, no_wheel, -1, t += dt); };
    keys.down = {KEY_LEFT, KEY_UP, KEY_DOWN, 'A', 'V', KEY_SPACE, '5', '1'};
    Drive d;
    for (int i = 0; i < 30; i++) d = step();
    CHECK(d.steer == 128 && d.accel == 0 && d.brake == 0 && d.gear == 1 && !d.view && !d.handbrake && !d.coin[0] && !d.start[0]);
    keys.down = {'L', 'I', 'U', 'P', '9', '6', KEY_F2};
    for (int i = 0; i < 30; i++) d = step();
    CHECK(d.steer == 255 && d.accel == 255 && d.brake == 0 && d.gear == 2 && d.view && !d.handbrake && d.coin[0] && d.coin[1] && !d.start[0] && d.test);
    keys.down = {'J', 'K', 'O', 'H', '0', '2', KEY_F3};
    for (int i = 0; i < 60; i++) d = step();
    CHECK(d.steer == 1 && d.accel == 0 && d.brake == 255 && d.gear == 1 && !d.view && d.handbrake && d.start[0] && d.start[1] && !d.coin[0] && d.service);
    // SELECT CAR goes by the keys that steer
    keys.down = {KEY_RIGHT};
    CHECK(driver.step(&keys.held, &pads, no_wheel, 2, t += 1).steer == 0x80);
    keys.down = {'L'};
    CHECK(driver.step(&keys.held, &pads, no_wheel, 2, t += 1).steer == 0x9A);
    // A control with no key: nothing presses it (key 0 is never asked for)
    keys.down = {0};
    CHECK(driver.set("key_accelerate", 0));
    for (int i = 0; i < 60; i++) d = step();
    CHECK(d.accel == 0 && d.steer == 128);
    keys.down.clear();

    // A pad's: each control on the input it was given, the triggers as buttons and the buttons as pedals
    CHECK(driver.set("pad_accelerate", Pad::South) && driver.set("pad_accelerate_2", -1) && driver.set("pad_brake", Pad::East) && driver.set("pad_brake_2", Pad::Down) &&
          driver.set("pad_shift_up", Pad::RightTrigger) && driver.set("pad_shift_down", Pad::LeftTrigger) && driver.set("pad_view", Pad::LeftStick) &&
          driver.set("pad_hand_brake", Pad::North) && driver.set("pad_coin", Pad::Up) && driver.set("pad_start", Pad::RightStick));
    Pad& p = pads.pads[0];
    p.connected = true;
    step();
    p.trigger[1] = 1, p.trigger[0] = 1;   // (pedals no more)
    d = step();
    CHECK(d.accel == 0 && d.brake == 0 && d.gear == 1);   // (up one and down one in the same step)
    p.trigger[0] = 0;
    step();
    p.trigger[1] = 0.4f;
    step();
    p.trigger[1] = 0.6f;
    CHECK(step().gear == 2);
    CHECK(step().gear == 2);   // (held: once)
    p.trigger[1] = 0;
    step();
    p.trigger[1] = 1;
    CHECK(step().gear == 3);
    p.trigger[1] = 0, p.trigger[0] = 1;
    CHECK(step().gear == 2);
    p.trigger[0] = 0;
    p.pressed[Pad::RightShoulder] = p.down[Pad::RightShoulder] = true;   // (what shifted before)
    CHECK(step().gear == 2);
    p.pressed[Pad::RightShoulder] = p.down[Pad::RightShoulder] = false;
    p.down[Pad::South] = true;
    d = step();
    CHECK(d.accel == 255 && d.brake == 0 && !d.view && !d.handbrake);
    p.down[Pad::South] = false, p.down[Pad::Down] = true, p.down[Pad::LeftStick] = true, p.down[Pad::North] = true;
    d = step();
    CHECK(d.accel == 0 && d.brake == 255 && d.view && d.handbrake && !d.press_coin && !d.press_start);
    p.down[Pad::Down] = false, p.down[Pad::East] = true, p.down[Pad::LeftStick] = p.down[Pad::North] = false;
    CHECK(step().brake == 255);
    p.down[Pad::East] = false;
    p.pressed[Pad::Back] = p.pressed[Pad::Start] = true;   // (the coin and START no more)
    d = step();
    CHECK(!d.press_coin && !d.press_start);
    p.pressed[Pad::Back] = p.pressed[Pad::Start] = false;
    p.pressed[Pad::Up] = true;
    d = step();
    CHECK(d.press_coin && !d.press_start);
    p.pressed[Pad::Up] = false, p.pressed[Pad::RightStick] = true;
    d = step();
    CHECK(!d.press_coin && d.press_start);
    p.pressed[Pad::RightStick] = false;
    // A trigger as the coin, on a pad that does not drive: its own pull, told from the first pad's
    CHECK(driver.set("pad_coin", Pad::LeftTrigger) && driver.set("pad_shift_down", -1));
    Pad& second = pads.pads[2];
    second.connected = true;
    step();
    second.trigger[0] = 1;
    d = step();
    CHECK(d.press_coin && d.pad == 0 && d.gear == 2);
    CHECK(!step().press_coin);
    p.trigger[0] = 1;
    CHECK(step().press_coin);
    p.trigger[0] = second.trigger[0] = 0;
    step();
    // Held, a trigger kept down is not pulled again when the game goes on
    p.trigger[0] = 1;
    driver.step(nullptr, &pads, no_wheel, -1, t += 1.0 / 60);
    CHECK(!step().press_coin);
    p.trigger[0] = 0;
    step();
    second.connected = false;

    // What steers: the left stick, the right one, or the cross (all the way at once)
    p.stick[0][0] = 1, p.stick[1][0] = -1, p.down[Pad::Left] = true;
    CHECK(step().steer == 255);
    CHECK(driver.set("pad_steering", 1) && step().steer == 1);
    p.stick[1][0] = -0.5f;
    const int half = step().steer;
    CHECK(half > 1 && half < 128 && half == int(std::lround(128 + 127 * game::stick_steer(-0.5f))));
    CHECK(driver.set("pad_steering", 2) && step().steer == 1);
    p.down[Pad::Left] = false, p.down[Pad::Right] = true;
    CHECK(step().steer == 255);
    p.down[Pad::Right] = false;
    CHECK(step().steer == 128);

    // The lines say the controls as they are now
    const std::vector<std::string> now = driver.lines();
    CHECK(now[0] == "9: coin   0: START   F2: TEST   F3: SERVICE" && now[1] == "J L: steer   none: accelerate   K: brake");
    CHECK(now[2] == "U O: shift up, down   P: view   H: hand brake" && now[3] == "Pad: D-pad, A accelerate, B or D-pad down brake,");
    CHECK(now[4] == "  RT none shift, LS view, Y hand brake," && now[5] == "  LT coin, RS START");
    CHECK(driver.set("pad_accelerate", -1) && driver.set("pad_accelerate_2", Pad::West) && driver.set("pad_brake", -1) && driver.set("pad_brake_2", -1));
    CHECK(driver.lines()[3] == "Pad: D-pad, X accelerate, none brake,");
    // Another driver has the controls as they start
    CHECK(Driver().lines() == first);
}

}   // namespace

int main() {
    test_keyboard();
    test_select_car();
    test_pad_select();
    test_pad();
    test_wheel();
    test_controls();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("sr2 drive: the keyboard, SELECT CAR, a pad, a wheel and controls given other keys and buttons all as expected\n");
    return 0;
}
