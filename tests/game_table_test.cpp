// The engine's host of a game's table (host/game_table.h): a game made up
// here gives its table as a real one would (api/nico_game_api.h), and what
// it is given back is checked: its settings and the gun module's on the
// menu, its controls from the keys, the mouse and a pad, the pads that shake
// for a player who is hit, its switches, the light guns' force feedback.
// No window, no board, no game.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "game_table.h"

static int g_failed = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                   \
        }                                                                 \
    } while (0)

using nico::GameTable;
using nico::Setting;

namespace {

constexpr int MOUSE_LEFT = 0x01, KEY_F2_TEST = 0x71;

// ---- The game made up for the test ----------------------------------------
struct Made {
    const NicoHost* host = nullptr;
    std::string data_dir;
    bool started = false, stopped = false, fail = false;
    int held = -1;
    int volume = 5, sky = 1;
    int controls_calls = 0, needs_calls = 0;
    NicoControls last{};
    bool space_down = false;   // what the host said of the space bar, in controls
    bool hit = false;          // player 1 is hit at the next controls
    int fast = 0;              // a switch
    int weather = NICO_WEATHER_RAIN;   // the one it asks for
    NicoWeatherHeard heard{};          // what it heard of it
} g;

const NicoGameInfo INFO = {NICO_GAME_API_VERSION, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
const char* const SKIES[] = {"Original", "Procedural"};

int made_start(const NicoHost* host, char* error, size_t size) {
    if (g.fail) {
        snprintf(error, size, "no crom.bin in %s", host->data_dir);
        return 0;
    }
    g.host = host, g.data_dir = host->data_dir, g.started = true;
    host->log(host->self, "Made Up: started");
    return 1;
}
void made_hold(int on) { g.held = on; }
int made_shown(void) { return g.started ? 1 : 0; }
void made_stop(void) { g.stopped = true; }
void made_controls(const NicoControls* now) {
    g.controls_calls++;
    g.last = *now;
    g.space_down = g.host && g.host->key_down(g.host->self, ' ') != 0;
    if (g.hit && g.host) g.host->rumble(g.host->self, 0, 0.9f, 0.7f, 0.32f), g.hit = false;
}
void made_needs(NicoGunNeeds* out) {
    g.needs_calls++;
    out->playing[0] = 1;
    out->reach = 0.1f;
    out->target_count = 1;
    out->target[0][0] = 0.4f, out->target[0][1] = 0.4f, out->target[0][2] = 0.6f, out->target[0][3] = 0.6f;
}
size_t made_keys(const char** lines, size_t most) {
    if (most > 0) lines[0] = "Made Up: the joystick is not this game's";
    return 1;
}
size_t made_setting_count(void) { return 2; }
int made_setting(size_t i, NicoSetting* out) {
    if (i == 0) {
        *out = NicoSetting{"volume", "Sound", "Sound", NICO_SETTING_LEVEL, g.volume, 0, 10, 1, nullptr, 5, 0, "As loud as the cabinet at 5", ""};
        return 1;
    }
    if (i == 1) {
        *out = NicoSetting{"sky", "Effects", "Sky", NICO_SETTING_CHOICE, g.sky, 0, 1, 1, SKIES, 1, 0, "Drawn anew, or the cabinet's", nullptr};
        return 1;
    }
    return 0;
}
int made_set(const char* id, int value) {
    if (!strcmp(id, "volume") && value >= 0 && value <= 10) return g.volume = value, 1;
    if (!strcmp(id, "sky") && (value == 0 || value == 1)) return g.sky = value, 1;
    return 0;
}
size_t made_switch_count(void) { return 1; }
int made_get_switch(size_t i, NicoSwitch* out) {
    if (i != 0) return 0;
    *out = NicoSwitch{"MADE_FAST", "the game at full speed", g.fast};
    return 1;
}
int made_set_switch(const char* name, int value) { return !strcmp(name, "MADE_FAST") ? (g.fast = value, 1) : 0; }
int made_weather(void) { return g.weather; }
void made_weather_heard(const NicoWeatherHeard* now) { g.heard = *now; }

const NicoGame GAME = {&INFO,         made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                       made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                       made_weather,  made_weather_heard, nullptr, 0};
// The same game written for version 2: its table ends before the weather
const NicoGameInfo OLD_INFO = {2, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
const NicoGame OLD_GAME = {&OLD_INFO,     made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                           made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                           made_weather,  made_weather_heard, nullptr, 0};
// ... and one that gives the light guns' force feedback (version 4): its
// shots counted, by the name "madeup"
const NicoGame OUT_GAME = {&INFO,         made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                           made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                           made_weather,  made_weather_heard, "madeup", NICO_OUTPUTS_SHOTS};

// ... and one played with a lever (version 7): two buttons of its own, a view
// half as wide again as its screen, the lever's travel taking its sight
// over 1 / 1.2 of it (as Star Wars Trilogy's)
int lever_needs_calls = 0;
void made_lever_needs(NicoLeverNeeds* out) {
    lever_needs_calls++;
    out->wide = 1.5f, out->travel = 1.2f, out->aspect = 496.0f / 384.0f;
    out->button_count = 2;
    out->button[0] = "Trigger", out->button[1] = "Thumb";
}
const NicoGame LEVER_GAME = {&INFO,      made_start, made_hold, made_shown, made_stop, NICO_MODULE_LEVER, made_controls, nullptr,
                             made_keys,  made_setting_count, made_setting, made_set, nullptr, nullptr, nullptr, nullptr,
                             nullptr,    nullptr, nullptr, 0, nullptr, nullptr, 0, made_lever_needs};
// The same written for version 6: no lever_needs read (its table ends before it)
const NicoGameInfo SIX_INFO = {6, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
const NicoGame LEVER_SIX = {&SIX_INFO,  made_start, made_hold, made_shown, made_stop, NICO_MODULE_LEVER, made_controls, nullptr,
                            made_keys,  made_setting_count, made_setting, made_set, nullptr, nullptr, nullptr, nullptr,
                            nullptr,    nullptr, nullptr, 0, nullptr, nullptr, 0, made_lever_needs};

// ... and one that starts some of the engine's settings otherwise (version
// 15): its crosshair Off, a pad's vibration Low, and two it cannot have (no
// such setting; a value the crosshair does not take), left out
const NicoSettingStart STARTS[] = {{"sight", 0}, {"pad_vibration", 1}, {"no_such_setting", 3}, {"sight_size", 99}, {nullptr, 1}};
const NicoGame STARTS_GAME = {&INFO,         made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                              made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                              made_weather,  made_weather_heard, nullptr, 0, nullptr, nullptr, 0, nullptr, 0, STARTS, 5};
// The same written for version 14: its table ends before the starts
const NicoGameInfo FOURTEEN_INFO = {14, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
const NicoGame STARTS_FOURTEEN = {&FOURTEEN_INFO, made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                                  made_keys,      made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                                  made_weather,   made_weather_heard, nullptr, 0, nullptr, nullptr, 0, nullptr, 0, STARTS, 5};

// ... and one told how it is played (version 17), and the same of version 16
int experience_told = -1;
void made_experience(int which) { experience_told = which; }
const NicoGame PLAYED_GAME = {&INFO,         made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                              made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                              made_weather,  made_weather_heard, nullptr, 0, nullptr, nullptr, 0, nullptr, 0, nullptr, 0, made_experience};
const NicoGameInfo SIXTEEN_INFO = {16, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
const NicoGame PLAYED_SIXTEEN = {&SIXTEEN_INFO, made_start, made_hold,          made_shown,   made_stop,       NICO_MODULE_GUN, made_controls, made_needs,
                                 made_keys,     made_setting_count, made_setting, made_set, made_switch_count, made_get_switch, made_set_switch, nullptr,
                                 made_weather,  made_weather_heard, nullptr, 0, nullptr, nullptr, 0, nullptr, 0, nullptr, 0, made_experience};

// ---- The devices: pads made up by hand, and what shook ---------------------
class Pads final : public nico::Devices {
public:
    nico::Pad pads[PADS];
    struct Shake {
        int pad;
        float low, high;
        int ms;
    };
    std::vector<Shake> shook, triggers;   // (a trigger's: left as low, right as high)
    const nico::Pad& pad(int i) const override { return pads[i]; }
    void rumble(int pad, float low, float high, int ms) override { shook.push_back({pad, low, high, ms}); }
    void rumble_triggers(int pad, float left, float right, int ms) override { triggers.push_back({pad, left, right, ms}); }
    bool joysticks(nico::Joysticks*) override { return false; }
};

const Setting* find(const std::vector<Setting>& all, const std::string& id) {
    for (const Setting& s : all)
        if (s.id == id) return &s;
    return nullptr;
}

void test_life() {
    g = Made{};
    GameTable t(&GAME);
    CHECK(t.version() == NICO_GAME_API_VERSION && t.uses(NICO_MODULE_GUN) && !t.uses(NICO_MODULE_WHEEL));
    std::string error;
    g.fail = true;
    CHECK(!t.start("D:/made/data", "save", "", error) && error == "no crom.bin in D:/made/data" && !g.started);
    g.fail = false;
    CHECK(t.start("D:/made/data", "save", "", error) && g.started && g.data_dir == "D:/made/data");
    CHECK(g.host && g.host->api_version == NICO_GAME_API_VERSION && !strcmp(g.host->save_dir, "save") && !strcmp(g.host->pack_dir, ""));
    // How a pad's buttons are named, as the program sets it (version 5)
    CHECK(g.host->pad_style && g.host->pad_style(g.host->self) == NICO_PAD_XBOX);
    nico::set_pad_style(nico::PadStyle::PlayStation);
    CHECK(g.host->pad_style(g.host->self) == NICO_PAD_PLAYSTATION);
    nico::set_pad_style(nico::PadStyle::Xbox);
    // Which of its touches the player has on, as the program sets it (version 10)
    CHECK(g.host->touches_on && g.host->touches_on(g.host->self) == 0);
    nico::set_touches_on(NICO_TOUCH_EXPLOSIONS);
    CHECK(g.host->touches_on(g.host->self) == NICO_TOUCH_EXPLOSIONS);
    nico::set_touches_on(0);
    CHECK(!t.log().empty() && t.log().back() == "Made Up: started");
    CHECK(t.shown());
    t.hold(true);
    CHECK(g.held == 1);
    t.hold(false);
    CHECK(g.held == 0);
    t.stop();
    CHECK(g.stopped);

    // A table with nothing in it: nothing breaks
    const NicoGame empty{};
    GameTable none(&empty);
    CHECK(!none.start("d", "s", "", error) && !error.empty());
    none.controls(nullptr, nullptr, 1.0);
    CHECK(none.settings().empty() && none.keys().empty() && none.sights().empty() && none.switches().empty() && !none.set("volume", 3));
    GameTable nothing(nullptr);
    CHECK(nothing.version() == 0 && !nothing.shown());
}

void test_settings() {
    g = Made{};
    GameTable t(&GAME);
    const std::vector<Setting> all = t.settings();
    // The game's own, as its table gives them
    const Setting* volume = find(all, "volume");
    CHECK(volume && volume->kind == Setting::Kind::Level && volume->group == "Sound" && volume->value == 5 && volume->initial == 5 &&
          volume->least == 0 && volume->most == 10 && volume->hint == "As loud as the cabinet at 5" && volume->unit.empty());
    const Setting* sky = find(all, "sky");
    CHECK(sky && sky->kind == Setting::Kind::Choice && sky->choices.size() == 2 && sky->choices[1] == "Procedural" && sky->takes(1) && !sky->takes(2));
    // ...the gun module's, and a pad's vibration first on its page
    size_t vibration = all.size(), first_pad = all.size(), guns = 0;
    std::set<std::string> ids;
    for (size_t i = 0; i < all.size(); i++) {
        CHECK(ids.insert(all[i].id).second);
        if (all[i].id == "pad_vibration") vibration = i;
        if (all[i].group == "Pad" && first_pad == all.size()) first_pad = i;
        if (all[i].id != "volume" && all[i].id != "sky") guns++;
    }
    CHECK(vibration < all.size() && vibration == first_pad && all[vibration].value == 2 && all[vibration].choices.size() == 4);
    // ... and its triggers' next to it
    CHECK(vibration + 1 < all.size() && all[vibration + 1].id == "pad_trigger_vibration" && all[vibration + 1].kind == Setting::Kind::Level &&
          all[vibration + 1].value == 100 && all[vibration + 1].most == 100 && all[vibration + 1].unit == "%");
    CHECK(t.set("pad_trigger_vibration", 50) && find(t.settings(), "pad_trigger_vibration")->value == 50);
    CHECK(!t.set("pad_trigger_vibration", 55) && !t.set("pad_trigger_vibration", 110) && !t.set("pad_trigger_vibration", -10));
    CHECK(guns > 5);
    // Set: the game's to the game, the module's and the vibration not
    CHECK(t.set("volume", 8) && g.volume == 8);
    CHECK(!t.set("volume", 11) && g.volume == 8);
    CHECK(t.set("pad_vibration", 0) && find(t.settings(), "pad_vibration")->value == 0);
    CHECK(!t.set("pad_vibration", 4));
    std::string gun_id;
    for (const Setting& s : all)
        if (s.id != "volume" && s.id != "sky" && s.id != "pad_vibration" && s.id != "pad_trigger_vibration" && s.kind == Setting::Kind::Level) gun_id = s.id;
    CHECK(!gun_id.empty());
    const Setting* before = find(all, gun_id);
    CHECK(before && t.set(gun_id, before->least) && find(t.settings(), gun_id)->value == before->least);
    CHECK(!t.set("no_such_setting", 1));
    // The keys: the module's lines, then the game's own
    const std::vector<std::string> keys = t.keys();
    CHECK(keys.size() > 1 && keys.back() == "Made Up: the joystick is not this game's");
    // The switches
    const std::vector<GameTable::Switch> sw = t.switches();
    CHECK(sw.size() == 1 && sw[0].name == "MADE_FAST" && sw[0].about == "the game at full speed" && sw[0].value == 0);
    CHECK(t.set_switch("MADE_FAST", 1) && g.fast == 1 && t.switches()[0].value == 1);
    CHECK(!t.set_switch("MADE_SLOW", 1));
}

void test_starts() {
    g = Made{};
    const std::vector<Setting> plain = GameTable(&GAME).settings();
    const Setting* sight = find(plain, "sight");
    const Setting* size = find(plain, "sight_size");
    CHECK(sight && sight->value != 0 && sight->initial == sight->value && size && !size->takes(99));
    // Its starts: the values the settings have, and their first ones
    GameTable t(&STARTS_GAME);
    std::vector<Setting> all = t.settings();
    CHECK(find(all, "sight")->value == 0 && find(all, "sight")->initial == 0);
    CHECK(find(all, "pad_vibration")->value == 1 && find(all, "pad_vibration")->initial == 1);
    // ... those it cannot have, left out
    CHECK(find(all, "sight_size")->value == size->value && find(all, "sight_size")->initial == size->initial && !find(all, "no_such_setting"));
    // ... the game's own as they were
    CHECK(find(all, "volume")->initial == 5);
    // ... and what the player sets (the settings' file) still wins
    CHECK(t.set("sight", sight->value) && find(t.settings(), "sight")->value == sight->value && find(t.settings(), "sight")->initial == 0);
    // A table of version 14: no starts read
    GameTable old(&STARTS_FOURTEEN);
    all = old.settings();
    CHECK(find(all, "sight")->value == sight->value && find(all, "sight")->initial == sight->initial && find(all, "pad_vibration")->initial == 2);
}

void test_controls() {
    g = Made{};
    GameTable t(&GAME);
    std::string error;
    CHECK(t.start("data", "save", "", error));
    Pads pads;
    t.devices(&pads);
    std::set<int> down;
    const std::function<bool(int)> held = [&](int vk) { return down.count(vk) != 0; };
    double now = 10;

    // The cabinet's buttons, as the keys are; the game asked what it needs first
    down = {'5', '2', ' '};
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.controls_calls == 1 && g.needs_calls == 1);
    CHECK(g.last.modules == NICO_MODULE_GUN && g.last.keys_held == 1);
    CHECK(g.last.cabinet.coin[0] && !g.last.cabinet.coin[1] && !g.last.cabinet.start[0] && g.last.cabinet.start[1] && !g.last.cabinet.test);
    CHECK(g.space_down);   // (the host tells the keys while the controls are given)
    CHECK(g.last.gun[0].present && g.last.gun[1].present);

    // The mouse aims player 1's gun and its button fires
    down = {MOUSE_LEFT};
    const float at[2] = {0.25f, 0.75f};
    t.controls(&held, at, now += 1.0 / 60);
    CHECK(g.last.gun[0].aims && g.last.gun[0].trigger && std::fabs(g.last.gun[0].aim[0] - 0.25f) < 1e-4f && std::fabs(g.last.gun[0].aim[1] - 0.75f) < 1e-4f);
    CHECK(!g.space_down);
    CHECK(!t.sights().empty());

    // Held (the window behind another): nothing is, and the keys are not told
    t.controls(nullptr, nullptr, now += 1.0 / 60);
    CHECK(g.last.keys_held == 0 && !g.last.gun[0].trigger && !g.last.cabinet.coin[0] && !g.space_down);

    // A pad that fires shakes; then its player is hit, and only the pads in that player's hands shake
    down.clear();
    pads.pads[0].connected = true;
    pads.pads[1].connected = true;   // (player 2's, never touched)
    t.controls(&held, nullptr, now += 1.0 / 60);
    pads.pads[0].trigger[1] = 1.0f;
    pads.shook.clear();
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.last.gun[0].trigger && !pads.shook.empty() && pads.shook[0].pad == 0);   // (the shot's jolt, at medium)
    // (and the right trigger's)
    CHECK(pads.triggers.size() == 1 && pads.triggers[0].pad == 0 && pads.triggers[0].low == 0 && std::fabs(pads.triggers[0].high - 0.85f) < 1e-4f);
    pads.pads[0].trigger[1] = 0.0f;
    // START, its player in the game: the pause is asked for once, not to join; a player out of it joins
    pads.pads[0].pressed[nico::Pad::Start] = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(t.pause_asked() && !g.last.gun[0].join);
    t.controls(nullptr, nullptr, now += 1.0 / 60);
    CHECK(!t.pause_asked());
    pads.pads[0].pressed[nico::Pad::Start] = false;
    pads.pads[1].pressed[nico::Pad::Start] = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(!t.pause_asked() && g.last.gun[1].join);
    pads.pads[1].pressed[nico::Pad::Start] = false;
    pads.shook.clear(), pads.triggers.clear();
    g.hit = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(pads.shook.size() == 1 && pads.shook[0].pad == 0 && pads.shook[0].ms == 320 && std::fabs(pads.shook[0].low - 0.9f * 0.85f) < 1e-4f);
    CHECK(pads.triggers.size() == 1 && std::fabs(pads.triggers[0].low - 0.9f * 0.85f) < 1e-4f && std::fabs(pads.triggers[0].high - 0.9f * 0.85f) < 1e-4f);
    // The triggers' motors at none: the shots shake the pad, not its triggers
    CHECK(t.set("pad_trigger_vibration", 0));
    pads.shook.clear(), pads.triggers.clear();
    pads.pads[0].trigger[1] = 1.0f;
    t.controls(&held, nullptr, now += 1.0 / 60);
    pads.pads[0].trigger[1] = 0.0f;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(!pads.shook.empty() && pads.triggers.empty());
    // ...not at all with the vibration off
    CHECK(t.set("pad_vibration", 0));
    pads.shook.clear();
    g.hit = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(pads.shook.empty());
    t.stop();
}

// A game played with the lever: its buttons named as it names them, its
// settings beside the game's own, where the lever is held, its buttons and
// the cabinet's, a pad's jolts and what the lever feels
void test_lever() {
    g = Made{};
    lever_needs_calls = 0;
    GameTable t(&LEVER_GAME);
    CHECK(lever_needs_calls == 1);   // (named before it starts: the menus list them)
    const std::vector<Setting> all = t.settings();
    CHECK(find(all, "volume") && find(all, "key_fire") && find(all, "key_second") && !find(all, "key_event") && find(all, "mouse_aim"));
    CHECK(find(all, "key_fire")->label == "Trigger" && find(all, "pad_second")->label == "Thumb");
    CHECK(find(all, "pad_vibration") && find(all, "pad_trigger_vibration") && !find(all, "gun_outputs"));
    CHECK(t.pages().empty() && t.sights().empty() && !t.confine_pointer());
    // (the Pad page: the vibration first)
    size_t vib = 0, sticks = 0;
    for (size_t i = 0; i < all.size(); i++) {
        if (all[i].id == "pad_vibration") vib = i;
        if (all[i].id == "pad_sticks") sticks = i;
    }
    CHECK(vib && vib < sticks);
    CHECK(t.set("key_fire", 'F') && t.set("pad_vibration", 3) && !t.set("pad_vibration", 4) && t.set("volume", 7) && g.volume == 7);
    bool fire_line = false;
    for (const std::string& line : t.keys()) fire_line = fire_line || line.find("F: Trigger") != std::string::npos;
    CHECK(fire_line);

    std::string error;
    CHECK(t.start("data", "save", "", error));
    Pads pads;
    t.devices(&pads);
    std::set<int> down;
    const std::function<bool(int)> held = [&](int vk) { return down.count(vk) != 0; };
    double now = 10;
    down = {'5', 'F', 0x11, KEY_F2_TEST};
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.last.modules == NICO_MODULE_LEVER && g.last.lever_buttons == 3u && g.last.cabinet.coin[0] && g.last.cabinet.test);
    CHECK(g.last.lever[0] == 0.0f && g.last.lever[1] == 0.0f && !g.last.gun[0].present);
    // The mouse: the lever where the sight meets it, in a view 1.5 times as wide
    down = {MOUSE_LEFT};
    const float at[2] = {1.0f, 0.75f};
    t.controls(&held, at, now += 1.0 / 60);
    CHECK(std::fabs(g.last.lever[0] - (0.9f * 2 - 1)) < 1e-4f && std::fabs(g.last.lever[1] - (0.8f * 2 - 1)) < 1e-4f && g.last.lever_buttons == 1u);
    // A pad: the first button pressed, a jolt (high vibration), and the right trigger's
    down.clear();
    pads.pads[1].connected = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    pads.pads[1].down[nico::Pad::South] = true;
    pads.shook.clear(), pads.triggers.clear();
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.last.lever_buttons == 1u && pads.shook.size() == 1 && pads.shook[0].pad == 1 && std::fabs(pads.shook[0].high - 0.5f) < 1e-4f);
    CHECK(pads.triggers.size() == 1 && pads.triggers[0].pad == 1);
    pads.pads[1].down[nico::Pad::South] = false;
    // Its START pressed: the game is told, once
    pads.pads[1].pressed[nico::Pad::Start] = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.last.lever_start == 1 && g.last.lever_coin == 0 && !g.last.cabinet.start[0]);
    pads.pads[1].pressed[nico::Pad::Start] = false;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(g.last.lever_start == 0);
    // What the lever feels (player 0): the pad that flies shakes, no other
    pads.pads[0].connected = false;
    pads.shook.clear();
    g.hit = true;
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(pads.shook.size() == 1 && pads.shook[0].pad == 1);
    t.stop();

    // A game of version 6 is not asked: three buttons of its own, by number
    lever_needs_calls = 0;
    GameTable six(&LEVER_SIX);
    CHECK(lever_needs_calls == 0 && find(six.settings(), "key_event") && find(six.settings(), "key_fire")->label == "Button 1");
}

// The weather it asks for and hears (version 3); none from a game of version 2
void test_weather() {
    GameTable t(&GAME);
    CHECK(t.weather() == NICO_WEATHER_RAIN);
    g.weather = 9;   // (no such weather: its own light)
    CHECK(t.weather() == NICO_WEATHER_OWN);
    g.weather = NICO_WEATHER_RAIN;
    t.weather_heard(0.5f, 3, 7);
    CHECK(g.heard.rain == 0.5f && g.heard.strikes == 3 && g.heard.last_strike == 7);
    GameTable old(&OLD_GAME);
    g.heard = NicoWeatherHeard{};
    old.weather_heard(1.0f, 1, 1);
    CHECK(old.weather() == NICO_WEATHER_OWN && g.heard.strikes == 0);
}

// "Gun test": every mouse and light gun as a row, with its mark where it
// points; the players' guns picked by firing them, and kept as settings
void test_gun_test() {
    g = Made{};
    GameTable t(&GAME);
    std::string error;
    CHECK(t.start("data", "save", "", error));
    CHECK(t.pages() == std::vector<std::string>{"Gun test"});
    std::vector<nico::Mouse> mice(3);
    const char* ids[] = {"a", "b", "quiet"};
    for (int i = 0; i < 3; i++) mice[size_t(i)].id = ids[i], mice[size_t(i)].name = std::string("Mouse ") + ids[i], mice[size_t(i)].placed = i < 2;
    mice[0].heard = 1, mice[1].heard = 1;   // ("quiet" has said nothing yet: not listed)
    mice[0].at[0] = 0.25f, mice[0].at[1] = 0.5f;
    mice[1].absolute = true, mice[1].at[0] = 0.75f, mice[1].at[1] = 0.5f;
    t.mice(mice);
    std::vector<nico::Row> rows = t.rows(0);
    CHECK(rows.size() == 3 && rows[0].value == "Automatic" && !rows[0].points);
    CHECK(rows[1].points && rows[1].mark == -1 && rows[1].value == "No player" && rows[1].label.find("Mouse a") != std::string::npos);
    CHECK(rows[2].points && std::fabs(rows[2].at[0] - 0.75f) < 1e-6f && rows[2].hint.find("light gun") != std::string::npos);
    CHECK(!t.prompt().on);
    auto setting = [&](const char* id) {
        for (const Setting& s : t.settings())
            if (s.id == id) return s.value;
        return -12345;
    };

    // Picked: Enter on the first row, then player 1's gun fired, then player 2's
    t.ask({nico::Ask::What::Change, 0, 0, 0});
    nico::Prompt p = t.prompt();
    CHECK(p.on && p.step == 1 && p.steps == 2 && p.title == "Fire player 1's gun");
    mice[1].presses++, mice[1].left = true;
    t.mice(mice);
    p = t.prompt();
    CHECK(p.on && p.step == 2 && setting("gun_p1") == nico::gun::mouse_key("b") && setting("gun_p2") == 0);
    mice[1].presses++;   // (the same gun again: not player 2's)
    t.mice(mice);
    CHECK(t.prompt().step == 2);
    mice[0].presses++;
    t.mice(mice);
    CHECK(!t.prompt().on && setting("gun_p2") == nico::gun::mouse_key("a"));
    rows = t.rows(0);
    CHECK(rows[0].value == "Picked" && rows[1].value == "Player 2" && rows[1].mark == 1 && rows[2].value == "Player 1" && rows[2].mark == 0);
    CHECK(rows[2].live == 1.0f);   // (its trigger held)

    // ... and in the game each is its player's gun; the pointer is kept in the window
    std::set<int> down;
    const std::function<bool(int)> held = [&](int vk) { return down.count(vk) != 0; };
    mice[1].left = false;
    t.mice(mice);
    t.controls(&held, nullptr, 20.0);
    CHECK(g.last.gun[0].aims && std::fabs(g.last.gun[0].aim[0] - 0.75f) < 1e-4f && g.last.gun[1].aims && std::fabs(g.last.gun[1].aim[0] - 0.25f) < 1e-4f);
    CHECK(t.confine_pointer());

    // Picking again, given up at the first step: the guns as they were
    t.ask({nico::Ask::What::Change, 0, 0, 0});
    t.ask({nico::Ask::What::Stop, 0, 0, 0});
    CHECK(!t.prompt().on && setting("gun_p1") == nico::gun::mouse_key("b") && setting("gun_p2") == nico::gun::mouse_key("a"));
    // ... at the second: only one gun
    t.ask({nico::Ask::What::Change, 0, 0, 0});
    mice[0].presses++;
    t.mice(mice);
    t.ask({nico::Ask::What::Choose, 0, 0, 0});
    CHECK(!t.prompt().on && setting("gun_p1") == nico::gun::mouse_key("a") && setting("gun_p2") == 0);
    // Cleared: automatic
    t.ask({nico::Ask::What::Clear, 0, 0, 0});
    CHECK(setting("gun_p1") == 0 && setting("gun_p2") == 0 && t.rows(0)[0].value == "Automatic");
    // (kept as numbers the file has, and set back from it)
    CHECK(t.set("gun_p2", nico::gun::mouse_key("b")) && setting("gun_p2") == nico::gun::mouse_key("b"));
}

#ifdef _WIN32
using Sock = SOCKET;
void close_socket(Sock s) { closesocket(s); }
#else
using Sock = int;
void close_socket(Sock s) { close(s); }
#endif

// What a light gun's program hears from the server until `until` comes (or
// it closes), `poll` called meanwhile
std::string hear(Sock s, const char* until, const std::function<void()>& poll) {
    std::string got;
    for (int tries = 0; tries < 200 && got.find(until) == std::string::npos; tries++) {
        poll();
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval t = {0, 10000};
        if (select(int(s) + 1, &r, nullptr, nullptr, &t) <= 0) continue;
        char buf[1024];
        const auto n = recv(s, buf, sizeof buf, 0);
        if (n <= 0) break;
        got.append(buf, size_t(n));
    }
    return got;
}

// The light guns' force feedback: "Gun outputs" on "Gun test", for a game
// that gives it; its server open while the game runs, fed by the game's frames
void test_gun_outputs() {
    g = Made{};
    {   // (a game that gives none: no row, no setting)
        GameTable none(&GAME);
        CHECK(!none.gives_outputs() && !none.set("gun_outputs", 1) && find(none.settings(), "gun_outputs") == nullptr);
    }
    GameTable t(&OUT_GAME);
    CHECK(t.gives_outputs());
    std::vector<nico::Row> rows = t.rows(0);
    CHECK(rows.size() == 3 && rows[1].label == "Gun outputs" && rows[1].value == "Off" && rows[1].hint.find("Hook Of The Reaper") != std::string::npos);
    const std::vector<Setting> settings = t.settings();   // (kept: what find gives points into it)
    const Setting* kept = find(settings, "gun_outputs");
    CHECK(kept && kept->kind == Setting::Kind::Kept && kept->value == 0);
    // A port nobody has, for the test (the game's would be MAME's, 8000)
    int port = 0;
    for (int p = 18300; p < 18400 && !port; p++) {
        nico::gun_outputs::Server probe;
        std::string why;
        if (probe.open(p, "probe", why)) port = p;
    }
    CHECK(port != 0);
    if (!port) return;
    t.outputs_port(port);
    // On before the game starts: open once it has
    CHECK(t.set("gun_outputs", 1) && find(t.settings(), "gun_outputs")->value == 1);
    CHECK(t.rows(0)[1].value == "On" && t.rows(0)[1].hint.find("opens when the game starts") != std::string::npos);
    std::string error;
    CHECK(t.start("data", "save", "", error) && g.host && g.host->gun_outputs);
    CHECK(t.rows(0)[1].hint.find("Waiting on port " + std::to_string(port)) != std::string::npos);
    CHECK(t.rows(0)[1].hint.find("game \"madeup\"") != std::string::npos);

    const Sock c = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(c, (const sockaddr*)&a, sizeof a) == 0);
    // The game's frames: player 1 in a game, then a shot
    NicoGunOutputs now{};
    now.status[0] = 1, now.lives[0] = 3;
    auto frame = [&] { g.host->gun_outputs(g.host->self, &now); };
    const std::string hello = hear(c, "P2_Damaged = ", frame);
    CHECK(hello.rfind("mame_stop = 1\rmame_start = madeup\r", 0) == 0 && hello.find("P1_Ammo") == std::string::npos);
    CHECK(t.rows(0)[1].hint.find("Connected: 1 program") != std::string::npos);
    now.shots[0] = 1;
    const std::string shot = hear(c, "P1_CtmRecoil = 1\r", frame);
    CHECK(shot.find("P1_CtmRecoil = 1\r") != std::string::npos);
    // A game state put back: its shots are none
    now.shots[0] = 30, now.jumped = 1;
    frame();
    now.jumped = 0;
    std::string after = hear(c, "never", [&] { frame(); });
    CHECK(after.find("P1_CtmRecoil = 1\r") == std::string::npos);
    // Held with a hit on: off at once
    now.lives[0] = 2;
    frame();
    t.hold(true);
    const std::string held = hear(c, "P1_Damaged = 0\r", [&] { t.mice({}); });
    CHECK(held.find("P1_Damaged = 1\r") != std::string::npos && held.find("P1_Damaged = 0\r") != std::string::npos);
    t.hold(false);
    // A second game on the same port: said why not
    {
        GameTable other(&OUT_GAME);
        other.outputs_port(port);
        CHECK(other.set("gun_outputs", 1) && other.start("data", "save", "", error));
        CHECK(other.rows(0)[1].hint.find("Not available: port " + std::to_string(port) + " is taken") != std::string::npos);
        other.ask({nico::Ask::What::Change, 0, 1, 1});   // (off)
        CHECK(other.rows(0)[1].value == "Off" && find(other.settings(), "gun_outputs")->value == 0);
    }
    // Off from the page: "mame_stop" to the program
    t.ask({nico::Ask::What::Change, 0, 1, 1});
    CHECK(t.rows(0)[1].value == "Off" && find(t.settings(), "gun_outputs")->value == 0);
    const std::string bye = hear(c, "mame_stop = 1\r", [] {});
    CHECK(bye.find("mame_stop = 1\r") != std::string::npos);
    close_socket(c);
    // On again, and the game stopped: closed
    t.ask({nico::Ask::What::Change, 0, 1, 1});
    CHECK(t.rows(0)[1].hint.find("Waiting on port") != std::string::npos);
    t.stop();
    CHECK(t.rows(0)[1].hint.find("opens when the game starts") != std::string::npos);
}

}   // namespace

