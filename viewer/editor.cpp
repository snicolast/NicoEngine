#include "editor.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <dwmapi.h>

#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "imgui_impl_win32.h"
#include "imgui_internal.h"
#ifdef IMGUI_ENABLE_FREETYPE
#include "misc/freetype/imgui_freetype.h"
#endif

// Inter, as the build keeps it in the program (cmake/embed.cmake)
extern const unsigned char nico_inter_regular[], nico_inter_semibold[];
extern const unsigned nico_inter_regular_size, nico_inter_semibold_size;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

namespace {

// A window of ImGui's own (a panel taken out of the main one) gets its
// Vulkan surface here: the Win32 back end leaves it to the program
int create_surface(ImGuiViewport* vp, ImU64 instance, const void* allocator, ImU64* out) {
    VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hinstance = GetModuleHandleW(nullptr);
    ci.hwnd = static_cast<HWND>(vp->PlatformHandleRaw ? vp->PlatformHandleRaw : vp->PlatformHandle);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    const VkResult r = vkCreateWin32SurfaceKHR(reinterpret_cast<VkInstance>(instance), &ci,
                                               static_cast<const VkAllocationCallbacks*>(allocator), &surface);
    *out = reinterpret_cast<ImU64>(surface);
    return int(r);
}

void check(VkResult result) {
    if (result != VK_SUCCESS) printf("The editor's drawing: Vulkan error %d\n", int(result));
}

constexpr ImU32 rgb(uint32_t hex, uint32_t alpha = 255) {
    return IM_COL32((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF, alpha);
}
ImVec4 color(uint32_t hex, float alpha = 1.0f) {
    return {float((hex >> 16) & 0xFF) / 255.0f, float((hex >> 8) & 0xFF) / 255.0f, float(hex & 0xFF) / 255.0f, alpha};
}

// What the font loader is told for a look of the letters (Editor::Text).
// `hinted`: the font has its own instructions for both ways (TrueType)
unsigned text_flags(int look, bool hinted) {
#ifdef IMGUI_ENABLE_FREETYPE
    // (Sharp: the stems moved onto whole pixels too. A font with its own
    // instructions does that when asked as for letters of one colour, still
    // drawn with smooth edges; one without them, Inter, is fitted by
    // FreeType itself. Natural: what the font has for it, heights only)
    if (look == Editor::Sharp) return hinted ? ImGuiFreeTypeLoaderFlags_MonoHinting : ImGuiFreeTypeLoaderFlags_ForceAutoHint;
    if (look == Editor::Soft) return ImGuiFreeTypeLoaderFlags_NoHinting;
#endif
    (void)look, (void)hinted;
    return 0;
}

// A font of Windows' own, when it is there
ImFont* windows_font(const char* file, unsigned flags) {
    char windows[MAX_PATH] = {};
    if (GetWindowsDirectoryA(windows, MAX_PATH) == 0) return nullptr;
    const std::string path = std::string(windows) + "\\Fonts\\" + file;
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
    ImFontConfig cfg;
    cfg.FontLoaderFlags = flags;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 16.0f, &cfg);
}

// A font the program keeps inside itself
ImFont* kept_font(const unsigned char* bytes, unsigned size, unsigned flags) {
    ImFontConfig cfg;
    cfg.FontLoaderFlags = flags;
    cfg.FontDataOwnedByAtlas = false;   // (the program's own bytes: not ImGui's to free)
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bytes), int(size), 16.0f, &cfg);
}

}  // namespace

// Dark greys a little blue, one warm colour for what is on or chosen
// (amber, the cabinets' own) and a blue for the selection
const Editor::Colors& Editor::colors() {
    static const Colors c{
        .accent = rgb(0xF2A93B),
        .accent_ink = rgb(0x17181B),
        .select = rgb(0x2F6FEB),
        .text = rgb(0xE6E8EB),
        .dim = rgb(0x9BA2AD),
        .mid = rgb(0xC9CED6),
        .field = rgb(0x121316),
        .panel = rgb(0x1A1C20),
        .bar = rgb(0x17181B),
        .line = rgb(0x2A2D33),
        .raised = rgb(0x202328),
        .raised_hover = rgb(0x2A2E34),
    };
    return c;
}

