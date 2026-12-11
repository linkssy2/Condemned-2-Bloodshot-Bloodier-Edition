#pragma once
#include <cstdint>

namespace gpu {
inline constexpr uint32_t kSpotShadowSize = 2048;
// Value snapshot queued with the draw; never retain guest scene pointers.
struct SpotShadow {
    uint64_t id = 0;
    uint32_t phase = 0; // 0 native, 1 depth replay, 2 this light's receivers
    bool exclude = false;
    float projection[4]{}; // camera tangents and offsets
    float light[4]{}; // camera-space light xyz and map near plane
    float range[4]{}; // map far plane, tangent, world-space receiver bias
};
inline thread_local SpotShadow current_spot_shadow{};
}
