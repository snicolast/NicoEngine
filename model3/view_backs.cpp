#include "view_backs.h"

#include <bit>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <unordered_set>

#include "game_scene.h"

namespace {

// A model's data is in polygon RAM (word addresses below 0x100000) or in the
// VROM (R3DSceneBuilder::model_word)
constexpr uint32_t POLY_RAM_WORDS = 0x100000, POLY_RAM_PAGE = 0x9800, PAGE_WORDS = 0x4000;
// A polygon's header (docs/real3d_spec.md of the games, 5): 7 words, then 4
// words for each vertex it does not take from the polygon before
constexpr uint32_t HEADER_WORDS = 7, VERTEX_WORDS = 4;
constexpr uint32_t H0_FOUR_SIDED = 0x40, H0_SHARED = 0xF, H1_LAST = 0x04, H1_TWO_SIDED = 0x10;

// A frame's model memory with every polygon of some models made two-sided
class TwoSided {
public:
    TwoSided(const R3DFrameState& state, std::vector<uint8_t>& vrom) : state_(state), patched_(state), vrom_(vrom) {
        vrom_words_ = vrom.size() / 4;
        vrom_mask_ = vrom_words_ && !(vrom_words_ & (vrom_words_ - 1)) ? vrom_words_ - 1 : 0;
    }
    ~TwoSided() {   // the VROM as it was
        for (size_t at : vrom_changed_) set(vrom_.data() + at * 4, get(vrom_.data() + at * 4) & ~H1_TWO_SIDED);
    }
    TwoSided(const TwoSided&) = delete;
    TwoSided& operator=(const TwoSided&) = delete;

