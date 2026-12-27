// The pages of the options in a game's own program (program.h), as its
// players know them from the Nico games: Display, Graphics, Audio, Controls,
// Guns, with headings inside. The engine's own options, and the settings'
// file, keep the pages the settings come with (nico::Setting::group). No
// window, no game.
#pragma once
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "settings.h"

namespace viewer {

// Whether a game's own program leaves a setting out of its options: `without`
// is the ids its game has no use for, a space between each (Program::without)
inline bool left_out(const char* without, const std::string& id) {
    const size_t n = id.size();
    for (const char* at = without; n && (at = std::strstr(at, id.c_str())); at += n)
        if ((at == without || at[-1] == ' ') && (at[n] == ' ' || !at[n])) return true;
    return false;
}

inline void player_pages(std::vector<nico::Setting>& settings) {
    // A setting by its id, in the order shown...
    struct Place { const char* what; const char* page; const char* section; };
    static constexpr Place BY_ID[] = {
        {"experience", "Experience", ""},
        {"widest_picture", "Display", "Screen"},
        {"render_scale", "Display", "Screen"},
        {"motion_smooth", "Display", "Frame rate"},
        {"max_fps", "Display", "Frame rate"},
        {"msaa", "Display", "Smoothing"},
        {"dlss_model", "Display", "Smoothing"},
        {"fx_fxaa", "Display", "Smoothing"},
        {"texture_filtering", "Display", "Smoothing"},
        {"hd_textures", "Display", "Picture"},
        {"hd_screen", "Display", "Picture"},
        {"fx_saturation", "Display", "Picture"},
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
        {"fx_torch", "Graphics", "Lighting"},
        {"fx_ray_tracing", "Graphics", "Ray tracing"},
        {"fx_reflections", "Graphics", "Ray tracing"},
        {"fx_bounced_light", "Graphics", "Ray tracing"},
        {"fx_night_sky", "Graphics", "Sky and air"},
        {"fx_shafts", "Graphics", "Sky and air"},
        {"fx_haze", "Graphics", "Sky and air"},
        {"fx_soft_particles", "Graphics", "Sky and air"},
        {"fx_weather", "Graphics", "Sky and air"},
        {"fx_rain", "Graphics", "Sky and air"},
        {"fx_lightning", "Graphics", "Sky and air"},
    };
    // ...and the rest by the page they come with, after those (a section of
    // their own stays; a page that is not here stays as it is, at the end)
    static constexpr Place BY_PAGE[] = {
        {"Picture", "Display", "Picture"},  {"Effects", "Graphics", "Other"}, {"Sound", "Audio", ""},
        {"Pad", "Controls", "Gamepad"},     {"Crosshair", "Controls", "Sight"},
        {"Mouse", "Guns", "Mice and guns"}, {"Player 1 keys", "Player 1 keys", ""},
        {"Player 2 keys", "Player 2 keys", ""}, {"Keyboard", "Keyboard", ""},
    };
    struct At { size_t order; nico::Setting s; };
    std::vector<At> all;
    all.reserve(settings.size());
    for (nico::Setting& s : settings) {
        size_t order = std::size(BY_ID) + std::size(BY_PAGE);
        bool found = false;
        for (size_t i = 0; i < std::size(BY_ID) && !found; i++)
            if (s.id == BY_ID[i].what) s.group = BY_ID[i].page, s.section = BY_ID[i].section, order = i, found = true;
        // (the buttons' names are the pad's)
        const std::string page = s.id == "button_prompts" ? "Pad" : s.group;
        for (size_t i = 0; i < std::size(BY_PAGE) && !found; i++)
            if (page == BY_PAGE[i].what) {
                s.group = BY_PAGE[i].page, order = std::size(BY_ID) + i, found = true;
                if (s.section.empty()) s.section = BY_PAGE[i].section;
            }
        all.push_back({order, std::move(s)});
    }
    std::stable_sort(all.begin(), all.end(), [](const At& a, const At& b) { return a.order < b.order; });
    settings.clear();
    for (At& a : all) settings.push_back(std::move(a.s));
}

}   // namespace viewer
