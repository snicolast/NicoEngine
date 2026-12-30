// The settings a player may change (frame/settings.h): what a value may be
// and how it is written, the file they are kept in, and the menu that lists
// them and changes them, with no game and no window: the keys and the pads
// are made up here.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "controls.h"
#include "settings.h"

using nico::Menu;
using nico::Pad;
using nico::Setting;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

Setting make(const char* id, const char* group, const char* label, Setting::Kind kind, int value) {
    Setting s;
    s.id = id, s.group = group, s.label = label, s.kind = kind, s.value = s.initial = value;
    return s;
}

// A menu's worth: two pages of plain settings, a page of keys (one always the same) and a page of a pad's inputs
std::vector<Setting> some() {
    std::vector<Setting> all;
    all.push_back(make("sharp", "Picture", "Sharp letters", Setting::Kind::Switch, 1));
    Setting width = make("width", "Picture", "Widest picture", Setting::Kind::Choice, 1);
    width.choices = {"4:3", "16:9", "21:9"};
    all.push_back(width);
    Setting volume = make("volume", "Sound", "Sound", Setting::Kind::Level, 5);
    volume.most = 10;
    all.push_back(volume);
    Setting share = make("share", "Sound", "Share", Setting::Kind::Level, 100);
    share.most = 100, share.step = 10, share.unit = "%";
    all.push_back(share);
    all.push_back(make("key_gas", "Keyboard", "Accelerate", Setting::Kind::Key, 0x26));
    all.push_back(make("key_brake", "Keyboard", "Brake", Setting::Kind::Key, 0x28));
    Setting test = make("key_test", "Keyboard", "TEST", Setting::Kind::Key, 0x71);
    test.fixed = true;
    all.push_back(test);
    all.push_back(make("pad_gas", "Pad", "Accelerate", Setting::Kind::PadInput, Pad::RightTrigger));
    all.push_back(make("pad_view", "Pad", "View", Setting::Kind::PadInput, Pad::North));
    return all;
}

const Setting& of(const Menu& m, const char* id) {
    for (const Setting& s : m.settings())
        if (s.id == id) return s;
    static const Setting none;
    return none;
}

void test_values() {
    std::vector<Setting> all = some();
    // What each kind may be
    CHECK(all[0].takes(0) && all[0].takes(1) && !all[0].takes(2) && !all[0].takes(-1));
    CHECK(all[1].takes(0) && all[1].takes(2) && !all[1].takes(3) && !all[1].takes(-1));
    CHECK(all[2].takes(0) && all[2].takes(10) && !all[2].takes(11) && !all[2].takes(-1));
    CHECK(all[3].takes(0) && all[3].takes(70) && all[3].takes(100) && !all[3].takes(75) && !all[3].takes(110));
    CHECK(all[4].takes(0) && all[4].takes(255) && !all[4].takes(256) && !all[4].takes(-1));
    CHECK(all[7].takes(-1) && all[7].takes(Pad::RightTrigger) && !all[7].takes(Pad::INPUTS) && !all[7].takes(-2));
    Setting broken = all[3];
    broken.step = 0;
    CHECK(!broken.takes(50));
    // ...and how a menu writes it
    CHECK(all[0].text() == "on" && all[1].text() == "16:9" && all[2].text() == "5" && all[3].text() == "100%");
    CHECK(all[4].text() == "Up" && all[7].text() == "RT" && all[8].text() == "Y");
    all[0].value = 0, all[1].value = 7, all[4].value = 0, all[7].value = -1;
    CHECK(all[0].text() == "off" && all[1].text() == "?" && all[4].text() == "none" && all[7].text() == "none");
    CHECK(all[4].none() == 0 && all[7].none() == -1);

    CHECK(nico::key_name('A') == "A" && nico::key_name('5') == "5" && nico::key_name(0x20) == "Space" && nico::key_name(0x25) == "Left");
    CHECK(nico::key_name(0x70) == "F1" && nico::key_name(0x7B) == "F12" && nico::key_name(0x87) == "F24" && nico::key_name(0x88) == "key 136");
    CHECK(nico::key_name(0x60) == "Num 0" && nico::key_name(0x69) == "Num 9" && nico::key_name(0x6A) == "Num *" && nico::key_name(0xDE) == "'");
    CHECK(nico::key_name(0x5F) == "key 95" && nico::key_name(0x2F) == "key 47" && nico::key_name(0x3A) == "key 58" && nico::key_name(0x5B) == "key 91");
    CHECK(nico::pad_input_name(Pad::South) == "A" && nico::pad_input_name(Pad::Right) == "D-pad right" && nico::pad_input_name(Pad::LeftTrigger) == "LT");
    CHECK(nico::pad_input_name(Pad::RightTrigger) == "RT" && nico::pad_input_name(Pad::INPUTS) == "input 16" && nico::pad_input_name(-1) == "input -1");
    // ... as a PlayStation pad has them marked, and in the style set for all
    using nico::PadStyle;
    CHECK(nico::pad_input_name(Pad::South, PadStyle::PlayStation) == "Cross" && nico::pad_input_name(Pad::North, PadStyle::PlayStation) == "Triangle");
    CHECK(nico::pad_input_name(Pad::LeftShoulder, PadStyle::PlayStation) == "L1" && nico::pad_input_name(Pad::RightTrigger, PadStyle::PlayStation) == "R2");
    CHECK(nico::pad_input_name(Pad::Up, PadStyle::PlayStation) == "D-pad up" && nico::pad_input_name(Pad::Start, PadStyle::Xbox) == "START");
    CHECK(nico::pad_style() == PadStyle::Xbox);
    nico::set_pad_style(PadStyle::PlayStation);
    CHECK(nico::pad_input_name(Pad::South) == "Cross" && nico::pad_input_name(Pad::Back) == "SHARE");
    nico::set_pad_style(PadStyle::Xbox);
    CHECK(nico::pad_input_name(Pad::South) == "A");
    // The players' choice: Auto as the pad, or one style whatever the pad
    CHECK(nico::pad_style_of(0, true) == PadStyle::PlayStation && nico::pad_style_of(0, false) == PadStyle::Xbox);
    CHECK(nico::pad_style_of(1, true) == PadStyle::Xbox && nico::pad_style_of(2, false) == PadStyle::PlayStation);

    // A pad's inputs: how far each is pressed
    Pad pad;
    pad.down[Pad::West] = true;
    pad.trigger[0] = 0.25f, pad.trigger[1] = 1.5f;
    CHECK(pad.amount(Pad::West) == 1 && pad.amount(Pad::South) == 0 && pad.amount(Pad::LeftTrigger) == 0.25f && pad.amount(Pad::RightTrigger) == 1);
    pad.trigger[0] = -1;
    CHECK(pad.amount(Pad::LeftTrigger) == 0 && pad.amount(-1) == 0 && pad.amount(Pad::INPUTS) == 0);
}

