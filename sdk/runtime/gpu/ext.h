#pragma once
// A game's additions to the D3D12 renderer: hooks at fixed points of the console path, none of which run without one
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#else
#include "gpu/native_d3d12.h"
#endif

#include <cstdint>
#include <memory>
#include <functional>
#include <vector>

#include "gpu/shaders.h"
#include "gpu/state.h"
#include "gpu/xenos_format.h"
#include "gpu/compute_effect.h"

namespace gpu {

// where the title's Direct3D put a render target in EDRAM
struct Surface {
    uint32_t base = 0;    // EDRAM tile
    uint32_t format = 0;  // RB_COLOR_INFO or RB_DEPTH_INFO format
    uint32_t samples = 1;
    uint32_t pitch = 0;  // title pixels
};

// a console render target as the renderer holds it
struct Target {
    Microsoft::WRL::ComPtr<ID3D12Resource> res;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    bool depth = false;
    Surface surface;
    uint32_t samples = 1;  // host samples: the title's, or the MSAA setting's on a multisampled target
    uint32_t width = 0;  // title pixels, wider than the pitch when tiles are drawn as one
    uint32_t height = 0;
    uint32_t w = 0;  // host pixels
    uint32_t h = 0;
    float scale = 1;  // host pixels per title pixel
    uint32_t view = 0;  // RTV or DSV slot
    DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM;  // a colour target's view format
    uint64_t key = 0;  // the copy TargetKey picked
    Microsoft::WRL::ComPtr<ID3D12Resource> fb;  // copy read by draws that sample the target they render to
    D3D12_RESOURCE_STATES fb_state = D3D12_RESOURCE_STATE_COPY_DEST;
    float range = 1;       // colour held divided by it until the extension resolves the target
    uint64_t tag = ~0ull;  // the extension's
};

// Scene routing only needs surface metadata and native copy operations.
// Alternate APIs never borrow D3D12 resources through this interface.
class SceneContext {
public:
    virtual bool SupportsSceneFormat(DXGI_FORMAT) = 0;
    virtual bool SeedTarget(Target&, uint64_t) { return false; }
    virtual void Capture(Target&, const char*, float) = 0;
    virtual bool HdrEnabled() const { return false; }
    virtual void SetFrameHdr(bool) {}
    virtual bool ExecuteEffect(const ComputeEffect&, const Target&, const Target&) { return false; }
};

// what the renderer lends an extension, on the thread that draws
class Context : public SceneContext {
public:
    struct Descriptors {
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        uint32_t increment = 0;
    };
    virtual ID3D12Device* Device() = 0;
    bool SupportsSceneFormat(DXGI_FORMAT format) override {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
        const auto required = uint32_t(D3D12_FORMAT_SUPPORT1_RENDER_TARGET) | uint32_t(D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE);
        return Device() && SUCCEEDED(Device()->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,
            &support, sizeof(support))) && (support.Support1 & required) == required;
    }
    virtual ID3D12GraphicsCommandList* List() = 0;
    virtual void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES want) = 0;
    virtual void Release(Microsoft::WRL::ComPtr<ID3D12Resource> r) = 0;  // once the GPU is past this frame
    virtual D3D12_CPU_DESCRIPTOR_HANDLE View(const Target& t) = 0;       // a colour target's RTV
    virtual void Unbind() = 0;                                           // the next draw binds its state again
    virtual ID3D12Resource* Feedback(Target& t) = 0;                     // a copy of t to read while drawing to it
    // Copy the matching surface/extent at source_key into t, including format conversion.
    // False leaves t unchanged; no target pointer is retained across a draw or resize.
    bool SeedTarget(Target&, uint64_t /*source_key*/) override { return false; }
    // Existing native colour target only; never allocate a surface for an optional effect.
    virtual Target* FindColorTarget(const State&) { return nullptr; }
    // Frame-owned shader-visible descriptors. Allocate before recording a pass: this may submit.
    virtual Descriptors AllocateDescriptors(uint32_t) { return {}; }
    // Frame-owned constants; allocate descriptors first because they may submit.
    virtual D3D12_GPU_VIRTUAL_ADDRESS UploadConstants(const void*, uint32_t) { return 0; }
    // Restore the native root signature after an extension's graphics pass.
    virtual void RestoreGraphicsRoot() { Unbind(); }
    virtual bool CreateRootSignature(const D3D12_ROOT_SIGNATURE_DESC&,
                                    Microsoft::WRL::ComPtr<ID3D12RootSignature>&) { return false; }
    // src over the bound viewport into a target of format rtv: taps per axis, colour times mul, gamma encodes sRGB
    virtual void Blit(ID3D12Resource* src, DXGI_FORMAT fmt, const float uvrect[4], bool gamma, bool alpha,
                      uint32_t taps, float mul, DXGI_FORMAT rtv) = 0;
    // a full screen pass: hlsl holds vs and entry, src is t0 to t2, p is b1, samplers s0 linear and s1 point,
    // blend >= 0 blends by that factor
    virtual void Pass(const char* hlsl, const char* entry, DXGI_FORMAT rtv, D3D12_CPU_DESCRIPTOR_HANDLE rh,
                      uint32_t w, uint32_t h, ID3D12Resource* const src[3], const DXGI_FORMAT fmt[3], const float p[8],
                      float blend) = 0;
    void Capture(Target& t, const char* tag, float mul) override = 0;  // F3: saves t as NNNN_tag_base
    virtual float Scale() const = 0;                                  // render scale
    virtual void GuestSize(uint32_t& w, uint32_t& h) const = 0;       // the title's back buffer
    virtual uint64_t Presents() const = 0;
    bool HdrEnabled() const override { return false; }
    // The title has preserved scene headroom in this frame; menus/FMVs stay SDR.
    void SetFrameHdr(bool) override {}
};

