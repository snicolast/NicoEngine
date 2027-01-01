#include "game_table.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace nico {

namespace {

// A pad's vibration as the players set it: off, low, medium (as it starts)
// or high; and the motors in its triggers, at a share of that (Xbox One and
// Series pads)
constexpr float VIBRATION[4] = {0.0f, 0.5f, 0.85f, 1.0f};
constexpr const char* VIBRATION_ID = "pad_vibration";
constexpr const char* TRIGGERS_ID = "pad_trigger_vibration";
// The light guns' force feedback, on or off: set on "Gun test" and kept in the file
constexpr const char* OUTPUTS_ID = "gun_outputs";
constexpr int OUTPUTS_ROW = 1;   // its row on "Gun test", after the players' guns
static_assert(int(PadStyle::Xbox) == NICO_PAD_XBOX && int(PadStyle::PlayStation) == NICO_PAD_PLAYSTATION);

std::string text(const char* s) { return s ? s : ""; }

Setting::Kind kind_of(NicoSettingKind k) {
    switch (k) {
    case NICO_SETTING_CHOICE: return Setting::Kind::Choice;
    case NICO_SETTING_LEVEL: return Setting::Kind::Level;
    case NICO_SETTING_KEY: return Setting::Kind::Key;
    case NICO_SETTING_PAD_INPUT: return Setting::Kind::PadInput;
    default: return Setting::Kind::Switch;
    }
}

// A game's setting as the engine's menus have them
Setting setting_of(const NicoSetting& in) {
    Setting s;
    s.id = text(in.id), s.group = text(in.group), s.label = text(in.label);
    s.kind = kind_of(in.kind);
    s.value = in.value, s.initial = in.initial;
    s.least = in.least, s.most = in.most, s.step = in.step > 0 ? in.step : 1;
    if (s.kind == Setting::Kind::Choice) {
        for (int i = 0; in.choices && i <= in.most; i++) s.choices.push_back(text(in.choices[i]));
        s.least = 0, s.most = int(s.choices.size()) - 1;
    }
    s.fixed = in.fixed != 0;
    s.hint = text(in.hint), s.unit = text(in.unit);
    return s;
}

}   // namespace

GameTable::GameTable(const NicoGame* game) : game_(game) {
    if (uses(NICO_MODULE_LEVER)) lever_seen();   // (its buttons by their names, for the menus, before it starts)
    // (members a game's table has from version 15 on: the engine's own settings
    // as it starts them; one that is no such setting, or a value it does not take, left out)
    if (version() >= 15 && game_->setting_starts)
        for (size_t i = 0; i < game_->setting_start_count; i++) {
            const NicoSettingStart& start = game_->setting_starts[i];
            if (start.id && set_engine(start.id, start.value)) starts_[start.id] = start.value;
        }
}

// (members a game's table has from version 7 on: a table of version 6 ends before them)
lever::Seen GameTable::lever_seen() {
    lever::Seen seen;
    if (version() < 7 || !game_->lever_needs) return seen;
    NicoLeverNeeds needs{};
    needs.wide = 1, needs.travel = 1, needs.aspect = 4.0f / 3.0f;
    game_->lever_needs(&needs);
    seen.wide = needs.wide > 0 ? needs.wide : 1.0f;
    seen.travel = std::max(0.0f, needs.travel);
    seen.aspect = needs.aspect > 0 ? needs.aspect : 4.0f / 3.0f;
    std::vector<std::string> names;
    for (size_t i = 0; i < std::min<size_t>(needs.button_count, NICO_LEVER_BUTTONS); i++) names.push_back(text(needs.button[i]));
    if (names != lever_names_) {   // (named anew only when the names change)
        lever_.name_buttons(names);
        lever_names_ = std::move(names);
    }
    return seen;
}

unsigned GameTable::version() const { return game_ && game_->info ? game_->info->api_version : 0; }

bool GameTable::uses(uint32_t module) const { return game_ && (game_->modules & module) != 0; }

// (a member a game's table has from version 17 on)
void GameTable::experience(int which) const {
    if (version() >= 17 && game_->experience) game_->experience(which);
}

// (members a game's table has from version 20 on)
void GameTable::begin_game() {
    guns_.new_game();
    if (version() >= 20 && game_->begin_game) game_->begin_game();
}

