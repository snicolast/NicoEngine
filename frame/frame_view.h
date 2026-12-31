// A Nico Frame across the game API (api/nico_game_api.h, version 6). The
// game's module gives views of the frames its board's adapter makes
// (FrameViewer: lists it points into, nothing copied), and the engine makes
// a Frame of its own of each view (FrameReader: what it keeps, copied). The
// parts a frame shares with the ones after it (the pictures behind and over
// the views, the drawn skies, the scroll, the texture memory) cross once:
// the viewer names each by a serial, and the reader keeps the copy it made
// of one while the serial stays, so that frames made one after the other
// share them on the engine's side too, as they did on the game's.
//
// The same for the pack's pictures, the game's calibration of the extras and
// the things it places in its world. Compiled with no game: the game's
// module has it from the engine it keeps, and the engine has it for itself.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "nico_frame.h"
#include "nico_game_api.h"
#include "source.h"

namespace nico {

// The game's side: a view of each frame it made
class FrameViewer {
public:
    // A view of `frame` in `out`, good while `frame` stays as it is and until
    // the next call
    void view(const Frame& frame, NicoFrameView& out);

private:
    // (a shared part and its serial: the last of each kind given, held so
    // that no other part takes its address while the serial stands for it)
    struct Kept {
        std::shared_ptr<const void> it;
        uint64_t serial = 0;
    };
    uint64_t serial_of(Kept& kept, std::shared_ptr<const void> now);
    uint64_t last_serial_ = 0;
    Kept behind_, over_, over_upper_, over_lower_, skies_, scroll_, texels_;
    Kept mesh_;
    NicoPicture behind_view_{}, over_view_{}, over_upper_view_{}, over_lower_view_{};
    NicoSkies skies_view_{};
    NicoScroll scroll_view_{};
    NicoTexels texels_view_{};
    std::vector<NicoPlaced> placed_;
};

// The engine's side: a Frame of its own of each view, in the place of what
// `out` held
class FrameReader {
public:
    void read(const NicoFrameView& view, Frame& out);

private:
    template <class T>
    struct Kept {
        uint64_t serial = 0;
        std::shared_ptr<const T> it;
    };
    Kept<Picture> behind_, over_, over_upper_, over_lower_;
    Kept<Skies> skies_;
    Kept<Scroll> scroll_;
    Kept<Texels> texels_;
    Kept<struct MeshStore> mesh_;
    size_t copied_ = 0;
};

// The pack's pictures: views of `images` (good while they stay as they are),
// and copies of views
void view_images(const std::vector<Image>& images, std::vector<NicoImage>& out);
std::vector<Image> read_images(const NicoImage* images, size_t count);

// The game's calibration of the extras, either way
NicoLook view_look(const Look& look);
Look read_look(const NicoLook& look);

// What the game placed in its world: views of `objects` (their kinds point
// into them), and copies of views
void view_objects(const std::vector<WorldObject>& objects, std::vector<NicoWorldObject>& out);
std::vector<WorldObject> read_objects(const NicoWorldObject* objects, size_t count);

}   // namespace nico
