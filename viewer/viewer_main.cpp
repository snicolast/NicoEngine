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
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "editor.h"
#include "entities.h"
#include "free_view.h"
#include "imgui.h"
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
    // The editor (F2): the frame's Entities and the selected one's Inspector
    void draw_editor();
    void draw_entities(float x, float y, float w, float h);
    void draw_inspector(float x, float y, float w, float h);
    void say(const std::string& message, bool warning = false) {
        status_ = message;
        status_warning_ = warning;
        panel_dirty_ = true;
        printf("%s\n", message.c_str());
        fflush(stdout);
    }

    VkPresenter presenter_;
    nico::Renderer renderer_;
    UiOverlay ui_;
    Panel panel_;
    Editor editor_;
    bool show_editor_ = true;
    char entity_filter_[32] = {};
    int listed_ = -1;            // the selected model the Entities list last went to
    bool field_moving_ = false;  // the Inspector's offset is being dragged or typed in
    nico::Which field_which_;    // ...and what that edit is to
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
    return renderer_.layout(float(std::max(client_w_, 1)), float(std::max(client_h_, 1)));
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
    menu_.open(all_settings(), {{VK_F1, "opens this menu"},
                                {VK_F5, "holds the game"},
                                {VK_ESCAPE, "holds the game"},
                                {VK_TAB, "hides the panel"},
                                {VK_F7, "sets the picture's width"},
                                {VK_F11, "is full screen"},
                                {VK_F12, "takes a shot"},
                                {'M', "turns the Mod on and off"},
                                {'T', "turns the pack on and off"}},
               live ? live->pages() : std::vector<std::string>{});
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
    if (!live_->frame(pack_, base_)) return;
    log_models();
    if (!live_seen_) panel_dirty_ = true;
    live_seen_ = true;
    std::vector<nico::Image> images = live_->take_images();
    if (!images.empty()) renderer_.add_images(std::move(images));
    nico::world_up(base_, up_);
    scene_dirty_ = true;
    if (!playing_) panel_dirty_ = true;   // (going, the panel tells nothing of the frame)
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

