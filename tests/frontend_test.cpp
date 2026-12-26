// The frontend of a game's own program (viewer/frontend.h): its screens, its
// keys, a pad's buttons and stick, and what each asks for. No window, no game.
#include <cstdio>

#include "frontend.h"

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
    f.open(Screen::Pause);
    CHECK(f.row() == 0);
    f.point(3);
    f.point(7), f.point(-1);   // (no such rows)
    CHECK(f.row() == 3);
    CHECK(f.take(7) == Does::Nothing);
    CHECK(f.take(2) == Does::MainMenu && f.is_open());
    CHECK(f.take(1) == Does::Options && f.is_open());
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

int main() {
    test_splash_and_play();
    test_pause();
    test_pad();
    if (g_failed) return printf("%d checks failed\n", g_failed), 1;
    printf("frontend: all checks passed\n");
    return 0;
}
