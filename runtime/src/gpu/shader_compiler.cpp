// GLSL -> SPIR-V with glslang (linked statically).
#include "oncecall.h"
#include "shader_translator.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>

// SPIR-V for the device's Vulkan version (1.1 drivers do not take SPIR-V 1.6)
static int s_vkMinor = 3;
void ShaderCompilerSetVulkanVersion(int minor) { s_vkMinor = minor; }
static void SetTargets(glslang::TShader& shader)
{
    if (s_vkMinor >= 3) { shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3); shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6); }
    else if (s_vkMinor == 2) { shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2); shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5); }
    else { shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1); shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3); }
}

#ifdef BO3_HAVE_SPIRV_OPT
#include <spirv-tools/optimizer.hpp>
// spirv-opt over the translated shader. The raw output of glslang is a wall of loads and stores of private variables (every Xenos instruction goes
// through vres / sres / r[n]); optimised it is ~40% smaller (stores -73%), which is what the driver / Metal compiler have to chew on, and it runs faster.
// spirv-opt skips its memory passes when the module declares SPV_KHR_float_controls (not on its allow list), so that one OpExtension line is taken out
// for the run and put back after; the capability and the execution mode stay, which also keeps it from folding floating-point maths (inf / nan matter).
static void OptimizeSpirv(std::vector<uint32_t>& spv)
{
    const char* mode = getenv("BO3_SPIRV_OPT");   // perf (default) / size / off
    if (mode && !strcmp(mode, "off")) return;
    if (spv.size() < 6) return;
    std::vector<uint32_t> ext;   // the removed OpExtension, to be put back
    {
        size_t o = 5;
        for (size_t i = 5; i < spv.size();)
        {
            const uint32_t n = spv[i] >> 16, op = spv[i] & 0xFFFF;
            if (n == 0 || i + n > spv.size()) return;
            bool drop = false;
            if (op == 10 && n >= 2)   // OpExtension
            {
                char name[64] = {};
                memcpy(name, &spv[i + 1], std::min<size_t>(sizeof(name) - 1, (n - 1) * 4));
                drop = !strcmp(name, "SPV_KHR_float_controls");
                if (drop) ext.assign(spv.begin() + i, spv.begin() + i + n);
            }
            if (!drop) { if (o != i) std::copy(spv.begin() + i, spv.begin() + i + n, spv.begin() + o); o += n; }
            i += n;
        }
        spv.resize(o);
    }
    const spv_target_env env = s_vkMinor >= 3 ? SPV_ENV_VULKAN_1_3 : s_vkMinor == 2 ? SPV_ENV_VULKAN_1_2 : SPV_ENV_VULKAN_1_1;
    spvtools::Optimizer o(env);
    o.SetMessageConsumer([](spv_message_level_t, const char*, const spv_position_t&, const char*) {});
    if (mode && !strcmp(mode, "size")) o.RegisterSizePasses(); else o.RegisterPerformancePasses();
    spvtools::OptimizerOptions oo;
    oo.set_run_validator(false);
    std::vector<uint32_t> out;
    if (o.Run(spv.data(), spv.size(), &out, oo) && !out.empty()) spv.swap(out);
    if (!ext.empty())
    {
        // after the last OpCapability
        size_t at = 5;
        for (size_t i = 5; i < spv.size();)
        {
            const uint32_t n = spv[i] >> 16, op = spv[i] & 0xFFFF;
            if (n == 0) break;
            if (op != 17) { at = i; break; }
            i += n;
            at = i;
        }
        spv.insert(spv.begin() + at, ext.begin(), ext.end());
    }
}
#endif

bool CompileGlsl(bool pixel, const std::string& glsl, std::vector<uint32_t>& spirv, std::string& error)
{
    static HostOnceFlag init;
    HostCallOnce(init, [] { glslang::InitializeProcess(); });
    EShLanguage stage = pixel ? EShLangFragment : EShLangVertex;
    glslang::TShader shader(stage);
    const char* src = glsl.c_str();
    shader.setStrings(&src, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
    SetTargets(shader);
    EShMessages msgs = EShMessages(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader.parse(GetDefaultResources(), 460, false, msgs))
    {
        error = shader.getInfoLog();
        return false;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(msgs))
    {
        error = program.getInfoLog();
        return false;
    }
    spirv.clear();
    glslang::SpvOptions opt;
    opt.disableOptimizer = false;
    opt.optimizeSize = opt.optimizePerformance = false;   // (glslang's own spirv-opt run does nothing here: see OptimizeSpirv)
    glslang::GlslangToSpv(*program.getIntermediate(stage), spirv, &opt);
    if (!spirv.empty() && !getenv("BO3_SPIRV_NAMES"))
    {
        // debug names (OpSource / OpName / OpMemberName ...: a tenth of the words, nothing reads them) out; the ids stay as they are
        size_t o = 5;
        for (size_t i = 5; i < spirv.size();)
        {
            const uint32_t n = spirv[i] >> 16, op = spirv[i] & 0xFFFF;
            if (n == 0 || i + n > spirv.size()) { o = 0; break; }
            const bool debug = op == 3 || op == 4 || op == 5 || op == 6 || op == 7 || op == 8;
            if (!debug) { if (o != i) std::copy(spirv.begin() + i, spirv.begin() + i + n, spirv.begin() + o); o += n; }
            i += n;
        }
        if (o) spirv.resize(o);
    }
#ifdef BO3_HAVE_SPIRV_OPT
    if (!spirv.empty()) OptimizeSpirv(spirv);
#endif
    return !spirv.empty();
}

// Generic stage compile (0 = vertex, 1 = fragment, 2 = geometry), used for the renderer's
// fixed geometry shaders.
bool CompileGlslStage(int stageIndex, const std::string& glsl, std::vector<uint32_t>& spirv, std::string& error)
{
    static HostOnceFlag init;
    HostCallOnce(init, [] { glslang::InitializeProcess(); });
    EShLanguage stage = stageIndex == 3 ? EShLangCompute : stageIndex == 2 ? EShLangGeometry : stageIndex == 1 ? EShLangFragment : EShLangVertex;
    glslang::TShader shader(stage);
    const char* src = glsl.c_str();
    shader.setStrings(&src, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
    SetTargets(shader);
    EShMessages msgs = EShMessages(EShMsgSpvRules | EShMsgVulkanRules);
    if (!shader.parse(GetDefaultResources(), 460, false, msgs)) { error = shader.getInfoLog(); return false; }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(msgs)) { error = program.getInfoLog(); return false; }
    spirv.clear();
    glslang::GlslangToSpv(*program.getIntermediate(stage), spirv);
    return !spirv.empty();
}
