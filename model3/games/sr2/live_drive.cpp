#include "live_drive.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace game {

namespace {

// Windows' virtual-key codes (nico::Live::controls gives the keys by them)
constexpr int KEY_F2 = 0x71, KEY_F3 = 0x72;

constexpr float STEER_DEAD = 0.04f;   // the steering's (the game's gamepad.cpp: Supermodel's is 3%)

int adc(float v) { return std::clamp(int(std::lround(v)), 0, 255); }

// The controls by name: in a setting's id ("key_brake", "pad_brake") and in a menu
constexpr const char* ACTION_ID[Controls::ACTIONS] = {"left", "right", "accelerate", "brake", "shift_up", "shift_down", "view", "hand_brake", "coin", "start"};
constexpr const char* ACTION_NAME[Controls::ACTIONS] = {"Steer left", "Steer right", "Accelerate", "Brake",  "Shift up",
                                                        "Shift down", "View change", "Hand brake", "Coin",   "START"};
// The keys that are always the same
constexpr struct {
    const char* id;
    const char* name;
    int key;
} FIXED_KEYS[] = {{"key_coin_2", "Coin, second slot", '6'}, {"key_start_2", "START, second player", '2'}, {"key_test", "TEST", KEY_F2}, {"key_service", "SERVICE", KEY_F3}};
constexpr const char* STEERING[] = {"Left stick", "Right stick", "D-pad"};

// Every setting of the controls with where its value is kept (nullptr: one that is always the same)
template <class C, class F>
void each_setting(C& c, const Controls& first, F&& f) {
    using nico::Setting;
    auto setting = [](std::string id, const char* group, const char* label, Setting::Kind kind, int value, int initial) {
        Setting s;
        s.id = std::move(id), s.group = group, s.label = label, s.kind = kind, s.value = value, s.initial = initial;
        return s;
    };
    for (int a = 0; a < Controls::ACTIONS; a++)
        f(setting(std::string("key_") + ACTION_ID[a], "Keyboard", ACTION_NAME[a], Setting::Kind::Key, c.key[a], first.key[a]), &c.key[a]);
    for (const auto& k : FIXED_KEYS) {
        Setting s = setting(k.id, "Keyboard", k.name, Setting::Kind::Key, k.key, k.key);
        s.fixed = true;
        f(std::move(s), static_cast<decltype(&c.key[0])>(nullptr));
    }
    Setting steering = setting("pad_steering", "Pad", "Steering", Setting::Kind::Choice, c.steering, first.steering);
    steering.choices.assign(std::begin(STEERING), std::end(STEERING));
    f(std::move(steering), &c.steering);
    for (int a = Controls::Accelerate; a < Controls::ACTIONS; a++) {
        f(setting(std::string("pad_") + ACTION_ID[a], "Pad", ACTION_NAME[a], Setting::Kind::PadInput, c.pad[a], first.pad[a]), &c.pad[a]);
        if (a > Controls::Brake) continue;
        const int i = a - Controls::Accelerate;
        f(setting(std::string("pad_") + ACTION_ID[a] + "_2", "Pad", a == Controls::Accelerate ? "Accelerate, also" : "Brake, also", Setting::Kind::PadInput,
                  c.pad_also[i], first.pad_also[i]),
          &c.pad_also[i]);
    }
}

}   // namespace

std::vector<nico::Setting> Driver::settings() const {
    std::vector<nico::Setting> out;
    each_setting(controls, Controls{}, [&](nico::Setting s, const int*) { out.push_back(std::move(s)); });
    return out;
}

bool Driver::set(const std::string& id, int value) {
    bool done = false;
    each_setting(controls, Controls{}, [&](const nico::Setting& s, int* where) {
        if (s.id != id || !where || !s.takes(value)) return;
        *where = value;
        done = true;
    });
    return done;
}

