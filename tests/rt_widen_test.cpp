// render/rt_widen.h: four triangles widened at once are, to the last bit, the
// four widened one by one, and nothing beside them is touched. The cases it
// must not get wrong are in: corners at the same point, sides and corners just
// either side of what one() leaves alone, zeros of both signs, numbers too
// large and not numbers, and any alignment.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>

#include "rt_widen.h"

int main() {
#if NICO_RT_SSE2
    std::mt19937 random(97176);
    const float scales[] = {1e-12f, 1e-6f, 1e-5f, 1e-3f, 1.0f, 500.0f, 1e6f, 1e12f, 1e-30f};
    const float seals[] = {0.0f, 0.125f, 1.0f, 1.75f, 4.0f};
    unsigned long long at_once = 0, left = 0;
    for (unsigned i = 0; i < 200000; i++) {
        alignas(16) float from[40], got[40], want[40];
        const unsigned offset = i % 4;
        const float seal = seals[(i / 7) % 5];
        for (float& x : from) x = -123456.0f;
        for (unsigned k = 0; k < 4; k++) {
            float* p = from + offset + 9 * k;
            const float scale = scales[(i / 23 + k * 3) % 9];
            for (int j = 0; j < 9; j++) p[j] = float(int32_t(random())) * 0x1p-31f * scale;
            switch ((i + 7 * k) % 23) {
            case 0: std::memcpy(p + 3, p, 12); break;
            case 1: std::memcpy(p + 6, p, 12); break;
            case 2: std::memcpy(p + 6, p + 3, 12); break;
            case 3:
            case 4:
            case 5:   // along an axis, and with zeros of both signs
                for (int j = 0; j < 9; j++) p[j] = j % 3 ? (random() & 1 ? -0.0f : 0.0f) : float((unsigned(j) / 3 + i + k) % 3);
                break;
            case 6:
            case 7:
                for (int j = 0; j < 9; j++)
                    if (random() & 1) p[j] = random() & 1 ? -0.0f : 0.0f;
                break;
            case 8:
            case 9:
            case 10:   // a side a bit under or over the shortest
                p[0] = p[1] = p[2] = p[4] = p[5] = p[6] = p[8] = 0;
                p[3] = std::nextafter(1e-5f, (i & 1) ? 0.0f : 2.0f), p[7] = 1.0f;
                break;
            case 11:   // a corner almost flat
                p[0] = p[1] = p[2] = p[4] = p[5] = p[8] = 0;
                p[3] = 1.0f, p[6] = -1.0f, p[7] = (i & 1) ? 1.001e-5f : 0.999e-5f;
                break;
            case 12:
                if (i % 79 == 0) p[2] = std::numeric_limits<float>::quiet_NaN();
                else if (i % 73 == 0) p[3] = std::numeric_limits<float>::infinity();
                else if (i % 71 == 0) p[5] = 1e31f;
                break;
            }
        }
        std::memcpy(want, from, sizeof(from));
        std::memcpy(got, from, sizeof(from));
        for (int k = 0; k < 4; k++) nico::rt_widen::one(want + offset + 9 * k, seal);
        if (nico::rt_widen::four(got + offset, seal)) {
            at_once++;
        } else {
            left++;
            if (std::memcmp(got, from, sizeof(from))) return std::printf("FAIL: group %u left alone, and changed\n", i), 1;
            continue;
        }
        if (std::memcmp(got, want, sizeof(want))) {
            for (int j = 0; j < 40; j++)
                if (std::memcmp(got + j, want + j, 4)) std::printf("FAIL: group %u, number %d: %a, not %a\n", i, j, double(got[j]), double(want[j]));
            return 1;
        }
    }
    if (at_once < 190000 || left < 100) return std::printf("FAIL: %llu at once, %llu left\n", at_once, left), 1;
    std::printf("rt_widen: ok (%llu groups at once, %llu left)\n", at_once, left);
#else
    std::printf("rt_widen: no SSE2 here, nothing to compare\n");
#endif
    return 0;
}
