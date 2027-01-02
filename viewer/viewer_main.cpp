// NicoEngine.exe: Nico Engine's editor, viewer and host of a running game.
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
// here knows a game: a game is a module of its own, loaded when its project
// is opened (host/game_module.h), or one of a list this build has compiled
// in (nico_games.h, made by CMakeLists.txt).
//
// A project is a game's folder, one at a time (viewer/projects.h): opened
// from File, from the start screen's recent ones, or given on the command
// line (NicoEngine.exe <the game's folder>). A snapshot does not say which
// game it is from: its folder does (the game's out/snap), and opening one
// opens its project. The viewer works in that game's folder, where
// data/vrom.bin is (the models kept in ROM), which it needs as the game
// does; what it writes (screenshots, exported textures) goes to the game's
// out/ too: nothing taken from a ROM is left in this repository.
//
// F5 runs the game itself (nico::Live, frame/source.h), in a build that has
// that game's program: the same window shows the frames as the game makes
// them, and the keyboard, a gamepad or a steering wheel is the cabinet's
// (input/sdl_devices.h reads the pads). F5 again holds the game: the
// frame it stopped on is then a frame like a snapshot's, for all the tools
// above. The game, started or not, is kept by
// viewer/game_session.h.
//
// A Mod (frame/mod.h) is laid over every frame before it is shown: the
// selected model is hidden or moved with the keyboard, the change is kept in
// a file of the engine's own (mods/<game>.txt beside the program) and the
// game goes on with it.
//
// A game's own program is this one too, without the editor (program.h,
// cmake/nico_player.cmake): the game of the folder it is in, from the start
// to the end, with a frontend of its own (frontend.h): a splash, a main menu,
// the options and a pause menu.
#include "viewer.h"
#include "smooth_check.h"
#include "picture_timer.h"
#include "refresh_clock.h"
#include "screen_options.h"
#include <cstdlib>
#include <cstring>

#include <shobjidl.h>

std::string usage() {
    if (viewer::PROGRAM.player)
        return std::string(viewer::PROGRAM.id) + " [--msaa N] [--aspect A:B] [--size WxH] [--set ID=VALUE]...\n"
               "\n"
               "  Opens at its main menu, full screen or in a window as its options have it (F11 or Alt+Enter: the other). Esc: the pause menu.\n" +
               (viewer::PROGRAM.debug ? "  F1: the engine's own options. Tab: the card of the controls.\n" : "") +
               "\n"
               "  --msaa N        samples per pixel: 1, 2, 4 or 8 (default: the options' Antialiasing)\n"
               "  --aspect A:B    how wide the picture may get in a wide window: 16:9, 21:9, 32:9 or 4:3\n"
               "  --size WxH      in a window, with that many pixels inside\n"
               "  --menu          at the main menu at once, without the splash\n"
               "  --set ID=VALUE  a setting for this run only, as the settings' file writes it\n";
    std::string games;
    for (const nico::Game* g : nico_games())
        games += std::string(games.empty() ? "" : ", ") + g->name + (nico_can_run(g) ? " (can run: F5)" : "");
    return "NicoEngine [snapshot.bin | FOLDER] [--play] [--game DIR] [--data DIR] [--textures DIR] [--mod FILE]\n"
           "           [--msaa N] [--aspect A:B] [--log-models FILE [--log-ids ID,ID...]]\n"
           "           [--shot FILE [--frames N] [--size WxH]] [--set ID=VALUE]...\n"
           "\n"
           "  Opens full screen. F11 or Alt+Enter switches to a window. P toggles the editor during play.\n"
           "\n"
           "  snapshot.bin    a snapshot saved by a game with F9 (out\\snap\\snap_<frame>.bin).\n"
           "                  Without it: the newest one of the projects opened last and the games that\n"
           "                  are found, or the start screen\n"
           "  FOLDER          a game's folder: its project opened, with its newest snapshot or none\n"
           "  --play          run the game itself at once, as F5 does (the snapshot's or the folder's\n"
           "                  game; with neither, the first game found that can run)\n"
           "  --game DIR      the folder of the game the snapshot is from, for one kept outside that\n"
           "                  game's own folder (default: the folder the snapshot is in)\n"
           "  --data DIR      the folder with vrom.bin (default: the game's data)\n"
           "  --textures DIR  the pack to look replacements up in (default: the game's textures)\n"
           "  --mod FILE      the Mod laid over the frames and changed by the edits (default:\n"
           "                  mods\\<game>.txt beside the program)\n"
           "  --msaa N        samples per pixel: 1, 2, 4 or 8 (default: the options' Antialiasing, 4)\n"
           "  --aspect A:B    how wide the picture may get in a wide window: 16:9 (default), 21:9,\n"
           "                  32:9, or 4:3 for the game's own screen. F7 goes round them\n"
           "  --log-models FILE  while the game runs, write where its models are to FILE, frame by\n"
           "                  frame (text). --log-ids 0x1A2B3C,0x4D5E6F: only those models\n"
           "  --shot FILE     the snapshot's picture alone, without the editor, saved to FILE (.bmp)\n"
           "                  once --frames N pictures were drawn (60), and the program ends. Nothing\n"
           "                  is asked and no message stops it: for scripts that compare pictures.\n"
           "                  --size WxH: the window's inside, in pixels\n"
           "  --set ID=VALUE  a setting for this run only, as the settings' file writes it\n"
           "                  (save\\nico_engine in the game's folder: fx_bloom=2). Any number of them\n"
           "\n"
           "Games in this build: " + games + "\n";
}

// How much Windows scales the screen the window is on (1: 100 %, 1.5: 150 %);
// no window: the main screen's
float screen_scale(HWND hwnd) {
    using ForWindow = UINT(WINAPI*)(HWND);
    using ForSystem = UINT(WINAPI*)();
    static const auto for_window = reinterpret_cast<ForWindow>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow")));
    static const auto for_system = reinterpret_cast<ForSystem>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForSystem")));
    const UINT dpi = hwnd && for_window ? for_window(hwnd) : for_system ? for_system() : 96;
    return dpi >= 96 ? float(dpi) / 96.0f : 1.0f;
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

// The game a folder is, of the ones compiled in: the one whose own program
// is there, or is named in the folder's hub.toml (a checkout that was never
// built). nullptr: none this build has
const nico::Game* game_in(const std::string& dir) {
    if (dir.empty() || !dir_exists(dir)) return nullptr;
    for (const nico::Game* g : nico_games())
        if (file_exists(dir + "/" + g->exe) || file_has(dir + "/hub.toml", std::string("\"") + g->exe + "\"")) return g;
    return nullptr;
}

// The text of a small file ("" when there is none)
static std::string read_text(const std::string& path) {
    std::string all;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char buf[4096];
        for (size_t n; all.size() < (1u << 20) && (n = fread(buf, 1, sizeof(buf), f)) > 0;) all.append(buf, n);
        fclose(f);
    }
    return all;
}

std::string module_of(const std::string& dir) {
    if (dir.empty()) return "";
    std::string named = viewer::module_named(read_text(dir + "\\" + viewer::PROJECT_FILE));
    if (named.empty()) return "";
    std::replace(named.begin(), named.end(), '/', '\\');
    const bool whole = named.size() > 1 && (named[1] == ':' || (named[0] == '\\' && named[1] == '\\'));
    return full_path(whole ? named : dir + "\\" + named);
}

bool is_project(const std::string& dir) { return dir_exists(dir) && (!module_of(dir).empty() || game_in(dir)); }

// (beside the program: the projects are the engine's, not a game's)
static std::string recent_file() { return exe_folder() + "NicoEngine-projects.txt"; }

std::vector<viewer::Recent> recent_projects() { return viewer::read_recent(read_text(recent_file())); }

// Windows' own dialog for a folder: IFileOpenDialog, picking folders. Its
// names are written out here, so any compiler's libraries do
std::string pick_folder(HWND owner, const std::string& start, const char* title) {
    static const GUID file_open_dialog = {0xDC1C5A9C, 0xE88A, 0x4DDE, {0xA5, 0xA1, 0x60, 0xF8, 0x2A, 0x20, 0xAE, 0xF7}};
    static const GUID i_file_open_dialog = {0xD57C7288, 0xD4AD, 0x4768, {0xBE, 0x02, 0x9D, 0x96, 0x95, 0x32, 0xD9, 0x60}};
    static const GUID i_shell_item = {0x43826D1E, 0xE718, 0x42EE, {0xBC, 0x55, 0xA1, 0xE2, 0x61, 0xC3, 0x7B, 0xFE}};
    auto wide = [](const std::string& text) {
        std::wstring out(size_t(MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, nullptr, 0)), L'\0');
        if (!out.empty()) MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, out.data(), int(out.size()));
        if (!out.empty()) out.pop_back();
        return out;
    };
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(file_open_dialog, nullptr, CLSCTX_INPROC_SERVER, i_file_open_dialog, reinterpret_cast<void**>(&dialog))))
        return "";
    DWORD options = 0;
    dialog->GetOptions(&options);
    // (the current folder stays: the game's, where its files are looked for)
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    dialog->SetTitle(wide(title).c_str());
    if (!start.empty()) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(wide(start).c_str(), nullptr, i_shell_item, reinterpret_cast<void**>(&folder)))) {
            dialog->SetFolder(folder);
            folder->Release();
        }
    }
    std::string picked;
    IShellItem* item = nullptr;
    if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            const int n = WideCharToMultiByte(CP_ACP, 0, path, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                picked.resize(size_t(n));
                WideCharToMultiByte(CP_ACP, 0, path, -1, picked.data(), n, nullptr, nullptr);
                picked.pop_back();
            }
            CoTaskMemFree(path);
        }
        item->Release();
    }
    dialog->Release();
    return picked;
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
        if (is_project(dir)) return dir;
    return "";
}

// The folder of a game this build was made without, when the file is in a
// game's out/snap (where every game saves its snapshots with F9) and that
// folder is no game's it has. "" otherwise. Read as the game in hand's, such
// a snapshot would take its models from another game's ROM: broken polygons
std::string unknown_game_folder_of(const std::string& file) {
    const std::string snap = parent_of(file), out = parent_of(snap);
    if (_stricmp(base_name(snap).c_str(), "snap") != 0 || _stricmp(base_name(out).c_str(), "out") != 0) return "";
    const std::string dir = parent_of(out);
    return dir.empty() || is_project(dir) ? "" : dir;
}

// The folders of the games, where they can be found without being told: the
// projects opened last, the ones build_engine.bat wrote down
// (viewer_game_<game>.txt next to the program), each game's usual folder
// beside the program's, and the current folder or the program's when a game is there
std::vector<std::string> known_folders() {
    std::vector<std::string> found;
    auto add = [&](const std::string& dir) {
        if (!is_project(dir)) return;
        std::string full = full_path(dir);
        if (std::none_of(found.begin(), found.end(), [&](const std::string& had) { return viewer::same_folder(had, full); })) found.push_back(full);
    };
    for (const viewer::Recent& r : recent_projects()) add(r.dir);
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


static bool g_no_boxes = false;   // --shot: an error is said in the console alone (a script waits for the program)

void report(const std::string& message, bool error) {
    fprintf(error ? stderr : stdout, "%s\n", message.c_str());
    fflush(error ? stderr : stdout);
    if (error && !g_no_boxes) MessageBoxA(nullptr, message.c_str(), viewer::PROGRAM.name, MB_OK | MB_ICONERROR);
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
static WNDPROC g_window_proc = nullptr;
// The editor's panels see every message first (a click on a panel is not a click on the picture)
static Editor* g_editor = nullptr;

static LRESULT CALLBACK alt_filter(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_editor && g_editor->message(hwnd, msg, wp, lp)) return 0;
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_KEYMENU && lp == 0) return 0;
    if (msg == WM_SYSCHAR && wp != VK_SPACE) return 0;
    return CallWindowProcA(g_window_proc, hwnd, msg, wp, lp);
}

// What a view is to a camera that moves, as the console and the editor tell it
const char* role_name(nico::View::Role role) {
    switch (role) {
    case nico::View::Role::World: return " (the game world)";
    case nico::View::Role::WithWorld: return " (drawn with the world)";
    case nico::View::Role::Backdrop: return " (far away: turns with the camera)";
    case nico::View::Role::Overlay: break;
    }
    return "";
}


nico::Layout Viewer::layout() const {
    if (area_[2] < 1 || area_[3] < 1) return renderer_.layout(float(std::max(client_w_, 1)), float(std::max(client_h_, 1)));
    nico::Layout lay = renderer_.layout(area_[2], area_[3]);   // (in the editor's hole)
    lay.ox += area_[0];
    lay.oy += area_[1];
    return lay;
}

bool Viewer::mouse_on_picture() const {
    POINT at{};
    if (!GetCursorPos(&at) || !ScreenToClient(presenter_.hwnd(), &at)) return false;
    if (area_[2] >= 1 && (float(at.x) < area_[0] || float(at.y) < area_[1] || float(at.x) >= area_[0] + area_[2] || float(at.y) >= area_[1] + area_[3]))
        return false;
    return !editor_.wants_mouse();   // (a window of the editor's over the picture)
}

const nico::Model* Viewer::selected() const {
    return opt_.selected >= 0 && size_t(opt_.selected) < base_.models.size() ? &base_.models[size_t(opt_.selected)] : nullptr;
}