void test_file() {
    const std::string text = "# a note\nvolume = 7\n  width=2   # Picture, Widest picture: 21:9\nkey_gas = 87\nBad = 1\nno number =\nhalf = 3x\n"
                             "pad_view = -1\r\nnothing here\n= 4\nbig = 99999999\nlast = 12";
    const nico::SettingValues values = nico::read_settings(text);
    CHECK(values.size() == 5 && values.at("volume") == 7 && values.at("width") == 2 && values.at("key_gas") == 87 && values.at("pad_view") == -1 &&
          values.at("last") == 12);
    CHECK(nico::read_settings("").empty() && nico::read_settings("\n\n").empty());

    // Written: the known ones in their order with what they are, the rest after them; and read again the same
    const std::string out = nico::write_settings(values, some());
    CHECK(out.find("width = 2") != std::string::npos && out.find("# Picture, Widest picture: 21:9\n") != std::string::npos);
    CHECK(out.find("volume = 7") != std::string::npos && out.find("# Sound, Sound: 7\n") != std::string::npos);
    CHECK(out.find("# Keyboard, Accelerate: W\n") != std::string::npos && out.find("# Pad, View: none\n") != std::string::npos);
    CHECK(out.find("width") < out.find("volume") && out.find("volume") < out.find("key_gas") && out.find("pad_view") < out.find("last = 12\n"));
    CHECK(out.find("sharp") == std::string::npos);   // (never set: not written)
    CHECK(out.find("volume = 7") == out.rfind("volume = 7") && out.find("width = 2") == out.rfind("width = 2"));   // (each once)
    CHECK(nico::read_settings(out) == values);
    // A value its setting cannot have is kept as it is, with no word about it
    nico::SettingValues odd = values;
    odd["width"] = 9;
    const std::string odd_out = nico::write_settings(odd, some());
    CHECK(odd_out.find("# Picture, Widest picture\n") != std::string::npos && nico::read_settings(odd_out) == odd);

    const char* path = "settings_test.ini";
    remove(path);
    nico::SettingValues read = {{"kept", 1}};
    CHECK(!nico::load_settings(path, read) && read.size() == 1);
    CHECK(nico::save_settings(path, values, some()) && nico::load_settings(path, read) && read == values);
    remove(path);
    CHECK(!nico::save_settings("no_such_folder/settings.ini", values, some()));
}

void test_menu() {
    using Key = Menu::Key;
    Menu m;
    CHECK(!m.is_open());
    m.key(Key::Down);   // (closed: nothing)
    m.open(some(), {{0x74, "holds the game"}, {Pad::West, "is a key only"}});
    CHECK(m.is_open() && m.pages() == std::vector<std::string>({"Picture", "Sound", "Keyboard", "Pad"}) && m.page() == 0);
    CHECK(m.listed() == std::vector<int>({0, 1}) && m.chosen() == 0 && !m.listening() && m.take_changed().empty());

    // A switch: Left off, Right on, Accept the other; a choice: by one, never past its ends, Accept round and round
    m.key(Key::Left);
    CHECK(of(m, "sharp").value == 0 && m.take_changed() == std::vector<std::string>({"sharp"}) && m.take_changed().empty());
    m.key(Key::Left);
    CHECK(of(m, "sharp").value == 0 && m.take_changed().empty());
    m.key(Key::Right);
    m.key(Key::Accept);
    m.key(Key::Accept);
    CHECK(of(m, "sharp").value == 1 && m.take_changed() == std::vector<std::string>({"sharp"}));
    m.key(Key::Down);
    CHECK(m.chosen() == 1);
    m.key(Key::Right);
    m.key(Key::Right);
    CHECK(of(m, "width").value == 2);
    m.key(Key::Accept);
    CHECK(of(m, "width").value == 0);
    m.key(Key::Left);
    CHECK(of(m, "width").value == 0);
    m.key(Key::Reset);
    CHECK(of(m, "width").value == 1 && m.take_changed() == std::vector<std::string>({"width"}));
    // Up and Down go round the page
    m.key(Key::Down);
    CHECK(m.chosen() == 0);
    m.key(Key::Up);
    CHECK(m.chosen() == 1);

    // The pages, round and round; a level by its step, between its ends
    m.key(Key::NextPage);
    CHECK(m.page() == 1 && m.listed() == std::vector<int>({2, 3}) && m.chosen() == 2);
    m.key(Key::Accept);   // (nothing for a level)
    CHECK(of(m, "volume").value == 5 && !m.listening());
    for (int i = 0; i < 7; i++) m.key(Key::Right);
    CHECK(of(m, "volume").value == 10);
    m.key(Key::Down);
    m.key(Key::Right);
    CHECK(of(m, "share").value == 100);
    m.key(Key::Left);
    m.key(Key::Left);
    CHECK(of(m, "share").value == 80 && m.take_changed() == std::vector<std::string>({"volume", "share"}));
    m.key(Key::PrevPage);
    m.key(Key::PrevPage);
    CHECK(m.page() == 3 && m.chosen() == 7);
    m.key(Key::NextPage);
    CHECK(m.page() == 0 && m.chosen() == 0);

    // A key: Accept listens, the next key is it. One that is always something else's is not taken
    m.key(Key::PrevPage);
    m.key(Key::PrevPage);
    CHECK(m.page() == 2 && m.chosen() == 4 && m.listed() == std::vector<int>({4, 5, 6}));
    m.key(Key::Left);
    CHECK(of(m, "key_gas").value == 0x26 && !m.listening());
    m.heard('W');   // (not listening: not heard)
    CHECK(of(m, "key_gas").value == 0x26);
    m.key(Key::Accept);
    CHECK(m.listening());
    m.key(Key::Down);   // (its keys are not the menu's while it listens)
    m.key(Key::NextPage);
    CHECK(m.listening() && m.chosen() == 4 && m.page() == 2);
    m.heard(300);   // (no key: it listens on)
    CHECK(m.listening());
    m.heard('W');
    CHECK(!m.listening() && of(m, "key_gas").value == 'W' && m.note().empty() && m.take_changed() == std::vector<std::string>({"key_gas"}));
    m.key(Key::Accept);
    m.heard(0x71);
    CHECK(!m.listening() && of(m, "key_gas").value == 'W' && m.note() == "F2 is always TEST" && m.take_changed().empty());
    m.key(Key::Accept);
    CHECK(m.note().empty());
    m.heard(0x74);
    CHECK(!m.listening() && of(m, "key_gas").value == 'W' && m.note() == "F5 holds the game: no control can have it");
    // One that another control had: that one is left with none
    m.key(Key::Accept);
    m.heard(0x28);
    CHECK(of(m, "key_gas").value == 0x28 && of(m, "key_brake").value == 0 && m.note() == "Brake had Down: it has none now");
    CHECK(m.take_changed() == std::vector<std::string>({"key_brake", "key_gas"}));
    // Back stops a listening and leaves the menu open; the one always the same is never chosen
    m.key(Key::Down);
    CHECK(m.chosen() == 5 && m.note().empty());
    m.key(Key::Accept);
    m.key(Key::Back);
    CHECK(!m.listening() && m.is_open() && of(m, "key_brake").value == 0);
    m.key(Key::Down);
    CHECK(m.chosen() == 4);
    // Reset: its first key again, taken from whoever has it now
    m.key(Key::Down);
    m.key(Key::Reset);
    CHECK(of(m, "key_brake").value == 0x28 && of(m, "key_gas").value == 0 && !m.listening() && m.note() == "Accelerate had Down: it has none now");
    // The same key again is no change, and nobody loses it
    m.key(Key::Accept);
    m.heard(0x28);
    CHECK(of(m, "key_brake").value == 0x28 && m.note().empty());
    m.take_changed();
    // A listening nobody answers ends by itself
    m.key(Key::Accept);
    m.wait(Menu::LISTENS - 0.5f);
    CHECK(m.listening());
    m.wait(1);
    CHECK(!m.listening() && m.is_open() && !m.note().empty() && of(m, "key_brake").value == 0x28);
    m.wait(100);   // (not listening: nothing)
    CHECK(m.is_open());
    // (the wait starts again with each listening)
    m.key(Key::Accept);
    m.wait(Menu::LISTENS - 0.5f);
    CHECK(m.listening());
    m.key(Key::Back);

    // A key is not a pad's input: Y on the pad and the key of the same number do not clash,
    // and a key no control can have is nothing to a pad
    m.key(Key::Up);
    m.key(Key::Accept);
    m.heard(Pad::North);
    CHECK(m.chosen() == 4 && of(m, "key_gas").value == Pad::North);
    m.key(Key::Accept);
    m.heard(Pad::West);
    CHECK(of(m, "key_gas").value == Pad::North && !m.note().empty());
    m.key(Key::NextPage);
    CHECK(m.page() == 3 && m.chosen() == 7);
    m.key(Key::Accept);
    m.heard(Pad::North);
    CHECK(of(m, "pad_gas").value == Pad::North && of(m, "pad_view").value == -1 && m.note() == "View had Y: it has none now");
    CHECK(of(m, "key_gas").value == Pad::North);
    m.key(Key::Down);
    m.key(Key::Accept);
    m.heard(Pad::West);
    CHECK(of(m, "pad_view").value == Pad::West && m.note().empty());
    m.key(Key::Reset);
    CHECK(of(m, "pad_view").value == Pad::North && of(m, "pad_gas").value == -1);
    m.key(Key::Up);
    m.key(Key::Accept);
    m.heard(Pad::INPUTS);   // (no input)
    CHECK(m.listening());
    m.heard(-1);   // (none: it is left with none, and nobody else loses anything)
    CHECK(!m.listening() && of(m, "pad_gas").value == -1 && of(m, "pad_view").value == Pad::North && m.note().empty());
    m.key(Key::Down);
    m.key(Key::Accept);
    m.heard(-1);   // (a second one with none: none is nobody's to lose)
    CHECK(of(m, "pad_view").value == -1 && of(m, "pad_gas").value == -1 && m.note().empty());
    m.take_changed();

    // Back closes; closed, nothing is heard, and opened again it starts afresh
    m.key(Key::Back);
    CHECK(!m.is_open());
    m.key(Key::NextPage);
    m.heard('Q');
    CHECK(m.page() == 3 && m.take_changed().empty());
    m.open(some());
    CHECK(m.is_open() && m.page() == 0 && m.chosen() == 0 && of(m, "pad_gas").value == Pad::RightTrigger && m.note().empty());
    m.key(Key::NextPage);
    m.key(Key::NextPage);
    m.key(Key::Accept);
    m.heard(0x74);   // (nobody's this time)
    CHECK(of(m, "key_gas").value == 0x74);
    m.close();
    CHECK(!m.is_open() && !m.listening());

    // A page with nothing to change, and a menu of nothing
    Setting fixed = make("key_test", "Keyboard", "TEST", Setting::Kind::Key, 0x71);
    fixed.fixed = true;
    m.open({fixed});
    CHECK(m.chosen() == -1 && m.listed() == std::vector<int>({0}));
    for (Key k : {Key::Up, Key::Down, Key::Left, Key::Right, Key::Accept, Key::Reset, Key::NextPage}) m.key(k);
    CHECK(m.chosen() == -1 && !m.listening() && m.take_changed().empty() && m.is_open());
    m.open({});
    CHECK(m.is_open() && m.pages().empty() && m.listed().empty() && m.chosen() == -1);
    for (Key k : {Key::Up, Key::Left, Key::Accept, Key::Reset, Key::NextPage, Key::PrevPage}) m.key(k);
    m.key(Key::Back);
    CHECK(!m.is_open());
}

