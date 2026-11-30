#include "mod.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nico {

namespace {

constexpr int VERSION = 1, VERSION_COPIES = 2, VERSION_SHAPES = 3;   // (with edits to one copy alone; with names, turns and scales)
constexpr size_t HISTORY = 256;

// What names a copy: so many of the places around it at most, chosen among
// the nearest ones, and no fewer; a place is another model's at least so far
// from the copy
constexpr size_t AROUND = 12, CONSIDERED = 48, FEWEST = 3;
constexpr double APART = 0.1;

// How near a place a model has to be to be the one that was there: the
// game places a model the same from frame to frame but for its arithmetic
double within(const float at[3]) {
    const double far = std::sqrt(double(at[0]) * at[0] + double(at[1]) * at[1] + double(at[2]) * at[2]);
    return std::min(0.03 + 0.01 * far, 0.45);
}
// The copy is the one with models at this many of its `spots` places, and no other with as many
size_t enough(size_t spots) { return std::max<size_t>(2, (spots * 3 + 4) / 5); }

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

// Where the models of a frame are along the world's axes, each view of the
// world by itself: from where the game's camera is, so only how far one is
// from another means anything
class Places {
public:
    explicit Places(const Frame& frame) : frame_(frame), at_(frame.models.size()) {
        for (size_t i = 0; i < frame.models.size(); i++) {
            if (!known(i)) continue;
            const Model& m = frame.models[i];
            const View& v = frame.views[m.view];
            for (int k = 0; k < 3; k++) at_[i].p[k] = double(v.world_axes[3 * k]) * m.origin[0] + double(v.world_axes[3 * k + 1]) * m.origin[1] + double(v.world_axes[3 * k + 2]) * m.origin[2];
            int64_t c[3];
            for (int k = 0; k < 3; k++) c[k] = cell(at_[i].p[k]);
            cells_.push_back({key(m.view, c), uint32_t(i)});
            ids_.push_back({m.id, uint32_t(i)});
        }
        std::sort(cells_.begin(), cells_.end());
        std::sort(ids_.begin(), ids_.end());
    }

    // In a view of the world whose axes are known
    bool known(size_t model) const {
        if (model >= frame_.models.size()) return false;
        const Model& m = frame_.models[model];
        if (m.view >= frame_.views.size()) return false;
        const View& v = frame_.views[m.view];
        if (v.role != View::Role::World) return false;
        for (int k = 0; k < 3; k++) {
            const float* a = v.world_axes + 3 * k;
            const float length = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
            if (!(length > 0.25f && length < 4.0f) || !std::isfinite(m.origin[k]) || !(std::fabs(m.origin[k]) < 1e9f)) return false;
        }
        return true;
    }
    const double* at(size_t model) const { return at_[model].p; }

    // Some model of the view is at `p`, give or take `reach` (under 1)
    bool any(uint32_t view, const double p[3], double reach) const {
        int64_t lo[3], hi[3], c[3];
        for (int k = 0; k < 3; k++) lo[k] = cell(p[k] - reach), hi[k] = cell(p[k] + reach);
        for (c[0] = lo[0]; c[0] <= hi[0]; c[0]++)
            for (c[1] = lo[1]; c[1] <= hi[1]; c[1]++)
                for (c[2] = lo[2]; c[2] <= hi[2]; c[2]++) {
                    const uint64_t k = key(view, c);
                    for (auto it = std::lower_bound(cells_.begin(), cells_.end(), std::pair<uint64_t, uint32_t>{k, 0}); it != cells_.end() && it->first == k; ++it) {
                        if (frame_.models[it->second].view != view) continue;
                        const double* q = at_[it->second].p;
                        const double d[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]};
                        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] <= reach * reach) return true;
                    }
                }
        return false;
    }
    // A copy with a model at `spot` from it (`slack`: how many times the usual give)
    bool has(size_t copy, const Spot& spot, double slack = 1) const {
        const double* from = at_[copy].p;
        const double p[3] = {from[0] + spot.at[0], from[1] + spot.at[1], from[2] + spot.at[2]};
        return any(frame_.models[copy].view, p, slack * within(spot.at));
    }
    size_t count(size_t copy, const std::vector<Spot>& spots, double slack = 1) const {
        size_t n = 0;
        for (const Spot& s : spots) n += has(copy, s, slack);
        return n;
    }

    // The known copies of a model, each given to `fn`
    template <typename Fn>
    void copies(uint32_t id, Fn&& fn) const {
        for (auto it = std::lower_bound(ids_.begin(), ids_.end(), std::pair<uint32_t, uint32_t>{id, 0}); it != ids_.end() && it->first == id; ++it) fn(size_t(it->second));
    }

    // The copy `which` names: the one with models at the most of its places,
    // enough of them and more than any other copy has. -1: none is
    int named(const Which& which) const {
        int best = -1;
        size_t most = 0, next = 0;
        copies(which.id, [&](size_t copy) {
            const size_t n = count(copy, which.around);
            if (n > most) next = most, most = n, best = int(copy);
            else if (n > next) next = n;
        });
        return best >= 0 && most >= enough(which.around.size()) && next < most ? best : -1;
    }

