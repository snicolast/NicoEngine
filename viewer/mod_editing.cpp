// Editing the Mod of the game in hand from the viewer (mod_editing.h)
#include "mod_editing.h"

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

namespace viewer {

namespace {

std::string strf(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return buf;
}

}   // namespace

nico::ModFile ModEditing::load(const std::string& path, const std::string& game, std::string& error) {
    path_ = path;
    mod_ = nico::Mod{};
    history_.clear();
    on_ = true;
    moving_ = false;
    nico::Mod read;
    nico::ModFile file = nico::load_mod(path_, read, error);
    if (file == nico::ModFile::Read && !read.game.empty() && read.game != game) {
        file = nico::ModFile::Bad;
        error = "it is a Mod for another game (" + read.game + ")";
    }
    bad_ = file == nico::ModFile::Bad;
    if (file == nico::ModFile::Read) mod_ = std::move(read);
    mod_.game = game;
    return file;
}

void ModEditing::lay_over(nico::Frame& seen) {
    own_.clear();
    if (on_) nico::apply(mod_, seen, nico::Hidden::Marked, &own_);
}

const nico::Model* ModEditing::selected() const {
    const nico::Frame& f = host_.frame();
    const int n = host_.selected();
    return n >= 0 && size_t(n) < f.models.size() ? &f.models[size_t(n)] : nullptr;
}

size_t ModEditing::copies(uint32_t id) const {
    size_t n = 0;
    for (const nico::Model& m : host_.frame().models) n += m.id == id;
    return n;
}

const nico::Edit* ModEditing::own_edit() const {
    const nico::Model* m = selected();
    if (!m) return nullptr;
    if (moving_ && moving_which_.one()) return mod_.find(moving_which_);
    const size_t n = size_t(host_.selected());
    if (n >= own_.size() || own_[n] < 0 || size_t(own_[n]) >= mod_.edits().size()) return nullptr;
    const nico::Edit& e = mod_.edits()[size_t(own_[n])];
    return e.one() && e.id == m->id ? &e : nullptr;
}

// What an edit to the selected model is to: the copy alone or every copy
// (C). The copy's own edit if it has one, or else what names the copy, for
// a new one. false: this copy alone cannot be edited (said why)
bool ModEditing::which(nico::Which& it) {
    const nico::Model* m = selected();
    if (!m) return false;
    it = nico::Which(m->id);
    if (!one_copy_) return true;
    if (const nico::Edit* e = own_edit()) {
        it = *e;
        return true;
    }
    // (what is not in the world, a gauge or the car in a view of its own, has no copies to tell apart)
    const size_t n = size_t(host_.selected());
    if (!nico::placed(host_.frame(), n)) return true;
    it.around = nico::around(host_.frame(), n);
    if (it.one()) return true;
    host_.say(strf("This copy of model 0x%06X cannot be told from the others here: too little stands around it, or they stand alike. C: edit every copy", m->id), true);
    return false;
}

// An edit wants a selected model and a Mod that can be written
bool ModEditing::can_edit() {
    if (!selected()) {
        host_.say("Click a model first", true);
        return false;
    }
    if (bad_) {
        host_.say("The Mod's file cannot be read: put it right or delete it (" + path_ + ")", true);
        return false;
    }
    const bool turned_on = !on_;   // (own_ is of the frame in hand with the Mod as it is now)
    on_ = true;
    host_.up_to_date(turned_on);
    return true;
}

// After each change to the Mod: it is on, in its file, and on screen
void ModEditing::edited(const std::string& what) {
    on_ = true;
    std::error_code ec;
    const std::filesystem::path folder = std::filesystem::path(path_).parent_path();
    if (!folder.empty()) std::filesystem::create_directories(folder, ec);
    if (nico::save_mod(path_, mod_)) host_.say(what, false);
    else host_.say(what + ", but the Mod could not be written to " + path_, true);
    host_.changed();
}

void ModEditing::hide_selected() {
    end_move();
    if (!can_edit()) return;
    const uint32_t id = selected()->id;
    const size_t n = copies(id);
    nico::Which it;
    // One that is hidden is shown again, by whichever edit hides it
    const nico::Edit* own = own_edit();
    const nico::Edit* all = mod_.find(id);
    const bool shown = !(own && own->hidden) && !(all && all->hidden);
    if (shown) {
        if (!which(it)) return;
    } else {
        it = own && own->hidden ? nico::Which(*own) : nico::Which(id);
    }
    history_.before(mod_);
    mod_.hide(it, shown);
    std::string what = strf("Model 0x%06X %s", id, shown ? "hidden" : "shown again");
    if (it.one()) what += ": this copy alone";
    else if (n > 1) what += strf(": all %zu of it in this frame", n);
    edited(what + (shown ? " (its red lines can be clicked: Del shows it again)" : ""));
}

void ModEditing::restore_selected() {
    end_move();
    if (!can_edit()) return;
    const uint32_t id = selected()->id;
    nico::Which it;
    const nico::Edit* own = own_edit();
    const bool every = mod_.find(id) != nullptr;
    if (!own && !every) return host_.say(strf("Model 0x%06X is as the game has it", id), false);
    it = own && (one_copy_ || !every) ? nico::Which(*own) : nico::Which(id);
    history_.before(mod_);
    mod_.restore(it);
    edited(strf("Model 0x%06X is as the game has it again%s", id, it.one() ? ": this copy" : copies(id) > 1 ? ": every copy" : ""));
}

void ModEditing::restore(const nico::Which& it) {
    end_move();
    history_.before(mod_);
    mod_.restore(it);
    edited(strf("Model 0x%06X is as the game has it again%s (Ctrl+Z undoes it)", it.id, it.one() ? ": that copy" : ""));
}

void ModEditing::clear() {
    if (bad_) return host_.say("The Mod's file cannot be read: put it right or delete it (" + path_ + ")", true);
    end_move();
    if (mod_.empty()) return host_.say("The Mod changes nothing", false);
    const size_t n = mod_.edits().size();
    history_.before(mod_);
    mod_.clear();
    edited(strf("The Mod emptied: all %zu of its edits taken away (Ctrl+Z brings them back)", n));
}

void ModEditing::undo(bool again) {
    if (bad_) return;
    end_move();
    if (!(again ? history_.redo(mod_) : history_.undo(mod_))) return host_.say(again ? "Nothing to do again" : "Nothing to undo", true);
    edited(strf("%s: the Mod has %zu edits", again ? "Done again" : "Undone", mod_.edits().size()));
}

void ModEditing::name_selected(const std::string& name) {
    end_move();
    nico::Which it;
    if (!can_edit() || !which(it)) return;
    const nico::Edit* e = mod_.find(it);
    if ((e ? e->name : std::string()) == name) return;
    history_.before(mod_);
    mod_.name(it, name);
    e = mod_.find(it);
    edited(e && !e->name.empty() ? strf("Model 0x%06X is \"%s\" in the Scene%s", it.id, e->name.c_str(), it.one() ? " (this copy)" : "")
                                 : strf("Model 0x%06X has no name now", it.id));
}

bool ModEditing::begin_move() {
    if (moving_) return true;
    if (!can_edit() || !which(moving_which_)) return false;
    history_.before(mod_);
    moving_ = true;
    return true;
}

void ModEditing::move(const float by[3]) {
    if (!moving_) return;
    mod_.move(moving_which_, by);
    host_.changed();
}

void ModEditing::end_move() {
    if (!moving_) return;
    moving_ = false;
    const nico::Model* m = selected();
    const nico::Edit* e = m ? mod_.find(moving_which_) : nullptr;
    if (!m) return edited("Moved");
    const size_t n = copies(m->id);
    std::string what = e && e->moved() ? strf("Model 0x%06X moved %.2f, %.2f, %.2f along its own axes", m->id, e->move[0], e->move[1], e->move[2])
                                       : strf("Model 0x%06X back where the game has it", m->id);
    if (moving_which_.one()) what += ": this copy alone";
    else if (n > 1) what += strf(": all %zu of it in this frame", n);
    edited(what);
}

bool ModEditing::begin_transform(nico::Which& it) {
    if (!can_edit() || !which(it)) return false;
    history_.before(mod_);
    return true;
}

void ModEditing::place(const nico::Which& it, const float move[3], const float turn[3], const float scale[3]) {
    mod_.place(it, move, turn, scale);
}

void ModEditing::end_transform(const nico::Which& it) {
    if (history_.forget(mod_)) return;   // (a click that changed nothing)
    const nico::Edit* e = mod_.find(it);
    std::string what = strf("Model 0x%06X", it.id);
    if (e && !e->name.empty()) what = e->name + strf(" (0x%06X)", it.id);
    if (!e || (!e->moved() && !e->shaped())) {
        what += " as the game has it";
    } else {
        if (e->moved()) what += strf(": moved %.2f, %.2f, %.2f", e->move[0], e->move[1], e->move[2]);
        if (e->turned()) what += strf("%s turned %.1f°, %.1f°, %.1f°", e->moved() ? "," : ":", e->turn[0], e->turn[1], e->turn[2]);
        if (e->scaled()) what += strf("%s scaled %.2f, %.2f, %.2f", e->moved() || e->turned() ? "," : ":", e->scale[0], e->scale[1], e->scale[2]);
    }
    if (it.one()) what += " (this copy alone)";
    else if (copies(it.id) > 1) what += strf(" (all %zu of it in this frame)", copies(it.id));
    edited(what);
}

}   // namespace viewer
