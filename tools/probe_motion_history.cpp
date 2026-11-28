#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dxcapi.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <cstring>
#include <vector>
#include "gpu/shaders.h"
#include "core/log.h"

namespace logx { void Write(Level, const char* f, ...) { va_list a;va_start(a,f);vfprintf(stderr,f,a);va_end(a);fputs("\n",stderr); } }
namespace {
using Microsoft::WRL::ComPtr;
using Pixel=std::array<float,4>;
constexpr unsigned W=32,H=16,N=W*H;
unsigned checks;
void Check(bool ok,const char* why) { ++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);} }
void HR(HRESULT hr,const char* why){if(FAILED(hr))std::fprintf(stderr,"HRESULT %08X\n",unsigned(hr));Check(SUCCEEDED(hr),why);}
ComPtr<IDxcBlob> Compile(const std::string& source,const wchar_t* target){
    static HMODULE library=LoadLibraryW(L"out/build/release/dxcompiler.dll");
    auto create=library?reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(library,"DxcCreateInstance")):nullptr;
    Check(create,"packaged DXC loaded");ComPtr<IDxcCompiler3> compiler;HR(create(CLSID_DxcCompiler,IID_PPV_ARGS(&compiler)),"DXC compiler");
    DxcBuffer src{source.data(),source.size(),DXC_CP_UTF8};const wchar_t* args[]={L"-E",L"main",L"-T",target,L"-HV",L"2021",L"-O3",L"-Gis",L"-Qstrip_debug",L"-Qstrip_reflect"};
    ComPtr<IDxcResult> result;HR(compiler->Compile(&src,args,UINT(std::size(args)),nullptr,IID_PPV_ARGS(&result)),"compile request");
    HRESULT status;result->GetStatus(&status);ComPtr<IDxcBlobUtf8> error;result->GetOutput(DXC_OUT_ERRORS,IID_PPV_ARGS(&error),nullptr);
    if(error&&error->GetStringLength())std::fprintf(stderr,"%s",error->GetStringPointer());HR(status,"production shader compiles");
    ComPtr<IDxcBlob> blob;HR(result->GetOutput(DXC_OUT_OBJECT,IID_PPV_ARGS(&blob),nullptr),"compiled DXIL");return blob;
}
struct Raster {
    ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;UINT64 sequence=0;HANDLE event=CreateEventW(nullptr,false,false,nullptr);
    ComPtr<ID3D12RootSignature> root;ComPtr<ID3D12PipelineState> pipeline;ComPtr<ID3D12DescriptorHeap> views,rtvs;
    std::array<ComPtr<ID3D12Resource>,3> tex,upload;
    ComPtr<ID3D12Resource> out,read,cb;D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};UINT64 bytes=0;
    ComPtr<ID3D12Resource> Buffer(UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES hp{type};D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)),"buffer");return r;
    }
    void Barrier(ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);}
    Raster(const std::string& pixel){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"WARP adapter");HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)),"D3D12 WARP device");
        D3D12_COMMAND_QUEUE_DESC q{};HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");HR(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");HR(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"command list");HR(list->Close(),"initial close");HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,3,0,0,0};D3D12_ROOT_PARAMETER params[2]{};params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[0].Descriptor.ShaderRegister=0;params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[1].DescriptorTable={1,&range};
        D3D12_STATIC_SAMPLER_DESC samplers[3]{};for(unsigned i=0;i<3;++i){auto& d=samplers[i];d.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;d.AddressU=d.AddressV=d.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;d.MaxLOD=D3D12_FLOAT32_MAX;d.ShaderRegister=i;d.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;}
        D3D12_ROOT_SIGNATURE_DESC rd{2,params,3,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};ComPtr<ID3DBlob> blob,error;HR(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error),"serialize root");HR(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
        auto vs=Compile("struct O {float4 p:SV_Position;float4 v[16]:TEXCOORD0;};O main(uint id:SV_VertexID){O o;float2 uv=float2(id&1,id>>1);o.p=float4(uv.x*2-1,1-uv.y*2,0,1);[unroll]for(uint i=0;i<16;i++)o.v[i]=float4(uv,0,0);return o;}",L"vs_6_0"),ps=Compile(pixel,L"ps_6_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};pd.pRootSignature=root.Get();pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pd.PS={ps->GetBufferPointer(),ps->GetBufferSize()};pd.SampleMask=~0u;pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pd.RasterizerState.DepthClipEnable=true;pd.BlendState.RenderTarget[0].RenderTargetWriteMask=15;pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pd.NumRenderTargets=1;pd.RTVFormats[0]=DXGI_FORMAT_R32G32B32A32_FLOAT;pd.SampleDesc.Count=1;HR(dev->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&pipeline)),"native shader pipeline");
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)),"SRV heap");hd={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)),"RTV heap");
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;d.SampleDesc.Count=1;
        dev->GetCopyableFootprints(&d,0,1,0,&footprint,nullptr,nullptr,&bytes);D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};auto at=views->GetCPUDescriptorHandleForHeapStart();UINT step=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for(unsigned i=0;i<3;++i){HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&tex[i])),"input texture");D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=d.Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;dev->CreateShaderResourceView(tex[i].Get(),&v,at);at.ptr+=step;upload[i]=Buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);}
        d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&out)),"output");dev->CreateRenderTargetView(out.Get(),nullptr,rtvs->GetCPUDescriptorHandleForHeapStart());read=Buffer(bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);cb=Buffer(256*sizeof(Pixel),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    }
    ~Raster(){CloseHandle(event);}
    std::array<Pixel,N> Draw(const std::array<Pixel,N>& current,const std::array<Pixel,N>& history,float velocity,float weight){
        HR(allocator->Reset(),"reset allocator");HR(list->Reset(allocator.Get(),pipeline.Get()),"reset list");
        std::array<Pixel,N> vel;vel.fill({velocity,velocity,0,0});const Pixel* inputs[]={current.data(),vel.data(),history.data()};
        for(unsigned i=0;i<3;++i){void* p;D3D12_RANGE none{0,0};HR(upload[i]->Map(0,&none,&p),"map input");for(unsigned y=0;y<H;++y)std::memcpy(static_cast<char*>(p)+y*footprint.Footprint.RowPitch,inputs[i]+y*W,W*sizeof(Pixel));upload[i]->Unmap(0,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);D3D12_TEXTURE_COPY_LOCATION from{upload[i].Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=footprint;D3D12_TEXTURE_COPY_LOCATION to{tex[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
        std::array<Pixel,256> c{};c[219][0]=c[220][0]=weight;c[221][0]=0;c[252]={.176033f,.0269955f,0,0};c[253]={0,.199471f,-.018f,1};c[254]={-.5f,.00876415f,.036f,.120985f};c[255]={1.2f,.2f,.0196078f,.0647588f};void* p;D3D12_RANGE none{0,0};HR(cb->Map(0,&none,&p),"map constants");std::memcpy(p,c.data(),sizeof(c));cb->Unmap(0,nullptr);
        ID3D12DescriptorHeap* heaps[]={views.Get()};list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(root.Get());list->SetGraphicsRootConstantBufferView(0,cb->GetGPUVirtualAddress());list->SetGraphicsRootDescriptorTable(1,views->GetGPUDescriptorHandleForHeapStart());
        D3D12_VIEWPORT vp{0,0,float(W),float(H),0,1};D3D12_RECT sc{0,0,W,H};list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);auto rt=rtvs->GetCPUDescriptorHandleForHeapStart();list->OMSetRenderTargets(1,&rt,false,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);list->DrawInstanced(4,1,0,0);
        Barrier(out.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION from{out.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};D3D12_TEXTURE_COPY_LOCATION to{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=footprint;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(out.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);HR(list->Close(),"close list");ID3D12CommandList* lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(fence.Get(),++sequence),"signal fence");HR(fence->SetEventOnCompletion(sequence,event),"wait fence");Check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"GPU completes");
        HR(read->Map(0,nullptr,&p),"read pixels");std::array<Pixel,N> result;for(unsigned y=0;y<H;++y)std::memcpy(result.data()+y*W,static_cast<char*>(p)+y*footprint.Footprint.RowPitch,W*sizeof(Pixel));read->Unmap(0,&none);return result;
    }
};
}
int main(){
    std::ifstream in("evidence/xdk-shader-verified/yeti.shaderlib",std::ios::binary);std::vector<unsigned char>b{std::istreambuf_iterator<char>(in),{}};
    auto be=[&](size_t p){return uint32_t(b.at(p))<<24|uint32_t(b.at(p+1))<<16|uint32_t(b.at(p+2))<<8|b.at(p+3);};
    size_t p=0x21a8c,info=p+be(p+24),off=p+be(p+4)+be(info),n=be(info+4)/4;std::vector<uint32_t> code(n);for(size_t i=0;i<n;++i)code[i]=be(off+i*4);
    gpu::ShaderInfo si;auto hlsl=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},si);Check(si.unknown==0,"native shader has no unknown instructions");
    std::ofstream("evidence/windows-emitter-54/motion-blend-current.hlsl")<<hlsl;Raster raster(hlsl);
    std::array<Pixel,N> current,history;for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){current[y*W+x]={x/float(W),y/float(H),.2f,.3f};history[y*W+x]={.8f,1-y/float(H),.6f,(x&1)?.1f:.8f};}
    const float tap_sum=2*(.00876415f+.0269955f+.0647588f+.120985f+.176033f)+.199471f;
    std::printf("native Gaussian tap sum=%.9g (capture constants)\n",tap_sum);
    for(float velocity:{.5f,0.f,1.f})for(float weight:{0.f,.2f,.9f}){
        auto result=raster.Draw(current,history,velocity,weight);float error=0;
        for(unsigned i=0;i<N;++i)for(unsigned c=0;c<4;++c){float expected=current[i][c]*(velocity==.5f?1.f:tap_sum);if(c<3||history[i][c]>expected)expected+=(history[i][c]-expected)*weight;error=std::max(error,std::abs(result[i][c]-expected));}
        std::printf("scale=0 velocity=%.1f history_weight=%.1f max_error=%.8g\n",velocity,weight,error);Check(error<2e-5,"native shader matches tap sum and exact history interpolation");
    }
    auto accumulated=history;for(unsigned f=0;f<30;++f)accumulated=raster.Draw(current,accumulated,1,.9f);
    float decay_error=0;for(unsigned i=0;i<N;++i)for(unsigned c=0;c<3;++c){const float now=current[i][c]*tap_sum;const float expected=now+(history[i][c]-now)*std::pow(.9f,30.f);decay_error=std::max(decay_error,std::abs(accumulated[i][c]-expected));}
    std::printf("30-frame history decay max_error=%.8g\n",decay_error);Check(decay_error<2e-5,"history decays at the exact native per-frame factor");
    auto cleared=raster.Draw(current,accumulated,1,0);float error=0;for(unsigned i=0;i<N;++i)for(unsigned c=0;c<4;++c)error=std::max(error,std::abs(cleared[i][c]-current[i][c]*tap_sum));
    std::printf("history zero reset max_error=%.8g\n",error);Check(error<2e-5,"zero history weight clears accumulated previous image immediately");
    std::printf("PASS %u native motion shader WARP checks\n",checks);
}
