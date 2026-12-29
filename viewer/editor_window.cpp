// The editor's window (F2): the picture in its hole, the menu bar, the chips
// and the camera over the picture's corners, the status line, the Console
// and the Help
#include "viewer.h"

// Where the picture is drawn: in the hole the editor's panels leave while
// the editor is shown, or else in the whole window. A change is a picture of
// another shape: the game is told how wide, and the frame made again
void Viewer::place_picture() {
    float want[4] = {0, 0, 0, 0};
    if (editor_on() && scene_[2] >= 64 && scene_[3] >= 48) {
        // ImGui gives desktop coordinates. The renderer takes window pixels.
        const ImVec2 origin = ImGui::GetMainViewport()->Pos;
        const float from[4] = {scene_[0] - origin.x, scene_[1] - origin.y, scene_[2], scene_[3]};
        for (int i = 0; i < 4; i++) want[i] = std::round(from[i]);
    }
    if (memcmp(want, area_, sizeof(want)) == 0) return;
    memcpy(area_, want, sizeof(area_));
    renderer_.set_area(area_[0], area_[1], area_[2], area_[3]);
    tell_wide();
    refresh();   // draw the new layout on this frame, including the first P
}

// The editor (F2), over the whole window while the game is held or a
// snapshot is looked at: a bar of menus and the game's buttons along the top,
// a status line along the bottom, and between them the panels docked around
// the picture (Entities left, Inspector right, the Mod's changes and the
// console below). The picture is drawn in the hole they leave (area_), with
// the view's switches over its corners. Where the panels are left is kept
// (NicoEngine-editor.ini); Window > Reset layout puts them back.
// The options (F1) open beside it leave it working.
// Around a game that plays in it (Play in the editor) the bars, the console
// and the windows stay; the panels of a frame wait for the game to be held,
// and nothing is drawn over the picture but the game's own
bool Viewer::panel_waits() const {
    if (!session_.playing()) return false;
    ImGui::PushStyleColor(ImGuiCol_Text, Editor::colors().dim);
    ImGui::TextWrapped("The game is playing. Hold it (F5 or Esc) to look at its frame here.");
    ImGui::PopStyleColor();
    return true;
}

void Viewer::draw_editor() {
    draw_top_bar();
    draw_status_bar();

    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiID dock = ImHashStr("NicoEditorDock.3");   // (.3: the Objects beside the Frame; .2: the Scene and the Frame, where Entities and Mod changes were)
    if (reset_layout_ || !ImGui::DockBuilderGetNode(dock)) {
        reset_layout_ = false;
        show_scene_ = show_frame_ = show_objects_ = show_inspector_ = show_console_ = true;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock, vp->WorkSize);
        ImGuiID centre = dock;
        const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.19f, nullptr, &centre);
        const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.29f, nullptr, &centre);
        const ImGuiID below = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.22f, nullptr, &centre);
        ImGuiID scene = left;
        const ImGuiID frame = ImGui::DockBuilderSplitNode(scene, ImGuiDir_Down, 0.55f, nullptr, &scene);
        ImGui::DockBuilderDockWindow("Scene", scene);
        ImGui::DockBuilderDockWindow("Frame", frame);
        ImGui::DockBuilderDockWindow("Objects", frame);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Console", below);
        ImGui::DockBuilderFinish(dock);
    }
    ImGui::DockSpaceOverViewport(dock, vp, ImGuiDockNodeFlags_PassthruCentralNode);
    // (the hole: the picture goes there, next time it is drawn)
    if (const ImGuiDockNode* hole = ImGui::DockBuilderGetCentralNode(dock)) {
        scene_[0] = hole->Pos.x, scene_[1] = hole->Pos.y, scene_[2] = hole->Size.x, scene_[3] = hole->Size.y;
    } else {
        scene_[0] = vp->WorkPos.x, scene_[1] = vp->WorkPos.y, scene_[2] = vp->WorkSize.x, scene_[3] = vp->WorkSize.y;
    }

    if (!session_.playing()) {
        draw_scene_tools();
        draw_object_marks();
        draw_gizmo();
    }
    if (show_scene_) draw_scene();
    if (show_objects_) draw_objects();   // (before the Frame: the Frame is the tab in front)
    if (show_frame_) draw_frame_models();
    if (show_inspector_) draw_inspector();
    if (show_console_) draw_console();
    if (show_help_) draw_help();
    if (show_look_) draw_look();
    if (!game_) draw_start();
}

