// The frames of a Model 3 game running inside the engine (frame_tables.h,
// nico::LiveFrames): the game's own emulator of the board and its
// recompiled program, started by the engine's host, go on a thread of their
// own. Each time the game closes a frame, the memory of the Real3D it
// publishes is built by the game's own scene builder and turned into a Nico
// Frame (real3d_frame.h), as a snapshot's is (snapshot_source.cpp); the 2D
// layers are drawn by the game's own tile generator (screen_pack.h) and the
// texture memory goes into the frame as it is.
//
// The frames are taken as the game makes them, one for each of its own (57.5
// a second); the viewer draws the pictures between them (Motion Smooth).
// While the game plays they are made ahead on a thread of this one's own
// (ahead()), as the game's own program makes them on its preparation thread:
// making one (its 2D layers, beside its 3D; the culled faces' second build)
// takes longer than the viewer may spend on a picture. Held, each is made
// when asked for, before frame() answers.
//
// They reach the engine through the game API's table of them
// (model3_new_live_frames, NicoLiveFrames), the same whether the game is
// compiled into the engine or a module of its own. What the board reads of
// the game (its builder's moments, its skies, its objects, its report) is
// the game's C++ (live_game.h), compiled with this.
//
// Compiled once for each game that can run, inside that game's namespace
// (CMakeLists.txt, nico_model3_live).
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <future>
#include <thread>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "culling_ram.h"
#include "frame_delivery.h"
#include "frame_tables.h"
#include "nico_game_api.h"
#include "game_scene.h"
#include "game_space.h"
#include "live_game.h"
#include "model3_tables.h"
#include "nico_frame.h"
#include "real3d_frame.h"
#include "scene_report.h"
#include "source.h"
#include "view_backs.h"
#include "whole_world.h"

#include "r3d_scene.h"
#include "r3d_state.h"
#ifdef NICO_MODEL3_MESH_LINKS
#include "mesh_stream.h"
#include "instance_stream.h"
#endif
#include "runtime.h"
#include "game_packs.h"
#include "tilegen.h"

namespace {

// Whether the game draws a picture yet (it goes through its power-on tests
// unseen first): its table says, for a game that gives one
bool shown() {
#ifdef NICO_GAME_TABLE
    const NicoGame* game = nico_game_entry();
    return game && game->shown && game->shown() != 0;
#else
    return game::live_shown();
#endif
}

// Only runtimes that signal tile snapshots can overlap the wait with the
// scene build. Older runtimes still sample at the end of the build.
#ifdef NICO_VIDEO_READY
std::condition_variable* const video_ready = &NICO_VIDEO_READY;
#else
std::condition_variable build_finished;
std::condition_variable* const video_ready = &build_finished;
#endif

class Model3LiveFrames final : public nico::LiveFrames {
public:
    ~Model3LiveFrames() override { end_worker(); }

    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        std::lock_guard<std::mutex> making(make_mutex_);
        game::setup_pack(pack_, dir, slots);
        const bool screen = screen_.init(dir);
        composed_ = false;
        return pack_.active() || screen;
    }

    // (the game started: its builder set up for the whole run)
    void started() override {
        if (started_) return;
        started_ = true;
        game::setup_builder(builder_);
        builder_.set_vrom(g_vrom.data(), g_vrom.size());
        game::live_builder(builder_, pack_);
#ifdef NICO_MODEL3_MESH_LINKS
        if (builder_.placements())
            placements_ = std::make_unique<model3_world::InstanceStream>(builder_.instance_metres());
        if (builder_.resident_meshes()) {
            builder_.capture_mesh_links(true);
            backs_.allow_direct = true;
            meshes_ = std::make_unique<model3_mesh::MeshStream>();
        }
#endif
    }

    void stop() override {
        if (!started_ || stopped_) return;
        end_worker();
        stopped_ = true;
    }

