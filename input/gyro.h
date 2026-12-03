// A pad's gyroscope made into turns a sight can follow: the readings of its
// gyroscope and its accelerometer go in (input/sdl_devices.cpp gives them as
// SDL reads them), the turn to the left and up since the last take comes out
// (nico::Pad::turn). The same as the light gun games' own windows do it.
//
// The gyroscope drifts: while the pad lies still (slow turning and a steady
// accelerometer) for half a second, its average reading becomes the drift,
// refined for as long as the pad stays put, and is taken out of every
// reading. The turn left and right is taken around the room's up (gravity,
// from the accelerometer), so it is the same with the pad held flat or
// upright. Very slow turns are scaled down, so a hand's tremor does not
// shake the sight.
//
// Nothing of SDL or of a device in it: tried by itself (tests/gyro_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nico {

class GyroTurn {
public:
    // One reading of the accelerometer, in any unit (SDL's: m/s²): which way
    // is up, and how much the pad shakes
    void accel(const float* a) {
        const float m = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (m < 1.0f) return;
        float d = 0;
        for (int k = 0; k < 3; k++) {
            const float n = a[k] / m;
            d += std::fabs(n - gravity_[k]);
            gravity_[k] += (n - gravity_[k]) * 0.05f;
        }
        shake_ += (d - shake_) * 0.1f;
    }

    // One reading of the gyroscope (radians a second around the pad's x, y
    // and z, as SDL gives them), taken at `time_ns` (nanoseconds, of the
    // sensor's own clock)
    void gyro(const float* w, uint64_t time_ns) {
        const float dt = time_ ? float(double(time_ns - time_) * 1e-9) : 0.0f;
        time_ = time_ns;
        if (dt <= 0 || dt > 0.05f) return;
        float off = 0;
        for (int k = 0; k < 3; k++) off = std::max(off, std::fabs(w[k] - bias_[k]));
        const bool still = off < (calibrated_ ? 0.04f : 0.15f) && shake_ < 0.01f;
        if (still) {
            still_time_ += dt;
            still_count_++;
            for (int k = 0; k < 3; k++) still_sum_[k] += w[k];
            if (still_time_ > 0.5f) {
                const float keep = calibrated_ ? 0.8f : 0.0f;
                for (int k = 0; k < 3; k++) bias_[k] = keep * bias_[k] + (1 - keep) * still_sum_[k] / float(still_count_);
                calibrated_ = true;
                restart_still();
            }
        } else {
            restart_still();
        }
        float pitch = w[0] - bias_[0];
        const float wy = w[1] - bias_[1], wz = w[2] - bias_[2];
        float yaw = wy * gravity_[1] + wz * gravity_[2];   // (around the room's up)
        const float most = std::sqrt(wy * wy + wz * wz);
        yaw = std::copysign(std::min(std::fabs(yaw) * 1.41f, most), yaw);
        const float m = std::sqrt(pitch * pitch + yaw * yaw);
        if (m < TIGHT) pitch *= m / TIGHT, yaw *= m / TIGHT;
        left_ += yaw * dt, up_ += pitch * dt;   // (counter-clockwise is positive: to the left, and up)
    }

    // The turn gathered since the last take, in radians: to the left, up
    void take(float& left, float& up) {
        left = left_, up = up_;
        left_ = up_ = 0;
    }
    // Its drift has been learnt once
    bool calibrated() const { return calibrated_; }

private:
    static constexpr float TIGHT = 0.03f;   // radians a second: turns slower than this are softened
    void restart_still() {
        still_time_ = 0, still_count_ = 0;
        for (float& v : still_sum_) v = 0;
    }

    uint64_t time_ = 0;
    float bias_[3] = {}, still_sum_[3] = {};
    float still_time_ = 0;
    int still_count_ = 0;
    bool calibrated_ = false;
    float gravity_[3] = {0, 1, 0}, shake_ = 0;
    float left_ = 0, up_ = 0;
};

}   // namespace nico
