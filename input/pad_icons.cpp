// A pad's buttons' pictures (pad_icons.h), kept inside the program by cmake/embed.cmake
#include "pad_icons.h"

#define NICO_PAD_ICON(name) extern const unsigned char nico_pad_##name##_png[]; extern const unsigned nico_pad_##name##_png_size;
NICO_PAD_ICON(a)
NICO_PAD_ICON(b)
NICO_PAD_ICON(x)
NICO_PAD_ICON(y)
NICO_PAD_ICON(view)
NICO_PAD_ICON(menu)
NICO_PAD_ICON(lb)
NICO_PAD_ICON(rb)
NICO_PAD_ICON(ls)
NICO_PAD_ICON(rs)
NICO_PAD_ICON(lt)
NICO_PAD_ICON(rt)
NICO_PAD_ICON(ps_cross)
NICO_PAD_ICON(ps_circle)
NICO_PAD_ICON(ps_square)
NICO_PAD_ICON(ps_triangle)
NICO_PAD_ICON(ps_share)
NICO_PAD_ICON(ps_options)
NICO_PAD_ICON(ps_l1)
NICO_PAD_ICON(ps_r1)
NICO_PAD_ICON(ps_l3)
NICO_PAD_ICON(ps_r3)
NICO_PAD_ICON(ps_l2)
NICO_PAD_ICON(ps_r2)
#undef NICO_PAD_ICON

namespace nico {

PadIcon pad_icon(int input, PadStyle style) {
#define ICON(name) PadIcon{nico_pad_##name##_png, nico_pad_##name##_png_size}
    const bool ps = style == PadStyle::PlayStation;
    switch (input) {
    case Pad::South: return ps ? ICON(ps_cross) : ICON(a);
    case Pad::East: return ps ? ICON(ps_circle) : ICON(b);
    case Pad::West: return ps ? ICON(ps_square) : ICON(x);
    case Pad::North: return ps ? ICON(ps_triangle) : ICON(y);
    case Pad::Back: return ps ? ICON(ps_share) : ICON(view);
    case Pad::Start: return ps ? ICON(ps_options) : ICON(menu);
    case Pad::LeftShoulder: return ps ? ICON(ps_l1) : ICON(lb);
    case Pad::RightShoulder: return ps ? ICON(ps_r1) : ICON(rb);
    case Pad::LeftStick: return ps ? ICON(ps_l3) : ICON(ls);
    case Pad::RightStick: return ps ? ICON(ps_r3) : ICON(rs);
    case Pad::LeftTrigger: return ps ? ICON(ps_l2) : ICON(lt);
    case Pad::RightTrigger: return ps ? ICON(ps_r2) : ICON(rt);
    default: return {};   // (the d-pad)
    }
#undef ICON
}

}   // namespace nico
