// A game's module: the game's own library (nico_<id>.dll), which the engine
// loads when the game's project is opened and speaks to through the game
// API's tables alone (api/nico_game_api.h; rule 6 of docs/GAME_API.md): its
// table (NicoGame) for its life, its controls and its settings, and the
// tables of its frames (NicoSource, NicoLiveFrames) for its snapshots and
// for the game running. The library exports one name, nico_game_entry.
//
// Nothing of a game or of a board in it: what the module is comes from its
// table. A module whose game was started is never let go of (keep()): a
// game's threads may outlive its stop, as the engine lets a game that ran
// end with the program, and a library let go of under a thread of its own
// takes the program down. One never started is let go of with this.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "nico_game_api.h"
#include "source.h"

namespace nico {

// The first version of the game API a module may be of: the one its frames'
// tables came with (a game of an older one has its frames in C++, and is
// compiled into the engine)
inline constexpr uint32_t MODULE_API_FIRST = 6;

// Why a module of the game API's `version` is not opened, for whoever built
// it ("": it is opened)
std::string module_version_problem(uint32_t version);

class GameModule {
public:
    // The library at `path` loaded, and what it says it is checked. nullptr:
    // `error` says why, and nothing of it stays loaded
    static std::unique_ptr<GameModule> load(const std::string& path, std::string& error);
    ~GameModule();
    GameModule(const GameModule&) = delete;
    GameModule& operator=(const GameModule&) = delete;

    const std::string& path() const { return path_; }
    // The game, as the viewer knows one: its name, its id, its folder's
    // program, its snapshots (Game::source) and its extras
    const Game& game() const { return game_; }
    const NicoGame* table() const { return table_; }
    // It gives a game that runs: its start, and the frames of it running
    bool can_run() const;
    // The game itself, to run (nullptr: the module gives none)
    std::unique_ptr<Live> live() const;
    // A game of it is started: it stays loaded until the program ends
    void keep() { kept_ = true; }
    bool kept() const { return kept_; }

private:
    GameModule() = default;
    void* library_ = nullptr;
    const NicoGame* table_ = nullptr;
    std::string path_, name_, id_, repo_, exe_;
    Game game_{};
    bool kept_ = false;
};

}   // namespace nico
