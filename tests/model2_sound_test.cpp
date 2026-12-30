// The Model 2A's sound board of the kit (model2/sound) with a made-up sound program
// (tests/model2_board/program.py): recompiled and interpreted it makes the same sound, a
// byte sent over the UART arrives at its time, and with music and effects apart each command
// goes to the board that the game says.
//
// Usage: model2_sound_test FOLDER   (the one program.py wrote)
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "m68k_native.h"
#include "sound_host.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); g_failures++; } } while (0)

namespace {

// (over 1 MB each, two SCSPs' tables: not on the stack, which is 1 MB on Windows)
std::unique_ptr<SoundHost> host() {
    auto h = std::make_unique<SoundHost>();
    h->boards_of = [](uint8_t kind) { return kind == 0x10 ? 1 : kind == 0x11 ? 2 : 3; };
    return h;
}

int loudest(const std::vector<int16_t>& v, size_t from) {
    int top = 0;
    for (size_t i = from * 2; i < v.size(); i++) top = std::max(top, std::abs(int(v[i])));
    return top;
}

void test_program(const std::string& folder) {
    auto native = std::make_unique<Model2Sound>(), interpreted = std::make_unique<Model2Sound>();
    for (Model2Sound* s : {native.get(), interpreted.get()}) {
        CHECK(s->load(folder));
        s->use_native = s == native.get();
        s->reset();
    }
    CHECK(native->native_ok && m68kgen_instructions > 20);
    uint64_t at = 1000;
    for (int note = 0; note < 40; note++) {      // the two boards in turn: each has its own 68000
        for (Model2Sound* s : {native.get(), interpreted.get()}) {
            s->run_to(at);
            s->midi(uint8_t(0x20 + note * 5));
        }
        at += uint64_t(37 + note * 13);
    }
    native->run_to(at);
    interpreted->run_to(at);
    CHECK(native->out == interpreted->out && native->out.size() == at * 2);
    CHECK(native->ram == interpreted->ram);
    CHECK(loudest(native->out, 0) > 1000);
    CHECK(m68kgen_fallbacks == 0);
    for (size_t i = 0; i < 2000; i++) if (native->out[i]) { CHECK(!"silent until the first byte"); break; }
}

void test_host(const std::string& folder) {
    // On a board: the byte leaves by the UART, and the sound catches up with the board's time
    auto h = host();
    Model2Board b;
    uint64_t clock = 0;
    b.wiring.clock = &clock;
    CHECK(h->start(folder, b, nullptr));
    b.write(0x01C80002, 0x4E, 1);
    b.write(0x01C80002, 0x01, 1);
    clock = 12500000 / 10;                       // a tenth of a second
    b.write(0x01C80000, 0x40, 1);
    CHECK(h->sound.generated == 4410 && h->sound.midi_bytes == 1);
    clock *= 2;
    h->catch_up(b);
    CHECK(h->sound.generated == 8820 && h->sound.out.size() == 8820 * 2 && loudest(h->sound.out, 4410) > 1000);
    h->reset();
    CHECK(h->sound.generated == 0 && h->sound.midi_bytes == 0);

    // In two: the music's gain leaves the effects as they are
    for (const bool music : {true, false}) {
        auto two = host();
        two->split = true;
        two->music_gain = 0.f;
        clock = 0;
        CHECK(two->start(folder, b, nullptr));
        for (const uint8_t v : {uint8_t(0xA0), uint8_t(music ? 0x10 : 0x11), uint8_t(0x40)}) {
            clock += 5000;
            b.write(0x01C80000, v, 1);
        }
        clock = 2500000;
        two->catch_up(b);
        CHECK((loudest(two->sound.out, 0) > 1000) == !music);
        CHECK(two->sound.midi_bytes == (music ? 3u : 0u) && two->fx.midi_bytes == (music ? 0u : 3u));
    }
}

// Commands of three bytes, a0 XX YY, once their second byte says what they are
void test_route() {
    auto board_of = [](uint8_t kind) {
        auto h = host();
        h->split = true;
        h->route(0xA0, 10); h->route(kind, 11); h->route(0x01, 12);
        if (h->pending.size() != 3) return -1;
        for (const SoundHost::Pending& p : h->pending) if (p.to != h->pending[0].to) return -1;
        return h->pending[0].to;
    };
    CHECK(board_of(0x10) == 1 && board_of(0x11) == 2 && board_of(0x20) == 3);
    auto h = host();
    h->split = true;
    h->route(0xA0, 100);
    h->route(0x10, 101);
    CHECK(h->pending.empty() && h->packet_len == 2);
    h->route(0x05, 103);
    CHECK(h->pending.size() == 3 && h->packet_len == 0);
    // Each as far apart as it came, all as late as the command took to come
    CHECK(h->pending[0].at == 103 && h->pending[1].at == 104 && h->pending[2].at == 106);
    CHECK(h->pending[0].byte == 0xA0 && h->pending[1].byte == 0x10 && h->pending[2].byte == 0x05);
    h->route(0xFF, 50);                          // a byte outside a command: both, after those still due
    CHECK(h->pending.size() == 4 && h->pending[3].at == 107 && h->pending[3].to == 3);
    h->route(0xA0, 200); h->route(0x11, 200); h->route(0x30, 200);
    CHECK(h->pending.size() == 7 && h->pending[4].to == 2 && h->pending[4].at == 200);
}

// What comes before the sound program is ready waits for it, if the game says how long it takes
void test_ready() {
    auto h = host();
    CHECK(h->when(5) == 5);
    const uint64_t ready = h->ready = 176400, byte = SoundHost::BYTE_TIME;
    CHECK(h->when(46771) == ready && h->when(46785) == ready + byte && h->when(88944) == ready + 2 * byte);
    CHECK(h->when(ready + 1) == ready + 3 * byte);   // behind those
    CHECK(h->when(ready + 1000) == ready + 1000 && h->when(ready + 1013) == ready + 1013);
    h->split = true;
    h->route(0x00, ready);
    CHECK(h->pending.size() == 1 && h->pending[0].at == ready && h->pending[0].to == 3);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) { fprintf(stderr, "usage: model2_sound_test FOLDER\n"); return 2; }
    const std::string folder = std::string(argv[1]) + "/";
    test_program(folder);
    test_host(folder);
    test_route();
    test_ready();
    if (g_failures) { fprintf(stderr, "%d failures\n", g_failures); return 1; }
    printf("Model 2 sound: all passed\n");
    return 0;
}
