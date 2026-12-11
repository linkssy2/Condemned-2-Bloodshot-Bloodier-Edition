#include "ambient_occlusion.h"
#include "ambient_occlusion_shader.h"
#include "gpu/compiler.h"
#include "gpu/depth_formats.h"
#include "core/log.h"
#include "core/diag.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include "shaders/cacao/ffx_cacao.h"

namespace condemned2 {
namespace {
using Microsoft::WRL::ComPtr;
FFX_CACAO_Settings ContactSettings(int quality) {
    auto settings = FFX_CACAO_DEFAULT_SETTINGS;
    // Shared world-space tuning for every level and API; cap contact reduction at about 28%.
    settings.radius = 60.f;
    settings.shadowMultiplier = 2.f;
    settings.shadowClamp = .2f;
    settings.fadeOutFrom = 2000.f;
    settings.fadeOutTo = 10000.f;
    settings.qualityLevel = static_cast<FFX_CACAO_Quality>(quality);
    settings.generateNormals = FFX_CACAO_TRUE;
    return settings;
}
constexpr uint32_t kSrvs = 2, kUavs = 4, kDescriptors = kSrvs + kUavs;
constexpr const char* kEntries[] = {"ResolveDepth", "ResolveDepthMS", "FFX_CACAO_PrepareNativeDepthsAndMips",
    "FFX_CACAO_PrepareNativeNormals", "FFX_CACAO_GenerateQ0", "FFX_CACAO_GenerateQ1",
    "FFX_CACAO_GenerateQ2", "FFX_CACAO_EdgeSensitiveBlur2", "FFX_CACAO_Apply", "FFX_CACAO_NonSmartApply"};
// Bounded contact shading of the lit opaque scene, before later scene draws/HUD.
// Native HDR alpha is preserved.
constexpr const char* kComposite = R"(
Texture2D<float> ao : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2,-2) + float2(-1,1), 0, 1);
}
float4 ps(float4 pos : SV_Position) : SV_Target {
    // CACAO's clamp bounds the contact reduction; open surfaces remain neutral.
    float visibility = ao.Load(int3(int2(pos.xy),0));
    return float4(visibility.xxx, 1);
}
)";
struct Texture {
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t mips = 1, layers = 1;
};
}

struct AmbientOcclusion::Impl {
    explicit Impl(int (*reader)()) : quality_reader(reader) {}
    int (*quality_reader)() = nullptr;
    int quality = 0;
    bool failed = false, reported = false;
    uint32_t width = 0, height = 0;
    uint64_t last_scene = 0, armed_scene = 0;
    ComPtr<ID3D12RootSignature> root;
    std::array<ComPtr<ID3D12PipelineState>, 10> compute;
    ComPtr<ID3D12PipelineState> composite;
    DXGI_FORMAT composite_format = DXGI_FORMAT_UNKNOWN;
    uint32_t composite_samples = 0;
    Texture raw, pyramid, ao, scratch, normals, filtered;

