#include "gpu/native_swapchain.h"
#include "gpu/native_event.h"
#include "core/log.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <atomic>

namespace gpu {
namespace {
class Surface final : public IDXGIVkSurfaceFactory {
    std::atomic<ULONG> refs_{1};
    SDL_Window* window_;
public:
    explicit Surface(SDL_Window* window) : window_(window) {}
    HRESULT QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!IsEqualGUID(id, __vkd3d_uuidof<IUnknown>()) && !IsEqualGUID(id, __vkd3d_uuidof<IDXGIVkSurfaceFactory>())) return E_NOINTERFACE;
        *out = this; AddRef(); return S_OK;
    }
    ULONG AddRef() override { return ++refs_; }
    ULONG Release() override { auto n = --refs_; if (!n) delete this; return n; }
    VkResult CreateSurface(VkInstance instance, VkPhysicalDevice, VkSurfaceKHR* out) override {
        if (SDL_Vulkan_CreateSurface(window_, instance, nullptr, out)) return VK_SUCCESS;
        LOGE("Vulkan surface: %s", SDL_GetError());
        return VK_ERROR_INITIALIZATION_FAILED;
    }
};
}
NativeSwapChain::~NativeSwapChain() { native::CloseEvent(latency_); }
bool NativeSwapChain::Create(ID3D12CommandQueue* queue, SDL_Window* window, const DXGI_SWAP_CHAIN_DESC1& desc) {
    Microsoft::WRL::ComPtr<IDXGIVkSwapChainFactory> factory;
    if (FAILED(queue->QueryInterface(IID_PPV_ARGS(&factory)))) return false;
    Microsoft::WRL::ComPtr<Surface> surface;
    surface.Attach(new Surface(window));
    desc_ = desc;
    desc_.Flags |= DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    HRESULT hr = factory->CreateSwapChain(surface.Get(), &desc_, &chain_);
    if (FAILED(hr)) { LOGE("Vulkan swapchain: %08x", uint32_t(hr)); return false; }
    if (FAILED(chain_->SetFrameLatency(desc_.BufferCount))) return false;
    // GetFrameLatencyEvent duplicates the native descriptor; own exactly one until teardown.
    latency_ = chain_->GetFrameLatencyEvent();
    return latency_ && intptr_t(latency_) != -1;
}
HRESULT NativeSwapChain::ResizeBuffers(UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags) {
    auto desc = desc_;
    desc.BufferCount = count; desc.Width = w; desc.Height = h; desc.Format = format;
    desc.Flags = flags | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    HRESULT hr = chain_->ChangeProperties(&desc, nullptr, nullptr);
    if (SUCCEEDED(hr)) desc_ = desc;
    return hr;
}
bool NativeSwapChain::WaitReady() {
    // The native WSI implementation supplies an eventfd; waiting bounds its presentation queue.
    return native::WaitEvent(latency_, 10000);
}
HRESULT NativeSwapChain::Present(UINT sync, UINT flags) {
    return chain_->Present(sync, flags, nullptr);
}
}
