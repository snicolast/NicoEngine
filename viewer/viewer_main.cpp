// NicoViewer: the capture viewer of Nico Engine.
//
// Opens a debug snapshot of a game (F9 in the game:
// out/snap/snap_<frame>.bin) and shows it from a camera that moves freely:
// fly around the frame, see it untextured or as a wire frame, click a model
// to learn where it comes from and which textures it uses, and export those
// textures under the names a texture pack expects.
//
// One program for every game. A game's adapter (frame/source.h; the Model
// 3's is model3/) makes the snapshot into a Nico Frame (frame/nico_frame.h);
// the camera, the view modes and the selection work on that (free_view.h),
// and the engine's own renderer draws it (render/frame_renderer.h). Nothing
// here knows a game: the ones this build has are a list (nico_games.h, made
// by CMakeLists.txt).
//
// A snapshot does not say which game it is from: its folder does (the
// game's out/snap). The viewer works in that game's folder, where
// data/vrom.bin is (the models kept in ROM), which it needs as the game
// does; what it writes (screenshots, exported textures) goes to the game's
// out/ too: nothing taken from a ROM is left in this repository.
//
// F5 runs the game itself (nico::Live, frame/source.h), in a build that has
// that game's program: the same window shows the frames as the game makes
// them, and the keyboard, a gamepad or a steering wheel is the cabinet's
// (input/sdl_devices.h reads the pads). F5 again holds the game: the
// frame it stopped on is then a frame like a snapshot's, for all the tools
// above. docs/LIVE.md.
//
// A Mod (frame/mod.h) is laid over every frame before it is shown: the
// selected model is hidden or moved with the keyboard, the change is kept in
// a file of the engine's own (mods/<game>.txt beside the program) and the
// game goes on with it. docs/MODS.md.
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

#include "commands.h"
#include "editor.h"
#include "entities.h"
#include "free_view.h"
#include "gizmo.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "frame_renderer.h"
#include "image_io.h"
#include "mod.h"
#include "model_log.h"
#include "nico_frame.h"
#include "nico_games.h"
#include "panel.h"
#include "real3d_textures.h"
#include "sdl_devices.h"
#include "settings.h"
#include "source.h"
#include "ui_overlay.h"
#include "vk_presenter.h"
#include "widgets.h"

