// Win32 window + Vulkan 1.3 device + swapchain. Each frame calls a
// function that records the draw commands onto the swapchain image.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include "volk.h"
#include "wait_picture.h"

class VkPresenter {
public:
    using RecordFn = std::function<void(VkCommandBuffer cmd, VkImageView target, VkExtent2D extent)>;

    // with_ngx: also enables the Vulkan extensions NVIDIA's NGX features (DLSS,
    // DLAA) need: their list is fixed at device creation
    // start_fullscreen: borderless from the first picture. width and height
    // then give the size of the window F11 brings back.
    bool init(const char* title, int width, int height, bool with_ngx = false, bool start_fullscreen = false);
    void shutdown();

    // Processes window messages; returns false once it is closed
    bool pump();
    // Records and presents a frame with vsync. The image arrives in
    // COLOR_ATTACHMENT_OPTIMAL and must be left that way when done.
    void frame(const RecordFn& record);

    // How many frames the GPU may have on its hands. 1: frame() waits for the
    // last one to be done before it records the next, so whoever records
    // finds everything free. 2: only for the one before the last, and the CPU
    // prepares a frame while the GPU still draws the previous. What the CPU
    // writes for a frame it then writes in one of two, the one of slot(),
    // which no frame in flight reads; what only the GPU touches needs no
    // second: a frame's work starts once the previous one's is over.
    // Between frames; from 2 to 1 it waits until all of them are done
    static constexpr int MAX_IN_FLIGHT = 2;
    void set_in_flight(int frames);
    int in_flight() const { return in_flight_; }
    int slot() const { return slot_; }   // while a frame is recorded: 0 to MAX_IN_FLIGHT - 1
    // While a frame is recorded: waits until every frame before it is done,
    // for what is not worth keeping twice (a descriptor in use, a new image)
    void wait_others();

    std::string device_name() const { return device_name_; }
    // The device has ray queries and acceleration structures (ray traced effects)
    bool ray_query() const { return ray_query_; }
    // What else the GPU offers, asked before creating the device (the renderer
    // adapts instead of failing): arrays of textures indexed per polygon
    // (descriptor indexing: the texture pack and the 2D replacements),
    // anisotropic samplers, its limits, and its Vulkan version (1.3, or 1.2
    // with dynamic rendering as an extension: khr_dynamic_rendering())
    bool descriptor_indexing() const { return descriptor_indexing_; }
    bool anisotropy() const { return anisotropy_; }
    const VkPhysicalDeviceLimits& limits() const { return limits_; }
    uint32_t api_version() const { return api_version_; }
    bool khr_dynamic_rendering() const { return khr_dynamic_rendering_; }
    // Sampled images can be bound with update-after-bind (higher descriptor limits)
    bool update_after_bind() const { return update_after_bind_; }
    bool independent_blend() const { return independent_blend_; }   // the device feature, on when the GPU has it
    HWND hwnd() const { return hwnd_; }
    void toggle_fullscreen();   // F11 / Alt+Enter: the window, or the last full-screen mode
    bool fullscreen() const { return fullscreen_; }
    // MODE: 0 a window (w x h inside, 0: as it is), 1 borderless at the
    // desktop's resolution, 2 exclusive full screen: the monitor set to w x h
    // (0: the desktop's) while the game runs. NICO_DISPLAY_DRY_RUN=1 (tests):
    // the window stays as it is, a mode is only checked with Windows (CDS_TEST)
    void set_mode(int mode, int w, int h);
    int mode() const { return mode_; }
    // A game's window keeps its size: no borders to drag, no maximise (its
    // size is the options' RESOLUTION, or full screen). true lets it be
    // stretched, for a tool that wants room (the editor's panels); back to
    // false, a maximised window goes back to the size it had, and true again
    // maximises it again (also when it was full screen in between)
    void set_resizable(bool on);
    // VSYNC: on, FIFO (no tearing); off, MAILBOX if the driver has it, else
    // IMMEDIATE (less latency, may tear without G-SYNC / FreeSync)
    // ADAPTIVE: FIFO_RELAXED (a late picture goes out at once), FIFO without it
    void set_vsync(int mode) {   // 1 on, 2 adaptive, 0 off
        if (mode != vsync_) vsync_ = mode, resized_ = true;   // the swapchain made again
    }
    // The monitor's whole area (the desktop's resolution) and the window's inside
    RECT monitor_rect() const;
    // The monitor's resolutions (its modes, each size once, smallest first)
    std::vector<std::pair<int, int>> display_modes() const;
    void close() { quit_ = true; }

