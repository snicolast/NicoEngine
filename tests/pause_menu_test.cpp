// The pause menu of a game's own program (viewer/pause_menu.h): its keys, a
// pad's buttons and stick, and what each asks for. No window, no game.
#include <cstdio>

#include "pause_menu.h"

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

using viewer::PauseMenu;
using Key = PauseMenu::Key;

static nico::Pad pressed(int button) {
    nico::Pad p;
    p.connected = true;
    p.pressed[button] = p.down[button] = true;
    return p;
}

int main() {
    // Closed, nothing is asked
    PauseMenu m;
    CHECK(!m.is_open());
    CHECK(m.key(Key::Accept) == -1);
    CHECK(m.pad(pressed(nico::Pad::South)) == -1);

    // It opens on going on; Up and Down go round
    m.open();
    CHECK(m.is_open() && m.row() == PauseMenu::Resume);
    CHECK(m.key(Key::Up) == -1 && m.row() == PauseMenu::Exit);
    CHECK(m.key(Key::Down) == -1 && m.row() == PauseMenu::Resume);
    m.key(Key::Down);
    CHECK(m.key(Key::Accept) == PauseMenu::Options && !m.is_open());

    // Back goes on whatever is chosen: it never leaves the game
    m.open();
    m.key(Key::Up);
    CHECK(m.key(Key::Back) == PauseMenu::Resume && !m.is_open());
    m.open();
    CHECK(m.row() == PauseMenu::Resume);
    m.point(PauseMenu::Exit);
    m.point(7);   // (no such row)
    CHECK(m.row() == PauseMenu::Exit);
    CHECK(m.take(m.row()) == PauseMenu::Exit && !m.is_open());

    // A pad's cross and buttons, where the pad prints A and B
    m.open();
    CHECK(m.pad(pressed(nico::Pad::Down)) == -1 && m.row() == PauseMenu::Options);
    CHECK(m.pad(pressed(nico::Pad::South)) == PauseMenu::Options);
    m.open();
    CHECK(m.pad(pressed(nico::Pad::East)) == PauseMenu::Resume);
    m.open();
    nico::Pad nintendo = pressed(nico::Pad::East);
    nintendo.nintendo = true;
    m.key(Key::Down);
    CHECK(m.pad(nintendo) == PauseMenu::Options);

    // The stick: held as the menu opens it moves nothing; each push is one row
    nico::Pad stick;
    stick.connected = true;
    stick.stick[0][1] = 1;
    m.pad(stick);
    m.open();
    m.pad(stick);
    CHECK(m.row() == PauseMenu::Resume);
    stick.stick[0][1] = 0;
    m.pad(stick);
    stick.stick[0][1] = 1;
    m.pad(stick);
    m.pad(stick);
    CHECK(m.row() == PauseMenu::Options);

    if (g_failed) return printf("%d checks failed\n", g_failed), 1;
    printf("pause menu: all checks passed\n");
    return 0;
}
