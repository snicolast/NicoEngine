// The frontend of a game's own program as it looks (what it is: frontend.h):
// the splash, the main menu, the options and the pause menu, in the manner of
// The Lost World's and Sega Rally 2's own (their src/ui/). Everything is laid
// out in units of a 1080-line screen and drawn with Dear ImGui's draw lists
// in one window that fills the program's.
//
// A game gives it its title and its credit line (cmake/nico_player.cmake)
// and, in its folder's res/menu/, what it has of these:
//   background.png (or .jpg)   the picture behind the menus
//   backdrop.ini               what moves in that picture (docs/GAME_API.md), and
//   background_front.png       what of it is in front: white there, black elsewhere
//   background_flow.png        what of it may flow, the same way (without it, all that its line says)
//   logo.png                   its logo; without one, its title in letters
//   splash.mp4, splash.png     the splash (the picture where Windows cannot play the video)
//   maker.png                  who made the program, small under the main menu
//   music.mp3                  the main menu's music, played round and round; without one, a
//                              tune out of the ROM (cmake/nico_menu_song.cmake), if it has it
//   theme.ini                  the menus' colours and ribbon (docs/GAME_API.md)
#include "viewer.h"

#include "imgui_internal.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "misc/freetype/imgui_freetype.h"
#endif

// (cmake/nico_viewer.cmake keeps them in the program)
extern const unsigned char nico_front_title[], nico_front_row[], nico_front_medium[], nico_front_prose[], nico_front_mono[];
extern const unsigned nico_front_title_size, nico_front_row_size, nico_front_medium_size, nico_front_prose_size, nico_front_mono_size;

namespace {

using viewer::Frontend;

constexpr const char* MENU_FOLDER = "res/menu/";

// The colours. As they are here: gold letters, amber for what is chosen, warm
// greys for the rest. A game's theme.ini may change them
uint32_t GOLD_TOP = 0xFFEA5C, GOLD_BOTTOM = 0xFF8A00, EDGE = 0x1C0A00, AMBER = 0xFFA032, BLADE = 0xFFE3A8;
uint32_t WHITE_TOP = 0xFFF6E0, WHITE_BOTTOM = 0xFFE2A8, PALE_TOP = 0xE6DCC0, PALE_BOTTOM = 0xBFB294, INK = 0x080806;
uint32_t FOOT = 0x8A8070, PANEL = 0x090D0B, HINT = 0xE8C890, TAGLINE = 0xF0C890;
uint32_t PAGE_TEXT = 0xF2EAD6, PAGE_DIM = 0x9C9280, PAGE_FAINT = 0x655E50, PAGE_LINE = 0x4A4234, TROUGH = 0x3A3428;
uint32_t GROUP = 0xF0A040, VALUE = 0xF2D07A, ACCENT = 0xE8861C, ACCENT_LIT = 0xFFB040, ABOUT = 0xE2D8C4, POINTER = 0xFFE08A;
constexpr uint32_t WARN = 0xFF8C73, HEARD = 0x78D890;
bool BAR = false;   // what is chosen lies on a solid bar in an outline (`ribbon = bar`), not on a glow
float LEAN = 0;     // how far the titles lean: their tops to the right, in their height

struct ThemeColour {
    const char* name;
    uint32_t* at;
};
const ThemeColour THEME[] = {
    {"title_top", &GOLD_TOP}, {"title_bottom", &GOLD_BOTTOM}, {"title_edge", &EDGE}, {"ribbon_colour", &AMBER}, {"ribbon_line", &BLADE},
    {"chosen_top", &WHITE_TOP}, {"chosen_bottom", &WHITE_BOTTOM}, {"entry_top", &PALE_TOP}, {"entry_bottom", &PALE_BOTTOM}, {"entry_edge", &INK},
    {"foot", &FOOT}, {"panel", &PANEL}, {"hint", &HINT}, {"tagline", &TAGLINE}, {"text", &PAGE_TEXT}, {"text_dim", &PAGE_DIM}, {"text_faint", &PAGE_FAINT},
    {"line", &PAGE_LINE}, {"trough", &TROUGH}, {"heading", &GROUP}, {"value", &VALUE}, {"accent", &ACCENT}, {"accent_lit", &ACCENT_LIT}, {"about", &ABOUT},
    {"pointer", &POINTER},
};

void read_theme(const std::string& path) {
    FILE* file = fopen(path.c_str(), "r");
    if (!file) return;
    char line[256], name[64], value[64];
    while (fgets(line, sizeof line, file)) {
        if (sscanf(line, " %63[a-z_] = %63s", name, value) != 2) continue;
        for (const ThemeColour& c : THEME)
            if (!strcmp(c.name, name) && strlen(value) == 6 && strspn(value, "0123456789abcdefABCDEF") == 6) *c.at = uint32_t(strtoul(value, nullptr, 16));
        if (!strcmp(name, "ribbon")) BAR = !strcmp(value, "bar");
        if (!strcmp(name, "lean")) LEAN = std::clamp(float(atof(value)), 0.0f, 0.4f);
    }
    fclose(file);
}

ImU32 ink(uint32_t rgb, float alpha = 1) {
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, int(std::clamp(alpha, 0.0f, 1.0f) * 255 + 0.5f));
}

struct Style {
    uint32_t top, bottom;      // the letters, from their capitals' top to their foot
    uint32_t edge = 0;
    float edge_px = 0;         // an outline around them, in units
    float shadow = 0;          // a soft shadow below them
    float alpha = 1;
};

std::string capitals(std::string s) {
    for (char& c : s) c = char(toupper(static_cast<unsigned char>(c)));
    return s;
}

// What each of the engine's pages is about, under its name (a game's own page: nothing)
struct PageAbout {
    const char *page, *about;
};
constexpr PageAbout PAGES[] = {
    {"Experience", "PC edition or the arcade as it was"},
    {"Display", "Screen, frame rate, picture"},
    {"Graphics", "Lighting, ray tracing, weather"},
    {"Audio", "Volume, sound"},
    {"Controls", "Gamepad, sight"},
    {"Guns", "Light guns, players' keys"},
    {"Player 1 keys", "Player 1's keys and buttons"},
    {"Player 2 keys", "Player 2's keys and buttons"},
    {"Keyboard", "The cabinet's keys, always the same"},
    {"Gun test", "Which gun is each player's"},
    {"Menus", "How the menus look"},
};
const char* about_page(const std::string& page) {
    for (const PageAbout& p : PAGES)
        if (page == p.page) return p.about;
    return "";
}

}   // namespace

// Where and with what the frontend draws, for one picture of it
struct Viewer::Pen {
    using Face = FrontArt::Face;
    ImDrawList* draw;
    float x, y, w, h, u;   // the window (in ImGui's coordinates), and a unit

    float U(float v) const { return std::round(v * u); }
    float U(int v) const { return U(float(v)); }
    ImVec2 at(float px, float py) const { return {x + px, y + py}; }

    void fill(float x0, float y0, float x1, float y1, uint32_t rgb, float a = 1) const { draw->AddRectFilled(at(x0, y0), at(x1, y1), ink(rgb, a)); }
    void across(float x0, float y0, float x1, float y1, uint32_t rgb, float a0, float a1) const {
        draw->AddRectFilledMultiColor(at(x0, y0), at(x1, y1), ink(rgb, a0), ink(rgb, a1), ink(rgb, a1), ink(rgb, a0));
    }
    void down(float x0, float y0, float x1, float y1, uint32_t rgb, float a0, float a1) const {
        draw->AddRectFilledMultiColor(at(x0, y0), at(x1, y1), ink(rgb, a0), ink(rgb, a0), ink(rgb, a1), ink(rgb, a1));
    }
    void frame(float x0, float y0, float x1, float y1, float t, uint32_t rgb, float a = 1) const {
        fill(x0, y0, x1, y0 + t, rgb, a), fill(x0, y1 - t, x1, y1, rgb, a);
        fill(x0, y0 + t, x0 + t, y1 - t, rgb, a), fill(x1 - t, y0 + t, x1, y1 - t, rgb, a);
    }
    // A band leaning to the right (its top `slant` farther), from one alpha to
    // the other, with a thin stripe before it
    void ribbon(float x0, float y0, float x1, float y1, float slant, float a0, float a1, float gap, float stripe) const {
        auto quad = [&](float l, float r, float al, float ar) {
            const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
            const ImU32 cl = ink(ACCENT, al), cr = ink(ACCENT, ar);
            draw->PrimReserve(6, 4);
            const ImDrawIdx first = ImDrawIdx(draw->_VtxCurrentIdx);
            for (const int i : {0, 1, 2, 0, 2, 3}) draw->PrimWriteIdx(ImDrawIdx(first + i));
            draw->PrimWriteVtx(at(l + slant, y0), white, cl);
            draw->PrimWriteVtx(at(r + slant, y0), white, cr);
            draw->PrimWriteVtx(at(r, y1), white, cr);
            draw->PrimWriteVtx(at(l, y1), white, cl);
        };
        if (BAR) return bar(x0, y0, x1, y1, slant, a1 < a0);
        quad(x0, x1, a0, a1);
        if (stripe > 0) quad(x0 - gap - stripe, x0 - gap, 0.9f * std::max(a0, a1), 0.9f * std::max(a0, a1));
    }
    // A leaning box in one colour, its left alpha to its right one
    void lean(float x0, float y0, float x1, float y1, float slant, uint32_t rgb, float a0, float a1) const {
        const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
        const ImU32 l = ink(rgb, a0), r = ink(rgb, a1);
        draw->PrimReserve(6, 4);
        const ImDrawIdx first = ImDrawIdx(draw->_VtxCurrentIdx);
        for (const int i : {0, 1, 2, 0, 2, 3}) draw->PrimWriteIdx(ImDrawIdx(first + i));
        draw->PrimWriteVtx(at(x0 + slant, y0), white, l);
        draw->PrimWriteVtx(at(x1 + slant, y0), white, r);
        draw->PrimWriteVtx(at(x1, y1), white, r);
        draw->PrimWriteVtx(at(x0, y1), white, l);
    }
    // The other ribbon a theme may have, from x0 to x1 at its foot: a solid bar
    // in a thin outline. One that ends lighter than it begins fades out there
    void bar(float x0, float y0, float x1, float y1, float slant, bool fades) const {
        const float h = y1 - y0, k = slant / h, line = std::max(1.0f, U(h > U(60) ? 4 : 3)), hair = std::max(1.0f, U(1)), end = fades ? 0.0f : 1.0f;
        auto box = [&](float in, uint32_t rgb, float a) { lean(x0 + in + in * k, y0 + in, x1 - (fades ? 0 : in), y1 - in, slant - 2 * in * k, rgb, a, a * end); };
        box(-std::max(1.0f, U(2)), 0, 0.8f), box(0, BLADE, 1), box(line, 0, 1), box(line + hair, AMBER, 1);
    }
    enum class To { Left, Right, Up, Down };
    void arrow(float cx, float cy, float size, To to, uint32_t rgb, float a = 1) const {
        const float s = size * 0.5f;
        const ImVec2 c = at(cx, cy);
        ImVec2 p[3];
        switch (to) {
        case To::Left: p[0] = {c.x + s, c.y - s}, p[1] = {c.x + s, c.y + s}, p[2] = {c.x - s, c.y}; break;
        case To::Right: p[0] = {c.x - s, c.y + s}, p[1] = {c.x - s, c.y - s}, p[2] = {c.x + s, c.y}; break;
        case To::Up: p[0] = {c.x + s, c.y + s}, p[1] = {c.x - s, c.y + s}, p[2] = {c.x, c.y - s}; break;
        case To::Down: p[0] = {c.x - s, c.y - s}, p[1] = {c.x + s, c.y - s}, p[2] = {c.x, c.y + s}; break;
        }
        draw->AddTriangleFilled(p[0], p[1], p[2], ink(rgb, a));
    }