namespace {

const char* const APP_NAME = "Nico Engine capture viewer";
const char* const EXPORT_DIR = "out/viewer_textures";
// What the menu's settings are kept in, in the game's folder: beside what the
// game run by the engine keeps, apart from the game's own program's
const char* const SETTINGS_FILE = "save/nico_engine/settings.ini";
// How wide the picture may get in a wide window: F7 goes round them (--aspect: any)
constexpr struct {
    float aspect;
    const char* name;
} WIDTHS[] = {{4.0f / 3.0f, "4:3"}, {16.0f / 9.0f, "16:9"}, {21.0f / 9.0f, "21:9"}, {32.0f / 9.0f, "32:9"}};

struct Args {
    std::string capture;
    std::string game_dir;                 // empty: the one the snapshot is in, or found (known_folders)
    std::string data_dir, textures_dir;   // empty: data/ and textures/ of the game
    std::string mod;                      // empty: mods/<game>.txt beside the program
    std::string log_models;               // a file the running game's models are written to, frame by frame (empty: none)
    std::vector<uint32_t> log_ids;        // only these models (none: all)
    int msaa = 4;
    float aspect = 16.0f / 9.0f;          // how wide the picture may get in a wide window
    bool aspect_given = false;            // --aspect said so: what the menu last set does not win
    bool play = false;                    // run the game at once
    bool help = false;
};

std::string usage() {
    std::string games;
    for (const nico::Game* g : nico_games())
        games += std::string(games.empty() ? "" : ", ") + g->name + (nico_can_run(g) ? " (can run: F5)" : "");
    return "NicoViewer [snapshot.bin] [--play] [--game DIR] [--data DIR] [--textures DIR] [--mod FILE] [--msaa N]\n"
           "           [--aspect A:B] [--log-models FILE [--log-ids ID,ID...]]\n"
           "\n"
           "  snapshot.bin    a snapshot saved by a game with F9 (out\\snap\\snap_<frame>.bin).\n"
           "                  Without it: the newest one of the games that are found, or a file dialog\n"
           "  --play          run the game itself at once, as F5 does (the snapshot's game; with no\n"
           "                  snapshot, the first game found that this build can run)\n"
           "  --game DIR      the folder of the game the snapshot is from, for one kept outside that\n"
           "                  game's own folder (default: the folder the snapshot is in)\n"
           "  --data DIR      the folder with vrom.bin (default: the game's data)\n"
           "  --textures DIR  the pack to look replacements up in (default: the game's textures)\n"
           "  --mod FILE      the Mod laid over the frames and changed by the edits (default:\n"
           "                  mods\\<game>.txt beside the program)\n"
           "  --msaa N        samples per pixel: 1, 2, 4 or 8 (default 4)\n"
           "  --aspect A:B    how wide the picture may get in a wide window: 16:9 (default), 21:9,\n"
           "                  32:9, or 4:3 for the game's own screen. F7 goes round them\n"
           "  --log-models FILE  while the game runs, write where its models are to FILE, frame by\n"
           "                  frame (text; docs\\LIVE.md). --log-ids 0x1A2B3C,0x4D5E6F: only those models\n"
           "\n"
           "Games in this build: " + games + "\n";
}

bool file_exists(const std::string& path) {
    DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool dir_exists(const std::string& path) {
    DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
// The folder of the program, with its trailing slash
std::string exe_folder() {
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string s(path, n);
    return s.substr(0, s.find_last_of("\\/") + 1);
}
std::string base_name(const std::string& path) { return path.substr(path.find_last_of("\\/") + 1); }

bool file_has(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string all;
    char buf[4096];
    for (size_t n; all.size() < (1u << 20) && (n = fread(buf, 1, sizeof(buf), f)) > 0;) all.append(buf, n);
    fclose(f);
    return all.find(text) != std::string::npos;
}

// A path as it is from the current folder, whatever that becomes later
std::string full_path(const std::string& path) {
    char full[MAX_PATH];
    DWORD n = path.empty() ? 0 : GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr);
    return n > 0 && n < MAX_PATH ? std::string(full, n) : path;
}

// The game a folder is: the one whose own program is there, or is named in
// the folder's hub.toml (a checkout that was never built). nullptr: none this build knows
const nico::Game* game_in(const std::string& dir) {
    if (dir.empty() || !dir_exists(dir)) return nullptr;
    for (const nico::Game* g : nico_games())
        if (file_exists(dir + "/" + g->exe) || file_has(dir + "/hub.toml", std::string("\"") + g->exe + "\"")) return g;
    return nullptr;
}

std::string parent_of(const std::string& path) {
    size_t end = path.find_last_not_of("\\/");
    size_t cut = end == std::string::npos ? std::string::npos : path.find_last_of("\\/", end);
    return cut == std::string::npos ? "" : path.substr(0, cut);
}

// The game folder a file is in: the nearest folder above it that is a game's
// (a snapshot is two below, in out/snap). "" when none is
std::string game_folder_of(const std::string& file) {
    std::string dir = parent_of(file);
    for (int up = 0; up < 6 && !dir.empty(); up++, dir = parent_of(dir))
        if (game_in(dir)) return dir;
    return "";
}

// The folders of the games, where they can be found without being told: the
// ones build_viewer.bat wrote down (viewer_game_<game>.txt next to the
// program), each game's usual folder beside the program's, and the current
// folder or the program's when a game is there
std::vector<std::string> known_folders() {
    std::vector<std::string> found;
    auto add = [&](const std::string& dir) {
        if (!game_in(dir)) return;
        std::string full = full_path(dir);
        if (std::find(found.begin(), found.end(), full) == found.end()) found.push_back(full);
    };
    std::string here = exe_folder();
    for (const nico::Game* g : nico_games()) {
        std::string noted;
        if (FILE* f = fopen((here + "viewer_game_" + g->id + ".txt").c_str(), "r")) {
            char line[MAX_PATH] = "";
            if (fgets(line, sizeof(line), f)) noted = line;
            fclose(f);
            while (!noted.empty() && (noted.back() == '\n' || noted.back() == '\r' || noted.back() == ' ')) noted.pop_back();
        }
        add(noted);
        add(here + "..\\" + g->repo);
    }
    add(".");
    add(here + ".");
    return found;
}

// The snapshot written last in these folders, or ""
std::string newest_snapshot(const std::vector<std::string>& dirs) {
    std::string best;
    FILETIME best_time{};
    for (const std::string& dir : dirs) {
        WIN32_FIND_DATAA fd;
        HANDLE find = FindFirstFileA((dir + "/*.bin").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (best.empty() || CompareFileTime(&fd.ftLastWriteTime, &best_time) > 0) {
                best = dir + "/" + fd.cFileName;
                best_time = fd.ftLastWriteTime;
            }
        } while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    return best;
}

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
    // `start`: the folder it opens in ("": wherever Windows last was)
    void ask(HWND owner, const std::string& start) {
        if (open()) return;
        finished_ = false;
        picked_.clear();
        thread_ = std::thread([this, owner, start] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            char file[MAX_PATH] = "";
            OPENFILENAMEA ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = owner;
            ofn.lpstrFilter = "Snapshots (*.bin)\0*.bin\0All files\0*.*\0";
            ofn.lpstrFile = file;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrTitle = "Open a snapshot (a game saves them with F9 in its out\\snap)";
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

// The dialog before there is a window: nothing to keep alive, so it is waited for
std::string ask_for_capture(const std::string& start) {
    CaptureDialog dialog;
    dialog.ask(nullptr, start);
    std::string picked;
    while (!dialog.done(picked)) Sleep(20);
    return picked;
}

void report(const std::string& message, bool error) {
    fprintf(error ? stderr : stdout, "%s\n", message.c_str());
    fflush(error ? stderr : stdout);
    if (error) MessageBoxA(nullptr, message.c_str(), APP_NAME, MB_OK | MB_ICONERROR);
}

std::string strf(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return buf;
}

// Alt is the key of Maya's camera here. Windows has other plans for it: let
// go alone it opens the window's menu, which then takes the next key, and
// with a letter it beeps for want of a menu with that letter. Both are
// stopped on their way to the window's own procedure (Alt+Space, Alt+F4 and
// Alt+Enter go on as before)
WNDPROC g_window_proc = nullptr;
// The editor's panels see every message first (a click on a panel is not a click on the picture)
Editor* g_editor = nullptr;

LRESULT CALLBACK alt_filter(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_editor && g_editor->message(hwnd, msg, wp, lp)) return 0;
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_KEYMENU && lp == 0) return 0;
    if (msg == WM_SYSCHAR && wp != VK_SPACE) return 0;
    return CallWindowProcA(g_window_proc, hwnd, msg, wp, lp);
}

// What a view is to a camera that moves, as the console and the panel tell it
const char* role_name(nico::View::Role role) {
    switch (role) {
    case nico::View::Role::World: return " (the game world)";
    case nico::View::Role::WithWorld: return " (drawn with the world)";
    case nico::View::Role::Backdrop: return " (far away: turns with the camera)";
    case nico::View::Role::Overlay: break;
    }
    return "";
}

class Viewer {
public:
    int run(const Args& args);

private:
    bool open(const std::string& path);
    bool use_game(const std::string& folder);
    void build_scene();
    void play();
    void take_live_frame();
    void set_title();
    void refresh();
    nico::Layout layout() const;
    void select(const nico::Pick& pick);
    const nico::Model* selected() const;
    nico::Lighting lighting() const { return {extras_.sun, extras_.shadows}; }   // what the frames are made for
    void focus();
    void next_viewport();
    void export_textures();
    void load_mod();
    void log_models();
    bool can_edit();
    void edited(const std::string& what);
    void measure();
    const nico::Edit* own_edit() const;
    bool which(nico::Which& it);
    void hide_selected();
    void restore_selected();
    void clear_mod();
    void undo(bool again);
    void move_selected(float dt, float right, float rise, float ahead, float pace);
    void end_move();
    size_t copies(uint32_t id) const;
    bool key(WPARAM vk, bool repeat);
    bool run(viewer::Cmd cmd);
    void shot();
    void click(int x, int y, bool let_go);
    bool find_interest();
    bool take_camera();
    // A model the camera can go to: in the world's space, not far away or over the picture
    bool in_world(const nico::Model& m) const {
        nico::View::Role role = base_.views[m.view].role;
        return role == nico::View::Role::World || role == nico::View::Role::WithWorld;
    }
    const nico::View* main_view() const;
    float pixel_size() const;
    void widen(float by);
    void next_width();
    void toggle_pack();
    void set_width(float aspect, bool rebuild = true);
    // The menu (F1): what the program lets a player set and what the game does
    nico::Live* game_live();
    std::vector<nico::Setting> own_settings() const;
    nico::Extras first_extras() const;
    std::vector<nico::Setting> all_settings();
    bool set_own(const std::string& id, int value);
    void load_settings();
    void keep(const std::string& id, int value);
    void toggle_menu();
    bool menu_key(WPARAM vk, bool repeat);
    void menu_done();
    void menu_game();
    void drop_spare();
    void draw_menu();
    void draw_own_page(int x0, int y0, int w, int h, int font);
    void draw_prompt(int x0, int y0, int w, int h, int font);
    std::vector<std::string> wrapped(const std::string& text, int width);
    std::string width_line() const;
    void tell_wide(bool rebuild = true);
    void poll(float dt);
    void draw_panel();
    // The editor (F2): menus, panels docked around the picture, a status line
    bool editor_on() const { return show_editor_ && editor_.ok() && !playing_; }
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
    void draw_console();
    void draw_help();
    void place_picture();
    // A change to the selected model's Transform, from the Inspector or the
    // gizmo, as one step of the undo: begun (false: it cannot be), and done
    bool begin_transform(nico::Which& it);
    void end_transform(const nico::Which& it);
    void name_selected(const std::string& name);
    // The options (F1) as the editor's window: true when a click did something
    void draw_options();
    bool draw_setting_rows();
    bool draw_own_rows();
    bool draw_game_window(ImVec2 over_min, ImVec2 over_max);
    void say(const std::string& message, bool warning = false) {
        status_ = message;
        status_warning_ = warning;
        panel_dirty_ = true;
        console_.emplace_back(message, warning);
        if (console_.size() > 400) console_.erase(console_.begin(), console_.begin() + 100);
        console_scroll_ = true;
        printf("%s\n", message.c_str());
        fflush(stdout);
    }

    VkPresenter presenter_;
    nico::Renderer renderer_;
    UiOverlay ui_;
    Panel panel_;
    Editor editor_;
    bool show_editor_ = true;
    bool show_scene_ = true, show_frame_ = true, show_objects_ = true, show_inspector_ = true, show_console_ = true, show_help_ = false;
    // What the running game has placed in its world by itself (nico::Live::objects), read when a frame of it held comes
    std::vector<nico::WorldObject> objects_;
    char objects_filter_[64] = {};
    bool object_marks_ = true;   // J: where they are, over the picture
    int object_picked_ = -1;     // the one picked in the Objects panel (-1: none)
    bool reset_layout_ = false;
    float scene_[4] = {0, 0, 0, 0};   // the hole the editor's panels leave, in window pixels
    float area_[4] = {0, 0, 0, 0};    // where the picture is drawn (0 wide: the whole window)
    std::vector<std::pair<std::string, bool>> console_;   // what was said, and whether as a warning
    bool console_scroll_ = false;
    std::vector<ImTextureRef> thumbs_;   // the selected model's textures as the Inspector shows them...
    std::vector<uint64_t> thumbs_of_;    // ...and which those are
    float fps_ = 0;
    int options_seen_ = -2, options_row_seen_ = -2;   // the options' chosen setting and row the last time they were drawn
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
    nico::Gizmo gizmo_;
    int gizmo_hover_ = -1, gizmo_held_ = -1;
    nico::Gizmo gizmo_start_;
    nico::Edit gizmo_from_;
    nico::Which gizmo_which_;
    float gizmo_at_[2] = {0, 0};
    bool ui_ok_ = false;

    Args args_;
    // The game the snapshot in hand is from: its adapter, and its folder (the current one)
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
    // L: every model the frame's memory holds, near or far (a whole course),
    // then what the game turned off too, then as the game draws it (Source::whole)
    int whole_ = 0;
    std::string capture_path_;

    // The snapshot's frame: as the game's camera saw it, as the free camera
    // sees it, and what is drawn of that (the view mode, the selection)
    nico::Frame base_, seen_, shown_;
    float up_[3] = {0, 1, 0};

    nico::Camera cam_;
    nico::Options opt_;
    float speed_ = 10.0f;   // units (metres) a second
    // What the mouse is doing to the camera while a button is held: looking
    // around (the right button), or Maya's three with Alt (left, middle, right)
    enum class Drag { None, Look, Orbit, Track, Dolly };
    Drag drag_ = Drag::None;
    int drag_button_ = 0;
    POINT drag_anchor_{};
    bool was_down_[3] = {};
    float interest_ = 10.0f;   // how far ahead the camera's centre of interest is (Maya's name): orbits turn about it
    float wheel_ = 0;          // notches turned since the last frame
    bool scene_dirty_ = true, panel_dirty_ = true, show_panel_ = true;
    int panel_w_ = 0, client_w_ = 0, client_h_ = 0;
    float aspect_ = 16.0f / 9.0f;   // how wide the picture may get (F7, --aspect)
    float wide_ = 1;                // how much wider than the game's screen it is now: what the sources were told
    std::chrono::steady_clock::time_point panel_drawn_{};

    std::vector<nico::real3d::TextureUse> textures_;   // of the selected model
    nico::Bounds bounds_;
    std::string status_;
    bool status_warning_ = false;
    int shots_ = 0;
    std::string pending_open_;   // a file to open once the frame in hand is done
    bool ask_open_ = false;
    CaptureDialog dialog_;       // the file dialog of the O key, while it is open

    // The Mod of the game in hand: laid over every frame that is shown
    // (refresh), changed by the edits and written to its file at each one
    nico::Mod mod_;
    nico::History history_;
    std::string mod_path_;
    bool mod_on_ = true;        // off: the frames as the game makes them, to compare
    bool mod_bad_ = false;      // its file is there and cannot be read: it is left alone, and nothing is edited
    FILE* log_ = nullptr;       // --log-models
    bool log_failed_ = false;
    bool one_copy_ = true;      // an edit is to the selected copy alone (C: to every copy of the model)
    std::vector<int> own_;      // for each model of the frame on screen, which of the Mod's edits is to that copy alone (-1: none)
    nico::Which moving_which_;  // what is being moved
    bool moving_ = false;       // the selected model is being moved (the arrows are down)
    bool move_keys_ = false;

    // The game itself, once F5 has started it (it runs until the program
    // ends): going, with the keyboard the cabinet's, or held. live_frame_:
    // the frame in hand is the game's (not a snapshot opened while it is held)
    std::unique_ptr<nico::Live> live_;
    // The game before it is started, for what a player may set of it: F5 starts this one
    std::unique_ptr<nico::Live> spare_live_;
    nico::Menu menu_;
    nico::SettingValues saved_;   // the settings file of the game in hand, as read and as last written
    nico::SdlDevices devices_;   // the gamepads, for a game that runs (and what tells a game of its wheel)
    int pads_ = 0;               // the ones plugged in, a bit each
    std::string live_dir_;   // its folder, the current one for as long as it runs
    bool playing_ = false, live_frame_ = false;
    bool live_seen_ = false;   // it has shown a frame (it goes through its power-on tests unseen first)
};

nico::Layout Viewer::layout() const {
    if (area_[2] < 1 || area_[3] < 1) return renderer_.layout(float(std::max(client_w_, 1)), float(std::max(client_h_, 1)));
    nico::Layout lay = renderer_.layout(area_[2], area_[3]);   // (in the editor's hole)
    lay.ox += area_[0];
    lay.oy += area_[1];
    return lay;
}

const nico::Model* Viewer::selected() const {
    return opt_.selected >= 0 && size_t(opt_.selected) < base_.models.size() ? &base_.models[size_t(opt_.selected)] : nullptr;
}

// The snapshot's frame, made by the game's adapter, with the pictures of the
// texture pack it names
void Viewer::build_scene() {
    if (live_frame_) return take_live_frame();   // (the frame the game is held on, made again)
    // (the skies as the game has them set, there in a snapshot too)
    if (nico::Live* live = game_live()) source_->skies(live->skies());
    // (a texture with a shadow painted in drawn without it, where the renderer casts the sun's)
    source_->lighting(lighting());
    source_->whole(whole_ > 0, whole_ > 1);
    source_->frame(pack_, base_);
    std::vector<nico::Image> images = source_->take_images();
    if (!images.empty()) renderer_.add_images(std::move(images));
    nico::world_up(base_, up_);
    scene_dirty_ = panel_dirty_ = true;
}

// T: the game's pack, all of it on or off: its textures in the place of the
// game's, and the letters and the pictures it has for the 2D drawn sharp.
// (The menu has a switch for each)
void Viewer::toggle_pack() {
    if (!has_pack_) return say("No pack in " + textures_dir_, true);
    const bool on = !(pack_.textures || pack_.screen);
    keep("hd_textures", on);
    keep("hd_screen", on);
    pack_.textures = on;
    set_own("hd_screen", on);   // (and the frame in hand made again, once)
}

// The game in hand as one that can run, started or not: nullptr when this
// build has no program of it
nico::Live* Viewer::game_live() {
    if (live_) return live_.get();
    if (!spare_live_ && game_) spare_live_ = nico_live(game_);
    return spare_live_.get();
}

// What the program itself lets a player set
std::vector<nico::Setting> Viewer::own_settings() const {
    using nico::Setting;
    std::vector<Setting> out;
    auto add = [&](const char* id, const char* label, Setting::Kind kind, int value, int initial, const char* hint) -> Setting& {
        Setting& s = out.emplace_back();
        s.id = id, s.group = "Picture", s.label = label, s.kind = kind, s.value = value, s.initial = initial, s.hint = hint;
        return s;
    };
    if (has_pack_) {
        add("hd_textures", "HD textures", Setting::Kind::Switch, pack_.textures, 1,
            "The pack's textures in the place of the game's (in Sega Rally 2, the cars' liveries)");
        add("hd_screen", "HD HUD and texts", Setting::Kind::Switch, pack_.screen, 1, "The pack's sharp letters, and its pictures for the dials, the signs and the titles");
    }
    int width = 0;
    for (int i = 0; i < int(std::size(WIDTHS)); i++)
        if (std::fabs(WIDTHS[i].aspect - aspect_) < std::fabs(WIDTHS[width].aspect - aspect_)) width = i;
    Setting& widest = add("widest_picture", "Widest picture", Setting::Kind::Choice, width, 1, "How wide the picture may get in a wide window. 4:3 is the game's own screen");
    for (const auto& w : WIDTHS) widest.choices.push_back(w.name);
    // The renderer's extras, a page of their own
    for (Setting& s : nico::extras_settings(extras_, first_extras(), renderer_.ray_queries())) out.push_back(std::move(s));
    return out;
}

// The extras where a player never said: all of them for a game they were
// made for, none for another
nico::Extras Viewer::first_extras() const { return game_ && game_->extras ? nico::Extras::all() : nico::Extras{}; }

std::vector<nico::Setting> Viewer::all_settings() {
    std::vector<nico::Setting> all = own_settings();
    if (nico::Live* live = game_live())
        for (nico::Setting& s : live->settings()) all.push_back(std::move(s));
    return all;
}

// One of the program's own set. false: it is not one of them
bool Viewer::set_own(const std::string& id, int value) {
    if (id == "hd_textures" || id == "hd_screen") {
        (id == "hd_textures" ? pack_.textures : pack_.screen) = value != 0;
        panel_dirty_ = true;
        // (the same models in the same order: the selection stays. A game that
        // goes, or is held under the menu, takes it with its next frame)
        if (!playing_ && source_ && (live_frame_ || !capture_path_.empty())) build_scene();
        return true;
    }
    if (id == "widest_picture") {
        if (value >= 0 && value < int(std::size(WIDTHS))) set_width(WIDTHS[value].aspect);
        return true;
    }
    if (nico::set_extra(extras_, id, value)) {
        scene_dirty_ = true;   // (the renderer has them with the next picture: refresh)
        // (the sun and its shadows: a game's builder may light its world to fit, and its textures with shadows painted in)
        if ((id == "fx_shadows" || id == "fx_sun") && !playing_ && source_ && (live_frame_ || !capture_path_.empty())) build_scene();
        return true;
    }
    return false;
}

// The settings file of the game in hand: what it has is given to the program
// and to the game, each its own. (--aspect wins over the width it has)
void Viewer::load_settings() {
    saved_.clear();
    panel_dirty_ = true;
    if (!nico::load_settings(SETTINGS_FILE, saved_)) return;
    printf("Settings: %s\n", SETTINGS_FILE);
    nico::Live* live = game_live();
    for (const nico::Setting& s : all_settings()) {
        const auto it = saved_.find(s.id);
        if (it == saved_.end() || s.fixed || !s.takes(it->second)) continue;
        // (set as they are: the game's frame is made after this, by whoever asked for the game)
        if (s.id == "hd_textures") pack_.textures = it->second != 0;
        else if (s.id == "hd_screen") pack_.screen = it->second != 0;
        else if (s.id == "widest_picture") {
            if (!args_.aspect_given) set_width(WIDTHS[it->second].aspect, false);
        } else if (nico::set_extra(extras_, s.id, it->second)) {
            scene_dirty_ = true;
        } else if (live) live->set(s.id, it->second);
    }
}

// A setting's value kept in the file from now on
void Viewer::keep(const std::string& id, int value) {
    if (const auto it = saved_.find(id); it != saved_.end() && it->second == value) return;
    saved_[id] = value;
    CreateDirectoryA("save", nullptr);
    CreateDirectoryA("save/nico_engine", nullptr);
    if (!nico::save_settings(SETTINGS_FILE, saved_, all_settings())) printf("The settings could not be written to %s\n", SETTINGS_FILE);
}

// F1: the menu, over the game (which stands still under it) or over a frame
// that is held or a snapshot's
void Viewer::toggle_menu() {
    if (menu_.is_open()) {
        menu_.close();
        return menu_done();
    }
    if (!game_) return;
    end_move();
    // (the game's own pages are about its devices: it has them from now on, started or not)
    nico::Live* live = game_live();
    if (live) live->devices(&devices_);
    // (no control may have a key the viewer keeps while the game plays)
    std::vector<std::pair<int, std::string>> taken;
    for (const viewer::Command& c : viewer::commands())
        if (c.flags & viewer::Game)
            for (const viewer::Binding& b : c.binding)
                if (b.vk) taken.push_back({b.vk, c.in_game});
    menu_.open(all_settings(), std::move(taken), live ? live->pages() : std::vector<std::string>{});
    if (playing_) {
        live_->hold(true);
        live_->controls(nullptr);
    }
    panel_dirty_ = true;
}

// The keyboard while the menu is open. Listening for a key, the next one is
// it (Esc: none after all)
bool Viewer::menu_key(WPARAM vk, bool repeat) {
    using Key = nico::Menu::Key;
    if (vk == VK_F11) return false;
    const bool for_key = menu_.listening() && menu_.chosen() >= 0 && menu_.settings()[size_t(menu_.chosen())].kind == nico::Setting::Kind::Key;
    if (menu_.listening()) {
        if (repeat) return true;
        if (vk == VK_ESCAPE) menu_.key(Key::Back);
        else if (for_key) menu_.heard(int(vk));
        menu_done();
        return true;
    }
    switch (vk) {
    case VK_UP: menu_.key(Key::Up); break;
    case VK_DOWN: menu_.key(Key::Down); break;
    case VK_LEFT: menu_.key(Key::Left); break;
    case VK_RIGHT: menu_.key(Key::Right); break;
    default:
        if (repeat) return true;
        if (vk == VK_RETURN || vk == VK_SPACE) menu_.key(Key::Accept);
        else if (vk == VK_ESCAPE || vk == VK_F1) menu_.key(Key::Back);
        else if (vk == VK_BACK || vk == VK_DELETE) menu_.key(Key::Reset);
        else if (vk == VK_PRIOR || vk == 'Q') menu_.key(Key::PrevPage);
        else if (vk == VK_NEXT || vk == 'E' || vk == VK_TAB) menu_.key(Key::NextPage);
        else return true;
    }
    menu_done();
    return true;
}

// After the menu was given a key or the pad: what it changed is set and kept
// in the file, and once it is closed the game goes on
void Viewer::menu_done() {
    menu_game();
    for (const std::string& id : menu_.take_changed())
        for (const nico::Setting& s : menu_.settings()) {
            if (s.id != id) continue;
            if (!set_own(id, s.value) && game_live() && game_live()->set(id, s.value) && !playing_ && source_ && !capture_path_.empty() &&
                !live_frame_)
                build_scene();   // (what the game sets may be of the picture: the snapshot's sky)
            keep(id, s.value);
        }
    if (!menu_.is_open() && playing_) live_->hold(false);
    panel_dirty_ = true;
}

// The game's own pages of the menu: what the menu asked goes to the game, and
// the page in hand is read from it again (its rows, its window)
void Viewer::menu_game() {
    nico::Live* live = game_live();
    if (!live) return;
    for (const nico::Ask& what : menu_.take_asks()) live->ask(what);
    const int page = menu_.own();
    if (menu_.shows(page >= 0 ? live->rows(page) : std::vector<nico::Row>{}, page >= 0 ? live->prompt() : nico::Prompt{})) panel_dirty_ = true;
}

// A game that never started and had the devices for the menu lets them go
void Viewer::drop_spare() {
    if (!spare_live_) return;
    if (menu_.is_open()) {
        menu_.close();
        menu_game();                  // (its window over the menu goes with it...
        spare_live_->in_menu(false);   // ...and whatever that window had a device doing)
    }
    spare_live_->devices(nullptr);
    spare_live_.reset();
}

// The game whose folder this is becomes the one the viewer works with: its
// adapter, its files, its texture pack. false (and the game in hand stays)
// when the folder is no game's this build knows
bool Viewer::use_game(const std::string& folder) {
    const nico::Game* game = game_in(folder);
    if (!game) return false;
    std::string full = full_path(folder);
    if (source_ && game == game_ && full == game_dir_) return true;
    if (!SetCurrentDirectoryA(full.c_str())) return false;
    game_ = game;
    game_dir_ = full;
    source_ = game->source();
    source_->wide(wide_);
    printf("Game: %s (%s)\n", game->name, full.c_str());
    // The game's own files: the same ones the game reads
    std::string note;
    data_ok_ = source_->load_data(args_.data_dir.empty() ? "data" : args_.data_dir, note);
    if (data_ok_) printf("%s\n", note.c_str());
    else report(note, true);
    textures_dir_ = args_.textures_dir.empty() ? "textures" : args_.textures_dir;
    has_pack_ = source_->set_texture_pack(textures_dir_, renderer_.image_slots());
    pack_ = nico::PackUse::all();
    extras_ = first_extras();
    scene_dirty_ = true;
    printf("Texture pack: %s (%s)\n", textures_dir_.c_str(), has_pack_ ? "found" : "none");
    drop_spare();
    if (menu_.is_open()) menu_.close(), menu_game();
    load_settings();
    load_mod();
    fflush(stdout);
    return true;
}

// The Mod of the game in hand, from its file: the one given with --mod, or
// mods/<game>.txt beside the program (nothing of a Mod is the game's: it is
// kept out of the game's folder). No file yet: an empty Mod, written at the
// first edit
void Viewer::load_mod() {
    mod_path_ = args_.mod.empty() ? exe_folder() + "mods\\" + game_->id + ".txt" : args_.mod;
    mod_ = nico::Mod{};
    history_.clear();
    mod_on_ = true;
    moving_ = false;
    std::string error;
    nico::Mod read;
    nico::ModFile file = nico::load_mod(mod_path_, read, error);
    if (file == nico::ModFile::Read && !read.game.empty() && read.game != game_->id) {
        file = nico::ModFile::Bad;
        error = "it is a Mod for another game (" + read.game + ")";
    }
    mod_bad_ = file == nico::ModFile::Bad;
    if (file == nico::ModFile::Read) mod_ = std::move(read);
    mod_.game = game_->id;
    if (mod_bad_) report("The Mod in " + mod_path_ + " cannot be used: " + error + ".\nNothing is changed and no model can be edited until it is put right or deleted.", true);
    else printf("Mod: %s (%s)\n", mod_path_.c_str(), file == nico::ModFile::Missing ? "none yet" : strf("%zu edits", mod_.edits().size()).c_str());
}

// How many of a model the frame in hand has
size_t Viewer::copies(uint32_t id) const {
    size_t n = 0;
    for (const nico::Model& m : base_.models) n += m.id == id;
    return n;
}

// Where the selected model is and how large, in the frame as the game made
// it and where the Mod has it now
void Viewer::measure() {
    const nico::Model* m = selected();
    if (!m) return;
    bounds_ = nico::bounds_of(base_, *m);
    if (!mod_on_) return;
    for (const nico::Edit* e : {mod_.find(m->id), own_edit()}) {
        if (!e || !e->moved()) continue;
        float step[3];
        nico::in_frame(*m, e->move, step);
        for (int i = 0; i < 3; i++) bounds_.centre[i] += step[i];
    }
}

// The Mod's edit to the selected copy alone, if it has one
const nico::Edit* Viewer::own_edit() const {
    const nico::Model* m = selected();
    if (!m) return nullptr;
    if (moving_ && moving_which_.one()) return mod_.find(moving_which_);
    const size_t n = size_t(opt_.selected);
    if (n >= own_.size() || own_[n] < 0 || size_t(own_[n]) >= mod_.edits().size()) return nullptr;
    const nico::Edit& e = mod_.edits()[size_t(own_[n])];
    return e.one() && e.id == m->id ? &e : nullptr;
}

// What an edit to the selected model is to: the copy alone or every copy
// (C). The copy's own edit if it has one, or else what names the copy, for
// a new one. false: this copy alone cannot be edited (said why)
bool Viewer::which(nico::Which& it) {
    const nico::Model* m = selected();
    if (!m) return false;
    it = nico::Which(m->id);
    if (!one_copy_) return true;
    if (const nico::Edit* e = own_edit()) {
        it = *e;
        return true;
    }
    // (what is not in the world, a gauge or the car in a view of its own, has no copies to tell apart)
    if (!nico::placed(base_, size_t(opt_.selected))) return true;
    it.around = nico::around(base_, size_t(opt_.selected));
    if (it.one()) return true;
    say(strf("This copy of model 0x%06X cannot be told from the others here: too little stands around it, or they stand alike. C: edit every copy", m->id), true);
    return false;
}

// An edit wants a selected model and a Mod that can be written
bool Viewer::can_edit() {
    if (!selected()) {
        say("Click a model first", true);
        return false;
    }
    if (mod_bad_) {
        say("The Mod's file cannot be read: put it right or delete it (" + mod_path_ + ")", true);
        return false;
    }
    if (!mod_on_ || scene_dirty_) {   // (own_ is of the frame in hand with the Mod as it is now)
        mod_on_ = true;
        refresh();
    }
    return true;
}

// After each change to the Mod: it is on, in its file, and on screen
void Viewer::edited(const std::string& what) {
    mod_on_ = true;
    CreateDirectoryA(parent_of(mod_path_).c_str(), nullptr);
    if (nico::save_mod(mod_path_, mod_)) say(what);
    else say(what + ", but the Mod could not be written to " + mod_path_, true);
    measure();
    scene_dirty_ = panel_dirty_ = true;
}

// Del: the selected model hidden, or shown again
void Viewer::hide_selected() {
    end_move();
    if (!can_edit()) return;
    const uint32_t id = selected()->id;
    const size_t n = copies(id);
    nico::Which it;
    // One that is hidden is shown again, by whichever edit hides it
    const nico::Edit* own = own_edit();
    const nico::Edit* all = mod_.find(id);
    const bool shown = !(own && own->hidden) && !(all && all->hidden);
    if (shown) {
        if (!which(it)) return;
    } else {
        it = own && own->hidden ? nico::Which(*own) : nico::Which(id);
    }
    history_.before(mod_);
    mod_.hide(it, shown);
    std::string what = strf("Model 0x%06X %s", id, shown ? "hidden" : "shown again");
    if (it.one()) what += ": this copy alone";
    else if (n > 1) what += strf(": all %zu of it in this frame", n);
    edited(what + (shown ? " (its red lines can be clicked: Del shows it again)" : ""));
}

// Backspace: the selected model as the game has it. The copy's own edit, or
// the one to every copy (C says which first)
void Viewer::restore_selected() {
    end_move();
    if (!can_edit()) return;
    const uint32_t id = selected()->id;
    nico::Which it;
    const nico::Edit* own = own_edit();
    const bool every = mod_.find(id) != nullptr;
    if (!own && !every) return say(strf("Model 0x%06X is as the game has it", id));
    it = own && (one_copy_ || !every) ? nico::Which(*own) : nico::Which(id);
    history_.before(mod_);
    mod_.restore(it);
    edited(strf("Model 0x%06X is as the game has it again%s", id, it.one() ? ": this copy" : copies(id) > 1 ? ": every copy" : ""));
}

// Ctrl+Backspace: no Mod, everything as the game has it (Ctrl+Z brings it back)
void Viewer::clear_mod() {
    if (mod_bad_) return say("The Mod's file cannot be read: put it right or delete it (" + mod_path_ + ")", true);
    end_move();
    if (mod_.empty()) return say("The Mod changes nothing");
    const size_t n = mod_.edits().size();
    history_.before(mod_);
    mod_.clear();
    edited(strf("The Mod emptied: all %zu of its edits taken away (Ctrl+Z brings them back)", n));
}

// Ctrl+Z, Ctrl+Y: the Mod as it was before the last change, and forth again
void Viewer::undo(bool again) {
    if (mod_bad_) return;
    end_move();
    if (!(again ? history_.redo(mod_) : history_.undo(mod_))) return say(again ? "Nothing to do again" : "Nothing to undo", true);
    edited(strf("%s: the Mod has %zu edits", again ? "Done again" : "Undone", mod_.edits().size()));
}

// The arrows and PgUp, PgDn, held: the selected model goes that way, a
// model of the world over the ground as the camera looks at it (right, away)
// and up; one of the HUD across the screen, and nearer or farther. `pace`:
// faster or slower (Shift, Ctrl). The speed is told from how far away it is:
// much the same on screen wherever it is
void Viewer::move_selected(float dt, float right, float rise, float ahead, float pace) {
    if (!moving_) {
        if (!can_edit() || !which(moving_which_)) return;
        history_.before(mod_);
        moving_ = true;
    }
    if (size_t(opt_.selected) >= seen_.models.size()) return;
    const nico::Model& m = seen_.models[size_t(opt_.selected)];   // (as the camera sees it: its axes are in that space)
    const nico::View& v = seen_.views[m.view];
    float x[3] = {1, 0, 0}, y[3] = {0, 1, 0}, z[3] = {0, 0, -1};
    if (v.role == nico::View::Role::World || v.role == nico::View::Role::WithWorld) {
        cam_.rotate(up_, y);
        const float away[3] = {y[1] * x[2] - y[2] * x[1], y[2] * x[0] - y[0] * x[2], y[0] * x[1] - y[1] * x[0]};
        memcpy(z, away, sizeof(z));
    } else {
        std::swap(rise, ahead);
    }
    const nico::Bounds b = nico::bounds_of(seen_, m);
    const float distance = std::max(std::sqrt(b.centre[0] * b.centre[0] + b.centre[1] * b.centre[1] + b.centre[2] * b.centre[2]), 1.0f);
    float size = nico::pixel_size(v, layout());
    if (size <= 0) size = 0.0015f;
    const float speed = 300.0f * size * distance * pace * dt;   // 300 window pixels a second
    float step[3], move[3];
    for (int i = 0; i < 3; i++) step[i] = (x[i] * right + y[i] * rise + z[i] * ahead) * speed;
    nico::along_axes(m, step, move);
    mod_.move(moving_which_, move);
    measure();
    scene_dirty_ = panel_dirty_ = true;
}

// The arrows let go: the move is one change, kept
void Viewer::end_move() {
    if (!moving_) return;
    moving_ = false;
    const nico::Model* m = selected();
    const nico::Edit* e = m ? mod_.find(moving_which_) : nullptr;
    if (!m) return edited("Moved");
    const size_t n = copies(m->id);
    std::string what = e && e->moved() ? strf("Model 0x%06X moved %.2f, %.2f, %.2f along its own axes", m->id, e->move[0], e->move[1], e->move[2])
                                       : strf("Model 0x%06X back where the game has it", m->id);
    if (moving_which_.one()) what += ": this copy alone";
    else if (n > 1) what += strf(": all %zu of it in this frame", n);
    edited(what);
}

// A change to the selected model's Transform begins: the Mod can be
// written, C says what it goes to, and the undo has the Mod as it was
bool Viewer::begin_transform(nico::Which& it) {
    if (!can_edit() || !which(it)) return false;
    history_.before(mod_);
    return true;
}

// ...and it is done: one step of the undo, kept, and said
void Viewer::end_transform(const nico::Which& it) {
    if (history_.forget(mod_)) return;   // (a click that changed nothing)
    const nico::Edit* e = mod_.find(it);
    std::string what = strf("Model 0x%06X", it.id);
    if (e && !e->name.empty()) what = e->name + strf(" (0x%06X)", it.id);
    if (!e || (!e->moved() && !e->shaped())) {
        what += " as the game has it";
    } else {
        if (e->moved()) what += strf(": moved %.2f, %.2f, %.2f", e->move[0], e->move[1], e->move[2]);
        if (e->turned()) what += strf("%s turned %.1f°, %.1f°, %.1f°", e->moved() ? "," : ":", e->turn[0], e->turn[1], e->turn[2]);
        if (e->scaled()) what += strf("%s scaled %.2f, %.2f, %.2f", e->moved() || e->turned() ? "," : ":", e->scale[0], e->scale[1], e->scale[2]);
    }
    if (it.one()) what += " (this copy alone)";
    else if (copies(it.id) > 1) what += strf(" (all %zu of it in this frame)", copies(it.id));
    edited(what);
}

// The selected model named: an Entity of the Scene from now on, changed or
// not. No name: just its changes (none: the Mod forgets it)
void Viewer::name_selected(const std::string& name) {
    end_move();
    nico::Which it;
    if (!can_edit() || !which(it)) return;
    const nico::Edit* e = mod_.find(it);
    if ((e ? e->name : std::string()) == name) return;
    history_.before(mod_);
    mod_.name(it, name);
    e = mod_.find(it);
    edited(e && !e->name.empty() ? strf("Model 0x%06X is \"%s\" in the Scene%s", it.id, e->name.c_str(), it.one() ? " (this copy)" : "")
                                 : strf("Model 0x%06X has no name now", it.id));
}

// The window's title: the game, and the snapshot or what the game is doing
void Viewer::set_title() {
    std::string what = live_frame_ ? (playing_ ? "running" : "held") : base_name(capture_path_);
    SetWindowTextA(presenter_.hwnd(), (std::string(APP_NAME) + " - " + game_->name + (what.empty() ? "" : " - " + what)).c_str());
}

// --log-models: where the models of the game's frame in hand are, added to
// the file (a frame the game made while the viewer drew another is not in it)
void Viewer::log_models() {
    if (args_.log_models.empty() || log_failed_) return;
    if (!log_) {
        log_ = fopen(args_.log_models.c_str(), "wb");
        if (!log_) {
            log_failed_ = true;
            return say("The models cannot be written to " + args_.log_models, true);
        }
        const std::string head = nico::model_log_head();
        fwrite(head.data(), 1, head.size(), log_);
        printf("Models of each frame: %s\n", args_.log_models.c_str());
    }
    const std::string text = nico::model_log(base_, args_.log_ids);
    fwrite(text.data(), 1, text.size(), log_);
}

// The newest frame of the running game, if it made one, in the place of the one in hand
void Viewer::take_live_frame() {
    if (!live_) return;
    live_->lighting(lighting());
    live_->whole(whole_ > 0 && !playing_, whole_ > 1);   // (going, the game as it draws it)
    if (!live_->frame(pack_, base_)) return;
    log_models();
    if (!live_seen_) panel_dirty_ = true;
    live_seen_ = true;
    std::vector<nico::Image> images = live_->take_images();
    if (!images.empty()) renderer_.add_images(std::move(images));
    nico::world_up(base_, up_);
    scene_dirty_ = true;
    if (!playing_) panel_dirty_ = true;   // (going, the panel tells nothing of the frame)
    if (!playing_) {   // (held: the game's memory stays as it is)
        objects_ = live_->objects();
        if (object_picked_ >= int(objects_.size())) object_picked_ = -1;
    }
}

// F5: the game starts (the first time), or is held, or goes on. Going, it is
// seen through its own camera and the keyboard is its controls; held, the
// frame it stopped on is the viewer's
void Viewer::play() {
    if (!live_) {
        std::unique_ptr<nico::Live> live = spare_live_ ? std::move(spare_live_) : nico_live(game_);
        if (!live) {
            say(strf("This build cannot run %s: it has no program of that game (docs/LIVE.md)", game_->name), true);
            return;
        }
        live->set_texture_pack(textures_dir_, renderer_.image_slots());
        // What the game keeps goes to a folder of the engine's own inside the
        // game's save folder: the game's own program keeps its settings and records
        CreateDirectoryA("save", nullptr);
        std::string error;
        if (!live->start(full_path(args_.data_dir.empty() ? "data" : args_.data_dir), full_path("save/nico_engine"), error)) {
            report(std::string("Cannot run ") + game_->name + ":\n" + error, true);
            return;
        }
        live_ = std::move(live);
        live_->wide(wide_);
        live_->devices(&devices_);
        live_dir_ = game_dir_;
        printf("%s is running (its own memory in save\\nico_engine)\n", game_->name);
        // (nothing of the snapshot stays on screen while the game gets to its first picture)
        const float w = base_.screen_w, h = base_.screen_h;
        base_.clear();
        base_.screen_w = w, base_.screen_h = h;
    }
    end_move();
    playing_ = !playing_;
    live_->hold(!playing_);
    if (log_) fflush(log_);   // (held: what was written so far can be read)
    if (playing_) {
        live_frame_ = true;
        cam_.reset();
        opt_.selected = -1;
        opt_.solo = -1;
        textures_.clear();
        if (drag_ != Drag::None) presenter_.set_cursor_visible(true);
        drag_ = Drag::None;
        wheel_ = 0;
        status_.clear();
        printf("%s goes on\n", game_->name);
    } else {
        live_->controls(nullptr);
        say(strf("%s held at frame %llu: F5 goes on", game_->name, (unsigned long long)base_.number));
    }
    fflush(stdout);
    set_title();
    scene_dirty_ = panel_dirty_ = true;
}

bool Viewer::open(const std::string& given) {
    const std::string path = full_path(given);
    // Which game it is from: the one whose folder it is in, or the one told
    // with --game, or else the one in hand
    std::string folder = game_folder_of(path);
    if (folder.empty()) folder = args_.game_dir;
    // (a game that runs works in its own folder, and so does the viewer: one game's at a time)
    if (live_ && !folder.empty() && _stricmp(full_path(folder).c_str(), live_dir_.c_str()) != 0) {
        say(strf("%s is running: close the viewer to open another game's snapshot", game_->name), true);
        return false;
    }
    if (folder.empty() && !source_) {
        report("Cannot tell which game " + base_name(path) + " is from: a snapshot does not say.\n"
               "Open it from the game's own out\\snap folder, or give the game's folder with --game.", true);
        return false;
    }
    const nico::Game* was = game_;
    const std::string was_dir = game_dir_;
    if (!folder.empty() && !use_game(folder)) {
        report("There is no game this viewer knows in " + folder + ".\n\n" + usage(), true);
        return false;
    }
    std::string error;
    if (!source_->open(path, error)) {
        report("Cannot open the snapshot: " + error, true);
        // (a snapshot of another game that could not be read: back to the one in hand, whose frame is still shown)
        if (was && (game_ != was || game_dir_ != was_dir) && use_game(was_dir) && !capture_path_.empty()) source_->open(capture_path_, error);
        return false;
    }
    capture_path_ = path;
    live_frame_ = false;   // (the game, if it runs, stays held: F5 goes back to it)
    cam_.reset();
    opt_.selected = -1;
    opt_.solo = -1;
    textures_.clear();
    build_scene();
    set_title();
    size_t drawn = 0, culled = 0;
    for (const nico::View& v : base_.views) drawn += v.opaque.count + v.translucent.count, culled += v.culled.count;
    say(strf("%s: frame %llu, %zu viewports, %zu models, %zu materials, %zu polygons (%zu triangles drawn, %zu culled)",
               base_name(path).c_str(), (unsigned long long)base_.number, base_.views.size(), base_.models.size(),
               base_.materials.size(), base_.polygons, drawn / 3, culled / 3));
    for (size_t i = 0; i < base_.views.size(); i++) {
        const nico::View& v = base_.views[i];
        printf("  viewport %zu: priority %d, %.0fx%.0f at %.0f,%.0f, %u + %u triangles%s\n", i, v.layer, v.w, v.h, v.x, v.y,
               v.opaque.count / 3, v.translucent.count / 3, role_name(v.role));
    }
    fflush(stdout);
    return true;
}

void Viewer::refresh() {
    nico::seen_from(base_, cam_, seen_);
    // (what the Mod hides leaves a trace to click while the frame is looked at; none in the game as it runs)
    opt_.traces = !playing_;
    // (an edit to every copy of the model: all of them lit, the selected one the most)
    opt_.copies = !one_copy_;
    // (the world's far side for the renderer's shadows: not drawn)
    opt_.world_backs = true;
    own_.clear();
    if (mod_on_) nico::apply(mod_, seen_, nico::Hidden::Marked, &own_);
    nico::to_show(seen_, opt_, layout(), shown_);
    // (wire frame is lines alone: nothing is added to them)
    const nico::Extras extras = opt_.mode == nico::Shading::Wire ? nico::Extras{} : extras_;
    if (!(extras == renderer_.extras())) renderer_.set_extras(extras);
    renderer_.show(shown_);
    scene_dirty_ = false;
}

void Viewer::select(const nico::Pick& pick) {
    end_move();
    opt_.selected = -1;
    textures_.clear();
    scene_dirty_ = panel_dirty_ = true;
    if (!pick.hit()) {
        status_.clear();
        return;
    }
    if (pick.model < 0) return say("That polygon belongs to no model", true);
    opt_.selected = pick.model;
    const nico::Model* m = selected();
    if (!m) return;
    measure();
    textures_ = nico::real3d::model_textures(base_, *m);
    for (nico::real3d::TextureUse& t : textures_) t.in_pack = file_exists(textures_dir_ + "/" + nico::real3d::texture_file_name(t.hash));
    say(strf("Model 0x%06X in viewport %u: %u polygons, %zu textures", m->id, m->view, m->polygons, textures_.size()));
    for (const nico::real3d::TextureUse& t : textures_)
        printf("  %s  %dx%d  format %u  at %d,%d  %u triangles%s\n", nico::real3d::texture_file_name(t.hash).c_str(), t.word.w, t.word.h,
               t.word.format, t.word.x, t.word.y, t.triangles, t.in_pack ? "  (in the texture pack)" : "");
    fflush(stdout);
}

// The camera in front of the selected model, turned as it is
void Viewer::focus() {
    const nico::Model* m = selected();
    if (!m) return say("Click a model first", true);
    if (!in_world(*m)) return say("That model is not part of the world: the camera cannot go to it", true);
    take_camera();
    float away = std::max(bounds_.radius * 2.5f, 2.0f);
    for (int i = 0; i < 3; i++) cam_.pos[i] = bounds_.centre[i] + cam_.rot[6 + i] * away;
    scene_dirty_ = panel_dirty_ = true;
}

// All the viewports (the frame's views), then each one that draws anything alone
void Viewer::next_viewport() {
    int n = int(base_.views.size());
    for (int step = 0; step <= n; step++) {
        opt_.solo = opt_.solo + 1 >= n ? -1 : opt_.solo + 1;
        if (opt_.solo < 0) break;
        const nico::View& v = base_.views[size_t(opt_.solo)];
        if (v.opaque.count + v.translucent.count > 0 && opt_.shows(base_, size_t(opt_.solo))) break;
    }
    scene_dirty_ = panel_dirty_ = true;
}

void Viewer::export_textures() {
    if (textures_.empty()) return say("Click a model with textures first", true);
    CreateDirectoryA("out", nullptr);
    CreateDirectoryA(EXPORT_DIR, nullptr);
    int saved = 0;
    for (const nico::real3d::TextureUse& t : textures_)
        saved += png_save(std::string(EXPORT_DIR) + "/" + nico::real3d::texture_file_name(t.hash), t.word.w, t.word.h, t.rgba.data());
    if (saved == int(textures_.size())) say(strf("%d textures saved to %s", saved, EXPORT_DIR));
    else say(strf("Only %d of %zu textures could be saved to %s", saved, textures_.size(), EXPORT_DIR), true);
}

// true: the key was the viewer's (Esc otherwise closes the window, F11 goes
// full screen). Which command a key runs is in viewer/commands.cpp
bool Viewer::key(WPARAM vk, bool repeat) {
    if (menu_.is_open()) return menu_key(vk, repeat);
    const viewer::Command* c = viewer::find(unsigned(vk), GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0, playing_);
    // The game going: the keyboard is the cabinet's (the main loop reads it).
    // The viewer keeps the keys of the commands marked Game (F1, F5 and Esc,
    // which hold the game, the panel, the shot, F7's width, M and T, which are
    // no keys of the cabinet's, and F11's full screen)
    if (playing_) {
        if (!repeat && c && !(c->flags & viewer::Window)) run(c->cmd);
        return vk != VK_F11;
    }
    if (repeat && !(c && (c->flags & viewer::Repeats))) return vk != VK_ESCAPE && vk != VK_F11;
    if (!c || (c->flags & viewer::Window)) return false;
    return run(c->cmd);
}

void Viewer::shot() {
    CreateDirectoryA("out", nullptr);
    std::string path = strf("out/viewer_%llu_%d.bmp", (unsigned long long)base_.number, ++shots_);
    presenter_.capture_next(path);
    if (!playing_) say("Screenshot saved to " + path);
}

// What each command does, whether its key, a menu, a chip or a button runs
// it. true: it was done (false: Esc with nothing selected, which closes the
// window; Q W E without the editor, which fly)
bool Viewer::run(viewer::Cmd cmd) {
    using viewer::Cmd;
    if (playing_) {
        switch (cmd) {
        case Cmd::Options: toggle_menu(); break;
        case Cmd::Play: case Cmd::Hold: play(); break;
        case Cmd::Panel: show_panel_ = !show_panel_, panel_dirty_ = true; break;
        case Cmd::Width: next_width(); break;
        case Cmd::ModOn: mod_on_ = !mod_on_, scene_dirty_ = panel_dirty_ = true; break;
        case Cmd::Pack: toggle_pack(); break;
        case Cmd::Shot: shot(); break;
        default: return false;
        }
        return true;
    }
    switch (cmd) {
    case Cmd::ShadeNormal: opt_.mode = nico::Shading::Normal; break;
    case Cmd::ShadeFlat: opt_.mode = nico::Shading::Flat; break;
    case Cmd::ShadeWire: opt_.mode = nico::Shading::Wire; break;
    case Cmd::Culled: opt_.culled = !opt_.culled; break;
    case Cmd::Hud:
        opt_.overlays = !opt_.overlays;
        if (opt_.solo >= 0 && !opt_.shows(base_, size_t(opt_.solo))) opt_.solo = -1;
        break;
    case Cmd::Backdrop: opt_.behind = !opt_.behind; break;
    case Cmd::Objects: object_marks_ = !object_marks_; break;
    case Cmd::Pack: toggle_pack(); break;
    case Cmd::Viewport: next_viewport(); break;
    case Cmd::Whole:
        whole_ = (whole_ + 1) % 3;
        select(nico::Pick{});   // (the models are others, in another order)
        say(whole_ == 1   ? "The whole of the frame's memory: every model near or far, at its nearest detail (L: and what the game turned off)"
            : whole_ == 2 ? "The whole of the frame's memory, with what the game turned off (L: as the game draws it)"
                          : "As the game draws it from where its camera is");
        if (!playing_ && source_ && (live_frame_ || !capture_path_.empty())) build_scene();
        break;
    case Cmd::ToolSelect: case Cmd::ToolMove: case Cmd::ToolTurn: case Cmd::ToolScale:
        // The editor's tools; flying, the keys are the camera's (poll). Without
        // the editor R is the game's camera, as it always was
        if (!editor_on()) {
            if (cmd != Cmd::ToolScale) return false;
            cam_.reset();
            break;
        }
        if (drag_ == Drag::Look) return true;
        tool_ = cmd == Cmd::ToolSelect ? nico::Tool::Select : cmd == Cmd::ToolMove ? nico::Tool::Move : cmd == Cmd::ToolTurn ? nico::Tool::Turn : nico::Tool::Scale;
        break;
    case Cmd::GameCamera: cam_.reset(); break;
    case Cmd::Wider: widen(1.1f); break;
    case Cmd::Narrower: widen(1 / 1.1f); break;
    case Cmd::Focus: focus(); break;
    case Cmd::SaveTextures: export_textures(); break;
    case Cmd::Open: ask_open_ = true; break;
    case Cmd::ModOn:
        end_move();
        mod_on_ = !mod_on_;
        measure();
        break;
    case Cmd::OneCopy:
        end_move();
        one_copy_ = !one_copy_;
        scene_dirty_ = true;
        say(one_copy_ ? "An edit is to the selected copy alone (C: to every copy of the model)" : "An edit is to every copy of the model (C: to the selected copy alone)");
        break;
    case Cmd::Hide: hide_selected(); break;
    case Cmd::Restore: restore_selected(); break;
    case Cmd::ClearMod: clear_mod(); break;
    case Cmd::Undo: undo(false); break;
    case Cmd::Redo: undo(true); break;
    case Cmd::Options: toggle_menu(); break;
    case Cmd::Play: play(); break;
    case Cmd::Width: next_width(); break;
    case Cmd::Panel: show_panel_ = !show_panel_; break;
    case Cmd::Editor: show_editor_ = !show_editor_; break;
    case Cmd::Shot: shot(); break;
    case Cmd::FullScreen: PostMessageA(presenter_.hwnd(), WM_KEYDOWN, VK_F11, 0); return true;   // (the window's own)
    case Cmd::LetGo:
        if (!selected()) return false;   // nothing to let go of: the window closes
        select(nico::Pick{});
        break;
    default: return false;
    }
    scene_dirty_ = panel_dirty_ = true;
    return true;
}

// A click in the picture selects the model under it; with Ctrl it lets go of
// the selected one, wherever it lands
void Viewer::click(int x, int y, bool let_go) {
    if (playing_ || menu_.is_open() || (show_panel_ && x < panel_w_)) return;
    if (area_[2] >= 1 && (x < area_[0] || y < area_[1] || x >= area_[0] + area_[2] || y >= area_[1] + area_[3])) return;   // (outside the editor's hole)
    // (on one of the gizmo's handles: a drag of it begins, and nothing is picked)
    if (editor_on() && gizmo_hover_ >= 0 && gizmo_held_ < 0) {   // (Ctrl as well: it is for steps)
        end_move();
        if (!begin_transform(gizmo_which_)) return;
        const nico::Edit* e = mod_.find(gizmo_which_);
        gizmo_from_ = e ? *e : nico::Edit{};
        gizmo_start_ = gizmo_;
        gizmo_held_ = gizmo_hover_;
        gizmo_at_[0] = float(x), gizmo_at_[1] = float(y);
        return;
    }
    select(let_go ? nico::Pick{} : nico::pick_at(seen_, opt_, layout(), float(x), float(y)));
}

// How far ahead the camera's centre of interest is (interest_): the selected
// model when the camera is on it (after F), or else whatever is in the middle
// of the picture. false with nothing there (the sky): as far as the last time
bool Viewer::find_interest() {
    const float NEAREST = 0.5f, FARTHEST = 5000.0f;
    if (selected() && in_world(*selected())) {
        float c[3];
        cam_.to_view(bounds_.centre, c);
        if (c[2] < 0 && std::hypot(c[0], c[1]) <= std::max(bounds_.radius, 0.5f)) {
            interest_ = std::clamp(-c[2], NEAREST, FARTHEST);
            return true;
        }
    }
    nico::Options world = opt_;
    world.overlays = false;   // (the HUD's views do not move with the camera)
    nico::Layout lay = layout();
    float x = lay.ox + lay.view_w * lay.scale * lay.px_aspect / 2, y = lay.oy + seen_.screen_h * lay.scale / 2;
    nico::Pick pick = nico::pick_at(seen_, world, lay, x, y);
    if (pick.hit()) interest_ = std::clamp(pick.distance, NEAREST, FARTHEST);
    return pick.hit();
}

// The first move away from the game's camera. The game films some shots (its
// attract sequence) from far away through a long lens, a few degrees wide:
// flown with, it shows next to no perspective (everything turns and slides as
// one flat picture). A normal lens takes its place, and the camera goes
// forward to where that lens shows what was in the middle of the picture as
// large as it was. true when it did (seen_ is then a frame behind)
bool Viewer::take_camera() {
    if (cam_.moved()) return false;
    const nico::View* v = main_view();
    if (!v) return false;
    float across = 0, down = 0;
    nico::view_angles(seen_, *v, layout(), across, down);
    const float LONG = 0.3153f, NORMAL = 0.5206f;   // from top to bottom: under 35 degrees, and 55
    if (down <= 0 || down >= LONG) return false;
    cam_.lens = NORMAL / down;
    if (find_interest()) {
        float nearer = std::max(interest_ / cam_.lens, 0.5f);
        cam_.move(up_, 0, 0, interest_ - nearer);
        interest_ = nearer;
    }
    say(strf("Long lens of the game (%.0f deg) swapped: R undoes", std::atan(down) * 2 * 57.29578f));
    scene_dirty_ = true;
    return true;
}

// The view the camera's own numbers are told from, as the free camera shows it
const nico::View* Viewer::main_view() const {
    int i = nico::main_view(seen_);
    return i < 0 ? nullptr : &seen_.views[size_t(i)];
}

// The size of a pixel of the window at distance 1 from the camera
float Viewer::pixel_size() const {
    const nico::View* v = main_view();
    float size = v ? nico::pixel_size(*v, layout()) : 0.0f;
    return size > 0 ? size : 0.0015f;
}

// A wider or a narrower lens than the game's, between 5 and 140 degrees from
// top to bottom
void Viewer::widen(float by) {
    float across = 0, down = 0;
    if (const nico::View* v = main_view()) nico::view_angles(seen_, *v, layout(), across, down);
    float lens = cam_.lens * by;
    if (down > 0) lens = cam_.lens * std::clamp(down * by, 0.0437f, 2.747f) / down;
    cam_.lens = std::clamp(lens, 0.05f, 20.0f);
}

// F7: the next of the widths the picture may get in a wide window (after one
// --aspect gave that is not among them: the first that is wider)
void Viewer::next_width() {
    const auto* next = &WIDTHS[0];
    for (const auto& w : WIDTHS)
        if (w.aspect > aspect_ + 0.01f) {
            next = &w;
            break;
        }
    set_width(next->aspect);
    keep("widest_picture", int(next - &WIDTHS[0]));
    say(next == &WIDTHS[0] ? std::string("The picture as wide as the game's own screen (4:3)")
                           : strf("The picture up to %s wide, in a window that is", next->name));
}

void Viewer::set_width(float aspect, bool rebuild) {
    if (aspect == aspect_) return;
    aspect_ = aspect;
    renderer_.set_max_aspect(aspect_);
    tell_wide(rebuild);
    scene_dirty_ = panel_dirty_ = true;
}

// The panel's line for it: how wide the picture may get now
std::string Viewer::width_line() const {
    if (aspect_ < WIDTHS[0].aspect + 0.01f) return "F7: picture 4:3, the game's own";
    for (const auto& w : WIDTHS)
        if (std::fabs(w.aspect - aspect_) < 0.01f) return strf("F7: picture up to %s wide", w.name);
    return strf("F7: picture up to %.2f:1 wide", aspect_);   // (one --aspect gave)
}

// How much wider than the game's screen the picture is in the window as it
// is now: the game's adapter is told, which makes what the game draws over
// its whole screen that wide (a fade), and the frame in hand is made again
void Viewer::tell_wide(bool rebuild) {
    const nico::Layout lay = layout();
    const float screen = lay.view_w - 2 * lay.game_x0;
    const float wide = screen > 0 ? std::max(1.0f, lay.view_w / screen) : 1.0f;
    if (std::fabs(wide - wide_) < 1e-4f) return;
    wide_ = wide;
    if (source_) source_->wide(wide_);
    if (live_) live_->wide(wide_);
    if (rebuild && source_ && (live_frame_ || !capture_path_.empty())) build_scene();
}

// The camera. The right button held turns it with the mouse, W A S D move it
// along its own axes and Q E along the world's up. Maya's way too: with Alt,
// the left button orbits, the middle one slides the view and the right one
// goes nearer or farther, as the wheel does
void Viewer::poll(float dt) {
    HWND hwnd = presenter_.hwnd();
    bool focus = GetForegroundWindow() == hwnd;
    auto down = [&](int vk) { return focus && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    POINT p{};
    GetCursorPos(&p);

    // (GetAsyncKeyState tells the buttons as they are on the mouse: the other way round for a left-handed one)
    bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const int buttons[3] = {swapped ? VK_RBUTTON : VK_LBUTTON, VK_MBUTTON, swapped ? VK_LBUTTON : VK_RBUTTON};
    const Drag with_alt[3] = {Drag::Orbit, Drag::Track, Drag::Dolly};
    for (int b = 0; b < 3; b++) {
        bool is_down = down(buttons[b]);
        // (not one that began on one of the editor's panels)
        if (is_down && !was_down_[b] && drag_ == Drag::None && !editor_.wants_mouse()) {
            Drag wanted = down(VK_MENU) ? with_alt[b] : b == 2 ? Drag::Look : Drag::None;
            POINT c = p;
            RECT rc;
            ScreenToClient(hwnd, &c);
            GetClientRect(hwnd, &rc);
            if (area_[2] >= 1) rc = {LONG(area_[0]), LONG(area_[1]), LONG(area_[0] + area_[2]), LONG(area_[1] + area_[3])};   // (the editor's hole)
            if (wanted != Drag::None && PtInRect(&rc, c)) {
                drag_ = wanted;
                drag_button_ = buttons[b];
                drag_anchor_ = p;
                if (!take_camera() && drag_ != Drag::Look) find_interest();
                presenter_.set_cursor_visible(false);
            }
        }
        was_down_[b] = is_down;
    }
    if (drag_ != Drag::None && !down(drag_button_)) {
        drag_ = Drag::None;
        presenter_.set_cursor_visible(true);
    }
    if (drag_ != Drag::None && (p.x != drag_anchor_.x || p.y != drag_anchor_.y)) {
        const float per_pixel = 0.0025f;   // radians
        float dx = float(p.x - drag_anchor_.x), dy = float(p.y - drag_anchor_.y);
        switch (drag_) {
        case Drag::Look: cam_.turn(up_, -dx * per_pixel, -dy * per_pixel); break;
        case Drag::Orbit: cam_.orbit(up_, -dx * per_pixel, -dy * per_pixel, interest_); break;
        case Drag::Track: {   // what is at the centre of interest stays under the pointer
            float size = interest_ * pixel_size();
            cam_.track(-dx * size, dy * size);
            break;
        }
        case Drag::Dolly: {   // to the right or down: nearer, never past the centre of interest
            float nearer = std::clamp(interest_ * std::exp(-(dx + dy) * 0.005f), 0.2f, 5000.0f);
            cam_.move(up_, 0, 0, interest_ - nearer);
            interest_ = nearer;
            break;
        }
        case Drag::None: break;
        }
        SetCursorPos(drag_anchor_.x, drag_anchor_.y);   // (so it never reaches an edge of the screen)
        scene_dirty_ = true;
    }

    if (wheel_ != 0) {
        float notches = wheel_;
        wheel_ = 0;
        if (drag_ == Drag::Look) {   // flying: how fast
            speed_ = std::clamp(speed_ * std::pow(1.25f, notches), 0.5f, 400.0f);
        } else {
            // A part of the way to what is ahead, and no less than a short
            // step: close to a wall it would otherwise never get through
            if (!take_camera()) find_interest();
            float d = interest_, step = d * (1.0f - std::pow(0.85f, notches));
            if (notches > 0) step = std::max(step, 0.25f * notches);
            cam_.move(up_, 0, 0, step);
            interest_ = std::clamp(d - step, 0.5f, 5000.0f);
            scene_dirty_ = true;
        }
        panel_dirty_ = true;
    }

    // (the keys are a field's while one of the editor's is typed in)
    if (editor_.wants_keyboard()) return end_move();
    const float pace = (down(VK_SHIFT) ? 4.0f : 1.0f) * (down(VK_CONTROL) ? 0.25f : 1.0f);
    float right = float(down('D')) - float(down('A')), rise = float(down('E')) - float(down('Q')),
          ahead = float(down('W')) - float(down('S'));
    if (editor_on() && drag_ != Drag::Look) right = rise = ahead = 0;   // (in the editor the keys fly with the right button held: Q W E R are its tools)
    if (right != 0 || rise != 0 || ahead != 0) {
        take_camera();
        float step = speed_ * dt * pace;
        cam_.move(up_, right * step, rise * step, ahead * step);
        scene_dirty_ = true;
    }

    // The selected model, moved (a Mod's edit) for as long as an arrow is down
    right = float(down(VK_RIGHT)) - float(down(VK_LEFT)), rise = float(down(VK_PRIOR)) - float(down(VK_NEXT)),
    ahead = float(down(VK_UP)) - float(down(VK_DOWN));
    const bool keys = right != 0 || rise != 0 || ahead != 0;
    // (a move that cannot begin says why once, not at every picture)
    if (keys && (moving_ || !move_keys_)) move_selected(dt, right, rise, ahead, pace);
    if (!keys) end_move();
    move_keys_ = keys;
}

// Without the editor (its toolkit could not start), the menu in letters in
// the place of the side panel: the pages along the top, the
// page in hand's settings with their values, a line about the chosen one
// and what the keys are
void Viewer::draw_menu() {
    if (client_w_ <= 0 || client_h_ <= 0) return;
    const int font = std::clamp(client_h_ / 44, 13, 22);
    if (!panel_.begin(client_w_, client_h_, font)) return;
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const std::vector<int> rows = menu_.listed();
    const bool own = menu_.own() >= 0;
    // (a page of the game's own: its rows under their headings, and room for a longer line about the chosen one)
    int lines = int(rows.size()) + 9;
    if (own) {
        lines = int(menu_.rows().size()) + 11;
        for (size_t i = 0; i < menu_.rows().size(); i++) lines += i == 0 || menu_.rows()[i].group != menu_.rows()[i - 1].group;
    }
    const int w = std::min(client_w_, 50 * font), h = std::min(client_h_, lines * lh + 2 * pad);
    const int x0 = (client_w_ - w) / 2, y0 = (client_h_ - h) / 2;
    panel_.box(x0, y0, w, h);   // (the picture stays in sight around it: what a switch does to it shows)
    int y = y0 + pad;
    panel_.text(x0 + pad, y, std::string("OPTIONS  ") + game_->name, TITLE);
    y += lh + lh / 2;
    int x = x0 + pad;
    for (size_t i = 0; i < menu_.pages().size(); i++) {
        const std::string name = (int(i) == menu_.page() ? "[ " : "  ") + menu_.pages()[i] + (int(i) == menu_.page() ? " ]" : "  ");
        panel_.text(x, y, name, int(i) == menu_.page() ? TITLE : DIM);
        x += panel_.text_width(name) + font / 2;
    }
    y += lh + lh / 2;
    if (own) {
        draw_own_page(x0, y, w, y0 + h - y, font);
        if (menu_.prompt().on) draw_prompt(x0, y0, w, h, font);
        if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
        return;
    }
    // (a page taller than the window: the rows about the chosen one)
    const int fit = std::max(1, (y0 + h - pad - 5 * lh - y) / lh);
    int first = 0;
    for (size_t i = 0; i < rows.size(); i++)
        if (rows[i] == menu_.chosen()) first = std::clamp(int(i) - fit / 2, 0, std::max(0, int(rows.size()) - fit));
    const nico::Setting* chosen = nullptr;
    for (int i = first; i < int(rows.size()) && i < first + fit; i++) {
        const nico::Setting& s = menu_.settings()[size_t(rows[size_t(i)])];
        const bool is = rows[size_t(i)] == menu_.chosen();
        if (is) chosen = &s;
        const bool listens = is && menu_.listening();
        if (is) panel_.text(x0 + pad, y, ">", TITLE);
        panel_.text(x0 + pad + font, y, s.label, s.fixed ? DIM : is ? TITLE : INK);
        std::string value = listens ? (s.kind == nico::Setting::Kind::Key ? "press a key..." : "press a button or a trigger...") : s.text();
        if (is && !listens && (s.kind == nico::Setting::Kind::Switch || s.kind == nico::Setting::Kind::Choice || s.kind == nico::Setting::Kind::Level))
            value = "<  " + value + "  >";
        panel_.text(x0 + w / 2, y, value, s.fixed ? DIM : listens ? GOOD : is ? TITLE : INK);
        y += lh;
    }
    y = y0 + h - pad - 4 * lh;
    if (!menu_.note().empty()) panel_.text(x0 + pad, y, menu_.note(), WARN);
    else if (chosen && !chosen->hint.empty()) panel_.text(x0 + pad, y, chosen->hint, INK);
    y += lh + lh / 2;
    const bool binds = chosen && (chosen->kind == nico::Setting::Kind::Key || chosen->kind == nico::Setting::Kind::PadInput);
    panel_.text(x0 + pad, y, std::string("Up Down: choose   ") + (binds ? "Enter: give it another" : "Left Right: change") + "   Backspace: as it was at first", DIM);
    y += lh;
    panel_.text(x0 + pad, y, "Q E: page   Esc: close   Pad: cross, A, B back, X as at first, LB RB page", DIM);
    if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
}

// A text in lines no wider than `width` pixels, broken at its spaces
std::vector<std::string> Viewer::wrapped(const std::string& text, int width) {
    std::vector<std::string> out;
    std::string line;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find(' ', at);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(at, end - at);
        at = end + 1;
        if (word.empty()) continue;
        if (!line.empty() && panel_.text_width(line + " " + word) > width) {
            out.push_back(line);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// A bar of `cells` letters for a value from 0 to 1, and one with a mark for a turn from -1 to 1
static std::string bar(float value, int cells) {
    const int full = std::clamp(int(std::lround(value * float(cells))), 0, cells);
    return "[" + std::string(size_t(full), '#') + std::string(size_t(cells - full), '.') + "]";
}
static std::string turn_bar(float value, int cells) {
    std::string out(size_t(cells), '-');
    out[size_t(cells / 2)] = '|';
    out[size_t(std::clamp(int(std::lround((value + 1) * 0.5f * float(cells - 1))), 0, cells - 1))] = 'O';
    return "[" + out + "]";
}

// A page of the menu that the game keeps by itself, from `y0` down to the
// box's end: its rows under their headings, each with its value and what its
// control reads now, the game's line about the chosen one and the keys
void Viewer::draw_own_page(int x0, int y0, int w, int h, int font) {
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const std::vector<nico::Row>& rows = menu_.rows();
    int y = y0;
    if (rows.empty()) {
        panel_.text(x0 + pad, y, "The game has nothing to list here", DIM);
        return;
    }
    // What there is to write, a line each: a heading (-1) or a row
    std::vector<int> lines;
    int chosen_line = 0;
    for (size_t i = 0; i < rows.size(); i++) {
        if (i == 0 || rows[i].group != rows[i - 1].group) lines.push_back(-1 - int(i));
        if (int(i) == menu_.row()) chosen_line = int(lines.size());
        lines.push_back(int(i));
    }
    // (taller than the window: the lines about the chosen one)
    const int fit = std::max(1, (y0 + h - pad - 7 * lh - y) / lh);
    const int first = std::clamp(chosen_line - fit / 2, 0, std::max(0, int(lines.size()) - fit));
    const int meter_w = panel_.text_width(bar(0, 11));
    for (int i = first; i < int(lines.size()) && i < first + fit; i++, y += lh) {
        if (lines[size_t(i)] < 0) {
            panel_.text(x0 + pad, y, rows[size_t(-1 - lines[size_t(i)])].group, DIM);
            continue;
        }
        const nico::Row& r = rows[size_t(lines[size_t(i)])];
        const bool is = lines[size_t(i)] == menu_.row();
        if (is) panel_.text(x0 + pad, y, ">", TITLE);
        panel_.text(x0 + pad + font, y, r.label, is ? TITLE : INK);
        panel_.text(x0 + w * 2 / 5, y, is && r.fill >= 0 ? "<  " + r.value + "  >" : r.value, is ? TITLE : INK);
        std::string meter;
        if (r.meter == nico::Row::Meter::Turn) meter = turn_bar(r.live, 11);
        else if (r.meter == nico::Row::Meter::Travel) meter = bar(r.live, 11);
        else if (r.meter == nico::Row::Meter::Button) meter = r.live > 0.5f ? "[held]" : "";
        else if (r.fill >= 0) meter = bar(r.fill, 11);
        if (!meter.empty()) panel_.text(x0 + w - pad - meter_w, y, meter, r.meter != nico::Row::Meter::None && std::fabs(r.live) > 0.02f ? GOOD : DIM);
    }
    y = y0 + h - pad - 6 * lh;
    if (menu_.row() >= 0) {
        std::vector<std::string> hint = wrapped(rows[size_t(menu_.row())].hint, w - 2 * pad);
        for (size_t i = 0; i < hint.size() && i < 3; i++) panel_.text(x0 + pad, y + int(i) * lh, hint[i], INK);
    }
    y += 3 * lh + lh / 2;
    panel_.text(x0 + pad, y, "Up Down: choose   Enter: set it   Left Right: change   Delete: none", DIM);
    y += lh;
    panel_.text(x0 + pad, y, "Q E: page   Esc: close   Pad: cross, A, B, X none, LB RB   Wheel: hat, paddles", DIM);
}

// The window the game has over its page while it wants something of the
// player: what it is about, what to do, how far it got, and its choices
void Viewer::draw_prompt(int x0, int y0, int w, int h, int font) {
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    const int lh = panel_.line_height() + font / 4, pad = font;
    const nico::Prompt& p = menu_.prompt();
    const int bw = std::min(w - 2 * pad, 44 * font), inner = bw - 2 * pad;
    const std::vector<std::string> hint = wrapped(p.hint, inner), note = wrapped(p.note, inner);
    const bool moves = p.done.empty() && (p.progress > 0 || !p.moving.empty());
    int lines = 5 + int(p.lines.size()) + int(hint.size()) + 3;
    lines += moves ? 2 : 0;
    lines += p.time_left >= 0 ? 1 : 0;
    lines += p.done.empty() ? 0 : 1 + int(note.size());
    const int bh = std::min(h, lines * lh + 2 * pad);
    const int bx = x0 + (w - bw) / 2, by = y0 + (h - bh) / 2;
    panel_.box(bx, by, bw, bh);
    panel_.box(bx, by, bw, bh);   // (twice: the page under it is hardly seen)
    int y = by + pad;
    const int x = bx + pad;
    panel_.text(x, y, p.kicker + (p.steps > 0 ? strf("   step %d of %d", p.step, p.steps) : std::string()), DIM);
    y += lh;
    panel_.text(x, y, p.title, TITLE);
    y += lh + lh / 2;
    panel_.text(x, y, p.action, INK);
    y += lh + lh / 2;
    if (moves) {
        panel_.text(x, y, bar(p.progress, 30), GOOD);
        y += lh;
        panel_.text(x, y, p.moving, DIM);
        y += lh;
    }
    if (p.time_left >= 0) {
        panel_.text(x, y, "time left " + bar(p.time_left, 20), DIM);
        y += lh;
    }
    if (!p.done.empty()) {
        panel_.text(x, y, p.done, GOOD);
        y += lh;
        for (const std::string& l : note) panel_.text(x, y, l, WARN), y += lh;
    }
    for (const std::string& l : p.lines) panel_.text(x, y, l, INK), y += lh;
    for (const std::string& l : hint) panel_.text(x, y, l, DIM), y += lh;
    y = by + bh - pad - 2 * lh - lh / 2;
    int cx = x;
    for (size_t i = 0; i < p.choices.size(); i++) {
        const bool is = int(i) == menu_.choice();
        const std::string name = (is ? "[ " : "  ") + p.choices[i] + (is ? " ]" : "  ");
        panel_.text(cx, y, name, is ? TITLE : DIM);
        cx += panel_.text_width(name) + font / 2;
    }
    y += lh + lh / 2;
    panel_.text(x, y, p.choices.empty() ? "Esc: stop" : p.choices.size() > 1 ? "Left Right: choose   Enter: answer   Esc: stop" : "Enter: answer   Esc: stop", DIM);
}

// Where the picture is drawn: in the hole the editor's panels leave while
// the editor is shown, or else in the whole window. A change is a picture of
// another shape: the game is told how wide, and the frame made again
void Viewer::place_picture() {
    float want[4] = {0, 0, 0, 0};
    if (editor_on() && scene_[2] >= 64 && scene_[3] >= 48)
        for (int i = 0; i < 4; i++) want[i] = std::round(scene_[i]);
    if (memcmp(want, area_, sizeof(want)) == 0) return;
    memcpy(area_, want, sizeof(area_));
    renderer_.set_area(area_[0], area_[1], area_[2], area_[3]);
    scene_dirty_ = panel_dirty_ = true;
    tell_wide();
}

// The editor (F2), over the whole window while the game is held or a
// snapshot is looked at: a bar of menus and the game's buttons along the top,
// a status line along the bottom, and between them the panels docked around
// the picture (Entities left, Inspector right, the Mod's changes and the
// console below). The picture is drawn in the hole they leave (area_), with
// the view's switches over its corners. Where the panels are left is kept
// (NicoViewer-editor.ini); Window > Reset layout puts them back.
// Under the menu (F1) it is drawn as it is and answers nothing
void Viewer::draw_editor() {
    const bool under_menu = menu_.is_open();
    if (under_menu) ImGui::BeginDisabled();
    draw_top_bar();
    draw_status_bar();

    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiID dock = ImHashStr("NicoEditorDock.3");   // (.3: the Objects beside the Frame; .2: the Scene and the Frame, where Entities and Mod changes were)
    if (reset_layout_ || !ImGui::DockBuilderGetNode(dock)) {
        reset_layout_ = false;
        show_scene_ = show_frame_ = show_objects_ = show_inspector_ = show_console_ = true;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock, vp->WorkSize);
        ImGuiID centre = dock;
        const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.19f, nullptr, &centre);
        const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.29f, nullptr, &centre);
        const ImGuiID below = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.22f, nullptr, &centre);
        ImGuiID scene = left;
        const ImGuiID frame = ImGui::DockBuilderSplitNode(scene, ImGuiDir_Down, 0.55f, nullptr, &scene);
        ImGui::DockBuilderDockWindow("Scene", scene);
        ImGui::DockBuilderDockWindow("Frame", frame);
        ImGui::DockBuilderDockWindow("Objects", frame);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Console", below);
        ImGui::DockBuilderFinish(dock);
    }
    ImGui::DockSpaceOverViewport(dock, vp, ImGuiDockNodeFlags_PassthruCentralNode);
    // (the hole: the picture goes there, next time it is drawn)
    if (const ImGuiDockNode* hole = ImGui::DockBuilderGetCentralNode(dock)) {
        scene_[0] = hole->Pos.x, scene_[1] = hole->Pos.y, scene_[2] = hole->Size.x, scene_[3] = hole->Size.y;
    } else {
        scene_[0] = vp->WorkPos.x, scene_[1] = vp->WorkPos.y, scene_[2] = vp->WorkSize.x, scene_[3] = vp->WorkSize.y;
    }

    draw_scene_tools();
    draw_object_marks();
    draw_gizmo();
    if (show_scene_) draw_scene();
    if (show_objects_) draw_objects();   // (before the Frame: the Frame is the tab in front)
    if (show_frame_) draw_frame_models();
    if (show_inspector_) draw_inspector();
    if (show_console_) draw_console();
    if (show_help_) draw_help();
    if (under_menu) ImGui::EndDisabled();
}

// The bar along the top: the menus (each item does what its key does), what
// is in hand and the game's button in the middle, the Mod and its undo at
// the right
void Viewer::draw_top_bar() {
    const Editor::Colors& c = Editor::colors();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, 8});
    ImGui::PushStyleColor(ImGuiCol_Header, c.raised_hover);   // (an open menu: not the selection's blue)
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        return;
    }
    const float h = ImGui::GetFrameHeight(), top = ImGui::GetCursorPosY();
    {   // (the engine's mark and name)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Cube, {at.x + h * 0.45f, at.y + h / 2}, ImGui::GetFontSize() * 1.25f, c.accent);
        ImGui::Dummy({h * 0.9f, h});
        ImGui::SameLine(0, 4);
        ImGui::PushFont(editor_.bold(), 0.0f);
        ImGui::TextUnformatted("Nico Engine");
        ImGui::PopFont();
        ImGui::SameLine(0, 18);
    }
    const bool snapshot = !live_frame_;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Open a snapshot...", viewer::keys(viewer::Cmd::Open))) run(viewer::Cmd::Open);
        if (ImGui::MenuItem("Save the textures", viewer::keys(viewer::Cmd::SaveTextures), false, !textures_.empty())) run(viewer::Cmd::SaveTextures);
        if (ImGui::MenuItem("Save a picture of the window", viewer::keys(viewer::Cmd::Shot))) run(viewer::Cmd::Shot);
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", "Alt+F4")) PostMessageA(presenter_.hwnd(), WM_CLOSE, 0, 0);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", viewer::keys(viewer::Cmd::Undo), false, !mod_bad_)) run(viewer::Cmd::Undo);
        if (ImGui::MenuItem("Redo", viewer::keys(viewer::Cmd::Redo), false, !mod_bad_)) run(viewer::Cmd::Redo);
        ImGui::Separator();
        const bool has = selected() != nullptr;
        if (ImGui::MenuItem("Hide it, or show it again", viewer::keys(viewer::Cmd::Hide), false, has)) run(viewer::Cmd::Hide);
        if (ImGui::MenuItem("As the game has it", viewer::keys(viewer::Cmd::Restore), false, has)) run(viewer::Cmd::Restore);
        if (ImGui::MenuItem("Go to it", viewer::keys(viewer::Cmd::Focus), false, has && in_world(*selected()))) run(viewer::Cmd::Focus);
        if (ImGui::MenuItem("Let go of it", viewer::keys(viewer::Cmd::LetGo), false, has)) run(viewer::Cmd::LetGo);
        ImGui::Separator();
        if (ImGui::MenuItem("Select tool", viewer::keys(viewer::Cmd::ToolSelect), tool_ == nico::Tool::Select)) run(viewer::Cmd::ToolSelect);
        if (ImGui::MenuItem("Move tool", viewer::keys(viewer::Cmd::ToolMove), tool_ == nico::Tool::Move)) run(viewer::Cmd::ToolMove);
        if (ImGui::MenuItem("Rotate tool", viewer::keys(viewer::Cmd::ToolTurn), tool_ == nico::Tool::Turn)) run(viewer::Cmd::ToolTurn);
        if (ImGui::MenuItem("Scale tool", viewer::keys(viewer::Cmd::ToolScale), tool_ == nico::Tool::Scale)) run(viewer::Cmd::ToolScale);
        ImGui::Separator();
        if (ImGui::MenuItem("Edits to this copy alone", viewer::keys(viewer::Cmd::OneCopy), one_copy_)) {
            if (!one_copy_) run(viewer::Cmd::OneCopy);
        }
        if (ImGui::MenuItem("Edits to every copy", viewer::keys(viewer::Cmd::OneCopy), !one_copy_)) {
            if (one_copy_) run(viewer::Cmd::OneCopy);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Mod on", viewer::keys(viewer::Cmd::ModOn), mod_on_)) run(viewer::Cmd::ModOn);
        if (ImGui::MenuItem("Empty the Mod", viewer::keys(viewer::Cmd::ClearMod), false, !mod_.empty())) run(viewer::Cmd::ClearMod);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("As the game draws it", viewer::keys(viewer::Cmd::ShadeNormal), opt_.mode == nico::Shading::Normal)) run(viewer::Cmd::ShadeNormal);
        if (ImGui::MenuItem("No textures", viewer::keys(viewer::Cmd::ShadeFlat), opt_.mode == nico::Shading::Flat)) run(viewer::Cmd::ShadeFlat);
        if (ImGui::MenuItem("Wire frame", viewer::keys(viewer::Cmd::ShadeWire), opt_.mode == nico::Shading::Wire)) run(viewer::Cmd::ShadeWire);
        ImGui::Separator();
        if (ImGui::MenuItem("Culled faces", viewer::keys(viewer::Cmd::Culled), opt_.culled)) run(viewer::Cmd::Culled);
        if (ImGui::MenuItem("HUD", viewer::keys(viewer::Cmd::Hud), opt_.overlays)) run(viewer::Cmd::Hud);
        if (ImGui::MenuItem("2D backdrop", viewer::keys(viewer::Cmd::Backdrop), opt_.behind)) run(viewer::Cmd::Backdrop);
        if (ImGui::MenuItem("Texture pack", viewer::keys(viewer::Cmd::Pack), has_pack_ && !(pack_ == nico::PackUse{}), has_pack_)) run(viewer::Cmd::Pack);
        if (ImGui::MenuItem(opt_.solo < 0 ? "Viewports: all (next alone)" : "Viewports: the next one", viewer::keys(viewer::Cmd::Viewport))) run(viewer::Cmd::Viewport);
        if (ImGui::MenuItem(whole_ == 0 ? "The whole course (all of the memory)" : whole_ == 1 ? "The whole course, and what the game turned off" : "As the game draws it", viewer::keys(viewer::Cmd::Whole),
                            whole_ > 0))
            run(viewer::Cmd::Whole);
        if (ImGui::MenuItem("The game's objects", viewer::keys(viewer::Cmd::Objects), object_marks_)) run(viewer::Cmd::Objects);
        ImGui::Separator();
        if (ImGui::MenuItem("The game's camera", viewer::keys(viewer::Cmd::GameCamera), !cam_.moved())) run(viewer::Cmd::GameCamera);
        if (ImGui::MenuItem("Wider lens", viewer::keys(viewer::Cmd::Wider))) run(viewer::Cmd::Wider);
        if (ImGui::MenuItem("Narrower lens", viewer::keys(viewer::Cmd::Narrower))) run(viewer::Cmd::Narrower);
        std::string width = width_line().substr(4);   // ("F7: " off)
        if (!width.empty()) width[0] = char(toupper((unsigned char)width[0]));
        if (ImGui::MenuItem(width.c_str(), viewer::keys(viewer::Cmd::Width))) run(viewer::Cmd::Width);
        if (ImGui::MenuItem("Full screen", viewer::keys(viewer::Cmd::FullScreen))) run(viewer::Cmd::FullScreen);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Game")) {
        const bool can_run = live_ || nico_can_run(game_);
        if (ImGui::MenuItem(live_ ? (live_frame_ ? "Go on" : "Back to the game") : "Run the game", viewer::keys(viewer::Cmd::Play), false, can_run)) run(viewer::Cmd::Play);
        if (ImGui::MenuItem("Options...", viewer::keys(viewer::Cmd::Options))) run(viewer::Cmd::Options);
        ImGui::Separator();
        if (ImGui::MenuItem("Write a report of this frame", nullptr, false, live_ && !playing_ && live_seen_)) write_report();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Window")) {
        ImGui::MenuItem("Scene", nullptr, &show_scene_);
        ImGui::MenuItem("Frame", nullptr, &show_frame_);
        ImGui::MenuItem("Objects", nullptr, &show_objects_);
        ImGui::MenuItem("Inspector", nullptr, &show_inspector_);
        ImGui::MenuItem("Console", nullptr, &show_console_);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset layout")) reset_layout_ = true;
        if (ImGui::MenuItem("Hide the editor", viewer::keys(viewer::Cmd::Editor))) run(viewer::Cmd::Editor);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        ImGui::MenuItem("Keys and mouse", nullptr, &show_help_);
        ImGui::EndMenu();
    }

    // In the middle: what is in hand, and the game's button
    const std::string what = strf("%s  ·  %s", game_->name,
                                  snapshot ? base_name(capture_path_).c_str() : strf("held at frame %llu", (unsigned long long)base_.number).c_str());
    const bool can_run = live_ || nico_can_run(game_);
    const char* play_name = live_ ? (live_frame_ ? "Go on" : "Back to the game") : "Play";
    const float what_w = ImGui::CalcTextSize(what.c_str()).x + h * 0.9f;
    const float play_w = ImGui::GetFontSize() + ImGui::CalcTextSize(play_name).x + h * 0.9f;
    const float middle = std::max(ImGui::GetCursorPosX() + 16, (ImGui::GetWindowWidth() - what_w - play_w - 10) / 2);
    ImGui::SetCursorPosX(middle);
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float pill_h = h - 10;
        draw->AddRectFilled({at.x, at.y + 5}, {at.x + what_w, at.y + 5 + pill_h}, c.raised, pill_h / 2);
        draw->AddRect({at.x, at.y + 5}, {at.x + what_w, at.y + 5 + pill_h}, c.line, pill_h / 2);
        draw->AddCircleFilled({at.x + pill_h * 0.55f, at.y + h / 2}, 4, snapshot ? c.dim : c.accent);
        draw->AddText({at.x + pill_h, at.y + (h - ImGui::GetFontSize()) / 2}, c.text, what.c_str());
        ImGui::Dummy({what_w, h});
    }
    ImGui::SameLine(0, 10);
    ImGui::BeginDisabled(!can_run);
    {
        ImGui::SetCursorPosY(top + 5);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, (h - 10 - ImGui::GetFontSize()) / 2});
        if (ui::icon_button("##play", ui::Icon::Play, live_ ? "F5: the game goes on from this frame" : "F5: run the game in the engine", play_name, c.accent, c.accent_ink))
            run(viewer::Cmd::Play);
        ImGui::PopStyleVar();
    }
    ImGui::EndDisabled();

    // At the right: the Mod, its undo and redo, the options
    const std::string mod = mod_bad_ ? "Mod: cannot be read" : mod_.empty() ? "Mod: no changes" : strf("Mod  ·  %zu changes%s", mod_.edits().size(), mod_on_ ? "" : " (off)");
    const float mod_w = ImGui::CalcTextSize(mod.c_str()).x + 20;
    const float right = ImGui::GetWindowWidth() - mod_w - 3 * h - 18;
    if (right > ImGui::GetCursorPosX() + 12) {
        ImGui::SameLine(right);
        ImGui::SetCursorPosY(top);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const bool warm = !mod_.empty() && mod_on_;
        if (ImGui::InvisibleButton("##mod", {mod_w, h})) run(viewer::Cmd::ModOn);
        ImGui::SetItemTooltip("M: the Mod on or off (off: the frame as the game makes it)");
        draw->AddRectFilled({at.x, at.y + 6}, {at.x + mod_w, at.y + h - 6}, warm ? IM_COL32(0x2A, 0x24, 0x18, 255) : c.raised, 6);
        draw->AddText({at.x + 10, at.y + (h - ImGui::GetFontSize()) / 2}, mod_bad_ ? IM_COL32(0xFF, 0x70, 0x60, 255) : warm ? IM_COL32(0xF2, 0xC7, 0x7A, 255) : c.dim, mod.c_str());
        ImGui::SameLine(0, 6);
        if (ui::icon_button("##undo", ui::Icon::Undo, "Undo (Ctrl+Z)")) run(viewer::Cmd::Undo);
        ImGui::SameLine(0, 0);
        if (ui::icon_button("##redo", ui::Icon::Redo, "Redo (Ctrl+Y)")) run(viewer::Cmd::Redo);
        ImGui::SameLine(0, 0);
        if (ui::icon_button("##options", ui::Icon::Gear, "Options (F1): the picture, the sound, the controls")) run(viewer::Cmd::Options);
    }
    ImGui::EndMainMenuBar();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// The line along the bottom: what is going on, the last thing said, where
