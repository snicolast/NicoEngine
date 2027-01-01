// NicoEngine.exe's own parts, shared by its files: the program's settings, its
// arguments, the helpers, and the Viewer itself. viewer_main.cpp has its
// core (the window, the game in hand, the keys, the frame) and main(); each
// panel of the editor is a file of its own (editor_window.cpp,
// panel_scene.cpp, panel_inspector.cpp, picture_overlays.cpp,
// options_window.cpp).
#pragma once
#include <array>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <commdlg.h>
#include <objbase.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "camera_control.h"
#include "commands.h"
#include "editor.h"
#include "entities.h"
#include "experience.h"
#include "free_view.h"
#include "instance_inspector.h"
#include "scenery.h"
#include "frontend.h"
#include "pointer.h"
#include "gizmo.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "frame_renderer.h"
#include "game_module.h"
#include "game_session.h"
#include "image_io.h"
#include "living_picture.h"
#include "look_back.h"
#include "media_player.h"
#include "mod.h"
#include "mod_editing.h"
#include "monitor_sync.h"
#include "model_log.h"
#include "nico_frame.h"
#include "nico_games.h"
#include "idle.h"
#include "player_pages.h"
#include "program.h"
#include "projects.h"
#include "real3d_textures.h"
#include "raw_mice.h"
#include "sdl_devices.h"
#include "settings.h"
#include "smooth_pace.h"
#include "source.h"
#include "vk_presenter.h"
#include "widgets.h"


inline constexpr const char* EXPORT_DIR = "out/viewer_textures";
// What the menu's settings are kept in, in the game's folder: beside what the
// game run by this program keeps (program.h: the engine's apart from the game's own)
inline const std::string SETTINGS_FILE = std::string(viewer::PROGRAM.save) + "/settings.ini";
// ... and the inputs of the controls that are keys, by name, as Virtua Cop
// 2's controls.ini (settings.h: read_controls)
inline const std::string CONTROLS_FILE = std::string(viewer::PROGRAM.save) + "/controls.ini";
// How wide the picture may get in a wide window: F7 goes round them (--aspect: any)
struct Width {
    float aspect;
    const char* name;
};
inline constexpr Width WIDTHS[] = {{4.0f / 3.0f, "4:3"}, {16.0f / 9.0f, "16:9"}, {21.0f / 9.0f, "21:9"}, {32.0f / 9.0f, "32:9"}};
// The picture's quality on the Picture page, changed while it is drawn:
// MSAA's samples per pixel, the texture filtering's anisotropic taps (0: no
// mipmaps, the board's own sharp look) and the 3D's size against the window's
struct Step {
    int value;
    const char* name;
};
inline constexpr Step MSAA_STEPS[] = {{1, "Off"}, {2, "2x"}, {4, "4x"}, {8, "8x"}};
inline constexpr Step FILTER_STEPS[] = {{0, "Off"}, {2, "2x"}, {4, "4x"}, {8, "8x"}, {16, "16x"}};
inline constexpr int MSAA_FIRST = 2, FILTER_FIRST = 3;   // 4x, 8x where nothing was ever set
// Antialiasing's choices after MSAA's: NVIDIA's DLAA, and DLSS, which draws the
// 3D smaller and upscales it (R3DRenderer::set_antialiasing's dlss 0 to 4)
inline constexpr const char* DLSS_STEPS[] = {"DLAA", "DLSS Quality", "DLSS Balanced", "DLSS Performance", "DLSS Ultra Performance"};
inline constexpr int AA_DLSS_FIRST = int(std::size(MSAA_STEPS)), AA_COUNT = AA_DLSS_FIRST + int(std::size(DLSS_STEPS));
// ...and in a game's own program FXAA too, one of them there as in The Lost World (Extras::fxaa, without MSAA)
inline constexpr int AA_FXAA = AA_COUNT;
// What it is where nothing was ever set. A game's own program: FXAA, which every graphics card can afford
inline int first_antialiasing() { return viewer::PROGRAM.player ? AA_FXAA : MSAA_FIRST; }
// DLSS's model (dlss::preset_for): Auto picks it by the mode and the card
inline constexpr const char* DLSS_MODELS[] = {"Auto", "K", "M", "L"};
inline constexpr int SCALE_LEAST = 50, SCALE_MOST = 200, SCALE_STEP = 25;   // RENDER_SCALE, in %
// How long a game's frame takes: the Model 3's, 57.524 a second (every game
// the engine runs so far; its program keeps to it by the clock)
inline constexpr double GAME_FRAME_SECONDS = 1.0 / 57.524;

