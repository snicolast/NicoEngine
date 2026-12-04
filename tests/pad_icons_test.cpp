// A pad's buttons' pictures (input/pad_icons.h): one for each button and
// trigger in either style but the d-pad, each a PNG file kept inside the
// program. No window: their headers are read, not drawn.
#include <cstdio>
#include <cstring>

#include "pad_icons.h"

using nico::Pad;
using nico::PadIcon;
using nico::PadStyle;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

unsigned be32(const unsigned char* p) { return unsigned(p[0]) << 24 | unsigned(p[1]) << 16 | unsigned(p[2]) << 8 | p[3]; }

// A PNG file's width and height (0: not one)
void size_of(const PadIcon& icon, unsigned& w, unsigned& h) {
    static const unsigned char SIGNATURE[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    w = h = 0;
    if (!icon.png || icon.size < 24 || memcmp(icon.png, SIGNATURE, 8) || memcmp(icon.png + 12, "IHDR", 4)) return;
    w = be32(icon.png + 16), h = be32(icon.png + 20);
}

}   // namespace

int main() {
    for (const PadStyle style : {PadStyle::Xbox, PadStyle::PlayStation})
        for (int input = 0; input < Pad::INPUTS; input++) {
            const PadIcon icon = nico::pad_icon(input, style);
            const bool dpad = input == Pad::Up || input == Pad::Down || input == Pad::Left || input == Pad::Right;
            if (dpad) {
                CHECK(!icon.png && icon.size == 0);
                continue;
            }
            unsigned w, h;
            size_of(icon, w, h);
            // (the shoulders and the triggers wider than the rest)
            const bool wide = input == Pad::LeftShoulder || input == Pad::RightShoulder || input == Pad::LeftTrigger || input == Pad::RightTrigger;
            CHECK(h == 128 && w == (wide ? 192u : 128u));
            // ... each its own picture, not the other style's
            const PadIcon other = nico::pad_icon(input, style == PadStyle::Xbox ? PadStyle::PlayStation : PadStyle::Xbox);
            CHECK(other.png != icon.png);
            for (int i = 0; i < input; i++) CHECK(nico::pad_icon(i, style).png != icon.png);
        }
    CHECK(!nico::pad_icon(-1, PadStyle::Xbox).png && !nico::pad_icon(Pad::INPUTS, PadStyle::PlayStation).png);
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("pad_icons: a picture for each button and trigger of an Xbox pad and of a PlayStation pad, all as expected\n");
    return 0;
}
