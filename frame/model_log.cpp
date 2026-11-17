#include "model_log.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace nico {

namespace {

const char* role_word(View::Role role) {
    switch (role) {
    case View::Role::World: return "world";
    case View::Role::WithWorld: return "with-world";
    case View::Role::Backdrop: return "backdrop";
    case View::Role::Overlay: break;
    }
    return "overlay";
}

void numbers(std::string& text, const float* values, int count) {
    char word[32];
    for (int i = 0; i < count; i++) {
        snprintf(word, sizeof(word), " %.9g", double(values[i]));
        text += word;
    }
}

}   // namespace

std::string model_log_head() {
    return "# Nico Engine: where a game's models are, frame by frame (frame/model_log.h)\n"
           "# F frame\n"
           "# V view role world_axes(9)\n"
           "# M view id key polygons origin(3) axes(9)\n"
           "# Places and axes are in the space of the game's camera in that frame\n";
}

std::string model_log(const Frame& frame, const std::vector<uint32_t>& ids) {
    char line[96];
    snprintf(line, sizeof(line), "F %llu\n", (unsigned long long)frame.number);
    std::string text = line;
    for (size_t v = 0; v < frame.views.size(); v++) {
        bool told = false;   // (a view is told once, before the first model of it)
        for (const Model& m : frame.models) {
            if (m.view != v || (!ids.empty() && std::find(ids.begin(), ids.end(), m.id) == ids.end())) continue;
            if (!told) {
                snprintf(line, sizeof(line), "V %zu %s", v, role_word(frame.views[v].role));
                text += line;
                numbers(text, frame.views[v].world_axes, 9);
                text += '\n';
                told = true;
            }
            snprintf(line, sizeof(line), "M %zu 0x%06X 0x%08X %u", v, m.id, m.key, m.polygons);
            text += line;
            numbers(text, m.origin, 3);
            numbers(text, m.axes, 9);
            text += '\n';
        }
    }
    return text;
}

bool model_log_ids(const std::string& text, std::vector<uint32_t>& ids) {
    std::vector<uint32_t> read;
    for (size_t at = 0; at <= text.size();) {
        size_t end = text.find(',', at);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        char* rest = nullptr;
        const unsigned long long n = strtoull(word.c_str(), &rest, 0);
        if (word.empty() || word[0] == '-' || word[0] == ' ' || *rest || n > 0xFFFFFFFFull) return false;
        read.push_back(uint32_t(n));
    }
    ids = std::move(read);
    return true;
}

}   // namespace nico
