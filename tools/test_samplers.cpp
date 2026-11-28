#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "gpu/sampler.h"

namespace {
unsigned checks;
void Check(bool okay, const char* message) {
    ++checks;
    if (!okay) { std::fprintf(stderr, "FAIL %u: %s\n", checks, message); std::exit(1); }
}
constexpr std::array<uint32_t, 5> settings{0, 2, 4, 8, 16};
constexpr uint32_t chapter[4][6] = {
    {0x84004802,0x0B6B2053,0x001FE1FF,0x00000D10,0,0x00000218},
    {0x82004802,0x0C88C053,0x001FE0FF,0x00000D10,0,0x00000218},
    {0x84004802,0x0C89C053,0x000FE1FF,0x00000D10,0,0x00000218},
    {0x82004802,0x1B8FF053,0x000FE0FF,0x00000D10,0,0x00000218}
};
}

int main() {
    using namespace gpu;
    TextureBinding binding;
    // Captured loading artwork is point-filtered. Its transparent white padding must
    // not be blended into the final visible texel when the user enables AF.
    for (const auto& fetch : chapter) for (uint32_t setting : settings) {
        const auto d = MakeSamplerDesc(binding, fetch, setting);
        Check(d.Filter == D3D12_FILTER_MIN_MAG_MIP_POINT, "captured chapter art keeps point filtering at every user AF level");
        Check(d.AddressU == D3D12_TEXTURE_ADDRESS_MODE_CLAMP && d.AddressV == D3D12_TEXTURE_ADDRESS_MODE_CLAMP &&
              d.MipLODBias == 0 && d.MinLOD == 0 && d.MaxLOD == 0,
              "captured artwork address and single-mip limits unchanged");
    }

    uint32_t linear[6];std::memcpy(linear, chapter[0], sizeof(linear));
    linear[3] |= 1u << 19 | 1u << 21 | 1u << 23 | 5u << 25;
    for (uint32_t setting : settings) {
        const auto d = MakeSamplerDesc(binding, linear, setting);
        Check(d.Filter == (setting ? D3D12_FILTER_ANISOTROPIC : D3D12_FILTER_MIN_MAG_MIP_LINEAR),
              "linear world textures retain user AF override and Off behavior");
        Check(!setting || d.MaxAnisotropy == setting, "world anisotropy retains exact 2x/4x/8x/16x ratio");
    }
    Check(MakeSamplerDesc(binding, linear, 32).MaxAnisotropy == 16, "anisotropy still clamps to host maximum");

    // Shader instructions override each fetch field independently. Mixed
    // point/linear filtering cannot be represented by an anisotropic sampler.
    constexpr D3D12_FILTER mixed[2][2][2] = {
        {{D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_FILTER_MIN_MAG_POINT_MIP_LINEAR},
         {D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT, D3D12_FILTER_MIN_POINT_MAG_MIP_LINEAR}},
        {{D3D12_FILTER_MIN_LINEAR_MAG_MIP_POINT, D3D12_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR},
         {D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_FILTER_MIN_MAG_MIP_LINEAR}}
    };
    for (uint8_t min = 0; min < 2; ++min) for (uint8_t mag = 0; mag < 2; ++mag) for (uint8_t mip = 0; mip < 2; ++mip) {
        binding.min=min;binding.mag=mag;binding.mip=mip;
        for (uint32_t setting : settings) {
            const auto expected = setting && min && mag ? D3D12_FILTER_ANISOTROPIC : mixed[min][mag][mip];
            Check(MakeSamplerDesc(binding, linear, setting).Filter == expected, "explicit shader filtering wins over linear fetch fields");
            Check(MakeSamplerDesc(binding, chapter[0], setting).Filter == expected, "explicit shader linear filtering may enable AF over point fetch fields");
        }
    }
    binding={};binding.min=0;
    Check(MakeSamplerDesc(binding, linear, 16).Filter == D3D12_FILTER_MIN_POINT_MAG_MIP_LINEAR,
          "explicit point min with inherited linear mag and mip stays mixed");
    binding={};binding.mag=0;
    Check(MakeSamplerDesc(binding, linear, 16).Filter == D3D12_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR,
          "explicit point mag with inherited linear min and mip stays mixed");
    binding={};binding.min=1;
    Check(MakeSamplerDesc(binding, chapter[0], 16).Filter == D3D12_FILTER_MIN_LINEAR_MAG_MIP_POINT,
          "explicit linear min cannot override inherited point mag");
    binding={};binding.mag=1;
    Check(MakeSamplerDesc(binding, chapter[0], 16).Filter == D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT,
          "explicit linear mag cannot override inherited point min");

    constexpr D3D12_TEXTURE_ADDRESS_MODE modes[] = {
        D3D12_TEXTURE_ADDRESS_MODE_WRAP,D3D12_TEXTURE_ADDRESS_MODE_MIRROR,D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
        D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE,D3D12_TEXTURE_ADDRESS_MODE_CLAMP,D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE,
        D3D12_TEXTURE_ADDRESS_MODE_BORDER,D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE
    };
    binding={};
    for (uint32_t mode=0; mode<8; ++mode) {
        linear[0] = (linear[0] & ~(0x1FFu << 10)) | mode << 10 | mode << 13 | mode << 16;
        const auto d = MakeSamplerDesc(binding, linear, 16);
        Check(d.AddressU == modes[mode] && d.AddressV == modes[mode] && d.AddressW == modes[mode],
              "all native wrap/mirror/clamp/border address modes unchanged");
        Check(d.BorderColor[0] == 0 && d.BorderColor[1] == 0 && d.BorderColor[2] == 0 && d.BorderColor[3] == 0,
              "border color remains transparent zero");
    }
    linear[4] = 2u << 2 | 7u << 6 | (uint32_t(-48) & 1023u) << 12;
    auto d=MakeSamplerDesc(binding, linear, 16);
    Check(d.MipLODBias == -1.5f && d.MinLOD == 2 && d.MaxLOD == 7, "native signed LOD bias and mip range preserved under AF");
    binding.mip=2;d=MakeSamplerDesc(binding, linear, 16);
    Check(d.Filter == D3D12_FILTER_ANISOTROPIC && d.MinLOD == 2 && d.MaxLOD == 2.25f,
          "instruction base-map override retains original narrow mip clamp under AF");
    binding.min=0;d=MakeSamplerDesc(binding, linear, 16);
    Check(d.Filter == D3D12_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT && d.MaxLOD == 2.25f,
          "mixed filters preserve base-map mip override without AF");
    binding={};linear[3]=(linear[3]&~(3u<<23))|2u<<23;
    d=MakeSamplerDesc(binding, linear, 16);
    Check(d.MaxLOD == 2.25f, "fetch base-map mip clamp preserved when instruction inherits it");
    std::printf("samplers: %u checks passed\n",checks);
}
