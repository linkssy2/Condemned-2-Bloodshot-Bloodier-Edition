#include "gpu/native_swapchain.h"
#include "gpu/native_event.h"
#include "gpu/compiler.h"
#include "core/log.h"
#include "imgui.h"
#include "backends/imgui_impl_dx12.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdarg>
#include <filesystem>
namespace { std::filesystem::path root; unsigned checks=0;
void Check(bool ok, const char* label) { ++checks; if (!ok) { std::fprintf(stderr,"FAIL %s\n",label); std::exit(1); } } }
namespace app { std::filesystem::path ExeDir() { return root; } }
namespace logx { void Write(Level,const char* fmt,...) { va_list a;va_start(a,fmt);std::vfprintf(stderr,fmt,a);va_end(a);std::fputc('\n',stderr); } }
int main(int argc,char**argv) {
    using Microsoft::WRL::ComPtr;
    Check(argc==2,"fixture argument");root=argv[1];Check(!std::filesystem::exists(root),"fresh fixture");std::filesystem::create_directories(root);
    Check(SDL_Init(SDL_INIT_VIDEO),"SDL3 initialization");
    auto* window=SDL_CreateWindow("Native graphics test",320,180,SDL_WINDOW_VULKAN|SDL_WINDOW_HIDDEN);
    Check(window,"SDL3 Vulkan window");
    {
    ComPtr<ID3D12Device> device;Check(SUCCEEDED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))),"native device");
    D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;ComPtr<ID3D12CommandQueue> queue;
    Check(SUCCEEDED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))),"queue");
    gpu::NativeSwapChain swap;DXGI_SWAP_CHAIN_DESC1 desc{};desc.Width=320;desc.Height=180;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=3;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Check(swap.Create(queue.Get(),window,desc),"production native swapchain");
    const bool hdr_supported=swap.SupportsHdr();
    std::printf("Native surface FP16/scRGB support: %s\n",hdr_supported?"yes":"no");
    Check(SUCCEEDED(swap.SetHdr(false)),"explicit SDR color space");
    Check(FAILED(swap.SetHdr(true)),"HDR cannot tag SDR buffers");
    if(!hdr_supported) {
        Check(FAILED(swap.ResizeBuffers(3,320,180,DXGI_FORMAT_R16G16B16A16_FLOAT,0)),"unsupported HDR replacement rejected");
        ComPtr<ID3D12Resource> retained;
        Check(SUCCEEDED(swap.GetBuffer(0,IID_PPV_ARGS(&retained)))&&retained->GetDesc().Format==desc.Format,"failed HDR replacement preserves SDR buffer");
        Check(SUCCEEDED(swap.SetHdr(false)),"SDR remains selectable after failed HDR replacement");
    }
    ComPtr<ID3D12DescriptorHeap> rtvs,srv;D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=3;
    Check(SUCCEEDED(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs))),"RTV heap");
    hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=1;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    Check(SUCCEEDED(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&srv))),"ImGui heap");
    auto rt=rtvs->GetCPUDescriptorHandleForHeapStart();auto stride=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(320,180);io.DeltaTime=1.0f/60;
    Check(ImGui_ImplDX12_Init(device.Get(),3,desc.Format,srv.Get(),srv->GetCPUDescriptorHandleForHeapStart(),srv->GetGPUDescriptorHandleForHeapStart()),"native ImGui renderer init");
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;
    Check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator))),"allocator");
    Check(SUCCEEDED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list))),"list");
    Check(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))),"fence");
    void* done=gpu::native::CreateEvent();Check(done,"eventfd");
    for (unsigned frame=0;frame<9;++frame) {
        if(frame) {Check(SUCCEEDED(allocator->Reset()),"reset allocator");Check(SUCCEEDED(list->Reset(allocator.Get(),nullptr)),"reset list");}
        if(frame==6) {
            ComPtr<ID3D12Resource> held;
            Check(SUCCEEDED(swap.GetBuffer(0,IID_PPV_ARGS(&held))),"hold resize dependency");
            Check(FAILED(swap.ResizeBuffers(3,400,240,desc.Format,0)),"native resize failure remains visible");
            held.Reset();
            SDL_SetWindowSize(window,400,240);SDL_PumpEvents();Check(SUCCEEDED(swap.ResizeBuffers(3,400,240,desc.Format,0)),"production resize retry");io.DisplaySize=ImVec2(400,240);
        }
        Check(swap.WaitReady(),"production latency wait");auto bi=swap.GetCurrentBackBufferIndex();Check(bi<3,"backbuffer index");
        ComPtr<ID3D12Resource> image;Check(SUCCEEDED(swap.GetBuffer(bi,IID_PPV_ARGS(&image))),"backbuffer");
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{rt.ptr+bi*stride};device->CreateRenderTargetView(image.Get(),nullptr,rtv);
        auto image_desc=image->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT rows;UINT64 row_bytes,total;
        device->GetCopyableFootprints(&image_desc,0,1,0,&fp,&rows,&row_bytes,&total);
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;D3D12_RESOURCE_DESC rd{};rd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;rd.Width=total;rd.Height=1;rd.DepthOrArraySize=1;rd.MipLevels=1;rd.SampleDesc.Count=1;rd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> readback;Check(SUCCEEDED(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback))),"readback");
        D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;barrier.Transition.pResource=image.Get();barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;list->ResourceBarrier(1,&barrier);
        const float clear[]={.25f,.5f,.75f,1};list->ClearRenderTargetView(rtv,clear,0,nullptr);list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
        ImGui_ImplDX12_NewFrame();ImGui::NewFrame();ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(100,60),ImVec2(220,120),IM_COL32(255,0,0,255));ImGui::Render();
        ID3D12DescriptorHeap* heaps[]={srv.Get()};list->SetDescriptorHeaps(1,heaps);ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(),list.Get());
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_RENDER_TARGET;barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION from{},to{};from.pResource=image.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;to.pResource=readback.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=fp;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PRESENT;list->ResourceBarrier(1,&barrier);Check(SUCCEEDED(list->Close()),"close");
        ID3D12CommandList* commands[]={list.Get()};queue->ExecuteCommandLists(1,commands);Check(SUCCEEDED(queue->Signal(fence.Get(),frame+1)),"signal");Check(SUCCEEDED(fence->SetEventOnCompletion(frame+1,done)),"fence event");Check(gpu::native::WaitEvent(done,10000),"fence wait");
        void* pixels=nullptr;D3D12_RANGE range{0,size_t(total)};Check(SUCCEEDED(readback->Map(0,&range,&pixels)),"read pixels");auto* p=static_cast<uint8_t*>(pixels);
        Check(p[0]==64&&p[1]==128&&p[2]==191&&p[3]==255,"native clear pixels");auto* center=p+90*fp.Footprint.RowPitch+160*4;
        Check(center[0]==255&&center[1]==0&&center[2]==0&&center[3]==255,"actual DXC ImGui triangle pixels");D3D12_RANGE empty{};readback->Unmap(0,&empty);
        Check(SUCCEEDED(swap.Present(frame%2,0)),"production present");SDL_PumpEvents();
    }
    gpu::native::CloseEvent(done);ImGui_ImplDX12_Shutdown();ImGui::DestroyContext();
    size_t entries=0;std::string error;Check(gpu::FlushShaderCache(entries,error)&&entries==2,"native ImGui shaders persisted");
    }
    SDL_DestroyWindow(window);SDL_Quit();std::printf("PASS %u native SDL3/vkd3d/ImGui render/readback/resize checks\n",checks);
}