    // Letters `px` units tall from their font's own size (as its designers
    // count it), with the middle of the capitals at `mid`; align 0: from `tx`,
    // 1: about it, 2: up to it. How wide they are
    float width(const Face& f, float px, const std::string& s) const { return f.font->CalcTextSizeA(px * u * f.box, FLT_MAX, 0, s.c_str()).x; }
    float text(const Face& f, float px, const std::string& s, float tx, float mid, int align, const Style& st) const {
        const float size = px * u * f.box, cap = px * u * f.cap, wide = width(f, px, s);
        const float left = std::round(tx - (align == 1 ? wide / 2 : align == 2 ? wide : 0));
        const float foot = mid + cap / 2, top = std::round(foot - px * u * f.ascent);
        const int first = draw->VtxBuffer.Size;
        auto put = [&](float ox, float oy, ImU32 c) { draw->AddText(f.font, size, at(left + ox, top + oy), c, s.c_str()); };
        if (st.shadow > 0) put(st.shadow * u / 2, st.shadow * u, ink(0, 0.5f * st.alpha));
        if (st.edge_px > 0) {
            const float e = std::max(1.0f, st.edge_px * u);
            for (int i = 0; i < 12; i++) put(e * std::cos(float(i) * IM_PI / 6), e * std::sin(float(i) * IM_PI / 6), ink(st.edge, st.alpha));
        }
        const int from = draw->VtxBuffer.Size;
        put(0, 0, ink(0xFFFFFF, st.alpha));
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, from, draw->VtxBuffer.Size, at(0, foot - cap), at(0, foot), ink(st.top), ink(st.bottom));
        if (f.leans)
            for (int i = first; i < draw->VtxBuffer.Size; i++) draw->VtxBuffer[i].pos.x += (at(0, mid).y - draw->VtxBuffer[i].pos.y) * LEAN;
        return wide;
    }
    // Lines at most `most` wide, broken between words
    std::vector<std::string> wrap(const Face& f, float px, const std::string& s, float most) const {
        std::vector<std::string> lines;
        std::string line, word;
        auto put = [&] {
            if (word.empty()) return;
            const std::string longer = line.empty() ? word : line + " " + word;
            if (!line.empty() && width(f, px, longer) > most) lines.push_back(line), line = word;
            else line = longer;
            word.clear();
        };
        for (const char c : s)
            if (c == ' ') put();
            else word += c;
        put();
        if (!line.empty()) lines.push_back(line);
        return lines;
    }
    // The pointer is in this box
    bool on(float x0, float y0, float x1, float y1) const {
        const ImVec2 m = ImGui::GetIO().MousePos;
        return m.x >= x + x0 && m.x < x + x1 && m.y >= y + y0 && m.y < y + y1;
    }
};

// `w` x `h` pixels of a picture made `wide` x `tall`, no larger than it is:
// each pixel the average of those it covers (the editor's pictures have no
// smaller copies), by their alpha, so no dark fringes
std::vector<uint8_t> averaged(const std::vector<uint32_t>& px, int w, int h, int wide, int tall) {
    std::vector<uint8_t> rgba(size_t(wide) * size_t(tall) * 4);
    for (int y = 0; y < tall; y++)
        for (int x = 0; x < wide; x++) {
            const int x0 = x * w / wide, x1 = std::max(x0 + 1, (x + 1) * w / wide);
            const int y0 = y * h / tall, y1 = std::max(y0 + 1, (y + 1) * h / tall);
            double sum[4] = {};
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const uint32_t c = px[size_t(yy) * size_t(w) + size_t(xx)];
                    const double a = double(c >> 24);
                    sum[0] += double((c >> 16) & 255) * a, sum[1] += double((c >> 8) & 255) * a, sum[2] += double(c & 255) * a, sum[3] += a;
                }
            uint8_t* out = &rgba[(size_t(y) * size_t(wide) + size_t(x)) * 4];
            for (int k = 0; k < 3; k++) out[k] = uint8_t(sum[3] > 0 ? sum[k] / sum[3] + 0.5 : 0);
            out[3] = uint8_t(sum[3] / double((x1 - x0) * (y1 - y0)) + 0.5);
        }
    return rgba;
}

// What of the backdrop is in front (white in `px`; nothing given: a black
// point), as living_picture.frag takes it: in red as it is, in green spread and
// soft, so that what moves takes what is around it along; and in blue what may
// flow (`flow`, white in it; nothing given: everything)
std::vector<uint8_t> front_masks(std::vector<uint32_t> px, int& w, int& h, const std::vector<uint32_t>& flow, int flow_w, int flow_h) {
    if (px.empty()) w = std::max(flow_w, 1), h = std::max(flow_h, 1), px.assign(size_t(w) * size_t(h), 0xFF000000);
    const std::vector<uint8_t> flows = flow.empty() ? std::vector<uint8_t>(size_t(w) * size_t(h) * 4, 255) : averaged(flow, flow_w, flow_h, w, h);
    const int lw = std::max(1, w / 4), lh = std::max(1, h / 4);
    const std::vector<uint8_t> quarter = averaged(px, w, h, lw, lh);
    std::vector<float> wide(size_t(lw) * size_t(lh)), from;
    auto at = [&](int x, int y) { return size_t(std::clamp(y, 0, lh - 1)) * size_t(lw) + size_t(std::clamp(x, 0, lw - 1)); };
    for (int y = 0; y < lh; y++)
        for (int x = 0; x < lw; x++) {
            uint8_t most = 0;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++) most = std::max(most, quarter[at(x + dx, y + dy) * 4]);
            wide[at(x, y)] = float(most);
        }
    constexpr int REACH = 4;
    for (int pass = 0; pass < 6; pass++) {   // (along, down, three times)
        from = wide;
        for (int y = 0; y < lh; y++)
            for (int x = 0; x < lw; x++) {
                float sum = 0;
                for (int d = -REACH; d <= REACH; d++) sum += from[pass & 1 ? at(x, y + d) : at(x + d, y)];
                wide[at(x, y)] = sum / float(2 * REACH + 1);
            }
    }
    std::vector<uint8_t> out(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const float sx = (float(x) + 0.5f) * float(lw) / float(w) - 0.5f, sy = (float(y) + 0.5f) * float(lh) / float(h) - 0.5f;
            const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
            const float fx = sx - float(ix), fy = sy - float(iy);
            const float soft = (wide[at(ix, iy)] * (1 - fx) + wide[at(ix + 1, iy)] * fx) * (1 - fy) + (wide[at(ix, iy + 1)] * (1 - fx) + wide[at(ix + 1, iy + 1)] * fx) * fy;
            uint8_t* o = &out[(size_t(y) * size_t(w) + size_t(x)) * 4];
            o[0] = uint8_t((px[size_t(y) * size_t(w) + size_t(x)] >> 16) & 255), o[1] = uint8_t(soft + 0.5f);
            o[2] = flows[(size_t(y) * size_t(w) + size_t(x)) * 4], o[3] = 255;
        }
    return out;
}