// Pads made up by hand
class Pads final : public nico::Devices {
public:
    Pad pads[PADS];
    const Pad& pad(int i) const override { return pads[i]; }
    void rumble(int, float, float, int) override {}
    void rumble_triggers(int, float, float, int) override {}
    bool joysticks(nico::Joysticks*) override { return false; }
};

void test_pad() {
    // Every pad as one
    Pads pads;
    CHECK(!nico::any_pad(pads).connected);
    pads.pads[1].connected = true;
    pads.pads[1].stick[0][0] = -0.5f, pads.pads[1].trigger[1] = 0.75f, pads.pads[1].down[Pad::South] = true;
    pads.pads[3].connected = true;
    pads.pads[3].stick[0][0] = 0.25f, pads.pads[3].stick[1][1] = 0.75f, pads.pads[3].trigger[1] = 0.5f, pads.pads[3].pressed[Pad::East] = true;
    pads.pads[2].down[Pad::North] = true;   // (not plugged in)
    Pad any = nico::any_pad(pads);
    CHECK(any.connected && any.stick[0][0] == -0.5f && any.stick[1][1] == 0.75f && any.trigger[0] == 0 && any.trigger[1] == 0.75f);
    CHECK(any.down[Pad::South] && any.pressed[Pad::East] && !any.down[Pad::North] && !any.pressed[Pad::South]);

    // The cross and the left stick choose and change, the shoulders turn the pages
    Menu m;
    Pad p;
    p.connected = true;
    auto press = [&](int button) {
        p.pressed[button] = p.down[button] = true;
        m.pad(p);
        p.pressed[button] = p.down[button] = false;
        m.pad(p);
    };
    p.stick[0][1] = 1;   // (held as the menu opens: not a push)
    m.pad(p);
    m.open(some());
    m.pad(p);
    CHECK(m.chosen() == 0);
    p.stick[0][1] = 0;
    m.pad(p);
    p.stick[0][1] = 1;
    m.pad(p);
    m.pad(p);   // (held: once)
    CHECK(m.chosen() == 1);
    p.stick[0][1] = 0;
    m.pad(p);
    p.stick[0][0] = 0.5f;   // (not far enough)
    m.pad(p);
    CHECK(of(m, "width").value == 1);
    p.stick[0][0] = 1;
    m.pad(p);
    CHECK(of(m, "width").value == 2);
    p.stick[0][0] = -1;
    m.pad(p);
    CHECK(of(m, "width").value == 1);
    p.stick[0][0] = 0, p.stick[0][1] = -1;
    m.pad(p);
    CHECK(m.chosen() == 0);
    p.stick[0][1] = 0;
    press(Pad::Down);
    press(Pad::Right);
    CHECK(m.chosen() == 1 && of(m, "width").value == 2);
    press(Pad::Up);
    press(Pad::Left);
    CHECK(m.chosen() == 0 && of(m, "sharp").value == 0);
    press(Pad::South);
    CHECK(of(m, "sharp").value == 1);
    press(Pad::Left);
    press(Pad::West);
    CHECK(of(m, "sharp").value == 1);   // (as at first)
    press(Pad::LeftShoulder);
    CHECK(m.page() == 3 && m.chosen() == 7);
    press(Pad::RightShoulder);
    press(Pad::LeftShoulder);

    // A pad's input: A listens, and is not itself what is heard; then the first button or trigger that goes down
    p.pressed[Pad::South] = p.down[Pad::South] = true;
    m.pad(p);
    CHECK(m.listening() && of(m, "pad_gas").value == Pad::RightTrigger);
    p.pressed[Pad::South] = false;
    m.pad(p);   // (still down: not pressed again)
    CHECK(m.listening());
    p.down[Pad::South] = false;
    p.trigger[0] = 0.4f;   // (not far enough)
    m.pad(p);
    CHECK(m.listening());
    p.trigger[0] = 0.9f;
    m.pad(p);
    CHECK(!m.listening() && of(m, "pad_gas").value == Pad::LeftTrigger);
    // (the trigger still held is not heard a second time)
    press(Pad::South);
    CHECK(m.listening());
    m.pad(p);
    CHECK(m.listening());
    p.trigger[0] = 0;
    m.pad(p);
    p.trigger[1] = 1;
    m.pad(p);
    CHECK(!m.listening() && of(m, "pad_gas").value == Pad::RightTrigger);
    p.trigger[1] = 0;
    m.pad(p);
    // B is a button like any other while it listens: it does not go back
    press(Pad::South);
    press(Pad::East);
    CHECK(m.is_open() && !m.listening() && of(m, "pad_gas").value == Pad::East);
    // The stick is not an input, nor the pad a key
    press(Pad::South);
    p.stick[0][0] = 1;
    m.pad(p);
    p.stick[0][0] = 0;
    CHECK(m.listening());
    m.key(Menu::Key::Back);
    press(Pad::LeftShoulder);
    CHECK(m.page() == 2);
    press(Pad::South);
    press(Pad::North);
    CHECK(m.listening() && of(m, "key_gas").value == 0x26);
    m.key(Menu::Key::Back);
    // B goes back: the menu closes, and a closed menu takes nothing of a pad
    press(Pad::East);
    CHECK(!m.is_open());
    press(Pad::South);
    CHECK(!m.is_open() && !m.listening());
    // What is held as it opens is not a pull, though the menu was told nothing of the pad meanwhile
    p.trigger[0] = 1;
    m.open(some());
    m.key(Menu::Key::PrevPage);
    m.key(Menu::Key::Accept);
    m.pad(p);
    CHECK(m.listening() && of(m, "pad_gas").value == Pad::RightTrigger);
    m.close();
    p.trigger[0] = 0;
    // A trigger held while it was closed is not a pull when it listens
    p.trigger[1] = 1;
    m.pad(p);
    m.open(some());
    press(Pad::LeftShoulder);
    press(Pad::Down);
    press(Pad::South);
    CHECK(m.listening() && m.chosen() == 8);
    m.pad(p);
    CHECK(m.listening());
}