    // Sees key presses and mouse messages first; returning true swallows
    // them (Esc then no longer closes the window)
    std::function<bool(UINT msg, WPARAM wp, LPARAM lp)> input_hook;
    // Arrow pointer over the window instead of none (menus); takes effect at
    // once, without waiting for the mouse to move
    void set_cursor_visible(bool visible);
    // A white frame along the window's edges, over everything the owner drew
    // (its menus too), `of_height` of the window's height thick (0: none):
    // the border a light gun with a camera (a Sinden) finds the screen by.
    // Its own border program cannot draw over a full-screen game
    void set_gun_border(float of_height) { gun_border_ = of_height; }

    VkInstance instance() const { return instance_; }
    VkDevice device() const { return device_; }
    VkPhysicalDevice gpu() const { return gpu_; }
    // WM_INPUT (raw input registered by the owner: two mice for two guns), with its HRAWINPUT
    std::function<void(HRAWINPUT input)> raw_input;
    // The window's class, the name other programs find it by, as the owner
    // names it before init() (a game's own program: its own name)
    void set_window_class(std::string name) { window_class_ = std::move(name); }
    // Compiled pipelines kept between runs, in the file the owner names
    // before init() (none: kept for this run alone): every
    // vkCreateGraphicsPipelines goes through it. save_pipeline_cache() writes
    // the file if it grew (after start-up and from shutdown())
    void set_pipeline_cache_file(std::string path) { pipeline_cache_file_ = std::move(path); }
    VkPipelineCache pipeline_cache() const { return pipeline_cache_; }
    void save_pipeline_cache();
    // Whether the pipelines of these shaders were compiled in an earlier run
    // and are in the file (shaders: a number that changes when they do, the
    // renderer's hash of its SPIR-V). The file is then kept for them: the
    // number goes beside it (<file>.for) the next time it is saved
    bool pipelines_kept(uint64_t shaders);
    // The window while the program has no picture of its own yet
    // (wait_picture.h): the engine's mark on a dark ground, shown at once;
    // under it a line (null: none) and a bar filled up to `done` (0 to 1;
    // negative: none). init() shows the mark alone; whoever then takes long
    // says why (the renderer: "Compiling shaders"). It stays until the
    // owner's first frame()
    void show_wait(const char* line = nullptr, float done = -1.0f);
    static void poll_wait();   // keep the window responsive without presenting another picture
    VkQueue queue() const { return queue_; }
    uint32_t queue_family() const { return queue_family_; }
    uint32_t image_count() const { return image_count_; }
    VkCommandPool pool() const { return pool_; }
    VkFormat swap_format() const { return format_; }
    uint32_t find_memory(uint32_t type_bits, VkMemoryPropertyFlags flags) const;
    VkImage current_image() const { return current_image_; }   // the swapchain image frame() is recording
    // Runs one-off commands (initial uploads) and waits
    void run_once(const std::function<void(VkCommandBuffer)>& fn);
    // Saves the next presented frame as a BMP file
    void capture_next(const std::string& path) { capture_path_ = path; }