bool GameTable::in_game() const { return version() >= 20 && game_->in_game && game_->in_game() != 0; }

// (a member a game's table has from version 24 on)
bool GameTable::go_home() const { return version() >= 24 && game_->go_home && game_->go_home() != 0; }

// (members a game's table has from version 26 on)
bool GameTable::follows_refreshes() const { return version() >= 26 && game_->by_refresh && game_->refreshed; }
void GameTable::by_refresh(double hz) const {
    if (follows_refreshes()) game_->by_refresh(hz);
}
void GameTable::refreshed() const {
    if (follows_refreshes()) game_->refreshed();
}

// (members a game's table has from version 3 on: a table of version 2 ends before them)
int GameTable::weather() const {
    if (!game_ || version() < 3 || !game_->weather) return NICO_WEATHER_OWN;
    const int w = game_->weather();
    return w >= NICO_WEATHER_SUNNY && w <= NICO_WEATHER_STORM ? w : NICO_WEATHER_OWN;
}

void GameTable::weather_heard(float rain, int strikes, int last_strike) {
    if (!game_ || version() < 3 || !game_->weather_heard) return;
    const NicoWeatherHeard now{rain, strikes, last_strike};
    game_->weather_heard(&now);
}

bool GameTable::start(const std::string& data_dir, const std::string& save_dir, const std::string& pack_dir, std::string& error) {
    if (!game_ || !game_->start) {
        error = "the game gives no way to start it";
        return false;
    }
    data_dir_ = data_dir, save_dir_ = save_dir, pack_dir_ = pack_dir;
    host_ = NicoHost{};
    host_.api_version = NICO_GAME_API_VERSION;
    host_.self = this;
    host_.log = host_log;
    host_.key_down = host_key_down;
    host_.rumble = host_rumble;
    host_.wheel_force = host_wheel_force;
    host_.data_dir = data_dir_.c_str();
    host_.save_dir = save_dir_.c_str();
    host_.pack_dir = pack_dir_.c_str();
    host_.gun_outputs = host_gun_outputs;
    host_.pad_style = host_pad_style;
    host_.touches_on = host_touches_on;
    if (gives_outputs()) {   // (before the game's thread can give a frame)
        const uint32_t have = game_->gun_outputs_have;
        // (from version 28 on: the cabinet's own names of the guns' motors)
        const auto cabinet = [&](int p) { return std::string(version() >= 28 && game_->gun_outputs_recoil[p] ? game_->gun_outputs_recoil[p] : ""); };
        outputs_.game(game_->gun_outputs_game, (have & NICO_OUTPUTS_SHOTS ? gun_outputs::SHOTS : 0u) |
                                                   (have & NICO_OUTPUTS_AMMO ? gun_outputs::AMMO : 0u) |
                                                   (have & NICO_OUTPUTS_CREDITS ? gun_outputs::CREDITS : 0u),
                      cabinet(0), cabinet(1));
    }
    char why[512] = {};
    if (game_->start(&host_, why, sizeof why)) {
        started_ = true;
        apply_outputs();
        return true;
    }
    why[sizeof why - 1] = 0;
    error = why[0] ? why : "the game did not start";
    return false;
}

void GameTable::hold(bool on) {
    if (game_ && game_->hold) game_->hold(on ? 1 : 0);
    holding_ = on;
    if (on) outputs_.held();   // (no recoil or rumble left on while it stands still)
}

bool GameTable::shown() const { return game_ && game_->shown && game_->shown() != 0; }

void GameTable::stop() {
    if (game_ && game_->stop) game_->stop();
    outputs_.end();   // ("mame_stop" to the light guns' programs)
    started_ = false;
    devices_ = nullptr;
}

// (members a game's table has from version 4 on: a table of version 3 ends before them)
bool GameTable::gives_outputs() const {
    return uses(NICO_MODULE_GUN) && version() >= 4 && game_->gun_outputs_game && game_->gun_outputs_game[0];
}

// The light guns' force feedback as the players set it: its server open
// while the game runs (and why not, when it cannot be)
void GameTable::apply_outputs() {
    if (!gives_outputs()) return;
    if (started_ && outputs_on_) {
        if (outputs_.clients() >= 0) return;
        std::string why;
        if (outputs_.open(outputs_port_, why)) {
            outputs_error_.clear();
            printf("[outputs] MAME network outputs on 127.0.0.1:%d (game \"%s\")\n", outputs_port_, outputs_.name().c_str());
        } else {
            outputs_error_ = why;
            printf("[outputs] %s\n", why.c_str());
        }
    } else {
        if (outputs_.clients() >= 0) printf("[outputs] off\n");
        outputs_.close();
        outputs_error_.clear();
    }
}