struct Args {
    std::string capture;
    std::string project;                  // a game's folder: its project opened (its newest snapshot, or none)
    std::string game_dir;                 // empty: the one the snapshot is in, or found (known_folders)
    std::string data_dir, textures_dir;   // empty: data/ and textures/ of the game
    std::string mod;                      // empty: mods/<game>.txt beside the program
    std::string log_models;               // a file the running game's models are written to, frame by frame (empty: none)
    std::vector<uint32_t> log_ids;        // only these models (none: all)
    int msaa = 4;
    bool msaa_given = false;              // --msaa said so: what the menu last set does not win
    float aspect = 16.0f / 9.0f;          // how wide the picture may get in a wide window
    bool aspect_given = false;            // --aspect said so: what the menu last set does not win
    bool play = false;                    // run the game at once
    // --shot: the snapshot's picture alone (no editor) saved to this file
    // after `frames` pictures, and the program ends; nothing asks, nothing
    // is kept (a test's way in: a script compares the file with another)
    std::string shot;
    int frames = 60;
    int width = 0, height = 0;            // --size: the window's inside, in pixels (0: as it comes)
    // --set id=value: settings for this run only, over the kept ones (a
    // setting's id and value as the settings' file has them)
    std::vector<std::pair<std::string, int>> set;
    bool help = false;
    // A game's own program: at the main menu at once, without the splash (it
    // starts itself again so: Viewer::start_again), and what it was given, to
    // give it again
    bool menu = false;
    std::vector<std::string> again;
};

// Files and folders
bool file_exists(const std::string& path);
float screen_scale(HWND hwnd);
bool dir_exists(const std::string& path);
std::string exe_folder();
std::string base_name(const std::string& path);
bool file_has(const std::string& path, const std::string& text);
std::string full_path(const std::string& path);
const nico::Game* game_in(const std::string& dir);
// The module a game's folder names in its nicoengine.toml, as a full path:
// "" when it names none (viewer/projects.h)
std::string module_of(const std::string& dir);
// A folder is a project: a game's module is named in it, or a game this
// build has compiled in is there (nothing is loaded to tell)
bool is_project(const std::string& dir);
// The projects opened last, newest first (NicoEngine-projects.txt beside the program)
std::vector<viewer::Recent> recent_projects();
// Windows' own dialog for a folder (on the thread that asks: a
// single-threaded COM apartment), "" when none was chosen
std::string pick_folder(HWND owner, const std::string& start, const char* title);
std::string parent_of(const std::string& path);
std::string game_folder_of(const std::string& file);
std::vector<std::string> known_folders();
std::string newest_snapshot(const std::vector<std::string>& dirs);
std::string usage();
// A line on the console, and a box on the screen as well when it is an error
void report(const std::string& message, bool error);
// A picture (0xAARRGGBB) made `wide` x `tall`, no larger than it is: red, green, blue and alpha
std::vector<uint8_t> averaged(const std::vector<uint32_t>& px, int w, int h, int wide, int tall);
std::string strf(const char* fmt, ...);
// What a view is to a camera that moves, as the console and the editor tell it
const char* role_name(nico::View::Role role);

// The Windows file dialog, on a thread of its own: it wants a single-threaded
// COM apartment, and this program's is multi-threaded (image_io.cpp).
// The thread that asked goes on meanwhile and looks in with done(). It must
// not wait for the dialog when the dialog has its window for an owner:
// Windows disables the owner and tells it so, and a thread that only waited
// would never take that message (each would wait for the other for ever)
class CaptureDialog {
public:
    ~CaptureDialog() {
        if (thread_.joinable()) thread_.join();
    }
    bool open() const { return thread_.joinable(); }
    // `start`: the folder it opens in ("": wherever Windows last was).
    // `folder`: a folder is chosen, a project (a game's folder), not a snapshot.
    // `picture`: a PNG picture is, for what it says ("Player 1 crosshair")
    void ask(HWND owner, const std::string& start, bool folder = false, const std::string& picture = {}) {
        if (open()) return;
        finished_ = false;
        picked_.clear();
        thread_ = std::thread([this, owner, start, folder, picture] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (folder) {
                picked_ = pick_folder(owner, start, "Open a project: a game's folder");
                CoUninitialize();
                finished_ = true;
                return;
            }
            char file[MAX_PATH] = "";
            OPENFILENAMEA ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = owner;
            ofn.lpstrFilter = "Snapshots (*.bin)\0*.bin\0All files\0*.*\0";
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrTitle = "Open a snapshot (a game saves them with F9 in its out\\snap)";
            if (!picture.empty()) ofn.lpstrFilter = "PNG pictures (*.png)\0*.png\0", ofn.lpstrTitle = picture.c_str();
            if (!start.empty()) ofn.lpstrInitialDir = start.c_str();
            // (the current folder stays: the game's, where its files are looked for)
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
            if (GetOpenFileNameA(&ofn)) picked_ = file;
            CoUninitialize();
            finished_ = true;
        });
    }
    // true once, when the dialog has been closed: `picked` is the file, "" if none was chosen
    bool done(std::string& picked) {
        if (!open() || !finished_) return false;
        thread_.join();
        picked = picked_;
        return true;
    }

