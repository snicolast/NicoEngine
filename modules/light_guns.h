// The light gun module (NICO_MODULE_GUN in api/nico_game_api.h): what the
// keyboard, the mouse and the gamepads do to a cabinet's two light guns,
// the same for every game played with them. The game says who is in a game,
// how far beyond its screen a wider picture reaches and what there is to
// shoot at (Seen); it gets each gun's aim, trigger and reload and the
// cabinet's coin, START, TEST and SERVICE (Guns), and does with them what
// its own program does. First made for The Lost World, as its own window
// reads its guns (its src/runtime/app_input.cpp, raw_mice.cpp and
// gamepad.cpp).
//
// Nothing of a game or of Windows in it: it is tried by itself
// (tests/light_guns_test.cpp).
//
//   Keyboard  5 a coin, 1 START (6 and 2 player 2's), F2 TEST, F3 SERVICE;
//             and each player's keys, as Virtua Cop 2 has them (its
//             controls.ini: aim up, down, left and right, shoot, reload,
//             coin and START, none at first), each a key, a joystick's button
//             (a light gun's in gamepad mode: "BUTTON 9 @ GUN4IR") or a
//             mouse's right, middle, 4 or 5 button, of any mouse or of one
//             ("MOUSE 4 @ GUN4IR Pro Micro P2"): settings.h's inputs
//   Mouse     player 1's gun: it points where the mouse does, the left
//             button fires and the right and middle ones reload, unless a
//             player's key has them: one gun's (named), that gun's reload
//             alone; any mouse's, every gun's (reloads). A shot outside the
//             picture, or on its very edge, reloads, as on a cabinet (unless
//             the players turn that off)
//   2nd mouse a second mouse, or a light gun that is seen as one, is player
//             2's gun once it fires during a game (player 1's is then the
//             one that fired before it): each moves its own player's sight.
//             Guns picked on the menu's page "Gun test" are their players'
//             from the moment they are plugged in, without a shot
//   Gamepad   the sticks move the gun's sight, which stays where it is left,
//             and so does turning the pad, on one with a gyroscope, once the
//             players turn it on; RT, RB and A fire, LT, LB and X reload,
//             START joins the game (a credit and START), or asks for the
//             pause once its player is in it, and BACK is a coin. A stick
//             pressed puts the sight back in the middle. Over a target
//             the sight slows down and follows it (the aim assist)
//
// The first pad plugged in shares player 1's gun with the mouse, as long as
// one plays alone: whichever of the two moved last aims. Every other pad is
// player 2's, and shares player 2's gun with a second mouse the same way.
// Two who play with one pad and the mouse have one each, as in Virtua Cop 2
// (its GAMEPAD PLAYER): while player 1 plays with the mouse or the keys,
// START on the first pad joins as player 2 and the pad is player 2's until
// the game is over; and once both play, however player 2 joined, the one that
// is not in player 1's hands is player 2's. Controls::pad_player says so by
// hand instead.
//
// Those are the keys and the buttons until a player gives the controls
// others (Controls, and the settings a menu lists them as).
//
// The guns' sights are the engine's to draw, not the game's (a game's own
// picture of them is drawn by its own window, which the engine does not
// have): sights() says where they are and how they look, as the players set
// them on the menu's page "Crosshair", where a sight left still can also be
// hidden after a few seconds.
#pragma once
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "controls.h"
#include "settings.h"

