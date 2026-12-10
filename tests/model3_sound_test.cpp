// The Model 3 sound board of the kit (model3/sound) with a stand-in 68000
// program: it starts, takes the MIDI bytes the PowerPC sends, runs frame
// after frame and gives a game's own sound its turn to mix over it.
#include <cmath>
#include <cstdio>
#include <vector>

#include "sound_board.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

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
    if (g_failures) return 1;
    printf("model3 sound: all checks passed\n");
    return 0;
}