private:
    struct At {
        double p[3] = {0, 0, 0};
    };
    static int64_t cell(double x) { return int64_t(std::floor(std::max(-4e9, std::min(4e9, x)))); }
    static uint64_t key(uint32_t view, const int64_t c[3]) {
        return (uint64_t(view) << 60) ^ ((uint64_t(c[0]) & 0xFFFFF) << 40) ^ ((uint64_t(c[1]) & 0xFFFFF) << 20) ^ (uint64_t(c[2]) & 0xFFFFF);
    }
    const Frame& frame_;
    std::vector<At> at_;
    std::vector<std::pair<uint64_t, uint32_t>> cells_;   // the models by the cell (a unit a side) they are in
    std::vector<std::pair<uint32_t, uint32_t>> ids_;     // and by what they are
};

std::string trimmed_name(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// An edit's turn and scale done to a model's triangles, about its origin
// along its axes (its normals turned alike, and their length kept)
void shape(Frame& frame, const Model& m, const Edit& e) {
    const Axes axes(m);
    double r[9];
    turn_matrix(e.turn, r);
    for (Range range : {m.opaque, m.translucent, m.culled}) {
        if (range.first >= frame.vertices.size()) continue;
        const size_t end = std::min<size_t>(frame.vertices.size(), size_t(range.first) + range.count);
        for (size_t i = range.first; i < end; i++) {
            Vertex& v = frame.vertices[i];
            float d[3], l[3], out[3];
            for (int c = 0; c < 3; c++) d[c] = v.pos[c] - m.origin[c];
            axes.in(d, l);
            for (int c = 0; c < 3; c++) l[c] *= e.scale[c];
            const float t[3] = {float(r[0] * l[0] + r[1] * l[1] + r[2] * l[2]), float(r[3] * l[0] + r[4] * l[1] + r[5] * l[2]),
                                float(r[6] * l[0] + r[7] * l[1] + r[8] * l[2])};
            axes.out(t, out);
            for (int c = 0; c < 3; c++) v.pos[c] = m.origin[c] + out[c];
            // (how far it went since the frame before: turned and scaled alike)
            axes.in(v.moved, l);
            for (int c = 0; c < 3; c++) l[c] *= e.scale[c];
            const float w[3] = {float(r[0] * l[0] + r[1] * l[1] + r[2] * l[2]), float(r[3] * l[0] + r[4] * l[1] + r[5] * l[2]),
                                float(r[6] * l[0] + r[7] * l[1] + r[8] * l[2])};
            axes.out(w, v.moved);
            // (a normal: the scale's inverse, so it stays square to the surface)
            const float length = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
            if (!(length > 0)) continue;
            axes.in(v.normal, l);
            for (int c = 0; c < 3; c++) l[c] /= e.scale[c];
            const float n[3] = {float(r[0] * l[0] + r[1] * l[1] + r[2] * l[2]), float(r[3] * l[0] + r[4] * l[1] + r[5] * l[2]),
                                float(r[6] * l[0] + r[7] * l[1] + r[8] * l[2])};
            axes.out(n, out);
            const float now = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
            if (now > 0)
                for (int c = 0; c < 3; c++) v.normal[c] = out[c] * length / now;
        }
    }
}

float kept_scale(float s) { return std::isfinite(s) ? std::clamp(s, 0.001f, 1000.0f) : 1.0f; }

// A name as a line of the file can hold it
std::string fit_name(const std::string& name) {
    std::string out;
    for (char c : name)
        if (c != '#' && c != '\n' && c != '\r') out += c == '\t' ? ' ' : c;
    return trimmed_name(out);
}

struct ById {
    bool operator()(const Edit& e, uint32_t id) const { return e.id < id; }
    bool operator()(uint32_t id, const Edit& e) const { return id < e.id; }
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

// A line after its first `words` words (a # and what follows it left out)
std::string rest_of(const std::string& line, int words) {
    std::string text = line.substr(0, line.find('#'));
    size_t at = 0;
    for (int i = 0; i < words; i++) {
        at = text.find_first_not_of(" \t\r\n", at);
        if (at == std::string::npos) return "";
        at = text.find_first_of(" \t\r\n", at);
        if (at == std::string::npos) return "";
    }
    return trimmed(text.substr(at));
}

}   // namespace

void turn_matrix(const float degrees[3], double r[9]) {
    const double k = 3.14159265358979323846 / 180.0;
    const double cx = std::cos(degrees[0] * k), sx = std::sin(degrees[0] * k);
    const double cy = std::cos(degrees[1] * k), sy = std::sin(degrees[1] * k);
    const double cz = std::cos(degrees[2] * k), sz = std::sin(degrees[2] * k);
    const double rx[9] = {1, 0, 0, 0, cx, -sx, 0, sx, cx};
    const double ry[9] = {cy, 0, sy, 0, 1, 0, -sy, 0, cy};
    const double rz[9] = {cz, -sz, 0, sz, cz, 0, 0, 0, 1};
    double xz[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            xz[i * 3 + j] = rx[i * 3] * rz[j] + rx[i * 3 + 1] * rz[3 + j] + rx[i * 3 + 2] * rz[6 + j];
        }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i * 3 + j] = ry[i * 3] * xz[j] + ry[i * 3 + 1] * xz[3 + j] + ry[i * 3 + 2] * xz[6 + j];
}


