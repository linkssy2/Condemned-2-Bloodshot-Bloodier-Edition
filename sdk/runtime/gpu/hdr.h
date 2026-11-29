#pragma once
#include <atomic>

namespace gpu {

enum class HdrState { Unsupported, DisabledInSystem, Available, Active, Failed };
struct HdrStatus { HdrState state = HdrState::Unsupported; };

// Renderer-owned status, read by host settings without touching GPU objects.
inline std::atomic<HdrState> g_hdr_state{HdrState::Unsupported};
inline HdrStatus GetHdrStatus() { return {g_hdr_state.load(std::memory_order_relaxed)}; }
inline bool HdrActive() { return GetHdrStatus().state == HdrState::Active; }

}  // namespace gpu