float GameTable::vibration() const { return VIBRATION[std::clamp(vibration_, 0, 3)]; }

float GameTable::trigger_vibration() const { return vibration() * float(std::clamp(trigger_percent_, 0, 100)) / 100.0f; }

void GameTable::controls(const std::function<bool(int)>* held, const float* pointer, double now) {
    pause_asked_ = false;
    if (!game_) return;
    held_ = held;
    NicoControls c{};
    c.keys_held = held ? 1 : 0;
    const Devices* devices = held ? devices_ : nullptr;   // (behind another window or held: nothing is)
    if (uses(NICO_MODULE_GUN)) {
        c.modules |= NICO_MODULE_GUN;
        NicoGunNeeds needs{};
        if (game_->gun_needs) game_->gun_needs(&needs);
        std::vector<gun::Target> boxes;
        for (size_t i = 0; i < std::min<size_t>(needs.target_count, NICO_TARGETS); i++)
            boxes.push_back({needs.target[i][0], needs.target[i][1], needs.target[i][2], needs.target[i][3]});
        gun::Seen seen;
        for (int p = 0; p < 2; p++) seen.playing[p] = needs.playing[p] != 0;
        seen.going = in_game();
        seen.reach = needs.reach;
        seen.targets = &boxes;
        const gun::Guns& d = guns_.step(held, devices, pointer, mice_given_ ? &mice_ : nullptr, seen, now);
        stepped_ = true;
        for (int p = 0; p < 2; p++) {
            const gun::Guns::Gun& g = d.gun[p];
            NicoGunState& out = c.gun[p];
            out.present = 1;
            out.aim[0] = g.x, out.aim[1] = g.y;
            out.aims = g.aims, out.trigger = g.trigger, out.reload = g.reload, out.join = g.join;
            c.cabinet.coin[p] = d.coin[p], c.cabinet.start[p] = d.start[p];
        }
        c.cabinet.test = d.test, c.cabinet.service = d.service;
        for (const gun::Guns::PadSays& pad : d.pad) pause_asked_ = pause_asked_ || pad.pauses;
        // What a pad feels of its gun: a jolt for each shot and each reload,
        // in the right trigger and the left one where it has motors there
        const float strength = vibration(), triggers = trigger_vibration();
        for (int i = 0; devices_ && strength > 0 && i < Devices::PADS; i++) {
            const gun::Guns::PadSays& pad = d.pad[i];
            if (pad.player < 0) continue;
            if (pad.fired) {
                devices_->rumble(i, strength * 0.5f, strength * 0.85f, 90);
                if (triggers > 0) devices_->rumble_triggers(i, 0.0f, triggers, 90);
            } else if (pad.reloaded) {
                devices_->rumble(i, strength * 0.6f, strength * 0.2f, 70);
                if (triggers > 0) devices_->rumble_triggers(i, triggers * 0.8f, 0.0f, 70);
            }
        }
    }
    if (uses(NICO_MODULE_LEVER)) {
        c.modules |= NICO_MODULE_LEVER;
        const lever::State& d = lever_.step(held, devices, pointer, lever_seen(), now);
        c.lever[0] = d.x * 2.0f - 1.0f, c.lever[1] = d.y * 2.0f - 1.0f;
        for (int b = 0; b < lever::BUTTONS; b++)
            if (d.button[b]) c.lever_buttons |= 1u << b;
        c.lever_coin = d.press_coin, c.lever_start = d.press_start;
        // (the cabinet's own buttons: the keyboard's, or the gun module's when the game has both)
        if (!uses(NICO_MODULE_GUN)) {
            for (int p = 0; p < 2; p++) c.cabinet.coin[p] = d.coin[p], c.cabinet.start[p] = d.start[p];
            c.cabinet.test = d.test, c.cabinet.service = d.service;
        }
        // What the pad that flies feels of the lever's first two buttons: a
        // jolt as each is pressed, in the right trigger for the first and
        // in the left for the second, where it has motors there
        const float strength = vibration(), triggers = trigger_vibration();
        if (devices_ && d.pad >= 0 && strength > 0) {
            if (d.pad_pressed[0]) {
                devices_->rumble(d.pad, strength * 0.2f, strength * 0.5f, 70);
                if (triggers > 0) devices_->rumble_triggers(d.pad, 0.0f, triggers, 90);
            } else if (d.pad_pressed[1]) {
                devices_->rumble(d.pad, strength * 0.35f, 0.0f, 50);
                if (triggers > 0) devices_->rumble_triggers(d.pad, triggers * 0.8f, 0.0f, 70);
            }
        }
    }
    if (uses(NICO_MODULE_PAD)) {
        c.modules |= NICO_MODULE_PAD;
        for (int p = 0; devices && p < NICO_PLAYERS && p < Devices::PADS; p++) {
            const Pad& pad = devices->pad(p);
            if (!pad.connected) continue;
            NicoPadState& out = c.pad[p];
            for (int s = 0; s < 2; s++) out.stick[s][0] = pad.stick[s][0], out.stick[s][1] = pad.stick[s][1], out.trigger[s] = pad.trigger[s];
            for (int b = 0; b < Pad::BUTTONS; b++) {
                if (pad.down[b]) out.down |= 1u << b;
                if (pad.pressed[b]) out.pressed |= 1u << b;
            }
        }
    }
    if (game_->controls) game_->controls(&c);
    held_ = nullptr;
}

