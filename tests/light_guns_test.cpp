// What the keyboard, the mouse and the gamepads do to a cabinet's two light
// guns (the engine's module, modules/light_guns.h), with no game and no
// device: the keys, the mouse, the pads and what there is to shoot at are
// made up here.
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "controls.h"
#include "light_guns.h"

using nico::gun::Guns;
using nico::gun::Seen;
using nico::gun::Shooters;
using nico::gun::Target;
using nico::Pad;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

constexpr int KEY_F2 = 0x71, KEY_F3 = 0x72, MOUSE_LEFT = 0x01, MOUSE_RIGHT = 0x02, MOUSE_MIDDLE = 0x04;
// A stick all the way over moves the sight so far in a sixtieth of a second, at the speed the controls start with
constexpr float STEP = 1.3f / 60;
constexpr float ASPECT = 496.0f / 384.0f;

bool near(float a, float b, float by = 1e-5f) { return std::fabs(a - b) <= by; }

// Pads made up by hand
class Pads final : public nico::Devices {
public:
    Pad pads[PADS];
    const Pad& pad(int i) const override { return pads[i]; }
    void rumble(int, float, float, int) override {}
    void rumble_triggers(int, float, float, int) override {}
    bool joysticks(nico::Joysticks*) override { return false; }
    std::vector<nico::Joystick> sticks;   // (their buttons, for a player's key that is one)
    const std::vector<nico::Joystick>& joystick_buttons() const override { return sticks; }
};

struct Keys {
    std::set<int> down;
    std::function<bool(int)> held = [this](int vk) { return down.count(vk) != 0; };
};

// A game in the test's hands: the shooters, what they are given and the clock
struct Bench {
    Shooters shooters;
    Keys keys;
    Pads pads;
    Seen seen;
    double t = 10;
    bool mouse = false;
    float pointer[2] = {0.5f, 0.5f};
    // The mice read by themselves (raw: given)
    bool raw = false;
    std::vector<nico::Mouse> mice;
    const std::vector<nico::Mouse>* given() const { return raw ? &mice : nullptr; }
    const Guns& step(double dt = 1.0 / 60) { return shooters.step(&keys.held, &pads, mouse ? pointer : nullptr, given(), seen, t += dt); }
    const Guns& held(double dt = 1.0 / 60) { return shooters.step(nullptr, nullptr, mouse ? pointer : nullptr, given(), seen, t += dt); }
    // A mouse of its own (a light gun: absolute), where it is, with a report now
    nico::Mouse& add_mouse(const std::string& id, float x, float y, bool absolute = false) {
        raw = true;
        nico::Mouse m;
        m.id = id, m.name = id, m.absolute = absolute, m.placed = true, m.at[0] = x, m.at[1] = y, m.heard = t;
        mice.push_back(m);
        return mice.back();
    }
    nico::Mouse& mouse_of(const std::string& id) {
        for (nico::Mouse& m : mice)
            if (m.id == id) return m;
        return mice.front();
    }
    // A mouse moved to a place, or its left button pressed or let go: a report
    void move(const std::string& id, float x, float y) {
        nico::Mouse& m = mouse_of(id);
        m.at[0] = x, m.at[1] = y, m.heard = t;
    }
    void press(const std::string& id, bool down) {
        nico::Mouse& m = mouse_of(id);
        if (down && !m.left) m.presses++;
        m.left = down, m.heard = t;
    }
    void point(float x, float y) { mouse = true, pointer[0] = x, pointer[1] = y; }
};

void test_keyboard() {
    Bench b;
    // Nothing held, nothing plugged in: the cabinet at rest, no gun pointed anywhere new
    Guns d = b.step();
    CHECK(!d.coin[0] && !d.coin[1] && !d.start[0] && !d.start[1] && !d.test && !d.service);
    for (const Guns::Gun& g : d.gun) CHECK(!g.aims && !g.trigger && !g.reload && !g.join && g.x == 0.5f && g.y == 0.5f);
    for (const Guns::PadSays& p : d.pad) CHECK(p.player == -1 && !p.fired && !p.reloaded && !p.used);

    // The buttons are held as the keys are
    b.keys.down = {'5', '2', KEY_F2};
    d = b.step();
    CHECK(d.coin[0] && !d.coin[1] && !d.start[0] && d.start[1] && d.test && !d.service);
    b.keys.down = {'6', '1', KEY_F3};
    d = b.step();
    CHECK(!d.coin[0] && d.coin[1] && d.start[0] && !d.start[1] && !d.test && d.service);
    CHECK(!d.gun[0].trigger && !d.gun[1].trigger);   // (no key is a trigger)

    // The window behind another, or the game held: nothing is
    b.keys.down = {'5', '1', '6', '2', KEY_F2, KEY_F3, MOUSE_LEFT, MOUSE_RIGHT};
    d = b.held();
    CHECK(!d.coin[0] && !d.coin[1] && !d.start[0] && !d.start[1] && !d.test && !d.service);
    CHECK(!d.gun[0].trigger && !d.gun[0].reload && !d.gun[0].aims);
    // ... and the game goes on with the keys as they are
    d = b.step();
    CHECK(d.coin[0] && d.coin[1] && d.start[0] && d.start[1] && d.test && d.service);
}

void test_mouse() {
    Bench b;
    b.step();
    // The gun points where the mouse does, as it is given: the game's own screen and beyond
    b.point(0.25f, 0.75f);
    Guns d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.25f && d.gun[0].y == 0.75f && !d.gun[0].trigger && !d.gun[0].reload);
    CHECK(!d.gun[1].aims && d.gun[1].x == 0.5f && d.gun[1].y == 0.5f);   // (player 2 has no gun)
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.25f);   // (said at every step, moved or not)

    // The left button fires, the right one reloads, and so does the middle one (a light gun that moves reload sends it)
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload && !d.gun[1].trigger);
    b.keys.down = {MOUSE_RIGHT};
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload && !d.gun[1].reload);
    b.keys.down = {MOUSE_MIDDLE};
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload);
    // ... unless a player's key has it: then it is that key alone
    CHECK(b.shooters.set("p2_start", MOUSE_MIDDLE));
    d = b.step();
    CHECK(!d.gun[0].reload && d.start[1]);
    CHECK(b.shooters.set("p2_start", 0));

    // A shot outside the game's picture, or on its very edge, reloads
    b.keys.down = {MOUSE_LEFT};
    const float out[][2] = {{0.0f, 0.5f}, {-0.2f, 0.5f}, {1.0f, 0.5f}, {1.3f, 0.5f}, {0.5f, 0.0f}, {0.5f, -0.1f}, {0.5f, 1.0f}, {0.5f, 1.2f}};
    for (const auto& at : out) {
        b.point(at[0], at[1]);
        d = b.step();
        CHECK(!d.gun[0].trigger && d.gun[0].reload && d.gun[0].aims && d.gun[0].x == at[0] && d.gun[0].y == at[1]);
    }
    const float in[][2] = {{0.001f, 0.5f}, {0.999f, 0.5f}, {0.5f, 0.001f}, {0.5f, 0.999f}};
    for (const auto& at : in) {
        b.point(at[0], at[1]);
        d = b.step();
        CHECK(d.gun[0].trigger && !d.gun[0].reload);
    }
    // A wider picture: its sides are the gun's too, as far as they reach and no farther
    b.seen.reach = 0.25f;
    b.point(1.2f, 0.5f);
    CHECK(b.step().gun[0].trigger);
    b.point(-0.2f, 0.5f);
    CHECK(b.step().gun[0].trigger);
    b.point(1.25f, 0.5f);
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload);
    b.point(-0.25f, 0.5f);
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload);
    b.point(1.2f, 1.0f);   // (never above or below)
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload);
    b.seen.reach = 0;

    // The mouse nowhere known: its buttons are still the gun's, which stays where it points
    b.point(1.3f, 0.5f);
    b.step();
    b.mouse = false;
    d = b.step();
    CHECK(!d.gun[0].aims && d.gun[0].x == 1.3f && d.gun[0].trigger && !d.gun[0].reload);

    // The game held, then going on with a button still down (the click that
    // closed a menu): no shot until it is let go
    b.point(0.5f, 0.5f);
    b.keys.down = {MOUSE_LEFT};
    d = b.held();
    CHECK(!d.gun[0].trigger && !d.gun[0].aims);
    d = b.step();
    CHECK(!d.gun[0].trigger && !d.gun[0].reload && d.gun[0].aims);
    b.keys.down = {MOUSE_RIGHT};   // (the other one down before the first is up: still held)
    d = b.step();
    CHECK(!d.gun[0].trigger && !d.gun[0].reload);
    b.keys.down.clear();
    b.step();
    b.keys.down = {MOUSE_LEFT};
    CHECK(b.step().gun[0].trigger);

    // The mouse turned off: neither its place nor its buttons are read
    CHECK(b.shooters.set("mouse_aim", 0));
    b.point(0.1f, 0.1f);
    d = b.step();
    CHECK(!d.gun[0].aims && !d.gun[0].trigger && d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);
}

