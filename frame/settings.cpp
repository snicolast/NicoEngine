#include "settings.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace nico {

namespace {

struct Named {
    int code;
    const char* name;
};

// (Windows' virtual-key codes; the marks as a US keyboard has them)
constexpr Named KEYS[] = {
    {0x08, "Backspace"}, {0x09, "Tab"},       {0x0D, "Enter"},     {0x10, "Shift"},      {0x11, "Ctrl"},      {0x12, "Alt"},
    {0x13, "Pause"},     {0x14, "Caps Lock"}, {0x1B, "Esc"},       {0x20, "Space"},      {0x21, "Page Up"},   {0x22, "Page Down"},
    {0x23, "End"},       {0x24, "Home"},      {0x25, "Left"},      {0x26, "Up"},         {0x27, "Right"},     {0x28, "Down"},
    {0x2D, "Insert"},    {0x2E, "Delete"},    {0x6A, "Num *"},     {0x6B, "Num +"},      {0x6D, "Num -"},     {0x6E, "Num ."},
    {0x6F, "Num /"},     {0xA0, "Left Shift"}, {0xA1, "Right Shift"}, {0xA2, "Left Ctrl"}, {0xA3, "Right Ctrl"}, {0xA4, "Left Alt"},
    {0xA5, "Right Alt"}, {0xBA, ";"},         {0xBB, "="},         {0xBC, ","},          {0xBD, "-"},         {0xBE, "."},
    {0xBF, "/"},         {0xC0, "`"},         {0xDB, "["},         {0xDC, "\\"},         {0xDD, "]"},         {0xDE, "'"},
};

constexpr const char* PAD_INPUTS[Pad::INPUTS] = {"A",  "B",  "X",        "Y",          "BACK",       "START",       "LB", "RB",
                                                 "LS", "RS", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "LT", "RT"};
// ... as a PlayStation pad has them marked (its d-pad as any other's)
constexpr const char* PS_INPUTS[Pad::INPUTS] = {"Cross", "Circle", "Square",   "Triangle",   "SHARE",      "OPTIONS",     "L1", "R1",
                                                "L3",    "R3",     "D-pad up", "D-pad down", "D-pad left", "D-pad right", "L2", "R2"};

std::atomic<uint8_t> g_pad_style{uint8_t(PadStyle::Xbox)};

std::string trimmed(const std::string& s) {
    const size_t from = s.find_first_not_of(" \t\r");
    if (from == std::string::npos) return {};
    return s.substr(from, s.find_last_not_of(" \t\r") - from + 1);
}

bool is_id(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

}   // namespace

bool Setting::takes(int v) const {
    switch (kind) {
    case Kind::Switch: return v == 0 || v == 1;
    case Kind::Choice: return v >= 0 && size_t(v) < choices.size();
    case Kind::Level: return v >= least && v <= most && step > 0 && (v - least) % step == 0;
    case Kind::Key: return v >= 0 && v <= 255;
    case Kind::PadInput: return v >= -1 && v < Pad::INPUTS;
    case Kind::Kept: return true;
    }
    return false;
}

std::string Setting::text() const {
    switch (kind) {
    case Kind::Switch: return value ? "on" : "off";
    case Kind::Choice: return value >= 0 && size_t(value) < choices.size() ? choices[size_t(value)] : "?";
    case Kind::Level: return std::to_string(value) + unit;
    case Kind::Key: return value == none() ? "none" : key_name(value);
    case Kind::PadInput: return value == none() ? "none" : pad_input_name(value);
    case Kind::Kept: return std::to_string(value);
    }
    return {};
}

std::string key_name(int vk) {
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return std::string(1, char(vk));
    if (vk >= 0x60 && vk <= 0x69) return "Num " + std::to_string(vk - 0x60);
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x70 + 1);
    for (const Named& k : KEYS)
        if (k.code == vk) return k.name;
    return "key " + std::to_string(vk);
}

