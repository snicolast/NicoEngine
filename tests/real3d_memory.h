// A frame of the Real3D made by hand, for the tests of the Model 3 adapter:
// the board's memory written word by word, with a viewport, two copies of a
// model of two polygons and nothing else in it.
//
// Included inside a game's namespace, as the tests are (CMakeLists.txt): the
// frame's memory is of that game's own kind (its r3d_state.h).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "r3d_state.h"

// Real3D memory written word by word, as the game's bus does
struct Memory {
    std::map<uint32_t, std::shared_ptr<R3DPage>> pages;
    void write(uint32_t ppc_addr, uint32_t v) {
        auto& page = pages[ppc_addr >> 16];
        if (!page) {
            page = std::make_shared<R3DPage>();
            page->fill(0);
        }
        memcpy(page->data() + (ppc_addr & 0xFFFC), &v, 4);
    }
    // Culling RAM (word addresses: low below 0x100000, high from 0x800000) and polygon RAM
    void cull(uint32_t addr, uint32_t v) {
        if (addr >= 0x800000) write(0x8E000000 + (addr & 0x3FFFF) * 4, v);
        else write(0x8C000000 + addr * 4, v);
    }
    void cullf(uint32_t addr, float f) {
        uint32_t v;
        memcpy(&v, &f, 4);
        cull(addr, v);
    }
    void poly(uint32_t addr, uint32_t v) { write(0x98000000 + addr * 4, v); }
    std::shared_ptr<R3DFrameState> state(uint64_t frame) const {
        auto s = std::make_shared<R3DFrameState>();
        for (const auto& [key, page] : pages) s->pages[key] = page;
        s->frame = frame;
        return s;
    }
};

// 24-bit fixed point in bits 8-31: a vertex coordinate (11 fraction bits), a face normal (22)
inline uint32_t coord(float v) { return uint32_t(int32_t(std::lround(v * 2048.0f))) << 8; }
inline uint32_t normal(float v) { return uint32_t(int32_t(std::lround(v * 4194304.0f))) << 8; }

constexpr uint32_t VIEWPORT = 0x800000, MATRICES = 0x100, LODS = 0x200, NODE_A = 0x300, NODE_B = 0x340, MODEL = 0x400;
constexpr uint32_t TEX_X = 32, TEX_Y = 64;
constexpr uint32_t VROM_MODEL = 0x100000 + 0x123, VROM_WORDS = 0x400;   // the same model kept in ROM

// One viewport over the whole screen with a square 90 degree view; two nodes,
// each placing the same model 20 units ahead (B 6 units to the right of A).
// The model: a 2 x 2 textured quad facing the camera and, below it, a
// triangle facing away (one-sided: the back-face test leaves it out). The
// model is in polygon RAM, or in `vrom` at `model`. `see_through`: both
// polygons at half their alpha, drawn with the translucent ones.
// Real3D axes: x ahead, y to the right, z down (docs/real3d_spec.md 4.2)
inline Memory test_frame(uint32_t model = MODEL, std::vector<uint8_t>* vrom = nullptr, bool see_through = false) {
    Memory m;
    m.cull(VIEWPORT + 0x00, 0);            // priority 0
    m.cull(VIEWPORT + 0x01, 0x01000000);   // no next viewport
    m.cull(VIEWPORT + 0x02, NODE_A);
    m.cullf(VIEWPORT + 0x04, -1.0f);       // the sun, towards the camera
    m.cullf(VIEWPORT + 0x07, 1.0f);
    m.cullf(VIEWPORT + 0x08, 0.5f);
    m.cullf(VIEWPORT + 0x09, 0.5f * 496.0f / 384.0f);
    m.cullf(VIEWPORT + 0x0A, 0.5f);
    m.cullf(VIEWPORT + 0x0B, 0.5f);
    m.cull(VIEWPORT + 0x14, (496 * 4) | (384 * 4) << 16);
    m.cull(VIEWPORT + 0x16, MATRICES);
    m.cull(VIEWPORT + 0x17, LODS);
    m.cull(VIEWPORT + 0x24, 0x8000);       // ambient
    // Matrix 0, the coordinate system: no translation, rows of the identity
    m.cullf(MATRICES + 3, 1.0f);
    m.cullf(MATRICES + 7, 1.0f);
    m.cullf(MATRICES + 11, 1.0f);
    auto node = [&](uint32_t addr, float right, uint32_t sibling) {
        m.cull(addr + 0, 0x11);            // a node with a translation
        m.cull(addr + 3, 0x7F << 12);      // no LOD
        m.cullf(addr + 4, 20.0f);
        m.cullf(addr + 5, right);
        m.cullf(addr + 6, 0.0f);
        m.cull(addr + 7, 0x01000000 | model);
        m.cull(addr + 8, sibling);
    };
    node(NODE_A, 0.0f, NODE_B);
    node(NODE_B, 6.0f, 0);
    // (the model's words: in polygon RAM, or in a VROM of VROM_WORDS)
    uint32_t p = model;
    auto put = [&](uint32_t word) {
        if (vrom) memcpy(vrom->data() + size_t(p++ & (VROM_WORDS - 1)) * 4, &word, 4);
        else m.poly(p++, word);
    };
    auto vertex = [&](float x, float y, float z, uint32_t u, uint32_t v) {
        put(coord(x));
        put(coord(y));
        put(coord(z));
        put(u << 16 | v);
    };
    // The quad: its normal towards the camera, colour in the header, a 32 x 32 texture
    put(0x40);
    put(normal(-1.0f) | 0x02);
    put(0);
    put(0);
    put(0xFF804000);
    put(0x80 | (TEX_Y / 32));
    put((see_through ? 16u << 18 : 0x800000u) | 0x400);
    vertex(0, -1, -1, 0, 0);
    vertex(0, 1, -1, 256, 0);
    vertex(0, 1, 1, 256, 256);
    vertex(0, -1, 1, 0, 256);
    // The triangle: its normal away from the camera, untextured, the last polygon
    put(0);
    put(normal(1.0f) | 0x02 | 0x04);
    put(0);
    put(0);
    put(0x20FF2000);
    put(0);
    put(see_through ? 16u << 18 : 0x800000u);
    vertex(0, -1, 2, 0, 0);
    vertex(0, 1, 2, 0, 0);
    vertex(0, 0, 3, 0, 0);
    return m;
}
