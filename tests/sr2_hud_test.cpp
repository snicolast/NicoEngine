// What of Sega Rally 2's race HUD goes out to the corners of a picture wider
// than the game's (model3/games/sr2/race_hud.h), with no game: the picture
// the board draws over the 3D image is made up here.
#include <cstdio>
#include <vector>

#include "nico_frame.h"
#include "race_hud.h"

using game::race_hud_bands;
using nico::Band;
using nico::Picture;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

constexpr int W = 496, H = 384;

Picture blank() {
    Picture p;
    p.w = W, p.h = H;
    p.pixels.assign(size_t(W) * H, 0u);
    return p;
}
void fill(Picture& p, int x0, int x1, int y0, int y1, uint32_t pixel = 0xFFFFFFFFu) {
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) p.pixels[size_t(y) * W + x] = pixel;
}
// A race's HUD: the times and their label at the top left, the time left in
// the middle, the position at the top right; the dial and the speed at the
// bottom left, the car's name at the bottom right
Picture race() {
    Picture p = blank();
    fill(p, 16, 130, 16, 60);     // TOTAL TIME and the times
    fill(p, 220, 276, 16, 50);    // the time left
    fill(p, 366, 480, 16, 70);    // POSITION
    fill(p, 16, 200, 280, 370);   // the dial and the speed
    fill(p, 330, 480, 340, 370);  // the car
    return p;
}
bool same(const Band& b, float y0, float y1, float left, float right) {
    return b.y0 == y0 && b.y1 == y1 && b.left == left && b.right == right;
}

void test_race() {
    Picture p = race();
    std::vector<Band> b = race_hud_bands(p, true);
    // Each band parts at the first column with nothing in it from the left
    // group, the last one before the right group
    CHECK(b.size() == 3);
    if (b.size() != 3) return;
    CHECK(same(b[0], 0, 128, 138, 362));
    CHECK(same(b[1], 128, 200, 138, 496));
    CHECK(same(b[2], 264, 384, 232, 232));
    // Bands that have no row in common, as a frame's must
    CHECK(b[0].y1 <= b[1].y0 && b[1].y1 <= b[2].y0);

    // The left group reaches further (practice's list of laps, down to row 199): the first gap after it
    fill(p, 16, 160, 60, 190);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 3 && same(b[0], 0, 128, 160, 362) && same(b[1], 128, 200, 160, 496));
    // The right group begins earlier: the last gap before it
    fill(p, 340, 480, 70, 120);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 3 && same(b[0], 0, 128, 160, 339));
    // A pixel that is hardly there still shows
    fill(p, 232, 233, 300, 301, 0x01000000u);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 3 && same(b[2], 264, 384, 233, 233));
}

void test_not_a_race() {
    // Without the rev counter's needle (the selects, the results), or with no HUD at all
    CHECK(race_hud_bands(race(), false).empty());
    CHECK(race_hud_bands(blank(), true).empty());
    // One of the two labels alone
    Picture p = blank();
    fill(p, 16, 130, 16, 60);
    CHECK(race_hud_bands(p, true).empty());
    p = blank();
    fill(p, 366, 480, 16, 70);
    CHECK(race_hud_bands(p, true).empty());
    // Labels too faint to be the HUD's (150 pixels of each at most)
    p = blank();
    fill(p, 16, 26, 18, 30);     // 120 pixels
    fill(p, 370, 380, 18, 30);
    CHECK(race_hud_bands(p, true).empty());
    fill(p, 16, 30, 18, 30);     // 168 of one, then of the other, then of both
    CHECK(race_hud_bands(p, true).empty());
    p = blank();
    fill(p, 16, 26, 18, 30);
    fill(p, 370, 384, 18, 30);
    CHECK(race_hud_bands(p, true).empty());
    fill(p, 16, 30, 18, 30);
    CHECK(race_hud_bands(p, true).size() == 3);
    // A picture of another size, or cut short
    p = race();
    p.w = 512;
    CHECK(race_hud_bands(p, true).empty());
    p = race();
    p.pixels.resize(100);
    CHECK(race_hud_bands(p, true).empty());
}

