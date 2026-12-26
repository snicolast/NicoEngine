// The options (F1) as the editor's window: the pages on the left, the rows of
// the page in hand, and the game's own window over them
#include "viewer.h"

#include <algorithm>

#include "imgui_internal.h"
#include "pad_icons.h"

// The options (F1), as a window of the editor's over the picture (which
// stays in sight around it: what a switch does to it shows at once). The
// pages down the left, the page in hand's settings at the right, a row each
// with its line about it and its control, and the keys at the bottom. The
// keys and the pads drive it as before (menu_key, Menu::pad); a click does
// the same through the Menu's pointer calls
void Viewer::draw_options() {
    const Editor::Colors& c = Editor::colors();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    const ImVec2 size{std::min(vp->Size.x - 32, fs * 62), std::min(vp->Size.y - 32, fs * 48)};
    // In the middle the first time; dragged by any empty part of it, it stays
    // where it was put (for the run). Taken out of the window it is a window
    // of its own, on any monitor (Editor: multi-viewport). Without that, kept
    // inside the window, before it is drawn: put back after, the frame it
    // went out was drawn where it had been, cut off by where it went
    // (squeezed against the edge)
    const ImGuiWindow* was = ImGui::FindWindowByName("##options");
    const bool own_windows = (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) != 0;
    if (!was) {
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    } else if (!own_windows) {
        const ImVec2 at = was->Pos;
        const ImVec2 lo = vp->Pos, hi{vp->Pos.x + vp->Size.x - size.x, vp->Pos.y + vp->Size.y - size.y};
        const ImVec2 in{std::clamp(at.x, lo.x, std::max(lo.x, hi.x)), std::clamp(at.y, lo.y, std::max(lo.y, hi.y))};
        if (in.x != at.x || in.y != at.y) ImGui::SetNextWindowPos(in, ImGuiCond_Always);
    }
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    // (in front when it opens; then only when clicked, so the panels and the picture can be)
    if (options_take_focus_) ImGui::SetNextWindowFocus(), options_take_focus_ = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0x1A, 0x1C, 0x20, 246));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoNav;
    const bool shown = ImGui::Begin("##options", nullptr, flags);
    options_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (!shown) return ImGui::End();
    bool changed = false;   // (something was done with the pointer: menu_done after)
    bool close = false;
    options_list_open_ = false;   // (a row with its list up says so)

    // The pages
    const float nav_w = std::min(fs * 14, size.x * 0.3f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 16});
    ImGui::BeginChild("pages", {nav_w, 0}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
    ImGui::PushFont(editor_.bold(), ui::em(1.25f));
    ImGui::TextUnformatted("Options");
    ImGui::PopFont();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
    ImGui::TextDisabled("%s", game_ ? game_->name : "");
    ImGui::Dummy({0, 6});
    const int first_own = int(menu_.pages().size()) - int(session_.live() ? session_.live()->pages().size() : 0);
    for (int i = 0; i < int(menu_.pages().size()); i++) {
        const bool is = i == menu_.page();
        ImGui::PushID(i);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = fs + 18;
        if (ImGui::InvisibleButton("page", {w, h}) && !is) menu_.go_to(i), changed = true;
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (is || hovered) draw->AddRectFilled(at, {at.x + w, at.y + h}, is ? IM_COL32(0x24, 0x27, 0x2C, 255) : IM_COL32(0x20, 0x22, 0x26, 255), 8);
        draw->AddRectFilled({at.x + 10, at.y + h / 2 - 4}, {at.x + 18, at.y + h / 2 + 4}, is ? c.accent : IM_COL32(0x3A, 0x3F, 0x47, 255), 2);
        ImGui::PushFont(is ? editor_.bold() : nullptr, 0.0f);
        draw->AddText({at.x + 28, at.y + (h - ImGui::GetFontSize()) / 2}, is ? IM_COL32_WHITE : c.mid, menu_.pages()[size_t(i)].c_str());
        ImGui::PopFont();
        if (i >= first_own) {   // (a page the game keeps by itself)
            const char* tag = "game";
            ImGui::PushFont(nullptr, ui::em(0.8f));
            draw->AddText({at.x + w - ImGui::CalcTextSize(tag).x - 10, at.y + (h - ImGui::GetFontSize()) / 2}, c.dim, tag);
            ImGui::PopFont();
        }
        ImGui::PopID();
    }
    {   // (where it is all kept, at the bottom)
        ImGui::PushFont(nullptr, ui::em(0.8f));
        std::string kept = "Kept by itself in\n" + SETTINGS_FILE;
        std::replace(kept.begin(), kept.end(), '/', '\\');
        const float h = ImGui::CalcTextSize(kept.c_str()).y;
        const float bottom = ImGui::GetWindowHeight() - h - 16;
        if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
        ImGui::TextDisabled("%s", kept.c_str());
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::GetWindowDrawList()->AddLine({ImGui::GetItemRectMax().x, ImGui::GetItemRectMin().y}, ImGui::GetItemRectMax(), c.line);

    // The page in hand
    ImGui::SameLine(0, 0);
    ImGui::BeginGroup();
    const float page_w = size.x - nav_w, foot_h = fs * 2.6f;
    {   // (its name and a line under it)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 18});
        ImGui::BeginChild("head", {page_w, fs * 4.2f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        ImGui::PushFont(editor_.bold(), ui::em(1.3f));
        ImGui::TextUnformatted(menu_.pages().empty() ? "" : menu_.pages()[size_t(menu_.page())].c_str());
        ImGui::PopFont();
        ImGui::TextDisabled("%s", menu_.own() >= 0 ? "Kept by the game itself. What it asks for comes up over this page."
                                                   : "A change shows at once and is kept for the next time.");
        ImGui::EndChild();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine({a.x, b.y}, b, c.line);
    }
    // (a page of settings has a strip under its rows for what one is about;
    // a page of the game's own says it under the row itself)
    const float gap = ImGui::GetStyle().ItemSpacing.y, about_h = menu_.own() >= 0 ? 0.0f : fs * 4.3f + gap;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 8});
    ImGui::BeginChild("rows", {page_w, size.y - fs * 4.2f - foot_h - about_h - 2 * gap}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (menu_.own() >= 0) changed |= draw_own_rows();
    else changed |= draw_setting_rows();
    ImGui::EndChild();
    const ImVec2 rows_min = ImGui::GetItemRectMin(), rows_max = ImGui::GetItemRectMax();
    if (about_h > 0) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 12});
        ImGui::BeginChild("about", {page_w, about_h - gap}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        const ImVec2 a = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddLine(a, {a.x + page_w, a.y}, c.line);
        const int about = options_about_ >= 0 ? options_about_ : menu_.chosen();
        if (about >= 0 && about < int(menu_.settings().size())) {
            const nico::Setting& s = menu_.settings()[size_t(about)];
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 3});
            ImGui::PushFont(editor_.bold(), ui::em(0.88f));
            ImGui::TextUnformatted(s.label.c_str());
            ImGui::PopFont();
            ImGui::PushFont(nullptr, ui::em(0.88f));
            ImGui::PushTextWrapPos(0.0f);
            const bool binding = s.kind == nico::Setting::Kind::Key || s.kind == nico::Setting::Kind::PadInput;
            const char* said = !s.hint.empty() ? s.hint.c_str()
                               : s.fixed       ? "Always this one: it cannot be given another."
                               : binding       ? (s.kind == nico::Setting::Kind::Key ? "Click its key, or press Enter, and then press the key, the joystick's button or the mouse's right, middle, 4 or 5 button it is to have."
                                                                                      : "Click its button, or press A, and then press the button or the trigger it is to have.")
                                               : "";
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), "%s", said);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
    }

    // The bottom: what was just said, or the keys; and the way out
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 0});
    ImGui::BeginChild("foot", {page_w, foot_h}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    {
        const ImVec2 a = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddLine(a, {a.x + page_w, a.y}, c.line);
    }
    ImGui::SetCursorPosY((foot_h - ImGui::GetFrameHeight()) / 2);
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, ui::em(0.85f));
    ImGui::AlignTextToFramePadding();
    const nico::Setting* chosen = menu_.chosen() >= 0 && menu_.own() < 0 ? &menu_.settings()[size_t(menu_.chosen())] : nullptr;
    if (!menu_.note().empty()) {
        ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", menu_.note().c_str());
    } else if (menu_.listening()) {
        ImGui::TextColored({0.47f, 0.85f, 0.56f, 1.0f}, "%s", chosen && chosen->kind == nico::Setting::Kind::Key ? "Press a key, a joystick's button, or a mouse's or light gun's right, middle, 4 or 5 button...   Esc: it keeps what it had"
                                                                                                                 : "Press a button or a trigger of the pad...");
    } else if (menu_.by_pad()) {
        // A pad drives it: its buttons, as they are named (Button prompts), and what each does
        using nico::Pad;
        const bool binds = chosen && (chosen->kind == nico::Setting::Kind::Key || chosen->kind == nico::Setting::Kind::PadInput);
        auto buttons = [&](std::initializer_list<int> inputs, const char* what, bool more = true) {
            for (const int b : inputs) {
                pad_button(b, ImGui::GetFontSize() + 6);
                ImGui::SameLine(0, 3);
            }
            ImGui::SameLine(0, 6);
            ImGui::TextDisabled("%s", what);
            if (more) ImGui::SameLine(0, 18);
        };
        buttons({Pad::Up}, menu_.own() >= 0 || binds ? "choose" : "choose, change");
        if (menu_.own() >= 0) buttons({Pad::South}, "change"), buttons({Pad::West}, "none");
        else if (binds) buttons({Pad::South}, "give it another"), buttons({Pad::West}, "as at first");
        else buttons({Pad::South}, "change"), buttons({Pad::West}, "as at first");
        buttons({Pad::LeftShoulder, Pad::RightShoulder}, "page");
        buttons({Pad::East}, "close", false);
    } else {
        const bool binds = chosen && (chosen->kind == nico::Setting::Kind::Key || chosen->kind == nico::Setting::Kind::PadInput);
        // (each key as its cap, and what it does after it)
        auto keys = [](std::initializer_list<const char*> caps, const char* what) {
            for (const char* cap : caps) {
                ui::keycap(cap);
                ImGui::SameLine(0, 3);
            }
            ImGui::SameLine(0, 6);
            ImGui::TextDisabled("%s", what);
            ImGui::SameLine(0, 18);
        };
        keys({"up", "down"}, "choose");
        if (menu_.own() >= 0) keys({"left", "right", "Enter"}, "change"), keys({"Del"}, "none");
        else if (binds) keys({"Enter"}, "give it another"), keys({"Backspace"}, "as at first");
        else keys({"left", "right"}, "change"), keys({"Backspace"}, "as at first");
        keys({"Q", "E"}, "page");
        // (and a pad's, by their names: its buttons drawn once it drives the menu)
        using nico::Pad;
        const std::string a = nico::pad_input_name(Pad::South), x = nico::pad_input_name(Pad::West), b = nico::pad_input_name(Pad::East),
                          pages = nico::pad_input_name(Pad::LeftShoulder) + " " + nico::pad_input_name(Pad::RightShoulder);
        const std::string pad = menu_.own() >= 0 ? "Pad: D-pad, " + a + ", " + b + ", " + x + ", " + pages
                                : binds          ? "Pad: " + a + ", " + x + ", " + pages
                                                 : "Pad: D-pad, " + a + ", " + x + ", " + pages;
        ImGui::TextDisabled("%s", pad.c_str());
    }
    ImGui::PopFont();
    ImGui::EndGroup();
    {
        const char* close_name = menu_.by_pad() ? "Close" : "Close   Esc";
        const float w = ImGui::CalcTextSize(close_name).x + 28;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12, page_w - w - 16));
        ImGui::SetCursorPosY((foot_h - ImGui::GetFrameHeight()) / 2);
        if (ImGui::Button(close_name, {w, 0})) close = true;
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::EndGroup();

    // The game's window over its page, while it wants something of the player
    if (menu_.prompt().on) changed |= draw_game_window(rows_min, rows_max);
    ImGui::End();
    options_list_close_ = false;
    if (close) return toggle_menu();
    if (changed) menu_done();
}

