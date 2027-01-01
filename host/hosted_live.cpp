// A game that gives its table, running in the engine (hosted_live.h)
#include "hosted_live.h"

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

#include "frame_tables.h"
#include "game_table.h"

namespace nico {

namespace {

class HostedLive final : public Live {
public:
    HostedLive(const NicoGame* game, const NicoLiveFrames* frames) : table_(game), frames_(frames) {}

    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        pack_dir_ = dir;   // (the game reads its packs itself, from there: NicoHost::pack_dir)
        return frames_.set_texture_pack(dir, slots);
    }

    bool start(const std::string& data_dir, const std::string& save_dir, std::string& error) override {
        if (started_) {
            error = "the game is running already";
            return false;
        }
        if (!table_.start(data_dir, save_dir, pack_dir_, error)) return false;
        started_ = true;
        frames_.started();
        return true;
    }
    void hold(bool on) override {
        if (started_) table_.hold(on);
    }
    void devices(Devices* all) override {
        if (!stopped_) table_.devices(all);
    }
    void pointer(float x, float y) override { pointer_[0] = x, pointer_[1] = y, pointed_ = true; }
    void mice(const std::vector<Mouse>& all) override {
        if (!stopped_) table_.mice(all);
    }
    bool aimed() const override { return started_ && !stopped_ && table_.aimed(); }
    bool confine_pointer() const override { return started_ && !stopped_ && table_.confine_pointer(); }
    void controls(const std::function<bool(int)>* held) override {
        if (started_) table_.controls(held, pointed_ ? pointer_ : nullptr, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
        pointed_ = false;   // (said anew each time, or the mouse is nowhere)
    }
    int menu(const std::function<bool(int)>* held) override { return stopped_ ? 0 : table_.menu(held); }
    bool pause_asked() const override { return started_ && !stopped_ && table_.pause_asked(); }

    void wide(float by) override { frames_.wide(by); }
    void lighting(Lighting lit) override { frames_.lighting(lit); }
    void whole(bool on, bool discarded) override { frames_.whole(on, discarded); }
    void ahead(bool on, bool smooth) override { frames_.ahead(on, smooth); }
    bool skies() const override { return frames_.skies(); }
    std::vector<WorldObject> objects() const override { return started_ && !stopped_ ? frames_.objects() : std::vector<WorldObject>{}; }
    std::vector<Sight> sights() const override { return started_ && !stopped_ ? table_.sights() : std::vector<Sight>{}; }
    float gun_border() const override { return started_ && !stopped_ ? table_.gun_border() : 0.0f; }
    void experience(int which) override { table_.experience(which); }
    void begin_game() override {
        if (started_ && !stopped_) table_.begin_game();
    }
    bool shown() const override { return started_ && !stopped_ && table_.shown(); }
    bool in_game() const override { return started_ && !stopped_ && table_.in_game(); }
    bool go_home() override { return started_ && !stopped_ && table_.go_home(); }
    void by_refresh(double hz) override {
        if (started_ && !stopped_) table_.by_refresh(hz);
    }
    void refreshed() override {
        if (started_ && !stopped_) table_.refreshed();
    }
    int weather() const override { return started_ && !stopped_ ? table_.weather() : -1; }
    void weather_heard(float rain, int strikes, int last_strike) override {
        if (started_ && !stopped_) table_.weather_heard(rain, strikes, last_strike);
    }
    std::string report() const override { return started_ && !stopped_ ? frames_.report() : std::string{}; }
    std::string times() const override { return frames_.times(); }

    std::vector<std::string> keys() const override { return table_.keys(); }
    std::vector<Setting> settings() const override { return table_.settings(); }
    // (what is set may be of the picture: the frame in hand is made again
    // with it, for whoever looks at it with the game held, and never while
    // one is being made)
    bool set(const std::string& id, int value) override {
        return frames_.changing([&] { return table_.set(id, value); });
    }
    // (a menu's pages kept by itself: the host's, for the modules the game is played with)
    std::vector<std::string> pages() const override { return table_.pages(); }
    std::vector<Row> rows(int page) const override { return table_.rows(page); }
    Prompt prompt() const override { return table_.prompt(); }
    void ask(const Ask& what) override { table_.ask(what); }

    bool frame(PackUse pack, Frame& out) override { return started_ && frames_.frame(pack, out); }
    std::vector<Image> take_images() override { return frames_.take_images(); }

    void stop() override {
        if (!started_ || stopped_) return;
        frames_.stop();   // (none is made from now on: before the game goes)
        stopped_ = true;
        table_.stop();
    }

private:
    GameTable table_;
    TableFrames frames_;
    std::string pack_dir_;   // the art packs' folder, as the viewer gave it
    std::atomic<bool> started_ = false, stopped_ = false;
    float pointer_[2] = {0, 0};   // where the mouse points, said since the controls were last given
    bool pointed_ = false;
};

}   // namespace

std::unique_ptr<Live> hosted_live(const NicoGame* game, const NicoLiveFrames* frames) {
    if (!game || !frames) {
        if (frames && frames->close) frames->close(frames->self);
        return nullptr;
    }
    return std::make_unique<HostedLive>(game, frames);
}

}   // namespace nico
