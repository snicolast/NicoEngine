#include "whole_world.h"

#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// Culling RAM: low (word addresses below 0x100000) at 0x8C000000, high (from
// 0x800000) at 0x8E000000, 0x4000 words a 64 KB page (docs/real3d_spec.md 1)
constexpr uint32_t PAGE_WORDS = 0x4000, LOW_PAGE = 0x8C00, HIGH_PAGE = 0x8E00;
constexpr uint32_t FIRST_VIEWPORT = 0x800000, NO_NEXT = 0x01000000;
constexpr uint32_t W0_TYPE = 3, W0_LOD_TABLE = 0x08, W0_DISCARD = 0x300, W0_POINT_REF = 0x10000000;
constexpr uint32_t W1_NO_CULL = 2;
constexpr uint32_t SIB_NULL = 0x01000000, ENTRY_SKIP = 0x01000000, ENTRY_LAST = 0x02000000, LOD_MODELS = 0x01000000;
constexpr size_t MOST = 1u << 20;   // (nodes at most: a loop in a memory not set up yet ends)

class Walk {
public:
    Walk(const std::shared_ptr<const R3DFrameState>& state, bool discarded, WholeWorld& stats)
        : patched_(std::make_shared<R3DFrameState>(*state)), discarded_(discarded), stats_(stats) {}

    std::shared_ptr<const R3DFrameState> run() {
        std::unordered_set<uint32_t> viewports;
        for (uint32_t vp = FIRST_VIEWPORT; valid(vp) && viewports.insert(vp).second && viewports.size() < 4096;) {
            if (read(vp + 1) == 0) break;   // (memory not set up yet)
            pointer(read(vp + 2));
            const uint32_t next = read(vp + 1);
            if (next == NO_NEXT || !(next & 0xFFFFFF)) break;
            vp = next & 0xFFFFFF;
        }
        // Each node once, siblings and children alike, without a stack that
        // a long list of siblings could overflow
        while (!todo_.empty() && seen_.size() < MOST) {
            const uint32_t at = todo_.back();
            todo_.pop_back();
            node(at);
        }
        return patched_;
    }

private:
    static bool valid(uint32_t a) {
        a &= 0xFFFFFF;
        return a < 0x100000 || (a >= 0x800000 && a < 0x840000);
    }
    static uint32_t page_of(uint32_t a, uint32_t& word) {
        a &= 0xFFFFFF;
        const bool high = a >= 0x800000;
        const uint32_t w = high ? a & 0x3FFFF : a;
        word = w % PAGE_WORDS;
        return (high ? HIGH_PAGE : LOW_PAGE) + w / PAGE_WORDS;
    }
    uint32_t read(uint32_t a) const {
        if (!valid(a)) return 0;
        uint32_t word;
        const auto it = patched_->pages.find(page_of(a, word));
        if (it == patched_->pages.end()) return 0;
        uint32_t v;
        memcpy(&v, it->second->data() + word * 4, 4);
        return v;
    }
    void write(uint32_t a, uint32_t v) {
        uint32_t word;
        const uint32_t key = page_of(a, word);
        auto& own = own_[key];
        if (!own) {   // (the frame's pages are shared and not to be written: a copy the first time)
            const auto it = patched_->pages.find(key);
            if (it == patched_->pages.end()) return;
            own = std::make_shared<R3DPage>(*it->second);
            patched_->pages[key] = own;
        }
        memcpy(own->data() + word * 4, &v, 4);
    }
    void add(uint32_t a) {
        a &= 0xFFFFFF;
        if (a && valid(a)) todo_.push_back(a);
    }
    // A typed pointer (spec 3.3): a node, a model, or a list of nodes
    void pointer(uint32_t p) {
        const uint32_t a = p & 0xFFFFFF;
        if (!a) return;
        switch ((p >> 24) & 5) {
        case 0: add(a); break;
        case 1: stats_.models++; break;
        case 4:
            for (uint32_t i = 0; i < 0x10000 && valid(a + i); i++) {
                const uint32_t e = read(a + i);
                if (!(e & ENTRY_SKIP)) add(e);
                if (e & ENTRY_LAST) break;
            }
            break;
        default: break;
        }
    }
    void node(uint32_t a) {
        if (!seen_.insert(a).second) return;
        uint32_t w0 = read(a);
        if ((w0 & W0_TYPE) == 0) return;   // (a viewport reached as a node)
        if ((w0 & W0_DISCARD) == W0_DISCARD) {
            if (!discarded_) return;
            stats_.discarded++;
            w0 &= ~W0_DISCARD;
            write(a, w0);
        }
        stats_.nodes++;
        const uint32_t w1 = read(a + 1);
        if (!(w1 & W1_NO_CULL)) write(a + 1, w1 | W1_NO_CULL);
        const uint32_t sib = read(a + 8) & 0x1FFFFFF;
        const bool colour_table = (w0 & 7) == 6, point_ref = (w0 & W0_POINT_REF) != 0;
        if ((!colour_table || point_ref) && !(sib & SIB_NULL)) add(sib);
        const uint32_t child = read(a + 7) & 0x07FFFFFF;
        if (w0 & W0_LOD_TABLE) {   // (four of it, the nearest first: the builder takes that one now)
            const uint32_t table = child & 0xFFFFFF;
            for (uint32_t k = 0; k < 4; k++) {
                const uint32_t e = read(table + k) & 0xFFFFFF;
                if (!e) continue;
                if (child & LOD_MODELS) stats_.models++;
                else add(e);
            }
        } else {
            pointer(child);
        }
    }

    std::shared_ptr<R3DFrameState> patched_;
    std::unordered_map<uint32_t, std::shared_ptr<R3DPage>> own_;
    std::unordered_set<uint32_t> seen_;
    std::vector<uint32_t> todo_;
    bool discarded_;
    WholeWorld& stats_;
};

}  // namespace

std::shared_ptr<const R3DFrameState> whole_world(const std::shared_ptr<const R3DFrameState>& state, bool discarded, WholeWorld* stats) {
    WholeWorld none;
    WholeWorld& s = stats ? *stats : none;
    s = WholeWorld{};
    if (!state) return state;
    return Walk(state, discarded, s).run();
}
