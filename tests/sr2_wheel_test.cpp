// Sega Rally 2's steering wheel inside the engine (model3/games/sr2/
// live_wheel.h), with the game's own wheel code as it is and no wheel plugged
// in: SDL makes one up (its virtual joysticks), which is turned and pressed
// by hand here. What is tried is what the engine adds: telling that code of
// the joysticks, reading it for the drive and for a menu, and its setup as a
// page of the engine's menu (its rows, its window, what a menu asks of it).
//
// It writes the wheel's file (save/wheel.ini) as the game does: in a folder
// of its own, made here and taken away at the end.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "live_wheel.h"
#include "sdl_devices.h"
#include "wheel.h"   // (the game's: what its own menu would list)

// (the game's wheel code adds up here the time its calls to the motor take)
double g_vibration_seconds = 0;

using nico::Ask;
using nico::Menu;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

namespace fs = std::filesystem;

nico::SdlDevices g_devices;

// The devices read, then the wheel for a menu or for the drive
std::vector<Menu::Key> menu_read(bool in_front = true) {
    g_devices.poll(in_front);
    return game::wheel_in_menu(in_front);
}
game::WheelNow drive_read(bool driving = true) {
    g_devices.poll(true);
    return game::wheel_drive(driving);
}
// A while goes by with a menu up
void menu_wait(int ms) {
    for (int t = 0; t < ms; t += 20) {
        SDL_Delay(20);
        menu_read();
    }
}

int row_of(const std::vector<nico::Row>& rows, const char* label) {
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i].label == label) return int(i);
    return -1;
}
nico::Row row(const char* label) {
    const std::vector<nico::Row> rows = game::wheel_page();
    const int i = row_of(rows, label);
    return i >= 0 ? rows[size_t(i)] : nico::Row{};
}
void ask(Ask::What what, const char* label, int by = 0) { game::wheel_page_ask({what, 0, label ? row_of(game::wheel_page(), label) : 0, by}); }

bool plain(const std::string& s) {
    for (const char c : s)
        if (static_cast<unsigned char>(c) >= 0x80) return false;
    return true;
}