// the Mod is kept, the pads, how fast the pictures come
void Viewer::draw_status_bar() {
    const Editor::Colors& c = Editor::colors();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {12, 4});
    const bool open = ImGui::BeginViewportSideBar("##status", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), flags);
    ImGui::PopStyleVar();
    if (open && ImGui::BeginMenuBar()) {
        ImGui::PushFont(nullptr, ui::em(0.85f));
        const ImVec4 dim = ImGui::ColorConvertU32ToFloat4(c.dim);
        ImGui::TextColored(dim, "%s", live_frame_ ? "The game is held  ·  F5 goes on" : "A snapshot  ·  O opens another");
        if (!status_.empty()) {
            ImGui::SameLine(0, 24);
            ImGui::TextColored(status_warning_ ? ImVec4(1.0f, 0.44f, 0.38f, 1.0f) : ImVec4(0.47f, 0.85f, 0.56f, 1.0f), "%s", status_.c_str());
        }
        std::string right = mod_path_.empty() ? std::string() : "Mod kept in " + mod_path_;
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (devices_.pad(i).connected) right += strf("   ·   Pad %d", i + 1);
        right += strf("   ·   %.0f fps", fps_);
        const float w = ImGui::CalcTextSize(right.c_str()).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 24, ImGui::GetWindowWidth() - w - 14));
        ImGui::TextColored(dim, "%s", right.c_str());
        ImGui::PopFont();
        ImGui::EndMenuBar();
    }
    ImGui::End();
}

