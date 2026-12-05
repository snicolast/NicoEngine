// Which graphics cards are offered ray tracing (vk_presenter.cpp), apart from
// the driver having ray queries at all: a card that would trace on its
// shaders, with no RT hardware, is far too slow for the traced shadows,
// occlusion and bounced light (Sega Rally 2's issue #142: a GTX 1080 at 15-20
// fps). A card with RT hardware is offered it, the first ones too (RTX 20,
// RX 6000: heavier, the player chooses; The Lost World's issue #269, an RTX
// 2070 that had it before the engine's renderer).
#pragma once

#include <cstdint>
#include <string>

namespace nico {

// Why ray tracing is left off on this card, or nullptr when it is offered.
// integrated: VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
inline const char* rays_too_weak(uint32_t vendor, uint32_t device, bool integrated, const char* name) {
    // Integrated GPUs (the Steam Deck's, Radeon 680M/780M, Intel's): their
    // drivers may offer ray queries, far too slow with everything traced
    if (integrated) return "an integrated GPU";
    // NVIDIA before Ampere (PCI ids below 0x2200): only the Turing RTX cards
    // (RTX 20, TITAN RTX, Quadro RTX) have RT cores. The GTX 10 and 16, the
    // TITAN V and the GA100 (0x20B0-0x20FF) have none, and their driver may
    // still offer ray queries traced on the shaders. Ampere and newer all have them
    if (vendor == 0x10DE && device < 0x2200) {
        const std::string n = name ? name : "";
        if (n.find("RTX") == std::string::npos || (device >= 0x20B0 && device <= 0x20FF)) return "a card with no RT cores";
    }
    return nullptr;
}

}  // namespace nico
