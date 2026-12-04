// FidelityFX Super Resolution 1 as two compute passes (see fsr.h). The shader code is AMD's, unmodified
// (ffx_a.h / ffx_fsr1.h, MIT license, runtime/src/gpu/fsr/LICENSE.txt); the glue below follows their GLSL sample.
#include "fsr.h"
#include "../log.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

bool CompileGlslStage(int stage, const std::string& glsl, std::vector<uint32_t>& spirv, std::string& error);   // (shader_compiler.cpp)

namespace
{
const char kFfxA[] =
#include "fsr/ffx_a.inc"
;
const char kFfxFsr1[] =
#include "fsr/ffx_fsr1.inc"
;

// the common part: version, AMD's defines, bindings
const char kHead[] =
    "#version 450\n"
    "#define A_GPU 1\n"
    "#define A_GLSL 1\n";

const char kBindings[] =
    "layout(set = 0, binding = 0) uniform sampler2D InputTexture;\n"
    "layout(set = 0, binding = 1, rgba8) uniform writeonly image2D OutputTexture;\n"
    "layout(push_constant) uniform Push { uvec4 Const0; uvec4 Const1; uvec4 Const2; uvec4 Const3; } pc;\n"
    "layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;\n";

const char kEasuMain[] =
    "#define FSR_EASU_F 1\n"
    "AF4 FsrEasuRF(AF2 p) { return AF4(textureGather(InputTexture, p, 0)); }\n"
    "AF4 FsrEasuGF(AF2 p) { return AF4(textureGather(InputTexture, p, 1)); }\n"
    "AF4 FsrEasuBF(AF2 p) { return AF4(textureGather(InputTexture, p, 2)); }\n";

const char kEasuTail[] =
    "void CurrFilter(AU2 pos)\n"
    "{\n"
    "    AF3 c;\n"
    "    FsrEasuF(c, pos, pc.Const0, pc.Const1, pc.Const2, pc.Const3);\n"
    "    imageStore(OutputTexture, ASU2(pos), AF4(c, 1.0));\n"
    "}\n"
    "void main()\n"
    "{\n"
    "    AU2 gxy = ARmp8x8(gl_LocalInvocationID.x) + AU2(gl_WorkGroupID.x << 4u, gl_WorkGroupID.y << 4u);\n"
    "    CurrFilter(gxy);\n"
    "    gxy.x += 8u; CurrFilter(gxy);\n"
    "    gxy.y += 8u; CurrFilter(gxy);\n"
    "    gxy.x -= 8u; CurrFilter(gxy);\n"
    "}\n";

const char kRcasMain[] =
    "#define FSR_RCAS_F 1\n"
    "AF4 FsrRcasLoadF(ASU2 p) { return AF4(texelFetch(InputTexture, p, 0)); }\n"
    "void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}\n";

const char kRcasTail[] =
    "void CurrFilter(AU2 pos)\n"
    "{\n"
    "    AF3 c;\n"
    "    FsrRcasF(c.r, c.g, c.b, pos, pc.Const0);\n"
    "    imageStore(OutputTexture, ASU2(pos), AF4(c, 1.0));\n"
    "}\n"
    "void main()\n"
    "{\n"
    "    AU2 gxy = ARmp8x8(gl_LocalInvocationID.x) + AU2(gl_WorkGroupID.x << 4u, gl_WorkGroupID.y << 4u);\n"
    "    CurrFilter(gxy);\n"
    "    gxy.x += 8u; CurrFilter(gxy);\n"
    "    gxy.y += 8u; CurrFilter(gxy);\n"
    "    gxy.x -= 8u; CurrFilter(gxy);\n"
    "}\n";

constexpr uint32_t kSlots = 2;   // frames in flight (renderer.cpp kFrames)

struct Fsr
{
    bool tried = false, ok = false;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline easu = VK_NULL_HANDLE, rcas = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet sets[kSlots][2] = {};   // [slot][0 = EASU, 1 = RCAS]
    VkImageObj a[kSlots], b[kSlots];        // EASU output, RCAS output
    // images replaced by a resize still belong to frames in flight: destroyed a few calls later
    struct Old { VkImageObj img; int age; };
    std::vector<Old> graveyard;
} s_fsr;

VkPipeline MakePipeline(const std::string& src, const char* what)
{
    std::vector<uint32_t> spv;
    std::string err;
    if (!CompileGlslStage(3, src, spv, err)) { LogError("fsr: %s shader: %s", what, err.c_str()); return VK_NULL_HANDLE; }
    VkShaderModuleCreateInfo mi{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    mi.codeSize = spv.size() * 4;
    mi.pCode = spv.data();
    VkShaderModule mod;
    if (vkCreateShaderModule(g_vk.device, &mi, nullptr, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkComputePipelineCreateInfo ci{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    ci.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main", nullptr };
    ci.layout = s_fsr.layout;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(g_vk.device, g_vk.pipelineCache, 1, &ci, nullptr, &p) != VK_SUCCESS) p = VK_NULL_HANDLE;
    vkDestroyShaderModule(g_vk.device, mod, nullptr);
    return p;
}

bool Init()
{
    s_fsr.tried = true;
    VkDescriptorSetLayoutBinding bd[2] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr } };
    VkDescriptorSetLayoutCreateInfo li{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    li.bindingCount = 2;
    li.pBindings = bd;
    if (vkCreateDescriptorSetLayout(g_vk.device, &li, nullptr, &s_fsr.setLayout) != VK_SUCCESS) return false;
    VkPushConstantRange pr{ VK_SHADER_STAGE_COMPUTE_BIT, 0, 64 };
    VkPipelineLayoutCreateInfo pl{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &s_fsr.setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(g_vk.device, &pl, nullptr, &s_fsr.layout) != VK_SUCCESS) return false;

    std::string easu = std::string(kHead) + kBindings + kFfxA + kEasuMain + kFfxFsr1 + kEasuTail;
    std::string rcas = std::string(kHead) + kBindings + kFfxA + kRcasMain + kFfxFsr1 + kRcasTail;
    s_fsr.easu = MakePipeline(easu, "EASU");
    s_fsr.rcas = MakePipeline(rcas, "RCAS");
    if (!s_fsr.easu || !s_fsr.rcas) return false;

    VkSamplerCreateInfo sci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(g_vk.device, &sci, nullptr, &s_fsr.sampler) != VK_SUCCESS) return false;

    VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSlots * 2 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSlots * 2 } };
    VkDescriptorPoolCreateInfo dp{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    dp.maxSets = kSlots * 2;
    dp.poolSizeCount = 2;
    dp.pPoolSizes = ps;
    if (vkCreateDescriptorPool(g_vk.device, &dp, nullptr, &s_fsr.pool) != VK_SUCCESS) return false;
    VkDescriptorSetLayout ls[kSlots * 2];
    for (auto& l : ls) l = s_fsr.setLayout;
    VkDescriptorSetAllocateInfo ai{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    ai.descriptorPool = s_fsr.pool;
    ai.descriptorSetCount = kSlots * 2;
    ai.pSetLayouts = ls;
    VkDescriptorSet all[kSlots * 2];
    if (vkAllocateDescriptorSets(g_vk.device, &ai, all) != VK_SUCCESS) return false;
    for (uint32_t i = 0; i < kSlots; i++) { s_fsr.sets[i][0] = all[i * 2]; s_fsr.sets[i][1] = all[i * 2 + 1]; }
    Log("fsr: FidelityFX Super Resolution 1 ready");
    return true;
}

// an output image of the wanted size for this slot (a resize retires the old one)
void EnsureImage(VkImageObj& img, uint32_t w, uint32_t h)
{
    if (img.image && img.width == w && img.height == h) return;
    if (img.image) s_fsr.graveyard.push_back({ img, 0 });
    img = VkCreateImage(w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
}

uint32_t Bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

void Bind(VkCommandBuffer cmd, VkDescriptorSet set, VkImageView in, VkImageLayout inLayout, VkImageView out)
{
    VkDescriptorImageInfo di[2] = { { s_fsr.sampler, in, inLayout }, { VK_NULL_HANDLE, out, VK_IMAGE_LAYOUT_GENERAL } };
    VkWriteDescriptorSet w[2]{};
    w[0] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &di[0], nullptr, nullptr };
    w[1] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &di[1], nullptr, nullptr };
    vkUpdateDescriptorSets(g_vk.device, 2, w, 0, nullptr);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_fsr.layout, 0, 1, &set, 0, nullptr);
}
}

