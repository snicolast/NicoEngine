// A Model 3 game running inside the engine (frame/source.h, nico::Live): the
// game's own emulator of the board and its recompiled program, started by
// the game's part of this (games/<game>/live_game.h), go on a thread of
// their own. Each time the game closes a frame, the memory of the Real3D it
// publishes is built by the game's own scene builder and turned into a Nico
// Frame (real3d_frame.h), as a snapshot's is (snapshot_source.cpp); the 2D
// layers are drawn by the game's own tile generator (screen_pack.h) and the
// texture memory goes into the frame as it is.
//
// The frames are taken as the game makes them, one for each of its own (57.5
// a second), with nothing in between: no motion made up for a faster screen.
//
// A game that gives its table (api/nico_game_api.h, version 2 on:
// NICO_GAME_TABLE) is started, held, given its controls and its settings
// and stopped through it, by the engine's host (host/game_table.h), which
// runs the control modules it is played with. What the board reads of it
// (its builder's moments, its skies, its objects, its report) is still the
// game's C++ (live_game.h). A game before that: all of it is.
//
// Compiled once for each game that can run, inside that game's namespace
// (CMakeLists.txt, nico_model3_live).
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "culling_ram.h"
#ifdef NICO_GAME_TABLE
#include "game_table.h"
#include "nico_game_api.h"
#endif
#include "game_scene.h"
#include "game_space.h"
#include "live_game.h"
#include "nico_frame.h"
#include "real3d_frame.h"
#include "scene_report.h"
#include "source.h"
#include "view_backs.h"
#include "whole_world.h"

#include "r3d_scene.h"
#include "r3d_state.h"
#include "runtime.h"
#include "game_packs.h"
#include "tilegen.h"

namespace {

class LiveSource final : public nico::Live {
public:
    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        pack_dir_ = dir;
        game::setup_pack(pack_, dir, slots);
        const bool screen = screen_.init(dir);
        composed_ = false;
        return pack_.active() || screen;
    }

    bool start(const std::string& data_dir, const std::string& save_dir, std::string& error) override {
        if (started_) {
            error = "the game is running already";
            return false;
        }
#ifdef NICO_GAME_TABLE
        if (!table_.start(data_dir, save_dir, pack_dir_, error)) return false;
#else
        if (!game::live_start(data_dir, save_dir, error)) return false;
#endif
        started_ = true;
        game::setup_builder(builder_);
        builder_.set_vrom(g_vrom.data(), g_vrom.size());
        game::live_builder(builder_, pack_);
        return true;
    }

#ifdef NICO_GAME_TABLE
    void hold(bool on) override {
        if (started_) table_.hold(on);
    }
    void devices(nico::Devices* all) override {
        if (!stopped_) table_.devices(all);
    }
#else
    void hold(bool on) override {
        if (started_) game::live_hold(on);
    }

    void devices(nico::Devices* all) override {
        if (!stopped_) game::live_devices(all);   // (before the game starts too: a menu's pages about them)
    }
#endif

    void pointer(float x, float y) override { pointer_[0] = x, pointer_[1] = y, pointed_ = true; }

