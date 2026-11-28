// What is drawn over the picture itself: the guns' sights while a game
// plays, where the Objects are, and the gizmo on the selected model
#include "viewer.h"

// J: the game's own objects over the picture, where its world numbers put
// them (View::game_space): a dot each, bright for those in the scene now,
// dim for those away, ringed and named for the one picked in the Objects
// panel, named under the pointer. Only where a view of the world has those
// numbers (Sega Rally 2's), and the objects are a running game's
// The guns' sights of a game played with light guns, over its picture
// (nico::Live::sights): the game's own window draws them itself, the engine
// has none of its windows. Player 1's yellow, player 2's cyan, outlined dark
// to be seen on anything. true: some were drawn (and then the mouse's arrow
// is not, over the window)
bool Viewer::draw_sights() {
    if (!session_.started()) return false;
    const std::vector<nico::Sight> sights = session_.running()->sights();
    if (sights.empty()) return false;
    const nico::Layout lay = layout();
    const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = base_.screen_h;
    if (lay.scale <= 0 || screen_w <= 0 || screen_h <= 0) return false;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    for (const nico::Sight& s : sights) {
        const ImVec2 at{lay.ox + (s.x * screen_w + lay.game_x0) * lay.scale * lay.px_aspect, lay.oy + s.y * screen_h * lay.scale};
        const float r = std::max(4.0f, screen_h * lay.scale * (0.008f + 0.003f * float(s.size)));
        const float line = std::max(1.5f, r * 0.12f), edge = line + 2.0f;
        const ImU32 tint = s.player == 0 ? IM_COL32(255, 230, 40, 235) : IM_COL32(50, 230, 255, 235), dark = IM_COL32(0, 0, 0, 170);
        const bool ring = s.look == nico::Sight::RingCross || s.look == nico::Sight::Ring;
        const bool cross = s.look == nico::Sight::RingCross || s.look == nico::Sight::Cross;
        // (each twice: dark and wider under, the tint over)
        for (int pass = 0; pass < 2; pass++) {
            const ImU32 c = pass ? tint : dark;
            const float w = pass ? line : edge;
            if (ring) draw->AddCircle(at, r * 0.7f, c, 32, w);
            if (cross) {
                const float in = s.look == nico::Sight::Cross ? r * 0.25f : r * 0.35f, out = r;
                draw->AddLine({at.x - out, at.y}, {at.x - in, at.y}, c, w);
                draw->AddLine({at.x + in, at.y}, {at.x + out, at.y}, c, w);
                draw->AddLine({at.x, at.y - out}, {at.x, at.y - in}, c, w);
                draw->AddLine({at.x, at.y + in}, {at.x, at.y + out}, c, w);
            }
            const float dot = s.look == nico::Sight::Dot ? r * 0.25f : line * 0.9f;
            if (s.look == nico::Sight::Dot || s.look == nico::Sight::RingCross || s.look == nico::Sight::Cross)
                draw->AddCircleFilled(at, pass ? dot : dot + 1.5f, c, 16);
        }
    }
    return true;
}