// Over the picture's corners: how it is drawn and what of it is shown at the
// top left, the camera at the top right, the mouse's ways at the bottom
void Viewer::draw_scene_tools() {
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    if (w < 320 || h < 200) return;
    const Editor::Colors& c = Editor::colors();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoMove;
    const float m = 10;
    auto corner = [&](const char* name, float px, float py, float ax, float ay) {
        ImGui::SetNextWindowPos({px, py}, ImGuiCond_Always, {ax, ay});
        ImGui::SetNextWindowBgAlpha(0.86f);
        return ImGui::Begin(name, nullptr, flags);
    };
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 6});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bar);

    float below_view = y + m;
    if (corner("##view", x + m, y + m, 0, 0)) {
        static const char* const modes[] = {"As the game", "No textures", "Wire frame"};
        int mode = opt_.mode == nico::Shading::Normal ? 0 : opt_.mode == nico::Shading::Flat ? 1 : 2;
        if (ui::segmented("shading", modes, 3, &mode)) run(mode == 0 ? viewer::Cmd::ShadeNormal : mode == 1 ? viewer::Cmd::ShadeFlat : viewer::Cmd::ShadeWire);
        ImGui::SetItemTooltip("1 2 3");
        ImGui::SameLine(0, 10);
        if (ui::chip("Culled faces", opt_.culled, "B: the faces the game leaves out, in red")) run(viewer::Cmd::Culled);
        ImGui::SameLine(0, 6);
        if (ui::chip("HUD", opt_.overlays, "H")) run(viewer::Cmd::Hud);
        ImGui::SameLine(0, 6);
        if (ui::chip("2D backdrop", opt_.behind, "K")) run(viewer::Cmd::Backdrop);
        if (has_pack_) {
            ImGui::SameLine(0, 6);
            if (ui::chip("HD pack", !(pack_ == nico::PackUse{}), "T: the pack's textures, sharp letters and HUD")) run(viewer::Cmd::Pack);
        }
        ImGui::SameLine(0, 6);
        if (ui::chip(whole_ == 2 ? "Whole + off" : "Whole course", whole_ > 0,
                     "L: every model the frame's memory holds, near or far; again: what the game turned off too"))
            run(viewer::Cmd::Whole);
        ImGui::SameLine(0, 6);
        if (ui::chip(opt_.solo < 0 ? "Viewports: all" : strf("Viewport %d alone", opt_.solo).c_str(), opt_.solo >= 0, "V: all, then each one alone")) run(viewer::Cmd::Viewport);
        below_view = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() + 6;
    }
    ImGui::End();
    // (the tools, under it: what a drag on the selected model does)
    if (corner("##tools", x + m, below_view, 0, 0)) {
        static const char* const tools[] = {"Select", "Move", "Rotate", "Scale"};
        int tool = int(tool_);
        if (ui::segmented("tool", tools, 4, &tool)) run(tool == 0 ? viewer::Cmd::ToolSelect : tool == 1 ? viewer::Cmd::ToolMove : tool == 2 ? viewer::Cmd::ToolTurn : viewer::Cmd::ToolScale);
        ImGui::SetItemTooltip("Q W E R: the gizmo on the selected model");
    }
    ImGui::End();

    std::string camera = cam_.moved() ? strf("Free camera  ·  %.0f m/s", speed_) : "The game's camera";
    if (const nico::View* v = main_view()) {
        float across, down;
        nico::view_angles(seen_, *v, layout(), across, down);
        camera += strf("  ·  %.0f°", std::atan(down) * 2 * 57.29578f);
    }
    if (corner("##camera", x + w - m, y + m, 1, 0)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.mid), "%s", camera.c_str());
        if (cam_.moved()) {
            ImGui::SameLine();
            if (ui::icon_button("##reset_camera", ui::Icon::Camera, "R: back to the game's camera")) run(viewer::Cmd::ToolScale);
        }
    }
    ImGui::End();

    ImGui::PushFont(nullptr, ui::em(0.85f));
    if (corner("##mouse", x + m, y + h - m, 0, 1)) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.mid), "Right button + W A S D: fly   ·   Alt + buttons: orbit, pan, zoom");
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), selected() ? "Drag the gizmo (W move, E rotate, R scale)   ·   Del: hide it   ·   F: go to it"
                                                                              : "Click a model to select it   ·   Wheel: nearer, farther");
    }
    ImGui::End();
    if (corner("##counts", x + w - m, y + h - m, 1, 1)) {
        ImGui::PushFont(editor_.mono(), 0.0f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), "%zu polygons  ·  %zu models", base_.polygons, base_.models.size());
        ImGui::PopFont();
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

