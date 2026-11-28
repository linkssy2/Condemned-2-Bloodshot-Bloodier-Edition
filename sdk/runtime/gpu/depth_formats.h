#pragma once
#include <cstdint>
#ifdef _WIN32
#include <dxgiformat.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <vkd3d_windows.h>
#include <vkd3d_dxgiformat.h>
#endif

namespace gpu {

// RB_DEPTH_INFO distinguishes fixed 24-bit depth from the guest's float24 depth.
// Preserve fixed-depth precision and constant polygon-bias units on the host.
constexpr DXGI_FORMAT DepthViewFormat(uint32_t native_format) {
    return native_format == 0 ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
}

constexpr DXGI_FORMAT DepthResourceFormat(DXGI_FORMAT view) {
    if (view == DXGI_FORMAT_D24_UNORM_S8_UINT) return DXGI_FORMAT_R24G8_TYPELESS;
    if (view == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) return DXGI_FORMAT_R32G8X24_TYPELESS;
    return DXGI_FORMAT_UNKNOWN;
}

constexpr DXGI_FORMAT DepthReadFormat(DXGI_FORMAT view) {
    if (view == DXGI_FORMAT_D24_UNORM_S8_UINT) return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    if (view == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    return DXGI_FORMAT_UNKNOWN;
}

}  // namespace gpu
