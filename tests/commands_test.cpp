// The viewer's commands (viewer/commands.h): no key runs two of them at once,
// each command is in the table once, and a key with Ctrl or Shift finds the
// command it should. No window, no game.
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <tuple>

#include <windows.h>

#include "commands.h"

static int g_failed = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                \
        }                                                              \
    } while (0)

using viewer::Cmd;

static Cmd found(unsigned vk, bool ctrl, bool shift, bool playing) {
    const viewer::Command* c = viewer::find(vk, ctrl, shift, playing);
    return c ? c->cmd : Cmd::None;
}

// Every command once; a line of the help says something; a key is bound to
// one command alone in each of the two ways the viewer is in
static void test_table() {
    std::set<Cmd> seen;
    std::map<std::tuple<int, uint16_t, uint8_t>, const viewer::Command*> keys;
    for (const viewer::Command& c : viewer::commands()) {
        CHECK(c.keys && c.keys[0]);
        CHECK(c.help && c.help[0]);
        CHECK(c.group && c.group[0]);
        CHECK(c.flags & (viewer::Frame | viewer::Game));
        if (c.flags & viewer::Game) CHECK(c.in_game && c.in_game[0]);   // (the options say what the key does)
        if (c.cmd == Cmd::None) {
            CHECK(c.binding[0].vk == 0);   // (a line of the help alone)
            continue;
        }
        CHECK(seen.insert(c.cmd).second);
        CHECK(c.binding[0].vk != 0);
        for (int playing = 0; playing < 2; playing++) {
            if (!(c.flags & (playing ? viewer::Game : viewer::Frame))) continue;
            for (const viewer::Binding& b : c.binding)
                if (b.vk) {
                    // (one key twice: only the editor's and a game's own program's, which has not the editor's)
                    const auto [other, first] = keys.insert({{playing, b.vk, b.mods}, &c});
                    CHECK(first || (!(other->second->flags & viewer::Player) && (c.flags & viewer::Player)));
                }
        }
    }
    CHECK(seen.size() == size_t(Cmd::None));   // (every command but None is in the table)
    // The groups come one after another, as the help draws them
    std::set<std::string> groups;
    const char* last = "";
    for (const viewer::Command& c : viewer::commands()) {
        if (std::strcmp(c.group, last) != 0) CHECK(groups.insert(c.group).second);
        last = c.group;
    }
}

// The keys as they were before the table
static void test_find() {
    CHECK(found('3', false, false, false) == Cmd::ShadeWire);
    CHECK(found('M', true, false, false) == Cmd::ModOn);   // (a key alone, whatever is held)
    CHECK(found('Z', false, false, false) == Cmd::Pivot);   // (Z alone: Center or Pivot, as Unity's; with Ctrl the undo still)
    CHECK(found('Z', true, false, false) == Cmd::Undo);
    CHECK(found('Z', true, true, false) == Cmd::Redo);
    CHECK(found('Y', true, false, false) == Cmd::Redo);
    CHECK(found('Y', true, true, false) == Cmd::Redo);
    CHECK(found(VK_BACK, false, false, false) == Cmd::Restore);
    CHECK(found(VK_BACK, false, true, false) == Cmd::Restore);
    CHECK(found(VK_BACK, true, false, false) == Cmd::ClearMod);
    CHECK(found(VK_ADD, false, false, false) == Cmd::Wider);
    CHECK(found(VK_OEM_PLUS, false, false, false) == Cmd::Wider);
    CHECK(found(VK_SUBTRACT, false, false, false) == Cmd::Narrower);
    CHECK(found(VK_ESCAPE, false, false, false) == Cmd::LetGo);
    CHECK(found(VK_F11, false, false, false) == Cmd::FullScreen);
    CHECK(found('A', false, false, false) == Cmd::None);   // (flying)
    // While the game plays: only what the viewer keeps from it
    CHECK(found(VK_ESCAPE, false, false, true) == Cmd::Hold);
    CHECK(found(VK_F5, false, false, true) == Cmd::Play);
    CHECK(found(VK_F1, false, false, true) == Cmd::Options);
    CHECK(found(VK_TAB, false, false, true) == Cmd::Panel);
    CHECK(found(VK_F7, false, false, true) == Cmd::Width);
    CHECK(found(VK_F12, false, false, true) == Cmd::Shot);
    CHECK(found('M', false, false, true) == Cmd::ModOn);
    CHECK(found('T', false, false, true) == Cmd::Pack);
    CHECK(found('P', false, false, true) == Cmd::PlayPlace);
    CHECK(found('P', false, false, false) == Cmd::None);   // (a held frame: the editor's picture is there already)
    CHECK(found('O', false, false, false) == Cmd::Open);
    CHECK(found('O', true, false, false) == Cmd::OpenProject);   // (Ctrl+O: a project, O alone a snapshot)
    CHECK(found('O', true, false, true) == Cmd::None);
    CHECK(found('3', false, false, true) == Cmd::None);
    CHECK(found('Z', true, false, true) == Cmd::None);
    CHECK(found(VK_F2, false, false, true) == Cmd::None);
    // Repeating: the lens alone
    for (const viewer::Command& c : viewer::commands())
        CHECK(((c.flags & viewer::Repeats) != 0) == (c.cmd == Cmd::Wider || c.cmd == Cmd::Narrower));
}

