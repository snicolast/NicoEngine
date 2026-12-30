#include "settings.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>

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
    case Kind::Choice: return place(v) >= 0;
    case Kind::Level: return v >= least && v <= most && step > 0 && (v - least) % step == 0;
    case Kind::Key: return (v >= 0 && v <= 255) || !input_device(v).empty();
    case Kind::PadInput: return v >= -1 && v < Pad::INPUTS;
    case Kind::Kept: return true;
    case Kind::Page: case Kind::Action: return false;
    }
    return false;
}

int Setting::place(int v) const {
    if (numbers.empty()) return v >= 0 && size_t(v) < choices.size() ? v : -1;
    const auto at = std::find(numbers.begin(), numbers.end(), v);
    return at != numbers.end() && size_t(at - numbers.begin()) < choices.size() ? int(at - numbers.begin()) : -1;
}

std::string Setting::text() const {
    if (!idle.empty() && !instead.empty()) return instead;
    switch (kind) {
    case Kind::Switch: return value ? "on" : "off";
    case Kind::Choice: return place() >= 0 ? choices[size_t(place())] : "?";
    case Kind::Level: return std::to_string(value) + unit;
    case Kind::Key: return value == none() ? "none" : input_label(value);
    case Kind::PadInput: return value == none() ? "none" : pad_input_name(value);
    case Kind::Kept: return std::to_string(value);
    case Kind::Page: case Kind::Action: return unit;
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

namespace {

// controls.ini's names of the keys: Sega Rally 2's, which Virtua Cop 2 took
// (Windows' own names for the signs: OEM 1, by their place on the keyboard)
constexpr Named INI_KEYS[] = {
    {0x02, "MOUSE RIGHT"},  {0x04, "MOUSE MIDDLE"}, {0x05, "MOUSE 4"},     {0x06, "MOUSE 5"},      {0x08, "BACKSPACE"},  {0x09, "TAB"},        {0x0D, "ENTER"},
    {0x10, "SHIFT"},        {0x11, "CTRL"},        {0x12, "ALT"},          {0x13, "PAUSE"},      {0x14, "CAPS LOCK"},  {0x1B, "ESC"},
    {0x20, "SPACE"},        {0x21, "PAGE UP"},     {0x22, "PAGE DOWN"},    {0x23, "END"},        {0x24, "HOME"},       {0x25, "LEFT"},
    {0x26, "UP"},           {0x27, "RIGHT"},       {0x28, "DOWN"},         {0x2D, "INSERT"},     {0x2E, "DELETE"},     {0x6A, "NUM *"},
    {0x6B, "NUM +"},        {0x6D, "NUM -"},       {0x6E, "NUM ."},        {0x6F, "NUM /"},      {0xA0, "LEFT SHIFT"}, {0xA1, "RIGHT SHIFT"},
    {0xA2, "LEFT CTRL"},    {0xA3, "RIGHT CTRL"},  {0xA4, "LEFT ALT"},     {0xA5, "RIGHT ALT"},  {0xBA, "OEM 1"},      {0xBB, "OEM PLUS"},
    {0xBC, "OEM COMMA"},    {0xBD, "OEM MINUS"},   {0xBE, "OEM PERIOD"},   {0xBF, "OEM 2"},      {0xC0, "OEM 3"},      {0xDB, "OEM 4"},
    {0xDC, "OEM 5"},        {0xDD, "OEM 6"},       {0xDE, "OEM 7"},        {0xE2, "OEM 102"},
};

constexpr int MOUSE_SLOTS = 8, JOY_BUTTONS = 256;

// The devices named so far: a name is a number for the rest of the run
struct Named_devices {
    std::mutex lock;
    std::vector<std::string> mice, joysticks;
} g_devices;

int device_number(std::vector<std::string>& all, const std::string& name) {
    for (size_t i = 0; i < all.size(); i++)
        if (all[i] == name) return int(i);
    all.push_back(name);
    return int(all.size()) - 1;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(tolower((unsigned char)c));
    return s;
}

bool same_text(const std::string& a, const std::string& b) { return lower(a) == lower(b); }

std::string mouse_button_name(int key) {
    return key == KEY_MOUSE_RIGHT ? "RIGHT" : key == KEY_MOUSE_MIDDLE ? "MIDDLE" : key == KEY_MOUSE_4 ? "4" : key == KEY_MOUSE_5 ? "5" : "?";
}

// A device's name as controls.ini can hold it: none of its separators, nothing that is not plain
std::string plain_name(const std::string& name) {
    std::string out;
    for (unsigned char c : name) out += c >= 32 && c < 127 && c != ',' && c != ';' && c != '@' && c != '#' ? char(c) : ' ';
    return trimmed(out);
}

}   // namespace

int mouse_input(const std::string& device, int key) {
    if (!is_mouse_button_key(key)) return -1;
    const std::string name = trimmed(device);
    if (name.empty()) return key;
    std::lock_guard<std::mutex> hold(g_devices.lock);
    const int d = device_number(g_devices.mice, name);
    if (MOUSE_INPUT + (d + 1) * MOUSE_SLOTS > JOY_INPUT) return -1;
    return MOUSE_INPUT + d * MOUSE_SLOTS + key;
}

int joy_input(const std::string& device, int button) {
    const std::string name = trimmed(device);
    if (name.empty() || button < 0 || button >= JOY_BUTTONS) return -1;
    std::lock_guard<std::mutex> hold(g_devices.lock);
    const int d = device_number(g_devices.joysticks, name);
    if (d >= (0x7fffffff - JOY_INPUT) / JOY_BUTTONS) return -1;
    return JOY_INPUT + d * JOY_BUTTONS + button;
}

std::string input_device(int code) {
    std::lock_guard<std::mutex> hold(g_devices.lock);
    if (is_mouse_input(code)) {
        const size_t d = size_t((code - MOUSE_INPUT) / MOUSE_SLOTS);
        const int key = (code - MOUSE_INPUT) % MOUSE_SLOTS;
        return d < g_devices.mice.size() && is_mouse_button_key(key) ? g_devices.mice[d] : "";
    }
    if (is_joy_input(code)) {
        const size_t d = size_t((code - JOY_INPUT) / JOY_BUTTONS);
        return d < g_devices.joysticks.size() ? g_devices.joysticks[d] : "";
    }
    return "";
}

int input_button(int code) {
    if (input_device(code).empty()) return -1;
    return is_mouse_input(code) ? (code - MOUSE_INPUT) % MOUSE_SLOTS : (code - JOY_INPUT) % JOY_BUTTONS;
}

std::string input_name(int code) {
    if (code <= 0) return "";
    if (code >= MOUSE_INPUT) {
        const std::string device = input_device(code);
        if (device.empty()) return "";
        return is_mouse_input(code) ? "MOUSE " + mouse_button_name(input_button(code)) + " @ " + device
                                    : "BUTTON " + std::to_string(input_button(code)) + " @ " + device;
    }
    if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z')) return std::string(1, char(code));
    if (code >= 0x60 && code <= 0x69) return "NUM " + std::to_string(code - 0x60);
    if (code >= 0x70 && code <= 0x87) return "F" + std::to_string(code - 0x70 + 1);
    for (const Named& k : INI_KEYS)
        if (k.code == code) return k.name;
    return code <= 255 ? "KEY " + std::to_string(code) : "";
}

int input_from_name(const std::string& text) {
    const std::string s = trimmed(text);
    if (s.empty()) return -1;
    if (const size_t at = s.find('@'); at != std::string::npos) {   // one device's button
        const std::string what = lower(trimmed(s.substr(0, at))), device = trimmed(s.substr(at + 1));
        if (device.empty()) return -1;
        if (what.rfind("mouse ", 0) == 0) {
            const std::string b = trimmed(what.substr(6));
            return mouse_input(device, b == "right" ? KEY_MOUSE_RIGHT : b == "middle" ? KEY_MOUSE_MIDDLE : b == "4" ? KEY_MOUSE_4 : b == "5" ? KEY_MOUSE_5 : -1);
        }
        if (what.rfind("button ", 0) == 0) {
            const std::string n = trimmed(what.substr(7));
            char* end = nullptr;
            const long b = strtol(n.c_str(), &end, 10);
            return !n.empty() && end && *end == 0 ? joy_input(device, int(b)) : -1;
        }
        return -1;
    }
    if (same_text(s, "NUM ENTER")) return 0x0D;   // (Sega Rally 2's own: Windows gives both Enters one code)
    if (lower(s).rfind("key ", 0) == 0) {
        char* end = nullptr;
        const long k = strtol(s.c_str() + 4, &end, 10);
        return end && *end == 0 && k > 0 && k <= 255 ? int(k) : -1;
    }
    for (int k = 1; k <= 255; k++)
        if (same_text(input_name(k), s) || same_text(key_name(k), s)) return k;
    return -1;
}

std::string input_label(int code) {
    if (code > 0 && code <= 255) {
        if (code == KEY_MOUSE_RIGHT) return "Mouse right";
        if (code == KEY_MOUSE_MIDDLE) return "Mouse middle";
        if (code == KEY_MOUSE_4 || code == KEY_MOUSE_5) return code == KEY_MOUSE_4 ? "Mouse 4" : "Mouse 5";
        return key_name(code);
    }
    const std::string device = input_device(code);
    if (device.empty()) return "?";
    if (is_mouse_input(code)) {
        const int b = input_button(code);
        return device + ": mouse " + (b == KEY_MOUSE_RIGHT ? std::string("right") : b == KEY_MOUSE_MIDDLE ? std::string("middle") : mouse_button_name(b));
    }
    return device + ": button " + std::to_string(input_button(code));
}

std::vector<std::string> device_labels(const std::vector<DeviceName>& all) {
    std::vector<std::string> plain;
    for (const DeviceName& d : all) {
        std::string name = plain_name(d.name);
        if (name.empty()) {
            char vp[16];
            snprintf(vp, sizeof vp, "%04X:%04X", d.vendor, d.product);
            name = vp;
        }
        plain.push_back(name);
    }
    std::vector<std::string> out;
    for (size_t i = 0; i < plain.size(); i++) {
        int alike = 0, nth = 0;
        for (size_t j = 0; j < plain.size(); j++)
            if (plain[j] == plain[i]) alike++, nth += j <= i ? 1 : 0;
        out.push_back(alike > 1 ? plain[i] + " #" + std::to_string(nth) : plain[i]);
    }
    return out;
}

std::vector<bool> devices_named(const std::string& want, const std::vector<DeviceName>& all) {
    std::vector<bool> out(all.size(), false);
    std::string base = trimmed(want);
    int nth = 0;
    if (const size_t hash = base.rfind('#'); hash != std::string::npos && hash + 1 < base.size()) {
        char* end = nullptr;
        const long n = strtol(base.c_str() + hash + 1, &end, 10);
        if (end && *end == 0 && n > 0) nth = int(n), base = trimmed(base.substr(0, hash));
    }
    if (base.empty()) return out;
    unsigned vendor = 0, product = 0;
    char extra = 0;
    const bool by_numbers = sscanf(base.c_str(), "%4x:%4x%c", &vendor, &product, &extra) == 2 && base.size() == 9;
    const std::string part = lower(plain_name(base));
    int seen = 0;
    for (size_t i = 0; i < all.size(); i++) {
        const bool match = by_numbers ? all[i].vendor == vendor && all[i].product == product : lower(plain_name(all[i].name)).find(part) != std::string::npos;
        if (!match) continue;
        seen++;
        out[i] = nth == 0 || seen == nth;
    }
    return out;
}

bool input_held(int code, const std::function<bool(int)>& keys, const Devices* devices, const std::vector<Mouse>* mice) {
    if (code <= 0) return false;
    if (code <= 255) return keys && keys(code);
    const std::string device = input_device(code);
    if (device.empty()) return false;
    const int b = input_button(code);
    if (is_mouse_input(code)) {
        if (!mice) return false;
        std::vector<DeviceName> names;
        for (const Mouse& m : *mice) names.push_back({m.name, 0, 0});
        const std::vector<bool> named = devices_named(device, names);
        for (size_t i = 0; i < mice->size(); i++) {
            const Mouse& m = (*mice)[i];
            if (named[i] && (b == KEY_MOUSE_RIGHT ? m.right : b == KEY_MOUSE_MIDDLE ? m.middle : b == KEY_MOUSE_4 ? m.x1 : m.x2)) return true;
        }
        return false;
    }
    if (!devices) return false;
    const std::vector<Joystick>& all = devices->joystick_buttons();
    std::vector<DeviceName> names;
    for (const Joystick& j : all) names.push_back({j.name, j.vendor, j.product});
    const std::vector<bool> named = devices_named(device, names);
    for (size_t i = 0; i < all.size(); i++)
        if (named[i] && b >= 0 && size_t(b) < all[i].down.size() && all[i].down[size_t(b)]) return true;
    return false;
}

PadStyle pad_style_of(int choice, bool playstation_pad) {
    if (choice == 1) return PadStyle::Xbox;
    if (choice == 2) return PadStyle::PlayStation;
    return playstation_pad ? PadStyle::PlayStation : PadStyle::Xbox;
}

void set_pad_style(PadStyle style) { g_pad_style = uint8_t(style); }

PadStyle pad_style() { return PadStyle(g_pad_style.load()); }

namespace {
std::atomic<uint32_t> g_touches_on{0};
}
void set_touches_on(uint32_t touches) { g_touches_on = touches; }
uint32_t touches_on() { return g_touches_on.load(); }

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

bool in_controls(const Setting& s) { return s.kind == Setting::Kind::Key && !s.fixed; }

SettingValues read_controls(const std::string& text) {
    SettingValues values;
    bool keyboard = false;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = trimmed(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            keyboard = same_text(line, "[keyboard]");
            continue;
        }
        const size_t eq = line.find('=');
        if (!keyboard || eq == std::string::npos) continue;
        const std::string id = lower(trimmed(line.substr(0, eq))), names = line.substr(eq + 1);
        if (!is_id(id)) continue;
        int got[2] = {0, 0}, n = 0;
        bool unreadable = false;
        for (size_t from = 0; from <= names.size() && n < 2;) {
            const size_t comma = names.find(',', from);
            const std::string name = trimmed(names.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
            if (!name.empty()) {
                const int code = input_from_name(name);
                if (code > 0 && (n == 0 || got[0] != code)) got[n++] = code;
                else if (code <= 0) unreadable = true;
            }
            if (comma == std::string::npos) break;
            from = comma + 1;
        }
        if (n == 0 && unreadable) continue;   // (nothing read: as if the line were not there)
        values[id] = got[0];
        values[id + "_also"] = got[1];
    }
    return values;
}

std::string write_controls(const SettingValues& values, const std::vector<Setting>& known) {
    std::string out =
        "; The players' keys, set in the options (Nico Engine's F1, or the game's own).\n"
        "; They can be edited here too: up to two for a control, with a comma between\n"
        "; them; empty for none; a line taken out goes back to its first value.\n"
        "; Names: A..Z, 0..9, NUM 0..NUM 9, F1..F24, LEFT, RIGHT, UP, DOWN, SPACE,\n"
        "; ENTER, BACKSPACE, TAB, ESC, LEFT / RIGHT SHIFT, CTRL and ALT, INSERT, DELETE,\n"
        "; HOME, END, PAGE UP, PAGE DOWN, NUM * + - . /, OEM 1..OEM 7 (the signs).\n"
        "; A mouse's MOUSE RIGHT, MOUSE MIDDLE, MOUSE 4, MOUSE 5; with @ name, of that\n"
        "; mouse or light gun alone: p2_start = MOUSE 4 @ GUN4IR Pro Micro P2. A right\n"
        "; or middle button a control has no longer reloads (that gun's alone): a shot\n"
        "; off the picture still does\n"
        "; A joystick's button (a light gun's in gamepad mode, a GUN4IR's START):\n"
        "; BUTTON 9 @ name, the name being part of the device's, or its VID:PID, with\n"
        "; #2 after it for the second of two alike: p1_start = BUTTON 9 @ GUN4IR\n"
        "; As Virtua Cop 2's controls.ini: the same names, the same lines.\n"
        "\n[keyboard]\n";
    auto value = [&](const Setting& s) {
        const auto it = values.find(s.id);
        return it != values.end() && s.takes(it->second) ? it->second : s.initial;
    };
    std::string group;
    for (const Setting& s : known) {
        if (!in_controls(s)) continue;
        const std::string base = s.id.size() > 5 && s.id.compare(s.id.size() - 5, 5, "_also") == 0 ? s.id.substr(0, s.id.size() - 5) : "";
        if (!base.empty() && std::any_of(known.begin(), known.end(), [&](const Setting& o) { return o.id == base && in_controls(o); })) continue;
        if (!group.empty() && s.group != group) out += "\n";
        group = s.group;
        std::string line = s.id + " = ";
        const int first = value(s);
        int second = 0;
        for (const Setting& o : known)
            if (o.id == s.id + "_also" && in_controls(o)) second = value(o);
        if (first > 0) line += input_name(first);
        if (second > 0 && second != first) line += (first > 0 ? ", " : "") + input_name(second);
        out += line + "\n";
    }
    return out;
}

bool load_controls(const std::string& path, SettingValues& values) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    fclose(f);
    values = read_controls(text);
    return true;
}

bool save_controls(const std::string& path, const SettingValues& values, const std::vector<Setting>& known) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::string text = write_controls(values, known);
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && ok;
}