void test_pad_sight() {
    Bench b;
    b.seen.reach = 5;   // (a picture with room to move in)
    Pad& pad = b.pads.pads[1];   // (in the second place: the first one plugged in all the same)
    pad.connected = true;
    Guns d = b.step();
    // The first pad is player 1's; left alone, it points the gun nowhere
    CHECK(d.pad[1].player == 0 && d.pad[0].player == -1 && d.pad[2].player == -1 && !d.pad[1].used);
    CHECK(!d.gun[0].aims && !d.gun[1].aims);

    // A stick all the way over moves the sight at the game's speed, across
    // and down by as many pixels
    pad.stick[0][0] = 1.0f;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.5f + STEP) && d.gun[0].y == 0.5f && d.pad[1].used);
    pad.stick[0][0] = 0, pad.stick[0][1] = -1.0f;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.5f + STEP) && near(d.gun[0].y, 0.5f - STEP * ASPECT));
    // Let go: the sight stays where it was left, and the pad still has the gun
    pad.stick[0][1] = 0;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.5f + STEP) && near(d.gun[0].y, 0.5f - STEP * ASPECT));
    // Inside the dead zone: nothing
    pad.stick[1][0] = 0.14f;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + STEP));
    // Half way: a fifth of the speed (fine aim near the centre)
    pad.stick[1][0] = 0.15f + 0.77f / 2;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + STEP + STEP * 0.2f));
    // The two sticks together: each one's push
    pad.stick[1][0] = 0;
    pad.stick[0][0] = -1.0f, pad.stick[1][0] = -1.0f;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + STEP * 1.2f - 2 * STEP));
    pad.stick[0][0] = pad.stick[1][0] = 0;

    // A stick pressed: the sight back in the middle
    pad.pressed[Pad::RightStick] = true;
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);
    pad.pressed[Pad::RightStick] = false;

    // Held all the way for a while: up to 70% faster
    pad.stick[0][0] = 1.0f;
    float was = b.step().gun[0].x, now = was;
    for (int i = 0; i < 6; i++) {   // (not at once)
        now = b.step().gun[0].x;
        CHECK(near(now - was, STEP));
        was = now;
    }
    for (int i = 0; i < 40; i++) was = now, now = b.step().gun[0].x;
    CHECK(near(now - was, STEP * 1.7f));
    pad.stick[0][0] = 0.9f;   // (not quite all the way: the speed it started with)
    was = b.step().gun[0].x;
    pad.stick[0][0] = 1.0f;
    CHECK(near(b.step().gun[0].x - was, STEP));
    pad.stick[0][0] = 0;

    // The speed a player sets: twice as fast every four steps up
    CHECK(b.shooters.set("pad_stick_speed", 9));
    pad.pressed[Pad::LeftStick] = true;
    b.step();
    pad.pressed[Pad::LeftStick] = false;
    pad.stick[0][0] = -1.0f;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f - 2 * STEP));
    CHECK(b.shooters.set("pad_stick_speed", 1));
    was = d.gun[0].x;
    CHECK(near(b.step().gun[0].x - was, -STEP / 2));
    CHECK(b.shooters.set("pad_stick_speed", 5));
    pad.stick[0][0] = 0;

    // Stick dead zone: the sight answers from there; Stick response Linear: half way, half the speed
    pad.pressed[Pad::LeftStick] = true;
    b.step();
    pad.pressed[Pad::LeftStick] = false;
    CHECK(b.shooters.set("pad_stick_dead_zone", 5));
    pad.stick[0][0] = 0.1f;   // (inside 15%, past 5%)
    CHECK(b.step().gun[0].x > 0.5f);
    CHECK(b.shooters.set("pad_stick_dead_zone", 0) && b.shooters.set("pad_stick_response", 1));
    pad.stick[0][0] = 0.46f;   // (half way to where it gives everything, 0.92)
    was = b.step().gun[0].x;
    CHECK(near(b.step().gun[0].x - was, STEP * 0.5f));
    CHECK(b.shooters.set("pad_stick_dead_zone", 15) && b.shooters.set("pad_stick_response", 0));
    pad.stick[0][0] = -1.0f;

    // The sight goes as far as the picture does: its sides, never above or below
    b.seen.reach = 0.25f;
    for (int i = 0; i < 200; i++) d = b.step();
    CHECK(d.gun[0].x == -0.25f);
    pad.stick[0][0] = 1.0f, pad.stick[0][1] = 1.0f;
    for (int i = 0; i < 300; i++) d = b.step();
    CHECK(d.gun[0].x == 1.25f && d.gun[0].y == 1.0f);
    pad.stick[0][1] = -1.0f;
    for (int i = 0; i < 300; i++) d = b.step();
    CHECK(d.gun[0].y == 0.0f);
    b.seen.reach = 0;   // (the game's own picture: at the next push the sight is inside it)
    pad.stick[0][0] = 1.0f, pad.stick[0][1] = 0;
    CHECK(b.step().gun[0].x == 1.0f);
    pad.stick[0][0] = 0;
}

void test_mouse_and_pad() {
    Bench b;
    Pad& pad = b.pads.pads[0];
    pad.connected = true;
    b.step();
    // The mouse aims until the pad moves the sight, which starts from where the gun points
    b.point(0.2f, 0.8f);
    Guns d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.2f && d.gun[0].y == 0.8f);
    pad.stick[0][0] = 1.0f;
    d = b.step();   // (the mouse still, said to be where it was)
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.2f + STEP) && d.gun[0].y == 0.8f);
    pad.stick[0][0] = 0;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.2f + STEP));   // (the pad has it)
    // The mouse moves, if only up or down: it aims again, and the pad's sight goes with the gun
    b.point(0.2f, 0.7f);
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.2f && d.gun[0].y == 0.7f);
    b.point(0.6f, 0.4f);
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.6f && d.gun[0].y == 0.4f);
    b.point(1.7f, -0.3f);   // (outside the picture: the pad's sight waits on its edge)
    b.step();
    pad.stick[0][1] = 1.0f;
    d = b.step();
    CHECK(near(d.gun[0].x, 1.0f) && near(d.gun[0].y, STEP * ASPECT));
    pad.stick[0][1] = 0;

    // A pad's buttons do not take the gun from the mouse, but they are the gun's
    b.point(0.3f, 0.3f);
    b.step();
    b.keys.down = {MOUSE_LEFT};   // (the mouse's own, with the pad left alone)
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload && !d.pad[0].fired);
    b.keys.down.clear();
    pad.trigger[1] = 1.0f;
    d = b.step();
    CHECK(d.gun[0].trigger && d.gun[0].x == 0.3f && d.gun[0].y == 0.3f && d.pad[0].fired);
    pad.trigger[1] = 0;
    // ... nor does a shot of the pad's outside the picture reload (the mouse's does)
    b.point(1.0f, 0.5f);
    b.step();
    pad.down[Pad::South] = true;
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload);
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(d.gun[0].trigger && d.gun[0].reload);   // (the mouse reloading, the pad firing)
    pad.down[Pad::South] = false;
    b.keys.down.clear();

    // A stick pressed takes the gun from the mouse, to the middle
    b.point(0.35f, 0.3f);
    CHECK(b.step().gun[0].x == 0.35f);
    pad.pressed[Pad::RightStick] = true;
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);
    pad.pressed[Pad::RightStick] = false;
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);

    // The pad's START gives it the gun, whether its player is in a game or not
    b.point(1.0f, 0.3f);   // (the mouse on the picture's edge, where its shots reload)
    CHECK(b.step().gun[0].x == 1.0f);
    pad.pressed[Pad::Start] = true;
    d = b.step();
    CHECK(d.gun[0].join);
    pad.pressed[Pad::Start] = false;
    d = b.step();
    CHECK(!d.gun[0].join && d.gun[0].aims && d.gun[0].x == 1.0f && d.gun[0].y == 0.3f);
    // (the gun is the pad's now: the mouse's button fires it where the pad
    // points, and where the mouse is counts for nothing)
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload);
    b.keys.down.clear();
    b.point(1.0f, 0.3f);   // (the mouse has not moved)
    pad.stick[0][0] = -1.0f;
    d = b.step();
    CHECK(near(d.gun[0].x, 1.0f - STEP));
    pad.stick[0][0] = 0;
    b.point(0.9f, 0.9f);
    CHECK(b.step().gun[0].x == 0.9f);
    b.seen.playing[0] = true;
    pad.pressed[Pad::Start] = true;
    d = b.step();
    CHECK(!d.gun[0].join);   // (in a game already: no credit, no START)
    pad.pressed[Pad::Start] = false;
    b.point(0.9f, 0.9f);
    pad.pressed[Pad::LeftStick] = true;
    d = b.step();
    CHECK(d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);   // (the pad has the gun)
    pad.pressed[Pad::LeftStick] = false;

    // The pad unplugged: the mouse aims again, moved or not
    pad.connected = false;
    b.step();
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.9f && d.gun[0].y == 0.9f && d.pad[0].player == -1);
    // ... and plugged in again: its sight is where it left it, for when it moves
    pad.connected = true;
    b.step();
    b.mouse = false;
    pad.stick[0][0] = -1.0f;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.9f - STEP) && near(d.gun[0].y, 0.9f));
}

void test_two_players() {
    Bench b;
    Pad &one = b.pads.pads[0], &two = b.pads.pads[2], &three = b.pads.pads[3];
    one.connected = two.connected = true;
    b.point(0.1f, 0.1f);
    Guns d = b.step();
    // The first pad is player 1's, with the mouse; any other is player 2's,
    // and has that gun whether it moves or not
    CHECK(d.pad[0].player == 0 && d.pad[1].player == -1 && d.pad[2].player == 1 && d.pad[3].player == -1);
    CHECK(d.gun[0].aims && d.gun[0].x == 0.1f && d.gun[1].aims && d.gun[1].x == 0.5f && d.gun[1].y == 0.5f);
    two.stick[1][0] = 1.0f;
    d = b.step();
    CHECK(near(d.gun[1].x, 0.5f + STEP) && d.gun[0].x == 0.1f);
    two.stick[1][0] = 0;
    // Each pad's buttons are its player's gun's
    two.down[Pad::RightShoulder] = true;
    one.trigger[0] = 0.5f;
    d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload && d.gun[1].trigger && !d.gun[1].reload);
    CHECK(d.pad[0].reloaded && !d.pad[0].fired && d.pad[2].fired && !d.pad[2].reloaded);
    two.down[Pad::RightShoulder] = false, one.trigger[0] = 0;
    b.step();
    // ... and its START its player's way into the game
    two.pressed[Pad::Start] = true;
    b.seen.playing[0] = true;
    d = b.step();
    CHECK(d.gun[1].join && !d.gun[0].join);
    two.pressed[Pad::Start] = false;
    d = b.step();
    CHECK(!d.gun[1].join && d.gun[0].aims && d.gun[0].x == 0.1f);   // (the mouse still has player 1's gun)
    b.seen.playing[1] = true;
    two.pressed[Pad::Start] = true;
    CHECK(!b.step().gun[1].join);
    two.pressed[Pad::Start] = false;
    // The mouse does not move player 2's sight, nor the first pad's stick
    b.point(0.7f, 0.2f);
    one.stick[0][1] = 1.0f;
    d = b.step();
    CHECK(near(d.gun[1].x, 0.5f + STEP) && d.gun[1].y == 0.5f);
    one.stick[0][1] = 0;

    // A third pad is player 2's as well
    three.connected = true;
    three.down[Pad::West] = true;
    d = b.step();
    CHECK(d.pad[3].player == 1 && d.gun[1].reload && d.pad[3].reloaded && !d.pad[2].reloaded);
    three.down[Pad::West] = false;
    three.connected = false;
    // A pad unplugged and plugged in again has its sight where it left it,
    // and a trigger it comes back with held is a new pull
    two.down[Pad::South] = true;
    CHECK(b.step().pad[2].fired);
    CHECK(!b.step().pad[2].fired);
    two.connected = false;
    d = b.step();
    CHECK(d.pad[2].player == -1 && !d.gun[1].aims && !d.gun[1].trigger);
    two.connected = true;
    d = b.step();
    CHECK(d.gun[1].aims && near(d.gun[1].x, 0.5f + STEP) && d.gun[1].y == 0.5f && d.gun[1].trigger && d.pad[2].fired);
    two.down[Pad::South] = false;
    // The first pad unplugged: the next one is the first, with the mouse, and player 2 has no gun
    one.connected = false;
    b.point(0.3f, 0.6f);
    d = b.step();
    CHECK(d.pad[0].player == -1 && d.pad[2].player == 0);
    CHECK(d.gun[0].aims && d.gun[0].x == 0.3f && d.gun[0].y == 0.6f && !d.gun[1].aims);
    // No pads read at all (the game held): no pad is anyone's
    d = b.held();
    CHECK(d.pad[2].player == -1 && !d.gun[0].aims && !d.gun[1].aims);
}

