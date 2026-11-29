// Real wrapper with controlled Vulkan surface/COM responses, no GPU required.
#include "gpu/native_swapchain.cpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {
unsigned checks = 0;
void Check(bool ok, const char* message) { ++checks; if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); } }
std::vector<VkSurfaceFormatKHR> formats;
VkResult query_error = VK_SUCCESS;
unsigned incomplete = 0, query_calls = 0;
bool no_query = false, surface_failure = false;
uint32_t forced_count = 0;
VkResult VKAPI_PTR QueryFormats(VkPhysicalDevice, VkSurfaceKHR, uint32_t* count, VkSurfaceFormatKHR* out) {
    ++query_calls;
    if (query_error != VK_SUCCESS) return query_error;
    if (!out) { *count = forced_count ? forced_count : uint32_t(formats.size()); return VK_SUCCESS; }
    if (incomplete) { --incomplete; return VK_INCOMPLETE; }
    *count = uint32_t(std::min<size_t>(*count, formats.size()));
    std::copy_n(formats.begin(), *count, out);
    return VK_SUCCESS;
}
PFN_vkVoidFunction VKAPI_PTR GetProc(VkInstance, const char*) {
    return no_query ? nullptr : reinterpret_cast<PFN_vkVoidFunction>(&QueryFormats);
}
struct Chain final : IDXGIVkSwapChain {
    ULONG refs = 1;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    DXGI_COLOR_SPACE_TYPE color = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    HRESULT color_result = S_OK, latency_result = S_OK, resize_result = S_OK;
    bool bad_event = false;
    static inline unsigned alive = 0;
    Chain() { ++alive; }
    ~Chain() { --alive; }
    HRESULT QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG AddRef() override { return ++refs; }
    ULONG Release() override { auto n = --refs; if (!n) delete this; return n; }
    HRESULT GetDesc(DXGI_SWAP_CHAIN_DESC1* out) override { *out = desc; return S_OK; }
    HRESULT GetAdapter(REFIID, void**) override { return E_NOTIMPL; }
    HRESULT GetDevice(REFIID, void**) override { return E_NOTIMPL; }
    HRESULT GetImage(UINT, REFIID, void** out) override { *out = this; return S_OK; }
    UINT GetImageIndex() override { return 0; }
    UINT GetFrameLatency() override { return desc.BufferCount; }
    HANDLE GetFrameLatencyEvent() override { return bad_event ? nullptr : gpu::native::CreateEvent(); }
    HRESULT ChangeProperties(const DXGI_SWAP_CHAIN_DESC1* value, const UINT*, IUnknown* const*) override {
        if (SUCCEEDED(resize_result)) desc = *value;
        return resize_result;
    }
    HRESULT SetPresentRegion(const RECT*) override { return S_OK; }
    HRESULT SetGammaControl(UINT, const DXGI_RGB*) override { return S_OK; }
    HRESULT SetFrameLatency(UINT) override { return latency_result; }
    HRESULT Present(UINT, UINT, const DXGI_PRESENT_PARAMETERS*) override { return S_OK; }
    UINT CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE) override { std::abort(); }
    HRESULT SetColorSpace(DXGI_COLOR_SPACE_TYPE value) override { if (SUCCEEDED(color_result)) color = value; return color_result; }
    HRESULT SetHDRMetaData(const DXGI_VK_HDR_METADATA*) override { std::abort(); }
};
struct Queue final : ID3D12CommandQueue, IDXGIVkSwapChainFactory {
    ULONG refs = 1;
    unsigned created = 0;
    HRESULT create_result = S_OK, color_result = S_OK, latency_result = S_OK;
    bool bad_event = false;
    HRESULT QueryInterface(REFIID id, void** out) override {
        if (!IsEqualGUID(id, __vkd3d_uuidof<IDXGIVkSwapChainFactory>())) return E_NOINTERFACE;
        *out = static_cast<IDXGIVkSwapChainFactory*>(this); AddRef(); return S_OK;
    }
    ULONG AddRef() override { return ++refs; }
    ULONG Release() override { return --refs; }
    HRESULT CreateSwapChain(IDXGIVkSurfaceFactory* surface, const DXGI_SWAP_CHAIN_DESC1* desc, IDXGIVkSwapChain** out) override {
        ++created;
        if (FAILED(create_result)) return create_result;
        VkSurfaceKHR native;
        if (surface->CreateSurface(reinterpret_cast<VkInstance>(1), reinterpret_cast<VkPhysicalDevice>(2), &native) != VK_SUCCESS) return E_FAIL;
        auto* chain = new Chain;
        chain->desc = *desc; chain->color_result = color_result; chain->latency_result = latency_result; chain->bad_event = bad_event;
        *out = chain; return S_OK;
    }
    HRESULT GetPrivateData(REFGUID, UINT*, void*) override { std::abort(); }
    HRESULT SetPrivateData(REFGUID, UINT, const void*) override { std::abort(); }
    HRESULT SetPrivateDataInterface(REFGUID, const IUnknown*) override { std::abort(); }
    HRESULT SetName(const WCHAR*) override { std::abort(); }
    HRESULT GetDevice(REFIID, void**) override { std::abort(); }
    void UpdateTileMappings(ID3D12Resource*, UINT, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Heap*, UINT, const D3D12_TILE_RANGE_FLAGS*, const UINT*, const UINT*, D3D12_TILE_MAPPING_FLAGS) override { std::abort(); }
    void CopyTileMappings(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, D3D12_TILE_MAPPING_FLAGS) override { std::abort(); }
    void ExecuteCommandLists(UINT, ID3D12CommandList* const*) override { std::abort(); }
    void SetMarker(UINT, const void*, UINT) override { std::abort(); }
    void BeginEvent(UINT, const void*, UINT) override { std::abort(); }
    void EndEvent() override { std::abort(); }
    HRESULT Signal(ID3D12Fence*, UINT64) override { std::abort(); }
    HRESULT Wait(ID3D12Fence*, UINT64) override { std::abort(); }
    HRESULT GetTimestampFrequency(UINT64*) override { std::abort(); }
    HRESULT GetClockCalibration(UINT64*, UINT64*) override { std::abort(); }
    D3D12_COMMAND_QUEUE_DESC* GetDesc(D3D12_COMMAND_QUEUE_DESC*) override { std::abort(); }
};
Chain* Current(gpu::NativeSwapChain& swap) {
    void* result = nullptr;
    Check(SUCCEEDED(swap.GetBuffer(0, __vkd3d_uuidof<IUnknown>(), &result)), "query current chain");
    return static_cast<Chain*>(result);
}
}
namespace logx { void Write(Level, const char*, ...) {} }
extern "C" bool SDL_Vulkan_CreateSurface(SDL_Window*, VkInstance, const VkAllocationCallbacks*, VkSurfaceKHR* out) {
    *out = reinterpret_cast<VkSurfaceKHR>(3); return !surface_failure;
}
extern "C" SDL_FunctionPointer SDL_Vulkan_GetVkGetInstanceProcAddr() { return reinterpret_cast<SDL_FunctionPointer>(&GetProc); }
extern "C" const char* SDL_GetError() { return "test surface failure"; }

