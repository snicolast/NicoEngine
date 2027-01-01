// The light guns' force feedback (GUN OUTPUTS, part of NICO_MODULE_GUN in
// api/nico_game_api.h): what a game does to its players (a bullet fired, a
// life lost, the lives and the bullets left, the START lamps) for the
// programs that fire a light gun's recoil and rumble (a GUN4IR's, an
// OpenFIRE's, a Sinden's): Hook Of The Reaper and QMamehook, which read
// MAMEHooker's configurations. (The old MAMEHooker itself listens to
// Windows messages, not to this.) The same for every game played with light
// guns: the game says what it shows at each of its frames (Players), what of
// it it has (Has) and the name the programs know it by (its ROM set's, as
// MAME's and Supermodel's). First made for Virtua Cop 2 and The Lost World,
// as their own windows have it (their src/runtime/game_outputs.h).
//
// It speaks MAME's network outputs, a server on TCP 127.0.0.1:8000 (MAME's
// `-output network`, DemulShooter's "Network Outputs"): lines of text
// "name = value\r".
//   a program connects  "mame_stop = 1\r" "mame_start = <game>\r", then every output's value
//   an output changes   "<name> = <value>\r"
//   the game ends       "mame_stop = 1\r"
// The outputs have DemulShooter's names, in its order:
//   P1_LmpStart   P2_LmpStart    the cabinet's START lamps
//   P1_Ammo       P2_Ammo        bullets in the gun (0 when not playing)          (AMMO)
//   P1_Clip       P2_Clip        1 while the gun has bullets, 0 empty or not playing   (AMMO)
//   P1_CtmRecoil  P2_CtmRecoil   1 for a moment at each bullet fired (a held trigger's each), then 0
//   P1_Life       P2_Life        lives (or shield) left (0 when not playing)
//   P1_Damaged    P2_Damaged     1 for a moment when the player loses a life (or shield)
//   Credits                      credits                                           (CREDITS)
// A game may send the recoil under the cabinet's own names too, those that
// Supermodel gives its motors' lamps ("LampView2", "LampView3" in L.A.
// Machineguns): a program's configuration made for the emulator hears those
// and not DemulShooter's.
// The recoil follows the bullets the game counts (SHOTS), or else the
// bullets its guns lose (AMMO): a trigger with the gun empty, a reload, the
// menus and the attract's demonstration fire nothing.
//
// Nothing of a game in it: it is tried by itself (tests/light_gun_outputs_test.cpp).
#pragma once
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace nico::gun_outputs {

constexpr int PORT = 8000;   // MAME's network outputs' port

// What a game shows beyond the lives, the hits and the START lamps every one has
enum Has : unsigned {
    SHOTS = 1u << 0,     // Players::shots: the recoil follows the bullets the game counts
    AMMO = 1u << 1,      // Players::ammo: the bullets in each gun (P1_Ammo, P1_Clip); without SHOTS the recoil follows their fall
    CREDITS = 1u << 2,   // Players::credits (Credits)
};

// What a game shows of its players at one of its frames
struct Players {
    int status[2] = {0, 0};   // 0 not playing, 1 playing, 2 on its CONTINUE screen
    int lives[2] = {0, 0};    // lives (or shield) left
    int shots[2] = {0, 0};    // SHOTS: bullets fired, as the game counts them (they only go up; a fall: counted anew, as at a stage)
    int ammo[2] = {0, 0};     // AMMO: bullets in the gun
    bool lamp[2] = {false, false};
    int credits = 0;          // CREDITS
};

// The outputs from a game's frames: values, pulses and what changed (no sockets)
class Outputs {
public:
    // A pulse's length in game frames (57.5 a second): recoil on and the
    // pause before the next, so that a held trigger's bullets are each one
    // (DemulShooter's 40 ms each, about); a hit
    static constexpr int RECOIL_ON = 3, RECOIL_OFF = 2, DAMAGED_ON = 12;
    static constexpr int QUEUE_MAX = 4;   // bullets still to give recoil for, at most

    // `has`: Has, what the game shows (the outputs it has follow from it).
    // `cabinet`: the cabinet's own names of each player's recoil, sent as
    // well, after the others ("": none)
    explicit Outputs(unsigned has = SHOTS, const std::string& cabinet1 = {}, const std::string& cabinet2 = {});
    unsigned has() const { return has_; }
    // A game frame: the values follow the game and the pulses move on
    void frame(const Players& g);
    // The menu over the game: pulses off, none waiting (values kept)
    void quiet();
    // A game state put back: the next frame is read afresh, with no shot or
    // hit from the jump
    void rebase();
    // The outputs, in DemulShooter's order
    struct Value {
        std::string name;
        int value;
    };
    const std::vector<Value>& values() const { return out_; }
    // The outputs whose value changed since the last call, by their place in values()
    std::vector<int> take_changed();

private:
    struct Pulse {
        int queued = 0, left = 0;
        bool on = false;
    };
    unsigned has_;
    std::vector<Value> out_;
    std::vector<bool> changed_;
    // Each output's place in out_ (-1: the game has none)
    int lamp_[2], ammo_[2] = {-1, -1}, clip_[2] = {-1, -1}, recoil_[2], life_[2], damaged_[2], credits_ = -1, cabinet_[2] = {-1, -1};
    Pulse recoil[2], damaged[2];
    int last_shots_[2] = {0, 0}, last_ammo_[2] = {0, 0}, last_lives_[2] = {0, 0}, last_status_[2] = {0, 0};
    int add(const std::string& name);
    void set(int i, int v);
    void run(Pulse& p, int output, int also, int on, int off);
};

// The server: one for the game, polled from its frames (no thread)
class Server {
public:
    Server() = default;
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    ~Server() { close(); }
    // Listens on 127.0.0.1:port as the game `game` (the name sent as
    // "mame_start"); false (and why in `error`) if it cannot, as with MAME
    // or DemulShooter already on the port
    bool open(int port, const std::string& game, std::string& error);
    // "mame_stop" to the programs and the port closed
    void close();
    bool is_open() const { return listener_ != BAD; }
    // New programs welcomed (mame_start and every value), the outputs
    // `changed` sent to all
    void poll(const Outputs& o, const std::vector<int>& changed);
    int clients() const { return int(conns_.size()); }

private:
    static constexpr uintptr_t BAD = ~uintptr_t(0);
    uintptr_t listener_ = BAD;
    std::string game_;
    std::vector<uintptr_t> conns_;
    bool send_to(uintptr_t s, const std::string& text);
};

// A game's own: its outputs and their server, fed from the game's frames on
// its own thread and opened, held and read from the window's (a lock keeps
// the two apart)
class Live {
public:
    Live() = default;
    Live(const Live&) = delete;
    Live& operator=(const Live&) = delete;
    ~Live() { end(); }

    // The game's name for the programs, what it shows (Has) and the cabinet's
    // own names of each player's recoil ("": none): before the rest
    void game(const std::string& name, unsigned has, const std::string& cabinet1 = {}, const std::string& cabinet2 = {});
    const std::string& name() const { return name_; }
    // The server opened on 127.0.0.1:port (already open: true; false, and
    // why in `error`, when it cannot be: the port taken), closed ("mame_stop"
    // to its programs), and how many programs it has (-1: closed). While it
    // is closed (and nothing is logged) the frames are not read
    bool open(int port, std::string& error);
    void close();
    int clients() const;
    // Every change written to `path` as "frame name = value" (tests); false: not written
    bool log(const std::string& path);
    // The game's thread: each of its frames, `game_frame` its count
    // (for the log), and a game state put back (no shot or hit from the jump)
    void frame(const Players& g, uint64_t game_frame);
    void rebase();
    // The window's, while the game stands still: no recoil or rumble left
    // on, and a program that connects now welcomed
    void held();
    // At the end: "mame_stop" to the programs, the log closed
    void end();

private:
    mutable std::mutex mutex_;
    std::string name_;
    Outputs outputs_;
    Server server_;
    FILE* log_ = nullptr;
};

}   // namespace nico::gun_outputs