private:
    std::thread thread_;
    std::atomic<bool> finished_{false};
    std::string picked_;   // (the dialog's thread writes it before finished_, this one reads it after)
};

// The editor's letters: as tall as a desktop program's, and how much smaller or bigger they may be set
constexpr int TEXT_SIZE = 16, TEXT_SIZE_LEAST = 12, TEXT_SIZE_MOST = 20;

class Viewer {
public:
    int run(const Args& args);

private:
    bool open(const std::string& path);
    bool use_game(const std::string& folder);
    // A game's folder made the project in hand: its newest snapshot opened,
    // or none. false: it is no game's, or its game cannot be loaded (said)
    bool open_project(const std::string& folder);
    // No project in hand: the start screen (a game that runs is ended first, asked)
    void close_project();
    void remember_project();
    // What waits on the game that runs ending, which is asked first: its
    // project closed, another one opened, another game's snapshot opened
    enum class AfterEnd { None, Close, Project, Snapshot };
    // Asks (the game held first), and does `then` once the player is sure
    void ask_end(AfterEnd then, const std::string& path = {});
    void draw_end_ask();   // the question, while it is asked
    // The game that runs ends: what it keeps is written, and it cannot run
    // again until the engine is started again (viewer::GameSession::end)
    void end_game();
    void hold_game();   // a game going is held (F5), one held stays so
    void draw_start();   // what the editor shows with no project: the recent ones, and ways to open one
    void build_scene();
    void play();
    bool take_live_frame();   // false: the game had none new
    void set_title();
    void refresh();
    viewer::InstanceInspector inspect_;
    nico::Scenery scenery_;
    void toggle_inspection();
    void follow_inspection();
    void draw_instances();
    nico::Layout layout() const;
    void select(const nico::Pick& pick);
    const nico::Model* selected() const;
    nico::Lighting lighting() const { return {extras_.sun > 0, extras_.shadows}; }   // what the frames are made for
    void focus();
    bool inspected_at(nico::Bounds& at, bool* last = nullptr) const;
    void next_viewport();
    void export_textures();
    void load_mod();
    void log_models();
    void measure();
    void move_selected(float dt, float right, float rise, float ahead, float pace);
    bool key(WPARAM vk, bool repeat);
    bool run(viewer::Cmd cmd);
    void shot();
    bool play_place();
    void click(int x, int y, bool let_go);
    // A model the camera can go to: in the world's space, not far away or over the picture
    bool in_world(const nico::Model& m) const {
        nico::View::Role role = base_.views[m.view].role;
        return role == nico::View::Role::World || role == nico::View::Role::WithWorld;
    }
    const nico::View* main_view() const;
    void next_width();
    void toggle_pack();
    void set_width(float aspect, bool rebuild = true);
    // The menu (F1): what the program lets a player set and what the game does
    std::vector<nico::Setting> own_settings() const;
    nico::Extras first_extras() const;
    std::vector<nico::Setting> all_settings();
    bool set_own(const std::string& id, int value);
    void set_experience(viewer::Experience e);
    void load_settings();
    void keep(const std::string& id, int value);
    void next_shading();
    void set_kept(const nico::Setting& s, int value);   // a setting as it was kept, or as --set gives it
    bool set_given();                                    // --set's settings (false: one of them is not one)
    bool set_failed_ = false;                            // ...and one of them was not
    void toggle_menu(bool by_pad = false);   // (by_pad: opened by a pad's sticks)
    bool menu_key(WPARAM vk, bool repeat);
    void fill_menu();
    void menu_done();
    void menu_game();
    void drop_spare();
    std::string width_line() const;
    void tell_wide(bool rebuild = true);
    void poll(float dt);
    // The editor (F2): menus, panels docked around the picture, a status line
    void draw_card();
    // A game's own program (program.h): its frontend (frontend.h), the game
    // standing still under it, and how it is drawn (frontend_draw.cpp)
    void open_front(viewer::Frontend::Screen screen);
    void toggle_pause();
    void front_does(viewer::Frontend::Does does);
    bool front_key(WPARAM vk, bool repeat);
    void main_menu();     // from a game half way
    void start_again();   // the program anew, at its main menu, once this run ended
    struct Pen;
    // What the frontend draws with, and where its motion is
    struct FrontArt {
        // A typeface: its size as Dear ImGui counts it, how far its letters
        // stand from its top and its capitals' height, in the letters' own size
        struct Face {
            ImFont* font = nullptr;
            float box = 1, ascent = 1, cap = 0.7f;
            bool leans = false;   // (as the game's theme has its titles)
        };
        Face title, row, medium, prose, mono;
        // A picture of the game's, and as last made for its width on the screen
        struct Source {
            std::vector<uint32_t> px;
            int w = 0, h = 0, made_w = 0;
            ImTextureRef made;
        };
        Source logo, small_logo, maker;
        ImTextureRef backdrop, blurred, front;   // (front: what of it is in front, for its motion)
        float back_w = 1, back_h = 1;
        viewer::LivingPicture living;
        ImVec2 look{0, 0};   // the pointer, slowly followed (-1 to 1 from the middle)
        viewer::MediaPlayer splash, music;
        std::vector<uint8_t> splash_px;
        ImTextureRef splash_picture;
        int splash_w = 0, splash_h = 0;
        float splash_t = 0, splash_end = -1, splash_hurry = -1;   // seconds into it, its end and a key's hurry (-1: not yet)
        bool splash_plays = false;             // its video goes: not before the window shows the splash's own black (draw_splash)
        int splash_drawn = 0, splash_even = 0;   // pictures of that black so far, and the last of them that came at an even pace
        float music_level = 0;
        bool music_on = false;
        viewer::Frontend::Screen menu_of = viewer::Frontend::Screen::None;   // the menu drawn last
        float about_open[8] = {}, band_y = 0, band_h = 0, loading_t = 0;
        // Its entries: seconds into their way in from the right (when each
        // begins, how long each takes), or out to it before the options open
        float menu_t = 0, menu_waits = 0, menu_each = 0, menu_lasts = 1;
        bool menu_leaves = false, menu_back = false;   // (back: from the options)
        float dark_t = -1;                             // seconds into the main menu's coming from black (-1: it is not)
        // The options: the page drawn last, its first row in sight, the chosen one, and a level being dragged
        int page_of = -1, scroll = 0, seen = -1, dragged = -1;
        int list_top = 0;   // the first value in sight of the open list
        float list_t = 0;   // how far it is unfolded (1: whole)
        bool opened = true;
        float page_y = 0, row_y = -1;
    };
    void load_front();
    bool begin_splash();
    bool splash_still();
    void end_splash();
    float menu_volume();
    void step_menu_music(float dt);
    void draw_front(float dt);
    void draw_arcade_start(const Pen& p, float dt);
    void draw_splash(const Pen& p, float dt);
    void draw_backdrop(const Pen& p, bool behind_page);
    void shade_menu(const Pen& p);
    ImTextureRef front_picture(FrontArt::Source& s, float w, float& h);
    float front_prompt(const Pen& p, float x, float mid, std::initializer_list<int> pad, const char* key, const char* what, bool by_pad);
    void draw_front_menu(const Pen& p, float dt);
    void draw_front_options(const Pen& p, float dt);
    bool draw_front_prompt(const Pen& p);
    bool draw_front_list(const Pen& p, float dt);
    // The options or the frontend are up: the game has no controls and stands still
    bool in_menus() const { return menu_.is_open() || front_.is_open(); }
    // The editor is drawn: over a frame that is held or a snapshot's, and
    // around a game that plays where the player chose that (Play in the
    // editor); else a game that plays has the whole window
    bool editor_on() const { return !inspect_.active && show_editor_ && editor_.ok() && (!session_.playing() || play_in_editor_); }
    // The game plays in the editor's picture: the panels around it answer nothing
    bool playing_in_editor() const { return session_.playing() && editor_on(); }
    // The mouse is on the picture (not on a panel or a window of the editor's):
    // only there are its buttons the game's
    bool mouse_on_picture() const;
    // A panel of a frame's, while the game plays: a line in its place. true: nothing else goes in it
    bool panel_waits() const;
    void draw_editor();
    void draw_top_bar();
    void draw_status_bar();
    void draw_scene_tools();
    void draw_scene();
    void draw_frame_models();
    void draw_objects();
    void write_report();
    void draw_inspector();
    void draw_transform(const nico::Edit* e);
    void draw_gizmo();
    void draw_object_marks();
    bool draw_sights();
    void load_sight_pictures();
    void draw_console();
    void draw_help();
    void draw_look();   // Game > Calibrate the effects
    void place_picture();
    // The options (F1) as the editor's window: true when a click did something
    void draw_options();
    bool draw_setting_rows();
    bool draw_own_rows();
    // A pad's button as the options' help draws it while a pad drives them:
    // its picture, `h` pixels tall, in the style the pads are named in (none:
    // its name in a keycap). Each picture is made once for each size
    void pad_button(int input, float h);
    struct PadPicture {
        int input = -1, style = 0, h = 0, w = 0;
        ImTextureRef picture;
    };
    std::vector<PadPicture> pad_pictures_;
    const PadPicture& pad_picture(int input, float h);
    void draw_mark(const nico::Row& r, int number);
    bool draw_game_window(ImVec2 over_min, ImVec2 over_max);
    void say(const std::string& message, bool warning = false) {
        status_ = message;
        status_warning_ = warning;
        console_.emplace_back(message, warning);
        if (console_.size() > 400) console_.erase(console_.begin(), console_.begin() + 100);
        console_scroll_ = true;
        printf("%s\n", message.c_str());
        fflush(stdout);
    }