// Every model of the frame, by its viewport (with its name in the Scene,
// when it has one); a click selects it (as a click on it in the picture),
// and one selected in the picture is gone to here
void Viewer::draw_frame_models() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Frame", &show_frame_)) return ImGui::End();
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by id (hex)", entity_filter_, sizeof(entity_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    const std::vector<nico::EntityGroup> groups = nico::entity_groups(base_, entity_filter_);
    size_t listed = 0;
    for (const nico::EntityGroup& g : groups) listed += g.models.size();
    ImGui::PushFont(nullptr, ui::em(0.85f));
    if (listed == base_.models.size()) ImGui::TextDisabled("%zu models in %zu viewports", listed, groups.size());
    else ImGui::TextDisabled("%zu of %zu models, in %zu viewports", listed, base_.models.size(), groups.size());
    ImGui::PopFont();
    // (the selection changed in the picture: its viewport opens and the list goes to it)
    const int go_to = opt_.selected != listed_ ? opt_.selected : -1;
    listed_ = opt_.selected;
    if (ImGui::BeginChild("models")) {
        const float row_h = ImGui::GetTextLineHeight() + 8;
        for (const nico::EntityGroup& g : groups) {
            const nico::View& v = base_.views[g.view];
            const char* role = v.role == nico::View::Role::World       ? "world"
                               : v.role == nico::View::Role::WithWorld ? "with the world"
                               : v.role == nico::View::Role::Backdrop  ? "far away"
                                                                       : "HUD";
            bool here = false;
            for (uint32_t i : g.models) here |= int(i) == go_to;
            if (here) ImGui::SetNextItemOpen(true);
            else ImGui::SetNextItemOpen(v.role == nico::View::Role::World, ImGuiCond_Once);
            ImGui::PushID(int(g.view));
            ImGui::PushFont(editor_.bold(), 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
            const bool open = ImGui::TreeNodeEx("view", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding, "Viewport %u  ·  %s", g.view, role);
            ImGui::PopStyleColor();
            ImGui::PopFont();
            {   // (how many, at the right end of the line)
                const std::string n = strf("%zu", g.models.size());
                const ImVec2 end = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddText({end.x - ImGui::CalcTextSize(n.c_str()).x - 8, ImGui::GetItemRectMin().y + ImGui::GetStyle().FramePadding.y},
                                                    c.dim, n.c_str());
            }
            if (open) {
                ImGuiListClipper clipper;
                clipper.Begin(int(g.models.size()), row_h + 2);
                int at = -1;
                for (size_t k = 0; k < g.models.size(); k++)
                    if (int(g.models[k]) == go_to) at = int(k);
                if (at >= 0) clipper.IncludeItemByIndex(at);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2});
                ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0, 0.5f});
                while (clipper.Step()) {
                    for (int k = clipper.DisplayStart; k < clipper.DisplayEnd; k++) {
                        const uint32_t i = g.models[size_t(k)];
                        const nico::Model& m = base_.models[i];
                        const bool hidden = mod_on_ && i < seen_.models.size() && seen_.models[i].hidden;
                        const bool is = opt_.selected == int(i);
                        ImGui::PushID(int(i));
                        if (ImGui::Selectable("##row", is, ImGuiSelectableFlags_None, {0, row_h})) {
                            nico::Pick pick;
                            pick.view = int(m.view);
                            pick.model = int(i);
                            select(pick);
                            listed_ = opt_.selected;   // (picked here: no need to go to it)
                        }
                        if (int(i) == go_to) ImGui::SetScrollHereY(0.3f);
                        // The row drawn over it: a mark, the id in even letters, polygons at the right
                        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                        ImDrawList* draw = ImGui::GetWindowDrawList();
                        const ImU32 ink = is ? IM_COL32_WHITE : hidden ? IM_COL32(0x7C, 0x83, 0x8E, 255) : c.mid;
                        const float fs = ImGui::GetFontSize();
                        ui::icon(draw, ui::Icon::Cube, {a.x + 10 + fs * 0.4f, (a.y + b.y) / 2}, fs * 0.85f, ink);
                        // (its name in the Scene: this copy's, or every copy's)
                        std::string named;
                        if (i < own_.size() && own_[i] >= 0 && size_t(own_[i]) < mod_.edits().size()) named = mod_.edits()[size_t(own_[i])].name;
                        if (const nico::Edit* all = named.empty() ? mod_.find(m.id) : nullptr) named = all->name;
                        const bool plain = named.empty();
                        if (plain) ImGui::PushFont(editor_.mono(), 0.0f);
                        const std::string name = plain ? nico::entity_name(m) : named;
                        const float tx = a.x + 18 + fs, ty = (a.y + b.y - ImGui::GetFontSize()) / 2;
                        draw->AddText({tx, ty}, ink, name.c_str());
                        const float tw = ImGui::CalcTextSize(name.c_str()).x;
                        if (hidden) draw->AddLine({tx, (a.y + b.y) / 2}, {tx + tw, (a.y + b.y) / 2}, ink);
                        if (plain) ImGui::PopFont();
                        else {   // (and its id after it, dim)
                            ImGui::PushFont(editor_.mono(), ui::em(0.85f));
                            draw->AddText({tx + tw + 8, (a.y + b.y - ImGui::GetFontSize()) / 2}, c.dim, nico::entity_name(m).c_str());
                            ImGui::PopFont();
                        }
                        const std::string note = hidden ? std::string("hidden") : strf("%u pol.", m.polygons);
                        ImGui::PushFont(nullptr, ui::em(0.85f));
                        draw->AddText({b.x - ImGui::CalcTextSize(note.c_str()).x - 8, (a.y + b.y - ImGui::GetFontSize()) / 2}, is ? IM_COL32(255, 255, 255, 200) : c.dim,
                                      note.c_str());
                        ImGui::PopFont();
                        ImGui::PopID();
                    }
                }
                ImGui::PopStyleVar(2);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

// What the running game has placed in its world by itself, from a table of
// its own (Sega Rally 2's course objects: spectators, cameramen, cones,
// signs...), as its memory has it in the frame held: what it is, the point of
// the track it goes with, where it is in the game's own numbers, and whether
// it is in the scene now (the game puts one there only near its camera)
void Viewer::draw_objects() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Objects", &show_objects_)) return ImGui::End();
    if (!live_ || !live_seen_) {
        ImGui::TextWrapped("The objects a game places by itself are read from its memory: run the game (F5) and hold it.");
        return ImGui::End();
    }
    if (playing_) {
        ImGui::TextDisabled("Read again when the game is held (F5).");
    }
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by kind", objects_filter_, sizeof(objects_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    auto lower = [](std::string t) {
        for (char& ch : t) ch = char(tolower((unsigned char)ch));
        return t;
    };
    const std::string want = lower(objects_filter_);
    std::vector<size_t> rows;
    size_t shown = 0;
    std::set<std::string> kinds;
    for (size_t i = 0; i < objects_.size(); i++) {
        kinds.insert(objects_[i].kind);
        if (!want.empty() && lower(objects_[i].kind).find(want) == std::string::npos) continue;
        rows.push_back(i);
        shown += objects_[i].shown;
    }
    ImGui::PushFont(nullptr, ui::em(0.85f));
    if (objects_.empty()) ImGui::TextDisabled("None: the game has placed nothing, or keeps no table the engine reads");
    else if (rows.size() == objects_.size()) ImGui::TextDisabled("%zu objects of %zu kinds, %zu in the scene now", rows.size(), kinds.size(), shown);
    else ImGui::TextDisabled("%zu of %zu objects, %zu in the scene now", rows.size(), objects_.size(), shown);
    ImGui::PopFont();
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit |
                                  ImGuiTableFlags_BordersInnerV;
    if (!rows.empty() && ImGui::BeginTable("objects", 7, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#");
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Track");
        ImGui::TableSetupColumn("X");
        ImGui::TableSetupColumn("Y");
        ImGui::TableSetupColumn("Z");
        ImGui::TableSetupColumn("Now");
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(int(rows.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++) {
                const size_t i = rows[size_t(r)];
                const nico::WorldObject& p = objects_[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(int(i));
                if (ImGui::Selectable("##pick", object_picked_ == int(i), ImGuiSelectableFlags_SpanAllColumns))
                    object_picked_ = object_picked_ == int(i) ? -1 : int(i);
                ImGui::PopID();
                ImGui::SameLine(0, 0);
                ImGui::TextDisabled("%zu", i);
                ImGui::TableNextColumn();
                ImGui::PushFont(editor_.mono(), 0.0f);
                ImGui::TextUnformatted(p.kind.c_str());
                ImGui::PopFont();
                ImGui::TableNextColumn();
                if (p.track < 0) ImGui::TextDisabled("always");
                else ImGui::Text("%d", p.track);
                for (float v : p.place) {
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f", v);
                }
                ImGui::TableNextColumn();
                if (p.off) ImGui::TextDisabled("not drawn");
                else if (p.shown) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.accent), "in scene");
                else ImGui::TextDisabled("away");
            }
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

// Game > Write a report of this frame: what the running game's frame held
// was made from (nico::Live::report: its tables, its scene graph) and where
// its models are (model_log.h), to reports/<game>_<frame>.txt beside the
// program, for finding out how the game lays out its world
void Viewer::write_report() {
    if (!live_ || playing_) return;
    std::string text = live_->report();
    if (text.empty()) return say(strf("%s has nothing to report", game_->name), true);
    text += "\n" + nico::model_log_head() + nico::model_log(base_, {});
    const std::string folder = exe_folder() + "reports";
    CreateDirectoryA(folder.c_str(), nullptr);
    const std::string path = folder + "\\" + game_->id + "_" + std::to_string(base_.number) + ".txt";
    FILE* f = fopen(path.c_str(), "wb");
    const bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f) fclose(f);
    if (!ok) return say("The report cannot be written to " + path, true);
    say(strf("Report of frame %llu written to %s (%zu KB)", (unsigned long long)base_.number, path.c_str(), text.size() / 1024));
}

// The selected model as an Entity: its name (one typed puts it in the
// Scene), where its edits go (this copy or every one), and its Components:
// Transform (moved, rotated, scaled: dragged or typed), Visible, and Model
// (what it is, where it is in the frame, its textures with pictures)
void Viewer::draw_inspector() {
    const Editor::Colors& c = Editor::colors();
    if (name_focus_) ImGui::SetNextWindowFocus();   // (its tab to the front: the name field takes the keys)
    if (!ImGui::Begin("Inspector", &show_inspector_)) return ImGui::End();
    const nico::Model* m = selected();
    if (!m) {
        field_moving_ = naming_ = name_focus_ = false;
        ImGui::Spacing();
        ImGui::TextDisabled("Nothing selected");
        ImGui::TextWrapped("Click a model in the picture, or one in the Scene or the Frame, to see what it is and change it.");
        return ImGui::End();
    }
    const nico::View& v = base_.views[m->view];
    const size_t n = copies(m->id);
    // The edit the fields show: the one being made, or else the one C says
    // a new change goes to
    const nico::Edit* e = field_moving_ ? mod_.find(field_which_) : one_copy_ ? own_edit() : mod_.find(nico::Which(m->id));

    ui::caption("Entity");
    if (!naming_) snprintf(name_, sizeof(name_), "%s", e ? e->name.c_str() : "");
    ImGui::PushFont(editor_.bold(), ui::em(1.15f));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (name_focus_) ImGui::SetKeyboardFocusHere(), name_focus_ = false;
    // (a field at rest, framed: it is there to be typed in; typed in, framed
    // in the accent, with a line under it, so it is plain that the keys go
    // to it)
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, naming_ ? c.accent : c.line);
    ImGui::InputTextWithHint("##name", "Name it", name_, sizeof(name_));
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    naming_ = ImGui::IsItemActive();
    const bool named = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::PopFont();
    ImGui::SetItemTooltip("A name puts it in the Scene, changed or not (Enter keeps it)");
    if (named) name_selected(name_), scene_dirty_ = panel_dirty_ = true;
    if (naming_) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.accent), "Type its name: Enter keeps it, Esc leaves it as it was");
    ImGui::PushFont(editor_.mono(), 0.0f);
    ImGui::TextUnformatted(nico::entity_name(*m).c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    ui::pill(m->id < 0x100000 ? "polygon RAM" : "VROM", c.raised, c.mid);
    ImGui::SameLine();
    ImGui::TextDisabled("%u polygons  ·  %zu in the frame", m->polygons, n);
    ImGui::Spacing();
    {
        const std::string every = n > 1 ? strf("Every copy (%zu)", n) : "Every copy";
        const char* const scopes[] = {"This copy", every.c_str()};
        int scope = one_copy_ ? 0 : 1;
        if (ui::segmented("scope", scopes, 2, &scope, ImGui::GetContentRegionAvail().x, c.select, IM_COL32_WHITE) && (scope == 0) != one_copy_) run(viewer::Cmd::OneCopy);
        ImGui::SetItemTooltip("C: what an edit is to");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::heading(editor_.bold(), "Transform", "Reset")) restore_selected(), scene_dirty_ = panel_dirty_ = true;
    draw_transform(e);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    bool hidden = false;
    for (const nico::Edit* any : {own_edit(), mod_.find(nico::Which(m->id))}) hidden |= any && any->hidden;
    bool visible = !hidden;
    ImGui::PushFont(editor_.bold(), 0.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Visible");
    ImGui::PopFont();
    ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 2.25f);
    if (ui::toggle("##visible", &visible)) hide_selected(), scene_dirty_ = panel_dirty_ = true;
    ImGui::SetItemTooltip("Del: hidden, nothing of it drawn (its red lines can still be clicked)");
    if (!mod_on_) ImGui::TextColored({1.0f, 0.45f, 0.38f, 1.0f}, "The Mod is off (M): the frame as the game makes it");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ui::heading(editor_.bold(), "Model");
    ImGui::TextDisabled("As the game has it: %.1f m across", bounds_.radius * 2);
    if (ImGui::BeginTable("where", 2, ImGuiTableFlags_SizingStretchSame)) {
        auto row = [&](const char* name, const std::string& value, bool mono = false) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            if (mono) ImGui::PushFont(editor_.mono(), 0.0f);
            ImGui::TextUnformatted(value.c_str());
            if (mono) ImGui::PopFont();
        };
        const char* role = v.role == nico::View::Role::World       ? "world"
                           : v.role == nico::View::Role::WithWorld ? "with the world"
                           : v.role == nico::View::Role::Backdrop  ? "far away"
                                                                   : "HUD";
        row("Viewport", strf("%u  ·  %s", m->view, role));
        row("Priority", strf("%d", v.layer));
        row("Vertices", strf("%u", bounds_.vertices));
        row("Instance", strf("%08X", m->key), true);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::heading(editor_.bold(), textures_.empty() ? "No textures" : strf("Textures (%zu)", textures_.size()).c_str(),
                    textures_.empty() ? nullptr : "Save them"))
        export_textures();
    // Their pictures, made again when the selection's textures are others
    bool same = thumbs_of_.size() == textures_.size();
    for (size_t i = 0; same && i < textures_.size(); i++) same = thumbs_of_[i] == textures_[i].hash;
    if (!same) {
        editor_.drop_pictures();
        thumbs_.clear();
        thumbs_of_.clear();
        for (const nico::real3d::TextureUse& t : textures_) {
            thumbs_.push_back(thumbs_.size() < 64 ? editor_.picture(t.rgba.data(), t.word.w, t.word.h) : ImTextureRef());
            thumbs_of_.push_back(t.hash);
        }
    }
    const float thumb = ImGui::GetFontSize() * 3.2f;
    for (size_t i = 0; i < textures_.size(); i++) {
        const nico::real3d::TextureUse& t = textures_[i];
        ImGui::PushID(int(i));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float card_w = ImGui::GetContentRegionAvail().x, pad = 8, card_h = thumb + 2 * pad;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(at, {at.x + card_w, at.y + card_h}, c.field, 8);
        draw->AddRect(at, {at.x + card_w, at.y + card_h}, c.line, 8);
        {   // (its picture, its shape kept, over squares that show what is see-through)
            const ImVec2 p{at.x + pad, at.y + pad};
            const float cell = thumb / 6;
            for (int yy = 0; yy < 6; yy++)
                for (int xx = 0; xx < 6; xx++)
                    draw->AddRectFilled({p.x + float(xx) * cell, p.y + float(yy) * cell}, {p.x + float(xx + 1) * cell, p.y + float(yy + 1) * cell},
                                        (xx + yy) & 1 ? IM_COL32(0x60, 0x60, 0x60, 255) : IM_COL32(0x90, 0x90, 0x90, 255));
            const float tw = float(std::max(1, int(t.word.w))), th = float(std::max(1, int(t.word.h)));
            const float dw = tw >= th ? thumb : thumb * tw / th, dh = th >= tw ? thumb : thumb * th / tw;
            const ImVec2 q{p.x + (thumb - dw) / 2, p.y + (thumb - dh) / 2};
            if (i < thumbs_.size() && thumbs_[i]._TexData) draw->AddImage(thumbs_[i], q, {q.x + dw, q.y + dh});
            draw->AddRect(p, {p.x + thumb, p.y + thumb}, c.line, 4);
        }
        const float tx = at.x + 2 * pad + thumb;
        ImGui::SetCursorScreenPos({tx, at.y + pad - 2});
        ImGui::BeginGroup();
        ImGui::PushFont(editor_.mono(), ui::em(0.9f));
        ImGui::TextUnformatted(nico::real3d::texture_file_name(t.hash).c_str());
        ImGui::PopFont();
        ImGui::PushFont(nullptr, ui::em(0.85f));
        ImGui::TextDisabled("%d × %d  ·  format %u  ·  %u triangles", t.word.w, t.word.h, t.word.format, t.triangles);
        if (t.in_pack) ui::pill("in the pack", IM_COL32(0x1F, 0x33, 0x26, 255), IM_COL32(0x78, 0xD8, 0x90, 255));
        ImGui::PopFont();
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({card_w, card_h});
        ImGui::PopID();
    }

    ImGui::Spacing();
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
    ImGui::BeginDisabled(!in_world(*m));
    if (ImGui::Button("Go to it (F)", {half, 0})) focus();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("As the game has it", {half, 0})) restore_selected(), scene_dirty_ = panel_dirty_ = true;
    ImGui::End();
}

