#include "frame_scene.h"

#include <algorithm>
#include <cstring>

namespace nico {

namespace {

// The polygon flags a material stands for
constexpr struct {
    uint32_t material, r3d;
} FLAGS[] = {
    {Material::Textured, R3D_TEXTURED},  {Material::Cutout, R3D_ALPHA_TEST},  {Material::SeeThrough, R3D_TEX_ALPHA},
    {Material::MirrorU, R3D_MIRROR_U},   {Material::MirrorV, R3D_MIRROR_V},   {Material::SelfLit, R3D_LUMINOUS},
    {Material::OwnShade, R3D_FIXED_SHADE}, {Material::Shiny, R3D_SPECULAR},   {Material::SmoothU, R3D_SMOOTH_U},
    {Material::SmoothV, R3D_SMOOTH_V},   {Material::Negative, R3D_INVERT_RGB}, {Material::Bright, R3D_TRANSLATOR},
    {Material::InWorld, R3D_WORLD},      {Material::Bodywork, R3D_CAR},       {Material::Actor, R3D_ACTOR},
    {Material::NoShadow, R3D_NO_SHADOW},
};

uint32_t r3d_flags(const Material& m) {
    uint32_t r = uint32_t(m.shininess & 3) << R3D_SHININESS_SHIFT;
    for (const auto& f : FLAGS)
        if (m.flags & f.material) r |= f.r3d;
    // A tool's mark is drawn self-lit and by the light's rules, not the game's shade
    if (m.flags & Material::Mark) r = (r | R3D_LUMINOUS) & ~uint32_t(R3D_FIXED_SHADE);
    return r;
}

}   // namespace

bool bands_to_splits(const Frame& frame, int splits[3]) {
    // (the shader's rows: R3DRenderer::SR2_HUD_TOP_ROWS, SR2_HUD_LEFT_ROWS, SR2_HUD_BOTTOM_ROW)
    constexpr float TOP = 128, LEFT = 200, BOTTOM = 264;
    const float wide = frame.screen_w, tall = frame.screen_h;
    int s[3] = {0, 0, 0};
    float below = 0;   // where the band under the top one parts
    bool known = wide == float(SCREEN_W) && tall == float(SCREEN_H);
    for (const Band& b : frame.bands) {
        const bool to_right = b.right < wide;
        if (b.left < 0 || b.right < b.left || b.right > wide) {
            known = false;
        } else if (b.y0 == 0 && b.y1 == TOP) {
            s[0] = int(b.left);
            s[1] = to_right ? int(b.right) : 0;
        } else if (b.y0 == TOP && b.y1 == LEFT && !to_right) {
            below = b.left;
        } else if (b.y0 == BOTTOM && b.y1 == tall && b.left == b.right) {
            s[2] = int(b.left);
        } else {
            known = false;
        }
    }
    // (rows 128 to 199 have no column of their own in the shader)
    known = known && int(below) == s[0] && (s[0] > 0 || s[1] > 0 || s[2] > 0);
    for (int k = 0; k < 3; k++) splits[k] = known ? s[k] : 0;
    return known;
}

void frame_to_scene(const Frame& frame, R3DScene& out) {
    out.frame = frame.number;
    out.polygons = frame.polygons;
    out.moving = 0;
    out.backs.clear();

    std::vector<uint32_t> flags(frame.materials.size());
    for (size_t i = 0; i < flags.size(); i++) flags[i] = r3d_flags(frame.materials[i]);
    static const Material none;
    out.vertices.resize(frame.vertices.size());
    for (size_t i = 0; i < frame.vertices.size(); i++) {
        const Vertex& v = frame.vertices[i];
        const bool known = v.material < frame.materials.size();
        const Material& m = known ? frame.materials[v.material] : none;
        R3DVertex& x = out.vertices[i];
        memcpy(x.pos, v.pos, sizeof(x.pos));
        memcpy(x.nrm, v.normal, sizeof(x.nrm));
        memcpy(x.uv, v.uv, sizeof(x.uv));
        x.color = v.color;
        x.tex = m.texture;
        x.flags = known ? flags[v.material] : 0;
        x.shade = v.shade;
        x.fog = m.fog;
        x.spec = m.specular;
        x.replace = m.replacement;
        memcpy(x.prev, v.pos, sizeof(x.prev));
    }

    int splits[3];
    const bool sides = bands_to_splits(frame, splits);
    out.viewports.resize(frame.views.size());
    for (size_t i = 0; i < frame.views.size(); i++) {
        const View& view = frame.views[i];
        R3DViewport& v = out.viewports[i];
        v = R3DViewport{};
        v.priority = view.layer;
        v.x = view.x, v.y = view.y, v.w = view.w, v.h = view.h;
        v.side = sides ? frame.side_of(view) : 0;
        // (the rest of the projection is the same for every view: the eye at
        // the origin, a near plane a millimetre away, no far one)
        memset(v.proj, 0, sizeof(v.proj));
        v.proj[0] = view.lens[0], v.proj[5] = view.lens[1], v.proj[8] = view.lens[2], v.proj[9] = view.lens[3];
        v.proj[11] = -1;
        v.proj[14] = 1e-3f;
        memcpy(v.sun, view.light, sizeof(v.sun));
        v.sun_intensity = view.light_strength;
        v.ambient = view.ambient;
        memcpy(v.fog_color, view.fog.color, sizeof(v.fog_color));
        v.fog_density = view.fog.density;
        v.fog_start = view.fog.start;
        v.fog_ambient = view.fog.ambient;
        v.scroll_fog = view.fog.behind;
        v.scroll_attenuation = view.fog.behind_fade;
        v.fog_attenuation = view.lamp.fog_strength;
        memcpy(v.spot_fog_color, view.lamp.fog_color, sizeof(v.spot_fog_color));
        memcpy(v.spot_color, view.lamp.color, sizeof(v.spot_color));
        memcpy(v.spot_center, view.lamp.centre, sizeof(v.spot_center));
        memcpy(v.spot_radius, view.lamp.radius, sizeof(v.spot_radius));
        v.spot_start = view.lamp.start;
        v.spot_extent = view.lamp.extent;
        // (a range that goes past the vertices there are is cut: the renderer draws what it is told)
        auto range = [&](Range r, uint32_t& first, uint32_t& count) {
            size_t n = out.vertices.size();
            first = uint32_t(std::min<size_t>(r.first, n));
            count = uint32_t(std::min<size_t>(r.count, n - first));
        };
        range(view.opaque, v.opaque_first, v.opaque_count);
        range(view.translucent, v.trans_first, v.trans_count);
        v.world = view.role == View::Role::World;
        memcpy(v.world_axes, view.world_axes, sizeof(v.world_axes));
        memcpy(v.camera, view.eye, sizeof(v.camera));
        v.ground = view.ground;
        v.scenery_far = view.reach;
    }
}

void fit_behind(const Picture* p, uint32_t empty, std::vector<uint32_t>& out) {
    out.assign(size_t(BACK_W) * SCREEN_H, empty);
    if (!p || p->h != uint32_t(SCREEN_H) || p->w == 0 || p->pixels.size() < size_t(p->w) * p->h) return;
    const int w = int(p->w), margin = (w - SCREEN_W) / 2;   // (the screen is in the picture's middle)
    const int ROUND = 512;
    std::vector<int> from(BACK_W);
    for (int x = 0; x < BACK_W; x++) {
        int c = x - BACK_MARGIN + margin;
        while (c < 0 && c + ROUND < w) c += ROUND;
        while (c >= w && c - ROUND >= 0) c -= ROUND;
        from[x] = std::clamp(c, 0, w - 1);   // (a picture under 512 wide: its edge goes on)
    }
    for (int y = 0; y < SCREEN_H; y++) {
        const uint32_t* row = &p->pixels[size_t(y) * p->w];
        uint32_t* dst = &out[size_t(y) * BACK_W];
        for (int x = 0; x < BACK_W; x++) dst[x] = row[from[x]];
    }
}

void fit_over(const Picture* p, std::vector<uint32_t>& out) {
    out.assign(size_t(SCREEN_W) * SCREEN_H, 0u);
    if (!p || p->h != uint32_t(SCREEN_H) || p->w < uint32_t(SCREEN_W) || p->pixels.size() < size_t(p->w) * p->h) return;
    const size_t margin = (p->w - SCREEN_W) / 2;
    for (int y = 0; y < SCREEN_H; y++)
        memcpy(&out[size_t(y) * SCREEN_W], &p->pixels[size_t(y) * p->w + margin], size_t(SCREEN_W) * 4);
}

}   // namespace nico