void turn_degrees(const double r[9], float degrees[3]) {
    // R = Ry Rx Rz: r[5] = -sin x, r[2] = sin y cos x, r[8] = cos y cos x, r[3] = cos x sin z, r[4] = cos x cos z
    const double k = 180.0 / 3.14159265358979323846;
    const double sx = std::clamp(-r[5], -1.0, 1.0);
    double x = std::asin(sx), y, z;
    if (std::sqrt(r[3] * r[3] + r[4] * r[4]) > 1e-6) {
        y = std::atan2(r[2], r[8]);
        z = std::atan2(r[3], r[4]);
    } else {   // (x a quarter round: y and z turn about the same line, all of it y)
        y = std::atan2(-r[6], r[0]);
        z = 0;
    }
    const double out[3] = {x * k, y * k, z * k};
    for (int i = 0; i < 3; i++) {
        degrees[i] = float(out[i]);
        if (std::fabs(degrees[i]) < 1e-4f) degrees[i] = 0;   // (no -0 nor 1e-15 left over)
    }
}

void turn_more(const float degrees[3], int axis, float by, float out[3]) {
    double r[9], q[9], t[9];
    turn_matrix(degrees, r);
    float about[3] = {0, 0, 0};
    about[std::clamp(axis, 0, 2)] = by;
    turn_matrix(about, q);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) t[i * 3 + j] = r[i * 3] * q[j] + r[i * 3 + 1] * q[3 + j] + r[i * 3 + 2] * q[6 + j];
    turn_degrees(t, out);
}

