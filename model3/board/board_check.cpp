// A game on the board kit with nothing on screen and nothing heard: for
// checking a game's program and its board on any PC (docs/MODEL3_BOARD.md).
// Compiled with the game's build/gen:
//
//   board_check DATA_FOLDER [--frames N] [--step 15|20|21] [--mhz N] [--pvr X]
//               [--security ADDR[,WORDS]] [--coin FRAME] [--start FRAME]
//               [--out FOLDER] [--wav FILE]
//
// Runs N vblanks (600 by default) at full speed, then prints the board's
// report, how many 3D frames the game closed, a hash of its RAM and of the 2D
// layers' memory, and the text of the 2D layers' first plane as characters
// (most games write their texts there in ASCII). --out writes the RAM, the
// 2D layers' memory and the texture RAM there for a closer look. The sound
// board (model3/sound) runs too when data/ has its program: --wav writes what
// it played, and the check prints how loud that was.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "board.h"
#include "sound_board.h"

using namespace model3;

namespace {

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    out.resize(size_t(ftell(f)));
    fseek(f, 0, SEEK_SET);
    size_t n = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size();
}

void write_file(const std::string& path, const void* data, size_t size) {
    if (FILE* f = fopen(path.c_str(), "wb")) {
        fwrite(data, 1, size, f);
        fclose(f);
    }
}

