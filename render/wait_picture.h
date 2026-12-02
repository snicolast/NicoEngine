// The picture a program shows in its window while it has nothing of its own
// to show yet: start-up, and the pipelines being compiled the first time
// (VkPresenter::show_wait). A dark ground, the engine's mark in the middle
// and, under it, a line of text and a bar that fills up.
//
// The mark is render/logo.png, kept inside the program as logo_png.cpp. After
// changing the picture, from the repository's folder:
//   cmake -DIN=render/logo.png -DOUT=render/logo_png.cpp -DNAME=nico_logo_png -P cmake/embed.cmake
#pragma once
#include <cstdint>
#include <vector>

namespace nico {

// w x h pixels as 0xAARRGGBB words, rows top to bottom. line: the text under
// the mark (null or empty: none). done: how much of the bar is filled, 0 to 1
// (negative: no bar)
std::vector<uint32_t> wait_picture(int w, int h, const char* line, float done);

// The same from its parts (wait_picture reads the mark and draws the text
// with Windows; the tests give their own): the mark's pixels as 0xAARRGGBB
// with an alpha of their own, and the text as how much of each pixel it
// covers, in a strip text_w wide and wait_text_rows(h) high that is laid
// centred under the mark. Either may be null
int wait_text_rows(int h);
std::vector<uint32_t> wait_compose(int w, int h, const uint32_t* mark, int mark_w, int mark_h, const uint8_t* text,
                                   int text_w, float done);

}  // namespace nico