void test_pad_buttons() {
    Bench b;
    Pad& pad = b.pads.pads[0];
    pad.connected = true;
    Guns d = b.step();
    // Each of the inputs that fire, and each that reloads; pulled once, said once
    struct {
        int input;
        bool fires;
    } const all[] = {{Pad::RightTrigger, true}, {Pad::RightShoulder, true}, {Pad::South, true}, {Pad::LeftTrigger, false}, {Pad::LeftShoulder, false}, {Pad::West, false}};
    for (const auto& a : all) {
        auto press = [&](float how) {
            if (a.input >= Pad::BUTTONS) pad.trigger[a.input - Pad::LeftTrigger] = how;
            else pad.down[a.input] = how > 0;
        };
        press(1.0f);
        d = b.step();
        CHECK(d.gun[0].trigger == a.fires && d.gun[0].reload == !a.fires && d.pad[0].fired == a.fires && d.pad[0].reloaded == !a.fires && d.pad[0].used);
        d = b.step();
        CHECK(d.gun[0].trigger == a.fires && d.gun[0].reload == !a.fires && !d.pad[0].fired && !d.pad[0].reloaded);
        press(0);
        d = b.step();
        CHECK(!d.gun[0].trigger && !d.gun[0].reload && !d.pad[0].fired && !d.pad[0].reloaded);
    }
    pad.down[Pad::East] = pad.down[Pad::North] = true;   // (nothing, until a player says so)
    d = b.step();
    CHECK(!d.gun[0].trigger && !d.gun[0].reload && !d.gun[1].trigger);
    pad.down[Pad::East] = pad.down[Pad::North] = false;
    // A trigger is down past a third of its travel
    pad.trigger[1] = 0.3f;
    CHECK(!b.step().gun[0].trigger);
    pad.trigger[1] = 0.4f;
    CHECK(b.step().gun[0].trigger);
    // Reloading while the trigger is held: both are, and only the shot was felt
    pad.trigger[0] = 1.0f;
    d = b.step();
    CHECK(d.gun[0].trigger && d.gun[0].reload && !d.pad[0].fired && d.pad[0].reloaded);
    pad.trigger[0] = pad.trigger[1] = 0;
    b.step();
    pad.trigger[0] = pad.trigger[1] = 1.0f;   // (the two at once: the shot)
    d = b.step();
    CHECK(d.pad[0].fired && !d.pad[0].reloaded);
    pad.trigger[0] = pad.trigger[1] = 0;
    b.step();

    // The game held with the trigger down, then going on: no shot until it is let go
    pad.trigger[1] = 1.0f;
    b.held();
    d = b.step();
    CHECK(!d.gun[0].trigger && !d.pad[0].fired);
    pad.trigger[1] = 0;
    b.step();
    pad.trigger[1] = 1.0f;
    d = b.step();
    CHECK(d.gun[0].trigger && d.pad[0].fired);
    pad.trigger[1] = 0;

    // BACK is a coin, in for a tenth of a second however short the press
    pad.pressed[Pad::Back] = true;
    d = b.step(0.01);
    CHECK(d.coin[0] && !d.coin[1] && !d.gun[0].join);
    pad.pressed[Pad::Back] = false;
    CHECK(b.step(0.05).coin[0]);
    CHECK(b.step(0.03).coin[0]);
    CHECK(!b.step(0.03).coin[0]);
    // ... and the game held meanwhile takes it out
    pad.pressed[Pad::Back] = true;
    CHECK(b.step(0.01).coin[0]);
    pad.pressed[Pad::Back] = false;
    b.held(0.01);
    CHECK(!b.step(0.01).coin[0]);
    // START joins the game: a credit and START are the game's own to give
    pad.pressed[Pad::Start] = true;
    d = b.step();
    CHECK(d.gun[0].join && !d.gun[1].join && !d.start[0] && !d.coin[0]);
    CHECK(!d.pad[0].pauses);
    pad.pressed[Pad::Start] = false;
    CHECK(!b.step().gun[0].join);
    // ... and once its player is in it, asks for the pause, at the press alone
    b.seen.playing[0] = true;
    pad.pressed[Pad::Start] = true;
    d = b.step();
    CHECK(d.pad[0].pauses && !d.gun[0].join && !d.start[0]);
    pad.pressed[Pad::Start] = false;
    CHECK(!b.step().pad[0].pauses);
    b.seen.playing[0] = false;

    // A control on a trigger is pressed when the trigger goes past half way, once
    CHECK(b.shooters.set("pad_start", Pad::LeftTrigger) && b.shooters.set("pad_reload", -1));
    pad.trigger[0] = 0.4f;
    CHECK(!b.step().gun[0].join);
    pad.trigger[0] = 0.6f;
    CHECK(b.step().gun[0].join);
    CHECK(!b.step().gun[0].join);
    pad.trigger[0] = 0;
    b.step();
    CHECK(b.shooters.set("pad_coin", Pad::RightTrigger) && b.shooters.set("pad_fire", -1));
    pad.trigger[1] = 0.6f;
    d = b.step();
    CHECK(d.coin[0] && !d.gun[0].trigger);
    pad.trigger[1] = 0;

    // A pad left alone for a minute is in nobody's hands; any touch and it is again
    Bench c;
    Pad& idle = c.pads.pads[0];
    idle.connected = true;
    CHECK(!c.step().pad[0].used);
    idle.down[Pad::North] = true;
    CHECK(c.step().pad[0].used);
    idle.down[Pad::North] = false;
    CHECK(c.step(59).pad[0].used);
    CHECK(!c.step(2).pad[0].used);
    idle.stick[1][1] = 0.5f;
    CHECK(c.step().pad[0].used);
    idle.stick[1][1] = 0;
    c.step(100);
    idle.trigger[0] = 0.5f;
    CHECK(c.step().pad[0].used);
}

