// The frontend of a game's own program (viewer/frontend.h): its screens, its
// keys, a pad's buttons and stick, and what each asks for; and the pages of
// its options (viewer/player_pages.h). No window, no game.
#include <cstdio>

#include "frontend.h"
#include "experience.h"
#include "idle.h"
#include "player_pages.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

using viewer::Frontend;
using Key = Frontend::Key;
using Screen = Frontend::Screen;
using Does = Frontend::Does;

static nico::Pad pressed(int button) {
    nico::Pad p;
    p.connected = true;
    p.pressed[button] = p.down[button] = true;
    return p;
}

static void test_splash_and_play() {
    // Closed, nothing is asked
    Frontend f;
    CHECK(!f.is_open() && !f.covers() && f.entries().empty());
    CHECK(f.key(Key::Accept) == Does::Nothing);
    CHECK(f.pad(pressed(nico::Pad::South)) == Does::Nothing);
    CHECK(!f.loaded(true));

    // The splash ends sooner for a press, and has nothing to choose
    f.open(Screen::Splash);
    CHECK(f.covers());
    CHECK(f.key(Key::Down) == Does::Nothing && f.row() == 0);
    CHECK(f.key(Key::Accept) == Does::Hurry && f.key(Key::Back) == Does::Hurry && f.screen() == Screen::Splash);
    CHECK(!f.loaded(true));

    // The main menu opens on PLAY; Up and Down go round; Back never leaves the program
    f.open(Screen::Main);
    CHECK(f.covers() && f.row() == 0 && f.entries().size() == 3);
    CHECK(f.key(Key::Back) == Does::Nothing && f.screen() == Screen::Main);
    f.key(Key::Up);
    CHECK(f.key(Key::Accept) == Does::Quit && f.is_open());
    f.key(Key::Up);
    CHECK(f.key(Key::Accept) == Does::Options && f.screen() == Screen::Main);

    // PLAY waits for the game's picture; Back gives the wait up
    f.key(Key::Up);
    CHECK(f.key(Key::Accept) == Does::Play && f.screen() == Screen::Loading && f.covers());
    CHECK(!f.loaded(false) && f.screen() == Screen::Loading);
    CHECK(f.key(Key::Accept) == Does::Nothing && f.screen() == Screen::Loading);
    f.key(Key::Back);
    CHECK(f.screen() == Screen::Main && !f.loaded(true));
    f.take(0);
    CHECK(f.loaded(true) && !f.is_open() && !f.loaded(true));
}

static void test_pause() {
    Frontend f;
    f.open(Screen::Pause);
    CHECK(f.is_open() && !f.covers() && f.entries().size() == 4);
    // Back goes on whatever is chosen: it never leaves the game
    f.key(Key::Up);
    CHECK(f.key(Key::Back) == Does::Resume && !f.is_open());
    // ... and so does a pad's START, which opened it; A takes what is chosen
    f.open(Screen::Pause);
    f.point(3);
    CHECK(f.pad(pressed(nico::Pad::Start)) == Does::Resume && !f.is_open());
    f.open(Screen::Pause);
    f.point(3);
    CHECK(f.pad(pressed(nico::Pad::South)) == Does::Quit && f.is_open());
    f.open(Screen::Pause);
    CHECK(f.row() == 0);
    f.point(3);
    f.point(7), f.point(-1);   // (no such rows)
    CHECK(f.row() == 3);
    CHECK(f.take(7) == Does::Nothing);
    CHECK(f.take(2) == Does::MainMenu && f.is_open());
    CHECK(f.take(1) == Does::Options && f.is_open());
}

static void test_game_over() {
    // The main menu come by itself: what the player still presses for the game is nothing yet
    Frontend f;
    f.open(Screen::Main), f.rest(0.9f);
    CHECK(f.key(Key::Down) == Does::Nothing && f.row() == 0);
    CHECK(f.key(Key::Accept) == Does::Nothing && f.take(2) == Does::Nothing && f.pad(pressed(nico::Pad::Start)) == Does::Nothing);
    f.step(0.5f);
    CHECK(f.take(0) == Does::Nothing && f.screen() == Screen::Main);
    f.step(0.5f);
    CHECK(f.pad(pressed(nico::Pad::Start)) == Does::Play && f.screen() == Screen::Loading);
}

