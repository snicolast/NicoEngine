#include "scene_report.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "culling_ram.h"

namespace {

constexpr uint32_t FIRST_VIEWPORT = 0x800000, NO_NEXT = 0x01000000;

// A place and a turn, as the scene builder has them: 4 x 4, column by column
// (m[12..14] where the origin goes)
struct Mat {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

Mat mul(const Mat& a, const Mat& b) {
    Mat r;
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 4; i++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + i] * b.m[c * 4 + k];
            r.m[c * 4 + i] = s;
        }
    return r;
}

class Report {
public:
    Report(const R3DFrameState& state, size_t most) : state_(state), most_(most) {}

    std::string run() {
        add("# Real3D scene graph of frame %llu (model3/scene_report.h)\n", (unsigned long long)frame_);
        std::set<uint32_t> viewports;
        for (uint32_t vp = FIRST_VIEWPORT; culling_ram::valid(vp) && viewports.insert(vp).second && viewports.size() < 4096;) {
            const uint32_t next = word(vp + 1);
            if (next == 0) break;   // (memory not set up yet)
            viewport(vp);
            if (next == NO_NEXT || !(next & 0xFFFFFF)) break;
            vp = next & 0xFFFFFF;
        }
        if (nodes_ >= most_) add("# stopped at %zu nodes\n", nodes_);
        return std::move(out_);
    }

    uint64_t frame_ = 0;

private:
    void add(const char* format, ...) {
        char line[1024];
        va_list args;
        va_start(args, format);
        const int n = vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        if (n > 0) out_.append(line, size_t(std::min(n, int(sizeof(line)) - 1)));
    }
    uint32_t word(uint32_t a) const { return culling_ram::read(state_, a); }
    float f(uint32_t a) const { return culling_ram::read_float(state_, a); }
    Mat matrix(uint32_t index) const {   // (12 numbers: the translation, then rows 0 to 2: spec 4.1)
        float w[12];
        for (int i = 0; i < 12; i++) w[i] = f(base_ + index * 12 + i);
        Mat m;
        m.m[0] = w[3], m.m[4] = w[4], m.m[8] = w[5], m.m[12] = w[0];
        m.m[1] = w[6], m.m[5] = w[7], m.m[9] = w[8], m.m[13] = w[1];
        m.m[2] = w[9], m.m[6] = w[10], m.m[10] = w[11], m.m[14] = w[2];
        return m;
    }
    void place(const Mat& m) {
        add(" at %.4g %.4g %.4g axes %.4g %.4g %.4g %.4g %.4g %.4g %.4g %.4g %.4g", m.m[12], m.m[13], m.m[14], m.m[0], m.m[1], m.m[2], m.m[4], m.m[5], m.m[6],
            m.m[8], m.m[9], m.m[10]);
    }

    void viewport(uint32_t vp) {
        add("VP 0x%06X w", vp);
        for (uint32_t i = 0; i <= 0x25; i++) add(" %08X", word(vp + i));
        add("\n");
        base_ = word(vp + 0x16) & 0xFFFFFF;
        // The view's space: the Real3D's (x ahead, y right, z down) turned to
        // the builder's, times matrix 0 (spec 4.2)
        Mat c;
        const float cm[16] = {0, 0, -1, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 1};
        memcpy(c.m, cm, sizeof(cm));
        const Mat top = mul(c, matrix(0));
        coord_ = top;
        coord_.m[12] = coord_.m[13] = coord_.m[14] = 0;
        add("# matrix base 0x%06X, matrix 0", base_);
        for (int i = 0; i < 12; i++) add(" %.4g", f(base_ + i));
        add("\n");
        todo_.clear();
        pointer(word(vp + 2), top, 0, 1);
        while (!todo_.empty() && nodes_ < most_) {
            const Step s = todo_.back();
            todo_.pop_back();
            node(s);
        }
    }

    struct Step {
        uint32_t at, from;
        int depth;
        Mat m;
    };

