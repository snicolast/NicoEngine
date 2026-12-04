// The engine's projects (projects.h)
#include "projects.h"

#include <algorithm>
#include <cctype>

namespace viewer {

namespace {

std::string trimmed(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

// A TOML string at the start of `s`: "basic" (with \\ and \" read) or
// 'literal'. false: none
bool toml_string(const std::string& s, std::string& out) {
    if (s.empty() || (s[0] != '"' && s[0] != '\'')) return false;
    const char quote = s[0];
    out.clear();
    for (size_t i = 1; i < s.size(); i++) {
        const char c = s[i];
        if (c == quote) return true;
        if (quote == '"' && c == '\\' && i + 1 < s.size()) {
            const char next = s[++i];
            out += next == 't' ? '\t' : next;   // (a path's \\ and \", what a manifest writes)
            continue;
        }
        out += c;
    }
    return false;   // (never closed)
}

std::string folder_key(const std::string& path) {
    std::string key;
    for (const char c : path) key += c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    while (key.size() > 1 && key.back() == '\\') key.pop_back();
    return key;
}

}   // namespace

std::string module_named(const std::string& text) {
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = trimmed(text.substr(at, end - at));
        at = end + 1;
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') break;   // (a table: its keys are its own)
        const size_t eq = line.find('=');
        if (eq == std::string::npos || trimmed(line.substr(0, eq)) != "module") continue;
        std::string value;
        return toml_string(trimmed(line.substr(eq + 1)), value) ? value : "";
    }
    return "";
}

std::vector<Recent> read_recent(const std::string& text) {
    std::vector<Recent> list;
    size_t at = 0;
    while (at < text.size() && list.size() < RECENT_MOST) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t tab = line.find('\t');
        Recent r{trimmed(line.substr(0, tab)), tab == std::string::npos ? "" : trimmed(line.substr(tab + 1))};
        if (r.dir.empty()) continue;
        if (std::none_of(list.begin(), list.end(), [&](const Recent& had) { return same_folder(had.dir, r.dir); })) list.push_back(r);
    }
    return list;
}

std::string write_recent(const std::vector<Recent>& list) {
    std::string text;
    for (const Recent& r : list) {
        if (r.dir.empty()) continue;
        text += r.dir;
        if (!r.name.empty()) text += "\t" + r.name;
        text += "\n";
    }
    return text;
}

std::vector<Recent> recent_after(std::vector<Recent> list, const Recent& opened) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Recent& r) { return r.dir.empty() || same_folder(r.dir, opened.dir); }),
               list.end());
    list.insert(list.begin(), opened);
    if (list.size() > RECENT_MOST) list.resize(RECENT_MOST);
    return list;
}

bool same_folder(const std::string& a, const std::string& b) { return folder_key(a) == folder_key(b); }

}   // namespace viewer
