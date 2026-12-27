#include "living_picture.h"

#include <cstdio>
#include <cstring>
#include <iterator>

#include "compose.vert.h"
#include "imgui_impl_vulkan.h"
#include "living_picture.frag.h"

namespace viewer {
namespace {

struct Params {   // living_picture.frag's push constants
    float t, screen_aspect, pic_aspect, blurred, look[2];
};

VkShaderModule make_module(VkDevice dev, const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes;
    ci.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    vkCreateShaderModule(dev, &ci, nullptr, &m);
    return m;
}

VkDescriptorSetLayout one_binding(VkDevice dev, VkDescriptorType type) {
    const VkDescriptorSetLayoutBinding b{0, type, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &b;
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(dev, &li, nullptr, &layout);
    return layout;
}

}  // namespace

bool LivingPicture::init(VkPresenter& vk, const BackdropEffects& effects) {
    dev_ = vk.device();
    if (!effects_.create(dev_, vk.gpu(), sizeof(effects), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) return false;
    memcpy(effects_.mapped, &effects, sizeof(effects));

    // The pictures' sets are Dear ImGui's own: this layout is the same as its
    picture_layout_ = one_binding(dev_, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
    effects_layout_ = one_binding(dev_, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = 1;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &size;
    vkCreateDescriptorPool(dev_, &pi, nullptr, &pool_);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &effects_layout_;
    if (!picture_layout_ || !effects_layout_ || !pool_ || vkAllocateDescriptorSets(dev_, &ai, &effects_set_) != VK_SUCCESS) return false;
    const VkDescriptorBufferInfo buffer{effects_.buffer, 0, sizeof(effects)};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = effects_set_;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.pBufferInfo = &buffer;
    vkUpdateDescriptorSets(dev_, 1, &write, 0, nullptr);

    const VkDescriptorSetLayout sets[] = {picture_layout_, picture_layout_, picture_layout_, effects_layout_};
    const VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Params)};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = uint32_t(std::size(sets));
    pli.pSetLayouts = sets;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(dev_, &pli, nullptr, &layout_) != VK_SUCCESS) return false;

    // A triangle over the whole window, straight onto what is there
    const VkShaderModule vs = make_module(dev_, spv_compose_vert, sizeof(spv_compose_vert));
    const VkShaderModule fs = make_module(dev_, spv_living_picture_frag, sizeof(spv_living_picture_frag));
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main"};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main"};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vps.viewportCount = vps.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    const VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = uint32_t(std::size(dynamic));
    dy.pDynamicStates = dynamic;
    const VkFormat format = vk.swap_format();
    VkPipelineRenderingCreateInfo rend{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rend.colorAttachmentCount = 1;
    rend.pColorAttachmentFormats = &format;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.pNext = &rend;
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vps;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = layout_;
    if (!vs || !fs || vkCreateGraphicsPipelines(dev_, vk.pipeline_cache(), 1, &gp, nullptr, &pipeline_) != VK_SUCCESS) pipeline_ = VK_NULL_HANDLE;
    vkDestroyShaderModule(dev_, vs, nullptr);
    vkDestroyShaderModule(dev_, fs, nullptr);
    if (!pipeline_) printf("[menu] the moving picture could not be made: a still one instead\n");
    return ok();
}

void LivingPicture::shutdown() {
    if (!dev_) return;
    vkDestroyPipeline(dev_, pipeline_, nullptr);
    vkDestroyPipelineLayout(dev_, layout_, nullptr);
    vkDestroyDescriptorPool(dev_, pool_, nullptr);
    vkDestroyDescriptorSetLayout(dev_, picture_layout_, nullptr);
    vkDestroyDescriptorSetLayout(dev_, effects_layout_, nullptr);
    effects_.destroy(dev_);
    *this = {};
}

void LivingPicture::draw(ImDrawList* list, ImTextureRef picture, ImTextureRef blurred, ImTextureRef front, float w, float h, float t, ImVec2 look, bool behind_page) {
    Shown s{this, picture._TexData, blurred._TexData, front._TexData, w, h, t, behind_page ? 1.0f : 0.0f, look};
    list->AddCallback(record, &s, sizeof(s));
    list->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

// While Dear ImGui's picture is recorded: its textures are on the card by now
void LivingPicture::record(const ImDrawList*, const ImDrawCmd* cmd) {
    const Shown& s = *static_cast<const Shown*>(cmd->UserCallbackData);
    const auto* state = static_cast<const ImGui_ImplVulkan_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (!state || !s.self->ok() || s.w < 1 || s.h < 1) return;
    VkDescriptorSet sets[4];
    int n = 0;
    for (const ImTextureData* picture : {s.picture, s.blurred, s.front}) {
        if (!picture || picture->GetTexID() == ImTextureID_Invalid) return;
        sets[n++] = VkDescriptorSet(picture->GetTexID());
    }
    sets[n] = s.self->effects_set_;
    const VkCommandBuffer cb = state->CommandBuffer;
    const VkViewport viewport{0, 0, s.w, s.h, 0, 1};
    const VkRect2D scissor{{0, 0}, {uint32_t(s.w), uint32_t(s.h)}};
    const Params params{s.t, s.w / s.h, float(s.picture->Width) / float(s.picture->Height), s.behind_page, {s.look.x, s.look.y}};
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.self->pipeline_);
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.self->layout_, 0, 4, sets, 0, nullptr);
    vkCmdPushConstants(cb, s.self->layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(params), &params);
    vkCmdDraw(cb, 3, 1, 0, 0);
}

}  // namespace viewer
