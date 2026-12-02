// The editor's panels on the left: the Scene (the Mod's Entities), the
// Frame (every model of the frame in hand) and the Objects the running game
// placed by itself, with the report of a frame
#include "viewer.h"

// The Scene: the Entities the Mod keeps, a row each (its name, or its
// model's id; whether it is every copy of the model or one; what its
// Components change). A click selects it in the frame in hand; the right
// button renames it or takes it away (Ctrl+Z brings it back)
void Viewer::draw_scene() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Scene", &show_scene_)) return ImGui::End();
    if (panel_waits()) return ImGui::End();
    if (edits_.bad()) {
        ImGui::TextColored({1.0f, 0.45f, 0.38f, 1.0f}, "The Mod's file cannot be read: put it right or delete it");
        ImGui::TextDisabled("%s", edits_.path().c_str());
        return ImGui::End();
    }
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by name or id", scene_filter_, sizeof(scene_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    const std::vector<nico::Edit>& edits = edits_.mod().edits();
    auto lower = [](std::string t) {
        for (char& ch : t) ch = char(tolower((unsigned char)ch));
        return t;
    };
    const std::string filter = lower(scene_filter_);
    ImGui::PushFont(nullptr, ui::em(0.85f));
    ImGui::TextDisabled("%zu %s  ·  %s", edits.size(), edits.size() == 1 ? "entity" : "entities", edits_.on() ? "kept in the Mod" : "the Mod is off (M)");
    ImGui::PopFont();
    int remove = -1;
    const float add_h = selected() ? ImGui::GetFrameHeightWithSpacing() + 4 : 0.0f;
    if (ImGui::BeginChild("entities", {0, -add_h})) {
        if (edits.empty())
            ImGui::TextWrapped("Nothing in the Scene yet. Select a model, then give it a name, move, rotate or scale it (W E R), or hide it (Del).");
        const float row_h = ImGui::GetTextLineHeight() + 8;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2});
        for (size_t k = 0; k < edits.size(); k++) {
            const nico::Edit& e = edits[k];
            const std::string id = strf("0x%06X", e.id);
            if (!filter.empty() && lower(e.name).find(filter) == std::string::npos && lower(id).find(filter) == std::string::npos) continue;
            // (the copy it is to, or the first of the model, in the frame in hand)
            int in_frame = -1;
            for (size_t i = 0; i < base_.models.size() && in_frame < 0; i++)
                if (base_.models[i].id == e.id && (!e.one() || (i < edits_.own().size() && edits_.own()[i] == int(k)))) in_frame = int(i);
            const bool is = in_frame >= 0 && opt_.selected == in_frame && e.one() == edits_.one_copy();
            ImGui::PushID(int(k));
            if (ImGui::Selectable("##row", is, ImGuiSelectableFlags_None, {0, row_h}) && in_frame >= 0) {
                if (e.one() != edits_.one_copy()) run(viewer::Cmd::OneCopy);   // (the Inspector shows this edit)
                nico::Pick pick;
                pick.view = int(base_.models[size_t(in_frame)].view);
                pick.model = in_frame;
                select(pick);
            }
            if (in_frame < 0) ImGui::SetItemTooltip("Not in this frame");
            if (ImGui::BeginPopupContextItem("entity")) {
                if (ImGui::MenuItem("Rename", nullptr, false, in_frame >= 0)) {
                    if (e.one() != edits_.one_copy()) run(viewer::Cmd::OneCopy);
                    nico::Pick pick;
                    pick.view = int(base_.models[size_t(in_frame)].view);
                    pick.model = in_frame;
                    select(pick);
                    name_focus_ = show_inspector_ = true;
                }
                if (ImGui::MenuItem("As the game has it")) remove = int(k);
                ImGui::EndPopup();
            }
            // The row drawn over it: a mark, its name (or its model's id), what it is to, what it changes
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImU32 ink = is ? IM_COL32_WHITE : in_frame < 0 ? IM_COL32(0x7C, 0x83, 0x8E, 255) : c.text;
            const float fs = ImGui::GetFontSize(), mid = (a.y + b.y) / 2;
            ui::icon(draw, ui::Icon::Cube, {a.x + 10 + fs * 0.4f, mid}, fs * 0.85f, e.hidden ? c.dim : is ? IM_COL32_WHITE : c.accent);
            const bool named = !e.name.empty();
            if (!named) ImGui::PushFont(editor_.mono(), 0.0f);
            const std::string title = named ? e.name : id;
            const float tx = a.x + 18 + fs;
            draw->AddText({tx, mid - ImGui::GetFontSize() / 2}, ink, title.c_str());
            float after = tx + ImGui::CalcTextSize(title.c_str()).x + 8;
            if (!named) ImGui::PopFont();
            ImGui::PushFont(nullptr, ui::em(0.85f));
            const ImU32 dim = is ? IM_COL32(255, 255, 255, 190) : c.dim;
            const std::string to = named ? id + (e.one() ? "  ·  this copy" : "  ·  every copy") : e.one() ? "this copy" : "every copy";
            draw->AddText({after, mid - ImGui::GetFontSize() / 2}, dim, to.c_str());
            std::string does;
            for (const auto& [on, word] : {std::pair<bool, const char*>{e.hidden, "hidden"}, {e.moved(), "moved"}, {e.turned(), "rotated"}, {e.scaled(), "scaled"}})
                if (on) does += std::string(does.empty() ? "" : " · ") + word;
            if (does.empty()) does = "named";
            const float dw = ImGui::CalcTextSize(does.c_str()).x;
            after += ImGui::CalcTextSize(to.c_str()).x + 12;
            if (b.x - dw - 8 > after) draw->AddText({b.x - dw - 8, mid - ImGui::GetFontSize() / 2}, dim, does.c_str());
            ImGui::PopFont();
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    // (the selected model, there with no change yet: named, it is an Entity)
    if (const nico::Model* m = selected()) {
        const nico::Edit* e = edits_.one_copy() ? edits_.own_edit() : edits_.mod().find(nico::Which(m->id));
        ImGui::BeginDisabled(e != nullptr);
        if (ImGui::Button(e ? "The selected model is in the Scene" : "Add the selected model to the Scene", {-FLT_MIN, 0}))
            edits_.name_selected(strf("Model %06X", m->id)), name_focus_ = show_inspector_ = true;
        ImGui::EndDisabled();
    }
    if (remove >= 0) {
        const nico::Which it = edits_.mod().edits()[size_t(remove)];   // (a copy: the edit goes)
        edits_.restore(it);
    }
    ImGui::End();
}

