// The 2D of a Model 3 game's frame: what its tile generator draws behind the
// 3D image and over it, as the pictures of a Nico Frame, and, when asked for
// it sharp, what the game's pack draws in the place of parts of them: the
// letters it has drawings of (the pack's text/ folder) and the pictures it
// has for a dial, a sign or a title (2d/ over the 3D image, 2d_back/ behind
// it). The game's own code finds them (tilegen.h, text_hd.h, pack2d.h), as
// its own program does; here they are written the frame's way
// (nico::Letter, nico::Placed), which no renderer or tool needs the game for.
//
// And, when asked for it, the game's skies drawn anew, where the game's own
// code does that (sky_pack.h with its procedural skies: The Lost World): as
// a frame's drawn skies (nico::Skies). The pictures a pack has for the
// backdrops (its sky/ folder; sky_pack.h finds them) are skies of a frame
// too, shown as they are (nico::DrawnSky::picture).
//
// A game whose own code has no pack (game_packs.h: Star Wars Trilogy) has
// only its tile generator's pictures and the skies.
//
// Compiled once for each game, inside that game's namespace.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game_packs.h"
#include "nico_frame.h"
#include "sky_pack.h"
#if NICO_GAME_PACKS
#include "pack2d.h"
#include "text_hd.h"
#endif

// The 2D of one frame
struct Layers {
    std::shared_ptr<const nico::Picture> behind, over;
    // `over` as the board drew it, where letters or pictures were taken out
    // of it (nullptr: nothing was): what a game's rules about its own screen
    // look at (game::bands). Only whether a pixel shows is right in it
    std::shared_ptr<const nico::Picture> whole;
    // The two planes of `over`, the upper pair of layers and the lower one,
    // while the game wants them apart (its game_scene.h: split_planes) and
    // the lower one shows something (nico::Frame::over_upper). nullptr
    // otherwise. The game's rules (game::bands) look at the upper one then
    std::shared_ptr<const nico::Picture> upper, lower;
    std::vector<nico::Letter> letters;
    std::vector<nico::Placed> placed;
    float fade = 0;   // (Frame::fade)
    std::shared_ptr<const nico::Skies> skies;   // (Frame::skies)
    std::shared_ptr<const nico::Scroll> scroll;   // (Frame::behind_scroll)
};

class ScreenPack {
public:
    // The pack in `dir`. false: it has nothing for the 2D
    bool init(const std::string& dir);
#if NICO_GAME_PACKS
    bool active() const { return has_text_ || !front_.empty() || !back_.empty() || has_sky_; }
#else
    bool active() const { return false; }
#endif

    // The layers of the tile generator's memory `vram` (TILEGEN_SIZE bytes).
    // sharp: with the pack's letters and pictures, left out of the pictures,
    // and its pictures for the backdrops in the frame's skies.
    // skies: with the game's skies drawn anew, where the game's own code
    // does that (game::DRAWN_SKIES): it finds the layers that are skies and
    // draws each again into the picture behind, and the frame says where
    // `number`: the game's frame (vblank) the layers are of (Scroll::number)
    void compose(const uint8_t* vram, bool sharp, Layers& out, bool skies = false, uint64_t number = 0);
    // The pack's pictures the layers composed since the last call need
    std::vector<nico::Image> take_images();

private:
#if NICO_GAME_PACKS
    void learn(Pack2D& pack, std::vector<uint32_t>& ids);

    TextHD text_;
    Pack2D front_, back_;
    bool has_text_ = false, sheet_given_ = false;
    // The game's finder of skies once more, this one given the pack's sky/
    // folder: the one a sharp frame is made with (the other knows of no
    // pack: a frame made without one has none of its pictures)
    SkyPack sky_files_;
    uint32_t sky_file_ids_[nico::Skies::MOST] = {};
    bool has_sky_ = false;
    // The number each picture has in a frame (Placed::image), by the slot
    // its Pack2D gave it. A picture has the same number whoever of this game
    // loads it (the snapshots' source and the running game each have a pack)
    std::vector<uint32_t> front_ids_, back_ids_;
    std::vector<uint32_t> before_;   // (the picture over the views before a pack took any of it)
    std::vector<uint32_t> cells_, front_raw_, front_raw_top_, back_raw_, back_raw_top_, back_under_;
#endif
    std::vector<nico::Image> pending_;
    // What the upper pair of layers shows over the 3D image, and the lower
    std::vector<uint32_t> front_top_, front_under_;
    // The game's own finder of skies (its sky_pack.h), given no folder: it
    // has no pictures of a pack, only the skies it draws anew. And the
    // frame's number for the picture it keeps of each (by its slot, from the first)
    SkyPack sky_;
    uint32_t sky_ids_[nico::Skies::MOST] = {};
    std::vector<uint32_t> sky_coords_;
};

// The cells the game's own renderer is given (text_hd.h: TextHD::ROWS rows of
// ROW_TEXELS) read as a frame's letters and placed pictures. front_ids,
// back_ids: the frame's number for each slot of the pictures over the 3D
// image and behind it (0 or missing: that picture is left out)
// The sky coordinates the game's own renderer is given (tilegen.h:
// SKY_COORDS_W by SKY_COORDS_H) read as a frame's drawn skies. ids: the
// frame's number for the picture of each of the eight slots (0: none).
// A pixel that shows a pack's picture and not a sky drawn anew: a sky that
// is that picture. nullptr: no pixel shows one
std::shared_ptr<const nico::Skies> coords_to_skies(const uint32_t* coords, const uint32_t* ids);

#if NICO_GAME_PACKS
void cells_to_sharp(const uint32_t* cells, const std::vector<uint32_t>& front_ids, const std::vector<uint32_t>& back_ids,
                    std::vector<nico::Letter>& letters, std::vector<nico::Placed>& placed);
#endif