    // A typed pointer (spec 3.3): a node, a model, or a list of nodes
    void pointer(uint32_t p, const Mat& m, uint32_t from, int depth) {
        const uint32_t a = p & 0xFFFFFF;
        if (!a) return;
        switch ((p >> 24) & 5) {
        case 0: todo_.push_back({a, from, depth, m}); break;
        case 1: model(a, m, from, depth); break;
        case 4:
            for (uint32_t i = 0; i < 0x10000 && culling_ram::valid(a + i); i++) {
                const uint32_t e = word(a + i);
                if (!(e & 0x01000000) && (e & 0xFFFFFF)) todo_.push_back({e & 0xFFFFFF, from, depth, m});
                if (e & 0x02000000) break;
            }
            break;
        default: break;
        }
    }
    void model(uint32_t a, const Mat& m, uint32_t from, int depth) {
        add("D %d 0x%06X model 0x%06X", depth, from, a);
        place(m);
        add("\n");
    }

    void node(const Step& s) {
        if (!culling_ram::valid(s.at) || !done_.insert({s.at, s.from}).second) return;
        nodes_++;
        uint32_t w[10];
        for (int i = 0; i < 10; i++) w[i] = word(s.at + i);
        if ((w[0] & 3) == 0) return;   // (a viewport reached as a node)
        add("N %d 0x%06X 0x%06X w", s.depth, s.at, s.from);
        for (uint32_t x : w) add(" %08X", x);
        if ((w[0] & 0x300) == 0x300) {   // (turned off, and its siblings with it)
            add(" off\n");
            return;
        }
        const uint32_t sib = w[8] & 0x1FFFFFF;
        const bool colour_table = (w[0] & 7) == 6, point_ref = (w[0] & 0x10000000) != 0;
        if ((!colour_table || point_ref) && !(sib & 0x1000000) && sib) todo_.push_back({sib, s.from, s.depth, s.m});
        Mat m = s.m;
        if (w[0] & 0x10) {
            Mat t;
            memcpy(&t.m[12], &w[4], 4), memcpy(&t.m[13], &w[5], 4), memcpy(&t.m[14], &w[6], 4);
            add(" own T %.4g %.4g %.4g", t.m[12], t.m[13], t.m[14]);
            m = mul(s.m, t);
        } else if (w[3] & 0xFFF) {
            add(" own M");
            for (uint32_t i = 0; i < 12; i++) add(" %.4g", f(base_ + (w[3] & 0xFFF) * 12 + i));
            m = mul(s.m, matrix(w[3] & 0xFFF));
        } else {
            add(" own -");
        }
        if (w[0] & 0x80) {   // reset matrix: its turn the coordinate system's, its place and size kept (spec 4.3)
            Mat r = coord_;
            for (int c = 0; c < 3; c++) {
                const float* col = m.m + c * 4;
                const float len = std::sqrt(col[0] * col[0] + col[1] * col[1] + col[2] * col[2]);
                for (int i = 0; i < 3; i++) r.m[c * 4 + i] *= len;
            }
            r.m[12] = m.m[12], r.m[13] = m.m[13], r.m[14] = m.m[14];
            m = r;
            add(" reset");
        }
        place(m);
        add("\n");
        const uint32_t child = w[7] & 0x07FFFFFF;
        if (w[0] & 0x08) {   // (a table of four levels of detail: every one)
            for (uint32_t k = 0; k < 4; k++) {
                const uint32_t e = word((child & 0xFFFFFF) + k) & 0xFFFFFF;
                if (!e) continue;
                if (child & 0x01000000) model(e, m, s.at, s.depth + 1);
                else todo_.push_back({e, s.at, s.depth + 1, m});
            }
        } else {
            pointer(child, m, s.at, s.depth + 1);
        }
    }

    const R3DFrameState& state_;
    size_t most_, nodes_ = 0;
    uint32_t base_ = 0;
    Mat coord_;
    std::vector<Step> todo_;
    std::set<std::pair<uint32_t, uint32_t>> done_;
    std::string out_;
};

}  // namespace

std::string scene_report(const R3DFrameState& state, size_t most) {
    Report r(state, most);
    r.frame_ = state.frame;
    return r.run();
}
