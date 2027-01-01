// The frontend of a game's own program (viewer/frontend.h): its screens, its
// keys, a pad's buttons and stick, and what each asks for; and the pages of
// its options (viewer/player_pages.h). No window, no game.
#include <cstdio>

#include "frontend.h"
#include "pointer.h"
#include "experience.h"
#include "idle.h"
#include "player_pages.h"
#include "screen_options.h"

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
    for (const char* id : {"experience", "volume", "motion_smooth", "render_scale", "sight", "gun_border", "display_mode", "resolution", "vsync", "max_fps", "background_fps"})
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
    for (const char* id : {"second_mouse", "mouse_aim", "edge_reload", "mouse_confine"}) add(id, "Mouse", "");
    for (const char* id : {"sight", "sight_style", "sight_size", "sight_hide"}) add(id, "Crosshair", "");
    add("gun_outputs", "Gun test", ""), all.back().kind = nico::Setting::Kind::Kept, all.back().value = 1;
    viewer::player_pages(all, "A pad");
    const char* const expected[][3] = {
        {"widest_picture", "Display", "Screen"}, {"fx_gamma", "Display", "Picture"}, {"fx_sun", "Graphics", "Lighting"},
        {"shadow_map_quality", "Graphics", "Lighting"}, {"fx_bloom", "Graphics", "Lighting"}, {"fx_new", "Graphics", "For this game"},
        {"volume", "Audio", "Volume"}, {"button_prompts", "Controls", "Gamepad"}, {"pad_new", "Controls", "Gamepad"},
        {"sight", "Controls", "Sight"}, {"sight_style", "Controls", "Sight"}, {"pick_crosshair_1", "Controls", "Sight"}, {"pick_crosshair_2", "Controls", "Sight"},
        {"sight_hide", "Controls", "Sight"},
        {"second_mouse", "Guns", "Mice and guns"}, {"open_gun_test", "Guns", "Mice and guns"}, {"open_keys_1", "Guns", "Keys and buttons"},
        {"open_keys_2", "Guns", "Keys and buttons"}, {"gun_outputs", "Guns", "Recoil and border"}, {"gun_border", "Guns", "Recoil and border"},
        {"p1_up", "Player 1 keys", ""}, {"p1_up_also", "Player 1 keys", ""}, {"telemetry", "Game", ""},
        // (what a light gun game's pages do not list, where it came)
        {"key_test", "Keyboard", ""}, {"pad_fire", "Pad", ""}, {"pad_fire_2", "Pad", ""}, {"pad_coin", "Pad", ""}, {"mouse_aim", "Mouse", ""},
        {"edge_reload", "Mouse", ""}, {"mouse_confine", "Mouse", ""}, {"sight_size", "Crosshair", ""}};
    CHECK(all.size() == std::size(expected));
    for (size_t i = 0; i < all.size() && i < std::size(expected); i++)
        CHECK(all[i].id == expected[i][0] && all[i].unlisted == (i + 8 >= all.size()) && all[i].group == expected[i][1] && all[i].section == expected[i][2]);

    // A control's second key on the row of its first; a switch by what it turns between
    for (const nico::Setting& s : all) {
        CHECK(s.beside == (s.id == "p1_up_also" || s.id == "pad_fire_2"));
        if (s.id == "second_mouse") CHECK(s.text() == "Off" && s.choices.size() == 2);
        if (s.id == "widest_picture") CHECK(s.label == "Widescreen");
        if (s.id == "gun_outputs") CHECK(s.kind == nico::Setting::Kind::Switch && s.value == 1);
    }
    // In the menu: Player 2 keys and Gun test, which nobody has here, have no row
    nico::Menu m;
    m.open(all);
    int top = 0, opens = 0;
    for (int i = 0; i < int(m.pages().size()); i++) top += m.parent(i) < 0;
    for (const nico::Setting& s : m.settings()) opens += s.kind == nico::Setting::Kind::Page;
    CHECK(top == 6 && opens == 1);
    // A picture for a crosshair: asked for each time its row is accepted, and nothing to set or reset
    for (int i = 0; i < int(m.pages().size()); i++)
        if (m.pages()[size_t(i)] == "Controls") m.go_to(i);
    for (const int i : m.listed())
        if (m.settings()[size_t(i)].id == "pick_crosshair_2") m.choose(i);
    using Key = nico::Menu::Key;
    CHECK(m.settings()[size_t(m.chosen())].text() == "Choose PNG...");
    m.key(Key::Left), m.key(Key::Right), m.key(Key::Reset);
    CHECK(m.take_changed().empty() && !m.open_list());
    m.key(Key::Accept);
    CHECK(m.take_changed() == std::vector<std::string>{"pick_crosshair_2"} && m.is_open());
    // A key of the board's, listed nowhere, is still no player's
    for (nico::Setting& s : all)
        if (s.id == "key_test") s.value = 'T', s.fixed = true, s.label = "TEST";
    m.open(all);
    for (int i = 0; i < int(m.pages().size()); i++) {
        CHECK(m.pages()[size_t(i)] != "Keyboard");
        if (m.pages()[size_t(i)] == "Player 1 keys") m.go_to(i);
    }
    m.key(Key::Accept), m.heard('T');
    CHECK(m.note() == "T is always TEST" && m.take_changed().empty());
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

