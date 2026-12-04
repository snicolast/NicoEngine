// The engine's projects as text (viewer/projects.h): the module a game's
// nicoengine.toml names, and the list of the projects opened last. No file,
// no game.
#include <cstdio>
#include <string>
#include <vector>

#include "projects.h"

static int g_failed = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                   \
        }                                                                 \
    } while (0)

using viewer::Recent;

int main() {
    // ---- The module a game's nicoengine.toml names ----
    CHECK(std::string(viewer::PROJECT_FILE) == "nicoengine.toml");
    const std::string file =
        "# The Lost World for NicoEngine\n"
        "\n"
        "module = \"build/nico_lw.dll\"   # the game for the engine\n"
        "\n"
        "[later]\n"
        "scenes = [\"a\"]\n";
    CHECK(viewer::module_named(file) == "build/nico_lw.dll");
    CHECK(viewer::module_named("module='build\\nico_lw.dll'\r\n") == "build\\nico_lw.dll");   // (literal: as written)
    CHECK(viewer::module_named("module = \"build\\\\nico_lw.dll\"") == "build\\nico_lw.dll");
    CHECK(viewer::module_named("exe = \"Game.exe\"\n").empty());
    CHECK(viewer::module_named("").empty());
    CHECK(viewer::module_named("[fetch]\nmodule = \"inside/a/table.dll\"\n").empty());   // (a table's key is the table's)
    CHECK(viewer::module_named("# module = \"commented.dll\"\n").empty());
    CHECK(viewer::module_named("module_old = \"other.dll\"\nmodule = \"this.dll\"\n") == "this.dll");
    CHECK(viewer::module_named("module = \"never closed\n").empty());

    // ---- The same folder, as Windows writes it ----
    CHECK(viewer::same_folder("D:\\Emus\\LostWorldNative", "d:/emus/lostworldnative/"));
    CHECK(viewer::same_folder("D:\\Emus\\LostWorldNative\\", "D:\\Emus\\LostWorldNative"));
    CHECK(!viewer::same_folder("D:\\Emus\\LostWorldNative", "D:\\Emus\\LostWorldNative2"));

    // ---- The projects opened last ----
    std::vector<Recent> list = viewer::read_recent("D:\\Games\\A\tGame A\nD:\\Games\\B\n\nd:/games/a/\tAgain\nD:\\Games\\C\tGame C\r\n");
    CHECK(list.size() == 3);   // (a folder once, the first line of it; empty lines left out)
    CHECK(list.size() == 3 && list[0] == (Recent{"D:\\Games\\A", "Game A"}) && list[1] == (Recent{"D:\\Games\\B", ""}) &&
          list[2] == (Recent{"D:\\Games\\C", "Game C"}));
    CHECK(viewer::read_recent(viewer::write_recent(list)) == list);
    CHECK(viewer::write_recent(list) == "D:\\Games\\A\tGame A\nD:\\Games\\B\nD:\\Games\\C\tGame C\n");

    list = viewer::recent_after(list, {"d:\\games\\c\\", "Game C"});
    CHECK(list.size() == 3 && list[0].dir == "d:\\games\\c\\" && list[1].dir == "D:\\Games\\A" && list[2].dir == "D:\\Games\\B");
    list = viewer::recent_after(list, {"D:\\Games\\New", "New"});
    CHECK(list.size() == 4 && list[0].name == "New");
    for (int i = 0; i < 20; i++) list = viewer::recent_after(list, {"D:\\Many\\" + std::to_string(i), ""});
    CHECK(list.size() == viewer::RECENT_MOST && list[0].dir == "D:\\Many\\19");
    std::string many;
    for (int i = 0; i < 30; i++) many += "D:\\Line\\" + std::to_string(i) + "\n";
    CHECK(viewer::read_recent(many).size() == viewer::RECENT_MOST);

    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("projects: all checks passed\n");
    return 0;
}
