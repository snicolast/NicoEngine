// A game's module loaded by the engine (host/game_module.h): a library made
// up for the test (tests/test_game.c, plain C, as a game's own nico_<id>.dll
// is) is loaded, its version checked, its snapshots and the game running
// read through its tables, and it is let go of, or kept once its game was
// started. Libraries that are no game's, or of another version of the API,
// are refused with a reason. No window, no board, no game.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "game_module.h"

static int g_failed = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                   \
        }                                                                 \
    } while (0)

namespace {

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

#ifdef _WIN32
// (Windows finds a library already loaded by a path of backslashes alone)
std::string native(const char* path) {
    std::string out = path;
    for (char& c : out)
        if (c == '/') c = '\\';
    return out;
}
#endif

// The test game's own counts, read through a second hold of its library
// (let go of again before the test looks at whether the module let go of it)
enum { SOURCES, SOURCES_CLOSED, LIVES, LIVES_CLOSED, STARTS, STOPS, FRAMES, OPENED };
struct Counts {
    void* library = nullptr;
    const int* at = nullptr;
    explicit Counts(const char* path) {
#ifdef _WIN32
        library = LoadLibraryA(native(path).c_str());
        if (library) at = reinterpret_cast<const int* (*)()>(reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), "test_game_counts")))();
#else
        library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (library) at = reinterpret_cast<const int* (*)()>(dlsym(library, "test_game_counts"))();
#endif
    }
    ~Counts() {
#ifdef _WIN32
        if (library) FreeLibrary(static_cast<HMODULE>(library));
#else
        if (library) dlclose(library);
#endif
    }
    int operator[](int i) const { return at ? at[i] : -1; }
};

// The library is still loaded in the program
bool loaded(const char* path) {
#ifdef _WIN32
    return GetModuleHandleA(native(path).c_str()) != nullptr;
#else
    void* library = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (library) dlclose(library);
    return library != nullptr;
#endif
}

}   // namespace

int main() {
    std::string error;

    // ---- Refused, with a reason, and nothing stays loaded ----
    CHECK(!nico::GameModule::load("no_such_module_anywhere.dll", error));
    CHECK(has(error, "no_such_module_anywhere.dll could not be loaded: "));
    error.clear();
    CHECK(!nico::GameModule::load(TEST_NO_ENTRY_PATH, error));
    CHECK(has(error, "is not a game's module"));
    CHECK(!loaded(TEST_NO_ENTRY_PATH));
    error.clear();
    CHECK(!nico::GameModule::load(TEST_OLD_PATH, error));
    CHECK(has(error, "version 5 of the game API, older than this engine opens"));
    CHECK(has(error, "build the game again"));
    CHECK(!loaded(TEST_OLD_PATH));
    error.clear();
    CHECK(!nico::GameModule::load(TEST_NEW_PATH, error));
    CHECK(has(error, "newer than this engine reads"));
    CHECK(has(error, "update the engine"));
    CHECK(!loaded(TEST_NEW_PATH));
    CHECK(nico::module_version_problem(NICO_GAME_API_VERSION).empty());
    CHECK(nico::module_version_problem(nico::MODULE_API_FIRST).empty());
    CHECK(!nico::module_version_problem(nico::MODULE_API_FIRST - 1).empty());

    // ---- One never started is let go of with the module ----
    error.clear();
    CHECK(nico::GameModule::load(TEST_GAME_PATH, error) && error.empty());
    CHECK(!loaded(TEST_GAME_PATH));

    // ---- The game it is ----
    error.clear();
    std::unique_ptr<nico::GameModule> module = nico::GameModule::load(TEST_GAME_PATH, error);
    CHECK(module && error.empty());
    if (!module) {
        std::printf("%s\n", error.c_str());
        return 1;
    }
    {
        Counts counts(TEST_GAME_PATH);
        CHECK(counts.at);
        const nico::Game& game = module->game();
        CHECK(std::string(game.name) == "Test Game");
        CHECK(std::string(game.id) == "test");
        CHECK(std::string(game.repo) == "TestGame");
        CHECK(std::string(game.exe) == "TestGame.exe");
        CHECK(game.extras == nico::ExtrasAll);
        CHECK(module->table() && module->table()->info->api_version == NICO_GAME_API_VERSION);

        // Its snapshots, through its NicoSource
        {
            std::unique_ptr<nico::Source> source = game.source();
            CHECK(source && counts[SOURCES] == 1);
            std::string note;
            CHECK(source->load_data("data", note));
            std::string why;
            CHECK(!source->open("elsewhere.bin", why));
            CHECK(why == "not a snapshot of the test game");
            CHECK(source->open("out/snap/snap_1.bin", why));
            nico::Frame frame;
            source->frame(nico::PackUse::all(), frame);
            CHECK(frame.number == 1);
            CHECK(frame.vertices.size() == 3 && frame.materials.size() == 1 && frame.views.size() == 1 && frame.models.size() == 1);
            CHECK(frame.vertices.size() == 3 && frame.vertices[1].pos[0] == 1.0f && frame.vertices[2].pos[1] == 1.0f);
            CHECK(frame.materials.size() == 1 && frame.materials[0].texture == 0x1234 && frame.materials[0].replacement == 7);
            CHECK(frame.models.size() == 1 && frame.models[0].id == 0xABCDEF);
            CHECK(frame.views.size() == 1 && frame.views[0].role == nico::View::Role::World && frame.views[0].opaque.count == 3);
            CHECK(frame.screen_w == 496 && frame.screen_h == 384);
            const std::vector<nico::Image> images = source->take_images();
            CHECK(images.size() == 1 && images[0].slot == 7 && images[0].w == 2 && images[0].rgba.size() == 16);
            CHECK(source->take_images().empty());
        }
        CHECK(counts[SOURCES_CLOSED] == 1);   // (the Source gone, its table closed)

        // The game running: started, its frames, stopped, through its table and its NicoLiveFrames
        CHECK(module->can_run());
        {
            std::unique_ptr<nico::Live> live = module->live();
            CHECK(live && counts[LIVES] == 1);
            module->keep();
            CHECK(live->start("data", "save", error));
            CHECK(counts[STARTS] == 1);
            nico::Frame frame;
            CHECK(live->frame(nico::PackUse{}, frame));
            CHECK(frame.number == 101 && frame.vertices.size() == 3);
            CHECK(live->take_images().size() == 1);
            CHECK(has(live->times(), "made by hand; read into the engine's frame "));
            live->stop();
            CHECK(counts[STOPS] == 1);
        }
        CHECK(counts[LIVES_CLOSED] == 1);
    }

    // ---- Let go of: kept once its game was started, else unloaded ----
    CHECK(module->kept());
    module.reset();
    CHECK(loaded(TEST_GAME_PATH));   // (a game that ran ends with the program)

    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("game module: all checks passed\n");
    return 0;
}