void Menu::open(std::vector<Setting> settings, std::vector<std::pair<int, std::string>> taken, std::vector<std::string> own) {
    settings_ = std::move(settings);
    if (rule_) rule_(settings_);
    taken_ = std::move(taken);
    pages_.clear();
    std::erase_if(settings_, [&](const Setting& s) {
        return s.kind == Setting::Kind::Page && std::find(own.begin(), own.end(), s.opens) == own.end() &&
               std::none_of(settings_.begin(), settings_.end(), [&](const Setting& o) { return o.group == s.opens && !o.unlisted && o.kind != Setting::Kind::Kept && o.kind != Setting::Kind::Page; });
    });
    for (const Setting& s : settings_)
        if (s.kind != Setting::Kind::Kept && !s.unlisted && std::find(pages_.begin(), pages_.end(), s.group) == pages_.end()) pages_.push_back(s.group);
    own_ = int(own.size());
    for (std::string& name : own) pages_.push_back(std::move(name));
    // Which page each is under: the one with the row that opens it
    parents_.assign(pages_.size(), -1);
    for (const Setting& s : settings_)
        if (s.kind == Setting::Kind::Page)
            parents_[size_t(std::find(pages_.begin(), pages_.end(), s.opens) - pages_.begin())] = int(std::find(pages_.begin(), pages_.end(), s.group) - pages_.begin());
    rows_.clear();
    prompt_ = Prompt{};
    row_ = -1, choice_ = 0;
    values_.clear();
    asks_.clear();
    open_ = true;
    listening_ = false;
    changed_.clear();
    note_.clear();
    // (what is held as it opens is not a press)
    for (bool& b : trigger_was_) b = true;
    for (bool& b : stick_was_) b = true;
    show(int(std::find(parents_.begin(), parents_.end(), -1) - parents_.begin()));
}