// The settings of the page in hand, a row each: its name and at the right
// its control, in a rounded box for each heading the page has (what a
// setting is about is said under the rows, for the one pointed at or
// chosen). The chosen one (the keys') is lit, and gone to when the keys
// chose another
bool Viewer::draw_setting_rows() {
    const Editor::Colors& c = Editor::colors();
    const float fs = ImGui::GetFontSize();
    const std::vector<int> rows = menu_.listed();
    bool changed = false;
    const float w = ImGui::GetContentRegionAvail().x, control_w = std::min(fs * 16, w * 0.42f);
    const float control_h = ImGui::GetFrameHeight() + 4, pad = 7, row_h = control_h + 2 * pad;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->ChannelsSplit(3);   // (the boxes, the rows' backs, and the rows)
    const bool went = menu_.chosen() != options_seen_;
    // (a click when the list of a setting's choices is up is the list's)
    const bool free = ImGui::IsWindowHovered() && !ImGui::IsPopupOpen("choices", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    int pointed = -1;
    ImVec2 box{};
    bool boxed = false;
    auto end_box = [&] {
        if (!boxed) return;
        const ImVec2 end = ImGui::GetCursorScreenPos();
        draw->ChannelsSetCurrent(0);
        draw->AddRectFilled(box, {box.x + w, end.y}, c.field, 10);
        draw->AddRect(box, {box.x + w, end.y}, c.line, 10);
        boxed = false;
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 0});
    for (size_t k = 0; k < rows.size(); k++) {
        const int i = rows[k];
        const nico::Setting& s = menu_.settings()[size_t(i)];
        const bool is = i == menu_.chosen();
        const bool first = k == 0 || s.section != menu_.settings()[size_t(rows[k - 1])].section;
        if (first) {   // (a box ends, and another begins under its heading)
            end_box();
            draw->ChannelsSetCurrent(2);
            ImGui::Dummy({0, k == 0 ? 6.0f : 16.0f});
            if (!s.section.empty()) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4);
                ui::caption(s.section.c_str());
                ImGui::Dummy({0, 7});
            }
            box = ImGui::GetCursorScreenPos();
            boxed = true;
        }
        ImGui::PushID(i);
        draw->ChannelsSetCurrent(2);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 a{at.x, at.y}, b{at.x + w, at.y + row_h};
        const bool hovered = free && ImGui::IsMouseHoveringRect(a, b);
        if (hovered) pointed = i;
        draw->AddText({at.x + 16, at.y + (row_h - fs) / 2}, s.fixed ? c.dim : is || hovered ? IM_COL32_WHITE : c.text, s.label.c_str());
        // Its control, at the right, in the middle of the row's height
        const float cx = at.x + w - control_w - 14, cy = at.y + pad;
        const bool listens = is && menu_.listening();
        const bool binding = s.kind == nico::Setting::Kind::Key || s.kind == nico::Setting::Kind::PadInput;
        // (a tag, at the control's right end)
        auto tag = [&](const std::string& text) {
            ImGui::PushFont(nullptr, ui::em(0.88f));
            const float tw = ImGui::CalcTextSize(text.c_str()).x + ImGui::GetFontSize() * 1.1f;
            ImGui::SetCursorScreenPos({cx + control_w - tw, at.y + (row_h - ImGui::GetFontSize() - 4) / 2});
            ui::pill(text.c_str(), c.raised, c.dim);
            ImGui::PopFont();
        };
        ImGui::SetCursorScreenPos({cx, cy});
        switch (s.kind) {
        case nico::Setting::Kind::Switch: {
            if (s.fixed) {
                tag(s.text());
                break;
            }
            bool on = s.value != 0;
            ImGui::SetCursorScreenPos({cx + control_w - fs * 2.25f, at.y + (row_h - fs * 1.25f) / 2});
            if (ui::toggle("##on", &on)) menu_.set(i, on ? 1 : 0), changed = true;
            break;
        }
        case nico::Setting::Kind::Choice: {
            if (s.fixed) {
                tag(s.text());
                break;
            }
            size_t letters = 0;
            for (const std::string& name : s.choices) letters += name.size();
            if (s.choices.size() <= 4 && letters <= 24) {   // (side by side)
                std::vector<const char*> names;
                for (const std::string& name : s.choices) names.push_back(name.c_str());
                int v = s.value;
                if (ui::segmented("##choice", names.data(), int(names.size()), &v, control_w) && v != s.value) menu_.set(i, v), changed = true;
                break;
            }
            // (one at a time, with arrows; a click on it lists them all under it)
            const int step = ui::stepper("##choice", s.text().c_str(), s.value > 0, s.value + 1 < int(s.choices.size()), control_w);
            if (step == -1 || step == 1) menu_.set(i, s.value + step), changed = true;
            if (step == 2) menu_.choose(i), options_seen_ = menu_.chosen(), changed = true, ImGui::OpenPopup("choices");
            ImGui::SetNextWindowPos({cx, cy + control_h + 4});
            ImGui::SetNextWindowSize({control_w, 0});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 6});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 2});
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0x2A, 0x2E, 0x34, 255));   // (the one it has: not the selection's blue)
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0x2A, 0x2E, 0x34, 255));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0x34, 0x38, 0x3F, 255));
            if (ImGui::BeginPopup("choices")) {
                if (options_list_close_) ImGui::CloseCurrentPopup();
                options_list_open_ = true;
                for (int v = 0; v < int(s.choices.size()); v++) {
                    const bool on = v == s.value;
                    const ImVec2 p = ImGui::GetCursorScreenPos();
                    ImGui::PushStyleColor(ImGuiCol_Text, on ? IM_COL32_WHITE : c.mid);
                    if (ImGui::Selectable(("     " + s.choices[size_t(v)]).c_str(), on, 0, {0, fs + 8}) && !on) menu_.set(i, v), changed = true;
                    ImGui::PopStyleColor();
                    if (on) ImGui::GetWindowDrawList()->AddCircleFilled({p.x + fs * 0.6f, p.y + (fs + 8) / 2}, 3, c.accent);
                }
                ImGui::EndPopup();
            }
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(2);
            break;
        }
        case nico::Setting::Kind::Level: {
            int v = s.value;
            ImGui::BeginDisabled(s.fixed);
            if (ui::level("##level", &v, s.least, s.most, control_w, s.text().c_str())) {
                const int st = std::max(1, s.step);
                v = std::clamp(s.least + (v - s.least + st / 2) / st * st, s.least, s.most);
                if (v != s.value) menu_.set(i, v), changed = true;
            }
            ImGui::EndDisabled();
            break;
        }
        case nico::Setting::Kind::Key:
        case nico::Setting::Kind::PadInput: {
            if (s.fixed) {
                tag("always " + s.text());
                break;
            }
            const std::string v = listens ? (s.kind == nico::Setting::Kind::Key ? "press a key or button..." : "press a button...") : s.text();
            const float key_w = control_w * 0.6f;
            ImGui::SetCursorScreenPos({cx + control_w - key_w, at.y + (row_h - ImGui::GetFrameHeight()) / 2});
            ImGui::PushStyleColor(ImGuiCol_Button, listens ? IM_COL32(0x1F, 0x33, 0x26, 255) : c.raised);
            ImGui::PushStyleColor(ImGuiCol_Text, listens ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.text);
            ImGui::PushFont(editor_.mono(), 0.0f);
            if (ImGui::Button((v + "##key").c_str(), {key_w, 0})) {
                menu_.choose(i);
                menu_.key(nico::Menu::Key::Accept);
                options_seen_ = menu_.chosen();
                changed = true;
            }
            ImGui::PopFont();
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip("Click, then press the one it is to have");
            break;
        }
        case nico::Setting::Kind::Kept: break;   // (never listed)
        }
        if (!s.fixed && s.value != s.initial && !listens) {   // (back to its first value: an arrow before the control)
            const float bw = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos({(binding ? cx + control_w * 0.4f : cx) - bw - 8, at.y + (row_h - bw) / 2});
            if (ui::icon_button("##first", ui::Icon::Undo, "As at first (Backspace)")) menu_.choose(i), menu_.key(nico::Menu::Key::Reset), options_seen_ = menu_.chosen(), changed = true;
        }
        // The row itself: a click on it chooses it, the chosen one is lit
        ImGui::SetCursorScreenPos(a);
        ImGui::Dummy({w, row_h});
        if (!s.fixed && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !is) {
            menu_.choose(i);
            options_seen_ = menu_.chosen();
            changed = true;
        }
        if (is && went && !changed) ImGui::SetScrollHereY(0.5f);
        draw->ChannelsSetCurrent(1);
        if (!first) draw->AddLine({a.x + 1, a.y}, {b.x - 1, a.y}, IM_COL32(0x20, 0x22, 0x27, 255));
        if (is) {
            draw->AddRectFilled({a.x + 1, a.y + 1}, {b.x - 1, b.y}, IM_COL32(0x22, 0x25, 0x2A, 255), 6);
            draw->AddRectFilled({a.x + 1, a.y + 8}, {a.x + 4, b.y - 8}, c.accent, 2);
        } else if (hovered) {
            draw->AddRectFilled({a.x + 1, a.y + 1}, {b.x - 1, b.y}, IM_COL32(0x19, 0x1B, 0x1F, 255), 6);
        }
        ImGui::PopID();
    }
    end_box();
    ImGui::PopStyleVar();
    draw->ChannelsMerge();
    ImGui::Dummy({0, 12});
    if (rows.empty()) ImGui::TextDisabled("Nothing to set on this page");
    if (!changed) options_seen_ = menu_.chosen();
    options_about_ = pointed;
    return changed;
}