    // The model that starts at `addr`: its polygons, as R3DSceneBuilder::model walks them
    void model(uint32_t addr) {
        addr &= 0xFFFFFF;
        if (!done_.insert(addr).second) return;
        const uint32_t end = addr < POLY_RAM_WORDS ? POLY_RAM_WORDS : 0x1000000;
        for (int guard = 0; guard < 65536; guard++) {
            uint32_t h0 = read(addr), h1 = read(addr + 1);
            if (read(addr + 6) == 0) break;
            uint32_t corners = (h0 & H0_FOUR_SIDED) ? 4 : 3, shared = uint32_t(std::popcount(h0 & H0_SHARED));
            uint32_t next = addr + HEADER_WORDS + VERTEX_WORDS * (corners > shared ? corners - shared : 0);
            if (next > end) break;
            if (!(h1 & H1_TWO_SIDED)) write(addr + 1, h1 | H1_TWO_SIDED);
            if (h1 & H1_LAST) break;
            addr = next;
        }
    }
    const R3DFrameState& state() const { return patched_; }

private:
    static uint32_t get(const uint8_t* p) {
        uint32_t v;
        memcpy(&v, p, 4);
        return v;
    }
    static void set(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
    size_t vrom_at(uint32_t addr) const { return vrom_mask_ ? (addr & vrom_mask_) : addr % vrom_words_; }
    // (as the frame has it: the bit set here changes nothing of what is read)
    uint32_t read(uint32_t addr) const {
        addr &= 0xFFFFFF;
        if (addr >= POLY_RAM_WORDS) return vrom_words_ ? get(vrom_.data() + vrom_at(addr) * 4) : 0;
        auto it = state_.pages.find(POLY_RAM_PAGE + addr / PAGE_WORDS);
        return it == state_.pages.end() ? 0 : get(it->second->data() + (addr % PAGE_WORDS) * 4);
    }
    void write(uint32_t addr, uint32_t v) {
        addr &= 0xFFFFFF;
        if (addr >= POLY_RAM_WORDS) {
            if (!vrom_words_) return;
            size_t at = vrom_at(addr);
            set(vrom_.data() + at * 4, v);
            vrom_changed_.push_back(at);
            return;
        }
        // Polygon RAM: the frame's pages are shared and not to be written, so
        // the page is copied the first time
        uint32_t key = POLY_RAM_PAGE + addr / PAGE_WORDS;
        auto& own = pages_[key];
        if (!own) {
            auto it = state_.pages.find(key);
            if (it == state_.pages.end()) return;
            own = std::make_shared<R3DPage>(*it->second);
            patched_.pages[key] = own;
        }
        set(own->data() + (addr % PAGE_WORDS) * 4, v);
    }

    const R3DFrameState& state_;
    R3DFrameState patched_;   // the same pages, but for those written
    std::unordered_map<uint32_t, std::shared_ptr<R3DPage>> pages_;
    std::vector<uint8_t>& vrom_;
    size_t vrom_words_ = 0, vrom_mask_ = 0;
    std::vector<size_t> vrom_changed_;
    std::unordered_set<uint32_t> done_;
};

bool same_triangle(const R3DVertex* a, const R3DVertex* b) {
    for (int i = 0; i < 3; i++)
        if (memcmp(a[i].pos, b[i].pos, sizeof(a[i].pos)) != 0) return false;
    return true;
}

// The triangles of `whole` in [b, b_end) that are not those of `base` in
// [a, a_end), which are some of them in the same order, added to `out`.
// false: not every one of `base` was found again
bool culled_of(const R3DScene& base, size_t a, size_t a_end, const R3DScene& whole, size_t b, size_t b_end,
               std::vector<R3DVertex>& out) {
    for (; b + 3 <= b_end; b += 3) {
        if (a + 3 <= a_end && same_triangle(&base.vertices[a], &whole.vertices[b])) a += 3;
        else out.insert(out.end(), whole.vertices.begin() + ptrdiff_t(b), whole.vertices.begin() + ptrdiff_t(b + 3));
    }
    return a + 3 > a_end;
}

// What the two-sided build drew of each model that the frame's own build did
// not: the first is a part of the second, in the same order
void second_build(const R3DFrameState& state, std::vector<uint8_t>& vrom, TexturePack* pack, R3DTextureRam& ram,
                  const R3DScene& base, const std::vector<std::vector<R3DInstance>>& instances, ViewBacks& out) {
    TwoSided memory(state, vrom);
    for (const auto& list : instances)
        for (const R3DInstance& in : list) memory.model(in.start);
    if (!out.builder) out.builder = std::make_shared<R3DSceneBuilder>();
    R3DSceneBuilder* builder = out.builder.get();
    game::setup_builder(*builder);
    builder->set_vrom(vrom.data(), vrom.size());
    use_pack(*builder, pack, &ram);
    R3DScene whole;
    builder->build(memory.state(), whole);
    const auto& whole_instances = builder->instances();

    for (size_t i = 0; i < base.viewports.size(); i++) {
        const R3DViewport& v = base.viewports[i];
        out.viewports[i].first = uint32_t(out.vertices.size());
        const R3DViewport* w = nullptr;
        for (const R3DViewport& x : whole.viewports)
            if (x.build_index == v.build_index && x.node == v.node) w = &x;
        if (!w || v.build_index >= instances.size() || v.build_index >= whole_instances.size()) continue;
        const auto& mine = instances[v.build_index];
        const auto& theirs = whole_instances[v.build_index];
        if (mine.size() != theirs.size()) continue;
        const size_t v_end = std::min<size_t>(size_t(v.opaque_first) + v.opaque_count, base.vertices.size());
        const size_t w_end = std::min<size_t>(size_t(w->opaque_first) + w->opaque_count, whole.vertices.size());
        const size_t vt_end = std::min<size_t>(size_t(v.trans_first) + v.trans_count, base.vertices.size());
        const size_t wt_end = std::min<size_t>(size_t(w->trans_first) + w->trans_count, whole.vertices.size());
        for (size_t n = 0; n < mine.size(); n++) {
            const uint32_t from = uint32_t(out.vertices.size()) - out.viewports[i].first;
            out.models[v.build_index][n] = {from, from};
            if (mine[n].start != theirs[n].start) continue;
            const size_t mark = out.vertices.size();
            // Not every face of the frame found again: the builds differ in
            // more than the culled faces, and nothing here can be trusted
            if (!culled_of(base, v.opaque_first + mine[n].opaque[0], std::min<size_t>(v.opaque_first + mine[n].opaque[1], v_end), whole,
                           w->opaque_first + theirs[n].opaque[0], std::min<size_t>(w->opaque_first + theirs[n].opaque[1], w_end),
                           out.vertices))
                out.vertices.resize(mark);
            // ... and the see-through ones: a model fading in or out as the
            // camera nears it is drawn see-through, all of it (Star Wars
            // Trilogy's Endor: the ground nearby, with holes where its faces
            // were culled). Those whole in alpha are a solid polygon's whose
            // texture has holes, in both lists: found in the solid one
            std::vector<R3DVertex> seen_through;
            if (culled_of(base, v.trans_first + mine[n].trans[0], std::min<size_t>(v.trans_first + mine[n].trans[1], vt_end), whole,
                          w->trans_first + theirs[n].trans[0], std::min<size_t>(w->trans_first + theirs[n].trans[1], wt_end),
                          seen_through))
                for (size_t t = 0; t + 3 <= seen_through.size(); t += 3)
                    if ((seen_through[t].color >> 24) < 0xFF)
                        out.vertices.insert(out.vertices.end(), seen_through.begin() + ptrdiff_t(t), seen_through.begin() + ptrdiff_t(t + 3));
            out.models[v.build_index][n][1] = uint32_t(out.vertices.size()) - out.viewports[i].first;
        }
        out.viewports[i].count = uint32_t(out.vertices.size()) - out.viewports[i].first;
    }
}

}   // namespace

void view_find_backs(const R3DFrameState& state, std::vector<uint8_t>& vrom, TexturePack* pack, R3DTextureRam& ram,
                     const R3DScene& base, const std::vector<std::vector<R3DInstance>>& instances, ViewBacks& out) {
    out.clear();
    out.viewports.resize(base.viewports.size());
    out.models.resize(instances.size());
    for (size_t k = 0; k < instances.size(); k++) out.models[k].resize(instances[k].size());
    if (game::KEEPS_BACKS) game::kept_backs(base, instances, out);
    else second_build(state, vrom, pack, ram, base, instances, out);
}