    VkPresenter presenter_;
    nico::Renderer renderer_;
    Editor editor_;
    bool show_editor_ = !viewer::PROGRAM.player;
    bool show_scene_ = true, show_frame_ = true, show_objects_ = true, show_inspector_ = true, show_console_ = true, show_help_ = false, show_look_ = false;
    // What the running game has placed in its world by itself (nico::Live::objects), read when a frame of it held comes
    std::vector<nico::WorldObject> objects_;
    char objects_filter_[64] = {};
    bool object_marks_ = true;   // J: where they are, over the picture
    int object_picked_ = -1;     // the one picked in the Objects panel (-1: none)
    bool reset_layout_ = false;
    float scene_[4] = {0, 0, 0, 0};   // the hole the editor's panels leave, in ImGui's coordinates (the desktop's with panels out of the window)
    float area_[4] = {0, 0, 0, 0};    // where the picture is drawn (0 wide: the whole window)
    std::vector<std::pair<std::string, bool>> console_;   // what was said, and whether as a warning
    bool console_scroll_ = false;
    std::vector<ImTextureRef> thumbs_;   // the selected model's textures as the Inspector shows them...
    std::vector<uint64_t> thumbs_of_;    // ...and which those are
    float fps_ = 0;
    int options_seen_ = -2, options_row_seen_ = -2;   // the options' chosen setting and row the last time they were drawn
    int options_about_ = -1;   // the setting the pointer is on (-1: none), which the strip under the rows is about
    // The list of a setting's choices, under its row: up, and asked to go (any key does: the keys are the menu's)
    bool options_list_open_ = false, options_list_close_ = false;
    char entity_filter_[32] = {};
    int listed_ = -1;            // the selected model the Entities list last went to
    bool field_moving_ = false;  // one of the Inspector's Transform fields is being dragged or typed in
    nico::Which field_which_;    // ...and what that edit is to
    char name_[64] = {};         // the Inspector's name field...
    bool naming_ = false;        // ...while it is typed in
    bool name_focus_ = false;    // (Scene > Rename: the field takes the keys)
    char scene_filter_[32] = {};
    // The gizmo over the selected model (W E R, Q none): as it was last drawn,
    // the handle under the pointer, and the one dragged with what it began from
    nico::Tool tool_ = nico::Tool::Move;
    nico::Pivot pivot_ = nico::Pivot::Centre;   // Z: the gizmo in the middle of the model (Center), or on its origin (Pivot)
    nico::Gizmo gizmo_;
    int gizmo_hover_ = -1, gizmo_held_ = -1;
    nico::Gizmo gizmo_start_;
    nico::Edit gizmo_from_;
    nico::Which gizmo_which_;
    float gizmo_at_[2] = {0, 0};

