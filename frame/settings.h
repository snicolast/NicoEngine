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
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "controls.h"

namespace nico {

struct Setting {
    enum class Kind : uint8_t {
        Switch,     // 0 off, 1 on
        Choice,     // one of `choices`, by its place in them (or by the number each has in `numbers`)
        Level,      // a number from `least` to `most`, `step` at a time
        Key,        // a key of the keyboard, by its Windows virtual-key code (as Live::controls has them); 0: none
        PadInput,   // a pad's button or trigger (Pad::Input); -1: none
        Kept,       // a number the menu never lists, kept in the file for whoever sets it
                    // (a page of the game's own sets it: the guns picked on "Gun test")
        Page,       // no value: a row that opens another page of the menu (`opens`), which is then under this
                    // one's and not among the others (a player's keys, under Guns). Its text is `unit` ("Change...")
        Action,     // no value: a row that has something done when it is accepted (a picture picked for the
                    // crosshair). It is then among what changed, for whoever shows the menu to do it. Its text
                    // is `unit` ("Choose PNG...")
    };
    std::string id;      // its name in the file and to whoever it is set through: small letters, digits and '_'
    std::string group;   // the page of the menu it is on
    std::string section;   // the heading it is under on that page (none: the page has no headings, or it comes before them)
    std::string label;
    Kind kind = Kind::Switch;
    int value = 0;
    int initial = 0;                     // its value when nothing was ever set
    int least = 0, most = 1, step = 1;   // (Level)
    std::string unit;                    // (Level) what follows the number: "%"
    std::vector<std::string> choices;    // (Choice)
    std::vector<int> numbers;            // (Choice) the value of each of them, where that is not its place among them: a
                                         // size, a rate, what the file may keep though the list is another one tomorrow
    std::string opens;                   // (Page) the page it opens: a group's, or one the game keeps by itself
    bool beside = false;                 // listed on the row of the one before it: a control's second key beside its first
    bool unlisted = false;   // on no page of this menu: it keeps its value, and a key it has is still no other's
    bool fixed = false;   // listed and never changed: a key that is always that key, and so nothing else's
    std::string idle;     // why it does nothing as the others are now ("Needs Ray tracing on"; none: it acts): listed greyed,
                          // may be chosen to read this, and keeps its value, which is not changed meanwhile
    std::string instead;  // (idle) what is written in the place of its value ("ray traced"; none: its value)
    std::string hint;     // a line about it, shown while it is the chosen one
    std::vector<std::string> hints;   // (Choice) a line about each choice, in the place of `hint` (none: `hint`)

