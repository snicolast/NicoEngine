#include "screen_pack.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <utility>

// (the hash of the game's own folders, or the scene kit's: docs/MODEL3_SCENE.md)
#if __has_include("../common/fnv1a.h")
#include "../common/fnv1a.h"
#else
#include "fnv1a.h"
#endif
#include "game_scene.h"
#include "image_io.h"
#include "tilegen.h"

// (a name for a game whose game_scene.h does not give it)
namespace game {
struct ScreenNoHook {};
bool split_planes(ScreenNoHook);
}   // namespace game

namespace {

#if NICO_GAME_PACKS
constexpr int CX = TextHD::CELLS_X, CY = TextHD::CELLS_Y, TEXELS = TextHD::CELL_TEXELS;
// A Pack2D's slots, as many as its list can name (a byte each). The game's
// own program gives it the 27 its renderer has room for, and a picture that
// comes after those is never shown; here the renderer keeps on the graphics
// card the ones in use, whatever their number
constexpr uint32_t LAST_SLOT = 255;
#endif

// The frame's number for a picture of the pack: the same for the same
// picture in every pack of this game in the program
uint32_t picture_id(const RgbaImage& image) {
    static std::mutex mutex;
    static std::unordered_map<uint64_t, uint32_t> ids;
    uint64_t hash = fnv1a_mix(fnv1a_mix(FNV1A_BASIS, uint64_t(image.w)), uint64_t(image.h));
    for (uint8_t byte : image.rgba) hash = fnv1a_mix(hash, byte);   // (as fnv1a_bytes, which not every game's fnv1a.h has)
    std::lock_guard<std::mutex> lock(mutex);
    return ids.try_emplace(hash, uint32_t(ids.size()) + 1).first->second;
}

// Whether the game wants the two planes of the picture over the views apart
// (its game_scene.h: split_planes); one that does not say never does
template <class P>
auto split_wanted(const P& over, int) -> decltype(bool(game::split_planes(over))) {
    return game::split_planes(over);
}
template <class P>
bool split_wanted(const P&, long) {
    return false;
}
// ... for a tile generator that tells them apart (tilegen.h: front_top)
template <class O>
auto ask_planes(O& out, uint32_t* top, uint32_t* under, int) -> decltype(void(out.front_top), true) {
    out.front_top = top, out.front_under = under;
    return true;
}
template <class O>
bool ask_planes(O&, uint32_t*, uint32_t*, long) {
    return false;
}
std::shared_ptr<const nico::Picture> plane(const std::vector<uint32_t>& pixels) {
    auto p = std::make_shared<nico::Picture>();
    p->w = SCREEN_W, p->h = SCREEN_H;
    p->pixels = pixels;
    return p;
}

}   // namespace

#if NICO_GAME_PACKS
bool ScreenPack::init(const std::string& dir) {
    text_ = TextHD{};
    front_ = Pack2D{};
    back_ = Pack2D{};
    front_ids_.clear();
    back_ids_.clear();
    pending_.clear();
    sheet_given_ = false;
    sky_ = SkyPack{};
    for (uint32_t& id : sky_ids_) id = 0;
    sky_files_ = SkyPack{};
    for (uint32_t& id : sky_file_ids_) id = 0;
    sky_files_.init(dir + "/sky", "");
    has_sky_ = sky_files_.active();
    has_text_ = text_.init(dir + "/text") && !text_.empty() && !text_.atlas_rgba.empty();
    front_.init(dir + "/2d", 1, LAST_SLOT);
    back_.init(dir + "/2d_back", 1, LAST_SLOT);
    return active();
}

// The pictures `pack` has just loaded (it loads each once): their numbers,
// and the pictures themselves for whoever draws the frames
void ScreenPack::learn(Pack2D& pack, std::vector<uint32_t>& ids) {
    for (RgbaImage& src : pack.take_new_images()) {
        const uint32_t id = picture_id(src);
        if (ids.size() <= src.slot) ids.resize(size_t(src.slot) + 1, 0u);
        ids[src.slot] = id;
        nico::Image& image = pending_.emplace_back();
        image.use = nico::Image::Use::Screen;
        image.slot = id;
        image.w = src.w, image.h = src.h;
        image.rgba = std::move(src.rgba);
    }
}
#else
bool ScreenPack::init(const std::string&) {
    pending_.clear();
    sky_ = SkyPack{};
    for (uint32_t& id : sky_ids_) id = 0;
    return false;
}
#endif