// A game's own program: what a player has there, and nothing of the editor's
static void test_player() {
    auto in_player = [](unsigned vk, bool ctrl = false) {
        const viewer::Command* c = viewer::find(vk, ctrl, false, true, true);
        return c ? c->cmd : Cmd::None;
    };
    CHECK(in_player(VK_ESCAPE) == Cmd::Hold);
    // (the engine's own options and keys: only in a program built for who develops it)
    for (const auto& [vk, cmd] : {std::pair(unsigned(VK_F1), Cmd::Options), std::pair(unsigned(VK_TAB), Cmd::Panel),
                                  std::pair(unsigned(VK_F7), Cmd::Width), std::pair(unsigned('T'), Cmd::Pack)}) {
        CHECK(in_player(vk) == Cmd::None);
        const viewer::Command* c = viewer::find(vk, false, false, true, true, true);
        CHECK(c && c->cmd == cmd);
    }
    // F9 is Motion Smooth's check in the editor and the look back with Shift; a
    // debug player has only the look back, the players' own program neither
    for (const bool shift : {false, true}) {
        const viewer::Command* c = viewer::find(VK_F9, false, shift, true, true, true);
        CHECK(c && c->cmd == Cmd::LookBack);
        c = viewer::find(VK_F9, false, shift, true);
        CHECK(c && c->cmd == (shift ? Cmd::LookBack : Cmd::SmoothCheck));
        CHECK(!viewer::find(VK_F9, false, shift, true, true));
    }
    CHECK(in_player(VK_F11) == Cmd::FullScreen);
    CHECK(in_player(VK_F12) == Cmd::Shot);
    for (const unsigned vk : {unsigned(VK_F5), unsigned(VK_F6), unsigned(VK_F9), unsigned('M'), unsigned('P'), unsigned('O')}) CHECK(in_player(vk) == Cmd::None);
    CHECK(in_player('O', true) == Cmd::None);
    for (const viewer::Command& c : viewer::commands())
        if (c.flags & viewer::Player) CHECK(c.flags & viewer::Game);
}

// What F8 leaves of the keys: how the picture is looked at, never an edit;
// and its own two, Del (hide) and R (restore), are not looks
static void test_looks() {
    for (const auto& [vk, cmd] : {std::pair(unsigned('H'), Cmd::Hud), std::pair(unsigned('K'), Cmd::Backdrop), std::pair(unsigned('B'), Cmd::Culled),
                                  std::pair(unsigned('1'), Cmd::ShadeNormal), std::pair(unsigned(VK_F6), Cmd::ShadeNext)}) {
        const viewer::Command* c = viewer::find(vk, false, false, false);
        CHECK(c && c->cmd == cmd && viewer::looks_only(cmd, false) && viewer::looks_only(cmd, true));
    }
    const viewer::Command* f = viewer::find('F', false, false, false);
    CHECK(f && f->cmd == Cmd::Focus && viewer::looks_only(f->cmd, false) && !viewer::looks_only(f->cmd, true));
    for (const unsigned vk : {unsigned(VK_DELETE), unsigned('R')}) {
        const viewer::Command* c = viewer::find(vk, false, false, false);
        CHECK(!c || !viewer::looks_only(c->cmd, false));
    }
    for (const viewer::Command& c : viewer::commands())
        if (std::strcmp(c.group, "Models") == 0) CHECK(!viewer::looks_only(c.cmd, false) || c.cmd == Cmd::Focus);
}

static void test_keys() {
    CHECK(std::strcmp(viewer::keys(Cmd::Undo), "Ctrl+Z") == 0);
    CHECK(std::strcmp(viewer::keys(Cmd::Whole), "L") == 0);
    CHECK(std::strcmp(viewer::keys(Cmd::Hold), "Esc") == 0);
}

int main() {
    test_table();
    test_find();
    test_player();
    test_looks();
    test_keys();
    if (g_failed) {
        std::printf("%d checks failed\n", g_failed);
        return 1;
    }
    std::printf("commands: all checks passed\n");
    return 0;
}
