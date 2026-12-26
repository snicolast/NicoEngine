// What is drawn over the picture itself: the card of the game's controls
// and the guns' sights while a game plays, where the Objects are, and the
// gizmo on the selected model
#include "viewer.h"

#include "image_io.h"
#include "imgui_internal.h"

namespace {

// The picture's layout (nico::Layout, the gizmo) is in the main window's
// own pixels, ImGui's in the desktop's: panels can be taken out of the
// window, onto another monitor (multi-viewport). What is drawn on a list of
// the main window while one of these lives is moved by where the window is
struct InWindowPixels {
    ImDrawList* draw;
    int first;
    explicit InWindowPixels(ImDrawList* list) : draw(list), first(list->VtxBuffer.Size) {}
    ~InWindowPixels() {
        const ImVec2 origin = ImGui::GetMainViewport()->Pos;
        if (origin.x != 0 || origin.y != 0) ImGui::ShadeVertsTransformPos(draw, first, draw->VtxBuffer.Size, {0, 0}, 1, 0, origin);
    }
};

// The pointer in the main window's own pixels
ImVec2 pointer_in_window() {
    const ImVec2 at = ImGui::GetIO().MousePos, origin = ImGui::GetMainViewport()->Pos;
    return {at.x - origin.x, at.y - origin.y};
}

}   // namespace

