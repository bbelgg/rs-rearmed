// Vulkan core: GLSL for Vulkan into SPIR-V 1.3, by Khronos's glslang, linked in. (Files of an earlier one are used again:
// a change of what it is asked for here needs another RSM_SPIRV_FORMAT, vk_cache.c.)
#include "vk_spirv.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

bool rsv_compile(const char *text, bool fragment, rsv_spirv *out, char **err) {
    static std::once_flag once;
    std::call_once(once, [] { glslang::InitializeProcess(); });
    const EShLanguage stage = fragment ? EShLangFragment : EShLangVertex;
    const EShMessages msg = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules);
    glslang::TShader sh(stage);
    sh.setStrings(&text, 1);
    sh.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
    sh.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
    sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
    if (!sh.parse(GetDefaultResources(), 450, false, msg)) {
        *err = strdup(sh.getInfoLog());
        return false;
    }
    glslang::TProgram pr;
    pr.addShader(&sh);
    if (!pr.link(msg)) {
        *err = strdup(pr.getInfoLog());
        return false;
    }
    std::vector<unsigned> code;
    glslang::SpvOptions so;
    so.disableOptimizer = true;
    so.stripDebugInfo = true;
    glslang::GlslangToSpv(*pr.getIntermediate(stage), code, &so);
    out->bytes = code.size() * 4;
    out->code = (uint32_t *)malloc(out->bytes);
    memcpy(out->code, code.data(), out->bytes);
    return true;
}

// (glslang makes its tables of all of GLSL's own names and functions when it is first used: 300 ms, for a shader of 5)
void rsv_compile_ready(void) {
    rsv_spirv r = {};
    char *err = nullptr;
    rsv_compile("#version 450\nvoid main() {}\n", false, &r, &err);
    free(r.code);
    free(err);
}

void rsv_compiler(char *out, size_t n) {
    glslang::Version v = glslang::GetVersion();
    snprintf(out, n, "%d.%d.%d", v.major, v.minor, v.patch);
}