namespace nico::gun {

// A light gun cabinet's controls, as plain values
struct Guns {
    bool coin[2] = {false, false}, start[2] = {false, false}, test = false, service = false;   // held
    struct Gun {
        // Where it points, across and down the game's screen, 0..1 (beyond:
        // in the sides of a wider picture, or off it): what the game's own
        // set_player_aim takes. `aims`: said anew at this step (false: the
        // gun stays where the game has it)
        float x = 0.5f, y = 0.5f;
        bool aims = false;
        bool trigger = false, reload = false;   // held
        // A pad's START, pressed just now by a player who is not in a game:
        // a credit and then START, as the game's own player_join gives them
        bool join = false;
    } gun[2];
    // Each pad: whose gun it is (-1: not plugged in), whether it fired or
    // reloaded just now, whether it was touched in the last minute (the
    // pads of a player who is hit shake, not one left on the table), and
    // whether its START was pressed by a player who is in the game already:
    // there is nothing to join, and whoever shows the game may pause it
    struct PadSays {
        int player = -1;
        bool fired = false, reloaded = false, used = false, pauses = false;
    } pad[nico::Devices::PADS];
};

// Something to shoot at, as a box across and down the game's screen, 0..1
struct Target {
    float x0, y0, x1, y1;
};

// What the game says at each step
struct Seen {
    bool playing[2] = {false, false};   // that player is in a game
    bool going = false;                 // a game goes, whoever is in it now (at a choice, between stages...); false too: not known
    // How far the guns reach beyond each side of the game's screen, as a
    // fraction of its width (0: the game's own 4:3 picture)
    float reach = 0;
    const std::vector<Target>* targets = nullptr;   // for the aim assist; nullptr: none
};

// Which key and which of a pad's buttons or triggers each control is. A key
// is one of settings.h's inputs (a Windows virtual-key code, or a mouse's or
// a joystick's button), 0: none; a pad's input a nico::Pad::Input, -1: none.
// 5 and 1, 6 and 2 are always the players' coin and START, F2 and F3 TEST and
// SERVICE: the players' own keys work besides them
struct Controls {
    // Each player's keys, as Virtua Cop 2's controls.ini names them
    // ("p1_up" ... "p2_start"), two each ("p1_up_also"...). Menu
    // ("p1_menu"): the game's menu, from a light gun's side button for
    // instance; the module only says it was pressed (Shooters::menu), each
    // game decides what it does. Last, so the others keep their places
    enum Action { AimUp, AimDown, AimLeft, AimRight, Shoot, Reload, Coin, Start, Menu, ACTIONS };
    static constexpr int KEYS = 2;
    int key[2][ACTIONS][KEYS] = {};
    static constexpr int ALSO = 3;   // each of a pad's two triggers may be on so many of its inputs
    int pad_fire[ALSO] = {nico::Pad::RightTrigger, nico::Pad::RightShoulder, nico::Pad::South};
    int pad_reload[ALSO] = {nico::Pad::LeftTrigger, nico::Pad::LeftShoulder, nico::Pad::West};
    int pad_coin = nico::Pad::Back, pad_start = nico::Pad::Start;
    int mouse = 1;         // 0: the mouse is not read; 1: it is player 1's gun
    int edge_reload = 1;   // 1: the mouse's shot off the picture, or on its very edge, reloads; 0: it is a shot there
    int stick_speed = 5;   // 1..10: how fast a pad's sticks move the sight
    int stick_dead = 15;   // 0..30: a pad's sticks' dead zone, % of their travel (input/stick.h)
    int stick_response = 0;   // 0: a curve gentle by the middle and steep at the edge; 1: as far as the stick is pushed
    int assist = 2;        // a pad's aim assist: 0 off, 1 low, 2 medium, 3 high
    int gyro = 0;          // 1: turning a pad with a gyroscope moves its sight too (off at first: it surprises stick players)
    int gyro_speed = 5;    // 1..10: how far a turn of the pad moves the sight
    int pad_player = 0;    // the first pad is 0 whoever's needs it (above), 1 player 1's with the mouse, the others player 2's, 2 player 2's, the others player 1's
    int sight = 1;         // 1: a sight is drawn where each gun points
    int sight_style = 0;   // how: 0 the default ring and cross, 1 a cross, 2 a dot, 3 a ring, 4 the players' own pictures (nico::Sight::Look, but for Off)
    int sight_size = 5;                   // 1..10
    int sight_hide = 0;    // a sight left still is hidden after: 0 never, 1 three seconds, 2 five, 3 ten
    int second_mouse = 1;  // 1: a second mouse (or a light gun seen as one) can be player 2's gun; 0: every mouse is player 1's
    int confine = 0;       // 1: the pointer is kept in the window while the game plays (with two mice it always is)
    int border = 0;        // a white frame along the window's edges for a light gun with a camera (a Sinden): 0 none, 1..5 that many hundredths of its height
    int gun[2] = {0, 0};   // the guns picked on "Gun test", player 1's and 2's: mouse_key() of each; 0: none
};

// A mouse as a number a setting can keep (its id is a long name): 1..999999.
// Two devices could share one; no player has that many
int mouse_key(const std::string& id);

class Shooters {
public:
    Controls controls;
    // The controls as a menu's settings (pages "Keyboard", "Mouse" and
    // "Pad"), with the values they have now; and one of them set by its id.
    // false: no such setting, one that is always the same, or not a value of it
    std::vector<nico::Setting> settings() const;
    bool set(const std::string& id, int value);
    // What the keys, the mouse and a pad do, a line each, as they are now
    std::vector<std::string> lines() const;