void Viewer::draw_object_marks() {
    if (!object_marks_ || objects_.empty() || !session_.started() || session_.playing()) return;
    const nico::View* world = nullptr;
    for (const nico::View& v : seen_.views)
        if (v.game_space && v.role == nico::View::Role::World && opt_.shows(seen_, uint32_t(&v - seen_.views.data()))) {
            world = &v;
            break;
        }
    if (!world) return;
    const Editor::Colors& c = Editor::colors();
    const ImGuiIO& io = ImGui::GetIO();
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({x, y}, {x + w, y + h}, true);
    const nico::Layout lay = layout();
    const float r = std::max(2.5f, ImGui::GetFontSize() * 0.2f);
    int under = -1;
    float nearest = r * 2.5f;
    ImVec2 under_at, picked_at;
    bool picked_seen = false;
    for (size_t i = 0; i < objects_.size(); i++) {
        const nico::WorldObject& o = objects_[i];
        float p[3], wx, wy;
        if (!nico::from_game(*world, o.place, p) || !nico::to_window(seen_, *world, lay, p, wx, wy)) continue;
        if (wx < x - r || wy < y - r || wx > x + w + r || wy > y + h + r) continue;
        const ImU32 ink = o.off ? IM_COL32(0x7C, 0x83, 0x8E, 140) : o.shown ? c.accent : IM_COL32(0xE6, 0xE8, 0xEB, 170);
        draw->AddCircleFilled({wx, wy}, r, ink);
        draw->AddCircle({wx, wy}, r, IM_COL32(0, 0, 0, 160));
        if (int(i) == object_picked_) picked_seen = true, picked_at = {wx, wy};
        const float d = std::hypot(io.MousePos.x - wx, io.MousePos.y - wy);
        if (d < nearest && !io.WantCaptureMouse) nearest = d, under = int(i), under_at = {wx, wy};
    }
    auto name = [&](int i, ImVec2 at) {
        const std::string text = strf("%s  #%d", objects_[size_t(i)].kind.c_str(), i);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const ImVec2 from{at.x + r * 2, at.y - size.y / 2};
        draw->AddRectFilled({from.x - 4, from.y - 2}, {from.x + size.x + 4, from.y + size.y + 2}, IM_COL32(0x15, 0x17, 0x1C, 220), 3);
        draw->AddText(from, IM_COL32_WHITE, text.c_str());
    };
    if (picked_seen) {
        draw->AddCircle(picked_at, r * 2.2f, IM_COL32_WHITE, 0, 2);
        name(object_picked_, picked_at);
    }
    if (under >= 0 && under != object_picked_) name(under, under_at);
    draw->PopClipRect();
}

