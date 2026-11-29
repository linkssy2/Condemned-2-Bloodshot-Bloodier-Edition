#include "gpu/native_swapchain.h"
#include "gpu/native_event.h"
#include "core/log.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <atomic>
#include <vector>

namespace gpu {
struct NativeSurfaceInfo {
    VkPhysicalDevice device = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR formats = nullptr;
    bool SupportsHdr() const {
        if (!device || !surface || !formats) return false;
        // The native vkd3d check only tests colorspace, not the required format pair.
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            uint32_t count = 0;
            if (formats(device, surface, &count, nullptr) != VK_SUCCESS || !count || count > 4096) return false;
            std::vector<VkSurfaceFormatKHR> values(count);
            const auto result = formats(device, surface, &count, values.data());
            if (result == VK_INCOMPLETE) continue;
            if (result != VK_SUCCESS || count > values.size()) return false;
            for (uint32_t i = 0; i < count; ++i)
                if (values[i].format == VK_FORMAT_R16G16B16A16_SFLOAT &&
                    values[i].colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT) return true;
            return false;
        }
        return false;
    }
};
namespace {
class Surface final : public IDXGIVkSurfaceFactory {
    std::atomic<ULONG> refs_{1};
    SDL_Window* window_;
    std::shared_ptr<NativeSurfaceInfo> info_;
public:
    Surface(SDL_Window* window, std::shared_ptr<NativeSurfaceInfo> info) : window_(window), info_(std::move(info)) {}
    HRESULT QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!IsEqualGUID(id, __vkd3d_uuidof<IUnknown>()) && !IsEqualGUID(id, __vkd3d_uuidof<IDXGIVkSurfaceFactory>())) return E_NOINTERFACE;
        *out = this; AddRef(); return S_OK;
    }
    ULONG AddRef() override { return ++refs_; }
    ULONG Release() override { auto n = --refs_; if (!n) delete this; return n; }
    VkResult CreateSurface(VkInstance instance, VkPhysicalDevice device, VkSurfaceKHR* out) override {
        if (SDL_Vulkan_CreateSurface(window_, instance, nullptr, out)) {
            info_->device = device;
            info_->surface = *out;
            const auto proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
            if (proc) info_->formats = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(
                proc(instance, "vkGetPhysicalDeviceSurfaceFormatsKHR"));
            return VK_SUCCESS;
        }
        LOGE("Vulkan surface: %s", SDL_GetError());
        return VK_ERROR_INITIALIZATION_FAILED;
    }
};
}
NativeSwapChain::~NativeSwapChain() { native::CloseEvent(latency_); }
bool NativeSwapChain::Create(ID3D12CommandQueue* queue, SDL_Window* window, const DXGI_SWAP_CHAIN_DESC1& desc) {
    if (FAILED(queue->QueryInterface(IID_PPV_ARGS(&factory_)))) return false;
    window_ = window;
    return SUCCEEDED(Replace(desc));
}
HRESULT NativeSwapChain::Replace(const DXGI_SWAP_CHAIN_DESC1& requested) {
    auto info = std::make_shared<NativeSurfaceInfo>();
    Microsoft::WRL::ComPtr<Surface> surface;
    surface.Attach(new Surface(window_, info));
    auto desc = requested;
    desc.Flags |= DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    Microsoft::WRL::ComPtr<IDXGIVkSwapChain> candidate;
    HRESULT hr = factory_->CreateSwapChain(surface.Get(), &desc, &candidate);
    if (FAILED(hr)) { LOGE("Vulkan swapchain: %08x", uint32_t(hr)); return hr; }
    if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
        if (!info->SupportsHdr()) return DXGI_ERROR_UNSUPPORTED;
        if (FAILED(hr = candidate->SetColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709))) return hr;
    }
    if (FAILED(hr = candidate->SetFrameLatency(desc.BufferCount))) return hr;
    // GetFrameLatencyEvent duplicates the native descriptor; own exactly one until teardown.
    auto latency = candidate->GetFrameLatencyEvent();
    if (!latency || intptr_t(latency) == -1) return E_FAIL;
    native::CloseEvent(latency_);
    latency_ = latency;
    chain_ = std::move(candidate);
    surface_ = std::move(info);
    desc_ = desc;
    return S_OK;
}
HRESULT NativeSwapChain::ResizeBuffers(UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags) {
    auto desc = desc_;
    desc.BufferCount = count; desc.Width = w; desc.Height = h; desc.Format = format;
    desc.Flags = flags | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    // A new surface refreshes vkd3d's cached HDR formats and leaves the old chain intact on failure.
    if (format != desc_.Format) return Replace(desc);
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT && !SupportsHdr()) return DXGI_ERROR_UNSUPPORTED;
    HRESULT hr = chain_->ChangeProperties(&desc, nullptr, nullptr);
    if (SUCCEEDED(hr)) desc_ = desc;
    return hr;
}
bool NativeSwapChain::SupportsHdr() const { return surface_ && surface_->SupportsHdr(); }
HRESULT NativeSwapChain::SetHdr(bool enabled) {
    if (!chain_ || enabled != (desc_.Format == DXGI_FORMAT_R16G16B16A16_FLOAT)) return E_INVALIDARG;
    if (enabled && !SupportsHdr()) return DXGI_ERROR_UNSUPPORTED;
    return chain_->SetColorSpace(enabled ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
}
bool NativeSwapChain::WaitReady() {
    // The native WSI implementation supplies an eventfd; waiting bounds its presentation queue.
    return native::WaitEvent(latency_, 10000);
}
HRESULT NativeSwapChain::Present(UINT sync, UINT flags) {
    return chain_->Present(sync, flags, nullptr);
}
}