    // The controls now. `keys` tells whether a key or a button of the mouse
    // (a Windows virtual-key code) is down; nullptr: the window is behind
    // another or the game is held, and nothing is (the pads neither).
    // `devices`: the pads, nullptr: none. `pointer`: where the mouse points,
    // across and down the game's own screen, 0..1 each (beyond: in the sides
    // of a wider picture, or outside it); nullptr: nowhere known. `mice`:
    // every mouse read by itself, each where it points as the pointer is
    // (nullptr: none read so). `now`: seconds, of any clock
    const Guns& step(const std::function<bool(int)>* keys, const nico::Devices* devices, const float* pointer,
                     const std::vector<nico::Mouse>* mice, const Seen& seen, double now);
    // The mice while the game is not given its controls (a menu over it):
    // what they did meanwhile is not taken as the game's (a click does not
    // make a second mouse player 2's gun)
    void seen(const std::vector<nico::Mouse>& mice);
    // A game begins from the menu (PLAY): the mouse and the first pad are
    // both player 1's again, until somebody joins. (It is so too once nobody
    // has played for a while)
    void new_game();
    // Whose gun a mouse is now: 0, 1; -1 nobody's (not a second mouse yet,
    // all of them player 1's pointer)
    int player_of(const std::string& id) const;
    // A mouse's right or middle button held reloads its gun: not when a
    // player's key has that button, of any mouse or of this one (named as
    // nico::input_held names it among `all`, every mouse read by itself).
    // For a page that shows the guns (Gun test)
    bool reloads(const nico::Mouse& m, const std::vector<nico::Mouse>& all) const;
    // MENU (Controls::Menu): whose was pressed since the last call, not held
    // then: bit 0 player 1's, bit 1 player 2's (0: none). Asked at every
    // picture, apart from step(): also while the game is held or a menu is
    // over it, when it is what closes that menu. `keys`, `devices`, `mice` as
    // step() takes them; `keys` nullptr: nothing is to be read (the window is
    // behind another, a row of the menu is listening for an input): an
    // input held when it can be read again, or one just given to MENU, is no
    // press until let go. What it does is the game's, or its host's: a pause
    // menu, the engine's options (F1)...
    int menu(const std::function<bool(int)>* keys, const nico::Devices* devices, const std::vector<nico::Mouse>* mice);
    // Two mice are the two guns
    bool two_mice() const { return !mouse_of_[1].empty(); }
    // Whether the pointer is to be kept in the window while the game plays
    bool confines() const { return controls.mouse && (controls.confine || two_mice()); }
    // The white frame the window is to draw along its edges (Controls::border), a fraction of its height; 0: none
    float border() const { return float(std::clamp(controls.border, 0, 5)) / 100.0f; }
    // The sights to draw, as the last step left them: player 1's once
    // something has aimed it, player 2's while that player is in a game or
    // a pad of theirs is in their hands; none outside the picture, none
    // when the players turned them off, none left still for longer than
    // the players chose
    std::vector<nico::Sight> sights() const;
    // What the last step gave (nothing yet: as nothing is held)
    const Guns& last() const { return d_; }

private:
    struct PadState {
        bool was = false;                  // plugged in at the last step
        int player = -1;                   // whose gun it had then
        float aim[2] = {0.5f, 0.5f};       // its sight
        float full_tilt = 0;               // seconds a stick has been held all the way
        bool locked = false;               // the aim assist: on a target at the last step,
        float lock[2] = {0, 0};            // ... whose middle was here
        bool blocked = false;              // its triggers are not read until let go
        bool fire_was = false, reload_was = false;
        bool pulled_was[2] = {false, false};   // its two triggers, pulled past half
        double used = -1e9;                // when it was last touched
    };
    void assist(PadState& pad, const Seen& seen, float dt, float tilt, float& dx, float& dy, float& gx, float& gy, float& pull_x, float& pull_y) const;

