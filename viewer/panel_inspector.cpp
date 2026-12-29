// The editor's Inspector: the selected model as an Entity, by Components
// (name, Transform, Visible, Model, its textures)
#include "viewer.h"

// The selected model as an Entity: its name (one typed puts it in the
// Scene), where its edits go (this copy or every one), and its Components:
// Transform (moved, rotated, scaled: dragged or typed), Visible, and Model
// (what it is, where it is in the frame, its textures with pictures)
void Viewer::draw_inspector() {
    const Editor::Colors& c = Editor::colors();
    if (name_focus_) ImGui::SetNextWindowFocus();   // (its tab to the front: the name field takes the keys)
    if (!ImGui::Begin("Inspector", &show_inspector_)) return ImGui::End();
    if (panel_waits()) return ImGui::End();
    if (session_.started() && base_.instances && ImGui::Button("Inspect geometry  F8")) {
        toggle_inspection();
        return ImGui::End();
    }
    const nico::Model* m = selected();
    if (!m) {
        field_moving_ = naming_ = name_focus_ = false;
        ImGui::Spacing();
        ImGui::TextDisabled("Nothing selected");
        ImGui::TextWrapped("Click a model in the picture, or one in the Scene or the Frame, to see what it is and change it.");
        return ImGui::End();
    }
    const nico::View& v = base_.views[m->view];
    const size_t n = edits_.copies(m->id);
    // The edit the fields show: the one being made, or else the one C says
    // a new change goes to
    const nico::Edit* e = field_moving_ ? edits_.mod().find(field_which_) : edits_.one_copy() ? edits_.own_edit() : edits_.mod().find(nico::Which(m->id));

    ui::caption("Entity");
    if (!naming_) snprintf(name_, sizeof(name_), "%s", e ? e->name.c_str() : "");
    ImGui::PushFont(editor_.bold(), ui::em(1.15f));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (name_focus_) ImGui::SetKeyboardFocusHere(), name_focus_ = false;
    // (a field at rest, framed: it is there to be typed in; typed in, framed
    // in the accent, with a line under it, so it is plain that the keys go
    // to it)
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, naming_ ? c.accent : c.line);
    ImGui::InputTextWithHint("##name", "Name it", name_, sizeof(name_));
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    naming_ = ImGui::IsItemActive();
    const bool named = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::PopFont();
    ImGui::SetItemTooltip("A name puts it in the Scene, changed or not (Enter keeps it)");
    if (named) edits_.name_selected(name_), scene_dirty_ = true;
    if (naming_) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.accent), "Type its name: Enter keeps it, Esc leaves it as it was");
    ImGui::PushFont(editor_.mono(), 0.0f);
    ImGui::TextUnformatted(nico::entity_name(*m).c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    ui::pill(m->id < 0x100000 ? "polygon RAM" : "VROM", c.raised, c.mid);
    ImGui::SameLine();
    ImGui::TextDisabled("%u polygons  ·  %zu in the frame", m->polygons, n);
    ImGui::Spacing();
    {
        const std::string every = n > 1 ? strf("Every copy (%zu)", n) : "Every copy";
        const char* const scopes[] = {"This copy", every.c_str()};
        int scope = edits_.one_copy() ? 0 : 1;
        if (ui::segmented("scope", scopes, 2, &scope, ImGui::GetContentRegionAvail().x, c.select, IM_COL32_WHITE) && (scope == 0) != edits_.one_copy()) run(viewer::Cmd::OneCopy);
        ImGui::SetItemTooltip("C: what an edit is to");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::heading(editor_.bold(), "Transform", "Reset")) edits_.restore_selected(), scene_dirty_ = true;
    draw_transform(e);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    bool hidden = false;
    for (const nico::Edit* any : {edits_.own_edit(), edits_.mod().find(nico::Which(m->id))}) hidden |= any && any->hidden;
    bool visible = !hidden;
    ImGui::PushFont(editor_.bold(), 0.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Visible");
    ImGui::PopFont();
    ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 2.25f);
    if (ui::toggle("##visible", &visible)) edits_.hide_selected(), scene_dirty_ = true;
    ImGui::SetItemTooltip("Del: hidden, nothing of it drawn (its red lines can still be clicked)");
    if (!edits_.on()) ImGui::TextColored({1.0f, 0.45f, 0.38f, 1.0f}, "The Mod is off (M): the frame as the game makes it");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ui::heading(editor_.bold(), "Model");
    ImGui::TextDisabled("As the game has it: %.1f m across", bounds_.radius * 2);
    if (ImGui::BeginTable("where", 2, ImGuiTableFlags_SizingStretchSame)) {
        auto row = [&](const char* name, const std::string& value, bool mono = false) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            if (mono) ImGui::PushFont(editor_.mono(), 0.0f);
            ImGui::TextUnformatted(value.c_str());
            if (mono) ImGui::PopFont();
        };
        const char* role = v.role == nico::View::Role::World       ? "world"
                           : v.role == nico::View::Role::WithWorld ? "with the world"
                           : v.role == nico::View::Role::Backdrop  ? "far away"
                                                                   : "HUD";
        row("Viewport", strf("%u  ·  %s", m->view, role));
        row("Priority", strf("%d", v.layer));
        row("Vertices", strf("%u", bounds_.vertices));
        row("Instance", strf("%08X", m->key), true);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::heading(editor_.bold(), textures_.empty() ? "No textures" : strf("Textures (%zu)", textures_.size()).c_str(),
                    textures_.empty() ? nullptr : "Save them"))
        export_textures();
    // Their pictures, made again when the selection's textures are others
    bool same = thumbs_of_.size() == textures_.size();
    for (size_t i = 0; same && i < textures_.size(); i++) same = thumbs_of_[i] == textures_[i].hash;
    if (!same) {
        editor_.drop_pictures();
        thumbs_.clear();
        thumbs_of_.clear();
        for (const nico::real3d::TextureUse& t : textures_) {
            thumbs_.push_back(thumbs_.size() < 64 ? editor_.picture(t.rgba.data(), t.word.w, t.word.h) : ImTextureRef());
            thumbs_of_.push_back(t.hash);
        }
    }
    const float thumb = ImGui::GetFontSize() * 3.2f;
    for (size_t i = 0; i < textures_.size(); i++) {
        const nico::real3d::TextureUse& t = textures_[i];
        ImGui::PushID(int(i));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float card_w = ImGui::GetContentRegionAvail().x, pad = 8, card_h = thumb + 2 * pad;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(at, {at.x + card_w, at.y + card_h}, c.field, 8);
        draw->AddRect(at, {at.x + card_w, at.y + card_h}, c.line, 8);
        {   // (its picture, its shape kept, over squares that show what is see-through)
            const ImVec2 p{at.x + pad, at.y + pad};
            const float cell = thumb / 6;
            for (int yy = 0; yy < 6; yy++)
                for (int xx = 0; xx < 6; xx++)
                    draw->AddRectFilled({p.x + float(xx) * cell, p.y + float(yy) * cell}, {p.x + float(xx + 1) * cell, p.y + float(yy + 1) * cell},
                                        (xx + yy) & 1 ? IM_COL32(0x60, 0x60, 0x60, 255) : IM_COL32(0x90, 0x90, 0x90, 255));
            const float tw = float(std::max(1, int(t.word.w))), th = float(std::max(1, int(t.word.h)));
            const float dw = tw >= th ? thumb : thumb * tw / th, dh = th >= tw ? thumb : thumb * th / tw;
            const ImVec2 q{p.x + (thumb - dw) / 2, p.y + (thumb - dh) / 2};
            if (i < thumbs_.size() && thumbs_[i]._TexData) draw->AddImage(thumbs_[i], q, {q.x + dw, q.y + dh});
            draw->AddRect(p, {p.x + thumb, p.y + thumb}, c.line, 4);
        }
        const float tx = at.x + 2 * pad + thumb;
        ImGui::SetCursorScreenPos({tx, at.y + pad - 2});
        ImGui::BeginGroup();
        ImGui::PushFont(editor_.mono(), ui::em(0.9f));
        ImGui::TextUnformatted(nico::real3d::texture_file_name(t.hash).c_str());
        ImGui::PopFont();
        ImGui::PushFont(nullptr, ui::em(0.85f));
        ImGui::TextDisabled("%d × %d  ·  format %u  ·  %u triangles", t.word.w, t.word.h, t.word.format, t.triangles);
        if (t.in_pack) ui::pill("in the pack", IM_COL32(0x1F, 0x33, 0x26, 255), IM_COL32(0x78, 0xD8, 0x90, 255));
        ImGui::PopFont();
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({card_w, card_h});
        ImGui::PopID();
    }

    ImGui::Spacing();
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
    ImGui::BeginDisabled(!in_world(*m));
    if (ImGui::Button("Go to it (F)", {half, 0})) focus();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("As the game has it", {half, 0})) edits_.restore_selected(), scene_dirty_ = true;
    ImGui::End();
}

