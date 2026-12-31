// The scenery's solid polygons made a little wider for the rays: one, and four
// at a time with SSE2 to the same last bit (the same operations in the same
// order: no fused multiply-add, no approximate division or square root).
// A triangle is nine floats, its corners one after another, and four of them
// are four in a row.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define NICO_RT_SSE2 1
#else
#define NICO_RT_SSE2 0
#endif

namespace nico::rt_widen {

// The scenery's solid polygons, a little wider for the rays: its pieces meet
// at edges that are not quite closed (corners of separate models a hair
// apart, more so while the camera turns and each moves between frames on its
// own), and the sun shone through the cracks, white lines flickering between
// the chunks of a cliff's shadow. Each edge moves out by a few centimetres, a
// little more far off; less than the rays' own lift off the surface (r3d.frag
// sun_rays), so nothing shades itself. NICO_RT_SEAL=0: as before
inline void one(float* p, float seal) {
    float q[9];
    for (int k = 0; k < 3; k++) {
        const float *a = p + k * 3, *b = p + ((k + 1) % 3) * 3, *c = p + ((k + 2) % 3) * 3;
        float u[3], w[3];
        for (int i = 0; i < 3; i++) u[i] = b[i] - a[i], w[i] = c[i] - a[i];
        float lu = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        float lw = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        if (lu < 1e-5f || lw < 1e-5f) return;
        float in[3], half[3];
        for (int i = 0; i < 3; i++) u[i] /= lu, w[i] /= lw, in[i] = u[i] + w[i], half[i] = u[i] - w[i];
        float li = std::sqrt(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
        if (li < 1e-5f) return;
        // sin of half the corner's angle: the corner moves e / that for each edge to move e
        float s = 0.5f * std::sqrt(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]);
        float dist = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        float e = seal * (0.03f + 0.001f * dist) / std::max(s, 0.25f);
        for (int i = 0; i < 3; i++) q[k * 3 + i] = a[i] - in[i] / li * e;
    }
    memcpy(p, q, sizeof(q));
}

#if NICO_RT_SSE2
struct Vec {
    __m128 x, y, z;
};
inline Vec sub(Vec a, Vec b) { return {_mm_sub_ps(a.x, b.x), _mm_sub_ps(a.y, b.y), _mm_sub_ps(a.z, b.z)}; }
inline Vec add(Vec a, Vec b) { return {_mm_add_ps(a.x, b.x), _mm_add_ps(a.y, b.y), _mm_add_ps(a.z, b.z)}; }
inline Vec div(Vec a, __m128 b) { return {_mm_div_ps(a.x, b), _mm_div_ps(a.y, b), _mm_div_ps(a.z, b)}; }
inline Vec mul(Vec a, __m128 b) { return {_mm_mul_ps(a.x, b), _mm_mul_ps(a.y, b), _mm_mul_ps(a.z, b)}; }
inline __m128 length(Vec a) {
    const __m128 xy = _mm_add_ps(_mm_mul_ps(a.x, a.x), _mm_mul_ps(a.y, a.y));
    return _mm_sqrt_ps(_mm_add_ps(xy, _mm_mul_ps(a.z, a.z)));
}
inline __m128 select(__m128 mask, __m128 yes, __m128 no) { return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no)); }

// A length to divide by. Too short, and one() leaves the whole triangle as it
// is, whichever its corner: `skip` keeps which, and they divide by one
inline __m128 divisor(__m128 d, __m128& skip) {
    skip = _mm_or_ps(skip, _mm_cmplt_ps(d, _mm_set1_ps(1e-5f)));
    return select(skip, _mm_set1_ps(1.0f), d);
}
// A corner moved: `u` and `w` go from it to the next one and to the one before
inline Vec corner(Vec a, Vec u, Vec w, __m128 lu, __m128 lw, __m128 seal, __m128& skip) {
    u = div(u, lu), w = div(w, lw);
    const Vec in = add(u, w);
    const __m128 li = divisor(length(in), skip);
    const __m128 s = _mm_mul_ps(_mm_set1_ps(0.5f), length(sub(u, w)));
    const __m128 pad = _mm_add_ps(_mm_set1_ps(0.03f), _mm_mul_ps(_mm_set1_ps(0.001f), length(a)));
    const __m128 e = _mm_div_ps(_mm_mul_ps(seal, pad), _mm_max_ps(_mm_set1_ps(0.25f), s));
    return sub(a, mul(div(in, li), e));
}

// false: numbers too large or not numbers among them, and nothing done (one() for each)
inline bool four(float* p, float amount) {
    __m128 v[9];
    for (int i = 0; i < 8; i += 4) {
        __m128 a = _mm_loadu_ps(p + i), b = _mm_loadu_ps(p + i + 9), c = _mm_loadu_ps(p + i + 18), d = _mm_loadu_ps(p + i + 27);
        _MM_TRANSPOSE4_PS(a, b, c, d);
        v[i] = a, v[i + 1] = b, v[i + 2] = c, v[i + 3] = d;
    }
    v[8] = _mm_set_ps(p[35], p[26], p[17], p[8]);
    const Vec a{v[0], v[1], v[2]}, b{v[3], v[4], v[5]}, c{v[6], v[7], v[8]};
    const Vec ab = sub(b, a), bc = sub(c, b), ca = sub(a, c);
    __m128 skip = _mm_setzero_ps();
    const __m128 l0 = divisor(length(ab), skip), l1 = divisor(length(bc), skip), l2 = divisor(length(ca), skip);
    const __m128 sum = _mm_add_ps(_mm_add_ps(l0, l1), l2);
    if (_mm_movemask_ps(_mm_cmplt_ps(sum, _mm_set1_ps(1e18f))) != 15) return false;
    const __m128 seal = _mm_set1_ps(amount);
    // (each side is measured once; the other way round it is subtracted again, for the sign of its zeros)
    const Vec x = corner(a, ab, sub(c, a), l0, l2, seal, skip);
    const Vec y = corner(b, bc, sub(a, b), l1, l0, seal, skip);
    const Vec z = corner(c, ca, sub(b, c), l2, l1, seal, skip);
    __m128 q[9] = {x.x, x.y, x.z, y.x, y.y, y.z, z.x, z.y, z.z};
    if (_mm_movemask_ps(skip))
        for (int i = 0; i < 9; i++) q[i] = select(skip, v[i], q[i]);
    for (int i = 0; i < 8; i += 4) {
        _MM_TRANSPOSE4_PS(q[i], q[i + 1], q[i + 2], q[i + 3]);
        for (int k = 0; k < 4; k++) _mm_storeu_ps(p + i + 9 * k, q[i + k]);
    }
    alignas(16) float last[4];
    _mm_store_ps(last, q[8]);
    for (int k = 0; k < 4; k++) p[k * 9 + 8] = last[k];
    return true;
}
#endif

}   // namespace nico::rt_widen
