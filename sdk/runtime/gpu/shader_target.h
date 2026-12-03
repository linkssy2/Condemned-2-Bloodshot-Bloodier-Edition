#pragma once
#include <cstddef>
#include <cstdint>

namespace gpu {
// XEX renderer bindings, shared by translation and compilation.
enum class ShaderTarget : uint8_t { Dxil, Dxbc, Spirv };
constexpr size_t kShaderTargets = 3;
constexpr uint32_t kDxbcSamplers = 16;
constexpr uint32_t kDxbcVertexSlot = 32;
constexpr uint32_t kSpirvPixelFloats = 6;
constexpr uint32_t kSpirvVertexBinding = 16;
constexpr uint32_t kSpirvPassTexture = 16;
constexpr uint32_t kSpirvPassSampler = 32;
constexpr uint32_t kSpirvPassStorage = 48;
constexpr uint32_t kSpirvSamplerBinding = 64;
constexpr bool ValidShaderTarget(ShaderTarget target) {
    return size_t(target) < kShaderTargets;
}
}  // namespace gpu