// The pages a game keeps by itself: after the settings', their rows given by
// whoever reads the game, and what the keys ask of the game
// A Nintendo pad: A, on the right (East), accepts and B (South) goes back;
// what a pad's input is heard as is still the button's position
void test_nintendo_pad() {
    Pads pads;
    pads.pads[0].connected = true, pads.pads[0].nintendo = true;
    pads.pads[1].connected = true;
    pads.pads[0].pressed[Pad::East] = true;
    CHECK(nico::any_pad(pads).nintendo);
    pads.pads[1].pressed[Pad::South] = true;   // (an Xbox pad's A at the same time: an Xbox pad's way)
    CHECK(!nico::any_pad(pads).nintendo);
    pads.pads[0].pressed[Pad::East] = pads.pads[1].pressed[Pad::South] = false;
    CHECK(!nico::any_pad(pads).nintendo);

    Menu m;
    Pad p;
    p.connected = true, p.nintendo = true;
    auto press = [&](int button) {
        p.pressed[button] = p.down[button] = true;
        m.pad(p);
        p.pressed[button] = p.down[button] = false;
        m.pad(p);
    };
    m.open(some());
    const int sharp = of(m, "sharp").value;
    press(Pad::East);   // (A: the switch changes)
    CHECK(m.is_open() && of(m, "sharp").value != sharp);
    press(Pad::South);  // (B: the menu closes)
    CHECK(!m.is_open());
}

// A PlayStation pad: the pads that did something just now are all
// PlayStation's. And a pad drives the menu once it did something in it,
// until a key or the pointer does
void test_playstation_pad() {
    Pads pads;
    pads.pads[0].connected = true, pads.pads[0].playstation = true;
    pads.pads[1].connected = true;
    CHECK(!nico::any_pad(pads).playstation);   // (nothing done)
    pads.pads[0].pressed[Pad::Down] = true;
    CHECK(nico::any_pad(pads).playstation);
    pads.pads[1].stick[0][0] = 1.0f;   // (the other pad's stick at the same time: not all PlayStation's)
    CHECK(!nico::any_pad(pads).playstation);
    pads.pads[0].pressed[Pad::Down] = false, pads.pads[1].stick[0][0] = 0;

    Menu m;
    Pad p;
    p.connected = true;
    m.open(some());
    CHECK(!m.by_pad());
    m.pad(p);   // (nothing done: nothing said)
    CHECK(!m.by_pad());
    p.pressed[Pad::Down] = p.down[Pad::Down] = true;
    m.pad(p);
    CHECK(m.by_pad());
    p.pressed[Pad::Down] = p.down[Pad::Down] = false;
    m.pad(p);
    CHECK(m.by_pad());
    m.key(Menu::Key::Down);   // a key: the keys' again
    CHECK(!m.by_pad());
    p.stick[0][1] = 1.0f;     // a stick
    m.pad(p);
    CHECK(m.by_pad());
    m.go_to(0);               // the pointer
    CHECK(!m.by_pad());
    m.driven(true);           // opened by a pad's sticks
    CHECK(m.by_pad());
    m.driven(false);
    CHECK(!m.by_pad());
}

