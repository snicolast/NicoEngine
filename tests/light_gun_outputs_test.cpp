// The light guns' force feedback (the engine's module, modules/light_gun_outputs.h):
// the recoil and the hits from a game's values, and the MAME network outputs
// a program reads from the server. No game: its values are made up here.
#include <cstdio>
#include <string>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "light_gun_outputs.h"

using namespace nico::gun_outputs;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAILED line %d: %s\n", __LINE__, #cond); g_failed++; } } while (0)

namespace {

int value(const Outputs& o, const char* name) {
    for (const auto& v : o.values())
        if (v.name == name) return v.value;
    return -99;
}

// The frames in which an output turns on, in `frames` frames of the same game
int pulses(Outputs& o, const Players& g, const char* name, int frames) {
    int n = 0, was = value(o, name);
    for (int f = 0; f < frames; f++) {
        o.frame(g);
        const int v = value(o, name);
        n += v == 1 && was != 1;
        was = v;
    }
    return n;
}

// A game that counts its shots and never runs out of bullets (The Lost World's)
void test_shots() {
    Outputs o(SHOTS);
    Players g;
    o.frame(g);
    CHECK(o.values().size() == 8 && value(o, "P1_Ammo") == -99 && value(o, "Credits") == -99);
    CHECK(o.values()[0].name == "P1_LmpStart" && o.values()[2].name == "P1_CtmRecoil" && o.values()[7].name == "P2_Damaged");
    CHECK(value(o, "P1_CtmRecoil") == 0 && value(o, "P1_Life") == 0);
    CHECK(o.take_changed().size() == 8);   // every output new the first time
    CHECK(o.take_changed().empty());

    g.status[0] = 1, g.lives[0] = 3;
    CHECK(pulses(o, g, "P1_CtmRecoil", 10) == 0);   // joining: no recoil
    CHECK(value(o, "P1_Life") == 3);

    g.shots[0] = 1;   // a shot: one pulse, RECOIL_ON frames long
    o.frame(g);
    CHECK(value(o, "P1_CtmRecoil") == 1);
    for (int f = 1; f < Outputs::RECOIL_ON; f++) {
        o.frame(g);
        CHECK(value(o, "P1_CtmRecoil") == 1);
    }
    o.frame(g);
    CHECK(value(o, "P1_CtmRecoil") == 0);
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0);

    g.shots[0] = 4;   // three shots in one frame (the trigger held): three pulses
    CHECK(pulses(o, g, "P1_CtmRecoil", 3 * (Outputs::RECOIL_ON + Outputs::RECOIL_OFF) + 2) == 3);
    g.shots[0] = 100;   // a burst: QUEUE_MAX at most
    CHECK(pulses(o, g, "P1_CtmRecoil", 20 * (Outputs::RECOIL_ON + Outputs::RECOIL_OFF)) == Outputs::QUEUE_MAX);
    g.shots[0] = 0;   // the next stage: the count from 0 again, nothing
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0);
    CHECK(value(o, "P2_CtmRecoil") == 0 && value(o, "P2_Life") == 0);

    g.lives[0] = 2;   // a hit
    CHECK(pulses(o, g, "P1_Damaged", Outputs::DAMAGED_ON + 5) == 1);
    CHECK(value(o, "P1_Damaged") == 0 && value(o, "P1_Life") == 2);
    g.lives[0] = 0, g.status[0] = 2;   // the last life: a hit too, then CONTINUE
    o.frame(g);
    CHECK(value(o, "P1_Damaged") == 1 && value(o, "P1_Life") == 0);
    o.quiet();   // the menu: the pulse off at once
    CHECK(value(o, "P1_Damaged") == 0);
    CHECK(pulses(o, g, "P1_Damaged", 20) == 0);

    g.status[0] = 0, g.shots[0] = 3;   // not playing (the attract's demonstration): nothing
    o.frame(g);
    g.shots[0] = 5;
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0);

    g.status[1] = 1, g.lives[1] = 3, g.shots[1] = 0;   // player 2's shot is player 2's
    o.frame(g);
    g.shots[1] = 1;
    CHECK(pulses(o, g, "P2_CtmRecoil", 10) == 1 && value(o, "P1_CtmRecoil") == 0);

    o.rebase();   // a game state put back: its shots and lives are no shot or hit
    g.shots[1] = 40, g.lives[1] = 1;
    CHECK(pulses(o, g, "P2_CtmRecoil", 10) == 0 && pulses(o, g, "P2_Damaged", 10) == 0);
    g.shots[1] = 41;   // and the next shot is one again
    CHECK(pulses(o, g, "P2_CtmRecoil", 10) == 1);

    g.lamp[1] = true;
    o.frame(g);
    CHECK(value(o, "P2_LmpStart") == 1 && value(o, "P1_LmpStart") == 0);
    g.ammo[1] = 6, g.credits = 2;   // what it does not show is not read
    CHECK(pulses(o, g, "P2_CtmRecoil", 5) == 0 && o.values().size() == 8);
}

