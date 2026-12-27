// A tune of a game's sound board, played with nothing else going and written
// to a WAV file: the menus' music out of the player's own ROM
// (cmake/nico_menu_song.cmake runs this while the game is built).
//
//   song_to_wav PROGRAM SAMPLES OUT.wav COMMANDS...
//
// PROGRAM and SAMPLES: the sound board's, as the ROM tool leaves them in data/.
// COMMANDS: what the game sends its sound board, in hexadecimal and in order;
// the last one starts the tune ("A00001 A0100D"). The tune is written from its
// first sound to its last; one that never ends, five minutes of it, going out.
// Without a tune nothing is written, which is no error: a menu without music.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "audio_stream.h"
#include "sound_board.h"

namespace {

constexpr int RATE = 44100, FRAME_HZ = 60;
constexpr int BOOT = 4 * FRAME_HZ, BETWEEN = FRAME_HZ / 2;   // frames: the board starting, and after each command
constexpr int MOST = 300 * FRAME_HZ, WAITS = 10 * FRAME_HZ;  // the longest tune, and the wait for its first sound
constexpr int SILENCE = 2 * FRAME_HZ;                        // this long without a sound: it is over
constexpr float GAIN = 2.0f;       // (the game plays at 5: the menus are quieter)
constexpr float QUIET = 0.004f;    // of full scale: the chips' own noise lies below it
constexpr int PAUSE = RATE, OUT = 4 * RATE;                  // samples: before it begins again; one without an end going out

bool read_file(const char* path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    out.resize(size_t(std::max(0L, ftell(f))));
    fseek(f, 0, SEEK_SET);
    const size_t n = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size() && n > 0;
}

bool write_wav(const char* path, const std::vector<int16_t>& pcm) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const uint32_t bytes = uint32_t(pcm.size() * 2);
    uint8_t h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0};
    auto put = [&](int at, uint32_t v, int n) {
        for (int i = 0; i < n; i++) h[at + i] = uint8_t(v >> (8 * i));
    };
    put(4, 36 + bytes, 4), put(24, RATE, 4), put(28, RATE * 4, 4), put(32, 4, 2), put(34, 16, 2);
    memcpy(h + 36, "data", 4), put(40, bytes, 4);
    const bool ok = fwrite(h, 1, sizeof h, f) == sizeof h && fwrite(pcm.data(), 2, pcm.size(), f) == pcm.size();
    return fclose(f) == 0 && ok;
}

}   // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "song_to_wav PROGRAM SAMPLES OUT.wav COMMANDS...\n");
        return 2;
    }
    std::vector<uint8_t> program, samples;
    if (!read_file(argv[1], program) || !read_file(argv[2], samples)) {
        printf("The menus' music: no %s or no %s, so none is made\n", argv[1], argv[2]);
        return 0;
    }
    static SoundBoard board;
    std::vector<float> heard;   // the stereo mix since the tune was asked for
    bool keeps = false;
    float loudest = 0;          // of the last frame
    board.mix_over = [&](float* b, int n, float) {
        loudest = 0;
        for (int i = 0; i < n; i++, b += 4) {
            const float l = (b[0] + b[2]) * 0.5f, r = (b[1] + b[3]) * 0.5f;
            loudest = std::max({loudest, std::fabs(l), std::fabs(r)});
            if (keeps) heard.push_back(l), heard.push_back(r);
        }
    };
    if (!board.init(std::move(program), std::move(samples), nullptr)) return 1;
    board.set_volume(GAIN);
    for (int i = 0; i < BOOT; i++) board.run_frame(FRAME_HZ);
    for (int c = 4; c < argc; c++) {
        keeps = c == argc - 1;
        for (const char* p = argv[c]; p[0] && p[1]; p += 2) board.midi_write(uint8_t(strtoul(std::string(p, 2).c_str(), nullptr, 16)));
        for (int i = 0; !keeps && i < BETWEEN; i++) board.run_frame(FRAME_HZ);
    }
    size_t first = 0, last = 0;   // samples
    int quiet = 0;
    bool ends = false;
    for (int i = 0; i < MOST && !ends; i++) {
        const size_t from = heard.size() / 2;
        board.run_frame(FRAME_HZ);
        if (loudest > QUIET) {
            if (!last) first = from;
            last = heard.size() / 2, quiet = 0;
        } else if (++quiet >= (last ? SILENCE : WAITS)) {
            ends = true;
        }
    }
    if (last - first < size_t(RATE)) {
        printf("The menus' music: the sound board played no tune, so none is made\n");
        return 0;
    }
    Limiter limiter;
    limiter.set_rate(RATE);
    std::vector<int16_t> pcm;
    pcm.reserve((last - first + PAUSE) * 2);
    for (size_t i = first; i < last; i++) {
        const float k = ends ? 1.0f : std::min(1.0f, float(last - i) / float(OUT));
        float st[2] = {heard[i * 2] * k, heard[i * 2 + 1] * k};
        limiter.process(st, 2);
        for (const float v : st) pcm.push_back(int16_t(std::lround(soft_limit(v) * 32767.0f)));
    }
    pcm.resize(pcm.size() + size_t(PAUSE) * 2);
    if (!write_wav(argv[3], pcm)) {
        printf("The menus' music: %s could not be written\n", argv[3]);
        return 0;
    }
    printf("The menus' music: %.1f s of the game's own, in %s\n", double(last - first) / RATE, argv[3]);
    return 0;
}