void Editor::theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowPadding = {12, 12};
    s.FramePadding = {8, 5};
    s.ItemSpacing = {8, 7};
    s.ItemInnerSpacing = {6, 6};
    s.CellPadding = {8, 5};
    s.IndentSpacing = 16;
    s.ScrollbarSize = 12;
    s.GrabMinSize = 10;
    s.WindowBorderSize = 1;
    s.ChildBorderSize = 1;
    s.PopupBorderSize = 1;
    s.FrameBorderSize = 0;
    s.TabBorderSize = 0;
    s.TabBarBorderSize = 1;
    s.TabBarOverlineSize = 2;
    s.DockingSeparatorSize = 1;
    s.WindowRounding = 6;
    s.ChildRounding = 8;
    s.FrameRounding = 6;
    s.PopupRounding = 8;
    s.ScrollbarRounding = 6;
    s.GrabRounding = 6;
    s.TabRounding = 6;
    s.WindowTitleAlign = {0.0f, 0.5f};
    s.WindowMenuButtonPosition = ImGuiDir_None;   // (a docked panel's tab alone: no menu button beside it)
    s.SeparatorTextBorderSize = 1;
    s.SeparatorTextPadding = {0, 4};

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = color(0xE6E8EB);
    c[ImGuiCol_TextDisabled] = color(0x9BA2AD);
    c[ImGuiCol_WindowBg] = color(0x1A1C20);
    c[ImGuiCol_ChildBg] = color(0x000000, 0.0f);
    c[ImGuiCol_PopupBg] = color(0x1E2024);
    c[ImGuiCol_Border] = color(0x2A2D33);
    c[ImGuiCol_BorderShadow] = color(0x000000, 0.0f);
    c[ImGuiCol_FrameBg] = color(0x121316);
    c[ImGuiCol_FrameBgHovered] = color(0x1C1E22);
    c[ImGuiCol_FrameBgActive] = color(0x24272C);
    c[ImGuiCol_TitleBg] = color(0x17181B);
    c[ImGuiCol_TitleBgActive] = color(0x17181B);
    c[ImGuiCol_TitleBgCollapsed] = color(0x17181B);
    c[ImGuiCol_MenuBarBg] = color(0x17181B);
    c[ImGuiCol_ScrollbarBg] = color(0x000000, 0.0f);
    c[ImGuiCol_ScrollbarGrab] = color(0x2A2D33);
    c[ImGuiCol_ScrollbarGrabHovered] = color(0x3A3F47);
    c[ImGuiCol_ScrollbarGrabActive] = color(0x4A505A);
    c[ImGuiCol_CheckMark] = color(0xF2A93B);
    c[ImGuiCol_SliderGrab] = color(0xF2A93B);
    c[ImGuiCol_SliderGrabActive] = color(0xFFC56B);
    c[ImGuiCol_Button] = color(0x202328);
    c[ImGuiCol_ButtonHovered] = color(0x2A2E34);
    c[ImGuiCol_ButtonActive] = color(0x34383F);
    c[ImGuiCol_Header] = color(0x2F6FEB);
    c[ImGuiCol_HeaderHovered] = color(0x24272C);
    c[ImGuiCol_HeaderActive] = color(0x2F6FEB, 0.85f);
    c[ImGuiCol_Separator] = color(0x2A2D33);
    c[ImGuiCol_SeparatorHovered] = color(0xF2A93B, 0.6f);
    c[ImGuiCol_SeparatorActive] = color(0xF2A93B);
    c[ImGuiCol_ResizeGrip] = color(0x000000, 0.0f);
    c[ImGuiCol_ResizeGripHovered] = color(0xF2A93B, 0.6f);
    c[ImGuiCol_ResizeGripActive] = color(0xF2A93B);
    c[ImGuiCol_InputTextCursor] = color(0xF2A93B);   // (the accent: a 1 px line in white was easy to miss)
    c[ImGuiCol_Tab] = color(0x17181B);
    c[ImGuiCol_TabHovered] = color(0x24272C);
    c[ImGuiCol_TabSelected] = color(0x1A1C20);
    c[ImGuiCol_TabSelectedOverline] = color(0xF2A93B);
    c[ImGuiCol_TabDimmed] = color(0x17181B);
    c[ImGuiCol_TabDimmedSelected] = color(0x1A1C20);
    c[ImGuiCol_TabDimmedSelectedOverline] = color(0x3A3F47);
    c[ImGuiCol_DockingPreview] = color(0xF2A93B, 0.45f);
    c[ImGuiCol_DockingEmptyBg] = color(0x0D0E10);
    c[ImGuiCol_PlotLines] = color(0x9BA2AD);
    c[ImGuiCol_PlotHistogram] = color(0xF2A93B);
    c[ImGuiCol_TableHeaderBg] = color(0x17181B);
    c[ImGuiCol_TableBorderStrong] = color(0x2A2D33);
    c[ImGuiCol_TableBorderLight] = color(0x24272C);
    c[ImGuiCol_TableRowBg] = color(0x000000, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = color(0xFFFFFF, 0.025f);
    c[ImGuiCol_TextLink] = color(0xF2A93B);
    c[ImGuiCol_TextSelectedBg] = color(0xF2A93B, 0.45f);
    c[ImGuiCol_DragDropTarget] = color(0xF2A93B);
    c[ImGuiCol_NavCursor] = color(0xF2A93B);
    c[ImGuiCol_ModalWindowDimBg] = color(0x000000, 0.55f);
}