// Every model of the frame, by its viewport (with its name in the Scene,
// when it has one); a click selects it (as a click on it in the picture),
// and one selected in the picture is gone to here
void Viewer::draw_frame_models() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Frame", &show_frame_)) return ImGui::End();
    if (panel_waits()) return ImGui::End();
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by id (hex)", entity_filter_, sizeof(entity_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    const std::vector<nico::EntityGroup> groups = nico::entity_groups(base_, entity_filter_);
    size_t listed = 0;
    for (const nico::EntityGroup& g : groups) listed += g.models.size();
    ImGui::PushFont(nullptr, ui::em(0.85f));
    if (listed == base_.models.size()) ImGui::TextDisabled("%zu models in %zu viewports", listed, groups.size());
    else ImGui::TextDisabled("%zu of %zu models, in %zu viewports", listed, base_.models.size(), groups.size());
    ImGui::PopFont();
    // (the selection changed in the picture: its viewport opens and the list goes to it)
    const int go_to = opt_.selected != listed_ ? opt_.selected : -1;
    listed_ = opt_.selected;
    if (ImGui::BeginChild("models")) {
        const float row_h = ImGui::GetTextLineHeight() + 8;
        for (const nico::EntityGroup& g : groups) {
            const nico::View& v = base_.views[g.view];
            const char* role = v.role == nico::View::Role::World       ? "world"
                               : v.role == nico::View::Role::WithWorld ? "with the world"
                               : v.role == nico::View::Role::Backdrop  ? "far away"
                                                                       : "HUD";
            bool here = false;
            for (uint32_t i : g.models) here |= int(i) == go_to;
            if (here) ImGui::SetNextItemOpen(true);
            else ImGui::SetNextItemOpen(v.role == nico::View::Role::World, ImGuiCond_Once);
            ImGui::PushID(int(g.view));
            ImGui::PushFont(editor_.bold(), 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
            const bool open = ImGui::TreeNodeEx("view", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding, "Viewport %u  ·  %s", g.view, role);
            ImGui::PopStyleColor();
            ImGui::PopFont();
            {   // (how many, at the right end of the line)
                const std::string n = strf("%zu", g.models.size());
                const ImVec2 end = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddText({end.x - ImGui::CalcTextSize(n.c_str()).x - 8, ImGui::GetItemRectMin().y + ImGui::GetStyle().FramePadding.y},
                                                    c.dim, n.c_str());
            }
            if (open) {
                ImGuiListClipper clipper;
                clipper.Begin(int(g.models.size()), row_h + 2);
                int at = -1;
                for (size_t k = 0; k < g.models.size(); k++)
                    if (int(g.models[k]) == go_to) at = int(k);
                if (at >= 0) clipper.IncludeItemByIndex(at);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2});
                ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0, 0.5f});
                while (clipper.Step()) {
                    for (int k = clipper.DisplayStart; k < clipper.DisplayEnd; k++) {
                        const uint32_t i = g.models[size_t(k)];
                        const nico::Model& m = base_.models[i];
                        const bool hidden = edits_.on() && i < seen_.models.size() && seen_.models[i].hidden;
                        const bool is = opt_.selected == int(i);
                        ImGui::PushID(int(i));
                        if (ImGui::Selectable("##row", is, ImGuiSelectableFlags_None, {0, row_h})) {
                            nico::Pick pick;
                            pick.view = int(m.view);
                            pick.model = int(i);
                            select(pick);
                            listed_ = opt_.selected;   // (picked here: no need to go to it)
                        }
                        if (int(i) == go_to) ImGui::SetScrollHereY(0.3f);
                        // The row drawn over it: a mark, the id in even letters, polygons at the right
                        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                        ImDrawList* draw = ImGui::GetWindowDrawList();
                        const ImU32 ink = is ? IM_COL32_WHITE : hidden ? IM_COL32(0x7C, 0x83, 0x8E, 255) : c.mid;
                        const float fs = ImGui::GetFontSize();
                        ui::icon(draw, ui::Icon::Cube, {a.x + 10 + fs * 0.4f, (a.y + b.y) / 2}, fs * 0.85f, ink);
                        // (its name in the Scene: this copy's, or every copy's)
                        std::string named;
                        if (i < edits_.own().size() && edits_.own()[i] >= 0 && size_t(edits_.own()[i]) < edits_.mod().edits().size()) named = edits_.mod().edits()[size_t(edits_.own()[i])].name;
                        if (const nico::Edit* all = named.empty() ? edits_.mod().find(m.id) : nullptr) named = all->name;
                        const bool plain = named.empty();
                        if (plain) ImGui::PushFont(editor_.mono(), 0.0f);
                        const std::string name = plain ? nico::entity_name(m) : named;
                        const float tx = a.x + 18 + fs, ty = (a.y + b.y - ImGui::GetFontSize()) / 2;
                        draw->AddText({tx, ty}, ink, name.c_str());
                        const float tw = ImGui::CalcTextSize(name.c_str()).x;
                        if (hidden) draw->AddLine({tx, (a.y + b.y) / 2}, {tx + tw, (a.y + b.y) / 2}, ink);
                        if (plain) ImGui::PopFont();
                        else {   // (and its id after it, dim)
                            ImGui::PushFont(editor_.mono(), ui::em(0.85f));
                            draw->AddText({tx + tw + 8, (a.y + b.y - ImGui::GetFontSize()) / 2}, c.dim, nico::entity_name(m).c_str());
                            ImGui::PopFont();
                        }
                        const std::string note = hidden ? std::string("hidden") : strf("%u pol.", m.polygons);
                        ImGui::PushFont(nullptr, ui::em(0.85f));
                        draw->AddText({b.x - ImGui::CalcTextSize(note.c_str()).x - 8, (a.y + b.y - ImGui::GetFontSize()) / 2}, is ? IM_COL32(255, 255, 255, 200) : c.dim,
                                      note.c_str());
                        ImGui::PopFont();
                        ImGui::PopID();
                    }
                }
                ImGui::PopStyleVar(2);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

