// The textures of a frame of the Model 3, read back from its texture memory
// (nico::Frame::texels): decoded to RGBA and named as the games' texture
// packs name them (a hash of the decoded picture: textures/<hash>.png
// replaces it). The decoding is the one of shaders/r3d_texture.glsl.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"

namespace nico::real3d {

// A polygon texture word (nico::Material::texture) taken apart
struct TextureWord {
    int x, y;          // in the 2048 x 2048 texture memory (the page folded into y)
    int w, h;
    uint32_t format;   // texel format, 0-11 (the games' docs/real3d_spec.md 6.5)
};
TextureWord texture_word(uint32_t tex);

// One texel to 8-bit RGBA
void decode_texel(uint16_t texel, uint32_t format, uint8_t* rgba);

// The texture as RGBA (w x h x 4) and its texture pack hash. Texture memory
// that is not the Model 3's: nothing, and 0
uint64_t decode_texture(uint32_t tex, const Texels& texels, std::vector<uint8_t>& rgba);

// "<16 hex digits>.png": its file name in a texture pack
std::string texture_file_name(uint64_t hash);

struct TextureUse {
    uint32_t tex = 0;
    TextureWord word{};
    uint64_t hash = 0;
    uint32_t triangles = 0;      // of the model that use it
    bool in_pack = false;        // the texture pack has a picture for it (set by the caller)
    std::vector<uint8_t> rgba;
};
// The textures of one model of a frame, its culled faces too, most used first
std::vector<TextureUse> model_textures(const Frame& frame, const Model& model);

}   // namespace nico::real3d