    Guns d_;
    double last_ = -1;
    bool menu_held_[2] = {false, false};   // (menu(): at the last call)
    float at_[2][2] = {{0.5f, 0.5f}, {0.5f, 0.5f}};   // where each gun was last pointed
    bool aimed_[2] = {false, false};      // something has pointed it since the start
    bool in_hand_[2] = {false, false};    // at the last step: in a game, or a pad of theirs was used
    float still_at_[2][2] = {{0.5f, 0.5f}, {0.5f, 0.5f}};   // where each gun was when it last moved,
    double moved_[2] = {-1e9, -1e9};                      // ... and when (or fired, or reloaded)
    float reach_ = 0;                     // at the last step
    int first_pad_aims_ = -1;             // the pad that aims for player 1; -1: the mouse
    int second_pad_aims_ = -1;            // ... for player 2, while a second mouse, or the only one, is theirs; -1: that mouse
    // Whose the first pad and the only pointer are (Controls::pad_player
    // 0): both player 1's until player 2 takes one
    int first_pad_ = 0, pointer_gun_ = 0;
    bool pad_taken_ = false;              // player 2 has used the first pad, or joined with it
    int pad_player_was_ = 0;              // the setting at the last step
    double went_ = -1e9;                  // when a game last went
    // How much player 1's gun was used lately: with the mouse or the keys,
    // and with the first pad (seconds, the older the less). Which of the two
    // is in player 1's hands: the one used more
    float used_[2] = {0, 0};
    enum class Hand { Unknown, Mouse, Pad };
    Hand hand() const;
    float pointer_[2] = {-1e9f, -1e9f};   // where the mouse last was
    bool mouse_blocked_ = false;          // its buttons are not read until let go
    // The players' keys: their shoot and reload not read until let go, and
    // when they were last used (a sight moved with keys is in that player's hands)
    bool keys_blocked_[2] = {false, false};
    double keys_used_[2] = {-1e9, -1e9};
    // A player's key has this mouse button (nico::KEY_MOUSE_RIGHT, MIDDLE):
    // of any mouse, or one mouse's that names the mouse `i` of `all` (all
    // nullptr: one mouse's, whichever)
    bool takes(int button, const std::vector<nico::Mouse>* all, size_t i) const;
    // The mice read by themselves: whose each is, by its id ("": none), the
    // last to fire while there was one gun, what each did as last seen, and
    // each player's mouse's sight (a mouse that moves: moved by as much as
    // the mouse, from where the pointer was when it became a gun)
    struct MouseSeen {
        std::string id;
        unsigned presses = 0;
        double heard = -1;
    };
    std::string mouse_of_[2], last_fired_;
    std::vector<MouseSeen> mice_seen_;
    int picked_[2] = {0, 0};              // the guns picked, as the last step had them
    float mouse_at_[2][2] = {{0.5f, 0.5f}, {0.5f, 0.5f}}, mouse_was_[2][2] = {};
    bool mouse_placed_[2] = {false, false}, gun_blocked_[2] = {false, false};
    double gun_moved_[2] = {-1e9, -1e9};   // when each player's mouse last moved (or fired)
    MouseSeen& seen_mouse(const nico::Mouse& m, bool& first);
    double coin_until_ = -1;              // a pad's coin stays in for a moment
    PadState pad_[nico::Devices::PADS];
};

}   // namespace nico::gun