// MENU through the host (nico::Live::menu): the gun module's, read whether the
// game goes or is held (its controls not given), the game told nothing of it;
// a game played with the lever has none (its module has no MENU yet)
void test_menu() {
    g = Made{};
    GameTable t(&GAME);
    std::string error;
    CHECK(t.start("data", "save", "", error));
    Pads pads;
    t.devices(&pads);
    std::set<int> down;
    const std::function<bool(int)> held = [&](int vk) { return down.count(vk) != 0; };
    double now = 10;
    CHECK(find(t.settings(), "p1_menu") && find(t.settings(), "p2_menu_also"));
    CHECK(t.set("p1_menu", 'M') && t.set("p2_menu", 'N'));
    CHECK(t.menu(&held) == 0);
    down = {'M'};
    const int calls = g.controls_calls;
    CHECK(t.menu(&held) == 1 && t.menu(&held) == 0);
    CHECK(g.controls_calls == calls);   // (the game is told nothing)
    down.clear();
    t.menu(&held);
    // While the game is held (controls not given), and player 2's
    t.hold(true);
    down = {'N'};
    CHECK(t.menu(&held) == 2);
    down.clear();
    t.menu(&held);
    t.hold(false);
    // Nothing read (the window behind another, a row listening): a key held then is no press until let go
    down = {'M'};
    CHECK(t.menu(nullptr) == 0 && t.menu(&held) == 0);
    down.clear();
    CHECK(t.menu(&held) == 0);
    down = {'M'};
    CHECK(t.menu(&held) == 1);
    // ... nor a shot, a coin or START of player 1's
    t.controls(&held, nullptr, now += 1.0 / 60);
    CHECK(!g.last.gun[0].trigger && !g.last.gun[0].reload && !g.last.cabinet.coin[0] && !g.last.cabinet.start[0]);
    t.stop();

    GameTable lever(&LEVER_GAME);
    CHECK(!find(lever.settings(), "p1_menu") && lever.menu(&held) == 0);
}