void Menu::close() {
    if (open_ && prompt_.on) asks_.push_back({Ask::What::Stop, own(), 0, 0});   // (the game's window does not outlive the menu)
    open_ = listening_ = false;
    values_.clear();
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
        if (settings_[i].group == pages_[size_t(page_)] && !settings_[i].unlisted && settings_[i].kind != Setting::Kind::Kept) out.push_back(int(i));
    return out;
}

void Menu::change(int i, int value) {
    Setting& s = settings_[size_t(i)];
    if (s.value == value) return;
    s.value = value;
    if (rule_) rule_(settings_);
    if (std::find(changed_.begin(), changed_.end(), s.id) == changed_.end()) changed_.push_back(s.id);
}

// The page further that way among those under the same one
void Menu::turn(int dir) {
    const int n = int(pages_.size());
    for (int i = 1, to = page_; i <= n; i++) {
        to = ((to + dir) % n + n) % n;
        if (parents_[size_t(to)] == parents_[size_t(page_)]) return show(to);
    }
}

// A page, its first setting that can be changed chosen
void Menu::show(int page) {
    listening_ = false;
    values_.clear();
    chosen_ = -1;
    page_ = 0;
    if (page < 0 || page >= int(pages_.size())) return;
    page_ = page;
    rows_.clear();   // (the game's own page: its rows come the next time the game is read)
    row_ = -1;
    for (int i : listed())
        if (!settings_[size_t(i)].fixed) {
            chosen_ = i;
            break;
        }
}

