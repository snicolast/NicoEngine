// The pages of the options in a game's own program (program.h), as its
// players know them from the Nico games: Experience, Display, Graphics,
// Audio, Controls, Guns, with headings inside, each setting by the name it
// has there, and the players' keys and the guns' test opened from Guns. The
// engine's own options, and the settings' file, keep the pages and the names
// the settings come with (nico::Setting::group, label). No window, no game.
#pragma once
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "settings.h"

namespace viewer {

// Whether a setting is one of a list of ids with a space between each
inline bool listed_in(const char* ids, const std::string& id) {
    const size_t n = id.size();
    for (const char* at = ids; n && (at = std::strstr(at, id.c_str())); at += n)
        if ((at == ids || at[-1] == ' ') && (at[n] == ' ' || !at[n])) return true;
    return false;
}
// Whether a game's own program leaves a setting out of its options: `without`
// is the ids its game has no use for (Program::without)
inline bool left_out(const char* without, const std::string& id) { return listed_in(without, id); }

// The rows by which a player picks a picture of their own for each crosshair
constexpr const char* PICK_CROSSHAIR[2] = {"pick_crosshair_1", "pick_crosshair_2"};

// `pads`: the gamepads connected, by name, for the row about their sticks
inline void player_pages(std::vector<nico::Setting>& settings, const std::string& pads = {}) {
    using Kind = nico::Setting::Kind;
    // The rows that open a page, wherever that page is one of the menu's
    // (nico::Menu leaves out the others)
    static constexpr struct { const char *id, *label, *opens, *text, *hint; } OPENS[] = {
        {"open_gun_test", "Gun test", "Gun test", "Open...",
         "Every mouse and light gun Windows sees, what each one is doing and which player it is. Fire each gun to make it player 1's or player 2's for good"},
        {"open_keys_1", "Player 1 keys", "Player 1 keys", "Change...",
         "Player 1's own keys to aim, shoot, reload, put a coin in and start: keys of the keyboard, a joystick's buttons (a light gun's in gamepad mode) "
         "or a light gun's right, middle, 4 or 5 button. 5 and 1 always work too"},
        {"open_keys_2", "Player 2 keys", "Player 2 keys", "Change...",
         "Player 2's own keys to aim, shoot, reload, put a coin in and start: keys of the keyboard, a joystick's buttons (a light gun's in gamepad mode) "
         "or a light gun's right, middle, 4 or 5 button. 6 and 2 always work too"},
        {"open_keyboard", "Keyboard", "Keyboard", "Open...", "The cabinet's own keys: the coins, START, TEST and SERVICE"},
    };
    const bool guns = std::any_of(settings.begin(), settings.end(), [](const nico::Setting& s) { return s.group == "Player 1 keys"; });
    for (const auto& o : OPENS) {
        if (guns == !std::strcmp(o.id, "open_keyboard")) continue;   // (a game of no guns: its keys alone, under Controls)
        nico::Setting& s = settings.emplace_back();
        s.id = o.id, s.label = o.label, s.kind = Kind::Page, s.opens = o.opens, s.unit = o.text, s.hint = o.hint;
        if (!guns) s.group = "Pad", s.hint = "The game's keys";
    }
    // Two guns: the pages every light gun game has, with the same rows. What
    // else the guns' module lets be changed (which of a pad's buttons does
    // what, the mouse as no gun, how big the crosshair is...) keeps its
    // value, in the settings' file, and is not listed
    if (guns) {
        for (int p = 0; p < 2; p++) {
            nico::Setting& s = settings.emplace_back();
            s.id = PICK_CROSSHAIR[p], s.kind = Kind::Action, s.unit = "Choose PNG...", s.label = p ? "Player 2 picture" : "Player 1 picture";
            s.hint = p ? "Pick a PNG for player 2's crosshair (crosshair_p2.png). Without one, player 2 uses player 1's picture"
                       : "Pick a PNG for player 1's crosshair. It is copied beside the game as crosshair.png, at its own size in pixels at 1080p";
        }
        for (nico::Setting& s : settings) {
            if (s.id == "gun_outputs") {   // (kept by the page Gun test, where the engine's own options have it)
                s.group = "Guns", s.kind = Kind::Switch;
                s.hint = "Light gun recoil and rumble (GUN4IR, OpenFIRE, Sinden...) through Hook Of The Reaper or QMamehook (MAME network outputs, port 8000)";
            }
            if (s.id == "sight_style" && (s.value == 0 || s.value == 4) && s.choices.size() == 5) s.choices = {s.choices[0], s.choices[4]}, s.numbers = {0, 4};
            if (s.id == "pad_stick_speed" && !s.hint.empty()) s.hint += pads.empty() ? ". No gamepad connected" : ". Connected: " + pads;
        }
    }
    // (nor, in any game, the model that DLSS uses: for who looks for it)
    static constexpr const char* NOT_LISTED[] = {"dlss_model", "mouse_aim", "edge_reload", "mouse_confine", "sight_size"};
    auto listed = [&](const nico::Setting& s) {
        return !(guns && (s.kind == Kind::PadInput || s.group == "Keyboard")) &&
               std::none_of(std::begin(NOT_LISTED), std::end(NOT_LISTED), [&](const char* id) { return s.id == id; });
    };
    const bool outputs = std::any_of(settings.begin(), settings.end(), [](const nico::Setting& s) { return s.id == "gun_outputs"; });
    // A setting by its id, in the order shown (label: its name there, where it is another)...
    struct Place { const char* what; const char* page; const char* section; const char* label = nullptr; };
    static constexpr Place BY_ID[] = {
        {"experience", "Experience", "Edition"},
        {"display_mode", "Display", "Screen"},
        {"resolution", "Display", "Screen"},
        {"widest_picture", "Display", "Screen", "Widescreen"},
        {"render_scale", "Display", "Screen"},
        {"motion_smooth", "Display", "Screen", "Motion"},
        {"vsync", "Display", "Frame rate"},
        {"max_fps", "Display", "Frame rate"},
        {"sync_monitor", "Display", "Frame rate"},
        {"background_fps", "Display", "Frame rate"},
        {"msaa", "Display", "Smoothing", "Anti-aliasing"},
        {"fx_fxaa", "Display", "Smoothing"},
        {"texture_filtering", "Display", "Smoothing", "Anisotropic filter"},
        {"fx_filter_2d", "Display", "Smoothing"},
        {"hd_textures", "Display", "Smoothing"},
        {"hd_screen", "Display", "Smoothing", "HD text"},
        {"fx_saturation", "Display", "Picture", "Color saturation"},
        {"fx_gamma", "Display", "Picture"},
        {"fx_sharpen", "Display", "Picture"},
        {"fx_sun", "Graphics", "Lighting"},
        {"fx_shadows", "Graphics", "Lighting"},
        {"shadow_map_quality", "Graphics", "Lighting"},
        {"fx_car_probes", "Graphics", "Lighting"},
        {"fx_car_shadows", "Graphics", "Lighting"},
        {"fx_hdr", "Graphics", "Lighting"},
        {"fx_occlusion", "Graphics", "Lighting"},
        {"fx_bloom", "Graphics", "Lighting"},
        {"fx_rim", "Graphics", "Lighting"},
        {"fx_torch", "Graphics", "Lighting", "Flashlight"},
        {"fx_explosions", "Graphics", "Effects"},
        {"fx_water", "Graphics", "Effects"},
        {"fx_ray_tracing", "Graphics", "Ray tracing"},
        {"fx_reflections", "Graphics", "Ray tracing"},
        {"fx_bounced_light", "Graphics", "Ray tracing"},
        {"fx_night_sky", "Graphics", "Sky and weather"},
        {"fx_weather", "Graphics", "Sky and weather"},
        {"fx_shafts", "Graphics", "Sky and weather"},
        {"fx_haze", "Graphics", "Sky and weather"},
        {"fx_lightning", "Graphics", "Sky and weather"},
        {"fx_rain", "Graphics", "Sky and weather"},
        {"fx_soft_particles", "Graphics", "Sky and weather"},
        {"volume", "Audio", "Volume", "Volume"},
        {"menu_music", "Audio", "Volume"},
        {"pad_player", "Controls", "Gamepad"},
        {"pad_stick_speed", "Controls", "Gamepad"},
        {"pad_stick_dead_zone", "Controls", "Gamepad"},
        {"pad_stick_response", "Controls", "Gamepad"},
        {"pad_gyro", "Controls", "Gamepad"},
        {"pad_gyro_speed", "Controls", "Gamepad"},
        {"pad_vibration", "Controls", "Gamepad"},
        {"pad_trigger_vibration", "Controls", "Gamepad", "Trigger rumble"},
        {"pad_aim_assist", "Controls", "Gamepad"},
        {"button_prompts", "Controls", "Gamepad"},
        {"sight", "Controls", "Sight"},
        {"sight_style", "Controls", "Sight"},
        {PICK_CROSSHAIR[0], "Controls", "Sight"},
        {PICK_CROSSHAIR[1], "Controls", "Sight"},
        {"sight_hide", "Controls", "Sight"},
        {"second_mouse", "Guns", "Mice and guns"},
        {"open_gun_test", "Guns", "Mice and guns"},
        {"open_keys_1", "Guns", "Keys and buttons"},
        {"open_keys_2", "Guns", "Keys and buttons"},
        {"gun_outputs", "Guns", "Recoil and border"},
        {"gun_border", "Guns", "Border"},
    };
    const size_t LAST_OF_PAD = size_t(std::find_if(std::begin(BY_ID), std::end(BY_ID), [](const Place& p) { return !std::strcmp(p.what, "button_prompts"); }) - std::begin(BY_ID));
    // ...and the rest by the page they come with, after those (a section of
    // their own stays; a page that is not here stays as it is, at the end)
    static constexpr Place BY_PAGE[] = {
        {"Picture", "Display", "Picture"},  {"Effects", "Graphics", "Other"}, {"Sound", "Audio", "Sound"},
        {"Pad", "Controls", "Gamepad"},     {"Crosshair", "Controls", "Sight"}, {"Buttons", "Controls", "Gamepad buttons"},
        {"Mouse", "Guns", "Mice and guns"}, {"Player 1 keys", "Player 1 keys", ""},
        {"Player 2 keys", "Player 2 keys", ""}, {"Keyboard", "Keyboard", ""},
    };
    struct At { size_t order; nico::Setting s; };
    std::vector<At> all;
    all.reserve(settings.size());
    for (nico::Setting& s : settings) {
        size_t order = std::size(BY_ID) + std::size(BY_PAGE);
        bool found = false;
        if (!listed(s)) {
            s.unlisted = true;
            all.push_back({order, std::move(s)});
            continue;
        }
        for (size_t i = 0; i < std::size(BY_ID) && !found; i++)
            if (s.id == BY_ID[i].what && (guns || s.kind != Kind::Page)) {
                s.group = BY_ID[i].page, s.section = BY_ID[i].section, order = i, found = true;
                if (BY_ID[i].label) s.label = BY_ID[i].label;
            }
        const std::string page = s.kind == Kind::PadInput ? "Buttons" : s.group;
        for (size_t i = 0; i < std::size(BY_PAGE) && !found; i++)
            if (page == BY_PAGE[i].what) {
                s.group = BY_PAGE[i].page, order = std::size(BY_ID) + i, found = true;
                if (page == "Pad") order = LAST_OF_PAD;   // (with the gamepad's, before the crosshair's)
                if (s.section.empty()) s.section = BY_PAGE[i].section;
            }
        // (what a switch turns between, by its names)
        auto between = [&](const char* off, const char* on) { s.kind = Kind::Choice, s.choices = {off, on}; };
        if (s.id == "motion_smooth") between("Original", "Smooth");
        if (s.id == "second_mouse") between("Off", "Player 2");
        if (s.id == "fx_torch") between("Original", "Modern");
        if (s.id == "gun_border" && outputs) s.section = "Recoil and border";
        all.push_back({order, std::move(s)});
    }
    // (a page's settings together, the pages in this order, others after them)
    auto place = [](const std::string& page) {
        static constexpr const char* ORDER[] = {"Experience", "Display", "Graphics", "Audio", "Controls", "Guns", "Player 1 keys", "Player 2 keys", "Keyboard"};
        return std::find(std::begin(ORDER), std::end(ORDER), page) - std::begin(ORDER);
    };
    std::stable_sort(all.begin(), all.end(), [&](const At& a, const At& b) {
        const auto pa = place(a.s.group), pb = place(b.s.group);
        if (a.s.unlisted != b.s.unlisted) return b.s.unlisted;
        return pa != pb ? pa < pb : a.order < b.order;
    });
    settings.clear();
    for (At& a : all) settings.push_back(std::move(a.s));
    // A control's other keys or buttons on its own row ("p1_shoot_also", "pad_fire_2")
    auto control = [](const nico::Setting& s) {
        for (const char* end : {"_also", "_2", "_3"})
            if (const size_t n = std::strlen(end); s.id.size() > n && s.id.compare(s.id.size() - n, n, end) == 0) return s.id.substr(0, s.id.size() - n);
        return s.id;
    };
    for (size_t i = 1; i < settings.size(); i++) {
        nico::Setting &s = settings[i], &before = settings[i - 1];
        s.beside = (s.kind == Kind::Key || s.kind == Kind::PadInput) && before.kind == s.kind && before.group == s.group && control(s) != s.id && control(before) == control(s);
    }
}

}   // namespace viewer
