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

#include <string>

#include "vk_presenter.h"

class Editor {
public:
    // `settings`: the file where the panels' places and sizes are kept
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

private:
    bool ok_ = false, started_ = false, drawn_ = false;
    std::string settings_;   // (ImGui keeps a pointer to it)
};
