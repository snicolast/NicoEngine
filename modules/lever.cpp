#include "lever.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace nico::lever {

namespace {

// Windows' virtual-key codes (the keys and the mouse's buttons come by them)
constexpr int KEY_F2 = 0x71, KEY_F3 = 0x72, MOUSE_BUTTON[BUTTONS] = {0x01, 0x02, 0x04};   // left, right, middle

// As Star Wars Trilogy's own window reads a pad (its gamepad.cpp)
constexpr float STICK_DEAD = 0.15f, STICK_FULL = 0.92f, LEVER_FULL = 0.95f;
// TO DO when Star Wars Trilogy's controls move here (its window still reads
// them itself, December 2026): its OPTIONS > CONTROLS has STICK DEAD ZONE
// (0..30 %, 15 by default: STICK_DEAD), STICK RESPONSE (CURVE: the curves
// below; LINEAR: straight, and with the sticks as the lever the whole lever at
// 85% and no swing-over speed, as MAME reads a joystick) and JOYSTICK DEAD
// ZONE (0..20 %, 4 by default: a flight stick or a cabinet's yoke as the
// lever). With the sticks moving the sight, its pad also skips the game's dead
// band in the lever's middle (the 10 values its table gives no step for).
// All of it is in its src/runtime/stick_shape.h, tests/stick_shape_test.cpp
// and settings.ini's pad_dead_zone, pad_response and joystick_dead_zone:
// take them over with those ids, as settings here (Controls), reading the
// sticks through input/stick.h as the light guns do
constexpr float TRIGGER_DOWN = 0.35f;

// 1..10 around 5 = 1: each step about 19% faster
float speed_step(int v) { return std::exp2(float(std::clamp(v, 1, 10) - 5) / 4.0f); }

// The controls in a setting's id ("key_fire", "pad_fire"): the lever's
// buttons keep the names they had when the lever was Star Wars Trilogy's
// own code in the engine, so that what a player set then is still theirs
constexpr const char* ACTION_ID[Controls::ACTIONS] = {"left", "right", "up", "down", "fire", "second", "event", "coin", "start"};
constexpr const char* ACTION_NAME[Controls::ACTIONS] = {"Lever left", "Lever right", "Lever up", "Lever down", "", "", "", "Coin", "START"};
// The keys that are always the same
constexpr struct {
    const char* id;
    const char* name;
    int key;
} FIXED_KEYS[] = {{"key_coin_2", "Coin, second slot", '6'}, {"key_start_2", "START, second player", '2'}, {"key_test", "TEST", KEY_F2}, {"key_service", "SERVICE", KEY_F3}};
constexpr const char* STICKS[] = {"Sight", "Lever"};

bool is_button(int a) { return a >= Controls::First && a < Controls::First + BUTTONS; }

// Every setting of the controls with where its value is kept (nullptr: one
// that is always the same). `names`: the lever's buttons the game has
template <class C, class F>
void each_setting(C& c, const Controls& first, const std::vector<std::string>& names, F&& f) {
    using nico::Setting;
    const int buttons = int(names.size());
    auto label = [&](int a) { return is_button(a) ? names[size_t(a - Controls::First)] : std::string(ACTION_NAME[a]); };
    auto has = [&](int a) { return !is_button(a) || a - Controls::First < buttons; };
    auto setting = [](std::string id, const char* group, std::string text, Setting::Kind kind, int value, int initial) {
        Setting s;
        s.id = std::move(id), s.group = group, s.label = std::move(text), s.kind = kind, s.value = value, s.initial = initial;
        return s;
    };
    for (int a = 0; a < Controls::ACTIONS; a++)
        if (has(a)) f(setting(std::string("key_") + ACTION_ID[a], "Keyboard", label(a), Setting::Kind::Key, c.key[a], first.key[a]), &c.key[a]);
    for (const auto& k : FIXED_KEYS) {
        Setting s = setting(k.id, "Keyboard", k.name, Setting::Kind::Key, k.key, k.key);
        s.fixed = true;
        f(std::move(s), static_cast<decltype(&c.key[0])>(nullptr));
    }
    Setting mouse = setting("mouse_aim", "Mouse", "Mouse aim", Setting::Kind::Switch, c.mouse, first.mouse);
    mouse.hint = "The sight goes where the mouse points, and its buttons are the lever's";
    f(std::move(mouse), &c.mouse);
    Setting sticks = setting("pad_sticks", "Pad", "Sticks", Setting::Kind::Choice, c.sticks, first.sticks);
    sticks.choices.assign(std::begin(STICKS), std::end(STICKS));
    sticks.hint = "They move the sight, which stays where it is left, or are the cabinet's lever itself";
    f(std::move(sticks), &c.sticks);
    Setting speed = setting("pad_stick_speed", "Pad", "Stick speed", Setting::Kind::Level, c.stick_speed, first.stick_speed);
    speed.least = 1, speed.most = 10, speed.step = 1;
    speed.hint = "How fast the sticks move the sight, or the lever follows them";
    f(std::move(speed), &c.stick_speed);
    for (int a = Controls::First; a < Controls::ACTIONS; a++) {
        if (!has(a)) continue;
        f(setting(std::string("pad_") + ACTION_ID[a], "Pad", label(a), Setting::Kind::PadInput, c.pad[a], first.pad[a]), &c.pad[a]);
        if (a > Controls::Second) continue;
        const int i = a - Controls::First;
        f(setting(std::string("pad_") + ACTION_ID[a] + "_2", "Pad", label(a) + ", also", Setting::Kind::PadInput, c.pad_also[i], first.pad_also[i]),
          &c.pad_also[i]);
    }
}

// A pad's two sticks as one push, each with a round dead zone and its travel
// on `curve` (gentle near the centre); `tilt`: how far the one pushed the
// most is, 0..1
template <class Curve>
void push(const nico::Pad& pad, float full, Curve&& curve, float& x, float& y, float& tilt) {
    x = y = tilt = 0;
    for (const auto& s : pad.stick) {
        const float m = std::sqrt(s[0] * s[0] + s[1] * s[1]);
        if (m < STICK_DEAD) continue;
        const float t = std::min((m - STICK_DEAD) / (full - STICK_DEAD), 1.0f), c = curve(t);
        x += s[0] / m * c, y += s[1] / m * c;
        tilt = std::max(tilt, t);
    }
}

}   // namespace