    // Where the time of frame() goes, in seconds, summed since the last take_timing():
    // gpu_wait: waiting for the previous frame's GPU work and for a swapchain image;
    // record: the record callback (CPU); present: vkQueuePresentKHR (vsync may block here)
    struct Timing {
        double gpu_wait = 0, record = 0, present = 0;
        int frames = 0;
    };
    Timing take_timing() {
        Timing t = timing_;
        timing_ = Timing{};
        return t;
    }
    // The last frame() alone, in seconds (debugging aid: a game's frame log): waits
    // for the previous frame's GPU work (fence; with two in flight, for that of
    // the one before it) and for a swapchain image
    // (acquire), and the id its present was given (0 without VK_KHR_present_id)
    struct LastFrame {
        double fence = 0, acquire = 0, record = 0, present = 0;
        uint64_t present_id = 0;
    };
    const LastFrame& last_frame() const { return last_; }
    // VK_KHR_present_wait: blocks until the present with that id is on screen
    // (or the timeout, in ns, runs out); false if it could not be waited for.
    // Safe to call from another thread
    bool wait_present(uint64_t id, uint64_t timeout_ns);
    bool can_wait_present() const { return present_wait_; }
    // Keeps at most `depth` images queued for the screen: waits until the one
    // presented `depth` frames before the next is on screen, so what is drawn
    // next goes out `depth` refreshes later (less latency than a full
    // swapchain, and a steady one). Needs VK_KHR_present_wait; same thread as
    // frame(). Returns when it saw that image go out (seconds()), 0 if it did not wait
    double limit_queue(int depth, uint64_t timeout_ns);

private:
    VkImage current_image_ = VK_NULL_HANDLE;
    bool create_swapchain();
    void destroy_swapchain();
    static LRESULT CALLBACK wndproc(HWND, UINT, WPARAM, LPARAM);

    HWND hwnd_ = nullptr;
    bool quit_ = false, resized_ = false, fullscreen_ = false, show_cursor_ = false, resizable_ = false;
    DWORD window_style() const;   // the window's frame (set_resizable)
    int mode_ = 0, full_mode_ = 1, full_w_ = 0, full_h_ = 0;   // the mode on; the last full-screen one (F11)
    bool changed_display_ = false;   // the monitor is in another mode (exclusive full screen)
    bool lost_display_ = false;      // ...given back while the game lost the focus
    int vsync_ = 1;
    void restore_display();
    void on_activate(bool active);   // exclusive full screen: the desktop's mode while another window has the focus
    WINDOWPLACEMENT placement_{sizeof(WINDOWPLACEMENT)};
    bool zoom_back_ = false;   // a maximised window a fixed one took the place of: maximised again once it can be stretched

    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice gpu_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t queue_family_ = 0;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::string device_name_;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D extent_{};
    uint32_t image_count_ = 0;
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;

    VkCommandPool pool_ = VK_NULL_HANDLE;
    struct Slot {   // what each frame in flight has of its own
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;   // signalled: its last frame is done (or it had none)
    };
    Slot slots_[MAX_IN_FLIGHT];
    int in_flight_ = 1, slot_ = 0;
    std::vector<VkSemaphore> rendered_;

    std::string capture_path_;
    Timing timing_;
    LastFrame last_;
    bool present_wait_ = false;
    bool ray_query_ = false, descriptor_indexing_ = false, anisotropy_ = false;
    bool khr_dynamic_rendering_ = false;   // a Vulkan 1.2 driver: dynamic rendering through the extension
    uint32_t api_version_ = 0;
    VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
    std::string pipeline_cache_file_;
    std::string window_class_ = "NicoEngine";
    size_t pipeline_cache_saved_ = 0;   // bytes of the file as last loaded or written
    uint64_t shaders_kept_ = 0, shaders_now_ = 0;   // the shaders the file is for (<file>.for) and this run's (0: not told)
    bool waiting_ = false, in_wait_ = false;   // show_wait's picture is in the window; it is being shown now
    bool presented_ = false;                   // a picture has gone to the window
    std::string wait_line_;
    nico::WaitSpinner spinner_;   // going round under the mark while there is no line (show_wait)
    float wait_done_ = -1.0f;
    VkPhysicalDeviceLimits limits_{};
    VkPhysicalDeviceMemoryProperties memory_{};   // the GPU's memory types
    bool update_after_bind_ = false;
    bool independent_blend_ = false;
    uint64_t present_id_ = 0, swapchain_first_id_ = 1;   // the first id presented to the current swapchain
    std::shared_mutex swapchain_mutex_;   // wait_present() against the swapchain being replaced
    VkBuffer capture_buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory capture_memory_ = VK_NULL_HANDLE;
    float gun_border_ = 0;   // set_gun_border
    // White pixels the border is copied from, as many as its widest band takes
    VkBuffer border_buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory border_memory_ = VK_NULL_HANDLE;
    VkDeviceSize border_bytes_ = 0;
    void draw_gun_border(VkCommandBuffer cmd);
};

// Simple image barrier (all stages)
void vk_image_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                      VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT, uint32_t layers = 1);