// While the game plays (Tab: on or off): a card in the corner with what its
// keys are, the pads plugged in and the viewer's own keys. It takes nothing:
// no click, no key and no wheel is ImGui's (the game reads the devices
// itself, and a click on the card is the game's as anywhere else)
void Viewer::draw_card() {
    if (!session_.started()) return;
    const Editor::Colors& c = Editor::colors();
    const ImVec4 accent = ImGui::ColorConvertU32ToFloat4(c.accent), dim = ImGui::ColorConvertU32ToFloat4(c.dim),
                 good = ImVec4(0.47f, 0.85f, 0.56f, 1), warn = ImVec4(1.0f, 0.44f, 0.38f, 1);
    const float margin = ui::em(0.8f);
    // (in the picture's corner: the window's, or the editor's hole where the game plays in it)
    const bool hole = playing_in_editor() && area_[2] >= 1;
    ImGui::SetNextWindowPos({ImGui::GetMainViewport()->Pos.x + (hole ? area_[0] : 0.0f) + margin, ImGui::GetMainViewport()->Pos.y + (hole ? area_[1] : 0.0f) + margin});
    ImGui::SetNextWindowBgAlpha(0.78f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::em(0.9f), ui::em(0.7f)});
    if (ImGui::Begin("##game card", nullptr, flags)) {
        auto heading = [&](const char* text) {
            ImGui::Spacing();
            ImGui::PushFont(editor_.bold(), 0.0f);
            ImGui::TextColored(accent, "%s", text);
            ImGui::PopFont();
        };
        ImGui::PushFont(editor_.bold(), 0.0f);
        ImGui::TextColored(accent, "%s", game_->name);
        ImGui::PopFont();
        ImGui::SameLine();
        const bool player = viewer::PROGRAM.player;   // (the game's own program: no word of the engine)
        ImGui::TextColored(dim, player ? "Tab: this card" : "running in the engine");
        if (!session_.seen()) ImGui::TextColored(good, "Starting: its power-on tests go by unseen...");
        heading("THE CABINET'S CONTROLS");
        for (const std::string& keys : session_.running()->keys()) ImGui::TextUnformatted(keys.c_str());
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (const nico::Pad& pad = devices_.pad(i); pad.connected) ImGui::TextColored(good, "Pad %d: %s", i + 1, pad.name.c_str());
        heading(player ? "THE PROGRAM'S KEYS" : "THE ENGINE'S KEYS");
        if (!edits_.mod().empty())
            ImGui::TextColored(edits_.on() ? good : warn, "%s",
                               edits_.on() ? strf("M: Mod on, %zu edits", edits_.mod().edits().size()).c_str() : "M: Mod off, the game as it is");
        ImGui::TextUnformatted(player ? "Esc: pause, and the way out (pad: both sticks pressed)" : "F5, Esc: hold the game (then the editor has its frame)");
        ImGui::TextUnformatted(player ? "F1: options" : "F1: options (pad: both sticks pressed)");
        ImGui::TextUnformatted(width_line().c_str());
        if (has_pack_)
            ImGui::TextUnformatted(pack_ == nico::PackUse::all() ? "T: pack on, its textures, sharp letters and HUD"
                                   : pack_ == nico::PackUse{}    ? "T: pack off, the picture as the arcade's"
                                   : pack_.textures              ? "T: pack, its textures only (F1 has both)"
                                                                 : "T: pack, its letters and HUD only (F1 has both)");
        ImGui::TextColored(dim, player ? "F11: full screen   F12: shot" : "Tab: this card   F11: full screen   F12: shot");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// The pause menu (pause_menu.h) in the middle of the window, the picture
// darkened behind it: three rows, the chosen one lit. A click takes one
void Viewer::draw_pause() {
    using viewer::PauseMenu;
    const Editor::Colors& c = Editor::colors();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::GetBackgroundDrawList()->AddRectFilled(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y}, IM_COL32(0, 0, 0, 120));
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::em(1.4f), ui::em(1.2f)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0x1A, 0x1C, 0x20, 246));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize;
    int taken = -1;
    if (ImGui::Begin("##pause", nullptr, flags)) {
        ImGui::PushFont(editor_.bold(), ui::em(1.35f));
        ImGui::TextUnformatted(viewer::PROGRAM.name);
        ImGui::PopFont();
        ImGui::TextDisabled("Paused");
        ImGui::Dummy({0, ui::em(0.3f)});
        static constexpr const char* NAMES[PauseMenu::ROWS] = {"Continue", "Options", "Exit the game"};
        const ImVec2 mouse = ImGui::GetIO().MouseDelta;
        for (int i = 0; i < PauseMenu::ROWS; i++) {
            ImGui::PushID(i);
            const float w = ui::em(16), h = ui::em(2.3f);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("row", {w, h})) taken = i;
            // (the pointer chooses as it moves: still, the row the keys chose stays)
            if (ImGui::IsItemHovered() && (mouse.x != 0 || mouse.y != 0)) pause_.point(i);
            const bool is = i == pause_.row();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(at, {at.x + w, at.y + h}, is ? c.accent : c.raised, 8);
            const ImVec2 size = ImGui::CalcTextSize(NAMES[i]);
            draw->AddText({at.x + (w - size.x) / 2, at.y + (h - size.y) / 2}, is ? c.accent_ink : c.text, NAMES[i]);
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (taken >= 0) pause_does(pause_.take(taken));
}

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
// The players' own sight pictures, as The Lost World has them:
// crosshair.png (player 1, and player 2 without one of their own) and
// crosshair_p2.png, in the game's folder or else beside the program.
// Looked for again about once a second: one dropped there is taken at once
void Viewer::load_sight_pictures() {
    if (--sight_check_ > 0) return;
    sight_check_ = 60;
    auto written = [](const std::string& path) -> uint64_t {
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return 0;
        return (uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ a.nFileSizeLow;
    };
    const std::string folders[2] = {session_.dir().empty() ? std::string() : session_.dir() + "\\", exe_folder()};
    for (int p = 0; p < 2; p++) {
        SightPicture& sp = sight_pictures_[p];
        std::string path;
        uint64_t when = 0;
        for (const char* name : {p ? "crosshair_p2.png" : "crosshair.png", p ? "crosshair.png" : nullptr}) {
            for (const std::string& folder : folders)
                if (name && !when && (when = written(folder + name)) != 0) path = folder + name;
        }
        if (path == sp.path && when == sp.written) continue;
        if (sp.picture._TexData) editor_.drop_picture(sp.picture);
        sp = SightPicture{path, when};
        std::vector<uint8_t> rgba;
        if (!path.empty() && png_load(path, sp.w, sp.h, rgba) && sp.w > 0 && sp.h > 0) {
            sp.picture = editor_.kept_picture(rgba.data(), sp.w, sp.h);
            printf("[video] player %d sight: %s, %dx%d\n", p + 1, path.c_str(), sp.w, sp.h);
        } else if (!path.empty()) {
            say("Cannot read " + path + " as a PNG picture", true);
        }
    }
}

bool Viewer::draw_sights() {
    if (!session_.started()) return false;
    const std::vector<nico::Sight> sights = session_.running()->sights();
    if (sights.empty()) return false;
    if (sights[0].look == nico::Sight::Picture) load_sight_pictures();
    const nico::Layout lay = layout();
    const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = base_.screen_h;
    if (lay.scale <= 0 || screen_w <= 0 || screen_h <= 0) return false;
    ImDrawList* draw = ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
    const InWindowPixels moved(draw);
    for (const nico::Sight& s : sights) {
        const ImVec2 at{lay.ox + (s.x * screen_w + lay.game_x0) * lay.scale * lay.px_aspect, lay.oy + s.y * screen_h * lay.scale};
        // The player's own picture, centred on the gun: its pixels are those
        // of a 1080-line screen, so it keeps its size at any resolution
        const SightPicture& sp = sight_pictures_[s.player & 1];
        if (s.look == nico::Sight::Picture && sp.picture._TexData) {
            const float k = screen_h * lay.scale / 1080.0f, hw = 0.5f * float(sp.w) * k, hh = 0.5f * float(sp.h) * k;
            draw->AddImage(sp.picture, {at.x - hw, at.y - hh}, {at.x + hw, at.y + hh});
            continue;
        }
        const float r = std::max(4.0f, screen_h * lay.scale * (0.008f + 0.003f * float(s.size)));
        const float line = std::max(1.5f, r * 0.12f), edge = line + 2.0f;
        const ImU32 tint = s.player == 0 ? IM_COL32(255, 230, 40, 235) : IM_COL32(50, 230, 255, 235), dark = IM_COL32(0, 0, 0, 170);
        // (Picture without one: the ring and cross)
        const nico::Sight::Look look = s.look == nico::Sight::Picture ? nico::Sight::RingCross : s.look;
        const bool ring = look == nico::Sight::RingCross || look == nico::Sight::Ring;
        const bool cross = look == nico::Sight::RingCross || look == nico::Sight::Cross;
        // (each twice: dark and wider under, the tint over)
        for (int pass = 0; pass < 2; pass++) {
            const ImU32 c = pass ? tint : dark;
            const float w = pass ? line : edge;
            if (ring) draw->AddCircle(at, r * 0.7f, c, 32, w);
            if (cross) {
                const float in = look == nico::Sight::Cross ? r * 0.25f : r * 0.35f, out = r;
                draw->AddLine({at.x - out, at.y}, {at.x - in, at.y}, c, w);
                draw->AddLine({at.x + in, at.y}, {at.x + out, at.y}, c, w);
                draw->AddLine({at.x, at.y - out}, {at.x, at.y - in}, c, w);
                draw->AddLine({at.x, at.y + in}, {at.x, at.y + out}, c, w);
            }
            const float dot = look == nico::Sight::Dot ? r * 0.25f : line * 0.9f;
            if (look == nico::Sight::Dot || look == nico::Sight::RingCross || look == nico::Sight::Cross)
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
    ImDrawList* draw = ImGui::GetBackgroundDrawList(ImGui::GetMainViewport());
    draw->PushClipRect({scene_[0], scene_[1]}, {scene_[0] + scene_[2], scene_[1] + scene_[3]}, true);
    const InWindowPixels moved(draw);
    // (the hole and the pointer in the window's own pixels, as the layout)
    const ImVec2 origin = ImGui::GetMainViewport()->Pos, mouse = pointer_in_window();
    const float x = scene_[0] - origin.x, y = scene_[1] - origin.y, w = scene_[2], h = scene_[3];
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
        const float d = std::hypot(mouse.x - wx, mouse.y - wy);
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
            const ImVec2 mouse = pointer_in_window();
            nico::gizmo_drag(gizmo_start_, gizmo_held_, gizmo_at_[0], gizmo_at_[1], mouse.x, mouse.y, gizmo_from_, io.KeyCtrl, move, turn, scale);
            edits_.place(gizmo_which_, move, turn, scale);
            measure();
            scene_dirty_ = true;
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
    const ImVec2 mouse = pointer_in_window();
    if (gizmo_held_ < 0 && inside && !io.WantCaptureMouse && camera_.drag() == Drag::None)
        gizmo_hover_ = nico::gizmo_handle(gizmo_, mouse.x, mouse.y, ImGui::GetFontSize() * 0.5f);
    const int lit = gizmo_held_ >= 0 ? gizmo_held_ : gizmo_hover_;

    ImDrawList* draw = ImGui::GetBackgroundDrawList(ImGui::GetMainViewport());
    draw->PushClipRect({x, y}, {x + w, y + h}, true);
    const InWindowPixels moved(draw);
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
