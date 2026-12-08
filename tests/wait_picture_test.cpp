// The picture start-up puts in the window (wait_picture.h): where its mark,
// its line and its bar go, and, on Windows, that the mark kept inside the
// program is read and the line is drawn
#include <cstdint>
#include <cstdio>
#include <vector>

#include "wait_picture.h"

static int g_failed = 0;
#define CHECK(cond)                                          \
    do {                                                     \
        if (!(cond)) {                                       \
            printf("FAILED line %d: %s\n", __LINE__, #cond); \
            g_failed++;                                      \
        }                                                    \
    } while (0)

static const uint32_t GROUND = 0xFF0E0F12, TRACK = 0xFF24272E, BAR = 0xFF0063F7;

int main() {
    using namespace nico;
    const int w = 640, h = 360;
    // A red square for the mark, no text, the bar half filled
    {
        std::vector<uint32_t> mark(8 * 8, 0xFFFF0000);
        std::vector<uint32_t> px = wait_compose(w, h, mark.data(), 8, 8, nullptr, 0, 0.5f);
        CHECK(px.size() == size_t(w) * h);
        CHECK(px[0] == GROUND && px.back() == GROUND);
        CHECK(px[size_t(h * 46 / 100) * w + w / 2] == 0xFFFF0000);   // the mark, a little above the middle
        int mark_rows = 0, bar = 0, track = 0, bar_row = -1;
        for (int y = 0; y < h; y++) {
            bool red = false;
            for (int x = 0; x < w; x++) {
                uint32_t p = px[size_t(y) * w + x];
                red = red || p == 0xFFFF0000;
                if (p == BAR || p == TRACK) bar_row = bar_row < 0 ? y : bar_row;
                if (y == bar_row) bar += p == BAR, track += p == TRACK;
            }
            mark_rows += red;
        }
        CHECK(mark_rows == 16);   // twice its own size at most (a quarter of the height would be 90)
        CHECK(bar_row > h * 46 / 100 + 8 + wait_text_rows(h));   // under the mark and the line's strip
        CHECK(bar > 0 && bar == track);
        // The bar empty, full and left out
        auto count = [&](float done, uint32_t colour) {
            int n = 0;
            for (uint32_t p : wait_compose(w, h, mark.data(), 8, 8, nullptr, 0, done)) n += p == colour;
            return n;
        };
        CHECK(count(0.0f, BAR) == 0 && count(0.0f, TRACK) > 0);
        CHECK(count(1.0f, TRACK) == 0 && count(2.0f, BAR) == count(1.0f, BAR));
        CHECK(count(-1.0f, BAR) == 0 && count(-1.0f, TRACK) == 0);
    }
    // A see-through mark leaves the ground; a half see-through one mixes with it
    {
        std::vector<uint32_t> clear(4 * 4, 0x00FFFFFF), half(4 * 4, 0x80FFFFFF);
        for (uint32_t p : wait_compose(w, h, clear.data(), 4, 4, nullptr, 0, -1.0f)) CHECK(p == GROUND);
        uint32_t mid = wait_compose(w, h, half.data(), 4, 4, nullptr, 0, -1.0f)[size_t(h * 46 / 100) * w + w / 2];
        CHECK((mid & 255) > 0x70 && (mid & 255) < 0x98 && (mid >> 24) == 255);
    }
    // The text's strip, centred under the mark
    {
        int rows = wait_text_rows(h);
        std::vector<uint8_t> text(size_t(100) * rows, 255);
        std::vector<uint32_t> px = wait_compose(w, h, nullptr, 0, 0, text.data(), 100, -1.0f);
        int lit = 0, left = w, right = -1;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (px[size_t(y) * w + x] != GROUND) lit++, left = x < left ? x : left, right = x > right ? x : right;
        CHECK(lit == 100 * rows && left == 270 && right == 369);
    }
    // The spinner: a ring, see-through elsewhere, its blue arc going round
    {
        const int size = 48;
        std::vector<uint32_t> a = wait_spinner_frame(size, 0.0f), b = wait_spinner_frame(size, 0.5f);
        CHECK(a.size() == size_t(size * size));
        CHECK(a[size_t(size / 2) * size + size / 2] == 0u && a[0] == 0u);   // the middle and the corners clear
        auto bluest = [&](const std::vector<uint32_t>& px, bool top) {
            int n = 0;
            for (int y = top ? 0 : size / 2; y < (top ? size / 2 : size); y++)
                for (int x = 0; x < size; x++) {
                    uint32_t p = px[size_t(y) * size + x];
                    n += (p >> 24) == 255 && (p & 255) > 200;
                }
            return n;
        };
        CHECK(bluest(a, true) > bluest(a, false));   // the head at the top, its tail behind it
        CHECK(bluest(b, false) > bluest(b, true));   // half a turn later at the bottom
        CHECK(wait_spinner_frame(0, 0.0f).empty());
        // where the line goes: under the mark, as wait_compose lays it
        CHECK(wait_line_top(w, h, 8, 8) == h * 46 / 100 - 8 + 16 + 8);
    }
    // No window to speak of: nothing to fill, nothing read out of bounds
    CHECK(wait_compose(0, 0, nullptr, 0, 0, nullptr, 0, 0.5f).empty());
    CHECK(wait_compose(3, 2, nullptr, 0, 0, nullptr, 0, 0.5f).size() == 6);
#ifdef _WIN32
    // The whole of it: the mark read from the program (bright metal and blue
    // in it) and the line drawn by Windows under it (its letters never that bright)
    {
        auto lit = [&](const std::vector<uint32_t>& px, int& white, int& blue) {
            int n = 0;
            white = blue = 0;
            for (uint32_t p : px) {
                n += p != GROUND;
                white += ((p >> 16) & 255) > 215 && ((p >> 8) & 255) > 215 && (p & 255) > 215;
                blue += (p & 255) > 200 && ((p >> 16) & 255) < 60;
            }
            return n;
        };
        int white = 0, blue = 0, white_alone = 0, blue_alone = 0;
        int with_line = lit(wait_picture(1280, 720, "Compiling shaders", -1.0f), white, blue);
        int alone = lit(wait_picture(1280, 720, nullptr, -1.0f), white_alone, blue_alone);
        CHECK(white > 500 && blue > 500);
        CHECK(white == white_alone && blue == blue_alone);
        CHECK(with_line > alone + 200);
    }
#endif
    if (g_failed) {
        printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    printf("wait_picture_test: all checks passed\n");
    return 0;
}