// A page the game keeps by itself: its rows under their headings, each with
// its value (arrows to change it) and what its control reads now; the
// chosen one's line under it
void Viewer::pad_button(int input, float h) {
    const int style = int(nico::pad_style()), tall = std::max(8, int(h + 0.5f));
    auto it = std::find_if(pad_pictures_.begin(), pad_pictures_.end(),
                           [&](const PadPicture& p) { return p.input == input && p.style == style && p.h == tall; });
    if (it == pad_pictures_.end()) {
        PadPicture made;
        made.input = input, made.style = style, made.h = tall;
        const nico::PadIcon icon = nico::pad_icon(input, nico::PadStyle(style));
        int w = 0, ih = 0;
        std::vector<uint32_t> px;
        if (icon.png && image_decode_bgra(icon.png, icon.size, w, ih, px) && w > 0 && ih > 0) {
            // Made as small as it is drawn, each pixel the average of the
            // ones it covers (the editor's pictures have no smaller copies)
            const int wide = std::max(1, (w * tall + ih / 2) / ih);
            std::vector<uint8_t> rgba(size_t(wide) * size_t(tall) * 4);
            for (int y = 0; y < tall; y++)
                for (int x = 0; x < wide; x++) {
                    const int x0 = x * w / wide, x1 = std::max(x0 + 1, (x + 1) * w / wide);
                    const int y0 = y * ih / tall, y1 = std::max(y0 + 1, (y + 1) * ih / tall);
                    double sum[4] = {};   // (red, green and blue by their alpha: no dark fringes)
                    for (int yy = y0; yy < y1; yy++)
                        for (int xx = x0; xx < x1; xx++) {
                            const uint32_t c = px[size_t(yy) * size_t(w) + size_t(xx)];
                            const double a = double(c >> 24);
                            sum[0] += double((c >> 16) & 255) * a, sum[1] += double((c >> 8) & 255) * a, sum[2] += double(c & 255) * a, sum[3] += a;
                        }
                    uint8_t* out = &rgba[(size_t(y) * size_t(wide) + size_t(x)) * 4];
                    for (int k = 0; k < 3; k++) out[k] = uint8_t(sum[3] > 0 ? sum[k] / sum[3] + 0.5 : 0);
                    out[3] = uint8_t(sum[3] / double((x1 - x0) * (y1 - y0)) + 0.5);
                }
            made.w = wide;
            made.picture = editor_.kept_picture(rgba.data(), wide, tall);
        }
        pad_pictures_.push_back(made);
        it = pad_pictures_.end() - 1;
    }
    if (it->picture._TexData) {
        ImVec2 at = ImGui::GetCursorScreenPos();
        at.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset - 3;   // (on the line of the text beside it, as a keycap)
        ImGui::GetWindowDrawList()->AddImage(it->picture, at, {at.x + float(it->w), at.y + float(it->h)});
        ImGui::Dummy({float(it->w), ImGui::GetFontSize()});
    } else {   // (no picture: the d-pad)
        const bool dpad = input == nico::Pad::Up || input == nico::Pad::Down || input == nico::Pad::Left || input == nico::Pad::Right;
        ui::keycap(dpad ? "D-pad" : nico::pad_input_name(input).c_str());
    }
}

