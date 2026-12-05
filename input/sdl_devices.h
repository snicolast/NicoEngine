// The devices a game is played with (frame/controls.h), read with SDL3: its
// gamepad subsystem, with no window, sound or drawing of SDL's own. Xbox,
// DualSense and DualShock 4, Switch Pro, Joy-Con and the rest SDL knows.
//
// One for the whole program, polled by the thread that owns the window. The
// joysticks that are not gamepads are not read here: whoever asks is told of
// them (nico::Joysticks), which for now is a game's own code for its wheel.
// A pad's gyroscope is turned on when it is plugged in (gyro.h makes its
// readings into Pad::turn).
#pragma once
#include <cstdint>
#include <vector>

#include "controls.h"
#include "gyro.h"

struct SDL_Gamepad;
struct SDL_Joystick;

namespace nico {

class SdlDevices final : public Devices {
public:
    ~SdlDevices() override { shutdown(); }
    // false: no devices this run (the reason is printed). Everything else
    // here then does nothing
    bool init();
    void shutdown();
    // Reads the devices: the pads that came and went, and what is held on
    // each. `focused`: the window is in front (otherwise nothing is held)
    void poll(bool focused);

    const Pad& pad(int i) const override { return i >= 0 && i < PADS ? pad_[i] : none_; }
    void rumble(int pad, float low, float high, int ms) override;
    void rumble_triggers(int pad, float left, float right, int ms) override;
    bool joysticks(Joysticks* client) override;
    const std::vector<Joystick>& joystick_buttons() const override { return sticks_; }

private:
    struct Slot {
        SDL_Gamepad* pad = nullptr;
        uint32_t id = 0;
        bool trigger_motors = false;   // SDL can drive motors in its triggers
        GyroTurn gyro;
    };
    void open(uint32_t id);
    void close(int slot);
    int slot_of(uint32_t id) const;

    // Every joystick, pads too, opened for its buttons alone (a key's row
    // may take one: settings.h), in the order they were plugged in
    struct Stick {
        uint32_t id = 0;
        SDL_Joystick* joy = nullptr;
    };
    void open_stick(uint32_t id);
    void close_stick(uint32_t id);
    std::vector<Stick> stick_;
    std::vector<Joystick> sticks_;

    bool ok_ = false;
    Slot slot_[PADS];
    Pad pad_[PADS];
    const Pad none_;
    Joysticks* client_ = nullptr;
    bool tell_all_ = false;   // the client has not been told of the joysticks already there
};

}   // namespace nico