// Before the game that runs ends (its project closed, another one opened):
// what then, and what it costs. Esc or Cancel leaves it running
void Viewer::draw_end_ask() {
    if (end_ask_.then == AfterEnd::None || end_ask_.sure) return;
    const char* id = "End the game?";
    if (!ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) return;
    ImGui::Text("%s is running.", game_ ? game_->name : "The game");
    ImGui::PushStyleColor(ImGuiCol_Text, Editor::colors().dim);
    ImGui::TextUnformatted("It ends here: what it keeps is written, and it cannot run again\n"
                           "until the engine is started again. Its snapshots still open.");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    const char* yes = end_ask_.then == AfterEnd::Close     ? "End it and close the project"
                      : end_ask_.then == AfterEnd::Project ? "End it and open the other project"
                                                           : "End it and open the snapshot";
    if (ImGui::Button(yes)) {
        end_ask_.sure = true;   // (done once this frame is: viewer_main.cpp's loop)
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        end_ask_ = {};
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// No project open: in the middle of the picture, the projects opened last
// (the newest first) and the ways to open one. A click opens it as Ctrl+O's
// dialog would, once the picture is drawn
void Viewer::draw_start() {
    const Editor::Colors& c = Editor::colors();
    const float fs = ImGui::GetFontSize();
    ImGui::SetNextWindowPos({scene_[0] + scene_[2] / 2, scene_[1] + scene_[3] / 2}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({fs * 30, 0}, ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {fs * 1.5f, fs * 1.25f});
    if (!ImGui::Begin("##start", nullptr, flags)) {
        ImGui::End();
        return ImGui::PopStyleVar();
    }
    ImGui::PushFont(editor_.bold(), ui::em(1.35f));
    ImGui::TextUnformatted("Open a project");
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, c.dim);
    ImGui::TextWrapped("A project is a game's folder: its snapshots, its pack, and the game itself to run.");
    ImGui::PopStyleColor();
    ImGui::Dummy({0, fs * 0.4f});
    if (ui::icon_button("##open_project", ui::Icon::Folder, "Ctrl+O: a game's folder", "Open a project...", c.accent, c.accent_ink))
        run(viewer::Cmd::OpenProject);
    ImGui::SameLine(0, fs * 0.6f);
    if (ui::icon_button("##open_snapshot", ui::Icon::Camera, "O: a snapshot a game saved with F9 (its project opens with it)", "Open a snapshot..."))
        run(viewer::Cmd::Open);
    if (!recent_.empty()) {
        ImGui::Dummy({0, fs * 0.6f});
        ui::caption("RECENT PROJECTS");
        for (const viewer::Recent& r : recent_) {
            ImGui::PushID(r.dir.c_str());
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float line = ImGui::GetTextLineHeightWithSpacing();
            if (ImGui::Selectable("##recent", false, 0, {0, line * 2})) pending_project_ = r.dir;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const std::string name = r.name.empty() ? base_name(r.dir) : r.name;
            draw->AddText({at.x + fs * 0.4f, at.y}, c.text, name.c_str());
            draw->AddText({at.x + fs * 0.4f, at.y + line}, c.dim, r.dir.c_str());
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// The bar along the top: the menus (each item does what its key does), what
// is in hand and the game's button in the middle, the Mod and its undo at
// the right
void Viewer::draw_top_bar() {
    const Editor::Colors& c = Editor::colors();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, 8});
    ImGui::PushStyleColor(ImGuiCol_Header, c.raised_hover);   // (an open menu: not the selection's blue)
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        return;
    }
    const float h = ImGui::GetFrameHeight(), top = ImGui::GetCursorPosY();
    // (no mark or name of the engine's here: the window's own bar, just over this one, has them)
    const bool snapshot = !session_.on_frame();
    const bool playing = session_.playing();
    constexpr const char* HOLD_FIRST = "The game is playing: hold it first (F5 or Esc)";
    // (the projects' items while the game plays: it is held first. Another
    // project, or none, ends it, asked: what it keeps is written, and it runs
    // again once the engine is started again)
    if (ImGui::BeginMenu("File")) {
        const char* ends = session_.started() ? "Ends the game that runs (asked first): it runs again once the engine is started again" : nullptr;
        if (ImGui::MenuItem("Open a project...", viewer::keys(viewer::Cmd::OpenProject))) hold_game(), run(viewer::Cmd::OpenProject);
        if (ImGui::BeginMenu("Recent projects", !recent_.empty())) {
            for (const viewer::Recent& r : recent_) {
                const bool here = game_ && viewer::same_folder(r.dir, game_dir_);
                const std::string label = (r.name.empty() ? base_name(r.dir) : r.name) + "##" + r.dir;
                if (ImGui::MenuItem(label.c_str(), nullptr, here)) hold_game(), pending_project_ = r.dir;
                ImGui::SetItemTooltip("%s", r.dir.c_str());
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Close the project", nullptr, false, game_ != nullptr)) close_project();
        if (ends) ImGui::SetItemTooltip("%s", ends);
        ImGui::Separator();
        if (ImGui::MenuItem("Open a snapshot...", viewer::keys(viewer::Cmd::Open), false, !playing)) run(viewer::Cmd::Open);
        if (playing) ImGui::SetItemTooltip("%s", HOLD_FIRST);
        if (ImGui::MenuItem("Save the textures", viewer::keys(viewer::Cmd::SaveTextures), false, !playing && !textures_.empty())) run(viewer::Cmd::SaveTextures);
        if (ImGui::MenuItem("Save a picture of the window", viewer::keys(viewer::Cmd::Shot))) run(viewer::Cmd::Shot);
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Alt+F4")) PostMessageA(presenter_.hwnd(), WM_CLOSE, 0, 0);
        ImGui::EndMenu();
    }
    ImGui::BeginDisabled(playing);   // (in the editor: a frame's menus wait, as its panels do)
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", viewer::keys(viewer::Cmd::Undo), false, !edits_.bad())) run(viewer::Cmd::Undo);
        if (ImGui::MenuItem("Redo", viewer::keys(viewer::Cmd::Redo), false, !edits_.bad())) run(viewer::Cmd::Redo);
        ImGui::Separator();
        const bool has = selected() != nullptr;
        if (ImGui::MenuItem("Hide it, or show it again", viewer::keys(viewer::Cmd::Hide), false, has)) run(viewer::Cmd::Hide);
        if (ImGui::MenuItem("As the game has it", viewer::keys(viewer::Cmd::Restore), false, has)) run(viewer::Cmd::Restore);
        if (ImGui::MenuItem("Go to it", viewer::keys(viewer::Cmd::Focus), false, has && in_world(*selected()))) run(viewer::Cmd::Focus);
        if (ImGui::MenuItem("Let go of it", viewer::keys(viewer::Cmd::LetGo), false, has)) run(viewer::Cmd::LetGo);
        ImGui::Separator();
        if (ImGui::MenuItem("Select tool", viewer::keys(viewer::Cmd::ToolSelect), tool_ == nico::Tool::Select)) run(viewer::Cmd::ToolSelect);
        if (ImGui::MenuItem("Move tool", viewer::keys(viewer::Cmd::ToolMove), tool_ == nico::Tool::Move)) run(viewer::Cmd::ToolMove);
        if (ImGui::MenuItem("Rotate tool", viewer::keys(viewer::Cmd::ToolTurn), tool_ == nico::Tool::Turn)) run(viewer::Cmd::ToolTurn);
        if (ImGui::MenuItem("Scale tool", viewer::keys(viewer::Cmd::ToolScale), tool_ == nico::Tool::Scale)) run(viewer::Cmd::ToolScale);
        ImGui::Separator();
        if (ImGui::MenuItem("Gizmo in the middle (Center)", viewer::keys(viewer::Cmd::Pivot), pivot_ == nico::Pivot::Centre) && pivot_ != nico::Pivot::Centre) run(viewer::Cmd::Pivot);
        if (ImGui::MenuItem("Gizmo on its origin (Pivot)", viewer::keys(viewer::Cmd::Pivot), pivot_ == nico::Pivot::Origin) && pivot_ != nico::Pivot::Origin) run(viewer::Cmd::Pivot);
        ImGui::Separator();
        if (ImGui::MenuItem("Edits to this copy alone", viewer::keys(viewer::Cmd::OneCopy), edits_.one_copy())) {
            if (!edits_.one_copy()) run(viewer::Cmd::OneCopy);
        }
        if (ImGui::MenuItem("Edits to every copy", viewer::keys(viewer::Cmd::OneCopy), !edits_.one_copy())) {
            if (edits_.one_copy()) run(viewer::Cmd::OneCopy);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Mod on", viewer::keys(viewer::Cmd::ModOn), edits_.on())) run(viewer::Cmd::ModOn);
        if (ImGui::MenuItem("Empty the Mod", viewer::keys(viewer::Cmd::ClearMod), false, !edits_.mod().empty())) run(viewer::Cmd::ClearMod);
        ImGui::EndMenu();
    }
    if (playing) ImGui::SetItemTooltip("%s", HOLD_FIRST);
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("As the game draws it", viewer::keys(viewer::Cmd::ShadeNormal), opt_.mode == nico::Shading::Normal)) run(viewer::Cmd::ShadeNormal);
        if (ImGui::MenuItem("No textures", viewer::keys(viewer::Cmd::ShadeFlat), opt_.mode == nico::Shading::Flat)) run(viewer::Cmd::ShadeFlat);
        if (ImGui::MenuItem("Wire frame", viewer::keys(viewer::Cmd::ShadeWire), opt_.mode == nico::Shading::Wire)) run(viewer::Cmd::ShadeWire);
        ImGui::Separator();
        if (ImGui::MenuItem("Culled faces", viewer::keys(viewer::Cmd::Culled), opt_.culled)) run(viewer::Cmd::Culled);
        if (ImGui::MenuItem("HUD", viewer::keys(viewer::Cmd::Hud), opt_.overlays)) run(viewer::Cmd::Hud);
        if (ImGui::MenuItem("2D backdrop", viewer::keys(viewer::Cmd::Backdrop), opt_.behind)) run(viewer::Cmd::Backdrop);
        if (ImGui::MenuItem("Texture pack", viewer::keys(viewer::Cmd::Pack), has_pack_ && !(pack_ == nico::PackUse{}), has_pack_)) run(viewer::Cmd::Pack);
        if (ImGui::MenuItem(opt_.solo < 0 ? "Viewports: all (next alone)" : "Viewports: the next one", viewer::keys(viewer::Cmd::Viewport))) run(viewer::Cmd::Viewport);
        if (ImGui::MenuItem(whole_ == 0 ? "The whole course (all of the memory)" : whole_ == 1 ? "The whole course, and what the game turned off" : "As the game draws it", viewer::keys(viewer::Cmd::Whole),
                            whole_ > 0))
            run(viewer::Cmd::Whole);
        if (ImGui::MenuItem("The game's objects", viewer::keys(viewer::Cmd::Objects), object_marks_)) run(viewer::Cmd::Objects);
        ImGui::Separator();
        if (ImGui::MenuItem("The game's camera", viewer::keys(viewer::Cmd::GameCamera), !camera_.free())) run(viewer::Cmd::GameCamera);
        if (ImGui::MenuItem("Wider lens", viewer::keys(viewer::Cmd::Wider))) run(viewer::Cmd::Wider);
        if (ImGui::MenuItem("Narrower lens", viewer::keys(viewer::Cmd::Narrower))) run(viewer::Cmd::Narrower);
        std::string width = width_line().substr(4);   // ("F7: " off)
        if (!width.empty()) width[0] = char(toupper((unsigned char)width[0]));
        if (ImGui::MenuItem(width.c_str(), viewer::keys(viewer::Cmd::Width))) run(viewer::Cmd::Width);
        if (ImGui::MenuItem("Full screen", viewer::keys(viewer::Cmd::FullScreen))) run(viewer::Cmd::FullScreen);
        ImGui::EndMenu();
    }
    if (playing) ImGui::SetItemTooltip("%s", HOLD_FIRST);
    ImGui::EndDisabled();
    const char* ran = game_ && session_.ended(game_) ? "It ran in this run of the engine: it runs again once the engine is started again" : nullptr;
    if (ImGui::BeginMenu("Game")) {
        const bool can_run = session_.can_run();
        if (ImGui::MenuItem(playing ? "Hold the game" : session_.started() ? (session_.on_frame() ? "Go on" : "Back to the game") : "Run the game",
                            viewer::keys(viewer::Cmd::Play), false, can_run))
            run(viewer::Cmd::Play);
        if (ran) ImGui::SetItemTooltip("%s", ran);
        if (ImGui::MenuItem("Play in the editor", nullptr, play_in_editor_)) {
            set_own("play_in_editor", !play_in_editor_);
            keep("play_in_editor", play_in_editor_);
        }
        ImGui::SetItemTooltip("A game that plays stays in this picture, the panels around it; off: it has the whole window.  "
                              "P while it plays: out to full screen, or back in here");
        if (ImGui::MenuItem("Options...", viewer::keys(viewer::Cmd::Options))) run(viewer::Cmd::Options);
        ImGui::MenuItem("Calibrate the effects...", nullptr, &show_look_);
        ImGui::Separator();
        if (ImGui::MenuItem("Write a report of this frame", nullptr, false, session_.started() && !session_.playing() && session_.seen())) write_report();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Window")) {
        ImGui::MenuItem("Scene", nullptr, &show_scene_);
        ImGui::MenuItem("Frame", nullptr, &show_frame_);
        ImGui::MenuItem("Objects", nullptr, &show_objects_);
        ImGui::MenuItem("Inspector", nullptr, &show_inspector_);
        ImGui::MenuItem("Console", nullptr, &show_console_);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset layout")) reset_layout_ = true;
        if (ImGui::MenuItem("Hide the editor", viewer::keys(viewer::Cmd::Editor), false, !playing)) run(viewer::Cmd::Editor);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        ImGui::MenuItem("Keys and mouse", nullptr, &show_help_);
        ImGui::EndMenu();
    }

    // In the middle: what is in hand, and the game's button
    const std::string what = !game_ ? std::string("No project open")
                             : strf("%s  ·  %s", game_->name,
                                    snapshot  ? (capture_path_.empty() ? "no snapshot" : base_name(capture_path_).c_str())
                                    : playing ? "playing"
                                              : strf("held at frame %llu", (unsigned long long)base_.number).c_str());
    const bool can_run = session_.can_run();
    const char* play_name = playing ? "Hold" : session_.started() ? (session_.on_frame() ? "Go on" : "Back to the game") : "Play";
    const float what_w = ImGui::CalcTextSize(what.c_str()).x + h * 0.9f;
    const float play_w = ImGui::GetFontSize() + ImGui::CalcTextSize(play_name).x + h * 0.9f;
    const float middle = std::max(ImGui::GetCursorPosX() + 16, (ImGui::GetWindowWidth() - what_w - play_w - 10) / 2);
    ImGui::SetCursorPosX(middle);
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float pill_h = h - 10;
        draw->AddRectFilled({at.x, at.y + 5}, {at.x + what_w, at.y + 5 + pill_h}, c.raised, pill_h / 2);
        draw->AddRect({at.x, at.y + 5}, {at.x + what_w, at.y + 5 + pill_h}, c.line, pill_h / 2);
        draw->AddCircleFilled({at.x + pill_h * 0.55f, at.y + h / 2}, 4, snapshot ? c.dim : c.accent);
        draw->AddText({at.x + pill_h, at.y + (h - ImGui::GetFontSize()) / 2}, c.text, what.c_str());
        ImGui::Dummy({what_w, h});
    }
    ImGui::SameLine(0, 10);
    ImGui::BeginDisabled(!can_run);
    {
        ImGui::SetCursorPosY(top + 5);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, (h - 10 - ImGui::GetFontSize()) / 2});
        if (ui::icon_button("##play", playing ? ui::Icon::Pause : ui::Icon::Play,
                            playing ? "F5 or Esc: hold the game at this frame" : session_.started() ? "F5: the game goes on from this frame" : ran ? ran : "F5: run the game in the engine",
                            play_name, c.accent, c.accent_ink))
            run(viewer::Cmd::Play);
        ImGui::PopStyleVar();
    }
    ImGui::EndDisabled();

    // At the right: the Mod, its undo and redo, the options
    const std::string mod = edits_.bad() ? "Mod: cannot be read" : edits_.mod().empty() ? "Mod: no changes" : strf("Mod  ·  %zu changes%s", edits_.mod().edits().size(), edits_.on() ? "" : " (off)");
    const float mod_w = ImGui::CalcTextSize(mod.c_str()).x + 20;
    const float right = ImGui::GetWindowWidth() - mod_w - 3 * h - 18;
    if (right > ImGui::GetCursorPosX() + 12) {
        ImGui::SameLine(right);
        ImGui::SetCursorPosY(top);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const bool warm = !edits_.mod().empty() && edits_.on();
        if (ImGui::InvisibleButton("##mod", {mod_w, h})) run(viewer::Cmd::ModOn);
        ImGui::SetItemTooltip("M: the Mod on or off (off: the frame as the game makes it)");
        draw->AddRectFilled({at.x, at.y + 6}, {at.x + mod_w, at.y + h - 6}, warm ? IM_COL32(0x2A, 0x24, 0x18, 255) : c.raised, 6);
        draw->AddText({at.x + 10, at.y + (h - ImGui::GetFontSize()) / 2}, edits_.bad() ? IM_COL32(0xFF, 0x70, 0x60, 255) : warm ? IM_COL32(0xF2, 0xC7, 0x7A, 255) : c.dim, mod.c_str());
        ImGui::SameLine(0, 6);
        ImGui::BeginDisabled(playing);   // (the Mod goes on and off as the game plays; its edits wait)
        if (ui::icon_button("##undo", ui::Icon::Undo, "Undo (Ctrl+Z)")) run(viewer::Cmd::Undo);
        ImGui::SameLine(0, 0);
        if (ui::icon_button("##redo", ui::Icon::Redo, "Redo (Ctrl+Y)")) run(viewer::Cmd::Redo);
        ImGui::EndDisabled();
        ImGui::SameLine(0, 0);
        if (ui::icon_button("##options", ui::Icon::Gear, "Options (F1): the picture, the sound, the controls")) run(viewer::Cmd::Options);
    }
    ImGui::EndMainMenuBar();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// The line along the bottom: what is going on, the last thing said (or what