    Args args_;
    // The game the snapshot in hand is from: its module (nullptr: compiled
    // in; before what is made of it, which goes first), its adapter, and its
    // folder (the current one). No game: no project is open
    std::unique_ptr<nico::GameModule> module_;
    const nico::Game* game_ = nullptr;
    std::unique_ptr<nico::Source> source_;
    std::string game_dir_;
    bool data_ok_ = true;
    std::string textures_dir_;
    // The game's pack: whether there is one, and what of it is in use (the
    // menu's two switches; T is both at once)
    bool has_pack_ = false;
    nico::PackUse pack_ = nico::PackUse::all();
    // What the renderer adds to the frames (render/extras.h), as the menu has it
    nico::Extras extras_;
    nico::Look look_, look_saved_;   // the game's calibration of the extras: as tried, and as its folder has it
    // L: every model the frame's memory holds, near or far (a whole course),
    // then what the game turned off too, then as the game draws it (Source::whole)
    int whole_ = 0;
    std::string capture_path_;

    // The snapshot's frame: as the game's camera saw it, as the free camera
    // sees it, and what is drawn of that (the view mode, the selection)
    nico::Frame base_, seen_, shown_;
    float up_[3] = {0, 1, 0};

    nico::Options opt_;
    // The free camera (viewer/camera_control.h). What it asks of the viewer:
    struct CameraHost : viewer::CameraControl::Host {
        Viewer& v;
        explicit CameraHost(Viewer& viewer) : v(viewer) {}
        const nico::Frame& seen() const override { return v.camera_frame(); }
        nico::Layout layout() const override { return v.layout(); }
        const float* up() const override { return v.up_; }
        nico::Options options() const override { return v.opt_; }
        const nico::Bounds* target() const override {
            if (v.inspect_.active) return v.inspected_at(inspected) ? &inspected : nullptr;
            const nico::Model* m = v.selected();
            return m && v.in_world(*m) ? &v.bounds_ : nullptr;
        }
        mutable nico::Bounds inspected;
        void say(const std::string& what) override { v.say(what); }
    };
    CameraHost camera_host_{*this};
    viewer::CameraControl camera_{camera_host_};
    using Drag = viewer::CameraControl::Drag;
    // The camera can take over before refresh() has made a working copy.
    const nico::Frame& camera_frame() const { return direct_view_ ? base_ : seen_; }
    bool scene_dirty_ = true, show_card_ = true, direct_view_ = false;
    int client_w_ = 0, client_h_ = 0;
    float aspect_ = 16.0f / 9.0f;   // how wide the picture may get (F7, --aspect)
    int msaa_ = MSAA_FIRST, filtering_ = FILTER_FIRST, render_scale_ = 100;   // the picture's quality (MSAA_STEPS, FILTER_STEPS, %)
    // Max FPS (viewer::MAX_FPS): the pictures drawn a second at most while
    // Motion Smooth runs. With Vsync the refreshes in between show the
    // picture before again (Renderer::record_repeat), less work for the card
    int max_fps_ = 0;
    std::string max_fps_name(int fps) const;
    // The screen of a game's own program (the Display page: screen_options.h).
    // The window is as the settings' file has it from the start, before the
    // game is there (load_screen), unless the command line says its size;
    // F11 is one more way of changing the mode, and is kept (note_screen)
    int display_mode_ = 1;   // VkPresenter::set_mode: 0 a window, 1 borderless, 2 the monitor in the mode of `size_`
    int size_ = 0;           // Resolution, as viewer::size_number (0: never said)
    int sized_ = 0;          // ...and the one the window was last given
    int vsync_ = 1;          // VkPresenter::set_vsync: 0 off, 1 on, 2 adaptive
    bool background_fps_ = true, in_background_ = false;
    bool keeps_screen_ = false;   // a mode the window is put in is kept in the file
    std::vector<int> sizes_;      // the monitor's own
    HMONITOR sizes_of_ = nullptr;
    int desktop_ = 0;             // the desktop's
    void load_screen();
    void start_screen();
    void set_screen();
    bool look_at_monitor();
    void note_screen(bool resized);
    nico::Setting screen_size() const;
    int dlss_model_ = 0;   // DLSS_MODELS
    bool aa_check_ = false;   // DLAA or DLSS asked for: whether it started, once the renderer has tried
    int text_look_ = Editor::Soft;   // how the editor's letters are fitted to the pixels (Editor::Text)
    int text_size_ = TEXT_SIZE;   // how tall they are, in pixels of a screen at 100%
    int text_size_drawn_ = TEXT_SIZE;   // ...and as they are drawn now (the size set, once the mouse's button is up)
    int editor_font_ = Editor::Inter;   // their typeface (Editor::Font)
    bool play_in_editor_ = false;   // a game plays in the editor's picture, not in the whole window
    bool menu_music_ = true;   // the main menu has its music (Menu music)
    // Button prompts: a pad's buttons named and drawn as the pad in the
    // players' hands has them (0), as an Xbox pad's (1) or a PlayStation
    // pad's (2); and the pad that last did something (-1: none yet)
    int button_prompts_ = 0;
    int last_pad_ = -1;
    void note_pad_style();
    float screen_hz_ = 0;     // the refresh rate of the screen the window is on (0: unknown)
    int hz_check_ = 0;        // pictures until it is looked at again
    // The players' own sights (nico::Sight::Picture): the file, when it was
    // written (looked at again now and then: a new one is taken at once) and
    // its picture for ImGui
    struct SightPicture {
        std::string path;
        uint64_t written = 0;
        int w = 0, h = 0;
        ImTextureRef picture;
    };
    SightPicture sight_pictures_[2];
    int sight_check_ = 0;
    // The one a player picks from the options (Player 1 picture): asked for,
    // whose (-1: nobody's), and the dialog while it is open
    int pick_sight_ = -1, picking_sight_ = -1;
    CaptureDialog sight_dialog_;
    void take_sight_picture(int player, const std::string& file);
    void apply_antialiasing();
    std::string antialiasing_name() const;
    int repeat_count_ = 0;   // refreshes since the last picture drawn (Max FPS)
    // Motion Smooth (the Picture page): while the game plays, the pictures
    // between its frames are drawn from where things were in the frame before
    // towards where they are, at the screen's own rate, a frame behind the
    // game, by a clock of their own (smooth_pace.h)
    bool smooth_ = true;
    viewer::SmoothPace pace_;
    bool smoothing() const { return smooth_ && !syncs() && session_.playing(); }
    // Sync to monitor (the Picture page), for a game that can: on a screen at
    // about its own rate each refresh begins one of its frames, and nothing is
    // drawn between them (frame/monitor_sync.h)
    bool sync_monitor_ = false;
    nico::MonitorSync monitor_sync_;
    bool can_sync() const { return game_ && game_->refreshes; }
    bool syncs() const { return sync_monitor_ && can_sync(); }
    void step_pace(float dt);   // the clock on by dt, and the next frame taken when it is there
    float between() const { return forced_between_ >= 0 ? forced_between_ : smoothing() ? pace_.between() : 1.0f; }
    // F9, Motion Smooth's check (smooth_check.h): the game held, the pictures
    // between its last two frames saved at three places, and a report of the
    // pair and of the last pictures' clock (out/smooth_<frame>.txt)
    std::vector<std::array<float, 3>> before_, spare_;   // the vertices of the frame before the one in hand
    uint64_t before_number_ = 0;
    struct PaceLog {
        float dt = 0, t = 1;
        float wait = 0, record = 0, present = 0;   // ms of the picture before: waiting for the GPU, recording, presenting
        float work[5] = {};   // ... and in the viewer: devices and controls, the frame taken, the scene made, the editor made, drawn
        double clock = 0;
        uint64_t from = 0, to = 0, number = 0;
        bool took = false;
        float lead = 0;   // taken now: SmoothPace::lead
    };
    std::array<PaceLog, 300> pace_log_{};   // the last pictures' (a ring)
    size_t pace_logged_ = 0;
    bool took_now_ = false;        // this picture's frame was taken now
    float work_ms_[5] = {};        // the last picture's time in the viewer before it was drawn (PaceLog::work)
    int check_step_ = -1;          // which of the check's pictures is next (-1: none)
    std::string check_name_;       // out/smooth_<frame>, without the ending
    float forced_between_ = -1;    // where the check's picture is drawn between the two frames (-1: as the clock says)
    void smooth_check();
    // Shift+F9 (F9 in a game's own program built for us): what went missing
    // from the picture in the last seconds and came back (look_back.h), told
    // in out/back_<frame>.txt without the game stopping
    static bool keeps_back() { return !viewer::PROGRAM.player || viewer::PROGRAM.debug; }
    viewer::LookBack back_;
    struct Writer {
        std::thread thread;
        ~Writer() { if (thread.joinable()) thread.join(); }
    } back_writer_;
    std::string note_;             // said over the picture while the game plays...
    double note_until_ = 0;        // ... until then (ImGui's time)
    void look_back();
    void draw_note();
    void step_check();             // before each picture: the check's next one
    void set_quality(const std::string& id, int value);   // one of them, given to the renderer too
    float wide_ = 1;                // how much wider than the game's screen it is now: what the sources were told

