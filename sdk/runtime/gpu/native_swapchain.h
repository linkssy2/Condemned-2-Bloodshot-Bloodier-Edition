#pragma once
#include "gpu/native_d3d12.h"
#include <vulkan/vulkan.h>
#include <vkd3d_swapchain_factory.h>
struct SDL_Window;

namespace gpu {
struct NativeSurfaceInfo;
class NativeSwapChain {
    Microsoft::WRL::ComPtr<IDXGIVkSwapChain> chain_;
    Microsoft::WRL::ComPtr<IDXGIVkSwapChainFactory> factory_;
    std::shared_ptr<NativeSurfaceInfo> surface_;
    SDL_Window* window_ = nullptr;
    DXGI_SWAP_CHAIN_DESC1 desc_{};
    void* latency_ = nullptr;
    HRESULT Replace(const DXGI_SWAP_CHAIN_DESC1& desc);
public:
    ~NativeSwapChain();
    bool Create(ID3D12CommandQueue* queue, SDL_Window* window, const DXGI_SWAP_CHAIN_DESC1& desc);
    HRESULT GetBuffer(UINT index, REFIID id, void** out) { return chain_->GetImage(index, id, out); }
    UINT GetCurrentBackBufferIndex() { return chain_->GetImageIndex(); }
    HRESULT ResizeBuffers(UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags);
    bool SupportsHdr() const;
    // Call after ResizeBuffers; the renderer must drain/release its old buffers first.
    HRESULT SetHdr(bool enabled);
    bool WaitReady();
    HRESULT Present(UINT sync, UINT flags);
    NativeSwapChain* operator->() { return this; }
};
}