// The snapshot's frame, made by the game's adapter, with the pictures of the
// texture pack it names
void Viewer::build_scene() {
    if (session_.on_frame()) {   // (the frame the game is held on, made again)
        take_live_frame();
        return;
    }
    // (the skies as the game has them set, there in a snapshot too)
    if (nico::Live* live = session_.live()) source_->skies(live->skies());
    // (a texture with a shadow painted in drawn without it, where the renderer casts the sun's)
    source_->lighting(lighting());
    source_->whole(whole_ > 0, whole_ > 1);
    source_->frame(pack_, base_);
    std::vector<nico::Image> images = source_->take_images();
    if (!images.empty()) renderer_.add_images(std::move(images));
    nico::world_up(base_, up_);
    scene_dirty_ = true;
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

// The page of the options with what is the editor's own (in a game's own
// program, of the letters and the buttons of its menus)
const char* const EDITOR_PAGE = viewer::PROGRAM.player ? "Menus" : "Editor";

// What the program itself lets a player set
std::vector<nico::Setting> Viewer::own_settings() const {
    using nico::Setting;
    std::vector<Setting> out;
    // (each on the page and under the heading said last)
    const char* page = "Experience";
    const char* section = "";
    auto add = [&](const char* id, const char* label, Setting::Kind kind, int value, int initial, const char* hint) -> Setting& {
        Setting& s = out.emplace_back();
        s.id = id, s.group = page, s.section = section, s.label = label, s.kind = kind, s.value = value, s.initial = initial, s.hint = hint;
        return s;
    };
    if (viewer::PROGRAM.player) {
        Setting& which = add("experience", "Experience", Setting::Kind::Choice, int(experience_), 0,
                             "The game with a main menu and the new graphics, or as it was in the arcade");
        which.choices = {"PC edition", "Arcade original"};
        const std::string kept = " Each experience keeps its own picture; the sound, the controls and the guns are the same for both";
        which.hints = {"The PC version: the main menu, and the picture with the new graphics." + kept,
                       "The arcade game as it was: no menu, straight to the attract, START (1 or a gamepad) to play, the original 4:3 look. Esc pauses." + kept};
    }
    page = "Picture", section = "Display";
    int width = 0;
    for (int i = 0; i < int(std::size(WIDTHS)); i++)
        if (std::fabs(WIDTHS[i].aspect - aspect_) < std::fabs(WIDTHS[width].aspect - aspect_)) width = i;
    Setting& widest = add("widest_picture", "Widest picture", Setting::Kind::Choice, width, 1, "How wide the picture may get in a wide window. 4:3 is the game's own screen");
    for (const auto& w : WIDTHS) widest.choices.push_back(w.name);
    if (viewer::PROGRAM.player) {
        widest.choices[0] += " (original)";
        widest.hints = {"The arcade's own 4:3 picture: black bars at the sides of a wider screen",
                        "The 3D view at most 16:9 wide: black bars at the sides of a wider screen",
                        "The 3D view at most 21:9 wide: fills ultrawide monitors (2560 x 1080, 3440 x 1440)",
                        "The 3D view at most 32:9 wide: fills any screen, super ultrawide monitors too (5120 x 1440, 3840 x 1080)"};
        Setting& mode = add("display_mode", "Mode", Setting::Kind::Choice, display_mode_, 1, "");
        mode.choices = {"Window", "Borderless", "Fullscreen"};
        mode.hints = {"A window you can move (F11 or Alt+Enter: full screen)",
                      "Full screen at the desktop's resolution, the monitor left as it is: quick to switch to other windows",
                      "Exclusive full screen: the monitor switches to the Resolution below while the game runs"};
        Setting& size = out.emplace_back(screen_size());
        size.group = page, size.section = section;
        Setting& vsync = add("vsync", "Vsync", Setting::Kind::Choice, vsync_, 1, "");
        vsync.choices = {"Off", "On", "Adaptive"};
        vsync.hints = {"Each picture goes out as soon as it is drawn, without waiting for the monitor: the guns answer sooner, it may tear without G-SYNC or FreeSync",
                       "Pictures in step with the monitor's refreshes: no tearing, and the most even motion",
                       "In step with the refreshes while the game keeps up; a late picture goes out at once (less stutter, it may tear then)"};
        add("background_fps", "Background FPS", Setting::Kind::Switch, background_fps_, 1,
            "On: 30 pictures a second at most while another window is in front (less work for the graphics card)");
    }
    add("motion_smooth", "Motion Smooth", Setting::Kind::Switch, smooth_, 1,
        "The pictures between the game's frames drawn as things move, at the screen's own rate (the picture a frame behind the game)");
    Setting& fps = add("max_fps", "Max FPS", Setting::Kind::Choice, max_fps_, 0,
                       viewer::PROGRAM.player ? "Pictures a second at most with Motion Smooth. With Vsync, in whole refreshes (60 on a 120 Hz monitor: every other one). "
                                                "Unlimited, without Vsync: as many as the graphics card can. Lower: less work for it"
                                              : "Pictures drawn a second at most with Motion Smooth; the screen's other refreshes show the one before again. Less work for the graphics card");
    for (const int m : viewer::MAX_FPS)
        if (m >= 0 || viewer::PROGRAM.player) fps.choices.push_back(max_fps_name(m)), fps.numbers.push_back(m);   // (the editor always waits for the screen)
    if (can_sync()) {
        const bool ready = vsync_ && std::abs(screen_hz_ * GAME_FRAME_SECONDS - 1.0) < 0.015;
        const std::string hint =
            !sync_monitor_ ? "For a monitor set to about 57.5 Hz: one frame of the game for each refresh, as emulators synced to it do. Nothing is drawn between them"
            : ready        ? "One frame of the game for each refresh of the monitor"
                           : strf("Waiting for a monitor at 57 or 58 Hz with Vsync on (now %.0f Hz): the game keeps its own clock", screen_hz_);
        add("sync_monitor", "Sync to monitor", Setting::Kind::Switch, sync_monitor_, 0, hint.c_str());
    }

    section = "Quality";
    const bool fxaa = viewer::PROGRAM.player && msaa_ == 0 && extras_.fxaa;
    Setting& msaa = add("msaa", "Antialiasing", Setting::Kind::Choice, fxaa ? AA_FXAA : msaa_, first_antialiasing(),
                        "The edges of the 3D smoothed. MSAA: the more samples the smoother and the slower. DLAA and DLSS: NVIDIA's "
                        "(an RTX card); DLSS draws the 3D smaller and upscales it, for more speed");
    for (const Step& m : MSAA_STEPS) msaa.choices.push_back(std::string("MSAA ") + m.name);
    msaa.choices[0] = "Off";
    for (const char* d : DLSS_STEPS) msaa.choices.push_back(d);
    if (viewer::PROGRAM.player) {   // (FXAA among them, after Off)
        for (int i = 0; i < AA_COUNT; i++) msaa.numbers.push_back(i);
        msaa.choices.insert(msaa.choices.begin() + 1, "FXAA"), msaa.numbers.insert(msaa.numbers.begin() + 1, AA_FXAA);
        msaa.hints = {"No edge smoothing: the fastest, with jagged edges",
                      "Edge smoothing over the finished picture: nearly free, for older cards and integrated graphics; a little softer",
                      "Classic edge smoothing, 2 samples a pixel: the lightest",
                      "Classic edge smoothing, 4 samples a pixel",
                      "Classic edge smoothing, 8 samples a pixel: smoother, and it costs more",
                      "NVIDIA DLAA: the cleanest edges, at full size (an RTX card)",
                      "NVIDIA DLSS: draws the 3D smaller and sharpens it back; much faster, nearly as sharp (an RTX card)",
                      "NVIDIA DLSS: draws the 3D smaller still and sharpens it back; faster, slightly softer (an RTX card)",
                      "NVIDIA DLSS: draws the 3D at half size and sharpens it back; for 4K or slower cards (an RTX card)",
                      "NVIDIA DLSS: draws the 3D at a third of the size; the fastest, the softest (an RTX card)"};
    }
    Setting& model = add("dlss_model", "DLSS model", Setting::Kind::Choice, dlss_model_, 0,
                         "The model DLAA and DLSS use. Auto: K for DLAA, Quality and Balanced, M for Performance, L for Ultra "
                         "Performance (K for all on an RTX 20 or 30)");
    for (const char* m : DLSS_MODELS) model.choices.push_back(m);
    Setting& shadow = add("shadow_map_quality", "Shadow map", Setting::Kind::Choice,
                          int(renderer_.shadow_map_quality()), int(nico::ShadowMapQuality::High),
                          "Sun shadows without ray tracing. Performance uses less GPU memory and can soften thin shadows.");
    shadow.choices = {"High (4096)", "Performance (2048)"};
    Setting& filtering = add("texture_filtering", "Texture filtering", Setting::Kind::Choice, filtering_, FILTER_FIRST,
                             "Textures seen at a slant kept sharp (anisotropic). Off: no mipmaps, the board's own sharp, shimmering look");
    for (const Step& f : FILTER_STEPS) filtering.choices.push_back(f.name);
    Setting& scale = add("render_scale", "Render scale", Setting::Kind::Level, render_scale_, 100,
                         "The 3D drawn at this share of the window's size each way: more is sharper and slower");
    scale.least = SCALE_LEAST, scale.most = SCALE_MOST, scale.step = SCALE_STEP, scale.unit = "%";

    if (has_pack_) {
        section = "HD pack";
        add("hd_textures", "HD textures", Setting::Kind::Switch, pack_.textures, 1,
            "The pack's textures in the place of the game's (in Sega Rally 2, the cars' liveries)");
        add("hd_screen", "HD HUD and texts", Setting::Kind::Switch, pack_.screen, 1, "The pack's sharp letters, and its pictures for the dials, the signs and the titles");
    }

    // The editor's own, a page of theirs (the last of the settings' pages: all_settings)
    page = EDITOR_PAGE, section = "";
    const bool player = viewer::PROGRAM.player;
    if (!player) {
        add("play_in_editor", "Play in the editor", Setting::Kind::Switch, play_in_editor_, 0,
            "A game that plays stays in the editor's picture, its panels around it; off: it has the whole window");
        Setting& font = add("editor_font", "Font", Setting::Kind::Choice, editor_font_, Editor::Inter,
                            "The editor's own letters. Inter: the program's own typeface. Windows: Segoe UI, as Windows' own programs");
        font.choices = {"Inter", "Windows"};
    }
    Setting& size = add("editor_size", "Text size", Setting::Kind::Level, text_size_, TEXT_SIZE,
                        player ? "How tall the menus' letters are" : "How tall the editor's letters are");
    size.least = TEXT_SIZE_LEAST, size.most = TEXT_SIZE_MOST, size.step = 1, size.unit = " px";
    if (Editor::text_looks() && !player) {
        Setting& text = add("editor_text", "Text", Setting::Kind::Choice, text_look_, Editor::Soft,
                            "How the letters are fitted to the screen's pixels. Soft: not fitted, the font's own shapes. Natural: in height, "
                            "the space between them as the font has it. Sharp: their stems on whole pixels too, which sets them a little wider");
        text.choices = {"Sharp", "Natural", "Soft"};
    }
    Setting& prompts = add("button_prompts", "Button prompts", Setting::Kind::Choice, button_prompts_, 0,
                           "How a pad's buttons are named and drawn in the menus and the help. Auto: as the pad in hand has them "
                           "(cross, circle, square and triangle on a DualShock or a DualSense; A, B, X and Y on any other)");
    prompts.choices = {"Auto", "Xbox", "PlayStation"};
    if (player) {
        page = "Sound";
        add("menu_music", "Menu music", Setting::Kind::Switch, menu_music_, 1, "Music in the main menu, at the sound's volume");
    }
    // The renderer's extras, a page of their own
    for (Setting& s : nico::extras_settings(extras_, first_extras(), renderer_.ray_queries(), game_ ? game_->touches : 0u)) out.push_back(std::move(s));
    std::erase_if(out, [](const Setting& s) { return viewer::left_out(viewer::PROGRAM.without, s.id) || (viewer::PROGRAM.player && s.id == "fx_fxaa"); });
    if (experience_ == viewer::Experience::Arcade)
        for (Setting& s : out) viewer::of_the_look(s.id, &s.initial);
    return out;
}

// The extras where a player never said: all of them for a game they were
// made for, none for another (nor for the arcade original, whose 2D is in the
// square pixels the board drew)
nico::Extras Viewer::first_extras() const {
    if (experience_ == viewer::Experience::Arcade) return {.smooth_2d = false};
    nico::Extras e = nico::Extras::started(game_ ? game_->extras : 0u);
    // (and the 2D filter and the colour saturation the game is calibrated with: its look.h)
    if (game_) e.smooth_2d = look_saved_.smooth_2d;
    if (game_) e.saturation = int(std::lround(std::clamp(look_saved_.saturation, 0.0f, 2.0f) * 100.0f));
    e.fxaa = first_antialiasing() == AA_FXAA && !args_.msaa_given;
    return e;
}

std::vector<nico::Setting> Viewer::all_settings() {
    std::vector<nico::Setting> all = own_settings();
    if (nico::Live* live = session_.live())
        for (nico::Setting& s : live->settings()) all.push_back(std::move(s));
    // (the editor's page after the game's: what is about the game comes first)
    std::stable_partition(all.begin(), all.end(), [](const nico::Setting& s) { return s.group != EDITOR_PAGE; });
    return all;
}

// One of the program's own set. false: it is not one of them
bool Viewer::set_own(const std::string& id, int value) {
    if (id == "experience") {
        set_experience(viewer::Experience(value != 0));
        return true;
    }
    if (id == "hd_textures" || id == "hd_screen") {
        (id == "hd_textures" ? pack_.textures : pack_.screen) = value != 0;
        // (the same models in the same order: the selection stays. A game that
        // goes, or is held under the menu, takes it with its next frame)
        if (!session_.playing() && source_ && (session_.on_frame() || !capture_path_.empty())) build_scene();
        return true;
    }
    if (id == "widest_picture") {
        if (value >= 0 && value < int(std::size(WIDTHS))) set_width(WIDTHS[value].aspect);
        return true;
    }
    if (id == "msaa" || id == "dlss_model" || id == "shadow_map_quality" || id == "texture_filtering" || id == "render_scale" || id == "motion_smooth" || id == "max_fps" || id == "sync_monitor" || id == "vsync" ||
        id == "background_fps") {
        set_quality(id, value);
        return true;
    }
    if (id == "display_mode" || id == "resolution") {
        // (in borderless only its first value can be given to it, with the page's: never said)
        if (id == "resolution") size_ = display_mode_ == 1 && value == desktop_ ? 0 : value;
        else if (value >= 0 && value <= 2) display_mode_ = value;
        if (id == "display_mode" || display_mode_ != 1) set_screen();   // (borderless is as large as the desktop, whatever it says)
        return true;
    }
    if (id == "menu_music") {
        menu_music_ = value != 0;
        return true;
    }
    if (id == "play_in_editor") {
        play_in_editor_ = value != 0;   // (the picture's place follows with the next picture: place_picture)
        return true;
    }
    if (id == "editor_font") {
        if (value >= 0 && value < Editor::FONTS) editor_.set_font(editor_font_ = value);
        return true;
    }
    if (id == "editor_size") {
        text_size_ = std::clamp(value, TEXT_SIZE_LEAST, TEXT_SIZE_MOST);   // (drawn with it once the mouse's button is up: the main loop)
        return true;
    }
    if (id == "editor_text") {
        if (value >= 0 && value < Editor::TEXTS) editor_.set_text(text_look_ = value);
        return true;
    }
    if (id == "button_prompts") {
        if (value >= 0 && value <= 2) button_prompts_ = value;
        note_pad_style();
        return true;
    }
    if (nico::set_extra(extras_, id, value)) {
        nico::set_touches_on(nico::touches_of(extras_));   // (the game swaps in what it draws with them: NicoHost::touches_on)
        scene_dirty_ = true;   // (the renderer has them with the next picture: refresh)
        // (the sun and its shadows: a game's builder may light its world to fit, and its textures with shadows painted in)
        if ((id == "fx_shadows" || id == "fx_sun") && !session_.playing() && source_ && (session_.on_frame() || !capture_path_.empty())) build_scene();
        return true;
    }
    return false;
}

// Motion Smooth's clock (smooth_pace.h): on by the time since the last
// picture, and the game's next frame taken once it is at the one in hand
void Viewer::step_pace(float dt) {
    pace_.step(dt, GAME_FRAME_SECONDS);
    if (!pace_.due()) return;
    const uint64_t before = base_.number;
    if (!take_live_frame() || (pace_.on && base_.number == before)) pace_.missed();
}

// The other experience from now on, the game going on: its own picture, as it
// was kept or as it first is
void Viewer::set_experience(viewer::Experience e) {
    if (e == experience_) return;
    experience_ = e;
    front_.arcade = e == viewer::Experience::Arcade;
    if (session_.running()) session_.running()->experience(front_.arcade ? NICO_EXPERIENCE_ARCADE : NICO_EXPERIENCE_PC);
    for (const nico::Setting& s : own_settings()) {
        if (s.fixed || !viewer::of_the_look(s.id)) continue;
        if ((s.id == "msaa" && args_.msaa_given) || (s.id == "widest_picture" && args_.aspect_given)) continue;   // (--msaa, --aspect: for the whole run)
        const auto it = saved_.find(viewer::kept_as(s.id, e));
        const int value = it != saved_.end() && s.takes(it->second) ? it->second : s.initial;
        if (value != s.value) set_own(s.id, value);
    }
}

// The picture's quality (the Picture page), from the next picture on
void Viewer::set_quality(const std::string& id, int value) {
    if (id == "msaa" && value >= 0 && (value < AA_COUNT || (viewer::PROGRAM.player && value == AA_FXAA))) {
        if (viewer::PROGRAM.player) extras_.fxaa = value == AA_FXAA, scene_dirty_ = true;
        msaa_ = value == AA_FXAA ? 0 : value;
        apply_antialiasing();
    } else if (id == "dlss_model" && value >= 0 && value < int(std::size(DLSS_MODELS))) {
        dlss_model_ = value;
        if (msaa_ >= AA_DLSS_FIRST) apply_antialiasing();
    } else if (id == "shadow_map_quality" && (value == 0 || value == 1)) {
        renderer_.set_shadow_map_quality(nico::ShadowMapQuality(value));
    } else if (id == "texture_filtering" && value >= 0 && value < int(std::size(FILTER_STEPS))) {
        filtering_ = value;
        renderer_.set_filtering(FILTER_STEPS[value].value);
    } else if (id == "motion_smooth") {
        smooth_ = value != 0;
    } else if (id == "max_fps") {
        max_fps_ = value;
    } else if (id == "sync_monitor") {
        sync_monitor_ = value != 0;
    } else if (id == "vsync" && value >= 0 && value <= 2) {
        vsync_ = value;
        presenter_.set_vsync(value);
    } else if (id == "background_fps") {
        background_fps_ = value != 0;
    } else if (id == "render_scale") {
        render_scale_ = std::clamp(value, SCALE_LEAST, SCALE_MOST);
        renderer_.set_render_scale(float(render_scale_) / 100.0f);
    }
}

// The refresh rate of the screen a window is on, in Hz (0: unknown)
static float screen_hz(HWND window) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) || dm.dmDisplayFrequency <= 1) return 0;
    return float(dm.dmDisplayFrequency);
}

