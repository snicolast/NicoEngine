// The engine's host of a game that gives its table (api/nico_game_api.h,
// version 2 on): its life, its controls, its settings and its switches go
// through the table's plain C, and the engine's control modules a game is
// played with are run here, not by the game (today the light guns,
// modules/light_guns.h, and their force feedback, modules/light_gun_outputs.h;
// and the lever, modules/lever.h).
// Its frames are the board adapter's, through their own table: hosted_live.h
// holds one of these and that table, as the game's nico::Live.
//
// The start of the one host every game will have (docs/GAME_API.md, Order
// 4). Nothing of a board or of Windows in it: it is tried with a game made
// up for it (tests/game_table_test.cpp).
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "controls.h"
#include "lever.h"
#include "light_gun_outputs.h"
#include "light_guns.h"
#include "nico_game_api.h"
#include "settings.h"

namespace nico {

class GameTable {
public:
    // `game`: what the game's nico_game_entry gave (nullptr: no game)
    explicit GameTable(const NicoGame* game);
    GameTable(const GameTable&) = delete;
    GameTable& operator=(const GameTable&) = delete;

    const NicoGame* game() const { return game_; }
    // The API version the game was written for (0: none it says)
    unsigned version() const;
    // Whether the game is played with a module (NICO_MODULE_*)
    bool uses(uint32_t module) const;

    // As nico::Live's. `now`: seconds, of any clock
    bool start(const std::string& data_dir, const std::string& save_dir, const std::string& pack_dir, std::string& error);
    void hold(bool on);
    bool shown() const;
    void stop();
    void devices(Devices* all) { devices_ = all; }
    // As nico::Live's: the mice are kept for the controls() that comes next
    // and for the page "Gun test". Called at every picture: while the game
    // is held, the light guns' programs that connect are welcomed here
    void mice(const std::vector<Mouse>& all);
    void controls(const std::function<bool(int)>* held, const float* pointer, double now);
    // As nico::Live's menu(): MENU of each module the game is played with
    // that has one (the light guns' now; a lever's buttons could be later)
    int menu(const std::function<bool(int)>* held);
    // As nico::Live's pause_asked(): a pad's START at the last controls(), by a player in the game
    bool pause_asked() const { return pause_asked_; }
    bool aimed() const { return uses(NICO_MODULE_GUN); }
    bool confine_pointer() const { return uses(NICO_MODULE_GUN) && guns_.confines(); }
    // The pages of a menu the host keeps by itself, as nico::Live's: a game
    // played with the light guns has "Gun test", every mouse and light gun
    // with what it does now, where the players' guns are picked by firing
    // them, and the guns' force feedback turned on (Gun outputs, for a game
    // that gives them)
    std::vector<std::string> pages() const;
    std::vector<Row> rows(int page) const;
    Prompt prompt() const;
    void ask(const Ask& what);
    std::vector<std::string> keys() const;
    std::vector<Setting> settings() const;
    bool set(const std::string& id, int value);
    std::vector<Sight> sights() const;
    float gun_border() const { return uses(NICO_MODULE_GUN) ? guns_.border() : 0.0f; }
    // Which way it is played (NICO_EXPERIENCE_*): nothing for a game before version 17
    void experience(int which) const;
    // PLAY in the program's main menu, and whether a game goes (false: one that does not say)
    void begin_game() const;
    bool in_game() const;
    // MAIN MENU over a game half way: it goes back to where it was before it began (false: it cannot)
    bool go_home() const;
    // Its frames by the screen's refreshes (`hz` a second; 0: by its own
    // clock), one begun by each refreshed(). follows_refreshes(): whether it can
    bool follows_refreshes() const;
    void by_refresh(double hz) const;
    void refreshed() const;
    // The weather the game asks for (NicoWeather; NICO_WEATHER_OWN: a game
    // before version 3, or one that asks for none), and what it hears of it
    int weather() const;
    void weather_heard(float rain, int strikes, int last_strike);

    // The game's debugging switches, as its table lists them, and one set by name
    struct Switch {
        std::string name, about;
        int value = 0;
    };
    std::vector<Switch> switches() const;
    bool set_switch(const std::string& name, int value);

    // What the game logged through the host, a line each (the newest last;
    // kept for whoever shows it, and printed)
    const std::vector<std::string>& log() const { return log_; }

    // The light guns' force feedback: whether the game gives it (version 4
    // on), and the port its server listens on (MAME's, gun_outputs::PORT,
    // unless a test picks another before the game starts)
    bool gives_outputs() const;
    void outputs_port(int port) { outputs_port_ = port; }

private:
    static void host_log(void* self, const char* line);
    static int host_key_down(void* self, int vk);
    static void host_rumble(void* self, int player, float low, float high, float seconds);
    static void host_wheel_force(void* self, float constant, float spring, float damper);
    static void host_gun_outputs(void* self, const NicoGunOutputs* now);
    static int host_pad_style(void* self);
    static uint32_t host_touches_on(void* self);
    float vibration() const;
    float trigger_vibration() const;
    // Whether a pad shakes for the modules the game is played with (its Vibration settings)
    bool vibrates() const { return uses(NICO_MODULE_GUN) || uses(NICO_MODULE_LEVER); }
    // What the lever module needs of the game now (and its buttons named, as the game names them)
    lever::Seen lever_seen();
    // A setting of the engine's own (the modules' pages, a pad's vibration): false, none such or a value it does not take
    bool set_engine(const std::string& id, int value);

    const NicoGame* game_;
    NicoHost host_{};
    std::string data_dir_, save_dir_, pack_dir_;   // (the host's strings point into these)
    Devices* devices_ = nullptr;
    const std::function<bool(int)>* held_ = nullptr;   // during controls(): the keys
    gun::Shooters guns_;
    lever::Pilot lever_;
    std::vector<std::string> lever_names_ = {"(none said)"};   // its buttons, as the game last named them
    std::map<std::string, int> starts_;   // the engine's own settings as the game starts them (version 15)
    std::vector<Mouse> mice_;
    bool mice_given_ = false, stepped_ = true;   // stepped_: the controls were given since the mice last were
    // "Gun test": picking the guns (1: player 1's is fired next, 2: player
    // 2's; 0: not picking), the guns picked before it began, and each
    // mouse's presses as last seen while picking
    int picking_ = 0;
    int picked_before_[2] = {0, 0};
    std::vector<std::pair<std::string, unsigned>> pick_presses_;
    void pick(const Mouse& m);
    int vibration_ = 2;   // a pad's: off, low, medium, high
    int trigger_percent_ = 100;   // its triggers' motors, % of that
    std::vector<std::string> log_;
    // The light guns' force feedback (Gun outputs): on as the players set
    // it, its server opened while the game runs, why it could not be, and
    // the game's frames given (on the game's thread)
    bool started_ = false, holding_ = false, pause_asked_ = false;
    gun_outputs::Live outputs_;
    int outputs_on_ = 0;
    int outputs_port_ = gun_outputs::PORT;
    std::string outputs_error_;
    uint64_t outputs_frames_ = 0;
    void apply_outputs();
};

}   // namespace nico