static void test_arcade() {
    // The arcade original: no main menu, from the wait or from the pause
    Frontend f;
    f.arcade = true;
    f.open(Screen::Loading);
    CHECK(f.key(Key::Back) == Does::Nothing && f.screen() == Screen::Loading);
    CHECK(f.loaded(true) && !f.is_open());
    f.open(Screen::Pause);
    CHECK(f.entries().size() == 5 && f.take(1) == Does::Options && f.take(2) == Does::Quit && f.take(3) == Does::Restore);
    // ... back to the PC edition: now, or later (Back too), the game still there
    CHECK(f.take(4) == Does::PcEdition && f.screen() == Screen::Restart && !f.covers() && f.entries().size() == 2 && f.row() == 0);
    CHECK(f.key(Key::Accept) == Does::Restart && f.key(Key::Back) == Does::Nothing && f.screen() == Screen::Pause);
    f.arcade = false;
    CHECK(f.entries().size() == 4 && f.take(2) == Does::MainMenu);

    // Each experience keeps its own picture, and nothing else
    using viewer::Experience;
    int first = 7;
    CHECK(viewer::of_the_look("widest_picture", &first) && first == 0);
    first = 7;
    CHECK(viewer::of_the_look("fx_haze", &first) && first == 7);
    CHECK(viewer::kept_as("fx_haze", Experience::Arcade) == "arcade_fx_haze" && viewer::kept_as("fx_haze", Experience::Pc) == "fx_haze");
    for (const char* id : {"experience", "volume", "motion_smooth", "render_scale", "sight", "gun_border"})
        CHECK(viewer::kept_as(id, Experience::Arcade) == id);
}

static void test_pad() {
    // A pad's cross and buttons, where the pad prints A and B
    Frontend f;
    f.open(Screen::Pause);
    CHECK(f.pad(pressed(nico::Pad::Down)) == Does::Nothing && f.row() == 1);
    CHECK(f.pad(pressed(nico::Pad::South)) == Does::Options);
    CHECK(f.pad(pressed(nico::Pad::East)) == Does::Resume && !f.is_open());
    f.open(Screen::Pause);
    nico::Pad nintendo = pressed(nico::Pad::East);
    nintendo.nintendo = true;
    f.key(Key::Down);
    CHECK(f.pad(nintendo) == Does::Options);

    // The stick: held as the menu opens it moves nothing; each push is one row
    f.close();
    nico::Pad stick;
    stick.connected = true;
    stick.stick[0][1] = 1;
    f.pad(stick);
    f.open(Screen::Main);
    f.pad(stick);
    CHECK(f.row() == 0);
    stick.stick[0][1] = 0;
    f.pad(stick);
    stick.stick[0][1] = 1;
    f.pad(stick);
    f.pad(stick);
    CHECK(f.row() == 1);
}

static void test_pages() {
    std::vector<nico::Setting> all;
    auto add = [&](const char* id, const char* page, const char* section) {
        nico::Setting& s = all.emplace_back();
        s.id = id, s.group = page, s.section = section;
    };
    add("widest_picture", "Picture", "Display");
    add("shadow_map_quality", "Picture", "Quality");
    add("button_prompts", "Menus", "");
    add("fx_bloom", "Effects", "");
    add("fx_sun", "Effects", "");
    add("fx_gamma", "Effects", "");
    add("fx_new", "Effects", "For this game");
    add("telemetry", "Game", "");
    add("volume", "Sound", "");
    add("gun_border", "Mouse", "");
    for (const char* id : {"pad_fire", "pad_fire_2", "pad_coin"}) add(id, "Pad", ""), all.back().kind = nico::Setting::Kind::PadInput;
    add("pad_new", "Pad", "");
    for (const char* id : {"p1_up", "p1_up_also"}) add(id, "Player 1 keys", ""), all.back().kind = nico::Setting::Kind::Key;
    add("key_test", "Keyboard", ""), all.back().kind = nico::Setting::Kind::Key;
    add("second_mouse", "Mouse", "");
    add("sight", "Crosshair", "");
    viewer::player_pages(all);
    const char* const expected[][3] = {
        {"widest_picture", "Display", "Screen"}, {"fx_gamma", "Display", "Picture"}, {"fx_sun", "Graphics", "Lighting"},
        {"shadow_map_quality", "Graphics", "Lighting"}, {"fx_bloom", "Graphics", "Lighting"}, {"fx_new", "Graphics", "For this game"},
        {"volume", "Audio", "Volume"}, {"button_prompts", "Controls", "Gamepad"}, {"pad_new", "Controls", "Gamepad"},
        {"sight", "Controls", "Sight"}, {"pad_fire", "Controls", "Gamepad buttons"}, {"pad_fire_2", "Controls", "Gamepad buttons"}, {"pad_coin", "Controls", "Gamepad buttons"},
        {"second_mouse", "Guns", "Mice and guns"}, {"open_gun_test", "Guns", "Mice and guns"}, {"open_keys_1", "Guns", "Keys and buttons"},
        {"open_keys_2", "Guns", "Keys and buttons"}, {"open_keyboard", "Guns", "Keys and buttons"}, {"gun_border", "Guns", "Border"},
        {"p1_up", "Player 1 keys", ""}, {"p1_up_also", "Player 1 keys", ""}, {"key_test", "Keyboard", ""}, {"telemetry", "Game", ""}};
    CHECK(all.size() == std::size(expected));
    for (size_t i = 0; i < all.size() && i < std::size(expected); i++)
        CHECK(all[i].id == expected[i][0] && all[i].group == expected[i][1] && all[i].section == expected[i][2]);

    // A control's second key on the row of its first; a switch by what it turns between
    for (const nico::Setting& s : all) {
        CHECK(s.beside == (s.id == "p1_up_also" || s.id == "pad_fire_2"));
        if (s.id == "second_mouse") CHECK(s.text() == "Off" && s.choices.size() == 2);
        if (s.id == "widest_picture") CHECK(s.label == "Widescreen");
    }
    // In the menu: Player 2 keys and Gun test, which nobody has here, have no row
    nico::Menu m;
    m.open(all);
    int top = 0, opens = 0;
    for (int i = 0; i < int(m.pages().size()); i++) top += m.parent(i) < 0;
    for (const nico::Setting& s : m.settings()) opens += s.kind == nico::Setting::Kind::Page;
    CHECK(top == 6 && opens == 2);
    // A game of no guns: its keys opened from Controls
    std::vector<nico::Setting> lever;
    lever.emplace_back().id = "key_fire", lever.back().group = "Keyboard", lever.back().kind = nico::Setting::Kind::Key;
    viewer::player_pages(lever);
    CHECK(lever.size() == 2 && lever[0].opens == "Keyboard" && lever[0].group == "Controls" && lever[1].group == "Keyboard");

    // What a game has no use for: whole ids only
    CHECK(viewer::left_out("fx_rain fx_torch", "fx_rain") && viewer::left_out("fx_rain fx_torch", "fx_torch"));
    CHECK(!viewer::left_out("fx_rainy my_fx_rain", "fx_rain") && !viewer::left_out("", "fx_rain") && !viewer::left_out("fx_rain", ""));
    CHECK(viewer::left_out("fx_rainy fx_rain", "fx_rain"));
}

