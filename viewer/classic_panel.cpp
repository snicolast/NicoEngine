// The classic side panel and the menu in letters, drawn with GDI (viewer/panel.h):
// what the viewer shows when the editor's toolkit could not start (Tab, F1).
// To be retired once the editor covers it
#include "viewer.h"

// Without the editor (its toolkit could not start), the menu in letters in
// the place of the side panel: the pages along the top, the
// page in hand's settings with their values, a line about the chosen one
// and what the keys are
void Viewer::draw_menu() {
    if (client_w_ <= 0 || client_h_ <= 0) return;
    const int font = std::clamp(client_h_ / 44, 13, 22);
    if (!panel_.begin(client_w_, client_h_, font)) return;
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const std::vector<int> rows = menu_.listed();
    const bool own = menu_.own() >= 0;
    // (a page of the game's own: its rows under their headings, and room for a longer line about the chosen one)
    int lines = int(rows.size()) + 9;
    if (own) {
        lines = int(menu_.rows().size()) + 11;
        for (size_t i = 0; i < menu_.rows().size(); i++) lines += i == 0 || menu_.rows()[i].group != menu_.rows()[i - 1].group;
    }
    const int w = std::min(client_w_, 50 * font), h = std::min(client_h_, lines * lh + 2 * pad);
    const int x0 = (client_w_ - w) / 2, y0 = (client_h_ - h) / 2;
    panel_.box(x0, y0, w, h);   // (the picture stays in sight around it: what a switch does to it shows)
    int y = y0 + pad;
    panel_.text(x0 + pad, y, std::string("OPTIONS  ") + game_->name, TITLE);
    y += lh + lh / 2;
    int x = x0 + pad;
    for (size_t i = 0; i < menu_.pages().size(); i++) {
        const std::string name = (int(i) == menu_.page() ? "[ " : "  ") + menu_.pages()[i] + (int(i) == menu_.page() ? " ]" : "  ");
        panel_.text(x, y, name, int(i) == menu_.page() ? TITLE : DIM);
        x += panel_.text_width(name) + font / 2;
    }
    y += lh + lh / 2;
    if (own) {
        draw_own_page(x0, y, w, y0 + h - y, font);
        if (menu_.prompt().on) draw_prompt(x0, y0, w, h, font);
        if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
        return;
    }
    // (a page taller than the window: the rows about the chosen one)
    const int fit = std::max(1, (y0 + h - pad - 5 * lh - y) / lh);
    int first = 0;
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i] == menu_.chosen()) first = std::clamp(int(i) - fit / 2, 0, std::max(0, int(rows.size()) - fit));
    const nico::Setting* chosen = nullptr;
    for (int i = first; i < int(rows.size()) && i < first + fit; i++) {
        const nico::Setting& s = menu_.settings()[size_t(rows[size_t(i)])];
        const bool is = rows[size_t(i)] == menu_.chosen();
        if (is) chosen = &s;
        const bool listens = is && menu_.listening();
        if (is) panel_.text(x0 + pad, y, ">", TITLE);
        panel_.text(x0 + pad + font, y, s.label, s.fixed ? DIM : is ? TITLE : INK);
        std::string value = listens ? (s.kind == nico::Setting::Kind::Key ? "press a key..." : "press a button or a trigger...") : s.text();
        if (is && !listens && (s.kind == nico::Setting::Kind::Switch || s.kind == nico::Setting::Kind::Choice || s.kind == nico::Setting::Kind::Level))
            value = "<  " + value + "  >";
        panel_.text(x0 + w / 2, y, value, s.fixed ? DIM : listens ? GOOD : is ? TITLE : INK);
        y += lh;
    }
    y = y0 + h - pad - 4 * lh;
    if (!menu_.note().empty()) panel_.text(x0 + pad, y, menu_.note(), WARN);
    else if (chosen && !chosen->hint.empty()) panel_.text(x0 + pad, y, chosen->hint, INK);
    y += lh + lh / 2;
    const bool binds = chosen && (chosen->kind == nico::Setting::Kind::Key || chosen->kind == nico::Setting::Kind::PadInput);
    panel_.text(x0 + pad, y, std::string("Up Down: choose   ") + (binds ? "Enter: give it another" : "Left Right: change") + "   Backspace: as it was at first", DIM);
    y += lh;
    panel_.text(x0 + pad, y, "Q E: page   Esc: close   Pad: cross, A, B back, X as at first, LB RB page", DIM);
    if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
}