void ScreenPack::compose(const uint8_t* vram, bool sharp, Layers& out, bool skies, uint64_t number) {
    auto behind = std::make_shared<nico::Picture>(), over = std::make_shared<nico::Picture>();
    // (how the picture behind scrolled, row by row: Motion Smooth moves it on between frames)
    auto scroll = std::make_shared<nico::Scroll>();
    scroll->number = number;
    scroll->rows.assign(size_t(SCREEN_H) * 3, -1);
    behind->w = BACK_W, over->w = SCREEN_W;
    behind->h = over->h = SCREEN_H;
    behind->pixels.assign(size_t(BACK_W) * SCREEN_H, 0u);
    over->pixels.assign(size_t(SCREEN_W) * SCREEN_H, 0u);
    const bool anew = skies && game::DRAWN_SKIES;
#if NICO_GAME_PACKS
    // (a sharp frame of a pack with pictures for the backdrops: the finder that has them)
    const bool files = sharp && has_sky_;
    SkyPack& sky = files ? sky_files_ : sky_;
    uint32_t* const sky_ids = files ? sky_file_ids_ : sky_ids_;
#else
    const bool files = false;
    SkyPack& sky = sky_;
    uint32_t* const sky_ids = sky_ids_;
#endif
    const bool drawn = anew || files;
    if (drawn) sky_coords_.assign(size_t(TileGen::SKY_COORDS_W) * TileGen::SKY_COORDS_H, 0u);
    game::setup_skies(sky, anew);
    TileGen::Output layers{.back = behind->pixels.data(), .front = over->pixels.data()};
    bool split = split_wanted(*over, 0);
    if (split) {
        front_top_.resize(over->pixels.size()), front_under_.resize(over->pixels.size());
        split = ask_planes(layers, front_top_.data(), front_under_.data(), 0);
    }
    layers.sky_coords = drawn ? sky_coords_.data() : nullptr;
    layers.back_rows = scroll->rows.data();
#if NICO_GAME_PACKS
    const bool text = sharp && has_text_, front = sharp && !front_.empty(), back = sharp && !back_.empty();
    const size_t screen = size_t(SCREEN_W) * SCREEN_H;
    cells_.assign(size_t(TextHD::ROW_TEXELS) * TextHD::ROWS, 0u);
    if (front) front_raw_.resize(screen), front_raw_top_.resize(screen), front_under_.resize(screen);
    if (back) back_raw_.resize(screen), back_raw_top_.resize(screen), back_under_.resize(screen);
    // (as the game's own program composes them: its app.cpp, compose_2d)
    if (front) layers.front_raw = front_raw_.data(), layers.front_raw_top = front_raw_top_.data(), layers.front_under = front_under_.data();
    if (back) layers.back_raw = back_raw_.data(), layers.back_raw_top = back_raw_top_.data(), layers.back_under = back_under_.data();
    layers.text_cells = cells_.data();
    TileGen::compose(vram, layers, text ? &text_ : nullptr, drawn ? &sky : nullptr);
#else
    (void)sharp;
    TileGen::compose(vram, layers, drawn ? &sky : nullptr);
#endif
    // The skies it drew anew and the pack's pictures it put in the place of
    // a backdrop: where, and the picture of each (which the finder hands
    // over once, the first time it meets it)
    out.scroll = std::move(scroll);
    out.skies = nullptr;
    if (drawn) {
        for (RgbaImage& src : sky.take_new_images()) {
            if (src.slot < SkyPack::FIRST_SLOT || src.slot >= SkyPack::FIRST_SLOT + uint32_t(nico::Skies::MOST)) continue;
            const uint32_t id = picture_id(src);
            sky_ids[src.slot - SkyPack::FIRST_SLOT] = id;
            nico::Image& image = pending_.emplace_back();
            image.use = nico::Image::Use::Screen;
            image.slot = id;
            image.w = src.w, image.h = src.h;
            image.rgba = std::move(src.rgba);
        }
        out.skies = coords_to_skies(sky_coords_.data(), sky_ids);
    }
    out.whole = nullptr;
    // (the lower plane is empty nearly always: then `over` is the upper one)
    split = split && std::any_of(front_under_.begin(), front_under_.end(), [](uint32_t p) { return p >> 24 != 0; });
#if NICO_GAME_PACKS
    if (text || front) {
        // What shows over the 3D image before anything leaves the picture: a
        // letter's cell was left out of it already, and shows all of it
        auto whole = std::make_shared<nico::Picture>(*over);
        if (split) whole->pixels = front_top_;
        for (int cy = 0; cy < CY; cy++)
            for (int cx = 0; cx < CX; cx++) {
                if (!(cells_[size_t(cy * CX + cx) * TEXELS] >> 24)) continue;
                for (int y = 0; y < 8; y++)
                    for (int x = 0; x < 8; x++) whole->pixels[size_t(cy * 8 + y) * SCREEN_W + size_t(cx * 8 + x)] = 0xFF000000u;
            }
        out.whole = std::move(whole);
    }
    if (front && split) before_ = over->pixels;
    if (front)
        front_.apply(over->pixels.data(), SCREEN_W, front_raw_.data(), front_raw_top_.data(), cells_.data(), false, front_under_.data(),
                     behind->pixels.data() + BACK_MARGIN, BACK_W);
    // (what the pack took out of the picture is out of its upper plane too)
    if (front && split)
        for (size_t i = 0; i < before_.size(); i++)
            if (before_[i] != over->pixels[i]) front_top_[i] = 0;
    if (back)
        back_.apply(behind->pixels.data() + BACK_MARGIN, BACK_W, back_raw_.data(), back_raw_top_.data(), cells_.data(), true,
                    back_under_.data());
    learn(front_, front_ids_);
    learn(back_, back_ids_);
    cells_to_sharp(cells_.data(), front_ids_, back_ids_, out.letters, out.placed);
    if (text && !sheet_given_ && !out.letters.empty()) {
        // (the game's code only reads the sheet to hand it over: it goes as it is)
        sheet_given_ = true;
        nico::Image& sheet = pending_.emplace_back();
        sheet.use = nico::Image::Use::Letters;
        sheet.w = text_.atlas_w, sheet.h = text_.atlas_h;
        sheet.rgba = std::move(text_.atlas_rgba);
    }
    int offset[3];
    TileGen::front_offset(vram, offset);
    out.fade = float(offset[0] + offset[1] + offset[2]) / (3 * 255.0f);
#else
    // (no letters or pictures of a pack to fade with the screen)
    out.letters.clear();
    out.placed.clear();
    out.fade = 0;
#endif
    out.behind = std::move(behind);
    out.over = std::move(over);
    out.upper = split ? plane(front_top_) : nullptr;
    out.lower = split ? plane(front_under_) : nullptr;
}