int main() {
    const VkSurfaceFormatKHR hdr{VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT};
    const VkSurfaceFormatKHR sdr{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    Queue queue;
    {
        gpu::NativeSwapChain swap;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = 1280; desc.Height = 720; desc.BufferCount = 3; desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        formats = {sdr};
        Check(swap.Create(&queue, nullptr, desc), "create SDR");
        auto* original = Current(swap);
        Check(!swap.SupportsHdr(), "SDR surface unsupported");
        Check(SUCCEEDED(swap.SetHdr(false)), "SDR colorspace");
        Check(FAILED(swap.SetHdr(true)), "cannot enable HDR in SDR buffers");
        formats = {{hdr.format, sdr.colorSpace}, {sdr.format, hdr.colorSpace}};
        Check(!swap.SupportsHdr(), "reject separate format and colorspace without exact pair");
        Check(FAILED(swap.ResizeBuffers(3,1280,720,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "reject unsupported HDR candidate");
        Check(Current(swap) == original && Chain::alive == 1, "failed format candidate retains old chain");
        formats = {sdr, hdr};
        Check(swap.SupportsHdr(), "capability refreshed after HDR appears");
        incomplete = 1;
        Check(swap.SupportsHdr(), "retry changing surface format count");
        incomplete = 4; query_calls = 0;
        Check(!swap.SupportsHdr() && query_calls == 6, "bounded retry for unstable formats");
        incomplete = 0; forced_count = 5000;
        Check(!swap.SupportsHdr(), "bound untrusted format count");
        forced_count = 0; query_error = VK_ERROR_SURFACE_LOST_KHR;
        Check(!swap.SupportsHdr(), "surface query failure is not HDR");
        query_error = VK_SUCCESS;
        queue.color_result = E_FAIL;
        Check(FAILED(swap.ResizeBuffers(3,1280,720,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "colorspace failure propagated");
        Check(Current(swap) == original && Chain::alive == 1, "colorspace failure retains old chain");
        queue.color_result = S_OK; queue.latency_result = E_FAIL;
        Check(FAILED(swap.ResizeBuffers(3,1280,720,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "latency setup failure propagated");
        Check(Current(swap) == original && Chain::alive == 1, "latency setup failure retains old chain");
        queue.latency_result = S_OK; queue.bad_event = true;
        Check(FAILED(swap.ResizeBuffers(3,1280,720,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "missing latency event propagated");
        Check(Current(swap) == original && Chain::alive == 1, "missing event retains old chain");
        queue.bad_event = false;
        Check(SUCCEEDED(swap.ResizeBuffers(3,1600,900,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "HDR candidate committed");
        auto* active = Current(swap);
        Check(active != original && Chain::alive == 1 && active->desc.Width == 1600, "old chain released after success");
        Check(SUCCEEDED(swap.SetHdr(true)) && active->color == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, "FP16 scRGB selected");
        Check(FAILED(swap.SetHdr(false)), "cannot select SDR while FP16 active");
        formats = {sdr};
        Check(!swap.SupportsHdr() && FAILED(swap.SetHdr(true)), "HDR disabled or monitor change observed");
        Check(FAILED(swap.ResizeBuffers(3,1920,1080,DXGI_FORMAT_R16G16B16A16_FLOAT,0)), "HDR resize denied after capability lost");
        queue.create_result = E_FAIL;
        Check(FAILED(swap.ResizeBuffers(3,1920,1080,DXGI_FORMAT_B8G8R8A8_UNORM,0)), "SDR recreation failure propagated");
        Check(Current(swap) == active, "failed SDR fallback preserves active chain");
        queue.create_result = S_OK;
        Check(SUCCEEDED(swap.ResizeBuffers(3,1920,1080,DXGI_FORMAT_B8G8R8A8_UNORM,0)), "SDR retry succeeds");
        Check(SUCCEEDED(swap.SetHdr(false)) && Current(swap)->desc.Width == 1920, "SDR retry valid");
        const auto created = queue.created;
        Check(SUCCEEDED(swap.ResizeBuffers(3,1280,720,DXGI_FORMAT_B8G8R8A8_UNORM,0)) && queue.created == created, "same-format resize reuses chain");
        Current(swap)->resize_result = E_FAIL;
        Check(FAILED(swap.ResizeBuffers(3,800,600,DXGI_FORMAT_B8G8R8A8_UNORM,0)) && Current(swap)->desc.Width == 1280, "failed same-format resize preserved");
    }
    Check(Chain::alive == 0 && queue.refs == 1, "all COM references released");
    no_query = true;
    {
        gpu::NativeSwapChain swap; DXGI_SWAP_CHAIN_DESC1 desc{}; desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.BufferCount = 3;
        Check(swap.Create(&queue,nullptr,desc) && !swap.SupportsHdr(), "missing Vulkan query leaves SDR usable");
    }
    Check(Chain::alive == 0 && queue.refs == 1, "missing-query cleanup");
    std::printf("PASS %u native HDR swapchain capability/transition/recovery checks\n", checks);
}
