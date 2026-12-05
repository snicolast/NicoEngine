// The devices as SDL gives them (input/sdl_devices.h), with no pad plugged
// in: SDL itself makes one up (its virtual joysticks), which is set by hand
// here and read back through nico::Devices. And the way a game's own code
// for its wheel is told of the joysticks (nico::Joysticks).
#include <cstdio>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "sdl_devices.h"

using nico::Pad;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

bool close_to(float a, float b) { return a > b - 0.01f && a < b + 0.01f; }

// What the made-up pad was asked of its motors
int g_rumbles = 0, g_low = 0, g_high = 0;
bool SDLCALL on_rumble(void*, Uint16 low, Uint16 high) {
    g_rumbles++;
    g_low = low, g_high = high;
    return true;
}

SDL_JoystickID attach(SDL_JoystickType type, const char* name) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = Uint16(type);
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = name;
    desc.Rumble = on_rumble;
    return SDL_AttachVirtualJoystick(&desc);
}

// A game's own code for its wheel: what it was told
class Client final : public nico::Joysticks {
public:
    std::vector<uint32_t> came, went, mine;
    void added(uint32_t id) override { came.push_back(id); }
    void removed(uint32_t id) override { went.push_back(id); }
    bool owns(uint32_t id) const override {
        for (uint32_t m : mine)
            if (m == id) return true;
        return false;
    }
    size_t count(const std::vector<uint32_t>& list, uint32_t id) const {
        size_t n = 0;
        for (uint32_t x : list) n += x == id;
        return n;
    }
};

}   // namespace