    void wide(float by) override {
        std::lock_guard<std::mutex> lock(mutex_);
        ask_.wide = by;
    }
    void lighting(nico::Lighting lit) override {
        std::lock_guard<std::mutex> lock(mutex_);
        ask_.lit = lit;
    }
    void whole(bool on, bool discarded) override {
        std::lock_guard<std::mutex> lock(mutex_);
        ask_.whole = on, ask_.discarded = discarded;
    }
    // While the game plays: the frames made ahead on a thread of their own
    void ahead(bool on, bool smooth) override {
        if (on && !worker_.joinable() && started_ && !stopped_) worker_ = std::thread([this] { work(); });
        std::lock_guard<std::mutex> lock(mutex_);
        ahead_ = on;
        delivery_.smooth(on && smooth);
        wake_.notify_all();
    }
    // (a setting of the game's changes in between: never while a frame is made)
    void pause(bool on) override {
        if (on) make_mutex_.lock();
        else make_mutex_.unlock();
    }
    void again() override {
        std::lock_guard<std::mutex> lock(mutex_);
        again_ = true;
        delivery_.discard_previous();
    }
    bool skies() const override { return game::live_skies(); }
    std::vector<nico::WorldObject> objects() const override { return started_ && !stopped_ ? game::live_objects() : std::vector<nico::WorldObject>{}; }
    // (the game's tables, then the memory the frame in hand was made from, as the game wrote it)
    std::string report() const override {
        if (!started_ || stopped_) return {};
        std::lock_guard<std::mutex> making(make_mutex_);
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

    std::string times() const override {
        double t[6];
        {
            std::lock_guard<std::mutex> lock(mutex_);
            memcpy(t, times_, sizeof(t));
        }
        char text[300];
        snprintf(text, sizeof(text),
                 "making a frame, ms (eased): 2D layers %.2f, texture memory %.2f, 3D built %.2f, culled faces %.2f, "
                 "into the engine's frame %.2f, the rest %.2f",
                 t[0], t[1], t[2], t[3], t[4], t[5]);
        return text;
    }

    // The next frame made, if the viewer has not had it. Held, it is made
    // now; going, the thread makes it, and this waits only for one made as
    // asked when what is asked changed (the pack, the light, the width...)
    bool frame(nico::PackUse use, nico::Frame& out) override {
        if (!started_) return false;
        bool ahead;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ask_.use = use;
            ahead = ahead_;
        }
        if (!ahead) {
            std::lock_guard<std::mutex> making(make_mutex_);
            make_once();
        }
        std::unique_lock<std::mutex> lock(mutex_);
        if (ahead && (again_ || !(made_ask_ == ask_))) {
            wake_.notify_all();
            made_.wait_for(lock, std::chrono::seconds(2), [&] { return !again_ && made_ask_ == ask_; });
        }
        if (again_ || !(made_ask_ == ask_)) delivery_.discard_previous();
        return delivery_.take(out);
    }

    std::vector<nico::Image> take_images() override {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<nico::Image> out = std::move(images_);
        images_.clear();
        return out;
    }

private:
    // What the viewer asks the frames to be made with
    struct Ask {
        nico::PackUse use;
        nico::Lighting lit;
        float wide = 1;
        bool whole = false, discarded = false;
        bool operator==(const Ask&) const = default;
    };

    static double now_seconds() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // One frame made, as asked now, if anything is new (make_mutex_ held)
    void make_once() {
        Ask ask;
        bool again, ordered;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ask = ask_;
            ordered = delivery_.ordered();
            again = again_;
            again_ = false;
        }
        std::vector<nico::Image> images;
        double parts[6] = {};
        if (!make(ask, again, ordered, spare_, images, parts)) {
            // (made as asked already: frame() waits for nothing)
            std::lock_guard<std::mutex> lock(mutex_);
            made_ask_ = ask;
            made_.notify_all();
            return;
        }
        // (when: how long it waits for the viewer keeps Motion Smooth's clock in step)
        spare_.ready = now_seconds();
        std::lock_guard<std::mutex> lock(mutex_);
        delivery_.publish(spare_);
        if (again || again_ || !(made_ask_ == ask) || !(ask_ == ask)) delivery_.discard_previous();
        ready_serial_++;
        made_ask_ = ask;
        for (nico::Image& image : images) images_.push_back(std::move(image));
        for (int i = 0; i < 6; i++) times_[i] = times_[i] == 0 ? parts[i] : times_[i] * 0.9 + parts[i] * 0.1;
        made_.notify_all();
    }

    // The thread that makes them ahead: as soon as the game has something new
    void work() {
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                if (quit_) return;
                if (!ahead_) {
                    wake_.wait(lock, [&] { return quit_ || ahead_; });
                    continue;
                }
            }
            uint64_t serial;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                serial = ready_serial_;
            }