// The game's pictures, the letters and the music, before the first picture of it
void Viewer::load_front() {
    FrontArt& a = art_;
    read_theme(std::string(MENU_FOLDER) + "theme.ini");
    auto face = [](const unsigned char* bytes, unsigned size, float ascent, float descent, float cap) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;   // (the program's own bytes)
#ifdef IMGUI_ENABLE_FREETYPE
        cfg.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_NoHinting;
#endif
        return FrontArt::Face{ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bytes), int(size), 16.0f, &cfg), ascent + descent, ascent, cap};
    };
    // (each font's own measures, in its letters' size: above and below the line they stand on, and their capitals)
    a.title = face(nico_front_title, nico_front_title_size, 1.135f, 0.439f, 0.688f);
    a.row = face(nico_front_row, nico_front_row_size, 1.0f, 0.2f, 0.7f);
    a.medium = face(nico_front_medium, nico_front_medium_size, 1.0f, 0.2f, 0.7f);
    a.prose = face(nico_front_prose, nico_front_prose_size, 1.0f, 0.2f, 0.7f);
    a.title.leans = LEAN > 0;
    a.mono = face(nico_front_mono, nico_front_mono_size, 0.885f, 0.242f, 0.7f);

    auto load = [](const char* name, FrontArt::Source& s) {
        const std::string path = std::string(MENU_FOLDER) + name;
        if (!file_exists(path)) return false;
        if (image_load_bgra(std::wstring(path.begin(), path.end()), s.w, s.h, s.px) && s.w > 0 && s.h > 0) return true;
        printf("[menu] %s could not be read\n", path.c_str());
        return false;
    };
    load("logo.png", a.logo);
    load("maker.png", a.maker);
    FrontArt::Source back;
    if (load("background.png", back) || load("background.jpg", back)) {
        a.back_w = float(back.w), a.back_h = float(back.h);
        a.backdrop = editor_.kept_picture(averaged(back.px, back.w, back.h, back.w, back.h).data(), back.w, back.h);
        // The same out of focus, behind the options: very small and smoothed,
        // drawn as large as the window
        const int w = std::min(back.w, 96), h = std::max(1, back.h * w / back.w);
        std::vector<uint8_t> soft = averaged(back.px, back.w, back.h, w, h);
        for (int pass = 0; pass < 3; pass++) {
            const std::vector<uint8_t> from = soft;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    for (int k = 0; k < 3; k++) {
                        int sum = 0;
                        for (int dy = -1; dy <= 1; dy++)
                            for (int dx = -1; dx <= 1; dx++)
                                sum += from[(size_t(std::clamp(y + dy, 0, h - 1)) * size_t(w) + size_t(std::clamp(x + dx, 0, w - 1))) * 4 + size_t(k)];
                        soft[(size_t(y) * size_t(w) + size_t(x)) * 4 + size_t(k)] = uint8_t(sum / 9);
                    }
        }
        a.blurred = editor_.kept_picture(soft.data(), w, h);
        FrontArt::Source front, flow;
        load("background_front.png", front), load("background_flow.png", flow);
        const std::vector<uint8_t> masks = front_masks(std::move(front.px), front.w, front.h, flow.px, flow.w, flow.h);
        a.front = editor_.kept_picture(masks.data(), front.w, front.h);
        a.living.init(presenter_, viewer::read_backdrop(std::string(MENU_FOLDER) + "backdrop.ini"));
    }
    const std::string of_rom = (args_.data_dir.empty() ? "data" : args_.data_dir) + "/menu_music.wav";
    if (a.music.open(std::string(MENU_FOLDER) + "music.mp3", true) || a.music.open(of_rom, true)) a.music.set_volume(0);
}

// The splash begins. false: the game has none
bool Viewer::begin_splash() {
    FrontArt& a = art_;
    a.splash_t = 0, a.splash_end = a.splash_hurry = -1;
    a.splash_plays = false, a.splash_drawn = a.splash_even = 0;
    if (a.splash.open(std::string(MENU_FOLDER) + "splash.mp4")) {
        a.splash.set_volume(menu_volume());
        return true;   // (loading, still: draw_splash starts it)
    }
    return splash_still();
}

// ...with the picture in the place of the video
bool Viewer::splash_still() {
    FrontArt& a = art_;
    a.splash.close();
    const std::string path = std::string(MENU_FOLDER) + "splash.png";
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!file_exists(path) || !png_load(path, w, h, rgba) || w <= 0 || h <= 0) return false;
    a.splash_picture = editor_.kept_picture(rgba.data(), w, h);
    a.splash_w = w, a.splash_h = h, a.splash_t = 0;
    return true;
}

void Viewer::end_splash() {
    FrontArt& a = art_;
    a.splash.close();
    if (a.splash_picture._TexData) editor_.drop_picture(a.splash_picture);
    a.splash_picture = {};
    open_front(Frontend::Screen::Main);
}

// How loud the menus' own sounds are: as the game's sound is set (its
// setting "volume"), 0..1
float Viewer::menu_volume() {
    if (nico::Live* live = session_.live())
        for (const nico::Setting& s : live->settings())
            if (s.id == "volume" && s.most > s.least) return std::sqrt(std::clamp(float(s.value - s.least) / float(s.most - s.least), 0.0f, 1.0f));
    return 0.7f;
}

// The music while the main menu is up (and the options over it), coming in
// and going out softly
void Viewer::step_menu_music(float dt) {
    FrontArt& a = art_;
    if (!a.music.is_open()) return;
    const bool want = menu_music_ && front_.screen() == Frontend::Screen::Main;
    if (!want && a.music_level <= 0) return;
    if (want && !a.music_on) a.music.play(), a.music_on = true;
    a.music_level = want ? std::min(1.0f, a.music_level + dt) : std::max(0.0f, a.music_level - 2 * dt);
    a.music.set_volume(a.music_level * menu_volume());
    if (a.music_level <= 0) a.music.pause(), a.music_on = false;
}

