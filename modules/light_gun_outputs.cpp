// The light guns' force feedback (light_gun_outputs.h): MAME's network outputs
#include "light_gun_outputs.h"

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX   // (windows.h's min and max macros break std::min)
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using Sock = SOCKET;
static bool bad(Sock s) { return s == INVALID_SOCKET; }
static bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
static void close_socket(Sock s) { closesocket(s); }
static void no_wait(Sock s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
}
static constexpr int SEND_FLAGS = 0;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
using Sock = int;
static bool bad(Sock s) { return s < 0; }
static bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }
static void close_socket(Sock s) { ::close(s); }
static void no_wait(Sock s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK); }
static constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#endif

namespace nico::gun_outputs {

int Outputs::add(const std::string& name) {
    out_.push_back({name, 0});
    return int(out_.size()) - 1;
}

Outputs::Outputs(unsigned has, const std::string& cabinet1, const std::string& cabinet2) : has_(has) {
    lamp_[0] = add("P1_LmpStart"), lamp_[1] = add("P2_LmpStart");
    if (has & AMMO) {
        ammo_[0] = add("P1_Ammo"), ammo_[1] = add("P2_Ammo");
        clip_[0] = add("P1_Clip"), clip_[1] = add("P2_Clip");
    }
    recoil_[0] = add("P1_CtmRecoil"), recoil_[1] = add("P2_CtmRecoil");
    life_[0] = add("P1_Life"), life_[1] = add("P2_Life");
    damaged_[0] = add("P1_Damaged"), damaged_[1] = add("P2_Damaged");
    if (has & CREDITS) credits_ = add("Credits");
    if (!cabinet1.empty()) cabinet_[0] = add(cabinet1);
    if (!cabinet2.empty()) cabinet_[1] = add(cabinet2);
    changed_.assign(out_.size(), true);
}

void Outputs::set(int i, int v) {
    if (i >= 0 && out_[size_t(i)].value != v) {
        out_[size_t(i)].value = v;
        changed_[size_t(i)] = true;
    }
}

// A pulse: on for `on` frames, then off for `off` before the next one
// waiting; `also`, the same under another name (-1: none)
void Outputs::run(Pulse& p, int output, int also, int on, int off) {
    if (p.left > 0 && --p.left > 0) return;
    if (p.on) {
        p.on = false;
        p.left = off;
        set(output, 0);
        set(also, 0);
    } else if (p.queued > 0) {
        p.queued--;
        p.on = true;
        p.left = on;
        set(output, 1);
        set(also, 1);
    }
}

void Outputs::frame(const Players& g) {
    for (int p = 0; p < 2; p++) {
        const bool playing = g.status[p] == 1, was_playing = last_status_[p] == 1;
        // A bullet fired, the player in the game then and now: more shots
        // than a frame ago (the count starts again from 0 at each stage), or
        // fewer bullets in the gun (a new game, a CONTINUE and a reload
        // change them otherwise)
        int fired = 0;
        if (playing && was_playing) {
            if (has_ & SHOTS) fired = std::max(0, g.shots[p] - last_shots_[p]);
            else if (has_ & AMMO) fired = std::max(0, last_ammo_[p] - g.ammo[p]);
        }
        if (fired) recoil[p].queued = std::min(QUEUE_MAX, recoil[p].queued + fired);
        // A life lost: the last one too, where the player goes on to CONTINUE in that frame
        if (was_playing && g.status[p] != 0 && last_lives_[p] > g.lives[p]) damaged[p].queued = 1;
        last_status_[p] = g.status[p], last_shots_[p] = g.shots[p], last_ammo_[p] = g.ammo[p], last_lives_[p] = g.lives[p];
        set(ammo_[p], playing ? g.ammo[p] : 0);
        set(clip_[p], playing && g.ammo[p] > 0 ? 1 : 0);
        set(life_[p], playing ? g.lives[p] : 0);
        set(lamp_[p], g.lamp[p] ? 1 : 0);
        run(recoil[p], recoil_[p], cabinet_[p], RECOIL_ON, RECOIL_OFF);
        run(damaged[p], damaged_[p], -1, DAMAGED_ON, 0);
    }
    set(credits_, g.credits);
}

void Outputs::quiet() {
    for (int p = 0; p < 2; p++) {
        recoil[p] = damaged[p] = Pulse();
        set(recoil_[p], 0);
        set(cabinet_[p], 0);
        set(damaged_[p], 0);
    }
}

void Outputs::rebase() {
    for (int& s : last_status_) s = 0;
}

std::vector<int> Outputs::take_changed() {
    std::vector<int> v;
    for (size_t i = 0; i < changed_.size(); i++)
        if (changed_[i]) {
            v.push_back(int(i));
            changed_[i] = false;
        }
    return v;
}

static std::string line(const std::string& name, const std::string& value) { return name + " = " + value + "\r"; }

bool Server::open(int port, const std::string& game, std::string& error) {
    close();
    game_ = game;
#ifdef _WIN32
    static bool wsa = false;
    if (!wsa) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) != 0) {
            error = "no network (WSAStartup)";
            return false;
        }
        wsa = true;
    }