void test_aim_assist() {
    // Medium, as it starts: eight tenths of the whole
    const float K = 0.8f;
    std::vector<Target> targets = {{0.4f, 0.4f, 0.6f, 0.6f}};
    Bench b;
    b.seen.targets = &targets;
    Pad& pad = b.pads.pads[0];
    pad.connected = true;
    b.step();
    // On a target, in its middle: the stick moves the sight slower
    pad.stick[0][0] = 1.0f;
    Guns d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + STEP * (1 - 0.55f * K)));
    pad.stick[0][0] = 0;
    // ... and off its middle, the sight is drawn to it while a stick is pushed
    pad.pressed[Pad::LeftStick] = true;
    b.step();
    pad.pressed[Pad::LeftStick] = false;
    targets[0] = {0.45f, 0.3f, 0.75f, 0.6f};   // (its middle: 0.6, 0.45; it has moved too far to be followed)
    pad.stick[0][1] = 1.0f;
    d = b.step();
    const float f = (4.0f / 60) * 0.35f * K;
    CHECK(near(d.gun[0].x, 0.5f + 0.1f * f) && near(d.gun[0].y, 0.5f + STEP * ASPECT * (1 - 0.55f * K) - 0.05f * f));
    pad.stick[0][1] = 0;
    // With no stick pushed the sight is not drawn anywhere
    float x = d.gun[0].x, y = d.gun[0].y;
    d = b.step();
    CHECK(d.gun[0].x == x && d.gun[0].y == y);
    // The target moves: the sight goes with it, most of the way
    targets[0] = {0.46f, 0.32f, 0.76f, 0.62f};
    d = b.step();
    CHECK(near(d.gun[0].x, x + 0.01f * 0.7f * K) && near(d.gun[0].y, y + 0.02f * 0.7f * K));
    // ... but not when it jumps (another one in its place)
    x = d.gun[0].x, y = d.gun[0].y;
    targets[0] = {0.40f, 0.32f, 0.70f, 0.62f};   // (0.06 of the screen's width: 30 pixels)
    d = b.step();
    CHECK(d.gun[0].x == x && d.gun[0].y == y);
    targets[0] = {0.40f, 0.25f, 0.70f, 0.55f};   // (0.07 of its height: 27 pixels)
    d = b.step();
    CHECK(d.gun[0].x == x && d.gun[0].y == y);

    // Near a target, it is followed as much less as it is far
    {
        Bench h;
        std::vector<Target> list = {{0.3f, 0.5f + 7.0f / 384, 0.7f, 0.9f}};   // (7 pixels under the sight)
        h.seen.targets = &list;
        Pad& q = h.pads.pads[0];
        q.connected = true;
        q.pressed[Pad::LeftStick] = true;   // (the pad has the gun, in the middle)
        h.step();
        q.pressed[Pad::LeftStick] = false;
        h.step();
        list[0].x0 = 0.31f, list[0].x1 = 0.71f;
        d = h.step();
        CHECK(near(d.gun[0].x, 0.5f + 0.01f * 0.7f * K * 0.5f) && d.gun[0].y == 0.5f);
        // A target that comes where another was a moment ago is not that one: nothing to follow
        x = d.gun[0].x;
        list.clear();
        CHECK(h.step().gun[0].x == x);
        list = {{0.32f, 0.5f + 7.0f / 384, 0.72f, 0.9f}};
        CHECK(h.step().gun[0].x == x);
        list[0].x0 = 0.33f, list[0].x1 = 0.73f;   // (... from then on it is)
        CHECK(near(h.step().gun[0].x, x + 0.01f * 0.7f * K * 0.5f));
    }

    // Following a target does not take the gun from the mouse
    b.point(0.5f, 0.5f);
    d = b.step();
    CHECK(d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);
    targets[0] = {0.41f, 0.25f, 0.71f, 0.55f};
    d = b.step();
    CHECK(d.gun[0].x == 0.5f && d.gun[0].y == 0.5f);
    b.mouse = false;

    // Near a target, within 14 pixels of it: as much less as it is far
    Bench c;
    std::vector<Target> one = {{0.6f, 0.0f, 0.9f, 1.0f}};
    c.seen.targets = &one;
    Pad& p = c.pads.pads[0];
    p.connected = true;
    c.step();
    one[0].x0 = 0.5f + 7.0f / 496;   // (7 pixels to the right of the sight)
    p.stick[0][1] = -1.0f;
    d = c.step();
    CHECK(near(d.gun[0].y, 0.5f - STEP * ASPECT * (1 - 0.55f * K * 0.5f)));
    // (... and drawn to its middle, half as much)
    CHECK(near(d.gun[0].x, 0.5f + ((one[0].x0 + 0.9f) / 2 - 0.5f) * (4.0f / 60) * 0.35f * K * 0.5f));
    // Farther than that: as if there were nothing
    p.pressed[Pad::LeftStick] = true;
    p.stick[0][1] = 0;
    c.step();
    p.pressed[Pad::LeftStick] = false;
    one[0].x0 = 0.5f + 15.0f / 496;
    p.stick[0][1] = -1.0f;
    d = c.step();
    CHECK(near(d.gun[0].y, 0.5f - STEP * ASPECT) && d.gun[0].x == 0.5f);
    p.stick[0][1] = 0;
    // Up and down count in the screen's own pixels
    p.pressed[Pad::LeftStick] = true;
    c.step();
    p.pressed[Pad::LeftStick] = false;
    one[0] = {0.0f, 0.5f + 7.0f / 384, 1.0f, 0.9f};
    p.stick[0][0] = 1.0f;
    d = c.step();
    CHECK(near(d.gun[0].x, 0.5f + STEP * (1 - 0.55f * K * 0.5f)));
    p.stick[0][0] = 0;

    // Inside two targets: the smaller one (the nearer, in front), whichever comes first
    for (int order = 0; order < 2; order++) {
        Bench e;
        const Target big = {0.0f, 0.0f, 1.0f, 1.0f}, small = {0.45f, 0.45f, 0.65f, 0.65f};
        std::vector<Target> two = order ? std::vector<Target>{big, small} : std::vector<Target>{small, big};
        e.seen.targets = &two;
        Pad& q = e.pads.pads[0];
        q.connected = true;
        e.step();
        q.stick[0][1] = 1.0f;   // (down: what it is drawn across by tells which one)
        d = e.step();
        CHECK(near(d.gun[0].x, 0.5f + 0.05f * (4.0f / 60) * 0.35f * K));
    }

    // The strength a player sets, and none at all
    const float strength[4] = {0.0f, 0.5f, 0.8f, 1.0f};
    for (int level = 0; level < 4; level++) {
        Bench e;
        std::vector<Target> mid = {{0.4f, 0.4f, 0.6f, 0.6f}};
        e.seen.targets = &mid;
        CHECK(e.shooters.set("pad_aim_assist", level));
        Pad& q = e.pads.pads[0];
        q.connected = true;
        e.step();
        q.stick[0][0] = 1.0f;
        d = e.step();
        CHECK(near(d.gun[0].x, 0.5f + STEP * (1 - 0.55f * strength[level])));
        q.stick[0][0] = 0;
        mid[0] = {0.41f, 0.4f, 0.61f, 0.6f};
        x = d.gun[0].x;
        d = e.step();
        CHECK(near(d.gun[0].x, x + 0.01f * 0.7f * strength[level]));
    }
    // Nothing to shoot at, said or not: the sticks as they are
    Bench g;
    Pad& q = g.pads.pads[0];
    q.connected = true;
    g.step();
    q.stick[0][0] = 1.0f;
    CHECK(near(g.step().gun[0].x, 0.5f + STEP));
    std::vector<Target> none;
    g.seen.targets = &none;
    CHECK(near(g.step().gun[0].x, 0.5f + 2 * STEP));
}

void test_settings() {
    Shooters s;
    const std::vector<nico::Setting> all = s.settings();
    std::vector<std::string> ids = {"key_coin", "key_start", "key_coin_2", "key_start_2", "key_test", "key_service"};
    for (const char* p : {"p1_", "p2_"})
        for (const char* a : {"up", "down", "left", "right", "shoot", "reload", "coin", "start", "menu"})
            for (const char* also : {"", "_also"}) ids.push_back(std::string(p) + a + also);
    const size_t K = ids.size();   // (42: the keys; the rest as before)
    for (const char* id : {"mouse_aim", "edge_reload", "pad_stick_speed", "pad_stick_dead_zone", "pad_stick_response", "pad_aim_assist", "pad_gyro", "pad_gyro_speed", "pad_fire", "pad_fire_2",
                           "pad_fire_3", "pad_reload", "pad_reload_2", "pad_reload_3", "pad_coin", "pad_start", "sight", "sight_style", "sight_size", "sight_hide",
                           "second_mouse", "mouse_confine", "gun_border", "gun_p1", "gun_p2", "pad_player"})
        ids.push_back(id);
    CHECK(all.size() == ids.size());
    for (size_t i = 0; i < all.size() && i < ids.size(); i++) {
        const nico::Setting& a = all[i];
        CHECK(a.id == ids[i] && !a.label.empty() && a.value == a.initial);
        const size_t j = i < K ? 0 : i - K + 6;   // (as the list was before the players' keys)
        CHECK(a.group == (i < 6 ? "Keyboard" : i < 24 ? "Player 1 keys" : i < K ? "Player 2 keys" : j < 8 ? "Mouse" : j < 22 ? "Pad" : j < 26 ? "Crosshair" : j < 31 ? "Mouse" : "Pad"));
        CHECK(a.fixed == (i < 6));
        if (i >= 6 && i < K) CHECK(a.kind == nico::Setting::Kind::Key && a.value == 0 && (a.label.find(", also") != std::string::npos) == (i % 2 == 1));
    }
    CHECK(all[0].value == '5' && all[1].value == '1' && all[2].value == '6' && all[3].value == '2' && all[4].value == KEY_F2 && all[5].value == KEY_F3);
    auto at = [&](size_t j) -> const nico::Setting& { return all[j - 6 + K]; };   // (as numbered before)
    CHECK(at(6).kind == nico::Setting::Kind::Switch && at(6).value == 1);
    CHECK(at(7).kind == nico::Setting::Kind::Switch && at(7).value == 1);
    CHECK(at(8).kind == nico::Setting::Kind::Level && at(8).value == 5 && at(8).least == 1 && at(8).most == 10);
    CHECK(at(9).kind == nico::Setting::Kind::Level && at(9).value == 15 && at(9).least == 0 && at(9).most == 30 && at(9).unit == "%");
    CHECK(at(10).kind == nico::Setting::Kind::Choice && at(10).value == 0 && at(10).choices.size() == 2);
    CHECK(at(11).kind == nico::Setting::Kind::Choice && at(11).value == 2 && at(11).choices.size() == 4);
    CHECK(at(12).kind == nico::Setting::Kind::Switch && at(12).value == 0);
    CHECK(at(13).kind == nico::Setting::Kind::Level && at(13).value == 5 && at(13).least == 1 && at(13).most == 10);
    CHECK(at(14).value == Pad::RightTrigger && at(15).value == Pad::RightShoulder && at(16).value == Pad::South);
    CHECK(at(17).value == Pad::LeftTrigger && at(18).value == Pad::LeftShoulder && at(19).value == Pad::West);
    CHECK(at(20).value == Pad::Back && at(21).value == Pad::Start);
    CHECK(at(22).kind == nico::Setting::Kind::Switch && at(22).value == 1);
    CHECK(at(23).kind == nico::Setting::Kind::Choice && at(23).value == 0 && at(23).choices.size() == nico::Sight::LOOKS - 1);
    CHECK(at(24).kind == nico::Setting::Kind::Level && at(24).value == 5 && at(24).least == 1 && at(24).most == 10);
    CHECK(at(25).kind == nico::Setting::Kind::Choice && at(25).value == 0 && at(25).choices.size() == 4);
    CHECK(at(26).kind == nico::Setting::Kind::Switch && at(26).value == 1);
    CHECK(at(27).kind == nico::Setting::Kind::Switch && at(27).value == 0);
    CHECK(at(28).kind == nico::Setting::Kind::Choice && at(28).value == 0 && at(28).choices.size() == 6);
    CHECK(at(29).kind == nico::Setting::Kind::Kept && at(29).value == 0 && at(30).kind == nico::Setting::Kind::Kept && at(30).value == 0);
    CHECK(at(31).kind == nico::Setting::Kind::Choice && at(31).value == 0 && at(31).choices.size() == 3);
    // (the white border: none at first, then hundredths of the window's height, five at most)
    CHECK(s.border() == 0.0f);
    CHECK(s.set("gun_border", 3) && near(s.border(), 0.03f));
    CHECK(!s.set("gun_border", 6) && near(s.border(), 0.03f));
    // (a gun picked is kept as a number: any)
    CHECK(s.set("gun_p1", nico::gun::mouse_key("a mouse")) && s.controls.gun[0] == nico::gun::mouse_key("a mouse") && s.set("gun_p1", 0));

    // Set by its id, with a value of its own; the ones that are always the same are not set (but player 1's
    // coin and START, which could be changed before, give their key to player 1's own row)
    CHECK(s.set("key_coin", 'C') && s.set("key_start", 'S') && s.set("pad_reload_3", Pad::East) && s.set("pad_fire_2", -1));
    CHECK(s.controls.key[0][nico::gun::Controls::Coin][0] == 'C' && s.controls.key[0][nico::gun::Controls::Start][0] == 'S');
    CHECK(!s.set("key_coin", '5') && !s.set("key_coin_2", 'X') && !s.set("key_test", 'T') && !s.set("no_such", 1) && !s.set("p1_up", 256));
    CHECK(!s.set("pad_stick_speed", 0) && !s.set("pad_stick_speed", 11) && !s.set("pad_aim_assist", 4) && !s.set("mouse_aim", 2) && !s.set("pad_fire", Pad::INPUTS));
    CHECK(!s.set("pad_stick_dead_zone", 31) && !s.set("pad_stick_dead_zone", -1) && !s.set("pad_stick_response", 2));
    CHECK(!s.set("pad_gyro", 2) && !s.set("pad_gyro_speed", 0) && !s.set("sight_hide", 4) && !s.set("edge_reload", -1));
    const std::vector<nico::Setting> now = s.settings();
    auto now_at = [&](size_t j) -> const nico::Setting& { return now[j - 6 + K]; };
    CHECK(now[0].value == '5' && now[18].id == "p1_coin" && now[18].value == 'C' && now[18].initial == 0 && now[20].value == 'S');
    CHECK(now_at(19).value == Pad::East && now_at(19).initial == Pad::West && now_at(15).value == -1);
    CHECK(now_at(8).value == 5 && now_at(11).value == 2 && now_at(6).value == 1 && now_at(12).value == 0);

    // ... and the controls are then those
    Bench b;
    b.shooters = s;
    Pad& pad = b.pads.pads[0];
    pad.connected = true;
    b.keys.down = {'5', '1'};   // (always theirs)
    Guns d = b.step();
    CHECK(d.coin[0] && d.start[0]);
    b.keys.down = {'C', 'S'};
    d = b.step();
    CHECK(d.coin[0] && d.start[0]);
    pad.down[Pad::East] = true;
    CHECK(b.step().gun[0].reload);
    pad.down[Pad::East] = false;
    pad.down[Pad::RightShoulder] = true;   // (no longer a trigger)
    CHECK(!b.step().gun[0].trigger);

    // What they are, in words: the keys and the buttons as they are now
    std::string text;
    for (const std::string& line : s.lines()) text += line + "\n";
    CHECK(text.find("5: coin") != std::string::npos && text.find("Player 1's keys: C: Coin, S: START") != std::string::npos && text.find("Mouse") != std::string::npos);
    CHECK(text.find(nico::pad_input_name(Pad::East) + " reloads") != std::string::npos);
    CHECK(text.find(nico::pad_input_name(Pad::RightTrigger) + " or " + nico::pad_input_name(Pad::South) + " fires") != std::string::npos);
    CHECK(s.set("mouse_aim", 0) && s.set("pad_fire", -1) && s.set("pad_fire_3", -1));
    text.clear();
    for (const std::string& line : s.lines()) text += line + "\n";
    CHECK(text.find("Mouse:") == std::string::npos && text.find("none fires") != std::string::npos);
}