void test_own_pages() {
    using Key = Menu::Key;
    using nico::Ask;
    auto row = [](const char* group, const char* label, const char* value) {
        nico::Row r;
        r.group = group, r.label = label, r.value = value;
        return r;
    };
    const std::vector<nico::Row> wheel = {row("CONTROLS", "STEERING", "AXIS 0"), row("CONTROLS", "BRAKE", "AXIS 2"), row("FORCE", "GAIN", "70%")};
    Menu m;
    // Closed, or opened with none: no page is the game's
    CHECK(m.own() == -1 && !m.shows(wheel, {}) && m.rows().empty() && m.row() == -1);
    m.open(some());
    CHECK(m.pages().size() == 4 && m.own() == -1);
    CHECK(!m.shows(wheel, {}) && m.rows().empty());   // (rows of no page are not kept)
    m.close();

    m.open(some(), {}, {"Wheel", "Lights"});
    CHECK(m.pages().size() == 6 && m.pages()[4] == "Wheel" && m.pages()[5] == "Lights" && m.own() == -1 && m.chosen() == 0);
    m.key(Key::PrevPage);
    CHECK(m.page() == 5 && m.own() == 1 && m.chosen() == -1 && m.listed().empty() && m.row() == -1);
    m.key(Key::PrevPage);
    CHECK(m.page() == 4 && m.own() == 0 && m.row() == -1);
    // Before its rows came, the keys ask nothing
    m.key(Key::Accept);
    m.key(Key::Down);
    CHECK(m.take_asks().empty() && m.row() == -1);
    // Its rows: told once when they change, the first one chosen
    CHECK(m.shows(wheel, {}) && m.rows() == wheel && m.row() == 0);
    CHECK(!m.shows(wheel, {}));
    std::vector<nico::Row> moved = wheel;
    moved[0].live = 0.5f;
    CHECK(m.shows(moved, {}) && m.rows()[0].live == 0.5f && m.row() == 0);
    // Up and Down choose, round and round
    m.key(Key::Down);
    CHECK(m.row() == 1);
    m.key(Key::Down);
    m.key(Key::Down);
    CHECK(m.row() == 0);
    m.key(Key::Up);
    CHECK(m.row() == 2 && m.take_asks().empty() && m.take_changed().empty());
    // Left, Right and Accept ask the game to change the row, Reset to clear it; nothing of the menu's own changes
    m.key(Key::Left);
    m.key(Key::Right);
    m.key(Key::Accept);
    m.key(Key::Reset);
    const std::vector<Ask> asked = m.take_asks();
    CHECK(asked.size() == 4);
    if (asked.size() == 4) {
        CHECK((asked[0] == Ask{Ask::What::Change, 0, 2, -1}));
        CHECK((asked[1] == Ask{Ask::What::Change, 0, 2, 1}));
        CHECK((asked[2] == Ask{Ask::What::Change, 0, 2, 1}));
        CHECK((asked[3] == Ask{Ask::What::Clear, 0, 2, 0}));
    }
    CHECK(m.take_asks().empty() && m.take_changed().empty() && !m.listening() && m.is_open());
    // Fewer rows than before: the chosen one is still one of them
    CHECK(m.shows({wheel[0]}, {}) && m.row() == 0);
    CHECK(m.shows(wheel, {}));
    m.key(Key::Down);

    // The game's window: Left and Right go round its choices, Accept answers, and nothing else is done
    nico::Prompt p;
    p.on = true, p.title = "FORCE FEEDBACK", p.action = "WHICH WAY?", p.choices = {"RIGHT", "LEFT", "AGAIN"};
    CHECK(m.shows(wheel, p) && m.prompt() == p && m.choice() == 0 && m.row() == 1);
    m.key(Key::Left);
    CHECK(m.choice() == 2);
    m.key(Key::Right);
    m.key(Key::Right);
    CHECK(m.choice() == 1);
    m.key(Key::Up);
    m.key(Key::Down);
    m.key(Key::Reset);
    m.key(Key::NextPage);
    m.key(Key::PrevPage);
    CHECK(m.row() == 1 && m.page() == 4 && m.take_asks().empty());
    m.key(Key::Accept);
    CHECK((m.take_asks() == std::vector<Ask>{{Ask::What::Choose, 0, 0, 1}}));
    // What moves in it does not move the choice; another step starts from its first
    nico::Prompt q = p;
    q.progress = 0.5f, q.moving = "AXIS 0";
    CHECK(m.shows(wheel, q) && m.choice() == 1);
    q.action = "LET GO OF THE WHEEL";
    CHECK(m.shows(wheel, q) && m.choice() == 0);
    m.key(Key::Right);
    q.title = "STEERING";
    CHECK(m.choice() == 1 && m.shows(wheel, q) && m.choice() == 0);
    m.key(Key::Right);
    q.choices = {"SKIP"};
    CHECK(m.choice() == 1 && m.shows(wheel, q) && m.choice() == 0);
    m.key(Key::Right);
    CHECK(m.choice() == 0);
    // (gone and up again, the same to the letter: its first choice too)
    q.choices = {"YES", "NO"};
    m.shows(wheel, q);
    m.key(Key::Right);
    CHECK(m.choice() == 1 && m.shows(wheel, {}) && m.shows(wheel, q) && m.choice() == 0);
    // A window with no choice (a control listening): Accept answers its first all the same, Left and Right do nothing
    q.choices.clear();
    CHECK(m.shows(wheel, q));
    m.key(Key::Left);
    m.key(Key::Right);
    CHECK(m.choice() == 0);
    m.key(Key::Accept);
    CHECK((m.take_asks() == std::vector<Ask>{{Ask::What::Choose, 0, 0, 0}}));
    // Back takes the window away and the menu stays; once it is gone, Back closes the menu
    m.key(Key::Back);
    CHECK(m.is_open() && (m.take_asks() == std::vector<Ask>{{Ask::What::Stop, 0, 0, 0}}));
    CHECK(m.shows(wheel, {}) && !m.prompt().on);
    m.key(Key::Back);
    CHECK(!m.is_open() && m.take_asks().empty() && m.rows().empty() && m.own() == -1);

    // Another of the game's pages: asked about by its own place, and the rows of the page left are not its rows
    m.open(some(), {}, {"Wheel", "Lights"});
    m.key(Key::PrevPage);
    m.key(Key::PrevPage);
    m.shows(wheel, {});
    m.key(Key::Down);
    m.key(Key::NextPage);
    CHECK(m.own() == 1 && m.rows().empty() && m.row() == -1);
    m.shows({wheel[2]}, {});
    m.key(Key::Right);
    CHECK((m.take_asks() == std::vector<Ask>{{Ask::What::Change, 1, 0, 1}}));
    // Opened again with something still asked: it is not asked of the game any more
    m.key(Key::Left);
    m.open(some(), {}, {"Wheel"});
    CHECK(m.take_asks().empty());
    m.close();

    // A pad on such a page: its cross chooses, A asks, X clears, B closes; and it answers the window
    m.open(some(), {}, {"Wheel"});
    m.key(Key::PrevPage);
    m.shows(wheel, {});
    Pad pad;
    pad.connected = true;
    auto press = [&](int button) {
        pad.pressed[button] = pad.down[button] = true;
        m.pad(pad);
        pad.pressed[button] = pad.down[button] = false;
        m.pad(pad);
    };
    press(Pad::Down);
    press(Pad::South);
    press(Pad::West);
    CHECK(m.row() == 1 && (m.take_asks() == std::vector<Ask>{{Ask::What::Change, 0, 1, 1}, {Ask::What::Clear, 0, 1, 0}}));
    m.shows(wheel, p);
    press(Pad::Right);
    press(Pad::South);
    press(Pad::East);
    CHECK(m.is_open() && (m.take_asks() == std::vector<Ask>{{Ask::What::Choose, 0, 0, 1}, {Ask::What::Stop, 0, 0, 0}}));
    // Closed from outside with the window up: the game is asked to take it away
    m.close();
    CHECK((m.take_asks() == std::vector<Ask>{{Ask::What::Stop, 0, 0, 0}}) && !m.prompt().on);
    m.close();
    CHECK(m.take_asks().empty());
    // Opened again: nothing of the last time is left, and a page of settings works as ever next to the game's
    m.open(some(), {}, {"Wheel"});
    CHECK(m.own() == -1 && m.rows().empty() && !m.prompt().on && m.take_asks().empty());
    m.key(Key::Accept);
    CHECK(m.take_changed() == std::vector<std::string>{"sharp"} && m.take_asks().empty());
    m.key(Key::NextPage);
    m.key(Key::NextPage);
    m.key(Key::NextPage);
    m.key(Key::NextPage);
    CHECK(m.own() == 0);
    m.key(Key::NextPage);
    CHECK(m.own() == -1 && m.page() == 0 && m.chosen() == 0);
}

// A pointer: pages gone to, settings chosen and given values, rows of the game's own page chosen
void test_pointer() {
    using Key = Menu::Key;
    Menu m;
    m.go_to(1);   // (closed: nothing)
    CHECK(m.page() == 0);
    m.open(some(), {}, {"Wheel"});
    m.go_to(1);
    CHECK(m.page() == 1 && m.chosen() == 2);   // Sound, its first
    m.go_to(7);
    m.go_to(-1);
    CHECK(m.page() == 1);
    m.choose(3);
    CHECK(m.chosen() == 3);
    m.choose(0);   // (not on this page)
    CHECK(m.chosen() == 3);
    m.set(2, 7);
    CHECK(m.chosen() == 2 && of(m, "volume").value == 7);
    m.set(2, 11);   // (more than it may be)
    m.set(3, 55);   // (not a step of it)
    CHECK(of(m, "volume").value == 7 && of(m, "share").value == 100 && m.chosen() == 3);
    std::vector<std::string> changed = m.take_changed();
    CHECK(changed.size() == 1 && changed[0] == "volume");
    // (changed elsewhere: shown as it is, not the menu's change)
    m.refresh("volume", 4);
    m.refresh("volume", 11);   // (more than it may be)
    m.refresh("nothing", 1);
    CHECK(of(m, "volume").value == 4 && m.take_changed().empty() && m.chosen() == 3);
    m.go_to(0);
    m.set(1, 2);
    m.set(0, 0);
    CHECK(of(m, "width").value == 2 && of(m, "sharp").value == 0 && m.chosen() == 0);
    // Keys: chosen, never given a value this way; a fixed one is not chosen
    m.go_to(2);
    m.choose(6);
    CHECK(m.chosen() == 4);
    m.choose(5);
    m.key(Key::Accept);
    CHECK(m.listening() && m.chosen() == 5);
    m.set(5, 0x41);
    CHECK(!m.listening() && of(m, "key_brake").value == 0x28);
    m.key(Key::Accept);
    m.choose(4);   // (another chosen: the listening let go of)
    CHECK(!m.listening() && m.chosen() == 4);
    // The game's own page: its rows chosen
    m.go_to(4);
    CHECK(m.own() == 0);
    nico::Row a, b;
    a.label = "STEERING", b.label = "GAIN";
    m.shows({a, b}, {});
    m.choose_row(1);
    CHECK(m.row() == 1);
    m.choose_row(2);
    CHECK(m.row() == 1);
    // ...not while its window is up, and no page either
    nico::Prompt p;
    p.on = true, p.title = "TURN THE WHEEL";
    m.shows({a, b}, p);
    m.choose_row(0);
    m.go_to(0);
    CHECK(m.row() == 1 && m.page() == 4);
    m.close();
    m.go_to(1);
    CHECK(!m.is_open());
}

}   // namespace