PadStyle pad_style_of(int choice, bool playstation_pad) {
    if (choice == 1) return PadStyle::Xbox;
    if (choice == 2) return PadStyle::PlayStation;
    return playstation_pad ? PadStyle::PlayStation : PadStyle::Xbox;
}

void set_pad_style(PadStyle style) { g_pad_style = uint8_t(style); }

PadStyle pad_style() { return PadStyle(g_pad_style.load()); }

std::string pad_input_name(int input, PadStyle style) {
    if (input < 0 || input >= Pad::INPUTS) return "input " + std::to_string(input);
    return style == PadStyle::PlayStation ? PS_INPUTS[input] : PAD_INPUTS[input];
}

std::string pad_input_name(int input) { return pad_input_name(input, pad_style()); }

Pad any_pad(const Devices& all) {
    Pad out;
    // (Nintendo's when the ones that pressed A or B just now are all Nintendo
    // pads; PlayStation's when the ones that did anything are all PlayStation pads)
    int nintendo = 0, others = 0, playstation = 0, not_playstation = 0;
    for (int i = 0; i < Devices::PADS; i++) {
        const Pad& p = all.pad(i);
        if (!p.connected) continue;
        out.connected = true;
        if (p.pressed[Pad::South] || p.pressed[Pad::East]) (p.nintendo ? nintendo : others)++;
        bool did = p.trigger[0] > 0.5f || p.trigger[1] > 0.5f;
        for (int s = 0; s < 2; s++) did |= std::fabs(p.stick[s][0]) > 0.6f || std::fabs(p.stick[s][1]) > 0.6f;
        for (int b = 0; b < Pad::BUTTONS; b++) did |= p.pressed[b];
        if (did) (p.playstation ? playstation : not_playstation)++;
        for (int s = 0; s < 2; s++) {
            for (int a = 0; a < 2; a++)
                if (std::fabs(p.stick[s][a]) > std::fabs(out.stick[s][a])) out.stick[s][a] = p.stick[s][a];
            out.trigger[s] = std::max(out.trigger[s], p.trigger[s]);
        }
        for (int b = 0; b < Pad::BUTTONS; b++) out.down[b] |= p.down[b], out.pressed[b] |= p.pressed[b];
    }
    out.nintendo = nintendo > 0 && others == 0;
    out.playstation = playstation > 0 && not_playstation == 0;
    return out;
}

SettingValues read_settings(const std::string& text) {
    SettingValues values;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        line = line.substr(0, line.find('#'));
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string id = trimmed(line.substr(0, eq)), number = trimmed(line.substr(eq + 1));
        if (!is_id(id) || number.empty()) continue;
        char* rest = nullptr;
        const long v = strtol(number.c_str(), &rest, 10);
        if (*rest || v < -1000000 || v > 1000000) continue;
        values[id] = int(v);
    }
    return values;
}

std::string write_settings(const SettingValues& values, const std::vector<Setting>& known) {
    std::string out = "# Nico Engine: what was set in the menu. A line each: its name = a number\n";
    SettingValues rest = values;
    for (const Setting& s : known) {
        const auto it = rest.find(s.id);
        if (it == rest.end()) continue;
        Setting as = s;
        as.value = it->second;
        std::string line = s.id + " = " + std::to_string(it->second);
        line.resize(std::max(line.size(), size_t(28)), ' ');
        out += line + "# " + s.group + ", " + s.label + (as.takes(as.value) ? ": " + as.text() : "") + "\n";
        rest.erase(it);
    }
    // (of a game that is not the one in hand, or of a version that had more)
    for (const auto& [id, value] : rest) out += id + " = " + std::to_string(value) + "\n";
    return out;
}

bool load_settings(const std::string& path, SettingValues& values) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    fclose(f);
    values = read_settings(text);
    return true;
}

bool save_settings(const std::string& path, const SettingValues& values, const std::vector<Setting>& known) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::string text = write_settings(values, known);
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && ok;
}