bool Viewer::draw_own_rows() {
    using Key = nico::Menu::Key;
    const Editor::Colors& c = Editor::colors();
    const float fs = ImGui::GetFontSize();
    const std::vector<nico::Row>& rows = menu_.rows();
    bool changed = false;
    if (rows.empty()) {
        ImGui::Dummy({0, 6});
        ImGui::TextDisabled("The game has nothing to list here");
        return false;
    }
    const float w = ImGui::GetContentRegionAvail().x, value_w = std::min(fs * 12, w * 0.32f), meter_w = std::min(fs * 9, w * 0.22f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    int marks = 0;
    for (size_t k = 0; k < rows.size(); k++) {
        const nico::Row& r = rows[k];
        if (r.points) draw_mark(r, ++marks);
        const bool is = int(k) == menu_.row();
        if (k == 0 || r.group != rows[k - 1].group) {
            ImGui::Dummy({0, 6});
            ui::caption(r.group.c_str());
        }
        ImGui::PushID(int(k));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight() + 10;
        if (is) {
            draw->AddRectFilled(at, {at.x + w, at.y + h}, IM_COL32(0x22, 0x25, 0x2A, 255), 6);
            draw->AddRectFilled({at.x, at.y + 6}, {at.x + 3, at.y + h - 6}, c.accent, 2);
        }
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("row", {w, h}) && !is) menu_.choose_row(int(k)), changed = true;
        draw->AddText({at.x + 14, at.y + (h - fs) / 2}, is ? IM_COL32_WHITE : c.text, r.label.c_str());
        // Its value, with arrows (a click on it: as Enter)
        const float vx = at.x + w - value_w - meter_w - 24;
        ImGui::SetCursorScreenPos({vx, at.y + (h - ImGui::GetFrameHeight() - 4) / 2});
        if (const int step = ui::stepper("value", r.value.c_str(), true, true, value_w)) {
            menu_.choose_row(int(k));
            menu_.key(step == -1 ? Key::Left : step == 1 ? Key::Right : Key::Accept);
            changed = true;
        }
        // ...and what it reads now, or its value as a bar
        const ImVec2 m{at.x + w - meter_w - 12, at.y + h / 2 - 4};
        const ImVec2 me{m.x + meter_w, m.y + 8};
        const bool moves = r.meter != nico::Row::Meter::None && std::fabs(r.live) > 0.02f;
        if (r.meter == nico::Row::Meter::Turn) {
            draw->AddRectFilled(m, me, c.field, 4);
            const float centre = (m.x + me.x) / 2, x = centre + std::clamp(r.live, -1.0f, 1.0f) * meter_w / 2;
            draw->AddRectFilled({std::min(centre, x), m.y}, {std::max(centre, x), me.y}, moves ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.dim, 4);
            draw->AddLine({centre, m.y - 3}, {centre, me.y + 3}, c.mid);
        } else if (r.meter == nico::Row::Meter::Travel || (r.meter == nico::Row::Meter::None && r.fill >= 0)) {
            const float v = std::clamp(r.meter == nico::Row::Meter::Travel ? r.live : r.fill, 0.0f, 1.0f);
            draw->AddRectFilled(m, me, c.field, 4);
            if (v > 0) draw->AddRectFilled(m, {m.x + meter_w * v, me.y}, r.meter == nico::Row::Meter::Travel ? (moves ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.dim) : c.accent, 4);
        } else if (r.meter == nico::Row::Meter::Button) {
            draw->AddCircleFilled({m.x + 6, m.y + 4}, 6, r.live > 0.5f ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.field);
            draw->AddText({m.x + 18, at.y + (h - fs) / 2}, r.live > 0.5f ? c.text : c.dim, r.live > 0.5f ? "held" : "");
        }
        ImGui::SetCursorScreenPos({at.x, at.y + h});
        ImGui::Dummy({w, 0});
        if (is && !r.hint.empty()) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 14);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - 28);
            ImGui::PushFont(nullptr, ui::em(0.88f));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), "%s", r.hint.c_str());
            ImGui::PopFont();
            ImGui::PopTextWrapPos();
        }
        if (is && menu_.row() != options_row_seen_ && !changed) ImGui::SetScrollHereY(0.5f);
        ImGui::PopID();
    }
    options_row_seen_ = menu_.row();
    return changed;
}