std::vector<std::string> Driver::lines() const {
    const Controls& c = controls;
    auto key = [&](int a) { return c.key[a] ? nico::key_name(c.key[a]) : std::string("none"); };
    auto pad = [&](int input) { return input >= 0 ? nico::pad_input_name(input) : std::string("none"); };
    auto pedal_on = [&](int a) {
        const int also = c.pad_also[a - Controls::Accelerate];
        return c.pad[a] < 0 ? pad(also) : pad(c.pad[a]) + (also >= 0 ? " or " + pad(also) : "");
    };
    static constexpr const char* STEERS[] = {"left stick", "right stick", "D-pad"};
    return {key(Controls::Coin) + ": coin   " + key(Controls::Start) + ": START   F2: TEST   F3: SERVICE",
            key(Controls::Left) + " " + key(Controls::Right) + ": steer   " + key(Controls::Accelerate) + ": accelerate   " + key(Controls::Brake) + ": brake",
            key(Controls::ShiftUp) + " " + key(Controls::ShiftDown) + ": shift up, down   " + key(Controls::View) + ": view   " + key(Controls::HandBrake) +
                ": hand brake",
            std::string("Pad: ") + STEERS[std::clamp(c.steering, 0, 2)] + ", " + pedal_on(Controls::Accelerate) + " accelerate, " + pedal_on(Controls::Brake) + " brake,",
            "  " + pad(c.pad[Controls::ShiftUp]) + " " + pad(c.pad[Controls::ShiftDown]) + " shift, " + pad(c.pad[Controls::View]) + " view, " +
                pad(c.pad[Controls::HandBrake]) + " hand brake,",
            "  " + pad(c.pad[Controls::Coin]) + " coin, " + pad(c.pad[Controls::Start]) + " START"};
}

float stick_steer(float across) {
    const float m = std::fabs(across);
    const float t = m < STEER_DEAD ? 0.0f : std::min((m - STEER_DEAD) / (0.98f - STEER_DEAD), 1.0f);
    return across < 0 ? -t : t;
}

float pedal(float trigger, bool button) {
    const float v = std::clamp(trigger, 0.0f, 1.0f);
    return button ? 1.0f : v < 0.04f ? 0.0f : v;
}

// SELECT CAR picks the car from where the wheel is (the game, 0x00003F30):
// six bands of the steering ADC (up to 0x44 the first car, 0x46-0x59,
// 0x5B-0x6F, 0x91-0xA4, 0xA6-0xB9, from 0xBB the sixth), the centre keeping
// the car there is; with the hidden cars, eight bands (its game_hooks.cpp).
// The arrows, turning the wheel over 0.3 s and back, go through the middle
// bands in a frame or two and only ever stop on the outer cars. So there
// each press steps one car: the wheel is put in the next car's band for a
// moment, then straight back to the centre; held, it repeats
int PressSteer::car(const SelectCars& cars, int car, int dir, double now) {
    static constexpr int SIX[6] = {0x20, 0x50, 0x65, 0x9A, 0xAF, 0xE0};   // the ROM's six bands
    if (dir != 0 && (dir != last_dir || now >= repeat_at)) {
        if (now < held_until) car = held_car;   // pressed again before the game took the last one
        const int places = cars.places ? cars.places() : 6;
        const int place = std::clamp((cars.place_of ? cars.place_of(car) : car) + dir, 0, places - 1);
        held_car = cars.car_at ? cars.car_at(place) : place;
        held = cars.band_centre ? cars.band_centre(place) : SIX[std::clamp(place, 0, 5)];
        held_until = now + 0.1;   // the game reads the ADC at 57.5 Hz: a few frames
        repeat_at = now + (dir != last_dir ? 0.45 : 0.25);
    }
    last_dir = dir;
    return now < held_until ? held : 0x80;
}

