#include "real3d_textures.h"

#include <algorithm>
#include <cstdio>

namespace nico::real3d {

namespace {

// FNV-1a, 64 bits, over bytes: the hash the games name their packs' pictures by (their src/common/fnv1a.h)
constexpr uint64_t FNV1A_BASIS = 0xcbf29ce484222325ull, FNV1A_PRIME = 0x100000001b3ull;
uint64_t fnv1a_bytes(const void* data, size_t n, uint64_t h = FNV1A_BASIS) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * FNV1A_PRIME;
    return h;
}

constexpr uint32_t SIDE = 2048, PAGE = 1024;

}   // namespace

TextureWord texture_word(uint32_t tex) {
    return {int(tex & 2047), int((tex >> 11) & 2047), 32 << ((tex >> 22) & 7), 32 << ((tex >> 25) & 7), tex >> 28};
}

// (kept the same as decode() in the games' src/video/texture_pack.cpp, which
// is private to it: tests/adapter_test.cpp checks that both give a texture the same name)
void decode_texel(uint16_t t, uint32_t fmt, uint8_t* o) {
    auto lum = [&](uint32_t l, uint32_t max, bool opaque, uint32_t a) {
        o[0] = o[1] = o[2] = uint8_t((l * 255 + max / 2) / max);
        o[3] = opaque ? uint8_t(a) : uint8_t(0);
    };
    auto l4 = [&](uint32_t l, uint32_t a) { lum(l, 15, true, (a * 255 + 7) / 15); };
    switch (fmt) {
    case 0:
        o[0] = uint8_t((((t >> 10) & 31) * 255 + 15) / 31);
        o[1] = uint8_t((((t >> 5) & 31) * 255 + 15) / 31);
        o[2] = uint8_t(((t & 31) * 255 + 15) / 31);
        o[3] = (t & 0x8000) ? 0 : 255;
        break;
    case 1: l4(t & 15, (t >> 4) & 15); break;
    case 2: l4((t >> 4) & 15, t & 15); break;
    case 3: l4((t >> 8) & 15, (t >> 12) & 15); break;
    case 4: l4((t >> 12) & 15, (t >> 8) & 15); break;
    case 5: lum(t & 255, 255, (t & 255) != 255, 255); break;
    case 6: lum((t >> 8) & 255, 255, ((t >> 8) & 255) != 255, 255); break;
    case 7:
        o[0] = uint8_t(((t >> 12) & 15) * 17);
        o[1] = uint8_t(((t >> 8) & 15) * 17);
        o[2] = uint8_t(((t >> 4) & 15) * 17);
        o[3] = uint8_t((t & 15) * 17);
        break;
    default: {
        uint32_t n = (t >> (4 * (fmt - 8))) & 15;
        lum(n, 15, n != 15, 255);
    }
    }
}

uint64_t decode_texture(uint32_t tex, const Texels& mem, std::vector<uint8_t>& rgba) {
    rgba.clear();
    if (mem.w != SIDE || mem.h != SIDE || mem.data.size() < size_t(SIDE) * SIDE) return 0;
    TextureWord w = texture_word(tex);
    rgba.resize(size_t(w.w) * w.h * 4);
    // (wrapped as the shader does: x over the whole memory, y inside its page of 1024 rows)
    const uint32_t page = uint32_t(w.y) & PAGE;
    for (int yy = 0; yy < w.h; yy++) {
        const uint16_t* row = &mem.data[size_t(page | (uint32_t(w.y + yy) & (PAGE - 1))) * SIDE];
        for (int xx = 0; xx < w.w; xx++) decode_texel(row[uint32_t(w.x + xx) & (SIDE - 1)], w.format, &rgba[(size_t(yy) * w.w + xx) * 4]);
    }
    uint32_t dims[2] = {uint32_t(w.w), uint32_t(w.h)};
    return fnv1a_bytes(rgba.data(), rgba.size(), fnv1a_bytes(dims, sizeof(dims)));
}

std::string texture_file_name(uint64_t hash) {
    char name[32];
    snprintf(name, sizeof(name), "%016llx.png", (unsigned long long)hash);
    return name;
}

std::vector<TextureUse> model_textures(const Frame& frame, const Model& model) {
    std::vector<TextureUse> uses;
    for (Range r : {model.opaque, model.translucent, model.culled}) {
        size_t end = std::min<size_t>(frame.vertices.size(), size_t(r.first) + r.count);
        for (size_t i = r.first; i + 2 < end; i += 3) {
            const Material& m = frame.material(frame.vertices[i]);
            if (!m.is(Material::Textured)) continue;
            auto it = std::find_if(uses.begin(), uses.end(), [&](const TextureUse& u) { return u.tex == m.texture; });
            if (it == uses.end()) {
                uses.emplace_back();
                it = uses.end() - 1;
                it->tex = m.texture;
            }
            it->triangles++;
        }
    }
    static const Texels none;
    for (TextureUse& u : uses) {
        u.word = texture_word(u.tex);
        u.hash = decode_texture(u.tex, frame.texels ? *frame.texels : none, u.rgba);
    }
    std::stable_sort(uses.begin(), uses.end(), [](const TextureUse& a, const TextureUse& b) { return a.triangles > b.triangles; });
    return uses;
}

}   // namespace nico::real3d