    // The value that means nothing is given to it (Key, PadInput)
    int none() const { return kind == Kind::PadInput ? -1 : 0; }
    // Whether it may have this value
    bool takes(int v) const;
    // (Choice) Which of `choices` a value is (-1: none of them), and the value of one of them
    int place(int v) const;
    int place() const { return place(value); }
    int number(int place) const { return numbers.empty() ? place : numbers[size_t(place)]; }
    // Its value as a menu writes it: "on", "Medium", "70%", "Space", "RT"
    std::string text() const;
    // The line about it as it is set now
    const std::string& about() const {
        const int at = kind == Kind::Choice ? place() : value;
        return at >= 0 && size_t(at) < hints.size() ? hints[size_t(at)] : hint;
    }
};

// A key's name by its code ("Space", "A", "Left", "F2"; one with no name: "key 255")
std::string key_name(int vk);

// What a key's row may have besides a key (Setting::Kind::Key), as Virtua
// Cop 2's controls.ini has them (its src/runtime/bindings.h, issue 77: a
// GUN4IR in gamepad or hybrid mode sends its START and SELECT as a
// joystick's buttons, or as a mouse's right, middle, 4 and 5 buttons):
//
//   1..255    a key, by its Windows virtual-key code. The mouse's buttons are
//             keys too: 2 its right one, 4 its middle one, 5 and 6 its
//             buttons 4 and 5, of any mouse ("MOUSE RIGHT", "MOUSE MIDDLE",
//             "MOUSE 4", "MOUSE 5"). The left one never: the gun's trigger
//   MOUSE_INPUT and up: the right, middle, 4 or 5 button of one mouse or
//             light gun ("MOUSE 4 @ GUN4IR Pro Micro P2"), read by itself
//             (raw input). A right or middle button a row has no longer
//             reloads, on that gun alone (gun::Shooters::reloads)
//   JOY_INPUT and up: a joystick's button, a gamepad's too ("BUTTON 9 @
//             GUN4IR Pro Micro")
//
// A device is named as the system names it (frame/controls.h's Mouse::name,
// Joystick::name), with " #2" after it for the second of two alike; a name
// in controls.ini picks the devices whose names hold it (small or capital
// letters alike), or the one with that maker and product ("2341:8037"), and
// with " #2", the second of those. Who has such a device in hand never
// changes it: the name a row was given is the one it keeps. (The devices
// named are kept in a table for the run: the same name is the same number)
constexpr int MOUSE_INPUT = 0x1000;     // + device * 8 + the button's key code (2, 4, 5, 6)
constexpr int JOY_INPUT = 0x100000;     // + device * 256 + the button's number
inline bool is_mouse_input(int code) { return code >= MOUSE_INPUT && code < JOY_INPUT; }
inline bool is_joy_input(int code) { return code >= JOY_INPUT; }
constexpr int KEY_MOUSE_RIGHT = 0x02, KEY_MOUSE_MIDDLE = 0x04, KEY_MOUSE_4 = 0x05, KEY_MOUSE_5 = 0x06;
// One of those a row may have: right, middle, 4 or 5
inline bool is_mouse_button_key(int key) { return key == KEY_MOUSE_RIGHT || key == KEY_MOUSE_MIDDLE || key == KEY_MOUSE_4 || key == KEY_MOUSE_5; }
// One device's button as a row's input (-1: not one there can be; `device`
// empty: a mouse's is any mouse's key, 2, 4, 5 or 6)
int mouse_input(const std::string& device, int key);
int joy_input(const std::string& device, int button);
// The device and the button of such an input ("" and -1: not one)
std::string input_device(int code);
int input_button(int code);   // a mouse's: its key code (2, 4, 5, 6)
// An input as controls.ini writes it, in Sega Rally 2's and Virtua Cop 2's
// names: "A", "7", "NUM 0", "F5", "LEFT CTRL", "OEM 1", "MOUSE RIGHT", "MOUSE 4",
// "BUTTON 9 @ GUN4IR Pro Micro", "MOUSE 4 @ GUN4IR Pro Micro P2" (0: "")
std::string input_name(int code);
// ...and read back (the engine's names of the keys too: "Left Shift"). -1:
// not an input
int input_from_name(const std::string& name);
// As a menu shows it: a key's key_name, "GUN4IR Pro Micro: button 9", "Mouse right", "Mouse 4"
std::string input_label(int code);
// How controls.ini names each of these devices, in this order: its name
// without the file's separators (',' ';' '@'), " #2" after the second of
// two alike; one with no name, its maker's and product's numbers
struct DeviceName {
    std::string name;
    uint16_t vendor = 0, product = 0;
};
std::vector<std::string> device_labels(const std::vector<DeviceName>& all);
// Which of them a name of controls.ini picks
std::vector<bool> devices_named(const std::string& want, const std::vector<DeviceName>& all);
// Whether an input is held: a key (or any mouse's button) by `keys`, one
// mouse's button among `mice`, a joystick's among the devices' joysticks
bool input_held(int code, const std::function<bool(int)>& keys, const Devices* devices, const std::vector<Mouse>* mice);


// How a pad's buttons are named and drawn: as on an Xbox pad (A, B, LB, RT),
// or as on a PlayStation pad (cross, circle, L1, R2). The buttons are
// positions: South is A on the one and the cross on the other
enum class PadStyle : uint8_t { Xbox, PlayStation };
// The players' choice of it (0 Auto: as the pad in their hands, 1 Xbox, 2
// PlayStation), for a pad that has PlayStation's buttons or not
PadStyle pad_style_of(int choice, bool playstation_pad);
// The style the menus and the lines about the controls name a pad's buttons
// in now: the program sets it, as the players chose (Xbox until it does).
// Read from any thread
void set_pad_style(PadStyle style);
PadStyle pad_style();
// Which of the renderer's drawings a game may ask for the players have on
// now (Touch, source.h): the program sets it as they set the Effects page.
// Read from any thread
void set_touches_on(uint32_t touches);
uint32_t touches_on();
// A pad's input as such a pad has it marked: "A" / "Cross", "LB" / "L1",
// "RT" / "R2", "D-pad up"; without a style, in pad_style()
std::string pad_input_name(int input, PadStyle style);
std::string pad_input_name(int input);

// Every pad that is plugged in as one, for a menu any of them may drive (a
// Nintendo one when the pads that pressed A or B just now are all Nintendo's;
// a PlayStation one when the pads that did anything just now are all
// PlayStation's)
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

// controls.ini: the inputs of the rows that are keys (Setting::Kind::Key),
// by name, as Virtua Cop 2 and Sega Rally 2 keep theirs: under [keyboard], a
// line each, "p1_start = 1, BUTTON 9 @ GUN4IR", up to two inputs; the
// second is the row "<id>_also" where there is one ("p1_start_also"); an
// empty line, none. A line that names nothing that can be read is left out
SettingValues read_controls(const std::string& text);
std::string write_controls(const SettingValues& values, const std::vector<Setting>& known);
// Whether a setting's value goes in controls.ini rather than in the settings' file
bool in_controls(const Setting& s);
bool load_controls(const std::string& path, SettingValues& values);
bool save_controls(const std::string& path, const SettingValues& values, const std::vector<Setting>& known);

// A page of the menu that a game keeps by itself: what it lists is not a
// setting of the file above but something the game's own code sets and
// keeps (a steering wheel: which of its axes steers, how hard it pushes
// back). The game says the page's rows each time it is asked, and is asked
// to change one; while it wants something of the player (a control moved, a
// step of a setup gone through) it has a window over the page
struct Row {
    enum class Meter : uint8_t {
        None,
        Turn,     // `live` from -1 (all the way left) to 1
        Travel,   // `live` from 0 to 1 (a pedal)
        Button,   // `live` 1 while it is held
    };
    std::string group;   // the heading it is under
    std::string label, value, hint;
    float fill = -1;     // a bar for the value, 0..1 (-1: none)
    Meter meter = Meter::None;   // what the control it stands for reads now
    float live = 0;
    // Where the control points, across and down the game's screen, 0..1 (a
    // gun on a page of guns: a mark drawn there over the picture, with the
    // row's number); `mark`: in whose colour, 0 player 1's, 1 player 2's,
    // -1 nobody's. `points` false: it points nowhere
    bool points = false;
    float at[2] = {0, 0};
    int mark = -1;
    bool operator==(const Row&) const = default;
};
struct Prompt {
    bool on = false;
    std::string kicker;   // what it is part of ("WHEEL SETUP")
    std::string title, action, hint;
    int step = 0, steps = 0;   // step of steps (0: none shown)
    float progress = 0;        // 0..1: what moves, on its way to being taken
    float time_left = -1;      // 1..0 until it gives up (-1: it does not)
    std::string moving;        // what moves most now
    std::string done, note;    // what was just taken, and something about it
    std::vector<std::string> lines;     // a list under it
    std::vector<std::string> choices;   // what the player may answer, along the bottom
    bool operator==(const Prompt&) const = default;
};
// What a menu asks of the game about such a page
struct Ask {
    enum class What : uint8_t {
        Change,   // the row: `by` -1 or 1 (a row that is a control listens for it)
        Clear,    // the row has nothing any more
        Choose,   // the window's choice `by`
        Stop,     // the window goes away
    };
    What what = What::Change;
    int page = 0;   // of the game's own pages
    int row = 0;
    int by = 0;
    bool operator==(const Ask&) const = default;
};

// The menu: the settings a page at a time (a page for each group, in the
// order the groups first come), one of the page's chosen. It is given keys of
// its own (whoever shows it says which of the keyboard's they are) and a
// pad; a setting that is a key or a pad's input is changed by listening for
// the next one pressed
class Menu {
public:
    enum class Key { Up, Down, Left, Right, Accept, Back, Reset, PrevPage, NextPage, ResetPage };

