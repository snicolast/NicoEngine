// What the texture, 2D, backdrop and text packs share: RGBA8 pictures, PNG
// files read and written through Windows Imaging Component (rows top to
// bottom, 4 bytes per pixel) and the listing of a pack folder.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "nico_frame.h"

// A picture loaded by a pack, to be uploaded by the renderer into its slot:
// the frame's own kind (nico_frame.h)
using RgbaImage = nico::Image;

bool png_load(const std::string& path, int& w, int& h, std::vector<uint8_t>& rgba);
bool png_save(const std::string& path, int w, int h, const uint8_t* rgba);
// The same with pixels as 0xAARRGGBB words (BGRA bytes): what a game's 2D
// layers and its menus draw. image_load_bgra reads any format Windows can
bool image_load_bgra(const std::wstring& path, int& w, int& h, std::vector<uint32_t>& px);
bool png_save_bgra(const std::string& path, int w, int h, const uint32_t* px);
// A picture file held in memory (one kept inside the program), the same way
bool image_decode_bgra(const void* data, size_t size, int& w, int& h, std::vector<uint32_t>& px);
// 32-bit top-down BMP of BGRA pixels (screenshots)
bool bmp_save(const std::string& path, int w, int h, const void* bgra);

// Names (without the directory) of the files in dir that match pattern ("*.png")
std::vector<std::string> list_files(const std::string& dir, const char* pattern);
// Hashes of the <16 hex digits>.png files in dir, added to out
void list_hashes(const std::string& dir, std::unordered_set<uint64_t>& out);