int GameTable::menu(const std::function<bool(int)>* held) {
    int pressed = 0;
    if (uses(NICO_MODULE_GUN)) pressed |= guns_.menu(held, held ? devices_ : nullptr, mice_given_ ? &mice_ : nullptr);
    return pressed;
}

void GameTable::mice(const std::vector<Mouse>& all) {
    if (!uses(NICO_MODULE_GUN)) return;
    if (holding_) outputs_.held();   // (the game's frames welcome them while it runs)
    // (a menu over the game: what the mice did there is not the game's)
    if (mice_given_ && !stepped_) guns_.seen(all);
    stepped_ = false;
    mice_ = all;
    mice_given_ = true;
    for (const Mouse& m : mice_) {
        auto was = std::find_if(pick_presses_.begin(), pick_presses_.end(), [&](const auto& p) { return p.first == m.id; });
        if (was == pick_presses_.end()) {
            pick_presses_.push_back({m.id, m.presses});
            continue;
        }
        const bool fired = m.presses > was->second;
        was->second = m.presses;
        if (fired && picking_) pick(m);
    }
}

// "Gun test": a gun fired while the players' guns are picked
void GameTable::pick(const Mouse& m) {
    const int key = gun::mouse_key(m.id);
    if (picking_ == 1) {
        guns_.controls.gun[0] = key, guns_.controls.gun[1] = 0;
        picking_ = 2;
    } else if (picking_ == 2 && key != guns_.controls.gun[0]) {
        guns_.controls.gun[1] = key;
        picking_ = 0;
    }
}

std::vector<std::string> GameTable::pages() const {
    if (!uses(NICO_MODULE_GUN)) return {};
    return {"Gun test"};
}

