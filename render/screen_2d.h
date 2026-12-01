// The sizes of what the renderer composes around the 3D image: the screen,
// the 2D layers behind and over it, and the pictures a pack can put in their
// place. They are the Model 3's and Sega Rally 2's packs' (see README.md
// here); the shaders have the same numbers.
#pragma once
#include <cstdint>

constexpr int SCREEN_W = 496, SCREEN_H = 384;
// The layers below the 3D image (the sky) are also drawn beyond both sides of
// the screen for widescreen. 440 on each side covers a 32:9 view (1366 wide);
// also in shaders/compose.frag
constexpr int BACK_MARGIN = 440, BACK_W = SCREEN_W + 2 * BACK_MARGIN;

// High-resolution text (a frame's letters: frame_scene.h, sharp_to_cells):
// 496x384 in 8x8 cells, 4 BGRA texels a cell, and one more row that lists
// the 2D replacement pictures (a frame's placed pictures). A letter's
// drawing is a square of the sheet of letters (R3DRenderer::set_text_atlas),
// 16 to a row, 80 texels a side with 8 of margin around the letter's 64: R
// how much of a texel is letter, G how much is outline or shadow, B where it
// is between the colour of the top and the bottom's (compose.frag)
constexpr int TEXT_CELLS_X = 62, TEXT_CELLS_Y = 48, TEXT_CELL_TEXELS = 4;
constexpr int TEXT_ROWS = TEXT_CELLS_Y + 1, TEXT_ROW_TEXELS = TEXT_CELLS_X * TEXT_CELL_TEXELS;
// Which sky and which point of it each back pixel shows (a frame's drawn
// skies: frame_scene.h, fit_skies), and three more rows: the skies' colours,
// and two the renderer keeps for itself (how the back layers move between
// game frames, x then y: sky_motion.h)
constexpr int SKY_COORDS_W = BACK_W, SKY_COORDS_H = SCREEN_H + 3;

constexpr uint32_t TEXTURE_SLOTS = 4096;   // texture pack images on the GPU (slot 0 = none)
constexpr uint32_t PICTURE_SLOTS = 64;     // 2D replacement pictures on the GPU (slot 0 = none)
// ... of which a frame's placed pictures take the first ones (the last 8 are
// the backdrops': compose.frag, SKY_FIRST_SLOT)
constexpr uint32_t PLACED_SLOTS = 55;
// ... and each sky's own picture one of the last
constexpr uint32_t SKY_SLOTS = 8, SKY_FIRST_SLOT = PICTURE_SLOTS - SKY_SLOTS;
