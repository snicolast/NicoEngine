#include "live_drive.h"

#include <algorithm>
#include <cmath>

namespace game {

namespace {

// Windows' virtual-key codes (nico::Live::controls gives the keys by them)
constexpr int KEY_SPACE = 0x20, KEY_LEFT = 0x25, KEY_UP = 0x26, KEY_RIGHT = 0x27, KEY_DOWN = 0x28, KEY_F2 = 0x71, KEY_F3 = 0x72;

constexpr float STICK_DEAD = 0.15f;

int adc(float v) { return std::clamp(int(std::lround(v)), 0, 255); }

}   // namespace

float stick_steer(float across) {
    const float m = std::fabs(across);
    float t = m < STICK_DEAD ? 0.0f : std::min((m - STICK_DEAD) / (0.95f - STICK_DEAD), 1.0f);
    t *= 0.35f + 0.65f * t;
    return across < 0 ? -t : t;
}

float pedal(float trigger, bool button) {
    const float v = std::clamp(trigger, 0.0f, 1.0f);
    return button ? 1.0f : v < 0.04f ? 0.0f : v;
}

// SELECT CAR picks the car from where the wheel is (the game, 0x00003F30):
// six bands of the steering ADC (up to 0x44 the first car, 0x46-0x59,
// 0x5B-0x6F, 0x91-0xA4, 0xA6-0xB9, from 0xBB the sixth), the centre keeping
// the car there is; the hidden pair (0x00004028) up to 0x6F the Delta, past
// 0x90 the Celica. The arrows, turning the wheel over 0.3 s and back, go
// through the middle bands in a frame or two and only ever stop on the outer
// cars. So there each press steps one car: the wheel is put in the next
// car's band for a moment, then straight back to the centre; held, it
// repeats (as the game's own window does: its app_input.cpp)
int Driver::select_car(int car, int dir, double now) {
    static constexpr int BAND[6] = {0x20, 0x50, 0x65, 0x9A, 0xAF, 0xE0};
    if (dir != 0 && (dir != last_dir_ || now >= repeat_at_)) {
        if (now < held_until_) car = held_car_;   // pressed again before the game took the last one
        held_car_ = car >= 6 ? car : std::clamp(car + dir, 0, 5);
        held_ = car >= 6 ? (dir < 0 ? 0x40 : 0xC0) : BAND[held_car_];
        held_until_ = now + 0.1;   // the game reads the ADC at 57.5 Hz: a few frames
        repeat_at_ = now + (dir != last_dir_ ? 0.45 : 0.25);
    }
    last_dir_ = dir;
    return now < held_until_ ? held_ : 0x80;
}

const Drive& Driver::step(const std::function<bool(int)>* keys, const nico::Devices* devices, const WheelNow& wheel, int car, double now) {
    Drive& d = d_;
    const float dt = last_ < 0 ? 0.0f : std::clamp(float(now - last_), 0.0f, 0.05f);
    last_ = now;
    d.press_coin = d.press_start = false;
    d.pad = -1;
    if (!keys) {   // nothing is held; the shifter stays where it is
        d.coin[0] = d.coin[1] = d.start[0] = d.start[1] = d.test = d.service = false;
        d.steer = 128, d.accel = d.brake = 0;
        d.view = d.handbrake = false;
        steer_ = 0;
        up_was_ = down_was_ = false;
        last_dir_ = 0;
        return d;
    }

    // The keyboard: the wheel turns over a third of a second and comes back by itself, faster
    auto down = [&](int vk) { return (*keys)(vk); };
    d.coin[0] = down('5'), d.start[0] = down('1');
    d.coin[1] = down('6'), d.start[1] = down('2');
    d.test = down(KEY_F2), d.service = down(KEY_F3);
    const int dir = int(down(KEY_RIGHT)) - int(down(KEY_LEFT));
    if (car >= 0) {
        d.steer = select_car(car, dir, now);
        steer_ = 0;
    } else {
        const float target = float(dir);
        const float rate = dir == 0 || (target > 0) != (steer_ > 0) ? 6.0f : 3.5f;
        steer_ += std::clamp(target - steer_, -rate * dt, rate * dt);
        d.steer = adc(128.0f + 127.0f * steer_);
        last_dir_ = dir;
    }
    d.accel = down(KEY_UP) ? 0xFF : 0;
    d.brake = down(KEY_DOWN) ? 0xFF : 0;
    const bool up = down('A'), dn = down('Z');
    if (up && !up_was_) d.gear = std::min(d.gear + 1, 4);
    if (dn && !down_was_) d.gear = std::max(d.gear - 1, 1);
    up_was_ = up, down_was_ = dn;
    d.view = down('V');
    d.handbrake = down(KEY_SPACE);

    // The wheel and the pads add theirs: the stronger steering of them, the pedal pressed the most
    auto keyboard_steer = [&] { return (float(d.steer) - 128.0f) / 127.0f; };
    if (wheel.connected) {
        if (std::fabs(wheel.steer) >= std::fabs(keyboard_steer())) d.steer = adc(128.0f + 127.0f * wheel.steer);
        d.accel = std::max(d.accel, adc(255.0f * wheel.gas));
        d.brake = std::max(d.brake, adc(255.0f * wheel.brake));
        if (wheel.gear >= 0) d.gear = std::min(wheel.gear, 4);   // an H shifter: where the stick is
        if (wheel.shift_up) d.gear = std::min(std::max(d.gear, 1) + 1, 4);
        if (wheel.shift_down) d.gear = std::max(d.gear - 1, 1);
        d.view = d.view || wheel.view;
        d.handbrake = d.handbrake || wheel.handbrake;
        d.press_coin = d.press_coin || wheel.coin;
        d.press_start = d.press_start || wheel.start;
    }
    for (int i = 0; devices && i < nico::Devices::PADS; i++) {
        const nico::Pad& pad = devices->pad(i);
        if (!pad.connected) continue;
        if (d.pad < 0) {   // the first one drives
            d.pad = i;
            const float steer = stick_steer(pad.stick[0][0]);
            if (std::fabs(steer) > std::fabs(keyboard_steer())) d.steer = adc(128.0f + 127.0f * steer);
            d.accel = std::max(d.accel, adc(255.0f * pedal(pad.trigger[1], pad.down[nico::Pad::South])));
            d.brake = std::max(d.brake, adc(255.0f * pedal(pad.trigger[0], pad.down[nico::Pad::East])));
            if (pad.pressed[nico::Pad::RightShoulder]) d.gear = std::min(d.gear + 1, 4);
            if (pad.pressed[nico::Pad::LeftShoulder]) d.gear = std::max(d.gear - 1, 1);
            d.view = d.view || pad.down[nico::Pad::North];
            d.handbrake = d.handbrake || pad.down[nico::Pad::West];
        }
        d.press_coin = d.press_coin || pad.pressed[nico::Pad::Back];
        d.press_start = d.press_start || pad.pressed[nico::Pad::Start];
    }
    return d;
}

}   // namespace game