std::vector<Row> GameTable::rows(int page) const {
    std::vector<Row> out;
    if (page != 0 || !uses(NICO_MODULE_GUN)) return out;
    const gun::Controls& c = guns_.controls;
    const bool picked = c.gun[0] || c.gun[1];
    std::vector<const Mouse*> heard;
    for (const Mouse& m : mice_)
        if (m.heard >= 0) heard.push_back(&m);
    Row guns;
    guns.group = "The players' guns";
    guns.label = "Each player's gun";
    guns.value = picked ? "Picked" : "Automatic";
    guns.hint = picked ? "Enter: pick them again, by firing player 1's gun and then player 2's. Backspace: automatic again"
                       : "Enter: pick them, by firing player 1's gun and then player 2's: each is that player's from then on, "
                         "wherever it is plugged in. Automatic: in a game, the second mouse to fire becomes player 2's gun";
    if (!c.mouse) guns.hint += ". Mouse gun is off: no mouse is read";
    else if (!c.second_mouse) guns.hint += ". Second mouse is off: every mouse and gun moves player 1's sight";
    else if (heard.size() == 1)
        guns.hint += ". Only one has moved so far: two guns that move this same mark reach the game as one (set each as a mouse of its own in its software)";
    out.push_back(guns);
    if (gives_outputs()) {   // (OUTPUTS_ROW)
        Row r;
        r.group = "Recoil and rumble";
        r.label = "Gun outputs";
        r.value = outputs_on_ ? "On" : "Off";
        const std::string port = std::to_string(outputs_port_), game = std::string("game \"") + game_->gun_outputs_game + "\"";
        const int n = outputs_.clients();
        if (!outputs_on_)
            r.hint = "Enter: on, for the recoil and rumble of light guns (GUN4IR, OpenFIRE, Sinden...) through Hook Of The Reaper or QMamehook";
        else if (!outputs_error_.empty())
            r.hint = "Not available: " + outputs_error_ + ". Enter: off";
        else if (n < 0)
            r.hint = "Port " + port + " opens when the game starts, for Hook Of The Reaper or QMamehook (MAME network outputs, " + game + "). Enter: off";
        else if (n == 0)
            r.hint = "Waiting on port " + port + " for Hook Of The Reaper or QMamehook (MAME network outputs, " + game + "). Enter: off";
        else
            r.hint = "Connected: " + std::to_string(n) + (n == 1 ? " program receives" : " programs receive") + " the recoil, hits and lives (" + game +
                     "). Enter: off";
        out.push_back(std::move(r));
    }
    const double newest = heard.empty() ? 0 : (*std::max_element(heard.begin(), heard.end(), [](const Mouse* a, const Mouse* b) { return a->heard < b->heard; }))->heard;
    for (size_t i = 0; i < heard.size(); i++) {
        const Mouse& m = *heard[i];
        const int key = gun::mouse_key(m.id);
        const int player = key == c.gun[0] && c.gun[0] ? 0 : key == c.gun[1] && c.gun[1] ? 1 : guns_.player_of(m.id);
        const bool chosen = (player == 0 && key == c.gun[0]) || (player == 1 && key == c.gun[1]);
        Row r;
        r.group = "Every mouse and light gun (move and fire each: each should move only its own mark)";
        r.label = std::to_string(i + 1) + "   " + (m.name.size() > 40 ? m.name.substr(0, 39) + "..." : m.name);
        r.value = player < 0 ? "No player" : std::string(player ? "Player 2" : "Player 1") + (chosen ? "" : " (auto)");
        r.hint = m.absolute ? "Points at the screen (a light gun)" : "Moves the pointer (a mouse)";
        if (newest - m.heard > 1.0) r.hint += ", idle";
        r.hint += guns_.reloads(m, mice_) ? ": reload held" : "";   // (not a button a player's key has)
        r.meter = Row::Meter::Button;
        r.live = m.left ? 1.0f : 0.0f;
        r.points = true;
        r.at[0] = m.placed ? m.at[0] : -10.0f, r.at[1] = m.placed ? m.at[1] : -10.0f;
        r.mark = player;
        out.push_back(std::move(r));
    }
    if (heard.empty()) {
        Row none;
        none.group = "Every mouse and light gun";
        none.label = "Nothing has moved yet: move a mouse or point a gun at the screen";
        out.push_back(none);
    }
    return out;
}

Prompt GameTable::prompt() const {
    Prompt p;
    if (!picking_ || !uses(NICO_MODULE_GUN)) return p;
    p.on = true;
    p.kicker = "GUN TEST";
    p.step = picking_, p.steps = 2;
    p.title = picking_ == 1 ? "Fire player 1's gun" : "Fire player 2's gun";
    p.action = picking_ == 1 ? "Pull its trigger, wherever it points" : "Now the other gun";
    p.hint = picking_ == 1 ? "Esc: the guns as they were" : "Esc: only one gun; player 2's is then the next other mouse to fire in a game";
    p.choices = {picking_ == 1 ? "Cancel" : "Only one gun"};
    return p;
}

