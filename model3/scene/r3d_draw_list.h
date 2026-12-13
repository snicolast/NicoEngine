// A draw names a local mesh and the actual instance in the builder's list.
// Use instances()[viewport][instance] after pair_copies for its final motion
// key, path, LOD and pass ranges. Viewports are in build order, not priority order.
#pragma once
#include "r3d_mesh.h"

namespace model3_mesh {

struct Draw {
    uint32_t mesh, viewport, instance;
    float matrix[16];   // model to view, column-major, including scale
    float model_scale, alpha;
    int tex_x, tex_y, page;
    uint32_t color_table;
};

enum class Mode { Off, Check, Replay };
// An explicit diagnostic run keeps the counters on stderr. A game that
// chooses Replay for ordinary play gets the same draw list without the log.
struct Options {
    Mode mode;
    bool diagnostics;
};
Options environment_options(Mode game_default = Mode::Off);
inline Mode environment_mode() { return environment_options().mode; }

struct DrawList {
    uint64_t frame = 0;
    std::vector<Draw> draws;   // no_mesh means the ordinary path (including RAM)
    size_t ram = 0, fallback = 0, checked = 0, mismatches = 0;

    void report(const Cache& cache) const;
    void begin(uint64_t number) {
        frame = number;
        draws.clear();
        ram = fallback = checked = mismatches = 0;
    }
};

} // namespace model3_mesh