// The Transform's fields: where it is moved to (along the model's axes as
// the game has them), rotated and scaled (about its own). A drag, or what is
// typed, is one change
void Viewer::draw_transform(const nico::Edit* e) {
    nico::Edit now = e ? *e : nico::Edit{};
    struct Row {
        const char* name;
        float* values;
        float speed;
        const char* format;
        const char* tip;
    };
    const Row rows[3] = {{"Position", now.move, 0.01f, "%.2f", "Metres along the model's %s axis as the game has it: drag, or double-click to type"},
                         {"Rotation", now.turn, 0.5f, "%.1f°", "Degrees about its own %s axis (z first, then x, then y): drag, or double-click to type"},
                         {"Scale", now.scale, 0.005f, "%.3f", "Times its size along its own %s axis: drag, or double-click to type"}};
    static const char* const axes[] = {"X", "Y", "Z"};
    const ImU32 tags[] = {IM_COL32(0xE5, 0x53, 0x4B, 255), IM_COL32(0x57, 0xAB, 0x5A, 255), IM_COL32(0x53, 0x9B, 0xF5, 255)};
    const float label_w = ui::em(4.8f), gap = ImGui::GetStyle().ItemSpacing.x * 0.75f;
    const float field_w = std::max(ui::em(2.5f), (ImGui::GetContentRegionAvail().x - label_w - 2 * gap) / 3);
    bool changed = false;
    for (int r = 0; r < 3; r++) {
        ImGui::PushID(r);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", rows[r].name);
        for (int i = 0; i < 3; i++) {
            if (i == 0) ImGui::SameLine(label_w);
            else ImGui::SameLine(0, gap);
            ImGui::PushID(i);
            changed |= ui::axis_field("##v", axes[i], tags[i], field_w, &rows[r].values[i], rows[r].speed, rows[r].format);
            ImGui::SetItemTooltip(rows[r].tip, axes[i]);
            if (ImGui::IsItemActivated() && !field_moving_) {
                end_move();
                field_moving_ = begin_transform(field_which_);
            }
            if (ImGui::IsItemDeactivated() && field_moving_) {
                field_moving_ = false;
                end_transform(field_which_);
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    if (changed && field_moving_) {
        mod_.place(field_which_, now.move, now.turn, now.scale);
        measure();
        scene_dirty_ = panel_dirty_ = true;
    }
}

// J: the game's own objects over the picture, where its world numbers put
// them (View::game_space): a dot each, bright for those in the scene now,
// dim for those away, ringed and named for the one picked in the Objects
// panel, named under the pointer. Only where a view of the world has those
// numbers (Sega Rally 2's), and the objects are a running game's
// The guns' sights of a game played with light guns, over its picture
// (nico::Live::sights): the game's own window draws them itself, the engine
// has none of its windows. Player 1's yellow, player 2's cyan, outlined dark
// to be seen on anything. true: some were drawn (and then the mouse's arrow
// is not, over the window)
bool Viewer::draw_sights() {
    if (!live_) return false;
    const std::vector<nico::Sight> sights = live_->sights();
    if (sights.empty()) return false;
    const nico::Layout lay = layout();
    const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = base_.screen_h;
    if (lay.scale <= 0 || screen_w <= 0 || screen_h <= 0) return false;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    for (const nico::Sight& s : sights) {
        const ImVec2 at{lay.ox + (s.x * screen_w + lay.game_x0) * lay.scale * lay.px_aspect, lay.oy + s.y * screen_h * lay.scale};
        const float r = std::max(4.0f, screen_h * lay.scale * (0.008f + 0.003f * float(s.size)));
        const float line = std::max(1.5f, r * 0.12f), edge = line + 2.0f;
        const ImU32 tint = s.player == 0 ? IM_COL32(255, 230, 40, 235) : IM_COL32(50, 230, 255, 235), dark = IM_COL32(0, 0, 0, 170);
        const bool ring = s.look == nico::Sight::RingCross || s.look == nico::Sight::Ring;
        const bool cross = s.look == nico::Sight::RingCross || s.look == nico::Sight::Cross;
        // (each twice: dark and wider under, the tint over)
        for (int pass = 0; pass < 2; pass++) {
            const ImU32 c = pass ? tint : dark;
            const float w = pass ? line : edge;
            if (ring) draw->AddCircle(at, r * 0.7f, c, 32, w);
            if (cross) {
                const float in = s.look == nico::Sight::Cross ? r * 0.25f : r * 0.35f, out = r;
                draw->AddLine({at.x - out, at.y}, {at.x - in, at.y}, c, w);
                draw->AddLine({at.x + in, at.y}, {at.x + out, at.y}, c, w);
                draw->AddLine({at.x, at.y - out}, {at.x, at.y - in}, c, w);
                draw->AddLine({at.x, at.y + in}, {at.x, at.y + out}, c, w);
            }
            const float dot = s.look == nico::Sight::Dot ? r * 0.25f : line * 0.9f;
            if (s.look == nico::Sight::Dot || s.look == nico::Sight::RingCross || s.look == nico::Sight::Cross)
                draw->AddCircleFilled(at, pass ? dot : dot + 1.5f, c, 16);
        }
    }
    return true;
}

void Viewer::draw_object_marks() {
    if (!object_marks_ || objects_.empty() || !live_ || playing_) return;
    const nico::View* world = nullptr;
    for (const nico::View& v : seen_.views)
        if (v.game_space && v.role == nico::View::Role::World && opt_.shows(seen_, uint32_t(&v - seen_.views.data()))) {
            world = &v;
            break;
        }
    if (!world) return;
    const Editor::Colors& c = Editor::colors();
    const ImGuiIO& io = ImGui::GetIO();
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({x, y}, {x + w, y + h}, true);
    const nico::Layout lay = layout();
    const float r = std::max(2.5f, ImGui::GetFontSize() * 0.2f);
    int under = -1;
    float nearest = r * 2.5f;
    ImVec2 under_at, picked_at;
    bool picked_seen = false;
    for (size_t i = 0; i < objects_.size(); i++) {
        const nico::WorldObject& o = objects_[i];
        float p[3], wx, wy;
        if (!nico::from_game(*world, o.place, p) || !nico::to_window(seen_, *world, lay, p, wx, wy)) continue;
        if (wx < x - r || wy < y - r || wx > x + w + r || wy > y + h + r) continue;
        const ImU32 ink = o.off ? IM_COL32(0x7C, 0x83, 0x8E, 140) : o.shown ? c.accent : IM_COL32(0xE6, 0xE8, 0xEB, 170);
        draw->AddCircleFilled({wx, wy}, r, ink);
        draw->AddCircle({wx, wy}, r, IM_COL32(0, 0, 0, 160));
        if (int(i) == object_picked_) picked_seen = true, picked_at = {wx, wy};
        const float d = std::hypot(io.MousePos.x - wx, io.MousePos.y - wy);
        if (d < nearest && !io.WantCaptureMouse) nearest = d, under = int(i), under_at = {wx, wy};
    }
    auto name = [&](int i, ImVec2 at) {
        const std::string text = strf("%s  #%d", objects_[size_t(i)].kind.c_str(), i);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const ImVec2 from{at.x + r * 2, at.y - size.y / 2};
        draw->AddRectFilled({from.x - 4, from.y - 2}, {from.x + size.x + 4, from.y + size.y + 2}, IM_COL32(0x15, 0x17, 0x1C, 220), 3);
        draw->AddText(from, IM_COL32_WHITE, text.c_str());
    };
    if (picked_seen) {
        draw->AddCircle(picked_at, r * 2.2f, IM_COL32_WHITE, 0, 2);
        name(object_picked_, picked_at);
    }
    if (under >= 0 && under != object_picked_) name(under, under_at);
    draw->PopClipRect();
}

// The gizmo over the selected model, in the picture: arrows to move it (W),
// rings to rotate it (E), handles to scale it (R; the centre: all of it).
// The one under the pointer lights up; a click on it begins a drag (click),
// which goes on here until the button is let go: one change. Ctrl: in steps
void Viewer::draw_gizmo() {
    const nico::Model* m = selected();
    const ImGuiIO& io = ImGui::GetIO();
    if (gizmo_held_ >= 0) {
        if (!m || !io.MouseDown[0]) {
            gizmo_held_ = -1;
            end_transform(gizmo_which_);
        } else {
            float move[3], turn[3], scale[3];
            nico::gizmo_drag(gizmo_start_, gizmo_held_, gizmo_at_[0], gizmo_at_[1], io.MousePos.x, io.MousePos.y, gizmo_from_, io.KeyCtrl, move, turn, scale);
            mod_.place(gizmo_which_, move, turn, scale);
            measure();
            scene_dirty_ = panel_dirty_ = true;
        }
    }
    gizmo_ = nico::Gizmo{};
    gizmo_hover_ = -1;
    if (!m || !mod_on_ || mod_bad_) return;
    if (size_t(opt_.selected) >= seen_.models.size() || !opt_.shows(seen_, seen_.models[size_t(opt_.selected)].view)) return;
    const nico::Edit* e = gizmo_held_ >= 0 ? mod_.find(gizmo_which_) : one_copy_ ? own_edit() : mod_.find(nico::Which(m->id));
    gizmo_ = nico::gizmo_of(seen_, size_t(opt_.selected), e, tool_, layout(), ImGui::GetFontSize() * 6);
    if (!gizmo_.shown) return;
    const float x = scene_[0], y = scene_[1], w = scene_[2], h = scene_[3];
    const bool inside = io.MousePos.x >= x && io.MousePos.y >= y && io.MousePos.x < x + w && io.MousePos.y < y + h;
    if (gizmo_held_ < 0 && inside && !io.WantCaptureMouse && drag_ == Drag::None && !menu_.is_open())
        gizmo_hover_ = nico::gizmo_handle(gizmo_, io.MousePos.x, io.MousePos.y, ImGui::GetFontSize() * 0.5f);
    const int lit = gizmo_held_ >= 0 ? gizmo_held_ : gizmo_hover_;

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect({x, y}, {x + w, y + h}, true);
    const ImU32 colours[3] = {IM_COL32(0xE5, 0x53, 0x4B, 255), IM_COL32(0x57, 0xAB, 0x5A, 255), IM_COL32(0x53, 0x9B, 0xF5, 255)};
    const ImU32 lit_colour = Editor::colors().accent;
    const float thick = std::max(2.0f, ImGui::GetFontSize() * 0.16f), head = ImGui::GetFontSize() * 0.6f;
    const ImVec2 centre{gizmo_.centre[0], gizmo_.centre[1]};
    auto colour = [&](int i) {
        if (i == lit) return lit_colour;
        return gizmo_.usable[i] ? colours[i] : (colours[i] & 0x00FFFFFFu) | (80u << IM_COL32_A_SHIFT);
    };
    for (int i = 0; i < 3; i++) {
        const ImU32 col = colour(i);
        if (tool_ == nico::Tool::Turn) {
            const auto& ring = gizmo_.ring[i];
            for (size_t k = 1; k < ring.size(); k++) draw->AddLine({ring[k - 1][0], ring[k - 1][1]}, {ring[k][0], ring[k][1]}, col, i == lit ? thick * 1.5f : thick);
            continue;
        }
        const ImVec2 tip{gizmo_.tip[i][0], gizmo_.tip[i][1]};
        const float dx = tip.x - centre.x, dy = tip.y - centre.y, l = std::sqrt(dx * dx + dy * dy);
        if (l < 1) continue;
        const ImVec2 along{dx / l, dy / l}, side{-dy / l, dx / l};
        if (tool_ == nico::Tool::Move) {
            const ImVec2 base{tip.x - along.x * head * 1.6f, tip.y - along.y * head * 1.6f};
            draw->AddLine(centre, base, col, i == lit ? thick * 1.5f : thick);
            draw->AddTriangleFilled(tip, {base.x + side.x * head * 0.6f, base.y + side.y * head * 0.6f}, {base.x - side.x * head * 0.6f, base.y - side.y * head * 0.6f}, col);
        } else {
            draw->AddLine(centre, tip, col, i == lit ? thick * 1.5f : thick);
            draw->AddRectFilled({tip.x - head * 0.55f, tip.y - head * 0.55f}, {tip.x + head * 0.55f, tip.y + head * 0.55f}, col, 2);
        }
    }
    if (tool_ == nico::Tool::Scale) {
        const float r = ImGui::GetFontSize() * 0.5f;
        draw->AddRectFilled({centre.x - r, centre.y - r}, {centre.x + r, centre.y + r}, lit == 3 ? lit_colour : IM_COL32(0xE6, 0xE8, 0xEB, 230), 3);
    } else {
        draw->AddCircleFilled(centre, ImGui::GetFontSize() * 0.22f, IM_COL32(0xE6, 0xE8, 0xEB, 230));
    }
    draw->PopClipRect();
    // (what it is now, beside the pointer while it is dragged)
    if (gizmo_held_ >= 0 && e) {
        static const char* const axis[] = {"X", "Y", "Z"};
        std::string what;
        if (tool_ == nico::Tool::Move) what = strf("%s  %.2f m", axis[gizmo_held_], e->move[gizmo_held_]);
        else if (tool_ == nico::Tool::Turn) what = strf("%.1f°, %.1f°, %.1f°", e->turn[0], e->turn[1], e->turn[2]);
        else if (gizmo_held_ == 3) what = strf("× %.2f, %.2f, %.2f", e->scale[0], e->scale[1], e->scale[2]);
        else what = strf("%s  × %.3f", axis[gizmo_held_], e->scale[gizmo_held_]);
        ImGui::SetTooltip("%s%s", what.c_str(), io.KeyCtrl ? "   (in steps)" : "");
    } else if (gizmo_hover_ >= 0) {
        ImGui::SetTooltip("%s", tool_ == nico::Tool::Turn ? "Drag to rotate (Ctrl: 15° steps)" : gizmo_hover_ == 3 ? "Drag to scale all of it (Ctrl: in steps)"
                                : tool_ == nico::Tool::Move ? "Drag to move (Ctrl: tenths of a metre)" : "Drag to scale (Ctrl: in steps)");
    }
}

// The Scene: the Entities the Mod keeps, a row each (its name, or its
// model's id; whether it is every copy of the model or one; what its
// Components change). A click selects it in the frame in hand; the right
// button renames it or takes it away (Ctrl+Z brings it back)
void Viewer::draw_scene() {
    const Editor::Colors& c = Editor::colors();
    if (!ImGui::Begin("Scene", &show_scene_)) return ImGui::End();
    if (mod_bad_) {
        ImGui::TextColored({1.0f, 0.45f, 0.38f, 1.0f}, "The Mod's file cannot be read: put it right or delete it");
        ImGui::TextDisabled("%s", mod_path_.c_str());
        return ImGui::End();
    }
    {   // (the filter, with a magnifying glass in front)
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float fh = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {fh, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search by name or id", scene_filter_, sizeof(scene_filter_));
        ImGui::PopStyleVar();
        ui::icon(ImGui::GetWindowDrawList(), ui::Icon::Search, {at.x + fh / 2, at.y + fh / 2}, ImGui::GetFontSize() * 0.9f, c.dim);
    }
    const std::vector<nico::Edit>& edits = mod_.edits();
    auto lower = [](std::string t) {
        for (char& ch : t) ch = char(tolower((unsigned char)ch));
        return t;
    };
    const std::string filter = lower(scene_filter_);
    ImGui::PushFont(nullptr, ui::em(0.85f));
    ImGui::TextDisabled("%zu %s  ·  %s", edits.size(), edits.size() == 1 ? "entity" : "entities", mod_on_ ? "kept in the Mod" : "the Mod is off (M)");
    ImGui::PopFont();
    int remove = -1;
    const float add_h = selected() ? ImGui::GetFrameHeightWithSpacing() + 4 : 0.0f;
    if (ImGui::BeginChild("entities", {0, -add_h})) {
        if (edits.empty())
            ImGui::TextWrapped("Nothing in the Scene yet. Select a model, then give it a name, move, rotate or scale it (W E R), or hide it (Del).");
        const float row_h = ImGui::GetTextLineHeight() + 8;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2});
        for (size_t k = 0; k < edits.size(); k++) {
            const nico::Edit& e = edits[k];
            const std::string id = strf("0x%06X", e.id);
            if (!filter.empty() && lower(e.name).find(filter) == std::string::npos && lower(id).find(filter) == std::string::npos) continue;
            // (the copy it is to, or the first of the model, in the frame in hand)
            int in_frame = -1;
            for (size_t i = 0; i < base_.models.size() && in_frame < 0; i++)
                if (base_.models[i].id == e.id && (!e.one() || (i < own_.size() && own_[i] == int(k)))) in_frame = int(i);
            const bool is = in_frame >= 0 && opt_.selected == in_frame && e.one() == one_copy_;
            ImGui::PushID(int(k));
            if (ImGui::Selectable("##row", is, ImGuiSelectableFlags_None, {0, row_h}) && in_frame >= 0) {
                if (e.one() != one_copy_) run(viewer::Cmd::OneCopy);   // (the Inspector shows this edit)
                nico::Pick pick;
                pick.view = int(base_.models[size_t(in_frame)].view);
                pick.model = in_frame;
                select(pick);
            }
            if (in_frame < 0) ImGui::SetItemTooltip("Not in this frame");
            if (ImGui::BeginPopupContextItem("entity")) {
                if (ImGui::MenuItem("Rename", nullptr, false, in_frame >= 0)) {
                    if (e.one() != one_copy_) run(viewer::Cmd::OneCopy);
                    nico::Pick pick;
                    pick.view = int(base_.models[size_t(in_frame)].view);
                    pick.model = in_frame;
                    select(pick);
                    name_focus_ = show_inspector_ = true;
                }
                if (ImGui::MenuItem("As the game has it")) remove = int(k);
                ImGui::EndPopup();
            }
            // The row drawn over it: a mark, its name (or its model's id), what it is to, what it changes
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImU32 ink = is ? IM_COL32_WHITE : in_frame < 0 ? IM_COL32(0x7C, 0x83, 0x8E, 255) : c.text;
            const float fs = ImGui::GetFontSize(), mid = (a.y + b.y) / 2;
            ui::icon(draw, ui::Icon::Cube, {a.x + 10 + fs * 0.4f, mid}, fs * 0.85f, e.hidden ? c.dim : is ? IM_COL32_WHITE : c.accent);
            const bool named = !e.name.empty();
            if (!named) ImGui::PushFont(editor_.mono(), 0.0f);
            const std::string title = named ? e.name : id;
            const float tx = a.x + 18 + fs;
            draw->AddText({tx, mid - ImGui::GetFontSize() / 2}, ink, title.c_str());
            float after = tx + ImGui::CalcTextSize(title.c_str()).x + 8;
            if (!named) ImGui::PopFont();
            ImGui::PushFont(nullptr, ui::em(0.85f));
            const ImU32 dim = is ? IM_COL32(255, 255, 255, 190) : c.dim;
            const std::string to = named ? id + (e.one() ? "  ·  this copy" : "  ·  every copy") : e.one() ? "this copy" : "every copy";
            draw->AddText({after, mid - ImGui::GetFontSize() / 2}, dim, to.c_str());
            std::string does;
            for (const auto& [on, word] : {std::pair<bool, const char*>{e.hidden, "hidden"}, {e.moved(), "moved"}, {e.turned(), "rotated"}, {e.scaled(), "scaled"}})
                if (on) does += std::string(does.empty() ? "" : " · ") + word;
            if (does.empty()) does = "named";
            const float dw = ImGui::CalcTextSize(does.c_str()).x;
            after += ImGui::CalcTextSize(to.c_str()).x + 12;
            if (b.x - dw - 8 > after) draw->AddText({b.x - dw - 8, mid - ImGui::GetFontSize() / 2}, dim, does.c_str());
            ImGui::PopFont();
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    // (the selected model, there with no change yet: named, it is an Entity)
    if (const nico::Model* m = selected()) {
        const nico::Edit* e = one_copy_ ? own_edit() : mod_.find(nico::Which(m->id));
        ImGui::BeginDisabled(e != nullptr);
        if (ImGui::Button(e ? "The selected model is in the Scene" : "Add the selected model to the Scene", {-FLT_MIN, 0}))
            name_selected(strf("Model %06X", m->id)), name_focus_ = show_inspector_ = true;
        ImGui::EndDisabled();
    }
    if (remove >= 0) {
        end_move();
        const nico::Which it = mod_.edits()[size_t(remove)];
        history_.before(mod_);
        mod_.restore(it);
        edited(strf("Model 0x%06X is as the game has it again%s (Ctrl+Z undoes it)", it.id, it.one() ? ": that copy" : ""));
    }
    ImGui::End();
}

// What the viewer said, the last of it: the status line's messages one under another
void Viewer::draw_console() {
    if (!ImGui::Begin("Console", &show_console_)) return ImGui::End();
    if (ui::link("Clear")) console_.clear();
    ImGui::SameLine();
    ImGui::TextDisabled("  what the viewer said; more is in its own console window");
    ImGui::Separator();
    if (ImGui::BeginChild("lines", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar)) {
        ImGui::PushFont(editor_.mono(), ui::em(0.9f));
        for (const auto& [text, warning] : console_) {
            if (warning) ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", text.c_str());
            else ImGui::TextUnformatted(text.c_str());
        }
        ImGui::PopFont();
        if (console_scroll_) ImGui::SetScrollHereY(1.0f), console_scroll_ = false;
    }
    ImGui::EndChild();
    ImGui::End();
}

// Help > Keys and mouse: every key of the viewer, in a window of its own,
// read from the viewer's commands (viewer/commands.cpp) a table a group
void Viewer::draw_help() {
    ImGui::SetNextWindowSize({ImGui::GetFontSize() * 30, ImGui::GetFontSize() * 30}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
    if (!ImGui::Begin("Keys and mouse", &show_help_, ImGuiWindowFlags_NoDocking)) return ImGui::End();
    const std::span<const viewer::Command> all = viewer::commands();
    for (size_t first = 0; first < all.size();) {
        const char* group = all[first].group;
        size_t end = first;
        while (end < all.size() && std::strcmp(all[end].group, group) == 0) end++;
        ui::heading(editor_.bold(), group);
        if (ImGui::BeginTable(group, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            for (size_t i = first; i < end; i++) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushFont(editor_.mono(), 0.0f);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Editor::colors().accent), "%s", all[i].keys);
                ImGui::PopFont();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(all[i].help);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        first = end;
    }
    ImGui::End();
}

// The options (F1), as a window of the editor's over the picture (which
// stays in sight around it: what a switch does to it shows at once). The
// pages down the left, the page in hand's settings at the right, a row each
// with its line about it and its control, and the keys at the bottom. The
// keys and the pads drive it as before (menu_key, Menu::pad); a click does
// the same through the Menu's pointer calls
void Viewer::draw_options() {
    const Editor::Colors& c = Editor::colors();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    const ImVec2 size{std::min(vp->Size.x - 32, fs * 62), std::min(vp->Size.y - 32, fs * 40)};
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0x1A, 0x1C, 0x20, 246));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoNav;
    const bool shown = ImGui::Begin("##options", nullptr, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (!shown) return ImGui::End();
    bool changed = false;   // (something was done with the pointer: menu_done after)
    bool close = false;

    // The pages
    const float nav_w = std::min(fs * 14, size.x * 0.3f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 16});
    ImGui::BeginChild("pages", {nav_w, 0}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
    ImGui::PushFont(editor_.bold(), ui::em(1.25f));
    ImGui::TextUnformatted("Options");
    ImGui::PopFont();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
    ImGui::TextDisabled("%s", game_ ? game_->name : "");
    ImGui::Dummy({0, 6});
    const int first_own = int(menu_.pages().size()) - int(game_live() ? game_live()->pages().size() : 0);
    for (int i = 0; i < int(menu_.pages().size()); i++) {
        const bool is = i == menu_.page();
        ImGui::PushID(i);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = fs + 18;
        if (ImGui::InvisibleButton("page", {w, h}) && !is) menu_.go_to(i), changed = true;
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (is || hovered) draw->AddRectFilled(at, {at.x + w, at.y + h}, is ? IM_COL32(0x24, 0x27, 0x2C, 255) : IM_COL32(0x20, 0x22, 0x26, 255), 8);
        draw->AddRectFilled({at.x + 10, at.y + h / 2 - 4}, {at.x + 18, at.y + h / 2 + 4}, is ? c.accent : IM_COL32(0x3A, 0x3F, 0x47, 255), 2);
        ImGui::PushFont(is ? editor_.bold() : nullptr, 0.0f);
        draw->AddText({at.x + 28, at.y + (h - ImGui::GetFontSize()) / 2}, is ? IM_COL32_WHITE : c.mid, menu_.pages()[size_t(i)].c_str());
        ImGui::PopFont();
        if (i >= first_own) {   // (a page the game keeps by itself)
            const char* tag = "game";
            ImGui::PushFont(nullptr, ui::em(0.8f));
            draw->AddText({at.x + w - ImGui::CalcTextSize(tag).x - 10, at.y + (h - ImGui::GetFontSize()) / 2}, c.dim, tag);
            ImGui::PopFont();
        }
        ImGui::PopID();
    }
    {   // (where it is all kept, at the bottom)
        ImGui::PushFont(nullptr, ui::em(0.8f));
        const char* kept = "Kept by itself in\nsave\\nico_engine\\settings.ini";
        const float h = ImGui::CalcTextSize(kept).y;
        const float bottom = ImGui::GetWindowHeight() - h - 16;
        if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
        ImGui::TextDisabled("%s", kept);
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::GetWindowDrawList()->AddLine({ImGui::GetItemRectMax().x, ImGui::GetItemRectMin().y}, ImGui::GetItemRectMax(), c.line);

    // The page in hand
    ImGui::SameLine(0, 0);
    ImGui::BeginGroup();
    const float page_w = size.x - nav_w, foot_h = fs * 2.6f;
    {   // (its name and a line under it)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 18});
        ImGui::BeginChild("head", {page_w, fs * 4.2f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        ImGui::PushFont(editor_.bold(), ui::em(1.3f));
        ImGui::TextUnformatted(menu_.pages().empty() ? "" : menu_.pages()[size_t(menu_.page())].c_str());
        ImGui::PopFont();
        ImGui::TextDisabled("%s", menu_.own() >= 0 ? "Kept by the game itself. What it asks for comes up over this page."
                                                   : "Each change shows at once, behind this window, and is kept for the next time.");
        ImGui::EndChild();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine({a.x, b.y}, b, c.line);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 8});
    ImGui::BeginChild("rows", {page_w, size.y - fs * 4.2f - foot_h - 2 * ImGui::GetStyle().ItemSpacing.y}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    if (menu_.own() >= 0) changed |= draw_own_rows();
    else changed |= draw_setting_rows();
    ImGui::EndChild();
    const ImVec2 rows_min = ImGui::GetItemRectMin(), rows_max = ImGui::GetItemRectMax();

    // The bottom: what was just said, or the keys; and the way out
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 0});
    ImGui::BeginChild("foot", {page_w, foot_h}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    {
        const ImVec2 a = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddLine(a, {a.x + page_w, a.y}, c.line);
    }
    ImGui::SetCursorPosY((foot_h - ImGui::GetFrameHeight()) / 2);
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, ui::em(0.85f));
    ImGui::AlignTextToFramePadding();
    const nico::Setting* chosen = menu_.chosen() >= 0 && menu_.own() < 0 ? &menu_.settings()[size_t(menu_.chosen())] : nullptr;
    if (!menu_.note().empty()) {
        ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", menu_.note().c_str());
    } else if (menu_.listening()) {
        ImGui::TextColored({0.47f, 0.85f, 0.56f, 1.0f}, "%s", chosen && chosen->kind == nico::Setting::Kind::Key ? "Press a key for it...   Esc: it keeps what it had"
                                                                                                                 : "Press a button or a trigger of the pad...");
    } else {
        const bool binds = chosen && (chosen->kind == nico::Setting::Kind::Key || chosen->kind == nico::Setting::Kind::PadInput);
        ImGui::TextDisabled("%s", menu_.own() >= 0 ? "Up Down: choose   Left Right, Enter: change   Delete: none   Q E: page   Pad: cross, A, B, X, LB RB"
                                  : binds          ? "Up Down: choose   Enter: give it another   Backspace: as at first   Q E: page   Pad: A, X, LB RB"
                                                   : "Up Down: choose   Left Right: change   Backspace: as at first   Q E: page   Pad: cross, A, X, LB RB");
    }
    ImGui::PopFont();
    ImGui::EndGroup();
    {
        const char* close_name = "Close   Esc";
        const float w = ImGui::CalcTextSize(close_name).x + 28;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12, page_w - w - 16));
        ImGui::SetCursorPosY((foot_h - ImGui::GetFrameHeight()) / 2);
        if (ImGui::Button(close_name, {w, 0})) close = true;
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::EndGroup();

    // The game's window over its page, while it wants something of the player
    if (menu_.prompt().on) changed |= draw_game_window(rows_min, rows_max);
    ImGui::End();
    if (close) return toggle_menu();
    if (changed) menu_done();
}

// The settings of the page in hand, a row each in one rounded box: its name
// and its line, and at the right its control. The chosen one (the keys') is
// lit, and gone to when the keys chose another
bool Viewer::draw_setting_rows() {
    const Editor::Colors& c = Editor::colors();
    const float fs = ImGui::GetFontSize();
    const std::vector<int> rows = menu_.listed();
    bool changed = false;
    ImGui::Dummy({0, 6});
    const ImVec2 box = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, control_w = std::min(fs * 16, w * 0.42f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->ChannelsSplit(3);   // (the box, the rows' backs once their height is known, and the rows)
    const bool went = menu_.chosen() != options_seen_;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 0});
    for (size_t k = 0; k < rows.size(); k++) {
        const int i = rows[k];
        const nico::Setting& s = menu_.settings()[size_t(i)];
        const bool is = i == menu_.chosen();
        ImGui::PushID(i);
        draw->ChannelsSetCurrent(2);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float pad = 12;
        ImGui::SetCursorScreenPos({at.x + 16, at.y + pad});
        ImGui::BeginGroup();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 3});
        ImGui::PushTextWrapPos(at.x + w - control_w - 24 - (ImGui::GetWindowPos().x - ImGui::GetScrollX()));
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(s.fixed ? c.dim : c.text), "%s", s.label.c_str());
        if (!s.hint.empty()) {
            ImGui::PushFont(nullptr, ui::em(0.88f));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), "%s", s.hint.c_str());
            ImGui::PopFont();
        }
        ImGui::PopTextWrapPos();
        ImGui::PopStyleVar();
        ImGui::EndGroup();
        const float text_h = ImGui::GetItemRectSize().y;
        // Its control, at the right, in the middle of the row's height
        const float row_h = std::max(text_h, ImGui::GetFrameHeight()) + 2 * pad;
        const float cx = at.x + w - control_w - 16;
        ImGui::SetCursorScreenPos({cx, at.y + (row_h - ImGui::GetFrameHeight()) / 2});
        ImGui::BeginGroup();
        const bool listens = is && menu_.listening();
        switch (s.kind) {
        case nico::Setting::Kind::Switch: {
            if (s.fixed) {
                ui::pill(s.text().c_str(), c.raised, c.dim);
                break;
            }
            bool on = s.value != 0;
            ImGui::SetCursorScreenPos({cx + control_w - fs * 2.25f, at.y + (row_h - fs * 1.25f) / 2});
            if (ui::toggle("##on", &on)) menu_.set(i, on ? 1 : 0), changed = true;
            break;
        }
        case nico::Setting::Kind::Choice: {
            size_t letters = 0;
            for (const std::string& name : s.choices) letters += name.size();
            if (!s.fixed && s.choices.size() <= 4 && letters <= 24) {   // (side by side)
                std::vector<const char*> names;
                for (const std::string& name : s.choices) names.push_back(name.c_str());
                int v = s.value;
                if (ui::segmented("##choice", names.data(), int(names.size()), &v, control_w) && v != s.value) menu_.set(i, v), changed = true;
            } else {   // (one at a time, with arrows)
                const float b = ImGui::GetFrameHeight();
                ImGui::BeginDisabled(s.fixed || s.value <= 0);
                if (ImGui::Button("<", {b, 0})) menu_.set(i, s.value - 1), changed = true;
                ImGui::EndDisabled();
                ImGui::SameLine(0, 4);
                const std::string v = s.text();
                const float mid = control_w - 2 * b - 8;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                draw->AddRectFilled(p, {p.x + mid, p.y + b}, c.field, 6);
                draw->AddText({p.x + (mid - ImGui::CalcTextSize(v.c_str()).x) / 2, p.y + (b - fs) / 2}, c.text, v.c_str());
                ImGui::Dummy({mid, b});
                ImGui::SameLine(0, 4);
                ImGui::BeginDisabled(s.fixed || s.value + 1 >= int(s.choices.size()));
                if (ImGui::Button(">", {b, 0})) menu_.set(i, s.value + 1), changed = true;
                ImGui::EndDisabled();
            }
            break;
        }
        case nico::Setting::Kind::Level: {
            int v = s.value;
            std::string format = "%d";
            for (char ch : s.unit) format += ch == '%' ? std::string("%%") : std::string(1, ch);
            ImGui::SetNextItemWidth(control_w);
            ImGui::PushStyleColor(ImGuiCol_SliderGrab, c.accent);
            ImGui::BeginDisabled(s.fixed);
            if (ImGui::SliderInt("##level", &v, s.least, s.most, format.c_str(), ImGuiSliderFlags_AlwaysClamp)) {
                const int st = std::max(1, s.step);
                v = s.least + (v - s.least + st / 2) / st * st;
                if (v != s.value) menu_.set(i, std::clamp(v, s.least, s.most)), changed = true;
            }
            ImGui::EndDisabled();
            ImGui::PopStyleColor();
            break;
        }
        case nico::Setting::Kind::Key:
        case nico::Setting::Kind::PadInput: {
            if (s.fixed) {
                ui::pill(("always " + s.text()).c_str(), c.raised, c.dim);
                break;
            }
            const std::string v = listens ? (s.kind == nico::Setting::Kind::Key ? "press a key..." : "press a button...") : s.text();
            ImGui::PushStyleColor(ImGuiCol_Button, listens ? IM_COL32(0x1F, 0x33, 0x26, 255) : c.raised);
            ImGui::PushStyleColor(ImGuiCol_Text, listens ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.text);
            ImGui::PushFont(editor_.mono(), 0.0f);
            if (ImGui::Button(v.c_str(), {control_w * 0.62f, 0})) {
                menu_.choose(i);
                menu_.key(nico::Menu::Key::Accept);
                options_seen_ = menu_.chosen();
                changed = true;
            }
            ImGui::PopFont();
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip("Click, then press the one it is to have");
            break;
        }
        }
        if (!s.fixed && s.value != s.initial && !listens) {   // (back to its first value)
            ImGui::SameLine(0, 10);
            ImGui::AlignTextToFramePadding();
            if (s.kind == nico::Setting::Kind::Key || s.kind == nico::Setting::Kind::PadInput) {
                if (ui::link("as at first")) menu_.choose(i), menu_.key(nico::Menu::Key::Reset), changed = true;
            }
        }
        ImGui::EndGroup();
        // The row itself: a click on it chooses it, the chosen one is lit
        const ImVec2 a{at.x, at.y}, b{at.x + w, at.y + row_h};
        ImGui::SetCursorScreenPos(a);
        ImGui::Dummy({w, row_h});
        if (!s.fixed && ImGui::IsMouseHoveringRect(a, b) && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered() && !is) {
            menu_.choose(i);
            options_seen_ = menu_.chosen();
            changed = true;
        }
        if (is && went && !changed) ImGui::SetScrollHereY(0.5f);
        draw->ChannelsSetCurrent(1);
        if (k > 0) draw->AddLine({a.x + 1, a.y}, {b.x - 1, a.y}, IM_COL32(0x24, 0x27, 0x2C, 255));
        if (is) {
            draw->AddRectFilled({a.x + 1, a.y + 1}, {b.x - 1, b.y}, IM_COL32(0x22, 0x25, 0x2A, 255), 6);
            draw->AddRectFilled({a.x + 1, a.y + 8}, {a.x + 4, b.y - 8}, c.accent, 2);
        }
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    draw->ChannelsSetCurrent(0);
    const ImVec2 end = ImGui::GetCursorScreenPos();
    if (!rows.empty()) {
        draw->AddRectFilled(box, {box.x + w, end.y}, c.field, 10);
        draw->AddRect(box, {box.x + w, end.y}, c.line, 10);
    }
    draw->ChannelsMerge();
    ImGui::Dummy({0, 12});
    if (rows.empty()) ImGui::TextDisabled("Nothing to set on this page");
    if (!changed) options_seen_ = menu_.chosen();
    return changed;
}

