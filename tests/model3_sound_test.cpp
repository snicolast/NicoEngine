// The Model 3 sound board of the kit (model3/sound) with a stand-in 68000
// program: it starts, takes the MIDI bytes the PowerPC sends, runs frame
// after frame and gives a game's own sound its turn to mix over it.
#include <cmath>
#include <cstdio>
#include <vector>

#include "scsp.h"
#include "sound_board.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

// A game's own voices (ScspVoices): it takes the slots that play from 0x1000
struct OwnVoices : ScspVoices {
    int keyed = 0, mixed = 0;
    bool key_on(int chip, int, const uint8_t* ram, uint32_t, uint32_t base) override {
        keyed++;
        return chip == 0 && base == 0x1000 && ram[0x1000] == 0x40;
    }
    void mix(int, int, int32_t, int, int, int disdl, int32_t& l, int32_t& r) override {
        mixed++;
        if (disdl == 7) l += 1000, r -= 1000;
    }
};

// One slot of a chip playing a loud looped square wave from `base`, sent
// straight out (DISDL 7) and to the effects (IMXL), then the loudest of 400 samples
static float play(uint32_t base, int imxl) {
    static std::vector<uint8_t> ram(0x80000, 0);
    for (uint32_t i = 0; i < 0x200; i += 2) ram[base + i] = (i & 0x40) ? 0xC0 : 0x40;   // 16-bit, big-endian
    Scsp chip;
    chip.init(ram.data(), uint32_t(ram.size()), true);
    chip.write16(0x400, 0x000F);                     // MVOL full
    chip.write16(0x02, uint16_t(base));              // SA
    chip.write16(0x06, 0x0100);                      // LEA
    chip.write16(0x08, 0x001F);                      // AR fastest
    chip.write16(0x0C, 0x0000);                      // TL 0: loudest
    chip.write16(0x14, uint16_t(imxl));              // IMXL
    chip.write16(0x16, 0xE000);                      // DISDL 7, DIPAN centre
    chip.write16(0x00, uint16_t(0x1800 | 0x20 | (base >> 16)));   // KYONEX, KYONB, normal loop
    float loudest = 0;
    for (int i = 0; i < 400; i++) {
        float l, r;
        chip.render(l, r);
        loudest = std::max(loudest, std::fabs(l));
    }
    return loudest;
}

int main() {
    // A 68000 program that waits for ever: the reset vector (stack 0x1000,
    // start 0x400) and at 0x400 BRA.S to itself. The board copies the first
    // 16 bytes to RAM; the rest of the program ROM appears at 0x600000
    std::vector<uint8_t> program(0x80000, 0);
    const uint8_t vectors[8] = {0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x04, 0x00};
    for (int i = 0; i < 8; i++) program[size_t(i)] = vectors[i];
    SoundBoard board;
    CHECK(board.init(program, std::vector<uint8_t>(0x100000, 0), nullptr));
    // (the loop itself in RAM, where the reset sends the CPU)
    board.write16(0x400, 0x60FE);
    int runs = 0, samples = 0;
    float loudest = 0;
    board.mix_over = [&](float* buffer, int n, float gain) {
        runs++;
        samples += n;
        CHECK(gain == 5.0f);
        for (int i = 0; i < n * 4; i++) loudest = std::max(loudest, std::fabs(buffer[i]));
    };
    for (uint8_t b : {0xA0, 0x23, 0x01}) board.midi_write(b);
    for (int f = 0; f < 60; f++) board.run_frame(57.524);
    CHECK(runs == 60);
    CHECK(samples >= 45900 && samples <= 46100);   // a second of 44.1 kHz
    CHECK(loudest == 0.0f);                        // nothing keyed on: silence

    // The sample ROM: the program sees 8 MB of it, and bit 4 of the control
    // register says which 8 (a game with 8 MB sees the same ones in both)
    for (const size_t megabytes : {16, 8}) {
        std::vector<uint8_t> rom(megabytes << 20, 0x11);
        std::fill(rom.begin() + 0x800000 - (megabytes == 8 ? 0x800000 : 0), rom.end(), uint8_t(0x22));
        SoundBoard banked;
        CHECK(banked.init(program, rom, nullptr));
        const uint8_t low = megabytes == 16 ? 0x11 : 0x22;
        for (const uint32_t a : {0x800000u, 0xA00000u, 0xFFFFFFu}) {
            banked.write8(0x400001, 0xED);
            CHECK(banked.read8(a) == low);
            banked.write8(0x400001, 0xFD);
            CHECK(banked.read8(a) == 0x22);
        }
    }

    // The chip by itself: a slot as the chip plays it, a loud effect raised
    // (Scsp::set_effect_boost), and a game's own voices
    Scsp::set_cubic(false);
    const float plain = play(0x1000, 0);
    CHECK(plain > 1000.0f);
    CHECK(play(0x1000, 3) == plain);                   // no boost: as the chip
    Scsp::set_effect_boost(8192);                     // +6 dB on the slots that also go to the effects
    const float boosted = play(0x1000, 3);
    CHECK(boosted > plain * 1.9f && boosted < plain * 2.1f);
    CHECK(play(0x1000, 0) == plain);                   // (not one that does not)
    Scsp::set_effect_boost(4096);
    OwnVoices own;
    Scsp::set_voices(&own);
    const float taken = play(0x1000, 0);               // the game mixes it: a level of its own, far quieter
    CHECK(own.keyed == 1 && own.mixed == 400 && taken > 0 && taken < plain / 10);
    CHECK(play(0x2000, 0) == plain);                   // one it leaves to the chip
    CHECK(own.keyed == 2 && own.mixed == 400);
    Scsp::set_voices(nullptr);
    CHECK(std::fabs(Scsp::level(0, 0, 7, false) - Scsp::level(0, 0, 7, true)) < 1e-6f && Scsp::level(0, 0, 7, false) > 0);
    if (g_failures) return 1;
    printf("model3 sound: all checks passed\n");
    return 0;
}
