#include "light_guns.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "../input/stick.h"

namespace nico::gun {

namespace {

// Windows' virtual-key codes (nico::Live::controls gives the keys and the mouse's buttons by them)
constexpr int KEY_F2 = 0x71, KEY_F3 = 0x72, MOUSE_LEFT = 0x01, MOUSE_RIGHT = 0x02;

// As The Lost World's own window reads a pad (its gamepad.cpp), where this was first made
constexpr float STICK_FULL = 0.92f;   // (the dead zone: Stick dead zone)
constexpr float TRIGGER_DOWN = 0.35f;
constexpr float SCREEN_W = 496.0f, SCREEN_H = 384.0f;   // a Model 3's screen
constexpr float SCREEN_ASPECT = SCREEN_W / SCREEN_H;    // the sight moves as many pixels up as across
constexpr float STICK_SPEED = 1.3f;                     // screen widths a second, at speed 5
constexpr double COIN_HELD = 0.1;                       // seconds a pad's coin stays in: a Model 3 game reads it 57.5 times a second
constexpr double SHARED_AGAIN = 30;                     // seconds with no game until the first pad and the mouse are both player 1's again
constexpr float HAND_KEPT = 15;                         // seconds in which what was used counts a third as much (Hand)
constexpr float HAND_KNOWN = 0.1f;                      // seconds of use from which it is known
constexpr double USED = 60;                             // seconds a pad counts as in a player's hands after it was last touched
constexpr float GYRO_SPEED = 1 / 0.8f;                  // screen widths a radian (about 45 degrees for a width), at speed 5
constexpr float STILL = 0.01f;                          // a gun that moves less than this (of the screen) stays still
constexpr double SIGHT_HIDE[] = {0, 3, 5, 10};          // seconds a sight stays still before it is hidden (0: never)
constexpr int KEYS_AIM = nico::Devices::PADS;           // who aims a gun: a player's keys (else a pad's number, or -1: the mouse)

// 1..10 around 5 = 1: each step about 19% faster (a stick: twice as fast every 4) or 32% (the gyroscope: every 2.5)
float speed_step(int v, float per_doubling = 4.0f) { return std::exp2(float(std::clamp(v, 1, 10) - 5) / per_doubling); }

// The keys that are always the same (the light guns and a J-PAC send them)
constexpr struct {
    const char* id;
    const char* name;
    int key;
} FIXED_KEYS[] = {{"key_coin", "Coin, player 1", '5'},   {"key_start", "START, player 1", '1'}, {"key_coin_2", "Coin, player 2", '6'},
                  {"key_start_2", "START, player 2", '2'}, {"key_test", "TEST", KEY_F2},           {"key_service", "SERVICE", KEY_F3}};
// Each player's keys, as Virtua Cop 2's controls.ini names them
constexpr const char* ACTION_ID[Controls::ACTIONS] = {"up", "down", "left", "right", "shoot", "reload", "coin", "start", "menu"};
constexpr const char* ACTION_NAME[Controls::ACTIONS] = {"Aim up", "Aim down", "Aim left", "Aim right", "Shoot", "Reload", "Coin", "START", "Menu"};
constexpr const char* KEY_PAGE[2] = {"Player 1 keys", "Player 2 keys"};
constexpr const char* ASSIST[] = {"Off", "Low", "Medium", "High"};
constexpr const char* RESPONSE[] = {"Curve", "Linear"};
constexpr const char* PAD_PLAYER[] = {"Automatic", "Player 1", "Player 2"};
constexpr const char* HIDE[] = {"Never", "After 3 s", "After 5 s", "After 10 s"};
constexpr const char* STYLES[nico::Sight::LOOKS - 1] = {"Default", "Cross", "Dot", "Ring", "Custom"};   // (nico::Sight::Look, but for Off)
constexpr const char* BORDER[] = {"Off", "1%", "2%", "3%", "4%", "5%"};
constexpr const char* ALSO_ID[Controls::ALSO] = {"", "_2", "_3"};

// Every setting of the controls with where its value is kept (nullptr: one that is always the same)
template <class C, class F>
void each_setting(C& c, const Controls& first, F&& f) {
    using nico::Setting;
    auto setting = [](std::string id, const char* group, std::string label, Setting::Kind kind, int value, int initial) {
        Setting s;
        s.id = std::move(id), s.group = group, s.label = std::move(label), s.kind = kind, s.value = value, s.initial = initial;
        return s;
    };
    for (const auto& k : FIXED_KEYS) {
        Setting s = setting(k.id, "Keyboard", k.name, Setting::Kind::Key, k.key, k.key);
        s.fixed = true;
        s.hint = "Always this key: the light guns and a J-PAC send it. A player's own keys work besides it";
        f(std::move(s), static_cast<decltype(&c.mouse)>(nullptr));
    }
    for (int p = 0; p < 2; p++)
        for (int a = 0; a < Controls::ACTIONS; a++)
            for (int k = 0; k < Controls::KEYS; k++) {
                const std::string id = std::string(p ? "p2_" : "p1_") + ACTION_ID[a] + (k ? "_also" : "");
                Setting s = setting(id, KEY_PAGE[p], std::string(ACTION_NAME[a]) + (k ? ", also" : ""), Setting::Kind::Key, c.key[p][a][k], first.key[p][a][k]);
                const std::string who = p ? "Player 2" : "Player 1";
                switch (a) {
                case Controls::Shoot: s.hint = who + " fires while it is held, as with the gun's trigger"; break;
                case Controls::Reload: s.hint = who + " reloads, as with a shot off the screen"; break;
                case Controls::Coin: s.hint = std::string("A coin in, besides ") + (p ? "6" : "5"); break;
                case Controls::Start: s.hint = who + "'s START, besides " + (p ? "2" : "1"); break;
                case Controls::Menu: s.hint = "Opens the game's menu, and closes it: a light gun's side button, for instance"; break;
                default: s.hint = who + "'s sight moves while it is held, as fast as a pad's stick (Stick speed)"; break;
                }
                s.hint += ". A key, a joystick's button (a light gun's in gamepad mode) or a mouse's or light gun's right, middle, 4 or 5 button "
                          "(a right or middle one then reloads that gun no more): choose the row and press it. Kept in controls.ini";
                f(std::move(s), &c.key[p][a][k]);
            }
    Setting mouse = setting("mouse_aim", "Mouse", "Mouse gun", Setting::Kind::Switch, c.mouse, first.mouse);
    mouse.hint = "Player 1's gun points where the mouse does: left button fires, right and middle reload, unless a player's key has them";
    f(std::move(mouse), &c.mouse);
    Setting edge = setting("edge_reload", "Mouse", "Shot off the picture reloads", Setting::Kind::Switch, c.edge_reload, first.edge_reload);
    edge.hint = "A shot outside the picture, or on its very edge (where a light gun puts one that misses the screen), reloads, as on the cabinet";
    f(std::move(edge), &c.edge_reload);
    Setting speed = setting("pad_stick_speed", "Pad", "Stick speed", Setting::Kind::Level, c.stick_speed, first.stick_speed);
    speed.least = 1, speed.most = 10, speed.step = 1;
    speed.hint = "How fast the sticks move the gun's sight";
    f(std::move(speed), &c.stick_speed);
    Setting dead = setting("pad_stick_dead_zone", "Pad", "Stick dead zone", Setting::Kind::Level, c.stick_dead, first.stick_dead);
    dead.least = 0, dead.most = nico::stick::DEAD_MOST, dead.step = 1, dead.unit = "%";
    dead.hint = "How far a stick moves before the sight does. Lower: it answers sooner. Raise it if the sight creeps by itself (a worn stick)";
    f(std::move(dead), &c.stick_dead);
    Setting response = setting("pad_stick_response", "Pad", "Stick response", Setting::Kind::Choice, c.stick_response, first.stick_response);
    response.choices.assign(std::begin(RESPONSE), std::end(RESPONSE));
    response.hint = "Curve: gentle near the middle for fine aim, quick at the edge. Linear: as far as the stick is pushed, half way half the speed";
    f(std::move(response), &c.stick_response);
    Setting assist = setting("pad_aim_assist", "Pad", "Aim assist", Setting::Kind::Choice, c.assist, first.assist);
    assist.choices.assign(std::begin(ASSIST), std::end(ASSIST));
    assist.hint = "Over a target the sight slows down, follows it and is drawn to its middle";
    f(std::move(assist), &c.assist);
    Setting gyro = setting("pad_gyro", "Pad", "Gyro aim", Setting::Kind::Switch, c.gyro, first.gyro);
    gyro.hint = "Turning the pad moves the sight too, on pads with a gyroscope (DualSense, DualShock 4, Switch Pro, Joy-Con). "
                "Leave the pad still for a moment and it learns its drift";
    f(std::move(gyro), &c.gyro);
    Setting gyro_speed = setting("pad_gyro_speed", "Pad", "Gyro speed", Setting::Kind::Level, c.gyro_speed, first.gyro_speed);
    gyro_speed.least = 1, gyro_speed.most = 10, gyro_speed.step = 1;
    gyro_speed.hint = "How far a turn of the pad moves the sight";
    f(std::move(gyro_speed), &c.gyro_speed);
    for (int i = 0; i < Controls::ALSO; i++)
        f(setting(std::string("pad_fire") + ALSO_ID[i], "Pad", i ? "Fire, also" : "Fire", Setting::Kind::PadInput, c.pad_fire[i], first.pad_fire[i]), &c.pad_fire[i]);
    for (int i = 0; i < Controls::ALSO; i++)
        f(setting(std::string("pad_reload") + ALSO_ID[i], "Pad", i ? "Reload, also" : "Reload", Setting::Kind::PadInput, c.pad_reload[i], first.pad_reload[i]),
          &c.pad_reload[i]);
    f(setting("pad_coin", "Pad", "Coin", Setting::Kind::PadInput, c.pad_coin, first.pad_coin), &c.pad_coin);
    f(setting("pad_start", "Pad", "Join the game", Setting::Kind::PadInput, c.pad_start, first.pad_start), &c.pad_start);
    Setting sight = setting("sight", "Crosshair", "Crosshair", Setting::Kind::Switch, c.sight, first.sight);
    sight.hint = "Extra crosshair where each gun points: player 1's yellow, player 2's cyan";
    f(std::move(sight), &c.sight);
    Setting style = setting("sight_style", "Crosshair", "Crosshair style", Setting::Kind::Choice, c.sight_style, first.sight_style);
    style.choices.assign(std::begin(STYLES), std::end(STYLES));
    style.hint = "The drawn rings, or your own pictures (Custom: crosshair.png and crosshair_p2.png beside the game)";
    f(std::move(style), &c.sight_style);
    Setting size = setting("sight_size", "Crosshair", "Crosshair size", Setting::Kind::Level, c.sight_size, first.sight_size);
    size.least = 1, size.most = 10, size.step = 1;
    size.hint = "How big the sights are drawn";
    f(std::move(size), &c.sight_size);
    Setting hide = setting("sight_hide", "Crosshair", "Hide idle crosshair", Setting::Kind::Choice, c.sight_hide, first.sight_hide);
    hide.choices.assign(std::begin(HIDE), std::end(HIDE));
    hide.hint = "A sight that has not moved, fired or reloaded for so long is hidden until its gun moves again";
    f(std::move(hide), &c.sight_hide);
    // (listed last, and on the Mouse page all the same: a page has the settings of its group, wherever they come)
    Setting second = setting("second_mouse", "Mouse", "Second mouse", Setting::Kind::Switch, c.second_mouse, first.second_mouse);
    second.hint = "A second mouse, or a light gun seen as one, becomes player 2's gun when it fires during a game. "
                  "Off: every mouse moves player 1's sight. The page Gun test shows them all and picks each player's";
    f(std::move(second), &c.second_mouse);
    Setting confine = setting("mouse_confine", "Mouse", "Keep the pointer in the window", Setting::Kind::Switch, c.confine, first.confine);
    confine.hint = "While the game plays, the pointer cannot leave the window (with two mice as two guns it never can: both move it)";
    f(std::move(confine), &c.confine);
    Setting border = setting("gun_border", "Mouse", "White border", Setting::Kind::Choice, c.border, first.border);
    border.choices.assign(std::begin(BORDER), std::end(BORDER));
    border.hint = "A white frame along the edges of the window, over everything, the menus too, this much of its height thick: "
                  "the border a Sinden light gun finds the screen by. Its own border program cannot draw over a full-screen game";
    f(std::move(border), &c.border);
    for (int p = 0; p < 2; p++) {
        Setting gun = setting(p ? "gun_p2" : "gun_p1", "Mouse", p ? "Player 2's gun" : "Player 1's gun", Setting::Kind::Kept, c.gun[p], first.gun[p]);
        gun.hint = "The mouse or light gun picked on the page Gun test (0: none)";
        f(std::move(gun), &c.gun[p]);
    }
    Setting whose = setting("pad_player", "Pad", "Gamepad player", Setting::Kind::Choice, c.pad_player, first.pad_player);
    whose.choices.assign(std::begin(PAD_PLAYER), std::end(PAD_PLAYER));
    whose.hint = c.pad_player == 1   ? "Player 1 has the first gamepad and the mouse. A second gamepad is player 2's"
                 : c.pad_player == 2 ? "Player 2 has the first gamepad. Player 1 has the mouse, and a second gamepad"
                                     : "Player 1's with the mouse, until START on a gamepad not in use joins as player 2";
    f(std::move(whose), &c.pad_player);
}

// A pad's two sticks as one push, each with a round dead zone (Stick dead
// zone) and its travel on a curve that is gentle by the centre (fine aim) and
// steep at the edge, or straight (Stick response Linear); `tilt`: how far
// the one pushed the most is, 0..1
void push(const nico::Pad& pad, const Controls& c, float& x, float& y, float& tilt) {
    x = y = tilt = 0;
    const float dead = float(std::clamp(c.stick_dead, 0, nico::stick::DEAD_MOST)) / 100.0f;
    for (const auto& s : pad.stick) {
        const float m = std::sqrt(s[0] * s[0] + s[1] * s[1]);
        const float t = nico::stick::travel(m, dead, STICK_FULL);
        if (t <= 0) continue;
        const float k = c.stick_response == nico::stick::Linear ? t : 0.2f * t + 0.8f * t * t * t;
        x += s[0] / m * k, y += s[1] / m * k;
        tilt = std::max(tilt, t);
    }
}

}   // namespace

int mouse_key(const std::string& id) {
    uint32_t h = 2166136261u;   // FNV-1a
    for (char ch : id) h = (h ^ uint8_t(ch)) * 16777619u;
    return int(h % 999999u) + 1;
}

bool Shooters::takes(int button, const std::vector<nico::Mouse>* all, size_t i) const {
    std::vector<nico::DeviceName> names;
    if (all)
        for (const nico::Mouse& m : *all) names.push_back({m.name, 0, 0});
    for (const auto& player : controls.key)
        for (const auto& action : player)
            for (const int in : action) {
                if (in == button) return true;   // (of any mouse: every gun's)
                if (!nico::is_mouse_input(in) || nico::input_button(in) != button) continue;
                if (!all) return true;
                // (one gun's: the same rule as for the button held, nico::input_held)
                const std::vector<bool> named = nico::devices_named(nico::input_device(in), names);
                if (i < named.size() && named[i]) return true;
            }
    return false;
}

bool Shooters::reloads(const nico::Mouse& m, const std::vector<nico::Mouse>& all) const {
    size_t i = 0;
    while (i < all.size() && all[i].id != m.id) i++;
    const std::vector<nico::Mouse>* among = i < all.size() ? &all : nullptr;
    return (m.right && !takes(nico::KEY_MOUSE_RIGHT, among, i)) || (m.middle && !takes(nico::KEY_MOUSE_MIDDLE, among, i));
}

std::vector<nico::Setting> Shooters::settings() const {
    std::vector<nico::Setting> out;
    each_setting(controls, Controls{}, [&](nico::Setting s, const int*) { out.push_back(std::move(s)); });
    return out;
}

bool Shooters::set(const std::string& id, int value) {
    // (the keys player 1's coin and START had before they were always 5 and 1: player 1's own now)
    if ((id == "key_coin" || id == "key_start") && value > 0 && value != (id == "key_coin" ? '5' : '1'))
        return set(id == "key_coin" ? "p1_coin" : "p1_start", value);
    bool done = false;
    each_setting(controls, Controls{}, [&](const nico::Setting& s, int* where) {
        if (s.id != id || !where || !s.takes(value)) return;
        *where = value;
        done = true;
    });
    return done;
}

std::vector<std::string> Shooters::lines() const {
    const Controls& c = controls;
    auto pad = [&](int input) { return input >= 0 ? nico::pad_input_name(input) : std::string("none"); };
    auto any = [&](const int* inputs) {
        std::string out;
        for (int i = 0; i < Controls::ALSO; i++)
            if (inputs[i] >= 0) out += (out.empty() ? "" : " or ") + pad(inputs[i]);
        return out.empty() ? std::string("none") : out;
    };
    std::vector<std::string> out = {"5: coin   1: START   6 and 2: player 2's   F2: TEST   F3: SERVICE"};
    for (int p = 0; p < 2; p++) {
        std::string line;
        for (int a = 0; a < Controls::ACTIONS; a++) {
            std::string inputs;
            for (int k = 0; k < Controls::KEYS; k++)
                if (c.key[p][a][k] > 0) inputs += (inputs.empty() ? "" : " or ") + nico::input_label(c.key[p][a][k]);
            if (!inputs.empty()) line += (line.empty() ? "" : ", ") + inputs + ": " + ACTION_NAME[a];
        }
        if (!line.empty()) out.push_back(std::string(p ? "Player 2's keys: " : "Player 1's keys: ") + line);
    }
    if (c.mouse) out.push_back(std::string("Mouse: player 1's gun; left fires, right and middle reload unless a player's key has them") + (c.edge_reload ? " (so does a shot outside the picture)" : ""));
    if (c.mouse && c.second_mouse) out.push_back("  A second mouse or light gun that fires during a game is player 2's");
    out.push_back(std::string("Pad: the sticks") + (c.gyro ? " and turning it" : "") + " move the sight, " + any(c.pad_fire) + " fires,");
    out.push_back("  " + any(c.pad_reload) + " reloads, " + pad(c.pad_coin) + " coin, " + pad(c.pad_start) + " joins the game");
    out.push_back(c.pad_player == 1   ? "  The first pad is player 1's, with the mouse; the others are player 2's"
                  : c.pad_player == 2 ? "  The first pad is player 2's; the others are player 1's, with the mouse"
                                      : "  The first pad is player 1's, with the mouse, or player 2's once it joins; the others are player 2's");
    return out;
}

// The aim assist on the target under a pad's sight, or within a few pixels
// of it, as the game's own window has it: the sticks slow down over it, the
// sight follows it as it moves, and while a stick is pushed it is drawn
// gently towards its middle. `dx`, `dy` (what the sticks move the sight by)
// and `gx`, `gy` (the gyroscope, slowed less) are scaled in place; `pull_x`,
// `pull_y` is what to add
void Shooters::assist(PadState& pad, const Seen& seen, float dt, float tilt, float& dx, float& dy, float& gx, float& gy, float& pull_x,
                      float& pull_y) const {
    static const float STRENGTH[4] = {0.0f, 0.5f, 0.8f, 1.0f};
    const float k = STRENGTH[std::clamp(controls.assist, 0, 3)];
    constexpr float MARGIN = 14;   // pixels of the game's screen
    const Target* best = nullptr;
    float best_d = MARGIN;
    auto area = [](const Target& t) { return (t.x1 - t.x0) * (t.y1 - t.y0); };
    if (seen.targets)
        for (const Target& t : *seen.targets) {   // how far the sight is from the box (0: inside)
            const float ox = std::max({t.x0 - pad.aim[0], 0.0f, pad.aim[0] - t.x1}) * SCREEN_W;
            const float oy = std::max({t.y0 - pad.aim[1], 0.0f, pad.aim[1] - t.y1}) * SCREEN_H;
            const float d = std::sqrt(ox * ox + oy * oy);
            // (of the boxes the sight is in, the smallest: the nearer one in front)
            if (d < best_d || (d == 0 && best_d == 0 && area(t) < area(*best))) best = &t, best_d = d;
        }
    if (k <= 0 || !best) {
        pad.locked = false;
        return;
    }
    const float nearness = 1 - best_d / MARGIN;   // 1 on the target, 0 at the edge of the margin
    const float cx = (best->x0 + best->x1) / 2, cy = (best->y0 + best->y1) / 2;
    const float slow = 1 - 0.55f * k * nearness;
    dx *= slow, dy *= slow;
    gx *= 1 - 0.3f * k * nearness, gy *= 1 - 0.3f * k * nearness;
    // Following: what the target moved since the last step, if it is the same one
    if (pad.locked && std::fabs(cx - pad.lock[0]) * SCREEN_W < 25 && std::fabs(cy - pad.lock[1]) * SCREEN_H < 25) {
        pull_x += (cx - pad.lock[0]) * 0.7f * k * nearness;
        pull_y += (cy - pad.lock[1]) * 0.7f * k * nearness;
    }
    if (tilt > 0) {
        const float f = std::min(1.0f, 4.0f * dt) * 0.35f * k * nearness * tilt;
        pull_x += (cx - pad.aim[0]) * f;
        pull_y += (cy - pad.aim[1]) * f;
    }
    pad.locked = true;
    pad.lock[0] = cx, pad.lock[1] = cy;
}

Shooters::MouseSeen& Shooters::seen_mouse(const nico::Mouse& m, bool& first) {
    for (MouseSeen& was : mice_seen_)
        if (was.id == m.id) return first = false, was;
    first = true;
    mice_seen_.push_back({m.id, m.presses, m.heard});
    return mice_seen_.back();
}

int Shooters::menu(const std::function<bool(int)>* keys, const nico::Devices* devices, const std::vector<nico::Mouse>* mice) {
    int pressed = 0;
    for (int p = 0; p < 2; p++) {
        bool held = false;
        for (const int in : controls.key[p][Controls::Menu])
            if (keys && in > 0 && nico::input_held(in, *keys, devices, mice)) held = true;
        if (held && !menu_held_[p]) pressed |= 1 << p;
        // (nothing read: taken as held, so that an input held when it can be
        // read again, or given to MENU meanwhile, is let go before it counts)
        menu_held_[p] = keys ? held : true;
    }
    return pressed;
}

void Shooters::seen(const std::vector<nico::Mouse>& mice) {
    for (const nico::Mouse& m : mice) {
        bool first = false;
        MouseSeen& was = seen_mouse(m, first);
        was.presses = m.presses, was.heard = m.heard;
    }
}

int Shooters::player_of(const std::string& id) const {
    if (id.empty()) return -1;
    return id == mouse_of_[0] ? 0 : id == mouse_of_[1] ? 1 : -1;
}

void Shooters::new_game() {
    first_pad_ = pointer_gun_ = 0;
    pad_taken_ = false;
    used_[0] = used_[1] = 0;
}

Shooters::Hand Shooters::hand() const {
    if (std::max(used_[0], used_[1]) < HAND_KNOWN) return Hand::Unknown;
    return used_[1] > used_[0] ? Hand::Pad : Hand::Mouse;
}

const Guns& Shooters::step(const std::function<bool(int)>* keys, const nico::Devices* devices, const float* pointer,
                           const std::vector<nico::Mouse>* mice, const Seen& seen, double now) {
    Guns& d = d_;
    const float dt = last_ < 0 ? 0.0f : std::clamp(float(now - last_), 0.0f, 0.05f);
    last_ = now;
    for (Guns::Gun& g : d.gun) g.aims = g.join = g.trigger = g.reload = false;
    in_hand_[0] = in_hand_[1] = false;
    for (Guns::PadSays& p : d.pad) p = Guns::PadSays{};
    d.coin[0] = d.coin[1] = d.start[0] = d.start[1] = d.test = d.service = false;
    if (!keys) {   // nothing is held; the guns stay where they point
        // (the click or the button that brings the game back fires no shot)
        mouse_blocked_ = gun_blocked_[0] = gun_blocked_[1] = keys_blocked_[0] = keys_blocked_[1] = true;
        for (PadState& s : pad_) s.blocked = true, s.full_tilt = 0;
        coin_until_ = -1;
        if (mice) this->seen(*mice);
        return d;
    }

    const Controls& c = controls;
    const float reach = std::max(0.0f, seen.reach);
    reach_ = reach;
    in_hand_[0] = seen.playing[0], in_hand_[1] = seen.playing[1];
    auto down = [&](int vk) { return vk > 0 && (*keys)(vk); };
    // (a player's key: a key, or a mouse's or a joystick's button)
    auto key_held = [&](int p, int a) {
        for (const int in : c.key[p][a])
            if (in > 0 && nico::input_held(in, *keys, devices, mice)) return true;
        return false;
    };
    d.start[0] = down('1') || key_held(0, Controls::Start);
    d.coin[1] = down('6') || key_held(1, Controls::Coin), d.start[1] = down('2') || key_held(1, Controls::Start);
    d.test = down(KEY_F2), d.service = down(KEY_F3);
    // (the mouse's right and middle buttons reload, the middle one as on
    // light guns that move reload to it, unless a player's key has them: on
    // that gun alone when it is one gun's, reloads())
    // (a shot outside the picture, or on its very edge, where a light gun
    // puts one that misses the screen: a reload)
    auto off_picture = [&](float x, float y) { return x <= -reach || y <= 0 || x >= 1 + reach || y >= 1; };

    // The pads plugged in, and the first of them
    int pads = 0, first = -1;
    for (int i = 0; devices && i < nico::Devices::PADS; i++)
        if (devices->pad(i).connected) {
            pads++;
            if (first < 0) first = i;
        }
    // (a game over, the title screen...: whoever comes next plays with any)
    if (seen.playing[0] || seen.playing[1] || seen.going) went_ = now;
    if (now - went_ > SHARED_AGAIN || c.pad_player != pad_player_was_) new_game();
    pad_player_was_ = c.pad_player;
    for (float& u : used_) u *= std::exp(-dt / HAND_KEPT);

    // The mice read by themselves: which is whose gun. A gun picked on "Gun
    // test" is its player's from the moment it is listed; else a second
    // mouse that fires during a game is player 2's (unless a pad of player
    // 2's is in the game), and player 1's the one that fired before it
    const nico::Mouse* own[2] = {nullptr, nullptr};
    bool fired[2] = {false, false};   // each player's mouse, just now
    if (c.mouse && c.second_mouse && mice) {
        if (c.gun[0] != picked_[0] || c.gun[1] != picked_[1]) {   // (another choice: from scratch)
            mouse_of_[0].clear(), mouse_of_[1].clear();
            mouse_placed_[0] = mouse_placed_[1] = false;
            picked_[0] = c.gun[0], picked_[1] = c.gun[1];
        }
        for (const nico::Mouse& m : *mice)
            for (int p = 0; p < 2; p++)
                if (c.gun[p] && mouse_of_[p].empty() && mouse_key(m.id) == c.gun[p] && m.id != mouse_of_[1 - p])
                    mouse_of_[p] = m.id, mouse_placed_[p] = false;
        const bool has_gun = pads > 1 || (pads == 1 && pad_taken_) || pointer_gun_ == 1;   // (player 2, without a second mouse)
        const bool joins = (seen.playing[0] || seen.playing[1]) && !(seen.playing[1] && has_gun);
        std::vector<const std::string*> fired_now;
        for (const nico::Mouse& m : *mice) {
            bool first = false;
            MouseSeen& was = seen_mouse(m, first);
            const bool shot = !first && m.presses > was.presses, heard = !first && m.heard > was.heard;
            was.presses = m.presses, was.heard = m.heard;
            // (only player 2's gun picked: the first other one heard is player 1's)
            if (mouse_of_[0].empty() && !mouse_of_[1].empty() && m.id != mouse_of_[1] && heard) mouse_of_[0] = m.id, mouse_placed_[0] = false;
            if (!shot) continue;
            fired_now.push_back(&m.id);
            const std::string first_gun = !mouse_of_[0].empty() ? mouse_of_[0] : last_fired_;
            if (mouse_of_[1].empty() && joins && !first_gun.empty() && m.id != first_gun) {
                mouse_of_[0] = first_gun, mouse_of_[1] = m.id;
                mouse_placed_[0] = mouse_placed_[1] = false;
            }
            if (mouse_of_[1].empty()) last_fired_ = m.id;
        }
        for (int p = 0; p < 2; p++) {
            for (const nico::Mouse& m : *mice)
                if (m.id == mouse_of_[p]) own[p] = &m;
            for (const std::string* id : fired_now) fired[p] = fired[p] || (own[p] && *id == own[p]->id);
        }
    } else if (!c.mouse || !c.second_mouse) {
        mouse_of_[0].clear(), mouse_of_[1].clear(), last_fired_.clear();
        if (mice) this->seen(*mice);
    }

    // A player's own mouse as their gun: a light gun points where it says;
    // a mouse moves the sight by as much as it moves, from where player 1's
    // pointer was (player 2's: where the mouse first was), kept on the
    // picture. true: it moved
    auto mouse_gun = [&](int p, const nico::Mouse& m, bool& fire, bool& reload) {
        fire = m.left, reload = reloads(m, *mice);
        if (gun_blocked_[p]) {
            if (fire || reload) fire = reload = false;
            else gun_blocked_[p] = false;
        }
        if (!m.placed) return false;
        float x, y;
        if (m.absolute) {
            x = m.at[0], y = m.at[1];
        } else if (!mouse_placed_[p]) {
            const bool from_pointer = p == 0 && pointer;
            x = from_pointer ? pointer[0] : m.at[0], y = from_pointer ? pointer[1] : m.at[1];
        } else {
            x = mouse_at_[p][0] + m.at[0] - mouse_was_[p][0], y = mouse_at_[p][1] + m.at[1] - mouse_was_[p][1];
        }
        if (!m.absolute) x = std::clamp(x, -reach, 1 + reach), y = std::clamp(y, 0.0f, 1.0f);
        const bool moved = !mouse_placed_[p] || std::fabs(x - mouse_at_[p][0]) > 1e-4f || std::fabs(y - mouse_at_[p][1]) > 1e-4f;
        mouse_at_[p][0] = x, mouse_at_[p][1] = y;
        mouse_was_[p][0] = m.at[0], mouse_was_[p][1] = m.at[1];
        mouse_placed_[p] = true;
        if (c.edge_reload && fire && off_picture(x, y)) fire = false, reload = true;
        return moved;
    };

    // Two who play with one pad and one mouse: the one that is not in player
    // 1's hands is player 2's (unless it has a second mouse: then the pad is
    // player 1's again, if player 2 had not touched it)
    if (c.pad_player) {
        first_pad_ = c.pad_player - 1, pointer_gun_ = 0;
    } else if (two_mice()) {
        pointer_gun_ = 0;
        if (!pad_taken_) first_pad_ = 0;
    } else if (seen.playing[0] && seen.playing[1] && pads == 1 && !first_pad_ && !pointer_gun_) {
        if (hand() == Hand::Mouse) {
            first_pad_ = 1;
            if (first_pad_aims_ == first) first_pad_aims_ = -1;
        } else if (hand() == Hand::Pad && c.mouse) {
            pointer_gun_ = 1;
            first_pad_aims_ = first;
        }
    }

    // The mouse is player 1's gun: once it moves it aims, and its buttons are the gun's
    if (c.mouse && two_mice()) {   // (each mouse its own gun: the buttons the system has are both mice's)
        for (int p = 0; p < 2; p++) {
            if (!own[p]) continue;
            bool fire = false, reload = false;
            if (mouse_gun(p, *own[p], fire, reload)) {
                gun_moved_[p] = now;
                if (p == 0) first_pad_aims_ = -1;
                else second_pad_aims_ = -1;
            }
            if (fire || reload) gun_moved_[p] = now;
            if (p == 0 && now - gun_moved_[0] < dt / 2) used_[0] += dt;
            if ((p == 0 ? first_pad_aims_ : second_pad_aims_) < 0 && mouse_placed_[p]) {
                at_[p][0] = mouse_at_[p][0], at_[p][1] = mouse_at_[p][1];
                d.gun[p].aims = true;
            }
            d.gun[p].trigger = fire, d.gun[p].reload = reload;
            // (a shot of player 2's gun while only player 1 plays: player 2 joins, as with a pad's START)
            if (p == 1 && fired[1] && !seen.playing[1] && seen.playing[0]) d.gun[1].join = true;
            in_hand_[p] = in_hand_[p] || now - gun_moved_[p] < USED;
        }
    } else if (c.mouse) {
        // (the system's buttons are every mouse's: one held reloads if a mouse
        // that holds it may reload with it; held by none of the mice read by
        // themselves, a program's or a pen's, unless a player's key has it at all)
        auto still_reloads = [&](int button, bool nico::Mouse::*held) {
            bool by_one = false;
            for (size_t i = 0; mice && i < mice->size(); i++)
                if ((*mice)[i].*held) {
                    if (!takes(button, mice, i)) return true;
                    by_one = true;
                }
            return !by_one && !takes(button, nullptr, 0);
        };
        bool fire = down(MOUSE_LEFT), reload = (down(MOUSE_RIGHT) && still_reloads(nico::KEY_MOUSE_RIGHT, &nico::Mouse::right)) ||
                                               (down(nico::KEY_MOUSE_MIDDLE) && still_reloads(nico::KEY_MOUSE_MIDDLE, &nico::Mouse::middle));
        if (mouse_blocked_) {
            if (fire || reload) fire = reload = false;
            else mouse_blocked_ = false;
        }
        const int p = pointer_gun_;
        int& pad_aims = p ? second_pad_aims_ : first_pad_aims_;
        bool used = fire || reload;
        if (pointer) {
            if (std::fabs(pointer[0] - pointer_[0]) > 1e-4f || std::fabs(pointer[1] - pointer_[1]) > 1e-4f) {
                pad_aims = -1;
                gun_moved_[p] = now;
                used = true;
            }
            pointer_[0] = pointer[0], pointer_[1] = pointer[1];
            if (pad_aims < 0) {
                at_[p][0] = pointer[0], at_[p][1] = pointer[1];
                d.gun[p].aims = true;
                if (c.edge_reload && fire && off_picture(pointer[0], pointer[1])) fire = false, reload = true;
            }
        }
        d.gun[p].trigger = fire, d.gun[p].reload = reload;
        if (p == 0 && used) used_[0] += dt;
    }
    const bool second_mouse = two_mice() || pointer_gun_ == 1;   // player 2 has one
    if (!second_mouse) second_pad_aims_ = -1;

    // The pads: the first one plugged in is player 1's or player 2's (above), the others the other's
    for (int i = 0; i < nico::Devices::PADS; i++) {
        PadState& s = pad_[i];
        const nico::Pad* pad = devices ? &devices->pad(i) : nullptr;
        if (!pad || !pad->connected) {
            if (first_pad_aims_ == i) first_pad_aims_ = -1;   // unplugged: the mouse aims again
            if (second_pad_aims_ == i) second_pad_aims_ = -1;
            // (its sight stays, for when it comes back)
            s.was = s.locked = s.blocked = s.fire_was = s.reload_was = s.pulled_was[0] = s.pulled_was[1] = false;
            s.full_tilt = 0;
            continue;
        }
        const int p = i == first ? first_pad_ : c.pad_player == 2 ? 0 : 1;
        Guns::PadSays& says = d.pad[i];
        Guns::Gun& gun = d.gun[p];
        says.player = p;
        s.was = true;
        // (another player's now: player 1's sight goes on from where that gun points, player 2's from the middle)
        if (s.player >= 0 && s.player != p)
            for (int k = 0; k < 2; k++) s.aim[k] = p ? 0.5f : std::clamp(at_[0][k], k ? 0.0f : -reach, k ? 1.0f : 1 + reach);
        s.player = p;
        // A button went down since the pads were last read; a trigger, since the last step
        const bool pulled[2] = {pad->trigger[0] > 0.5f, pad->trigger[1] > 0.5f};
        auto went = [&](int input) {
            if (input >= nico::Pad::LeftTrigger && input < nico::Pad::INPUTS) return pulled[input - nico::Pad::LeftTrigger] && !s.pulled_was[input - nico::Pad::LeftTrigger];
            return input >= 0 && input < nico::Pad::BUTTONS && pad->pressed[input];
        };
        auto held = [&](const int* inputs) {
            for (int k = 0; k < Controls::ALSO; k++)
                if (pad->amount(inputs[k]) > TRIGGER_DOWN) return true;
            return false;
        };

        // The sticks move the sight: so many screen widths a second, up to
        // 70% faster after a moment all the way over
        float x, y, tilt;
        push(*pad, c, x, y, tilt);
        // ... and, once the players turn it on, so does turning a pad that has a gyroscope
        float gx = 0, gy = 0;
        if (c.gyro && pad->gyro) {
            const float k = GYRO_SPEED * speed_step(c.gyro_speed, 2.5f);
            gx = -pad->turn[0] * k, gy = -pad->turn[1] * k * SCREEN_ASPECT;
        }
        const float turned = std::fabs(gx) + std::fabs(gy);
        bool touched = tilt > 0 || turned > 0.002f || pad->trigger[0] > TRIGGER_DOWN || pad->trigger[1] > TRIGGER_DOWN;
        for (bool b : pad->down) touched = touched || b;
        if (touched) s.used = now;
        // (its sticks and its triggers: not START or a coin, which are no use of a gun)
        const bool as_gun = tilt > 0 || turned > 0.002f || held(c.pad_fire) || held(c.pad_reload);
        if (as_gun && p == 0) used_[1] += dt;
        if (as_gun && p == 1 && i == first) pad_taken_ = true;
        says.used = now - s.used < USED;
        in_hand_[p] = in_hand_[p] || says.used;
        s.full_tilt = tilt >= 1.0f ? s.full_tilt + dt : 0.0f;
        const float speed = STICK_SPEED * speed_step(c.stick_speed) * (1.0f + 0.7f * std::clamp((s.full_tilt - 0.12f) / 0.3f, 0.0f, 1.0f));
        float dx = x * speed * dt, dy = y * speed * dt * SCREEN_ASPECT;
        bool aimed = false;   // moved on purpose at this step
        if (pad->pressed[nico::Pad::LeftStick] || pad->pressed[nico::Pad::RightStick]) {
            s.aim[0] = s.aim[1] = 0.5f;
            aimed = true;
        }
        float pull_x = 0, pull_y = 0;
        assist(s, seen, dt, tilt, dx, dy, gx, gy, pull_x, pull_y);
        dx += gx + pull_x, dy += gy + pull_y;
        if (dx != 0 || dy != 0) {
            s.aim[0] = std::clamp(s.aim[0] + dx, -reach, 1 + reach);   // the whole picture, the sides of a wide one too
            s.aim[1] = std::clamp(s.aim[1] + dy, 0.0f, 1.0f);
            // (not the gyroscope's drift and tremor while the pad lies on the desk)
            if (tilt > 0 || turned > 0.0005f) aimed = true;
        }
        if (p == 0 && aimed) first_pad_aims_ = i;
        // (player 2's pad takes the gun from their mouse once that has been still for a moment)
        if (p == 1 && aimed && second_mouse && now - gun_moved_[1] > 0.5) second_pad_aims_ = i;
        if (p == 0 ? first_pad_aims_ == i : !second_mouse || second_pad_aims_ == i) {
            at_[p][0] = s.aim[0], at_[p][1] = s.aim[1];
            gun.aims = true;
        } else {   // the mouse aims: the pad's sight waits where the gun points
            s.aim[0] = std::clamp(at_[p][0], -reach, 1 + reach);
            s.aim[1] = std::clamp(at_[p][1], 0.0f, 1.0f);
        }

        bool fire = held(c.pad_fire), reload = held(c.pad_reload);
        if (s.blocked) {
            if (fire || reload) fire = reload = false;
            else s.blocked = false;
        }
        gun.trigger = gun.trigger || fire;
        gun.reload = gun.reload || reload;
        says.fired = fire && !s.fire_was;
        says.reloaded = !says.fired && reload && !s.reload_was;
        s.fire_was = fire, s.reload_was = reload;

        if (went(c.pad_coin)) coin_until_ = now + COIN_HELD;
        if (went(c.pad_start)) {
            if (p == 0 && i == first && !c.pad_player && (seen.playing[0] || seen.going) && !seen.playing[1] && hand() == Hand::Mouse) {
                // Player 1 plays with something else: this pad is somebody
                // else's, who joins, with their sight in the middle
                first_pad_ = says.player = s.player = 1;
                pad_taken_ = true;
                if (first_pad_aims_ == i) first_pad_aims_ = -1;
                second_pad_aims_ = i;
                s.aim[0] = s.aim[1] = at_[1][0] = at_[1][1] = 0.5f;
                d.gun[1].join = true;
            } else {
                // (player 1's: this pad has the gun from now on, not the mouse)
                if (p == 0) first_pad_aims_ = i;
                if (!seen.playing[p]) gun.join = true;
                else says.pauses = true;
            }
        }
        s.pulled_was[0] = pulled[0], s.pulled_was[1] = pulled[1];
    }

    // Each player's keys: four that move the sight (as fast as a pad's
    // stick, and it has the gun until the mouse moves or a pad aims), shoot
    // and reload
    for (int p = 0; p < 2; p++) {
        Guns::Gun& gun = d.gun[p];
        const float kx = float(key_held(p, Controls::AimRight)) - float(key_held(p, Controls::AimLeft));
        const float ky = float(key_held(p, Controls::AimDown)) - float(key_held(p, Controls::AimUp));
        bool fire = key_held(p, Controls::Shoot), reload = key_held(p, Controls::Reload);
        if (keys_blocked_[p]) {
            if (fire || reload) fire = reload = false;
            else keys_blocked_[p] = false;
        }
        if (kx != 0 || ky != 0) {
            const float speed = STICK_SPEED * speed_step(c.stick_speed);
            at_[p][0] = std::clamp(at_[p][0] + kx * speed * dt, -reach, 1 + reach);
            at_[p][1] = std::clamp(at_[p][1] + ky * speed * dt * SCREEN_ASPECT, 0.0f, 1.0f);
            gun.aims = true;
            (p == 0 ? first_pad_aims_ : second_pad_aims_) = KEYS_AIM;
            for (int i = 0; i < nico::Devices::PADS; i++)   // (this player's pads wait where the keys left the sight)
                if (d.pad[i].player == p) pad_[i].aim[0] = at_[p][0], pad_[i].aim[1] = at_[p][1];
        }
        if (kx != 0 || ky != 0 || fire || reload) {
            keys_used_[p] = now;
            if (p == 0) used_[0] += dt;
        }
        gun.trigger = gun.trigger || fire;
        gun.reload = gun.reload || reload;
        in_hand_[p] = in_hand_[p] || now - keys_used_[p] < USED;
    }

    // (credits are shared: a pad's coin goes in the first slot, as the key's)
    d.coin[0] = down('5') || key_held(0, Controls::Coin) || now < coin_until_;
    for (int p = 0; p < 2; p++) {
        d.gun[p].x = at_[p][0], d.gun[p].y = at_[p][1];
        aimed_[p] = aimed_[p] || d.gun[p].aims;
        // (when it last moved, fired or reloaded: a sight left still may be hidden)
        if (d.gun[p].trigger || d.gun[p].reload || std::fabs(at_[p][0] - still_at_[p][0]) > STILL || std::fabs(at_[p][1] - still_at_[p][1]) > STILL) {
            still_at_[p][0] = at_[p][0], still_at_[p][1] = at_[p][1];
            moved_[p] = now;
        }
    }
    return d;
}

std::vector<nico::Sight> Shooters::sights() const {
    std::vector<nico::Sight> out;
    if (!controls.sight) return out;
    const double hide = SIGHT_HIDE[std::clamp(controls.sight_hide, 0, 3)];
    for (int p = 0; p < 2; p++) {
        if (!aimed_[p] || (p == 1 && !in_hand_[1])) continue;
        if (hide > 0 && last_ - moved_[p] > hide) continue;   // left still for so long
        const float x = at_[p][0], y = at_[p][1];
        if (x <= -reach_ || x >= 1 + reach_ || y <= 0 || y >= 1) continue;   // off the picture, or on its very edge
        nico::Sight s;
        s.x = x, s.y = y, s.player = p;
        s.look = nico::Sight::Look(std::clamp(controls.sight_style + 1, int(nico::Sight::RingCross), int(nico::Sight::Picture)));
        s.size = std::clamp(controls.sight_size, 1, 10);
        out.push_back(s);
    }
    return out;
}

}   // namespace nico::gun
