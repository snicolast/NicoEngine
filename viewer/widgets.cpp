#include "widgets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "editor.h"
#include "imgui_internal.h"

namespace ui {

namespace {

const Editor::Colors& C() { return Editor::colors(); }

// Points of an icon drawn on a 24 by 24 grid (as the mock-up's), placed and scaled
struct Pen {
    ImDrawList* draw;
    ImVec2 origin;
    float k;
    ImU32 color;
    float thick;
    ImVec2 at(float x, float y) const { return {origin.x + x * k, origin.y + y * k}; }
    void line(float x0, float y0, float x1, float y1) const { draw->AddLine(at(x0, y0), at(x1, y1), color, thick); }
    void lines(std::initializer_list<float> xy, bool closed = false) const {
        for (auto p = xy.begin(); p != xy.end(); p += 2) draw->PathLineTo(at(p[0], p[1]));
        draw->PathStroke(color, closed ? ImDrawFlags_Closed : 0, thick);
    }
    void arc(float x, float y, float r, float a0, float a1) const {
        draw->PathArcTo(at(x, y), r * k, a0, a1, 16);
        draw->PathStroke(color, 0, thick);
    }
    void circle(float x, float y, float r) const { draw->AddCircle(at(x, y), r * k, color, 24, thick); }
};

constexpr float PI = 3.14159265f;

ImU32 with_alpha(ImU32 c, float a) {
    return (c & ~IM_COL32_A_MASK) | (ImU32(float((c >> IM_COL32_A_SHIFT) & 0xFF) * a) << IM_COL32_A_SHIFT);
}

}  // namespace

float em(float k) { return GImGui->FontSizeBase * k; }

void icon(ImDrawList* draw, Icon which, ImVec2 centre, float size, ImU32 color) {
    const Pen p{draw, {centre.x - size / 2, centre.y - size / 2}, size / 24.0f, color, std::max(1.0f, size / 12.0f)};
    switch (which) {
    case Icon::Play: draw->AddTriangleFilled(p.at(7, 4), p.at(20, 12), p.at(7, 20), color); break;
    case Icon::Pause:
        draw->AddRectFilled(p.at(6, 5), p.at(10, 19), color, 1);
        draw->AddRectFilled(p.at(14, 5), p.at(18, 19), color, 1);
        break;
    case Icon::Undo:
        p.lines({9, 14, 4, 9, 9, 4});
        p.line(4, 9, 15, 9);
        p.arc(15, 14, 5, -PI / 2, PI / 2);
        p.line(15, 19, 12, 19);
        break;
    case Icon::Redo:
        p.lines({15, 14, 20, 9, 15, 4});
        p.line(20, 9, 9, 9);
        p.arc(9, 14, 5, -PI / 2, -PI * 1.5f);
        p.line(9, 19, 12, 19);
        break;
    case Icon::Gear:
        p.circle(12, 12, 3);
        p.circle(12, 12, 7);
        for (int i = 0; i < 8; i++) {
            const float a = float(i) * PI / 4, c = std::cos(a), s = std::sin(a);
            draw->AddLine(p.at(12 + c * 7, 12 + s * 7), p.at(12 + c * 10, 12 + s * 10), color, p.thick * 1.8f);
        }
        break;
    case Icon::Search:
        p.circle(11, 11, 7);
        p.line(16, 16, 20, 20);
        break;
    case Icon::Cube:
        p.lines({12, 2, 21, 7, 21, 17, 12, 22, 3, 17, 3, 7}, true);
        p.lines({3, 7, 12, 12, 21, 7});
        p.line(12, 12, 12, 22);
        break;
    case Icon::Eye:   // (two arcs that meet at the corners of the eye, and its pupil)
        draw->PathArcTo(p.at(12, 20), 12.8f * p.k, -2.466f, -0.675f, 16);
        draw->PathArcTo(p.at(12, 4), 12.8f * p.k, 0.675f, 2.466f, 16);
        draw->PathStroke(color, ImDrawFlags_Closed, p.thick);
        p.circle(12, 12, 3);
        break;
    case Icon::Folder: p.lines({3, 6, 9, 6, 11, 8, 21, 8, 21, 19, 3, 19}, true); break;
    case Icon::Camera:
        p.lines({3, 8, 7, 8, 9, 5, 15, 5, 17, 8, 21, 8, 21, 19, 3, 19}, true);
        p.circle(12, 13, 4);
        break;
    }
}

bool segmented(const char* id, const char* const* labels, int count, int* chosen, float width, ImU32 on, ImU32 on_ink) {
    if (count <= 0) return false;
    if (!on) on = ImGui::GetColorU32(ImVec4(0.204f, 0.220f, 0.247f, 1.0f));   // #34383F
    if (!on_ink) on_ink = IM_COL32_WHITE;
    ImGui::PushID(id);
    const ImGuiStyle& style = ImGui::GetStyle();
    const float pad = 3, h = ImGui::GetFrameHeight() + 2 * pad - 2;
    float natural = 2 * pad;
    for (int i = 0; i < count; i++) natural += ImGui::CalcTextSize(labels[i], nullptr, true).x + 2 * style.FramePadding.x + 4;
    const float w = width > 0 ? width : natural;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + w, start.y + h}, C().field, 8);
    draw->AddRect(start, {start.x + w, start.y + h}, C().line, 8);
    bool clicked = false;
    float x = start.x + pad;
    for (int i = 0; i < count; i++) {
        const float text_w = ImGui::CalcTextSize(labels[i], nullptr, true).x;
        const float seg = width > 0 ? (w - 2 * pad) / float(count) : text_w + 2 * style.FramePadding.x + 4;
        ImGui::SetCursorScreenPos({x, start.y + pad});
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("seg", {seg, h - 2 * pad})) {
            clicked = *chosen != i;
            *chosen = i;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const ImVec2 a{x, start.y + pad}, b{x + seg, start.y + h - pad};
        if (*chosen == i) draw->AddRectFilled(a, b, on, 6);
        else if (hovered) draw->AddRectFilled(a, b, C().raised_hover, 6);
        const ImU32 ink = *chosen == i ? on_ink : hovered ? C().text : C().mid;
        draw->AddText({x + (seg - text_w) / 2, start.y + (h - ImGui::GetFontSize()) / 2}, ink, labels[i], ImGui::FindRenderedTextEnd(labels[i]));
        x += seg;
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({w, h});
    ImGui::PopID();
    return clicked;
}