// A number kept in the file for a page of the game's own (the guns picked on
// "Gun test"): any value, never on the menu's pages, not a page of its own
void test_kept() {
    std::vector<Setting> all = some();
    Setting kept;
    kept.id = "gun_p1", kept.group = all[0].group, kept.label = "Player 1's gun", kept.kind = Setting::Kind::Kept, kept.value = 424242;
    Setting alone = kept;
    alone.id = "gun_p2", alone.group = "Hidden";
    CHECK(kept.takes(-7) && kept.takes(999999) && kept.text() == "424242");
    all.insert(all.begin() + 1, kept);
    all.push_back(alone);
    nico::Menu menu;
    menu.open(all);
    CHECK(std::find(menu.pages().begin(), menu.pages().end(), "Hidden") == menu.pages().end());
    for (int page = 0; page < int(menu.pages().size()); page++) {
        menu.go_to(page);
        for (int i : menu.listed()) CHECK(menu.settings()[size_t(i)].kind != Setting::Kind::Kept);
    }
    // (kept in the file as any other)
    const nico::SettingValues values = nico::read_settings(nico::write_settings({{"gun_p1", 424242}, {"gun_p2", -5}}, all));
    CHECK(values.at("gun_p1") == 424242 && values.at("gun_p2") == -5);
}

// A key's row may have a joystick's button, or one mouse's: named as Virtua
// Cop 2's controls.ini names them, and kept in such a file
void test_inputs() {
    using nico::input_from_name;
    using nico::input_name;
    // Keys, in Sega Rally 2's names (and the engine's own read back too)
    CHECK(input_name('A') == "A" && input_name('7') == "7" && input_name(0x60) == "NUM 0" && input_name(0x74) == "F5" && input_name(0xA2) == "LEFT CTRL");
    CHECK(input_name(0xBA) == "OEM 1" && input_name(0x20) == "SPACE" && input_name(0x04) == "MOUSE MIDDLE" && input_name(0x05) == "MOUSE 4" && input_name(0) == "");
    for (int k = 1; k <= 255; k++) CHECK(input_from_name(input_name(k)) == k);
    CHECK(input_from_name("left ctrl") == 0xA2 && input_from_name("Left Shift") == 0xA0 && input_from_name("Num 3") == 0x63 && input_from_name("NUM ENTER") == 0x0D);
    CHECK(input_from_name("") == -1 && input_from_name("NO SUCH KEY") == -1 && input_from_name("KEY 300") == -1);
    // A joystick's button and one mouse's: the same name is the same number, for the run
    const int start = input_from_name("BUTTON 9 @ GUN4IR Pro Micro");
    CHECK(nico::is_joy_input(start) && start == nico::joy_input("GUN4IR Pro Micro", 9) && input_name(start) == "BUTTON 9 @ GUN4IR Pro Micro");
    CHECK(nico::input_device(start) == "GUN4IR Pro Micro" && nico::input_button(start) == 9 && input_from_name("button 9 @  GUN4IR Pro Micro ") == start);
    const int coin = input_from_name("MOUSE 4 @ GUN4IR Pro Micro P2");
    CHECK(nico::is_mouse_input(coin) && input_name(coin) == "MOUSE 4 @ GUN4IR Pro Micro P2" && nico::input_button(coin) == nico::KEY_MOUSE_4);
    CHECK(input_from_name("MOUSE MIDDLE @ x") != coin && nico::input_label(input_from_name("MOUSE MIDDLE @ x")) == "x: mouse middle");
    CHECK(nico::input_label(start) == "GUN4IR Pro Micro: button 9" && nico::input_label(0x06) == "Mouse 5" && nico::input_label('A') == "A");
    CHECK(input_from_name("MOUSE 4") == nico::KEY_MOUSE_4 && input_from_name("MOUSE 1 @ x") == -1 && input_from_name("BUTTON @ x") == -1 && input_from_name("BUTTON 3 @") == -1);
    CHECK(input_from_name("BUTTON 999 @ x") == -1 && input_from_name("AXIS 1 @ x") == -1);
    // A mouse's right button too (it then reloads that gun no more); the left one never (the gun's trigger)
    CHECK(input_name(0x02) == "MOUSE RIGHT" && input_from_name("mouse right") == nico::KEY_MOUSE_RIGHT && nico::input_label(0x02) == "Mouse right");
    const int right = input_from_name("MOUSE RIGHT @ GUN4IR #2");
    CHECK(nico::is_mouse_input(right) && nico::input_button(right) == nico::KEY_MOUSE_RIGHT && input_name(right) == "MOUSE RIGHT @ GUN4IR #2");
    CHECK(nico::input_label(right) == "GUN4IR #2: mouse right" && input_from_name("MOUSE LEFT @ x") == -1 && nico::mouse_input("x", 0x01) == -1);
    // A key's row takes them; one that names no device known is no input
    Setting key = make("p1_start", "Player 1 keys", "START", Setting::Kind::Key, 0);
    CHECK(key.takes(start) && key.takes(coin) && key.takes(0x41) && !key.takes(256) && !key.takes(nico::JOY_INPUT + 255 * 256 * 100) && !key.takes(-1));
    key.value = start;
    CHECK(key.text() == "GUN4IR Pro Micro: button 9");

    // The devices as controls.ini names them, and which of them a name picks
    const std::vector<nico::DeviceName> all = {{"GUN4IR Pro Micro", 0x2341, 0x8042}, {"Xbox Controller", 0x045E, 0x0B12}, {"GUN4IR Pro Micro", 0x2341, 0x8042}, {"", 0x1234, 0xABCD}, {"A, B @ C", 0, 0}};
    CHECK(nico::device_labels(all) == std::vector<std::string>({"GUN4IR Pro Micro #1", "Xbox Controller", "GUN4IR Pro Micro #2", "1234:ABCD", "A  B   C"}));
    CHECK(nico::devices_named("gun4ir", all) == std::vector<bool>({true, false, true, false, false}));
    CHECK(nico::devices_named("GUN4IR Pro Micro #2", all) == std::vector<bool>({false, false, true, false, false}));
    CHECK(nico::devices_named("2341:8042 #1", all) == std::vector<bool>({true, false, false, false, false}));
    CHECK(nico::devices_named("1234:abcd", all) == std::vector<bool>({false, false, false, true, false}));
    CHECK(nico::devices_named("xbox", all) == std::vector<bool>({false, true, false, false, false}));
    CHECK(nico::devices_named("#2", all) == std::vector<bool>(5, false) && nico::devices_named("nothing", all) == std::vector<bool>(5, false));
    // "GUN4IR #2": the second of those whose names have it, whatever else their names say
    CHECK(nico::devices_named("GUN4IR #2", all) == std::vector<bool>({false, false, true, false, false}));
    // "#1" is not "#10"
    const std::vector<nico::DeviceName> ten(10, nico::DeviceName{"Gun", 0, 0});
    std::vector<bool> first(10, false), tenth(10, false);
    first[0] = tenth[9] = true;
    CHECK(nico::devices_named("Gun #1", ten) == first && nico::devices_named("Gun #10", ten) == tenth && nico::device_labels(ten)[9] == "Gun #10");

    // controls.ini: as Virtua Cop 2 writes it, read; and written back with the rows' names
    const std::string vc2 =
        "; Nico VC2: the keyboard's keys for the two players.\n"
        "[keyboard]\n"
        "p1_up = \n"
        "p1_start = BUTTON 9 @ GUN4IR, 7\n"
        "P2_UP = UP\n"
        "p2_coin = MOUSE 4 @ GUN4IR Pro Micro P2\n"
        "p2_shoot = RIGHT CTRL, NO SUCH KEY\n"
        "p2_reload = NO SUCH KEY\n"
        "[other]\n"
        "p1_down = A\n";
    const nico::SettingValues read = nico::read_controls(vc2);
    CHECK(read.at("p1_up") == 0 && read.at("p1_up_also") == 0);
    CHECK(read.at("p1_start") == nico::joy_input("GUN4IR", 9) && read.at("p1_start_also") == '7');
    CHECK(read.at("p2_up") == 0x26 && read.at("p2_coin") == coin && read.at("p2_shoot") == 0xA3 && read.at("p2_shoot_also") == 0);
    CHECK(!read.count("p2_reload") && !read.count("p1_down"));   // (nothing that can be read; not under [keyboard])
    std::vector<Setting> rows;
    for (const char* id : {"p1_up", "p1_up_also", "p1_start", "p1_start_also", "p2_up", "p2_coin", "p2_coin_also"}) {
        rows.push_back(make(id, id[1] == '1' ? "Player 1 keys" : "Player 2 keys", id, Setting::Kind::Key, 0));
    }
    rows.push_back(make("key_test", "Keyboard", "TEST", Setting::Kind::Key, 0x71));
    rows.back().fixed = true;
    rows.push_back(make("volume", "Sound", "Sound", Setting::Kind::Level, 5));
    CHECK(nico::in_controls(rows[0]) && !nico::in_controls(rows[7]) && !nico::in_controls(rows[8]));
    const std::string text = nico::write_controls(read, rows);
    CHECK(text.find("[keyboard]\np1_up = \np1_start = BUTTON 9 @ GUN4IR, 7\n\np2_up = UP\np2_coin = MOUSE 4 @ GUN4IR Pro Micro P2\n") != std::string::npos);
    CHECK(text.find("key_test") == std::string::npos && text.find("volume") == std::string::npos && text.find("_also") == std::string::npos);
    nico::SettingValues again = nico::read_controls(text);
    for (const char* id : {"p1_up", "p1_up_also", "p1_start", "p1_start_also", "p2_up", "p2_coin"}) CHECK(again.at(id) == read.at(id));
    // ... a row it does not name keeps its first value
    rows[4].initial = rows[4].value = 'U';
    CHECK(nico::write_controls({}, rows).find("p2_up = U\n") != std::string::npos);

    // The menu: a key's row listening hears a joystick's button or one mouse's
    // too; one that another row had leaves it; what it does not take is said
    Menu m;
    std::vector<Setting> keys = {make("p1_start", "Player 1 keys", "START", Setting::Kind::Key, 0), make("p2_start", "Player 2 keys", "START", Setting::Kind::Key, 0)};
    keys[1].value = start;
    m.open(keys);
    CHECK(!m.listens_for_key());
    m.key(Menu::Key::Accept);
    CHECK(m.listening() && m.listens_for_key());
    m.refuse("That was the left button of GUN4IR Pro Micro: the gun's trigger, kept. Press another");
    CHECK(m.listening() && m.note().find("left button") != std::string::npos);
    m.heard(start);
    CHECK(!m.listening() && m.settings()[0].value == start && m.settings()[1].value == 0 && m.note().find("GUN4IR Pro Micro: button 9") != std::string::npos);
    m.refuse("late");   // (not listening: nothing)
    CHECK(m.note().find("late") == std::string::npos);
}