bool Mod::copies() const {
    for (const Edit& e : edits_)
        if (e.one()) return true;
    return false;
}

const Edit* Mod::find(const Which& which) const {
    const auto range = std::equal_range(edits_.begin(), edits_.end(), which.id, ById{});
    for (auto it = range.first; it != range.second; ++it)
        if (it->around == which.around) return &*it;
    return nullptr;
}

Edit& Mod::at(const Which& which) {
    if (const Edit* e = find(which)) return edits_[size_t(e - edits_.data())];
    const auto range = std::equal_range(edits_.begin(), edits_.end(), which.id, ById{});
    Edit made;
    static_cast<Which&>(made) = which;
    return *edits_.insert(which.one() ? range.second : range.first, std::move(made));
}

void Mod::tidy(const Which& which) {
    const Edit* e = find(which);
    if (e && e->none()) edits_.erase(edits_.begin() + (e - edits_.data()));
}

void Mod::hide(const Which& which, bool hidden) {
    const Which it = which;   // (it may be one of the edits themselves)
    at(it).hidden = hidden;
    tidy(it);
}

void Mod::move(const Which& which, const float by[3]) {
    const Which it = which;
    Edit& e = at(it);
    for (int i = 0; i < 3; i++)
        if (std::isfinite(by[i])) e.move[i] += by[i];
    tidy(it);
}

void Mod::place(const Which& which, const float move[3], const float turn[3], const float scale[3]) {
    const Which it = which;
    Edit& e = at(it);
    for (int i = 0; i < 3; i++) {
        if (std::isfinite(move[i])) e.move[i] = move[i];
        if (std::isfinite(turn[i])) e.turn[i] = std::fmod(turn[i], 360.0f);
        e.scale[i] = kept_scale(scale[i]);
    }
    tidy(it);
}

void Mod::name(const Which& which, const std::string& name) {
    const Which it = which;
    at(it).name = fit_name(name);
    tidy(it);
}

void Mod::restore(const Which& which) {
    if (const Edit* e = find(which)) edits_.erase(edits_.begin() + (e - edits_.data()));
}

size_t apply(const Mod& mod, Frame& frame, Hidden hidden, std::vector<int>* own) {
    if (own) own->assign(frame.models.size(), -1);
    if (mod.empty()) return 0;
    // Which copy each edit to one copy is to, told from the frame as the game made it
    std::vector<int> mine(frame.models.size(), -1);
    if (mod.copies()) {
        const Places places(frame);
        for (size_t i = 0; i < mod.edits().size(); i++) {
            if (!mod.edits()[i].one()) continue;
            const int copy = places.named(mod.edits()[i]);
            if (copy >= 0 && mine[size_t(copy)] < 0) mine[size_t(copy)] = int(i);
        }
    }
    if (own) *own = mine;
    size_t changed = 0;
    for (size_t n = 0; n < frame.models.size(); n++) {
        Model& m = frame.models[n];
        const Edit* all = mod.find(m.id);
        const Edit* one = mine[n] >= 0 ? &mod.edits()[size_t(mine[n])] : nullptr;
        if (!all && !one) continue;
        changed++;
        const bool hide = (all && all->hidden) || (one && one->hidden);
        const bool gone = hide && hidden == Hidden::Gone;
        if (!gone && ((all && all->shaped()) || (one && one->shaped()))) {
            // Turned or scaled: each edit in its turn (every copy's, then
            // this one's), shaped about where the model is then and moved
            for (const Edit* e : {all, one}) {
                if (!e) continue;
                if (e->shaped()) shape(frame, m, *e);
                if (!e->moved()) continue;
                float step[3];
                Axes(m).out(e->move, step);
                for (int i = 0; i < 3; i++) m.origin[i] += step[i], m.moved[i] += step[i];
                for (Range r : {m.opaque, m.translucent, m.culled}) {
                    if (r.first >= frame.vertices.size()) continue;
                    const size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
                    for (size_t i = r.first; i < end; i++)
                        for (int c = 0; c < 3; c++) frame.vertices[i].pos[c] += step[c];
                }
            }
            m.hidden = hide;
            continue;
        }
        float step[3] = {0, 0, 0};
        if ((all && all->moved()) || (one && one->moved())) {
            float move[3] = {0, 0, 0};
            for (int i = 0; i < 3; i++) move[i] = (all ? all->move[i] : 0.0f) + (one ? one->move[i] : 0.0f);
            Axes(m).out(move, step);
            for (int i = 0; i < 3; i++) m.origin[i] += step[i], m.moved[i] += step[i];
        }
        m.hidden = hide && !gone;
        for (Range r : {m.opaque, m.translucent, m.culled}) {
            if (r.first >= frame.vertices.size()) continue;
            const size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
            if (gone) {
                float at[3];
                memcpy(at, frame.vertices[r.first].pos, sizeof(at));
                for (size_t i = r.first; i < end; i++) {   // (a point, still: not opened out between frames)
                    memcpy(frame.vertices[i].pos, at, sizeof(at));
                    memset(frame.vertices[i].moved, 0, sizeof(frame.vertices[i].moved));
                }
            } else {
                for (size_t i = r.first; i < end; i++)
                    for (int c = 0; c < 3; c++) frame.vertices[i].pos[c] += step[c];
            }
        }
    }
    return changed;
}

