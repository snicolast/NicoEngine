// The game itself in the viewer (game_session.h)
#include "game_session.h"

#include "nico_games.h"

namespace viewer {

void GameSession::use(const nico::Game* game, nico::GameModule* module) {
    if (game != game_ || module != module_) drop_spare();
    game_ = game;
    module_ = module;
}

// (the game as one that can run, made anew: by its module, or compiled in)
std::unique_ptr<nico::Live> GameSession::make() const {
    if (!game_) return nullptr;
    return module_ ? module_->live() : nico_live(game_);
}

nico::Live* GameSession::live() {
    if (live_) return live_.get();
    if (!spare_) spare_ = make();
    return spare_.get();
}

bool GameSession::can_run() const {
    return live_ || (game_ && !ended(game_) && (module_ ? module_->can_run() : nico_can_run(game_)));
}

bool GameSession::ended(const nico::Game* game) const {
    for (const std::string& id : ended_ids_)
        if (game && id == game->id) return true;
    return false;
}

GameSession::Start GameSession::start(const std::string& game_dir, const std::string& textures, uint32_t slots,
                                      const std::string& data_dir, const std::string& save_dir, float wide, nico::Devices* devices,
                                      std::string& error) {
    if (live_) return Start::Started;
    if (ended(game_)) return Start::Ended;
    std::unique_ptr<nico::Live> live = spare_ ? std::move(spare_) : make();
    if (!live) return Start::NoProgram;
    // (a game's threads may outlive it, even one that failed to start: its module stays loaded)
    if (module_) module_->keep();
    live->set_texture_pack(textures, slots);
    if (!live->start(data_dir, save_dir, error)) return Start::Failed;   // (a new one is made for the next try)
    live_ = std::move(live);
    live_->wide(wide);
    live_->devices(devices);
    dir_ = game_dir;
    id_ = game_->id;
    return Start::Started;
}

void GameSession::go(bool on) {
    if (!live_) return;
    playing_ = on;
    live_->hold(!on);
    smooth_delivery_ = false;
    live_->ahead(on);   // (going, its frames made on a thread of their own; held, when asked for)
    if (on) on_frame_ = true;
    else live_->controls(nullptr);
}

void GameSession::under_menu(bool open) {
    if (!live_ || !playing_) return;
    live_->hold(open);
    if (open) live_->controls(nullptr);
}

bool GameSession::go_home() {
    if (!live_ || !live_->go_home()) return false;
    going_home_ = true, begins_there_ = false;
    seen_ = false;
    return true;
}

void GameSession::step() {
    if (!going_home_ || !live_ || live_->in_game()) return;
    going_home_ = false;
    if (begins_there_) begin();
}

void GameSession::begin() {
    if (!live_) return;
    begins_there_ = going_home_;
    if (going_home_) return;
    live_->begin_game();
    if (!live_->shown()) seen_ = false;
}

bool GameSession::frame(nico::PackUse pack, nico::Lighting lit, int whole, bool smooth, nico::Frame& out, std::vector<nico::Image>& images) {
    if (!live_) return false;
    if (playing_ && smooth_delivery_ != smooth) {
        smooth_delivery_ = smooth;
        live_->ahead(true, smooth);
    }
    live_->lighting(lit);
    live_->whole(whole > 0 && !playing_, whole > 1);   // (going, the game as it draws it)
    if (!live_->frame(pack, out)) return false;
    if (live_->shown() && !going_home_) seen_ = true;   // (not one made just before begin(), given after it)
    images = live_->take_images();
    return true;
}

void GameSession::drop_spare() {
    if (!spare_) return;
    spare_->devices(nullptr);
    spare_.reset();
}

void GameSession::stop() {
    if (live_) live_->stop();
}

void GameSession::end() {
    if (!live_) return;
    live_->stop();
    ended_ids_.push_back(id_);
    ended_.push_back(std::move(live_));
    playing_ = on_frame_ = seen_ = going_home_ = begins_there_ = false;
    dir_.clear();
}

}   // namespace viewer