void Menu::open(std::vector<Setting> settings, std::vector<std::pair<int, std::string>> taken, std::vector<std::string> own) {
    settings_ = std::move(settings);
    taken_ = std::move(taken);
    pages_.clear();
    for (const Setting& s : settings_)
        if (s.kind != Setting::Kind::Kept && std::find(pages_.begin(), pages_.end(), s.group) == pages_.end()) pages_.push_back(s.group);
    own_ = int(own.size());
    for (std::string& name : own) pages_.push_back(std::move(name));
    rows_.clear();
    prompt_ = Prompt{};
    row_ = -1, choice_ = 0;
    asks_.clear();
    open_ = true;
    listening_ = false;
    changed_.clear();
    note_.clear();
    // (what is held as it opens is not a press)
    for (bool& b : trigger_was_) b = true;
    for (bool& b : stick_was_) b = true;
    page_ = 0;
    chosen_ = -1;
    turn(0);
}

void Menu::close() {
    if (open_ && prompt_.on) asks_.push_back({Ask::What::Stop, own(), 0, 0});   // (the game's window does not outlive the menu)
    open_ = listening_ = false;
    note_.clear();
    rows_.clear();
    prompt_ = Prompt{};
    row_ = -1;
}

int Menu::own() const {
    const int first = int(pages_.size()) - own_;
    return open_ && page_ >= first ? page_ - first : -1;
}

bool Menu::shows(std::vector<Row> rows, Prompt prompt) {
    if (own() < 0) rows.clear(), prompt = Prompt{};
    const bool same = rows == rows_ && prompt == prompt_;
    // (another step of what the game asks, or its window just up: its first choice)
    if (prompt.title != prompt_.title || prompt.action != prompt_.action || prompt.choices != prompt_.choices) choice_ = 0;
    rows_ = std::move(rows);
    prompt_ = std::move(prompt);
    row_ = rows_.empty() ? -1 : std::clamp(row_, 0, int(rows_.size()) - 1);
    return !same;
}

std::vector<Ask> Menu::take_asks() {
    std::vector<Ask> out;
    out.swap(asks_);
    return out;
}

std::vector<int> Menu::listed() const {
    std::vector<int> out;
    if (pages_.empty()) return out;
    for (size_t i = 0; i < settings_.size(); i++)
        if (settings_[i].group == pages_[size_t(page_)] && settings_[i].kind != Setting::Kind::Kept) out.push_back(int(i));
    return out;
}

void Menu::change(int i, int value) {
    Setting& s = settings_[size_t(i)];
    if (s.value == value) return;
    s.value = value;
    if (std::find(changed_.begin(), changed_.end(), s.id) == changed_.end()) changed_.push_back(s.id);
}

// A page further (0: the one in hand again), its first setting that can be changed chosen
void Menu::turn(int dir) {
    listening_ = false;
    chosen_ = -1;
    if (pages_.empty()) return;
    const int n = int(pages_.size());
    page_ = ((page_ + dir) % n + n) % n;
    rows_.clear();   // (the game's own page: its rows come the next time the game is read)
    row_ = -1;
    for (int i : listed())
        if (!settings_[size_t(i)].fixed) {
            chosen_ = i;
            break;
        }
}

// The next of the page's settings that can be changed, round and round
void Menu::move(int dir) {
    std::vector<int> can;
    for (int i : listed())
        if (!settings_[size_t(i)].fixed) can.push_back(i);
    if (can.empty()) return;
    const int n = int(can.size());
    const int at = int(std::find(can.begin(), can.end(), chosen_) - can.begin());
    chosen_ = can[size_t(((at >= n ? 0 : at + dir) % n + n) % n)];
}

void Menu::step(int dir) {
    if (chosen_ < 0) return;
    const Setting& s = settings_[size_t(chosen_)];
    switch (s.kind) {
    case Setting::Kind::Switch: change(chosen_, dir > 0 ? 1 : 0); break;
    case Setting::Kind::Choice: change(chosen_, std::clamp(s.value + dir, 0, std::max(0, int(s.choices.size()) - 1))); break;
    case Setting::Kind::Level: change(chosen_, std::clamp(s.value + dir * s.step, s.least, s.most)); break;
    default: break;
    }
}