void GameTable::ask(const Ask& what) {
    if (what.page != 0 || !uses(NICO_MODULE_GUN)) return;
    gun::Controls& c = guns_.controls;
    if (picking_) {   // (the window's one choice, or Esc: the same)
        if (what.what != Ask::What::Choose && what.what != Ask::What::Stop) return;
        if (picking_ == 1) c.gun[0] = picked_before_[0], c.gun[1] = picked_before_[1];
        else c.gun[1] = 0;
        picking_ = 0;
        return;
    }
    if (what.row == OUTPUTS_ROW && gives_outputs()) {
        if (what.what == Ask::What::Change) outputs_on_ = !outputs_on_;
        else if (what.what == Ask::What::Clear) outputs_on_ = 0;
        apply_outputs();
        return;
    }
    if (what.row != 0) return;
    if (what.what == Ask::What::Change) {
        picked_before_[0] = c.gun[0], picked_before_[1] = c.gun[1];
        picking_ = 1;
        // (the presses so far are not shots)
        pick_presses_.clear();
        for (const Mouse& m : mice_) pick_presses_.push_back({m.id, m.presses});
    } else if (what.what == Ask::What::Clear) {
        c.gun[0] = c.gun[1] = 0;
    }
}

std::vector<std::string> GameTable::keys() const {
    std::vector<std::string> out;
    if (uses(NICO_MODULE_GUN)) out = guns_.lines();
    if (uses(NICO_MODULE_LEVER))
        for (std::string& line : lever_.lines()) out.push_back(std::move(line));
    if (game_ && game_->key_help) {
        const char* lines[64] = {};
        const size_t n = std::min<size_t>(game_->key_help(lines, 64), 64);
        for (size_t i = 0; i < n; i++)
            if (lines[i]) out.push_back(lines[i]);
    }
    return out;
}

std::vector<Setting> GameTable::settings() const {
    std::vector<Setting> out;
    if (game_ && game_->setting_count && game_->setting)
        for (size_t i = 0, n = game_->setting_count(); i < n; i++) {
            NicoSetting s{};
            if (game_->setting(i, &s) && s.id) out.push_back(setting_of(s));
        }
    if (!vibrates()) return out;
    const size_t own = out.size();
    // The modules' pages, a pad's vibration and its triggers' first on its own
    Setting vibration;
    vibration.id = VIBRATION_ID, vibration.group = "Pad", vibration.label = "Vibration", vibration.kind = Setting::Kind::Choice;
    vibration.choices = {"Off", "Low", "Medium", "High"};
    vibration.value = vibration_, vibration.initial = 2, vibration.most = 3;
    vibration.hint = uses(NICO_MODULE_GUN) ? "Each shot and each reload, and a jolt when the player is hit"
                                           : "What the lever feels, and a jolt at each press of its first two buttons";
    Setting triggers;
    triggers.id = TRIGGERS_ID, triggers.group = "Pad", triggers.label = "Trigger vibration", triggers.kind = Setting::Kind::Level;
    triggers.value = trigger_percent_, triggers.initial = 100, triggers.least = 0, triggers.most = 100, triggers.step = 10, triggers.unit = "%";
    triggers.hint = "The motors in the triggers of Xbox One and Series pads, at a share of the vibration's strength";
    std::vector<Setting> modules;
    if (uses(NICO_MODULE_GUN)) modules = guns_.settings();
    if (uses(NICO_MODULE_LEVER))
        for (Setting& s : lever_.settings())
            if (std::none_of(modules.begin(), modules.end(), [&](const Setting& m) { return m.id == s.id; })) modules.push_back(std::move(s));
    bool placed = false;
    for (Setting& s : modules) {
        if (!placed && s.group == "Pad") out.push_back(vibration), out.push_back(triggers), placed = true;
        out.push_back(std::move(s));
    }
    if (!placed) out.push_back(vibration), out.push_back(triggers);
    if (gives_outputs()) {   // (set on "Gun test")
        Setting outputs;
        outputs.id = OUTPUTS_ID, outputs.group = "Gun test", outputs.label = "Gun outputs", outputs.kind = Setting::Kind::Kept;
        outputs.value = outputs_on_, outputs.initial = 0;
        out.push_back(outputs);
    }
    // (their first values: the engine's own, or the game's start of them)
    for (size_t i = own; i < out.size(); i++)
        if (const auto start = starts_.find(out[i].id); start != starts_.end()) out[i].initial = start->second;
    return out;
}

bool GameTable::set(const std::string& id, int value) {
    return set_engine(id, value) || (game_ && game_->set && game_->set(id.c_str(), value) != 0);
}