std::vector<nico::Image> ScreenPack::take_images() {
    std::vector<nico::Image> out;
    out.swap(pending_);
    return out;
}

std::shared_ptr<const nico::Skies> coords_to_skies(const uint32_t* coords, const uint32_t* ids) {
    using nico::Skies;
    // A pixel (BGRA): A set where a sky shows; R and G the low bits of x and
    // y in its picture, B their ninth bits (x: 1, y: 2), its slot (<< 2),
    // its pair of layers (32), whether it is the upper one (64) and whether
    // it is drawn anew (128: the others are a pack's pictures, shown as
    // they are). The row after the screen's: each pair's fade (two
    // texels: R, G, B half of it, from 128), and from the eighth texel on
    // the colours of each slot's bands, 64 texels a slot
    constexpr size_t PIXELS = size_t(BACK_W) * SCREEN_H;
    const uint32_t* extra = coords + PIXELS;
    auto skies = std::make_shared<Skies>();
    int index[Skies::MOST];
    for (int& i : index) i = -1;
    for (size_t i = 0; i < PIXELS; i++) {
        const uint32_t c = coords[i];
        if (!(c >> 24)) continue;
        const uint32_t slot = (c >> 2) & 7;
        if (index[slot] < 0) {
            index[slot] = int(skies->skies.size());
            nico::DrawnSky& sky = skies->skies.emplace_back();
            sky.upper = (c & 0x40u) != 0;
            sky.image = ids[slot];
            sky.picture = !(c & 0x80u);
            const uint32_t* bands = extra + 8 + size_t(slot) * 2 * nico::DrawnSky::BANDS;
            if (!sky.picture)
                for (int b = 0; b < nico::DrawnSky::BANDS; b++) sky.clear[b] = bands[b * 2], sky.lit[b] = bands[b * 2 + 1];
        }
        if (skies->at.empty()) skies->at.assign(PIXELS, 0u);
        const uint32_t x = ((c >> 16) & 0xFF) | (c & 1) << 8, y = ((c >> 8) & 0xFF) | ((c >> 1) & 1) << 8;
        skies->at[i] = Skies::point(x, y, uint32_t(index[slot]), (c >> 5) & 1);
    }
    if (skies->skies.empty()) return nullptr;
    skies->w = BACK_W, skies->h = SCREEN_H;
    for (int pair = 0; pair < 2; pair++)
        for (int k = 0; k < 3; k++) skies->fade[pair][k] = (float((extra[pair] >> (16 - 8 * k)) & 0xFF) - 128.0f) * 2.0f / 255.0f;
    return skies;
}

