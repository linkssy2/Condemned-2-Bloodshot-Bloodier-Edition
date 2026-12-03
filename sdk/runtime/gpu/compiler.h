#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "gpu/shader_target.h"

// DXIL/SPIR-V through DXC; DXBC through Windows FXC. Each target has its own cache.
namespace gpu {

bool CompileHlsl(const std::string& hlsl, const wchar_t* profile, std::vector<uint8_t>& dxil,
                 ShaderTarget target = ShaderTarget::Dxil);
// Cached bytecode only: false when the compiler is needed.
bool FindHlsl(const std::string& hlsl, const wchar_t* profile, std::vector<uint8_t>& dxil,
              ShaderTarget target = ShaderTarget::Dxil);
// Offline preparation: flush and verify every cached result reached disk.
bool FlushShaderCache(size_t& entries, std::string& error, ShaderTarget target = ShaderTarget::Dxil);

// runs job on a shader build thread
void Post(std::function<void()> job);

// fast 64 bit hash for the caches
uint64_t Hash64(const void* data, size_t n, uint64_t seed = 0);

}  // namespace gpu