// A row's mark where its control points on the game's picture (a gun on
// "Gun test"): a ring in its player's colour, filled while it fires, and its
// number, drawn over everything
void Viewer::draw_mark(const nico::Row& r, int number) {
    const nico::Layout lay = layout();
    const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = base_.screen_h;
    if (!(lay.scale > 0 && lay.px_aspect > 0 && screen_w > 0 && screen_h > 0)) return;
    const ImGuiViewport* main = ImGui::GetMainViewport();
    const float x = main->Pos.x + lay.ox + (r.at[0] * screen_w + lay.game_x0) * lay.scale * lay.px_aspect;
    const float y = main->Pos.y + lay.oy + r.at[1] * screen_h * lay.scale;
    if (x < main->Pos.x || y < main->Pos.y || x >= main->Pos.x + main->Size.x || y >= main->Pos.y + main->Size.y) return;
    // (the game's own rings: player 1's yellow, player 2's cyan)
    const ImU32 col = r.mark == 0 ? IM_COL32(0xFF, 0xF2, 0x33, 255) : r.mark == 1 ? IM_COL32(0x33, 0xE6, 0xFF, 255) : IM_COL32_WHITE;
    const float radius = std::max(12.0f, main->Size.y / 45.0f), thick = std::max(2.0f, radius / 5);
    ImDrawList* fg = ImGui::GetForegroundDrawList(const_cast<ImGuiViewport*>(main));
    if (r.live > 0.5f) fg->AddCircleFilled({x, y}, radius, (col & 0x00FFFFFF) | 0x8C000000u);
    fg->AddCircle({x, y}, radius + 1, IM_COL32(0, 0, 0, 160), 0, thick + 2);
    fg->AddCircle({x, y}, radius, col, 0, thick);
    const std::string n = std::to_string(number);
    const ImVec2 at{x + radius + thick + 4, y - radius - ImGui::GetFontSize() * 0.6f};
    fg->AddText(nullptr, ImGui::GetFontSize() * 1.3f, {at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 200), n.c_str());
    fg->AddText(nullptr, ImGui::GetFontSize() * 1.3f, at, col, n.c_str());
}