// A game whose guns hold bullets, that shows its credits (Virtua Cop 2's)
void test_ammo() {
    Outputs o(AMMO | CREDITS);
    Players g;
    o.frame(g);
    CHECK(o.values().size() == 13);
    const char* order[] = {"P1_LmpStart", "P2_LmpStart", "P1_Ammo", "P2_Ammo", "P1_Clip", "P2_Clip", "P1_CtmRecoil",
                           "P2_CtmRecoil", "P1_Life", "P2_Life", "P1_Damaged", "P2_Damaged", "Credits"};
    for (size_t i = 0; i < 13 && i < o.values().size(); i++) CHECK(o.values()[i].name == order[i]);
    CHECK(value(o, "P1_CtmRecoil") == 0 && value(o, "P1_Ammo") == 0 && value(o, "Credits") == 0);
    CHECK(o.take_changed().size() == 13);

    g.status[0] = 1, g.lives[0] = 4, g.ammo[0] = 6, g.credits = 1;
    CHECK(pulses(o, g, "P1_CtmRecoil", 10) == 0);   // joining: bullets from 0 to 6, no recoil
    CHECK(value(o, "P1_Ammo") == 6 && value(o, "P1_Clip") == 1 && value(o, "P1_Life") == 4 && value(o, "Credits") == 1);

    g.ammo[0] = 5;   // a shot: one pulse, RECOIL_ON frames long
    o.frame(g);
    CHECK(value(o, "P1_CtmRecoil") == 1);
    for (int f = 1; f < Outputs::RECOIL_ON; f++) {
        o.frame(g);
        CHECK(value(o, "P1_CtmRecoil") == 1);
    }
    o.frame(g);
    CHECK(value(o, "P1_CtmRecoil") == 0);
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0);

    g.ammo[0] = 2;   // a machine gun's three bullets in one frame: three pulses
    CHECK(pulses(o, g, "P1_CtmRecoil", 3 * (Outputs::RECOIL_ON + Outputs::RECOIL_OFF) + 2) == 3);
    g.ammo[0] = 0;
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 2 && value(o, "P1_Clip") == 0);
    g.ammo[0] = 6;   // a reload: nothing
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0 && value(o, "P1_Clip") == 1);
    CHECK(value(o, "P2_CtmRecoil") == 0 && value(o, "P2_Ammo") == 0);

    g.lives[0] = 3;   // a hit
    CHECK(pulses(o, g, "P1_Damaged", Outputs::DAMAGED_ON + 5) == 1);
    g.lives[0] = 0, g.status[0] = 2;   // the last life: a hit too, then CONTINUE
    o.frame(g);
    CHECK(value(o, "P1_Damaged") == 1 && value(o, "P1_Life") == 0 && value(o, "P1_Ammo") == 0 && value(o, "P1_Clip") == 0);

    g.status[0] = 0, g.ammo[0] = 3;   // not playing: nothing
    o.frame(g);
    g.ammo[0] = 1;
    CHECK(pulses(o, g, "P1_CtmRecoil", 20) == 0);
    g.status[1] = 1, g.ammo[1] = 6;   // player 2's shot is player 2's
    o.frame(g);
    g.ammo[1] = 5;
    CHECK(pulses(o, g, "P2_CtmRecoil", 10) == 1 && value(o, "P1_CtmRecoil") == 0);
    g.credits = 3;
    o.frame(g);
    CHECK(value(o, "Credits") == 3);

    // Shots counted and bullets shown: the recoil follows the shots
    Outputs both(SHOTS | AMMO);
    Players h;
    h.status[0] = 1, h.ammo[0] = 6;
    both.frame(h);
    h.ammo[0] = 5;   // (a bullet lost with no shot counted: nothing)
    CHECK(pulses(both, h, "P1_CtmRecoil", 10) == 0 && value(both, "P1_Ammo") == 5);
    h.shots[0] = 1;
    CHECK(pulses(both, h, "P1_CtmRecoil", 10) == 1);
}

// A game whose recoil goes under the cabinet's own names too (L.A. Machineguns')
void test_cabinet_names() {
    Outputs o(SHOTS | CREDITS, "LampView2", "LampView3");
    Players g;
    g.status[0] = g.status[1] = 1;
    o.frame(g);
    CHECK(o.values().size() == 11 && o.values()[9].name == "LampView2" && o.values()[10].name == "LampView3");
    CHECK(o.take_changed().size() == 11);
    // Each player's goes on and off with their recoil, and theirs alone
    g.shots[1] = 2;
    int kicks = 0, was = 0;
    for (int f = 0; f < 20; f++) {
        o.frame(g);
        CHECK(value(o, "LampView3") == value(o, "P2_CtmRecoil") && value(o, "LampView2") == 0);
        kicks += value(o, "LampView3") == 1 && !was;
        was = value(o, "LampView3");
    }
    CHECK(kicks == 2);
    g.shots[0] = 1;
    o.frame(g);
    CHECK(value(o, "LampView2") == 1 && value(o, "LampView3") == 0);
    o.quiet();   // the menu: off at once
    CHECK(value(o, "LampView2") == 0);
    // One name alone: the other player has none
    const Outputs one(SHOTS, "", "LampLeader");
    CHECK(one.values().size() == 9 && one.values()[8].name == "LampLeader");
}