void Viewer::draw_front(float dt) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    if (ImGui::Begin("##frontend", nullptr, flags)) {
        const Pen p{ImGui::GetWindowDrawList(), vp->Pos.x, vp->Pos.y, vp->Size.x, vp->Size.y, std::min(vp->Size.y / 1080, vp->Size.x / 1440)};
        if (front_.screen() == Frontend::Screen::Splash) {
            draw_splash(p, dt);
        } else if (front_.arcade && front_.screen() == Frontend::Screen::Loading && !menu_.is_open()) {
            draw_arcade_start(p, dt);
        } else {
            if (front_.covers()) draw_backdrop(p, menu_.is_open());
            if (menu_.is_open()) draw_front_options(p, dt);
            else draw_front_menu(p, std::min(dt, 1.0f / 30));   // (a slow picture as it begins: its motion waits)
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

// The arcade original while it starts: a dark screen, as a cabinet's, with
// none of the PC edition's menu; a ring that turns if it takes a while
void Viewer::draw_arcade_start(const Pen& p, float dt) {
    FrontArt& a = art_;
    if (a.menu_of != Frontend::Screen::Loading) a.menu_of = Frontend::Screen::Loading, a.loading_t = 0;
    a.loading_t += std::min(dt, 0.1f);
    p.fill(0, 0, p.w, p.h, 0);
    const float shows = std::clamp(a.loading_t - 0.8f, 0.0f, 1.0f), radius = p.U(18), from = a.loading_t * 6.2831853f;
    if (shows <= 0) return;
    const ImVec2 middle = p.at(p.w / 2, p.h / 2);
    p.draw->AddCircle(middle, radius, IM_COL32(255, 255, 255, int(24 * shows)), 48, p.U(3));
    p.draw->PathArcTo(middle, radius, from, from + 2.1f, 24);
    p.draw->PathStroke(IM_COL32(255, 255, 255, int(110 * shows)), 0, p.U(3));
}

// In from black, to its end (the picture: a while), and out to black. As
// large as fits, its own ground around it. A button of the mouse hurries it,
// as a key does (front_key)
void Viewer::draw_splash(const Pen& p, float dt) {
    constexpr float COMES = 0.4f, STAYS = 1.8f, GOES = 0.5f, HURRIED = 0.25f;   // seconds
    constexpr float EVEN = 0.09f;   // a picture this soon after the one before: nothing holds the window up
    FrontArt& a = art_;
    for (int button = 0; button < ImGuiMouseButton_COUNT; button++)
        if (ImGui::IsMouseClicked(button)) front_does(front_.key(Frontend::Key::Accept));
    p.fill(0, 0, p.w, p.h, 0);
    const bool video = a.splash.is_open();
    // The video's sound goes to the speakers by itself: started before the
    // window shows this black, it was heard over the engine's own start-up
    // picture. So it starts once a few pictures have come one after another
    // (the first ones are slow), or after a while on a slow computer
    if (video && !a.splash_plays) {
        if (a.splash_hurry >= 0) return end_splash();
        a.splash_even = a.splash_drawn++ > 0 && dt < EVEN ? a.splash_even + 1 : 0;
        if (a.splash_even < 3 && a.splash_drawn < 30) return;
        a.splash.play();
        a.splash_plays = true;
        return;
    }
    a.splash_t += dt;
    if (video && (a.splash.failed() || (a.splash_t > 3 && !a.splash_picture._TexData))) {   // (it will not play, or gives no pictures: Wine's)
        if (!splash_still()) end_splash();
        return;
    }
    if (a.splash_end < 0 && (video ? a.splash.ended() : a.splash_t > COMES + STAYS)) a.splash_end = a.splash_t;
    float level = std::clamp(a.splash_t / COMES, 0.0f, 1.0f);
    if (a.splash_end >= 0) level = std::min(level, 1 - (a.splash_t - a.splash_end) / GOES);
    if (a.splash_hurry >= 0) {
        const float left = 1 - (a.splash_t - a.splash_hurry) / HURRIED;
        level = std::min(level, left);
        if (video) a.splash.set_volume(menu_volume() * std::max(0.0f, left));
    }
    if (level <= 0 && a.splash_t > COMES) return end_splash();
    if (video) {
        int w = 0, h = 0;
        std::vector<uint8_t>& rgba = a.splash_px;
        if (!a.splash.size(w, h)) return;   // (still loading)
        if (w > 1920) h = h * 1920 / w, w = 1920;
        if (a.splash.picture(w, h, rgba)) {
            if (!a.splash_picture._TexData) {   // (its first one: in from black from now)
                a.splash_picture = editor_.kept_picture(rgba.data(), w, h), a.splash_w = w, a.splash_h = h;
                a.splash_t = 0, a.splash_hurry = std::min(a.splash_hurry, 0.0f), level = 0;
            } else {
                editor_.change_picture(a.splash_picture, rgba.data());
            }
        }
    }
    if (!a.splash_picture._TexData) return;
    const uint8_t* corner = static_cast<const uint8_t*>(a.splash_picture._TexData->GetPixelsAt(a.splash_w / 2, 0));
    const int k = int(std::clamp(level, 0.0f, 1.0f) * 255 + 0.5f);
    p.draw->AddRectFilled(p.at(0, 0), p.at(p.w, p.h), IM_COL32(corner[0] * k / 255, corner[1] * k / 255, corner[2] * k / 255, 255));
    const float scale = std::min(p.w / float(a.splash_w), p.h / float(a.splash_h)), w = float(a.splash_w) * scale, h = float(a.splash_h) * scale;
    p.draw->AddImage(a.splash_picture, p.at((p.w - w) / 2, (p.h - h) / 2), p.at((p.w + w) / 2, (p.h + h) / 2), {0, 0}, {1, 1}, IM_COL32(k, k, k, 255));
}

// The picture behind the menus, covering the window, darker where the menu's
// column goes; out of focus and darker still behind the options
void Viewer::draw_backdrop(const Pen& p, bool behind_page) {
    FrontArt& a = art_;
    p.fill(0, 0, p.w, p.h, 0x07090C);
    if (a.backdrop._TexData && a.living.ok()) {
        const ImGuiIO& io = ImGui::GetIO();
        const float follow = 1 - std::exp(-3 * std::min(io.DeltaTime, 0.1f));
        if (ImGui::IsMousePosValid()) {
            a.look.x += (std::clamp((io.MousePos.x - p.x) / p.w * 2 - 1, -1.0f, 1.0f) - a.look.x) * follow;
            a.look.y += (std::clamp((io.MousePos.y - p.y) / p.h * 2 - 1, -1.0f, 1.0f) - a.look.y) * follow;
        }
        a.living.draw(p.draw, a.backdrop, a.blurred, a.front, p.w, p.h, float(fmod(ImGui::GetTime(), 7200.0)), a.look, behind_page);
    } else if (a.backdrop._TexData) {
        const float s = std::max(p.w / a.back_w, p.h / a.back_h), cu = p.w / (a.back_w * s) / 2, cv = p.h / (a.back_h * s) / 2;
        p.draw->AddImage(behind_page ? a.blurred : a.backdrop, p.at(0, 0), p.at(p.w, p.h), {0.5f - cu, 0.5f - cv}, {0.5f + cu, 0.5f + cv});
    } else {
        p.down(0, 0, p.w, p.h, 0x3A2A18, 0.0f, 0.55f);
    }
    if (behind_page) return p.fill(0, 0, p.w, p.h, 0, 0.3f);
    shade_menu(p);
}

// Darker where a menu's column goes, and along the bottom
void Viewer::shade_menu(const Pen& p) {
    p.across(p.w * 0.40f, 0, p.w * 0.64f, p.h, 0x040508, 0.0f, 0.6f);
    p.across(p.w * 0.64f, 0, p.w, p.h, 0x040508, 0.6f, 0.84f);
    p.down(0, p.h * 0.72f, p.w, p.h, 0, 0.0f, 0.6f);
}

// A picture of the game's `w` pixels wide, made anew for each width
ImTextureRef Viewer::front_picture(FrontArt::Source& s, float w, float& h) {
    const int wide = std::clamp(int(w), 1, std::max(1, s.w)), tall = std::max(1, wide * s.h / std::max(1, s.w));
    if (s.made_w != wide) {
        if (s.made._TexData) editor_.drop_picture(s.made);
        s.made = editor_.kept_picture(averaged(s.px, s.w, s.h, wide, tall).data(), wide, tall);
        s.made_w = wide;
    }
    h = w * float(s.h) / float(std::max(1, s.w));
    return s.made;
}

// A key or a pad's button with what it does, for the help along the bottom
float Viewer::front_prompt(const Pen& p, float x, float mid, std::initializer_list<int> pad, const char* key, const char* what, bool by_pad) {
    if (by_pad) {
        for (const int input : pad) {
            const float size = p.U(38);
            const PadPicture& picture = pad_picture(input, size);
            if (picture.picture._TexData) {
                p.draw->AddImage(picture.picture, p.at(x, mid - size / 2), p.at(x + float(picture.w), mid + size / 2));
                x += float(picture.w) + p.U(6);
            } else {   // (the d-pad has no picture)
                x += p.text(art_.row, 22, input == nico::Pad::Up ? "D-PAD" : nico::pad_input_name(input), x, mid, 0, {0xD8D2C0, 0xD8D2C0}) + p.U(6);
            }
        }
    } else {
        const float w = std::max(p.width(art_.row, 19, key) + p.U(20), p.U(36));
        p.fill(x, mid - p.U(17), x + w, mid + p.U(17), 0x0C0D0C, 0.7f);
        p.frame(x, mid - p.U(17), x + w, mid + p.U(17), std::max(1.0f, p.U(2)), 0xD8D2C0, 0.8f);
        p.text(art_.row, 19, key, x + w / 2, mid, 1, {0xD8D2C0, 0xD8D2C0});
        x += w + p.U(4);
    }
    x += p.U(6);
    return x + p.text(art_.row, 22, what, x, mid, 0, {0xD8D0BC, 0xD8D0BC}) + p.U(34);
}

// The main menu and the pause menu, the same column at the right (clear of the
// picture's subject), the pause's over the game darkened: the chosen entry on a
// band of light, with a line about it under it. The main menu comes from
// black, and the entries of both from the right, one after another; they go
// out that way before the options open, and come back after them (Sega Rally
// 2's and Speed Busters', and their times)
void Viewer::draw_front_menu(const Pen& p, float dt) {
    using Screen = Frontend::Screen;
    FrontArt& a = art_;
    const bool pause = !front_.covers(), restart = front_.screen() == Screen::Restart, loading = front_.screen() == Screen::Loading;
    const Style gold{GOLD_TOP, GOLD_BOTTOM, EDGE, 5, 5};
    const float side = p.U(110), tx = p.w - side, column = p.U(720);
    if (pause) {   // (the game that stands still, darker, and more under the column)
        p.fill(0, 0, p.w, p.h, 0, 0.5f);
        shade_menu(p);
    }
    // Above the column, centred in the room there: the logo (or the title in
    // letters), an amber rule and what the program is, in lines of amber
    // typewriter capitals, as in the Nico games before this one
    float y = p.h * 0.44f + p.U(40);
    const bool logo = !a.logo.px.empty();
    const std::string year = viewer::PROGRAM.year;
    std::vector<std::string> lines = {"AN UNOFFICIAL, FAN-MADE RECOMPILATION", "OF THE " + (year.empty() ? "" : year + " ") + "ARCADE GAME"};
    if (logo) lines.push_back(viewer::PROGRAM.title);
    const float line_h = p.U(28), gap = p.U(14), below = 2 * gap + float(lines.size()) * line_h;
    const float room0 = p.h * 0.05f, room1 = y - p.U(50), cx = p.w - p.U(350);
    float top = 0;   // the rule's place
    if (logo) {
        const float most = room1 - room0 - below;   // (a tall logo: as high as fits)
        float w = p.U(400), h = 0;
        if (w * float(a.logo.h) / float(a.logo.w) > most) w = most * float(a.logo.w) / float(a.logo.h);
        const ImTextureRef picture = front_picture(a.logo, w, h);
        top = std::round(room0 + std::max(0.0f, (room1 - room0 - h - below) / 2));
        p.draw->AddImage(picture, p.at(cx - w / 2, top), p.at(cx + w / 2, top + h));
        top += h + gap;
    } else {
        float px = 120;
        while (px > 50 && p.width(a.title, px, viewer::PROGRAM.title) > p.U(600)) px -= 5;
        top = std::round(room0 + (room1 - room0 + p.U(px) - below) / 2 + gap);
        p.text(a.title, px, viewer::PROGRAM.title, cx, top - gap - p.U(px * 0.4f), 1, gold);
    }
    p.fill(cx - p.U(165), top, cx + p.U(165), top + std::max(1.0f, p.U(1.5f)), AMBER, 0.7f);
    top += gap;
    for (const std::string& line : lines) {
        p.text(a.mono, 20, line, cx, top + p.U(10.7f), 1, {TAGLINE, TAGLINE, 0, 0, 2});
        top += line_h;
    }
    if (pause) {
        p.text(a.title, 64, !restart ? "PAUSED" : front_.arcade ? "ARCADE ORIGINAL" : "PC EDITION", tx, y + p.U(24), 2, {GOLD_TOP, GOLD_BOTTOM, EDGE, 3, 4});
        y += p.U(76);
    }

    // The entries (LOADING: PLAY alone, saying so)
    static constexpr Frontend::Entry LOADING[] = {{Frontend::Does::Nothing, "LOADING", "The game is starting"}};
    const std::span<const Frontend::Entry> entries = loading ? std::span<const Frontend::Entry>(LOADING) : front_.entries();
    const int chosen = loading ? 0 : front_.row();
    const Screen came_from = a.menu_of;
    const bool anew = came_from != front_.screen();
    a.menu_of = front_.screen();
    if (anew) {
        if (a.menu_back) a.menu_waits = 0, a.menu_each = 0.06f, a.menu_lasts = 0.4f;
        else a.menu_waits = pause ? 0.05f : 0.35f, a.menu_each = 0.085f, a.menu_lasts = 0.55f;   // (once the picture is half in from black)
        a.dark_t = came_from == Screen::None && !pause && !a.menu_back ? 0.0f : -1.0f;
        if (loading) a.menu_waits = a.menu_each = 0, a.menu_lasts = 0.001f;   // (PLAY, where it was)
        a.menu_back = false;
    } else if (a.dark_t >= 0) {
        a.dark_t += dt;
    }
    a.menu_t = anew ? 0 : a.menu_t + dt;
    // How far to the right an entry still is, or already
    constexpr float OUT_EACH = 0.035f, OUT_LASTS = 0.25f;
    auto coming = [&](int i) {
        if (a.menu_leaves) {
            const float out = std::clamp((a.menu_t - OUT_EACH * float(i)) / OUT_LASTS, 0.0f, 1.0f);
            return out * out * out * p.U(820);
        }
        const float left = 1 - std::clamp((a.menu_t - a.menu_waits - a.menu_each * float(i)) / a.menu_lasts, 0.0f, 1.0f);
        return left * left * left * left * left * p.U(820);
    };
    float band_y = 0, band_h = 0, row_y[8] = {};
    auto tall = [&](size_t i) { return p.U(entries[i].minor ? 50 : !pause && i == 0 ? 104 : 66); };
    for (size_t i = 0; i < entries.size(); i++) {
        const float h = tall(i);
        if (entries[i].minor && !entries[i - 1].minor) y += p.U(26);
        float& open = a.about_open[i];
        const float target = int(i) == chosen ? 1.0f : 0.0f;
        open = anew ? target : open + (target - open) * (1 - std::exp(-dt * 16));
        row_y[i] = y;
        if (int(i) == chosen) band_y = y, band_h = h;
        y += h + open * p.U(40);
    }
    const float k = anew ? 1 : 1 - std::exp(-dt * 20);
    a.band_y += (band_y - a.band_y) * k, a.band_h += (band_h - a.band_h) * k;
    const float right = p.w + coming(chosen);
    if (!BAR) {
        p.across(right - side - p.U(620), a.band_y, right, a.band_y + a.band_h, AMBER, 0.0f, 0.55f);
        p.fill(right - p.U(13), a.band_y, right, a.band_y + a.band_h, AMBER, 0.75f);
        p.fill(right - p.U(8), a.band_y, right, a.band_y + a.band_h, BLADE);
    } else {   // (from before the widest entry, so it keeps its place)
        const float slant = a.band_h * 0.36f;
        p.bar(right - side - p.U(330) - slant / 2, a.band_y, right + p.U(20), a.band_y + a.band_h, slant, false);
    }
    const ImVec2 moved = ImGui::GetIO().MouseDelta;
    int taken = -1;
    for (size_t i = 0; i < entries.size(); i++) {
        const bool is = int(i) == chosen;
        const float h = tall(i), mid = row_y[i] + h / 2, px = entries[i].minor ? 34.0f : !pause && i == 0 ? 92.0f : 50.0f, ex = tx + coming(int(i));
        const float wide = p.text(a.title, px, entries[i].name, ex, mid, 2,
                                  is ? Style{WHITE_TOP, WHITE_BOTTOM, INK, 2, 3} : Style{PALE_TOP, PALE_BOTTOM, INK, 2, 3, 0.95f});
        if (is && !loading && std::fabs(a.band_y - band_y) < 1) p.arrow(ex - wide - p.U(28), mid, p.U(22), Pen::To::Right, POINTER, 0.95f);
        if (const float open = a.about_open[i]; open > 0.05f)
            p.text(a.prose, 23, entries[i].about, ex, row_y[i] + h + p.U(16) - (1 - open) * p.U(10), 2, {HINT, HINT, 0, 0, 0, open * open});
        if (loading || a.menu_leaves) continue;
        // (with the line under it: as an entry opens those below move, and the pointer stays on it)
        const float foot_y = row_y[i] + h + a.about_open[i] * p.U(40);
        if (p.on(p.w - side - column, row_y[i], p.w, foot_y)) {
            // (the pointer chooses as it moves: still, the entry the keys chose stays)
            if (moved.x != 0 || moved.y != 0) front_.point(int(i));
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) taken = int(i);
        }
    }
    if (loading) {   // (a light going to and fro under it)
        a.loading_t += dt;
        const float span = p.U(600), half = p.U(70), ly = row_y[0] + p.U(104 + 52);
        const float cx = tx - span + half + (0.5f - 0.5f * std::cos(a.loading_t * 2.6f)) * (span - 2 * half);
        p.across(cx - half, ly, cx, ly + p.U(4), BLADE, 0, 1), p.across(cx, ly, cx + half, ly + p.U(4), BLADE, 1, 0);
        p.down(cx - half, ly - p.U(10), cx + half, ly, AMBER, 0, 0.25f), p.down(cx - half, ly + p.U(4), cx + half, ly + p.U(14), AMBER, 0.25f, 0);
    }

    // Along the bottom: the credit to the game's makers, the program's own, and the keys
    p.down(0, p.h - p.U(120), p.w, p.h, 0, 0.0f, 0.85f);
    const float foot = p.h - p.U(48);
    p.text(a.row, 22, viewer::PROGRAM.credit, p.U(80), foot, 0, {0xB8B09A, 0xA09884});
    if (!a.maker.px.empty()) {
        float h = 0;
        const float w = p.U(270);
        const ImTextureRef maker = front_picture(a.maker, w, h);
        p.draw->AddImage(maker, p.at((p.w - w) / 2, p.h - p.U(30) - h), p.at((p.w + w) / 2, p.h - p.U(30)));
        p.text(a.row, 18, "PC VERSION BY", p.w / 2, p.h - p.U(30) - h - p.U(18), 1, {FOOT, FOOT});
    }
    float x = p.w - p.U(loading ? 230 : pause ? 430 : 240);
    if (!loading) x = front_prompt(p, x, foot, {nico::Pad::South}, "ENTER", "SELECT", pointer_.by_pad());
    if (pause || loading) front_prompt(p, x, foot, {nico::Pad::East}, "ESC", pause && !restart ? "RESUME" : "BACK", pointer_.by_pad());
    if (constexpr float DARK = 0.8f; a.dark_t >= 0 && a.dark_t < DARK) p.fill(0, 0, p.w, p.h, 0, 1 - a.dark_t / DARK);
    if (a.menu_leaves && a.menu_t >= OUT_EACH * float(entries.size() - 1) + OUT_LASTS) toggle_menu(pointer_.by_pad());
    else if (taken >= 0) front_does(front_.take(taken));
}

// The options over the whole window: the pages in a column at the left, the
// open one's rows in their groups, a panel at the right with what the chosen
// one is and does, and the keys along the bottom. What is listed, chosen and
// changed is nico::Menu's, as in the engine's own options (options_window.cpp)
void Viewer::draw_front_options(const Pen& p, float dt) {
    using Key = nico::Menu::Key;
    using Kind = nico::Setting::Kind;
    FrontArt& a = art_;
    const bool over_game = !front_.covers();
    const bool listing = menu_.listing();   // (the chosen one's values, in a list over the page)
    const bool asks = menu_.prompt().on || listing;   // (the game's window or that list is up: the rest answers nothing)
    const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !asks;
    bool changed = false, close = false;
    p.fill(0, 0, p.w, p.h, over_game ? 0 : PANEL, over_game ? 0.9f : 0.6f);

    // The columns: as wide as the window allows, up to 1728 units
    const float mx = std::max(p.U(56), (p.w - p.U(1728)) / 2);
    const bool wide = p.w - 2 * mx >= p.U(1600);
    const float rail_w = p.U(wide ? 300 : 250), gap = p.U(wide ? 48 : 32), panel_w = p.U(wide ? 560 : 400);
    const float rows_x0 = mx + rail_w + gap, panel_x0 = p.w - mx - panel_w, rows_x1 = panel_x0 - gap;
    const float top = p.U(196), bottom = p.h - p.U(100);

    // The title, where this is, and the logo
    const std::vector<std::string>& pages = menu_.pages();
    const std::string page = pages.empty() ? "" : pages[size_t(menu_.page())];
    std::vector<int> tops;   // those in the column: the others are opened from one of their rows
    for (int i = 0; i < int(pages.size()); i++)
        if (menu_.parent(i) < 0) tops.push_back(i);
    int top_page = menu_.page();
    std::string where = page;
    while (menu_.parent(top_page) >= 0) top_page = menu_.parent(top_page), where = pages[size_t(top_page)] + "  \u203A  " + where;
    const int top_at = int(std::find(tops.begin(), tops.end(), top_page) - tops.begin());
    p.text(a.title, 80, over_game ? "SETTINGS" : "OPTIONS", mx, p.U(96), 0, {GOLD_TOP, GOLD_BOTTOM, EDGE, 3, 4});
    p.fill(mx + p.U(2), p.U(138), mx + p.U(74), p.U(143), ACCENT);
    p.text(a.medium, 24, std::string(over_game ? "Pause  \u203A  Settings" : "Main menu  \u203A  Options") + "  \u203A  " + where, mx + p.U(92), p.U(140), 0, {PAGE_DIM, PAGE_DIM});
    if (!a.logo.px.empty()) {
        float w = p.U(wide ? 250 : 200), h = 0;
        if (w * float(a.logo.h) / float(a.logo.w) > p.U(150)) w = p.U(150) * float(a.logo.w) / float(a.logo.h);
        // (beside the main menu's, of another size)
        const ImTextureRef logo = front_picture(a.small_logo.px.empty() ? (a.small_logo = a.logo, a.small_logo.made = {}, a.small_logo.made_w = 0, a.small_logo) : a.small_logo, w, h);
        const float y = std::max(p.U(18), p.U(102) - std::round(h / 2));   // (level with the title and the line under it)
        p.draw->AddImage(logo, p.at(p.w - mx - w, y), p.at(p.w - mx, y + h));
    }

    // The pages, the open one on a ribbon that glides there; BACK under them
    const float back_h = p.U(86), sec_h = std::min(p.U(92), (bottom - top - back_h) / float(std::max<size_t>(1, tops.size())));
    const bool lines = sec_h >= p.U(80);   // (room for a line about each)
    const float name_px = lines ? 44.0f : std::min(40.0f, sec_h / p.u * 0.66f);
    auto glide = [&](float& at, float to, bool straight) { at = straight ? to : at + (to - at) * (1 - std::exp(-dt * 20)); return at; };
    {
        const float h = sec_h - p.U(lines ? 8 : 4), y = glide(a.page_y, top + float(top_at) * sec_h, a.opened);
        const float slant = h * 0.3f;
        p.ribbon(mx - p.U(20) - slant / 2, y - p.U(lines ? 8 : 0), mx + rail_w, y - p.U(lines ? 8 : 0) + h, slant, 0.85f, 0.0f, p.U(10), p.U(8));
    }
    for (int k = 0; k < int(tops.size()); k++) {
        const int i = tops[size_t(k)];
        const float y = top + float(k) * sec_h - p.U(lines ? 8 : 0), h = sec_h - p.U(lines ? 8 : 4);
        const bool is = i == top_page, over = !asks && p.on(mx - p.U(20), y, mx + rail_w, y + h);
        const float mid = lines ? y + p.U(32) : y + h / 2;
        if (over && !is) p.across(mx - p.U(20), y, mx + rail_w, y + h, 0xFFFFFF, 0.08f, 0.0f);
        if (is) p.arrow(mx + p.U(8), mid, p.U(16), Pen::To::Right, POINTER, 0.95f);
        const std::string name = capitals(pages[size_t(i)]);
        float px = name_px;
        while (px > 20 && p.width(a.title, px, name) > rail_w - p.U(34)) px -= 1;
        p.text(a.title, px, name, mx + p.U(26), mid, 0, is ? Style{WHITE_TOP, WHITE_BOTTOM, INK, 2, 3} : Style{PAGE_DIM, PAGE_DIM, INK, 2});
        if (lines) p.text(a.prose, 17, about_page(pages[size_t(i)]), mx + p.U(28), y + p.U(65), 0, {is ? 0xDCD2BE : PAGE_FAINT, is ? 0xDCD2BE : PAGE_FAINT});
        if (over && click && i != menu_.page()) menu_.go_to(i), changed = true;
    }
    {
        const float y = top + float(tops.size()) * sec_h + p.U(20), h = p.U(60);
        const bool over = !asks && p.on(mx - p.U(20), y, mx + rail_w, y + h);
        if (over) p.ribbon(mx - p.U(20) - h * 0.15f, y, mx + rail_w, y + h, h * 0.3f, 0.85f, 0.0f, p.U(10), p.U(8));
        p.arrow(mx + p.U(20), y + h / 2, p.U(16), Pen::To::Left, over ? GOLD_BOTTOM : PAGE_DIM);
        p.text(a.title, 40, "BACK", mx + p.U(40), y + h / 2, 0, over ? Style{GOLD_TOP, GOLD_BOTTOM, EDGE, 2} : Style{PAGE_DIM, PAGE_DIM, INK, 2});
        if (over && click) close = true;
    }

    // The open page's rows, the settings' and those of a page of the game's own alike
    struct Cell {   // one of a control's keys or buttons
        int index;   // in the menu's settings
        std::string value;
        bool live = true;
    };
    struct Line {
        int index;   // in the menu's settings, or in the page's rows
        std::string group, label, value, about, idle;   // (idle: why it does nothing now, nico::Setting::idle)
        bool live = true, arrows = false, binds = false, opens = false;
        std::vector<Cell> cells;
        float bar = -1;   // 0..1: its value along a bar too (-1: none)
        const nico::Row* row = nullptr;
    };
    std::vector<Line> list;
    int chosen = -1;
    const bool own = menu_.own() >= 0;
    if (own) {
        int marks = 0;
        for (size_t i = 0; i < menu_.rows().size(); i++) {
            const nico::Row& r = menu_.rows()[i];
            Line l{int(i), r.group, capitals(r.label), capitals(r.value), r.hint};
            if (r.points) draw_mark(r, ++marks);   // (its label begins with its number)
            l.arrows = true, l.row = &r;
            if (int(i) == menu_.row()) chosen = int(list.size());
            list.push_back(std::move(l));
        }
    } else {
        for (const int i : menu_.listed()) {
            const nico::Setting& s = menu_.settings()[size_t(i)];
            const bool binds = s.kind == Kind::Key || s.kind == Kind::PadInput, is = i == menu_.chosen();
            const std::string value = is && menu_.listening() ? "PRESS IT..." : capitals(s.text());
            if (is) chosen = int(list.size()) - (binds && s.beside && !list.empty() ? 1 : 0);
            if (binds && s.beside && !list.empty()) {   // (on its control's row)
                list.back().cells.push_back({i, value, !s.fixed});
                if (is) list.back().value = value, list.back().about = s.about();
                continue;
            }
            Line l{i, s.section, capitals(s.label), value, s.about()};
            l.live = !s.fixed || !s.idle.empty(), l.binds = binds, l.opens = s.kind == Kind::Page || s.kind == Kind::Action, l.idle = s.idle;
            l.arrows = !s.fixed && !binds && !l.opens && l.idle.empty();
            if (binds) l.cells.push_back({i, value, !s.fixed});
            if (s.kind == Kind::Level && s.most > s.least) l.bar = float(s.value - s.least) / float(s.most - s.least);
            list.push_back(std::move(l));
        }
    }
    // (those that do not fit scroll, the chosen one always in sight; the first shown has its heading)
    const int count = int(list.size());
    const float row_h = p.U(46), head_h = p.U(38), head_gap = p.U(10);
    auto heads = [&](int i, int first) { return !list[size_t(i)].group.empty() && (i == first || list[size_t(i)].group != list[size_t(i) - 1].group); };
    auto height = [&](int i, int first) { return row_h + (heads(i, first) ? head_h + (i == first ? 0 : head_gap) : 0); };
    auto fits = [&](int from, int to) {
        float sum = 0;
        for (int i = from; i <= to; i++) sum += height(i, from);
        return sum <= bottom - top;
    };
    if (a.page_of != menu_.page()) a.page_of = menu_.page(), a.scroll = 0, a.opened = true;
    if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0 && !asks) a.scroll -= wheel > 0 ? 2 : -2, a.seen = chosen;
    a.scroll = std::clamp(a.scroll, 0, std::max(0, count - 1));
    if (chosen >= 0 && (chosen != a.seen || a.opened)) {   // (moved by the keys: gone to)
        a.scroll = std::min(a.scroll, chosen);
        while (a.scroll < chosen && !fits(a.scroll, chosen)) a.scroll++;
    }
    a.seen = chosen;
    while (a.scroll > 0 && fits(a.scroll - 1, count - 1)) a.scroll--;
    float y = top;
    int last = a.scroll - 1;
    std::vector<float> row_y(size_t(count), -1.0f);
    for (int i = a.scroll; i < count && y + height(i, a.scroll) <= bottom + 1; i++) {
        if (heads(i, a.scroll)) {
            if (i != a.scroll) y += head_gap;
            const std::string name = capitals(list[size_t(i)].group);
            const float w = p.text(a.medium, 20, name, rows_x0, y + p.U(20), 0, {GROUP, GROUP});
            p.fill(rows_x0 + w + p.U(14), y + p.U(20), rows_x1, y + p.U(20) + std::max(1.0f, p.U(1)), PAGE_LINE);
            y += head_h;
        }
        row_y[size_t(i)] = y, y += row_h, last = i;
    }
    if (chosen >= 0 && row_y[size_t(chosen)] >= 0) {
        const float ry = glide(a.row_y, row_y[size_t(chosen)], a.opened || a.row_y < top), slant = row_h * 0.4f;
        p.ribbon(rows_x0 - p.U(30) - slant / 2, ry, rows_x1 + p.U(18) - slant, ry + row_h, slant, 0.30f, 0.58f, p.U(6), p.U(5));
        p.arrow(rows_x0 - p.U(16), ry + row_h / 2, p.U(14), Pen::To::Right, POINTER, 0.95f);
    } else {
        a.row_y = -1;
    }
    size_t across = 0;   // the most keys a control has here: a column each
    for (const Line& l : list) across = std::max(across, l.cells.size());
    const Style gold{GOLD_TOP, GOLD_BOTTOM, EDGE, 2};
    const bool dragging = a.dragged >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!dragging) a.dragged = -1;
    // (the pointer chooses as it moves, so its arrows come before any click: still, the one the keys chose stays)
    const ImVec2 moved = ImGui::GetIO().MouseDelta;
    const bool points = (moved.x != 0 || moved.y != 0) && !dragging && !menu_.listening();
    for (int i = a.scroll; i <= last; i++) {
        const Line& l = list[size_t(i)];
        const float ry = row_y[size_t(i)], mid = ry + row_h / 2, right = rows_x1 - p.U(20);
        const bool is = i == chosen, over = !asks && p.on(rows_x0 - p.U(18), ry, rows_x1 + p.U(12), ry + row_h);
        if (over && !is && l.live) p.across(rows_x0 - p.U(18), ry, rows_x1, ry + row_h, 0xFFFFFF, 0.06f, 0.02f);
        if (over && points && !is && l.live) {
            if (own) menu_.choose_row(l.index);
            else menu_.choose(l.index);
            a.seen = i;
        }
        const bool acts = l.live && l.idle.empty();   // (greyed: it cannot be changed, or changes nothing now)
        const uint32_t tone = acts ? PAGE_TEXT : is ? ABOUT : l.live ? PAGE_DIM : PAGE_FAINT;
        p.text(a.row, 30, l.label, rows_x0, mid, 0, is && acts ? Style{WHITE_TOP, WHITE_BOTTOM, 0, 0, 2} : Style{tone, tone, 0, 0, acts ? 2.0f : 0.0f});
        if (!l.cells.empty()) {   // (its keys, each in a box; the chosen one's lit)
            const float cw = std::min(p.U(across > 2 ? 150 : 210), (right - rows_x0 - p.U(190)) / float(across));
            for (size_t c = 0; c < l.cells.size(); c++) {
                const Cell& cell = l.cells[c];
                const float x0 = right - cw * float(across - c) + p.U(10), x1 = x0 + cw - p.U(10), y0 = ry + p.U(5), y1 = ry + row_h - p.U(5);
                const bool at = cell.index == menu_.chosen(), listens = at && menu_.listening(), under = cell.live && !asks && p.on(x0, ry, x1, ry + row_h);
                p.fill(x0, y0, x1, y1, 0, at ? 0.65f : 0.4f);
                p.frame(x0, y0, x1, y1, std::max(1.0f, p.U(at ? 2 : 1)), listens ? HEARD : at || under ? GOLD_BOTTOM : PAGE_LINE);
                const bool none = cell.value == "NONE";
                const uint32_t ink_of = listens ? HEARD : !cell.live || none ? PAGE_FAINT : VALUE;
                float px = 26;
                while (px > 14 && p.width(a.row, px, cell.value) > x1 - x0 - p.U(12)) px -= 1;
                p.text(a.row, px, cell.value, (x0 + x1) / 2, mid, 1, at && !listens ? gold : Style{ink_of, ink_of});
                if (under && points && !at) menu_.choose(cell.index), a.seen = i;
                if (under && click) menu_.choose(cell.index), menu_.key(Key::Accept), a.seen = i, changed = true;
            }
            if (over && click && l.live && !changed) menu_.choose(l.index), a.seen = i, changed = true;
            continue;
        }
        float value_px = 30, value_right = l.opens ? right - p.U(26) : right;
        if (l.row && (l.row->meter != nico::Row::Meter::None || l.row->fill >= 0)) {   // (what its control reads now, at the end)
            const nico::Row& r = *l.row;
            const float w = p.U(120), x0 = right - w, t = p.U(5);
            const float v = std::clamp(r.meter == nico::Row::Meter::None ? r.fill : r.live, -1.0f, 1.0f);
            const uint32_t lit = r.meter != nico::Row::Meter::None && std::fabs(v) > 0.02f ? HEARD : ACCENT;
            p.fill(x0, mid - t, right, mid + t, TROUGH);
            if (r.meter == nico::Row::Meter::Turn) p.fill(x0 + w / 2 + std::min(0.0f, v) * w / 2, mid - t, x0 + w / 2 + std::max(0.0f, v) * w / 2, mid + t, lit);
            else p.fill(x0, mid - t, x0 + std::max(0.0f, v) * w, mid + t, lit);
            value_right = x0 - p.U(40);
        }
        const float most = value_right - rows_x0 - p.width(a.row, 30, l.label) - p.U(70);
        while (value_px > 18 && p.width(a.row, value_px, l.value) > most) value_px -= 1;
        const uint32_t vc = acts ? VALUE : tone;
        const Style vs = is && acts ? gold : Style{vc, vc, 0, 0, acts ? 2.0f : 0.0f};
        const float value_w = p.text(a.row, value_px, l.value, value_right, mid, 2, vs);
        float value_x0 = value_right - value_w;
        if (l.bar >= 0) {
            const float bx1 = value_right - p.width(a.row, 30, "200%") - p.U(18), bx0 = bx1 - p.U(wide ? 230 : 150), t = p.U(6);
            p.fill(bx0 - 1, mid - t - 1, bx1 + 1, mid + t + 1, 0, 0.8f);
            p.fill(bx0, mid - t, bx1, mid + t, TROUGH);
            p.fill(bx0, mid - t, bx0 + (bx1 - bx0) * l.bar, mid + t, is ? ACCENT_LIT : ACCENT);
            p.fill(bx0, mid - t, bx0 + (bx1 - bx0) * l.bar, mid - t / 2, BLADE, 0.35f);
            value_x0 = bx0;
            const nico::Setting& s = menu_.settings()[size_t(l.index)];
            if (acts && click && p.on(bx0 - p.U(6), ry, bx1 + p.U(6), ry + row_h)) a.dragged = l.index;
            if (a.dragged == l.index) {
                const int step = std::max(1, s.step);
                const float part = std::clamp((ImGui::GetIO().MousePos.x - p.x - bx0) / (bx1 - bx0), 0.0f, 1.0f);
                const int v = std::clamp(s.least + int(part * float(s.most - s.least) / float(step) + 0.5f) * step, s.least, s.most);
                if (v != s.value) menu_.set(l.index, v), changed = true;
                else if (!is) menu_.choose(l.index), changed = true;
                a.seen = i;
                continue;
            }
        }
        if (l.opens) p.arrow(right - p.U(6), mid, p.U(14), Pen::To::Right, is ? GOLD_BOTTOM : VALUE);
        if (is && l.arrows) {
            p.arrow(value_x0 - p.U(20), mid, p.U(14), Pen::To::Left, GOLD_BOTTOM);
            p.arrow(value_right + p.U(13), mid, p.U(14), Pen::To::Right, GOLD_BOTTOM);
        }
        if (over && click && l.live && a.dragged < 0) {
            // A click opens the list of all it may be, but for the arrows beside
            // the chosen one's value: one back, one on. A row with no list (the
            // game's own page, a level of many steps): on its value, one on
            const bool on_value = p.on(value_x0 - p.U(40), ry, value_right + p.U(30), ry + row_h);
            const int arrow = !is || !l.arrows ? 0 : p.on(value_x0 - p.U(40), ry, value_x0 - p.U(4), ry + row_h) ? -1 : p.on(value_right + p.U(3), ry, value_right + p.U(30), ry + row_h) ? 1 : 0;
            if (own) menu_.choose_row(l.index);
            else menu_.choose(l.index);
            a.seen = i, changed = true;
            if (l.opens) menu_.key(Key::Accept);
            else if (arrow) menu_.key(arrow < 0 ? Key::Left : Key::Right);
            else if (!menu_.open_list() && on_value && l.bar < 0) menu_.key(own ? Key::Accept : Key::Right);
        }
    }
    if (a.scroll > 0) p.arrow(rows_x1 + p.U(30), top + p.U(14), p.U(18), Pen::To::Up, GOLD_BOTTOM);
    if (last < count - 1) p.arrow(rows_x1 + p.U(30), bottom - p.U(14), p.U(18), Pen::To::Down, GOLD_BOTTOM);
    if (count == 0) p.text(a.medium, 26, "Nothing to set on this page", rows_x0, top + p.U(24), 0, {PAGE_DIM, PAGE_DIM});
    a.opened = false;

    // The panel: what the chosen one is and does (nothing to choose: the page)
    {
        const float x1 = p.w - mx, y0 = top - p.U(8), pad = p.U(wide ? 36 : 26), x = panel_x0 + pad, inner = x1 - pad - x;
        p.fill(panel_x0, y0, x1, bottom, PANEL, over_game ? 0.95f : 0.62f);
        p.frame(panel_x0, y0, x1, bottom, std::max(1.0f, p.U(1)), PAGE_LINE);
        p.fill(panel_x0, y0, x1, y0 + std::max(2.0f, p.U(4)), ACCENT);
        const Line* l = chosen >= 0 ? &list[size_t(chosen)] : nullptr;
        float py = top + p.U(36);
        p.text(a.medium, 20, capitals(l && !l->group.empty() && l->group.size() < 40 ? l->group : page), x, py, 0, {GROUP, GROUP});
        const std::string name = l ? l->label : capitals(page);
        float px = 60;
        while (px > 30 && p.width(a.title, px, name) > inner) px -= 2;
        py += p.U(24 + px * 0.6f);
        p.text(a.title, px, name, x, py, 0, {WHITE_TOP, WHITE_BOTTOM, INK, 2, 3});
        py += p.U(px * 0.5f + 34);
        if (l && !l->value.empty()) {
            float vpx = 34;
            while (vpx > 18 && p.width(a.row, vpx, l->value) > inner) vpx -= 1;
            p.text(a.row, vpx, l->value, x, py, 0, l->idle.empty() ? gold : Style{PAGE_DIM, PAGE_DIM});
            py += p.U(40);
        }
        p.fill(x, py, x1 - pad, py + std::max(1.0f, p.U(1)), PAGE_LINE);
        py += p.U(38);
        std::string about = l ? l->about : std::string(about_page(page));
        if (about.empty() && l && l->binds) about = "Choose it, then press the button it is to have";
        auto say = [&](const std::string& what, uint32_t ink) {
            for (const std::string& line : p.wrap(a.prose, 24, what, inner)) {
                if (py > bottom - p.U(20)) break;
                p.text(a.prose, 24, line, x, py, 0, {ink, ink});
                py += p.U(34);
            }
        };
        if (l && !l->idle.empty()) say(l->idle, GROUP), py += p.U(14);   // (why it is greyed, first)
        if (!l || about != l->idle) say(about, ABOUT);
    }

    if (listing) changed |= draw_front_list(p, dt);
    else a.list_t = 0;

    // The keys along the bottom, or what was just said
    p.fill(0, p.h - p.U(76), p.w, p.h, 0, 0.5f);
    p.fill(0, p.h - p.U(76), p.w, p.h - p.U(76) + std::max(1.0f, p.U(1)), PAGE_LINE);
    const float foot = p.h - p.U(38);
    const bool binds = chosen >= 0 && list[size_t(chosen)].binds, opens = chosen >= 0 && list[size_t(chosen)].opens, pad = menu_.by_pad();
    const bool several = binds && list[size_t(chosen)].cells.size() > 1;
    if (!menu_.note().empty()) {
        p.text(a.medium, 24, menu_.note(), mx, foot, 0, {WARN, WARN});
    } else if (menu_.listening()) {
        p.text(a.medium, 24, pad ? "Press the button it is to have" : "Press the key or the button it is to have.   Esc: it keeps what it had", mx, foot, 0, {HEARD, HEARD});
    } else if (menu_.listing()) {
        using nico::Pad;
        float x = front_prompt(p, mx, foot, {Pad::Up}, "UP / DOWN", "SELECT", pad);
        x = front_prompt(p, x, foot, {Pad::South}, "ENTER", "CHOOSE", pad);
        front_prompt(p, x, foot, {Pad::East}, "ESC", "CANCEL", pad);
    } else {
        using nico::Pad;
        float x = front_prompt(p, mx, foot, {Pad::Up}, "UP / DOWN", pad && !binds && !opens ? "SELECT / CHANGE" : "SELECT", pad);
        if (several && !pad) x = front_prompt(p, x, foot, {}, "LEFT / RIGHT", "ITS OTHER KEY", pad);
        if (binds) x = front_prompt(p, x, foot, {Pad::South}, "ENTER", "CHANGE", pad);
        else if (opens) x = front_prompt(p, x, foot, {Pad::South}, "ENTER", "OPEN", pad);
        else if (!pad && chosen >= 0) x = front_prompt(p, x, foot, {}, "LEFT / RIGHT", "CHANGE", pad);
        if (!own && !binds && !opens && chosen >= 0) x = front_prompt(p, x, foot, {Pad::South}, "ENTER", "LIST", pad);
        x = front_prompt(p, x, foot, {Pad::LeftShoulder, Pad::RightShoulder}, "Q / E", "SECTION", pad);
        const bool keys = binds && menu_.settings()[size_t(menu_.chosen())].kind == Kind::Key;
        if (own || binds) x = front_prompt(p, x, foot, {Pad::West}, "DEL", own || keys ? "NONE" : "AS AT FIRST", pad);
        if (!own && chosen >= 0) x = front_prompt(p, x, foot, {Pad::North}, "R", keys ? "NONE AT ALL" : "RESET TO DEFAULTS", pad);
        front_prompt(p, x, foot, {Pad::East}, "ESC", "BACK", pad);
    }
    if (menu_.prompt().on) changed |= draw_front_prompt(p);
    if (close) {   // (as Esc: a page opened from another goes back to it)
        if (menu_.listening()) menu_.key(Key::Back);
        menu_.key(Key::Back);
        changed = true;
    }
    if (changed) menu_done();
}

