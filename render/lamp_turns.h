#pragma once
// The lamps of two players that take turns with the world viewport's one
// spotlight (spec 7.1), a game frame each: the hardware has a single
// spotlight, so a game for two light guns lights one player's torch in a
// frame and the other's in the next, and on a screen each of them flickers
// on and off. Kept apart here, by the frame's parity, both are drawn in
// every picture (R3DRenderer::set_lamp_turns, the game's look.h: LAMP_TURNS).
//
// A player not in the game leaves their lamp at the exact middle of the view
// (where the game's aim starts, no gun moving it): while the other lamp is
// elsewhere, that one is no one's and is not drawn. Two lamps in nearly the
// same place are drawn once, as one: a lamp drawn over itself would double
// its light (two players aiming together, or a game whose lamp does not take
// turns after all).
#include <cmath>
#include <cstdint>

struct LampTurns {
    struct Lamp {
        float centre[2] = {0, 0};   // as R3DViewport::spot_center: view slopes (x / -z, y / -z)
        float radius[2] = {0, 0};   // as R3DViewport::spot_radius
    };
    static constexpr uint64_t KEPT = 3;   // frames the other player's lamp counts for (a frame the game skipped)

    // A game frame's spotlight: whether it lights (its size and colour), where and how big
    void feed(uint64_t frame, bool on, const float centre[2], const float radius[2]) {
        if (fed_ && frame == last_) return;
        if (fed_ && frame < last_) *this = {};   // another game, the same fight again
        Slot& s = slots_[frame & 1];
        s.fed = true, s.on = on, s.frame = frame;
        s.lamp.centre[0] = centre[0], s.lamp.centre[1] = centre[1];
        s.lamp.radius[0] = radius[0], s.lamp.radius[1] = radius[1];
        fed_ = true, last_ = frame;
    }

    // The lamps to draw after the last frame fed: at most two, this frame's first
    int lamps(Lamp out[2]) const {
        if (!fed_) return 0;
        const Slot& now = slots_[last_ & 1];
        const Slot& other = slots_[(last_ & 1) ^ 1];
        bool now_on = now.on;
        bool other_on = other.fed && other.on && last_ > other.frame && last_ - other.frame <= KEPT;
        if (now_on && other_on) {
            const bool now_parked = parked(now.lamp), other_parked = parked(other.lamp);
            if (now_parked && !other_parked) now_on = false;
            else if (other_parked || together(now.lamp, other.lamp)) other_on = false;
        }
        int n = 0;
        if (now_on) out[n++] = now.lamp;
        if (other_on) out[n++] = other.lamp;
        return n;
    }

    // At the exact middle of the view (the game places a lamp in eighths of a
    // pixel: a lamp aimed there by a gun is one of them away)
    static bool parked(const Lamp& l) { return std::fabs(l.centre[0]) < 1e-4f && std::fabs(l.centre[1]) < 1e-4f; }
    // Centres closer than half the lamp's size
    static bool together(const Lamp& a, const Lamp& b) {
        const float dx = (a.centre[0] - b.centre[0]) / a.radius[0], dy = (a.centre[1] - b.centre[1]) / a.radius[1];
        return dx * dx + dy * dy < 0.25f;
    }

  private:
    struct Slot {
        bool fed = false, on = false;
        uint64_t frame = 0;
        Lamp lamp;
    };
    Slot slots_[2];
    bool fed_ = false;
    uint64_t last_ = 0;
};