void test_sights() {
    Bench b;
    b.step();
    CHECK(b.shooters.sights().empty());   // nothing has aimed yet
    b.point(0.25f, 0.75f);
    b.step();
    std::vector<nico::Sight> v = b.shooters.sights();
    CHECK(v.size() == 1 && v[0].player == 0 && v[0].x == 0.25f && v[0].y == 0.75f && v[0].look == nico::Sight::RingCross && v[0].size == 5);
    // Off the picture: none (in the sides of a wider one: there)
    b.point(-0.1f, 0.5f);
    b.step();
    CHECK(b.shooters.sights().empty());
    b.seen.reach = 0.2f;
    b.step();
    CHECK(b.shooters.sights().size() == 1);
    // Player 2's once a pad of theirs is used, or they are in a game
    b.pads.pads[0].connected = b.pads.pads[1].connected = true;
    b.step();
    CHECK(b.shooters.sights().size() == 1);
    b.pads.pads[1].stick[0][0] = 1;
    b.step();
    v = b.shooters.sights();
    CHECK(v.size() == 2 && v[1].player == 1 && v[1].x > 0.5f);
    // As the players set them
    CHECK(b.shooters.set("sight_style", nico::Sight::Dot - 1) && b.shooters.set("sight_size", 9) && !b.shooters.set("sight_size", 11));
    v = b.shooters.sights();
    CHECK(v.size() == 2 && v[0].look == nico::Sight::Dot && v[1].size == 9);
    CHECK(b.shooters.set("sight_style", nico::Sight::Picture - 1) && b.shooters.sights()[0].look == nico::Sight::Picture && !b.shooters.set("sight_style", 5));
    CHECK(b.shooters.set("sight", 0) && b.shooters.sights().empty() && !b.shooters.set("sight", 2));
}

// A pad with a gyroscope: turning it moves its sight, once the players turn that on
void test_gyro() {
    Bench b;
    Pad& pad = b.pads.pads[0];
    pad.connected = true, pad.gyro = true;
    b.step();
    // Off at first: a turn does nothing
    pad.turn[0] = -0.1f;
    Guns d = b.step();
    CHECK(!d.gun[0].aims && near(d.gun[0].x, 0.5f));
    // On: a turn to the right moves the sight right, a screen width for 0.8 radians at speed 5
    CHECK(b.shooters.set("pad_gyro", 1));
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.5f + 0.1f / 0.8f) && near(d.gun[0].y, 0.5f));
    // Its front tilted up: the sight goes up, as many pixels as across
    pad.turn[0] = 0, pad.turn[1] = 0.05f;
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + 0.1f / 0.8f) && near(d.gun[0].y, 0.5f - 0.05f / 0.8f * ASPECT));
    // Faster at a higher speed: twice as fast every 2.5 steps
    CHECK(b.shooters.set("pad_gyro_speed", 10));
    pad.turn[0] = 0.01f, pad.turn[1] = 0;
    const float x = d.gun[0].x;
    d = b.step();
    CHECK(near(d.gun[0].x, x - 0.01f / 0.8f * std::exp2(5.0f / 2.5f)));
    CHECK(b.shooters.set("pad_gyro_speed", 5));
    // A pad with no gyroscope: nothing, whatever it says
    pad.gyro = false;
    pad.turn[0] = 0.2f;
    CHECK(near(b.step().gun[0].x, d.gun[0].x));
    pad.gyro = true;
    pad.turn[0] = 0;

    // The mouse aims: a pad lying on the desk, whose gyroscope barely moves, does not take the gun from it
    b.point(0.25f, 0.25f);
    b.step();
    pad.turn[0] = 0.0003f;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.25f) && near(d.gun[0].y, 0.25f));
    // ... a real turn does
    pad.turn[0] = -0.05f;
    d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.25f + 0.05f / 0.8f));
    pad.turn[0] = 0;
}

// The mouse's shot off the picture reloads, unless the players turn that off
void test_edge_reload() {
    Bench b;
    b.point(-0.1f, 0.5f);
    b.keys.down = {MOUSE_LEFT};
    Guns d = b.step();
    CHECK(!d.gun[0].trigger && d.gun[0].reload);
    b.keys.down.clear();
    b.step();
    CHECK(b.shooters.set("edge_reload", 0));
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload);
    b.keys.down.clear();
    b.point(0.5f, 1.0f);   // (its very edge: a shot there too)
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload);
}

// A sight left still is hidden after the time the players chose, until its gun moves, fires or reloads
void test_sight_hide() {
    Bench b;
    b.point(0.5f, 0.5f);
    b.step();
    CHECK(b.shooters.sights().size() == 1);
    b.step(5);
    CHECK(b.shooters.sights().size() == 1);   // (never, at first)
    CHECK(b.shooters.set("sight_hide", 1));   // after 3 seconds
    CHECK(b.shooters.sights().empty());
    b.point(0.6f, 0.5f);
    b.step();
    CHECK(b.shooters.sights().size() == 1);
    b.point(0.605f, 0.5f);   // (a hand's tremor is not a move)
    b.step(2);
    CHECK(b.shooters.sights().size() == 1);
    b.step(2);
    CHECK(b.shooters.sights().empty());
    b.keys.down = {MOUSE_LEFT};   // a shot where it is
    b.step();
    CHECK(b.shooters.sights().size() == 1);
    b.keys.down.clear();
    CHECK(b.shooters.set("sight_hide", 3));   // after 10 seconds
    b.step(5);
    CHECK(b.shooters.sights().size() == 1);
    b.step(6);
    CHECK(b.shooters.sights().empty());
}

}   // namespace

// A second mouse fires during a game: player 2's gun, player 1's the one
// that fired before it; each then moves its own player's sight, by as much
// as it moves, and its own buttons are its gun's
void test_second_mouse() {
    Bench b;
    b.seen.playing[0] = true;
    b.point(0.2f, 0.2f);
    b.add_mouse("a", 0.3f, 0.4f);
    b.add_mouse("b", 0.7f, 0.6f);
    Guns d = b.step();
    CHECK(!b.shooters.two_mice() && d.gun[0].aims && near(d.gun[0].x, 0.2f) && !d.gun[1].aims);
    // Player 1's mouse fires: still one gun, the system's buttons and pointer
    b.press("a", true);
    b.keys.down = {MOUSE_LEFT};
    d = b.step();
    CHECK(!b.shooters.two_mice() && d.gun[0].trigger && b.shooters.player_of("a") == -1);
    b.press("a", false);
    b.keys.down.clear();
    b.step();
    // The other one fires: player 2's, who joins (player 1 plays)
    b.press("b", true);
    b.keys.down = {MOUSE_LEFT};   // (the system's button: both mice's)
    d = b.step();
    CHECK(b.shooters.two_mice() && b.shooters.player_of("a") == 0 && b.shooters.player_of("b") == 1);
    CHECK(d.gun[1].join && d.gun[1].trigger && !d.gun[0].trigger);
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.2f) && near(d.gun[0].y, 0.2f));   // (player 1's from where the pointer was)
    CHECK(d.gun[1].aims && near(d.gun[1].x, 0.7f) && near(d.gun[1].y, 0.6f));
    CHECK(b.shooters.confines());
    b.press("b", false);
    b.keys.down.clear();
    b.seen.playing[1] = true;
    // Each moves its own sight, by as much as it moved
    b.move("a", 0.4f, 0.45f);
    b.move("b", 0.8f, 0.5f);
    b.point(0.9f, 0.9f);   // (the system's pointer: no longer anyone's)
    d = b.step();
    CHECK(near(d.gun[0].x, 0.3f) && near(d.gun[0].y, 0.25f) && near(d.gun[1].x, 0.8f) && near(d.gun[1].y, 0.5f));
    CHECK(!d.gun[1].join);
    // Kept on the picture: pushed against its side, a shot there reloads
    b.move("b", 1.6f, 0.5f);
    b.press("b", true);
    d = b.step();
    CHECK(near(d.gun[1].x, 1.0f) && !d.gun[1].trigger && d.gun[1].reload);
    b.press("b", false);
    b.move("b", 1.5f, 0.5f);   // (back at once, as a mouse moves)
    d = b.step();
    CHECK(near(d.gun[1].x, 0.9f) && !d.gun[1].reload);
    // The right button reloads; so does the middle one
    b.mouse_of("a").right = true;
    d = b.step();
    CHECK(d.gun[0].reload && !d.gun[1].reload);
    b.mouse_of("a").right = false;
    b.mouse_of("a").middle = true;
    CHECK(b.step().gun[0].reload);
    b.mouse_of("a").middle = false;
    // Both sights are drawn
    CHECK(b.shooters.sights().size() == 2);
    // Second mouse off: every mouse is player 1's again (the system's pointer)
    b.shooters.controls.second_mouse = 0;
    d = b.step();
    CHECK(!b.shooters.two_mice() && !b.shooters.confines() && near(d.gun[0].x, 0.9f));
}

