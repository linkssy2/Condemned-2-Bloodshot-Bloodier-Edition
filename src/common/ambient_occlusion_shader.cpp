#include "ambient_occlusion_shader.h"
#include "xegtao_shader.h"
#include <algorithm>
#include <cstring>

namespace condemned2 {
namespace {
// Integer gather is not advertised for R8_UINT by some D3D12 drivers. Preserve
// the upstream gather lane order using the universally supported integer Load.
constexpr const char* kGatherAO = R"(
uint4 C2GatherAO(Texture2D<uint> textureAO, SamplerState unusedSampler,
                 float2 uv, int2 offset) {
    uint width, height;
    textureAO.GetDimensions(width, height);
    int2 limit = int2(width, height) - 1;
    int2 base = int2(floor(uv * float2(width, height) - 0.5)) + offset;
    return uint4(
        textureAO.Load(int3(clamp(base + int2(0,1), 0, limit), 0)),
        textureAO.Load(int3(clamp(base + int2(1,1), 0, limit), 0)),
        textureAO.Load(int3(clamp(base + int2(1,0), 0, limit), 0)),
        textureAO.Load(int3(clamp(base + int2(0,0), 0, limit), 0)));
}
)";

const std::string& PortableSource() {
    static const std::string source = [] {
        std::string core = kGtaoShader;
        constexpr const char* from = "sourceAOTerm.GatherRed(";
        constexpr const char* to = "C2GatherAO(sourceAOTerm, ";
        size_t pos = 0;
        unsigned count = 0;
        while ((pos = core.find(from, pos)) != std::string::npos) {
            core.replace(pos, std::strlen(from), to);
            pos += std::strlen(to);
            ++count;
        }
        // Fail shader preparation if a vendor update changes this contract.
        return count == 4 ? std::string(kGatherAO) + core : std::string();
    }();
    return source;
}
}
std::string AmbientOcclusionShader(const char* entry, int quality) {
    if (!entry) return {};
    constexpr const char* entries[] = {
        "ResolveDepth", "ResolveDepthMS", "PrefilterDepth", "Main", "Denoise", "DenoiseLast"};
    for (const char* allowed : entries) {
        if (std::strcmp(entry, allowed)) continue;
        const auto& source = PortableSource();
        if (source.empty()) return {};
        return "#define " + std::string(entry) + " main\n#define C2_GTAO_QUALITY " +
            std::to_string(std::clamp(quality, 1, 3)) + "\n" + source;
    }
    return {};
}
}
