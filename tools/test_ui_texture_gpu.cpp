// Real WARP upload/render/readback and deferred descriptor retirement.
// verify_ui_texture_gpu.ps1 extracts the exact production methods into .inc files.
// Only backend storage and frame scheduling are supplied by this fixture.
#define NOMINMAX
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include "gpu/backend.h"

namespace app {
std::recursive_mutex& UiLock() { static std::recursive_mutex mutex; return mutex; }
}
namespace gpu {
namespace {
using Microsoft::WRL::ComPtr;
#include "production-prelude.inc"
struct Frame {
    std::vector<ComPtr<ID3D12Resource>> garbage;
    std::vector<uint32_t> retired_ui_slots;
};
class D3D12Backend {
public:
    ComPtr<ID3D12Device> dev_;
    ComPtr<ID3D12GraphicsCommandList> cl_;
    ComPtr<ID3D12DescriptorHeap> ui_heap_;
    struct UiTexture { ComPtr<ID3D12Resource> resource; uint32_t slot; uint64_t bytes; };
    std::unordered_map<uint64_t, UiTexture> ui_textures_;
    std::vector<uint32_t> ui_free_slots_;
    std::vector<uint64_t> ui_delete_;
    uint32_t ui_next_slot_ = 1;
    uint64_t ui_texture_bytes_ = 0;
    Frame frames_[3];
    unsigned frame_ = 0;
    Frame& CurrentFrame() { return frames_[frame_]; }
    uint64_t MakeUiTexture(uint32_t, uint32_t, const uint8_t*);
    void RetireUiTextures();
    void RecycleUiSlots(Frame&);
    void Transition(ID3D12Resource*, D3D12_RESOURCE_STATES&, D3D12_RESOURCE_STATES);
#include "production-queue.inc"
};
thread_local D3D12Backend* g_ui_frame_backend = nullptr;
D3D12Backend* g_ui_backend = nullptr;
#include "production-methods.inc"
}
// Native upload/readback fixture entry points. The renderer-neutral handle
// registry is tested separately by test_ui_texture_switch.cpp.
uint64_t CreateUiTexture(uint32_t w, uint32_t h, const uint8_t* rgba) {
    return g_ui_frame_backend ? g_ui_frame_backend->MakeUiTexture(w, h, rgba) : 0;
}
void DestroyUiTexture(uint64_t id) {
    std::lock_guard lock(app::UiLock());
    if (id && g_ui_backend) g_ui_backend->QueueUiTextureDelete(id);
}
}