// NAME ENTRY turns a wheel of 29 letters with the steering (the game,
// 0x00037BD4): near the centre nothing, a little further a letter every half
// or quarter second, beyond that it spins, and let go it settles on the next
// letter that way. The small angles were a narrow part of a stick's travel
// and the arrows went past them: the letters spun by. So each press is a
// short push past the free spin, about two thirds of a letter's turn, and it
// stops on the next letter; held, it repeats
int PressSteer::letter(int dir, double now) {
    if (dir != 0 && (dir != last_dir || now >= repeat_at)) {
        held = 0x80 + 55 * dir;   // 0.033 rad a frame for 4 frames (6 at most: 0.198, a letter is 0.217)
        held_until = now + 0.067;
        repeat_at = now + (dir != last_dir ? 0.35 : 0.22);
    }
    last_dir = dir;
    return now < held_until ? held : 0x80;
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
        keys_select_.last_dir = pad_select_.last_dir = 0;
        for (int& s : stick_dir_) s = 0;
        for (auto& pad : pulled_was_) pad[0] = pad[1] = true;   // (a trigger held as the game goes on again is not a pull)
        return d;
    }

    // The keyboard: the wheel turns over a third of a second and comes back by itself, faster
    const Controls& c = controls;
    auto down = [&](int vk) { return vk > 0 && (*keys)(vk); };
    d.coin[0] = down(c.key[Controls::Coin]), d.start[0] = down(c.key[Controls::Start]);
    d.coin[1] = down('6'), d.start[1] = down('2');
    d.test = down(KEY_F2), d.service = down(KEY_F3);
    const int dir = int(down(c.key[Controls::Right])) - int(down(c.key[Controls::Left]));
    if (car >= 0) {   // SELECT CAR: a car a press
        d.steer = keys_select_.car(cars, car, dir, now);
        steer_ = 0;
    } else if (naming) {   // NAME ENTRY: a letter a press
        d.steer = keys_select_.letter(dir, now);
        steer_ = 0;
    } else {
        const float target = float(dir);
        const float rate = dir == 0 || (target > 0) != (steer_ > 0) ? 6.0f : 3.5f;
        steer_ += std::clamp(target - steer_, -rate * dt, rate * dt);
        d.steer = adc(128.0f + 127.0f * steer_);
        last_dir_ = dir;
    }
    d.accel = down(c.key[Controls::Accelerate]) ? 0xFF : 0;
    d.brake = down(c.key[Controls::Brake]) ? 0xFF : 0;
    const bool up = down(c.key[Controls::ShiftUp]), dn = down(c.key[Controls::ShiftDown]);
    if (up && !up_was_) d.gear = std::min(d.gear + 1, 4);
    if (dn && !down_was_) d.gear = std::max(d.gear - 1, 1);
    up_was_ = up, down_was_ = dn;
    d.view = down(c.key[Controls::View]);
    d.handbrake = down(c.key[Controls::HandBrake]);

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
        // A button went down since the pads were last read; a trigger, since the last step
        const bool pulled[2] = {pad.connected && pad.trigger[0] > 0.5f, pad.connected && pad.trigger[1] > 0.5f};
        auto went = [&](int input) {
            if (input >= nico::Pad::LeftTrigger && input < nico::Pad::INPUTS) return pulled[input - nico::Pad::LeftTrigger] && !pulled_was_[i][input - nico::Pad::LeftTrigger];
            return input >= 0 && input < nico::Pad::BUTTONS && pad.pressed[input];
        };
        auto held = [&](int input) { return pad.amount(input) > 0.5f; };
        if (pad.connected) {
            if (d.pad < 0) {   // the first one drives
                d.pad = i;
                // (the cross is a stick pushed all the way)
                const float across = c.steering == 2 ? float(pad.down[nico::Pad::Right]) - float(pad.down[nico::Pad::Left]) : pad.stick[c.steering == 1][0];
                // Left / right for SELECT CAR and NAME ENTRY: the cross, or the stick
                // past half way (let go once back under a third, so it does not flicker)
                if (std::fabs(across) >= 0.5f) stick_dir_[i] = across < 0 ? -1 : 1;
                else if (std::fabs(across) < 0.33f) stick_dir_[i] = 0;
                const int cross = int(pad.down[nico::Pad::Right]) - int(pad.down[nico::Pad::Left]);
                const int pad_dir = cross != 0 ? cross : stick_dir_[i];
                if (car >= 0 || naming) {   // a car or a letter a press, not the stick's angle
                    const int held = car >= 0 ? pad_select_.car(cars, car, pad_dir, now) : pad_select_.letter(pad_dir, now);
                    if (held != 0x80) d.steer = held;
                } else {
                    const float steer = stick_steer(across);
                    if (std::fabs(steer) > std::fabs(keyboard_steer())) d.steer = adc(128.0f + 127.0f * steer);
                }
                d.accel = std::max(d.accel, adc(255.0f * pedal(pad.amount(c.pad[Controls::Accelerate]), held(c.pad_also[0]))));
                d.brake = std::max(d.brake, adc(255.0f * pedal(pad.amount(c.pad[Controls::Brake]), held(c.pad_also[1]))));
                if (went(c.pad[Controls::ShiftUp])) d.gear = std::min(d.gear + 1, 4);
                if (went(c.pad[Controls::ShiftDown])) d.gear = std::max(d.gear - 1, 1);
                d.view = d.view || held(c.pad[Controls::View]);
                d.handbrake = d.handbrake || held(c.pad[Controls::HandBrake]);
            }
            d.press_coin = d.press_coin || went(c.pad[Controls::Coin]);
            d.press_start = d.press_start || went(c.pad[Controls::Start]);
        }
        pulled_was_[i][0] = pulled[0], pulled_was_[i][1] = pulled[1];
    }
    return d;
}

}   // namespace game