// When a second mouse may not become player 2's: no game, a pad of player
// 2's in the game, a click while a menu was over the game
void test_second_mouse_joins() {
    Bench b;
    b.add_mouse("a", 0.3f, 0.4f);
    b.add_mouse("b", 0.7f, 0.6f);
    b.step();
    b.press("a", true);
    b.step();
    b.press("b", true);
    b.step();
    CHECK(!b.shooters.two_mice());   // (nobody plays)
    b.press("a", false), b.press("b", false);
    b.seen.playing[0] = b.seen.playing[1] = true;
    b.pads.pads[0].connected = b.pads.pads[1].connected = true;   // (the second pad is player 2's)
    b.step();
    b.press("a", true);
    b.step();
    b.press("b", true);
    b.step();
    CHECK(!b.shooters.two_mice());
    b.press("a", false), b.press("b", false);
    b.pads.pads[1].connected = false;
    b.step();
    // A click while the game was not given its controls is not taken later
    // ("b" fired last, above: "a" would be player 2's)
    b.press("a", true);
    b.shooters.seen(b.mice);
    b.step();
    CHECK(!b.shooters.two_mice());
    b.press("a", false);
    b.step();
    b.press("a", true);
    b.step();
    CHECK(b.shooters.two_mice() && b.shooters.player_of("a") == 1 && b.shooters.player_of("b") == 0);
}

// Guns picked on "Gun test": their players' at once, without a shot; with
// only player 2's picked, the first other one heard is player 1's
void test_picked_guns() {
    Bench b;
    b.add_mouse("a", 0.3f, 0.4f);
    b.add_mouse("b", 0.7f, 0.6f, true);
    b.shooters.controls.gun[1] = nico::gun::mouse_key("b");
    Guns d = b.step();
    CHECK(b.shooters.two_mice() && b.shooters.player_of("b") == 1 && b.shooters.player_of("a") == -1);
    CHECK(d.gun[1].aims && near(d.gun[1].x, 0.7f));   // (a light gun: where it points)
    b.move("a", 0.35f, 0.4f);
    d = b.step();
    CHECK(b.shooters.player_of("a") == 0 && d.gun[0].aims);
    // Both picked, the other way round: from scratch
    b.shooters.controls.gun[0] = nico::gun::mouse_key("b");
    b.shooters.controls.gun[1] = nico::gun::mouse_key("a");
    b.step();
    CHECK(b.shooters.player_of("b") == 0 && b.shooters.player_of("a") == 1);
    // A light gun off the screen: as far as it points, and a shot there reloads
    b.move("b", -0.2f, 0.5f);
    b.press("b", true);
    d = b.step();
    CHECK(near(d.gun[0].x, -0.2f) && !d.gun[0].trigger && d.gun[0].reload);
    // ... unless the players turned that off
    b.shooters.controls.edge_reload = 0;
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload);
    // None picked: back to the second mouse to fire in a game
    b.shooters.controls.gun[0] = b.shooters.controls.gun[1] = 0;
    b.step();
    CHECK(!b.shooters.two_mice());
}

// A pad of player 2's and their mouse share the gun: whichever moved last
// aims, the pad once the mouse has been still for a moment
void test_second_mouse_and_pad() {
    Bench b;
    b.seen.playing[0] = b.seen.playing[1] = true;
    b.add_mouse("a", 0.3f, 0.4f);
    b.add_mouse("b", 0.6f, 0.5f);
    b.shooters.controls.gun[0] = nico::gun::mouse_key("a");
    b.shooters.controls.gun[1] = nico::gun::mouse_key("b");
    b.pads.pads[0].connected = b.pads.pads[1].connected = true;
    Guns d = b.step();
    CHECK(near(d.gun[1].x, 0.6f));
    Pad& pad = b.pads.pads[1];
    pad.stick[0][0] = 1;
    d = b.step();   // (the mouse moved just now: it keeps the gun)
    CHECK(near(d.gun[1].x, 0.6f));
    for (int i = 0; i < 40; i++) d = b.step();
    CHECK(d.gun[1].x > 0.65f);
    pad.stick[0][0] = 0;
    b.move("b", 0.5f, 0.5f);
    d = b.step();
    CHECK(d.gun[1].x < 0.65f);
}

// Player 1 with the mouse (or the keys, or the pad), in a game for a few
// seconds: the pad and the mouse are both theirs until somebody joins
void plays_with_mouse(Bench& b, int steps = 120) {
    for (int i = 0; i < steps; i++) b.point(i % 2 ? 0.2f : 0.3f, 0.4f), b.step();
}
void plays_with_pad(Bench& b, int steps = 120) {
    for (int i = 0; i < steps; i++) b.pads.pads[0].stick[0][0] = i % 2 ? 1.0f : -1.0f, b.step();
    b.pads.pads[0].stick[0][0] = 0;
}
Guns press_start(Bench& b) {
    b.pads.pads[0].pressed[Pad::Start] = true;
    const Guns d = b.step();
    b.pads.pads[0].pressed[Pad::Start] = false;
    return d;
}

// Two who play with one pad and the mouse
void test_one_pad_for_two() {
    const float mouse_x = 0.2f;   // (where plays_with_mouse leaves the pointer)
    {   // Player 1 has the mouse: the pad's START joins as player 2, and the pad is theirs
        Bench b;
        Pad& pad = b.pads.pads[0];
        pad.connected = true;
        b.seen.playing[0] = true;
        plays_with_mouse(b);
        Guns d = press_start(b);
        CHECK(d.gun[1].join && !d.gun[0].join && !d.pad[0].pauses && d.pad[0].player == 1);
        d = b.step();
        CHECK(!d.gun[1].join && d.gun[1].aims && d.gun[1].x == 0.5f && d.gun[1].y == 0.5f);
        CHECK(d.gun[0].aims && d.gun[0].x == mouse_x && d.gun[0].y == 0.4f);
        b.seen.playing[1] = true;
        pad.stick[0][0] = 1, pad.trigger[1] = 1;
        d = b.step();
        CHECK(near(d.gun[1].x, 0.5f + STEP) && d.gun[1].trigger && !d.gun[0].trigger && d.gun[0].x == mouse_x && d.pad[0].fired);
        pad.stick[0][0] = 0, pad.trigger[1] = 0;
        b.point(0.8f, 0.7f);
        b.keys.down = {MOUSE_LEFT};
        d = b.step();
        CHECK(d.gun[0].x == 0.8f && d.gun[0].trigger && near(d.gun[1].x, 0.5f + STEP) && !d.gun[1].trigger);
        b.keys.down.clear();
        // ... and START pauses, now that its player is in
        d = press_start(b);
        CHECK(d.pad[0].pauses && !d.gun[0].join && !d.gun[1].join);
        // Player 2 is out: still their pad, and START joins again
        b.seen.playing[1] = false;
        plays_with_mouse(b);
        d = press_start(b);
        CHECK(d.gun[1].join && !d.pad[0].pauses);
        // The game over, and a new one from the menu: player 1's again, whichever moves
        b.seen.playing[0] = b.seen.playing[1] = false;
        b.step();
        b.shooters.new_game();
        b.seen.playing[0] = true;
        pad.stick[0][0] = 1;
        d = b.step();
        CHECK(d.pad[0].player == 0 && near(d.gun[0].x, mouse_x + STEP, 1e-4f) && !d.gun[1].aims);
    }
    {   // Somebody else's pad, tried a moment before START: player 1 is still the one with the mouse
        Bench b;
        b.pads.pads[0].connected = true;
        b.seen.playing[0] = true;
        plays_with_mouse(b, 600);
        plays_with_pad(b, 120);
        CHECK(press_start(b).gun[1].join);
    }
    {   // One who plays alone with the pad: START pauses, whatever the mouse did before or does by accident
        Bench b;
        b.pads.pads[0].connected = true;
        b.seen.playing[0] = true;
        plays_with_mouse(b, 60);
        plays_with_pad(b, 600);
        plays_with_mouse(b, 5);
        Guns d = press_start(b);
        CHECK(d.pad[0].pauses && !d.gun[1].join && d.pad[0].player == 0);
        // (nor is it known who plays with what just after PLAY: as before)
        b.shooters.new_game();
        d = press_start(b);
        CHECK(d.pad[0].pauses && !d.gun[1].join);
        // (and out of a game it joins as player 1)
        b.seen.playing[0] = false;
        d = press_start(b);
        CHECK(d.gun[0].join && !d.gun[1].join);
    }
    {   // Player 2 joins by another way (the key 2): the pad is theirs, the mouse being player 1's
        Bench b;
        Pad& pad = b.pads.pads[0];
        pad.connected = true;
        b.seen.playing[0] = true;
        plays_with_mouse(b);
        b.seen.playing[1] = true;
        Guns d = b.step();
        CHECK(d.pad[0].player == 1 && d.gun[1].aims && d.gun[1].x == 0.5f);
        pad.stick[0][0] = 1;
        d = b.step();
        CHECK(near(d.gun[1].x, 0.5f + STEP) && d.gun[0].x == mouse_x);
        pad.stick[0][0] = 0;
        // Between two stages nobody plays for a moment: whose each is stays
        b.seen.playing[0] = b.seen.playing[1] = false;
        for (int i = 0; i < 60; i++) b.step();
        CHECK(b.step().pad[0].player == 1);
        // ... for longer, while the game says that it goes, too; and once it does not, they are player 1's
        b.seen.going = true;
        for (int i = 0; i < 40; i++) b.step(1.0);
        CHECK(b.step().pad[0].player == 1);
        b.seen.going = false;
        for (int i = 0; i < 31; i++) b.step(1.0);
        CHECK(b.step().pad[0].player == 0);
    }
    {   // Player 1 has the pad: player 2 joins with the key 2, and the mouse is theirs
        Bench b;
        Pad& pad = b.pads.pads[0];
        pad.connected = true;
        b.point(0.3f, 0.3f);
        b.step();
        b.seen.playing[0] = true;
        plays_with_pad(b);
        const float pad_x = b.step().gun[0].x;
        b.seen.playing[1] = true;
        b.step();
        b.point(0.8f, 0.6f);
        b.keys.down = {MOUSE_LEFT};
        Guns d = b.step();
        CHECK(d.gun[1].aims && d.gun[1].x == 0.8f && d.gun[1].y == 0.6f && d.gun[1].trigger && !d.gun[0].trigger);
        CHECK(d.pad[0].player == 0 && d.gun[0].aims && d.gun[0].x == pad_x);
        b.keys.down.clear();
        pad.stick[0][0] = 1;
        d = b.step();
        CHECK(near(d.gun[0].x, pad_x + STEP) && d.gun[1].x == 0.8f);
        pad.stick[0][0] = 0;
        // (a second pad is player 2's, with that mouse)
        b.pads.pads[1].connected = true;
        for (int i = 0; i < 40; i++) d = b.step();
        CHECK(d.gun[1].x == 0.8f);
        b.pads.pads[1].stick[0][0] = 1;
        d = b.step();
        CHECK(d.pad[1].player == 1 && near(d.gun[1].x, 0.8f + STEP));
        b.pads.pads[1].stick[0][0] = 0;
        b.point(0.1f, 0.1f);
        CHECK(b.step().gun[1].x == 0.1f);
    }
    {   // Two light guns and a pad left on the table: the second gun is player 2's all the same...
        Bench b;
        b.pads.pads[0].connected = true;
        b.add_mouse("a", 0.3f, 0.4f, true);
        b.add_mouse("b", 0.6f, 0.5f, true);
        b.seen.playing[0] = true;
        b.point(0.3f, 0.4f);
        b.step();
        b.press("a", true), b.keys.down = {MOUSE_LEFT};
        for (int i = 0; i < 20; i++) b.step();
        b.press("a", false), b.keys.down.clear();
        b.step();
        b.seen.playing[1] = true;   // (the key 2, from that gun's START)
        CHECK(b.step().pad[0].player == 1);
        b.press("b", true);
        Guns d = b.step();
        CHECK(b.shooters.two_mice() && d.pad[0].player == 0 && near(d.gun[1].x, 0.6f) && d.gun[1].trigger);
    }
    {   // ... but not once player 2 plays with the pad: a second mouse is then player 1's too
        Bench b;
        b.pads.pads[0].connected = true;
        b.add_mouse("a", 0.3f, 0.4f);
        b.add_mouse("b", 0.6f, 0.5f);
        b.seen.playing[0] = true;
        plays_with_mouse(b);
        b.press("a", true);
        b.step();
        b.press("a", false);
        CHECK(press_start(b).gun[1].join);
        b.seen.playing[1] = true;
        b.step();
        b.press("b", true);
        b.step();
        CHECK(!b.shooters.two_mice() && b.step().pad[0].player == 1);
    }
    {   // Said by hand: player 1's always, or player 2's always
        Bench b;
        Pad &one = b.pads.pads[0], &two = b.pads.pads[1];
        one.connected = two.connected = true;
        CHECK(b.shooters.set("pad_player", 1) && !b.shooters.set("pad_player", 3));
        b.seen.playing[0] = true;
        plays_with_mouse(b);
        Guns d = press_start(b);
        CHECK(d.pad[0].pauses && !d.gun[1].join && d.pad[0].player == 0 && d.pad[1].player == 1);
        CHECK(b.shooters.set("pad_player", 2));
        plays_with_mouse(b);
        d = b.step();
        CHECK(d.pad[0].player == 1 && d.pad[1].player == 0 && d.gun[0].x == mouse_x);
        two.stick[0][0] = 1;
        d = b.step();
        CHECK(near(d.gun[0].x, mouse_x + STEP));
        two.stick[0][0] = 0;
        CHECK(press_start(b).gun[1].join);
        CHECK(b.shooters.set("pad_player", 0) && b.step().pad[0].player == 0);
    }
}

