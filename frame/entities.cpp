#include "entities.h"

#include <cctype>
#include <cstdio>

namespace nico {

bool entity_filter(const std::string& filter, std::string& digits) {
    digits.clear();
    bool prefix = false;
    for (size_t i = 0; i < filter.size(); i++) {
        const unsigned char c = static_cast<unsigned char>(filter[i]);
        if (std::isspace(c)) continue;
        // (0x once before the digits, as the ids are written)
        if (c == '0' && i + 1 < filter.size() && (filter[i + 1] == 'x' || filter[i + 1] == 'X') && digits.empty() && !prefix) {
            prefix = true;
            i++;
            continue;
        }
        if (!std::isxdigit(c)) return false;
        digits += char(std::tolower(c));
    }
    return true;
}

std::string entity_name(const Model& model) {
    char text[16];
    snprintf(text, sizeof(text), "0x%06x", model.id);
    std::string s = text;
    for (size_t i = 2; i < s.size(); i++) s[i] = char(std::toupper(static_cast<unsigned char>(s[i])));
    return s;
}

std::vector<EntityGroup> entity_groups(const Frame& frame, const std::string& filter) {
    std::vector<EntityGroup> groups;
    std::string digits;
    if (!entity_filter(filter, digits)) return groups;
    std::vector<int> group_of(frame.views.size(), -1);
    for (size_t i = 0; i < frame.models.size(); i++) {
        const Model& m = frame.models[i];
        if (m.view >= frame.views.size()) continue;
        if (!digits.empty()) {
            char hex[16];
            snprintf(hex, sizeof(hex), "%06x", m.id);
            if (std::string(hex).find(digits) == std::string::npos) continue;
        }
        if (group_of[m.view] < 0) {
            group_of[m.view] = int(groups.size());
            groups.push_back({m.view, {}});
        }
        groups[size_t(group_of[m.view])].models.push_back(uint32_t(i));
    }
    // (the views in the frame's order, whichever model came first)
    std::vector<EntityGroup> ordered;
    for (size_t v = 0; v < frame.views.size(); v++)
        if (group_of[v] >= 0) ordered.push_back(std::move(groups[size_t(group_of[v])]));
    return ordered;
}

}  // namespace nico