namespace {
using Microsoft::WRL::ComPtr;
unsigned checks = 0;
void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) { std::fprintf(stderr, "FAIL %u: %s\n", checks, message); std::exit(1); }
}
void HR(HRESULT result, const char* message) {
    if (FAILED(result)) std::fprintf(stderr, "HRESULT %08X\n", unsigned(result));
    Check(SUCCEEDED(result), message);
}
ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
    ComPtr<ID3DBlob> bytes, errors;
    const HRESULT result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr,
                                     "main", target, 0, 0, &bytes, &errors);
    if (errors) std::fprintf(stderr, "%s", static_cast<const char*>(errors->GetBufferPointer()));
    HR(result, "fixture shader compilation"); return bytes;
}
struct Raster {
    gpu::D3D12Backend backend;
    ComPtr<ID3D12CommandQueue> queue;
    std::array<ComPtr<ID3D12CommandAllocator>, 3> allocators;
    std::array<ComPtr<ID3D12GraphicsCommandList>, 3> lists;
    ComPtr<ID3D12Fence> fence, gate;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    std::array<ComPtr<ID3D12Resource>, 3> targets, readbacks;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 total = 0;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    Raster() {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "DXGI factory");
        HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "WARP adapter");
        HR(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&backend.dev_)), "WARP device");
        D3D12_COMMAND_QUEUE_DESC q{};
        HR(backend.dev_->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "queue");
        HR(backend.dev_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "completion fence");
        HR(backend.dev_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)), "GPU hold fence");
        Check(event != nullptr, "fence event");
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                                      gpu::kUiTextures, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        HR(backend.dev_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&backend.ui_heap_)), "production-sized UI heap");
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        HR(backend.dev_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtvs)), "RTV heap");
        const auto desc = gpu::TextureDesc(DXGI_FORMAT_R8G8B8A8_UNORM, 3, 2);
        backend.dev_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
        for (unsigned i = 0; i < 3; ++i) {
            HR(backend.dev_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators[i])), "allocator");
            HR(backend.dev_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators[i].Get(), nullptr,
                                              IID_PPV_ARGS(&lists[i])), "command list");
            D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT}; auto target_desc = desc;
            target_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            HR(backend.dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &target_desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&targets[i])), "target");
            backend.dev_->CreateRenderTargetView(targets[i].Get(), nullptr, Rtv(i));
            hp.Type = D3D12_HEAP_TYPE_READBACK; const auto buffer = gpu::BufferDesc(total);
            HR(backend.dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &buffer,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readbacks[i])), "readback");
        }
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER parameter{}; parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameter.DescriptorTable = {1, &range}; parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC signature{1, &parameter, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> blob, errors;
        HR(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors), "root serialization");
        HR(backend.dev_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "root signature");
        const auto vs = Compile("float4 main(uint id:SV_VertexID):SV_Position {float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}", "vs_5_0");
        const auto ps = Compile("Texture2D<float4> t:register(t0);float4 main(float4 p:SV_Position):SV_Target{return t.Load(int3(int2(p.xy),0));}", "ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC state{}; state.pRootSignature = root.Get();
        state.VS = {vs->GetBufferPointer(), vs->GetBufferSize()}; state.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        state.SampleMask = ~0u; state.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        state.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; state.RasterizerState.DepthClipEnable = TRUE;
        state.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
        state.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        state.NumRenderTargets = 1; state.RTVFormats[0] = desc.Format; state.SampleDesc.Count = 1;
        HR(backend.dev_->CreateGraphicsPipelineState(&state, IID_PPV_ARGS(&pipeline)), "sampling pipeline");
        gpu::g_ui_backend = &backend;
    }
    ~Raster() { gpu::g_ui_backend = nullptr; CloseHandle(event); }
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv(unsigned frame) {
        auto value = rtvs->GetCPUDescriptorHandleForHeapStart();
        value.ptr += frame * backend.dev_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        return value;
    }
    void Frame(unsigned frame) { backend.frame_ = frame; backend.cl_ = lists[frame]; }
    uint64_t Create(const uint8_t* pixels) {
        std::lock_guard lock(app::UiLock()); gpu::g_ui_frame_backend = &backend;
        const uint64_t result = gpu::CreateUiTexture(3, 2, pixels);
        gpu::g_ui_frame_backend = nullptr; return result;
    }
    void Draw(unsigned frame, uint64_t texture) {
        auto* list = lists[frame].Get();
        ID3D12DescriptorHeap* heaps[]{backend.ui_heap_.Get()}; list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(root.Get()); list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootDescriptorTable(0, {texture});
        const D3D12_VIEWPORT viewport{0, 0, 3, 2, 0, 1}; const D3D12_RECT scissor{0, 0, 3, 2};
        list->RSSetViewports(1, &viewport); list->RSSetScissorRects(1, &scissor);
        const auto rtv = Rtv(frame); list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->DrawInstanced(3, 1, 0, 0);
        auto state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        backend.Transition(targets[frame].Get(), state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{}, to{}; from.pResource = targets[frame].Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; to.pResource = readbacks[frame].Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = footprint;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        HR(list->Close(), "close render list"); ID3D12CommandList* commands[]{list};
        queue->ExecuteCommandLists(1, commands); HR(queue->Signal(fence.Get(), frame + 1), "signal completion");
    }
    void Wait(unsigned value) {
        HR(fence->SetEventOnCompletion(value, event), "completion event");
        Check(WaitForSingleObject(event, 10000) == WAIT_OBJECT_0, "GPU completion within bound");
    }
    void Pixels(unsigned frame, const std::array<uint8_t, 24>& expected) {
        void* raw = nullptr; D3D12_RANGE range{0, size_t(total)};
        HR(readbacks[frame]->Map(0, &range, &raw), "map rendered pixels");
        for (size_t y = 0; y < 2; ++y)
            Check(std::memcmp(static_cast<uint8_t*>(raw) + footprint.Offset + y * footprint.Footprint.RowPitch,
                              expected.data() + y * 12, 12) == 0, "all RGBA bytes match after descriptor sampling");
        const D3D12_RANGE none{0, 0}; readbacks[frame]->Unmap(0, &none);
    }
};
}