#ifdef NICO_VIDEO_BEFORE
            std::shared_ptr<const R3DFrameState> before;   // (what the game had as this began)
            {
                std::lock_guard<std::mutex> lock(g_r3d_mutex);
                before = g_r3d_latest;
            }
#endif
            {
                std::lock_guard<std::mutex> making(make_mutex_);
                make_once();
            }
            std::unique_lock<std::mutex> lock(mutex_);
            if (ready_serial_ != serial) continue;
            // Nothing new: a look again in a millisecond, or sooner:
#ifdef NICO_VIDEO_BEFORE
            // as soon as the game closes a frame, for a heavy one needs the whole
            // of the time there is for it
            lock.unlock();
            model3::BoardShared& board = model3::board_shared();
            std::unique_lock<std::mutex> closed(board.r3d_mutex);
            board.r3d_cv.wait_for(closed, std::chrono::milliseconds(1), [&] { return board.r3d_latest != before; });
#else   // (a board that may not say it: at once when asked)
            wake_.wait_for(lock, std::chrono::milliseconds(1), [&] { return quit_ || again_ || !(made_ask_ == ask_); });
#endif
        }
    }

    void end_worker() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
            ahead_ = false;
            wake_.notify_all();
        }
        if (worker_.joinable()) worker_.join();
    }

    // The newest layers, or those of the vblank a 3D frame goes with where
    // that is the one before (it was made late, and the sky behind it would
    // not move with it). With g_video_mutex held: never compose while holding
    // the board lock.
    bool read_layers(uint64_t of = 0) {
        const std::vector<uint8_t>* vram = &g_video_vram;
        uint64_t frame = g_video_frame;
#ifdef NICO_VIDEO_BEFORE
        if (const model3::BoardShared& board = model3::board_shared(); of && of != frame && of == board.video_before_frame)
            vram = &board.video_before, frame = of;
#endif
        if (composed_ && frame == vblank_) return false;
        vblank_ = frame;
        vram_ = *vram;
        return true;
    }

    double compose_layers(bool changed, bool sharp, bool skies) {
        if ((!changed && sharp == sharp_ && skies == skies_) || vram_.size() < TILEGEN_SIZE) return 0;
        if (vblank_ != layers_vblank_) layers_before_ = layers_vblank_, layers_vblank_ = vblank_;
        composed_ = true;
        sharp_ = sharp;
        skies_ = skies;
        const uint64_t number = vblank_;
        const auto from = std::chrono::steady_clock::now();
        screen_.compose(vram_.data(), sharp, layers_, skies, number);
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    }

    // The frame of what the game has now, made as asked, in `out`, and the
    // pictures it needs that were not given yet; false: nothing new since
    // the last one made as this asks
    bool make(const Ask& ask, bool again, bool ordered, nico::Frame& out, std::vector<nico::Image>& images, double parts[6]) {
        const nico::PackUse use = ask.use;
        if (again) made_ok_ = false;
        // (where the time goes: times())
        auto last = std::chrono::steady_clock::now();
        auto mark = [&](int part) {
            const auto t = std::chrono::steady_clock::now();
            parts[part] += std::chrono::duration<double, std::milli>(t - last).count();
            last = t;
        };
        if (!started_ || !shown()) return false;
        std::shared_ptr<const R3DFrameState> state;
        {
            std::lock_guard<std::mutex> lock(g_r3d_mutex);
            state = g_r3d_latest;
        }
        // For a new ordered scene the following vblank often has the HUD
        // for it. Independent tile updates must still work without a flush.
        const bool next_layers = ordered && state && state != state_;
        bool new_layers = false;
        if (!next_layers) {
            std::lock_guard<std::mutex> lock(g_video_mutex);
            new_layers = read_layers();
        }
        // The texture memory, whole, whenever the game wrote to it
        int y0 = 0, y1 = 0;
        const bool new_texels = g_texture_ram.take_dirty(rows_, y0, y1) || !texels_;
        const bool blasts = blasts_wanted(scene_), water = water_wanted(scene_);   // (a player turns them on or off: the same scene, made again)
        if (!new_layers && !new_texels && made_ok_ && blasts == made_blasts_ && water == made_water_ && state == state_ && use == use_ && ask.wide == made_wide_ && ask.lit == made_lit_ &&
            ask.whole == made_whole_ && ask.discarded == made_discarded_)
            return false;
        // (drawn again when the pack goes on or off: its letters and pictures are in them)
        // (... and when a player has the game's skies drawn anew, or no longer)
        const bool sharp = use.screen && screen_.active(), skies = game::live_skies();
        mark(5);
        Model3LayerWindow window(g_video_mutex, next_layers ? video_ready : nullptr);
        if (next_layers || new_layers || sharp != sharp_ || skies != skies_) {
            window.composing = std::async(std::launch::async, [this, &window, sharp, skies, next_layers, new_layers,
                                                              after = state ? state->vblank : 0] {
                bool changed = new_layers;
                if (next_layers) {
                    auto lock = window.snapshot(g_video_frame, after);
                    changed = read_layers(after + 1);
                }
                return compose_layers(changed, sharp, skies);
            });
        }
        if (new_texels) {
            auto texels = std::make_shared<nico::Texels>();
            texels->w = texels->h = 2048;
            g_texture_ram.copy_all(texels->data);
            texels_ = std::move(texels);
        }
        mark(1);

        // real3d_to_frame resizes the array and writes every vertex. Keep
        // its storage as the frames cycle from the player back to the worker.
        std::vector<nico::Vertex> vertices;
        if (ordered && state) vertices.swap(out.vertices);
        out.clear();
        out.vertices.swap(vertices);
        out.screen_w = SCREEN_W, out.screen_h = SCREEN_H;
        // The 3D is built again only for a frame of it that is new, or what
        // it is built with changed. Not for new 2D layers or texture memory
        // alone (the game gives them apart from its 3D): the builder would
        // find each vertex where it was a build before, and the frame would
        // say nothing moved since the one before (Vertex::moved), which the
        // pictures between frames go by
        const bool rebuild = !made_ok_ || state != state_ || use != use_ || ask.wide != made_wide_ || ask.lit != made_lit_ ||
                             ask.whole != made_whole_ || ask.discarded != made_discarded_ || blasts != made_blasts_ || water != made_water_;
        if (state && rebuild) {
            TexturePack* pack = game::pack_for(pack_, use.textures, ask.lit.shadows);
            use_pack(builder_, pack, &g_texture_ram);
            game::set_wide(builder_, ask.wide);
            game::live_before_build(builder_, ask.wide, ask.lit);
            // (the whole course: every node of the memory told not to cull)
            built_ = ask.whole ? whole_world(state, ask.discarded) : state;
            builder_.build(*built_, scene_);
            game::live_after_build(scene_);
            mark(2);
            view_find_backs(*built_, g_vrom, pack, g_texture_ram, scene_, builder_.instances(), backs_);
            mark(3);
            // (the vblank it was finished in, and the one before it's: Frame::behind_moves)
            if (scene_.frame != built_number_) built_before_ = built_vblank_, built_vblank_ = state->vblank;
            // (the frame its vertices moved from: the one built before it)
            number_before_ = built_number_;
            built_number_ = scene_.frame;
        }
        window.finish();
        if (state && built_) {
            real3d_to_frame(scene_, backs_, builder_.instances(), out, ask.wide,
                            backs_.allow_direct && rebuild ? &changed_ : nullptr);
            frame_game_space(*built_, scene_, out);
            take_blasts(scene_, out, changed_);
            take_water(scene_, out, changed_);
#ifdef NICO_MODEL3_MESH_LINKS
            if (meshes_) meshes_->attach(builder_, scene_, out, rebuild, changed_);
            if (placements_) placements_->attach(builder_, scene_, out, rebuild);
#endif
            give_blasts(out);
            give_water(out, ask.wide, ask.whole);
        }
        out.number_before = number_before_;
        out.texels = texels_;
        mark(4);
        if (window.composing.valid()) parts[0] = window.composing.get();   // (its own time, beside the rest)
        mark(5);
        screen_to_frame(state ? &scene_ : nullptr, layers_, out);
        out.behind_moves = out.behind_scroll ? model3_back_motion(built_before_, built_vblank_, layers_before_, layers_vblank_, ordered) : 0;
        out.behind_turn = game::BEHIND_TURN;
        mark(4);
        for (RgbaImage& src : pack_.take_new_images()) {
            nico::Image& image = images.emplace_back();
            image.slot = src.slot;
            image.w = src.w, image.h = src.h;
            image.rgba = std::move(src.rgba);
        }
        for (nico::Image& image : screen_.take_images()) images.push_back(std::move(image));
        made_wide_ = ask.wide;
        made_lit_ = ask.lit;
        made_whole_ = ask.whole, made_discarded_ = ask.discarded;
        made_blasts_ = blasts, made_water_ = water;
        state_ = std::move(state);
        use_ = use;
        made_ok_ = true;
        return true;
    }

    std::atomic<bool> started_ = false, stopped_ = false;

    // Between the viewer and the thread that makes the frames ahead
    mutable std::mutex mutex_;
    std::condition_variable wake_, made_;   // (the thread: something to do; frame(): one made)
    Ask ask_, made_ask_;                     // what is asked, and what the last frame was made as
    bool again_ = false;                     // made again, though nothing changed (a game's setting)
    bool ahead_ = false, quit_ = false;
    Model3FrameDelivery delivery_;
    uint64_t ready_serial_ = 0;   // the worker checks whether it published a frame
    std::vector<nico::Image> images_;        // the pictures those need, not given yet
    double times_[6] = {};                   // ms of the parts of making one, eased (times())
    std::thread worker_;
    // (held while one is made: by the thread, or by frame() while held, or
    // by whoever changes what it is made from)
    mutable std::mutex make_mutex_;

    // What making them goes by (make_mutex_ held)
    nico::Frame spare_;   // (one to make into: the viewer's last, given back)
    bool made_ok_ = false;
    nico::PackUse use_;
    nico::Lighting made_lit_;
    float made_wide_ = 1;
    bool made_whole_ = false, made_discarded_ = false;
    bool made_blasts_ = false, made_water_ = false;   // its explosions and smoke, and its sea, drawn anew (blasts_wanted, water_wanted)
    uint64_t built_number_ = 0, number_before_ = 0;   // the number of the 3D built last, and of the one before it
    uint64_t built_vblank_ = 0, built_before_ = 0;    // ... the vblanks they were finished in
    uint64_t layers_vblank_ = 0, layers_before_ = 0;  // the vblanks of the 2D layers composed last, and of the ones before
    TexturePack pack_;
#ifdef NICO_MODEL3_MESH_LINKS
    std::unique_ptr<model3_mesh::MeshStream> meshes_;
    std::unique_ptr<model3_world::InstanceStream> placements_;
#endif
    R3DSceneBuilder builder_;   // (one for the whole run: it knows the frame before)
    R3DScene scene_;
    std::shared_ptr<const R3DFrameState> built_;   // what scene_ was built from (the whole course's, with it)
    ViewBacks backs_;
    std::vector<uint8_t> changed_;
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

const NicoLiveFrames* model3_new_live_frames() { return nico::live_frames_table(std::make_unique<Model3LiveFrames>()); }
