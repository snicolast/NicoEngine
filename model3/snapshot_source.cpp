// A Model 3 game's snapshots as a source of frames (frame/source.h): the
// snapshot is read (capture.h), its 3D is built by the game's own scene
// builder and turned into a Nico Frame (real3d_frame.h), its 2D layers are
// drawn by the game's own tile generator (screen_pack.h), and its texture
// memory goes into the frame as it is.
//
// It reaches the engine through the game API's table of a source
// (model3_new_source, NicoSource), read by frame/frame_tables.h: the same
// way a game's module will give it.
//
// Compiled once for each game, inside that game's namespace: game_entry() is
// what the rest of the program knows of it.
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "game_look.h"
#include "capture.h"
#include "frame_tables.h"
#include "game_scene.h"
#include "game_space.h"
#include "model3_tables.h"
#include "nico_frame.h"
#include "real3d_frame.h"
#include "source.h"
#include "view_backs.h"
#include "whole_world.h"

#include "r3d_scene.h"
#include "r3d_state.h"
#include "game_packs.h"
#include "tilegen.h"

namespace {

class SnapshotSource final : public nico::Source {
public:
    bool load_data(const std::string& dir, std::string& note) override {
        vrom_.clear();
        const std::string path = dir + "/vrom.bin";
        bool ok = false;
        if (FILE* f = fopen(path.c_str(), "rb")) {
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            vrom_.resize(size > 0 ? size_t(size) : 0);
            ok = !vrom_.empty() && fread(vrom_.data(), 1, vrom_.size(), f) == vrom_.size();
            fclose(f);
        }
        if (ok) {
            note = "VROM: " + path + " (" + std::to_string(vrom_.size() >> 20) + " MB)";
            return true;
        }
        vrom_.clear();
        note = "No vrom.bin in " + dir +
               ".\nIt is one of the files the game's build extracts from your own ROM (build.bat, or the launcher).\n"
               "Without it only the models the game keeps in RAM are drawn.";
        return false;
    }

    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        game::setup_pack(pack_, dir, slots);
        const bool screen = screen_.init(dir);
        composed_ = false;
        return pack_.active() || screen;
    }

    bool open(const std::string& path, std::string& error) override {
        Capture c;
        if (!load_capture(path, c, error)) return false;
        capture_ = std::move(c);
        auto texels = std::make_shared<nico::Texels>();
        texels->w = texels->h = 2048;
        texels->data = std::move(capture_.texels);
        ram_.load_all(texels->data);
        texels_ = std::move(texels);

        composed_ = false;   // (its 2D layers are drawn when a frame is asked for: with the pack or without)
        return true;
    }

    void wide(float by) override { wide_ = by; }
    void skies(bool on) override { skies_ = on; }
    nico::Look look() const override { return game_look(); }
    void lighting(nico::Lighting lit) override { shadows_ = lit.shadows; }
    void whole(bool on, bool discarded) override { whole_ = on, discarded_ = discarded; }

    // (a builder of its own each time: it keeps the previous frame to tell
    // what moved, and a snapshot has none)
    void frame(nico::PackUse use, nico::Frame& out) override {
        out.clear();
        if (!capture_.state) return;
        TexturePack* pack = game::pack_for(pack_, use.textures, shadows_);
        R3DSceneBuilder builder;
        game::setup_builder(builder);
        builder.set_vrom(vrom_.data(), vrom_.size());
        use_pack(builder, pack, &ram_);
        game::set_wide(builder, wide_);
        // (the whole course: every node of the memory told not to cull)
        const std::shared_ptr<const R3DFrameState> state = whole_ ? whole_world(capture_.state, discarded_) : capture_.state;
        builder.build(*state, scene_);
        view_find_backs(*state, vrom_, pack, ram_, scene_, builder.instances(), backs_);
        real3d_to_frame(scene_, backs_, builder.instances(), out, wide_);
        frame_game_space(*state, scene_, out);
        // The 2D layers: the tile generator's picture below the 3D image,
        // wider than the screen for a wide window, and the one above it
        const bool sharp = use.screen && screen_.active();
        if (!composed_ || sharp != sharp_ || skies_ != skies_drawn_) {
            screen_.compose(capture_.vram.data(), sharp, layers_, skies_);
            composed_ = true;
            sharp_ = sharp;
            skies_drawn_ = skies_;
        }
        out.texels = texels_;
        screen_to_frame(&scene_, layers_, out);
    }

    std::vector<nico::Image> take_images() override {
        std::vector<nico::Image> out;
        for (RgbaImage& src : pack_.take_new_images()) {
            nico::Image& image = out.emplace_back();
            image.slot = src.slot;
            image.w = src.w, image.h = src.h;
            image.rgba = std::move(src.rgba);
        }
        for (nico::Image& image : screen_.take_images()) out.push_back(std::move(image));
        return out;
    }

private:
    std::vector<uint8_t> vrom_;
    R3DTextureRam ram_;
    TexturePack pack_;
    Capture capture_;   // (its texels are the frame's: texels_)
    float wide_ = 1;    // the picture's width over the game's screen
    bool whole_ = false, discarded_ = false;   // the whole of the memory, and what the game turned off too (Source::whole)
    R3DScene scene_;
    ViewBacks backs_;
    std::shared_ptr<const nico::Texels> texels_;
    ScreenPack screen_;
    Layers layers_;                          // the open snapshot's 2D...
    bool composed_ = false, sharp_ = false;   // ...once drawn, and whether with the pack
    bool skies_ = false, skies_drawn_ = false;   // the game's skies drawn anew: asked for, and in that 2D
    bool shadows_ = false;   // the renderer casts the sun's shadows (lighting)
};

// (through the table, as from a game's module)
std::unique_ptr<nico::Source> make_source() { return nico::table_source(model3_new_source()); }

}   // namespace

const NicoSource* model3_new_source() { return nico::source_table(std::make_unique<SnapshotSource>()); }

const nico::Game& game_entry() {
    static const nico::Game entry{game::NAME, game::ID, game::REPO, game::EXE, make_source, game::EXTRAS ? uint32_t(nico::ExtrasAll) : 0u};
    return entry;
}
