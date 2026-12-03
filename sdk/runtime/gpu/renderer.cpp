#include "gpu/renderer.h"
#include "gpu/ext.h"
#include "core/log.h"
#include <atomic>
#include <cstdio>
#include <iterator>
#ifdef _WIN32
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include "gpu/vulkan_api.h"
#endif
namespace gpu {
std::unique_ptr<Backend> CreateD3D11Backend();
std::unique_ptr<Backend> CreateVulkanBackend();
namespace {
std::atomic<app::Renderer> requested{app::Renderer::D3D12}, active{app::Renderer::D3D12};
std::string failure; // app::UiLock
bool Valid(app::Renderer r) { return uint32_t(r) <= uint32_t(app::Renderer::Vulkan); }
#ifdef _WIN32
using Microsoft::WRL::ComPtr;
struct Check { bool ok = false; std::string found; };
// the adapter the renderers ask for first: the dedicated GPU on hybrid laptops; null for a software one
ComPtr<IDXGIAdapter1> HardwareAdapter(std::string& name) {
    ComPtr<IDXGIFactory6> f6;
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&f6)))) return nullptr;
    if (FAILED(f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)))) {
        return nullptr;
    }
    DXGI_ADAPTER_DESC1 ad{};
    adapter->GetDesc1(&ad);
    if (ad.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) return nullptr;
    char text[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, ad.Description, -1, text, int(sizeof(text)) - 1, nullptr, nullptr);
    name = text;
    return adapter;
}

// what the Direct3D 12 renderer uses: feature level 11_0, DXIL (shader model 6.0), and resource binding tier 2 for
// its tables of 32 samplers per stage
Check CheckD3D12() {
    Check c;
    std::string name;
    ComPtr<IDXGIAdapter1> adapter = HardwareAdapter(name);
    ComPtr<ID3D12Device> dev;
    if (!adapter || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) {
        c.found = "no feature level 11_0 device";
        return c;
    }
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
    bool dxil = SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) &&
                sm.HighestShaderModel >= D3D_SHADER_MODEL_6_0;
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
    dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o));
    bool tier = o.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2;
    c.ok = dxil && tier;
    char text[192];
    std::snprintf(text, sizeof(text), "%s, shader model 6.0 %s, binding tier %d", name.c_str(), dxil ? "yes" : "no",
                  int(o.ResourceBindingTier));
    c.found = text;
    return c;
}

// what the Direct3D 11 renderer uses: feature level 11_0, constant buffers bound by offset and dynamic buffers
// written without overwriting what the GPU reads
Check CheckD3D11() {
    Check c;
    std::string name;
    ComPtr<IDXGIAdapter1> adapter = HardwareAdapter(name);
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    ComPtr<ID3D11Device> dev;
    D3D_DRIVER_TYPE type = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
    if (FAILED(D3D11CreateDevice(adapter.Get(), type, nullptr, 0, levels, UINT(std::size(levels)), D3D11_SDK_VERSION,
                                 &dev, nullptr, nullptr))) {
        c.found = "no feature level 11_0 device";
        return c;
    }
    D3D11_FEATURE_DATA_D3D11_OPTIONS o{};
    dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &o, sizeof(o));
    c.ok = o.ConstantBufferOffsetting && o.MapNoOverwriteOnDynamicConstantBuffer && o.MapNoOverwriteOnDynamicBufferSRV;
    char text[192];
    std::snprintf(text, sizeof(text), "%s, offsets %d, no overwrite maps %d %d", name.c_str(),
                  int(o.ConstantBufferOffsetting), int(o.MapNoOverwriteOnDynamicConstantBuffer),
                  int(o.MapNoOverwriteOnDynamicBufferSRV));
    c.found = text;
    return c;
}

