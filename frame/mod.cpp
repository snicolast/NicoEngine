#include "mod.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nico {

namespace {

constexpr int VERSION = 1;
constexpr size_t HISTORY = 256;

// A model's axes as the columns of a matrix, and its inverse. Axes that span
// no space (a model whose adapter knows none) count as the frame's own
struct Axes {
    double m[9], inv[9];
    explicit Axes(const Model& model) {
        for (int i = 0; i < 9; i++) m[i] = model.axes[i];
        if (!invert()) {
            const double same[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            memcpy(m, same, sizeof(m));
            memcpy(inv, same, sizeof(inv));
        }
    }
    // step = move[0] x + move[1] y + move[2] z, the axes x, y, z being m's rows
    void out(const float* move, float* step) const {
        for (int i = 0; i < 3; i++) step[i] = float(move[0] * m[i] + move[1] * m[3 + i] + move[2] * m[6 + i]);
    }
    void in(const float* step, float* move) const {
        for (int k = 0; k < 3; k++) move[k] = float(inv[k * 3] * step[0] + inv[k * 3 + 1] * step[1] + inv[k * 3 + 2] * step[2]);
    }

private:
    bool invert() {
        const double *x = m, *y = m + 3, *z = m + 6;
        const double yz[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
        const double zx[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
        const double xy[3] = {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
        const double det = x[0] * yz[0] + x[1] * yz[1] + x[2] * yz[2];
        if (!(std::fabs(det) > 1e-6)) return false;
        for (int i = 0; i < 3; i++) inv[i] = yz[i] / det, inv[3 + i] = zx[i] / det, inv[6 + i] = xy[i] / det;
        return true;
    }
};

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The words of a line, a # and what follows it left out
std::vector<std::string> words_of(const std::string& line) {
    std::vector<std::string> words;
    std::string text = line.substr(0, line.find('#'));
    for (size_t at = 0;;) {
        size_t from = text.find_first_not_of(" \t\r\n", at);
        if (from == std::string::npos) break;
        at = text.find_first_of(" \t\r\n", from);
        words.push_back(text.substr(from, at == std::string::npos ? at : at - from));
        if (at == std::string::npos) break;
    }
    return words;
}

bool to_id(const std::string& word, uint32_t& id) {
    char* end = nullptr;
    unsigned long long n = strtoull(word.c_str(), &end, 0);
    if (word.empty() || *end || n > 0xFFFFFFFFull || word[0] == '-') return false;
    id = uint32_t(n);
    return true;
}

bool to_number(const std::string& word, float& value) {
    char* end = nullptr;
    value = strtof(word.c_str(), &end);
    return !word.empty() && !*end && std::isfinite(value);
}

}   // namespace

const Edit* Mod::find(uint32_t id) const {
    auto it = std::lower_bound(edits_.begin(), edits_.end(), id, [](const Edit& e, uint32_t i) { return e.id < i; });
    return it != edits_.end() && it->id == id ? &*it : nullptr;
}

Edit& Mod::at(uint32_t id) {
    auto it = std::lower_bound(edits_.begin(), edits_.end(), id, [](const Edit& e, uint32_t i) { return e.id < i; });
    if (it == edits_.end() || it->id != id) {
        it = edits_.insert(it, Edit{});
        it->id = id;
    }
    return *it;
}

void Mod::tidy(uint32_t id) {
    const Edit* e = find(id);
    if (e && e->none()) edits_.erase(edits_.begin() + (e - edits_.data()));
}

void Mod::hide(uint32_t id, bool hidden) {
    at(id).hidden = hidden;
    tidy(id);
}

void Mod::move(uint32_t id, const float by[3]) {
    Edit& e = at(id);
    for (int i = 0; i < 3; i++)
        if (std::isfinite(by[i])) e.move[i] += by[i];
    tidy(id);
}

void Mod::restore(uint32_t id) {
    if (const Edit* e = find(id)) edits_.erase(edits_.begin() + (e - edits_.data()));
}

size_t apply(const Mod& mod, Frame& frame, Hidden hidden) {
    if (mod.empty()) return 0;
    size_t changed = 0;
    for (Model& m : frame.models) {
        const Edit* e = mod.find(m.id);
        if (!e) continue;
        changed++;
        float step[3] = {0, 0, 0};
        if (e->moved()) {
            Axes(m).out(e->move, step);
            for (int i = 0; i < 3; i++) m.origin[i] += step[i], m.moved[i] += step[i];
        }
        const bool gone = e->hidden && hidden == Hidden::Gone;
        m.hidden = e->hidden && !gone;
        for (Range r : {m.opaque, m.translucent, m.culled}) {
            if (r.first >= frame.vertices.size()) continue;
            const size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
            if (gone) {
                float at[3];
                memcpy(at, frame.vertices[r.first].pos, sizeof(at));
                for (size_t i = r.first; i < end; i++) memcpy(frame.vertices[i].pos, at, sizeof(at));
            } else {
                for (size_t i = r.first; i < end; i++)
                    for (int c = 0; c < 3; c++) frame.vertices[i].pos[c] += step[c];
            }
        }
    }
    return changed;
}

void along_axes(const Model& model, const float step[3], float move[3]) { Axes(model).in(step, move); }
void in_frame(const Model& model, const float move[3], float step[3]) { Axes(model).out(move, step); }

std::string mod_text(const Mod& mod) {
    char line[160];
    snprintf(line, sizeof(line), "nico mod %d\n", VERSION);
    std::string text = "# Nico Engine: what this Mod changes of the game. A line a model, named by its id\n";
    text += line;
    if (!mod.game.empty()) text += "game " + mod.game + "\n";
    for (const Edit& e : mod.edits()) {
        if (e.hidden) {
            snprintf(line, sizeof(line), "hide 0x%06X\n", e.id);
            text += line;
        }
        if (e.moved()) {
            snprintf(line, sizeof(line), "move 0x%06X %.9g %.9g %.9g\n", e.id, double(e.move[0]), double(e.move[1]), double(e.move[2]));
            text += line;
        }
    }
    return text;
}

bool mod_from_text(const std::string& text, Mod& mod, std::string& error) {
    Mod read;
    bool headed = false;
    int number = 0;
    auto bad = [&](const std::string& why) {
        error = "line " + std::to_string(number) + ": " + why;
        return false;
    };
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        number++;
        const std::vector<std::string> w = words_of(line);
        if (w.empty()) continue;
        if (!headed) {
            if (w.size() != 3 || w[0] != "nico" || w[1] != "mod") return bad("not a Mod of Nico Engine (it starts with \"nico mod 1\")");
            if (atoi(w[2].c_str()) != VERSION) return bad("a Mod of version " + w[2] + ": this engine reads version " + std::to_string(VERSION));
            headed = true;
        } else if (w[0] == "game" && w.size() == 2) {
            read.game = w[1];
        } else if (w[0] == "hide" && w.size() == 2) {
            uint32_t id;
            if (!to_id(w[1], id)) return bad("\"" + w[1] + "\" is not a model's id");
            read.hide(id, true);
        } else if (w[0] == "move" && w.size() == 5) {
            uint32_t id;
            float by[3];
            if (!to_id(w[1], id)) return bad("\"" + w[1] + "\" is not a model's id");
            for (int i = 0; i < 3; i++)
                if (!to_number(w[size_t(2 + i)], by[i])) return bad("\"" + w[size_t(2 + i)] + "\" is not a number");
            read.move(id, by);
        } else {
            return bad("\"" + trimmed(line) + "\" is not understood");
        }
    }
    if (!headed) {
        number = 1;
        return bad("not a Mod of Nico Engine (it starts with \"nico mod 1\")");
    }
    mod = std::move(read);
    return true;
}

ModFile load_mod(const std::string& path, Mod& mod, std::string& error) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return ModFile::Missing;
    std::string text;
    char buf[4096];
    for (size_t n; text.size() < (16u << 20) && (n = fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, n);
    const bool failed = ferror(f) != 0;
    fclose(f);
    if (failed) {
        error = "it cannot be read";
        return ModFile::Bad;
    }
    return mod_from_text(text, mod, error) ? ModFile::Read : ModFile::Bad;
}

bool save_mod(const std::string& path, const Mod& mod) {
    // (whole or not at all: written beside it first, then put in its place)
    const std::string text = mod_text(mod), beside = path + ".new";
    FILE* f = fopen(beside.c_str(), "wb");
    if (!f) return false;
    const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
    if (fclose(f) != 0 || !written) {
        remove(beside.c_str());
        return false;
    }
    remove(path.c_str());   // (rename does not replace a file on Windows)
    if (rename(beside.c_str(), path.c_str()) != 0) {
        remove(beside.c_str());
        return false;
    }
    return true;
}

void History::before(const Mod& mod) {
    if (!past_.empty() && past_.back() == mod && future_.empty()) return;
    if (past_.size() >= HISTORY) past_.erase(past_.begin());
    past_.push_back(mod);
    future_.clear();
}

bool History::undo(Mod& mod) {
    // (a change that was begun and left nothing changed is no step)
    while (!past_.empty() && past_.back() == mod) past_.pop_back();
    if (past_.empty()) return false;
    future_.push_back(mod);
    mod = std::move(past_.back());
    past_.pop_back();
    return true;
}

bool History::redo(Mod& mod) {
    if (future_.empty()) return false;
    past_.push_back(mod);
    mod = std::move(future_.back());
    future_.pop_back();
    return true;
}

}   // namespace nico