// the mouse does), where the Mod is kept, the pads, how fast the pictures come
void Viewer::draw_status_bar() {
    const Editor::Colors& c = Editor::colors();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {12, 4});
    const bool open = ImGui::BeginViewportSideBar("##status", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags);
    ImGui::PopStyleVar();
    if (open && ImGui::BeginMenuBar()) {
        ImGui::PushFont(nullptr, ui::em(0.85f));
        const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(c.dim);
        ImGui::TextColored(dim, "%s", !game_                 ? "No project open  ·  Ctrl+O opens one"
                                      : session_.playing()  ? "The game is playing  ·  F5 or Esc holds it"
                                      : session_.on_frame() ? "The game is held  ·  F5 goes on"
                                      : capture_path_.empty() ? "No snapshot yet  ·  O opens one"
                                                              : "A snapshot  ·  O opens another");
        ImGui::SameLine(0, 24);
        if (!status_.empty()) {
            ImGui::TextColored(status_warning_ ? ImVec4(1.0f, 0.44f, 0.38f, 1.0f) : ImVec4(0.47f, 0.85f, 0.56f, 1.0f), "%s", status_.c_str());
        } else if (session_.playing()) {
            ImGui::TextColored(dim, "The mouse's buttons are the game's on the picture  ·  F1: options");
        } else {   // (nothing said: what the mouse does, as things are)
            ImGui::TextColored(dim, "%s", selected() ? "Drag the gizmo (W move, E rotate, R scale)  ·  Del: hide it  ·  F: go to it"
                                                     : "Click a model to select it  ·  Right button + W A S D: fly  ·  Alt + buttons: orbit, pan, zoom");
        }
        std::string right = edits_.path().empty() ? std::string() : "Mod kept in " + edits_.path();
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (devices_.pad(i).connected) right += strf("   ·   Pad %d", i + 1);
        right += strf("   ·   %.0f fps", fps_);
        const float w = ImGui::CalcTextSize(right.c_str()).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 24, ImGui::GetWindowWidth() - w - 14));
        ImGui::TextColored(dim, "%s", right.c_str());
        ImGui::PopFont();
        ImGui::EndMenuBar();
    }
    ImGui::End();
}