int run() {
    // Nobody to tell of the joysticks: no wheel, no page, and nothing breaks
    CHECK(!game::wheel_devices(nullptr) && !game::wheel_page_on());
    CHECK(game::wheel_page().empty() && !game::wheel_page_prompt().on && game::wheel_in_menu(true).empty() && !game::wheel_drive(true).connected);
    game::wheel_page_ask({Ask::What::Change, 0, 1, 1});
    // Devices that did not start have no joysticks to tell of
    CHECK(!game::wheel_devices(&g_devices) && !game::wheel_page_on());
    CHECK(!game::wheel_devices(nullptr));
    if (!g_devices.init()) {
        printf("FAILED: SDL could not start (%s)\n", SDL_GetError());
        return 1;
    }
    CHECK(game::wheel_devices(&g_devices) && game::wheel_page_on());
    CHECK(game::wheel_devices(&g_devices));   // (again: as it is)

    // The page with no wheel plugged in: the rows of the game's own menu, in plain letters
    std::vector<nico::Row> rows = game::wheel_page();
    const std::vector<WheelRow> theirs = wheel_rows();
    CHECK(rows.size() == theirs.size() && rows.size() >= 15);
    for (size_t i = 0; i < rows.size() && i < theirs.size(); i++) {
        CHECK(rows[i].label == theirs[i].label && rows[i].group == theirs[i].group && rows[i].fill == theirs[i].fill);
        CHECK(plain(rows[i].group) && plain(rows[i].label) && plain(rows[i].value) && plain(rows[i].hint) && !rows[i].hint.empty());
    }
    CHECK(row_of(rows, "WHEEL SETUP") == 0 && rows[0].group == "SETUP");
    CHECK(row("STEERING").group == "CONTROLS" && row("STEERING").meter == nico::Row::Meter::None && row("STEERING").fill < 0);
    CHECK(row("GAIN").group == "FORCE FEEDBACK" && row("GAIN").value == "70%" && std::fabs(row("GAIN").fill - 0.7f) < 0.001f);
    CHECK(row("WHEEL ROTATION").value == "270 deg");   // (the game's degree sign)
    // A control chosen with nothing to listen to: no window, and its row says so
    ask(Ask::What::Change, "GEAR 4", 1);
    CHECK(!game::wheel_page_prompt().on && row("GEAR 4").value == "NO WHEEL FOUND" && row("GEAR 3").value == "NONE");
    CHECK(menu_read().empty() && !drive_read().connected);

    // A wheel is plugged in: three axes (the pedals let go), twelve buttons, a hat
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_WHEEL;
    desc.naxes = 3, desc.nbuttons = 12, desc.nhats = 1;
    desc.name = "Made-up wheel";
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Joystick* joy = id ? SDL_OpenJoystick(id) : nullptr;
    CHECK(joy != nullptr);
    if (!joy) return 1;
    auto axis = [&](int a, float v) { SDL_SetJoystickVirtualAxis(joy, a, Sint16(std::lround(v * 32767.0f))); };
    auto button = [&](int b, bool down) { SDL_SetJoystickVirtualButton(joy, b, down); };
    axis(1, -1), axis(2, -1);
    drive_read();
    game::WheelNow now = drive_read();
    CHECK(now.connected && std::fabs(now.steer) < 0.01f && now.gas < 0.01f && now.brake < 0.01f && !now.view && !now.handbrake);
    CHECK(fs::exists("save/wheel.ini"));   // (the game's file, written with what a wheel has at first)

    // The drive: the wheel turned and the accelerator down reach the game, and not when it is not driven
    axis(0, 0.5f), axis(1, 1);
    now = drive_read();
    CHECK(std::fabs(now.steer - 0.5f) < 0.02f && now.gas > 0.98f && now.brake < 0.01f);
    button(3, true), button(4, true);
    now = drive_read();
    CHECK(now.view && !now.handbrake && now.shift_up && !now.shift_down);
    button(1, true);
    now = drive_read();
    CHECK(now.view && now.handbrake && !now.shift_up);   // (the paddle: once)
    now = drive_read(false);
    CHECK(now.connected && now.steer == 0 && now.gas == 0 && !now.view);
    // ...and the page shows what each control reads now
    menu_read();
    CHECK(row("STEERING").meter == nico::Row::Meter::Turn && std::fabs(row("STEERING").live - 0.5f) < 0.02f && row("STEERING").value == "AXIS 0 - WHEEL");
    CHECK(row("ACCELERATOR").meter == nico::Row::Meter::Travel && row("ACCELERATOR").live > 0.98f && row("BRAKE").live < 0.01f);
    CHECK(row("VIEW CHANGE").meter == nico::Row::Meter::Button && row("VIEW CHANGE").live == 1 && row("VIEW CHANGE").value == "BUTTON 3 - WHEEL");
    CHECK(row("START").meter == nico::Row::Meter::Button && row("START").live == 0);
    button(3, false), button(1, false), button(4, false);
    axis(0, 0), axis(1, -1);
    menu_read();
    CHECK(row("VIEW CHANGE").live == 0 && std::fabs(row("STEERING").live) < 0.01f);

    // In a menu its hat chooses, two buttons accept and go back and the paddles turn the pages: with the window in front
    using Key = Menu::Key;
    SDL_SetJoystickVirtualHat(joy, 0, SDL_HAT_DOWN);
    CHECK(menu_read() == std::vector<Key>{Key::Down});
    SDL_SetJoystickVirtualHat(joy, 0, SDL_HAT_LEFT);
    CHECK(menu_read() == std::vector<Key>{Key::Left});
    SDL_SetJoystickVirtualHat(joy, 0, SDL_HAT_CENTERED);
    CHECK(menu_read().empty());
    button(0, true);
    CHECK(menu_read() == std::vector<Key>{Key::Accept});
    CHECK(menu_read().empty());   // (held: once)
    button(0, false), button(2, true);
    CHECK(menu_read() == std::vector<Key>{Key::Back});
    button(2, false), button(5, true);
    CHECK(menu_read() == std::vector<Key>{Key::PrevPage});
    button(5, false), button(4, true);
    CHECK(menu_read() == std::vector<Key>{Key::NextPage});
    button(4, false);
    menu_read();
    button(0, true);
    CHECK(menu_read(false).empty());   // (behind another window: nothing)
    button(0, false);
    menu_read();
    button(9, true);
    CHECK(menu_read().empty());   // (START: nothing of this menu's)
    button(9, false);
    menu_read();
    // (and none of it reached the game)
    CHECK(wheel_state().steer == 0 && !wheel_state().start && !wheel_state().shift_up);

    // A control's row asked to change: the game's window, which listens to the wheel
    ask(Ask::What::Change, "VIEW CHANGE", 1);
    nico::Prompt p = game::wheel_page_prompt();
    CHECK(p.on && p.kicker == "SET CONTROL" && p.title == "VIEW CHANGE" && !p.action.empty() && !p.hint.empty() && p.choices.empty() && p.steps == 0);
    CHECK(p.time_left > 0.9f && p.time_left <= 1.0f && p.done.empty() && p.note.empty());
    menu_wait(500);   // (the devices settle first)
    button(0, true);   // the button that accepts in a menu: while it listens, it is the control's
    CHECK(menu_read().empty());
    p = game::wheel_page_prompt();
    CHECK(p.on && p.done == "BUTTON 0  -  WHEEL" && p.progress == 1);
    button(0, false);
    CHECK(row("VIEW CHANGE").value == "BUTTON 0 - WHEEL");
    menu_wait(1300);   // (shown for a moment, then the window goes by itself)
    CHECK(!game::wheel_page_prompt().on);
    // The steering by an axis, with how far it got on the way
    ask(Ask::What::Change, "STEERING", -1);
    CHECK(game::wheel_page_prompt().on && game::wheel_page_prompt().title == "STEERING");
    menu_wait(500);
    axis(0, 0.1f);
    menu_read();
    p = game::wheel_page_prompt();
    CHECK(p.on && p.done.empty() && p.progress > 0.3f && p.progress < 0.8f && p.moving == "MADE-UP WHEEL  -  AXIS 0");
    axis(0, 0.4f);
    menu_read();
    CHECK(game::wheel_page_prompt().done == "AXIS 0  -  WHEEL");
    // Asked to stop: the window goes at once
    ask(Ask::What::Stop, nullptr);
    CHECK(!game::wheel_page_prompt().on);
    axis(0, 0);
    ask(Ask::What::Change, "START", 1);
    CHECK(game::wheel_page_prompt().on);
    ask(Ask::What::Stop, nullptr);
    CHECK(!game::wheel_page_prompt().on && row("START").value == "BUTTON 9 - WHEEL");
    // A control cleared has none; a setting is not cleared
    ask(Ask::What::Clear, "START");
    CHECK(row("START").value == "NONE" && row("START").meter == nico::Row::Meter::None);
    ask(Ask::What::Clear, "GAIN");
    CHECK(row("GAIN").value == "70%");

    // The settings among the rows change by a step each way, and are kept in the game's file
    ask(Ask::What::Change, "GAIN", -1);
    CHECK(row("GAIN").value == "65%" && std::fabs(row("GAIN").fill - 0.65f) < 0.001f);
    ask(Ask::What::Change, "GAIN", 1);
    ask(Ask::What::Change, "GAIN", 7);   // (more than a step asked: a step)
    CHECK(row("GAIN").value == "75%");
    ask(Ask::What::Change, "WHEEL ROTATION", 1);
    CHECK(row("WHEEL ROTATION").value == "360 deg");
    ask(Ask::What::Change, "INVERT FORCES", 1);
    CHECK(row("INVERT FORCES").value == "ON");
    {
        std::string text;
        if (FILE* f = fopen("save/wheel.ini", "rb")) {
            char buf[4096];
            for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
            fclose(f);
        }
        CHECK(text.find("view = 0") != std::string::npos && text.find("start = -1") != std::string::npos);
    }
    // The game's force feedback mode is a row as any other: its strengths count once it is ENHANCED
    CHECK(row("FFB MODE").group == "FORCE FEEDBACK" && row("FFB MODE").value == "ARCADE" && row("SELF ALIGNING").fill < 0);
    ask(Ask::What::Change, "FFB MODE", 1);
    CHECK(row("FFB MODE").value == "ENHANCED" && row("SELF ALIGNING").value == "70%" && std::fabs(row("SELF ALIGNING").fill - 0.7f) < 0.001f);
    ask(Ask::What::Change, "FFB MODE", -1);
    CHECK(row("FFB MODE").value == "ARCADE" && row("SELF ALIGNING").fill < 0);
    // A row that is not there: nothing
    game::wheel_page_ask({Ask::What::Change, 0, 99, 1});
    game::wheel_page_ask({Ask::What::Clear, 0, -1, 0});
    CHECK(!game::wheel_page_prompt().on);

    // WHEEL SETUP: a window with steps and choices, gone through by answering
    ask(Ask::What::Change, "WHEEL SETUP", 1);
    p = game::wheel_page_prompt();
    CHECK(p.on && p.kicker == "WHEEL SETUP" && p.title == "WHEEL SETUP" && p.choices == std::vector<std::string>{"START"} && p.steps == 0);
    CHECK(p.lines.size() == 1 && p.lines[0].rfind("Made-up wheel", 0) == 0);
    game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    p = game::wheel_page_prompt();
    CHECK(p.on && p.title == "STEERING" && p.step == 1 && p.steps == 10 && p.choices == std::vector<std::string>{"SKIP"} && p.time_left < 0);
    game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    p = game::wheel_page_prompt();
    CHECK(p.on && p.title == "WHEEL ROTATION" && p.step == 2 && plain(p.hint) && p.hint.find("(90 deg)") != std::string::npos);
    // The rotation measured from a quarter turn held still, and answered while the game still shows it: on to the next step
    axis(0, 0.25f);
    menu_wait(800);
    p = game::wheel_page_prompt();
    CHECK(p.title == "WHEEL ROTATION" && p.done.empty() && p.progress > 0.2f && p.progress < 0.9f);
    menu_wait(1000);
    p = game::wheel_page_prompt();
    CHECK(p.title == "WHEEL ROTATION" && p.done == "720 deg WHEEL ROTATION" && row("WHEEL ROTATION").value == "720 deg");
    axis(0, 0);
    // A step's control taken, and answered while the game still shows it: on to the next step, and no further
    game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    CHECK(game::wheel_page_prompt().title == "ACCELERATOR");
    menu_wait(500);
    axis(1, 1);
    menu_read();
    CHECK(game::wheel_page_prompt().done == "AXIS 1  -  WHEEL" && game::wheel_page_prompt().step == 3);
    game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    p = game::wheel_page_prompt();
    CHECK(p.on && p.title == "BRAKE" && p.step == 4 && p.done.empty());
    menu_wait(1300);
    CHECK(game::wheel_page_prompt().title == "BRAKE");
    axis(1, -1);
    // ...and the rest skipped: what the setup says it set has each thing once
    for (int i = 0; i < 20 && game::wheel_page_prompt().on && game::wheel_page_prompt().title != "ALL SET"; i++) game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    p = game::wheel_page_prompt();
    CHECK((p.lines == std::vector<std::string>{"WHEEL ROTATION: 720 deg", "ACCELERATOR: AXIS 1  -  WHEEL", "H SHIFTER: NONE", "FORCE FEEDBACK: NONE"}));
    ask(Ask::What::Stop, nullptr);
    CHECK(!game::wheel_page_prompt().on);
    // ...to its end, every step skipped (this wheel has no motor: the test of the forces is left out by the game)
    ask(Ask::What::Change, "WHEEL SETUP", 1);
    std::vector<std::string> titles;
    for (int i = 0; i < 20 && game::wheel_page_prompt().on && game::wheel_page_prompt().title != "ALL SET"; i++) {
        titles.push_back(game::wheel_page_prompt().title);
        CHECK(game::wheel_page_prompt().choices.size() == 1);
        game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    }
    CHECK((titles == std::vector<std::string>{"WHEEL SETUP", "STEERING", "WHEEL ROTATION", "ACCELERATOR", "BRAKE", "HAND BRAKE", "SHIFT UP", "SHIFT DOWN", "GEAR 1", "VIEW CHANGE"}));
    p = game::wheel_page_prompt();
    CHECK(p.on && p.title == "ALL SET" && p.choices == std::vector<std::string>{"FINISH"} && p.steps == 0 && p.lines.size() == 2);
    if (p.lines.size() == 2) CHECK(p.lines[0] == "H SHIFTER: NONE" && p.lines[1] == "FORCE FEEDBACK: NONE");
    game::wheel_page_ask({Ask::What::Choose, 0, 0, 0});
    CHECK(!game::wheel_page_prompt().on && row("WHEEL SETUP").value == "START");

    // The whole way round with the engine's menu: its keys ask, the game answers, the menu shows it
    {
        Menu m;
        m.open({}, {}, {game::WHEEL_PAGE});
        CHECK(m.pages() == std::vector<std::string>{"Wheel"} && m.own() == 0);
        auto turn = [&] {
            for (const Ask& a : m.take_asks()) game::wheel_page_ask(a);
            return m.shows(game::wheel_page(), game::wheel_page_prompt());
        };
        CHECK(turn() && m.row() == 0);
        const int gain = row_of(m.rows(), "GAIN");
        for (int i = 0; i < gain; i++) m.key(Key::Down);
        CHECK(m.row() == gain && m.rows()[size_t(gain)].value == "75%");
        m.key(Key::Left);
        CHECK(turn() && m.rows()[size_t(gain)].value == "70%");
        // The wheel's own hat and buttons drive it: up from the row after START is START, and its accept button makes it listen
        const int start = row_of(m.rows(), "START");
        CHECK(start >= 0 && start < gain);
        for (int i = gain; i > start + 1; i--) m.key(Key::Up);
        SDL_SetJoystickVirtualHat(joy, 0, SDL_HAT_UP);
        for (const Key k : menu_read()) m.key(k);
        SDL_SetJoystickVirtualHat(joy, 0, SDL_HAT_CENTERED);
        button(0, true);
        for (const Key k : menu_read()) m.key(k);
        button(0, false);
        CHECK(m.row() == start && m.rows()[size_t(m.row())].label == "START");
        CHECK(turn() && m.prompt().on && m.prompt().title == "START");
        menu_wait(500);
        button(9, true);
        for (const Key k : menu_read()) m.key(k);
        button(9, false);
        CHECK(turn() && m.prompt().done == "BUTTON 9  -  WHEEL" && m.rows()[size_t(m.row())].value == "BUTTON 9 - WHEEL");
        // Accept on what was just taken: the window goes at once, without waiting for its moment
        m.key(Key::Accept);
        CHECK(turn() && !m.prompt().on);
        // Closed with the window up: the game takes it away
        m.key(Key::Accept);
        CHECK(turn() && m.prompt().on);
        m.close();
        turn();
        CHECK(!game::wheel_page_prompt().on);
    }

    // The wheel unplugged: the game is told, the page stays
    SDL_CloseJoystick(joy);
    CHECK(SDL_DetachVirtualJoystick(id));
    CHECK(!drive_read().connected && game::wheel_page_on() && row("STEERING").meter == nico::Row::Meter::None);
    // The devices taken away: no page any more
    CHECK(!game::wheel_devices(nullptr) && !game::wheel_page_on() && game::wheel_page().empty());
    g_devices.shutdown();
    return 0;
}

}   // namespace

int main() {
    // A folder of its own for the game's file
    std::error_code ignored;
    const fs::path dir = fs::temp_directory_path(ignored) / ("nico_wheel_test_" + std::to_string(SDL_GetTicksNS() % 1000000007ull));
    fs::create_directories(dir, ignored);
    const fs::path was = fs::current_path(ignored);
    fs::current_path(dir, ignored);
    if (ignored) {
        printf("FAILED: no folder to work in (%s)\n", dir.string().c_str());
        return 1;
    }
    const int broke = run();
    fs::current_path(was, ignored);
    fs::remove_all(dir, ignored);
    if (broke || g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("sr2 wheel: the game's wheel code told of a wheel, read for the drive and for a menu, and its setup as a page of the menu all as expected\n");
    return 0;
}
