// What does nothing as the other settings are now: a switch whose work another
// one has taken over, or that waits for another to be on. The options (the
// engine's window and a game's own frontend) list it greyed, with the reason,
// and leave its value alone: it is there again as soon as the other changes.
// By the settings' ids, so that a game has it for having them. No window, no game.
#pragma once
#include <string>
#include <vector>

#include "player_pages.h"
#include "settings.h"

namespace viewer {

inline void tell_idle(std::vector<nico::Setting>& settings) {
    // (its value, or `none` where the game does not have it: then nothing is said on its account)
    constexpr int none = -1;
    auto find = [&](const char* id) -> nico::Setting* {
        for (nico::Setting& s : settings)
            if (s.id == id) return &s;
        return nullptr;
    };
    auto value = [&](const char* id) {
        const nico::Setting* s = find(id);
        return s ? s->value : none;
    };
    for (nico::Setting& s : settings) s.idle.clear(), s.instead.clear();
    auto idle = [&](const char* id, bool is, const char* why, const char* instead = "") {
        nico::Setting* s = find(id);
        if (is && s && !s->fixed && s->idle.empty()) s->idle = why, s->instead = instead;
    };
    // (a graphics card that traces no rays: its own hint says so)
    for (const char* id : {"fx_ray_tracing", "fx_reflections", "fx_bounced_light"})
        if (nico::Setting* s = find(id); s && s->fixed) s->idle = s->hint;
    const int rays = value("fx_ray_tracing"), shadows = value("fx_shadows");
    idle("fx_occlusion", rays == 2, "Ray tracing is on Shadows + occlusion: the traced occlusion takes its place", "ray traced");
    idle("fx_reflections", rays == 0, "Needs Ray tracing on");
    idle("fx_bounced_light", rays == 0, "Needs Ray tracing on");
    idle("shadow_map_quality", shadows == 0, "Needs Sun shadows on");
    idle("shadow_map_quality", rays > 0, "Ray tracing draws the sun's shadows, without a map", "ray traced");
    idle("fx_car_probes", shadows == 0, "Needs Sun shadows on");
    idle("fx_car_shadows", shadows == 0, "Needs Sun shadows on");
    idle("motion_smooth", value("sync_monitor") == 1, "Sync to monitor shows the game's frames as they are", "Original");
    idle("max_fps", value("sync_monitor") == 1, "Sync to monitor shows one frame a refresh");
    idle("max_fps", value("motion_smooth") == 0, "Needs Motion Smooth on");
    if (const nico::Setting* size = find("resolution"))   // (its unit: the desktop's own)
        idle("resolution", value("display_mode") == 1, "Borderless always uses the desktop's resolution", size->unit.c_str());
    if (const nico::Setting* edges = find("msaa"))
        idle("dlss_model", edges->text().rfind("DL", 0) != 0, "Needs DLAA or DLSS as the antialiasing");
}

// ...and those that this program's game does not use yet (Program::not_yet)
inline void tell_not_yet(std::vector<nico::Setting>& settings, const char* not_yet) {
    for (nico::Setting& s : settings)
        if (listed_in(not_yet, s.id)) s.idle = "Not in this game yet", s.instead.clear();
}

}   // namespace viewer
