#include "editor.h"

#include <cstdio>

#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

namespace {

void check(VkResult result) {
    if (result != VK_SUCCESS) printf("The editor's drawing: Vulkan error %d\n", int(result));
}

}  // namespace

bool Editor::init(VkPresenter& presenter, const std::string& settings) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    started_ = true;
    ImGuiIO& io = ImGui::GetIO();
    // Panels can be put together (docked) and the places they are left in are
    // kept beside the program, not in the game's folder the viewer works in
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // (the viewer shows and hides the pointer itself: hidden while the camera is dragged)
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    settings_ = settings;
    io.IniFilename = settings_.c_str();
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.Colors[ImGuiCol_WindowBg].w = 0.92f;   // (a little of the picture shows through)

    // Windows' own interface font when it is there; ImGui's small built-in one otherwise
    char windows[MAX_PATH] = {};
    if (GetWindowsDirectoryA(windows, MAX_PATH) > 0) {
        const std::string segoe = std::string(windows) + "\\Fonts\\segoeui.ttf";
        if (GetFileAttributesA(segoe.c_str()) != INVALID_FILE_ATTRIBUTES) io.Fonts->AddFontFromFileTTF(segoe.c_str(), 16.0f);
    }

    if (!ImGui_ImplWin32_Init(presenter.hwnd())) return false;
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = presenter.instance();
    info.PhysicalDevice = presenter.gpu();
    info.Device = presenter.device();
    info.QueueFamily = presenter.queue_family();
    info.Queue = presenter.queue();
    info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_IMAGE_SAMPLER_POOL_SIZE;
    // (the presenter waits for a frame's work before it records the next:
    // two sets of buffers are plenty)
    info.MinImageCount = 2;
    info.ImageCount = presenter.image_count() > 2 ? presenter.image_count() : 2;
    info.UseDynamicRendering = true;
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
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplWin32_Shutdown();
    }
    if (started_) ImGui::DestroyContext();
    ok_ = started_ = drawn_ = false;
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

bool Editor::wants_mouse() const { return ok_ && ImGui::GetIO().WantCaptureMouse; }

bool Editor::wants_keyboard() const { return ok_ && ImGui::GetIO().WantCaptureKeyboard; }

void Editor::begin(float font_px) {
    if (!ok_) return;
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGui::PushFont(nullptr, font_px);
}

void Editor::end() {
    if (!ok_) return;
    ImGui::PopFont();
    ImGui::Render();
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