void Menu::key(Key k) {
    if (!open_) return;
    if (!from_pad_) by_pad_ = false;
    if (listening_) {   // (only the way out of it)
        if (k == Key::Back) listening_ = false, note_.clear();
        return;
    }
    note_.clear();
    if (prompt_.on) {   // the game's window: its choices, and the way out of it
        const int n = int(prompt_.choices.size());
        if (k == Key::Left && n > 0) choice_ = (choice_ + n - 1) % n;
        if (k == Key::Right && n > 0) choice_ = (choice_ + 1) % n;
        if (k == Key::Accept) asks_.push_back({Ask::What::Choose, own(), 0, n > 0 ? std::clamp(choice_, 0, n - 1) : 0});
        if (k == Key::Back) asks_.push_back({Ask::What::Stop, own(), 0, 0});
        return;
    }
    if (const int page = own(); page >= 0 && k != Key::PrevPage && k != Key::NextPage && k != Key::Back) {
        if (row_ < 0) return;
        const int n = int(rows_.size());
        if (k == Key::Up) row_ = (row_ + n - 1) % n;
        if (k == Key::Down) row_ = (row_ + 1) % n;
        if (k == Key::Left) asks_.push_back({Ask::What::Change, page, row_, -1});
        if (k == Key::Right || k == Key::Accept) asks_.push_back({Ask::What::Change, page, row_, 1});
        if (k == Key::Reset) asks_.push_back({Ask::What::Clear, page, row_, 0});
        return;
    }
    switch (k) {
    case Key::Up: move(-1); break;
    case Key::Down: move(1); break;
    case Key::Left: step(-1); break;
    case Key::Right: step(1); break;
    case Key::PrevPage: turn(-1); break;
    case Key::NextPage: turn(1); break;
    case Key::Back: close(); break;
    case Key::Accept: {
        if (chosen_ < 0) break;
        const Setting& s = settings_[size_t(chosen_)];
        if (s.kind == Setting::Kind::Switch) change(chosen_, s.value ? 0 : 1);
        else if (s.kind == Setting::Kind::Choice && !s.choices.empty()) change(chosen_, (s.value + 1) % int(s.choices.size()));
        else if (s.kind == Setting::Kind::Key || s.kind == Setting::Kind::PadInput) listening_ = true, listened_ = 0;
        break;
    }
    case Key::Reset:
        if (chosen_ < 0) break;
        if (const Setting& s = settings_[size_t(chosen_)]; s.kind == Setting::Kind::Key || s.kind == Setting::Kind::PadInput) {
            listening_ = true;
            heard(s.initial);
            listening_ = false;
        } else {
            change(chosen_, s.initial);
        }
        break;
    }
}

void Menu::go_to(int page) {
    if (!open_ || prompt_.on || page < 0 || page >= int(pages_.size())) return;
    by_pad_ = false;
    note_.clear();
    turn(page - page_);
}

void Menu::choose(int setting) {
    if (!open_ || prompt_.on || setting < 0 || setting >= int(settings_.size()) || settings_[size_t(setting)].fixed) return;
    const std::vector<int> here = listed();
    if (std::find(here.begin(), here.end(), setting) == here.end()) return;
    listening_ = false;
    by_pad_ = false;
    note_.clear();
    chosen_ = setting;
}

void Menu::set(int setting, int value) {
    choose(setting);
    if (chosen_ != setting || listening_) return;
    const Setting& s = settings_[size_t(setting)];
    if ((s.kind == Setting::Kind::Switch || s.kind == Setting::Kind::Choice || s.kind == Setting::Kind::Level) && s.takes(value)) change(setting, value);
}

void Menu::refresh(const std::string& id, int value) {
    for (Setting& s : settings_)
        if (s.id == id && s.takes(value)) s.value = value;
}

void Menu::choose_row(int row) {
    if (!open_ || prompt_.on || own() < 0 || row < 0 || row >= int(rows_.size())) return;
    by_pad_ = false;
    note_.clear();
    row_ = row;
}