int main() {
    Raster raster; auto& backend = raster.backend;
    std::array<uint8_t, 24> first{}, second{}, third{};
    for (size_t i = 0; i < first.size(); ++i) { first[i] = uint8_t(i * 9); second[i] = uint8_t(255 - i * 7); third[i] = uint8_t(i * 3 + 40); }
    Check(gpu::CreateUiTexture(3, 2, first.data()) == 0, "creation outside render UI callback fails");
    raster.Frame(0); gpu::g_ui_frame_backend = &backend;
    Check(!gpu::CreateUiTexture(0, 2, first.data()) && !gpu::CreateUiTexture(3, 0, first.data()) &&
          !gpu::CreateUiTexture(4097, 2, first.data()) && !gpu::CreateUiTexture(3, 4097, first.data()) &&
          !gpu::CreateUiTexture(3, 2, nullptr), "invalid dimensions and null pixels fail");
    gpu::g_ui_frame_backend = nullptr;
    const auto one = raster.Create(first.data()); Check(one && backend.ui_textures_.at(one).slot == 1, "first texture leaves font descriptor zero untouched");
    HR(raster.queue->Wait(raster.gate.Get(), 1), "hold GPU before first draw");
    raster.Draw(0, one);
    Check(raster.fence->GetCompletedValue() == 0, "first texture still in flight");
    raster.Frame(1);
    std::thread deletion([&] { gpu::DestroyUiTexture(one); gpu::DestroyUiTexture(one); gpu::DestroyUiTexture(0); }); deletion.join();
    { std::lock_guard lock(app::UiLock()); backend.RetireUiTextures(); }
    Check(backend.ui_textures_.empty() && backend.ui_free_slots_.empty() &&
          backend.frames_[1].retired_ui_slots.size() == 1, "duplicate deletion retires once without early descriptor reuse");
    const auto two = raster.Create(second.data()); Check(two && two != one, "new texture cannot overwrite in-flight descriptor");
    raster.Draw(1, two);
    HR(raster.gate->Signal(1), "release GPU hold"); raster.Wait(2);
    raster.Pixels(0, first); raster.Pixels(1, second);
    Check(backend.frames_[1].retired_ui_slots.size() == 1, "retired slot stays pending until fence-driven recycling");
    backend.frames_[1].garbage.clear(); backend.RecycleUiSlots(backend.frames_[1]);
    Check(backend.ui_free_slots_.size() == 1, "completed frame releases descriptor slot");
    raster.Frame(2); const auto three = raster.Create(third.data());
    Check(three == one, "completed descriptor can be reused"); raster.Draw(2, three); raster.Wait(3); raster.Pixels(2, third);
    Check(backend.ui_texture_bytes_ == 48, "live texture budget excludes the retired image exactly once");
    const auto bytes = backend.ui_texture_bytes_; backend.ui_texture_bytes_ = gpu::kUiTextureBudget;
    Check(raster.Create(first.data()) == 0, "budget exhaustion fails without resource mutation"); backend.ui_texture_bytes_ = bytes;
    ComPtr<ID3D12InfoQueue> messages;
    if (SUCCEEDED(backend.dev_.As(&messages))) {
        for (UINT64 i = 0; i < messages->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
            SIZE_T bytes = 0; messages->GetMessage(i, nullptr, &bytes); std::vector<uint8_t> storage(bytes);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data()); messages->GetMessage(i, message, &bytes);
            if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) std::fprintf(stderr, "%s\n", message->pDescription);
            Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "D3D12 debug layer has no corruption/error");
        }
    }
    std::printf("PASS %u production UI texture WARP upload/sample/readback/retirement checks\n", checks);
}
