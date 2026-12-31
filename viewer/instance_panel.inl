// Geometry inspection in both the editor and the standalone player.
// This file is included only by viewer_main.cpp.
#include "../render/shadow_history.h"

// Separate wireframe of one object. It may be off camera or no longer in
// the game's draw list. Use its scaled axes, leaving out the translation.
static void draw_mesh_preview(const nico::Scenery::Object& object, float& yaw, float& pitch, ImU32 colour) {
    const ImVec2 size{(std::max)(1.f, ImGui::GetContentRegionAvail().x), ui::em(8)};
    ImGui::InvisibleButton("##orbit", size);
    if (!ImGui::IsItemVisible()) return;
    if (ImGui::IsItemActive()) {
        const auto delta = ImGui::GetIO().MouseDelta;
        yaw += delta.x * 0.012f;
        pitch = std::clamp(pitch + delta.y * 0.012f, -1.57f, 1.57f);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        if (ImGui::IsMouseDoubleClicked(0)) yaw = -0.55f, pitch = 0.32f;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Drag to rotate. Double-click to reset.\nLocal faces from the last observation, without materials.");
    }

    const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBg), ui::em(0.2f));
    const auto* m = object.world;
    auto axis = [&](const float* p, int k) {
        return double(m[k])*p[0] + double(m[3+k])*p[1] + double(m[6+k])*p[2];
    };
    const auto box = object.bounds();
    const double diameter = 2 * std::hypot(box.half[0], box.half[1], box.half[2]);
    if (!(diameter > 0)) return;
    const double scale = 0.94 * (std::min)(size.x, size.y) / diameter;
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    object.mesh->for_each_polygon([&](const NicoMeshCorner* p, int n) {
        ImVec2 points[4];
        for (int i = 0; i < n; ++i) {
            auto at = [&](int k) { return axis(p[i].pos, k) - (box.centre[k] - m[9+k]); };
            const double x = at(0), y = at(1), z = at(2);
            points[i] = {(a.x+b.x)*0.5f + float(scale * (cy*x + sy*z)),
                         (a.y+b.y)*0.5f - float(scale * (cp*y - sp*(cy*z - sy*x)))};
        }
        list->AddPolyline(points, n, colour, ImDrawFlags_Closed, 1.f);
    });
}

// Where what F8 has selected is, in the frame as the game made it. `last`:
// the game does not draw it now, and that is where it was seen last. false:
// nothing the camera can go to (nor with a Mod on, which may have moved it)
bool Viewer::inspected_at(nico::Bounds& at, bool* last) const {
    if (viewer::PROGRAM.player || (edits_.on() && !edits_.mod().empty())) return false;
    if (last) *last = false;
    if (inspect_.index >= 0 && size_t(inspect_.index) < base_.models.size()) {
        const auto& m = base_.models[size_t(inspect_.index)];
        at = nico::bounds_of(base_, m);
        return in_world(m) && at.vertices;
    }
    const auto* ids = base_.instances.get();
    const auto view = scenery_.world_view();
    if (!inspect_.current(base_) || ids->world != scenery_.world() || view >= base_.views.size()) return false;
    const auto* object = scenery_.find(inspect_.id);
    if (last) *last = true;
    return object && inspect_.last_site(*object, base_.views[view], at);
}

void Viewer::toggle_inspection() {
    if (inspect_.active) {
        const bool resume = inspect_.resume;
        // (how the picture was looked at before it: a game's own program has no other key for it)
        const nico::Options& was = inspect_.looks;
        opt_.mode = was.mode, opt_.culled = was.culled, opt_.overlays = was.overlays, opt_.behind = was.behind;
        inspect_ = {};
        if (viewer::PROGRAM.player) scenery_.clear();
        renderer_.mute_instances({});
        if (session_.started() && session_.playing() != resume) play();
        front_let_go_ = true;
    } else {
        inspect_.resume = session_.playing();
        inspect_.active = true;
        inspect_.looks = opt_;
        hold_game();
        pace_.stop();
        if (viewer::PROGRAM.player) scenery_.update(base_, look_.metre);
        inspect_.sync(base_);
        if (opt_.selected >= 0) inspect_.pick(base_, opt_.selected);
    }
    scene_dirty_ = true;
}

void Viewer::follow_inspection() {
    if (!session_.started()) return;
    if (session_.playing()) {
        hold_game();
        pace_.stop();
    } else {
        inspect_.leave_frame();
        play();
        front_let_go_ = true;
    }
    scene_dirty_ = true;
}