bool Editor::init(VkPresenter& presenter, const std::string& settings) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    started_ = true;
    ImGuiIO& io = ImGui::GetIO();
    // Panels can be put together (docked) and the places they are left in are
    // kept beside the program, not in the game's folder the viewer works in
    const bool panels = !settings.empty();
    if (panels) io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // (the viewer shows and hides the pointer itself: hidden while the camera is dragged)
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    // Panels and the options can be dragged out of the window, onto another
    // monitor: each a window of its own there (ImGui's multi-viewport), kept
    // above the main one and off the taskbar. Then ImGui's coordinates are
    // the desktop's, the main window's at GetMainViewport()->Pos
    if (panels) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
    io.ConfigViewportsNoTaskBarIcon = true;
    // (owned by the main window, as Windows has it: they come to the front
    // with the program when it is clicked or chosen again, and go with it
    // when it is minimised. ImGui's default, top-level windows, stayed behind
    // whatever else had been put over them)
    io.ConfigViewportsNoDefaultParent = false;
    settings_ = settings;
    io.IniFilename = panels ? settings_.c_str() : nullptr;
    theme();

    // The letters: Inter and its semibold, kept in the program, and Windows'
    // own interface fonts when they are there (Segoe UI and its semibold,
    // for whoever would rather have them; Consolas for what is all as wide)
    auto face = [&](ImFont* font, bool hinted) {
        if (font) faces_.push_back({font, hinted});
        return font;
    };
    plain_[Inter] = face(kept_font(nico_inter_regular, nico_inter_regular_size, text_flags(text_, false)), false);
    bold_[Inter] = face(kept_font(nico_inter_semibold, nico_inter_semibold_size, text_flags(text_, false)), false);
    plain_[Windows] = face(windows_font("segoeui.ttf", text_flags(text_, true)), true);
    if (plain_[Windows]) bold_[Windows] = face(windows_font("seguisb.ttf", text_flags(text_, true)), true);
    else plain_[Windows] = plain_[Inter], bold_[Windows] = bold_[Inter];
    mono_ = face(windows_font("consola.ttf", text_flags(text_, true)), true);
    text_shown_ = text_;
    io.FontDefault = plain_[shown_ = font_];

    // Windows' own bar over the window dark too, in the editor's bar colour
    // where Windows 11 lets it be set (Windows 10 has its own dark grey)
    {
        const BOOL dark = TRUE;
        DwmSetWindowAttribute(presenter.hwnd(), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        const COLORREF bar = RGB(0x17, 0x18, 0x1B), text = RGB(0xE6, 0xE8, 0xEB);
        DwmSetWindowAttribute(presenter.hwnd(), 35 /* DWMWA_CAPTION_COLOR */, &bar, sizeof(bar));
        DwmSetWindowAttribute(presenter.hwnd(), 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
        // (a window already on screen draws its bar again only when told)
        SetWindowPos(presenter.hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    if (!ImGui_ImplWin32_Init(presenter.hwnd())) return false;
    ImGui::GetPlatformIO().Platform_CreateVkSurface = create_surface;
    ImGui_ImplVulkan_InitInfo info{};
    // (the GPU's own version: on a 1.2 driver the back end takes dynamic
    // rendering from the extension the presenter turned on)
    info.ApiVersion = presenter.api_version();
    info.Instance = presenter.instance();
    info.PhysicalDevice = presenter.gpu();
    info.Device = presenter.device();
    info.QueueFamily = presenter.queue_family();
    info.Queue = presenter.queue();
    // (a set for the letters and one for each picture shown: a model's textures)
    info.DescriptorPoolSize = 256;
    // (the presenter waits for a frame's work before it records the next:
    // two sets of buffers are plenty)
    info.MinImageCount = 2;
    info.ImageCount = presenter.image_count() > 2 ? presenter.image_count() : 2;
    image_count_ = int(info.ImageCount);
    info.UseDynamicRendering = true;
    info.PipelineCache = presenter.pipeline_cache();
    static VkFormat format;   // (read by the back end when it makes its pipeline)
    format = presenter.swap_format();
    info.PipelineInfoMain.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
    info.CheckVkResultFn = check;
    if (!ImGui_ImplVulkan_Init(&info)) {
        ImGui_ImplWin32_Shutdown();
        return false;
    }
    ok_ = true;
    return true;
}

void Editor::shutdown() {
    if (ok_) {
        ImGui_ImplVulkan_Shutdown();   // (the pictures still on the card too)
        ImGui_ImplWin32_Shutdown();
    }
    if (started_) ImGui::DestroyContext();
    for (std::vector<ImTextureData*>* list : {&pictures_, &dropped_, &dying_, &kept_}) {
        for (ImTextureData* t : *list) IM_DELETE(t);
        list->clear();
    }
    ok_ = started_ = drawn_ = false;
}

ImTextureRef Editor::picture(const uint8_t* rgba, int w, int h) {
    ImTextureRef ref;
    if (!ok_ || !rgba || w <= 0 || h <= 0) return ref;
    ImTextureData* t = IM_NEW(ImTextureData)();
    t->Create(ImTextureFormat_RGBA32, w, h);
    memcpy(t->GetPixels(), rgba, size_t(w) * size_t(h) * 4);
    ImGui::RegisterUserTexture(t);
    pictures_.push_back(t);
    ref._TexData = t;
    return ref;
}

void Editor::drop_pictures() {
    dropped_.insert(dropped_.end(), pictures_.begin(), pictures_.end());
    pictures_.clear();
}

ImTextureRef Editor::kept_picture(const uint8_t* rgba, int w, int h) {
    ImTextureRef ref = picture(rgba, w, h);
    if (ref._TexData) {
        pictures_.pop_back();
        kept_.push_back(ref._TexData);
    }
    return ref;
}

void Editor::drop_picture(ImTextureRef picture) {
    auto it = std::find(kept_.begin(), kept_.end(), picture._TexData);
    if (it == kept_.end()) return;
    dropped_.push_back(*it);
    kept_.erase(it);
}

void Editor::change_picture(ImTextureRef picture, const uint8_t* rgba) {
    ImTextureData* t = picture._TexData;
    if (!t || !rgba || !t->Pixels) return;
    memcpy(t->GetPixels(), rgba, size_t(t->GetSizeInBytes()));
    if (t->Status != ImTextureStatus_OK) return;   // (not on the card yet: it goes with these)
    const ImTextureRect all{0, 0, static_cast<unsigned short>(t->Width), static_cast<unsigned short>(t->Height)};
    t->UpdateRect = all;
    t->Updates.resize(0);
    t->Updates.push_back(all);
    t->SetStatus(ImTextureStatus_WantUpdates);
}

bool Editor::message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!ok_) return false;
    ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        return wants_mouse();
    case WM_KEYDOWN: case WM_KEYUP: case WM_CHAR:
        return wants_keyboard();
    }
    return false;
}

