// The sun's traced shadows, a ray at a time: shared by the 3D pass
// (r3d.frag, which traces them itself where there is no mask) and the mask
// drawn before its colour (sun_trace.frag). The includer includes
// raytrace.glsl first.

const float SUN_RANGE = 2000.0;   // how far a sun ray is followed (view units)
struct SunRays {
    vec3 origin, near, L, X, Y;
    bool apart;
};
// The rays from the point `pos` (view space) of a surface whose normal is N
// (normalised; 0 where it has none) towards the sun L (normalised). moving:
// the surface is one of the models that move (ACTOR, CAR)
SunRays sun_rays_at(vec3 pos, vec3 N, vec3 L, bool moving) {
    SunRays r;
    r.L = L;
    // Off the surface by a little more as it gets farther (depth precision),
    // and more on surfaces the sun grazes (boards and walls side-on to it), whose
    // rays otherwise met the surface itself: dark specks
    float graze = 1.0 + 3.0 * (1.0 - clamp(abs(dot(N, r.L)), 0.0, 1.0));
    vec3 off = (N * 1.5 * graze + r.L * 0.5) * (0.02 + 0.0015 * length(pos));
    r.origin = pos + off;
    // That lift grows to half a metre and more on the road 100 m away under a
    // low sun, above the underside of a car standing there: the far cars cast
    // no shadow around their tyres, or none at all, and seemed to hover. Where
    // it is more than 15 cm the models that move (the cars, the people) are
    // traced apart, from 15 cm off the surface: nothing of the scenery is
    // among them to meet the ray at once. (Not for their own surfaces, which would)
    float reach = length(off);
    r.apart = reach > 0.15 && !moving;
    r.near = pos + off * (0.15 / max(reach, 0.15));
    r.X = normalize(cross(abs(r.L.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), r.L));
    r.Y = cross(r.L, r.X);
    return r;
}
// The direction to the point of the sun's disc at the angle a, the share
// `radius` of the way out from its middle
vec3 sun_dir(SunRays r, float a, float radius) {
    return normalize(r.L + (r.X * cos(a) + r.Y * sin(a)) * radius);
}
// How much of the sun's light comes along dir: 1, 0 behind something solid,
// in between through foliage. scenery: the scenery only (a car in a
// viewport of its own: not its own bodywork nor the other cars). hit: how
// far away the nearest of what took some of it is (SUN_RANGE: nothing)
float sun_light_hit(SunRays r, vec3 dir, bool scenery, out float hit) {
    if (scenery) return rt_light_hit(r.origin, dir, SUN_RANGE, RT_LOW, hit);
    if (!r.apart) return rt_light_hit(r.origin, dir, SUN_RANGE, RT_LOW | RT_ACTOR, hit);
    float light = rt_light_hit(r.origin, dir, SUN_RANGE, RT_LOW, hit);
    if (light <= 0.0) return 0.0;
    float near_hit;
    light *= rt_light_hit(r.near, dir, min(SUN_RANGE, 60.0), RT_ACTOR, near_hit);
    hit = min(hit, near_hit + distance(r.near, r.origin));
    return light;
}