    std::vector<nico::real3d::TextureUse> textures_;   // of the selected model
    nico::Bounds bounds_;
    std::string status_;
    bool status_warning_ = false;
    int shots_ = 0;
    std::string pending_open_;   // a file to open once the frame in hand is done
    bool ask_open_ = false;
    CaptureDialog dialog_;       // the file dialog of the O key, while it is open
    std::string pending_project_;   // a project to open, the same way (Ctrl+O, the recent ones)
    bool ask_project_ = false;
    CaptureDialog project_dialog_;   // the folder dialog of Ctrl+O, while it is open
    struct EndAsk {
        AfterEnd then = AfterEnd::None;   // None: nothing is asked
        std::string path;                 // the project or snapshot to open then
        bool sure = false;                // the player said yes: done once the frame in hand is
    } end_ask_;
    std::vector<viewer::Recent> recent_;   // the projects opened last, as the File menu and the start screen list them

    // The Mod of the game in hand: laid over every frame that is shown
    // (refresh), changed by the edits and written to its file at each one
    // (viewer/mod_editing.h). What it asks of the viewer:
    struct ModHost : viewer::ModEditing::Host {
        Viewer& v;
        explicit ModHost(Viewer& viewer) : v(viewer) {}
        const nico::Frame& frame() const override { return v.base_; }
        int selected() const override { return v.opt_.selected; }
        void say(const std::string& what, bool warning) override { v.say(what, warning); }
        void up_to_date(bool turned_on) override {
            if (turned_on || v.scene_dirty_) v.refresh();
        }
        void changed() override {
            v.measure();
            v.scene_dirty_ = true;
        }
    };
    ModHost mod_host_{*this};
    viewer::ModEditing edits_{mod_host_};
    bool move_keys_ = false;    // the arrows were down the last picture
    FILE* log_ = nullptr;       // --log-models
    bool log_failed_ = false;

