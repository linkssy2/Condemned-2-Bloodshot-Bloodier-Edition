#include "ambient_occlusion.h"
#include "ambient_occlusion_shader.h"
#include "gpu/compiler.h"
#include "gpu/depth_formats.h"
#include "core/log.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include "shaders/xegtao/XeGTAO.h"

namespace condemned2 {
namespace {
using Microsoft::WRL::ComPtr;
constexpr uint32_t kConstants = sizeof(XeGTAO::GTAOConstants) / 4;
static_assert(kConstants == 24);
constexpr uint32_t kSrvs = 2, kUavs = 5, kDescriptors = kSrvs + kUavs;
// A single triangle, multiplying only RGB of the native base-lighting target.
// Later additive lights, translucency, the guest HUD and native HDR alpha are preserved.
constexpr const char* kComposite = R"(
Texture2D<uint> ao : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2,-2) + float2(-1,1), 0, 1);
}
float4 ps(float4 pos : SV_Position) : SV_Target {
    // Keep contact shading restrained in this already-dark game.
    float visibility = lerp(1.0, float(ao.Load(int3(int2(pos.xy),0))) / 255.0, 0.65);
    return float4(visibility.xxx, 1);
}
)";
struct Texture {
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    uint32_t mips = 1;
};
}

struct AmbientOcclusion::Impl {
    explicit Impl(int (*reader)()) : quality_reader(reader) {}
    int (*quality_reader)() = nullptr;
    int quality = 0;
    bool failed = false, reported = false;
    uint32_t width = 0, height = 0;
    uint64_t last_scene = 0;
    ComPtr<ID3D12RootSignature> root;
    std::array<ComPtr<ID3D12PipelineState>, 8> compute;
    ComPtr<ID3D12PipelineState> composite;
    DXGI_FORMAT composite_format = DXGI_FORMAT_UNKNOWN;
    uint32_t composite_samples = 0;
    Texture raw, pyramid, ao, scratch, edges;