// What the running game has placed in its world by itself, from a table of
// its own (Sega Rally 2's course objects: spectators, cameramen, cones,
// signs...), as its memory has it in the frame held: what it is, the point of
// the track it goes with, where it is in the game's own numbers, and whether
// it is in the scene now (the game puts one there only near its camera)
void Viewer::draw_objects() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Objects", &show_objects_)) return ImGui::End();
    if (panel_waits()) return ImGui::End();
    if (!session_.started() || !session_.seen()) {
        ImGui::TextWrapped("The objects a game places by itself are read from its memory: run the game (F5) and hold it.");
        return ImGui::End();
    }
    if (session_.playing()) {
        ImGui::TextDisabled("Read again when the game is held (F5).");
    }
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by kind", objects_filter_, sizeof(objects_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    auto lower = [](std::string t) {
        for (char& ch : t) ch = char(tolower((unsigned char)ch));
        return t;
    };
    const std::string want = lower(objects_filter_);
    std::vector<size_t> rows;
    size_t shown = 0;
    std::set<std::string> kinds;
    for (size_t i = 0; i < objects_.size(); i++) {
        kinds.insert(objects_[i].kind);
        if (!want.empty() && lower(objects_[i].kind).find(want) == std::string::npos) continue;
        rows.push_back(i);
        shown += objects_[i].shown;
    }
    ImGui::PushFont(nullptr, ui::em(0.85f));
    if (objects_.empty()) ImGui::TextDisabled("None: the game has placed nothing, or keeps no table the engine reads");
    else if (rows.size() == objects_.size()) ImGui::TextDisabled("%zu objects of %zu kinds, %zu in the scene now", rows.size(), kinds.size(), shown);
    else ImGui::TextDisabled("%zu of %zu objects, %zu in the scene now", rows.size(), objects_.size(), shown);
    ImGui::PopFont();
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit |
                                  ImGuiTableFlags_BordersInnerV;
    if (!rows.empty() && ImGui::BeginTable("objects", 7, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#");
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Track");
        ImGui::TableSetupColumn("X");
        ImGui::TableSetupColumn("Y");
        ImGui::TableSetupColumn("Z");
        ImGui::TableSetupColumn("Now");
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(int(rows.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                const size_t i = rows[size_t(r)];
                const nico::WorldObject& p = objects_[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(int(i));
                if (ImGui::Selectable("##pick", object_picked_ == int(i), ImGuiSelectableFlags_SpanAllColumns))
                    object_picked_ = object_picked_ == int(i) ? -1 : int(i);
                ImGui::PopID();
                ImGui::SameLine(0, 0);
                ImGui::TextDisabled("%zu", i);
                ImGui::TableNextColumn();
                ImGui::PushFont(editor_.mono(), 0.0f);
                ImGui::TextUnformatted(p.kind.c_str());
                ImGui::PopFont();
                ImGui::TableNextColumn();
                if (p.track < 0) ImGui::TextDisabled("always");
                else ImGui::Text("%d", p.track);
                for (float v : p.place) {
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f", v);
                }
                ImGui::TableNextColumn();
                if (p.off) ImGui::TextDisabled("not drawn");
                else if (p.shown) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.accent), "in scene");
                else ImGui::TextDisabled("away");
            }
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

// Game > Write a report of this frame: what the running game's frame held
// was made from (nico::Live::report: its tables, its scene graph) and where
// its models are (model_log.h), to reports/<game>_<frame>.txt beside the
// program, for finding out how the game lays out its world
void Viewer::write_report() {
    if (!session_.started() || session_.playing()) return;
    std::string text = session_.running()->report();
    if (text.empty()) return say(strf("%s has nothing to report", game_->name), true);
    text += "\n" + nico::model_log_head() + nico::model_log(base_, {});
    const std::string folder = exe_folder() + "reports";
    CreateDirectoryA(folder.c_str(), nullptr);
    const std::string path = folder + "\\" + game_->id + "_" + std::to_string(base_.number) + ".txt";
    FILE* f = fopen(path.c_str(), "wb");
    const bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f) fclose(f);
    if (!ok) return say("The report cannot be written to " + path, true);
    say(strf("Report of frame %llu written to %s (%zu KB)", (unsigned long long)base_.number, path.c_str(), text.size() / 1024));
}
