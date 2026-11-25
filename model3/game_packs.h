// A game's texture pack as the adapter sees it, whether the game's own code
// has one or not.
//
// Sega Rally 2 and The Lost World keep theirs (texture_pack.h, text_hd.h,
// pack2d.h in their src/video): HD textures, letters and 2D pictures from a
// textures/ folder, which their scene builder marks on each vertex
// (R3DVertex::replace). Star Wars Trilogy took them out of its code
// (2026-11-24: nothing made the folder they read): it gets a pack that never
// has anything, and a frame with no replaced texture, no letters and no
// placed pictures.
//
// Compiled once for each game, inside that game's namespace.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "r3d_scene.h"   // the game's this is compiled with

#if __has_include("texture_pack.h")
#include "texture_pack.h"
#define NICO_GAME_PACKS 1

// The builder's frames with the pack's textures in the place of the game's (nullptr: none)
inline void use_pack(R3DSceneBuilder& b, TexturePack* pack, R3DTextureRam* ram) { b.set_texture_pack(pack, ram); }
// The pack's picture a vertex is drawn with (0: the game's texture)
inline uint32_t replacement(const R3DVertex& x) { return x.replace; }

#else
#define NICO_GAME_PACKS 0
#include "image_io.h"

// A game without a pack: one that never loads anything
class TexturePack {
public:
    void init(const std::string&, const std::string&) {}
    void set_slot_limit(uint32_t) {}
    bool active() const { return false; }
    std::vector<RgbaImage> take_new_images() { return {}; }
};

inline void use_pack(R3DSceneBuilder&, TexturePack*, R3DTextureRam*) {}
inline uint32_t replacement(const R3DVertex&) { return 0; }
#endif
