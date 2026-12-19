// A standalone renderer can have a presenter of its own. Neither DLSS
// header should pull in the engine's presenter or require a Vulkan device.
#include "dlss.h"
#include "dlss_bridge.h"

#include <cstddef>
#include <cstdio>
#include <type_traits>

class VkPresenter {};

static_assert(std::is_standard_layout_v<dlss::Image>);
static_assert(std::is_standard_layout_v<DlssBridgeImage>);
static_assert(sizeof(dlss::Image) == sizeof(DlssBridgeImage));
static_assert(alignof(dlss::Image) == alignof(DlssBridgeImage));
static_assert(offsetof(dlss::Image, image) == offsetof(DlssBridgeImage, image));
static_assert(offsetof(dlss::Image, view) == offsetof(DlssBridgeImage, view));
static_assert(offsetof(dlss::Image, format) == offsetof(DlssBridgeImage, format));

int main() {
    if (!dlss::instance_extensions().empty() ||
        !dlss::device_extensions(VK_NULL_HANDLE, VK_NULL_HANDLE).empty()) {
        std::fprintf(stderr, "DLSS fallback requested Vulkan extensions\n");
        return 1;
    }
    dlss::Dlaa dlaa;
    dlaa.set_dynamic(true);
    dlaa.configure(1, dlss::preset_for(1, 0, false));
    if (dlaa.init(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE) || dlaa.ready() || dlaa.dynamic_resolution()) {
        std::fprintf(stderr, "DLSS fallback reported an active feature\n");
        return 1;
    }
    dlaa.shutdown();
    return 0;
}