// The page's settings that can be changed, a row at a time
std::vector<std::vector<int>> Menu::grid() const {
    std::vector<std::vector<int>> rows;
    for (int i : listed()) {
        const Setting& s = settings_[size_t(i)];
        if (s.fixed && s.idle.empty()) continue;   // (one that says why may be chosen, to read it)
        if (rows.empty() || !s.beside) rows.emplace_back();
        rows.back().push_back(i);
    }
    return rows;
}

// The next row of them, round and round, as far along it as this one is along its own
void Menu::move(int dir) {
    const std::vector<std::vector<int>> rows = grid();
    if (rows.empty()) return;
    const int n = int(rows.size());
    for (int r = 0; r < n; r++)
        for (size_t c = 0; c < rows[size_t(r)].size(); c++)
            if (rows[size_t(r)][c] == chosen_) {
                const std::vector<int>& to = rows[size_t((r + dir + n) % n)];
                chosen_ = to[std::min(c, to.size() - 1)];
                return;
            }
    chosen_ = rows[0][0];
}

void Menu::step(int dir) {
    if (chosen_ < 0 || idle()) return;
    const Setting& s = settings_[size_t(chosen_)];
    switch (s.kind) {
    case Setting::Kind::Switch: change(chosen_, dir > 0 ? 1 : 0); break;
    case Setting::Kind::Choice:
        if (!s.choices.empty()) change(chosen_, s.number(std::clamp(s.place() + dir, 0, int(s.choices.size()) - 1)));
        break;
    case Setting::Kind::Level: change(chosen_, std::clamp(s.value + dir * s.step, s.least, s.most)); break;
    case Setting::Kind::Key: case Setting::Kind::PadInput:   // (the row's other one)
        for (const std::vector<int>& row : grid())
            if (const auto at = std::find(row.begin(), row.end(), chosen_); at != row.end()) {
                const int n = int(row.size());
                chosen_ = row[size_t((int(at - row.begin()) + dir + n) % n)];
                break;
            }
        break;
    default: break;
    }
}