// A page the game keeps by itself: its rows under their headings, each with
// its value (arrows to change it) and what its control reads now; the
// chosen one's line under it
bool Viewer::draw_own_rows() {
    using Key = nico::Menu::Key;
    const Editor::Colors& c = Editor::colors();
    const float fs = ImGui::GetFontSize();
    const std::vector<nico::Row>& rows = menu_.rows();
    bool changed = false;
    if (rows.empty()) {
        ImGui::Dummy({0, 6});
        ImGui::TextDisabled("The game has nothing to list here");
        return false;
    }
    const float w = ImGui::GetContentRegionAvail().x, value_w = std::min(fs * 12, w * 0.32f), meter_w = std::min(fs * 9, w * 0.22f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (size_t k = 0; k < rows.size(); k++) {
        const nico::Row& r = rows[k];
        const bool is = int(k) == menu_.row();
        if (k == 0 || r.group != rows[k - 1].group) {
            ImGui::Dummy({0, 6});
            ui::caption(r.group.c_str());
        }
        ImGui::PushID(int(k));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight() + 10;
        if (is) {
            draw->AddRectFilled(at, {at.x + w, at.y + h}, IM_COL32(0x22, 0x25, 0x2A, 255), 6);
            draw->AddRectFilled({at.x, at.y + 6}, {at.x + 3, at.y + h - 6}, c.accent, 2);
        }
        ImGui::SetNextItemAllowOverlap();
        if (ImGui::InvisibleButton("row", {w, h}) && !is) menu_.choose_row(int(k)), changed = true;
        draw->AddText({at.x + 14, at.y + (h - fs) / 2}, is ? IM_COL32_WHITE : c.text, r.label.c_str());
        // Its value, with arrows
        const float vx = at.x + w - value_w - meter_w - 24, b = ImGui::GetFrameHeight();
        ImGui::SetCursorScreenPos({vx, at.y + 5});
        if (ImGui::Button("<", {b, 0})) menu_.choose_row(int(k)), menu_.key(Key::Left), changed = true;
        ImGui::SameLine(0, 4);
        const float mid = value_w - 2 * b - 8;
        if (ImGui::Button(r.value.c_str(), {mid, 0})) menu_.choose_row(int(k)), menu_.key(Key::Accept), changed = true;
        ImGui::SameLine(0, 4);
        if (ImGui::Button(">", {b, 0})) menu_.choose_row(int(k)), menu_.key(Key::Right), changed = true;
        // ...and what it reads now, or its value as a bar
        const ImVec2 m{at.x + w - meter_w - 12, at.y + h / 2 - 4};
        const ImVec2 me{m.x + meter_w, m.y + 8};
        const bool moves = r.meter != nico::Row::Meter::None && std::fabs(r.live) > 0.02f;
        if (r.meter == nico::Row::Meter::Turn) {
            draw->AddRectFilled(m, me, c.field, 4);
            const float centre = (m.x + me.x) / 2, x = centre + std::clamp(r.live, -1.0f, 1.0f) * meter_w / 2;
            draw->AddRectFilled({std::min(centre, x), m.y}, {std::max(centre, x), me.y}, moves ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.dim, 4);
            draw->AddLine({centre, m.y - 3}, {centre, me.y + 3}, c.mid);
        } else if (r.meter == nico::Row::Meter::Travel || (r.meter == nico::Row::Meter::None && r.fill >= 0)) {
            const float v = std::clamp(r.meter == nico::Row::Meter::Travel ? r.live : r.fill, 0.0f, 1.0f);
            draw->AddRectFilled(m, me, c.field, 4);
            if (v > 0) draw->AddRectFilled(m, {m.x + meter_w * v, me.y}, r.meter == nico::Row::Meter::Travel ? (moves ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.dim) : c.accent, 4);
        } else if (r.meter == nico::Row::Meter::Button) {
            draw->AddCircleFilled({m.x + 6, m.y + 4}, 6, r.live > 0.5f ? IM_COL32(0x78, 0xD8, 0x90, 255) : c.field);
            draw->AddText({m.x + 18, at.y + (h - fs) / 2}, r.live > 0.5f ? c.text : c.dim, r.live > 0.5f ? "held" : "");
        }
        ImGui::SetCursorScreenPos({at.x, at.y + h});
        ImGui::Dummy({w, 0});
        if (is && !r.hint.empty()) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 14);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - 28);
            ImGui::PushFont(nullptr, ui::em(0.88f));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.dim), "%s", r.hint.c_str());
            ImGui::PopFont();
            ImGui::PopTextWrapPos();
        }
        if (is && menu_.row() != options_row_seen_ && !changed) ImGui::SetScrollHereY(0.5f);
        ImGui::PopID();
    }
    options_row_seen_ = menu_.row();
    return changed;
}