// The game's window over its page (a step of a wheel's setup...): what it is
// part of, what to do, how far it got, and its choices as buttons
bool Viewer::draw_game_window(ImVec2 over_min, ImVec2 over_max) {
    using Key = nico::Menu::Key;
    const Editor::Colors& c = Editor::colors();
    const nico::Prompt& p = menu_.prompt();
    const float fs = ImGui::GetFontSize();
    bool changed = false;
    // (a dim child over the rows, which takes the pointer from them, and the window in it)
    ImGui::SetCursorScreenPos(over_min);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0x0B, 0x0C, 0x0E, 205));
    ImGui::BeginChild("game_dim", {over_max.x - over_min.x, over_max.y - over_min.y}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    const float w = std::min(over_max.x - over_min.x - 32, fs * 30);
    ImGui::SetCursorScreenPos({(over_min.x + over_max.x - w) / 2, over_min.y + 24});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0x20, 0x23, 0x28, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20, 18});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    ImGui::BeginChild("game_window", {w, over_max.y - over_min.y - 48}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    ImGui::PopStyleVar(2);
    ImGui::PushTextWrapPos(0.0f);
    ui::caption((p.kicker + (p.steps > 0 ? strf("   step %d of %d", p.step, p.steps) : std::string())).c_str());
    ImGui::PushFont(editor_.bold(), ui::em(1.2f));
    ImGui::TextUnformatted(p.title.c_str());
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextUnformatted(p.action.c_str());
    ImGui::Spacing();
    if (p.done.empty() && (p.progress > 0 || !p.moving.empty())) {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, IM_COL32(0x78, 0xD8, 0x90, 255));
        ImGui::ProgressBar(std::clamp(p.progress, 0.0f, 1.0f), {-FLT_MIN, fs * 0.6f}, "");
        ImGui::PopStyleColor();
        if (!p.moving.empty()) ImGui::TextDisabled("%s", p.moving.c_str());
    }
    if (p.time_left >= 0) {
        ImGui::TextDisabled("Time left");
        ImGui::ProgressBar(std::clamp(p.time_left, 0.0f, 1.0f), {-FLT_MIN, fs * 0.35f}, "");
    }
    if (!p.done.empty()) {
        ImGui::TextColored({0.47f, 0.85f, 0.56f, 1.0f}, "%s", p.done.c_str());
        if (!p.note.empty()) ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", p.note.c_str());
    }
    for (const std::string& l : p.lines) ImGui::TextUnformatted(l.c_str());
    if (!p.hint.empty()) ImGui::TextDisabled("%s", p.hint.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    for (size_t i = 0; i < p.choices.size(); i++) {
        if (i > 0) ImGui::SameLine();
        const bool is = int(i) == menu_.choice();
        ImGui::PushStyleColor(ImGuiCol_Button, is ? c.accent : c.raised);
        ImGui::PushStyleColor(ImGuiCol_Text, is ? c.accent_ink : c.text);
        if (ImGui::Button(p.choices[i].c_str())) {
            // (the menu's own way to it: across to it, then Enter)
            for (size_t n = 0; n < p.choices.size() && menu_.choice() != int(i); n++) menu_.key(Key::Right);
            menu_.key(Key::Accept);
            changed = true;
        }
        ImGui::PopStyleColor(2);
    }
    if (!p.choices.empty()) ImGui::SameLine();
    if (ImGui::Button("Stop   Esc")) menu_.key(Key::Back), changed = true;
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::EndChild();
    return changed;
}