// A text in lines no wider than `width` pixels, broken at its spaces
std::vector<std::string> Viewer::wrapped(const std::string& text, int width) {
    std::vector<std::string> out;
    std::string line;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find(' ', at);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        if (word.empty()) continue;
        if (!line.empty() && panel_.text_width(line + " " + word) > width) {
            out.push_back(line);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// A bar of `cells` letters for a value from 0 to 1, and one with a mark for a turn from -1 to 1
static std::string bar(float value, int cells) {
    const int full = std::clamp(int(std::lround(value * float(cells))), 0, cells);
    return "[" + std::string(size_t(full), '#') + std::string(size_t(cells - full), '.') + "]";
}

static std::string turn_bar(float value, int cells) {
    std::string out(size_t(cells), '-');
    out[size_t(cells / 2)] = '|';
    out[size_t(std::clamp(int(std::lround((value + 1) * 0.5f * float(cells - 1))), 0, cells - 1))] = 'O';
    return "[" + out + "]";
}

// A page of the menu that the game keeps by itself, from `y0` down to the
// box's end: its rows under their headings, each with its value and what its
// control reads now, the game's line about the chosen one and the keys
void Viewer::draw_own_page(int x0, int y0, int w, int h, int font) {
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const std::vector<nico::Row>& rows = menu_.rows();
    int y = y0;
    if (rows.empty()) {
        panel_.text(x0 + pad, y, "The game has nothing to list here", DIM);
        return;
    }
    // What there is to write, a line each: a heading (-1) or a row
    std::vector<int> lines;
    int chosen_line = 0;
    for (size_t i = 0; i < rows.size(); i++) {
        if (i == 0 || rows[i].group != rows[i - 1].group) lines.push_back(-1 - int(i));
        if (int(i) == menu_.row()) chosen_line = int(lines.size());
        lines.push_back(int(i));
    }
    // (taller than the window: the lines about the chosen one)
    const int fit = std::max(1, (y0 + h - pad - 7 * lh - y) / lh);
    const int first = std::clamp(chosen_line - fit / 2, 0, std::max(0, int(lines.size()) - fit));
    const int meter_w = panel_.text_width(bar(0, 11));
    for (int i = first; i < int(lines.size()) && i < first + fit; i++, y += lh) {
        if (lines[size_t(i)] < 0) {
            panel_.text(x0 + pad, y, rows[size_t(-1 - lines[size_t(i)])].group, DIM);
            continue;
        }
        const nico::Row& r = rows[size_t(lines[size_t(i)])];
        const bool is = lines[size_t(i)] == menu_.row();
        if (is) panel_.text(x0 + pad, y, ">", TITLE);
        panel_.text(x0 + pad + font, y, r.label, is ? TITLE : INK);
        panel_.text(x0 + w * 2 / 5, y, is && r.fill >= 0 ? "<  " + r.value + "  >" : r.value, is ? TITLE : INK);
        std::string meter;
        if (r.meter == nico::Row::Meter::Turn) meter = turn_bar(r.live, 11);
        else if (r.meter == nico::Row::Meter::Travel) meter = bar(r.live, 11);
        else if (r.meter == nico::Row::Meter::Button) meter = r.live > 0.5f ? "[held]" : "";
        else if (r.fill >= 0) meter = bar(r.fill, 11);
        if (!meter.empty()) panel_.text(x0 + w - pad - meter_w, y, meter, r.meter != nico::Row::Meter::None && std::fabs(r.live) > 0.02f ? GOOD : DIM);
    }
    y = y0 + h - pad - 6 * lh;
    if (menu_.row() >= 0) {
        std::vector<std::string> hint = wrapped(rows[size_t(menu_.row())].hint, w - 2 * pad);
        for (size_t i = 0; i < hint.size() && i < 3; i++) panel_.text(x0 + pad, y + int(i) * lh, hint[i], INK);
    }
    y += 3 * lh + lh / 2;
    panel_.text(x0 + pad, y, "Up Down: choose   Enter: set it   Left Right: change   Delete: none", DIM);
    y += lh;
    panel_.text(x0 + pad, y, "Q E: page   Esc: close   Pad: cross, A, B, X none, LB RB   Wheel: hat, paddles", DIM);
}

// The window the game has over its page while it wants something of the
// player: what it is about, what to do, how far it got, and its choices
void Viewer::draw_prompt(int x0, int y0, int w, int h, int font) {
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const nico::Prompt& p = menu_.prompt();
    const int bw = std::min(w - 2 * pad, 44 * font), inner = bw - 2 * pad;
    const std::vector<std::string> hint = wrapped(p.hint, inner), note = wrapped(p.note, inner);
    const bool moves = p.done.empty() && (p.progress > 0 || !p.moving.empty());
    int lines = 5 + int(p.lines.size()) + int(hint.size()) + 3;
    lines += moves ? 2 : 0;
    lines += p.time_left >= 0 ? 1 : 0;
    lines += p.done.empty() ? 0 : 1 + int(note.size());
    const int bh = std::min(h, lines * lh + 2 * pad);
    const int bx = x0 + (w - bw) / 2, by = y0 + (h - bh) / 2;
    panel_.box(bx, by, bw, bh);
    panel_.box(bx, by, bw, bh);   // (twice: the page under it is hardly seen)
    int y = by + pad;
    const int x = bx + pad;
    panel_.text(x, y, p.kicker + (p.steps > 0 ? strf("   step %d of %d", p.step, p.steps) : std::string()), DIM);
    y += lh;
    panel_.text(x, y, p.title, TITLE);
    y += lh + lh / 2;
    panel_.text(x, y, p.action, INK);
    y += lh + lh / 2;
    if (moves) {
        panel_.text(x, y, bar(p.progress, 30), GOOD);
        y += lh;
        panel_.text(x, y, p.moving, DIM);
        y += lh;
    }
    if (p.time_left >= 0) {
        panel_.text(x, y, "time left " + bar(p.time_left, 20), DIM);
        y += lh;
    }
    if (!p.done.empty()) {
        panel_.text(x, y, p.done, GOOD);
        y += lh;
        for (const std::string& l : note) panel_.text(x, y, l, WARN), y += lh;
    }
    for (const std::string& l : p.lines) panel_.text(x, y, l, INK), y += lh;
    for (const std::string& l : hint) panel_.text(x, y, l, DIM), y += lh;
    y = by + bh - pad - 2 * lh - lh / 2;
    int cx = x;
    for (size_t i = 0; i < p.choices.size(); i++) {
        const bool is = int(i) == menu_.choice();
        const std::string name = (is ? "[ " : "  ") + p.choices[i] + (is ? " ]" : "  ");
        panel_.text(cx, y, name, is ? TITLE : DIM);
        cx += panel_.text_width(name) + font / 2;
    }
    y += lh + lh / 2;
    panel_.text(x, y, p.choices.empty() ? "Esc: stop" : p.choices.size() > 1 ? "Left Right: choose   Enter: answer   Esc: stop" : "Enter: answer   Esc: stop", DIM);
}

void Viewer::draw_panel() {
    panel_dirty_ = false;
    panel_drawn_ = std::chrono::steady_clock::now();
    if (!ui_ok_) return;
    // (the options are the editor's window; drawn in letters here only without it)
    if (menu_.is_open() && !editor_.ok()) return draw_menu();
    if (!show_panel_ || menu_.is_open() || editor_on() || client_w_ <= 0 || client_h_ <= 0) {   // (the editor says it all in its own way)
        panel_w_ = 0;
        ui_.hide();
        return;
    }
    const int font = std::clamp(client_h_ / 52, 13, 20);
    if (!panel_.begin(client_w_, client_h_, font)) return;
    const int lh = panel_.line_height(), pad = font;
    panel_w_ = std::min(client_w_, 34 * font);
    panel_.box(0, 0, panel_w_, client_h_);
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    int y = pad;
    auto line = [&](const std::string& s, uint32_t color = 0xD8DCE0) {
        panel_.text(pad, y, s, color);
        y += lh;
    };
    // A setting, its value and the key that changes it
    auto setting = [&](const char* name, const std::string& value, const char* keys) {
        panel_.text(pad, y, name, DIM);
        panel_.text(pad + 9 * font, y, value, INK);
        panel_.text(panel_w_ - pad - panel_.text_width(keys), y, keys, TITLE);
        y += lh;
    };

    line("NICO ENGINE  capture viewer", TITLE);
    if (session_.playing()) {   // the game going: what the keys are, and nothing of a frame that is gone at once
        line(strf("%s  running in the engine", game_->name));
        if (!session_.seen()) line("Starting: its power-on tests go by unseen...", GOOD);
        y += lh / 2;
        line("THE CABINET'S CONTROLS", TITLE);
        for (const std::string& keys : session_.running()->keys()) line(keys, DIM);
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (const nico::Pad& pad = devices_.pad(i); pad.connected) line(strf("Pad %d: %s", i + 1, pad.name.c_str()), GOOD);
        y += lh / 2;
        if (!edits_.mod().empty()) line(edits_.on() ? strf("Mod on: %zu edits (M: off)", edits_.mod().edits().size()) : "Mod off: the game as it is (M: on)", edits_.on() ? GOOD : WARN);
        line("F5, Esc: hold the game", INK);
        line("Held, the frame it stopped on is the viewer's:", DIM);
        line("fly around it, click its models, see its textures", DIM);
        y += lh / 2;
        line(width_line(), INK);
        if (has_pack_)
            line(pack_ == nico::PackUse::all() ? "T: pack on: its textures, sharp letters and HUD"
                 : pack_ == nico::PackUse{}    ? "T: pack off: the picture as the arcade's"
                 : pack_.textures              ? "T: pack: its textures only (F1 has both)"
                                               : "T: pack: its letters and HUD only (F1 has both)",
                 INK);
        line("F1: options (pad: both sticks pressed)", INK);
        line("Tab: panel   F11: full screen   F12: shot", DIM);
        if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
        return;
    }
    line(strf("%s  %s", game_->name, session_.on_frame() ? "held (F5 goes on)" : base_name(capture_path_).c_str()));
    line(strf("frame %llu: %zu viewports, %zu models, %zu polygons", (unsigned long long)base_.number, base_.views.size(),
                base_.models.size(), base_.polygons),
         DIM);
    if (!data_ok_) line("No vrom.bin: the models kept in ROM are missing", WARN);
    y += lh / 2;
    setting("View", opt_.mode == nico::Shading::Normal ? "as the game draws it" : opt_.mode == nico::Shading::Flat ? "no textures" : "wire frame",
            "1 2 3");
    setting("Culled faces", opt_.culled ? "shown" : "hidden", "B");
    setting("HUD", opt_.overlays ? "shown" : "hidden", "H");
    setting("2D backdrop", opt_.behind ? "shown" : "hidden", "K");
    setting("Pack", !has_pack_ ? "none"
                    : pack_ == nico::PackUse::all() ? "on: textures, sharp letters and HUD"
                    : pack_ == nico::PackUse{}      ? "off"
                    : pack_.textures                ? "its textures only"
                                                    : "its letters and HUD only",
            "T");
    setting("Options", "the picture, the sound, the controls", "F1");
    setting("Mod", edits_.bad() ? "its file cannot be read" : edits_.mod().empty() ? "nothing changed" : strf("%zu edits%s", edits_.mod().edits().size(), edits_.on() ? "" : " (off)"),
            "M");
    if (opt_.solo < 0) {
        setting("Viewports", "all", "V");
    } else {
        const nico::View& v = base_.views[size_t(opt_.solo)];
        setting("Viewports", strf("only %d (priority %d%s)", opt_.solo, v.layer, v.role == nico::View::Role::World ? ", world" : ""), "V");
    }
    setting("Camera", camera_.free() ? strf("free, %.0f m/s", camera_.speed()) : "the game's", "R");
    if (const nico::View* v = main_view()) {
        float across, down;
        nico::view_angles(seen_, *v, layout(), across, down);
        const float degrees = 2 * 57.29578f;
        setting("Field of view", strf("%.0f x %.0f deg%s", std::atan(across) * degrees, std::atan(down) * degrees,
                                      camera_.camera().lens == 1 ? " (the game's)" : ""), "- +");
    }
    y += lh / 2;

    const int bottom = client_h_ - pad - 11 * lh;   // the help and the status line below
    if (const nico::Model* m = selected()) {
        const nico::View& v = base_.views[m->view];
        line("SELECTED MODEL", TITLE);
        line(strf("0x%06X  %s", m->id, m->id < 0x100000 ? "polygon RAM" : "VROM"));
        line(strf("%u polygons, %u vertices, %.1f m across", m->polygons, bounds_.vertices, bounds_.radius * 2), DIM);
        line(strf("viewport %u, priority %d%s", m->view, v.layer, v.role == nico::View::Role::Overlay ? " (HUD)" : role_name(v.role)), DIM);
        line(strf("instance %08X, %zu of it in this frame", m->key, edits_.copies(m->id)), DIM);
        for (const nico::Edit* e : {edits_.own_edit(), edits_.mod().find(m->id)}) {
            if (!e) continue;
            std::string edit = e->hidden ? "hidden" : "";
            if (e->moved()) edit += strf("%smoved %.2f, %.2f, %.2f", edit.empty() ? "" : ", ", e->move[0], e->move[1], e->move[2]);
            if (e->turned()) edit += strf("%srotated", edit.empty() ? "" : ", ");
            if (e->scaled()) edit += strf("%sscaled", edit.empty() ? "" : ", ");
            if (edit.empty()) edit = "\"" + e->name + "\"";
            line((e->one() ? "Mod, this copy: " : "Mod, every copy: ") + edit + (edits_.on() ? "" : " (off)"), edits_.on() ? GOOD : WARN);
        }
        line(edits_.one_copy() ? "Edits: to this copy alone (C)" : "Edits: to every copy of it (C)", DIM);
        y += lh / 2;
        line(textures_.empty() ? "No textures" : strf("TEXTURES (%zu)", textures_.size()), TITLE);
        const int thumb = 2 * lh + lh / 2;
        size_t drawn = 0;
        for (const nico::real3d::TextureUse& t : textures_) {
            if (y + thumb + lh > bottom) break;
            panel_.image(pad, y, thumb, t.rgba.data(), t.word.w, t.word.h);
            int tx = pad + thumb + font / 2;
            panel_.text(tx, y, nico::real3d::texture_file_name(t.hash), INK);
            panel_.text(tx, y + lh, strf("%dx%d  format %u  %u triangles", t.word.w, t.word.h, t.word.format, t.triangles), DIM);
            if (t.in_pack) {
                const char* tag = "in pack";
                panel_.text(panel_w_ - pad - panel_.text_width(tag), y + lh, tag, GOOD);
            }
            y += thumb + lh / 3;
            drawn++;
        }
        if (drawn < textures_.size()) line(strf("... and %zu more (X saves them all)", textures_.size() - drawn), DIM);
    } else {
        line("Click a model to select it", DIM);
    }

    y = bottom;
    line("Right button: look (wheel: speed)   W A S D Q E: fly", DIM);
    line("Alt + left, middle, right button: orbit, pan, zoom", DIM);
    line("Wheel: zoom   F: go to it   Ctrl+click, Esc: let go", DIM);
    line("Shift: faster   Ctrl: slower   - +: field of view", DIM);
    line("X: save textures   O: open   F12: shot   Tab: panel", DIM);
    line("F2: the editor (menus, panels about the picture)", DIM);
    line(width_line() + "   F11: full screen", DIM);
    line("Del: hide it   Arrows, PgUp PgDn: move it", DIM);
    line("C: this copy alone, or every copy of the model", DIM);
    line("Backspace: as it was (Ctrl: all)   Ctrl+Z, Y: undo", DIM);
    line(session_.started() ? (session_.on_frame() ? "F5: the game goes on" : "F5: back to the game") : nico_can_run(game_) ? "F5: run the game" : "", session_.started() ? INK : DIM);
    if (!status_.empty()) {
        // (what does not fit is in the console)
        std::string s = status_;
        size_t fit = size_t(std::max(8, (panel_w_ - 2 * pad) / std::max(1, panel_.text_width("0"))));
        if (s.size() > fit) s = s.substr(0, fit - 3) + "...";
        line(s, status_warning_ ? WARN : GOOD);
    }
    if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
}