    void controls(const std::function<bool(int)>* held) override {
#ifdef NICO_GAME_TABLE
        if (started_) table_.controls(held, pointed_ ? pointer_ : nullptr, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
#else
        if (started_) game::live_controls(held, pointed_ ? pointer_ : nullptr);
#endif
        pointed_ = false;   // (said anew each time, or the mouse is nowhere)
    }

    void wide(float by) override { wide_ = by; }
    void lighting(nico::Lighting lit) override { lit_ = lit; }
    void whole(bool on, bool discarded) override { whole_ = on, discarded_ = discarded; }
    bool skies() const override { return game::live_skies(); }
    std::vector<nico::WorldObject> objects() const override { return started_ && !stopped_ ? game::live_objects() : std::vector<nico::WorldObject>{}; }
#ifdef NICO_GAME_TABLE
    std::vector<nico::Sight> sights() const override { return started_ && !stopped_ ? table_.sights() : std::vector<nico::Sight>{}; }
#else
    std::vector<nico::Sight> sights() const override { return started_ && !stopped_ ? game::live_sights() : std::vector<nico::Sight>{}; }
#endif
    // (the game's tables, then the memory the frame in hand was made from, as the game wrote it)
    std::string report() const override {
        if (!started_ || stopped_) return {};
        // (what the nodes below the world's camera point to: where the game keeps that)
        std::vector<uint32_t> find;
        if (state_ && game::CAMERA_ROOT) {
            uint32_t vp = 0x800000;
            for (int k = 0; k < 64 && culling_ram::valid(vp); k++) {
                const uint32_t next = culling_ram::read(*state_, vp + 1);
                if (next == 0) break;
                for (uint32_t n : below_camera_root(*state_, vp))
                    if (const uint32_t w7 = culling_ram::read(*state_, n + 7); w7 & 0xFFFFFF) find.push_back(w7);
                if (next == 0x01000000 || !(next & 0xFFFFFF)) break;
                vp = next & 0xFFFFFF;
            }
        }
        std::string out = game::live_report(find);
        if (state_) out += scene_report(*state_);
        return out;
    }

#ifdef NICO_GAME_TABLE
    std::vector<std::string> keys() const override { return table_.keys(); }
    std::vector<nico::Setting> settings() const override { return table_.settings(); }
    bool set(const std::string& id, int value) override {
        if (!table_.set(id, value)) return false;
        made_ = false;
        return true;
    }
    // (a menu's pages of a game's own: not in the table yet)
#else
    std::vector<std::string> keys() const override { return game::live_keys(); }
    std::vector<nico::Setting> settings() const override { return game::live_settings(); }
    // (what is set may be of the picture, as the dust a game's builder
    // remakes: the frame in hand is made again, for whoever looks at it with
    // the game held)
    bool set(const std::string& id, int value) override {
        if (!game::live_set(id, value)) return false;
        made_ = false;
        return true;
    }
    std::vector<std::string> pages() const override { return game::live_pages(); }
    std::vector<nico::Row> rows(int page) const override { return game::live_rows(page); }
    nico::Prompt prompt() const override { return game::live_prompt(); }
    void ask(const nico::Ask& what) override { game::live_ask(what); }
    std::vector<nico::Menu::Key> in_menu(bool in_front) override { return stopped_ ? std::vector<nico::Menu::Key>{} : game::live_in_menu(in_front); }
#endif

    std::string times() const override {
        const double* t = times_;
        char text[300];
        snprintf(text, sizeof(text),
                 "making a frame, ms (eased): 2D layers %.2f, texture memory %.2f, 3D built %.2f, culled faces %.2f, "
                 "into the engine's frame %.2f, the rest %.2f",
                 t[0], t[1], t[2], t[3], t[4], t[5]);
        return text;
    }

    bool frame(nico::PackUse use, nico::Frame& out) override {
        // (where the time goes: times())
        double parts[6] = {};
        auto last = std::chrono::steady_clock::now();
        auto mark = [&](int part) {
            const auto t = std::chrono::steady_clock::now();
            parts[part] += std::chrono::duration<double, std::milli>(t - last).count();
            last = t;
        };
#ifdef NICO_GAME_TABLE
        if (!started_ || !table_.shown()) return false;
#else
        if (!started_ || !game::live_shown()) return false;
#endif
        std::shared_ptr<const R3DFrameState> state;
        {
            std::lock_guard<std::mutex> lock(g_r3d_mutex);
            state = g_r3d_latest;
        }
        // The 2D layers of the game's last vblank
        bool new_layers = false;
        {
            std::lock_guard<std::mutex> lock(g_video_mutex);
            if (!composed_ || g_video_frame != vblank_) {
                vblank_ = g_video_frame;
                vram_ = g_video_vram;
                new_layers = true;
            }
        }
        // The texture memory, whole, whenever the game wrote to it
        int y0 = 0, y1 = 0;
        const bool new_texels = g_texture_ram.take_dirty(rows_, y0, y1) || !texels_;
        if (!new_layers && !new_texels && made_ && state == state_ && use == use_ && wide_ == made_wide_ && lit_ == made_lit_ &&
            whole_ == made_whole_ && discarded_ == made_discarded_)
            return false;
        // (drawn again when the pack goes on or off: its letters and pictures are in them)
        // (... and when a player has the game's skies drawn anew, or no longer)
        const bool sharp = use.screen && screen_.active(), skies = game::live_skies();
        mark(5);
        if ((new_layers || sharp != sharp_ || skies != skies_) && vram_.size() >= TILEGEN_SIZE) {
            screen_.compose(vram_.data(), sharp, layers_, skies);
            composed_ = true;
            sharp_ = sharp;
            skies_ = skies;
        }
        mark(0);
        if (new_texels) {
            auto texels = std::make_shared<nico::Texels>();
            texels->w = texels->h = 2048;
            g_texture_ram.copy_all(texels->data);
            texels_ = std::move(texels);
        }
        mark(1);

        out.clear();
        out.screen_w = SCREEN_W, out.screen_h = SCREEN_H;
        // The 3D is built again only for a frame of it that is new, or what
        // it is built with changed. Not for new 2D layers or texture memory
        // alone (the game gives them apart from its 3D): the builder would
        // find each vertex where it was a build before, and the frame would
        // say nothing moved since the one before (Vertex::moved), which the
        // pictures between frames go by
        const bool rebuild = !made_ || state != state_ || use != use_ || wide_ != made_wide_ || lit_ != made_lit_ ||
                             whole_ != made_whole_ || discarded_ != made_discarded_;
        if (state && rebuild) {
            TexturePack* pack = game::pack_for(pack_, use.textures, lit_.shadows);
            use_pack(builder_, pack, &g_texture_ram);
            game::set_wide(builder_, wide_);
            game::live_before_build(builder_, wide_, lit_);
            // (the whole course: every node of the memory told not to cull)
            built_ = whole_ ? whole_world(state, discarded_) : state;
            builder_.build(*built_, scene_);
            game::live_after_build(scene_);
            mark(2);
            view_find_backs(*built_, g_vrom, pack, g_texture_ram, scene_, builder_.instances(), backs_);
            mark(3);
        }
        if (state && built_) {
            real3d_to_frame(scene_, backs_, builder_.instances(), out, wide_);
            frame_game_space(*built_, scene_, out);
        }
        out.texels = texels_;
        screen_to_frame(state ? &scene_ : nullptr, layers_, out);
        mark(4);
        for (int i = 0; i < 6; i++) times_[i] = times_[i] == 0 ? parts[i] : times_[i] * 0.9 + parts[i] * 0.1;
        made_wide_ = wide_;
        made_lit_ = lit_;
        made_whole_ = whole_, made_discarded_ = discarded_;
        state_ = std::move(state);
        use_ = use;
        made_ = true;
        return true;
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

    void stop() override {
        if (!started_ || stopped_) return;
        stopped_ = true;
#ifdef NICO_GAME_TABLE
        table_.stop();
#else
        game::live_stop();
#endif
    }

private:
#ifdef NICO_GAME_TABLE
    nico::GameTable table_{nico_game_entry()};
#endif
    std::string pack_dir_;   // the art packs' folder, as the viewer gave it
    bool started_ = false, stopped_ = false, made_ = false;
    float pointer_[2] = {0, 0};   // where the mouse points, said since the controls were last given
    bool pointed_ = false;
    nico::PackUse use_;
    nico::Lighting lit_, made_lit_;   // what the renderer adds to the light: asked for, and the last frame's
    float wide_ = 1, made_wide_ = 1;   // the picture's width over the game's screen: asked for, and the last frame's
    bool whole_ = false, discarded_ = false, made_whole_ = false, made_discarded_ = false;   // Source::whole: asked for, and the last frame's
    TexturePack pack_;
    R3DSceneBuilder builder_;   // (one for the whole run: it knows the frame before)
    R3DScene scene_;
    std::shared_ptr<const R3DFrameState> built_;
    double times_[6] = {};   // ms of the parts of frame() (times())   // what scene_ was built from (the whole course's, with it)
    ViewBacks backs_;
    std::shared_ptr<const R3DFrameState> state_;   // the one the last frame was made from
    uint64_t vblank_ = 0;                          // ... and the vblank its 2D layers are of
    std::vector<uint8_t> vram_;
    std::vector<uint16_t> rows_;
    std::shared_ptr<const nico::Texels> texels_;
    ScreenPack screen_;
    Layers layers_;          // the 2D of that vblank...
    bool skies_ = false;                       // ... and whether with the game's skies drawn anew
    bool composed_ = false, sharp_ = false;   // ...once there is one, and whether with the pack's letters and pictures
};

}   // namespace

std::unique_ptr<nico::Live> make_live() { return std::make_unique<LiveSource>(); }