    void Drop(gpu::Context& context) {
        for (auto* t : {&raw, &pyramid, &ao, &scratch, &edges}) {
            if (t->resource) context.Release(std::move(t->resource));
            *t = {};
        }
        width = height = 0;
        last_scene = 0;
    }
    void Fail(gpu::Context& context, const char* reason) {
        LOGR("AO: XeGTAO disabled for this session: %s; native lighting preserved", reason);
        failed = true;
        Drop(context);
    }
    bool MakeTexture(gpu::Context& context, Texture& t, DXGI_FORMAT format, uint32_t mips) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
        if (FAILED(context.Device()->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
            !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) ||
            !(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) ||
            (format != DXGI_FORMAT_R8_UINT && !(support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_GATHER))) return false;
        D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width; desc.Height = height; desc.DepthOrArraySize = 1;
        desc.MipLevels = uint16_t(mips); desc.Format = format; desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        t.format = format; t.mips = mips;
        return SUCCEEDED(context.Device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            t.state, nullptr, IID_PPV_ARGS(&t.resource)));
    }
    bool Resources(gpu::Context& context, uint32_t w, uint32_t h) {
        if (width == w && height == h && edges.resource) return true;
        Drop(context); width = w; height = h;
        return MakeTexture(context, raw, DXGI_FORMAT_R32_FLOAT, 1) &&
            MakeTexture(context, pyramid, DXGI_FORMAT_R32_FLOAT, 5) &&
            MakeTexture(context, ao, DXGI_FORMAT_R8_UINT, 1) &&
            MakeTexture(context, scratch, DXGI_FORMAT_R8_UINT, 1) &&
            MakeTexture(context, edges, DXGI_FORMAT_R8_UNORM, 1);
    }
    bool Pipelines(gpu::Context& context, gpu::Target& target) {
        if (!root) {
            D3D12_DESCRIPTOR_RANGE ranges[2]{};
            ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kSrvs, 0, 0, 0};
            ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, kUavs, 0, 0, 0};
            D3D12_ROOT_PARAMETER params[3]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[0].Constants = {0, 0, kConstants};
            for (uint32_t i = 1; i < 3; ++i) {
                params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                params[i].DescriptorTable = {1, &ranges[i-1]};
            }
            D3D12_STATIC_SAMPLER_DESC sampler{};
            sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
            sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            sampler.MaxLOD = D3D12_FLOAT32_MAX;
            D3D12_ROOT_SIGNATURE_DESC desc{3, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
            if (!context.CreateRootSignature(desc, root)) return false;
        }
        const char* entries[] = {"ResolveDepth", "ResolveDepthMS", "PrefilterDepth", "Main", "Main", "Main", "Denoise", "DenoiseLast"};
        for (size_t i = 0; i < compute.size(); ++i) {
            if (compute[i]) continue;
            std::vector<uint8_t> code;
            if (!gpu::CompileHlsl(AmbientOcclusionShader(entries[i], i >= 3 && i <= 5 ? int(i)-2 : 2), L"cs_6_0", code)) return false;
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
    void Uav(gpu::Context& context, gpu::Context::Descriptors table, uint32_t slot, const Texture& t, uint32_t mip = 0) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
        desc.Format = t.format; desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; desc.Texture2D.MipSlice = mip;
        context.Device()->CreateUnorderedAccessView(t.resource.Get(), nullptr, &desc,
            {table.cpu.ptr + SIZE_T(kSrvs + slot) * table.increment});
    }
    void Dispatch(gpu::Context& context, gpu::Context::Descriptors table, int shader,
                  const XeGTAO::GTAOConstants& constants, uint32_t x, uint32_t y) {
        auto* list = context.List();
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(compute[shader].Get());
        list->SetComputeRoot32BitConstants(0, kConstants, &constants, 0);
        list->SetComputeRootDescriptorTable(1, table.gpu);
        list->SetComputeRootDescriptorTable(2, {table.gpu.ptr + UINT64(kSrvs) * table.increment});
        list->Dispatch(x, y, 1);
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
        auto tables = context.AllocateDescriptors(6 * kDescriptors);
        if (!tables.increment) { Fail(context, "renderer has no descriptor allocator"); return; }
        auto table = [&](uint32_t i) {
            return gpu::Context::Descriptors{{tables.cpu.ptr + SIZE_T(i*kDescriptors)*tables.increment},
                {tables.gpu.ptr + UINT64(i*kDescriptors)*tables.increment}, tables.increment};
        };
        // Initialize every unused slot to a valid null descriptor, including conservative driver validation.
        for (uint32_t pass = 0; pass < 6; ++pass) {
            const auto t = table(pass);
            for (uint32_t i = 0; i < kSrvs; ++i) Srv(context, t, i, nullptr, DXGI_FORMAT_R32_FLOAT);
            for (uint32_t i = 0; i < kUavs; ++i) {
                D3D12_UNORDERED_ACCESS_VIEW_DESC d{}; d.Format = DXGI_FORMAT_R32_FLOAT;
                d.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                context.Device()->CreateUnorderedAccessView(nullptr, nullptr, &d,
                    {t.cpu.ptr + SIZE_T(kSrvs+i)*t.increment});
            }
        }
        XeGTAO::GTAOConstants constants{};
        XeGTAO::GTAOSettings settings{};
        settings.Radius = 20.f;
        settings.DenoisePasses = 2;
        const float projection[16] = {1.f/scene.tan_x,0,0,0, 0,1.f/scene.tan_y,0,0, 0,0,0,1, 0,0,scene.near_z,0};
        XeGTAO::GTAOUpdateConstants(constants, int(width), int(height), settings, projection, true, 0);
        constants.NDCToViewAdd.x += scene.offset_x;
        constants.NDCToViewAdd.y += scene.offset_y;
        const auto depth_state = depth.state;
        context.Transition(depth.res.Get(), depth.state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Write(context, raw);
        Srv(context, table(0), 0, depth.res.Get(), depth.fmt == DXGI_FORMAT_D24_UNORM_S8_UINT ?
            DXGI_FORMAT_R24_UNORM_X8_TYPELESS : DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, 1, depth.samples > 1);
        Uav(context, table(0), 0, raw);
        Dispatch(context, table(0), depth.samples > 1 ? 1 : 0, constants, (width+7)/8, (height+7)/8);
        context.Transition(depth.res.Get(), depth.state, depth_state);
        Read(context, raw); Write(context, pyramid);
        Srv(context, table(1), 0, raw.resource.Get(), raw.format);
        for (uint32_t i = 0; i < 5; ++i) Uav(context, table(1), i, pyramid, i);
        Dispatch(context, table(1), 2, constants, (width+15)/16, (height+15)/16);
        Read(context, pyramid); Write(context, ao); Write(context, edges);
        Srv(context, table(2), 0, pyramid.resource.Get(), pyramid.format, 5);
        Uav(context, table(2), 0, ao); Uav(context, table(2), 1, edges);
        Dispatch(context, table(2), quality+2, constants, (width+7)/8, (height+7)/8);
        Read(context, ao); Read(context, edges); Write(context, scratch);
        Srv(context, table(3), 0, ao.resource.Get(), ao.format);
        Srv(context, table(3), 1, edges.resource.Get(), edges.format);
        Uav(context, table(3), 0, scratch);
        Dispatch(context, table(3), 6, constants, (width+15)/16, (height+7)/8);
        Read(context, scratch); Write(context, ao);
        Srv(context, table(4), 0, scratch.resource.Get(), scratch.format);
        Srv(context, table(4), 1, edges.resource.Get(), edges.format);
        Uav(context, table(4), 0, ao);
        Dispatch(context, table(4), 7, constants, (width+15)/16, (height+7)/8);
        Read(context, ao);
        Srv(context, table(5), 0, ao.resource.Get(), ao.format);
        context.Transition(color.res.Get(), color.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto* list = context.List();
        list->SetGraphicsRootSignature(root.Get()); list->SetPipelineState(composite.Get());
        list->SetGraphicsRootDescriptorTable(1, table(5).gpu);
        const auto rtv = context.View(color);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        const D3D12_VIEWPORT vp{0,0,float(width),float(height),0,1};
        const D3D12_RECT sc{0,0,LONG(width),LONG(height)};
        list->RSSetViewports(1,&vp); list->RSSetScissorRects(1,&sc);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->DrawInstanced(3,1,0,0);
        context.RestoreGraphicsRoot();
        context.Capture(color, "ao_after", 1);
        if (!reported) {
            LOGR("AO: XeGTAO active, quality=%d %ux%u depth_samples=%u near=%g radius=%g (before direct lights/HUD)",
                quality,width,height,depth.samples,scene.near_z,settings.Radius);
            reported = true;
        }
    }
};

AmbientOcclusion::AmbientOcclusion(int (*reader)()) : impl_(std::make_unique<Impl>(reader)) {}
bool PrepareAmbientOcclusionShaders() {
    std::vector<uint8_t> code;
    for (const auto* entry : {"ResolveDepth", "ResolveDepthMS", "PrefilterDepth", "Denoise", "DenoiseLast"})
        if (!gpu::CompileHlsl(AmbientOcclusionShader(entry), L"cs_6_0", code)) return false;
    for (int quality = 1; quality <= 3; ++quality)
        if (!gpu::CompileHlsl(AmbientOcclusionShader("Main", quality), L"cs_6_0", code)) return false;
    return gpu::CompileHlsl(std::string("#define vs main\n") + kComposite, L"vs_6_0", code) &&
        gpu::CompileHlsl(std::string("#define ps main\n") + kComposite, L"ps_6_0", code);
}
AmbientOcclusion::~AmbientOcclusion() = default;
void AmbientOcclusion::Reset(gpu::Context& context) {
    impl_->Drop(context);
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
    impl_->Run(context, depth, *color, scene);
    impl_->last_scene = scene.id;
}
}