// Pages opened from a row of another, a control's keys side by side, a page as at first
void test_pages_under() {
    using Key = Menu::Key;
    using Kind = Setting::Kind;
    auto opens = [](const char* group, const char* page) {
        Setting s;
        s.id = std::string("open_") + page, s.group = group, s.label = s.opens = page, s.kind = Kind::Page, s.unit = "Change...";
        return s;
    };
    std::vector<Setting> all = {make("bright", "Picture", "Bright", Kind::Switch, 1), make("mouse", "Guns", "Mouse", Kind::Switch, 1),
                                opens("Guns", "Test"), opens("Guns", "Keys 1"), opens("Guns", "Keys 2"), opens("Guns", "Nowhere")};
    for (const char* page : {"Keys 1", "Keys 2"})
        for (const char* id : {"up", "up_also", "down", "down_also", "menu"}) {
            Setting s = make((std::string(page) + id).c_str(), page, id, Kind::Key, 0);
            s.beside = std::string(id).find("_also") != std::string::npos;
            all.push_back(s);
        }
    CHECK(!all[2].takes(0) && all[2].text() == "Change...");
    Menu m;
    m.open(all, {}, {"Test"});
    CHECK(m.pages().size() == 5 && m.page() == 0 && m.parent(0) == -1 && m.parent(1) == -1 && m.parent(2) == 1 && m.parent(3) == 1 && m.parent(4) == 1 && m.parent(9) == -1);
    CHECK(m.settings().size() == all.size() - 1);   // (a row for a page no one has is not there)
    // The pages turned: only those under the same one
    m.key(Key::NextPage);
    CHECK(m.page() == 1);
    m.key(Key::NextPage);
    CHECK(m.page() == 0);
    m.key(Key::PrevPage);
    CHECK(m.page() == 1);
    // A row that opens one, and back to it
    m.key(Key::Down), m.key(Key::Down);
    CHECK(m.settings()[size_t(m.chosen())].opens == "Keys 1");
    m.key(Key::Left), m.key(Key::Right), m.key(Key::Reset);
    CHECK(m.page() == 1 && m.take_changed().empty());
    m.key(Key::Accept);
    CHECK(m.page() == 2 && m.settings()[size_t(m.chosen())].id == "Keys 1up");
    m.key(Key::NextPage);
    CHECK(m.page() == 3);
    m.key(Key::Back);
    CHECK(m.is_open() && m.page() == 1 && m.settings()[size_t(m.chosen())].opens == "Keys 2");
    // The game's own page the same
    m.key(Key::Up), m.key(Key::Up), m.key(Key::Accept);
    CHECK(m.own() == 0);
    m.key(Key::ResetPage);
    CHECK(m.take_asks().empty());
    m.key(Key::Back);
    CHECK(m.page() == 1 && m.settings()[size_t(m.chosen())].opens == "Test");
    m.go_to(2);   // (the pointer)
    CHECK(m.page() == 2);
    // Side by side: along the row and round it; down keeps the column where there is one
    auto at = [&](const char* id) { return m.settings()[size_t(m.chosen())].id == std::string("Keys 1") + id; };
    m.key(Key::Right);
    CHECK(at("up_also"));
    m.key(Key::Down);
    CHECK(at("down_also"));
    m.key(Key::Down);
    CHECK(at("menu"));
    m.key(Key::Right);
    CHECK(at("menu"));
    m.key(Key::Down);
    CHECK(at("up"));
    m.key(Key::Left);
    CHECK(at("up_also"));
    // The whole page as at first, the chosen one still chosen
    m.key(Key::Accept), m.heard('A');
    m.key(Key::Down), m.key(Key::Accept), m.heard('B');
    CHECK(of(m, "Keys 1up_also").value == 'A' && of(m, "Keys 1down_also").value == 'B');
    m.take_changed();
    Pad pad;
    pad.connected = true, pad.pressed[Pad::North] = true;
    m.pad(pad);   // (a pad's: only where whoever shows the menu says so)
    CHECK(m.take_changed().empty());
    m.pad_resets_pages(true);
    m.pad(pad);
    CHECK(m.take_changed().size() == 2 && of(m, "Keys 1up_also").value == 0 && of(m, "Keys 1down_also").value == 0 && at("down_also") && m.note().empty());
    m.key(Key::Back), m.key(Key::Back);
    CHECK(!m.is_open());
    // A line about each choice
    Setting s = make("which", "Picture", "Which", Kind::Choice, 1);
    s.choices = {"One", "Two"}, s.hint = "both";
    CHECK(s.about() == "both");
    s.hints = {"first", "second"};
    CHECK(s.about() == "second");
}