float lever_for_sight(float at, float wide, float travel) {
    return std::clamp(0.5f + (at - 0.5f) * travel / std::clamp(wide, 1.0f, 3.0f), 0.0f, 1.0f);
}

void Pilot::name_buttons(const std::vector<std::string>& names) {
    names_.assign(names.begin(), names.begin() + std::min<ptrdiff_t>(BUTTONS, ptrdiff_t(names.size())));
    for (size_t i = 0; i < names_.size(); i++)
        if (names_[i].empty()) names_[i] = "Button " + std::to_string(i + 1);
}

std::vector<nico::Setting> Pilot::settings() const {
    std::vector<nico::Setting> out;
    each_setting(controls, Controls{}, names_, [&](nico::Setting s, const int*) { out.push_back(std::move(s)); });
    return out;
}

bool Pilot::set(const std::string& id, int value) {
    bool done = false;
    // (a button the game does not have is kept all the same: another game's may)
    each_setting(controls, Controls{}, {"1", "2", "3"}, [&](const nico::Setting& s, int* where) {
        if (s.id != id || !where || !s.takes(value)) return;
        *where = value;
        done = true;
    });
    return done;
}

std::vector<std::string> Pilot::lines() const {
    const Controls& c = controls;
    const int buttons = int(names_.size());
    auto key = [&](int a) { return c.key[a] ? nico::key_name(c.key[a]) : std::string("none"); };
    auto pad = [&](int input) { return input >= 0 ? nico::pad_input_name(input) : std::string("none"); };
    auto either = [&](int a) {
        const int also = a <= Controls::Second ? c.pad_also[a - Controls::First] : -1;
        return c.pad[a] < 0 ? pad(also) : pad(c.pad[a]) + (also >= 0 ? " or " + pad(also) : "");
    };
    auto name = [&](int a) { return names_[size_t(a - Controls::First)]; };
    std::vector<std::string> out = {
        key(Controls::Coin) + ": coin   " + key(Controls::Start) + ": START   F2: TEST   F3: SERVICE",
        key(Controls::Left) + " " + key(Controls::Right) + " " + key(Controls::Up) + " " + key(Controls::Down) + ": the lever"};
    std::string keys, mouse, pads;
    constexpr const char* MOUSE[BUTTONS] = {"left", "right", "middle"};
    for (int b = 0; b < buttons; b++) {
        const int a = Controls::First + b;
        keys += (b ? "   " : "") + key(a) + ": " + name(a);
        mouse += std::string(b ? ", " : "; ") + MOUSE[b] + " " + name(a);
        pads += either(a) + " " + name(a) + ",";
        pads += b + 1 < buttons ? " " : "";
    }
    if (buttons) out.push_back(keys);
    if (c.mouse) out.push_back("Mouse: the sight where it points" + mouse);
    out.push_back(std::string("Pad: the sticks ") + (c.sticks == 1 ? "are the lever, " : "move the sight, ") + pads);
    out.push_back("  " + pad(c.pad[Controls::Coin]) + " coin, " + pad(c.pad[Controls::Start]) + " START");
    return out;
}

