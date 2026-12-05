// What a game is played with, as the engine gives it to a game that runs
// inside it (source.h, nico::Live): the gamepads, read once for every game,
// and the way to the devices that are not gamepads.
//
// Nothing of a game is here, and nothing of the library that reads the
// devices: input/ has the one that does (SDL3), a test has one of its own.
// What a pad's sticks and buttons do in a game is that game's adapter's to
// say (model3/games/<game>/).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nico {

// A gamepad as it is now. The buttons are positions, so the same on every
// pad: South is A on an Xbox pad, the cross on a PlayStation one, B on a
// Nintendo one
struct Pad {
    enum Button {
        South, East, West, North, Back, Start, LeftShoulder, RightShoulder, LeftStick, RightStick,
        Up, Down, Left, Right, BUTTONS
    };
    bool connected = false;
    std::string name;
    // The sticks, left and right: across (to the right is +) and down (+),
    // -1..1, as the pad gives them: a dead zone is the game's to take
    float stick[2][2] = {};
    float trigger[2] = {};          // left, right: 0..1
    bool down[BUTTONS] = {};        // held
    bool pressed[BUTTONS] = {};     // went down since the devices were last read
    // A pad with a gyroscope (DualSense, DualShock 4, Switch Pro, Joy-Con):
    // `turn` is how far it was turned since the devices were last read, in
    // radians: [0] to the left (-: to the right), around the room's up, so
    // the same with the pad held flat or upright; [1] its front tilted up
    // (-: down). The gyroscope's drift is learnt while the pad lies still and
    // taken out, and a hand's tremor is softened
    bool gyro = false;
    float turn[2] = {};
    // A Nintendo pad: its A is East and its B South (a menu accepts with
    // East and goes back with South; the buttons are still positions)
    bool nintendo = false;
    // A PlayStation pad (a DualShock, a DualSense): cross, circle, square and
    // triangle on its buttons, L1 and R2 on its shoulders (the menus name
    // and draw them so, settings.h's PadStyle)
    bool playstation = false;

    // Anything of a pad that can be pressed, for a control a player gives to
    // whichever he likes (settings.h): the buttons by their numbers, then
    // the two triggers
    enum Input { LeftTrigger = BUTTONS, RightTrigger, INPUTS };
    // How far one is pressed, 0..1 (a button: all or nothing; none of them: 0)
    float amount(int input) const {
        if (input >= 0 && input < BUTTONS) return down[input] ? 1.0f : 0.0f;
        if (input != LeftTrigger && input != RightTrigger) return 0.0f;
        const float t = trigger[input - LeftTrigger];
        return t < 0 ? 0.0f : t > 1 ? 1.0f : t;
    }

    // Nothing held: the window is behind another
    void let_go() {
        for (auto& s : stick) s[0] = s[1] = 0;
        trigger[0] = trigger[1] = 0;
        turn[0] = turn[1] = 0;
        for (bool& b : down) b = false;
        for (bool& b : pressed) b = false;
    }
};

// A game's own code for the devices that are not gamepads: a steering wheel,
// its pedals, a shifter. It is told of every joystick that comes and goes,
// by the id the library that reads the devices gives it (SDL3's), and reads
// the ones it takes with that library itself
class Joysticks {
public:
    virtual ~Joysticks() = default;
    virtual void added(uint32_t id) = 0;
    virtual void removed(uint32_t id) = 0;
    // One it has taken: it is not also read as a gamepad
    virtual bool owns(uint32_t id) const = 0;
};

// A joystick's buttons, a gamepad's too, by their numbers: for a key's row
// of a menu that a player gives a button (settings.h, "BUTTON 9 @ GUN4IR"),
// which may be a light gun's that says it is a joystick
struct Joystick {
    std::string name;   // as the system names it
    uint16_t vendor = 0, product = 0;
    std::vector<bool> down;    // held, by number
    std::vector<int> pressed;  // the ones that went down since the devices were last read
};

class Devices {
public:
    static constexpr int PADS = 4;
    virtual ~Devices() = default;
    // The pads, each in the place it took when it was plugged in
    virtual const Pad& pad(int i) const = 0;
    // A pad's two motors, 0..1 each, for `ms` milliseconds
    virtual void rumble(int pad, float low, float high, int ms) = 0;
    // The motors in its triggers, on a pad that has them
    virtual void rumble_triggers(int pad, float left, float right, int ms) = 0;
    // Who is told of the joysticks from now on (nullptr: nobody), the ones
    // already plugged in first, the next time the devices are read. false:
    // these devices know of no joysticks
    virtual bool joysticks(Joysticks* client) = 0;
    // Every joystick plugged in (the pads too), its buttons as they are now,
    // in the order they were plugged in (none: these devices know of none)
    virtual const std::vector<Joystick>& joystick_buttons() const {
        static const std::vector<Joystick> none;
        return none;
    }
};

// A mouse read by itself, one of several, or a light gun that reports as a
// mouse: each moves on its own, so a second one can be player 2's gun (the
// light gun module, modules/light_guns.h). Read by whoever has the window
// (Windows' raw input: input/raw_mice.h). Where it points is across and
// down the game's own screen, as the pointer's (source.h, Live::pointer)
struct Mouse {
    std::string id;          // the device as the system names it: the same each time it is plugged in
    std::string name;        // its product's name, or its maker's and product's numbers
    bool absolute = false;   // it says where on the screen it points (a light gun, a tablet); false: it moves (a mouse)
    bool placed = false;     // where it points is known (a mouse that has not moved yet: not)
    float at[2] = {0, 0};
    bool left = false, right = false, middle = false;   // held
    bool x1 = false, x2 = false;   // its buttons 4 and 5, held (a light gun's START or SELECT)
    unsigned presses = 0;    // its left button's presses since it was first seen
    double heard = -1;       // when it last reported anything, in seconds (only compared with itself); -1: not yet
};

// A gun's sight, for whoever draws it over the game's picture (the engine
// draws it: a game played with the light gun module, modules/light_guns.h,
// gets it from there). Where it points is across and down the game's own
// screen, 0..1 each (beyond: in the sides of a wider picture)
struct Sight {
    // Picture: the player's own picture (crosshair.png, crosshair_p2.png),
    // drawn by whoever draws the sights; RingCross where there is none
    enum Look : uint8_t { Off, RingCross, Cross, Dot, Ring, Picture, LOOKS };
    float x = 0.5f, y = 0.5f;
    int player = 0;          // 0: player 1's (yellow), 1: player 2's (cyan)
    Look look = RingCross;
    int size = 5;            // 1..10
};

}   // namespace nico
