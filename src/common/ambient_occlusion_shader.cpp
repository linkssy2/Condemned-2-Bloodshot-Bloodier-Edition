#include "ambient_occlusion_shader.h"
#include "cacao_shader.h"
#include <cstring>
namespace condemned2 {
std::string AmbientOcclusionShader(const char* entry, int, gpu::ShaderTarget target) {
    if (!entry) return {};
    for (const auto* allowed : {"ResolveDepth", "ResolveDepthMS", "FFX_CACAO_PrepareNativeDepthsAndMips",
            "FFX_CACAO_PrepareNativeNormals", "FFX_CACAO_GenerateQ0", "FFX_CACAO_GenerateQ1",
            "FFX_CACAO_GenerateQ2", "FFX_CACAO_EdgeSensitiveBlur2", "FFX_CACAO_Apply", "FFX_CACAO_NonSmartApply"}) {
        if (!std::strcmp(entry, allowed)) {
            // FXC's strict IEEE mode cannot combine precise expressions with
            // minimum-precision types. Keep arithmetic precise using full floats.
            const char* precision = target == gpu::ShaderTarget::Dxbc ?
                "#define min16float float\n#define min16float2 float2\n#define min16float3 float3\n#define min16float4 float4\n" : "";
            const char* image_format = target == gpu::ShaderTarget::Spirv ?
                "#define C2_IMAGE_FORMAT(x) [[vk::image_format(x)]]\n" : "#define C2_IMAGE_FORMAT(x)\n";
            return std::string(precision) + image_format + "#define " + entry + " main\n" + kCacaoShader;
        }
    }
    return {};
}
}