void test_messages() {
    // A message across the top: that band stays as it is, the bottom still parts
    Picture p = race();
    fill(p, 0, W, 90, 110);
    std::vector<Band> b = race_hud_bands(p, true);
    CHECK(b.size() == 1 && same(b[0], 264, 384, 232, 232));
    // ... across the rows below the top right only (130 to 199): the right end still goes out
    p = race();
    fill(p, 0, W, 150, 170);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 2 && same(b[0], 0, 128, 0, 362) && same(b[1], 264, 384, 232, 232));
    // ... across the bottom: the top still parts
    p = race();
    fill(p, 0, W, 300, 320);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 2 && same(b[0], 0, 128, 138, 362) && same(b[1], 128, 200, 138, 496));
    // ... across where the right end would part only
    p = race();
    fill(p, 276, 366, 100, 110);
    b = race_hud_bands(p, true);
    CHECK(b.size() == 3 && same(b[0], 0, 128, 138, 496) && same(b[1], 128, 200, 138, 496));
}

// The race HUD's labels as sharp letters: what tells the moment between a
// stage's card and the race
void test_labels() {
    using game::race_hud_labels_sharp;
    using nico::Letter;
    std::vector<Letter> letters;
    CHECK(!race_hud_labels_sharp(letters));
    auto row = [&](int x0, int x1, int y) {
        for (int x = x0; x < x1; x += 8) {
            Letter& l = letters.emplace_back();
            l.x = uint16_t(x), l.y = uint16_t(y);
        }
    };
    row(16, 120, 16), row(16, 120, 24);     // TOTAL TIME: two rows of cells, 16 to 31
    CHECK(!race_hud_labels_sharp(letters));   // (the left one alone)
    row(368, 480, 16), row(368, 480, 24);   // POSITION
    CHECK(race_hud_labels_sharp(letters));
    // Too little of either in letters (150 pixels of rows 18 to 29: under two cells' worth)
    letters.clear();
    row(16, 32, 16), row(368, 480, 16), row(368, 480, 24);
    CHECK(!race_hud_labels_sharp(letters));
    letters.clear();
    row(16, 120, 16), row(16, 120, 24), row(368, 376, 24);
    CHECK(!race_hud_labels_sharp(letters));
    // Letters elsewhere on the screen do not count
    letters.clear();
    row(16, 480, 40), row(128, 368, 16), row(16, 120, 0), row(368, 480, 32);
    CHECK(!race_hud_labels_sharp(letters));
    // (just enough: 13 columns of 12 rows are 156 pixels)
    letters.clear();
    row(16, 24, 16), row(16, 24, 24), row(24, 32, 16), row(24, 32, 24), row(368, 480, 16), row(368, 480, 24);
    CHECK(race_hud_labels_sharp(letters));
    letters.erase(letters.begin());
    CHECK(!race_hud_labels_sharp(letters));
    // (the same at the right)
    letters.clear();
    row(16, 120, 16), row(16, 120, 24), row(368, 384, 16), row(368, 384, 24);
    CHECK(race_hud_labels_sharp(letters));   // 14 columns from 370 on: 168 pixels
    letters.pop_back();
    CHECK(!race_hud_labels_sharp(letters));
    // (and just enough there: 13 columns up to 479, 156 pixels, by letters that are not on the screen's grid)
    letters.clear();
    row(16, 120, 16), row(16, 120, 24);
    for (int y : {16, 24})
        for (int x : {467, 475}) {
            Letter& l = letters.emplace_back();
            l.x = uint16_t(x), l.y = uint16_t(y);
        }
    CHECK(race_hud_labels_sharp(letters));
    // The labels up with the rest of the HUD's letters around them, over and under those rows
    letters.clear();
    row(16, 120, 16), row(16, 120, 24), row(368, 480, 16), row(368, 480, 24);
    for (int y = 40; y < 384; y += 8) row(0, 496, y);
    row(0, 496, 0);
    CHECK(race_hud_labels_sharp(letters));
}

}   // namespace

int main() {
    test_race();
    test_not_a_race();
    test_messages();
    test_labels();
    if (g_failed) return 1;
    printf("sr2 hud: a race's HUD parted into its corners, the screens that are not a race, the messages across it and its labels as letters all as expected\n");
    return 0;
}