bool GameTable::set_engine(const std::string& id, int value) {
    if (vibrates()) {
        if (id == VIBRATION_ID) {
            if (value < 0 || value > 3) return false;
            vibration_ = value;
            return true;
        }
        if (id == TRIGGERS_ID) {
            if (value < 0 || value > 100 || value % 10) return false;
            trigger_percent_ = value;
            return true;
        }
    }
    if (uses(NICO_MODULE_LEVER) && lever_.set(id, value)) return true;
    if (uses(NICO_MODULE_GUN)) {
        if (id == OUTPUTS_ID && gives_outputs()) {
            if (value < 0 || value > 1) return false;
            outputs_on_ = value;
            apply_outputs();
            return true;
        }
        if (guns_.set(id, value)) return true;
    }
    return false;
}

std::vector<Sight> GameTable::sights() const { return uses(NICO_MODULE_GUN) ? guns_.sights() : std::vector<Sight>{}; }

std::vector<GameTable::Switch> GameTable::switches() const {
    std::vector<Switch> out;
    if (!game_ || !game_->switch_count || !game_->get_switch) return out;
    for (size_t i = 0, n = game_->switch_count(); i < n; i++) {
        NicoSwitch s{};
        if (game_->get_switch(i, &s) && s.name) out.push_back({s.name, text(s.about), s.value});
    }
    return out;
}

bool GameTable::set_switch(const std::string& name, int value) {
    return game_ && game_->set_switch && game_->set_switch(name.c_str(), value) != 0;
}

void GameTable::host_log(void* self, const char* line) {
    auto* t = static_cast<GameTable*>(self);
    const std::string s = text(line);
    printf("%s\n", s.c_str());
    t->log_.push_back(s);
    if (t->log_.size() > 400) t->log_.erase(t->log_.begin(), t->log_.begin() + 100);
}

int GameTable::host_key_down(void* self, int vk) {
    const auto* t = static_cast<const GameTable*>(self);
    return t->held_ && (*t->held_)(vk) ? 1 : 0;
}

// A player who is hit: the pads in that player's hands shake (not one left
// on the table), as strongly as the players set it, both triggers too. With
// the lever, what it feels: the pad that flies, player 0's
void GameTable::host_rumble(void* self, int player, float low, float high, float seconds) {
    auto* t = static_cast<GameTable*>(self);
    const float strength = t->vibration(), triggers = t->trigger_vibration() * std::clamp(std::max(low, high), 0.0f, 1.0f);
    if (!t->devices_ || strength <= 0 || seconds <= 0) return;
    const int ms = int(seconds * 1000.0f + 0.5f);
    const gun::Guns& d = t->guns_.last();
    for (int i = 0; i < Devices::PADS; i++) {
        const bool theirs = t->uses(NICO_MODULE_GUN)     ? d.pad[i].player == player && d.pad[i].used
                            : t->uses(NICO_MODULE_LEVER) ? player == 0 && i == t->lever_.last().pad   // (the pad that flies)
                                                         : i == player && t->devices_->pad(i).connected;
        if (!theirs) continue;
        t->devices_->rumble(i, std::clamp(low, 0.0f, 1.0f) * strength, std::clamp(high, 0.0f, 1.0f) * strength, ms);
        if (triggers > 0) t->devices_->rumble_triggers(i, triggers, triggers, ms);
    }
}

// (no wheel module yet: a game played with one is still the engine's own code)
void GameTable::host_wheel_force(void*, float, float, float) {}

// How a pad's buttons are named now: as the program set it (settings.h)
int GameTable::host_pad_style(void*) { return int(pad_style()); }
uint32_t GameTable::host_touches_on(void*) { return touches_on(); }

// One of the game's frames, on its own thread: what it shows of its players
// for the light guns' force feedback (not read while it is off)
void GameTable::host_gun_outputs(void* self, const NicoGunOutputs* now) {
    auto* t = static_cast<GameTable*>(self);
    if (!now || !t->gives_outputs()) return;
    gun_outputs::Players p;
    for (int i = 0; i < 2; i++) {
        p.status[i] = now->status[i], p.lives[i] = now->lives[i];
        p.shots[i] = now->shots[i], p.ammo[i] = now->ammo[i];
        p.lamp[i] = now->lamp[i] != 0;
    }
    p.credits = now->credits;
    if (now->jumped) t->outputs_.rebase();
    t->outputs_.frame(p, ++t->outputs_frames_);
}

}   // namespace nico