// What does nothing as the others are is greyed with its reason, and keeps its value
static void test_idle() {
    using nico::Setting;
    using Key = nico::Menu::Key;
    auto make = [](const char* id, Setting::Kind kind, int value, std::vector<std::string> choices = {}) {
        Setting s;
        s.id = s.label = id, s.group = "Graphics", s.kind = kind, s.value = value, s.initial = 1, s.choices = std::move(choices), s.hint = "What it is";
        return s;
    };
    const std::vector<Setting> page = {
        make("fx_occlusion", Setting::Kind::Switch, 0),       make("fx_shadows", Setting::Kind::Switch, 1),
        make("shadow_map_quality", Setting::Kind::Choice, 1, {"High", "Performance"}),
        make("fx_ray_tracing", Setting::Kind::Choice, 1, {"Off", "Shadows", "Shadows + occlusion"}),
        make("fx_bounced_light", Setting::Kind::Switch, 1),   make("msaa", Setting::Kind::Choice, 0, {"MSAA 4x", "DLSS Quality"}),
        make("dlss_model", Setting::Kind::Choice, 0, {"Auto", "K"}),
    };
    nico::Menu m;
    m.idle_rule(viewer::tell_idle);
    m.lists(true);
    m.open(page);
    auto idle = [&](int i) { return !m.settings()[size_t(i)].idle.empty(); };
    // Shadows traced: the occlusion is still the picture's, the map is not used
    CHECK(!idle(0) && !idle(1) && idle(2) && !idle(3) && !idle(4) && !idle(5) && idle(6));
    CHECK(m.settings()[2].text() == "ray traced" && m.settings()[2].value == 1);
    // The occlusion traced too: its own switch does nothing, and is as it was after
    m.set(3, 2);
    CHECK(idle(0) && m.settings()[0].text() == "ray traced" && m.settings()[0].value == 0);
    m.take_changed();
    m.choose(0);
    CHECK(m.chosen() == 0);   // (to read why)
    m.key(Key::Right), m.key(Key::Accept), m.key(Key::Reset), m.set(0, 1);
    CHECK(!m.listing() && !m.open_list() && m.settings()[0].value == 0 && m.take_changed().empty());
    m.set(3, 0);
    CHECK(!idle(0) && m.settings()[0].text() == "off" && idle(4) && !idle(2));
    m.set(0, 1);
    CHECK(m.settings()[0].value == 1);
    m.set(1, 0);
    CHECK(idle(2) && m.settings()[2].text() == "Performance");   // (no shadows at all: its own value)
    m.refresh("msaa", 1);   // (changed elsewhere)
    CHECK(!idle(6));
    // A graphics card that traces no rays: greyed for good, and may be read
    std::vector<Setting> old = page;
    old[3].fixed = old[4].fixed = true, old[3].value = old[4].value = 0;
    m.open(old);
    CHECK(idle(3) && idle(4) && m.settings()[3].idle == "What it is" && !idle(0));
    m.choose(3);
    CHECK(m.chosen() == 3);
    m.key(Key::Accept), m.key(Key::ResetPage);
    CHECK(m.settings()[3].value == 0 && m.settings()[4].value == 0);
    // A game without ray tracing or shadows in its options: nothing is said on their account
    m.open({page[0], page[2], page[4]});
    CHECK(!idle(0) && !idle(1) && !idle(2));
}

int main() {
    test_idle();
    test_splash_and_play();
    test_pause();
    test_game_over();
    test_arcade();
    test_pad();
    test_pages();
    if (g_failed) return printf("%d checks failed\n", g_failed), 1;
    printf("frontend: all checks passed\n");
    return 0;
}
