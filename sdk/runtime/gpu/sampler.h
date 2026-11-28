#pragma once
#include <algorithm>
#include <bit>
#ifdef _WIN32
#include <d3d12.h>
#else
#include "gpu/native_d3d12.h"
#endif
#include "gpu/shaders.h"
#include "gpu/xenos_format.h"

namespace gpu {

inline D3D12_TEXTURE_ADDRESS_MODE SamplerAddressMode(uint32_t clamp) {
    switch (clamp) {
        case 0: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        case 1: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        case 3:
        case 5:
        case 7: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
        case 6: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        default: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    }
}

// The instruction's explicit filters take precedence over the fetch constant.
inline D3D12_SAMPLER_DESC MakeSamplerDesc(const TextureBinding& b, const uint32_t fetch[6], uint32_t setting) {
    xenos::TextureFetch t = xenos::DecodeTextureFetch(fetch);
    uint32_t mag = b.mag != kFilterFromFetch ? b.mag : t.mag_filter;
    uint32_t min = b.min != kFilterFromFetch ? b.min : t.min_filter;
    uint32_t mip = b.mip != kFilterFromFetch ? b.mip : t.mip_filter;
    // The setting replaces the title's: 0 off, else 2 to 16 as a level of 2 to 5.
    uint32_t aniso = std::min<uint32_t>(std::bit_width(std::max(setting, 1u)), 5);
    D3D12_SAMPLER_DESC d{};
    // Anisotropic filtering would discard either requested point filter.
    if (aniso > 1 && (min & 1) && (mag & 1)) {
        d.Filter = D3D12_FILTER_ANISOTROPIC;
        d.MaxAnisotropy = 1u << (aniso - 1);
    } else {
        d.Filter = D3D12_ENCODE_BASIC_FILTER(min & 1 ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
                                             mag & 1 ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
                                             mip == 1 ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
                                             D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    }
    d.AddressU = SamplerAddressMode(t.clamp[0]);
    d.AddressV = SamplerAddressMode(t.clamp[1]);
    d.AddressW = SamplerAddressMode(t.clamp[2]);
    d.MipLODBias = t.lod_bias / 32.0f;
    d.MinLOD = float(t.mip_min);
    // The base map filter samples level mip_min alone.
    d.MaxLOD = mip == 2 ? float(t.mip_min) + 0.25f : float(t.mip_max);
    return d;
}

} // namespace gpu