// ... and one begun from a menu (version 20), and the same of version 19
int begun = 0, goes = 0;
void made_begin() { begun++, goes = 1; }
int made_goes() { return goes; }
const NicoGameInfo NINETEEN_INFO = {19, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
NicoGame begun_game(const NicoGameInfo* info) {
    NicoGame game = PLAYED_GAME;
    game.info = info, game.begin_game = made_begin, game.in_game = made_goes;
    return game;
}

void test_begin() {
    const NicoGame now = begun_game(&INFO), before = begun_game(&NINETEEN_INFO);
    CHECK(!GameTable(&now).in_game());
    GameTable(&before).begin_game();   // (its table ends before it)
    GameTable(&PLAYED_GAME).begin_game();   // (it gives none)
    CHECK(begun == 0);
    GameTable(&now).begin_game();
    CHECK(begun == 1 && GameTable(&now).in_game() && !GameTable(&before).in_game() && !GameTable(&PLAYED_GAME).in_game());
    goes = 0;
    CHECK(!GameTable(&now).in_game());
}

// ... and one that goes back to where it was before it began (version 24), and the same of version 23
int homes = 0, goes_home = 1;
int made_home() { return homes++, goes_home; }
const NicoGameInfo TWENTY_THREE_INFO = {23, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};

void test_go_home() {
    NicoGame now = begun_game(&INFO), before = begun_game(&TWENTY_THREE_INFO);
    CHECK(!GameTable(&now).go_home());   // (it gives none)
    now.go_home = before.go_home = made_home;
    CHECK(!GameTable(&before).go_home() && homes == 0);   // (its table ends before it)
    CHECK(GameTable(&now).go_home() && homes == 1);
    goes_home = 0;
    CHECK(!GameTable(&now).go_home() && homes == 2);   // (it cannot just now)
}

// ... and one whose frames go by the screen's refreshes (version 26), and the same of version 25
double refreshes_hz = -1;
int refreshes_came = 0;
void made_by_refresh(double hz) { refreshes_hz = hz; }
void made_refreshed() { refreshes_came++; }
const NicoGameInfo TWENTY_FIVE_INFO = {25, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};

void test_refreshes() {
    NicoGame now = begun_game(&INFO), before = begun_game(&TWENTY_FIVE_INFO);
    CHECK(!GameTable(&now).follows_refreshes());   // (it gives none)
    now.by_refresh = before.by_refresh = made_by_refresh;
    CHECK(!GameTable(&now).follows_refreshes());   // (nor half of it)
    now.refreshed = before.refreshed = made_refreshed;
    CHECK(GameTable(&now).follows_refreshes() && !GameTable(&before).follows_refreshes());
    GameTable(&before).by_refresh(57.5), GameTable(&before).refreshed();   // (its table ends before them)
    CHECK(refreshes_hz == -1 && refreshes_came == 0);
    GameTable(&now).by_refresh(57.5), GameTable(&now).refreshed();
    CHECK(refreshes_hz == 57.5 && refreshes_came == 1);
}

void test_experience() {
    GameTable(&PLAYED_GAME).experience(NICO_EXPERIENCE_ARCADE);
    CHECK(experience_told == NICO_EXPERIENCE_ARCADE);
    GameTable(&PLAYED_SIXTEEN).experience(NICO_EXPERIENCE_PC);   // (its table ends before it)
    GameTable(&GAME).experience(NICO_EXPERIENCE_PC);             // (it makes no difference to this one)
    CHECK(experience_told == NICO_EXPERIENCE_ARCADE);
}

// The recoil under the cabinet's own names (version 28): sent with the others
// by a game that gives them, and not read of an older game's table
const NicoGameInfo TWENTY_SEVEN_INFO = {27, "Made Up", "made", "MadeUpNative", "madeup.exe", "model3"};
void test_cabinet_recoil() {
    for (const bool now_game : {true, false}) {
        g = Made{};
        NicoGame game = OUT_GAME;
        if (!now_game) game.info = &TWENTY_SEVEN_INFO;
        game.gun_outputs_recoil[1] = "LampView3";   // (player 1's: NULL)
        GameTable t(&game);
        int port = 0;
        for (int p = 18400; p < 18500 && !port; p++) {
            nico::gun_outputs::Server probe;
            std::string why;
            if (probe.open(p, "probe", why)) port = p;
        }
        t.outputs_port(port);
        std::string error;
        CHECK(port && t.set("gun_outputs", 1) && t.start("data", "save", "", error));
        const Sock c = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a = {};
        a.sin_family = AF_INET;
        a.sin_port = htons(uint16_t(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        CHECK(connect(c, (const sockaddr*)&a, sizeof a) == 0);
        NicoGunOutputs now{};
        now.status[1] = 1;
        auto frame = [&] { g.host->gun_outputs(g.host->self, &now); };
        const std::string hello = hear(c, now_game ? "LampView3 = 0\r" : "P2_Damaged = 0\r", frame);
        CHECK((hello.find("LampView3 = 0\r") != std::string::npos) == now_game);
        now.shots[1] = 1;
        const std::string shot = hear(c, "P2_CtmRecoil = 0\r", frame);
        CHECK(shot.find("P2_CtmRecoil = 1\r") != std::string::npos);
        CHECK((shot.find("LampView3 = 1\r") != std::string::npos) == now_game);
        t.stop();
        close_socket(c);
    }
}

int main() {
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    test_life();
    test_settings();
    test_starts();
    test_controls();
    test_lever();
    test_weather();
    test_gun_test();
    test_gun_outputs();
    test_cabinet_recoil();
    test_menu();
    test_experience();
    test_begin();
    test_go_home();
    test_refreshes();
    if (g_failed) return 1;
    printf("game_table: a game's table started, held and stopped, its settings beside the gun module's, the engine's own it starts otherwise, its controls from the keys, the mouse and a pad, the pads of a player who is hit, a game played with the lever, its switches, the weather it asks for and hears, the page Gun test, the light guns' force feedback, MENU: all as expected\n");
    return 0;
}
