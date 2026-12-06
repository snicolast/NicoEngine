#include "sdl_devices.h"

#include <algorithm>
#include <cstdio>

#include <SDL3/SDL.h>

namespace nico {

namespace {

// Pad::Button's, in its order
constexpr SDL_GamepadButton BUTTON[Pad::BUTTONS] = {
    SDL_GAMEPAD_BUTTON_SOUTH,         SDL_GAMEPAD_BUTTON_EAST,           SDL_GAMEPAD_BUTTON_WEST,       SDL_GAMEPAD_BUTTON_NORTH,
    SDL_GAMEPAD_BUTTON_BACK,          SDL_GAMEPAD_BUTTON_START,          SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_STICK,    SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    SDL_GAMEPAD_BUTTON_DPAD_UP,       SDL_GAMEPAD_BUTTON_DPAD_DOWN,      SDL_GAMEPAD_BUTTON_DPAD_LEFT,  SDL_GAMEPAD_BUTTON_DPAD_RIGHT};

float axis(SDL_Gamepad* p, SDL_GamepadAxis a) { return std::clamp(float(SDL_GetGamepadAxis(p, a)) / 32767.0f, -1.0f, 1.0f); }

Uint16 motor(float v) { return Uint16(std::clamp(v, 0.0f, 1.0f) * 65535.0f); }

}   // namespace

bool SdlDevices::init() {
    if (ok_) return true;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    // The focus is the window's business (poll's `focused`): SDL has no
    // window of its own to judge it by
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // XInput has no way to the motors in an Xbox One or Series pad's
    // triggers; SDL's raw input driver reaches them (as the games do)
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        printf("[pads] SDL could not start the gamepads: %s\n", SDL_GetError());
        return false;
    }
    ok_ = true;   // (the pads already plugged in arrive as SDL_EVENT_GAMEPAD_ADDED)
    return true;
}

void SdlDevices::shutdown() {
    if (!ok_) return;
    for (int i = 0; i < PADS; i++) close(i);
    while (!stick_.empty()) close_stick(stick_.back().id);
    client_ = nullptr;
    SDL_Quit();
    ok_ = false;
}

int SdlDevices::slot_of(uint32_t id) const {
    for (int i = 0; i < PADS; i++)
        if (slot_[i].pad && slot_[i].id == id) return i;
    return -1;
}

