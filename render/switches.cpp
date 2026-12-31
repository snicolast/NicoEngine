#include "switches.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>

namespace nico {

const std::vector<Switch>& switches() {
    static const std::vector<Switch> all = {
        // The window and the display
        {"NICO_WINDOW_POS", "SR2_WINDOW_POS", "x,y: the window there (-30000,0: out of sight, for test runs)"},
        {"NICO_BACKGROUND", "LW_BACKGROUND", "set: the window opens behind the others and takes no keyboard"},
        {"NICO_FAKE_MONITOR", "SR2_FAKE_MONITOR", "x,y,w,h: full screen goes to that rectangle as if it were a monitor"},
        {"NICO_DISPLAY_DRY_RUN", "SR2_DISPLAY_DRYRUN", "set: full screen and display modes change nothing on the screen (tests)"},
        {"NICO_ALL_MODES", "LW_ALL_MODES", "set: every display mode the monitor lists, before the usual shapes are picked"},
        {"NICO_NO_VSYNC", "LW_NO_VSYNC", "set: no adaptive vsync and no mailbox, as when the driver forces vsync off"},
        {"NICO_PIPELINE_THREADS", "", "1-4: limit threads building pipelines at start-up (1: serial)"},
        {"NICO_RT_ANY_GPU", "", "1: ray tracing on any graphics card that has it, integrated ones and those with no RT cores too"},
        {"NICO_R3D_REUSE_UPLOADS", "", "1: reuse scene vertices between images of the same scene (experimental)"},
        // Timing
        {"NICO_GPU_TIME", "SR2_GPUTIME,LW_GPUTIME", "set: what each part of the frame takes on the GPU, in the console now and then"},
        {"NICO_GPU_LOG", "SR2_GPULOG", "file: the same, every frame, written to that file"},
        // Shadows and rays
        {"NICO_SHADOW_MAP_SIZE", "", "2048: Performance at start-up, 4096: High (default)"},
        {"NICO_SHADOW_DEPTH", "SR2_SHADOW_DEPTH", "number: how dark the sun's shadows are (1: as they are)"},
        {"NICO_SHADOW_RAYS", "SR2_SHADOW_RAYS", "number: the rays toward the sun's disc each pixel (24)"},
        {"NICO_SHADOW_FOUR", "SR2_SHADOW_FOUR", "set: every pixel its own four rim rays"},
        {"NICO_SHADOW_DISC_ALONE", "SR2_SHADOW_DISC_ALONE", "set: the rays inside the disc every pixel's own, not shared by 2x2 pixels"},
        {"NICO_SHADOWMAP_BACKS", "SR2_SHADOWMAP_BACKS", "0: the shadow map without the faces the game culled"},
        {"NICO_RT_SPLIT", "LW_RTSPLIT", "set: the picture traced on the left, shadow-mapped on the right"},
        {"NICO_RT_WIDEN", "", "0: the traced shadows' triangles widened one by one, as before, not four at a time; check: both compared, and one by one drawn"},
        {"NICO_RT_SEAL", "SR2_RT_SEAL", "number: how far the traced shadows' triangles are widened (0: not at all, as before)"},
        {"NICO_RT_BACKS", "SR2_RT_BACKS", "0: the world's culled faces left out of the rays, as before"},
        {"NICO_WITH_WORLD_SHADOWS", "", "0: what a game draws with the world's camera in views of its own (people, ships) casts no sun shadow, as before"},
        {"NICO_RT_FAST_BUILD", "SR2_RT_FAST_BUILD", "set: the ray structures built fast rather than traced fast, as before"},
        {"NICO_RT_REBUILD", "", "set: the ray structures built anew for every image, not refitted between game frames, as before"},
        {"NICO_FLAT_SHADOWS", "SR2_FLAT_SHADOWS", "set: flat figures cast shadows as before, to compare"},
        {"NICO_LOD_SHADOWS", "SR2_LOD_SHADOWS", "0: shadows not from the last level of detail, as before (they popped in)"},
        {"NICO_AO_ALL_RAYS", "SR2_AO_ALL_RAYS", "set: the ambient occlusion without its probing rays first"},
        {"NICO_GI", "SR2_GI", "strength,rays,reach: the bounced light (1,2,30)"},
        {"NICO_GI_TURN", "SR2_GI_TURN", "set: with DLAA, the bounced light's rays turn every frame"},
        // Light and colour
        {"NICO_FOG_SUN", "LW_FOGSUN", "x,y,z: the sun the fog is lit by, in view space"},
        {"NICO_MIST", "LW_MIST", "upwards,banks: the mist's shape"},
        // The weather
        {"NICO_RAIN", "LW_RAIN", "0 to 1: it rains that much, wherever the camera is (with Rain on)"},
        {"NICO_RAIN_LOG", "LW_RAINDBG", "set: the game's rain and the renderer's, each game frame, in the console"},
        {"NICO_SHELTER_LOG", "LW_SHELTERDBG", "set: whether a roof is over the camera, in the console"},
        {"NICO_FLASH", "LW_FLASH", "0 to 1: a lightning flash that brightness, its channel where the camera looks"},
        {"NICO_TONE", "SR2_TONE", "two numbers: the tone curve"},
        // The cars
        {"NICO_CAR_FILL", "SR2_CAR_FILL", "two numbers: the light the cars are filled with"},
        {"NICO_CAR_SHADOW", "SR2_CAR_SHADOW", "0: the cars' shadows from the probes alone, not pixel by pixel"},
        {"NICO_CAR_SHADE", "SR2_CAR_SHADE", "three numbers: how much of the fill a car in the shade keeps"},
        {"NICO_CAR_SHADOWMAP", "SR2_CAR_SHADOWMAP", "1: the cars cast into the shadow map as well, to compare"},
        {"NICO_CAR_PROBE", "SR2_CAR_PROBE", "two numbers: what the cars' light probes take"},
        {"NICO_CAR_PROBE_TAU", "SR2_CAR_PROBE_TAU", "seconds: how fast the cars' light probes follow (0.1)"},
        // The HUD
        {"NICO_SHOW_BETWEEN", "SR2_SHOW_BETWEEN", "set: a HUD over what is left between two screens drawn as the game draws it, not black"},
        // The menu's backdrop
        {"NICO_MENU_TIME", "SR2_MENU_TIME", "seconds: the backdrop starts that far into its movement"},
        {"NICO_MENU_DUST", "SR2_MENU_DUST", "0 or 1: the backdrop's dust"},
        {"NICO_MENU_FPS", "SR2_MENU_FPS", "number: the backdrop moves as at that many frames a second"},
    };
    return all;
}

const char* env(const char* name) {
    if (const char* v = getenv(name)) return v;
    for (const Switch& s : switches()) {
        if (strcmp(s.name, name) != 0) continue;
        std::string was = s.was;
        for (size_t at = 0; !was.empty();) {
            const size_t comma = was.find(',', at);
            const std::string old = was.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
            if (const char* v = getenv(old.c_str())) {
                static std::mutex lock;
                static std::set<std::string> told;
                const std::lock_guard<std::mutex> hold(lock);
                if (told.insert(old).second) printf("%s is read as %s, its new name\n", old.c_str(), name);
                return v;
            }
            if (comma == std::string::npos) break;
            at = comma + 1;
        }
        break;
    }
    return nullptr;
}

}  // namespace nico