// The Transform's fields: where it is moved to (along the model's axes as
// the game has them), rotated and scaled (about its own). A drag, or what is
// typed, is one change
void Viewer::draw_transform(const nico::Edit* e) {
    nico::Edit now = e ? *e : nico::Edit{};
    struct Row {
        const char* name;
        float* values;
        float speed;
        const char* format;
        const char* tip;
    };
    const Row rows[3] = {{"Position", now.move, 0.01f, "%.2f", "Metres along the model's %s axis as the game has it: drag, or double-click to type"},
                         {"Rotation", now.turn, 0.5f, "%.1f°", "Degrees about its own %s axis (z first, then x, then y): drag, or double-click to type"},
                         {"Scale", now.scale, 0.005f, "%.3f", "Times its size along its own %s axis: drag, or double-click to type"}};
    static const char* const axes[] = {"X", "Y", "Z"};
    const ImU32 tags[] = {IM_COL32(0xE5, 0x53, 0x4B, 255), IM_COL32(0x57, 0xAB, 0x5A, 255), IM_COL32(0x53, 0x9B, 0xF5, 255)};
    const float label_w = ui::em(4.8f), gap = ImGui::GetStyle().ItemSpacing.x * 0.75f;
    const float field_w = std::max(ui::em(2.5f), (ImGui::GetContentRegionAvail().x - label_w - 2 * gap) / 3);
    bool changed = false;
    for (int r = 0; r < 3; r++) {
        ImGui::PushID(r);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", rows[r].name);
        for (int i = 0; i < 3; i++) {
            if (i == 0) ImGui::SameLine(label_w);
            else ImGui::SameLine(0, gap);
            ImGui::PushID(i);
            changed |= ui::axis_field("##v", axes[i], tags[i], field_w, &rows[r].values[i], rows[r].speed, rows[r].format);
            ImGui::SetItemTooltip(rows[r].tip, axes[i]);
            if (ImGui::IsItemActivated() && !field_moving_) {
                edits_.end_move();
                field_moving_ = edits_.begin_transform(field_which_);
            }
            if (ImGui::IsItemDeactivated() && field_moving_) {
                field_moving_ = false;
                edits_.end_transform(field_which_);
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    if (changed && field_moving_) {
        edits_.place(field_which_, now.move, now.turn, now.scale);
        measure();
        scene_dirty_ = true;
    }
}
