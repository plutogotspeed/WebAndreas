// PC: the Vulkan backend's render states (#4687), rq/es2/RQES2State.cpp's commands: GL's state kept as GL has it, and
// at each draw the pipeline for the shader, the vertex layout, the topology, the blend and the target's attachments
// (made once, then cached), with the rest (depth, stencil, culling, winding, depth bias, viewport, scissor) as
// Vulkan 1.3's dynamic state
#include <string.h>

#include <string>
#include <map>

#include "RQVK.h"

// defined in rq/RenderQueue.cpp
unsigned long long RQ_Nanoseconds();

namespace {

// GL's state, as RQES2State.cpp sets it, from GL's defaults
struct GLState
{
    bool blend = false;
    VkBlendFactor src = VK_BLEND_FACTOR_ONE, dst = VK_BLEND_FACTOR_ZERO;
    VkBlendFactor srcAlpha = VK_BLEND_FACTOR_ONE, dstAlpha = VK_BLEND_FACTOR_ZERO;
    // rqColorWriteMask's channels: D3D9's bits are Vulkan's (red 1, green 2, blue 4, alpha 8)
    VkColorComponentFlags colorWriteMask = 0xf;
    bool depthTest = false, depthWrite = true;
    VkCompareOp depthOp = VK_COMPARE_OP_LESS;
    bool stencil = false;
    VkCompareOp stencilOp = VK_COMPARE_OP_ALWAYS;
    uint32_t stencilRef = 0, stencilMask = 0xffffffff, stencilWriteMask = 0xffffffff;
    VkStencilOp fail = VK_STENCIL_OP_KEEP, depthFail = VK_STENCIL_OP_KEEP, pass = VK_STENCIL_OP_KEEP;
    bool cullEnabled = false, cullDisabled = false;
    RQCullMode cullMode = RCM_None;
    RQWindingOrder winding = WO_CCW;
    bool depthBias = false;
    int viewport[4] = {0, 0, 640, 480};
    bool scissor = false;
    int scissorRect[4] = {0, 0, 0, 0};
};

GLState state;
bool dynamicDirty = true;
VkPipeline boundPipeline;
std::map<std::string, VkPipeline> pipelines;

VkBlendFactor FactorFromRQ(RQBlendFactor factor)
{
    switch (factor)
    {
    case RBF_Zero:
        return VK_BLEND_FACTOR_ZERO;
    case RBF_One:
        return VK_BLEND_FACTOR_ONE;
    case RBF_SrcColor:
        return VK_BLEND_FACTOR_SRC_COLOR;
    case RBF_InvSrcColor:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case RBF_SrcAlpha:
        return VK_BLEND_FACTOR_SRC_ALPHA;
    case RBF_InvSrcAlpha:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case RBF_DstAlpha:
        return VK_BLEND_FACTOR_DST_ALPHA;
    case RBF_InvDstAlpha:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case RBF_DstColor:
        return VK_BLEND_FACTOR_DST_COLOR;
    case RBF_InvDstColor:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    }
    return VK_BLEND_FACTOR_ZERO;
}

VkCompareOp CompareFromRQ(RQDepthFunc func)
{
    switch (func)
    {
    case RDF_Never:
        return VK_COMPARE_OP_NEVER;
    case RDF_Less:
        return VK_COMPARE_OP_LESS;
    case RDF_Equal:
        return VK_COMPARE_OP_EQUAL;
    case RDF_LEqual:
        return VK_COMPARE_OP_LESS_OR_EQUAL;
    case RDF_Greater:
        return VK_COMPARE_OP_GREATER;
    case RDF_NEqual:
        return VK_COMPARE_OP_NOT_EQUAL;
    case RDF_GEqual:
        return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case RDF_Always:
        return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_ALWAYS;
}

VkStencilOp StencilOpFromRQ(RQStencilOp op)
{
    switch (op)
    {
    case RSO_Keep:
        return VK_STENCIL_OP_KEEP;
    case RSO_Zero:
        return VK_STENCIL_OP_ZERO;
    case RSO_Replace:
        return VK_STENCIL_OP_REPLACE;
    case RSO_IncrSat:
        return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case RSO_DecrSat:
        return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case RSO_Invert:
        return VK_STENCIL_OP_INVERT;
    case RSO_Incr:
        return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case RSO_Decr:
        return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    }
    return VK_STENCIL_OP_KEEP;
}

VkPipeline MakePipeline(VKShader *shader, VkPrimitiveTopology topology, const uint32_t *strides,
                        const VkFormat *formats, bool hasDepth, VkSampleCountFlagBits samples)
{
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = shader->vertexModule;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = shader->pixelModule;
    stages[1].pName = "main";
    // each attribute its own binding: the draw binds each at its buffer and offset (a disabled one the shader reads
    // at a constant, with no stride)
    VkVertexInputBindingDescription bindings[VAT_MAX];
    VkVertexInputAttributeDescription attributes[VAT_MAX];
    uint32_t count = 0;
    for (uint32_t i = 0; i < VAT_MAX; i++)
    {
        if (formats[i] == VK_FORMAT_UNDEFINED)
            continue;
        bindings[count].binding = i;
        bindings[count].stride = strides[i];
        bindings[count].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        attributes[count].location = i;
        attributes[count].binding = i;
        attributes[count].format = formats[i];
        attributes[count].offset = 0;
        count++;
    }
    VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = count;
    input.pVertexBindingDescriptions = bindings;
    input.vertexAttributeDescriptionCount = count;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = topology;
    VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = samples;
    VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState attachment = {};
    attachment.blendEnable = state.blend;
    attachment.srcColorBlendFactor = state.src;
    attachment.dstColorBlendFactor = state.dst;
    attachment.colorBlendOp = VK_BLEND_OP_ADD;
    attachment.srcAlphaBlendFactor = state.srcAlpha;
    attachment.dstAlphaBlendFactor = state.dstAlpha;
    attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    attachment.colorWriteMask = state.colorWriteMask;
    VkPipelineColorBlendStateCreateInfo blend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                 VK_DYNAMIC_STATE_SCISSOR,
                                 VK_DYNAMIC_STATE_DEPTH_BIAS,
                                 VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                 VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
                                 VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                 VK_DYNAMIC_STATE_CULL_MODE,
                                 VK_DYNAMIC_STATE_FRONT_FACE,
                                 VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                 VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
                                 VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                 VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
                                 VK_DYNAMIC_STATE_STENCIL_OP,
                                 VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE};
    VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = sizeof(dynamics) / sizeof(dynamics[0]);
    dynamic.pDynamicStates = dynamics;
    VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rendering = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    rendering.depthAttachmentFormat = hasDepth ? vk::depthFormat : VK_FORMAT_UNDEFINED;
    rendering.stencilAttachmentFormat = hasDepth ? vk::depthFormat : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = vk::pipelineLayout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    unsigned long long start = RQ_Nanoseconds();
    if (vkCreateGraphicsPipelines(vk::device, vk::pipelineCache, 1, &info, NULL, &pipeline) != VK_SUCCESS)
        fprintf(stderr, "renderer: Vulkan: a pipeline of shader %u doesn't build\n", shader->id);
    vk::CachePipelineMade();
    vk::stats.pipelines++;
    vk::stats.pipelineNs += RQ_Nanoseconds() - start;
    return pipeline;
}

void SetDynamicState(VkCommandBuffer cmd)
{
    unsigned width, height;
    vk::TargetSize(vk::currentTarget, width, height);
    VkViewport viewport = {(float)state.viewport[0], (float)state.viewport[1], (float)state.viewport[2],
                           (float)state.viewport[3], 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    // the scissor's rectangle, or the target's when it's off, inside the target
    int x0 = 0, y0 = 0, x1 = width, y1 = height;
    if (state.scissor)
    {
        x0 = state.scissorRect[0] > 0 ? state.scissorRect[0] : 0;
        y0 = state.scissorRect[1] > 0 ? state.scissorRect[1] : 0;
        x1 = state.scissorRect[0] + state.scissorRect[2];
        y1 = state.scissorRect[1] + state.scissorRect[3];
        if (x1 > (int)width)
            x1 = width;
        if (y1 > (int)height)
            y1 = height;
        if (x1 < x0)
            x1 = x0;
        if (y1 < y0)
            y1 = y0;
    }
    VkRect2D scissor = {{x0, y0}, {(uint32_t)(x1 - x0), (uint32_t)(y1 - y0)}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    // glPolygonOffset(-0.15625, -0.015625) (RQES2Misc.cpp's rqInit): factor, then units
    vkCmdSetDepthBiasEnable(cmd, state.depthBias);
    vkCmdSetDepthBias(cmd, -0.015625f, 0.0f, -0.15625f);
    vkCmdSetDepthTestEnable(cmd, state.depthTest);
    vkCmdSetDepthWriteEnable(cmd, state.depthWrite);
    vkCmdSetDepthCompareOp(cmd, state.depthOp);
    vkCmdSetStencilTestEnable(cmd, state.stencil);
    vkCmdSetStencilOp(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.fail, state.pass, state.depthFail, state.stencilOp);
    vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilMask);
    vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilWriteMask);
    vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilRef);
    // RQES2State.cpp's es2SetCull: on while the mode isn't RCM_None and rqDisableCull hasn't turned it off
    VkCullModeFlags cull = VK_CULL_MODE_NONE;
    if (state.cullMode != RCM_None && !state.cullDisabled)
    {
        switch (state.cullMode)
        {
        case RCM_Front:
            cull = VK_CULL_MODE_FRONT_BIT;
            break;
        case RCM_Back:
            cull = VK_CULL_MODE_BACK_BIT;
            break;
        case RCM_All:
            cull = VK_CULL_MODE_FRONT_AND_BACK;
            break;
        default:
            break;
        }
    }
    vkCmdSetCullMode(cmd, cull);
    // GL's counter-clockwise is Vulkan's clockwise here (RQVK.h: nothing is flipped)
    vkCmdSetFrontFace(cmd, state.winding == WO_CCW ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
}

}  // namespace