uint64_t fnv(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

struct CheckGame : BoardGame {
    uint64_t coin = 0, start = 0;
    std::atomic<uint64_t> midi_bytes{0};
    SoundBoard sound;
    double sum_sq = 0;
    uint64_t samples = 0;
    float peak = 0;
    void midi(uint8_t v) override {
        midi_bytes++;
        sound.midi_write(v);
    }
    void sound_frame(double frame_hz) override { sound.run_frame(frame_hz); }
    void vblank(uint64_t frame) override {
        uint8_t sys = 0xFF;
        if (coin && frame >= coin && frame < coin + 6) sys &= ~0x01;
        if (start && frame >= start && frame < start + 6) sys &= ~0x10;
        board_inputs().system = sys;
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "board_check DATA_FOLDER [--frames N] [--step 15|20|21] [--mhz N] [--pvr X] "
                        "[--security ADDR[,WORDS]] [--coin FRAME] [--start FRAME] [--out FOLDER] [--wav FILE]\n");
        return 2;
    }
    std::string data = argv[1], out;
    uint64_t frames = 600;
    BoardConfig cfg;
    static CheckGame game;
    for (int i = 2; i + 1 < argc; i += 2) {
        std::string k = argv[i], v = argv[i + 1];
        if (k == "--frames") frames = strtoull(v.c_str(), nullptr, 0);
        else if (k == "--step") {
            cfg.step = atoi(v.c_str());
            if (cfg.step < 20) cfg.cpu_hz = 100000000;   // (Step 1.5: 100 MHz, unless --mhz says otherwise)
        } else if (k == "--mhz") cfg.cpu_hz = uint64_t(atof(v.c_str()) * 1e6);
        else if (k == "--pvr") cfg.pvr = uint32_t(strtoul(v.c_str(), nullptr, 16));
        else if (k == "--security") {
            cfg.security_text = uint32_t(strtoul(v.c_str(), nullptr, 0));
            if (auto comma = v.find(','); comma != std::string::npos)
                cfg.security_words = uint32_t(strtoul(v.c_str() + comma + 1, nullptr, 0));
        } else if (k == "--coin") game.coin = strtoull(v.c_str(), nullptr, 0);
        else if (k == "--start") game.start = strtoull(v.c_str(), nullptr, 0);
        else if (k == "--out") out = v;
    }
    BoardRoms roms;
    if (!read_file(data + "/crom.bin", roms.crom)) {
        fprintf(stderr, "No %s/crom.bin (tools/romtool.py makes it)\n", data.c_str());
        return 1;
    }
    read_file(data + "/banked_crom.bin", roms.banked);
    read_file(data + "/vrom.bin", roms.vrom);
    std::vector<uint8_t> program, samples;
    std::string wav;
    for (int i = 2; i + 1 < argc; i += 2)
        if (std::string(argv[i]) == "--wav") wav = argv[i + 1];
    if (read_file(data + "/sound_program.bin", program)) {
        read_file(data + "/sound_samples.bin", samples);
        game.sound.mix_over = [](float* buffer, int n, float) {
            for (int i = 0; i < n * 4; i++) {
                game.sum_sq += double(buffer[i]) * buffer[i];
                game.peak = std::max(game.peak, std::fabs(buffer[i]));
            }
            game.samples += uint64_t(n);
        };
        game.sound.init(std::move(program), std::move(samples), nullptr);
        if (!wav.empty()) game.sound.dump_wav(wav.c_str());
    }
    board_init(cfg, std::move(roms), &game, "");
    board_shared().realtime = false;
    board_set_fast(true);
    auto t0 = std::chrono::steady_clock::now();
    if (!run_board_thread()) {
        fprintf(stderr, "Could not start the game thread\n");
        return 1;
    }
    // The game thread runs on; once it is past the frame asked for, it is held
    while (board_shared().frames.load() < frames) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    board_shared().hold = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    board_report();
    if (game.samples)
        printf("[check] sound: %.1f s played, loudness (RMS) %.4f, peak %.3f (full scale 1)\n",
               double(game.samples) / 44100.0, std::sqrt(game.sum_sq / double(game.samples * 4)), double(game.peak));
    game.sound.close_wav();
    uint64_t r3d = 0;
    {
        std::lock_guard<std::mutex> lock(board_shared().r3d_mutex);
        if (board_shared().r3d_latest) r3d = board_shared().r3d_latest->frame;
    }
    std::vector<uint8_t> vram;
    {
        std::lock_guard<std::mutex> lock(board_shared().video_mutex);
        vram = board_shared().video_vram;
    }
    printf("[check] %llu vblanks in %.1f s, 3D frames closed %llu, MIDI bytes %llu\n",
           (unsigned long long)board_shared().frames.load(), secs, (unsigned long long)r3d,
           (unsigned long long)game.midi_bytes.load());
    printf("[check] RAM %016llx  2D layers %016llx\n", (unsigned long long)fnv(g_ram, RAM_SIZE),
           (unsigned long long)fnv(vram.data(), vram.size()));
    // The 2D layers' four planes (name tables at 0xF8000, 0x2000 each: 64 rows
    // of 64 tiles, two to a little-endian word, the even one in the high
    // half). A tile's pattern number as a character: many games number their
    // letters as ASCII, so their texts can be read here, roughly
    printf("[check] the 2D layers' planes as characters (non-empty rows):\n");
    for (uint32_t plane = 0; plane < 4; plane++) {
        uint32_t base = 0xF8000 + plane * 0x2000;
        for (int row = 0; row < 64; row++) {
            char line[65];
            bool any = false;
            for (int col = 0; col < 64; col++) {
                uint32_t off = base + uint32_t(row * 32 + col / 2) * 4;
                uint32_t pair = off + 3 < vram.size()
                                    ? uint32_t(vram[off] | vram[off + 1] << 8 | vram[off + 2] << 16 | uint32_t(vram[off + 3]) << 24)
                                    : 0;
                uint32_t ch = ((col & 1) ? pair : pair >> 16) & 0x3FFF;
                char cc = ch >= 0x21 && ch < 0x7F ? char(ch) : ' ';
                line[col] = cc;
                any |= cc != ' ';
            }
            line[64] = 0;
            if (any) printf("  p%u r%02d |%s|\n", plane, row, line);
        }
    }
    if (!out.empty()) {
        write_file(out + "/ram.bin", g_ram, RAM_SIZE);
        write_file(out + "/tilegen.bin", vram.data(), vram.size());
        std::vector<uint16_t> tex;
        board_shared().texture_ram.copy_all(tex);
        write_file(out + "/texture_ram.bin", tex.data(), tex.size() * 2);
    }
    fflush(stdout);
    _Exit(0);   // the game thread is held mid-frame: nothing to unwind
}