// what the Vulkan renderer uses (VulkanUsable), on the device it would pick
Check CheckVulkan() {
    Check c;
    VkInstance instance = LoadVulkan() ? CreateVulkanInstance() : VK_NULL_HANDLE;
    if (!instance) {
        c.found = "no Vulkan 1.3";
        return c;
    }
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance, &n, devices.data());
    int best = -1;
    for (VkPhysicalDevice pd : devices) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(pd, &p);
        std::string missing;
        bool usable = VulkanUsable(pd, missing);
        int rank = VulkanDeviceRank(p.deviceType);
        if ((usable && !c.ok) || (usable == c.ok && rank > best)) {
            best = rank;
            c.ok = usable;
            char text[256];
            std::snprintf(text, sizeof(text), "%s, Vulkan %u.%u%s%s", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
                          VK_API_VERSION_MINOR(p.apiVersion), usable ? "" : ", lacks ", missing.c_str());
            c.found = text;
        }
    }
    if (devices.empty()) c.found = "no Vulkan device";
    vkDestroyInstance(instance, nullptr);
    return c;
}

// by app::Renderer
const Check& Checked(app::Renderer r) {
    static Check checks[3];
    static std::once_flag done[3];
    std::call_once(done[uint32_t(r)], [r] {
        if (r == app::Renderer::D3D12) checks[uint32_t(r)] = CheckD3D12();
        if (r == app::Renderer::D3D11) checks[uint32_t(r)] = CheckD3D11();
        if (r == app::Renderer::Vulkan) checks[uint32_t(r)] = CheckVulkan();
    });
    return checks[uint32_t(r)];
}


#endif
std::unique_ptr<Backend> Create(app::Renderer r) {
    if (r == app::Renderer::D3D12) return CreateBackend();
#ifdef _WIN32
    if (g_extension && !g_extension->SupportsPortableDraws()) return nullptr;
    if (r == app::Renderer::D3D11) return CreateD3D11Backend();
    if (r == app::Renderer::Vulkan) return CreateVulkanBackend();
#endif
    return nullptr;
}
}
bool Supported(app::Renderer r) {
    if (!Valid(r)) return false;
#ifdef _WIN32
    if (r != app::Renderer::D3D12 && g_extension && !g_extension->SupportsPortableDraws()) return false;
    return Checked(r).ok;
#else
    return r == app::Renderer::D3D12;
#endif
}
app::Renderer ActiveRenderer() { return active.load(std::memory_order_acquire); }
void RequestRenderer(app::Renderer r) {
    if (!Valid(r)) return;
    { std::lock_guard lock(app::UiLock()); failure.clear(); }
    requested.store(r, std::memory_order_release);
}
std::string RendererFailure() { std::lock_guard lock(app::UiLock()); return failure; }
std::unique_ptr<Backend> InitializeRenderer(uint32_t width, uint32_t height) {
    auto want = app::Get().renderer;
    if (!Valid(want)) want = app::Renderer::D3D12;
    auto start = [&](app::Renderer r) -> std::unique_ptr<Backend> {
        auto backend = Create(r);
        if (!backend) return nullptr;
        backend = Threaded(std::move(backend));
        if (!backend->Init(width, height)) return nullptr;
        return backend;
    };
    auto backend = start(want);
    if (!backend && want != app::Renderer::D3D12) {
        LOGE("Renderer: %s failed at startup; restoring Direct3D 12", app::RendererName(want));
        want = app::Renderer::D3D12; backend = start(want);
    }
    if (!backend) return nullptr;
    active.store(want); requested.store(want);
    app::Get().renderer = want;
    LOGR("Renderer: %s active", app::RendererName(want));
    return backend;
}
bool ApplyRenderer(Backend& backend) {
    const auto want = requested.load(std::memory_order_acquire), was = ActiveRenderer();
    if (want == was) return true;
    LOGR("Renderer: switching %s to %s", app::RendererName(was), app::RendererName(want));
    const auto result = Supported(want)
        ? backend.Replace([=] { return Create(want); }, [=] { return Create(was); })
        : ReplaceResult::Unavailable;
    if (result == ReplaceResult::Switched) {
        active.store(want, std::memory_order_release);
        LOGR("Renderer: %s active", app::RendererName(want));
        return true;
    }
    { std::lock_guard lock(app::UiLock());
        failure = std::string("Could not start ") + app::RendererName(want) + ". Previous graphics API restored.";
        if (app::Get().renderer == want) app::Get().renderer = was;
    }
    auto expected = want; requested.compare_exchange_strong(expected, was);
    LOGE("Renderer: switch failed (%u), previous %s", unsigned(result), app::RendererName(was));
    return result != ReplaceResult::Failed;
}
}