bool toggle(const char* id, bool* on) {
    const float h = ImGui::GetFontSize() * 1.25f, w = h * 1.8f;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {w, h});
    if (clicked) *on = !*on;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImU32 track = *on ? C().accent : (ImGui::IsItemHovered() ? C().raised_hover : IM_COL32(0x34, 0x38, 0x3F, 255));
    draw->AddRectFilled(start, {start.x + w, start.y + h}, track, h / 2);
    const float r = h / 2 - 3;
    draw->AddCircleFilled({*on ? start.x + w - h / 2 : start.x + h / 2, start.y + h / 2}, r, *on ? IM_COL32_WHITE : C().mid, 20);
    return clicked;
}

int stepper(const char* id, const char* value, bool less, bool more, float width) {
    ImGui::PushID(id);
    const float h = ImGui::GetFrameHeight() + 4, side = h;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + width, start.y + h}, C().field, 8);
    draw->AddRect(start, {start.x + width, start.y + h}, C().line, 8);
    int done = 0;
    // (an arrow: a button as tall as the box, its head drawn in lines)
    auto arrow = [&](const char* name, float x, int dir, bool there) {
        ImGui::SetCursorScreenPos({x, start.y});
        ImGui::BeginDisabled(!there);
        if (ImGui::InvisibleButton(name, {side, h})) done = dir;
        const bool hovered = there && ImGui::IsItemHovered();
        ImGui::EndDisabled();
        if (hovered) draw->AddRectFilled({x + 3, start.y + 3}, {x + side - 3, start.y + h - 3}, C().raised_hover, 6);
        const ImVec2 c{x + side / 2, start.y + h / 2};
        const float r = h * 0.14f;
        draw->PathLineTo({c.x - dir * r * 0.5f, c.y - r});
        draw->PathLineTo({c.x + dir * r * 0.5f, c.y});
        draw->PathLineTo({c.x - dir * r * 0.5f, c.y + r});
        draw->PathStroke(!there ? with_alpha(C().dim, 0.35f) : hovered ? C().text : C().mid, 0, 1.5f);
    };
    arrow("less", start.x, -1, less);
    arrow("more", start.x + width - side, 1, more);
    ImGui::SetCursorScreenPos({start.x + side, start.y});
    if (ImGui::InvisibleButton("value", {width - 2 * side, h})) done = 2;
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) draw->AddRectFilled({start.x + side, start.y + 3}, {start.x + width - side, start.y + h - 3}, C().raised_hover, 6);
    const ImVec2 text = ImGui::CalcTextSize(value);
    draw->AddText({start.x + (width - text.x) / 2, start.y + (h - text.y) / 2}, hovered ? IM_COL32_WHITE : C().text, value);
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, h});
    ImGui::PopID();
    return done;
}