// true: the key was the viewer's (Esc otherwise closes the window, F11 goes full screen)
bool Viewer::key(WPARAM vk, bool repeat) {
    // The game going: the keyboard is the cabinet's (the main loop reads it).
    // The viewer keeps F5 and Esc, which hold the game, the panel, the shot,
    // F7's width and F11's full screen
    if (menu_.is_open()) return menu_key(vk, repeat);
    if (playing_) {
        if (repeat) return vk != VK_F11;
        if (vk == VK_F1) toggle_menu();
        if (vk == VK_F5 || vk == VK_ESCAPE) play();
        if (vk == VK_TAB) show_panel_ = !show_panel_, panel_dirty_ = true;
        if (vk == VK_F7) next_width();
        if (vk == 'M') mod_on_ = !mod_on_, scene_dirty_ = panel_dirty_ = true;   // (not a key of the cabinet's)
        if (vk == 'T') toggle_pack();                                            // (nor this one)
        if (vk == VK_F12) {
            CreateDirectoryA("out", nullptr);
            presenter_.capture_next(strf("out/viewer_%llu_%d.bmp", (unsigned long long)base_.number, ++shots_));
        }
        return vk != VK_F11;
    }
    bool lens_key = vk == VK_OEM_PLUS || vk == VK_ADD || vk == VK_OEM_MINUS || vk == VK_SUBTRACT;
    if (repeat && !lens_key) return vk != VK_ESCAPE && vk != VK_F11;
    switch (vk) {
    case '1': opt_.mode = nico::Shading::Normal; break;
    case '2': opt_.mode = nico::Shading::Flat; break;
    case '3': opt_.mode = nico::Shading::Wire; break;
    case 'B': opt_.culled = !opt_.culled; break;
    case 'H':
        opt_.overlays = !opt_.overlays;
        if (opt_.solo >= 0 && !opt_.shows(base_, size_t(opt_.solo))) opt_.solo = -1;
        break;
    case 'K': opt_.behind = !opt_.behind; break;
    case 'T': toggle_pack(); break;
    case 'V': next_viewport(); break;
    case 'R': cam_.reset(); break;
    case VK_OEM_PLUS: case VK_ADD: widen(1.1f); break;
    case VK_OEM_MINUS: case VK_SUBTRACT: widen(1 / 1.1f); break;
    case 'F': focus(); break;
    case 'X': export_textures(); break;
    case 'O': ask_open_ = true; break;
    case 'M':
        end_move();
        mod_on_ = !mod_on_;
        measure();
        break;
    case 'C':
        end_move();
        one_copy_ = !one_copy_;
        scene_dirty_ = true;
        say(one_copy_ ? "An edit is to the selected copy alone (C: to every copy of the model)" : "An edit is to every copy of the model (C: to the selected copy alone)");
        break;
    case VK_DELETE: hide_selected(); break;
    case VK_BACK:
        if (GetKeyState(VK_CONTROL) < 0) clear_mod();
        else restore_selected();
        break;
    case 'Z': case 'Y':
        if (GetKeyState(VK_CONTROL) >= 0) return false;
        undo(vk == 'Y' || GetKeyState(VK_SHIFT) < 0);
        break;
    case VK_F1: toggle_menu(); break;
    case VK_F5: play(); break;
    case VK_F7: next_width(); break;
    case VK_TAB: show_panel_ = !show_panel_; break;
    case VK_F2: show_editor_ = !show_editor_; break;
    case VK_F12: {
        CreateDirectoryA("out", nullptr);
        std::string path = strf("out/viewer_%llu_%d.bmp", (unsigned long long)base_.number, ++shots_);
        presenter_.capture_next(path);
        say("Screenshot saved to " + path);
        break;
    }
    case VK_ESCAPE:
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

// The menu, in the place of the side panel: the pages along the top, the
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

// The editor's panels, at the window's right side the first time (where they
// are left is kept, NicoViewer-editor.ini): the frame's Entities above, the
// selected one's Inspector below. Either can be docked into the other
void Viewer::draw_editor() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::min(vp->WorkSize.x * 0.3f, 26 * ImGui::GetFontSize());
    const float x = vp->WorkPos.x + vp->WorkSize.x - w, half = vp->WorkSize.y / 2;
    draw_entities(x, vp->WorkPos.y, w, half);
    draw_inspector(x, vp->WorkPos.y + half, w, vp->WorkSize.y - half);
}

// Every model of the frame, by its viewport; a click selects it (as a click
// on it in the picture), and one selected in the picture is gone to here
void Viewer::draw_entities(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos({x, y}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({w, h}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Entities")) return ImGui::End();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", "Filter by id (hex)", entity_filter_, sizeof(entity_filter_));
    const std::vector<nico::EntityGroup> groups = nico::entity_groups(base_, entity_filter_);
    size_t listed = 0;
    for (const nico::EntityGroup& g : groups) listed += g.models.size();
    ImGui::TextDisabled("%zu of %zu models, %zu viewports", listed, base_.models.size(), groups.size());
    // (the selection changed in the picture: its viewport opens and the list goes to it)
    const int go_to = opt_.selected != listed_ ? opt_.selected : -1;
    listed_ = opt_.selected;
    if (ImGui::BeginChild("models")) {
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
            const bool open = ImGui::TreeNodeEx("view", ImGuiTreeNodeFlags_SpanAvailWidth, "Viewport %u  (%s, %zu)", g.view, role, g.models.size());
            if (open) {
                ImGuiListClipper clipper;
                clipper.Begin(int(g.models.size()));
                int at = -1;
                for (size_t k = 0; k < g.models.size(); k++)
                    if (int(g.models[k]) == go_to) at = int(k);
                if (at >= 0) clipper.IncludeItemByIndex(at);
                while (clipper.Step()) {
                    for (int k = clipper.DisplayStart; k < clipper.DisplayEnd; k++) {
                        const uint32_t i = g.models[size_t(k)];
                        const nico::Model& m = base_.models[i];
                        const bool hidden = mod_on_ && i < seen_.models.size() && seen_.models[i].hidden;
                        ImGui::PushID(int(i));
                        if (hidden) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
                        if (ImGui::Selectable(nico::entity_name(m).c_str(), opt_.selected == int(i))) {
                            nico::Pick pick;
                            pick.view = int(m.view);
                            pick.model = int(i);
                            select(pick);
                            listed_ = opt_.selected;   // (picked here: no need to go to it)
                        }
                        if (hidden) ImGui::PopStyleColor();
                        if (int(i) == go_to) ImGui::SetScrollHereY(0.3f);
                        ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.45f);
                        ImGui::TextDisabled("%u polygons%s", m.polygons, hidden ? ", hidden" : "");
                        ImGui::PopID();
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

// The selected model: what it is, its offset (a Mod's move along its own
// axes, dragged or typed), hidden or not, and its textures
void Viewer::draw_inspector(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos({x, y}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({w, h}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Inspector")) return ImGui::End();
    const nico::Model* m = selected();
    if (!m) {
        field_moving_ = false;
        ImGui::TextDisabled("Click a model in the picture, or one in Entities");
        return ImGui::End();
    }
    const nico::View& v = base_.views[m->view];
    ImGui::Text("Model %s", nico::entity_name(*m).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", m->id < 0x100000 ? "polygon RAM" : "VROM");
    ImGui::TextDisabled("%u polygons, %u vertices, %.1f m across", m->polygons, bounds_.vertices, bounds_.radius * 2);
    ImGui::TextDisabled("Viewport %u, priority %d%s", m->view, v.layer, role_name(v.role));
    ImGui::TextDisabled("Instance %08X, %zu of it in this frame", m->key, copies(m->id));

    ImGui::SeparatorText("Edit");
    if (ImGui::RadioButton("This copy", one_copy_) && !one_copy_) one_copy_ = true, scene_dirty_ = panel_dirty_ = true;
    ImGui::SameLine();
    if (ImGui::RadioButton("Every copy", !one_copy_) && one_copy_) one_copy_ = false, scene_dirty_ = panel_dirty_ = true;
    // The edit the fields show: the one being made, or else the one C says
    // a new change goes to
    const nico::Edit* e = field_moving_ ? mod_.find(field_which_) : one_copy_ ? own_edit() : mod_.find(nico::Which(m->id));
    bool hidden = false;
    for (const nico::Edit* any : {own_edit(), mod_.find(nico::Which(m->id))}) hidden |= any && any->hidden;
    if (ImGui::Checkbox("Hidden", &hidden)) hide_selected();
    float offset[3] = {0, 0, 0};
    if (e) memcpy(offset, e->move, sizeof(offset));
    const float before[3] = {offset[0], offset[1], offset[2]};
    const bool changed = ImGui::DragFloat3("Offset", offset, 0.01f, 0, 0, "%.2f m");
    ImGui::SetItemTooltip("Along the model's own axes: drag, or Ctrl+click to type");
    if (ImGui::IsItemActivated() && !field_moving_) {
        end_move();
        if (can_edit() && which(field_which_)) {
            history_.before(mod_);
            field_moving_ = true;
        }
    }
    if (changed && field_moving_) {
        const float by[3] = {offset[0] - before[0], offset[1] - before[1], offset[2] - before[2]};
        mod_.move(field_which_, by);
        measure();
        scene_dirty_ = panel_dirty_ = true;
    }
    if (ImGui::IsItemDeactivated() && field_moving_) {
        field_moving_ = false;
        const nico::Edit* done = mod_.find(field_which_);
        edited(done && done->moved() ? strf("Model 0x%06X moved %.2f, %.2f, %.2f along its own axes%s", m->id, done->move[0], done->move[1],
                                            done->move[2], field_which_.one() ? ": this copy alone" : "")
                                     : strf("Model 0x%06X back where the game has it", m->id));
    }
    if (ImGui::Button("As the game has it")) restore_selected();
    ImGui::SameLine();
    ImGui::BeginDisabled(!in_world(*m));
    if (ImGui::Button("Go to it")) focus();
    ImGui::EndDisabled();
    if (!mod_on_) ImGui::TextColored({1.0f, 0.45f, 0.38f, 1.0f}, "The Mod is off (M): the frame as the game makes it");

    ImGui::SeparatorText(textures_.empty() ? "No textures" : strf("Textures (%zu)", textures_.size()).c_str());
    if (!textures_.empty() && ImGui::BeginTable("textures", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("File");
        ImGui::TableSetupColumn("Size");
        ImGui::TableSetupColumn("Triangles");
        ImGui::TableHeadersRow();
        for (const nico::real3d::TextureUse& t : textures_) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(nico::real3d::texture_file_name(t.hash).c_str());
            if (t.in_pack) {
                ImGui::SameLine();
                ImGui::TextColored({0.47f, 0.85f, 0.56f, 1.0f}, "pack");
            }
            ImGui::TableNextColumn();
            ImGui::Text("%dx%d, format %u", t.word.w, t.word.h, t.word.format);
            ImGui::TableNextColumn();
            ImGui::Text("%u", t.triangles);
        }
        ImGui::EndTable();
        if (ImGui::Button("Save them (X)")) export_textures();
    }
    ImGui::End();
}

void Viewer::draw_panel() {
    panel_dirty_ = false;
    panel_drawn_ = std::chrono::steady_clock::now();
    if (!ui_ok_) return;
    if (menu_.is_open()) return draw_menu();
    if (!show_panel_ || client_w_ <= 0 || client_h_ <= 0) {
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
            if (e->moved()) edit += strf("%smoved %.2f, %.2f, %.2f", e->hidden ? ", " : "", e->move[0], e->move[1], e->move[2]);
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
    line("F2: the editor's panels (Entities, Inspector)", DIM);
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

        // The editor's panels: made anew every picture (not while the game goes or under the menu)
        editor_.begin(float(std::clamp(client_h_ / 52, 13, 20)));
        if (show_editor_ && !playing_ && !menu_.is_open()) draw_editor();
        editor_.end();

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