bool placed(const Frame& frame, size_t model) { return Places(frame).known(model); }

std::vector<Spot> around(const Frame& frame, size_t model) {
    const Places places(frame);
    if (!places.known(model)) return {};
    const Model& it = frame.models[model];
    const View& view = frame.views[it.view];
    const double* here = places.at(model);
    // The other models of its view by how far they are, the nearest first
    struct Other {
        double far = 0;
        Spot spot;
        bool still = false;   // turned as the world is: scenery, most likely, and not something that moves
        size_t shared = 0;    // how many other copies of the model have one there too
    };
    std::vector<Other> others;
    for (size_t i = 0; i < frame.models.size(); i++) {
        if (i == model || frame.models[i].view != it.view || !places.known(i)) continue;
        const double* p = places.at(i);
        Other o;
        for (int k = 0; k < 3; k++) o.spot.at[k] = float(p[k] - here[k]);
        o.far = std::sqrt(double(o.spot.at[0]) * o.spot.at[0] + double(o.spot.at[1]) * o.spot.at[1] + double(o.spot.at[2]) * o.spot.at[2]);
        if (!(o.far >= APART)) continue;
        o.still = true;
        for (int k = 0; k < 9; k++) o.still = o.still && std::fabs(frame.models[i].axes[k] - view.world_axes[k]) < 1e-3f;
        others.push_back(o);
    }
    std::sort(others.begin(), others.end(), [](const Other& a, const Other& b) { return a.far < b.far; });
    // The nearest places, each once (several models can be at one)
    std::vector<Other> nearest;
    for (const Other& o : others) {
        bool again = false;
        for (const Other& kept : nearest) {
            const double d[3] = {double(kept.spot.at[0]) - o.spot.at[0], double(kept.spot.at[1]) - o.spot.at[1], double(kept.spot.at[2]) - o.spot.at[2]};
            again = again || d[0] * d[0] + d[1] * d[1] + d[2] * d[2] <= 4 * within(o.spot.at) * within(o.spot.at);
        }
        if (again) continue;
        nearest.push_back(o);
        if (nearest.size() >= CONSIDERED) break;
    }
    // The ones that tell it from the other copies first: those the fewest of them have too
    std::vector<size_t> rivals;
    places.copies(it.id, [&](size_t copy) {
        if (copy != model && frame.models[copy].view == it.view) rivals.push_back(copy);
    });
    for (Other& o : nearest)
        for (size_t rival : rivals) o.shared += places.has(rival, o.spot, 2);
    std::stable_sort(nearest.begin(), nearest.end(), [](const Other& a, const Other& b) {
        return a.shared != b.shared ? a.shared < b.shared : a.still != b.still ? a.still : a.far < b.far;
    });
    std::vector<Spot> spots;
    for (size_t i = 0; i < nearest.size() && i < AROUND; i++) spots.push_back(nearest[i].spot);
    // No other copy may come near to being taken for it: as many of them as
    // leave it so (the more, the fewer of them a frame has to have)
    for (; spots.size() >= FEWEST; spots.pop_back()) {
        bool alone = true;
        for (size_t rival : rivals) alone = alone && places.count(rival, spots, 2) * 5 <= spots.size() * 2;
        if (alone) return spots;
    }
    return {};
}