// The picture's own bar, along its top edge and out of it (the picture is
// drawn below): the tools and the gizmo's pivot, how the picture is drawn
// and what of it is shown (a menu each), and at the right what is in the
// frame and the camera. Thin and flat, so the game's HUD stays in sight
void Viewer::draw_scene_tools() {
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    if (w < 320 || h < 200) return;
    const Editor::Colors& c = Editor::colors();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::PushFont(nullptr, ui::em(0.88f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 3});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 2});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4, 4});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bar);
    const float bar_h = ImGui::GetFrameHeight() + 6;
    ImGui::SetNextWindowPos({x, y});
    ImGui::SetNextWindowSize({w, bar_h});
    if (ImGui::Begin("##viewbar", nullptr, flags)) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddLine({x, y + bar_h - 1}, {x + w, y + bar_h - 1}, c.line);
        const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(c.dim), mid = ImGui::ColorConvertU32ToFloat4(c.mid);
        auto gap = [&] {   // (a thin upright line between groups)
            ImGui::SameLine(0, 8);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            draw->AddLine({at.x, at.y + 3}, {at.x, at.y + ImGui::GetFrameHeight() - 3}, c.line);
            ImGui::Dummy({1, ImGui::GetFrameHeight()});
            ImGui::SameLine(0, 8);
        };
        // The tools, and where the gizmo sits
        static const char* const tools[] = {"Select", "Move", "Rotate", "Scale"};
        int tool = int(tool_);
        if (ui::segmented("tool", tools, 4, &tool)) run(tool == 0 ? viewer::Cmd::ToolSelect : tool == 1 ? viewer::Cmd::ToolMove : tool == 2 ? viewer::Cmd::ToolTurn : viewer::Cmd::ToolScale);
        ImGui::SetItemTooltip("Q W E R: the gizmo on the selected model");
        ImGui::SameLine(0, 4);
        static const char* const pivots[] = {"Center", "Pivot"};
        int pivot = pivot_ == nico::Pivot::Centre ? 0 : 1;
        if (ui::segmented("pivot", pivots, 2, &pivot) && (pivot == 0) != (pivot_ == nico::Pivot::Centre)) run(viewer::Cmd::Pivot);
        ImGui::SetItemTooltip("Z: the gizmo in the middle of the model (it turns and scales about that), or on its own origin, where the game places it");
        gap();
        // How it is drawn: a menu
        const char* shading = opt_.mode == nico::Shading::Normal ? "As the game" : opt_.mode == nico::Shading::Flat ? "No textures" : "Wire frame";
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("No textures").x + ImGui::GetFrameHeight() + 18);
        if (ImGui::BeginCombo("##shading", shading)) {
            if (ImGui::MenuItem("As the game draws it", viewer::keys(viewer::Cmd::ShadeNormal), opt_.mode == nico::Shading::Normal)) run(viewer::Cmd::ShadeNormal);
            if (ImGui::MenuItem("No textures", viewer::keys(viewer::Cmd::ShadeFlat), opt_.mode == nico::Shading::Flat)) run(viewer::Cmd::ShadeFlat);
            if (ImGui::MenuItem("Wire frame", viewer::keys(viewer::Cmd::ShadeWire), opt_.mode == nico::Shading::Wire)) run(viewer::Cmd::ShadeWire);
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("1 2 3");
        // What of it is shown: a menu, its label saying what is not as the game has it
        ImGui::SameLine(0, 4);
        int changed = int(opt_.culled) + int(!opt_.overlays) + int(!opt_.behind) + int(whole_ > 0) + int(opt_.solo >= 0);
        const std::string show = changed ? strf("Show  ·  %d", changed) : std::string("Show");
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("Show  ·  0").x + ImGui::GetFrameHeight() + 18);
        if (ImGui::BeginCombo("##show", show.c_str(), ImGuiComboFlags_HeightLargest)) {
            if (ImGui::MenuItem("Culled faces", viewer::keys(viewer::Cmd::Culled), opt_.culled)) run(viewer::Cmd::Culled);
            if (ImGui::MenuItem("HUD", viewer::keys(viewer::Cmd::Hud), opt_.overlays)) run(viewer::Cmd::Hud);
            if (ImGui::MenuItem("2D backdrop", viewer::keys(viewer::Cmd::Backdrop), opt_.behind)) run(viewer::Cmd::Backdrop);
            if (has_pack_ && ImGui::MenuItem("HD pack", viewer::keys(viewer::Cmd::Pack), !(pack_ == nico::PackUse{}))) run(viewer::Cmd::Pack);
            ImGui::Separator();
            if (ImGui::MenuItem(whole_ == 2 ? "Whole course, and what is off" : "Whole course", viewer::keys(viewer::Cmd::Whole), whole_ > 0)) run(viewer::Cmd::Whole);
            if (ImGui::MenuItem(opt_.solo < 0 ? "Viewports: all" : strf("Viewport %d alone", opt_.solo).c_str(), viewer::keys(viewer::Cmd::Viewport), opt_.solo >= 0))
                run(viewer::Cmd::Viewport);
            if (ImGui::MenuItem("The game's objects", viewer::keys(viewer::Cmd::Objects), object_marks_)) run(viewer::Cmd::Objects);
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Culled faces, HUD, 2D backdrop, the HD pack, the whole course, the viewports");

        // At the right: what is in the frame, and the camera
        std::string camera = camera_.free() ? strf("Free camera  ·  %.0f m/s", camera_.speed()) : "Game camera";
        if (const nico::View* v = main_view()) {
            float across, down;
            nico::view_angles(seen_, *v, layout(), across, down);
            camera += strf("  ·  %.0f°", std::atan(down) * 2 * 57.29578f);
        }
        const std::string counts = strf("%zu polygons  ·  %zu models", base_.polygons, base_.models.size());
        const float button = camera_.free() ? ImGui::GetFrameHeight() + 4 : 0;
        const float right = ImGui::CalcTextSize(counts.c_str()).x + 22 + ImGui::CalcTextSize(camera.c_str()).x + button + 8;
        const float at = ImGui::GetWindowWidth() - right;
        if (at > ImGui::GetCursorPosX() + 140) {
            ImGui::SameLine(at);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(dim, "%s", counts.c_str());
            ImGui::SameLine(0, 22);
            ImGui::TextColored(mid, "%s", camera.c_str());
            if (camera_.free()) {
                ImGui::SameLine(0, 4);
                if (ui::icon_button("##reset_camera", ui::Icon::Camera, "R: back to the game's camera")) run(viewer::Cmd::ToolScale);
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(5);
    ImGui::PopFont();
    // (the picture below it)
    scene_[1] += bar_h, scene_[3] -= bar_h;
}

// What the viewer said, the last of it: the status line's messages one under another
void Viewer::draw_console() {
    if (!ImGui::Begin("Console", &show_console_)) return ImGui::End();
    if (ui::link("Clear")) console_.clear();
    ImGui::SameLine();
    ImGui::TextDisabled("  what the viewer said; more is in its own console window");
    ImGui::Separator();
    if (ImGui::BeginChild("lines", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar)) {
        ImGui::PushFont(editor_.mono(), ui::em(0.9f));
        for (const auto& [text, warning] : console_) {
            if (warning) ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", text.c_str());
            else ImGui::TextUnformatted(text.c_str());
        }
        ImGui::PopFont();
        if (console_scroll_) ImGui::SetScrollHereY(1.0f), console_scroll_ = false;
    }
    ImGui::EndChild();
    ImGui::End();
}

// Game > Calibrate the effects: how strong each of the renderer's extras is
// for this game when a player turns it on (nico::Look). Tried on the picture
// at once; saved in the game's source (src/video/look.h), which the game's own
// program compiles in, and the engine too, at their next build. A player only
// turns them on or off, in the game's own menu
void Viewer::draw_look() {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 24, 0}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Calibrate the effects", &show_look_, ImGuiWindowFlags_NoDocking)) return ImGui::End();
    ImGui::TextWrapped("How strong each effect is for %s when a player turns it on. Players only turn them on or off, in the game's own menu.",
                       game_ ? game_->name : "the game");
    ImGui::Separator();
    auto share = [&](const char* label, float& value, float least, float most) {
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
        if (ImGui::SliderFloat(label, &value, least, most, "%.2f")) scene_dirty_ = true;
    };
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Units in a metre", &look_.metre, 0.1f, 100.0f, "%.1f", ImGuiSliderFlags_Logarithmic)) scene_dirty_ = true;
    ImGui::TextDisabled("The size of the game's world: how far the effects reach, and these sliders with them");
    const float metre = std::max(look_.metre, 1.0f);
    ImGui::Separator();
    float sun = look_.sun;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
    if (ImGui::SliderFloat("Sun", &sun, 0.0f, 1.0f, "%.2f")) look_.sun = sun, scene_dirty_ = true;
    ImGui::TextDisabled("1: the sun +45%%, the shade 40%% darker (made for a bright desert). 0.4: the shade keeps its detail");
    if (!extras_.sun) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "Sun is off in the Options (Effects): turn it on to see it");
    ImGui::Separator();
    float self_lit = look_.self_lit;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
    if (ImGui::SliderFloat("Self-lit", &self_lit, 1.0f, 2.0f, "%.2f")) look_.self_lit = self_lit, scene_dirty_ = true;
    ImGui::TextDisabled("How bright lamps, fire, signs and drawn skies are: 1 as coloured, 1.5 half as bright again. Always on");
    ImGui::Separator();
    float contrast = look_.contrast;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 4);
    if (ImGui::SliderFloat("Contrast", &contrast, 0.0f, 0.5f, "%.2f")) look_.contrast = contrast, scene_dirty_ = true;
    ImGui::TextDisabled("A gentle curve over the world's picture: darker shadows, brighter lights. 0 as drawn. Always on");
    ImGui::Separator();
    float knee = look_.hdr_knee, least = look_.hdr_least;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("HDR highlights from", &knee, 0.5f, 0.99f, "%.2f")) look_.hdr_knee = knee, scene_dirty_ = true;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("HDR least exposure", &least, 0.8f, 1.15f, "%.2f")) look_.hdr_least = least, scene_dirty_ = true;
    ImGui::TextDisabled("Where whites start to roll off, and how far a bright scene is closed down (1: never darker than drawn)");
    if (!extras_.hdr) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "HDR lighting is off in the Options (Effects): turn it on to see it");
    ImGui::Separator();
    float sky_glow = look_.sky_glow;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Sky glow", &sky_glow, 0.0f, 1.0f, "%.2f")) look_.sky_glow = sky_glow, scene_dirty_ = true;
    ImGui::TextDisabled("Bloom: how much of a bright sky glows away from the sun. 0.2: around the sun. 1: all of it");
    if (extras_.bloom <= 0) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "Bloom is off in the Options (Effects): turn it on to see it");
    ImGui::Separator();
    float shadow_depth = look_.shadow_depth, shadow_range = look_.shadow_range;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Shadow depth", &shadow_depth, 0.0f, 1.0f, "%.2f")) look_.shadow_depth = shadow_depth, scene_dirty_ = true;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Shadow reach", &shadow_range, 50.0f, 400.0f * metre, "%.0f")) look_.shadow_range = shadow_range, scene_dirty_ = true;
    ImGui::TextDisabled("How much of the sun a shadow cuts (1: all of it), and how far ahead they are drawn: farther is coarser");
    float shadow_indoors = look_.shadow_indoors;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Shadows indoors under", &shadow_indoors, 0.0f, 300.0f * metre, shadow_indoors > 0 ? "%.0f" : "never"))
        look_.shadow_indoors = shadow_indoors, scene_dirty_ = true;
    ImGui::TextDisabled("A world smaller than this is taken to be indoors and gets no sun shadows");
    share("Shadows on painted surfaces", look_.painted_shadow, 0.0f, 1.0f);
    share("Shadows need daylight of", look_.shadow_daylight, 0.0f, 1.0f);
    ImGui::TextDisabled("How much light a shadow takes off what the game shaded by itself; none where its ambient light is under this");
    if (look_.sun_held[0] != 0 || look_.sun_held[1] != 0 || look_.sun_held[2] != 0) {
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
        if (ImGui::SliderFloat("Sun round the world", &look_.sun_round, 0.0f, 360.0f, "%.0f")) scene_dirty_ = true;
        ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
        if (ImGui::SliderFloat("Sun height", &look_.sun_height, 5.0f, 90.0f, "%.0f")) scene_dirty_ = true;
        ImGui::TextDisabled("Where it stands with the sun's shadows on, in degrees: this game holds its own to the camera");
    }
    if (!extras_.shadows) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "Sun shadows are off in the Options (Effects): turn them on to see it");
    ImGui::Separator();
    float ao_radius = look_.ao_radius, ao_heights[2] = {look_.ao_low, look_.ao_high}, ao_traced = look_.ao_traced;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Occlusion radius", &ao_radius, 0.0f, 20.0f * metre, ao_radius > 0 ? "%.1f" : "by the world's size"))
        look_.ao_radius = ao_radius, scene_dirty_ = true;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat2("Occlusion up to", ao_heights, 0.0f, 100.0f * metre, "%.0f")) {
        look_.ao_high = ao_heights[1], look_.ao_low = std::min(ao_heights[0], ao_heights[1]);
        scene_dirty_ = true;
    }
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Occlusion traced", &ao_traced, 0.5f, 3.0f, "%.2f")) look_.ao_traced = ao_traced, scene_dirty_ = true;
    ImGui::TextDisabled("Its reach; the heights above the ground it fades out between (0: none); how dark with ray tracing");
    float ao_share = look_.ao_share * 100.0f, ao_most = look_.ao_most;
    ImGui::BeginDisabled(look_.ao_radius > 0);
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Occlusion share of the world", &ao_share, 0.1f, 10.0f, "%.1f%%")) look_.ao_share = ao_share / 100.0f, scene_dirty_ = true;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Occlusion reach at most", &ao_most, 1.5f, 20.0f * metre, "%.1f")) look_.ao_most = ao_most, scene_dirty_ = true;
    ImGui::EndDisabled();
    ImGui::TextDisabled("With no radius of its own: that share of the farthest scenery, at most so far");
    bool ao_traced_cap = look_.ao_traced_cap;
    if (ImGui::Checkbox("Traced occlusion no wider than on screen", &ao_traced_cap)) look_.ao_traced_cap = ao_traced_cap, scene_dirty_ = true;
    ImGui::TextDisabled("With ray tracing, in small worlds: the rays reach no farther than the picture's own occlusion does");
    bool ao_with_world = look_.ao_with_world;
    if (ImGui::Checkbox("Occlusion on the views beside the world", &ao_with_world)) look_.ao_with_world = ao_with_world, scene_dirty_ = true;
    ImGui::TextDisabled("What the game draws with the world's camera in a view of its own (soldiers, walkers); off: they keep only the sun's shadows");
    bool ao_actors = look_.ao_actors;
    if (ImGui::Checkbox("Occlusion traced from the moving models", &ao_actors)) look_.ao_actors = ao_actors, scene_dirty_ = true;
    ImGui::TextDisabled("With ray tracing, creatures shade themselves and the ground under them (not for cars)");
    bool actors_solid = look_.actors_solid;
    if (ImGui::Checkbox("Moving models solid to the sun's rays", &actors_solid)) look_.actors_solid = actors_solid, scene_dirty_ = true;
    ImGui::TextDisabled("With ray tracing, their cut-outs and glass cast whole, at any height (cars); off: as the scenery (doors, barriers)");
    bool alpha_dlaa = look_.alpha_dlaa;
    if (ImGui::Checkbox("Outlines against the picture behind through DLAA", &alpha_dlaa)) look_.alpha_dlaa = alpha_dlaa, scene_dirty_ = true;
    ImGui::TextDisabled("With DLAA or DLSS: exact outlines where fog makes scenery the colour of the backdrop, for a second run of it");
    if (!nico::draws_occlusion(extras_, renderer_.ray_queries())) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "Ambient occlusion is off in the Options (Effects): turn it on to see it");
    ImGui::Separator();
    share("Haze at most", look_.haze_most, 0.0f, 1.0f);
    share("Haze from", look_.haze_start, 0.0f, 1.0f);
    share("Haze reach", look_.haze_reach, 0.05f, 2.0f);
    ImGui::TextDisabled("How much the farthest scenery takes; where it starts and how far past that it is nearly all there (1: the farthest scenery)");
    share("Haze of the backdrop's colour", look_.haze_sky, 0.0f, 1.0f);
    share("Haze over the backdrop", look_.haze_backdrop, 0.0f, 1.0f);
    share("Haze kept to the horizon", look_.haze_low, 0.0f, 1.0f);
    ImGui::TextDisabled("Its colour from the picture behind the world, how much that picture takes, and the far haze kept low (a sky that is part of the world)");
    if (!extras_.haze) ImGui::TextColored({1.0f, 0.75f, 0.35f, 1.0f}, "Distance haze is off in the Options (Effects): turn it on to see it");
    ImGui::Separator();
    float relief_reach = look_.relief_reach;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Surface relief reach", &relief_reach, 10.0f, 1000.0f * metre, "%.0f")) look_.relief_reach = relief_reach, scene_dirty_ = true;
    ImGui::TextDisabled("How far from the camera the textures read as relief (Surface relief, for a game that asks for it)");
    float saturation = look_.saturation * 100.0f;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderFloat("Saturation to start with", &saturation, 0.0f, 150.0f, "%.0f%%")) look_.saturation = saturation / 100.0f;
    ImGui::TextDisabled("The colour saturation a player starts with (100%: as the game drew it); a player changes it in the Options");
    ImGui::Checkbox("2D smoothed to start with", &look_.smooth_2d);
    ImGui::TextDisabled("The 2D filter a player starts with: the game's letters, HUD and pictures smoothed; off: the board's square pixels");
    ImGui::Separator();
    bool lamp_turns = look_.lamp_turns;
    if (ImGui::Checkbox("Two players' torches take turns with the spotlight", &lamp_turns)) look_.lamp_turns = lamp_turns, scene_dirty_ = true;
    ImGui::TextDisabled("A game frame each: both drawn steady, and the one a player not in the game leaves at the middle left out");
    ImGui::Separator();
    int ao_rays = look_.ao_rays, shadow_rays = look_.shadow_rays;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderInt("Occlusion rays", &ao_rays, 1, 32)) look_.ao_rays = ao_rays, scene_dirty_ = true;
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 9);
    if (ImGui::SliderInt("Shadow rays", &shadow_rays, 4, 32)) look_.shadow_rays = shadow_rays, scene_dirty_ = true;
    ImGui::TextDisabled("With ray tracing: per pixel of the occlusion, and over the sun's disc at a soft shadow edge. Fewer cost the graphics card less");
    ImGui::Separator();
    const bool changed = !(look_ == look_saved_);
    ImGui::BeginDisabled(!changed || !game_);   // (no project: no game's source to save it in)
    if (ImGui::Button("Save to the game")) {
        if (nico::save_look(nico::LOOK_FILE, look_)) {
            look_saved_ = look_;
            report(strf("Saved in the game's source: %s. Commit it with the game; both builds take it", nico::LOOK_FILE), false);
        } else {
            report(strf("Could not write %s in the game's folder", nico::LOOK_FILE), true);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Back to the saved one")) look_ = look_saved_, scene_dirty_ = true;
    ImGui::EndDisabled();
    if (changed) ImGui::TextDisabled("Not saved yet");
    ImGui::End();
}

// Help > Keys and mouse: every key of the viewer, in a window of its own,
// read from the viewer's commands (viewer/commands.cpp) a table a group
void Viewer::draw_help() {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 30, ImGui::GetFontSize() * 30}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
    if (!ImGui::Begin("Keys and mouse", &show_help_, ImGuiWindowFlags_NoDocking)) return ImGui::End();
    const std::span<const viewer::Command> all = viewer::commands();
    for (size_t first = 0; first < all.size();) {
        const char* group = all[first].group;
        size_t end = first;
        while (end < all.size() && std::strcmp(all[end].group, group) == 0) end++;
        ui::heading(editor_.bold(), group);
        if (ImGui::BeginTable(group, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            for (size_t i = first; i < end; i++) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushFont(editor_.mono(), 0.0f);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Editor::colors().accent), "%s", all[i].keys);
                ImGui::PopFont();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(all[i].help);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        first = end;
    }
    ImGui::End();
}
