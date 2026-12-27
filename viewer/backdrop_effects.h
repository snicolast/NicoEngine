// What moves in the picture behind a game's menus: its res/menu/backdrop.ini,
// read (docs/GAME_API.md has every line's meaning), laid out as
// render/shaders/living_picture.frag takes it. Places are fractions of the
// picture, sizes of its height. No window, no Vulkan.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>

namespace viewer {

struct BackdropEffects {
    static constexpr int LAMPS = 8;
    struct Lamp {
        float x = 0, y = 0, radius = 0, seconds = 0;
        float colour[3] = {}, starts = 0;
    };
    // (four numbers a row, as the shader's block. Without a file the picture
    // only breathes and drifts)
    float zoom_x = 0.5f, zoom_y = 0.5f, zoom = 0.010f, drift = 0.006f;
    float floats = 0, float_seconds = 5, tilt = 0, glint = 0;
    float front_x = 0.5f, front_y = 0.5f, parallax = 0, follows = 0;
    float fire[4] = {};
    float fire_strength = 0, embers = 0, haze = 0, unused1 = 0;
    float flow[4] = {};
    float flow_from[2] = {}, flow_strength = 0, flow_seconds = 1;
    float glow_x = 0, glow_y = 0, glow_radius = 0, glow_seconds = 1;
    float glow_colour[3] = {}, unused2 = 0;
    float haze_colour[3] = {}, unused3 = 0;
    Lamp lamps[LAMPS];
};
static_assert(sizeof(BackdropEffects) == (10 + 2 * BackdropEffects::LAMPS) * 16, "living_picture.frag's block");

// One line of the file. false: not one it knows, or without all its numbers
// (nothing changes then). `lamp`: how many there are so far
inline bool backdrop_line(const char* line, BackdropEffects& e, int& lamp) {
    char name[32];
    int at = 0;
    if (sscanf(line, " %31[a-z] =%n", name, &at) != 1 || !at) return false;
    // Its words: numbers, but for the colour some have
    double n[8] = {};
    uint32_t rgb = 0;
    int count = 0, colour_at = -1;
    char word[32];
    for (int used = 0; count < 8 && sscanf(line + at, " %31s%n", word, &used) == 1 && word[0] != '#'; at += used, count++) {
        char* end = nullptr;
        if (strlen(word) == 6 && strspn(word, "0123456789abcdefABCDEF") == 6) {
            rgb = uint32_t(strtoul(word, nullptr, 16)), colour_at = count;
            continue;
        }
        n[count] = strtod(word, &end);
        if (*end || !(n[count] > -1000 && n[count] < 1000)) return false;
    }
    auto f = [&](int i) { return float(n[i]); };
    auto tint = [&](float* out, float k) {
        for (int i = 0; i < 3; i++) out[i] = float((rgb >> (16 - 8 * i)) & 255) / 255 * k;
    };
    auto is = [&](const char* what, int words, int colour) { return !strcmp(name, what) && count == words && colour_at == colour; };
    auto seconds = [&](int i) { return std::max(f(i), 0.1f); };
    if (is("zoom", 4, -1)) return e.zoom_x = f(0), e.zoom_y = f(1), e.zoom = std::clamp(f(2), 0.0f, 0.2f), e.drift = std::clamp(f(3), 0.0f, 0.1f), true;
    if (is("float", 5, -1)) return e.floats = f(0), e.float_seconds = seconds(1), e.tilt = f(2), e.front_x = f(3), e.front_y = f(4), true;
    if (is("parallax", 2, -1)) return e.parallax = std::clamp(f(0), 0.0f, 0.05f), e.follows = std::clamp(f(1), 0.0f, 1.0f), true;
    if (is("fire", 5, -1)) return e.fire[0] = f(0), e.fire[1] = f(1), e.fire[2] = f(2), e.fire[3] = f(3), e.fire_strength = std::max(f(4), 0.0f), true;
    if (is("embers", 1, -1)) return e.embers = std::max(f(0), 0.0f), true;
    if (is("haze", 2, 1)) return e.haze = std::max(f(0), 0.0f), tint(e.haze_colour, 1), true;
    if (is("flow", 8, -1)) {
        e.flow[0] = f(0), e.flow[1] = f(1), e.flow[2] = f(2), e.flow[3] = f(3);
        return e.flow_from[0] = f(4), e.flow_from[1] = f(5), e.flow_strength = std::clamp(f(6), 0.0f, 1.0f), e.flow_seconds = seconds(7), true;
    }
    if (is("glow", 6, 3)) return e.glow_x = f(0), e.glow_y = f(1), e.glow_radius = std::max(f(2), 0.0f), tint(e.glow_colour, f(4)), e.glow_seconds = seconds(5), true;
    if (is("glint", 1, -1)) return e.glint = f(0) > 0 ? std::max(f(0), 2.0f) : 0, true;
    if (is("lamp", 7, 3) && lamp < BackdropEffects::LAMPS && f(2) > 0) {
        BackdropEffects::Lamp& l = e.lamps[lamp++];
        l.x = f(0), l.y = f(1), l.radius = f(2), l.seconds = f(5) > 0 ? std::max(f(5), 0.4f) : 0, l.starts = f(6);   // (never faster than two and a half flashes a second)
        return tint(l.colour, f(4)), true;
    }
    return false;
}

inline BackdropEffects read_backdrop(const std::string& path) {
    BackdropEffects e;
    FILE* file = fopen(path.c_str(), "r");
    if (!file) return e;
    char line[256];
    int lamp = 0, number = 0;
    while (fgets(line, sizeof line, file)) {
        number++;
        const char first = line[strspn(line, " \t\r\n")];
        if (first && first != '#' && !backdrop_line(line, e, lamp)) printf("[menu] %s, line %d: not understood\n", path.c_str(), number);
    }
    fclose(file);
    return e;
}

}  // namespace viewer