// Every value the chosen setting may have, on a card over the darkened page
// (as The Lost World's) that unfolds up and down from the middle: the one in
// use marked. A click takes one; anywhere else it closes the list
bool Viewer::draw_front_list(const Pen& p, float dt) {
    using Key = nico::Menu::Key;
    FrontArt& a = art_;
    const std::vector<nico::Menu::Value>& values = menu_.values();
    const nico::Setting& s = menu_.settings()[size_t(menu_.chosen())];
    const int n = int(values.size());
    const float foot = p.h - p.U(76);   // (the keys' line stays in sight under it)
    const float half = std::min(p.U(360), p.w / 2 - p.U(16)), row = p.U(50), head = p.U(130), tail = p.U(44), cx = p.w / 2;
    const int shown = std::clamp(int((foot - p.U(32) - head - tail) / row), 1, n);
    const float card_h = head + float(shown) * row + tail, y0 = std::max(p.U(16), (foot - card_h) / 2), y1 = y0 + card_h, x0 = cx - half, x1 = cx + half;
    a.list_t = std::min(1.0f, a.list_t + dt / 0.14f);
    const float in = 1 - (1 - a.list_t) * (1 - a.list_t), open = std::max(0.08f, in) * card_h / 2, mid_y = (y0 + y1) / 2;
    p.fill(0, 0, p.w, p.h, 0, 0.62f * in);
    p.fill(x0, mid_y - open, x1, mid_y + open, PANEL, 0.97f);
    p.draw->PushClipRect(p.at(x0, mid_y - open), p.at(x1, mid_y + open), true);
    const std::string title = capitals(s.label);
    float title_px = 60;
    while (title_px > 30 && p.width(a.title, title_px, title) > 2 * half - p.U(60)) title_px -= 2;
    p.text(a.title, title_px, title, cx, y0 + p.U(62), 1, {GOLD_TOP, GOLD_BOTTOM, EDGE, 3, 4});

    bool changed = false;
    const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const ImVec2 moved = ImGui::GetIO().MouseDelta;
    if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0) {
        const int to = menu_.value_at() + (wheel > 0 ? -1 : 1);
        if (to >= 0 && to < n) menu_.key(wheel > 0 ? Key::Up : Key::Down);
    }
    int at = menu_.value_at();
    a.list_top = std::clamp(a.list_top, std::max(0, at - shown + 1), at);   // (the one it is on always in sight)
    a.list_top = std::min(a.list_top, n - shown);
    int took = -1;
    const float first = y0 + head;
    for (int k = 0; k < shown; k++) {
        const int i = a.list_top + k;
        const float y = first + float(k) * row, mid = y + row / 2;
        const bool under = p.on(x0, y, x1, y + row), in_use = values[size_t(i)].value == s.value;
        if (under && (moved.x != 0 || moved.y != 0) && i != at) {   // (the pointer moved onto it)
            while (menu_.value_at() != i) menu_.key(i > menu_.value_at() ? Key::Down : Key::Up);
            at = i;
        }
        if (under && click) took = i;
        const bool is = i == at;
        if (is) {
            const float slant = row * 0.4f;
            p.ribbon(x0 + p.U(26), y + p.U(2), x1 - p.U(26) - slant, y + row - p.U(2), slant, 0.45f, 0.75f, p.U(6), p.U(5));
            p.arrow(x0 + p.U(50), mid, p.U(14), Pen::To::Right, POINTER, 0.95f);
        }
        const float mark = in_use ? p.width(a.medium, 22, "IN USE") + p.U(24) : 0;
        const std::string name = capitals(values[size_t(i)].text);
        float px = 32;
        while (px > 16 && p.width(a.row, px, name) > 2 * half - p.U(68 + 66) - mark) px -= 1;
        p.text(a.row, px, name, x0 + p.U(68), mid, 0, is ? Style{GOLD_TOP, GOLD_BOTTOM, EDGE, 2} : Style{PAGE_TEXT, PAGE_TEXT, 0, 0, 2});
        if (in_use) p.text(a.medium, 22, "IN USE", x1 - p.U(66), mid, 2, is ? Style{WHITE_TOP, WHITE_BOTTOM, 0, 0, 2} : Style{GROUP, GROUP});
    }
    if (a.list_top > 0) p.arrow(cx, first - p.U(16), p.U(18), Pen::To::Up, GOLD_BOTTOM);
    if (a.list_top + shown < n) p.arrow(cx, first + float(shown) * row + p.U(18), p.U(18), Pen::To::Down, GOLD_BOTTOM);
    p.draw->PopClipRect();
    p.frame(x0, mid_y - open, x1, mid_y + open, std::max(1.0f, p.U(2)), AMBER, 0.9f);
    if (took >= 0) menu_.take_value(took), changed = true;
    else if (click && !p.on(x0, y0, x1, y1)) menu_.take_value(-1), changed = true;
    return changed;
}