// The game's window over its page (a step of a wheel's setup...): what it is
// part of, what to do, how far it got, and its choices as buttons
bool Viewer::draw_game_window(ImVec2 over_min, ImVec2 over_max) {
    using Key = nico::Menu::Key;
    const Editor::Colors& c = Editor::colors();
    const nico::Prompt& p = menu_.prompt();
    const float fs = ImGui::GetFontSize();
    bool changed = false;
    // (a dim child over the rows, which takes the pointer from them, and the window in it)
    ImGui::SetCursorScreenPos(over_min);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0x0B, 0x0C, 0x0E, 205));
    ImGui::BeginChild("game_dim", {over_max.x - over_min.x, over_max.y - over_min.y}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    const float w = std::min(over_max.x - over_min.x - 32, fs * 30);
    ImGui::SetCursorScreenPos({(over_min.x + over_max.x - w) / 2, over_min.y + 24});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0x20, 0x23, 0x28, 255));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20, 18});
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    ImGui::BeginChild("game_window", {w, over_max.y - over_min.y - 48}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
    ImGui::PopStyleVar(2);
    ImGui::PushTextWrapPos(0.0f);
    ui::caption((p.kicker + (p.steps > 0 ? strf("   step %d of %d", p.step, p.steps) : std::string())).c_str());
    ImGui::PushFont(editor_.bold(), ui::em(1.2f));
    ImGui::TextUnformatted(p.title.c_str());
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextUnformatted(p.action.c_str());
    ImGui::Spacing();
    if (p.done.empty() && (p.progress > 0 || !p.moving.empty())) {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, IM_COL32(0x78, 0xD8, 0x90, 255));
        ImGui::ProgressBar(std::clamp(p.progress, 0.0f, 1.0f), {-FLT_MIN, fs * 0.6f}, "");
        ImGui::PopStyleColor();
        if (!p.moving.empty()) ImGui::TextDisabled("%s", p.moving.c_str());
    }
    if (p.time_left >= 0) {
        ImGui::TextDisabled("Time left");
        ImGui::ProgressBar(std::clamp(p.time_left, 0.0f, 1.0f), {-FLT_MIN, fs * 0.35f}, "");
    }
    if (!p.done.empty()) {
        ImGui::TextColored({0.47f, 0.85f, 0.56f, 1.0f}, "%s", p.done.c_str());
        if (!p.note.empty()) ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "%s", p.note.c_str());
    }
    for (const std::string& l : p.lines) ImGui::TextUnformatted(l.c_str());
    if (!p.hint.empty()) ImGui::TextDisabled("%s", p.hint.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    for (size_t i = 0; i < p.choices.size(); i++) {
        if (i > 0) ImGui::SameLine();
        const bool is = int(i) == menu_.choice();
        ImGui::PushStyleColor(ImGuiCol_Button, is ? c.accent : c.raised);
        ImGui::PushStyleColor(ImGuiCol_Text, is ? c.accent_ink : c.text);
        if (ImGui::Button(p.choices[i].c_str())) {
            // (the menu's own way to it: across to it, then Enter)
            for (size_t n = 0; n < p.choices.size() && menu_.choice() != int(i); n++) menu_.key(Key::Right);
            menu_.key(Key::Accept);
            changed = true;
        }
        ImGui::PopStyleColor(2);
    }
    if (!p.choices.empty()) ImGui::SameLine();
    if (ImGui::Button("Stop   Esc")) menu_.key(Key::Back), changed = true;
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::EndChild();
    return changed;
}

void Viewer::draw_panel() {
    panel_dirty_ = false;
    panel_drawn_ = std::chrono::steady_clock::now();
    if (!ui_ok_) return;
    // (the options are the editor's window; drawn in letters here only without it)
    if (menu_.is_open() && !editor_.ok()) return draw_menu();
    if (!show_panel_ || menu_.is_open() || editor_on() || client_w_ <= 0 || client_h_ <= 0) {   // (the editor says it all in its own way)
        panel_w_ = 0;
        ui_.hide();
        return;
    }
    const int font = std::clamp(client_h_ / 52, 13, 20);
    if (!panel_.begin(client_w_, client_h_, font)) return;
    const int lh = panel_.line_height(), pad = font;
    panel_w_ = std::min(client_w_, 34 * font);
    panel_.box(0, 0, panel_w_, client_h_);
    const uint32_t TITLE = 0xFFB040, INK = 0xD8DCE0, DIM = 0x8A9099, WARN = 0xFF7060, GOOD = 0x78D890;
    int y = pad;
    auto line = [&](const std::string& s, uint32_t color = 0xD8DCE0) {
        panel_.text(pad, y, s, color);
        y += lh;
    };
    // A setting, its value and the key that changes it
    auto setting = [&](const char* name, const std::string& value, const char* keys) {
        panel_.text(pad, y, name, DIM);
        panel_.text(pad + 9 * font, y, value, INK);
        panel_.text(panel_w_ - pad - panel_.text_width(keys), y, keys, TITLE);
        y += lh;
    };

    line("NICO ENGINE  capture viewer", TITLE);
    if (playing_) {   // the game going: what the keys are, and nothing of a frame that is gone at once
        line(strf("%s  running in the engine", game_->name));
        if (!live_seen_) line("Starting: its power-on tests go by unseen...", GOOD);
        y += lh / 2;
        line("THE CABINET'S CONTROLS", TITLE);
        for (const std::string& keys : live_->keys()) line(keys, DIM);
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (const nico::Pad& pad = devices_.pad(i); pad.connected) line(strf("Pad %d: %s", i + 1, pad.name.c_str()), GOOD);
        y += lh / 2;
        if (!mod_.empty()) line(mod_on_ ? strf("Mod on: %zu edits (M: off)", mod_.edits().size()) : "Mod off: the game as it is (M: on)", mod_on_ ? GOOD : WARN);
        line("F5, Esc: hold the game", INK);
        line("Held, the frame it stopped on is the viewer's:", DIM);
        line("fly around it, click its models, see its textures", DIM);
        y += lh / 2;
        line(width_line(), INK);
        if (has_pack_)
            line(pack_ == nico::PackUse::all() ? "T: pack on: its textures, sharp letters and HUD"
                 : pack_ == nico::PackUse{}    ? "T: pack off: the picture as the arcade's"
                 : pack_.textures              ? "T: pack: its textures only (F1 has both)"
                                               : "T: pack: its letters and HUD only (F1 has both)",
                 INK);
        line("F1: options (pad: both sticks pressed)", INK);
        line("Tab: panel   F11: full screen   F12: shot", DIM);
        if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
        return;
    }
    line(strf("%s  %s", game_->name, live_frame_ ? "held (F5 goes on)" : base_name(capture_path_).c_str()));
    line(strf("frame %llu: %zu viewports, %zu models, %zu polygons", (unsigned long long)base_.number, base_.views.size(),
                base_.models.size(), base_.polygons),
         DIM);
    if (!data_ok_) line("No vrom.bin: the models kept in ROM are missing", WARN);
    y += lh / 2;
    setting("View", opt_.mode == nico::Shading::Normal ? "as the game draws it" : opt_.mode == nico::Shading::Flat ? "no textures" : "wire frame",
            "1 2 3");
    setting("Culled faces", opt_.culled ? "shown" : "hidden", "B");
    setting("HUD", opt_.overlays ? "shown" : "hidden", "H");
    setting("2D backdrop", opt_.behind ? "shown" : "hidden", "K");
    setting("Pack", !has_pack_ ? "none"
                    : pack_ == nico::PackUse::all() ? "on: textures, sharp letters and HUD"
                    : pack_ == nico::PackUse{}      ? "off"
                    : pack_.textures                ? "its textures only"
                                                    : "its letters and HUD only",
            "T");
    setting("Options", "the picture, the sound, the controls", "F1");
    setting("Mod", mod_bad_ ? "its file cannot be read" : mod_.empty() ? "nothing changed" : strf("%zu edits%s", mod_.edits().size(), mod_on_ ? "" : " (off)"),
            "M");
    if (opt_.solo < 0) {
        setting("Viewports", "all", "V");
    } else {
        const nico::View& v = base_.views[size_t(opt_.solo)];
        setting("Viewports", strf("only %d (priority %d%s)", opt_.solo, v.layer, v.role == nico::View::Role::World ? ", world" : ""), "V");
    }
    setting("Camera", cam_.moved() ? strf("free, %.0f m/s", speed_) : "the game's", "R");
    if (const nico::View* v = main_view()) {
        float across, down;
        nico::view_angles(seen_, *v, layout(), across, down);
        const float degrees = 2 * 57.29578f;
        setting("Field of view", strf("%.0f x %.0f deg%s", std::atan(across) * degrees, std::atan(down) * degrees,
                                      cam_.lens == 1 ? " (the game's)" : ""), "- +");
    }
    y += lh / 2;

    const int bottom = client_h_ - pad - 11 * lh;   // the help and the status line below
    if (const nico::Model* m = selected()) {
        const nico::View& v = base_.views[m->view];
        line("SELECTED MODEL", TITLE);
        line(strf("0x%06X  %s", m->id, m->id < 0x100000 ? "polygon RAM" : "VROM"));
        line(strf("%u polygons, %u vertices, %.1f m across", m->polygons, bounds_.vertices, bounds_.radius * 2), DIM);
        line(strf("viewport %u, priority %d%s", m->view, v.layer, v.role == nico::View::Role::Overlay ? " (HUD)" : role_name(v.role)), DIM);
        line(strf("instance %08X, %zu of it in this frame", m->key, copies(m->id)), DIM);
        for (const nico::Edit* e : {own_edit(), mod_.find(m->id)}) {
            if (!e) continue;
            std::string edit = e->hidden ? "hidden" : "";
            if (e->moved()) edit += strf("%smoved %.2f, %.2f, %.2f", edit.empty() ? "" : ", ", e->move[0], e->move[1], e->move[2]);
            if (e->turned()) edit += strf("%srotated", edit.empty() ? "" : ", ");
            if (e->scaled()) edit += strf("%sscaled", edit.empty() ? "" : ", ");
            if (edit.empty()) edit = "\"" + e->name + "\"";
            line((e->one() ? "Mod, this copy: " : "Mod, every copy: ") + edit + (mod_on_ ? "" : " (off)"), mod_on_ ? GOOD : WARN);
        }
        line(one_copy_ ? "Edits: to this copy alone (C)" : "Edits: to every copy of it (C)", DIM);
        y += lh / 2;
        line(textures_.empty() ? "No textures" : strf("TEXTURES (%zu)", textures_.size()), TITLE);
        const int thumb = 2 * lh + lh / 2;
        size_t drawn = 0;
        for (const nico::real3d::TextureUse& t : textures_) {
            if (y + thumb + lh > bottom) break;
            panel_.image(pad, y, thumb, t.rgba.data(), t.word.w, t.word.h);
            int tx = pad + thumb + font / 2;
            panel_.text(tx, y, nico::real3d::texture_file_name(t.hash), INK);
            panel_.text(tx, y + lh, strf("%dx%d  format %u  %u triangles", t.word.w, t.word.h, t.word.format, t.triangles), DIM);
            if (t.in_pack) {
                const char* tag = "in pack";
                panel_.text(panel_w_ - pad - panel_.text_width(tag), y + lh, tag, GOOD);
            }
            y += thumb + lh / 3;
            drawn++;
        }
        if (drawn < textures_.size()) line(strf("... and %zu more (X saves them all)", textures_.size() - drawn), DIM);
    } else {
        line("Click a model to select it", DIM);
    }

    y = bottom;
    line("Right button: look (wheel: speed)   W A S D Q E: fly", DIM);
    line("Alt + left, middle, right button: orbit, pan, zoom", DIM);
    line("Wheel: zoom   F: go to it   Ctrl+click, Esc: let go", DIM);
    line("Shift: faster   Ctrl: slower   - +: field of view", DIM);
    line("X: save textures   O: open   F12: shot   Tab: panel", DIM);
    line("F2: the editor (menus, panels about the picture)", DIM);
    line(width_line() + "   F11: full screen", DIM);
    line("Del: hide it   Arrows, PgUp PgDn: move it", DIM);
    line("C: this copy alone, or every copy of the model", DIM);
    line("Backspace: as it was (Ctrl: all)   Ctrl+Z, Y: undo", DIM);
    line(live_ ? (live_frame_ ? "F5: the game goes on" : "F5: back to the game") : nico_can_run(game_) ? "F5: run the game" : "", live_ ? INK : DIM);
    if (!status_.empty()) {
        // (what does not fit is in the console)
        std::string s = status_;
        size_t fit = size_t(std::max(8, (panel_w_ - 2 * pad) / std::max(1, panel_.text_width("0"))));
        if (s.size() > fit) s = s.substr(0, fit - 3) + "...";
        line(s, status_warning_ ? WARN : GOOD);
    }
    if (const uint32_t* picture = panel_.end()) ui_.set_image(picture, uint32_t(client_w_), uint32_t(client_h_));
}

int Viewer::run(const Args& args) {
    args_ = args;
    // The first snapshot: the one given, or the newest of the games that are
    // found (of the one given with --game alone), or one picked in a dialog
    std::vector<std::string> folders = args.game_dir.empty() ? known_folders() : std::vector<std::string>{args.game_dir};
    std::vector<std::string> snaps;
    for (const std::string& dir : folders) snaps.push_back(dir + "\\out\\snap");
    std::string path = args.capture;
    if (path.empty()) path = newest_snapshot(snaps);
    // --play wants no snapshot: the game is run from its folder
    std::string play_dir;
    if (path.empty() && args.play)
        for (const std::string& dir : folders)
            if (const nico::Game* g = game_in(dir); g && nico_can_run(g) && play_dir.empty()) play_dir = dir;
    if (path.empty() && play_dir.empty()) path = ask_for_capture(snaps.empty() ? "" : snaps[0]);
    if (path.empty() && play_dir.empty()) {
        report(std::string("No snapshot to open. In a game, F9 saves the frame on screen to its out\\snap.\n\n") + usage(), true);
        return 1;
    }

    if (!presenter_.init(APP_NAME, 1280, 720, false)) {
        report("Could not start Vulkan. Update the graphics driver: the viewer needs Vulkan 1.3, as the game does.", true);
        return 1;
    }
    printf("GPU: %s\n", presenter_.device_name().c_str());
    g_window_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(presenter_.hwnd(), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(alt_filter)));
    aspect_ = args.aspect;
    if (!renderer_.init(presenter_, args.msaa, aspect_)) {
        report("Could not start the 3D renderer: the graphics card or its driver lacks something it needs.", true);
        return 1;
    }
    printf("Ray tracing: %s\n", renderer_.ray_queries() ? "the graphics card has it" : "not on this graphics card (the effects that need it are left out)");
    ui_ok_ = ui_.init(presenter_);
    devices_.init();   // (no gamepads this run if it cannot: it says why)
    if (!ui_ok_) printf("The side panel could not be started: the console has the same information\n");
    // (the places the panels are left in are kept beside the program)
    if (editor_.init(presenter_, exe_folder() + "NicoViewer-editor.ini")) g_editor = &editor_;
    else printf("The editor's panels could not be started\n");
    presenter_.set_cursor_visible(true);

    if (!path.empty() ? !open(path) : !use_game(play_dir)) return 1;
    if (path.empty()) set_title();
    if (args.play) play();
    if (path.empty() && !live_) return 1;   // (no snapshot and no game: nothing to show)

    presenter_.input_hook = [this](UINT msg, WPARAM wp, LPARAM lp) -> bool {
        switch (msg) {
        case WM_KEYDOWN: return key(wp, (lp & (1 << 30)) != 0);
        case WM_LBUTTONDOWN:
            // (with Alt it is an orbit)
            if (GetKeyState(VK_MENU) >= 0) click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (wp & MK_CONTROL) != 0);
            return true;
        case WM_MOUSEWHEEL:
            if (!playing_ && !menu_.is_open()) wheel_ += float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;   // (poll moves the camera)
            return true;
        }
        return false;
    };

    auto before = std::chrono::steady_clock::now();
    while (presenter_.pump()) {
        auto now = std::chrono::steady_clock::now();
        float dt = std::min(std::chrono::duration<float>(now - before).count(), 0.1f);
        before = now;

        // (started outside the window procedure; the window is drawn and
        // answers Windows while the dialog is open, and takes no key or click:
        // the dialog disables it)
        if (ask_open_) {
            ask_open_ = false;
            dialog_.ask(presenter_.hwnd(), game_dir_ + "\\out\\snap");
        }
        if (std::string picked; dialog_.done(picked)) pending_open_ = picked;
        if (!pending_open_.empty()) {
            std::string next;
            next.swap(pending_open_);
            open(next);   // (one that cannot be read leaves the frame in hand)
        }

        RECT rc;
        GetClientRect(presenter_.hwnd(), &rc);
        if (rc.right != client_w_ || rc.bottom != client_h_) {
            client_w_ = rc.right, client_h_ = rc.bottom;
            scene_dirty_ = panel_dirty_ = true;   // (the wire frame's lines are a pixel wide at any size)
            tell_wide();
        }
        // The game going: the keyboard, the pads and the wheel are its controls
        // while the window is in front (the devices are read all the time: one
        // may be plugged in at any moment), and each frame it makes takes the
        // place of the one before.
        // Held, the frame it stopped on comes once more (the last it made)
        const bool in_front = GetForegroundWindow() == presenter_.hwnd();
        devices_.poll(in_front);
        int pads = 0;
        for (int i = 0; i < nico::Devices::PADS; i++) pads |= int(devices_.pad(i).connected) << i;
        if (pads != pads_) pads_ = pads, panel_dirty_ = true;   // (the panel names the pads plugged in)
        // The menu: any pad drives it, and both sticks pressed open it
        // (and a game's own devices, read for its pages of the menu: a wheel's hat and buttons)
        if (const nico::Pad pad = nico::any_pad(devices_); menu_.is_open()) {
            const int chosen = menu_.chosen(), page = menu_.page(), row = menu_.row(), choice = menu_.choice();
            const bool listening = menu_.listening();
            const std::string note = menu_.note();
            menu_.pad(pad);
            if (nico::Live* live = game_live())
                for (const nico::Menu::Key k : live->in_menu(in_front)) menu_.key(k);
            menu_.wait(dt);
            if (!menu_.is_open() || chosen != menu_.chosen() || page != menu_.page() || row != menu_.row() || choice != menu_.choice() ||
                listening != menu_.listening() || note != menu_.note())
                menu_done();
            else menu_game();
        } else if (pad.down[nico::Pad::LeftStick] && pad.down[nico::Pad::RightStick] &&
                   (pad.pressed[nico::Pad::LeftStick] || pad.pressed[nico::Pad::RightStick])) {
            toggle_menu();
        }
        if (playing_ && !menu_.is_open()) {   // (under the menu the game's devices were read for it)
            // (the mouse's buttons are among the keys, as the hand has them:
            // GetAsyncKeyState tells them as they are on the mouse)
            const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
            const std::function<bool(int)> held = [swapped](int vk) {
                if (swapped && (vk == VK_LBUTTON || vk == VK_RBUTTON)) vk = vk == VK_LBUTTON ? VK_RBUTTON : VK_LBUTTON;
                return (GetAsyncKeyState(vk) & 0x8000) != 0;
            };
            // Where the mouse points in the game's own screen, for a game that is aimed with it
            POINT at{};
            const nico::Layout lay = layout();
            const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = base_.screen_h;
            if (in_front && GetCursorPos(&at) && ScreenToClient(presenter_.hwnd(), &at) && lay.scale > 0 && lay.px_aspect > 0 && screen_w > 0 && screen_h > 0)
                live_->pointer(((float(at.x) - lay.ox) / (lay.scale * lay.px_aspect) - lay.game_x0) / screen_w, (float(at.y) - lay.oy) / (lay.scale * screen_h));
            live_->controls(in_front ? &held : nullptr);
        }
        if (live_frame_) take_live_frame();
        const bool was_free = cam_.moved();
        if (!playing_ && !menu_.is_open()) poll(dt);
        if (cam_.moved() != was_free) panel_dirty_ = true;
        if (scene_dirty_) refresh();
        // (redrawn a few times a second at most: it is a picture of the whole window)
        // (the menu at once: it answers a key)
        if (panel_dirty_ && now - panel_drawn_ > std::chrono::milliseconds(menu_.is_open() ? 15 : 120)) draw_panel();

        // The editor: made anew every picture (not while the game goes; under
        // the menu as it is, answering nothing), and the picture in its hole
        if (dt > 0) fps_ = fps_ <= 0 ? 1 / dt : fps_ * 0.95f + 0.05f / dt;
        editor_.begin(float(std::clamp(client_h_ / 52, 13, 20)));
        if (editor_on()) draw_editor();
        if (menu_.is_open() && editor_.ok()) draw_options();
        const bool sights = playing_ && !menu_.is_open() && editor_.ok() && draw_sights();
        if (drag_ == Drag::None) presenter_.set_cursor_visible(!sights);
        editor_.end();
        place_picture();

        presenter_.frame([&](VkCommandBuffer cmd, VkImageView view, VkExtent2D extent) {
            renderer_.record(cmd, view, extent);
            if (ui_ok_) ui_.record(cmd, view, extent);
            editor_.record(cmd, view, extent);
        });
    }
    // A game that ran is parked first: its sound stops, what it keeps is written
    const bool ran = live_ != nullptr;
    if (log_) fclose(log_), log_ = nullptr;
    drop_spare();
    if (ran) live_->stop();
    devices_.shutdown();
    g_editor = nullptr;
    if (editor_.ok()) vkDeviceWaitIdle(presenter_.device());
    editor_.shutdown();
    if (ui_ok_) ui_.shutdown();
    renderer_.shutdown();
    presenter_.shutdown();
    if (ran) {   // (its thread cannot be ended, only left behind: no way out through main's own)
        fflush(stdout);
        ExitProcess(0);
    }
    return 0;
}

bool parse_args(int argc, char** argv, Args& args, std::string& error) {
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto value = [&](std::string& out) {
            if (i + 1 >= argc) {
                error = a + " needs a value";
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (a == "--help" || a == "-h" || a == "/?") {
            args.help = true;
        } else if (a == "--play") {
            args.play = true;
        } else if (a == "--game") {
            if (!value(args.game_dir)) return false;
        } else if (a == "--data") {
            if (!value(args.data_dir)) return false;
        } else if (a == "--textures") {
            if (!value(args.textures_dir)) return false;
        } else if (a == "--mod") {
            if (!value(args.mod)) return false;
        } else if (a == "--log-models") {
            if (!value(args.log_models)) return false;
        } else if (a == "--log-ids") {
            std::string ids;
            if (!value(ids)) return false;
            if (!nico::model_log_ids(ids, args.log_ids)) {
                error = "--log-ids takes models' ids with commas between them (0x1A2B3C,0x4D5E6F), not \"" + ids + "\"";
                return false;
            }
        } else if (a == "--msaa") {
            std::string n;
            if (!value(n)) return false;
            args.msaa = std::clamp(atoi(n.c_str()), 1, 8);
        } else if (a == "--aspect") {
            std::string v;
            if (!value(v)) return false;
            const size_t colon = v.find(':');
            const double over = colon == std::string::npos ? 1.0 : atof(v.c_str() + colon + 1);
            const double aspect = over > 0 ? atof(v.c_str()) / over : 0;
            if (!(aspect >= 1.0 && aspect <= 4.0)) {
                error = "--aspect takes a width over a height (16:9, 21:9, 4:3), not \"" + v + "\"";
                return false;
            }
            args.aspect = float(aspect);
            args.aspect_given = true;
        } else if (a.rfind("--", 0) == 0) {
            error = "unknown option " + a;
            return false;
        } else if (args.capture.empty()) {
            args.capture = a;
        } else {
            error = "one snapshot at a time";
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Args args;
    std::string error;
    if (!parse_args(argc, argv, args, error)) {
        fprintf(stderr, "%s\n\n%s", error.c_str(), usage().c_str());
        return 2;
    }
    if (args.help) {
        printf("%s", usage().c_str());
        return 0;
    }
    // (as they are from here: the viewer goes to work in the game's folder)
    args.capture = full_path(args.capture);
    args.game_dir = full_path(args.game_dir);
    args.data_dir = full_path(args.data_dir);
    args.textures_dir = full_path(args.textures_dir);
    args.mod = full_path(args.mod);
    if (!args.game_dir.empty() && !game_in(args.game_dir)) {
        report("There is no game this viewer knows in " + args.game_dir + ".\n\n" + usage(), true);
        return 1;
    }
    // On the heap: the 3D renderer alone is larger than is comfortable on the stack
    auto viewer = std::make_unique<Viewer>();
    return viewer->run(args);
}
