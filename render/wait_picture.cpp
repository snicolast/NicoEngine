#include "wait_picture.h"

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "image_io.h"

extern const unsigned char nico_logo_png[];   // logo_png.cpp
extern const unsigned nico_logo_png_size;
#endif

namespace nico {

namespace {

const uint32_t GROUND = 0xFF0E0F12, TEXT = 0xFFC9CDD6, TRACK = 0xFF24272E, BAR = 0xFF0063F7;   // (the bar in the mark's blue)

// c over the pixel, a of it (0 to 255)
void blend(uint32_t& px, uint32_t c, uint32_t a) {
    uint32_t out = 0xFF000000;
    for (int shift = 0; shift < 24; shift += 8) {
        uint32_t under = (px >> shift) & 255, over = (c >> shift) & 255;
        out |= ((over * a + under * (255 - a) + 127) / 255) << shift;
    }
    px = out;
}

}  // namespace

// The text's letters are a 36th of the window's height, and its strip twice that
int wait_text_rows(int h) { return 2 * std::max(13, h / 36); }

std::vector<uint32_t> wait_compose(int w, int h, const uint32_t* mark, int mark_w, int mark_h, const uint8_t* text,
                                   int text_w, float done) {
    std::vector<uint32_t> px(size_t(std::max(w, 0)) * size_t(std::max(h, 0)), GROUND);
    if (w <= 0 || h <= 0) return px;
    // The mark a quarter of the window's height (never larger than twice its
    // own size, nor wider than half the window), a little above the middle
    int mh = 0, mw = 0;
    if (mark && mark_w > 0 && mark_h > 0) {
        mh = std::min({h / 4, mark_h * 2, (w / 2) * mark_h / mark_w});
        mw = mh * mark_w / mark_h;
    }
    int rows = wait_text_rows(h);
    int top = std::max(0, h * 46 / 100 - mh / 2);
    if (mw > 0 && mh > 0) {
        int left = (w - mw) / 2;
        // Each pixel the average of the mark's texels under it (2x2 points of
        // it, each between four texels): a mark made smaller keeps its edges
        float sx = float(mark_w) / mw, sy = float(mark_h) / mh;
        auto texel = [&](int x, int y, float out[4]) {
            uint32_t t = mark[size_t(std::clamp(y, 0, mark_h - 1)) * mark_w + std::clamp(x, 0, mark_w - 1)];
            float a = float(t >> 24) / 255.0f;
            out[0] = float((t >> 16) & 255) * a, out[1] = float((t >> 8) & 255) * a, out[2] = float(t & 255) * a, out[3] = a;
        };
        for (int y = 0; y < mh && top + y < h; y++)
            for (int x = 0; x < mw; x++) {
                float sum[4] = {0, 0, 0, 0};
                for (int j = 0; j < 2; j++)
                    for (int i = 0; i < 2; i++) {
                        float u = (x + 0.25f + 0.5f * i) * sx - 0.5f, v = (y + 0.25f + 0.5f * j) * sy - 0.5f;
                        int x0 = int(std::floor(u)), y0 = int(std::floor(v));
                        float fu = u - x0, fv = v - y0, t[4][4];
                        texel(x0, y0, t[0]), texel(x0 + 1, y0, t[1]), texel(x0, y0 + 1, t[2]), texel(x0 + 1, y0 + 1, t[3]);
                        for (int k = 0; k < 4; k++)
                            sum[k] += 0.25f * ((t[0][k] * (1 - fu) + t[1][k] * fu) * (1 - fv) + (t[2][k] * (1 - fu) + t[3][k] * fu) * fv);
                    }
                if (sum[3] <= 0.0f) continue;
                // (colour times alpha so far: the colour alone again)
                uint32_t c = uint32_t(std::clamp(sum[0] / sum[3], 0.0f, 255.0f) + 0.5f) << 16 |
                             uint32_t(std::clamp(sum[1] / sum[3], 0.0f, 255.0f) + 0.5f) << 8 |
                             uint32_t(std::clamp(sum[2] / sum[3], 0.0f, 255.0f) + 0.5f);
                blend(px[size_t(top + y) * w + left + x], c, uint32_t(std::clamp(sum[3], 0.0f, 1.0f) * 255.0f + 0.5f));
            }
    }
    // The text's strip under the mark, centred
    int text_top = top + mh + std::max(mh / 5, 8);
    if (text && text_w > 0) {
        int left = (w - text_w) / 2;
        for (int y = 0; y < rows && text_top + y < h; y++)
            for (int x = std::max(0, -left); x < text_w && left + x < w; x++)
                if (uint8_t a = text[size_t(y) * text_w + x]) blend(px[size_t(text_top + y) * w + left + x], TEXT, a);
    }
    // The bar under it: thin, a third of the window wide at most
    if (done >= 0.0f) {
        int bar_w = std::clamp(mw * 2, 160, std::max(160, w / 3)), bar_h = std::max(2, h / 300);
        bar_w = std::min(bar_w, w);
        int left = (w - bar_w) / 2, bar_top = text_top + rows + std::max(rows / 4, 4);
        int filled = int(std::clamp(done, 0.0f, 1.0f) * bar_w + 0.5f);
        for (int y = bar_top; y < bar_top + bar_h && y < h; y++)
            for (int x = 0; x < bar_w; x++) px[size_t(y) * w + left + x] = x < filled ? BAR : TRACK;
    }
    return px;
}

#ifdef _WIN32
std::vector<uint32_t> wait_picture(int w, int h, const char* line, float done) {
    // The mark, read once
    static int mark_w = 0, mark_h = 0;
    static const std::vector<uint32_t> mark = [] {
        std::vector<uint32_t> px;
        if (!image_decode_bgra(nico_logo_png, nico_logo_png_size, mark_w, mark_h, px)) px.clear(), mark_w = mark_h = 0;
        return px;
    }();
    // The text, drawn by Windows white on black in a strip of its own: how
    // white each pixel came out is how much of it the letters cover
    std::vector<uint8_t> text;
    int rows = wait_text_rows(h), text_w = std::max(w, 0);
    if (line && *line && text_w > 0) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = text_w;
        bi.bmiHeader.biHeight = -rows;   // (rows top to bottom)
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bitmap = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (bitmap && bits) {
            HFONT font = CreateFontA(-(rows / 2), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                     CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
            HGDIOBJ old_bitmap = SelectObject(dc, bitmap), old_font = font ? SelectObject(dc, font) : nullptr;
            std::fill_n(static_cast<uint32_t*>(bits), size_t(text_w) * rows, 0u);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(255, 255, 255));
            RECT r{0, 0, text_w, rows};
            DrawTextA(dc, line, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            GdiFlush();
            text.resize(size_t(text_w) * rows);
            const uint32_t* drawn = static_cast<const uint32_t*>(bits);
            for (size_t i = 0; i < text.size(); i++) text[i] = uint8_t((drawn[i] >> 8) & 255);
            if (old_font) SelectObject(dc, old_font);
            SelectObject(dc, old_bitmap);
            if (font) DeleteObject(font);
        }
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
    return wait_compose(w, h, mark.empty() ? nullptr : mark.data(), mark_w, mark_h, text.empty() ? nullptr : text.data(),
                        text_w, done);
}
#endif

}  // namespace nico