namespace vk {

void InvalidateState()
{
    dynamicDirty = true;
    boundPipeline = VK_NULL_HANDLE;
}

bool PrepareDraw(VKShader *shader, VkPrimitiveTopology topology, const uint32_t *strides, const VkFormat *formats)
{
    if (!shader || !shader->vertexModule || !shader->pixelModule || state.viewport[2] <= 0 || state.viewport[3] <= 0)
        return false;
    VkCommandBuffer cmd = Cmd();
    bool hasDepth = TargetDepth(currentTarget) != NULL;
    // the back buffer's samples (PC's Antialiasing), a render target's one
    VkSampleCountFlagBits samples = currentTarget ? VK_SAMPLE_COUNT_1_BIT : BackSamples();
    std::string key;
    key.reserve(64);
    key.append((const char *)&shader->id, sizeof(shader->id));
    key.append((const char *)&topology, sizeof(topology));
    key.push_back((char)hasDepth);
    key.push_back((char)samples);
    key.push_back((char)state.blend);
    if (state.blend)
    {
        key.push_back((char)state.src);
        key.push_back((char)state.dst);
        key.push_back((char)state.srcAlpha);
        key.push_back((char)state.dstAlpha);
    }
    key.push_back((char)state.colorWriteMask);
    for (int i = 0; i < VAT_MAX; i++)
    {
        key.append((const char *)&formats[i], sizeof(formats[i]));
        if (formats[i] != VK_FORMAT_UNDEFINED)
            key.append((const char *)&strides[i], sizeof(strides[i]));
    }
    VkPipeline &pipeline = pipelines[key];
    if (!pipeline)
        pipeline = MakePipeline(shader, topology, strides, formats, hasDepth, samples);
    if (!pipeline)
        return false;
    if (pipeline != boundPipeline)
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        boundPipeline = pipeline;
    }
    if (dynamicDirty)
    {
        SetDynamicState(cmd);
        dynamicDirty = false;
    }