#if NICO_GAME_PACKS
void cells_to_sharp(const uint32_t* cells, const std::vector<uint32_t>& front_ids, const std::vector<uint32_t>& back_ids,
                    std::vector<nico::Letter>& letters, std::vector<nico::Placed>& placed) {
    letters.clear();
    placed.clear();
    // A cell: its drawing's place in the sheet (low byte in R, high in G, A
    // set where the cell is a letter) and its three colours
    for (int cy = 0; cy < CY; cy++)
        for (int cx = 0; cx < CX; cx++) {
            const uint32_t* c = cells + size_t(cy * CX + cx) * TEXELS;
            if (!(c[0] >> 24)) continue;
            nico::Letter& l = letters.emplace_back();
            l.x = uint16_t(cx * nico::Letter::SIDE), l.y = uint16_t(cy * nico::Letter::SIDE);
            l.glyph = uint16_t(((c[0] >> 16) & 0xFF) | ((c[0] >> 8) & 0xFF) << 8);
            l.top = c[1], l.bottom = c[2], l.edge = c[3];
        }
    // The row after the cells: how many pictures (R of its first texel), then
    // two texels for each: its rectangle in cells (R x0, G y0, B x1, A y1),
    // and its slot (R), whether it is behind the 3D image (G) and whether it
    // is a lit state (B), drawn only in the cells that name its slot (their
    // second texel: A set, the slot in R)
    const uint32_t* list = cells + size_t(CY) * TextHD::ROW_TEXELS;
    const int count = std::min(int((list[0] >> 16) & 0xFF), (TextHD::ROW_TEXELS - 1) / 2);
    for (int i = 0; i < count; i++) {
        const uint32_t rect = list[1 + 2 * i], info = list[2 + 2 * i];
        const int x0 = int((rect >> 16) & 0xFF), y0 = int((rect >> 8) & 0xFF), x1 = int(rect & 0xFF), y1 = int(rect >> 24);
        const uint32_t slot = (info >> 16) & 0xFF;
        const bool behind = ((info >> 8) & 0xFF) != 0, lit = (info & 0xFF) != 0;
        const std::vector<uint32_t>& ids = behind ? back_ids : front_ids;
        if (slot >= ids.size() || !ids[slot] || x1 <= x0 || y1 <= y0 || x1 > CX || y1 > CY) continue;
        nico::Placed& p = placed.emplace_back();
        p.x = float(x0 * 8), p.y = float(y0 * 8);
        p.w = float((x1 - x0) * 8), p.h = float((y1 - y0) * 8);
        p.image = ids[slot];
        p.behind = behind;
        if (!lit) continue;
        // (the cell's second texel: G and B its 2x2-pixel blocks, 0 all of
        // it; its third, with a segment map: A set, the map's slot in R, the
        // last lit segment in B)
        const size_t n = size_t(x1 - x0) * size_t(y1 - y0);
        p.only.assign(n, 0);
        p.blocks.assign(n, 0);
        p.numbered.assign(n, 0);
        bool blocks = false, numbered = false;
        for (int cy = y0; cy < y1; cy++)
            for (int cx = x0; cx < x1; cx++) {
                const uint32_t* c = cells + size_t(cy * CX + cx) * TEXELS;
                const size_t k = size_t(cy - y0) * size_t(x1 - x0) + size_t(cx - x0);
                if ((c[0] >> 24) || (c[1] & 0xFFFF0000u) != (0xFF000000u | slot << 16)) continue;
                p.only[k] = 1;
                p.blocks[k] = uint16_t(c[1] & 0xFFFF);
                blocks = blocks || p.blocks[k];
                const uint32_t map = (c[2] >> 16) & 0xFF;
                if ((c[2] >> 24) && map < ids.size() && ids[map]) {
                    p.numbered[k] = 1, numbered = true;
                    p.segments = ids[map], p.lit_to = uint8_t(c[2] & 0xFF);
                }
            }
        if (!blocks) p.blocks.clear();
        if (!numbered) p.numbered.clear();
    }
}
#endif