// Each player's keys, as Virtua Cop 2's controls.ini has them: a key, a
// joystick's button, one mouse's right, middle, 4 or 5 button
void test_player_keys() {
    using C = nico::gun::Controls;
    Bench b;
    b.mouse = true;
    b.point(0.5f, 0.5f);
    b.step();
    CHECK(b.shooters.set("p1_left", 'A') && b.shooters.set("p1_right", 'D') && b.shooters.set("p1_up", 'W') && b.shooters.set("p1_down_also", 'S'));
    CHECK(b.shooters.controls.key[0][C::AimDown][1] == 'S' && b.shooters.controls.key[0][C::AimDown][0] == 0);
    // The keys move player 1's sight as fast as a stick all the way over, and have the gun until the mouse moves
    b.keys.down = {'D'};
    Guns d = b.step();
    CHECK(d.gun[0].aims && near(d.gun[0].x, 0.5f + STEP) && near(d.gun[0].y, 0.5f));
    b.keys.down = {'D', 'S'};
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + 2 * STEP) && near(d.gun[0].y, 0.5f + STEP * ASPECT));
    b.keys.down.clear();
    d = b.step();
    CHECK(near(d.gun[0].x, 0.5f + 2 * STEP));   // (the mouse has not moved: the sight stays)
    b.point(0.2f, 0.3f);
    d = b.step();
    CHECK(d.gun[0].aims && d.gun[0].x == 0.2f && d.gun[0].y == 0.3f);
    // Shoot and reload, besides the mouse's buttons; player 2's alike
    CHECK(b.shooters.set("p1_shoot", 'J') && b.shooters.set("p2_reload", 'K') && b.shooters.set("p2_right", 0x27));
    b.keys.down = {'J', 'K'};
    d = b.step();
    CHECK(d.gun[0].trigger && !d.gun[0].reload && !d.gun[1].trigger && d.gun[1].reload);
    b.keys.down = {0x27};
    d = b.step();
    CHECK(d.gun[1].aims && near(d.gun[1].x, 0.5f + STEP));
    CHECK(b.shooters.sights().size() == 2);   // (player 2's keys in their hands: their sight shows)
    // ... not held through a pause: let go first
    b.keys.down = {'J'};
    b.held();
    CHECK(!b.step().gun[0].trigger);
    b.keys.down.clear();
    b.step();
    b.keys.down = {'J'};
    CHECK(b.step().gun[0].trigger);
    b.keys.down.clear();

    // A joystick's button (a GUN4IR in gamepad mode): by part of its name, its numbers, or the second of two alike
    nico::Joystick gun;
    gun.name = "GUN4IR Pro Micro", gun.vendor = 0x2341, gun.product = 0x8042;
    gun.down.assign(16, false);
    b.pads.sticks = {gun, gun};
    CHECK(b.shooters.set("p1_start_also", nico::joy_input("gun4ir", 9)) && b.shooters.set("p2_start", nico::joy_input("2341:8042 #2", 9)));
    d = b.step();
    CHECK(!d.start[0] && !d.start[1]);
    b.pads.sticks[1].down[9] = true;
    d = b.step();
    CHECK(d.start[0] && d.start[1]);   // (the first names both of them; "#2" the second alone)
    b.pads.sticks[1].down[9] = false;
    b.pads.sticks[0].down[9] = true;
    d = b.step();
    CHECK(d.start[0] && !d.start[1]);
    b.pads.sticks[0].down[9] = false;

    // One mouse's button 4 (a light gun's START, read by itself), another's not
    b.add_mouse("GUN4IR Pro Micro P1", 0.3f, 0.3f, true);
    b.add_mouse("GUN4IR Pro Micro P2", 0.6f, 0.6f, true);
    CHECK(b.shooters.set("p2_coin", nico::mouse_input("Pro Micro P2", nico::KEY_MOUSE_4)));
    b.mouse_of("GUN4IR Pro Micro P1").x1 = true;
    CHECK(!b.step().coin[1]);
    b.mouse_of("GUN4IR Pro Micro P2").x1 = true;
    CHECK(b.step().coin[1]);
    // ... and a mouse's button any mouse's: a key of the mouse
    CHECK(b.shooters.set("p1_coin", nico::KEY_MOUSE_5));
    b.keys.down = {nico::KEY_MOUSE_5};
    CHECK(b.step().coin[0]);
}

// A gun's right button as a player's key (Virtua Cop 2's issue 77): that gun
// reloads with it no more, the other gun does; a middle button set on one gun
// stops that gun's reload alone; any mouse's right button: every gun's
void test_gun_right_button() {
    using nico::input_from_name;
    Bench b;
    b.add_mouse("g1", 0.3f, 0.3f, true).name = "GUN4IR Pro Micro";
    b.add_mouse("g2", 0.6f, 0.6f, true).name = "GUN4IR Pro Micro";
    b.shooters.controls.gun[0] = nico::gun::mouse_key("g1");
    b.shooters.controls.gun[1] = nico::gun::mouse_key("g2");
    b.seen.playing[0] = b.seen.playing[1] = true;
    b.step();
    CHECK(b.shooters.two_mice() && b.shooters.player_of("g1") == 0 && b.shooters.player_of("g2") == 1);
    // Both guns reload with their right and middle buttons
    b.mouse_of("g1").right = true;
    Guns d = b.step();
    CHECK(d.gun[0].reload && !d.gun[1].reload && b.shooters.reloads(b.mouse_of("g1"), b.mice));
    b.mouse_of("g1").right = false;
    // Player 1's coin is gun 1's right button: it no longer reloads gun 1
    CHECK(b.shooters.set("p1_coin", input_from_name("MOUSE RIGHT @ GUN4IR Pro Micro #1")));
    b.mouse_of("g1").right = true;
    d = b.step();
    CHECK(d.coin[0] && !d.gun[0].reload && !b.shooters.reloads(b.mouse_of("g1"), b.mice));
    b.mouse_of("g1").right = false;
    // ... gun 2's still does, and is no coin
    b.mouse_of("g2").right = true;
    d = b.step();
    CHECK(!d.coin[0] && d.gun[1].reload && b.shooters.reloads(b.mouse_of("g2"), b.mice));
    b.mouse_of("g2").right = false;
    // ... nor gun 1's middle one
    b.mouse_of("g1").middle = true;
    d = b.step();
    CHECK(!d.coin[0] && d.gun[0].reload);
    b.mouse_of("g1").middle = false;
    // A middle button set on gun 1: gun 2's middle one still reloads
    CHECK(b.shooters.set("p1_start", input_from_name("MOUSE MIDDLE @ GUN4IR Pro Micro #1")));
    b.mouse_of("g2").middle = true;
    d = b.step();
    CHECK(d.gun[1].reload && !d.start[0]);
    b.mouse_of("g2").middle = false;
    b.mouse_of("g1").middle = true;
    d = b.step();
    CHECK(!d.gun[0].reload && d.start[0]);
    b.mouse_of("g1").middle = false;
    CHECK(b.shooters.set("p1_start", 0));
    // "GUN4IR #2": the second of the devices whose names have it, gun 2 alone
    CHECK(b.shooters.set("p1_coin", input_from_name("MOUSE RIGHT @ GUN4IR #2")));
    b.mouse_of("g2").right = true;
    d = b.step();
    CHECK(d.coin[0] && !d.gun[1].reload);
    b.mouse_of("g2").right = false;
    b.mouse_of("g1").right = true;
    d = b.step();
    CHECK(!d.coin[0] && d.gun[0].reload);
    b.mouse_of("g1").right = false;
    // Any mouse's right button: no gun reloads with it, and it is the coin (a key of the mouse)
    CHECK(b.shooters.set("p1_coin", input_from_name("MOUSE RIGHT")));
    CHECK(b.shooters.controls.key[0][nico::gun::Controls::Coin][0] == nico::KEY_MOUSE_RIGHT);
    b.mouse_of("g1").right = true;
    b.keys.down = {MOUSE_RIGHT};
    d = b.step();
    CHECK(d.coin[0] && !d.gun[0].reload);
    b.mouse_of("g1").right = false;
    b.mouse_of("g2").right = true;
    d = b.step();
    CHECK(d.coin[0] && !d.gun[1].reload);
}