void along_axes(const Model& model, const float step[3], float move[3]) { Axes(model).in(step, move); }
void in_frame(const Model& model, const float move[3], float step[3]) { Axes(model).out(move, step); }

std::string mod_text(const Mod& mod) {
    char line[160];
    bool shapes = false;
    for (const Edit& e : mod.edits()) shapes = shapes || e.shaped() || !e.name.empty();
    snprintf(line, sizeof(line), "nico mod %d\n", shapes ? VERSION_SHAPES : mod.copies() ? VERSION_COPIES : VERSION);
    std::string text = "# Nico Engine: what this Mod changes of the game. A line a model, named by its id\n";
    text += line;
    if (!mod.game.empty()) text += "game " + mod.game + "\n";
    for (const Edit& e : mod.edits()) {
        if (e.one()) continue;
        if (e.hidden) {
            snprintf(line, sizeof(line), "hide 0x%06X\n", e.id);
            text += line;
        }
        if (e.moved()) {
            snprintf(line, sizeof(line), "move 0x%06X %.9g %.9g %.9g\n", e.id, double(e.move[0]), double(e.move[1]), double(e.move[2]));
            text += line;
        }
        if (e.turned()) {
            snprintf(line, sizeof(line), "turn 0x%06X %.9g %.9g %.9g\n", e.id, double(e.turn[0]), double(e.turn[1]), double(e.turn[2]));
            text += line;
        }
        if (e.scaled()) {
            snprintf(line, sizeof(line), "scale 0x%06X %.9g %.9g %.9g\n", e.id, double(e.scale[0]), double(e.scale[1]), double(e.scale[2]));
            text += line;
        }
        if (!e.name.empty()) {
            snprintf(line, sizeof(line), "name 0x%06X ", e.id);
            text += line + e.name + "\n";
        }
    }
    // One copy of a model alone: the one with a model at each of these places from it
    for (const Edit& e : mod.edits()) {
        if (!e.one()) continue;
        snprintf(line, sizeof(line), "one 0x%06X\n", e.id);
        text += line;
        for (const Spot& s : e.around) {
            snprintf(line, sizeof(line), "by %.9g %.9g %.9g\n", double(s.at[0]), double(s.at[1]), double(s.at[2]));
            text += line;
        }
        if (e.hidden) text += "hide\n";
        if (e.moved()) {
            snprintf(line, sizeof(line), "move %.9g %.9g %.9g\n", double(e.move[0]), double(e.move[1]), double(e.move[2]));
            text += line;
        }
        if (e.turned()) {
            snprintf(line, sizeof(line), "turn %.9g %.9g %.9g\n", double(e.turn[0]), double(e.turn[1]), double(e.turn[2]));
            text += line;
        }
        if (e.scaled()) {
            snprintf(line, sizeof(line), "scale %.9g %.9g %.9g\n", double(e.scale[0]), double(e.scale[1]), double(e.scale[2]));
            text += line;
        }
        if (!e.name.empty()) text += "name " + e.name + "\n";
    }
    return text;
}