std::string Viewer::max_fps_name(int fps) const {
    if (fps < 0) return "Unlimited";
    if (fps > 0) return std::to_string(fps);
    return screen_hz_ > 0 ? strf("Monitor (%.0f)", screen_hz_) : "Monitor";
}

// Resolution, as the options have it now: the monitor's sizes, and the one
// the picture has where none of them was chosen
nico::Setting Viewer::screen_size() const {
    nico::Setting s;
    s.id = "resolution", s.label = "Resolution", s.kind = nico::Setting::Kind::Choice;
    const int inside = viewer::size_number(client_w_, client_h_);
    s.value = size_ ? size_ : display_mode_ == 0 && inside ? inside : desktop_;
    s.initial = desktop_;
    s.numbers = sizes_;
    for (const int n : {s.value, s.initial})
        if (std::find(s.numbers.begin(), s.numbers.end(), n) == s.numbers.end()) s.numbers.push_back(n);
    std::sort(s.numbers.begin(), s.numbers.end());
    for (const int n : s.numbers) s.choices.push_back(viewer::size_name(n));
    s.unit = viewer::size_name(desktop_);   // (what borderless shows in its place: viewer::tell_idle)
    s.hint = display_mode_ == 2 ? "The size the monitor switches to while the game runs"
             : size_ && inside && (std::abs(client_w_ - viewer::size_w(size_)) > 2 || std::abs(client_h_ - viewer::size_h(size_)) > 2)
                 ? "The size of the window's picture: shown at " + viewer::size_name(inside) + ", to fit on the desktop"
                 : "The size of the window's picture";
    return s;
}

// The window's mode and size, before there is a window: as the settings'
// file of this program has them, or as --set says for this run
void Viewer::load_screen() {
    nico::SettingValues kept;
    nico::load_settings(exe_folder() + SETTINGS_FILE, kept);
    for (const auto& [id, value] : args_.set) kept[id] = value;
    auto of = [&](const char* id, int least, int most, int first) {
        const auto it = kept.find(id);
        return it != kept.end() && it->second >= least && it->second <= most ? it->second : first;
    };
    display_mode_ = of("display_mode", 0, 2, display_mode_);
    size_ = of("resolution", viewer::size_number(320, 200), viewer::size_number(99999, 9999), 0);
    vsync_ = of("vsync", 0, 2, vsync_);
    // (and the samples a pixel has: the renderer's pipelines are compiled for them, once)
    if (args_.msaa_given) return;
    const bool arcade = of("experience", 0, 1, 0) != 0;
    const int edges = of(viewer::kept_as("msaa", arcade ? viewer::Experience::Arcade : viewer::Experience::Pc).c_str(), 0, AA_FXAA, arcade ? 0 : first_antialiasing());
    msaa_ = edges < AA_DLSS_FIRST ? edges : 0;   // (FXAA and NVIDIA's: one)
}

// ...and the window put so, before anything is shown in it but the wait
void Viewer::start_screen() {
    look_at_monitor();
    if (size_) size_ = viewer::nearest_size(sizes_, size_);
    if (display_mode_ == 1 && size_ == desktop_) size_ = 0;
    if (keeps_screen_ && (display_mode_ == 2 || (display_mode_ == 0 && size_))) set_screen();
}

void Viewer::set_screen() {
    presenter_.set_mode(display_mode_, viewer::size_w(size_), viewer::size_h(size_));
    if (display_mode_ == 0) sized_ = size_;
}

// The sizes the monitor has and the desktop's. true: not what they were
bool Viewer::look_at_monitor() {
    bool changed = false;
    if (HMONITOR on = MonitorFromWindow(presenter_.hwnd(), MONITOR_DEFAULTTONEAREST); on != sizes_of_) {
        sizes_of_ = on;
        sizes_.clear();
        for (const auto& [w, h] : presenter_.display_modes())
            if (const int n = viewer::size_number(w, h)) sizes_.push_back(n);
        changed = true;
    }
    if (presenter_.mode() != 2) {   // (the monitor as the desktop has it)
        const RECT m = presenter_.monitor_rect();
        if (const int n = viewer::size_number(m.right - m.left, m.bottom - m.top); n != desktop_) desktop_ = n, changed = true;
    }
    return changed;
}

// What changed the window from outside the options (F11, another monitor, a
// full-screen mode the monitor did not take), taken by them and kept
void Viewer::note_screen(bool resized) {
    if (!viewer::PROGRAM.player) return;
    bool changed = look_at_monitor() || resized;
    if (presenter_.mode() != display_mode_) {
        display_mode_ = presenter_.mode();
        // (a window for the first time since a size was chosen: that large, where the desktop has the room)
        if (keeps_screen_ && display_mode_ == 0 && size_ && sized_ != size_ && size_ < desktop_) set_screen();
        if (keeps_screen_) keep("display_mode", display_mode_);
        changed = true;
    }
    if (changed && menu_.is_open()) menu_.refresh("display_mode", display_mode_), menu_.refresh(screen_size());
}

// Antialiasing as chosen (msaa_, dlss_model_), from the next picture on.
// DLAA or DLSS is looked at once the renderer has tried it (aa_check_)
void Viewer::apply_antialiasing() {
    const bool dlss = msaa_ >= AA_DLSS_FIRST;
    const int without = first_antialiasing() == AA_FXAA ? 0 : MSAA_FIRST;   // (what is drawn where the card has no DLSS)
    renderer_.set_antialiasing(MSAA_STEPS[dlss ? without : msaa_].value, dlss ? msaa_ - AA_DLSS_FIRST : -1, dlss_model_);
    aa_check_ = dlss;
}

std::string Viewer::antialiasing_name() const {
    if (msaa_ >= AA_DLSS_FIRST)
        return strf("%s (model %s, 3D drawn at %.0f%% each way)", DLSS_STEPS[msaa_ - AA_DLSS_FIRST], DLSS_MODELS[dlss_model_],
                    100.0f * renderer_.drawn_share());
    return msaa_ == 0 && extras_.fxaa ? "FXAA" : strf("MSAA %d", MSAA_STEPS[msaa_].value);
}

// The settings file of the game in hand: what it has is given to the program
// and to the game, each its own. (--aspect wins over the width it has)
void Viewer::load_settings() {
    saved_.clear();
    const bool settings = nico::load_settings(SETTINGS_FILE, saved_);
    // (the controls that are keys, by name: over what the settings' file had of them, from before)
    nico::SettingValues controls;
    const bool keys = nico::load_controls(CONTROLS_FILE, controls);
    if (!settings && !keys) return;
    if (settings) printf("Settings: %s\n", SETTINGS_FILE.c_str());
    if (keys) printf("Controls: %s\n", CONTROLS_FILE.c_str());
    for (const auto& [id, value] : controls) saved_[id] = value;
    // (the experience first: it says which picture is read, and how it is where none was kept)
    if (const auto it = saved_.find("experience"); viewer::PROGRAM.player && it != saved_.end()) set_experience(viewer::Experience(it->second != 0));
    // (Crosshair was one list with Off in it before its style was a row of its own)
    if (const auto look = saved_.find("sight"); look != saved_.end() && look->second > 1) {
        if (!saved_.count("sight_style")) saved_["sight_style"] = look->second - 1;
        look->second = 1;
    }
    const std::vector<nico::Setting> all = all_settings();
    // (a key that is always the same now, which the players had changed before: their own key's row has it)
    for (const char* id : {"key_coin", "key_start"}) {
        const auto old = saved_.find(id);
        const std::string own = std::string("p1_") + (id[4] == 'c' ? "coin" : "start");
        const bool fixed = std::any_of(all.begin(), all.end(), [&](const nico::Setting& s) { return s.id == id && s.fixed; });
        if (old == saved_.end() || !fixed) continue;
        if (!saved_.count(own) && old->second != (id[4] == 'c' ? '5' : '1')) saved_[own] = old->second;
        saved_.erase(old);
    }
    // (Max FPS was the place in a list before it was the number itself)
    if (const auto fps = saved_.find("max_fps"); fps != saved_.end()) fps->second = viewer::max_fps_from_file(fps->second);
    for (const nico::Setting& s : all) {
        const auto it = saved_.find(viewer::kept_as(s.id, experience_));
        if (it == saved_.end() || s.fixed || !s.takes(it->second)) continue;
        set_kept(s, it->second);
    }
}

// --set's settings, over the kept ones and never kept themselves. One that is
// not a setting of this game's, or a value it does not take, is said and
// counts as a mistake: a script's slip should not go by as a picture that
// looks right. One that cannot be changed on this computer (ray tracing
// without a card for it) is said and left as it is
bool Viewer::set_given() {
    bool ok = true;
    const std::vector<nico::Setting> all = all_settings();
    for (const auto& [id, value] : args_.set) {
        const auto s = std::find_if(all.begin(), all.end(), [&](const nico::Setting& x) { return x.id == id; });
        if (s != all.end() && s->fixed) {
            printf("--set %s=%d: it cannot be changed here (%s), left as it is\n", id.c_str(), value, s->hint.c_str());
            continue;
        }
        if (s == all.end() || !s->takes(value)) {
            fprintf(stderr, "--set %s=%d: %s\n", id.c_str(), value, s == all.end() ? "no setting has that id here" : "it does not take that value");
            ok = false;
            continue;
        }
        if (id == "msaa") args_.msaa_given = false;          // (said later than --msaa and --aspect: it wins)
        if (id == "widest_picture") args_.aspect_given = false;
        set_kept(*s, value);
    }
    return ok;
}

// (set as they are: the game's frame is made after this, by whoever asked for the game)
void Viewer::set_kept(const nico::Setting& s, int value) {
    nico::Live* live = session_.live();
    if (s.id == "experience") set_experience(viewer::Experience(value != 0));
    else if (s.id == "display_mode" || s.id == "resolution") return;   // (the window has been so from the start: load_screen)
    else if (s.id == "hd_textures") pack_.textures = value != 0;
    else if (s.id == "msaa") {
        if (!args_.msaa_given) set_quality(s.id, value);
    } else if (s.id == "dlss_model" || s.id == "shadow_map_quality" || s.id == "texture_filtering" || s.id == "render_scale" || s.id == "motion_smooth" || s.id == "max_fps" || s.id == "sync_monitor" || s.id == "vsync" ||
               s.id == "background_fps") set_quality(s.id, value);
    else if (s.id == "hd_screen") pack_.screen = value != 0;
    else if (s.id == "menu_music") menu_music_ = value != 0;
    else if (s.id == "play_in_editor") play_in_editor_ = value != 0;
    else if (s.id == "editor_text") editor_.set_text(text_look_ = value);
    else if (s.id == "editor_font") editor_.set_font(editor_font_ = value);
    else if (s.id == "editor_size") text_size_ = value;
    else if (s.id == "widest_picture") {
        if (!args_.aspect_given) set_width(WIDTHS[value].aspect, false);
    } else if (nico::set_extra(extras_, s.id, value)) {
        nico::set_touches_on(nico::touches_of(extras_));
        scene_dirty_ = true;
    } else if (live) live->set(s.id, value);
}

// A setting's value kept in the file from now on
void Viewer::keep(const std::string& id, int value) {
    if (menu_.is_open()) menu_.refresh(id, value);   // (changed by a key while the options are open beside)
    const std::string name = viewer::kept_as(id, experience_);
    if (const auto it = saved_.find(name); it != saved_.end() && it->second == value) return;
    saved_[name] = value;
    if (!game_) return;   // (no project: no game's folder to keep it in)
    CreateDirectoryA("save", nullptr);
    CreateDirectoryA(viewer::PROGRAM.save, nullptr);
    // (the controls that are keys in controls.ini, by name; the rest in the settings' file)
    const std::vector<nico::Setting> all = all_settings();
    nico::SettingValues rest = saved_;
    for (const nico::Setting& s : all)
        if (nico::in_controls(s)) rest.erase(s.id);
    if (!nico::save_settings(SETTINGS_FILE, rest, all)) printf("The settings could not be written to %s\n", SETTINGS_FILE.c_str());
    if (std::any_of(all.begin(), all.end(), [](const nico::Setting& s) { return nico::in_controls(s); }) && !nico::save_controls(CONTROLS_FILE, saved_, all))
        printf("The controls could not be written to %s\n", CONTROLS_FILE.c_str());
}

// F1: the menu, over the game (which stands still under it) or over a frame
// that is held or a snapshot's
void Viewer::toggle_menu(bool by_pad) {
    if (menu_.is_open()) {
        menu_.close();
        return menu_done();
    }
    if (!game_) return;
    if (!editor_.ok()) return say("The options are a window of the editor's, which could not be started", true);
    edits_.end_move();
    // (the game's own pages are about its devices: it has them from now on, started or not)
    if (nico::Live* live = session_.live()) live->devices(&devices_);
    note_pad_style();   // (the pads' buttons named as they will be shown)
    art_.page_of = -1, art_.opened = true;
    art_.menu_of = viewer::Frontend::Screen::None, art_.menu_leaves = false, art_.menu_back = true;   // (the menu under them comes in anew)
    fill_menu();
    menu_.driven(by_pad);
    options_focused_ = options_take_focus_ = true;
    session_.under_menu(true);
}

// The menu on its first page, with everything as it is set now
void Viewer::fill_menu() {
    // (no control may have a key the viewer keeps while the game plays)
    std::vector<std::pair<int, std::string>> taken;
    for (const viewer::Command& c : viewer::commands())
        if ((c.flags & viewer::Game) && (!viewer::PROGRAM.player || viewer::kept_by_player(c, viewer::PROGRAM.debug)))
            for (const viewer::Binding& b : c.binding)
                if (b.vk) taken.push_back({b.vk, c.in_game});
    std::vector<nico::Setting> settings = all_settings();
    // (over the frontend, whose letters are as tall as the window makes them)
    if (front_.is_open()) std::erase_if(settings, [](const nico::Setting& s) { return s.id == "editor_size"; });
    if (!art_.music.is_open()) std::erase_if(settings, [](const nico::Setting& s) { return s.id == "menu_music"; });
    if (viewer::PROGRAM.player) {
        std::string pads;
        for (int i = 0; i < nico::Devices::PADS; i++)
            if (const nico::Pad& p = devices_.pad(i); p.connected) pads += (pads.empty() ? "" : ", ") + (p.name.empty() ? std::string("a gamepad") : p.name);
        viewer::player_pages(settings, pads);
        // (the arcade original has the game's own explosions and sea, and no word of others)
        if (experience_ == viewer::Experience::Arcade)
            for (nico::Setting& s : settings)
                if (s.id == "fx_explosions" || s.id == "fx_water") s.unlisted = true;
    }
    nico::Live* live = session_.live();
    menu_.pad_resets_pages(front_.is_open());
    menu_.idle_rule([](std::vector<nico::Setting>& s) {
        viewer::tell_idle(s);
        viewer::tell_not_yet(s, viewer::PROGRAM.not_yet);
    });
    menu_.lists(front_.is_open());   // (the engine's own window has lists of its own)
    menu_.open(std::move(settings), std::move(taken), live ? live->pages() : std::vector<std::string>{});
}