bool Editor::text_looks() {
#ifdef IMGUI_ENABLE_FREETYPE
    return true;
#else
    return false;
#endif
}

bool Editor::wants_mouse() const { return ok_ && ImGui::GetIO().WantCaptureMouse; }

bool Editor::wants_keyboard() const { return ok_ && ImGui::GetIO().WantCaptureKeyboard; }

void Editor::begin(float font_px) {
    if (!ok_) return;
    // The pictures let go of in the frame before: drawn no more, the back end
    // takes them off the card at this frame's drawing (the frame before is
    // done by then); one that never got there is simply gone
    for (ImTextureData* t : dropped_) {
        if (t->Status == ImTextureStatus_WantCreate && t->BackendUserData == nullptr) {
            ImGui::UnregisterUserTexture(t);
            IM_DELETE(t);
            continue;
        }
        t->WantDestroyNextFrame = true;   // (so it stays Destroyed, not made again)
        t->SetStatus(ImTextureStatus_WantDestroy);
        t->UnusedFrames = image_count_;
        dying_.push_back(t);
    }
    dropped_.clear();
    // Another look for the letters: every font's letters made again, between
    // two frames (as ImGui's own font window does it). Another typeface: the
    // plain letters are its from this frame on
    if (text_ != text_shown_) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        for (const Face& f : faces_) {
            ImFontAtlasFontDestroyOutput(atlas, f.font);
            for (ImFontConfig* source : f.font->Sources) source->FontLoaderFlags = text_flags(text_, f.hinted);
            ImFontAtlasFontInitOutput(atlas, f.font);
        }
        text_shown_ = text_;
    }
    if (font_ != shown_) ImGui::GetIO().FontDefault = plain_[shown_ = font_];
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGui::PushFont(nullptr, font_px);
}

void Editor::end() {
    if (!ok_) return;
    ImGui::PopFont();
    // (those the back end took off the card at the last drawing: out of the list before this one is made)
    for (size_t i = 0; i < dying_.size();) {
        ImTextureData* t = dying_[i];
        if (t->Status != ImTextureStatus_Destroyed) {
            i++;
            continue;
        }
        ImGui::UnregisterUserTexture(t);
        IM_DELETE(t);
        dying_.erase(dying_.begin() + std::ptrdiff_t(i));
    }
    ImGui::Render();
    // (the windows of ImGui's own: made, moved and drawn now, each presented by itself)
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        ImGui::UpdatePlatformWindows();
        ImGui::RenderPlatformWindowsDefault();
    }
    drawn_ = true;
}

void Editor::record(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent) {
    if (!ok_ || !drawn_) return;
    ImDrawData* data = ImGui::GetDrawData();
    if (!data || data->CmdListsCount == 0) return;
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea = {{0, 0}, extent};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &rendering);
    ImGui_ImplVulkan_RenderDrawData(data, cmd);
    vkCmdEndRendering(cmd);
}