// A line "turn" or "scale" of the file: that part of the edit's transform,
// the rest kept. false: a scale that is not more than 0
static bool set_shape(Mod& mod, const Which& which, bool turn, const float v[3]) {
    const Edit* e = mod.find(which);
    float move[3] = {0, 0, 0}, turned[3] = {0, 0, 0}, scale[3] = {1, 1, 1};
    for (int i = 0; i < 3 && e; i++) {
        move[i] = e->move[i];
        turned[i] = e->turn[i];
        scale[i] = e->scale[i];
    }
    for (int i = 0; i < 3; i++) {
        if (!turn && !(v[i] > 0)) return false;
        (turn ? turned : scale)[i] = v[i];
    }
    mod.place(which, move, turned, scale);
    return true;
}

bool mod_from_text(const std::string& text, Mod& mod, std::string& error) {
    Mod read;
    bool headed = false, copy = false, done = false;   // (copy: in the block of one; done: past its lines "by")
    Which one;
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
            const int version = atoi(w[2].c_str());
            if (version < VERSION || version > VERSION_SHAPES)
                return bad("a Mod of version " + w[2] + ": this engine reads up to version " + std::to_string(VERSION_SHAPES));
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
        } else if ((w[0] == "turn" || w[0] == "scale") && w.size() == 5) {
            uint32_t id;
            float v[3];
            if (!to_id(w[1], id)) return bad("\"" + w[1] + "\" is not a model's id");
            for (int i = 0; i < 3; i++)
                if (!to_number(w[size_t(2 + i)], v[i])) return bad("\"" + w[size_t(2 + i)] + "\" is not a number");
            if (!set_shape(read, id, w[0] == "turn", v)) return bad("a scale is more than 0");
        } else if (!copy && w[0] == "name" && w.size() >= 3) {
            uint32_t id;
            if (!to_id(w[1], id)) return bad("\"" + w[1] + "\" is not a model's id");
            read.name(id, rest_of(line, 2));
        } else if (w[0] == "one" && w.size() == 2) {
            uint32_t id;
            if (!to_id(w[1], id)) return bad("\"" + w[1] + "\" is not a model's id");
            one = Which(id);
            copy = true;
            done = false;
        } else if (w[0] == "by" && w.size() == 4) {
            Spot spot;
            if (!copy) return bad("\"by\" says where a model is from a copy: it comes after a line \"one\"");
            for (int i = 0; i < 3; i++)
                if (!to_number(w[size_t(1 + i)], spot.at[i])) return bad("\"" + w[size_t(1 + i)] + "\" is not a number");
            if (done) return bad("\"by\" comes before what is done to the copy");
            one.around.push_back(spot);
        } else if (copy && (((w[0] == "turn" || w[0] == "scale") && w.size() == 4) || (w[0] == "name" && w.size() >= 2))) {
            if (!one.one()) return bad("a copy is told by the models around it: lines \"by\" come first");
            if (w[0] == "name") {
                read.name(one, rest_of(line, 1));
            } else {
                float v[3];
                for (int i = 0; i < 3; i++)
                    if (!to_number(w[size_t(1 + i)], v[i])) return bad("\"" + w[size_t(1 + i)] + "\" is not a number");
                if (!set_shape(read, one, w[0] == "turn", v)) return bad("a scale is more than 0");
            }
            done = true;
        } else if ((w[0] == "hide" && w.size() == 1) || (w[0] == "move" && w.size() == 4)) {
            if (!copy) return bad("\"" + trimmed(line) + "\" does not say which model");
            if (!one.one()) return bad("a copy is told by the models around it: lines \"by\" come first");
            float by[3] = {0, 0, 0};
            for (int i = 0; i < 3 && w.size() == 4; i++)
                if (!to_number(w[size_t(1 + i)], by[i])) return bad("\"" + w[size_t(1 + i)] + "\" is not a number");
            if (w.size() == 1) read.hide(one, true);
            else read.move(one, by);
            done = true;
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

bool History::forget(const Mod& mod) {
    if (past_.empty() || !(past_.back() == mod)) return false;
    past_.pop_back();
    return true;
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