bool level(const char* id, int* value, int least, int most, float width, const char* text) {
    const float h = ImGui::GetFrameHeight() + 4, fs = ImGui::GetFontSize();
    const float text_w = fs * 3.2f, r = h * 0.24f, track_w = width - text_w - 2 * r;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, {width - text_w, h});
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    const float x0 = start.x + r, y = start.y + h / 2;
    bool changed = false;
    if (held && most > least && track_w > 0) {
        const float t = std::clamp((ImGui::GetIO().MousePos.x - x0) / track_w, 0.0f, 1.0f);
        const int v = least + int(std::lround(t * float(most - least)));
        if (v != *value) *value = v, changed = true;
    }
    const float t = most > least ? std::clamp(float(*value - least) / float(most - least), 0.0f, 1.0f) : 0.0f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled({x0, y - 2}, {x0 + track_w, y + 2}, IM_COL32(0x34, 0x38, 0x3F, 255), 2);
    draw->AddRectFilled({x0, y - 2}, {x0 + track_w * t, y + 2}, C().accent, 2);
    draw->AddCircleFilled({x0 + track_w * t, y}, held ? r + 1 : r, hovered || held ? IM_COL32_WHITE : C().text, 20);
    const ImVec2 size = ImGui::CalcTextSize(text);
    draw->AddText({start.x + width - size.x, start.y + (h - size.y) / 2}, C().text, text);
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, h});
    return changed;
}

void keycap(const char* key) {
    const float fs = ImGui::GetFontSize(), h = fs + 6;
    const int dir = !strcmp(key, "up") ? 0 : !strcmp(key, "down") ? 1 : !strcmp(key, "left") ? 2 : !strcmp(key, "right") ? 3 : -1;
    const ImVec2 text = dir >= 0 ? ImVec2{fs * 0.6f, fs} : ImGui::CalcTextSize(key);
    const float w = std::max(h, text.x + fs * 0.7f);
    ImVec2 start = ImGui::GetCursorScreenPos();
    start.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset - 3;   // (on the line of the text beside it)
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + w, start.y + h}, C().raised, 5);
    draw->AddRect(start, {start.x + w, start.y + h}, IM_COL32(0x3A, 0x3F, 0x47, 255), 5);
    const ImVec2 c{start.x + w / 2, start.y + h / 2};
    if (dir < 0) {
        draw->AddText({c.x - text.x / 2, c.y - text.y / 2}, C().mid, key);
    } else {   // (an arrow's head, pointing that way)
        const float r = fs * 0.2f;
        const ImVec2 along = dir == 0 ? ImVec2{0, -1} : dir == 1 ? ImVec2{0, 1} : dir == 2 ? ImVec2{-1, 0} : ImVec2{1, 0};
        const ImVec2 across{-along.y, along.x};
        draw->PathLineTo({c.x - along.x * r * 0.5f + across.x * r, c.y - along.y * r * 0.5f + across.y * r});
        draw->PathLineTo({c.x + along.x * r * 0.5f, c.y + along.y * r * 0.5f});
        draw->PathLineTo({c.x - along.x * r * 0.5f - across.x * r, c.y - along.y * r * 0.5f - across.y * r});
        draw->PathStroke(C().mid, 0, 1.5f);
    }
    ImGui::Dummy({w, fs});
}

bool chip(const char* label, bool on, const char* tooltip) {
    const ImVec2 text = ImGui::CalcTextSize(label, nullptr, true);
    const float h = ImGui::GetFrameHeight(), w = text.x + h;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(label, {w, h});
    const bool hovered = ImGui::IsItemHovered();
    if (tooltip) ImGui::SetItemTooltip("%s", tooltip);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{start.x + w, start.y + h};
    if (on) draw->AddRectFilled(start, end, hovered ? C().raised_hover : IM_COL32(0x24, 0x27, 0x2C, 255), h / 2);
    else if (hovered) draw->AddRectFilled(start, end, with_alpha(C().raised_hover, 0.6f), h / 2);
    draw->AddRect(start, end, on ? IM_COL32(0x3A, 0x3F, 0x47, 255) : with_alpha(IM_COL32(0x3A, 0x3F, 0x47, 255), 0.7f), h / 2);
    if (on) draw->AddCircleFilled({start.x + h * 0.42f, start.y + h / 2}, 3, C().accent);
    draw->AddText({start.x + (on ? h * 0.62f : h / 2), start.y + (h - text.y) / 2}, on ? C().text : C().dim, label, ImGui::FindRenderedTextEnd(label));
    return clicked;
}

