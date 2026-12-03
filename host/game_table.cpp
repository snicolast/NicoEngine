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

GameTable::GameTable(const NicoGame* game) : game_(game) {}

unsigned GameTable::version() const { return game_ && game_->info ? game_->info->api_version : 0; }

bool GameTable::uses(uint32_t module) const { return game_ && (game_->modules & module) != 0; }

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
    char why[512] = {};
    if (game_->start(&host_, why, sizeof why)) return true;
    why[sizeof why - 1] = 0;
    error = why[0] ? why : "the game did not start";
    return false;
}

void GameTable::hold(bool on) {
    if (game_ && game_->hold) game_->hold(on ? 1 : 0);
}

bool GameTable::shown() const { return game_ && game_->shown && game_->shown() != 0; }

void GameTable::stop() {
    if (game_ && game_->stop) game_->stop();
    devices_ = nullptr;
}

float GameTable::vibration() const { return VIBRATION[std::clamp(vibration_, 0, 3)]; }

float GameTable::trigger_vibration() const { return vibration() * float(std::clamp(trigger_percent_, 0, 100)) / 100.0f; }

void GameTable::controls(const std::function<bool(int)>* held, const float* pointer, double now) {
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
        seen.reach = needs.reach;
        seen.targets = &boxes;
        const gun::Guns& d = guns_.step(held, devices, pointer, seen, now);
        for (int p = 0; p < 2; p++) {
            const gun::Guns::Gun& g = d.gun[p];
            NicoGunState& out = c.gun[p];
            out.present = 1;
            out.aim[0] = g.x, out.aim[1] = g.y;
            out.aims = g.aims, out.trigger = g.trigger, out.reload = g.reload, out.join = g.join;
            c.cabinet.coin[p] = d.coin[p], c.cabinet.start[p] = d.start[p];
        }
        c.cabinet.test = d.test, c.cabinet.service = d.service;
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

std::vector<std::string> GameTable::keys() const {
    std::vector<std::string> out;
    if (uses(NICO_MODULE_GUN)) out = guns_.lines();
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
    if (!uses(NICO_MODULE_GUN)) return out;
    // The guns' pages, a pad's vibration and its triggers' first on its own
    Setting vibration;
    vibration.id = VIBRATION_ID, vibration.group = "Pad", vibration.label = "Vibration", vibration.kind = Setting::Kind::Choice;
    vibration.choices = {"Off", "Low", "Medium", "High"};
    vibration.value = vibration_, vibration.initial = 2, vibration.most = 3;
    vibration.hint = "Each shot and each reload, and a jolt when the player is hit";
    Setting triggers;
    triggers.id = TRIGGERS_ID, triggers.group = "Pad", triggers.label = "Trigger vibration", triggers.kind = Setting::Kind::Level;
    triggers.value = trigger_percent_, triggers.initial = 100, triggers.least = 0, triggers.most = 100, triggers.step = 10, triggers.unit = "%";
    triggers.hint = "The motors in the triggers of Xbox One and Series pads, at a share of the vibration's strength";
    bool placed = false;
    for (Setting& s : guns_.settings()) {
        if (!placed && s.group == "Pad") out.push_back(vibration), out.push_back(triggers), placed = true;
        out.push_back(std::move(s));
    }
    if (!placed) out.push_back(vibration), out.push_back(triggers);
    return out;
}

bool GameTable::set(const std::string& id, int value) {
    if (uses(NICO_MODULE_GUN)) {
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
        if (guns_.set(id, value)) return true;
    }
    return game_ && game_->set && game_->set(id.c_str(), value) != 0;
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
// on the table), as strongly as the players set it, both triggers too
void GameTable::host_rumble(void* self, int player, float low, float high, float seconds) {
    auto* t = static_cast<GameTable*>(self);
    const float strength = t->vibration(), triggers = t->trigger_vibration() * std::clamp(std::max(low, high), 0.0f, 1.0f);
    if (!t->devices_ || strength <= 0 || seconds <= 0) return;
    const int ms = int(seconds * 1000.0f + 0.5f);
    const gun::Guns& d = t->guns_.last();
    for (int i = 0; i < Devices::PADS; i++) {
        const bool theirs = t->uses(NICO_MODULE_GUN) ? d.pad[i].player == player && d.pad[i].used : i == player && t->devices_->pad(i).connected;
        if (!theirs) continue;
        t->devices_->rumble(i, std::clamp(low, 0.0f, 1.0f) * strength, std::clamp(high, 0.0f, 1.0f) * strength, ms);
        if (triggers > 0) t->devices_->rumble_triggers(i, triggers, triggers, ms);
    }
}

// (no wheel module yet: a game played with one is still the engine's own code)
void GameTable::host_wheel_force(void*, float, float, float) {}

}   // namespace nico