// The game's window over its page (a step of a device's setup...): what to
// do, how far it got, and what may be answered
bool Viewer::draw_front_prompt(const Pen& p) {
    using Key = nico::Menu::Key;
    const FrontArt& a = art_;
    const nico::Prompt& q = menu_.prompt();
    p.fill(0, 0, p.w, p.h, 0, 0.62f);
    const float w = p.U(900), x0 = (p.w - w) / 2, x = x0 + p.U(44), inner = w - p.U(88);
    std::vector<std::string> lines = p.wrap(a.prose, 26, q.action, inner);
    for (const std::string& l : q.lines) lines.push_back(l);
    for (const std::string* l : {&q.moving, &q.done, &q.note, &q.hint})
        if (!l->empty())
            for (std::string& part : p.wrap(a.prose, 26, *l, inner)) lines.push_back(std::move(part));
    const float h = p.U(250) + float(lines.size()) * p.U(36), y0 = (p.h - h) / 2;
    p.fill(x0, y0, x0 + w, y0 + h, PANEL, 0.97f);
    p.frame(x0, y0, x0 + w, y0 + h, std::max(1.0f, p.U(2)), AMBER, 0.9f);
    p.text(a.medium, 20, capitals(q.kicker) + (q.steps > 0 ? strf("   %d / %d", q.step, q.steps) : std::string()), x, y0 + p.U(40), 0, {GROUP, GROUP});
    p.text(a.title, 54, q.title, x, y0 + p.U(90), 0, {GOLD_TOP, GOLD_BOTTOM, EDGE, 3, 4});
    float y = y0 + p.U(148);
    for (const std::string& l : lines) p.text(a.prose, 26, l, x, y, 0, {ABOUT, ABOUT}), y += p.U(36);
    if (const float done = q.time_left >= 0 ? q.time_left : q.progress; done > 0) {
        p.fill(x, y, x + inner, y + p.U(8), TROUGH);
        p.fill(x, y, x + inner * std::clamp(done, 0.0f, 1.0f), y + p.U(8), q.time_left >= 0 ? ACCENT : HEARD);
    }
    bool changed = false;
    float bx = x;
    const float by = y0 + h - p.U(48);
    const bool stop = q.choices.empty();   // (nothing to answer: a way out all the same, as Esc)
    for (int i = 0; i < std::max(1, int(q.choices.size())); i++) {
        const bool is = !stop && i == menu_.choice();
        const std::string name = stop ? "STOP" : capitals(q.choices[size_t(i)]);
        const float bw = p.width(a.row, 26, name) + p.U(48);
        p.fill(bx, by - p.U(24), bx + bw, by + p.U(24), is ? ACCENT : TROUGH);
        p.text(a.row, 26, name, bx + bw / 2, by, 1, is ? Style{0x1C0A00, 0x1C0A00} : Style{PAGE_TEXT, PAGE_TEXT});
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && p.on(bx, by - p.U(24), bx + bw, by + p.U(24)) && !changed) {
            if (!stop)
                for (size_t n = 0; n < q.choices.size() && menu_.choice() != i; n++) menu_.key(Key::Right);
            menu_.key(stop ? Key::Back : Key::Accept);
            changed = true;
        }
        bx += bw + p.U(16);
    }
    return changed;
}
