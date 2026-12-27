// The picture behind a game's menus, moving (render/shaders/living_picture.frag):
// drawn from inside Dear ImGui's draw list, where the still picture would be,
// so the menu goes over it. The pictures are the editor's kept ones
// (Editor::kept_picture); the effects are the game's (backdrop_effects.h).
#pragma once
#include "backdrop_effects.h"
#include "imgui.h"
#include "mapped_buffer.h"
#include "vk_presenter.h"

namespace viewer {

class LivingPicture {
public:
    // false: this card or driver would not make it, and the still picture is drawn
    bool init(VkPresenter& vk, const BackdropEffects& effects);
    void shutdown();   // (the card idle)
    bool ok() const { return pipeline_ != VK_NULL_HANDLE; }

    // Covering `w` x `h` pixels from the window's top left, `t` seconds into its
    // motion; `look`: where the pointer is, -1 to 1 from the middle. `front`: what is in front, in red, and the same wide and soft, in
    // green, and what may flow, in blue. `behind_page`: out of focus, behind the options
    void draw(ImDrawList* list, ImTextureRef picture, ImTextureRef blurred, ImTextureRef front, float w, float h, float t, ImVec2 look, bool behind_page);

private:
    struct Shown {   // what the callback is given (copied into the draw list)
        LivingPicture* self;
        ImTextureData *picture, *blurred, *front;
        float w, h, t, behind_page;
        ImVec2 look;
    };
    static void record(const ImDrawList*, const ImDrawCmd* cmd);

    VkDevice dev_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout picture_layout_ = VK_NULL_HANDLE, effects_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet effects_set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    nico::MappedBuffer effects_;
};

}  // namespace viewer