// Display, as The Lost World has it: its rows in its order, the sizes and the pictures a second
static void test_screen() {
    using nico::Setting;
    std::vector<Setting> all;
    for (const char* id : {"fx_filter_2d", "max_fps", "hd_screen", "msaa", "background_fps", "resolution", "motion_smooth", "fx_sharpen", "render_scale", "texture_filtering",
                           "fx_gamma", "vsync", "sync_monitor", "widest_picture", "display_mode", "fx_saturation"})
        all.emplace_back().id = id, all.back().group = std::string(id).rfind("fx_", 0) == 0 ? "Effects" : "Picture";
    all.emplace_back().id = "p1_up", all.back().group = "Player 1 keys", all.back().kind = Setting::Kind::Key;
    viewer::player_pages(all);
    const char* const rows[][2] = {{"display_mode", "Screen"}, {"resolution", "Screen"}, {"widest_picture", "Screen"}, {"render_scale", "Screen"}, {"motion_smooth", "Screen"},
                                   {"vsync", "Frame rate"}, {"max_fps", "Frame rate"}, {"sync_monitor", "Frame rate"}, {"background_fps", "Frame rate"},
                                   {"msaa", "Smoothing"}, {"texture_filtering", "Smoothing"}, {"fx_filter_2d", "Smoothing"}, {"hd_screen", "Smoothing"},
                                   {"fx_saturation", "Picture"}, {"fx_gamma", "Picture"}, {"fx_sharpen", "Picture"}};
    for (size_t i = 0; i < std::size(rows); i++) CHECK(all[i].group == "Display" && all[i].id == rows[i][0] && all[i].section == rows[i][1]);

    // A size is one number, and the larger the size the larger it is
    const int full = viewer::size_number(1920, 1080);
    CHECK(full == 19201080 && viewer::size_w(full) == 1920 && viewer::size_h(full) == 1080 && viewer::size_name(full) == "1920 x 1080");
    CHECK(viewer::size_number(0, 5) == 0 && viewer::size_number(5, -1) == 0 && viewer::size_number(5, 10000) == 0 && viewer::size_number(15360, 8640) == 153608640);
    CHECK(viewer::size_number(1280, 1024) > viewer::size_number(1280, 720) && viewer::size_number(1360, 768) > viewer::size_number(1280, 1024));
    const std::vector<int> sizes = {viewer::size_number(640, 480), viewer::size_number(1280, 720), full};
    CHECK(viewer::nearest_size(sizes, full) == full && viewer::nearest_size(sizes, viewer::size_number(3840, 2160)) == full);
    CHECK(viewer::nearest_size(sizes, viewer::size_number(1366, 768)) == sizes[1] && viewer::nearest_size({}, 77) == 77);

    // Borderless is as large as the desktop, whatever the size says; it is there again in a window
    Setting mode, size;
    mode.id = "display_mode", mode.kind = Setting::Kind::Choice, mode.choices = {"Window", "Borderless", "Fullscreen"}, mode.value = 1;
    size.id = "resolution", size.kind = Setting::Kind::Choice, size.numbers = sizes, size.choices = {"640 x 480", "1280 x 720", "1920 x 1080"};
    size.value = sizes[1], size.unit = "2560 x 1440";
    nico::Menu m;
    m.idle_rule(viewer::tell_idle);
    m.open({mode, size});
    CHECK(!m.settings()[1].idle.empty() && m.settings()[1].text() == "2560 x 1440");
    m.set(1, full);
    CHECK(m.settings()[1].value == sizes[1]);
    m.set(0, 0);
    CHECK(m.settings()[1].idle.empty() && m.settings()[1].text() == "1280 x 720");
    m.refresh("display_mode", 1);   // (F11)
    CHECK(!m.settings()[1].idle.empty());

    // Sync to monitor shows the game's frames as they are: Motion Smooth and Max FPS wait, as they were
    {
        std::vector<Setting> rate(3);
        rate[0].id = "motion_smooth", rate[1].id = "max_fps", rate[2].id = "sync_monitor";
        for (Setting& s : rate) s.kind = Setting::Kind::Switch, s.value = 1;
        viewer::tell_idle(rate);
        CHECK(!rate[0].idle.empty() && rate[0].text() == "Original" && !rate[1].idle.empty() && rate[2].idle.empty());
        CHECK(rate[0].value == 1 && rate[1].value == 1);
        rate[2].value = 0;
        viewer::tell_idle(rate);
        CHECK(rate[0].idle.empty() && rate[1].idle.empty());
    }

    // What a program's game does not use yet is greyed too, whatever else there is; its value stays
    std::vector<nico::Setting> yet = {m.settings()[0], m.settings()[1]};
    yet[0].id = "pad_aim_assist", yet[0].value = 1;
    viewer::tell_idle(yet), viewer::tell_not_yet(yet, "pad_other pad_aim_assist");
    CHECK(yet[0].idle == "Not in this game yet" && yet[0].value == 1 && yet[1].idle.empty());
    viewer::tell_idle(yet), viewer::tell_not_yet(yet, "");
    CHECK(yet[0].idle.empty());

    // An older file's Max FPS was a place in a list; the numbers of now are as they are
    CHECK(viewer::max_fps_from_file(0) == 0 && viewer::max_fps_from_file(1) == 120 && viewer::max_fps_from_file(2) == 90 && viewer::max_fps_from_file(3) == 60);
    for (const int n : viewer::MAX_FPS) CHECK(viewer::max_fps_from_file(n) == n);

    using Rate = viewer::PictureRate;
    auto near = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
    // With Vsync the refreshes keep the time, and Max FPS is in whole ones
    CHECK(Rate({true, true, 0, 120, false}).interval() == 0 && Rate({true, true, 0, 120, false}).refreshes(120) == 1);
    CHECK(Rate({true, true, 60, 120, false}).interval() == 0 && Rate({true, true, 60, 120, false}).refreshes(119.9) == 2);
    CHECK(Rate({true, true, 30, 144, false}).refreshes(144) == 5 && Rate({true, true, 240, 120, false}).refreshes(120) == 1);
    CHECK(Rate({true, true, 120, 120, false}).refreshes(118) == 1 && Rate({true, true, -1, 120, false}).refreshes(120) == 1);
    CHECK(Rate({true, false, 60, 120, false}).refreshes(120) == 1 && Rate({true, true, 60, 0, false}).refreshes(0) == 1);
    CHECK(near(Rate({true, true, 60, 120, false}).budget(2), 2 / 120.0) && Rate({true, true, 0, 0, false}).budget(1) == 0);
    // Without it the program does: the monitor's rate, a number, or none
    CHECK(near(Rate({false, true, 0, 144, false}).interval(), 1 / 144.0) && near(Rate({false, true, 0, 0, false}).interval(), 1 / 60.0));
    CHECK(near(Rate({false, true, 90, 144, false}).interval(), 1 / 90.0) && Rate({false, true, 90, 144, false}).refreshes(144) == 1);
    CHECK(near(Rate({false, true, 240, 60, false}).interval(), 1 / 240.0) && near(Rate({false, true, 90, 144, false}).budget(1), 1 / 90.0));
    CHECK(Rate({false, true, -1, 144, false}).interval() == 0 && Rate({false, true, -1, 144, false}).budget(1) == 0);
    CHECK(near(Rate({false, false, -1, 144, false}).interval(), 1 / 144.0));   // (the menus, or no Motion Smooth: no more than the monitor shows)
    // Behind another window: 30 at most, whatever the rest says, and no more than was asked
    for (const bool vsync : {true, false})
        for (const int fps : viewer::MAX_FPS) {
            const Rate r{vsync, true, fps, 120, true};
            CHECK(near(r.interval(), 1 / 30.0) && r.refreshes(30) == 1 && near(r.budget(1), 1 / 30.0));
        }
}