void Viewer::draw_instances() {
    using namespace nico::sun_history;
    auto& state = inspect_;
    const bool live = session_.playing();
    const auto* ids = base_.instances.get();
    const auto& gpu = renderer_.inspection();
    const auto* sun = gpu.shadow_history();
    // ImGui runs before the next command buffer. Name the actual pass.
    if (!ids || !sun || !sun->world() || sun->world() != ids->world) sun = nullptr;
    const bool map = gpu.ran_history_map(), rt = gpu.ran_history_rt();
    const ImVec4 accent = ImGui::ColorConvertU32ToFloat4(Editor::colors().accent);
    const auto* vp = ImGui::GetMainViewport();
    const float pad = ui::em(0.6f);
    const float w = (std::max)(100.f, vp->Size.x - 2 * pad);
    const float h = (std::max)(100.f, vp->Size.y - 2 * pad);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::SetNextWindowPos({vp->Pos.x + pad, vp->Pos.y + pad}, ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints({(std::min)(w, ui::em(16)), (std::min)(h, ui::em(4))}, {w, h});
    ImGui::SetNextWindowSize({(std::min)(w, ui::em(20)), live ? 0.f : (std::min)(h, ui::em(34))}, ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(live ? 0.86f : 0.97f);
    bool open = true, follow = false;
    const int flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                      (live ? ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoTitleBar : 0);
    if (ImGui::Begin(live ? "Geometry###InstanceLive" : "Geometry###InstanceHeld", live ? nullptr : &open, flags)) {
        auto num = [](uint64_t i) { return (unsigned long long)i; };
        ImGui::TextColored(accent, "%s   /   %llu", live ? "FOLLOW" : "HELD", num(base_.number));
        ImGui::SameLine();
        ImGui::TextDisabled("World %llu", num(state.world));
        if (live) ImGui::TextDisabled("Shift+F8  Hold     F8  Close");
        else {
            follow = ImGui::Button("Follow  Shift+F8");
            ImGui::SameLine();
            if (ImGui::Button("Close  F8")) open = false;
        }
        if (!live) {
            if (ImGui::Checkbox("HUD  H", &opt_.overlays)) scene_dirty_ = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("2D backdrop  K", &opt_.behind)) scene_dirty_ = true;
        }
        ImGui::Separator();
        const auto* e = state.current(base_);
        const bool current = ids && ids->world == scenery_.world();
        auto uncertain = [&](const NicoSceneryInstance& item) {
            return item.model_index == nico::NO_INDEX &&
                   (current ? scenery_.uncertain(item.id) : ids->unresolved(item.model));
        };
        const auto* object = e && current ? scenery_.find(e->id) : nullptr;
        const auto* m = state.index >= 0 && size_t(state.index) < base_.models.size() ? &base_.models[state.index] : nullptr;
        if (e || m) {
            if (e) ImGui::TextColored(accent, "#%llu", num(e->id));
            else ImGui::TextDisabled("Frame only");
            ImGui::SameLine();
            ImGui::Text("%08X   %s", e ? e->model : m->id, state.muted() ? "Hidden" : m ? "In scene" : e && uncertain(*e) ? "Uncertain" : "Retained");
            if (m && !live) ImGui::TextDisabled("Slot %d   Key %08X   %u polys", state.index, m->key, m->polygons);
            if (e && !live) {
                ImGui::Text("Seen %u times   Last %llu", e->observations, num(e->last));
                const float scale = look_.metre > 0 ? look_.metre : 1.f;
                ImGui::Text("XYZ   %.1f   %.1f   %.1f m", ids->position(*e, 0) / scale,
                            ids->position(*e, 1) / scale, ids->position(*e, 2) / scale);
            }
            auto b = state.backing;
            if (e && !m) {
                b = {};
                if (object) {
                    const auto& mesh = *object->mesh;
                    b = {mesh.bank, mesh.end(), object->submitted, object->submitted};
                }
            }
            if (b.triangles) {
                const bool resident = b.resident(gpu.uploaded_prefix(b.bank.lock()));
                ImGui::Text("GPU   %s   %u/%u tris", resident ? (b.linked == b.triangles ? "Resident" : "Partial") : b.linked ? "Unverified" : "Unlinked",
                            b.linked, b.triangles);
                if (!live && ImGui::IsItemHovered())
                    ImGui::SetTooltip("Linked triangles in the last observed mesh.\nResident checks the uploaded GPU buffer.");
            } else ImGui::TextDisabled("GPU   No mesh data");
            if (e && sun) {
                const auto d = sun->decision(e->id);
                const char* label = "No record";
                switch (d.reason) {
                case Reason::Ordinary: label = "Game geometry"; break;
                case Reason::Ineligible: label = "Ineligible"; break;
                case Reason::Unobserved: label = "Expired"; break;
                case Reason::InView: label = "In camera bounds"; break;
                case Reason::Ambiguous: label = "Ambiguous copy"; break;
                case Reason::Outside: label = "Outside sun range"; break;
                case Reason::Above: label = "Height limit"; break;
                case Reason::Budget: label = "Budget limit"; break;
                case Reason::Hidden: label = "Hidden"; break;
                case Reason::Candidate:
                    label = map && rt ? "Map + RT" : map ? "Map" : rt ? "RT" :
                            mode() == Mode::Measure ? "Measure only" : "Not submitted";
                    break;
                default: break;
                }
                ImGui::Text("Sun  %llu   %s", num(sun->frame()), label);
                if (!live || d.submitted)
                    ImGui::TextDisabled("History   %zu cached   %zu eligible", d.cached, d.submitted);
            } else ImGui::TextDisabled("Sun history   %s", mode() == Mode::Off ? "Off" : "No record");
            if (!live) {
                if (ImGui::Button(state.muted() ? "Show  Del" : "Hide  Del")) state.mute(), scene_dirty_ = true;
                ImGui::SameLine();
                if (ImGui::Checkbox("Highlight", &state.highlight)) scene_dirty_ = true;
                ImGui::SameLine();
                if (ImGui::Button("Clear")) state.clear_selection(), scene_dirty_ = true;
                if (e && uncertain(*e)) ImGui::TextWrapped("An untracked copy may occupy this site. Last observation only.");
                nico::Bounds target{};
                bool last = false;
                if (inspected_at(target, &last)) {
                    if (ImGui::Button(last ? "Go to last site  F" : "Go to object  F")) focus();
                    if (last) ImGui::TextWrapped("Last known position. No current draw.");
                }
                if (object && state.id) {
                    if (ImGui::TreeNodeEx("##mesh", ImGuiTreeNodeFlags_DefaultOpen, "Mesh   %u unique tris",
                                          object->mesh->triangles)) {
                        draw_mesh_preview(*object, state.yaw, state.pitch, ImGui::GetColorU32(accent));
                        ImGui::TreePop();
                    }
                }
            }
        } else if (state.lost) ImGui::TextWrapped("Selection expired or world changed.");
        else if (!live) ImGui::TextWrapped("Click a model in the picture or choose an instance below. Ctrl+click clears the selection.");
        else ImGui::TextDisabled("No tracked selection");
        if (!live) {
            if (!viewer::PROGRAM.player && camera_.camera().moved() && ImGui::Button("Game view"))
                camera_.reset(), scene_dirty_ = true;
            if (!state.hidden.empty() || !state.local_hidden.empty()) {
                if (ImGui::Button("Restore all  R")) state.reset_hidden(), scene_dirty_ = true;
                ImGui::SameLine();
                ImGui::TextDisabled("%zu hidden", state.hidden.size() + state.local_hidden.size());
            }
            ImGui::Separator();
            if (state.reveal) state.tab = 0, state.search[0] = 0;
            ImGui::SetNextItemWidth(-1);
            ImGui::Combo("##show", &state.tab, "All instances\0In scene\0Retained\0Sun history candidates\0Hidden\0GPU resident in scene\0Retained with mesh\0Uncertain sites\0");
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##filter", "Instance # or mesh (hex)", state.search, sizeof(state.search));
            auto row = [&](const NicoSceneryInstance& item, bool hidden, char (&label)[80]) {
                snprintf(label, sizeof(label), "#%-6llu    %08X    %s", (unsigned long long)item.id, item.model,
                         hidden ? "Hidden" : uncertain(item) ? "Uncertain" : item.model_index == nico::NO_INDEX ? "Retained" : "In scene");
            };
            std::vector<const NicoSceneryInstance*> rows;
            int reveal = -1;
            if (ids) {
                rows.reserve(ids->entries.size());
                const auto prefix = state.tab == 5 && base_.mesh ? gpu.uploaded_prefix(base_.mesh->store) : 0u;
                ImGuiTextFilter filter(state.search);
                for (const auto& item : ids->entries) {
                    const bool retained = item.model_index == nico::NO_INDEX;
                    if ((state.tab == 1 && retained) || (state.tab == 2 && !retained) ||
                        (state.tab == 3 && (!sun || sun->decision(item.id).reason != Reason::Candidate)) ||
                        (state.tab == 4 && !state.muted(item.id)) ||
                        (state.tab == 6 && (!retained || !scenery_.find(item.id))) ||
                        (state.tab == 7 && !uncertain(item))) continue;
                    if (state.tab == 5) {
                        if (retained || !prefix) continue;
                        const auto mesh = state.mesh_of(base_, item.model_index);
                        if (!mesh.resident(prefix) || mesh.linked != mesh.triangles) continue;
                    }
                    if (*state.search) {
                        char label[80];
                        row(item, state.muted(item.id), label);
                        if (!filter.PassFilter(label)) continue;
                    }
                    if (state.reveal && item.id == state.id) reveal = int(rows.size());
                    rows.push_back(&item);
                }
            }
            ImGui::TextDisabled("%zu listed   /   %zu tracked", rows.size(), ids ? ids->entries.size() : size_t(0));
            if (ImGui::BeginChild("instances", {0, (std::max)(ui::em(5), ImGui::GetContentRegionAvail().y)})) {
                ImGuiListClipper clipper;
                clipper.Begin(int(rows.size()));
                if (reveal >= 0) clipper.IncludeItemByIndex(reveal);
                while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    const auto& item = *rows[i];
                    char label[80];
                    row(item, state.muted(item.id), label);
                    if (ImGui::Selectable(label, state.id == item.id)) {
                        state.select(base_, item.id);
                        state.reveal = false;
                        scene_dirty_ = true;
                    }
                    if (i == reveal) ImGui::SetScrollHereY();
                }
                state.reveal = false;
            }
            ImGui::EndChild();
        }
    }
    ImGui::End();
    if (!live && ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F8, false)) {
        if (ImGui::GetIO().KeyShift) follow = true;
        else open = false;
    }
    if (!open) toggle_inspection();
    else if (follow) follow_inspection();
}
