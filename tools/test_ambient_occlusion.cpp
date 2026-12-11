// Real D3D12 execution of the production AO effect against synthetic geometry.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>
#include "common/ambient_occlusion.h"
#include "common/ambient_occlusion_shader.h"
#include "gpu/compiler.h"
#include "core/log.h"

namespace app { std::filesystem::path ExeDir() { return std::filesystem::current_path()/"out/tests/ambient-occlusion"; } }
namespace logx { void Write(Level, const char* text, ...) {
    va_list args; va_start(args,text); std::vfprintf(stderr,text,args); va_end(args); std::fputc('\n',stderr);
} }
namespace {
using Microsoft::WRL::ComPtr;
unsigned checks=0;
int quality=2;
int Quality() { return quality; }
void Check(bool pass,const char* message) {
    ++checks; if(!pass) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
void HR(HRESULT result,const char* message) {
    if(FAILED(result)) std::fprintf(stderr,"HRESULT=%08X %s\n",unsigned(result),message);
    Check(SUCCEEDED(result),message);
}
using Pixel=std::array<uint8_t,4>;
constexpr Pixel kBase={204,153,102,94};
constexpr const char* kGeometry=R"(
cbuffer Shape : register(b0) { float width, height, nearZ, pattern; }
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv=float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
float ps(float4 pixel : SV_Position) : SV_Depth {
    if(pattern==2) return 0;
    float x=pixel.x/width*2-1;
    // Front plane z=100 and a perpendicular right wall x=40: concave corner.
    float z=pattern==1 && x>0.4 ? 40/x : 100;
    return nearZ/z;
}
)";

struct Harness final : gpu::Context {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12InfoQueue> debug;
    ComPtr<ID3D12DescriptorHeap> descriptors,rtvs,dsvs;
    ComPtr<ID3D12RootSignature> geometry_root;
    ComPtr<ID3D12PipelineState> geometry;
    gpu::Target color,depth;
    std::vector<ComPtr<ID3D12Resource>> garbage;
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    UINT64 sequence=0,scene_id=0;
    unsigned used=0,allocations=0;
    uint32_t increment=0;

