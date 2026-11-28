// Editing a Mod from the viewer (viewer/mod_editing.h) by itself: a made-up
// frame, a host that only writes down what it is told, the Mod's file in the
// folder the test runs in. No window, no game
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "mod_editing.h"

using namespace nico;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

static const char* MOD_FILE = "mod_editing_test.txt";

struct FakeHost : viewer::ModEditing::Host {
    Frame frame_in_hand;
    int picked = -1;
    std::vector<std::pair<std::string, bool>> said;
    int made = 0, changes = 0;
    bool turned_on = false;

    const Frame& frame() const override { return frame_in_hand; }
    int selected() const override { return picked; }
    void say(const std::string& what, bool warning) override { said.emplace_back(what, warning); }
    void up_to_date(bool on) override { made++, turned_on |= on; }
    void changed() override { changes++; }
    const std::string& last() const {
        static const std::string none;
        return said.empty() ? none : said.back().first;
    }
    bool warned() const { return !said.empty() && said.back().second; }
    bool last_has(const char* text) const { return last().find(text) != std::string::npos; }
};

// Two copies of a sign (7) in the world with nothing else around them, a
// post (8) once, and a gauge (0x500) in a view of its own
static Frame scene() {
    Frame f;
    f.screen_w = 496, f.screen_h = 384;
    f.materials = {{}};
    View world;
    world.role = View::Role::World;
    world.w = 496, world.h = 384;
    world.lens[0] = 1, world.lens[1] = -496.0f / 384.0f;
    const float level[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    memcpy(world.world_axes, level, sizeof(world.world_axes));
    View hud;
    hud.w = 96, hud.h = 96;
    f.views = {world, hud};
    struct Thing {
        uint32_t id;
        uint32_t view;
        float at[3];
    };
    const Thing things[] = {{7, 0, {0, 0, -20}}, {7, 0, {14, 0, -23}}, {8, 0, {5, 0, -30}}, {0x500, 1, {0, 0, -5}}};
    for (const Thing& t : things) {
        Model m;
        m.view = t.view, m.id = t.id, m.key = uint32_t(f.models.size() + 1);
        memcpy(m.origin, t.at, sizeof(m.origin));
        memcpy(m.axes, level, sizeof(m.axes));
        m.opaque = {uint32_t(f.vertices.size()), 3};
        for (int k = 0; k < 3; k++) {
            Vertex x;
            for (int c = 0; c < 3; c++) x.pos[c] = m.origin[c] + (c == k ? 0.5f : 0.0f);
            f.vertices.push_back(x);
        }
        f.models.push_back(m);
    }
    f.views[0].opaque = {0, 9};
    f.views[1].opaque = {9, 3};
    return f;
}

static const size_t SIGN = 0, POST = 2, GAUGE = 3;

static void test_edits() {
    std::remove(MOD_FILE);
    FakeHost host;
    host.frame_in_hand = scene();
    viewer::ModEditing edits(host);
    std::string error;
    CHECK(edits.load(MOD_FILE, "sr2", error) == ModFile::Missing);
    CHECK(edits.mod().empty() && !edits.bad() && edits.on() && edits.one_copy() && edits.path() == MOD_FILE);
    CHECK(edits.copies(7) == 2 && edits.copies(8) == 1 && edits.copies(99) == 0);

    // Nothing selected: nothing edited
    edits.hide_selected();
    CHECK(host.warned() && host.last_has("Click a model first") && edits.mod().empty());

    // The gauge is in no world: an edit to it is to every copy, even with C on "this copy"
    host.picked = int(GAUGE);
    edits.hide_selected();
    CHECK(!host.warned() && host.last_has("Model 0x000500 hidden") && host.changes == 1 && host.made == 1);
    CHECK(edits.mod().edits().size() == 1 && edits.mod().find(0x500) && edits.mod().find(0x500)->hidden);
    {   // (written to its file at once)
        Mod read;
        CHECK(load_mod(MOD_FILE, read, error) == ModFile::Read && read == edits.mod() && read.game == "sr2");
    }
    edits.undo(false);
    CHECK(edits.mod().empty() && host.last_has("Undone"));
    edits.undo(false);
    CHECK(host.warned() && host.last_has("Nothing to undo"));
    edits.undo(true);
    CHECK(edits.mod().find(0x500) && host.last_has("Done again"));
    edits.hide_selected();   // (hidden: shown again)
    CHECK(edits.mod().empty() && host.last_has("shown again"));

    // Off, and an edit turns the Mod on and has the frame made with it first
    edits.toggle_on();
    CHECK(!edits.on());
    edits.name_selected("Dial");
    CHECK(edits.on() && host.turned_on && edits.mod().find(0x500) && edits.mod().find(0x500)->name == "Dial");
    CHECK(host.last_has("\"Dial\" in the Scene"));
    const size_t said = host.said.size();
    edits.name_selected("Dial");   // (the same name: nothing to do)
    CHECK(host.said.size() == said);

    // The Transform: a drag of the gizmo is one step, a click that changes nothing none
    Which it;
    CHECK(edits.begin_transform(it) && it == Which(0x500));
    const float move[3] = {1, 0, 0}, turn[3] = {0, 90, 0}, scale[3] = {1, 1, 1};
    edits.place(it, move, turn, scale);
    edits.end_transform(it);
    CHECK(host.last_has("Dial (0x000500): moved 1.00, 0.00, 0.00, turned 0.0°, 90.0°, 0.0°"));
    const size_t steps = host.said.size();
    CHECK(edits.begin_transform(it));
    edits.place(it, move, turn, scale);
    edits.end_transform(it);
    CHECK(host.said.size() == steps);
    edits.undo(false);
    CHECK(edits.mod().find(0x500) && !edits.mod().find(0x500)->moved());

    // The arrows: a move begun, moved as long as they are held, one change
    // when let go. (Too little stands around the post to tell its copy by: to every copy)
    host.picked = int(POST);
    edits.toggle_one_copy();
    const float step[3] = {0.25f, 0, 0};
    CHECK(edits.begin_move() && edits.moving());
    edits.move(step);
    edits.move(step);
    CHECK(edits.begin_move());   // (already begun)
    edits.end_move();
    CHECK(!edits.moving() && edits.mod().find(8) && edits.mod().find(8)->move[0] == 0.5f);
    CHECK(host.last_has("Model 0x000008 moved 0.50, 0.00, 0.00 along its own axes"));
    edits.undo(false);
    CHECK(!edits.mod().find(8));
    edits.toggle_one_copy();

    // A copy of the sign cannot be told from the other: nothing around them. Every copy can
    host.picked = int(SIGN);
    edits.hide_selected();
    CHECK(host.warned() && host.last_has("cannot be told from the others") && !edits.mod().find(7));
    edits.toggle_one_copy();
    edits.hide_selected();
    CHECK(!host.warned() && host.last_has(": all 2 of it in this frame") && edits.mod().find(7)->hidden);

    // Laid over the frame shown: the sign's two copies marked hidden, the rest as they are
    Frame seen = host.frame_in_hand;
    edits.lay_over(seen);
    CHECK(seen.models[0].hidden && seen.models[1].hidden && !seen.models[POST].hidden);
    CHECK(edits.own().size() == seen.models.size() && edits.own()[0] == -1);
    edits.toggle_on();
    Frame plain = host.frame_in_hand;
    edits.lay_over(plain);
    CHECK(!plain.models[0].hidden && edits.own().empty());
    edits.toggle_on();

    // Backspace and the Scene's own button: as the game has it
    edits.restore_selected();
    CHECK(!edits.mod().find(7) && host.last_has("as the game has it again: every copy"));
    edits.restore_selected();
    CHECK(host.last_has("is as the game has it") && !host.warned());
    edits.restore(Which(0x500));
    CHECK(!edits.mod().find(0x500) && host.last_has("(Ctrl+Z undoes it)"));
    edits.undo(false);
    CHECK(edits.mod().find(0x500));

    // Emptied, and back
    edits.clear();
    CHECK(edits.mod().empty() && host.last_has("The Mod emptied: all 1 of its edits"));
    edits.clear();
    CHECK(host.last_has("The Mod changes nothing"));
    edits.undo(false);
    CHECK(edits.mod().edits().size() == 1);

    // Loading again starts afresh from the file: no undo of what came before
    CHECK(edits.load(MOD_FILE, "sr2", error) == ModFile::Read && edits.mod().edits().size() == 1);
    edits.undo(false);
    CHECK(host.warned() && host.last_has("Nothing to undo"));
    std::remove(MOD_FILE);
}

// A file that cannot be used is left alone, and nothing is edited
static void test_bad_file() {
    FakeHost host;
    host.frame_in_hand = scene();
    host.picked = int(POST);
    viewer::ModEditing edits(host);
    std::string error;
    {   // (another game's)
        Mod other;
        other.game = "swt";
        other.hide(8, true);
        CHECK(save_mod(MOD_FILE, other));
    }
    CHECK(edits.load(MOD_FILE, "sr2", error) == ModFile::Bad && edits.bad() && error.find("another game (swt)") != std::string::npos);
    CHECK(edits.mod().empty() && edits.mod().game == "sr2");
    edits.hide_selected();
    CHECK(host.warned() && host.last_has("cannot be read") && edits.mod().empty());
    Which it;
    CHECK(!edits.begin_transform(it) && !edits.begin_move());
    edits.clear();
    CHECK(host.warned() && host.last_has("cannot be read"));
    const size_t said = host.said.size();
    edits.undo(false);
    CHECK(host.said.size() == said);
    {   // (and the file as it was)
        Mod read;
        CHECK(load_mod(MOD_FILE, read, error) == ModFile::Read && read.game == "swt" && read.find(8));
    }
    FILE* f = fopen(MOD_FILE, "wb");
    if (f) fputs("nico mod 1\nwobble 0x8\n", f), fclose(f);
    CHECK(edits.load(MOD_FILE, "sr2", error) == ModFile::Bad && edits.bad());
    std::remove(MOD_FILE);
    CHECK(edits.load(MOD_FILE, "sr2", error) == ModFile::Missing && !edits.bad());
}

int main() {
    test_edits();
    test_bad_file();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("mod_editing_test: all passed\n");
    return 0;
}
