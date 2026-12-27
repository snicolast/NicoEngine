// The editor's interface (roadmap milestone 4): Dear ImGui over the frame, in
// the viewer's window, drawn after everything else with its Vulkan back end
// and fed the window's messages by its Win32 one. What the panels show is
// the viewer's (viewer_main.cpp, Viewer::draw_editor); this is the toolkit's
// start, its frame and its drawing.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "imgui.h"
#include "vk_presenter.h"

struct ImTextureData;

class Editor {
public:
    // `settings`: the file where the panels' places and sizes are kept. "": a
    // game's own program, with no panels: nothing is kept and nothing leaves the window
    bool init(VkPresenter& presenter, const std::string& settings);
    void shutdown();
    bool ok() const { return ok_; }

    // Every message of the window, first: true when the editor takes it (a
    // click or the wheel over a panel, a key while a field is being typed in),
    // so the viewer does not see it as well
    bool message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    // The pointer is over a panel (or dragging one of its controls): the
    // camera's own drags do not start
    bool wants_mouse() const;
    // A field is being typed in: the keys are not the viewer's
    bool wants_keyboard() const;

    // A new frame of the panels, with text `font_px` tall; the panels are
    // made between this and end()
    void begin(float font_px);
    void end();
    // Over the picture: within the presenter's frame, last
    void record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent);

    // The letters besides the plain ones: heavier (headings, names) and all
    // as wide (ids, numbers). nullptr where there is none: the plain ones
    ImFont* bold() const { return bold_[shown_]; }
    ImFont* mono() const { return mono_; }

    // The typeface of the plain and the heavier letters: Inter, which the
    // program keeps inside itself (third_party/inter), or Windows' own
    // (Segoe UI). Taken with the next frame
    enum Font { Inter, Windows, FONTS };
    void set_font(int font) { font_ = font; }

    // How the letters are fitted to the screen's pixels (FreeType's hinting):
    // Soft not at all, the font's own shapes (as the program comes); Natural
    // in height only, their spacing the font's; Sharp both ways, the stems
    // on whole pixels, which sets them a little wider. Taken with the next
    // frame. text_looks() false: built without FreeType, ImGui's own
    // rasteriser draws them and there is the one look, soft
    enum Text { Sharp, Natural, Soft, TEXTS };
    static bool text_looks();
    void set_text(int look) { text_ = look; }

    // A picture for the panels (ImGui::Image), from `w` x `h` pixels of
    // red, green, blue and alpha; the graphics card gets it when it is first
    // drawn. It is kept until drop_pictures
    ImTextureRef picture(const uint8_t* rgba, int w, int h);
    // Every picture made so far, no longer drawn: let go of from the next
    // frame on, once the card is done with them
    void drop_pictures();
    // One kept apart from drop_pictures (the guns' own sights): until
    // drop_picture of it
    ImTextureRef kept_picture(const uint8_t* rgba, int w, int h);
    void drop_picture(ImTextureRef picture);
    // Other pixels for one of them, as many as it was made with (a video's next picture)
    void change_picture(ImTextureRef picture, const uint8_t* rgba);

    // The colours of the editor, for what the panels draw themselves
    struct Colors {
        ImU32 accent, accent_ink, select, text, dim, mid, field, panel, bar, line, raised, raised_hover;
    };
    static const Colors& colors();

private:
    void theme();

    bool ok_ = false, started_ = false, drawn_ = false;
    std::string settings_;   // (ImGui keeps a pointer to it)
    ImFont* plain_[FONTS] = {};
    ImFont* bold_[FONTS] = {};
    ImFont* mono_ = nullptr;
    // (every font loaded; hinted: it has its own instructions to fit its
    // letters to the pixels both ways, as Windows' TrueType fonts do)
    struct Face {
        ImFont* font;
        bool hinted;
    };
    std::vector<Face> faces_;
    int text_ = Soft, text_shown_ = Soft;
    int font_ = Inter, shown_ = Inter;
    int image_count_ = 2;
    // The pictures: in use, let go of (from the next frame on) and waiting
    // for the back end to take them off the card
    std::vector<ImTextureData*> pictures_, dropped_, dying_, kept_;
};