static void test_pointer() {
    using viewer::Pointer;
    Pointer p;
    nico::Pad pad;
    Pointer::Now menu, game;
    menu.menus = true;
    game.plays = true;
    p.look(pad, 500, 300, false);
    CHECK(!p.by_pad() && p.shown(menu));
    // A pad's button, stick or trigger hides it in the menus. The mouse brings it back once it really moves
    pad.pressed[nico::Pad::Down] = true;
    p.look(pad, 500, 300, false);
    CHECK(p.by_pad() && !p.shown(menu));
    pad.pressed[nico::Pad::Down] = false;
    p.look(pad, 502, 299, false);
    CHECK(p.by_pad());
    p.look(pad, 503, 299, false);
    CHECK(!p.by_pad() && p.shown(menu));
    pad.stick[0][1] = 0.9f;
    p.look(pad, 503, 299, false);
    CHECK(p.by_pad());
    p.look(pad, 540, 299, false);   // (held there: the mouse has it)
    CHECK(!p.by_pad());
    pad.stick[0][1] = 0;
    p.look(pad, 540, 299, false);
    CHECK(!p.by_pad());
    pad.trigger[1] = 1;
    p.look(pad, 540, 299, false);
    CHECK(p.by_pad());
    p.look(pad, 540, 299, true);    // a click
    CHECK(!p.by_pad());
    pad.trigger[1] = 0;
    p.look(pad, 540, 299, false);
    pad.pressed[nico::Pad::South] = true;
    p.look(pad, 540, 299, false);
    CHECK(p.by_pad());
    p.key();
    CHECK(!p.by_pad());
    // A game's own program: not seen while it plays, with sights or without, unless on the inspector's panel
    CHECK(p.shown({}) && p.shown(game));
    game.player = true;
    CHECK(!p.shown(game));
    game.panels = true;
    CHECK(p.shown(game));
    game.on_picture = true;
    CHECK(!p.shown(game));
    // The editor: gone on the picture of a game that is aimed at, and only there
    game.player = false;
    CHECK(p.shown(game));
    game.aimed = true;
    CHECK(!p.shown(game));
    game.on_picture = false;
    CHECK(p.shown(game));
    game.panels = false;
    CHECK(!p.shown(game));
    // The splash, and several mice with a mark each
    menu.marks = true;
    CHECK(!p.shown(menu));
    menu.marks = false, menu.splash = true;
    CHECK(!p.shown(menu));
}

int main() {
    test_pointer();
    test_screen();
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