    // Opens on the first page. `taken`: keys that no setting may have, each
    // with whose it is ("holds the game"). `own`: the names of the pages the
    // game keeps by itself, which come after the settings'. A setting that
    // opens a page (Kind::Page) no one has is not listed
    void open(std::vector<Setting> settings, std::vector<std::pair<int, std::string>> taken = {}, std::vector<std::string> own = {});
    void close();
    bool is_open() const { return open_; }

    const std::vector<Setting>& settings() const { return settings_; }
    const std::vector<std::string>& pages() const { return pages_; }
    int page() const { return page_; }
    // The page one is under (it has the row that opens it: Setting::Kind::Page), -1: under none
    int parent(int page) const { return page >= 0 && page < int(parents_.size()) ? parents_[size_t(page)] : -1; }
    // The settings of the page in hand (never a Kept one) and the chosen
    // one of them (-1: the page has none that can be changed), as places in
    // settings()
    std::vector<int> listed() const;
    int chosen() const { return chosen_; }

    // The page in hand when it is one of the game's own: which of them (-1:
    // it is a page of settings)
    int own() const;
    // That page's rows as the game has them now, and the game's window:
    // given each time the game is read (rows of no page when own() is -1).
    // true: what there is to show is not what it was
    bool shows(std::vector<Row> rows, Prompt prompt);
    const std::vector<Row>& rows() const { return rows_; }
    int row() const { return row_; }   // the chosen one (-1: the page has none)
    const Prompt& prompt() const { return prompt_; }
    int choice() const { return choice_; }   // of the window's choices
    // What was asked of the game since the last call, in order
    std::vector<Ask> take_asks();