// The frontend over the game, which stands still under it (its power-on
// tests go on, unseen)
void Viewer::open_front(viewer::Frontend::Screen screen) {
    note_pad_style();
    front_.open(screen);
    art_.menu_of = viewer::Frontend::Screen::None, art_.menu_leaves = art_.menu_back = false;   // (it comes in anew)
    session_.under_menu(true);
}

// Esc in a game's own program (and a player's MENU button, a pad's START in
// the game, or its two sticks): the pause menu, or back to the game from it; from the options,
// back to the menu they were opened from
void Viewer::toggle_pause() {
    if (art_.menu_leaves) toggle_menu(pointer_.by_pad());
    if (menu_.is_open()) return toggle_menu();
    if (front_.is_open()) return front_does(front_.key(viewer::Frontend::Key::Back));
    if (editor_.ok() && session_.playing()) open_front(viewer::Frontend::Screen::Pause);
}

void Viewer::front_does(viewer::Frontend::Does does) {
    using Does = viewer::Frontend::Does;
    switch (does) {
    case Does::Nothing: break;
    case Does::Play: session_.begin(); break;   // (LOADING until the game has a picture, the main loop)
    case Does::Hurry:
        if (art_.splash_hurry < 0) art_.splash_hurry = art_.splash_t;
        break;
    case Does::Resume: session_.under_menu(false), front_let_go_ = true; break;
    case Does::Options: art_.menu_leaves = true, art_.menu_t = 0; break;   // (they open once the entries are out: draw_front_menu)
    case Does::MainMenu: main_menu(); break;
    case Does::Restart: start_again(); break;
    case Does::Restore:   // (its picture's settings alone: the sound, the controls and the guns are both experiences')
        for (const nico::Setting& s : own_settings())
            if (!s.fixed && viewer::of_the_look(s.id) && s.value != s.initial) set_own(s.id, s.initial), keep(s.id, s.initial);
        break;
    case Does::PcEdition:   // (the way back from the arcade original, which has no main menu)
        set_own("experience", int(viewer::Experience::Pc)), keep("experience", int(viewer::Experience::Pc));
        break;
    case Does::Quit: PostMessageA(presenter_.hwnd(), WM_CLOSE, 0, 0); break;
    }
}

bool Viewer::front_key(WPARAM vk, bool repeat) {
    using Key = viewer::Frontend::Key;
    if (vk == VK_F11) return false;
    if (vk == VK_F12) {
        if (!repeat) shot();
        return true;
    }
    if (art_.menu_leaves) {   // (a key meanwhile: the options at once, and it is theirs)
        toggle_menu();
        return menu_key(vk, repeat);
    }
    if (vk == VK_UP) front_does(front_.key(Key::Up));
    else if (vk == VK_DOWN) front_does(front_.key(Key::Down));
    else if (repeat) return true;
    else if (vk == VK_RETURN || vk == VK_SPACE) front_does(front_.key(Key::Accept));
    else if (vk == VK_ESCAPE) front_does(front_.key(Key::Back));
    return true;
}

// The main menu from a game that goes: at once, the game going back to where
// it was before it began behind it. One that cannot: the program again
void Viewer::main_menu() {
    if (!session_.go_home()) return start_again();
    home_for_ = 0, went_ = false;
    open_front(viewer::Frontend::Screen::Main);
}

// The program from its beginning, at its main menu: a game is started once in
// a run of the program (game_session.h), so the program ends, what the game
// keeps written, and starts again, its window as the options have it
void Viewer::start_again() {
    again_ = true;
    args_.again.push_back("--menu");
    presenter_.close();
}

// A player's MENU row (the light guns' "p1_menu", "p2_menu_also"...)
static bool is_menu_row(const std::string& id) {
    for (const char* p : {"p1_menu", "p2_menu"})
        if (id == p || id == std::string(p) + "_also") return true;
    return false;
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
    // (a key that is a player's MENU closes the menu, read with the game's
    // controls at the next picture: it is nothing else here, no page turned)
    for (const nico::Setting& s : menu_.settings())
        if (s.kind == nico::Setting::Kind::Key && s.value == int(vk) && is_menu_row(s.id)) return true;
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
        else if (vk == 'R' && front_.is_open()) menu_.key(Key::ResetPage);
        else return true;
    }
    menu_done();
    return true;
}

// After the menu was given a key or the pad: what it changed is set and kept
// in the file, and once it is closed the game goes on
void Viewer::menu_done() {
    menu_game();
    const viewer::Experience was = experience_;
    for (const std::string& id : menu_.take_changed())
        for (const nico::Setting& s : menu_.settings()) {
            if (s.id != id) continue;
            if (s.kind == nico::Setting::Kind::Action) {
                for (int p = 0; p < 2; p++)
                    if (id == viewer::PICK_CROSSHAIR[p]) pick_sight_ = p;
                continue;
            }
            if (!set_own(id, s.value) && session_.live() && session_.live()->set(id, s.value) && !session_.playing() && source_ && !capture_path_.empty() &&
                !session_.on_frame())
                build_scene();   // (what the game sets may be of the picture: the snapshot's sky)
            keep(id, s.value);
        }
    // (the other experience: its own values, on the page they were changed from, the first)
    if (experience_ != was && menu_.is_open()) fill_menu();
    // (from a game that goes, once the options close: to start again in it, or later. Changed back: nothing to ask)
    if (experience_ != was && front_.screen() == viewer::Frontend::Screen::Pause) asks_restart_ = !asks_restart_;
    if (asks_restart_ && !menu_.is_open()) {
        asks_restart_ = false;
        if (front_.screen() == viewer::Frontend::Screen::Pause) front_.open(viewer::Frontend::Screen::Restart);
    }
    // (it has no main menu to go back to)
    if (front_.arcade && !menu_.is_open() && front_.screen() == viewer::Frontend::Screen::Main) front_.open(viewer::Frontend::Screen::Loading);
    if (!in_menus()) session_.under_menu(false), front_let_go_ = true;
}

// The game's own pages of the menu: what the menu asked goes to the game, and
// the page in hand is read from it again (its rows, its window)
void Viewer::menu_game() {
    nico::Live* live = session_.live();
    if (!live) return;
    for (const nico::Ask& what : menu_.take_asks()) live->ask(what);
    const int page = menu_.own();
    menu_.shows(page >= 0 ? live->rows(page) : std::vector<nico::Row>{}, page >= 0 ? live->prompt() : nico::Prompt{});
    // (what such a page sets that the file keeps: the guns picked on "Gun test")
    if (page >= 0)
        for (const nico::Setting& s : live->settings())
            if (s.kind == nico::Setting::Kind::Kept && (s.value != 0 || saved_.count(s.id))) keep(s.id, s.value);
}

// The style a pad's buttons are named and drawn in (Button prompts), for the
// menus, the lines about the controls and a game that asks: as the players
// chose, or as the pad in their hands has them (the last to press a button;
// before any did, the first plugged in)
void Viewer::note_pad_style() {
    int pressed = -1, first = -1;
    for (int i = 0; i < nico::Devices::PADS; i++) {
        const nico::Pad& p = devices_.pad(i);
        if (!p.connected) continue;
        if (first < 0) first = i;
        for (const bool b : p.pressed)
            if (b) pressed = i;
    }
    if (pressed >= 0) last_pad_ = pressed;
    else if (last_pad_ < 0 || !devices_.pad(last_pad_).connected) last_pad_ = first;
    const bool playstation = last_pad_ >= 0 && devices_.pad(last_pad_).playstation;
    // (a pad's input a setting has is written by its name as it is drawn: Setting::text)
    nico::set_pad_style(nico::pad_style_of(button_prompts_, playstation));
}

// A game that never started and had the devices for the menu lets them go
void Viewer::drop_spare() {
    if (!session_.spare()) return;
    if (menu_.is_open()) {
        menu_.close();
        menu_game();                       // (its window over the menu goes with it...
        session_.spare()->in_menu(false);   // ...and whatever that window had a device doing)
    }
    session_.drop_spare();
}

// The game whose folder this is becomes the one the viewer works with: its
// module loaded (or the one compiled in), its adapter, its files, its texture
// pack. false (and the game in hand stays) when the folder is no game's, or
// its module cannot be loaded (said)
bool Viewer::use_game(const std::string& folder) {
    const std::string full = full_path(folder);
    if (source_ && game_ && viewer::same_folder(full, game_dir_)) return true;
    // Its module, named in its nicoengine.toml, when it has been built; a game compiled in otherwise
    std::unique_ptr<nico::GameModule> module;
    const nico::Game* game = nullptr;
    const std::string named = module_of(full);
    if (!named.empty() && file_exists(named)) {
        std::string error;
        module = nico::GameModule::load(named, error);
        if (!module) {
            report("The project in " + full + " cannot be opened:\n" + error, true);
            return false;
        }
        game = &module->game();
    } else {
        game = game_in(full);
    }
    if (!game) {
        report(named.empty() ? "There is no game this engine knows in " + full + "."
                             : "The project in " + full + " cannot be opened: its game's module, " + named + ", is not there. Build the game first.",
               true);
        return false;
    }
    std::unique_ptr<nico::Source> source = game->source();
    if (!source) {
        report(std::string("The project in ") + full + " cannot be opened: " + game->name + "'s module made no frames of its snapshots.", true);
        return false;
    }
    if (!SetCurrentDirectoryA(full.c_str())) return false;
    // (what the game in hand made goes before its module does: a spare game, its adapter)
    drop_spare();
    session_.use(nullptr);
    source_ = std::move(source);
    module_ = std::move(module);
    game_ = game;
    game_dir_ = full;
    printf("Game: %s (%s)%s\n", game->name, full.c_str(), module_ ? (" from its module, " + module_->path()).c_str() : "");
    source_->wide(wide_);
    // The game's own files: the same ones the game reads
    std::string note;
    data_ok_ = source_->load_data(args_.data_dir.empty() ? "data" : args_.data_dir, note);
    if (data_ok_) printf("%s\n", note.c_str());
    else report(note, true);
    textures_dir_ = args_.textures_dir.empty() ? "textures" : args_.textures_dir;
    has_pack_ = source_->set_texture_pack(textures_dir_, renderer_.image_slots());
    pack_ = nico::PackUse::all();
    // (how strong they are, as the game is calibrated: its look.h, compiled in)
    look_ = look_saved_ = source_->look();
    extras_ = first_extras();
    nico::set_touches_on(nico::touches_of(extras_));
    remember_project();
    say(strf("Calibration: sun %.2f, self-lit %.2f, contrast %.2f, HDR %.2f and %.2f, sky glow %.2f, shadows %.2f to %.0f (Game > Calibrate the effects)",
             look_.sun, look_.self_lit, look_.contrast, look_.hdr_knee, look_.hdr_least, look_.sky_glow, look_.shadow_depth, look_.shadow_range));
    scene_dirty_ = true;
    printf("Texture pack: %s (%s)\n", textures_dir_.c_str(), has_pack_ ? "found" : "none");
    session_.use(game, module_.get());
    if (menu_.is_open()) menu_.close(), menu_game();
    load_settings();
    if (!set_given()) set_failed_ = true;
    load_mod();
    fflush(stdout);
    return true;
}

// The project in hand goes first in the list of the ones opened last (not
// for --shot, which keeps nothing)
void Viewer::remember_project() {
    if (!args_.shot.empty() || !game_ || viewer::PROGRAM.player) return;
    recent_ = viewer::recent_after(recent_projects(), {game_dir_, game_->name});
    const std::string text = viewer::write_recent(recent_);
    if (FILE* f = fopen(recent_file().c_str(), "wb")) {
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
    }
}

bool Viewer::open_project(const std::string& folder) {
    const std::string full = full_path(folder);
    if (!is_project(full)) {
        report(full + " is no game's folder: a project is a game's folder, with its " + viewer::PROJECT_FILE +
               " (or its program, for a game\nthis engine has inside it).", true);
        return false;
    }
    // (a game that runs works in its own folder, and so does the viewer: one
    // game's at a time. Another project: the game ends first, asked)
    if (session_.started() && !viewer::same_folder(full, session_.dir())) {
        ask_end(AfterEnd::Project, full);
        return false;
    }
    hold_game();
    // Its newest snapshot, or the project with no frame yet
    if (const std::string snap = newest_snapshot({full + "\\out\\snap"}); !snap.empty() && viewer::same_folder(game_folder_of(snap), full))
        return open(snap);
    if (!use_game(full)) return false;
    capture_path_.clear();
    if (!session_.on_frame()) {
        const float w = base_.screen_w, h = base_.screen_h;
        base_.clear();
        base_.screen_w = w, base_.screen_h = h;
    }
    camera_.reset();
    opt_.selected = -1;
    opt_.solo = -1;
    textures_.clear();
    scene_dirty_ = true;
    set_title();
    say(strf("%s: no snapshot yet (F9 in the game saves one)%s", game_->name, session_.can_run() ? ". F5 runs it" : ""));
    return true;
}

void Viewer::close_project() {
    if (!game_) return;
    if (session_.started()) return ask_end(AfterEnd::Close);
    edits_.end_move();
    drop_spare();
    session_.use(nullptr);
    source_.reset();
    module_.reset();   // (after what was made of it)
    game_ = nullptr;
    game_dir_.clear();
    capture_path_.clear();
    base_.clear();
    objects_.clear();
    object_picked_ = -1;
    camera_.reset();
    opt_.selected = -1;
    opt_.solo = -1;
    textures_.clear();
    scene_dirty_ = true;
    recent_ = recent_projects();
    set_title();
    say("No project open: File > Open a project, or one of the recent ones");
}

void Viewer::ask_end(AfterEnd then, const std::string& path) {
    hold_game();
    end_ask_ = {then, path, false};
    if (!editor_.ok()) end_ask_.sure = true;   // (no window to ask in)
}

void Viewer::end_game() {
    if (!session_.started()) return;
    edits_.end_move();
    session_.end();
    inspect_ = {};
    renderer_.mute_instances({});
    scenery_.clear();
    say(strf("%s ended: what it keeps is written. It runs again once the engine is started again", game_->name));
    set_title();
    scene_dirty_ = true;
}

void Viewer::hold_game() {
    if (session_.playing()) play();
}

// The Mod of the game in hand, from its file: the one given with --mod, or
// mods/<game>.txt beside the program (nothing of a Mod is the game's: it is
// kept out of the game's folder). No file yet: an empty Mod, written at the
// first edit
void Viewer::load_mod() {
    if (viewer::PROGRAM.player) return;   // (a game's own program: the game as it is)
    const std::string path = args_.mod.empty() ? exe_folder() + "mods\\" + game_->id + ".txt" : args_.mod;
    std::string error;
    const nico::ModFile file = edits_.load(path, game_->id, error);
    if (file == nico::ModFile::Bad) report("The Mod in " + path + " cannot be used: " + error + ".\nNothing is changed and no model can be edited until it is put right or deleted.", true);
    else printf("Mod: %s (%s)\n", path.c_str(), file == nico::ModFile::Missing ? "none yet" : strf("%zu edits", edits_.mod().edits().size()).c_str());
}

// Where the selected model is and how large, in the frame as the game made
// it and where the Mod has it now
void Viewer::measure() {
    const nico::Model* m = selected();
    if (!m) return;
    bounds_ = nico::bounds_of(base_, *m);
    if (!edits_.on()) return;
    for (const nico::Edit* e : {edits_.mod().find(m->id), edits_.own_edit()}) {
        if (!e || !e->moved()) continue;
        float step[3];
        nico::in_frame(*m, e->move, step);
        for (int i = 0; i < 3; i++) bounds_.centre[i] += step[i];
    }
}

