#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "gpu/shader_target.h"
namespace gpu {
// A small ordered compute effect. Texture -1 is the supplied depth surface.
// The renderer owns all native resources and executes on its drawing thread.
struct EffectTexture { DXGI_FORMAT format; uint32_t width, height, mips, layers; };
struct EffectView { int texture = -2; uint32_t mip = 0, first = 0, layers = 1; };
struct EffectDispatch {
    uint32_t shader = 0, constants = 0, x = 1, y = 1, z = 1;
    std::array<EffectView,2> reads;
    std::array<EffectView,4> writes;
};
struct ComputeEffect {
    uint64_t id = 0;
    std::vector<EffectTexture> textures;
    std::vector<std::vector<uint8_t>> constants;
    std::vector<EffectDispatch> dispatches;
    std::string (*shader)(uint32_t,ShaderTarget) = nullptr;
    uint32_t shader_count = 0, output = 0;
};
}
