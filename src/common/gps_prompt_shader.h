#pragma once
#include "gpu/xenos_format.h"
#include "input.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace condemned2 {
inline constexpr uint8_t kGpsPromptTexture = 1;
using GpsSnapshotReader = GpsPromptSnapshot (*)();
// Configured before renderer/translation workers start; shader preparation has
// no live input provider and retains the original Xbox controller texture.
// Runtime snapshots select keyboard bindings or matching controller bitmap art.
void SetGpsPromptSnapshotReader(GpsSnapshotReader reader);
bool GpsPromptProgram(const uint32_t* code, size_t dwords);
bool GpsPromptTexture(const xenos::TextureFetch& texture);
void DecodeGpsPromptTexture(const xenos::TextureFetch& texture, uint32_t face, uint32_t level,
                            const std::vector<uint8_t>& rows, uint32_t pitch, uint8_t& flags);
void FillGpsPromptConstants(float* constants);
std::string GpsPromptDeclarations();
std::string GpsPromptShader(uint32_t texture);
}