    // Up and Down choose a row; Left and Right change a switch, a choice or a
    // level, and go along a row of several (Setting::beside); Accept changes
    // a switch or a choice too, makes a key or a pad's input listen, and
    // opens a page; Reset gives the chosen one its first value, ResetPage
    // every one of the page; PrevPage and NextPage go round the pages under
    // the same one; Back stops the listening, goes to the page this one is
    // under, or closes the menu.
    // On a page of the game's own: Up and Down choose a row, Left, Right and
    // Accept ask the game to change it, Reset to clear it. With the game's
    // window up: Left and Right choose among its choices, Accept answers,
    // Back asks the game to take it away, and nothing else is done
    void key(Key k);
    // A pointer's way of doing the same: a page gone to (as its keys would
    // get there), a setting of the page in hand chosen (by its place in
    // settings(); not one that is fixed), one given a value it may have (a
    // switch, a choice, a level), a row of the game's own page chosen. A
    // listening is let go of; with the game's window up nothing is done
    void go_to(int page);
    void choose(int setting);
    void set(int setting, int value);
    void choose_row(int row);
    // A setting changed elsewhere while the menu is open (a key of the
    // program's, the editor): its value shown as it is now, not a change of
    // the menu's (take_changed does not list it)
    void refresh(const std::string& id, int value);
    // ...and one whose choices are others now too (the sizes of another
    // screen): its value, its choices and the lines about them
    void refresh(const Setting& now);
    // Whether the chosen setting waits for a key or for a pad's input
    bool listening() const { return listening_; }
    // What was pressed while it listened: a key's code or a pad's input. One
    // that another setting had leaves that one with none
    void heard(int code);
    // Whether the chosen setting waits for a key (a key's row: a mouse's or
    // a joystick's button too, settings' inputs above), and something
    // pressed that it does not take, said while it goes on listening
    bool listens_for_key() const;
    void refuse(const std::string& why);
    // A pad as it is now, each time the devices are read: its cross and left
    // stick choose and change, South accepts, East goes back (the other way
    // round on a Nintendo pad), West resets (North the whole page, where
    // whoever shows the menu says so), the shoulders turn the pages;
    // listening for a pad's input, the first
    // button or trigger that goes down is it
    void pad(const Pad& p);
    void pad_resets_pages(bool on) { pad_resets_pages_ = on; }
    // Where whoever shows the menu can show a list: Accept on a switch, a
    // choice or a level opens the list of every value it may have, in place
    // of changing it (a level of more than LIST_MOST steps has none). While
    // the list is open Up and Down go along it, PrevPage and NextPage by
    // several at a time, Accept takes the one it is on and Back leaves the
    // setting as it was
    void lists(bool on) { lists_ = on; }
    // Who says which settings do nothing as the others are (Setting::idle):
    // asked as the menu opens and each time a value changes. One that is idle
    // may be chosen and not changed (ResetPage gives it its first value too)
    void idle_rule(std::function<void(std::vector<Setting>&)> rule) { rule_ = std::move(rule); }
    bool listing() const { return !values_.empty(); }
    struct Value {
        int value;
        std::string text;
    };
    const std::vector<Value>& values() const { return values_; }   // of the chosen setting
    int value_at() const { return value_at_; }                     // the one the list is on
    // A pointer's: the chosen setting's list opened (false: it has none), one of its values taken (-1: none, closed)
    bool open_list();
    void take_value(int at);
    static constexpr int LIST_MOST = 64;
    // Who drives the menu: a pad, once it did something in it (then its
    // buttons are what the menu's help shows, in pad_style()), until a key
    // or the pointer does. `driven` says so as the menu opens (by a pad's
    // sticks, or a key)
    bool by_pad() const { return by_pad_; }
    void driven(bool by_pad) { by_pad_ = by_pad; }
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
    bool idle() const { return chosen_ >= 0 && !settings_[size_t(chosen_)].idle.empty(); }
    void step(int dir);
    void move(int dir);
    void turn(int dir);
    void show(int page);
    void reset();
    std::vector<std::vector<int>> grid() const;

    bool open_ = false, listening_ = false;
    std::vector<Setting> settings_;
    std::function<void(std::vector<Setting>&)> rule_;
    std::vector<std::pair<int, std::string>> taken_;
    std::vector<std::string> pages_;
    std::vector<int> parents_;   // of each page (parent())
    int own_ = 0;   // how many of the last pages are the game's own
    std::vector<Row> rows_;
    Prompt prompt_;
    int row_ = -1, choice_ = 0;
    bool lists_ = false;
    std::vector<Value> values_;   // the open list's (none: no list is open)
    int value_at_ = 0;
    std::vector<Ask> asks_;
    int page_ = 0, chosen_ = -1;
    float listened_ = 0;
    std::vector<std::string> changed_;
    std::string note_;
    bool trigger_was_[2] = {true, true}, stick_was_[4] = {true, true, true, true};
    bool by_pad_ = false, from_pad_ = false, pad_resets_pages_ = false;
};

}   // namespace nico