#ifdef _WIN32
using Sock = SOCKET;
void close_socket(Sock s) { closesocket(s); }
#else
using Sock = int;
void close_socket(Sock s) { close(s); }
#endif

// What came from the server until `until` is in it (or it closed); `poll`
// is called meanwhile, as the game's frames would
template <typename Poll>
std::string read_until(Sock s, const char* until, Poll poll) {
    std::string got;
    for (int tries = 0; tries < 200 && got.find(until) == std::string::npos; tries++) {
        poll();
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval t = {0, 10000};
        if (select(int(s) + 1, &r, nullptr, nullptr, &t) <= 0) continue;
        char buf[1024];
        const auto n = recv(s, buf, sizeof buf, 0);
        if (n <= 0) break;
        got.append(buf, size_t(n));
    }
    return got;
}

Sock connect_to(int port) {
    const Sock c = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(connect(c, (const sockaddr*)&a, sizeof a) == 0);
    return c;
}

void test_server() {
    Server sv;
    Outputs o(SHOTS);
    std::string why;
    int port = 0;
    for (int p = 18000; p < 18100 && !port; p++)
        if (sv.open(p, "testgame", why)) port = p;
    CHECK(port != 0);
    if (!port) return;
    Server second;   // the port taken: said so
    CHECK(!second.open(port, "testgame", why) && why.find("taken") != std::string::npos);

    Players g;
    o.frame(g);
    const Sock c = connect_to(port);
    auto poll = [&] { sv.poll(o, o.take_changed()); };
    const std::string hello = read_until(c, "P2_Damaged = 0\r", poll);
    CHECK(hello.rfind("mame_stop = 1\rmame_start = testgame\rP1_LmpStart = 0\r", 0) == 0);
    CHECK(hello.find("P1_CtmRecoil = 0\r") != std::string::npos);
    CHECK(sv.clients() == 1);

    g.status[0] = 1, g.lives[0] = 3;
    o.frame(g);
    g.shots[0] = 1;
    o.frame(g);
    const std::string shot = read_until(c, "P1_CtmRecoil = 1\r", poll);
    CHECK(shot.find("P1_Life = 3\r") != std::string::npos && shot.find("P1_CtmRecoil = 1\r") != std::string::npos);
    CHECK(shot.find("P2_") == std::string::npos);   // only what changed

    sv.close();
    const std::string bye = read_until(c, "mame_stop = 1\r", poll);
    CHECK(bye.find("mame_stop = 1\r") != std::string::npos);
    close_socket(c);
}

// A game's own: fed from a thread of the game's, held and read from the window's
void test_live() {
    Live live;
    live.game("testgame", SHOTS);
    CHECK(live.name() == "testgame" && live.clients() == -1);
    Players g;
    g.status[0] = 1, g.lives[0] = 3, g.shots[0] = 10;
    live.frame(g, 1);   // closed: not read
    std::string why;
    int port = 0;
    for (int p = 18100; p < 18200 && !port; p++)
        if (live.open(p, why)) port = p;
    CHECK(port != 0);
    if (!port) return;
    CHECK(live.open(port, why) && live.clients() == 0);   // (open already)
    const Sock c = connect_to(port);
    const std::string hello = read_until(c, "P2_Damaged = 0\r", [&] { live.held(); });
    CHECK(hello.rfind("mame_stop = 1\rmame_start = testgame\r", 0) == 0);
    CHECK(live.clients() == 1);

    // The game's frames on its own thread: the shots fired while it was
    // closed are none, the next one is a recoil
    std::thread game([&] {
        Players h = g;
        h.shots[0] = 50;
        for (uint64_t f = 2; f < 40; f++) {
            if (f == 10) h.shots[0] = 51;
            live.frame(h, f);
        }
    });
    game.join();
    const std::string shot = read_until(c, "P1_CtmRecoil = 0\r", [] {});
    CHECK(shot.find("P1_Life = 3\r") != std::string::npos);
    size_t n = 0;
    for (size_t at = shot.find("P1_CtmRecoil = 1\r"); at != std::string::npos; at = shot.find("P1_CtmRecoil = 1\r", at + 1)) n++;
    CHECK(n == 1);

    // Held while a hit is on: off at once
    g.shots[0] = 51, g.lives[0] = 2;
    live.frame(g, 40);
    live.held();
    const std::string held = read_until(c, "P1_Damaged = 0\r", [] {});
    CHECK(held.find("P1_Damaged = 1\r") != std::string::npos && held.find("P1_Damaged = 0\r") != std::string::npos);

    live.end();
    CHECK(live.clients() == -1);
    const std::string bye = read_until(c, "mame_stop = 1\r", [] {});
    CHECK(bye.find("mame_stop = 1\r") != std::string::npos);
    close_socket(c);
}

}   // namespace

int main() {
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    test_shots();
    test_ammo();
    test_cabinet_names();
    test_server();
    test_live();
    if (g_failed) {
        printf("%d checks failed\n", g_failed);
        return 1;
    }
    printf("light_gun_outputs_test: all as expected\n");
    return 0;
}