    Harness() {
        ComPtr<ID3D12Debug> layer;
        if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)))) {
            layer->EnableDebugLayer(); std::puts("D3D12 debug layer enabled");
        } else std::puts("D3D12 debug layer unavailable; device/fence checks remain active");
        ComPtr<IDXGIFactory6> factory;
        HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");
        ComPtr<IDXGIAdapter1> adapter;
        for(UINT i=0;factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                IID_PPV_ARGS(&adapter))!=DXGI_ERROR_NOT_FOUND;++i) {
            DXGI_ADAPTER_DESC1 desc{}; adapter->GetDesc1(&desc);
            if(!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE) &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))) {
                std::printf("GPU: %ls vendor=%04X device=%04X\n",desc.Description,desc.VendorId,desc.DeviceId); break;
            }
            adapter.Reset();
        }
        if(!device) {
            HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)),"WARP fallback adapter");
            HR(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)),"WARP fallback device");
            std::puts("GPU: WARP fallback");
        }
        device.As(&debug);
        for(auto format:{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R8G8_UNORM,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT}) {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
            HR(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&support,sizeof(support)),"AO format query");
            std::printf("AO format=%u support1=%08X support2=%08X gather=%d load=%d store=%d\n",unsigned(format),
                unsigned(support.Support1),unsigned(support.Support2),!!(support.Support1&D3D12_FORMAT_SUPPORT1_SHADER_GATHER),
                !!(support.Support1&D3D12_FORMAT_SUPPORT1_SHADER_LOAD),!!(support.Support2&D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE));
        }
        D3D12_COMMAND_QUEUE_DESC q{};
        HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");
        HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
        HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");
        HR(list->Close(),"close initial list");
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1024,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&descriptors)),"SRV/UAV heap");
        hd={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)),"RTV heap");
        hd={D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&dsvs)),"DSV heap");
        increment=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_ROOT_PARAMETER param{}; param.ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param.Constants={0,0,4}; D3D12_ROOT_SIGNATURE_DESC rd{1,&param,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Check(CreateRootSignature(rd,geometry_root),"geometry root");
    }
    ~Harness() { CloseHandle(event); }
    ID3D12Device* Device() override { return device.Get(); }
    ID3D12GraphicsCommandList* List() override { return list.Get(); }
    void Transition(ID3D12Resource* resource,D3D12_RESOURCE_STATES& current,D3D12_RESOURCE_STATES wanted) override {
        if(current==wanted) return;
        D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,current,wanted};
        list->ResourceBarrier(1,&b); current=wanted;
    }
    void Release(ComPtr<ID3D12Resource> resource) override { garbage.push_back(std::move(resource)); }
    D3D12_CPU_DESCRIPTOR_HANDLE View(const gpu::Target&) override { return rtvs->GetCPUDescriptorHandleForHeapStart(); }
    void Unbind() override {}
    ID3D12Resource* Feedback(gpu::Target&) override { return nullptr; }
    gpu::Target* FindColorTarget(const gpu::State&) override { return &color; }
    Descriptors AllocateDescriptors(uint32_t count) override {
        Check(used+count<=1024,"descriptor bounds"); ++allocations;
        auto cpu=descriptors->GetCPUDescriptorHandleForHeapStart(); cpu.ptr+=SIZE_T(used)*increment;
        auto gpu=descriptors->GetGPUDescriptorHandleForHeapStart(); gpu.ptr+=UINT64(used)*increment;
        used+=count; return {cpu,gpu,increment};
    }
    D3D12_GPU_VIRTUAL_ADDRESS UploadConstants(const void* data, uint32_t size) override {
        D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=(size+255)&~255u; d.Height=d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1; d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD}; ComPtr<ID3D12Resource> buffer;
        HR(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&buffer)),"constant buffer");
        void* mapped=nullptr; D3D12_RANGE empty{}; HR(buffer->Map(0,&empty,&mapped),"constant map");
        std::memcpy(mapped,data,size); buffer->Unmap(0,nullptr);
        auto address=buffer->GetGPUVirtualAddress(); Release(std::move(buffer)); return address;
    }
    void RestoreGraphicsRoot() override { list->SetGraphicsRootSignature(geometry_root.Get()); }
    bool CreateRootSignature(const D3D12_ROOT_SIGNATURE_DESC& desc,ComPtr<ID3D12RootSignature>& root) override {
        ComPtr<ID3DBlob> bytes,error;
        HRESULT result=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,&error);
        if(error) std::fprintf(stderr,"%s",static_cast<const char*>(error->GetBufferPointer()));
        return SUCCEEDED(result)&&SUCCEEDED(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root)));
    }
    void Blit(ID3D12Resource*,DXGI_FORMAT,const float[4],bool,bool,uint32_t,float,DXGI_FORMAT) override { Check(false,"unexpected Blit"); }
    void Pass(const char*,const char*,DXGI_FORMAT,D3D12_CPU_DESCRIPTOR_HANDLE,uint32_t,uint32_t,
              ID3D12Resource* const[3],const DXGI_FORMAT[3],const float[8],float) override { Check(false,"unexpected Pass"); }
    void Capture(gpu::Target&,const char*,float) override {}
    float Scale() const override { return 1; }
    void GuestSize(uint32_t& w,uint32_t& h) const override { w=color.w; h=color.h; }
    uint64_t Presents() const override { return scene_id; }
    void DebugMessages() {
        if(!debug) return;
        unsigned bad=0;
        for(UINT64 i=0;i<debug->GetNumStoredMessages();++i) {
            SIZE_T size=0; debug->GetMessage(i,nullptr,&size); std::vector<uint8_t> data(size);
            auto* msg=reinterpret_cast<D3D12_MESSAGE*>(data.data()); debug->GetMessage(i,msg,&size);
            if(msg->Severity<=D3D12_MESSAGE_SEVERITY_WARNING) {
                std::fprintf(stderr,"D3D12 severity=%u id=%u: %s\n",unsigned(msg->Severity),unsigned(msg->ID),msg->pDescription); ++bad;
            }
        }
        debug->ClearStoredMessages(); Check(!bad,"no D3D12 warnings/errors");
    }
    void Targets(unsigned w,unsigned h,unsigned samples) {
        for(DXGI_FORMAT format:{DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_D24_UNORM_S8_UINT}) {
            D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{format,samples,D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE,0};
            HR(device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS,&q,sizeof(q)),"MSAA support query");
            Check(q.NumQualityLevels>0,"requested physical MSAA supported");
        }
        color={}; depth={};
        for(auto* t:{&color,&depth}) {
            t->depth=t==&depth; t->w=t->width=w; t->h=t->height=h; t->samples=samples;
            t->fmt=t->depth?DXGI_FORMAT_D24_UNORM_S8_UINT:DXGI_FORMAT_R8G8B8A8_UNORM;
            t->state=t->depth?D3D12_RESOURCE_STATE_DEPTH_WRITE:D3D12_RESOURCE_STATE_RENDER_TARGET;
            D3D12_RESOURCE_DESC desc{}; desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width=w;desc.Height=h;desc.DepthOrArraySize=desc.MipLevels=1;
            desc.Format=t->depth?DXGI_FORMAT_R24G8_TYPELESS:t->fmt;desc.SampleDesc.Count=samples;
            desc.Flags=t->depth?D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL:D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,t->state,nullptr,IID_PPV_ARGS(&t->res)),"synthetic target");
        }
        device->CreateRenderTargetView(color.res.Get(),nullptr,View(color));
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};dsv.Format=depth.fmt;
        dsv.ViewDimension=samples>1?D3D12_DSV_DIMENSION_TEXTURE2DMS:D3D12_DSV_DIMENSION_TEXTURE2D;
        device->CreateDepthStencilView(depth.res.Get(),&dsv,dsvs->GetCPUDescriptorHandleForHeapStart());
        std::vector<uint8_t> vs,ps;
        Check(gpu::CompileHlsl(std::string("#define vs main\n")+kGeometry,L"vs_6_0",vs),"geometry VS");
        Check(gpu::CompileHlsl(std::string("#define ps main\n")+kGeometry,L"ps_6_0",ps),"geometry PS");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};pd.pRootSignature=geometry_root.Get();pd.VS={vs.data(),vs.size()};pd.PS={ps.data(),ps.size()};
        pd.SampleMask=UINT_MAX;pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pd.RasterizerState.DepthClipEnable=TRUE;
        pd.DepthStencilState.DepthEnable=TRUE;pd.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;pd.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        pd.DepthStencilState.FrontFace=pd.DepthStencilState.BackFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};
        pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pd.DSVFormat=depth.fmt;pd.SampleDesc.Count=samples;
        geometry.Reset();HR(device->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&geometry)),"geometry PSO");
    }
    void Finish() {
        HR(list->Close(),"close list");ID3D12CommandList* lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),++sequence),"fence signal");HR(fence->SetEventOnCompletion(sequence,event),"fence event");
        Check(WaitForSingleObject(event,20000)==WAIT_OBJECT_0,"GPU completes within timeout");
        HR(device->GetDeviceRemovedReason(),"GPU remains available");DebugMessages();garbage.clear();
    }
    std::vector<Pixel> Run(unsigned w,unsigned h,unsigned samples,int pattern,int level,bool valid=true,bool duplicate=false,float tan_x=1.f) {
        Targets(w,h,samples);quality=level;
        condemned2::AmbientOcclusion effect(Quality);effect.Reset(*this);
        HR(allocator->Reset(),"allocator reset");HR(list->Reset(allocator.Get(),nullptr),"list reset");used=allocations=0;
        ID3D12DescriptorHeap* heaps[]={descriptors.Get()};list->SetDescriptorHeaps(1,heaps);
        const auto dsv=dsvs->GetCPUDescriptorHandleForHeapStart();float clear[4];for(unsigned i=0;i<4;++i)clear[i]=kBase[i]/255.f;
        list->ClearRenderTargetView(View(color),clear,0,nullptr);list->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,0,0,0,nullptr);
        list->SetGraphicsRootSignature(geometry_root.Get());list->SetPipelineState(geometry.Get());
        const float constants[4]={float(w),float(h),10,float(pattern)};list->SetGraphicsRoot32BitConstants(0,4,constants,0);
        list->OMSetRenderTargets(0,nullptr,FALSE,&dsv);const D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};const D3D12_RECT sc{0,0,LONG(w),LONG(h)};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);
        gpu::State state{};state.scene_projection={++scene_id,tan_x,tan_x*float(h)/float(w),0,0,10,{0,0,int(w),int(h)},valid,true};
        gpu::ResolveArgs args{};args.source=4;args.dst_format=22;args.rect={0,0,int(w),int(h)};
        effect.Resolve(*this,state,depth,args);
        Check(allocations==0,"base pass only arms AO before lighting");
        state.scene_projection.lighting_complete=true;
        effect.Bound(*this,state,&color,&depth);
        if(duplicate)effect.Bound(*this,state,&color,&depth);
        Check(allocations==((level&&valid)?1u:0u),"AO descriptor allocation tracks enabled eligible scene exactly once");
        auto readable=color.res;auto readstate=color.state;
        if(samples>1) {
            auto desc=color.res->GetDesc();desc.Alignment=0;desc.SampleDesc.Count=1;desc.Flags=D3D12_RESOURCE_FLAG_NONE;D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            readable.Reset();readstate=D3D12_RESOURCE_STATE_RESOLVE_DEST;
            HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,readstate,nullptr,IID_PPV_ARGS(&readable)),"resolved color");
            Transition(color.res.Get(),color.state,D3D12_RESOURCE_STATE_RESOLVE_SOURCE);list->ResolveSubresource(readable.Get(),0,color.res.Get(),0,color.fmt);
        }
        Transition(readable.Get(),readstate,D3D12_RESOURCE_STATE_COPY_SOURCE);
        auto desc=readable->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;device->GetCopyableFootprints(&desc,0,1,0,&fp,nullptr,nullptr,&bytes);
        D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;bd.Height=bd.DepthOrArraySize=bd.MipLevels=1;bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};ComPtr<ID3D12Resource> readback;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)),"readback buffer");
        D3D12_TEXTURE_COPY_LOCATION src{readable.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
        D3D12_TEXTURE_COPY_LOCATION dst{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};dst.PlacedFootprint=fp;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        Finish();void* mapped=nullptr;HR(readback->Map(0,nullptr,&mapped),"readback map");std::vector<Pixel> pixels(size_t(w)*h);
        for(unsigned y=0;y<h;++y)std::memcpy(pixels.data()+size_t(y)*w,static_cast<uint8_t*>(mapped)+size_t(y)*fp.Footprint.RowPitch,w*sizeof(Pixel));
        D3D12_RANGE none{};readback->Unmap(0,&none);
        uint64_t hash=14695981039346656037ull;
        unsigned min=255,max=0,dark=0,alpha_bad=0,bright=0,changed=0,flat_dark=0;for(const auto& p:pixels) {
            for(auto byte:p){hash^=byte;hash*=1099511628211ull;}
            min=std::min(min,unsigned(p[0]));max=std::max(max,unsigned(p[0]));dark+=p[0]<200;
            alpha_bad+=p[3]!=kBase[3];bright+=p[0]>kBase[0]||p[1]>kBase[1]||p[2]>kBase[2];
            changed+=p!=kBase;flat_dark+=p[0]<202;
        }
        std::printf("case %ux%u MSAA%u shape=%d quality=%d valid=%d duplicate=%d tanX=%g RGBred min=%u max=%u dark=%u alpha=94\n",w,h,samples,pattern,level,valid,duplicate,tan_x,min,max,dark);std::fflush(stdout);
        std::printf("pixels red corners=%u,%u,%u,%u center=%u changed=%u flat_dark=%u hash=%016llX\n",pixels[0][0],pixels[w-1][0],pixels[(h-1)*w][0],pixels.back()[0],pixels[(h/2)*w+w/2][0],changed,flat_dark,static_cast<unsigned long long>(hash));std::fflush(stdout);
        Check(!alpha_bad,"native alpha unchanged");Check(!bright,"AO cannot brighten native RGB");
        Check(min>=145,"contact strength preserves at least roughly 71 percent of opaque lighting");
        if(!level||!valid||pattern==2)Check(!changed,"disabled, ineligible and clear scenes unchanged");
        else if(pattern==0) Check(!flat_dark,"flat plane neutral including odd edges and wide/narrow frusta");
        if(level&&valid&&pattern==1)Check(min<198&&dark>10,"concave corner gains measurable contact shading");
        return pixels;
    }
};
}
struct NativePlanProbe : gpu::SceneContext {
    unsigned calls=0;
    bool succeed=true;
    bool SupportsSceneFormat(DXGI_FORMAT) override { return true; }
    void Capture(gpu::Target&,const char*,float) override {}
    bool ExecuteEffect(const gpu::ComputeEffect& p,const gpu::Target& depth,const gpu::Target&) override {
        ++calls;
        Check(p.textures.size()==6 && p.dispatches.size()==12 && p.constants.size()==5,"native CACAO complete dispatch graph");
        Check(p.textures[1].width==(depth.w+1)/2 && p.textures[1].height==(depth.h+1)/2,"native CACAO rounds odd sizes up");
        Check(p.dispatches[0].shader==(depth.samples>1?1u:0u),"native CACAO selects matching depth sample type");
        Check(p.dispatches[3].shader==unsigned(quality+3),"native CACAO selects requested quality");
        Check(p.dispatches.back().shader==(quality==1?9u:8u),"native CACAO selects matching apply kernel");
        bool written[6][4][4]{};
        for(const auto& d:p.dispatches) {
            Check(d.shader<p.shader_count && d.constants<p.constants.size() && d.x && d.y && d.z,"native dispatch valid");
            auto view=[&](const gpu::EffectView& v,bool write) {
                if(v.texture<0) { Check(!write || v.texture==-2,"external depth never written"); return; }
                Check(unsigned(v.texture)<p.textures.size(),"native resource index valid");
                const auto& t=p.textures[v.texture];
                Check(v.mip<t.mips && v.layers && v.first+v.layers<=t.layers,"native view bounds valid");
                for(unsigned l=v.first;l<v.first+v.layers;++l) {
                    if(write)written[v.texture][v.mip][l]=true;
                    else Check(written[v.texture][v.mip][l],"native resource initialized before read");
                }
            };
            for(const auto& v:d.reads)view(v,false);
            for(const auto& v:d.writes)view(v,true);
        }
        Check(p.output==2 && written[p.output][0][0],"native AO output produced");
        return succeed;
    }
};
void TestNativePlan() {
    NativePlanProbe c;
    condemned2::AmbientOcclusion effect(Quality);
    gpu::Target depth{},color{};
    depth.depth=true; depth.w=depth.width=color.w=color.width=129;
    depth.h=depth.height=color.h=color.height=97;
    gpu::State state{};
    state.scene_projection={1,1,97.f/129,0,0,10,{0,0,129,97},true,true};
    gpu::ResolveArgs args{};args.source=4;args.dst_format=22;args.rect={0,0,129,97};
    auto run=[&] {
        state.scene_projection.lighting_complete=false;
        const auto before=c.calls;
        effect.ResolveScene(c,state,depth,&color,args);
        Check(c.calls==before,"native base resolve only arms AO");
        state.scene_projection.lighting_complete=true;
        effect.BoundScene(c,state,&color,&depth);
    };
    for(int q:{1,2,3})for(unsigned samples:{1u,2u,4u,8u}) {
        quality=q;depth.samples=color.samples=samples;effect.ResetScene();
        unsigned before=c.calls;run();run();Check(c.calls==before+1,"native AO once per scene");
    }
    quality=0;effect.ResetScene();unsigned before=c.calls;run();Check(c.calls==before,"native AO off untouched");
    quality=2;effect.ResetScene();args.rect.x1=1;run();Check(c.calls==before,"partial depth resolve skipped");args.rect.x1=0;
    c.succeed=false;run();++state.scene_projection.id;run();Check(c.calls==before+1,"failed native AO suppressed");
    c.succeed=true;quality=3;run();Check(c.calls==before+2,"quality change retries failed native AO");
}
int main() {
    TestNativePlan();
    Harness h;
    for(unsigned samples:{1u,2u,4u,8u})for(auto size:{std::pair{128u,96u},std::pair{129u,97u}}) {
        h.Run(size.first,size.second,samples,0,2);h.Run(size.first,size.second,samples,1,2);
        h.Run(size.first,size.second,samples,2,2);h.Run(size.first,size.second,samples,1,0);
    }
    h.Run(129,97,1,1,1);h.Run(129,97,1,1,3);h.Run(129,97,1,1,2,false);
    const auto a=h.Run(129,97,1,1,2);const auto b=h.Run(129,97,1,1,2,true,true);
    Check(a==b,"static sampling deterministic and repeated scene id not double shaded");
    h.Run(129,97,1,0,2,true,false,0.1f);
    for (int q : {1,2,3}) {
        h.Run(320,200,1,0,q); h.Run(320,200,1,1,q); h.Run(320,200,1,2,q);
    }
    std::printf("PASS: %u native dispatch-plan and D3D12 GPU AO checks\n",checks);
}
