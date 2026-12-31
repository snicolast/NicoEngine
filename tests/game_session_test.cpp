// The game itself in the viewer (viewer/game_session.h) as a game's own
// program plays it: begun from the main menu, left half way for it, and begun
// again. A game made up here, no window.
#include "game_session.h"

#include <cstdio>

#include "nico_games.h"

namespace {

int g_failed = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                   \
        }                                                                 \
    } while (0)

// What the made-up game was asked, and what it answers
struct Made {
    bool can_go_home = true, shown = true, in_game = false, held = false;
    int begun = 0, homes = 0;
} g;

struct MadeLive final : nico::Live {
    bool set_texture_pack(const std::string&, uint32_t) override { return true; }
    bool start(const std::string&, const std::string&, std::string&) override { return true; }
    void begin_game() override { g.begun++, g.shown = false; }
    bool shown() const override { return g.shown; }
    bool in_game() const override { return g.in_game; }
    bool go_home() override {
        if (!g.can_go_home) return false;
        g.homes++, g.shown = false;
        return true;
    }
    void hold(bool on) override { g.held = on; }
    void devices(nico::Devices*) override {}
    void controls(const std::function<bool(int)>*) override {}
    void wide(float) override {}
    std::vector<std::string> keys() const override { return {}; }
    std::vector<nico::Setting> settings() const override { return {}; }
    bool set(const std::string&, int) override { return false; }
    bool frame(nico::PackUse, nico::Frame&) override { return true; }
    std::vector<nico::Image> take_images() override { return {}; }
    void stop() override {}
};

// A picture of the program's: the game's newest frame, then where it is
void picture(viewer::GameSession& s) {
    nico::Frame frame;
    std::vector<nico::Image> images;
    s.frame({}, {}, 0, false, frame, images);
    s.step();
}

}   // namespace

std::unique_ptr<nico::Live> nico_live(const nico::Game*) { return std::make_unique<MadeLive>(); }

int main() {
    nico::Game game{};
    game.id = "made";
    viewer::GameSession s;
    CHECK(!s.go_home() && !s.going_home());   // (no game)
    s.use(&game);
    std::string error;
    CHECK(s.start(".", "", 0, "data", "save", 1, nullptr, error) == viewer::GameSession::Start::Started);
    s.go(true);
    picture(s);
    CHECK(s.seen());

    // PLAY: unseen until the player's first choice
    s.begin();
    picture(s);
    CHECK(g.begun == 1 && !s.seen());
    g.shown = g.in_game = true;
    picture(s);
    CHECK(s.seen() && s.in_game());

    // The main menu half way: on its way until the game says it is there
    s.under_menu(true);
    CHECK(s.go_home() && s.going_home() && g.homes == 1 && !s.seen());
    picture(s);
    CHECK(s.going_home() && !s.seen());
    g.in_game = false, g.shown = true;
    picture(s);
    picture(s);
    CHECK(!s.going_home() && s.seen() && g.begun == 1 && g.held);

    // PLAY again; then the main menu, and PLAY before the game is back: it begins once it is
    s.begin();
    CHECK(g.begun == 2 && !s.seen());
    g.shown = g.in_game = true;
    picture(s);
    CHECK(s.go_home());
    s.begin();
    picture(s);
    CHECK(g.begun == 2 && !s.seen());
    g.in_game = false, g.shown = true;   // (there, and it is shown: not the game that was asked for)
    picture(s);
    CHECK(g.begun == 3 && !s.going_home() && !s.seen());
    g.shown = g.in_game = true;
    picture(s);
    CHECK(s.seen() && g.begun == 3);

    // One that cannot: nothing changes (the viewer starts the program again)
    g.can_go_home = false;
    CHECK(!s.go_home() && !s.going_home() && s.seen());

    // Ended on its way
    g.can_go_home = true;
    CHECK(s.go_home());
    s.end();
    CHECK(!s.going_home() && !s.in_game());
    s.step();
    if (g_failed) return 1;
    std::printf("game session: all checks passed\n");
    return 0;
}