const State& Pilot::step(const std::function<bool(int)>* keys, const nico::Devices* devices, const float* pointer, const Seen& seen, double now) {
    State& d = d_;
    const float dt = last_ < 0 ? 0.0f : std::clamp(float(now - last_), 0.0f, 0.05f);
    last_ = now;
    d.press_coin = d.press_start = d.pad_pressed[0] = d.pad_pressed[1] = false;
    d.pad = -1;
    const int buttons = int(names_.size());
    if (!keys) {   // nothing is held; the lever stays where it was left
        d.coin[0] = d.coin[1] = d.start[0] = d.start[1] = d.test = d.service = false;
        for (bool& b : d.button) b = false;
        d.x = aim_[0], d.y = aim_[1];
        full_tilt_ = 0;
        pressed_was_[0] = pressed_was_[1] = true;   // (a button held as the game goes on again is not a press)
        for (auto& pad : pulled_was_) pad[0] = pad[1] = true;
        return d;
    }

    const Controls& c = controls;
    auto down = [&](int vk) { return vk > 0 && (*keys)(vk); };
    d.coin[0] = down(c.key[Controls::Coin]), d.start[0] = down(c.key[Controls::Start]);
    d.coin[1] = down('6'), d.start[1] = down('2');
    d.test = down(KEY_F2), d.service = down(KEY_F3);
    for (int b = 0; b < BUTTONS; b++) d.button[b] = b < buttons && down(c.key[Controls::First + b]);

    // The mouse: once it moves it aims, and its buttons are the lever's
    if (c.mouse) {
        for (int b = 0; b < buttons; b++) d.button[b] = d.button[b] || down(MOUSE_BUTTON[b]);
        if (pointer && seen.travel > 0) {
            if (std::fabs(pointer[0] - pointer_[0]) > 1e-4f || std::fabs(pointer[1] - pointer_[1]) > 1e-4f) pad_aims_ = false;
            pointer_[0] = pointer[0], pointer_[1] = pointer[1];
            if (!pad_aims_) aim_[0] = lever_for_sight(pointer[0], seen.wide, seen.travel), aim_[1] = lever_for_sight(pointer[1], 1.0f, seen.travel);
        }
    }

    // The pads: the first one flies
    bool tilted_full = false;
    for (int i = 0; devices && i < nico::Devices::PADS; i++) {
        const nico::Pad& pad = devices->pad(i);
        // A button went down since the pads were last read; a trigger, since the last step
        const bool pulled[2] = {pad.connected && pad.trigger[0] > 0.5f, pad.connected && pad.trigger[1] > 0.5f};
        auto went = [&](int input) {
            if (input >= nico::Pad::LeftTrigger && input < nico::Pad::INPUTS) return pulled[input - nico::Pad::LeftTrigger] && !pulled_was_[i][input - nico::Pad::LeftTrigger];
            return input >= 0 && input < nico::Pad::BUTTONS && pad.pressed[input];
        };
        auto held = [&](int input) { return pad.amount(input) > TRIGGER_DOWN; };
        if (pad.connected) {
            if (d.pad < 0) {
                d.pad = i;
                const float speed = speed_step(c.stick_speed);
                float x, y, tilt;
                if (pad.pressed[nico::Pad::LeftStick] || pad.pressed[nico::Pad::RightStick]) {
                    aim_[0] = aim_[1] = 0.5f;
                    pad_aims_ = true;
                }
                if (c.sticks == 1) {
                    // The sticks are the lever: it follows them at most so fast
                    // (centre to side in a sixth of a second), as a real one
                    // takes a moment to swing over, and goes back to the
                    // centre when they are let go
                    push(pad, LEVER_FULL, [](float t) { return t * (0.2f + 0.8f * t); }, x, y, tilt);
                    if (tilt > 0) pad_aims_ = true;
                    if (pad_aims_) {
                        const float reach = 3.0f * speed * dt;
                        const float to[2] = {std::clamp(0.5f + 0.5f * x, 0.0f, 1.0f), std::clamp(0.5f + 0.5f * y, 0.0f, 1.0f)};
                        for (int a = 0; a < 2; a++) aim_[a] += std::clamp(to[a] - aim_[a], -reach, reach);
                    }
                } else {
                    // The sticks move the sight: so many screen widths a second,
                    // up to 70% faster after a moment all the way over
                    push(pad, STICK_FULL, [](float t) { return 0.3f * t + 0.7f * t * t; }, x, y, tilt);
                    if (tilt > 0) {
                        pad_aims_ = true;
                        tilted_full = tilt >= 1.0f;
                        const float fast = 1.8f * speed * (1.0f + 0.7f * std::clamp((full_tilt_ + (tilted_full ? dt : 0.0f) - 0.12f) / 0.3f, 0.0f, 1.0f));
                        aim_[0] = std::clamp(aim_[0] + x * fast * dt, 0.0f, 1.0f);
                        aim_[1] = std::clamp(aim_[1] + y * fast * dt * std::max(seen.aspect, 0.1f), 0.0f, 1.0f);
                    }
                }
                for (int b = 0; b < buttons; b++) {
                    const bool on = held(c.pad[Controls::First + b]) || (b < 2 && held(c.pad_also[b]));
                    if (b < 2) {
                        d.pad_pressed[b] = on && !pressed_was_[b];
                        pressed_was_[b] = on;
                    }
                    d.button[b] = d.button[b] || on;
                }
            }
            d.press_coin = d.press_coin || went(c.pad[Controls::Coin]);
            d.press_start = d.press_start || went(c.pad[Controls::Start]);
        }
        pulled_was_[i][0] = pulled[0], pulled_was_[i][1] = pulled[1];
    }
    full_tilt_ = tilted_full ? full_tilt_ + dt : 0.0f;
    if (d.pad < 0) {
        pressed_was_[0] = pressed_was_[1] = false;
        if (pad_aims_ && c.sticks == 1) aim_[0] = aim_[1] = 0.5f;   // (unplugged: the lever it held is let go)
    }

    // The arrows: the lever all the way over while they are held, over
    // whatever else aims
    const int kx = int(down(c.key[Controls::Right])) - int(down(c.key[Controls::Left]));
    const int ky = int(down(c.key[Controls::Down])) - int(down(c.key[Controls::Up]));
    d.x = kx || ky ? 0.5f + 0.5f * float(kx) : aim_[0];
    d.y = kx || ky ? 0.5f + 0.5f * float(ky) : aim_[1];
    return d;
}

}   // namespace nico::lever
