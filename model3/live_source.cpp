// A Model 3 game running inside the engine (frame/source.h, nico::Live). Its
// frames are made by the board's adapter (live_frames.cpp) and reach the
// engine through the game API's table of them (NicoLiveFrames), read by
// frame/frame_tables.h's TableFrames: the same way a game's module will give
// them.
//
// A game that gives its table (api/nico_game_api.h, version 2 on:
// NICO_GAME_TABLE) is started, held, given its controls and its settings and
// stopped through it, by the engine's host (host/hosted_live.h), which runs
// the control modules it is played with. A game before that has all of
// those in its C++ (live_game.h), called here.
//
// Compiled once for each game that can run, inside that game's namespace
// (CMakeLists.txt, nico_model3_live).
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "frame_tables.h"
#include "model3_tables.h"
#include "nico_game_api.h"
#include "source.h"
#ifdef NICO_GAME_TABLE
#include "hosted_live.h"
#else
#include "live_game.h"
#endif

#ifndef NICO_GAME_TABLE
namespace {

// A game before its table: its life, its controls and its menus are its C++
class LiveSource final : public nico::Live {
public:
    LiveSource() : frames_(model3_new_live_frames()) {}

    bool set_texture_pack(const std::string& dir, uint32_t slots) override { return frames_.set_texture_pack(dir, slots); }

    bool start(const std::string& data_dir, const std::string& save_dir, std::string& error) override {
        if (started_) {
            error = "the game is running already";
            return false;
        }
        if (!game::live_start(data_dir, save_dir, error)) return false;
        started_ = true;
        frames_.started();
        return true;
    }
    void hold(bool on) override {
        if (started_) game::live_hold(on);
    }
    void devices(nico::Devices* all) override {
        if (!stopped_) game::live_devices(all);   // (before the game starts too: a menu's pages about them)
    }
    void pointer(float x, float y) override { pointer_[0] = x, pointer_[1] = y, pointed_ = true; }
    void controls(const std::function<bool(int)>* held) override {
        if (started_) game::live_controls(held, pointed_ ? pointer_ : nullptr);
        pointed_ = false;   // (said anew each time, or the mouse is nowhere)
    }

    void wide(float by) override { frames_.wide(by); }
    void lighting(nico::Lighting lit) override { frames_.lighting(lit); }
    void whole(bool on, bool discarded) override { frames_.whole(on, discarded); }
    void ahead(bool on, bool smooth) override { frames_.ahead(on, smooth); }
    bool skies() const override { return frames_.skies(); }
    std::vector<nico::WorldObject> objects() const override { return started_ && !stopped_ ? frames_.objects() : std::vector<nico::WorldObject>{}; }
    std::vector<nico::Sight> sights() const override { return started_ && !stopped_ ? game::live_sights() : std::vector<nico::Sight>{}; }
    std::string report() const override { return started_ && !stopped_ ? frames_.report() : std::string{}; }
    std::string times() const override { return frames_.times(); }

    std::vector<std::string> keys() const override { return game::live_keys(); }
    std::vector<nico::Setting> settings() const override { return game::live_settings(); }
    // (what is set may be of the picture, as the dust a game's builder
    // remakes: the frame in hand is made again, for whoever looks at it with
    // the game held, and never while one is being made)
    bool set(const std::string& id, int value) override {
        return frames_.changing([&] { return game::live_set(id, value); });
    }
    std::vector<std::string> pages() const override { return game::live_pages(); }
    std::vector<nico::Row> rows(int page) const override { return game::live_rows(page); }
    nico::Prompt prompt() const override { return game::live_prompt(); }
    void ask(const nico::Ask& what) override { game::live_ask(what); }
    std::vector<nico::Menu::Key> in_menu(bool in_front) override { return stopped_ ? std::vector<nico::Menu::Key>{} : game::live_in_menu(in_front); }

    bool frame(nico::PackUse use, nico::Frame& out) override { return started_ && frames_.frame(use, out); }
    std::vector<nico::Image> take_images() override { return frames_.take_images(); }

    void stop() override {
        if (!started_ || stopped_) return;
        frames_.stop();   // (none is made from now on: before the game goes)
        stopped_ = true;
        game::live_stop();
    }

private:
    nico::TableFrames frames_;
    std::atomic<bool> started_ = false, stopped_ = false;
    float pointer_[2] = {0, 0};   // where the mouse points, said since the controls were last given
    bool pointed_ = false;
};

}   // namespace
#endif

std::unique_ptr<nico::Live> make_live() {
#ifdef NICO_GAME_TABLE
    return nico::hosted_live(nico_game_entry(), model3_new_live_frames());
#else
    return std::make_unique<LiveSource>();
#endif
}
