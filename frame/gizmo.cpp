#include "gizmo.h"

#include <algorithm>
#include <cmath>

namespace nico {

namespace {

constexpr int RING = 64;   // the points a ring is drawn through

float length3(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// How far a point is from the segment a b, in the window
float from_segment(float x, float y, const float* a, const float* b) {
    const float dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? ((x - a[0]) * dx + (y - a[1]) * dy) / l2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    const float px = a[0] + t * dx - x, py = a[1] + t * dy - y;
    return std::sqrt(px * px + py * py);
}

float snapped(float v, float step) { return std::round(v / step) * step; }

// A point along a model's own axes turned and scaled as an edit does it (about its origin)
void shaped(const float turn[3], const float scale[3], const float p[3], double out[3]) {
    double r[9];
    turn_matrix(turn, r);
    const double l[3] = {double(p[0]) * scale[0], double(p[1]) * scale[1], double(p[2]) * scale[2]};
    for (int i = 0; i < 3; i++) out[i] = r[i * 3] * l[0] + r[i * 3 + 1] * l[1] + r[i * 3 + 2] * l[2];
}

// The middle of the box about a model's triangles. false: it has none
bool middle_of(const Frame& frame, const Model& m, float out[3]) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    bool any = false;
    for (Range r : {m.opaque, m.translucent, m.culled}) {
        const size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
        for (size_t i = r.first; i < end; i++)
            for (int c = 0; c < 3; c++) lo[c] = std::min(lo[c], frame.vertices[i].pos[c]), hi[c] = std::max(hi[c], frame.vertices[i].pos[c]), any = true;
    }
    if (!any) return false;
    for (int c = 0; c < 3; c++) out[c] = (lo[c] + hi[c]) / 2;
    return true;
}

}  // namespace

Gizmo gizmo_of(const Frame& seen, size_t model, const Edit* edit, Tool tool, const Layout& lay, float pixels, Pivot pivot) {
    Gizmo g;
    g.tool = tool;
    if (tool == Tool::Select || model >= seen.models.size()) return g;
    const Model& m = seen.models[model];
    if (m.view >= seen.views.size()) return g;
    const View& v = seen.views[m.view];
    for (int c = 0; c < 3; c++) g.at[c] = m.origin[c];
    if (pivot == Pivot::Centre && middle_of(seen, m, g.at)) {
        // (that point as it was before the edit turned and scaled it: along
        // its axes, unturned, unscaled)
        const float d[3] = {g.at[0] - m.origin[0], g.at[1] - m.origin[1], g.at[2] - m.origin[2]};
        float l[3];
        along_axes(m, d, l);
        double r[9];
        const float none[3] = {0, 0, 0};
        turn_matrix(edit ? edit->turn : none, r);
        for (int i = 0; i < 3; i++) {
            const double back = r[i] * l[0] + r[3 + i] * l[1] + r[6 + i] * l[2];   // (the turn's inverse: its transpose)
            const float by = edit ? edit->scale[i] : 1.0f;
            g.about[i] = float(by != 0 ? back / by : back);
        }
        g.centred = true;
    }
    const float* o = g.at;
    if (!to_window(seen, v, lay, o, g.centre[0], g.centre[1])) return g;
    g.length = pixels * pixel_size(v, lay) * -o[2];
    if (!(g.length > 0)) return g;
    const float* ax = m.axes;
    g.mirrored = ax[0] * (ax[4] * ax[8] - ax[5] * ax[7]) - ax[1] * (ax[3] * ax[8] - ax[5] * ax[6]) + ax[2] * (ax[3] * ax[7] - ax[4] * ax[6]) < 0;
    // Its axes, as the camera sees them: the game's (Move), or turned as the edit turns it
    float dir[3][3];
    double r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (tool != Tool::Move && edit) turn_matrix(edit->turn, r);
    for (int i = 0; i < 3; i++) {
        g.unit[i] = length3(m.axes + 3 * i);
        if (!(g.unit[i] > 1e-6f)) g.unit[i] = 1;
        for (int c = 0; c < 3; c++) {
            // (axis i of the edit's turn, along the game's axes: the turn's column i)
            double sum = 0;
            for (int j = 0; j < 3; j++) sum += r[j * 3 + i] * m.axes[j * 3 + c];
            dir[i][c] = float(sum);
        }
        const float l = length3(dir[i]);
        for (float& c : dir[i]) c = l > 0 ? c / l : 0.0f;
        g.toward[i] = -(dir[i][0] * o[0] + dir[i][1] * o[1] + dir[i][2] * o[2]) > 0;
    }
    for (int i = 0; i < 3; i++) {
        if (tool == Tool::Turn) {
            const float *a = dir[(i + 1) % 3], *b = dir[(i + 2) % 3];
            for (int k = 0; k <= RING; k++) {
                const float t = 6.2831853f * float(k) / RING, ca = std::cos(t) * g.length, sb = std::sin(t) * g.length;
                const float p[3] = {o[0] + ca * a[0] + sb * b[0], o[1] + ca * a[1] + sb * b[1], o[2] + ca * a[2] + sb * b[2]};
                std::array<float, 2> w;
                if (!to_window(seen, v, lay, p, w[0], w[1])) {
                    g.ring[i].clear();   // (a ring partly behind the camera: none)
                    break;
                }
                g.ring[i].push_back(w);
            }
            // (seen edge on, a ring is a line: no way round it to drag)
            float wide = 0, least = 1e30f;
            for (const auto& w : g.ring[i]) {
                const float d2 = (w[0] - g.centre[0]) * (w[0] - g.centre[0]) + (w[1] - g.centre[1]) * (w[1] - g.centre[1]);
                wide = std::max(wide, d2), least = std::min(least, d2);
            }
            g.usable[i] = !g.ring[i].empty() && least > 0.04f * wide;
        } else {
            const float p[3] = {o[0] + dir[i][0] * g.length, o[1] + dir[i][1] * g.length, o[2] + dir[i][2] * g.length};
            if (to_window(seen, v, lay, p, g.tip[i][0], g.tip[i][1])) {
                const float dx = g.tip[i][0] - g.centre[0], dy = g.tip[i][1] - g.centre[1];
                g.usable[i] = dx * dx + dy * dy > 0.15f * 0.15f * pixels * pixels;   // (not one that points at the camera)
            }
        }
    }
    g.shown = true;
    return g;
}

int gizmo_handle(const Gizmo& g, float x, float y, float reach) {
    if (!g.shown) return -1;
    int best = -1;
    float nearest = reach;
    if (g.tool == Tool::Scale) {
        const float dx = x - g.centre[0], dy = y - g.centre[1];
        if (std::fabs(dx) <= reach * 1.5f && std::fabs(dy) <= reach * 1.5f) return 3;
    }
    for (int i = 0; i < 3; i++) {
        if (!g.usable[i]) continue;
        float d = reach + 1;
        if (g.tool == Tool::Turn) {
            for (size_t k = 1; k < g.ring[i].size(); k++) d = std::min(d, from_segment(x, y, g.ring[i][k - 1].data(), g.ring[i][k].data()));
        } else {
            // (from a fifth of the way out: the centre is the Scale's own)
            const float from[2] = {g.centre[0] + 0.2f * (g.tip[i][0] - g.centre[0]), g.centre[1] + 0.2f * (g.tip[i][1] - g.centre[1])};
            d = from_segment(x, y, from, g.tip[i]);
        }
        if (d <= nearest) nearest = d, best = i;
    }
    return best;
}

namespace {

void drag(const Gizmo& g, int handle, float x0, float y0, float x, float y, const Edit& from, bool snap, float move[3], float turn[3], float scale[3]) {
    for (int i = 0; i < 3; i++) move[i] = from.move[i], turn[i] = from.turn[i], scale[i] = from.scale[i];
    if (!g.shown || handle < 0 || handle > 3) return;
    if (g.tool == Tool::Scale && handle == 3) {   // (all three: to the right or up, larger)
        const float k = std::exp(((x - x0) - (y - y0)) / 150.0f);
        for (int i = 0; i < 3; i++) scale[i] = snap ? std::max(0.1f, snapped(from.scale[i] * k, 0.1f)) : from.scale[i] * k;
        return;
    }
    if (handle == 3) return;
    if (g.tool == Tool::Turn) {
        const float a0 = std::atan2(y0 - g.centre[1], x0 - g.centre[0]), a1 = std::atan2(y - g.centre[1], x - g.centre[0]);
        float by = (a1 - a0) * 57.29578f;
        while (by > 180) by -= 360;
        while (by < -180) by += 360;
        // (the window's y goes down: a turn the right way round about an axis
        // that points at the camera goes the other way on the screen)
        if (g.toward[handle]) by = -by;
        // (and a turn about an axis of a mirror's goes the other way round)
        if (g.mirrored) by = -by;
        if (snap) by = snapped(by, 15);
        if (by != 0) turn_more(from.turn, handle, by, turn);
        return;
    }
    // Move, Scale: how far along the handle the pointer went, a handle's length the unit
    const float dx = g.tip[handle][0] - g.centre[0], dy = g.tip[handle][1] - g.centre[1], l2 = dx * dx + dy * dy;
    if (!(l2 > 0)) return;
    const float t = ((x - x0) * dx + (y - y0) * dy) / l2;
    if (g.tool == Tool::Move) {
        move[handle] = from.move[handle] + t * g.length / g.unit[handle];
        if (snap) move[handle] = snapped(move[handle], 0.1f);
    } else if (g.tool == Tool::Scale) {
        scale[handle] = from.scale[handle] * std::max(0.01f, 1 + t);
        if (snap) scale[handle] = std::max(0.1f, snapped(scale[handle], 0.1f));
    }
}

}  // namespace

void gizmo_drag(const Gizmo& g, int handle, float x0, float y0, float x, float y, const Edit& from, bool snap, float move[3], float turn[3],
                float scale[3]) {
    drag(g, handle, x0, y0, x, y, from, snap, move, turn, scale);
    if (!g.centred || g.tool == Tool::Move) return;
    // About the middle: where the edit had that point, and where the new
    // turn and scale put it, the move the difference (it stays where it was)
    double was[3], now[3];
    shaped(from.turn, from.scale, g.about, was);
    shaped(turn, scale, g.about, now);
    for (int i = 0; i < 3; i++) move[i] = float(double(move[i]) + was[i] - now[i]);
}

}  // namespace nico