// The gizmo over the selected model, in the picture: arrows to move it (W),
// rings to rotate it (E), handles to scale it (R; the centre: all of it).
// The one under the pointer lights up; a click on it begins a drag (click),
// which goes on here until the button is let go: one change. Ctrl: in steps
void Viewer::draw_gizmo() {
    const nico::Model* m = selected();
    const ImGuiIO& io = ImGui::GetIO();
    if (gizmo_held_ >= 0) {
        if (!m || !io.MouseDown[0]) {
            gizmo_held_ = -1;
            edits_.end_transform(gizmo_which_);
        } else {
            float move[3], turn[3], scale[3];
            nico::gizmo_drag(gizmo_start_, gizmo_held_, gizmo_at_[0], gizmo_at_[1], io.MousePos.x, io.MousePos.y, gizmo_from_, io.KeyCtrl, move, turn, scale);
            edits_.place(gizmo_which_, move, turn, scale);
            measure();
            scene_dirty_ = panel_dirty_ = true;
        }
    }
    gizmo_ = nico::Gizmo{};
    gizmo_hover_ = -1;
    if (!m || !edits_.on() || edits_.bad()) return;
    if (size_t(opt_.selected) >= seen_.models.size() || !opt_.shows(seen_, seen_.models[size_t(opt_.selected)].view)) return;
    const nico::Edit* e = gizmo_held_ >= 0 ? edits_.mod().find(gizmo_which_) : edits_.one_copy() ? edits_.own_edit() : edits_.mod().find(nico::Which(m->id));
    gizmo_ = nico::gizmo_of(seen_, size_t(opt_.selected), e, tool_, layout(), ImGui::GetFontSize() * 6, pivot_);
    if (!gizmo_.shown) return;
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    const bool inside = io.MousePos.x >= x && io.MousePos.y >= y && io.MousePos.x < x + w && io.MousePos.y < y + h;
    if (gizmo_held_ < 0 && inside && !io.WantCaptureMouse && camera_.drag() == Drag::None && !menu_.is_open())
        gizmo_hover_ = nico::gizmo_handle(gizmo_, io.MousePos.x, io.MousePos.y, ImGui::GetFontSize() * 0.5f);
    const int lit = gizmo_held_ >= 0 ? gizmo_held_ : gizmo_hover_;

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({x, y}, {x + w, y + h}, true);
    const ImU32 colours[3] = {IM_COL32(0xE5, 0x53, 0x4B, 255), IM_COL32(0x57, 0xAB, 0x5A, 255), IM_COL32(0x53, 0x9B, 0xF5, 255)};
    const ImU32 lit_colour = Editor::colors().accent;
    const float thick = std::max(2.0f, ImGui::GetFontSize() * 0.16f), head = ImGui::GetFontSize() * 0.6f;
    const ImVec2 centre{gizmo_.centre[0], gizmo_.centre[1]};
    auto colour = [&](int i) {
        if (i == lit) return lit_colour;
        return gizmo_.usable[i] ? colours[i] : (colours[i] & 0x00FFFFFFu) | (80u << IM_COL32_A_SHIFT);
    };
    for (int i = 0; i < 3; i++) {
        const ImU32 col = colour(i);
        if (tool_ == nico::Tool::Turn) {
            const auto& ring = gizmo_.ring[i];
            for (size_t k = 1; k < ring.size(); k++) draw->AddLine({ring[k - 1][0], ring[k - 1][1]}, {ring[k][0], ring[k][1]}, col, i == lit ? thick * 1.5f : thick);
            continue;
        }
        const ImVec2 tip{gizmo_.tip[i][0], gizmo_.tip[i][1]};
        const float dx = tip.x - centre.x, dy = tip.y - centre.y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 1) continue;
        const ImVec2 along{dx / l, dy / l}, side{-dy / l, dx / l};
        if (tool_ == nico::Tool::Move) {
            const ImVec2 base{tip.x - along.x * head * 1.6f, tip.y - along.y * head * 1.6f};
            draw->AddLine(centre, base, col, i == lit ? thick * 1.5f : thick);
            draw->AddTriangleFilled(tip, {base.x + side.x * head * 0.6f, base.y + side.y * head * 0.6f}, {base.x - side.x * head * 0.6f, base.y - side.y * head * 0.6f}, col);
        } else {
            draw->AddLine(centre, tip, col, i == lit ? thick * 1.5f : thick);
            draw->AddRectFilled({tip.x - head * 0.55f, tip.y - head * 0.55f}, {tip.x + head * 0.55f, tip.y + head * 0.55f}, col, 2);
        }
    }
    if (tool_ == nico::Tool::Scale) {
        const float r = ImGui::GetFontSize() * 0.5f;
        draw->AddRectFilled({centre.x - r, centre.y - r}, {centre.x + r, centre.y + r}, lit == 3 ? lit_colour : IM_COL32(0xE6, 0xE8, 0xEB, 230), 3);
    } else {
        draw->AddCircleFilled(centre, ImGui::GetFontSize() * 0.22f, IM_COL32(0xE6, 0xE8, 0xEB, 230));
    }
    draw->PopClipRect();
    // (what it is now, beside the pointer while it is dragged)
    if (gizmo_held_ >= 0 && e) {
        static const char* const axis[] = {"X", "Y", "Z"};
        std::string what;
        if (tool_ == nico::Tool::Move) what = strf("%s  %.2f m", axis[gizmo_held_], e->move[gizmo_held_]);
        else if (tool_ == nico::Tool::Turn) what = strf("%.1f°, %.1f°, %.1f°", e->turn[0], e->turn[1], e->turn[2]);
        else if (gizmo_held_ == 3) what = strf("× %.2f, %.2f, %.2f", e->scale[0], e->scale[1], e->scale[2]);
        else what = strf("%s  × %.3f", axis[gizmo_held_], e->scale[gizmo_held_]);
        ImGui::SetTooltip("%s%s", what.c_str(), io.KeyCtrl ? "   (in steps)" : "");
    } else if (gizmo_hover_ >= 0) {
        ImGui::SetTooltip("%s", tool_ == nico::Tool::Turn ? "Drag to rotate (Ctrl: 15° steps)" : gizmo_hover_ == 3 ? "Drag to scale all of it (Ctrl: in steps)"
                                : tool_ == nico::Tool::Move ? "Drag to move (Ctrl: tenths of a metre)" : "Drag to scale (Ctrl: in steps)");
    }
}
