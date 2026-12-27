// What moves behind a game's menus, read from its backdrop.ini
// (viewer/backdrop_effects.h). No window, no Vulkan.
#include <cmath>

#include "backdrop_effects.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static bool close_to(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    using viewer::BackdropEffects;
    BackdropEffects e;
    int lamp = 0;
    auto line = [&](const char* s) { return viewer::backdrop_line(s, e, lamp); };

    CHECK(line("fire = 0.25 0.5 0.2 0.3 1.5   # the blast\n"));
    CHECK(close_to(e.fire[0], 0.25f) && close_to(e.fire[3], 0.3f) && close_to(e.fire_strength, 1.5f));
    CHECK(line("  glow=0.5 0.6 0.3 FF8000 0.5 2.5"));
    CHECK(close_to(e.glow_colour[0], 0.5f) && close_to(e.glow_colour[1], 0.5f * 128 / 255) && e.glow_colour[2] == 0 && close_to(e.glow_seconds, 2.5f));
    CHECK(line("haze = 0.4 000000") && close_to(e.haze, 0.4f));   // (a colour of digits alone)
    CHECK(line("flow = 0.1 0.6 0.3 0.2 0.2 0.4 5 1") && e.flow_strength == 1);

    CHECK(line("parallax = 0.5 0.5") && close_to(e.parallax, 0.05f) && close_to(e.follows, 0.5f));

    // A line without all its numbers, or with something else, changes nothing
    const float was = e.fire[0];
    CHECK(!line("fire = 0.9 0.5") && !line("fire = 0.9 0.5 0.2 0.3 much") && !line("fire = 0.9 0.5 0.2 0.3 FFFFFF") && e.fire[0] == was);
    CHECK(!line("snow = 1") && !line("embers") && !line("embers =") && !line("zoom = 0 0 nan 0"));

    // Lamps are counted, never flash too fast, and the ninth has no place
    CHECK(line("lamp = 0.1 0.2 0.01 FF0000 1 0.05 0.25") && lamp == 1 && close_to(e.lamps[0].seconds, 0.4f) && close_to(e.lamps[0].starts, 0.25f));
    CHECK(line("lamp = 0.1 0.2 0.01 FF0000 1 0 0") && e.lamps[1].seconds == 0);
    while (lamp < BackdropEffects::LAMPS) CHECK(line("lamp = 0.1 0.2 0.01 FF0000 1 1 0"));
    CHECK(!line("lamp = 0.1 0.2 0.01 FF0000 1 1 0"));

    // Without its file the picture only breathes and drifts
    const BackdropEffects none = viewer::read_backdrop("no/such/backdrop.ini");
    CHECK(none.zoom > 0 && none.drift > 0 && none.fire_strength == 0 && none.embers == 0 && none.haze == 0 && none.lamps[0].radius == 0);

    if (!g_failed) printf("backdrop effects: all passed\n");
    return g_failed != 0;
}
