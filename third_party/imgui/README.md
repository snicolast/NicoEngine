# Dear ImGui

The editor's interface toolkit (viewer/editor.*), by Omar Cornut and its
contributors, under the MIT license (LICENSE.txt).

Version 1.92.4, its docking branch (tag `v1.92.4-docking`,
https://github.com/ocornut/imgui), unchanged: the library's own files and the
two back ends the viewer uses (`backends/imgui_impl_win32.*`,
`backends/imgui_impl_vulkan.*`) and its loader of fonts through FreeType
(`misc/freetype/imgui_freetype.*`). Kept here so that a build downloads
nothing of it. To update it, copy the same files from a newer tag of the
docking branch.

FreeType itself is not kept here: the build downloads its source (2.13.3)
once and checks it against its SHA-256 (`NICO_FREETYPE` in the engine's
CMakeLists.txt; off, ImGui's built-in rasteriser draws the letters, soft).
It is used under the FreeType License: portions of this software are
copyright (c) 2024 The FreeType Project (www.freetype.org). All rights
reserved.
