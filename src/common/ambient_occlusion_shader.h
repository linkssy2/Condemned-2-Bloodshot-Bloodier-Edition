#pragma once
#include "gpu/shader_target.h"
#include <string>

namespace condemned2 {
// Include-free CACAO source, including the game depth resolve.
std::string AmbientOcclusionShader(const char* entry, int quality = 2,
                                  gpu::ShaderTarget target = gpu::ShaderTarget::Dxil);
}
