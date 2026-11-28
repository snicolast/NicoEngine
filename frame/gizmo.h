// The editor's gizmo: the handles drawn over the selected model to move,
// turn and scale it with the mouse, and what a drag of one does to the
// Mod's edit (mod.h). Game-free and toolkit-free: it says where the handles
// are in the window and what an edit becomes; the viewer draws them.
//
// Moving is along the model's axes as the game has them (Edit::move);
// turning and scaling are about its own axes as it is turned (Edit::turn,
// Edit::scale), so their handles turn with it.
//
// The handles stand on the model's own origin, where the game places it
// (Pivot::Origin), or in the middle of it (Pivot::Centre, as Unity's
// Center): a piece of scenery the game places by an origin far away has its
// handles on it all the same. There, turning and scaling are about that
// middle: the edit keeps its turn and scale about the origin (Edit), and its
// move makes up for the difference.
#pragma once
#include <array>
#include <vector>

#include "free_view.h"
#include "mod.h"

namespace nico {

enum class Tool { Select, Move, Turn, Scale };
enum class Pivot { Origin, Centre };

struct Gizmo {
    Tool tool = Tool::Select;
    bool shown = false;           // the model is in front of the camera, and the tool has handles
    float centre[2] = {0, 0};     // where the handles stand, in the window
    float at[3] = {0, 0, 0};      // ...and in the frame as the camera sees it
    // Pivot::Centre: that point of the model as it is before the edit turns
    // and scales it, along its own axes from its origin (what a turn or a
    // scale goes about, gizmo_drag)
    bool centred = false;
    float about[3] = {0, 0, 0};
    float length = 0;             // how long the handles are, in the frame's unit
    // Each axis, x y z: its end in the window (Move, Scale), whether it can be
    // dragged (it does not point at the camera), whether it points towards it
    float tip[3][2] = {};
    bool usable[3] = {};
    bool toward[3] = {};
    float unit[3] = {1, 1, 1};    // Move: the frame's unit along the axis per unit of Edit::move
    bool mirrored = false;        // its axes are a mirror's (the game's often are): a turn goes the other way round
    std::vector<std::array<float, 2>> ring[3];   // Turn: the ring about each axis, a line through these points
};

// The handles of the tool for the model `model` of a frame as the camera
// sees it (seen_from), with the edit it has now (nullptr: none), `pixels`
// long on the screen, on its origin or in the middle of it (the middle of
// the box about its triangles)
Gizmo gizmo_of(const Frame& seen, size_t model, const Edit* edit, Tool tool, const Layout& lay, float pixels, Pivot pivot = Pivot::Origin);

// The handle under a point of the window, within `reach` pixels: 0, 1, 2 an
// axis, 3 the centre (Scale: all three axes at once), -1 none
int gizmo_handle(const Gizmo& g, float x, float y, float reach);

// What a drag of handle `handle` from (x0, y0) to (x, y) makes of an edit's
// transform, the gizmo and the edit (`from`) as they were when it began.
// `snap`: Move by tenths of a unit, Turn by 15 degrees, Scale by tenths.
// A gizmo `centred`: turned or scaled about its middle (the move makes up for it)
void gizmo_drag(const Gizmo& g, int handle, float x0, float y0, float x, float y, const Edit& from, bool snap, float move[3], float turn[3],
                float scale[3]);

}  // namespace nico