void Menu::heard(int code) {
    if (!open_ || !listening_ || chosen_ < 0) return;
    const Setting& s = settings_[size_t(chosen_)];
    const bool key = s.kind == Setting::Kind::Key;
    if (!s.takes(code)) return;   // (not a key or an input at all: it goes on listening)
    listening_ = false;
    note_.clear();
    if (code == s.none()) return change(chosen_, code);
    const std::string name = key ? key_name(code) : pad_input_name(code);
    if (key)
        for (const auto& [taken, whose] : taken_)
            if (taken == code) {
                note_ = name + " " + whose + ": no control can have it";
                return;
            }
    for (size_t j = 0; j < settings_.size(); j++) {
        const Setting& o = settings_[j];
        if (int(j) == chosen_ || o.kind != s.kind || o.value != code) continue;
        if (o.fixed) {
            note_ = name + " is always " + o.label;
            return;
        }
        note_ = o.label + (o.group != s.group ? " (" + o.group + ")" : "") + " had " + name + ": it has none now";
        change(int(j), o.none());
    }
    change(chosen_, code);
}

void Menu::pad(const Pad& p) {
    const bool trigger[2] = {p.trigger[0] > 0.5f, p.trigger[1] > 0.5f};
    // (the left stick as a cross: up, down, left, right)
    const bool stick[4] = {p.stick[0][1] < -0.6f, p.stick[0][1] > 0.6f, p.stick[0][0] < -0.6f, p.stick[0][0] > 0.6f};
    bool went[4];
    for (int i = 0; i < 4; i++) went[i] = stick[i] && !stick_was_[i];
    const bool pulled[2] = {trigger[0] && !trigger_was_[0], trigger[1] && !trigger_was_[1]};
    for (int i = 0; i < 2; i++) trigger_was_[i] = trigger[i];
    for (int i = 0; i < 4; i++) stick_was_[i] = stick[i];
    if (!open_) return;
    // (it did something: the menu is the pad's, in its style)
    bool did = went[0] || went[1] || went[2] || went[3] || pulled[0] || pulled[1];
    for (int b = 0; b < Pad::BUTTONS; b++) did |= p.pressed[b];
    if (did) by_pad_ = true;
    if (listening_) {
        if (chosen_ < 0 || settings_[size_t(chosen_)].kind != Setting::Kind::PadInput) return;
        for (int b = 0; b < Pad::BUTTONS; b++)
            if (p.pressed[b]) return heard(b);
        for (int i = 0; i < 2; i++)
            if (pulled[i]) return heard(Pad::LeftTrigger + i);
        return;
    }
    static constexpr struct {
        int button, stick;
        Key key;
    } KEYS_OF[] = {{Pad::Up, 0, Key::Up},
                   {Pad::Down, 1, Key::Down},
                   {Pad::Left, 2, Key::Left},
                   {Pad::Right, 3, Key::Right},
                   {Pad::LeftShoulder, -1, Key::PrevPage},
                   {Pad::RightShoulder, -1, Key::NextPage},
                   {Pad::West, -1, Key::Reset}};
    from_pad_ = true;
    for (const auto& k : KEYS_OF)
        if (p.pressed[k.button] || (k.stick >= 0 && went[k.stick])) key(k.key);
    // A accepts and B goes back, where the pad prints them: on a Nintendo pad
    // A is on the right. (A last: what it makes listen is heard from the next time on)
    if (p.pressed[p.nintendo ? Pad::South : Pad::East]) key(Key::Back);
    if (p.pressed[p.nintendo ? Pad::East : Pad::South]) key(Key::Accept);
    from_pad_ = false;
}

void Menu::wait(float seconds) {
    if (!open_ || !listening_) return;
    listened_ += seconds;
    if (listened_ < LISTENS) return;
    listening_ = false;
    note_ = "Nothing was pressed: it keeps what it had";
}

std::vector<std::string> Menu::take_changed() {
    std::vector<std::string> out;
    out.swap(changed_);
    return out;
}

}   // namespace nico