int main() {
    nico::SdlDevices devices;
    // Before it starts: nothing, and nothing breaks
    devices.poll(true);
    devices.rumble(0, 1, 1, 10);
    CHECK(!devices.pad(0).connected && !devices.pad(-1).connected && !devices.pad(99).connected);
    Client early;
    CHECK(!devices.joysticks(&early));

    if (!devices.init()) {
        printf("FAILED: SDL could not start (%s)\n", SDL_GetError());
        return 1;
    }
    CHECK(devices.init());   // (again: as it is)
    devices.poll(true);
    for (int i = 0; i < nico::Devices::PADS; i++) CHECK(!devices.pad(i).connected);

    // A pad is plugged in
    const SDL_JoystickID id = attach(SDL_JOYSTICK_TYPE_GAMEPAD, "Made-up pad");
    CHECK(id != 0);
    SDL_Joystick* joy = SDL_OpenJoystick(id);
    CHECK(joy != nullptr);
    if (!id || !joy) return 1;
    devices.poll(true);
    devices.poll(true);
    const Pad& pad = devices.pad(0);
    CHECK(pad.connected && pad.name == "Made-up pad" && !devices.pad(1).connected);
    CHECK(pad.stick[0][0] == 0 && pad.trigger[0] == 0 && pad.trigger[1] == 0 && !pad.down[Pad::South]);

    auto set_axis = [&](SDL_GamepadAxis a, int v) { SDL_SetJoystickVirtualAxis(joy, a, Sint16(v)); };
    auto set_button = [&](SDL_GamepadButton b, bool down) { SDL_SetJoystickVirtualButton(joy, b, down); };
    // Its sticks and triggers
    set_axis(SDL_GAMEPAD_AXIS_LEFTX, 16384), set_axis(SDL_GAMEPAD_AXIS_LEFTY, -32768);
    set_axis(SDL_GAMEPAD_AXIS_RIGHTX, -8192), set_axis(SDL_GAMEPAD_AXIS_RIGHTY, 32767);
    // (a made-up pad's triggers go the whole way of an axis: its middle is half pressed)
    set_axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767), set_axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0);
    devices.poll(true);
    CHECK(close_to(pad.stick[0][0], 0.5f) && pad.stick[0][1] == -1 && close_to(pad.stick[1][0], -0.25f) && pad.stick[1][1] == 1);
    CHECK(pad.trigger[0] == 1 && close_to(pad.trigger[1], 0.5f));
    // Each button, in its place: pressed once, then held, then let go
    const SDL_GamepadButton sdl[Pad::BUTTONS] = {
        SDL_GAMEPAD_BUTTON_SOUTH,         SDL_GAMEPAD_BUTTON_EAST,           SDL_GAMEPAD_BUTTON_WEST,       SDL_GAMEPAD_BUTTON_NORTH,
        SDL_GAMEPAD_BUTTON_BACK,          SDL_GAMEPAD_BUTTON_START,          SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_STICK,    SDL_GAMEPAD_BUTTON_RIGHT_STICK,
        SDL_GAMEPAD_BUTTON_DPAD_UP,       SDL_GAMEPAD_BUTTON_DPAD_DOWN,      SDL_GAMEPAD_BUTTON_DPAD_LEFT,  SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
    for (int b = 0; b < Pad::BUTTONS; b++) {
        set_button(sdl[b], true);
        devices.poll(true);
        for (int o = 0; o < Pad::BUTTONS; o++) CHECK(pad.down[o] == (o == b) && pad.pressed[o] == (o == b));
        devices.poll(true);
        CHECK(pad.down[b] && !pad.pressed[b]);
        set_button(sdl[b], false);
        devices.poll(true);
        CHECK(!pad.down[b] && !pad.pressed[b]);
    }

    // The window behind another: nothing is held, the pad is still there
    set_button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    devices.poll(false);
    CHECK(pad.connected && !pad.down[Pad::South] && !pad.pressed[Pad::South] && pad.stick[0][0] == 0 && pad.trigger[0] == 0);
    devices.poll(true);
    CHECK(pad.down[Pad::South] && close_to(pad.stick[0][0], 0.5f));
    set_button(SDL_GAMEPAD_BUTTON_SOUTH, false);

    // Its motors: 0..1 each, nothing for a pad that is not there
    devices.rumble(0, 0.5f, 2.0f, 60);
    CHECK(g_rumbles == 1 && g_low >= 32700 && g_low <= 32800 && g_high == 65535);
    devices.rumble(1, 1, 1, 60);
    devices.rumble(-1, 1, 1, 60);
    devices.rumble_triggers(1, 1, 1, 60);
    devices.rumble_triggers(0, 1, 1, 60);   // (it has no motors in its triggers: nothing happens)
    CHECK(g_rumbles == 1);

    // A game's code for its wheel asks to be told: first of what is plugged in already, the next time the devices are read
    Client client;
    CHECK(devices.joysticks(&client) && client.came.empty());
    devices.poll(true);
    CHECK(client.count(client.came, id) == 1 && client.went.empty());
    devices.poll(true);
    CHECK(client.count(client.came, id) == 1 && pad.connected);
    // A wheel is plugged in: the client is told, and it is no pad
    const SDL_JoystickID wheel = attach(SDL_JOYSTICK_TYPE_WHEEL, "Made-up wheel");
    CHECK(wheel != 0);
    devices.poll(true);
    devices.poll(true);
    CHECK(client.count(client.came, wheel) == 1 && !devices.pad(1).connected && pad.connected);
    // ... and unplugged
    CHECK(SDL_DetachVirtualJoystick(wheel));
    devices.poll(true);
    devices.poll(true);
    CHECK(client.count(client.went, wheel) == 1 && pad.connected);
    // The client takes the pad for its own (a device its settings name): it is a pad no more
    client.mine.push_back(id);
    devices.poll(true);
    CHECK(!pad.connected && !pad.down[Pad::South]);
    // Another pad plugged in takes the free place; one the client owns is not opened
    const SDL_JoystickID second = attach(SDL_JOYSTICK_TYPE_GAMEPAD, "Second pad");
    const SDL_JoystickID third = attach(SDL_JOYSTICK_TYPE_GAMEPAD, "The client's");
    client.mine.push_back(third);
    devices.poll(true);
    devices.poll(true);
    CHECK(devices.pad(0).connected && devices.pad(0).name == "Second pad" && !devices.pad(1).connected);
    CHECK(client.count(client.came, second) == 1 && client.count(client.came, third) == 1);
    // Nobody is told any more
    CHECK(devices.joysticks(nullptr));
    CHECK(SDL_DetachVirtualJoystick(third));
    devices.poll(true);
    devices.poll(true);
    CHECK(client.count(client.went, third) == 0);
    // The pad unplugged
    CHECK(SDL_DetachVirtualJoystick(second));
    devices.poll(true);
    devices.poll(true);
    CHECK(!devices.pad(0).connected);

    // A light gun that says it is a joystick (a GUN4IR in gamepad mode): its
    // buttons by their numbers, with its name and numbers, for a key's row
    // ("BUTTON 9 @ GUN4IR"); the pads' too
    {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = Uint16(SDL_JOYSTICK_TYPE_UNKNOWN);
        desc.nbuttons = 12;
        desc.name = "GUN4IR Pro Micro";
        desc.vendor_id = 0x2341, desc.product_id = 0x8042;
        const SDL_JoystickID gun = SDL_AttachVirtualJoystick(&desc);
        SDL_Joystick* gjoy = gun ? SDL_OpenJoystick(gun) : nullptr;
        CHECK(gun != 0 && gjoy != nullptr);
        devices.poll(true);
        devices.poll(true);
        auto find = [&](const char* name) -> const nico::Joystick* {
            for (const nico::Joystick& j : devices.joystick_buttons())
                if (j.name == name) return &j;
            return nullptr;
        };
        const nico::Joystick* j = find("GUN4IR Pro Micro");
        CHECK(j && j->vendor == 0x2341 && j->product == 0x8042 && j->down.size() == 12 && j->pressed.empty());
        CHECK(find("Made-up pad") != nullptr);   // (a pad's buttons too, the one the wheel's code took as well)
        if (gjoy && j) {
            SDL_SetJoystickVirtualButton(gjoy, 9, true);
            devices.poll(true);
            j = find("GUN4IR Pro Micro");
            CHECK(j && j->down[9] && j->pressed == std::vector<int>({9}));
            devices.poll(true);
            j = find("GUN4IR Pro Micro");
            CHECK(j && j->down[9] && j->pressed.empty());
            devices.poll(false);   // (the window behind another: nothing is held)
            j = find("GUN4IR Pro Micro");
            CHECK(j && !j->down[9]);
            SDL_SetJoystickVirtualButton(gjoy, 9, false);
            SDL_CloseJoystick(gjoy);
        }
        CHECK(SDL_DetachVirtualJoystick(gun));
        devices.poll(true);
        devices.poll(true);
        CHECK(find("GUN4IR Pro Micro") == nullptr);
    }

    // A pad with a gyroscope and an accelerometer: they are turned on as it is
    // plugged in, and its turns are read (and it is no Nintendo pad: its A is South)
    {
        SDL_VirtualJoystickSensorDesc sensors[2] = {{SDL_SENSOR_GYRO, 200.0f}, {SDL_SENSOR_ACCEL, 200.0f}};
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = Uint16(SDL_JOYSTICK_TYPE_GAMEPAD);
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.nsensors = 2;
        desc.sensors = sensors;
        desc.name = "Pad with a gyroscope";
        const SDL_JoystickID gid = SDL_AttachVirtualJoystick(&desc);
        SDL_Joystick* gjoy = gid ? SDL_OpenJoystick(gid) : nullptr;
        CHECK(gid != 0 && gjoy != nullptr);
        devices.poll(true);
        devices.poll(true);
        const Pad& g = devices.pad(0);
        CHECK(g.connected && g.name == "Pad with a gyroscope" && g.gyro && !g.nintendo && !g.playstation && g.turn[0] == 0 && g.turn[1] == 0);
        // Half a second lying still (its drift learnt), then turned to the left at 1 rad/s for a tenth of a second
        Uint64 t = 1'000'000'000;
        const float rest[3] = {0, 9.81f, 0}, still[3] = {0, 0, 0}, turning[3] = {0, 1.0f, 0};
        auto send = [&](int n, const float* w) {
            for (int i = 0; i < n; i++) {
                SDL_SendJoystickVirtualSensorData(gjoy, SDL_SENSOR_ACCEL, t, rest, 3);
                SDL_SendJoystickVirtualSensorData(gjoy, SDL_SENSOR_GYRO, t, w, 3);
                t += 5'000'000;
            }
        };
        send(120, still);
        devices.poll(true);
        CHECK(g.turn[0] == 0 && g.turn[1] == 0);
        send(20, turning);
        devices.poll(true);
        CHECK(g.turn[0] > 0.09f && g.turn[0] < 0.11f && g.turn[1] == 0);
        devices.poll(true);   // (read: nothing more until it turns again)
        CHECK(g.turn[0] == 0);
        // The window behind another: its turns are not kept for later
        send(20, turning);
        devices.poll(false);
        devices.poll(true);
        CHECK(g.turn[0] == 0);
        SDL_CloseJoystick(gjoy);
        CHECK(SDL_DetachVirtualJoystick(gid));
        devices.poll(true);
        devices.poll(true);
        CHECK(!devices.pad(0).connected);
    }

    // A PlayStation pad (Sony's DualSense, by its ids): a cross on its bottom
    // button, which the menus show as such
    {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = Uint16(SDL_JOYSTICK_TYPE_GAMEPAD);
        desc.vendor_id = 0x054C, desc.product_id = 0x0CE6;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "A DualSense";
        const SDL_JoystickID sid = SDL_AttachVirtualJoystick(&desc);
        CHECK(sid != 0);
        devices.poll(true);
        devices.poll(true);
        const Pad& ps = devices.pad(0);
        CHECK(ps.connected && ps.playstation && !ps.nintendo);
        CHECK(SDL_DetachVirtualJoystick(sid));
        devices.poll(true);
        devices.poll(true);
        CHECK(!devices.pad(0).connected);
    }

    SDL_CloseJoystick(joy);
    SDL_DetachVirtualJoystick(id);
    devices.shutdown();
    devices.shutdown();
    devices.poll(true);
    CHECK(!devices.pad(0).connected);
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("input: a pad's sticks, triggers, buttons, motors and gyroscope, and the joysticks a game is told of, all as expected\n");
    return 0;
}