// The list of a setting's values, where whoever shows the menu can show one
void test_lists() {
    using Key = Menu::Key;
    using Kind = Setting::Kind;
    std::vector<Setting> all = some();
    Setting loud = make("loud", "Picture", "Loud", Kind::Level, 40), fine = make("fine", "Picture", "Fine", Kind::Level, 3);
    loud.least = 0, loud.most = 100, loud.step = 10, loud.unit = "%";
    fine.least = 0, fine.most = 1000, fine.step = 1;
    all.push_back(loud), all.push_back(fine);
    Menu m;
    m.open(all);
    CHECK(!m.open_list() && !m.listing());   // (nobody shows them)
    m.lists(true);
    // A choice: on the one it has; nothing changes until one is taken
    m.key(Key::Down);
    const Setting width = of(m, "width");
    const int n = int(width.choices.size());
    m.key(Key::Accept);
    CHECK(m.listing() && int(m.values().size()) == n && m.value_at() == width.value && m.values()[0].text == width.choices[0] && m.take_changed().empty());
    m.key(Key::Down);
    m.key(Key::Left), m.key(Key::Reset);   // (nothing else is done)
    CHECK(m.listing() && m.value_at() == (width.value + 1) % n && of(m, "width").value == width.value);
    m.key(Key::Back);
    CHECK(m.is_open() && !m.listing() && of(m, "width").value == width.value && m.take_changed().empty());
    m.key(Key::Accept), m.key(Key::Up), m.key(Key::Accept);
    CHECK(!m.listing() && of(m, "width").value == (width.value + n - 1) % n && m.take_changed() == std::vector<std::string>({"width"}));
    // Every one of them can be had by a pointer, the first from the last too
    for (int v = n - 1; v >= 0; v--) {
        CHECK(m.open_list());
        m.take_value(v);
        CHECK(!m.listing() && of(m, "width").value == v);
    }
    m.open_list();
    m.take_value(-1);
    CHECK(!m.listing() && of(m, "width").value == 0);
    // A switch, a level by its steps, and one of too many
    m.key(Key::Up), m.key(Key::Accept);
    CHECK(m.values().size() == 2 && m.values()[0].text == "off" && m.values()[1].text == "on");
    m.go_to(0);   // (gone elsewhere: closed)
    CHECK(!m.listing());
    const auto place = [&](const char* id) {
        for (size_t i = 0; i < m.settings().size(); i++)
            if (m.settings()[i].id == id) return int(i);
        return -1;
    };
    m.choose(place("loud"));
    CHECK(m.open_list() && m.values().size() == 11 && m.value_at() == 4 && m.values()[4].text == "40%");
    m.key(Key::NextPage);
    CHECK(m.value_at() == 10);
    m.key(Key::PrevPage), m.key(Key::Accept);
    CHECK(of(m, "loud").value == 20);
    m.choose(place("fine"));
    CHECK(!m.open_list() && !m.listing());
    m.open_list(), m.close();
    CHECK(!m.listing());
}

// A choice whose values are numbers of their own (a size, a rate), not places
void test_numbers() {
    using Key = Menu::Key;
    using Kind = Setting::Kind;
    Setting rate = make("rate", "Picture", "Rate", Kind::Choice, 60);
    rate.choices = {"Monitor", "30", "60", "Unlimited"}, rate.numbers = {0, 30, 60, -1};
    rate.hint = "all", rate.initial = 0;
    CHECK(rate.takes(0) && rate.takes(-1) && rate.takes(60) && !rate.takes(1) && !rate.takes(2) && !rate.takes(61));
    CHECK(rate.text() == "60" && rate.place() == 2 && rate.place(-1) == 3 && rate.place(7) == -1 && rate.number(3) == -1);
    CHECK(rate.about() == "all");
    rate.hints = {"a", "b", "c", "d"};
    CHECK(rate.about() == "c");
    // The menu goes from one to the next, and the file has the number
    Menu m;
    m.lists(true);
    m.open({rate});
    m.key(Key::Right);
    CHECK(of(m, "rate").value == -1 && of(m, "rate").text() == "Unlimited");
    m.key(Key::Right);
    CHECK(of(m, "rate").value == -1);
    m.key(Key::Left), m.key(Key::Left);
    CHECK(of(m, "rate").value == 30 && of(m, "rate").about() == "b");
    m.key(Key::Accept);
    CHECK(m.listing() && m.values().size() == 4 && m.value_at() == 1 && m.values()[3].value == -1 && m.values()[3].text == "Unlimited");
    m.key(Key::Down), m.key(Key::Accept);
    CHECK(of(m, "rate").value == 60);
    m.lists(false);
    m.key(Key::Accept), m.key(Key::Accept);   // (round and round)
    CHECK(of(m, "rate").value == 0);
    m.set(0, 7);
    CHECK(of(m, "rate").value == 0);
    m.set(0, 30), m.key(Key::Reset);
    CHECK(of(m, "rate").value == 0);
    CHECK(m.take_changed() == std::vector<std::string>({"rate"}));
    // Other choices while it is open (another screen): what it is now, its open list gone, not a change of the menu's
    Setting now = rate;
    now.value = 75, now.initial = 75, now.choices = {"60", "75"}, now.numbers = {60, 75}, now.hints.clear(), now.label = "Not this";
    m.lists(true);
    CHECK(m.open_list());
    m.refresh(now);
    CHECK(!m.listing() && of(m, "rate").text() == "75" && of(m, "rate").label == "Rate" && of(m, "rate").about() == "all" && m.take_changed().empty());
    m.key(Key::Left);
    CHECK(of(m, "rate").value == 60);
    const std::string file = nico::write_settings({{"rate", -1}}, {rate});
    CHECK(file.find("rate = -1") != std::string::npos && file.find("Unlimited") != std::string::npos && nico::read_settings(file).at("rate") == -1);
}

int main() {
    test_numbers();
    test_lists();
    test_pages_under();
    test_inputs();
    test_kept();
    test_values();
    test_file();
    test_menu();
    test_pad();
    test_nintendo_pad();
    test_playstation_pad();
    test_own_pages();
    test_pointer();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("settings: their values, their file, the menu by its keys and by a pad and the pages a game keeps by itself and a pointer's clicks all as expected\n");
    return 0;
}
