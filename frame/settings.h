// What a player may set of a game that runs inside the engine and of the
// program that shows it: a list of settings, each with a name, a value and
// what that value may be; the file they are kept in from one run to the
// next; and the menu that lists them and changes them.
//
// Nothing of a game is here and nothing of a window: a game's adapter says
// which settings it has (source.h, nico::Live::settings), whoever shows the
// game adds its own, draws the menu and gives it the keys.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "controls.h"

namespace nico {

struct Setting {
    enum class Kind : uint8_t {
        Switch,     // 0 off, 1 on
        Choice,     // one of `choices`, by its place in them
        Level,      // a number from `least` to `most`, `step` at a time
        Key,        // a key of the keyboard, by its Windows virtual-key code (as Live::controls has them); 0: none
        PadInput,   // a pad's button or trigger (Pad::Input); -1: none
    };
    std::string id;      // its name in the file and to whoever it is set through: small letters, digits and '_'
    std::string group;   // the page of the menu it is on
    std::string label;
    Kind kind = Kind::Switch;
    int value = 0;
    int initial = 0;                     // its value when nothing was ever set
    int least = 0, most = 1, step = 1;   // (Level)
    std::string unit;                    // (Level) what follows the number: "%"
    std::vector<std::string> choices;    // (Choice)
    bool fixed = false;   // listed and never changed: a key that is always that key, and so nothing else's
    std::string hint;     // a line about it, shown while it is the chosen one

    // The value that means nothing is given to it (Key, PadInput)
    int none() const { return kind == Kind::PadInput ? -1 : 0; }
    // Whether it may have this value
    bool takes(int v) const;
    // Its value as a menu writes it: "on", "Medium", "70%", "Space", "RT"
    std::string text() const;
};

// A key's name by its code ("Space", "A", "Left", "F2"; one with no name: "key 255")
std::string key_name(int vk);
// A pad's input as an Xbox pad has it marked: "A", "LB", "RT", "D-pad up"
std::string pad_input_name(int input);

// Every pad that is plugged in as one, for a menu any of them may drive
Pad any_pad(const Devices& all);

// The values a file keeps, by the settings' ids
using SettingValues = std::map<std::string, int>;
// A file's text: a line for each, "id = number"; what follows a '#' is not
// read, nor a line that is not of that shape
SettingValues read_settings(const std::string& text);
// ...and written: every value, the ones of `known` with what they are after a '#'
std::string write_settings(const SettingValues& values, const std::vector<Setting>& known);
// The file itself. Loading: false when it is not there (`values` is left as it was)
bool load_settings(const std::string& path, SettingValues& values);
bool save_settings(const std::string& path, const SettingValues& values, const std::vector<Setting>& known);

// The menu: the settings a page at a time (a page for each group, in the
// order the groups first come), one of the page's chosen. It is given keys of
// its own (whoever shows it says which of the keyboard's they are) and a
// pad; a setting that is a key or a pad's input is changed by listening for
// the next one pressed
class Menu {
public:
    enum class Key { Up, Down, Left, Right, Accept, Back, Reset, PrevPage, NextPage };

    // Opens on the first page. `taken`: keys that no setting may have, each
    // with whose it is ("holds the game")
    void open(std::vector<Setting> settings, std::vector<std::pair<int, std::string>> taken = {});
    void close();
    bool is_open() const { return open_; }

    const std::vector<Setting>& settings() const { return settings_; }
    const std::vector<std::string>& pages() const { return pages_; }
    int page() const { return page_; }
    // The settings of the page in hand and the chosen one of them (-1: the
    // page has none that can be changed), as places in settings()
    std::vector<int> listed() const;
    int chosen() const { return chosen_; }

    // Up and Down choose; Left and Right change a switch, a choice or a
    // level; Accept changes a switch or a choice too, and makes a key or a
    // pad's input listen; Reset gives the chosen one its first value; Back
    // stops the listening, or closes the menu
    void key(Key k);
    // Whether the chosen setting waits for a key or for a pad's input
    bool listening() const { return listening_; }
    // What was pressed while it listened: a key's code or a pad's input. One
    // that another setting had leaves that one with none
    void heard(int code);
    // A pad as it is now, each time the devices are read: its cross and left
    // stick choose and change, South accepts, East goes back, West resets,
    // the shoulders turn the pages; listening for a pad's input, the first
    // button or trigger that goes down is it
    void pad(const Pad& p);
    // Time going by: a listening nobody answers ends by itself (a pad alone
    // has no button left to stop it with)
    void wait(float seconds);

    // The ids of the settings changed since the last call, each once
    std::vector<std::string> take_changed();
    // A line about the last thing done: why a key was not taken, what was left without one
    const std::string& note() const { return note_; }

    static constexpr float LISTENS = 5.0f;   // seconds

private:
    void change(int i, int value);
    void step(int dir);
    void move(int dir);
    void turn(int dir);

    bool open_ = false, listening_ = false;
    std::vector<Setting> settings_;
    std::vector<std::pair<int, std::string>> taken_;
    std::vector<std::string> pages_;
    int page_ = 0, chosen_ = -1;
    float listened_ = 0;
    std::vector<std::string> changed_;
    std::string note_;
    bool trigger_was_[2] = {true, true}, stick_was_[4] = {true, true, true, true};
};

}   // namespace nico
