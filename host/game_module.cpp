// A game's module (game_module.h)
#include "game_module.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "frame_tables.h"
#include "hosted_live.h"

namespace nico {

namespace {

// The library at `path`, or nullptr and why not
void* open_library(const std::string& path, std::string& error) {
#ifdef _WIN32
    // (what the module needs beside it is looked for in its own folder
    // first, which Windows finds only in a path of backslashes)
    std::string native = path;
    for (char& c : native)
        if (c == '/') c = '\\';
    HMODULE library = LoadLibraryExA(native.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!library) {
        const DWORD code = GetLastError();
        char text[512] = "";
        FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, sizeof text, nullptr);
        error = text;
        while (!error.empty() && (error.back() == '\n' || error.back() == '\r' || error.back() == ' ' || error.back() == '.')) error.pop_back();
        if (error.empty()) error = "Windows could not load it (error " + std::to_string(code) + ")";
    }
    return reinterpret_cast<void*>(library);
#else
    void* library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        const char* text = dlerror();
        error = text ? text : "it could not be loaded";
    }
    return library;
#endif
}

void* find(void* library, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name));
#else
    return dlsym(library, name);
#endif
}

void close_library(void* library) {
#ifdef _WIN32
    FreeLibrary(reinterpret_cast<HMODULE>(library));
#else
    dlclose(library);
#endif
}

bool named(const char* text) { return text && text[0]; }

}   // namespace

std::string module_version_problem(uint32_t version) {
    if (version > NICO_GAME_API_VERSION)
        return "it is of version " + std::to_string(version) + " of the game API, newer than this engine reads (" +
               std::to_string(NICO_GAME_API_VERSION) + "): update the engine";
    if (version < MODULE_API_FIRST)
        return "it is of version " + std::to_string(version) + " of the game API, older than this engine opens (" +
               std::to_string(MODULE_API_FIRST) + " and on): build the game again with a newer engine";
    return "";
}

std::unique_ptr<GameModule> GameModule::load(const std::string& path, std::string& error) {
    std::string why;
    void* library = open_library(path, why);
    if (!library) {
        error = path + " could not be loaded: " + why;
        return nullptr;
    }
    auto refuse = [&](const std::string& text) -> std::unique_ptr<GameModule> {
        close_library(library);
        error = path + " " + text;
        return nullptr;
    };
    const auto entry = reinterpret_cast<NicoGameEntry>(find(library, "nico_game_entry"));
    if (!entry) return refuse("is not a game's module: it has no nico_game_entry");
    const NicoGame* table = entry();
    if (!table || !table->info) return refuse("gave no game: its nico_game_entry has no table");
    if (const std::string problem = module_version_problem(table->info->api_version); !problem.empty())
        return refuse("cannot be opened: " + problem);
    const NicoGameInfo& info = *table->info;
    if (!named(info.name) || !named(info.id)) return refuse("names no game: its NicoGameInfo has no name or no id");
    // (every game saves its snapshots: the frames of its own a project shows first)
    if (!table->new_source) return refuse("gives no frames of its snapshots (NicoGame::new_source)");

    std::unique_ptr<GameModule> module(new GameModule);
    module->library_ = library;
    module->table_ = table;
    module->path_ = path;
    module->name_ = info.name;
    module->id_ = info.id;
    module->repo_ = info.repo ? info.repo : "";
    module->exe_ = info.exe ? info.exe : "";
    Game& game = module->game_;
    game.name = module->name_.c_str();
    game.id = module->id_.c_str();
    game.repo = module->repo_.c_str();
    game.exe = module->exe_.c_str();
    game.source = [table] { return table_source(table->new_source()); };
    // (any nonzero value of an older game: all of them, as before)
    game.extras = table->extras == 0 ? 0u : info.api_version >= 13 ? uint32_t(table->extras) : uint32_t(nico::ExtrasAll);
    static_assert(NICO_TOUCH_NIGHT_LIGHTS == TouchNightLights && NICO_TOUCH_DARK_AHEAD == TouchDarkAhead &&
                      NICO_TOUCH_SPACE_BACKDROP == TouchSpaceBackdrop && NICO_TOUCH_SPACE_LOOK == TouchSpaceLook &&
                      NICO_TOUCH_EXPLOSIONS == TouchExplosions && NICO_TOUCH_GLOW_LIGHT == TouchGlowLight &&
                      NICO_TOUCH_GLOSSY_BLACK == TouchGlossyBlack && NICO_TOUCH_SAND == TouchSand &&
                      NICO_TOUCH_FILL_GAPS == TouchFillGaps && NICO_TOUCH_RELIEF == TouchRelief && NICO_EXTRAS_ALL == ExtrasAll &&
                      NICO_EXTRAS_NIGHT_SKY == ExtrasNightSky && NICO_EXTRAS_SHAFTS == ExtrasShafts &&
                      NICO_EXTRAS_FIXED_CLOUDS == ExtrasFixedClouds && NICO_EXTRAS_HAZE == ExtrasHaze &&
                      NICO_EXTRAS_BLOOM == ExtrasBloom && NICO_EXTRAS_SHADOWS == ExtrasShadows &&
                      NICO_EXTRAS_OCCLUSION == ExtrasOcclusion && NICO_EXTRAS_SUN == ExtrasSun &&
                      NICO_EXTRAS_HDR == ExtrasHdr && NICO_EXTRAS_RAY_TRACING == ExtrasRayTracing &&
                      NICO_EXTRAS_SOFT == ExtrasSoft && NICO_EXTRAS_RIM == ExtrasRim && NICO_EXTRAS_SHARPEN == ExtrasSharpen &&
                      NICO_EXTRAS_EXPLOSIONS == ExtrasExplosions && NICO_EXTRAS_WATER == ExtrasWater && NICO_TOUCH_WATER == TouchWater,
                  "the game API's touches are nico::Touch");
    game.touches = info.api_version >= 8 ? table->touches : 0u;
    game.refreshes = info.api_version >= 26 && table->by_refresh && table->refreshed;
    return module;
}

GameModule::~GameModule() {
    if (library_ && !kept_) close_library(library_);
}

bool GameModule::can_run() const { return table_->start && table_->new_live_frames; }

std::unique_ptr<Live> GameModule::live() const {
    if (!can_run()) return nullptr;
    return hosted_live(table_, table_->new_live_frames());
}

}   // namespace nico