VkImage FsrRecord(VkCommandBuffer cmd, VkImageObj& src, uint32_t srcW, uint32_t srcH, uint32_t dstW, uint32_t dstH,
                  uint32_t slot, float sharpness)
{
    if (!s_fsr.tried) s_fsr.ok = Init();
    if (!s_fsr.ok || !src.view || !dstW || !dstH) return VK_NULL_HANDLE;
    slot %= kSlots;
    for (size_t i = 0; i < s_fsr.graveyard.size();)
        if (++s_fsr.graveyard[i].age > 8) { VkDestroyImage(s_fsr.graveyard[i].img); s_fsr.graveyard.erase(s_fsr.graveyard.begin() + i); }
        else i++;
    EnsureImage(s_fsr.a[slot], dstW, dstH);
    const bool rcas = sharpness >= 0.0f;
    if (rcas) EnsureImage(s_fsr.b[slot], dstW, dstH);

    // EASU: src (sampled) -> a
    VkTransition(cmd, src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkTransition(cmd, s_fsr.a[slot], VK_IMAGE_LAYOUT_GENERAL);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_fsr.easu);
    Bind(cmd, s_fsr.sets[slot][0], src.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, s_fsr.a[slot].view);
    {
        // FsrEasuCon (ffx_fsr1.h): viewport sizes in the input, the input resource's size, the output size
        const float vx = float(srcW), vy = float(srcH), ix = float(src.width), iy = float(src.height), ox = float(dstW), oy = float(dstH);
        uint32_t c[16] = {
            Bits(vx / ox), Bits(vy / oy), Bits(0.5f * vx / ox - 0.5f), Bits(0.5f * vy / oy - 0.5f),
            Bits(1.0f / ix), Bits(1.0f / iy), Bits(1.0f / ix), Bits(-1.0f / iy),
            Bits(-1.0f / ix), Bits(2.0f / iy), Bits(1.0f / ix), Bits(2.0f / iy),
            Bits(0.0f / ix), Bits(4.0f / iy), 0, 0 };
        vkCmdPushConstants(cmd, s_fsr.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 64, c);
    }
    vkCmdDispatch(cmd, (dstW + 15) / 16, (dstH + 15) / 16, 1);
    VkImageObj* out = &s_fsr.a[slot];
    VkTransition(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);   // (as the caller left it)

    if (rcas)
    {
        // RCAS: a -> b (FsrRcasCon: the sharpness in stops, as a float; the half-precision half is unused here)
        VkTransition(cmd, s_fsr.a[slot], VK_IMAGE_LAYOUT_GENERAL);   // (a barrier: the EASU writes before the RCAS reads)
        VkImageMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        mb.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
        mb.oldLayout = mb.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        mb.srcQueueFamilyIndex = mb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        mb.image = s_fsr.a[slot].image;
        mb.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.imageMemoryBarrierCount = 1;
        dep.pImageMemoryBarriers = &mb;
        VkCmdBarrier2(cmd, &dep);
        VkTransition(cmd, s_fsr.b[slot], VK_IMAGE_LAYOUT_GENERAL);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_fsr.rcas);
        Bind(cmd, s_fsr.sets[slot][1], s_fsr.a[slot].view, VK_IMAGE_LAYOUT_GENERAL, s_fsr.b[slot].view);
        uint32_t c[16] = { Bits(std::exp2(-sharpness)), 0, 0, 0 };
        vkCmdPushConstants(cmd, s_fsr.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 64, c);
        vkCmdDispatch(cmd, (dstW + 15) / 16, (dstH + 15) / 16, 1);
        out = &s_fsr.b[slot];
    }
    VkTransition(cmd, *out, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return out->image;
}