void SdlDevices::open(uint32_t id) {
    if (slot_of(id) >= 0) return;
    // A wheel that SDL also maps as a gamepad is not a pad
    if (SDL_GetJoystickTypeForID(id) == SDL_JOYSTICK_TYPE_WHEEL || (client_ && client_->owns(id))) return;
    int i = 0;
    while (i < PADS && slot_[i].pad) i++;
    if (i == PADS) return;
    SDL_Gamepad* p = SDL_OpenGamepad(id);
    if (!p) return;
    slot_[i] = Slot{};
    slot_[i].pad = p;
    slot_[i].id = id;
    slot_[i].trigger_motors = SDL_GetBooleanProperty(SDL_GetGamepadProperties(p), SDL_PROP_GAMEPAD_CAP_TRIGGER_RUMBLE_BOOLEAN, false);
    pad_[i] = Pad{};
    pad_[i].connected = true;
    const char* name = SDL_GetGamepadName(p);
    pad_[i].name = name ? name : "Gamepad";
    // (a Nintendo pad prints B on its bottom button, a PlayStation one a cross)
    pad_[i].nintendo = SDL_GetGamepadButtonLabel(p, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_B;
    pad_[i].playstation = SDL_GetGamepadButtonLabel(p, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_CROSS;
    // Its gyroscope, and the accelerometer that tells it which way is up
    pad_[i].gyro = SDL_GamepadHasSensor(p, SDL_SENSOR_GYRO) && SDL_SetGamepadSensorEnabled(p, SDL_SENSOR_GYRO, true);
    if (pad_[i].gyro && SDL_GamepadHasSensor(p, SDL_SENSOR_ACCEL)) SDL_SetGamepadSensorEnabled(p, SDL_SENSOR_ACCEL, true);
    printf("[pads] %d: %s%s%s%s%s\n", i + 1, pad_[i].name.c_str(), pad_[i].gyro ? " (gyroscope)" : "", pad_[i].nintendo ? " (Nintendo buttons)" : "",
           pad_[i].playstation ? " (PlayStation buttons)" : "", slot_[i].trigger_motors ? " (trigger rumble)" : "");
}

void SdlDevices::close(int i) {
    if (!slot_[i].pad) return;
    SDL_CloseGamepad(slot_[i].pad);
    slot_[i] = Slot{};
    pad_[i] = Pad{};
    printf("[pads] %d disconnected\n", i + 1);
}

void SdlDevices::open_stick(uint32_t id) {
    for (const Stick& s : stick_)
        if (s.id == id) return;
    SDL_Joystick* j = SDL_OpenJoystick(id);   // (one already open, as a pad or by a wheel's code: the same, counted)
    if (!j) return;
    stick_.push_back({id, j});
    Joystick out;
    const char* name = SDL_GetJoystickName(j);
    out.name = name ? name : "";
    out.vendor = SDL_GetJoystickVendor(j), out.product = SDL_GetJoystickProduct(j);
    out.down.assign(size_t(std::max(SDL_GetNumJoystickButtons(j), 0)), false);
    sticks_.push_back(std::move(out));
}

void SdlDevices::close_stick(uint32_t id) {
    for (size_t i = 0; i < stick_.size(); i++)
        if (stick_[i].id == id) {
            SDL_CloseJoystick(stick_[i].joy);
            stick_.erase(stick_.begin() + long(i));
            sticks_.erase(sticks_.begin() + long(i));
            return;
        }
}

bool SdlDevices::joysticks(Joysticks* client) {
    if (!ok_) return false;
    client_ = client;
    tell_all_ = client != nullptr;
    return true;
}

void SdlDevices::poll(bool focused) {
    if (!ok_) return;
    // (told first of what is there: the events of those came before it asked)
    if (tell_all_) {
        tell_all_ = false;
        int count = 0;
        if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
            for (int k = 0; k < count; k++) client_->added(ids[k]);
            SDL_free(ids);
        }
    }
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_GAMEPAD_ADDED: open(e.gdevice.which); break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (int i = slot_of(e.gdevice.which); i >= 0) close(i);
            break;
        case SDL_EVENT_JOYSTICK_ADDED:
            open_stick(e.jdevice.which);
            if (client_) client_->added(e.jdevice.which);
            break;
        case SDL_EVENT_JOYSTICK_REMOVED:
            if (client_) client_->removed(e.jdevice.which);
            close_stick(e.jdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
            if (int i = slot_of(e.gsensor.which); i >= 0) {
                if (e.gsensor.sensor == SDL_SENSOR_GYRO) slot_[i].gyro.gyro(e.gsensor.data, e.gsensor.sensor_timestamp);
                else if (e.gsensor.sensor == SDL_SENSOR_ACCEL) slot_[i].gyro.accel(e.gsensor.data);
            }
            break;
        default: break;
        }
    }
    // Every joystick's buttons (a pad's too, by their numbers)
    for (size_t k = 0; k < stick_.size(); k++) {
        Joystick& j = sticks_[k];
        j.pressed.clear();
        for (size_t b = 0; b < j.down.size(); b++) {
            const bool down = focused && SDL_GetJoystickButton(stick_[k].joy, int(b));
            if (down && !j.down[b]) j.pressed.push_back(int(b));
            j.down[b] = down;
        }
    }
    for (int i = 0; i < PADS; i++) {
        Slot& s = slot_[i];
        if (!s.pad) continue;
        // (one taken as a pad before the client asked for it)
        if (client_ && client_->owns(s.id)) {
            close(i);
            continue;
        }
        Pad& now = pad_[i];
        // (the turn since the last read: gone, with the window behind another)
        s.gyro.take(now.turn[0], now.turn[1]);
        if (!focused) {
            now.let_go();
            continue;
        }
        now.stick[0][0] = axis(s.pad, SDL_GAMEPAD_AXIS_LEFTX), now.stick[0][1] = axis(s.pad, SDL_GAMEPAD_AXIS_LEFTY);
        now.stick[1][0] = axis(s.pad, SDL_GAMEPAD_AXIS_RIGHTX), now.stick[1][1] = axis(s.pad, SDL_GAMEPAD_AXIS_RIGHTY);
        now.trigger[0] = std::max(0.0f, axis(s.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        now.trigger[1] = std::max(0.0f, axis(s.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
        for (int b = 0; b < Pad::BUTTONS; b++) {
            const bool down = SDL_GetGamepadButton(s.pad, BUTTON[b]);
            now.pressed[b] = down && !now.down[b];
            now.down[b] = down;
        }
    }
}

void SdlDevices::rumble(int i, float low, float high, int ms) {
    if (i < 0 || i >= PADS || !slot_[i].pad) return;
    SDL_RumbleGamepad(slot_[i].pad, motor(low), motor(high), Uint32(std::max(ms, 0)));
}

void SdlDevices::rumble_triggers(int i, float left, float right, int ms) {
    if (i < 0 || i >= PADS || !slot_[i].pad) return;
    Slot& s = slot_[i];
    // (raw input knows a pad's trigger motors only once it has matched the
    // pad with Windows.Gaming.Input, after its first input: asked again then)
    if (!s.trigger_motors) {
        s.trigger_motors = SDL_GetBooleanProperty(SDL_GetGamepadProperties(s.pad), SDL_PROP_GAMEPAD_CAP_TRIGGER_RUMBLE_BOOLEAN, false);
        if (!s.trigger_motors) return;
        printf("[pads] %d: trigger rumble\n", i + 1);
    }
    SDL_RumbleGamepadTriggers(s.pad, motor(left), motor(right), Uint32(std::max(ms, 0)));
}

}   // namespace nico