void pill(const char* text, ImU32 back, ImU32 ink) {
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float padx = ImGui::GetFontSize() * 0.55f, pady = 2;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImVec2 end{start.x + size.x + 2 * padx, start.y + size.y + 2 * pady};
    ImGui::GetWindowDrawList()->AddRectFilled(start, end, back, (end.y - start.y) / 2);
    ImGui::GetWindowDrawList()->AddText({start.x + padx, start.y + pady}, ink, text);
    ImGui::Dummy({end.x - start.x, end.y - start.y});
}

bool icon_button(const char* id, Icon which, const char* tooltip, const char* name, ImU32 back, ImU32 ink) {
    const float h = ImGui::GetFrameHeight(), glyph = ImGui::GetFontSize();
    const float text_w = name ? ImGui::CalcTextSize(name).x : 0;
    const float w = name ? glyph + text_w + h * 0.9f : h;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, {w, h});
    const bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    if (tooltip) ImGui::SetItemTooltip("%s", tooltip);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{start.x + w, start.y + h};
    if (back) draw->AddRectFilled(start, end, hovered ? with_alpha(back, held ? 0.8f : 0.9f) : back, 6);
    else if (hovered) draw->AddRectFilled(start, end, held ? IM_COL32(0x34, 0x38, 0x3F, 255) : C().raised_hover, 6);
    const ImU32 color = ink ? ink : hovered ? C().text : C().mid;
    const float left = name ? start.x + h * 0.35f + glyph / 2 : start.x + w / 2;
    icon(draw, which, {left, start.y + h / 2}, glyph, color);
    if (name) draw->AddText({left + glyph / 2 + h * 0.2f, start.y + (h - glyph) / 2}, color, name);
    return clicked;
}

bool link(const char* text) {
    const ImVec2 size = ImGui::CalcTextSize(text, nullptr, true);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(text, size);
    ImGui::GetWindowDrawList()->AddText(start, ImGui::IsItemHovered() ? IM_COL32(0xFF, 0xC5, 0x6B, 255) : C().accent, text,
                                        ImGui::FindRenderedTextEnd(text));
    return clicked;
}

void caption(const char* text) {
    ImGui::PushFont(nullptr, ui::em(0.8f));
    char upper[96];
    size_t n = 0;
    for (; text[n] && n + 1 < sizeof(upper); n++) upper[n] = char(toupper((unsigned char)text[n]));
    upper[n] = 0;
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(C().dim), "%s", upper);
    ImGui::PopFont();
}

bool heading(ImFont* bold, const char* title, const char* action) {
    ImGui::PushFont(bold, 0.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    if (!action) return false;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(action, nullptr, true).x));
    return link(action);
}

bool axis_field(const char* id, const char* axis, ImU32 tag, float width, float* value, float speed, const char* format) {
    const float h = ImGui::GetFrameHeight(), tag_w = h * 0.8f;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + width, start.y + h}, C().field, 6);
    draw->AddRectFilled(start, {start.x + tag_w, start.y + h}, tag, 6, ImDrawFlags_RoundCornersLeft);
    const ImVec2 letter = ImGui::CalcTextSize(axis);
    draw->AddText({start.x + (tag_w - letter.x) / 2, start.y + (h - letter.y) / 2}, IM_COL32(0x11, 0x12, 0x14, 255), axis);
    ImGui::SetCursorScreenPos({start.x + tag_w, start.y});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(255, 255, 255, 10));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(255, 255, 255, 18));
    ImGui::SetNextItemWidth(width - tag_w);
    const bool changed = ImGui::DragFloat(id, value, speed, 0, 0, format);
    ImGui::PopStyleColor(3);
    draw->AddRect(start, {start.x + width, start.y + h}, ImGui::IsItemActive() ? with_alpha(C().accent, 0.8f) : C().line, 6);
    return changed;
}

}  // namespace ui