bool Menu::open_list() {
    values_.clear();
    if (!open_ || !lists_ || prompt_.on || listening_ || own() >= 0 || chosen_ < 0 || idle()) return false;
    Setting s = settings_[size_t(chosen_)];   // (a copy: it says each value's name)
    int first = 0, count = 0, step = 1;
    if (s.kind == Setting::Kind::Switch) count = 2;
    else if (s.kind == Setting::Kind::Choice) count = int(s.choices.size());
    else if (s.kind == Setting::Kind::Level && s.step > 0) first = s.least, step = s.step, count = (s.most - s.least) / s.step + 1;
    if (count < 2 || count > LIST_MOST) return false;
    const int now = s.value;
    value_at_ = 0;
    for (int i = 0; i < count; i++) {
        s.value = s.kind == Setting::Kind::Choice ? s.number(i) : first + i * step;
        if (s.value == now) value_at_ = i;
        values_.push_back({s.value, s.text()});
    }
    return true;
}

void Menu::take_value(int at) {
    if (at >= 0 && at < int(values_.size()) && chosen_ >= 0) change(chosen_, values_[size_t(at)].value);
    values_.clear();
}

// The chosen one as it first is
void Menu::reset() {
    if (chosen_ < 0) return;
    const Setting& s = settings_[size_t(chosen_)];
    if (s.kind == Setting::Kind::Page || s.kind == Setting::Kind::Action) return;
    if (s.kind == Setting::Kind::Key || s.kind == Setting::Kind::PadInput) {
        listening_ = true;
        heard(s.initial);
        listening_ = false;
    } else {
        change(chosen_, s.initial);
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
    if (listing()) {   // the list of the chosen one's values
        const int n = int(values_.size());
        switch (k) {
        case Key::Up: value_at_ = (value_at_ + n - 1) % n; break;
        case Key::Down: value_at_ = (value_at_ + 1) % n; break;
        case Key::PrevPage: value_at_ = std::max(0, value_at_ - 8); break;
        case Key::NextPage: value_at_ = std::min(n - 1, value_at_ + 8); break;
        case Key::Accept: take_value(value_at_); break;
        case Key::Back: take_value(-1); break;
        default: break;
        }
        return;
    }
    if (prompt_.on) {   // the game's window: its choices, and the way out of it
        const int n = int(prompt_.choices.size());
        if (k == Key::Left && n > 0) choice_ = (choice_ + n - 1) % n;
        if (k == Key::Right && n > 0) choice_ = (choice_ + 1) % n;
        if (k == Key::Accept) asks_.push_back({Ask::What::Choose, own(), 0, n > 0 ? std::clamp(choice_, 0, n - 1) : 0});
        if (k == Key::Back) asks_.push_back({Ask::What::Stop, own(), 0, 0});
        return;
    }
    if (const int page = own(); page >= 0 && k != Key::PrevPage && k != Key::NextPage && k != Key::Back) {
        if (row_ < 0 || k == Key::ResetPage) return;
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
    case Key::Back: {
        const int up = parent(page_);
        if (up < 0) {
            close();
            break;
        }
        const std::string from = pages_[size_t(page_)];
        show(up);
        for (int i : listed())
            if (settings_[size_t(i)].kind == Setting::Kind::Page && settings_[size_t(i)].opens == from) chosen_ = i;
        break;
    }
    case Key::Accept: {
        if (chosen_ < 0 || idle() || open_list()) break;
        const Setting& s = settings_[size_t(chosen_)];
        if (s.kind == Setting::Kind::Switch) change(chosen_, s.value ? 0 : 1);
        else if (s.kind == Setting::Kind::Choice && !s.choices.empty()) change(chosen_, s.number((s.place() + 1) % int(s.choices.size())));
        else if (s.kind == Setting::Kind::Key || s.kind == Setting::Kind::PadInput) listening_ = true, listened_ = 0;
        else if (s.kind == Setting::Kind::Page) show(int(std::find(pages_.begin(), pages_.end(), s.opens) - pages_.begin()));
        else if (s.kind == Setting::Kind::Action) changed_.push_back(s.id);
        break;
    }
    case Key::Reset:
        if (!idle()) reset();
        break;
    case Key::ResetPage: {
        const int was = chosen_;
        for (int i : listed())
            if (!settings_[size_t(i)].fixed) chosen_ = i, reset();
        chosen_ = was;
        note_.clear();
        break;
    }
    }
}

void Menu::go_to(int page) {
    if (!open_ || prompt_.on || page < 0 || page >= int(pages_.size())) return;
    by_pad_ = false;
    note_.clear();
    show(page);
}

void Menu::choose(int setting) {
    if (!open_ || prompt_.on || setting < 0 || setting >= int(settings_.size())) return;
    if (settings_[size_t(setting)].fixed && settings_[size_t(setting)].idle.empty()) return;
    const std::vector<int> here = listed();
    if (std::find(here.begin(), here.end(), setting) == here.end()) return;
    listening_ = false;
    values_.clear();
    by_pad_ = false;
    note_.clear();
    chosen_ = setting;
}

void Menu::set(int setting, int value) {
    choose(setting);
    if (chosen_ != setting || listening_ || idle()) return;
    const Setting& s = settings_[size_t(setting)];
    if ((s.kind == Setting::Kind::Switch || s.kind == Setting::Kind::Choice || s.kind == Setting::Kind::Level) && s.takes(value)) change(setting, value);
}

void Menu::refresh(const std::string& id, int value) {
    for (Setting& s : settings_)
        if (s.id == id && s.takes(value)) s.value = value;
    if (rule_) rule_(settings_);
}

void Menu::refresh(const Setting& now) {
    for (Setting& s : settings_) {
        if (s.id != now.id) continue;
        s.value = now.value, s.initial = now.initial, s.unit = now.unit;
        s.choices = now.choices, s.numbers = now.numbers, s.hint = now.hint, s.hints = now.hints;
        if (chosen_ >= 0 && &s == &settings_[size_t(chosen_)]) values_.clear();   // (its open list was of the ones before)
    }
    if (rule_) rule_(settings_);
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
    const std::string name = key ? input_label(code) : pad_input_name(code);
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
        note_ = o.label + (o.group != s.group && !o.unlisted ? " (" + o.group + ")" : "") + " had " + name + ": it has none now";
        change(int(j), o.none());
    }
    change(chosen_, code);
}

void Menu::refuse(const std::string& why) {
    if (!open_ || !listening_) return;
    note_ = why;
}

bool Menu::listens_for_key() const {
    return open_ && listening_ && chosen_ >= 0 && settings_[size_t(chosen_)].kind == Setting::Kind::Key;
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
    if (pad_resets_pages_ && p.pressed[Pad::North]) key(Key::ResetPage);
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