class Extension {
public:
    virtual ~Extension() = default;
    virtual const ShaderHooks* Shaders() const { return nullptr; }
    // Native API paths may keep CPU-side prompt/shader adaptations without
    // borrowing the D3D12 extension context or its device-owned effects.
    virtual bool SupportsPortableDraws() const { return false; }
    virtual void PortableDraw(const State&, const uint32_t*, size_t, const ShaderInfo&,
                              const std::function<uint8_t(const uint32_t*, const xenos::TextureFetch&)>&,
                              ShaderOptions&, float*) {}
    // settings at init and each present; true remakes every target
    virtual bool Settings() { return false; }
    // after Init, and after the targets were dropped for a remake
    virtual void Reset(Context&) {}
    virtual void ResetScene(SceneContext&) {}
    virtual bool BoundScene(SceneContext&, const State&, Target*, Target*) { return false; }
    virtual void PresentScene(SceneContext&) {}
    virtual void ResolvingScene(SceneContext&, const State&, Target&, Target*, const ResolveArgs&) {}
    // a surface looked up as a target: false leaves it unbound, key picks another copy of it
    virtual bool TargetKey(const Surface&, bool /*depth*/, uint64_t& /*key*/) { return true; }
    // Allocation failed: an extension may change its selection and request one native retry.
    virtual bool TargetFailed(const Surface&, bool /*depth*/, uint64_t /*key*/) { return false; }
    // a new target: scale from the render scale, fmt of a colour target
    virtual void MakeTarget(const Surface&, bool /*depth*/, uint32_t /*gw*/, uint32_t /*gh*/, float& /*scale*/,
                            DXGI_FORMAT& /*fmt*/) {}
    virtual void TargetSamples(const Surface&, bool /*depth*/, uint32_t& /*samples*/) {}
    virtual void BeginDraw(const State&) {}
    virtual void BeginDraw(const State& s, const uint32_t* /*pixel_code*/, size_t /*dwords*/,
                           const ShaderInfo* /*pixel_info*/) { BeginDraw(s); }
    virtual void EndDraw() {}
    // targets bound for a draw; true binds them again
    virtual bool Bound(Context&, const State&, Target* /*rt*/, Target* /*ds*/) { return false; }
    // False preserves the normal cached texture bindings and avoids per-fetch callbacks.
    virtual bool ChangesTextures() const { return true; }
    // each fetch of slot of stage at address: key picks which copy of a resolve there it reads, by the key of the
    // target it was resolved from
    virtual void Sample(uint32_t /*address*/, ShaderStage, uint32_t /*slot*/, uint64_t& /*key*/) {}
    // a texture or resolve bound: flags go to ShaderHooks::Fetched; decoded holds what Decoded set
    virtual void Sampled(const xenos::TextureFetch&, bool /*resolve*/, uint8_t /*decoded*/, uint8_t& /*flags*/) {}
    // a texture level decoded for upload
    virtual void Decoded(const xenos::TextureFetch&, uint32_t /*face*/, uint32_t /*level*/,
                         const std::vector<uint8_t>& /*px*/, uint32_t /*pitch*/, uint8_t& /*flags*/) {}
    // a draw's constants: the vertex registers as uploaded (host order, current where the draw's shaders read them),
    // DrawConstants::ext; src_blend 1 without blending
    virtual void Constants(float (*/*vsc*/)[4], float* /*ext*/, const Target* /*rt*/, uint32_t /*src_blend*/) {}
    // a target with range other than 1 is resolved
    virtual void Resolve(Context&, Target&) {}
    // Before the native copy/clear, while the matching scene depth is still intact.
    virtual void Resolving(Context&, const State&, Target&, const ResolveArgs&) {}
    // Route a resolve's destination independently of the source target's alternate key.
    virtual void ResolveDestination(const Target&, const ResolveArgs&, uint64_t& /*key*/, DXGI_FORMAT& /*format*/) {}
    virtual bool ResolveByteAlpha(const Target&, const ResolveArgs&) const { return false; }
    // The native-format retry may need to refill a whole destination after allocation replaced it.
    virtual void ResolveFailed(const Target&, ResolveArgs& /*fallback_copy*/) {}
    // the frame is on the window's back buffer, before the UI
    virtual void Presenting(Context&) {}
};

inline std::unique_ptr<Extension> g_extension;

// before the backend is made
inline void SetExtension(std::unique_ptr<Extension> e) {
    g_extension = std::move(e);
    g_shader_hooks = g_extension ? g_extension->Shaders() : nullptr;
}

}  // namespace gpu
