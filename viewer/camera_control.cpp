// The viewer's free camera and what moves it (camera_control.h)
#include "camera_control.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace viewer {

bool CameraControl::let_go() {
    const bool was = drag_ != Drag::None;
    drag_ = Drag::None;
    wheel_ = 0;
    return was;
}

CameraControl::Done CameraControl::mouse(const Mouse& m) {
    Done done;
    const float* up = host_.up();
    const Drag with_alt[3] = {Drag::Orbit, Drag::Track, Drag::Dolly};
    for (int b = 0; b < 3; b++) {
        // (not one that began on one of the editor's panels)
        if (m.down[b] && !was_down_[b] && drag_ == Drag::None && !m.taken) {
            const Drag wanted = m.alt ? with_alt[b] : b == 2 ? Drag::Look : Drag::None;
            if (wanted != Drag::None && m.over_picture) {
                drag_ = wanted;
                drag_button_ = b;
                anchor_x_ = m.x, anchor_y_ = m.y;
                if (take()) done.scene = true;
                else if (drag_ != Drag::Look) find_interest();
                done.began = true;
            }
        }
        was_down_[b] = m.down[b];
    }
    if (drag_ != Drag::None && !m.down[drag_button_]) {
        drag_ = Drag::None;
        done.ended = true;
    }
    if (drag_ != Drag::None && (m.x != anchor_x_ || m.y != anchor_y_)) {
        const float per_pixel = 0.0025f;   // radians
        const float dx = float(m.x - anchor_x_), dy = float(m.y - anchor_y_);
        switch (drag_) {
        case Drag::Look: cam_.turn(up, -dx * per_pixel, -dy * per_pixel); break;
        case Drag::Orbit: cam_.orbit(up, -dx * per_pixel, -dy * per_pixel, interest_); break;
        case Drag::Track: {   // what is at the centre of interest stays under the pointer
            const float size = interest_ * pixel_size();
            cam_.track(-dx * size, dy * size);
            break;
        }
        case Drag::Dolly: {   // to the right or down: nearer, never past the centre of interest
            const float nearer = std::clamp(interest_ * std::exp(-(dx + dy) * 0.005f), 0.2f, 5000.0f);
            cam_.move(up, 0, 0, interest_ - nearer);
            interest_ = nearer;
            break;
        }
        case Drag::None: break;
        }
        done.put_back = true;
        done.anchor_x = anchor_x_, done.anchor_y = anchor_y_;
        done.scene = true;
    }

    if (wheel_ != 0) {
        const float notches = wheel_;
        wheel_ = 0;
        if (drag_ == Drag::Look) {   // flying: how fast
            speed_ = std::clamp(speed_ * std::pow(1.25f, notches), 0.5f, 400.0f);
        } else {
            // A part of the way to what is ahead, and no less than a short
            // step: close to a wall it would otherwise never get through
            if (!take()) find_interest();
            const float d = interest_;
            float step = d * (1.0f - std::pow(0.85f, notches));
            if (notches > 0) step = std::max(step, 0.25f * notches);
            cam_.move(up, 0, 0, step);
            interest_ = std::clamp(d - step, 0.5f, 5000.0f);
            done.scene = true;
        }
        done.panel = true;
    }
    return done;
}

bool CameraControl::fly(float right, float rise, float ahead, float pace, float dt) {
    if (right == 0 && rise == 0 && ahead == 0) return false;
    take();
    const float step = speed_ * dt * pace;
    cam_.move(host_.up(), right * step, rise * step, ahead * step);
    return true;
}

bool CameraControl::take() {
    if (cam_.moved()) return false;
    const nico::View* v = main_view();
    if (!v) return false;
    float across = 0, down = 0;
    nico::view_angles(host_.seen(), *v, host_.layout(), across, down);
    const float LONG = 0.3153f, NORMAL = 0.5206f;   // from top to bottom: under 35 degrees, and 55
    if (down <= 0 || down >= LONG) return false;
    cam_.lens = NORMAL / down;
    if (find_interest()) {
        const float nearer = std::max(interest_ / cam_.lens, 0.5f);
        cam_.move(host_.up(), 0, 0, interest_ - nearer);
        interest_ = nearer;
    }
    char line[96];
    snprintf(line, sizeof(line), "Long lens of the game (%.0f deg) swapped: R undoes", std::atan(down) * 2 * 57.29578f);
    host_.say(line);
    return true;
}

bool CameraControl::find_interest() {
    const float NEAREST = 0.5f, FARTHEST = 5000.0f;
    if (const nico::Bounds* b = host_.target()) {
        float c[3];
        cam_.to_view(b->centre, c);
        if (c[2] < 0 && std::hypot(c[0], c[1]) <= std::max(b->radius, 0.5f)) {
            interest_ = std::clamp(-c[2], NEAREST, FARTHEST);
            return true;
        }
    }
    nico::Options world = host_.options();
    world.overlays = false;   // (the HUD's views do not move with the camera)
    const nico::Layout lay = host_.layout();
    const nico::Frame& seen = host_.seen();
    const float x = lay.ox + lay.view_w * lay.scale * lay.px_aspect / 2, y = lay.oy + seen.screen_h * lay.scale / 2;
    const nico::Pick pick = nico::pick_at(seen, world, lay, x, y);
    if (pick.hit()) interest_ = std::clamp(pick.distance, NEAREST, FARTHEST);
    return pick.hit();
}

void CameraControl::go_to(const nico::Bounds& b) {
    take();
    const float away = std::max(b.radius * 2.5f, 2.0f);
    for (int i = 0; i < 3; i++) cam_.pos[i] = b.centre[i] + cam_.rot[6 + i] * away;
}

void CameraControl::widen(float by) {
    float across = 0, down = 0;
    if (const nico::View* v = main_view()) nico::view_angles(host_.seen(), *v, host_.layout(), across, down);
    float lens = cam_.lens * by;
    if (down > 0) lens = cam_.lens * std::clamp(down * by, 0.0437f, 2.747f) / down;
    cam_.lens = std::clamp(lens, 0.05f, 20.0f);
}

const nico::View* CameraControl::main_view() const {
    const nico::Frame& seen = host_.seen();
    const int i = nico::main_view(seen);
    return i < 0 ? nullptr : &seen.views[size_t(i)];
}

float CameraControl::pixel_size() const {
    const nico::View* v = main_view();
    const float size = v ? nico::pixel_size(*v, host_.layout()) : 0.0f;
    return size > 0 ? size : 0.0015f;
}

}   // namespace viewer
