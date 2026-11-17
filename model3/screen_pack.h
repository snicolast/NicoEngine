// The 2D of a Model 3 game's frame: what its tile generator draws behind the
// 3D image and over it, as the pictures of a Nico Frame, and, when asked for
// it sharp, what the game's pack draws in the place of parts of them: the
// letters it has drawings of (the pack's text/ folder) and the pictures it
// has for a dial, a sign or a title (2d/ over the 3D image, 2d_back/ behind
// it). The game's own code finds them (tilegen.h, text_hd.h, pack2d.h), as
// its own program does; here they are written the frame's way
// (nico::Letter, nico::Placed), which no renderer or tool needs the game for.
//
// Not yet: the pictures a pack has for the backdrops (sky_pack.h).
//
// Compiled once for each game, inside that game's namespace.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nico_frame.h"

#include "pack2d.h"
#include "text_hd.h"

// The 2D of one frame
struct Layers {
    std::shared_ptr<const nico::Picture> behind, over;
    // `over` as the board drew it, where letters or pictures were taken out
    // of it (nullptr: nothing was): what a game's rules about its own screen
    // look at (game::bands). Only whether a pixel shows is right in it
    std::shared_ptr<const nico::Picture> whole;
    std::vector<nico::Letter> letters;
    std::vector<nico::Placed> placed;
    float fade = 0;   // (Frame::fade)
};

class ScreenPack {
public:
    // The pack in `dir`. false: it has nothing for the 2D
    bool init(const std::string& dir);
    bool active() const { return has_text_ || !front_.empty() || !back_.empty(); }

    // The layers of the tile generator's memory `vram` (TILEGEN_SIZE bytes).
    // sharp: with the pack's letters and pictures, left out of the pictures
    void compose(const uint8_t* vram, bool sharp, Layers& out);
    // The pack's pictures the layers composed since the last call need
    std::vector<nico::Image> take_images();

private:
    void learn(Pack2D& pack, std::vector<uint32_t>& ids);

    TextHD text_;
    Pack2D front_, back_;
    bool has_text_ = false, sheet_given_ = false;
    // The number each picture has in a frame (Placed::image), by the slot
    // its Pack2D gave it. A picture has the same number whoever of this game
    // loads it (the snapshots' source and the running game each have a pack)
    std::vector<uint32_t> front_ids_, back_ids_;
    std::vector<nico::Image> pending_;
    std::vector<uint32_t> cells_, front_raw_, front_raw_top_, front_under_, back_raw_, back_raw_top_, back_under_;
};

// The cells the game's own renderer is given (text_hd.h: TextHD::ROWS rows of
// ROW_TEXELS) read as a frame's letters and placed pictures. front_ids,
// back_ids: the frame's number for each slot of the pictures over the 3D
// image and behind it (0 or missing: that picture is left out)
void cells_to_sharp(const uint32_t* cells, const std::vector<uint32_t>& front_ids, const std::vector<uint32_t>& back_ids,
                    std::vector<nico::Letter>& letters, std::vector<nico::Placed>& placed);