    // the shader's uniforms (copied into the frame's ring when they've changed) and its textures
    VkDescriptorBufferInfo uniforms = {};
    VkDescriptorImageInfo images[3];
    VkWriteDescriptorSet writes[4];
    uint32_t numWrites = 0;
    if (!shader->block.empty())
    {
        if (shader->blockDirty || shader->blockFrame != vkFrameSerial)
        {
            VKSlice slice = Allocate(shader->block.size(), properties.limits.minUniformBufferOffsetAlignment);
            memcpy(slice.mapped, Data(shader->block), shader->block.size());
            shader->blockBuffer = slice.buffer;
            shader->blockOffset = slice.offset;
            shader->blockFrame = vkFrameSerial;
            shader->blockDirty = false;
        }
        uniforms.buffer = shader->blockBuffer;
        uniforms.offset = shader->blockOffset;
        uniforms.range = shader->block.size();
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &uniforms;
        writes[numWrites++] = write;
    }
    for (unsigned slot = 0; slot < 3; slot++)
    {
        if (!(shader->samplerMask & (1u << slot)))
            continue;
        TextureDescriptor(slot, images[slot]);
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = 1 + slot;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &images[slot];
        writes[numWrites++] = write;
    }
    if (numWrites)
        cmdPushDescriptorSet(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, numWrites, writes);
    return true;
}