// The arrows and PgUp, PgDn, held: the selected model goes that way, a
// model of the world over the ground as the camera looks at it (right, away)
// and up; one of the HUD across the screen, and nearer or farther. `pace`:
// faster or slower (Shift, Ctrl). The speed is told from how far away it is:
// much the same on screen wherever it is
void Viewer::move_selected(float dt, float right, float rise, float ahead, float pace) {
    if (!edits_.begin_move()) return;
    if (size_t(opt_.selected) >= seen_.models.size()) return;
    const nico::Model& m = seen_.models[size_t(opt_.selected)];   // (as the camera sees it: its axes are in that space)
    const nico::View& v = seen_.views[m.view];
    float x[3] = {1, 0, 0}, y[3] = {0, 1, 0}, z[3] = {0, 0, -1};
    if (v.role == nico::View::Role::World || v.role == nico::View::Role::WithWorld) {
        camera_.camera().rotate(up_, y);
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
    edits_.move(move);
}

// The window's title: the game, and the snapshot or what the game is doing
void Viewer::set_title() {
    if (!game_ || viewer::PROGRAM.player) return (void)SetWindowTextA(presenter_.hwnd(), viewer::PROGRAM.name);
    std::string what = session_.on_frame() ? (session_.playing() ? "running" : "held") : capture_path_.empty() ? "no snapshot" : base_name(capture_path_);
    SetWindowTextA(presenter_.hwnd(), (std::string(viewer::PROGRAM.name) + " - " + game_->name + (what.empty() ? "" : " - " + what)).c_str());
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
bool Viewer::take_live_frame() {
    std::vector<nico::Image> images;
    const uint64_t before = base_.number;
    // Only the editor offers F9's motion check. Playback interpolates with
    // the motion already carried by the vertices.
    const bool check = !viewer::PROGRAM.player;
    if (check) {
        spare_.resize(base_.vertices.size());
        for (size_t i = 0; i < base_.vertices.size(); i++) memcpy(spare_[i].data(), base_.vertices[i].pos, sizeof(spare_[i]));
    }
    // (Sync to monitor: each in turn too, one a refresh)
    const bool ordered = viewer::PROGRAM.smooth_delivery && (smoothing() || monitor_sync_.on) && !in_menus();
    if (!session_.frame(pack_, lighting(), whole_, ordered, base_, images)) return false;
    const auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    // The frames wait their turn. Past the one in hand, made again with the
    // next vblank's layers, and on to the one Motion Smooth's clock is in,
    // where it has left this one behind; without it, none that is old
    pace_.in_turn = ordered;
    const auto behind = [&] {
        if (base_.number == before) return true;
        return smoothing() ? pace_.passed(base_.number) : base_.ready > 0 && now() - base_.ready > 0.025;
    };
    while (ordered && behind()) {
        std::vector<nico::Image> more;
        if (!session_.frame(pack_, lighting(), whole_, ordered, base_, more)) break;
        for (nico::Image& image : more) images.push_back(std::move(image));
    }
    // Collect original frames before any free camera, Mod or triangle sorting.
    // A standalone game only pays for this while inspecting geometry.
    if (check || inspect_.active) scenery_.update(base_, look_.metre);
    if (check && base_.number != before) before_.swap(spare_), before_number_ = before;
    if (smoothing() && (!pace_.on || base_.number != before)) {
        // (how long it was ready before it was taken: SmoothPace::lead)
        pace_.took(base_.number, base_.number_before, base_.ready > 0 ? std::max(0.0, now() - base_.ready) : -1.0);
        took_now_ = true;
    }
    log_models();
    if (keeps_back() && session_.playing()) back_.take(base_, wide_);
    if (!images.empty()) renderer_.add_images(std::move(images));
    nico::world_up(base_, up_);
    scene_dirty_ = true;
    if (!session_.playing()) {   // (held: the game's memory stays as it is)
        objects_ = session_.running()->objects();
        if (object_picked_ >= int(objects_.size())) object_picked_ = -1;
    }
    return true;
}

// F5: the game starts (the first time), or is held, or goes on. Going, it is
// seen through its own camera and the keyboard is its controls; held, the
// frame it stopped on is the viewer's
void Viewer::play() {
    if (!game_) return say("No project open: File > Open a project (Ctrl+O)", true);
    if (!session_.started()) {
        // What the game keeps goes to a folder of the engine's own inside the
        // game's save folder: the game's own program keeps its settings and records
        CreateDirectoryA("save", nullptr);
        std::string error;
        // (the editor plays the PC edition: a game not told plays as its
        // cabinet, without what that edition alone draws, HD explosions among it)
        if (nico::Live* live = session_.live()) live->experience(viewer::PROGRAM.player && front_.arcade ? NICO_EXPERIENCE_ARCADE : NICO_EXPERIENCE_PC);
        switch (session_.start(game_dir_, textures_dir_, renderer_.image_slots(), full_path(args_.data_dir.empty() ? "data" : args_.data_dir),
                               full_path(viewer::PROGRAM.save), wide_, &devices_, error)) {
        case viewer::GameSession::Start::Started: break;
        case viewer::GameSession::Start::NoProgram:
            say(strf(module_ ? "%s's module gives no game to run: its snapshots alone" : "This build cannot run %s: it has no program of that game", game_->name), true);
            return;
        case viewer::GameSession::Start::Failed:
            report(std::string("Cannot run ") + game_->name + ":\n" + error, true);
            return;
        case viewer::GameSession::Start::Ended:
            say(strf("%s ran in this run of the engine: it runs again once the engine is started again (its snapshots open as ever)", game_->name), true);
            return;
        }
        printf("%s is running (its own memory in %s)\n", game_->name, viewer::PROGRAM.save);
        // (nothing of the snapshot stays on screen while the game gets to its first picture)
        const float w = base_.screen_w, h = base_.screen_h;
        base_.clear();
        base_.screen_w = w, base_.screen_h = h;
    }
    edits_.end_move();
    session_.go(!session_.playing());
    if (log_) fflush(log_);   // (held: what was written so far can be read)
    if (session_.playing()) {
        camera_.reset();
        opt_.selected = -1;
        opt_.solo = -1;
        textures_.clear();
        if (camera_.let_go()) presenter_.set_cursor_visible(true);
        status_.clear();
        // (in the editor: no field or button of it keeps the keys, they are the game's)
        if (editor_.ok()) ImGui::ClearActiveID(), ImGui::SetWindowFocus(nullptr);
        printf("%s goes on\n", game_->name);
    } else {
        say(strf("%s held at frame %llu: F5 goes on", game_->name, (unsigned long long)base_.number));
    }
    fflush(stdout);
    set_title();
    scene_dirty_ = true;
}

bool Viewer::open(const std::string& given) {
    const std::string path = full_path(given);
    // Which game it is from: the one whose folder it is in, or the one told
    // with --game, or else the one in hand
    std::string folder = game_folder_of(path);
    if (folder.empty()) folder = args_.game_dir;
    // (a game that runs works in its own folder, and so does the viewer: one game's at a time)
    if (session_.started() && !folder.empty() && _stricmp(full_path(folder).c_str(), session_.dir().c_str()) != 0) {
        ask_end(AfterEnd::Snapshot, path);   // (the game ends first, asked)
        return false;
    }
    hold_game();   // (a snapshot of the game that runs: looked at with it held)
    if (folder.empty()) {
        if (const std::string other = unknown_game_folder_of(path); !other.empty()) {
            std::string have;
            for (const nico::Game* g : nico_games()) have += std::string(have.empty() ? "" : ", ") + g->name;
            report(base_name(path) + " is a snapshot of the game in " + other + ", which this NicoEngine was built without.\n"
                   "It has: " + (have.empty() ? "no game" : have) + ".", true);
            return false;
        }
    }
    if (folder.empty() && !source_) {
        report("Cannot tell which game " + base_name(path) + " is from: a snapshot does not say.\n"
               "Open it from the game's own out\\snap folder, or give the game's folder with --game.", true);
        return false;
    }
    const std::string was_dir = game_dir_;
    if (!folder.empty() && !use_game(folder)) return false;   // (said)
    std::string error;
    if (!source_->open(path, error)) {
        report("Cannot open the snapshot: " + error, true);
        // (a snapshot of another game that could not be read: back to the one in hand, whose frame is still shown)
        if (!was_dir.empty() && !viewer::same_folder(game_dir_, was_dir) && use_game(was_dir) && !capture_path_.empty()) source_->open(capture_path_, error);
        return false;
    }
    capture_path_ = path;
    session_.leave_frame();   // (the game, if it runs, stays held: F5 goes back to it)
    camera_.reset();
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

#include "instance_panel.inl"

void Viewer::refresh() {
    // The unmodified game already has the player's point of view. Only
    // the editor, a free camera or an active Mod needs a working copy.
    direct_view_ = viewer::PROGRAM.player && ((viewer::PROGRAM.smooth_delivery && smoothing()) || base_.mesh) && !in_menus() &&
                   !camera_.camera().moved() && (!edits_.on() || edits_.mod().empty());
    // (what the Mod hides leaves a trace to click while the frame is looked at; none in the game as it runs)
    opt_.traces = !session_.playing();
    // (an edit to every copy of the model: all of them lit, the selected one the most)
    opt_.copies = !edits_.one_copy();
    // (the world's far side for the renderer's shadows: not drawn)
    opt_.world_backs = true;
    const bool original_pose = direct_view_;
    if (inspect_.active) {
        inspect_.sync(base_);
        if (!inspect_.hidden.empty() || !inspect_.local_hidden.empty()) direct_view_ = false;
    }
    if (!direct_view_) {
        nico::seen_from(base_, camera_.camera(), seen_);
        edits_.lay_over(seen_);
        if (inspect_.active) inspect_.apply(seen_);
    }
    auto draw = opt_;
    if (inspect_.active) {
        draw.copies = draw.traces = false;
        draw.selected = inspect_.highlight && !inspect_.muted() ? inspect_.index : -1;
        draw.solo = -1;
    }
    // (wire frame is lines alone: nothing is added to them)
    nico::Extras extras = opt_.mode == nico::Shading::Wire ? nico::Extras{.smooth_2d = extras_.smooth_2d} : extras_;
    // (the light of an explosion comes with it, in a game with no switch of its own for what glows)
    if (extras.explosions && game_ && (game_->touches & (nico::TouchExplosions | nico::TouchGlowLight)) == nico::TouchExplosions) extras.glow_light = true;
    if (!(extras == renderer_.extras()) || !(look_ == renderer_.look())) renderer_.set_extras(extras, look_);
    if (!direct_view_ || inspect_.active || !renderer_.show_game(base_, draw, layout())) {
        nico::to_show(camera_frame(), draw, layout(), shown_);
        if (inspect_.active) renderer_.mute_instances(inspect_.hidden);
        // Only an unmodified live game may use its original mesh transforms.
        shown_.mesh = original_pose && opt_.mode == nico::Shading::Normal ? base_.mesh : nullptr;
        renderer_.show(shown_);
    }
    scene_dirty_ = false;
}

bool Viewer::to_game_screen(POINT at, float out[2]) const {
    const nico::Layout lay = layout();
    const float screen_w = lay.view_w - 2 * lay.game_x0, screen_h = screen_tall();
    if (!(lay.scale > 0 && lay.px_aspect > 0 && screen_w > 0 && screen_h > 0)) return false;
    out[0] = ((float(at.x) - lay.ox) / (lay.scale * lay.px_aspect) - lay.game_x0) / screen_w;
    out[1] = (float(at.y) - lay.oy) / (lay.scale * screen_h);
    return true;
}

// Every mouse read by itself, each where it points in the game's own
// screen, for a game aimed with them and the menu's page about them (the
// game's adapter says whose gun each is); and the pointer kept in the window
// while the game plays, when the game asks (two mice for two guns)
void Viewer::give_mice(bool in_front) {
    nico::Live* live = session_.running();
    if (!live) return mice_.confine(false);
    std::vector<nico::Mouse> all;
    for (const nico::RawMice::Device& d : mice_.devices()) {
        nico::Mouse m;
        m.id = d.id, m.name = d.name, m.absolute = d.absolute;
        m.placed = d.placed && to_game_screen(d.at, m.at);
        m.left = d.left, m.right = d.right, m.middle = d.middle, m.x1 = d.x1, m.x2 = d.x2;
        // (a mouse's buttons as the hand has them, as the pointer's: the other way round for a left-handed one)
        if (GetSystemMetrics(SM_SWAPBUTTON) && !d.absolute) std::swap(m.left, m.right);
        m.presses = d.presses, m.heard = d.heard;
        all.push_back(std::move(m));
    }
    // (a mouse read by itself goes a pixel a count, without the pointer's
    // speed and acceleration, and drifts from it: under the menus, where the
    // pointer is seen, the only mouse that has moved is where the pointer is,
    // as in the game, which a mouse alone aims by the pointer)
    if (in_menus() && std::count_if(all.begin(), all.end(), [](const nico::Mouse& m) { return m.heard >= 0; }) == 1) {
        const auto one = std::find_if(all.begin(), all.end(), [](const nico::Mouse& m) { return m.heard >= 0; });
        POINT at{};
        if (!one->absolute && GetCursorPos(&at) && ScreenToClient(presenter_.hwnd(), &at)) one->placed = to_game_screen(at, one->at);
    }
    live->mice(all);
    mice_now_ = std::move(all);
    mice_.confine(in_front && session_.playing() && !in_menus() && !playing_in_editor() && live->confine_pointer());
}

void Viewer::listen_inputs(bool for_menu) {
    std::string refused;
    const int heard = listener_.hear(&devices_, &mice_, &refused);   // (also while nobody listens: what each mouse had)
    if (!for_menu || !menu_.listens_for_key()) return;
    if (heard > 0) menu_.heard(heard);
    else if (!refused.empty()) menu_.refuse(refused);
}

void Viewer::select(const nico::Pick& pick) {
    edits_.end_move();
    opt_.selected = -1;
    textures_.clear();
    scene_dirty_ = true;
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
    if (inspect_.active) {
        nico::Bounds at{};
        if (inspected_at(at)) camera_.go_to(at), scene_dirty_ = true;
        return;
    }
    const nico::Model* m = selected();
    if (!m) return say("Click a model first", true);
    if (!in_world(*m)) return say("That model is not part of the world: the camera cannot go to it", true);
    camera_.go_to(bounds_);
    scene_dirty_ = true;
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
    scene_dirty_ = true;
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
    pointer_.key();
    if (menu_has_keys()) return menu_key(vk, repeat);
    if (front_.is_open()) return front_key(vk, repeat);
    // (not in a game's own program as the players have it: the catalogue may be on there one day)
    if (vk == VK_F8 && (!viewer::PROGRAM.player || viewer::PROGRAM.debug) && (inspect_.active || (editor_.ok() && session_.started() && base_.instances))) {
        if (!repeat) {
            if (inspect_.active && GetKeyState(VK_SHIFT) < 0) follow_inspection();
            else toggle_inspection();
        }
        return true;
    }
    if (inspect_.active) {
        if (!repeat && vk == VK_ESCAPE) toggle_inspection();
        else if (!session_.playing()) {
            // (the editor's own keys: Del hides, and H is the HUD)
            const viewer::Command* look = viewer::find(unsigned(vk), GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0, false);
            if (look && viewer::looks_only(look->cmd, viewer::PROGRAM.player) && (!repeat || (look->flags & viewer::Repeats))) run(look->cmd);
            else if (!repeat && vk == VK_DELETE) inspect_.mute(), scene_dirty_ = true;
            else if (!repeat && vk == 'R') inspect_.reset_hidden(), scene_dirty_ = true;
        }
        return vk != VK_F11;
    }
    const viewer::Command* c = viewer::find(unsigned(vk), GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0, session_.playing(),
                                                viewer::PROGRAM.player, viewer::PROGRAM.debug);
    // The game going: the keyboard is the cabinet's (the main loop reads it).
    // The viewer keeps the keys of the commands marked Game (F1, F5 and Esc,
    // which hold the game, the card, the shot, F7's width, M, T and P, which are
    // no keys of the cabinet's, and F11's full screen)
    if (session_.playing()) {
        if (!repeat && c && !(c->flags & viewer::Window)) run(c->cmd);
        return vk != VK_F11;
    }
    if (repeat && !(c && (c->flags & viewer::Repeats))) return vk != VK_ESCAPE && vk != VK_F11;
    if (!c || (c->flags & viewer::Window)) return false;
    return run(c->cmd);
}

// P switches between the editor's picture and the game alone. Both use
// the whole monitor. F11 and Alt+Enter bring the window back.
// Play in the editor follows, and is kept as the menu keeps it
bool Viewer::play_place() {
    if (!editor_.ok()) return false;
    const bool to_editor = !editor_on();
    if (to_editor) show_editor_ = true;
    if (play_in_editor_ != to_editor) {
        set_own("play_in_editor", to_editor);
        keep("play_in_editor", to_editor);
    }
    if (!presenter_.fullscreen()) presenter_.toggle_fullscreen();
    return true;
}

void Viewer::shot() {
    if (!game_) return say("No project open: a picture goes to the game's out folder", true);
    CreateDirectoryA("out", nullptr);
    std::string path = strf("out/viewer_%llu_%d.bmp", (unsigned long long)base_.number, ++shots_);
    presenter_.capture_next(path);
    if (!session_.playing()) say("Screenshot saved to " + path);
}

// Something flickered: what the game's last seconds had missing, written
// aside while it goes on (out/back_<frame>.txt, the numbers themselves in
// .bin, and the picture of now), and the next look back begins from here
void Viewer::look_back() {
    if (!keeps_back()) return;
    CreateDirectoryA("out", nullptr);
    const std::string name = strf("out/back_%llu", (unsigned long long)base_.number);
    presenter_.capture_next(name + ".bmp");
    if (back_writer_.thread.joinable()) back_writer_.thread.join();
    back_writer_.thread = std::thread([name, metre = look_.metre, kept = std::exchange(back_, viewer::LookBack())] {
        for (const auto& [ending, what] : {std::pair(".txt", kept.text(metre)), std::pair(".bin", kept.raw())})
            if (FILE* f = fopen((name + ending).c_str(), "wb")) {
                fwrite(what.data(), 1, what.size(), f);
                fclose(f);
            }
    });
    note_ = "The last seconds are in " + name + ".txt";
    note_until_ = ImGui::GetCurrentContext() ? ImGui::GetTime() + 3 : 0;
    say(note_);
}

// F9 while the game plays: Motion Smooth's check. The game is held on the
// frame in hand, which still knows where each vertex was in the frame before
// it (Vertex::moved): a report of the two (out/smooth_<frame>.txt: which
// vertices come from a place no vertex of the frame before was, by model;
// the clock of the last pictures) and three pictures between them
// (out/smooth_<frame>_0.bmp, _50, _100: at the frame before, halfway, at
// the frame in hand), the window as it is
void Viewer::smooth_check() {
    if (check_step_ >= 0) return;
    CreateDirectoryA("out", nullptr);
    check_name_ = strf("out/smooth_%llu", (unsigned long long)base_.number);
    FILE* f = fopen((check_name_ + ".txt").c_str(), "w");
    if (!f) {
        say("Cannot write " + check_name_ + ".txt", true);
        return;
    }
    fprintf(f, "Motion Smooth check: %s, frame %llu (moved from frame %llu; the one taken before it: %llu)\n", game_ ? game_->name : "?",
            (unsigned long long)base_.number, (unsigned long long)base_.number_before, (unsigned long long)before_number_);
    fprintf(f, "Motion Smooth %s; window %dx%d; %s; render scale %d%%; %.1f pictures a second; Max FPS %s\n", smooth_ ? "on" : "off",
            client_w_, client_h_, antialiasing_name().c_str(), render_scale_, fps_, max_fps_name(max_fps_).c_str());
    fprintf(f, "Clock: %.3f, from frame %llu to %llu, at %.3f between them%s; frames kept ready %.2f of a frame before the clock needs them\n\n",
            pace_.clock, (unsigned long long)pace_.from, (unsigned long long)pace_.to, pace_.between(),
            pace_.waited ? " (waited for a frame)" : "", pace_.aim());
    const viewer::MotionCheck c = viewer::check_motion(base_, before_);
    fprintf(f, "Vertices: %u, %u said to have moved, %u of them from a place no vertex of the frame before was, %u moved more than a tenth of their distance\n",
            c.vertices, c.moving, c.lost, c.jumped);
    for (size_t v = 0; v < base_.views.size(); v++) {
        const nico::View& view = base_.views[v];
        fprintf(f, "  view %zu: layer %d, %s, %u + %u triangles, %u culled\n", v, view.layer, role_name(view.role), view.opaque.count / 3,
                view.translucent.count / 3, view.culled.count / 3);
    }
    if (!c.worst.empty()) fprintf(f, "\nModels with vertices from nowhere (the most first):\n");
    for (const viewer::MotionCheck::Model& m : c.worst) {
        if (m.model < base_.models.size()) {
            const nico::Model& x = base_.models[m.model];
            fprintf(f, "  model %u (0x%06X, copy %08X, view %u): %u of %u moving", m.model, x.id, x.key, x.view, m.lost, m.moving);
        } else {
            fprintf(f, "  no model: %u of %u moving", m.lost, m.moving);
        }
        fprintf(f, "; one at %.3f, %.3f, %.3f drawn from %.3f, %.3f, %.3f\n", m.pos[0], m.pos[1], m.pos[2], m.from[0], m.from[1], m.from[2]);
    }
    fprintf(f, "\n%s\n", renderer_.recent_gpu().c_str());
    if (nico::Live* live = session_.live()) fprintf(f, "%s\n", live->times().c_str());
    fprintf(f, "\nThe last pictures (oldest first): seconds since the one before, the clock, the frames it goes between, where it is between them, the frame in hand, * taken then\n"
               "  (and how long before the clock needed it it was ready, in frames: below 0, late);\n"
               "  then the picture before's ms in the viewer (devices and controls, the frame taken, the scene made, the editor and\n"
               "  the HUD's windows made, drawn and the other windows presented), waiting for the GPU and a swapchain image, recording, presenting\n");
    const size_t n = std::min(pace_logged_, pace_log_.size());
    for (size_t i = pace_logged_ - n; i < pace_logged_; i++) {
        const PaceLog& l = pace_log_[i % pace_log_.size()];
        const std::string taken = l.took ? strf(" * (%.2f)", l.lead) : "";
        fprintf(f, "  %.4f %10.3f %llu-%llu %.3f %llu%s | %.1f %.1f %.1f %.1f %.1f | %.1f %.1f %.1f\n", l.dt, l.clock,
                (unsigned long long)l.from, (unsigned long long)l.to, l.t, (unsigned long long)l.number, taken.c_str(), l.work[0],
                l.work[1], l.work[2], l.work[3], l.work[4], l.wait, l.record, l.present);
    }
    fclose(f);
    // The pictures: the game held first (its frame stays as it is)
    play();
    check_step_ = 0;
}

void Viewer::step_check() {
    if (check_step_ < 0) return;
    static constexpr int AT[] = {0, 50, 100};
    if (check_step_ < int(std::size(AT))) {
        forced_between_ = float(AT[check_step_]) / 100.0f;
        presenter_.capture_next(strf("%s_%d.bmp", check_name_.c_str(), AT[check_step_]));
        check_step_++;
        return;
    }
    forced_between_ = -1;
    check_step_ = -1;
    say("Motion Smooth check: " + check_name_ + ".txt and three pictures (_0, _50, _100.bmp). F5 goes on");
}

// F6: as the game draws it, without textures, as a wire frame, and round
// again. The one key for it that is no key of a cabinet's, so it is there
// while the game plays too (1, 2 and 3 are the game's then)
void Viewer::next_shading() {
    opt_.mode = opt_.mode == nico::Shading::Normal ? nico::Shading::Flat : opt_.mode == nico::Shading::Flat ? nico::Shading::Wire : nico::Shading::Normal;
    scene_dirty_ = true;
}

// What each command does, whether its key, a menu, a chip or a button runs
// it. true: it was done (false: Esc with nothing selected, which closes the
// window; Q W E without the editor, which fly)
bool Viewer::run(viewer::Cmd cmd) {
    using viewer::Cmd;
    if (session_.playing()) {
        switch (cmd) {
        case Cmd::Options: toggle_menu(); break;
        case Cmd::Play: case Cmd::Hold:
            if (viewer::PROGRAM.player) toggle_pause();
            else play();
            break;
        case Cmd::Panel: show_card_ = !show_card_; break;
        case Cmd::Width: next_width(); break;
        case Cmd::ModOn: edits_.toggle_on(), scene_dirty_ = true; break;
        case Cmd::Pack: toggle_pack(); break;
        case Cmd::Shot: shot(); break;
        case Cmd::SmoothCheck: smooth_check(); break;
        case Cmd::LookBack: look_back(); break;
        case Cmd::ShadeNext: next_shading(); break;
        case Cmd::PlayPlace:
            if (!play_place()) return false;
            break;
        default: return false;
        }
        return true;
    }
    switch (cmd) {
    case Cmd::ShadeNormal: opt_.mode = nico::Shading::Normal; break;
    case Cmd::ShadeFlat: opt_.mode = nico::Shading::Flat; break;
    case Cmd::ShadeWire: opt_.mode = nico::Shading::Wire; break;
    case Cmd::ShadeNext: next_shading(); break;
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
        if (!session_.playing() && source_ && (session_.on_frame() || !capture_path_.empty())) build_scene();
        break;
    case Cmd::ToolSelect: case Cmd::ToolMove: case Cmd::ToolTurn: case Cmd::ToolScale:
        // The editor's tools; flying, the keys are the camera's (poll). Without
        // the editor R is the game's camera, as it always was
        if (!editor_on()) {
            if (cmd != Cmd::ToolScale) return false;
            camera_.reset();
            break;
        }
        if (camera_.flying()) return true;
        tool_ = cmd == Cmd::ToolSelect ? nico::Tool::Select : cmd == Cmd::ToolMove ? nico::Tool::Move : cmd == Cmd::ToolTurn ? nico::Tool::Turn : nico::Tool::Scale;
        break;
    case Cmd::Pivot:
        if (!editor_on()) return false;
        pivot_ = pivot_ == nico::Pivot::Centre ? nico::Pivot::Origin : nico::Pivot::Centre;
        say(pivot_ == nico::Pivot::Centre ? "The gizmo in the middle of the model: it turns and scales about that (Z: on its own origin)"
                                          : "The gizmo on the model's own origin, where the game places it (Z: in the middle of it)");
        break;
    case Cmd::GameCamera: camera_.reset(); break;
    case Cmd::Wider: camera_.widen(1.1f); break;
    case Cmd::Narrower: camera_.widen(1 / 1.1f); break;
    case Cmd::Focus: focus(); break;
    case Cmd::SaveTextures: export_textures(); break;
    case Cmd::Open: ask_open_ = true; break;
    case Cmd::OpenProject: ask_project_ = true; break;
    case Cmd::ModOn:
        edits_.end_move();
        edits_.toggle_on();
        measure();
        break;
    case Cmd::OneCopy:
        edits_.end_move();
        edits_.toggle_one_copy();
        scene_dirty_ = true;
        say(edits_.one_copy() ? "An edit is to the selected copy alone (C: to every copy of the model)" : "An edit is to every copy of the model (C: to the selected copy alone)");
        break;
    case Cmd::Hide: edits_.hide_selected(); break;
    case Cmd::Restore: edits_.restore_selected(); break;
    case Cmd::ClearMod: edits_.clear(); break;
    case Cmd::Undo: edits_.undo(false); break;
    case Cmd::Redo: edits_.undo(true); break;
    case Cmd::Options: toggle_menu(); break;
    case Cmd::Play: play(); break;
    case Cmd::Width: next_width(); break;
    case Cmd::Editor: show_editor_ = !show_editor_; break;
    case Cmd::Shot: shot(); break;
    case Cmd::FullScreen: PostMessageA(presenter_.hwnd(), WM_KEYDOWN, VK_F11, 0); return true;   // (the window's own)
    case Cmd::LetGo:
        if (!selected()) return false;   // nothing to let go of: the window closes
        select(nico::Pick{});
        break;
    default: return false;
    }
    scene_dirty_ = true;
    return true;
}

// A click in the picture selects the model under it; with Ctrl it lets go of
// the selected one, wherever it lands
void Viewer::click(int x, int y, bool let_go) {
    if (session_.playing()) return;   // (a click on the options' window is ImGui's, never here)
    if (area_[2] >= 1 && (x < area_[0] || y < area_[1] || x >= area_[0] + area_[2] || y >= area_[1] + area_[3])) return;   // (outside the editor's hole)
    if (inspect_.active) {
        if (scene_dirty_) refresh();
        auto draw = opt_;
        draw.traces = false;
        draw.solo = -1;
        const auto picked = let_go ? nico::Pick{} : nico::pick_at(camera_frame(), draw, layout(), float(x), float(y));
        inspect_.pick(base_, picked.model);
        scene_dirty_ = true;
        return;
    }
    // (on one of the gizmo's handles: a drag of it begins, and nothing is picked)
    if (editor_on() && gizmo_hover_ >= 0 && gizmo_held_ < 0) {   // (Ctrl as well: it is for steps)
        edits_.end_move();
        if (!edits_.begin_transform(gizmo_which_)) return;
        const nico::Edit* e = edits_.mod().find(gizmo_which_);
        gizmo_from_ = e ? *e : nico::Edit{};
        gizmo_start_ = gizmo_;
        gizmo_held_ = gizmo_hover_;
        gizmo_at_[0] = float(x), gizmo_at_[1] = float(y);
        return;
    }
    select(let_go ? nico::Pick{} : nico::pick_at(seen_, opt_, layout(), float(x), float(y)));
}

// The view the camera's own numbers are told from, as the free camera shows it
const nico::View* Viewer::main_view() const {
    int i = nico::main_view(seen_);
    return i < 0 ? nullptr : &seen_.views[size_t(i)];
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
    scene_dirty_ = true;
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
    if (session_.started()) session_.running()->wide(wide_);
    if (rebuild && source_ && (session_.on_frame() || !capture_path_.empty())) build_scene();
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
    viewer::CameraControl::Mouse mouse;
    for (int b = 0; b < 3; b++) mouse.down[b] = down(buttons[b]);
    mouse.alt = down(VK_MENU);
    mouse.taken = editor_.wants_mouse();
    mouse.x = p.x, mouse.y = p.y;
    POINT c = p;
    RECT rc;
    ScreenToClient(hwnd, &c);
    GetClientRect(hwnd, &rc);
    if (area_[2] >= 1) rc = {LONG(area_[0]), LONG(area_[1]), LONG(area_[0] + area_[2]), LONG(area_[1] + area_[3])};   // (the editor's hole)
    mouse.over_picture = PtInRect(&rc, c) != 0;
    const viewer::CameraControl::Done did = camera_.mouse(mouse);
    if (did.began) presenter_.set_cursor_visible(false);
    if (did.ended) presenter_.set_cursor_visible(true);
    if (did.put_back) SetCursorPos(did.anchor_x, did.anchor_y);
    if (did.scene) scene_dirty_ = true;

    // (the keys are a field's while one of the editor's is typed in)
    if (editor_.wants_keyboard()) return edits_.end_move();
    const float pace = (down(VK_SHIFT) ? 4.0f : 1.0f) * (down(VK_CONTROL) ? 0.25f : 1.0f);
    float right = float(down('D')) - float(down('A')), rise = float(down('E')) - float(down('Q')),
          ahead = float(down('W')) - float(down('S'));
    if (editor_on() && !camera_.flying()) right = rise = ahead = 0;   // (in the editor the keys fly with the right button held: Q W E R are its tools)
    if (camera_.fly(right, rise, ahead, pace, dt)) scene_dirty_ = true;

    if (inspect_.active) return;
    // The selected model, moved (a Mod's edit) for as long as an arrow is down
    right = float(down(VK_RIGHT)) - float(down(VK_LEFT)), rise = float(down(VK_PRIOR)) - float(down(VK_NEXT)),
    ahead = float(down(VK_UP)) - float(down(VK_DOWN));
    const bool keys = right != 0 || rise != 0 || ahead != 0;
    // (a move that cannot begin says why once, not at every picture)
    if (keys && (edits_.moving() || !move_keys_)) move_selected(dt, right, rise, ahead, pace);
    if (!keys) edits_.end_move();
    move_keys_ = keys;
}

// Where the program was started, for the paths it was given
static std::string g_started_in;

// The program itself, started once more with these arguments
static void start_program(const std::vector<std::string>& given) {
    char exe[MAX_PATH];
    if (GetModuleFileNameA(nullptr, exe, MAX_PATH) == 0) return;
    std::string line = std::string("\"") + exe + "\"";
    for (const std::string& a : given) line += " \"" + a + "\"";
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(exe, line.data(), nullptr, nullptr, FALSE, 0, nullptr, g_started_in.c_str(), &si, &pi)) {
        report("The game could not start again (error " + std::to_string(GetLastError()) + ")", true);
        return;
    }
    AllowSetForegroundWindow(pi.dwProcessId);   // (its window in front, as this one was)
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

int Viewer::run(const Args& args) {
    args_ = args;
    const bool player = viewer::PROGRAM.player;
    if (!player) recent_ = recent_projects();
    // The first snapshot: the one given, or the newest of the project given,
    // or of the ones opened last and the games that are found (of the one
    // given with --game alone). None: the project given with no frame, or
    // the start screen
    const std::string given = !args.project.empty() ? args.project : args.game_dir;
    std::vector<std::string> folders;
    if (!player) folders = given.empty() ? known_folders() : std::vector<std::string>{given};
    std::vector<std::string> snaps;
    for (const std::string& dir : folders) snaps.push_back(dir + "\\out\\snap");
    std::string path = args.capture;
    if (path.empty()) path = newest_snapshot(snaps);
    // (a project given, or --play, which wants no snapshot: the game is run from its folder)
    std::string project_dir = args.project;
    if (path.empty() && project_dir.empty() && args.play)
        for (const std::string& dir : folders) {
            const nico::Game* g = game_in(dir);
            if (!module_of(dir).empty() || (g && nico_can_run(g))) {
                project_dir = dir;
                break;
            }
        }
    if (path.empty() && !args.shot.empty()) {
        report(std::string("No snapshot to open. In a game, F9 saves the frame on screen to its out\\snap.\n\n") + usage(), true);
        return 1;
    }

    // Sharp on a screen Windows scales (125 %, 150 %...): the window's pixels
    // are the screen's own, not a smaller picture Windows stretches (which
    // blurs every letter). Its size and the letters' then grow with the scale
    using SetAwareness = BOOL(WINAPI*)(HANDLE);
    if (const auto set = reinterpret_cast<SetAwareness>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext"))))
        set(reinterpret_cast<HANDLE>(-4));   // (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
    // (no larger than most of the screen)
    const float scale = std::min({screen_scale(nullptr), 0.9f * float(GetSystemMetrics(SM_CXSCREEN)) / 1280.0f, 0.85f * float(GetSystemMetrics(SM_CYSCREEN)) / 720.0f});
    // (with the extensions NVIDIA's DLSS needs where the card has them: DLAA or
    // DLSS may be chosen in the options while it runs)
    // (--size: that many pixels inside, whatever the screen's scale)
    const int width = args.width > 0 ? args.width : int(1280 * std::max(scale, 0.5f)), height = args.height > 0 ? args.height : int(720 * std::max(scale, 0.5f));
    // (a game's own program: in the window or the full screen its options were left with)
    // (not the window of a test, put behind the others or out of sight: vk_presenter.cpp's debugging aids)
    const bool aside = std::getenv("NICO_BACKGROUND") || std::getenv("NICO_WINDOW_POS");
    keeps_screen_ = player && args.width == 0 && args.height == 0 && !aside;
    if (player) load_screen();
    presenter_.set_vsync(vsync_);
    // (the pipelines the GPU's driver compiles, kept beside the exe for the next run)
    presenter_.set_pipeline_cache_file(exe_folder() + viewer::PROGRAM.pipelines);
    presenter_.set_window_class(viewer::PROGRAM.id);
    // Show the logo and the first snapshot at the same size. Scripted
    // screenshots and explicit window sizes keep their original dimensions.
    const bool fullscreen = args.shot.empty() && args.width == 0 && args.height == 0 && display_mode_ != 0;
    if (!presenter_.init(viewer::PROGRAM.name, width, height, true, fullscreen)) {
        report("Could not start Vulkan. Update the graphics driver: the engine needs Vulkan 1.3, or 1.2 with VK_KHR_dynamic_rendering.", true);
        return 1;
    }
    printf("GPU: %s\n", presenter_.device_name().c_str());
    if (player) start_screen();
    g_window_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(presenter_.hwnd(), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(alt_filter)));
    aspect_ = args.aspect;
    for (int i = 0; i < int(std::size(MSAA_STEPS)); i++)   // (--msaa 3 is 2x: the most samples not above it)
        if (MSAA_STEPS[i].value <= args.msaa && (!player || args.msaa_given)) msaa_ = i;   // (a player's: load_screen)
    if (!renderer_.init(presenter_, MSAA_STEPS[msaa_].value, aspect_)) {
        report("Could not start the 3D renderer: the graphics card or its driver lacks something it needs.", true);
        return 1;
    }
    printf("Ray tracing: %s\n", renderer_.ray_queries() ? "the graphics card has it" : "not on this graphics card (the effects that need it are left out)");
    devices_.init();   // (no gamepads this run if it cannot: it says why)
    if (mice_.init(presenter_.hwnd())) presenter_.raw_input = [this](HRAWINPUT input) { mice_.on_input(input); };
    // (the places the panels are left in are kept beside the program)
    // (the program was NicoViewer.exe before: the places it kept are taken on, once)
    const std::string places = player ? "" : exe_folder() + "NicoEngine-editor.ini", old_places = exe_folder() + "NicoViewer-editor.ini";
    if (!player && !file_exists(places) && file_exists(old_places)) CopyFileA(old_places.c_str(), places.c_str(), TRUE);
    if (editor_.init(presenter_, places)) g_editor = &editor_;
    else printf("The editor's panels could not be started: the picture alone, and what they would say in the console\n");
    presenter_.save_pipeline_cache();   // what start-up compiled, kept even if the run ends without shutdown()
    presenter_.set_cursor_visible(true);

    // (a game's own program: the game of its own folder, at once. What is wrong was said)
    if (player) {
        if (!use_game(exe_folder() + ".") || !data_ok_ || set_failed_) return 1;
        play();
        if (!session_.started()) return 1;
        // (its power-on tests go by behind the frontend, and it waits on its first picture)
        show_card_ = false;
        if (editor_.ok()) {
            load_front();
            using Screen = viewer::Frontend::Screen;
            open_front(front_.arcade ? Screen::Loading : !args.menu && begin_splash() ? Screen::Splash : Screen::Main);
        }
    }
    const bool opened = player || (!path.empty() ? open(path) : !project_dir.empty() && open_project(project_dir));
    // (what was given and cannot be opened ends the run, as a script expects; what was found by itself leaves the start screen)
    if (!opened && (!args.capture.empty() || !args.project.empty() || !args.shot.empty())) return 1;
    set_title();
    if (game_ && args.play && !player) play();
    if (!game_) say(recent_.empty() ? "No project open: File > Open a project (a game's folder)" : "No project open: one of the recent ones, or File > Open a project");
    // --shot: the picture alone, and no setting that is not one
    if (!args.shot.empty()) {
        if (set_failed_) return 2;
        show_editor_ = false;
        RECT inside;
        GetClientRect(presenter_.hwnd(), &inside);
        if (args.width > 0 && (inside.right != args.width || inside.bottom != args.height))
            printf("--size %dx%d does not fit this screen: the picture is %ldx%ld\n", args.width, args.height, inside.right, inside.bottom);
    }
    int shot_left = args.shot.empty() ? -1 : args.frames;   // pictures until --shot's is taken (-1: none)
    int result = 0;
    if (!args.shot.empty()) DeleteFileA(args.shot.c_str());   // (one of a run before is not this run's)

    presenter_.input_hook = [this](UINT msg, WPARAM wp, LPARAM lp) -> bool {
        switch (msg) {
        case WM_KEYDOWN: return key(wp, (lp & (1 << 30)) != 0);
        case WM_LBUTTONDOWN:
            // (with Alt it is an orbit)
            if (GetKeyState(VK_MENU) >= 0) click(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (wp & MK_CONTROL) != 0);
            return true;
        case WM_MOUSEWHEEL:
            if (!session_.playing()) camera_.wheel(float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);   // (poll moves the camera)
            return true;
        }
        return false;
    };

    // The pictures that may wait for the screen, and Motion Smooth's time in
    // refreshes (program.h): as the program asks, or as a variable set before the start says
    const int queue_depth = [] {
        const char* value = std::getenv("NICO_R3D_QUEUE");
        if (!value || !*value) return viewer::PROGRAM.present_queue;
        return !std::strcmp(value, "2") ? 2 : !std::strcmp(value, "3") ? 3 : 0;
    }();
    const bool refresh_motion = [] {
        const char* value = std::getenv("NICO_R3D_REFRESH_CLOCK");
        return value && *value ? !std::strcmp(value, "1") : viewer::PROGRAM.refresh_clock;
    }();
    const bool two_in_flight = [] {
        const char* value = std::getenv("NICO_R3D_IN_FLIGHT");
        return value && *value ? !std::strcmp(value, "2") : viewer::PROGRAM.two_in_flight;
    }();
    if (two_in_flight) printf("[video] two pictures in flight with Motion Smooth\n");
    viewer::RefreshClock refresh_clock;
    bool paced = false, waited = false;
    viewer::PictureTimer timer;
    // How often a picture is drawn, as the options have it (Vsync, Max FPS, Background FPS)
    const auto rate = [&] {
        return viewer::PictureRate{vsync_ != 0, smoothing() && !in_menus(), max_fps_, screen_hz_, in_background_};
    };
    // Before the window's messages (the mice are among them), the clock and
    // the controls, so what the player does while it waits is in this picture.
    // Not in the menus, the editor, a limited rate, without Vsync, nor on a card that cannot wait for a present
    const auto wait_for_screen = [&] {
        in_background_ = viewer::PROGRAM.player && background_fps_ && !aside && GetForegroundWindow() != presenter_.hwnd();
        paced = (queue_depth || refresh_motion || syncs()) && viewer::PROGRAM.player && (smoothing() || syncs()) && !in_menus() && session_.on_frame() &&
                vsync_ && !in_background_ && rate().refreshes(screen_hz_) == 1 && check_step_ < 0 && presenter_.can_wait_present() && !IsIconic(presenter_.hwnd());
        presenter_.set_in_flight(paced && two_in_flight ? 2 : 1);
        const int depth = syncs() ? 2 : queue_depth;   // (two of the game's frames are 35 ms already)
        waited = paced && depth && presenter_.limit_queue(depth, 50'000'000) > 0;
        timer.wait(rate().interval());
    };
    auto before = std::chrono::steady_clock::now();
    while (wait_for_screen(), presenter_.pump()) {
        auto now = std::chrono::steady_clock::now();
        float dt = std::min(std::chrono::duration<float>(now - before).count(), 0.1f);
        before = now;
        // Sync to monitor: this refresh begins the game's next frame
        {
            const bool can = syncs() && session_.playing() && session_.on_frame() && !in_menus() && vsync_ && !in_background_ &&
                             check_step_ < 0 && !IsIconic(presenter_.hwnd());
            const double at = std::chrono::duration<double>(now.time_since_epoch()).count();
            const bool was = monitor_sync_.on;
            const double hz = monitor_sync_.step(at, can, screen_hz_, 1.0 / GAME_FRAME_SECONDS);
            if (nico::Live* live = session_.running(); live && (hz > 0 || was)) {
                live->by_refresh(hz);
                if (hz > 0) live->refreshed();
            }
            if (can && was != monitor_sync_.on) printf("[video] sync to monitor: %s (%.3f Hz)\n", monitor_sync_.on ? "on" : "off", monitor_sync_.rate());
        }
        // (only Motion Smooth's clock: the timers and the controls keep the real time)
        float motion_dt = dt;
        if (refresh_motion && paced && smoothing() && (!queue_depth || waited))
            motion_dt = float(refresh_clock.step(dt, screen_hz_));
        else
            refresh_clock.reset();

        // (started outside the window procedure; the window is drawn and
        // answers Windows while the dialog is open, and takes no key or click:
        // the dialog disables it)
        if (ask_open_) {
            ask_open_ = false;
            dialog_.ask(presenter_.hwnd(), game_dir_.empty() ? "" : game_dir_ + "\\out\\snap");
        }
        // (the player sure that the game that runs ends: it does, then what waited on it)
        if (end_ask_.sure) {
            const EndAsk ask = end_ask_;
            end_ask_ = {};
            end_game();
            if (ask.then == AfterEnd::Close) close_project();
            else if (ask.then == AfterEnd::Project) open_project(ask.path);
            else if (ask.then == AfterEnd::Snapshot) open(ask.path);
        }
        // (a crosshair of a player's own)
        if (pick_sight_ >= 0 && !sight_dialog_.open())
            sight_dialog_.ask(presenter_.hwnd(), "", false, pick_sight_ ? "Player 2 crosshair" : "Player 1 crosshair"), picking_sight_ = pick_sight_;
        pick_sight_ = -1;
        if (std::string picked; sight_dialog_.done(picked) && !picked.empty()) take_sight_picture(picking_sight_, picked);
        if (std::string picked; dialog_.done(picked)) pending_open_ = picked;
        if (!pending_open_.empty()) {
            std::string next;
            next.swap(pending_open_);
            open(next);   // (one that cannot be read leaves the frame in hand)
        }
        // (and Ctrl+O's, for a folder: the one above the project in hand to start in, where the games' folders are)
        if (ask_project_) {
            ask_project_ = false;
            const std::string around = !game_dir_.empty() ? game_dir_ : !recent_.empty() ? recent_[0].dir : "";
            project_dialog_.ask(presenter_.hwnd(), around.empty() ? "" : parent_of(around), true);
        }
        if (std::string picked; project_dialog_.done(picked)) pending_project_ = picked;
        if (!pending_project_.empty()) {
            std::string next;
            next.swap(pending_project_);
            open_project(next);   // (one that cannot be opened leaves the one in hand)
        }

        // A fixed game window can restore a maximised editor and vice versa.
        // Set the frame before both GetClientRect and ImGui's NewFrame.
        presenter_.set_resizable(editor_on());
        RECT rc;
        GetClientRect(presenter_.hwnd(), &rc);
        const bool resized = rc.right != client_w_ || rc.bottom != client_h_;
        if (resized) {
            client_w_ = rc.right, client_h_ = rc.bottom;
            scene_dirty_ = true;   // (the wire frame's lines are a pixel wide at any size)
            tell_wide();
        }
        note_screen(resized);
        // The game going: the keyboard, the pads and the wheel are its controls
        // while the window is in front (the devices are read all the time: one
        // may be plugged in at any moment), and each frame it makes takes the
        // place of the one before.
        // Held, the frame it stopped on comes once more (the last it made)
        const bool in_front = GetForegroundWindow() == presenter_.hwnd();
        devices_.poll(in_front);
        note_pad_style();
        give_mice(in_front);
        // (the mouse's buttons are among the keys, as the hand has them:
        // GetAsyncKeyState tells them as they are on the mouse)
        // In the editor a click on a panel or on the bar is the editor's, not a shot
        const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
        const bool buttons = !playing_in_editor() || mouse_on_picture();
        const std::function<bool(int)> keys = [swapped, buttons](int vk) {
            const bool button = vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
            if (button && !buttons) return false;
            if (swapped && (vk == VK_LBUTTON || vk == VK_RBUTTON)) vk = vk == VK_LBUTTON ? VK_RBUTTON : VK_LBUTTON;
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
        };
        // (a control that is a key may be a joystick's button, or one mouse's: settings.h's inputs)
        const std::function<bool(int)> held = [&](int code) { return nico::input_held(code, keys, &devices_, &mice_now_); };
        // MENU (a player's input for the game's menu, a light gun's side button):
        // what F1 does, the game going, held or under the menu: the options
        // open and the game stands still, again and they close and it goes on
        // as it was (held: still held). Not read while a row of the menu
        // listens for an input: what it gives MENU then is no press until let
        // go (light_guns.h). A press that opens or closes the menu is nothing
        // else of the menu's (a pad's button that is MENU chooses no row)
        bool menu_pressed = false;
        if (nico::Live* live = session_.running()) {   // (a game started: F5)
            menu_pressed = live->menu(in_front && !menu_.listening() ? &held : nullptr) != 0;
            if (menu_pressed) player ? toggle_pause() : toggle_menu();
        }
        // The menu: any pad drives it, and both sticks pressed open it
        // (and a game's own devices, read for its pages of the menu: a wheel's hat and buttons)
        const nico::Pad pad = nico::any_pad(devices_);
        if (POINT at{}; in_front && GetCursorPos(&at)) {
            const bool button = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
            pointer_.look(pad, at.x, at.y, button);
        }
        const bool in_front_end = front_.is_open() && !menu_.is_open();
        // (read closed too: a stick already held moves nothing)
        viewer::Frontend::Does front_asks = viewer::Frontend::Does::Nothing;
        if (!menu_.is_open() && !art_.menu_leaves) {
            front_asks = front_.pad(pad);
        }
        front_.step(dt);
        // (the main menu from a game half way: one that does not find its way back begins in a new run)
        session_.step();
        home_for_ = session_.going_home() ? home_for_ + dt : 0;
        if (home_for_ > 5 && !again_) start_again();
        if (front_.loaded(session_.seen())) session_.under_menu(false), front_let_go_ = true;
        // (the PC edition: a game over, seen to its end, goes back to the main
        // menu; the arcade original to what its cabinet shows between games)
        if (const bool goes = session_.in_game(); goes != went_ && !in_menus()) {
            went_ = goes;
            if (!goes && player && !front_.arcade && session_.playing()) {
                open_front(viewer::Frontend::Screen::Main);
                front_.rest(0.9f);
            }
        }
        if (menu_pressed) {
            listen_inputs(false);
        } else if (in_front_end) {
            listen_inputs(false);
            front_does(front_asks);
        } else if (menu_.is_open()) {
            const int chosen = menu_.chosen(), page = menu_.page(), row = menu_.row(), choice = menu_.choice();
            const bool listening = menu_.listening(), listing = menu_.listing();
            const std::string note = menu_.note();
            menu_.pad(pad);
            // (after the pad, and only for a row that listened before it: the
            // pad's press that makes one listen is not what it hears)
            listen_inputs(in_front && listening);
            if (nico::Live* live = session_.live())
                for (const nico::Menu::Key k : live->in_menu(in_front)) menu_.key(k);
            menu_.driven(pointer_.by_pad());
            menu_.wait(dt);
            if (!menu_.is_open() || chosen != menu_.chosen() || page != menu_.page() || row != menu_.row() || choice != menu_.choice() ||
                listening != menu_.listening() || listing != menu_.listing() || note != menu_.note())
                menu_done();
            else menu_game();
        } else if (listen_inputs(false); pad.down[nico::Pad::LeftStick] && pad.down[nico::Pad::RightStick] &&
                   (pad.pressed[nico::Pad::LeftStick] || pad.pressed[nico::Pad::RightStick])) {
            player ? toggle_pause() : toggle_menu(true);
        }
        if (session_.playing() && !in_menus()) {   // (under the menu the game's devices were read for it)
            // Where the mouse points in the game's own screen, for a game that is aimed with it
            POINT at{};
            float pointer[2];
            if (in_front && GetCursorPos(&at) && ScreenToClient(presenter_.hwnd(), &at) && to_game_screen(at, pointer))
                session_.running()->pointer(pointer[0], pointer[1]);
            // (the click, the key or the button that closed a menu fires nothing: let go of first)
            if (front_let_go_) {
                front_let_go_ = std::any_of(std::begin(pad.down), std::end(pad.down), [](bool d) { return d; });
                for (const int vk : {VK_LBUTTON, VK_RETURN, VK_SPACE, VK_ESCAPE}) front_let_go_ |= keys(vk);
            }
            session_.running()->controls(in_front && !front_let_go_ ? &held : nullptr);
            if (player && session_.running()->pause_asked()) {   // (a pad's START, its player in the game)
                toggle_pause();
            }
        }
        // (where this picture's time in the viewer goes, for F9's report: PaceLog)
        float parts[5] = {};
        auto mark = [&, last = now](float& into) mutable {
            const auto t = std::chrono::steady_clock::now();
            into = std::chrono::duration<float, std::milli>(t - last).count();
            last = t;
        };
        mark(parts[0]);
        if (session_.on_frame() && (!inspect_.active || session_.playing())) {
            if (smoothing()) step_pace(motion_dt);
            else pace_.stop(), take_live_frame();
        }
        mark(parts[1]);
        if (!session_.playing() && !menu_has_keys()) poll(dt);
        if (scene_dirty_) refresh();
        mark(parts[2]);
        // The editor: made anew every picture (not while the game goes; under
        // the menu as it is, answering nothing), and the picture in its hole
        if (dt > 0) fps_ = fps_ <= 0 ? 1 / dt : fps_ * 0.95f + 0.05f / dt;
        const float k = screen_scale(presenter_.hwnd());
        // The letters as tall as the options say, in the screen's own pixels:
        // a desktop program's size, whatever the window's. A size being
        // dragged to is taken when the button is let go: taken at once, the
        // options' window and the slider in it would change size under the
        // pointer, and the size with them, back and forth
        if (text_size_drawn_ != text_size_ && !(editor_.ok() && ImGui::GetIO().MouseDown[0])) text_size_drawn_ = text_size_;
        editor_.begin(float(text_size_drawn_) * k);
        // (the light guns' white border while a game fills the window, its menus over it too)
        presenter_.set_gun_border(session_.running() && !editor_on() ? session_.running()->gun_border() : 0.0f);
        if (editor_on()) draw_editor();
        if (editor_.ok()) draw_end_ask();
        if (front_.is_open()) draw_front(dt);
        else if (menu_.is_open() && editor_.ok()) draw_options();
        step_menu_music(dt);
        place_picture();   // the overlays and this frame share the new area
        if (inspect_.active && !in_menus() && editor_.ok()) draw_instances();
        else if (session_.playing() && !in_menus() && show_card_ && editor_.ok()) draw_card();
        if (editor_.ok() && ImGui::GetTime() < note_until_) draw_note();
        viewer::Pointer::Now arrow;
        arrow.splash = front_.screen() == viewer::Frontend::Screen::Splash;
        arrow.marks = menu_.own() >= 0 && std::count_if(menu_.rows().begin(), menu_.rows().end(), [](const nico::Row& r) { return r.points; }) > 1;
        arrow.menus = in_menus(), arrow.plays = session_.playing(), arrow.player = player;
        arrow.aimed = arrow.plays && !arrow.menus && editor_.ok() && draw_sights();
        arrow.aimed |= arrow.plays && session_.running() && session_.running()->aimed();   // (its sights Off: the game may have its own)
        arrow.panels = playing_in_editor() || inspect_.active, arrow.on_picture = mouse_on_picture();
        if (camera_.drag() == Drag::None) presenter_.set_cursor_visible(pointer_.shown(arrow));
        mark(parts[3]);
        editor_.end();
        mark(parts[4]);

        {
            const VkPresenter::Timing tm = presenter_.take_timing();
            if (session_.playing() && check_step_ < 0) {
                PaceLog& l = pace_log_[pace_logged_++ % pace_log_.size()];
                l = {dt, between(), float(tm.gpu_wait * 1000), float(tm.record * 1000), float(tm.present * 1000), {},
                     pace_.clock, pace_.from, pace_.to, base_.number, took_now_, float(pace_.lead)};
                memcpy(l.work, work_ms_, sizeof(l.work));
            }
        }
        took_now_ = false;
        memcpy(work_ms_, parts, sizeof(work_ms_));
        step_check();
        // Max FPS below the screen's rate, while Motion Smooth runs: in whole
        // refreshes, the ones in between show the picture before again (the
        // editor's windows and the sights drawn anew on it)
        // (without Vsync, or in the background, the timer leaves the time between them)
        const int every = pace_.on && check_step_ < 0 ? rate().refreshes(fps_) : 1;
        repeat_count_ = every > 1 ? (repeat_count_ + 1) % every : 0;
        const bool repeat = repeat_count_ != 0;
        if (!repeat) renderer_.set_between(between());
        // Dynamic resolution (DLAA, DLSS): a picture's time on the graphics
        // card is the refreshes until the next one is drawn. A frame held
        // (no game playing) is the same picture each time: always all of it
        if (--hz_check_ <= 0) screen_hz_ = screen_hz(presenter_.hwnd()), hz_check_ = 120;   // (the window may change screens)
        renderer_.set_gpu_budget(session_.playing() ? float(1000.0 * rate().budget(every)) : 0.0f);
        // The weather the game asks for (where the Effects page leaves it to
        // the game), and after the picture what the game hears of it: the
        // renderer's rain and lightning, for its own sound
        renderer_.set_game_weather(session_.started() ? session_.running()->weather() : -1);
        presenter_.frame([&](VkCommandBuffer cmd, VkImageView view, VkExtent2D extent) {
            if (repeat) renderer_.record_repeat(cmd, view, extent);
            else renderer_.record(cmd, view, extent);
            editor_.record(cmd, view, extent);
        });
        // --shot: the picture after the last one counted is saved as it is
        // presented, and the one after that ends the program
        if (shot_left == 0) {
            if (file_exists(args.shot)) printf("Picture saved to %s (%d x %d, after %d pictures)\n", args.shot.c_str(), client_w_, client_h_, args.frames);
            else fprintf(stderr, "The picture could not be written to %s\n", args.shot.c_str()), result = 1;
            break;
        }
        if (shot_left > 0 && --shot_left == 0) presenter_.capture_next(args.shot);
        if (session_.started() && !repeat)
            session_.running()->weather_heard(session_.playing() ? renderer_.own_rain() : 0.0f, renderer_.strikes(),
                                              renderer_.last_strike());
        // DLAA or DLSS asked for on a card without them (or without
        // nvngx_dlss.dll beside the program): MSAA, and the options say so
        if (aa_check_ && !renderer_.antialiasing_pending()) {
            aa_check_ = false;
            if (msaa_ >= AA_DLSS_FIRST && !renderer_.dlss_active()) {
                const int instead = first_antialiasing();
                say(std::string("DLAA and DLSS need an NVIDIA RTX card, and nvngx_dlss.dll next to the program: ") + (instead == AA_FXAA ? "FXAA" : "MSAA 4x") + " instead", true);
                set_quality("msaa", instead);
                keep("msaa", instead);
            }
        }
    }
    // A game that ran is parked first: its sound stops, what it keeps is written
    // (one that ended before has been)
    const bool ran = session_.any_ran();
    if (log_) fclose(log_), log_ = nullptr;
    drop_spare();
    if (ran) session_.stop();
    devices_.shutdown();
    art_.splash.close(), art_.music.close();
    g_editor = nullptr;
    if (editor_.ok()) vkDeviceWaitIdle(presenter_.device());
    art_.living.shutdown();
    editor_.shutdown();
    renderer_.shutdown();
    presenter_.shutdown();
    if (again_) start_program(args_.again);
    if (ran) {   // (its thread cannot be ended, only left behind: no way out through main's own)
        fflush(stdout);
        ExitProcess(0);
    }
    return result;
}

static bool parse_args(int argc, char** argv, Args& args, std::string& error) {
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
        } else if (a == "--menu" && viewer::PROGRAM.player) {
            args.menu = true;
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
            args.msaa_given = true;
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
        } else if (a == "--shot") {
            if (!value(args.shot)) return false;
        } else if (a == "--frames") {
            std::string n;
            if (!value(n)) return false;
            args.frames = std::clamp(atoi(n.c_str()), 1, 100000);
        } else if (a == "--size") {
            std::string v;
            if (!value(v)) return false;
            if (sscanf(v.c_str(), "%dx%d", &args.width, &args.height) != 2 || args.width < 320 || args.height < 240 || args.width > 16384 || args.height > 16384) {
                error = "--size takes the window's inside in pixels (1280x720), not \"" + v + "\"";
                return false;
            }
        } else if (a == "--set") {
            std::string v;
            if (!value(v)) return false;
            const size_t eq = v.find('=');
            char* end = nullptr;
            const long n = eq == std::string::npos ? 0 : strtol(v.c_str() + eq + 1, &end, 10);
            if (eq == std::string::npos || eq == 0 || end == v.c_str() + eq + 1 || *end) {
                error = "--set takes a setting's id and its value as a number (fx_bloom=2), not \"" + v + "\"";
                return false;
            }
            args.set.emplace_back(v.substr(0, eq), int(n));
        } else if (a.rfind("--", 0) == 0) {
            error = "unknown option " + a;
            return false;
        } else if (dir_exists(a) && args.project.empty() && args.capture.empty()) {
            args.project = a;   // (a game's folder: its project)
        } else if (args.capture.empty() && args.project.empty()) {
            args.capture = a;
        } else {
            error = "one snapshot or one game's folder at a time";
            return false;
        }
    }
    if (!args.project.empty() && !args.game_dir.empty()) {
        error = "a game's folder, or --game for the snapshot's: not both";
        return false;
    }
    if (!args.shot.empty() && args.play) {
        error = "--shot takes a snapshot's picture: not with --play";
        return false;
    }
    return true;
}

// A game's own program is a windowed one: started from a terminal, what it
// says goes to that terminal; redirected to a file or a pipe, there
static void attach_parent_console() {
    auto valid = [](DWORD which) {
        HANDLE h = GetStdHandle(which);
        return h != nullptr && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN;
    };
    const bool out = valid(STD_OUTPUT_HANDLE), err = valid(STD_ERROR_HANDLE);
    if ((out && err) || !AttachConsole(ATTACH_PARENT_PROCESS)) return;   // (a double click: no terminal at all)
    if (!out && !freopen("CONOUT$", "w", stdout)) return;
    if (!err && !freopen("CONOUT$", "w", stderr)) return;
}

int main(int argc, char** argv) {
    if (viewer::PROGRAM.player) attach_parent_console();
    Args args;
    std::string error;
    if (!parse_args(argc, argv, args, error)) {
        fprintf(stderr, "%s\n\n%s", error.c_str(), usage().c_str());
        return 2;
    }
    if (viewer::PROGRAM.player && !(args.capture + args.project + args.game_dir + args.mod + args.shot).empty()) {
        fprintf(stderr, "%s runs its own game alone\n\n%s", viewer::PROGRAM.id, usage().c_str());
        return 2;
    }
    if (args.help) {
        printf("%s", usage().c_str());
        return 0;
    }
    // (what start_again gives the program again: all but the menu and the window's size, which are its own to say)
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--size") i++;
        else if (a != "--menu") args.again.push_back(a);
    }
    g_started_in = full_path(".");
    // (as they are from here: the viewer goes to work in the game's folder)
    args.capture = full_path(args.capture);
    args.project = full_path(args.project);
    args.game_dir = full_path(args.game_dir);
    args.data_dir = full_path(args.data_dir);
    args.textures_dir = full_path(args.textures_dir);
    args.mod = full_path(args.mod);
    args.shot = full_path(args.shot);
    g_no_boxes = !args.shot.empty();
    if (!args.game_dir.empty() && !is_project(args.game_dir)) {
        report("There is no game this engine knows in " + args.game_dir + ".\n\n" + usage(), true);
        return 1;
    }
    // What is selected in the editor stays selected when the game draws it in another viewport.
    // A game's own program shows nothing of it and does not pay for it
    if (!viewer::PROGRAM.player) nico::PlacementViews::prefer();
    // On the heap: the 3D renderer alone is larger than is comfortable on the stack
    auto viewer = std::make_unique<Viewer>();
    return viewer->run(args);
}