    // The game itself, before it is started and once F5 has started it (it
    // runs until the program ends): going, with the keyboard the cabinet's, or held
    viewer::GameSession session_;
    nico::Menu menu_;
    viewer::Frontend front_;
    viewer::Experience experience_ = viewer::Experience::Pc;   // (a game's own program: "experience")
    FrontArt art_;
    viewer::Pointer pointer_;       // who moves about the menus, and when the mouse's arrow is seen
    bool asks_restart_ = false;     // the experience was changed in the pause's options
    bool went_ = false;             // a game that begins from the main menu was going (GameSession::in_game)
    bool front_let_go_ = false;     // it just closed: what closed it is no press of the game's until let go
    float home_for_ = 0;            // seconds the game has been on its way back to where it began (GameSession::going_home)
    bool again_ = false;            // start_again asked
    // The options (F1) beside the editor, not over it: with the game held the
    // picture, its camera and the panels go on working while it is open. The
    // keys are the menu's while its window is in front (clicked), and the
    // program's otherwise. While the game plays the menu holds it, as before
    bool options_focused_ = false;
    bool options_take_focus_ = false;   // (put in front the next time it is drawn: just opened)
    bool menu_has_keys() const { return menu_.is_open() && (options_focused_ || session_.playing()); }
    nico::SettingValues saved_;   // the settings file of the game in hand, as read and as last written
    nico::SdlDevices devices_;   // the gamepads, for a game that runs (and what tells a game of its wheel)
    nico::RawMice mice_;         // every mouse read by itself (a second one as player 2's gun)
    // A place in the window (its client pixels) across and down the game's
    // own screen, as the pointer is given to a game; false: no picture yet
    // (before the game's first frame, as a main menu may be: the screen the layout is made for)
    float screen_tall() const { return base_.screen_h > 0 ? base_.screen_h : float(SCREEN_H); }
    bool to_game_screen(POINT at, float out[2]) const;
    void give_mice(bool in_front);
    std::vector<nico::Mouse> mice_now_;   // as give_mice last gave them (a player's key may be one mouse's button)
    // A key's row of the menu listening: the next key, joystick's button, or
    // mouse's or light gun's right, middle, 4 or 5 button pressed is it (input/raw_mice.h,
    // InputListener, asked every picture)
    void listen_inputs(bool for_menu);
    nico::InputListener listener_;
};