    void Drop(gpu::Context& context) {
        for (auto* t : {&raw, &pyramid, &ao, &scratch, &normals, &filtered}) {
            if (t->resource) context.Release(std::move(t->resource));
            *t = {};
        }
        width = height = 0;
        last_scene = 0;
        armed_scene = 0;
    }
    void Fail(gpu::Context& context, const char* reason) {
        LOGR("AO: CACAO disabled for this session: %s; native lighting preserved", reason);
        failed = true;
        Drop(context);
    }
    bool MakeTexture(gpu::Context& context, Texture& t, DXGI_FORMAT format, uint32_t mips, bool half = false) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
        if (FAILED(context.Device()->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
            !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) ||
            !(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) ||
            !(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)) return false;
        D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = half ? (width+1)/2 : width; desc.Height = half ? (height+1)/2 : height;
        desc.DepthOrArraySize = half ? 4 : 1;
        desc.MipLevels = uint16_t(mips); desc.Format = format; desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        t.format = format; t.mips = mips; t.layers = desc.DepthOrArraySize;
        return SUCCEEDED(context.Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            t.state, nullptr, IID_PPV_ARGS(&t.resource)));
    }
    bool Resources(gpu::Context& context, uint32_t w, uint32_t h) {
        if (width == w && height == h && filtered.resource) return true;
        Drop(context); width = w; height = h;
        return MakeTexture(context, raw, DXGI_FORMAT_R32_FLOAT, 1) &&
            MakeTexture(context, pyramid, DXGI_FORMAT_R32_FLOAT, 4, true) &&
            MakeTexture(context, ao, DXGI_FORMAT_R8_UNORM, 1) &&
            MakeTexture(context, scratch, DXGI_FORMAT_R8G8_UNORM, 1, true) &&
            MakeTexture(context, normals, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, true) &&
            MakeTexture(context, filtered, DXGI_FORMAT_R8G8_UNORM, 1, true);
    }
    bool Pipelines(gpu::Context& context, gpu::Target& target) {
        if (!root) {
            D3D12_DESCRIPTOR_RANGE ranges[2]{};
            ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
            ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, kUavs, 0, 0, 0};
            D3D12_ROOT_PARAMETER params[3]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[0].Descriptor = {0, 0};
            for (uint32_t i = 1; i < 3; ++i) {
                params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                params[i].DescriptorTable = {1, &ranges[i-1]};
            }
            D3D12_STATIC_SAMPLER_DESC samplers[5]{};
            for (uint32_t i = 0; i < 5; ++i) {
                auto& sampler = samplers[i];
                sampler.ShaderRegister = i;
                sampler.Filter = i == 2 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
                sampler.AddressU = sampler.AddressV = sampler.AddressW = i == 1 ? D3D12_TEXTURE_ADDRESS_MODE_MIRROR :
                    i == 4 ? D3D12_TEXTURE_ADDRESS_MODE_BORDER : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
                sampler.MaxLOD = D3D12_FLOAT32_MAX;
            }
            D3D12_ROOT_SIGNATURE_DESC desc{3, params, 5, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
            if (!context.CreateRootSignature(desc, root)) return false;
        }
        for (size_t i = 0; i < compute.size(); ++i) {
            if (compute[i]) continue;
            std::vector<uint8_t> code;
            if (!gpu::CompileHlsl(AmbientOcclusionShader(kEntries[i]), L"cs_6_0", code)) return false;
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get(); desc.CS = {code.data(), code.size()};
            if (FAILED(context.Device()->CreateComputePipelineState(&desc, IID_PPV_ARGS(&compute[i])))) return false;
        }
        if (composite && composite_format == target.fmt && composite_samples == target.samples) return true;
        // Target formats/samples change only with a renderer reset (which waits for the GPU).
        if (composite) return false;
        std::vector<uint8_t> vs, ps;
        if (!gpu::CompileHlsl(std::string("#define vs main\n") + kComposite, L"vs_6_0", vs) ||
            !gpu::CompileHlsl(std::string("#define ps main\n") + kComposite, L"ps_6_0", ps)) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get(); desc.VS = {vs.data(), vs.size()}; desc.PS = {ps.data(), ps.size()};
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_DEST_COLOR; blend.DestBlend = D3D12_BLEND_ZERO; blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_ZERO; blend.DestBlendAlpha = D3D12_BLEND_ONE; blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        auto& stencil = desc.DepthStencilState.FrontFace;
        stencil.StencilFailOp = stencil.StencilDepthFailOp = stencil.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        stencil.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace = stencil;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1; desc.RTVFormats[0] = target.fmt; desc.SampleDesc.Count = target.samples;
        if (FAILED(context.Device()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&composite)))) return false;
        composite_format = target.fmt; composite_samples = target.samples;
        return true;
    }
    void Srv(gpu::Context& context, gpu::Context::Descriptors table, uint32_t slot,
             ID3D12Resource* resource, DXGI_FORMAT format, uint32_t mips = 1, bool msaa = false) {
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format = format; desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.ViewDimension = msaa ? D3D12_SRV_DIMENSION_TEXTURE2DMS : D3D12_SRV_DIMENSION_TEXTURE2D;
        if (!msaa) desc.Texture2D.MipLevels = mips;
        context.Device()->CreateShaderResourceView(resource, &desc, {table.cpu.ptr + SIZE_T(slot) * table.increment});
    }
    void ArraySrv(gpu::Context& context, gpu::Context::Descriptors table, uint32_t slot,
                  const Texture& t, uint32_t first = 0, uint32_t layers = 4) {
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format = t.format; desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        desc.Texture2DArray.MipLevels = t.mips; desc.Texture2DArray.FirstArraySlice = first;
        desc.Texture2DArray.ArraySize = layers;
        context.Device()->CreateShaderResourceView(t.resource.Get(), &desc, {table.cpu.ptr + SIZE_T(slot)*table.increment});
    }
    void Uav(gpu::Context& context, gpu::Context::Descriptors table, uint32_t slot, const Texture& t, uint32_t mip = 0, uint32_t first = 0, uint32_t layers = 4) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
        desc.Format = t.format;
        if (t.layers > 1) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.MipSlice = mip; desc.Texture2DArray.FirstArraySlice = first;
            desc.Texture2DArray.ArraySize = layers;
        } else { desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; desc.Texture2D.MipSlice = mip; }
        context.Device()->CreateUnorderedAccessView(t.resource.Get(), nullptr, &desc,
            {table.cpu.ptr + SIZE_T(kSrvs + slot) * table.increment});
    }
    void Dispatch(gpu::Context& context, gpu::Context::Descriptors table, int shader,
                  D3D12_GPU_VIRTUAL_ADDRESS constants, uint32_t x, uint32_t y, uint32_t z = 1) {
        auto* list = context.List();
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(compute[shader].Get());
        list->SetComputeRootConstantBufferView(0, constants);
        list->SetComputeRootDescriptorTable(1, table.gpu);
        list->SetComputeRootDescriptorTable(2, {table.gpu.ptr + UINT64(kSrvs) * table.increment});
        list->Dispatch(x, y, z);
    }
    void Read(gpu::Context& context, Texture& t) {
        context.Transition(t.resource.Get(), t.state, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    void Write(gpu::Context& context, Texture& t) {
        context.Transition(t.resource.Get(), t.state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    void Run(gpu::Context& context, gpu::Target& depth, gpu::Target& color, const gpu::SceneProjection& scene) {
        if (!Resources(context, depth.w, depth.h) || !Pipelines(context, color)) {
            Fail(context, "resource or shader pipeline creation failed"); return;
        }
        // A diagnostic capture can submit/reset the descriptor ring; capture before allocating it.
        context.Capture(color, "ao_before", 1);
        // Allocate once, before transitions: the descriptor allocator may submit a full frame ring.
        auto tables = context.AllocateDescriptors(13 * kDescriptors);
        if (!tables.increment) { Fail(context, "renderer has no descriptor allocator"); return; }
        auto table = [&](uint32_t i) {
            return gpu::Context::Descriptors{{tables.cpu.ptr + SIZE_T(i*kDescriptors)*tables.increment},
                {tables.gpu.ptr + UINT64(i*kDescriptors)*tables.increment}, tables.increment};
        };
        // Initialize every unused slot to a valid null descriptor, including conservative driver validation.
        for (uint32_t pass = 0; pass < 13; ++pass) {
            const auto t = table(pass);
            for (uint32_t i = 0; i < kSrvs; ++i) Srv(context, t, i, nullptr, DXGI_FORMAT_R32_FLOAT);
            for (uint32_t i = 0; i < kUavs; ++i) {
                D3D12_UNORDERED_ACCESS_VIEW_DESC d{}; d.Format = DXGI_FORMAT_R32_FLOAT;
                d.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                context.Device()->CreateUnorderedAccessView(nullptr, nullptr, &d,
                    {t.cpu.ptr + SIZE_T(kSrvs+i)*t.increment});
            }
        }
        FFX_CACAO_Constants constants{};
        const auto settings = ContactSettings(quality);
        FFX_CACAO_BufferSizeInfo sizes{};
        FFX_CACAO_UpdateBufferSizeInfo(width, height, FFX_CACAO_FALSE, &sizes);
        const FFX_CACAO_Matrix4x4 projection{{{1.f/scene.tan_x,0,0,0}, {0,1.f/scene.tan_y,0,0},
            {0,0,0,1}, {0,0,scene.near_z,0}}};
        FFX_CACAO_UpdateConstants(&constants, &settings, &sizes, &projection, nullptr);
        constants.NDCToViewAdd[0] += scene.offset_x; constants.NDCToViewAdd[1] += scene.offset_y;
        constants.DepthBufferUVToViewAdd[0] += scene.offset_x; constants.DepthBufferUVToViewAdd[1] += scene.offset_y;
        const auto base = context.UploadConstants(&constants, sizeof(constants));
        D3D12_GPU_VIRTUAL_ADDRESS per_pass[4]{};
        for (int pass = 0; pass < 4; ++pass) {
            FFX_CACAO_UpdatePerPassConstants(&constants, &settings, &sizes, pass);
            per_pass[pass] = context.UploadConstants(&constants, sizeof(constants));
        }
        if (!base || std::any_of(std::begin(per_pass), std::end(per_pass), [](auto p){return !p;})) {
            Fail(context, "constant allocation failed"); return;
        }
        const auto depth_state = depth.state;
        context.Transition(depth.res.Get(), depth.state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Write(context, raw);
        Srv(context, table(0), 0, depth.res.Get(), depth.fmt == DXGI_FORMAT_D24_UNORM_S8_UINT ?
            DXGI_FORMAT_R24_UNORM_X8_TYPELESS : DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, 1, depth.samples > 1);
        Uav(context, table(0), 0, raw);
        Dispatch(context, table(0), depth.samples > 1 ? 1 : 0, base, (width+7)/8, (height+7)/8);
        context.Transition(depth.res.Get(), depth.state, depth_state);
        const uint32_t half_w = (width+1)/2, half_h = (height+1)/2;
        Read(context, raw); Write(context, pyramid);
        Srv(context, table(1), 0, raw.resource.Get(), raw.format);
        for (uint32_t i = 0; i < 4; ++i) Uav(context, table(1), i, pyramid, i);
        Dispatch(context, table(1), 2, base, (half_w+7)/8, (half_h+7)/8);
        Write(context, normals);
        Srv(context, table(2), 0, raw.resource.Get(), raw.format);
        Uav(context, table(2), 0, normals);
        Dispatch(context, table(2), 3, base, (half_w+7)/8, (half_h+7)/8);
        Read(context, pyramid); Read(context, normals); Write(context, scratch);
        for (uint32_t pass = 0; pass < 4; ++pass) {
            ArraySrv(context, table(3+pass), 0, pyramid, pass, 1);
            ArraySrv(context, table(3+pass), 1, normals);
            Uav(context, table(3+pass), 0, scratch, 0, pass, 1);
            Dispatch(context, table(3+pass), quality+3, per_pass[pass],
                quality == 3 ? (half_w+7)/8 : ((half_w+3)/4+4)/5,
                quality == 3 ? (half_h+7)/8 : (half_h+15)/16, quality == 3 ? 1 : 5);
        }
        Read(context, scratch); Write(context, filtered);
        for (uint32_t pass = 0; pass < 4; ++pass) {
            ArraySrv(context, table(7+pass), 0, scratch, pass, 1);
            Uav(context, table(7+pass), 0, filtered, 0, pass, 1);
            Dispatch(context, table(7+pass), 7, per_pass[pass], (half_w+59)/60, (half_h+43)/44);
        }
        Read(context, filtered); Write(context, ao);
        ArraySrv(context, table(11), 0, filtered);
        Uav(context, table(11), 0, ao);
        Dispatch(context, table(11), quality == 1 ? 9 : 8, base, (width+7)/8, (height+7)/8);
        Read(context, ao);
        if (diag::Enabled()) {
            gpu::Target mask{};
            mask.res = ao.resource; mask.state = ao.state; mask.fmt = ao.format;
            mask.w = mask.width = width; mask.h = mask.height = height; mask.samples = 1;
            context.Capture(mask, "ao_visibility", 1);
            ao.state = mask.state;
        }
        Srv(context, table(12), 0, ao.resource.Get(), ao.format);
        context.Transition(color.res.Get(), color.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto* list = context.List();
        list->SetGraphicsRootSignature(root.Get()); list->SetPipelineState(composite.Get());
        list->SetGraphicsRootDescriptorTable(1, table(12).gpu);
        const auto rtv = context.View(color);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT vp{0,0,float(width),float(height),0,1};
        const D3D12_RECT sc{0,0,LONG(width),LONG(height)};
        list->RSSetViewports(1,&vp); list->RSSetScissorRects(1,&sc);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->DrawInstanced(3,1,0,0);
        context.RestoreGraphicsRoot();
        context.Capture(color, "ao_after", 1);
        if (!reported) {
            LOGR("AO: FidelityFX CACAO active, quality=%d %ux%u depth_samples=%u near=%g radius=%g (after opaque lights, before later scene draws/HUD)",
                quality,width,height,depth.samples,scene.near_z,settings.radius);
            reported = true;
        }
    }
};

AmbientOcclusion::AmbientOcclusion(int (*reader)()) : impl_(std::make_unique<Impl>(reader)) {}
bool PrepareAmbientOcclusionShaders() {
    std::vector<uint8_t> code;
    for (const auto* entry : kEntries)
        if (!gpu::CompileHlsl(AmbientOcclusionShader(entry), L"cs_6_0", code)) return false;
    return gpu::CompileHlsl(std::string("#define vs main\n") + kComposite, L"vs_6_0", code) &&
        gpu::CompileHlsl(std::string("#define ps main\n") + kComposite, L"ps_6_0", code);
}
AmbientOcclusion::~AmbientOcclusion() = default;
#include "ambient_occlusion_native.inl"
void AmbientOcclusion::Reset(gpu::Context& context) {
    impl_->Drop(context);
    // A renderer restart may replace the device; only bytecode is reusable across devices.
    impl_->root.Reset();
    for (auto& pipeline : impl_->compute) pipeline.Reset();
    impl_->composite.Reset(); impl_->composite_format = DXGI_FORMAT_UNKNOWN; impl_->composite_samples = 0;
    impl_->failed = impl_->reported = false;
    impl_->quality = impl_->quality_reader ? std::clamp(impl_->quality_reader(), 0, 3) : 0;
}
void AmbientOcclusion::Present(gpu::Context& context) {
    const int next = impl_->quality_reader ? std::clamp(impl_->quality_reader(), 0, 3) : 0;
    if (next != impl_->quality) {
        impl_->quality = next; impl_->failed = impl_->reported = false;
        if (!next) impl_->Drop(context);
    }
}
void AmbientOcclusion::Resolve(gpu::Context& context, const gpu::State& state, gpu::Target& depth, const gpu::ResolveArgs& args) {
    // The native scene tag is copied into queued GPU commands, never read asynchronously from game memory.
    const auto& scene = state.scene_projection;
    if (!impl_->quality || impl_->failed || !scene.valid || !scene.opaque_pass || !scene.id || impl_->last_scene == scene.id ||
        !depth.depth || args.source != 4 || args.dst_format != 22 || depth.w < 32 || depth.h < 32) return;
    // Exact world boundary and matching projection are validated by the native scene hook.
    auto* color = context.FindColorTarget(state);
    if (!color || !color->res || color->w != depth.w || color->h != depth.h || color->samples != depth.samples ||
        scene.viewport.x1 != 0 || scene.viewport.y1 != 0 || scene.viewport.x2 != int(depth.width) || scene.viewport.y2 != int(depth.height) ||
        args.rect.x1 != 0 || args.rect.y1 != 0 || args.rect.x2 != int(depth.width) || args.rect.y2 != int(depth.height)) return;
    if (!scene.lighting_complete) { impl_->armed_scene=scene.id; return; }
    if (impl_->armed_scene!=scene.id) return;
    impl_->Run(context, depth, *color, scene);
    impl_->last_scene = scene.id;
}
bool AmbientOcclusion::Bound(gpu::Context& context,const gpu::State& state,gpu::Target* color,gpu::Target* depth) {
    const auto& scene=state.scene_projection;
    if(!color || !depth || !scene.lighting_complete || impl_->armed_scene!=scene.id || impl_->last_scene==scene.id) return false;
    auto tagged=state; tagged.scene_projection.opaque_pass=true;
    gpu::ResolveArgs args{}; args.source=4; args.dst_format=22; args.rect=scene.viewport;
    const auto before=impl_->last_scene;
    Resolve(context,tagged,*depth,args);
    return impl_->last_scene!=before;
}
}