// One pointer (SECOND MOUSE off): the system's right button reloads if a
// mouse that holds it may reload with it
void test_one_pointer_right_button() {
    using nico::input_from_name;
    Bench b;
    b.point(0.5f, 0.5f);
    b.add_mouse("m", 0.3f, 0.3f).name = "Office Mouse";
    b.add_mouse("g", 0.6f, 0.6f, true).name = "GUN4IR Pro Micro";
    b.shooters.controls.second_mouse = 0;
    b.step();
    CHECK(b.shooters.set("p1_coin", input_from_name("MOUSE RIGHT @ GUN4IR")));
    // The gun's right button: player 1's coin, no reload
    b.mouse_of("g").right = true;
    b.keys.down = {MOUSE_RIGHT};
    Guns d = b.step();
    CHECK(d.coin[0] && !d.gun[0].reload);
    b.mouse_of("g").right = false;
    // The mouse's: a reload, no coin
    b.mouse_of("m").right = true;
    d = b.step();
    CHECK(!d.coin[0] && d.gun[0].reload);
    b.mouse_of("m").right = false;
    // Held by none of them (a program's click): no reload while a key has it at all
    d = b.step();
    CHECK(!d.coin[0] && !d.gun[0].reload);
    CHECK(b.shooters.set("p1_coin", 0));
    d = b.step();
    CHECK(d.gun[0].reload);
    // Held by a mouse alone, not by the system (a click on the editor's panels): nothing
    b.keys.down.clear();
    b.mouse_of("m").right = true;
    d = b.step();
    CHECK(!d.gun[0].reload);
}

// MENU (issue 309 of The Lost World): each player's two inputs for the
// game's menu, kept and named as the other rows; the module only says it was
// pressed, at every picture, also while the game is held; it is no other
// control (a gun's right button that is MENU reloads no more)
void test_menu() {
    using C = nico::gun::Controls;
    using nico::input_from_name;
    Bench b;
    auto menu = [&]() { return b.shooters.menu(&b.keys.held, &b.pads, b.given()); };
    // Rows of the players' pages, after START, kept in controls.ini as the others
    const std::vector<nico::Setting> all = b.shooters.settings();
    int start = -1, row = -1, also = -1;
    for (int i = 0; i < int(all.size()); i++) {
        if (all[size_t(i)].id == "p1_start_also") start = i;
        if (all[size_t(i)].id == "p1_menu") row = i;
        if (all[size_t(i)].id == "p2_menu_also") also = i;
    }
    CHECK(row == start + 1 && also > row);
    CHECK(row >= 0 && all[size_t(row)].group == "Player 1 keys" && all[size_t(row)].kind == nico::Setting::Kind::Key && nico::in_controls(all[size_t(row)]));
    CHECK(row >= 0 && all[size_t(row)].value == 0 && all[size_t(row)].initial == 0);   // (none at first: nothing changes for anyone)
    CHECK(b.shooters.set("p1_menu", 'P') && b.shooters.set("p2_menu_also", nico::joy_input("GUN4IR", 10)));
    CHECK(b.shooters.controls.key[0][C::Menu][0] == 'P' && b.shooters.controls.key[1][C::Menu][1] == nico::joy_input("GUN4IR", 10));

    // A press once, not while it is held; each player's
    CHECK(menu() == 0);
    b.keys.down = {'P'};
    CHECK(menu() == 1);
    CHECK(menu() == 0);
    Guns d = b.step();   // ... and nothing else of player 1's
    CHECK(!d.gun[0].trigger && !d.gun[0].reload && !d.coin[0] && !d.start[0] && !d.gun[0].aims);
    b.keys.down.clear();
    CHECK(menu() == 0);
    nico::Joystick gun;
    gun.name = "GUN4IR Pro Micro", gun.vendor = 0x2341, gun.product = 0x8042;
    gun.down.assign(16, false);
    b.pads.sticks = {gun};
    b.pads.sticks[0].down[10] = true;
    CHECK(menu() == 2);
    b.pads.sticks[0].down[10] = false;
    CHECK(menu() == 0);

    // While the game is held (a menu over it): read all the same, which is what closes that menu
    b.held();
    b.keys.down = {'P'};
    CHECK(menu() == 1);
    b.held();
    b.keys.down.clear();
    CHECK(menu() == 0);
    // Behind another window nothing is read: an input held when it comes back counts once let go
    b.keys.down = {'P'};
    CHECK(b.shooters.menu(nullptr, nullptr, nullptr) == 0);
    CHECK(menu() == 0);
    b.keys.down.clear();
    CHECK(menu() == 0);
    b.keys.down = {'P'};
    CHECK(menu() == 1);
    b.keys.down.clear();
    menu();
    // A row listening for its input (nothing read meanwhile): the input given to MENU then, still held, is no press
    CHECK(b.shooters.set("p1_menu_also", 0) && b.shooters.set("p2_menu", 0));
    Shooters fresh;
    fresh.menu(nullptr, nullptr, nullptr);
    CHECK(fresh.set("p1_menu", 'M'));
    b.keys.down = {'M'};
    CHECK(fresh.menu(&b.keys.held, &b.pads, nullptr) == 0);
    b.keys.down.clear();
    CHECK(fresh.menu(&b.keys.held, &b.pads, nullptr) == 0);
    b.keys.down = {'M'};
    CHECK(fresh.menu(&b.keys.held, &b.pads, nullptr) == 1);
    b.keys.down.clear();

    // A gun's right button as MENU: that gun reloads with it no more, the other gun does
    b.add_mouse("g1", 0.3f, 0.3f, true).name = "Sinden P1";
    b.add_mouse("g2", 0.6f, 0.6f, true).name = "Sinden P2";
    b.shooters.controls.gun[0] = nico::gun::mouse_key("g1");
    b.shooters.controls.gun[1] = nico::gun::mouse_key("g2");
    b.seen.playing[0] = b.seen.playing[1] = true;
    b.step();
    CHECK(b.shooters.set("p1_menu", input_from_name("MOUSE RIGHT @ Sinden P1")));
    b.mouse_of("g1").right = true;
    d = b.step();
    CHECK(!d.gun[0].reload && !b.shooters.reloads(b.mouse_of("g1"), b.mice) && menu() == 1);
    b.mouse_of("g1").right = false;
    menu();
    b.mouse_of("g2").right = true;
    d = b.step();
    CHECK(d.gun[1].reload && menu() == 0);
    b.mouse_of("g2").right = false;
    // ... one gun's button 5: that gun's alone
    CHECK(b.shooters.set("p2_menu", input_from_name("MOUSE 5 @ Sinden P2")));
    b.mouse_of("g1").x2 = true;
    CHECK(menu() == 0);
    b.mouse_of("g1").x2 = false;
    b.mouse_of("g2").x2 = true;
    CHECK(menu() == 2);
    b.mouse_of("g2").x2 = false;
    menu();

    // In the lines about the controls, and in controls.ini after START; a file
    // from before MENU (no such lines) is read as it was
    bool listed = false;
    for (const std::string& line : b.shooters.lines()) listed = listed || line.find(": Menu") != std::string::npos;
    CHECK(listed);
    nico::SettingValues values;
    for (const nico::Setting& s : b.shooters.settings())
        if (nico::in_controls(s)) values[s.id] = s.value;
    const std::string text = nico::write_controls(values, b.shooters.settings());
    CHECK(text.find("p1_start = \np1_menu = MOUSE RIGHT @ Sinden P1\n") != std::string::npos);
    CHECK(text.find("p2_menu = MOUSE 5 @ Sinden P2, BUTTON 10 @ GUN4IR\n") != std::string::npos);
    Shooters old;
    for (const auto& [id, value] : nico::read_controls("[keyboard]\np1_coin = C\np1_start = S\np2_shoot = J\n")) CHECK(old.set(id, value));
    CHECK(old.controls.key[0][C::Coin][0] == 'C' && old.controls.key[0][C::Start][0] == 'S' && old.controls.key[1][C::Shoot][0] == 'J');
    CHECK(old.controls.key[0][C::Menu][0] == 0 && old.controls.key[1][C::Menu][0] == 0);
    // ... and the file written now, read back the same
    Shooters again;
    for (const auto& [id, value] : nico::read_controls(text)) again.set(id, value);
    CHECK(again.controls.key[0][C::Menu][0] == b.shooters.controls.key[0][C::Menu][0] && again.controls.key[1][C::Menu][0] == b.shooters.controls.key[1][C::Menu][0] &&
          again.controls.key[1][C::Menu][1] == nico::joy_input("GUN4IR", 10));
}

int main() {
    test_keyboard();
    test_mouse();
    test_pad_sight();
    test_mouse_and_pad();
    test_two_players();
    test_pad_buttons();
    test_aim_assist();
    test_settings();
    test_sights();
    test_gyro();
    test_edge_reload();
    test_sight_hide();
    test_second_mouse();
    test_second_mouse_joins();
    test_picked_guns();
    test_second_mouse_and_pad();
    test_one_pad_for_two();
    test_player_keys();
    test_gun_right_button();
    test_one_pointer_right_button();
    test_menu();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("light_guns_test: all as expected\n");
    return 0;
}
