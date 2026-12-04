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
// a second); the viewer draws the pictures between them (Motion Smooth).
// While the game plays they are made ahead on a thread of this source's own
// (ahead()), as the game's own program makes them on its preparation thread:
// making one (its 2D layers, beside its 3D; the culled faces' second build)
// takes longer than the viewer may spend on a picture. Held, each is made
// when asked for, before frame() answers.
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
    ~LiveSource() override { end_worker(); }

    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        std::lock_guard<std::mutex> making(make_mutex_);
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
#ifdef NICO_GAME_TABLE
    void mice(const std::vector<nico::Mouse>& all) override {
        if (!stopped_) table_.mice(all);
    }
    bool confine_pointer() const override { return started_ && !stopped_ && table_.confine_pointer(); }
#endif

    void controls(const std::function<bool(int)>* held) override {
#ifdef NICO_GAME_TABLE
        if (started_) table_.controls(held, pointed_ ? pointer_ : nullptr, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
#else
        if (started_) game::live_controls(held, pointed_ ? pointer_ : nullptr);
#endif
        pointed_ = false;   // (said anew each time, or the mouse is nowhere)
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
    void ahead(bool on) override {
        if (on && !worker_.joinable() && started_ && !stopped_) worker_ = std::thread([this] { work(); });
        std::lock_guard<std::mutex> lock(mutex_);
        ahead_ = on;
        wake_.notify_all();
    }
    bool skies() const override { return game::live_skies(); }
    std::vector<nico::WorldObject> objects() const override { return started_ && !stopped_ ? game::live_objects() : std::vector<nico::WorldObject>{}; }
#ifdef NICO_GAME_TABLE
    std::vector<nico::Sight> sights() const override { return started_ && !stopped_ ? table_.sights() : std::vector<nico::Sight>{}; }
    float gun_border() const override { return started_ && !stopped_ ? table_.gun_border() : 0.0f; }
    int weather() const override { return started_ && !stopped_ ? table_.weather() : -1; }
    void weather_heard(float rain, int strikes, int last_strike) override {
        if (started_ && !stopped_) table_.weather_heard(rain, strikes, last_strike);
    }
#else
    std::vector<nico::Sight> sights() const override { return started_ && !stopped_ ? game::live_sights() : std::vector<nico::Sight>{}; }
#endif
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

#ifdef NICO_GAME_TABLE
    std::vector<std::string> keys() const override { return table_.keys(); }
    std::vector<nico::Setting> settings() const override { return table_.settings(); }
    bool set(const std::string& id, int value) override {
        std::lock_guard<std::mutex> making(make_mutex_);   // (never while a frame is made)
        if (!table_.set(id, value)) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        again_ = true;
        return true;
    }
    // (a menu's pages kept by itself: the host's, for the modules the game is played with)
    std::vector<std::string> pages() const override { return table_.pages(); }
    std::vector<nico::Row> rows(int page) const override { return table_.rows(page); }
    nico::Prompt prompt() const override { return table_.prompt(); }
    void ask(const nico::Ask& what) override { table_.ask(what); }
#else
    std::vector<std::string> keys() const override { return game::live_keys(); }
    std::vector<nico::Setting> settings() const override { return game::live_settings(); }
    // (what is set may be of the picture, as the dust a game's builder
    // remakes: the frame in hand is made again, for whoever looks at it with
    // the game held)
    bool set(const std::string& id, int value) override {
        std::lock_guard<std::mutex> making(make_mutex_);   // (never while a frame is made)
        if (!game::live_set(id, value)) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        again_ = true;
        return true;
    }
    std::vector<std::string> pages() const override { return game::live_pages(); }
    std::vector<nico::Row> rows(int page) const override { return game::live_rows(page); }
    nico::Prompt prompt() const override { return game::live_prompt(); }
    void ask(const nico::Ask& what) override { game::live_ask(what); }
    std::vector<nico::Menu::Key> in_menu(bool in_front) override { return stopped_ ? std::vector<nico::Menu::Key>{} : game::live_in_menu(in_front); }
#endif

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

    // The newest frame made, if the viewer has not had it. Held, it is made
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
        if (ready_serial_ == given_serial_) return false;
        std::swap(out, ready_);
        given_serial_ = ready_serial_;
        return true;
    }

    std::vector<nico::Image> take_images() override {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<nico::Image> out = std::move(images_);
        images_.clear();
        return out;
    }

    void stop() override {
        if (!started_ || stopped_) return;
        end_worker();
        stopped_ = true;
#ifdef NICO_GAME_TABLE
        table_.stop();
#else
        game::live_stop();
#endif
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

    // One frame made, as asked now, if anything is new (make_mutex_ held):
    // in the place of the one ready, which the viewer had or never will
    void make_once() {
        Ask ask;
        bool again;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ask = ask_;
            again = again_;
            again_ = false;
        }
        std::vector<nico::Image> images;
        double parts[6] = {};
        if (!make(ask, again, spare_, images, parts)) {
            // (made as asked already: frame() waits for nothing)
            std::lock_guard<std::mutex> lock(mutex_);
            made_ask_ = ask;
            made_.notify_all();
            return;
        }
        // (when: how long it waits for the viewer keeps Motion Smooth's clock in step)
        spare_.ready = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        std::lock_guard<std::mutex> lock(mutex_);
        std::swap(ready_, spare_);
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
            {
                std::lock_guard<std::mutex> making(make_mutex_);
                make_once();
            }
            std::unique_lock<std::mutex> lock(mutex_);
            // (nothing new: a look again in a millisecond, or at once when asked)
            if (ready_serial_ == serial) wake_.wait_for(lock, std::chrono::milliseconds(1), [&] { return quit_ || again_ || !(made_ask_ == ask_); });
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

    // The frame of what the game has now, made as asked, in `out`, and the
    // pictures it needs that were not given yet; false: nothing new since
    // the last one made as this asks
    bool make(const Ask& ask, bool again, nico::Frame& out, std::vector<nico::Image>& images, double parts[6]) {
        const nico::PackUse use = ask.use;
        if (again) made_ok_ = false;
        // (where the time goes: times())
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
        if (!new_layers && !new_texels && made_ok_ && state == state_ && use == use_ && ask.wide == made_wide_ && ask.lit == made_lit_ &&
            ask.whole == made_whole_ && ask.discarded == made_discarded_)
            return false;
        // (drawn again when the pack goes on or off: its letters and pictures are in them)
        // (... and when a player has the game's skies drawn anew, or no longer)
        const bool sharp = use.screen && screen_.active(), skies = game::live_skies();
        mark(5);
        // (the 2D layers composed beside the rest: the game's tile generator
        // touches nothing of the 3D's)
        std::future<double> composing;
        if ((new_layers || sharp != sharp_ || skies != skies_) && vram_.size() >= TILEGEN_SIZE) {
            if (vblank_ != layers_vblank_) layers_before_ = layers_vblank_, layers_vblank_ = vblank_;
            composing = std::async(std::launch::async, [this, sharp, skies, number = vblank_] {
                const auto from = std::chrono::steady_clock::now();
                screen_.compose(vram_.data(), sharp, layers_, skies, number);
                return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
            });
            composed_ = true;
            sharp_ = sharp;
            skies_ = skies;
        }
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
        const bool rebuild = !made_ok_ || state != state_ || use != use_ || ask.wide != made_wide_ || ask.lit != made_lit_ ||
                             ask.whole != made_whole_ || ask.discarded != made_discarded_;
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
        if (state && built_) {
            real3d_to_frame(scene_, backs_, builder_.instances(), out, ask.wide);
            frame_game_space(*built_, scene_, out);
        }
        out.number_before = number_before_;
        out.texels = texels_;
        mark(4);
        if (composing.valid()) parts[0] = composing.get();   // (its own time, beside the rest)
        mark(5);
        screen_to_frame(state ? &scene_ : nullptr, layers_, out);
        // The picture behind goes on between frames with the 3D where its
        // frames are those of the two 3D frames the pictures go between: the
        // 2D of a vblank is what the game wrote in the frame before it, its
        // sky scrolled as the camera of the 3D frame before (the game's own
        // program's app.cpp, set_back_shift)
        const bool paired = out.behind_scroll && built_before_ && layers_vblank_ == built_vblank_ && layers_before_ == built_before_;
        out.behind_moves = paired ? float(built_vblank_ - built_before_) : 0.0f;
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
        state_ = std::move(state);
        use_ = use;
        made_ok_ = true;
        return true;
    }

#ifdef NICO_GAME_TABLE
    nico::GameTable table_{nico_game_entry()};
#endif
    std::string pack_dir_;   // the art packs' folder, as the viewer gave it
    std::atomic<bool> started_ = false, stopped_ = false;
    float pointer_[2] = {0, 0};   // where the mouse points, said since the controls were last given
    bool pointed_ = false;

    // Between the viewer and the thread that makes the frames ahead
    mutable std::mutex mutex_;
    std::condition_variable wake_, made_;   // (the thread: something to do; frame(): one made)
    Ask ask_, made_ask_;                     // what is asked, and what the last frame was made as
    bool again_ = false;                     // made again, though nothing changed (a game's setting)
    bool ahead_ = false, quit_ = false;
    nico::Frame ready_;                      // the last one made...
    uint64_t ready_serial_ = 0, given_serial_ = 0;   // ... its count, and that of the last the viewer had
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
    uint64_t built_number_ = 0, number_before_ = 0;   // the number of the 3D built last, and of the one before it
    uint64_t built_vblank_ = 0, built_before_ = 0;    // ... the vblanks they were finished in
    uint64_t layers_vblank_ = 0, layers_before_ = 0;  // the vblanks of the 2D layers composed last, and of the ones before
    TexturePack pack_;
    R3DSceneBuilder builder_;   // (one for the whole run: it knows the frame before)
    R3DScene scene_;
    std::shared_ptr<const R3DFrameState> built_;   // what scene_ was built from (the whole course's, with it)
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