// ---- what the target commands (RQVKTexture.cpp) set of GL's state ----

void SetViewport(int x, int y, int width, int height)
{
    state.viewport[0] = x;
    state.viewport[1] = y;
    state.viewport[2] = width;
    state.viewport[3] = height;
    dynamicDirty = true;
}

void SetScissor(bool enabled, int x, int y, int width, int height)
{
    state.scissor = enabled;
    state.scissorRect[0] = x;
    state.scissorRect[1] = y;
    state.scissorRect[2] = width;
    state.scissorRect[3] = height;
    dynamicDirty = true;
}

// glClear's: the scissor's rectangle when it's on, and the depth and stencil write masks
bool ClearRect(int &x, int &y, int &width, int &height)
{
    if (!state.scissor)
        return false;
    x = state.scissorRect[0];
    y = state.scissorRect[1];
    width = state.scissorRect[2];
    height = state.scissorRect[3];
    return true;
}

bool DepthWriteEnabled() { return state.depthWrite; }
uint32_t StencilWriteMask() { return state.stencilWriteMask; }

void TargetChanged() { dynamicDirty = true; }

}  // namespace vk

// ---- the commands ----

void RQ_Command_rqSetWindingOrder(char *&qData)
{
    state.winding = (RQWindingOrder)RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqEnableBlend(char *&qData) { state.blend = RQ_PopFromQueue<unsigned int>(qData) != 0; }

void RQ_Command_rqEnableDepthRead(char *&qData)
{
    state.depthTest = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqEnableDepthWrite(char *&qData)
{
    state.depthWrite = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqSetZBias(char *&qData)
{
    state.depthBias = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqBlendFunc(char *&qData)
{
    state.src = FactorFromRQ((RQBlendFactor)RQ_PopFromQueue<unsigned int>(qData));
    state.dst = FactorFromRQ((RQBlendFactor)RQ_PopFromQueue<unsigned int>(qData));
    // RQES2State.cpp's: the multiplicative blend (zero, 1 - source colour) blends alpha with (one, one) instead
    if (state.src == VK_BLEND_FACTOR_ZERO && state.dst == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR)
    {
        state.srcAlpha = VK_BLEND_FACTOR_ONE;
        state.dstAlpha = VK_BLEND_FACTOR_ONE;
    }
    // the shadow camera's invert pass (inverse destination, zero): invert RGB, preserve the silhouette alpha
    else if (state.src == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR && state.dst == VK_BLEND_FACTOR_ZERO)
    {
        state.srcAlpha = VK_BLEND_FACTOR_ZERO;
        state.dstAlpha = VK_BLEND_FACTOR_ONE;
    }
    else
    {
        state.srcAlpha = state.src;
        state.dstAlpha = state.dst;
    }
}

void RQ_Command_rqDepthFunc(char *&qData)
{
    state.depthOp = CompareFromRQ((RQDepthFunc)RQ_PopFromQueue<unsigned int>(qData));
    dynamicDirty = true;
}

void RQ_Command_rqEnableStencil(char *&qData)
{
    state.stencil = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqStencilFunc(char *&qData)
{
    state.stencilOp = CompareFromRQ((RQDepthFunc)RQ_PopFromQueue<unsigned int>(qData));
    state.stencilRef = RQ_PopFromQueue<unsigned int>(qData);
    state.stencilMask = RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqStencilOp(char *&qData)
{
    state.fail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.depthFail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.pass = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    dynamicDirty = true;
}

void RQ_Command_rqStencilWriteMask(char *&qData)
{
    state.stencilWriteMask = RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

// a part of the pipeline, as the blend is
void RQ_Command_rqColorWriteMask(char *&qData) { state.colorWriteMask = RQ_PopFromQueue<unsigned int>(qData) & 0xf; }

void RQ_Command_rqSetCull(char *&qData)
{
    state.cullMode = (RQCullMode)RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqDisableCull(char *&qData)
{
    state.cullDisabled = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

// Qualcomm's fixed-function alpha test, which RQES2State.cpp sets where the GPU has it: the shaders test alpha
// themselves (AlphaTestRef), as on a desktop GL
void RQ_Command_rqSetAlphaTest(char *&qData)
{
    RQ_PopFromQueue<unsigned int>(qData);
    RQ_PopFromQueue<float>(qData);
}