#endif
    const Sock s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (bad(s)) {
        error = "no socket";
        return false;
    }
#ifdef _WIN32
    BOOL one = TRUE;   // the port for this program alone: no other server taking it over
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&one, sizeof one);
#else
    int one = 1;   // the game started again at once: the port free again
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this computer only: no firewall question
    if (bind(s, (const sockaddr*)&a, sizeof a) != 0 || listen(s, 4) != 0) {
        close_socket(s);
        error = "port " + std::to_string(port) + " is taken (MAME or DemulShooter running?)";
        return false;
    }
    no_wait(s);
    listener_ = uintptr_t(s);
    return true;
}

bool Server::send_to(uintptr_t s, const std::string& text) {
    size_t done = 0;
    for (int tries = 0; done < text.size() && tries < 100; tries++) {   // a few lines: the program's buffer takes them
        const auto n = send(Sock(s), text.data() + done, int(text.size() - done), SEND_FLAGS);
        if (n > 0) done += size_t(n);
        else if (!(n < 0 && would_block())) return false;
    }
    return done == text.size();
}

void Server::poll(const Outputs& o, const std::vector<int>& changed) {
    if (!is_open()) return;
    std::string news;
    for (const int i : changed) news += line(o.values()[size_t(i)].name, std::to_string(o.values()[size_t(i)].value));
    for (size_t c = 0; c < conns_.size();) {
        char buf[256];   // what a program sends is read and dropped; a read of 0: it is gone
        const auto n = recv(Sock(conns_[c]), buf, sizeof buf, 0);
        if (n == 0 || (n < 0 && !would_block()) || (!news.empty() && !send_to(conns_[c], news))) {
            close_socket(Sock(conns_[c]));
            conns_.erase(conns_.begin() + long(c));
            continue;
        }
        c++;
    }
    for (;;) {   // the new ones: the game's name and every value
        const Sock s = accept(Sock(listener_), nullptr, nullptr);
        if (bad(s)) break;
        no_wait(s);
        std::string hello = line("mame_stop", "1") + line("mame_start", game_);
        for (const auto& v : o.values()) hello += line(v.name, std::to_string(v.value));
        if (send_to(uintptr_t(s), hello)) conns_.push_back(uintptr_t(s));
        else close_socket(s);
    }
}

void Server::close() {
    for (const uintptr_t s : conns_) {
        send_to(s, line("mame_stop", "1"));
        close_socket(Sock(s));
    }
    conns_.clear();
    if (is_open()) close_socket(Sock(listener_));
    listener_ = BAD;
}

void Live::game(const std::string& name, unsigned has, const std::string& cabinet1, const std::string& cabinet2) {
    std::lock_guard<std::mutex> lock(mutex_);
    name_ = name;
    outputs_ = Outputs(has, cabinet1, cabinet2);
}

bool Live::open(int port, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (server_.is_open()) return true;
    outputs_.rebase();   // (frames went by unread while it was closed: no shot or hit from them)
    return server_.open(port, name_, error);
}

void Live::close() {
    std::lock_guard<std::mutex> lock(mutex_);
    server_.close();
}

int Live::clients() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return server_.is_open() ? server_.clients() : -1;
}

bool Live::log(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (log_) fclose(log_);
    log_ = fopen(path.c_str(), "w");
    return log_ != nullptr;
}

void Live::frame(const Players& g, uint64_t game_frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!server_.is_open() && !log_) return;
    outputs_.frame(g);
    const std::vector<int> changed = outputs_.take_changed();
    if (log_) {
        for (const int i : changed)
            fprintf(log_, "%llu %s = %d\n", (unsigned long long)game_frame, outputs_.values()[size_t(i)].name.c_str(), outputs_.values()[size_t(i)].value);
        fflush(log_);
    }
    server_.poll(outputs_, changed);
}

void Live::rebase() {
    std::lock_guard<std::mutex> lock(mutex_);
    outputs_.rebase();
}

void Live::held() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!server_.is_open()) return;
    outputs_.quiet();
    server_.poll(outputs_, outputs_.take_changed());
}

void Live::end() {
    std::lock_guard<std::mutex> lock(mutex_);
    server_.close();
    if (log_) fclose(log_);
    log_ = nullptr;
}

}   // namespace nico::gun_outputs
