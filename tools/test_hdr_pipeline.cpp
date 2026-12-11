// Private own-source HDR verification. Actual translated title shaders and D3D12 readback.
// Raster fixture follows probe_afterimage_precision.cpp; never ships native shader bytes.
#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dxcapi.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <cstring>
#include <vector>
#include "gpu/shaders.h"
#include "common/hdr_scene.h"
#include "gpu/hdr_output.h"
#include "gpu/resolve_shader.h"
#include "gpu/hdr_ui_shader.h"
#include <limits>
#include <bit>
#include "core/log.h"
#include "../src/common/afterimage_shader.cpp"

namespace logx { void Write(Level, const char* f, ...) { va_list a;va_start(a,f);vfprintf(stderr,f,a);va_end(a);fputs("\n",stderr); } }
// AO is independently tested; this fixture executes the production title shader hooks only.
namespace condemned2 {
struct AmbientOcclusion::Impl {};
AmbientOcclusion::AmbientOcclusion(int (*)()) {}
AmbientOcclusion::~AmbientOcclusion()=default;
void AmbientOcclusion::Reset(gpu::Context&) {}
bool AmbientOcclusion::Bound(gpu::Context&,const gpu::State&,gpu::Target*,gpu::Target*) { return false; }
bool AmbientOcclusion::BoundScene(gpu::SceneContext&,const gpu::State&,gpu::Target*,gpu::Target*) { return false; }
void AmbientOcclusion::Present(gpu::Context&) {}
void AmbientOcclusion::Resolve(gpu::Context&,const gpu::State&,gpu::Target&,const gpu::ResolveArgs&) {}
void AmbientOcclusion::ResetScene() {}
void AmbientOcclusion::ResolveScene(gpu::SceneContext&,const gpu::State&,gpu::Target&,gpu::Target*,const gpu::ResolveArgs&) {}
}
namespace {
using Microsoft::WRL::ComPtr;
using Pixel=std::array<float,4>;
#ifndef C2_RASTER_HEIGHT
#define C2_RASTER_HEIGHT 2
#endif
constexpr unsigned W=256,H=C2_RASTER_HEIGHT,N=W*H;
constexpr unsigned ConstantCount=288; // Includes the display pass's 256-entry gamma ramp.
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
    std::array<ComPtr<ID3D12Resource>,4> tex,upload;
    ComPtr<ID3D12Resource> out,read,cb,drawcb;D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{},out_footprint{};UINT64 bytes=0,out_bytes=0;
    ComPtr<ID3D12Resource> Buffer(UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES hp{type};D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)),"buffer");return r;
    }
    void Barrier(ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);}
    Raster(const std::string& pixel){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"WARP adapter");HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)),"D3D12 WARP device");
        D3D12_COMMAND_QUEUE_DESC q{};HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");HR(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");HR(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"command list");HR(list->Close(),"initial close");HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,0,0,0};D3D12_ROOT_PARAMETER params[4]{};params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[0].Descriptor.ShaderRegister=0;params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[1].DescriptorTable={1,&range};params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[2].Descriptor.ShaderRegister=2;params[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[3].Descriptor.ShaderRegister=1;
        D3D12_STATIC_SAMPLER_DESC samplers[4]{};for(unsigned i=0;i<4;++i){auto& d=samplers[i];d.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;d.AddressU=d.AddressV=d.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;d.MaxLOD=D3D12_FLOAT32_MAX;d.ShaderRegister=i;d.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;}
        D3D12_ROOT_SIGNATURE_DESC rd{4,params,4,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};ComPtr<ID3DBlob> blob,error;HR(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error),"serialize root");HR(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
        auto vs=Compile("struct O {float4 p:SV_Position;float4 v[16]:TEXCOORD0;};O main(uint id:SV_VertexID){O o;float2 uv=float2(id&1,id>>1);o.p=float4(uv.x*2-1,1-uv.y*2,0,1);[unroll]for(uint i=0;i<16;i++)o.v[i]=float4(uv,0,0);return o;}",L"vs_6_0"),ps=Compile(pixel,L"ps_6_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};pd.pRootSignature=root.Get();pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pd.PS={ps->GetBufferPointer(),ps->GetBufferSize()};pd.SampleMask=~0u;pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pd.RasterizerState.DepthClipEnable=true;pd.BlendState.RenderTarget[0].RenderTargetWriteMask=15;pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pd.NumRenderTargets=1;pd.RTVFormats[0]=DXGI_FORMAT_R32G32B32A32_FLOAT;pd.SampleDesc.Count=1;HR(dev->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&pipeline)),"native shader pipeline");
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,4,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)),"SRV heap");hd={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)),"RTV heap");
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;d.SampleDesc.Count=1;
        dev->GetCopyableFootprints(&d,0,1,0,&footprint,nullptr,nullptr,&bytes);D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};auto at=views->GetCPUDescriptorHandleForHeapStart();UINT step=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for(unsigned i=0;i<4;++i){HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&tex[i])),"input texture");D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=d.Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;dev->CreateShaderResourceView(tex[i].Get(),&v,at);at.ptr+=step;upload[i]=Buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);}
        d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;dev->GetCopyableFootprints(&d,0,1,0,&out_footprint,nullptr,nullptr,&out_bytes);d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&out)),"output");dev->CreateRenderTargetView(out.Get(),nullptr,rtvs->GetCPUDescriptorHandleForHeapStart());read=Buffer(out_bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);cb=Buffer(ConstantCount*sizeof(Pixel),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);drawcb=Buffer(sizeof(gpu::DrawConstants),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    }
    ~Raster(){CloseHandle(event);}
    std::vector<Pixel> Draw(const std::array<std::vector<Pixel>,4>& data,const std::array<Pixel,ConstantCount>& c, bool hdr=false,
                            const D3D12_VIEWPORT* viewport=nullptr,const D3D12_RECT* clip=nullptr){
        HR(allocator->Reset(),"reset allocator");HR(list->Reset(allocator.Get(),pipeline.Get()),"reset list");
        const Pixel* inputs[]={data[0].data(),data[1].data(),data[2].data(),data[3].data()};
        for(unsigned i=0;i<4;++i){void* p;D3D12_RANGE none{0,0};HR(upload[i]->Map(0,&none,&p),"map input");for(unsigned y=0;y<H;++y)std::memcpy(static_cast<char*>(p)+y*footprint.Footprint.RowPitch,inputs[i]+y*W,W*sizeof(Pixel));upload[i]->Unmap(0,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);D3D12_TEXTURE_COPY_LOCATION from{upload[i].Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=footprint;D3D12_TEXTURE_COPY_LOCATION to{tex[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
        void* p;D3D12_RANGE none{0,0};HR(cb->Map(0,&none,&p),"map constants");std::memcpy(p,c.data(),sizeof(c));cb->Unmap(0,nullptr);gpu::DrawConstants draw{};draw.ext[0]=draw.ext[1]=1;draw.ext[2]=hdr?1.f:0.f;HR(drawcb->Map(0,&none,&p),"map draw constants");std::memcpy(p,&draw,sizeof(draw));drawcb->Unmap(0,nullptr);
        ID3D12DescriptorHeap* heaps[]={views.Get()};list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(root.Get());list->SetGraphicsRootConstantBufferView(0,cb->GetGPUVirtualAddress());list->SetGraphicsRootConstantBufferView(3,cb->GetGPUVirtualAddress());list->SetGraphicsRootConstantBufferView(2,drawcb->GetGPUVirtualAddress());list->SetGraphicsRootDescriptorTable(1,views->GetGPUDescriptorHandleForHeapStart());
        D3D12_VIEWPORT vp{0,0,float(W),float(H),0,1};D3D12_RECT sc{0,0,W,H};if(viewport)vp=*viewport;if(clip)sc=*clip;list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);auto rt=rtvs->GetCPUDescriptorHandleForHeapStart();list->OMSetRenderTargets(1,&rt,false,nullptr);const float black[4]={};list->ClearRenderTargetView(rt,black,0,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);list->DrawInstanced(4,1,0,0);
        Barrier(out.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION from{out.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};D3D12_TEXTURE_COPY_LOCATION to{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=out_footprint;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(out.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);HR(list->Close(),"close list");ID3D12CommandList* lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(fence.Get(),++sequence),"signal fence");HR(fence->SetEventOnCompletion(sequence,event),"wait fence");Check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"GPU completes");
        HR(read->Map(0,nullptr,&p),"read pixels");std::vector<Pixel> result(N);for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)for(unsigned c=0;c<4;++c)result[y*W+x][c]=reinterpret_cast<float*>(static_cast<unsigned char*>(p)+y*out_footprint.Footprint.RowPitch)[x*4+c];read->Unmap(0,&none);return result;
    }
};
}

namespace {
std::vector<uint32_t> Microcode(size_t p) {
    std::ifstream in("evidence/xdk-shader-verified/yeti.shaderlib",std::ios::binary);
    std::vector<unsigned char>b{std::istreambuf_iterator<char>(in),{}};
    auto be=[&](size_t p){return uint32_t(b.at(p))<<24|uint32_t(b.at(p+1))<<16|uint32_t(b.at(p+2))<<8|b.at(p+3);};
    size_t info=p+be(p+24),off=p+be(p+4)+be(info),n=be(info+4)/4;
    std::vector<uint32_t> code(n);for(size_t i=0;i<n;++i)code[i]=be(off+i*4);return code;
}
std::array<Pixel,ConstantCount> Constants(unsigned draw) {
    std::ifstream file("evidence/ambient-occlusion/live-captures-5/frame_18007/draws.txt");
    std::string line;bool active=false;unsigned read=0;std::array<Pixel,ConstantCount> constants{};
    while(std::getline(file,line)) {
        unsigned n=0;if(sscanf(line.c_str(),"%u draw",&n)==1 && !line.empty() && line[0]!=' '){if(active)break;active=n==draw;}
        unsigned index,bits[4];if(active && sscanf(line.c_str(),"     ps_bits c%u %x %x %x %x",&index,bits,bits+1,bits+2,bits+3)==5 && index<256){memcpy(constants[index].data(),bits,16);++read;}
    }
    Check(read>0,"captured native constants loaded");return constants;
}
float Linear(float x){x=std::max(x,0.f);return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);}
std::array<std::vector<Pixel>,4> Inputs(Pixel p={0,0,0,0}){std::array<std::vector<Pixel>,4>d;for(auto& t:d)t.assign(N,p);return d;}
void Near(float a,float b,float tolerance,const char* why){if(std::abs(a-b)>tolerance)fprintf(stderr,"got %.9g expected %.9g tolerance %.9g\n",a,b,tolerance);Check(std::isfinite(a)&&std::abs(a-b)<=tolerance,why);}
}
int main(){
    Afterimage hooks(nullptr);
    const auto gps=Microcode(0x9670C);
    Check(condemned2::GpsPromptProgram(gps.data(),gps.size()) && hooks.PixelOutput(gps.data(),gps.size()).empty(),
          "GPS packed extension constants never enable generic HDR output");
    for(const auto& spec:std::array<std::pair<size_t,condemned2::HdrProgram>,5>{{{0x1D9D8,condemned2::HdrProgram::Downsample},{0x1541C,condemned2::HdrProgram::Blur},{0x19798,condemned2::HdrProgram::BlurSecond},{0x10F20,condemned2::HdrProgram::Exposure},{0x403BD4,condemned2::HdrProgram::Film}}}){
        auto code=Microcode(spec.first);Check(condemned2::IdentifyHdrProgram(code.data(),code.size())==spec.second,"native HDR fingerprint matches exact program");
        for(auto& word:code){word^=1;Check(condemned2::IdentifyHdrProgram(code.data(),code.size())==condemned2::HdrProgram::Other,"mutated native program excluded");word^=1;}
        gpu::ShaderInfo info;gpu::g_shader_hooks=&hooks;auto source=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);Check(info.unknown==0&&!source.empty(),"all native HDR stages translate");Compile(source,L"ps_6_0");
    }
    for(const auto& spec:std::array<std::pair<size_t,unsigned>,2>{{{0x10F20,937},{0x403BD4,939}}}) {
        auto code=Microcode(spec.first);gpu::ShaderInfo info;gpu::g_shader_hooks=nullptr;auto original=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
        gpu::g_shader_hooks=&hooks;auto modified=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
        Raster baseline(original),hdr(modified);auto c=Constants(spec.second);auto inputs=Inputs();
        for(unsigned i=0;i<N;++i){float v=float(i%W)/(W-1);for(auto& t:inputs)t[i]={v,.5f*v,.25f*v,.37f};}
        auto native=baseline.Draw(inputs,c),off=hdr.Draw(inputs,c,false);Check(native==off,"HDR Off is bit-identical actual native GPU output");
        printf("stage %u HDR Off exact native readback verified\n",spec.second);
        if(spec.second==937){
            inputs=Inputs();for(unsigned i=0;i<N;++i){float v=8.f*float(i%W)/(W-1);inputs[1][i]={v,v,v,.37f};}
            auto out=hdr.Draw(inputs,c,true),ref=baseline.Draw(inputs,c,false);
            float previous=-1;for(unsigned i=0;i<W;++i){float v=inputs[1][i][0];float expected=v<=1?ref[i][0]:1.6f*(1-std::exp(-1.f))+1.6f*std::exp(-1.f)*(v-1);
                for(unsigned k=0;k<3;++k)Near(out[i][k],expected,.00002f,"native exposure/tangent highlight GPU result");
                Check(out[i][0]>=previous,"exposure headroom remains monotonic");previous=out[i][0];Near(out[i][3]*255,std::nearbyint(out[i][3]*255),.0001f,"alpha stays byte-valued");
            }Check(out[W-1][0]>4,"actual >1 source preserved through exposure");printf("exposure source8 => %.8f native %.8f\n",out[W-1][0],ref[W-1][0]);
            // Both scene and bloom above one must not invert the screen blend.
            inputs=Inputs({2,2,2,.2f});auto combined=hdr.Draw(inputs,c,true);Check(combined[0][0]>1 && std::isfinite(combined[0][0]),"high scene+bloom never invert or become nonfinite");
        }else{
            // Uniform fixtures isolate grading from the authored chromatic-aberration UVs.
            for(float source:{0.f,.25f,.75f,1.f,2.f,4.f,8.f}){
                inputs=Inputs({0,0,0,0});inputs[0].assign(N,Pixel{source,source*.8f,source*.6f,.37f});
                auto proxy=inputs;for(auto& p:proxy[0])for(unsigned k=0;k<3;++k)p[k]=std::min(p[k],1.f);
                auto out=hdr.Draw(inputs,c,true),ref=baseline.Draw(proxy,c,false);
                const auto& raw=inputs[0][W/2];const auto& clipped=proxy[0][W/2];
                const float luminance=raw[0]*.2126f+raw[1]*.7152f+raw[2]*.0722f;
                const float proxyLuminance=clipped[0]*.2126f+clipped[1]*.7152f+clipped[2]*.0722f;
                const float gain=std::max(1.f,luminance/std::max(proxyLuminance,.00001f));
                for(unsigned k=0;k<3;++k)Near(out[W/2][k],ref[W/2][k]*gain,.00002f,"HDR headroom preserves the native graded highlight chromaticity");
                if(source>=4)Check(out[W/2][0]>1,"film >1 headroom survives native minimum instruction");
                printf("film source%.2f => %.8f %.8f %.8f\n",source,out[W/2][0],out[W/2][1],out[W/2][2]);
            }
            // Fire edges exercise clipping before filtering, including the five different Film UVs.
            for(float intensity:{1.f,4.f,8.f}){
                inputs=Inputs();for(unsigned i=0;i<N;++i)inputs[0][i]=(i%3==0)?Pixel{intensity,intensity*.3f,intensity*.1f,.37f}:
                    (i%3==1)?Pixel{.05f,.1f,.15f,.37f}:Pixel{intensity*.2f,intensity,intensity*.5f,.37f};
                auto proxy=inputs;for(auto& p:proxy[0])for(unsigned k=0;k<3;++k)p[k]=std::clamp(p[k],0.f,1.f);
                auto out=hdr.Draw(inputs,c,true),ref=baseline.Draw(proxy,c,false);
                float worst=0;
                for(unsigned i=0;i<N;++i){
                    const auto& raw=inputs[0][i];const auto& clipped=proxy[0][i];
                    float gain=std::max(1.f,(raw[0]*.2126f+raw[1]*.7152f+raw[2]*.0722f)/
                        std::max(clipped[0]*.2126f+clipped[1]*.7152f+clipped[2]*.0722f,.00001f));
                    for(unsigned k=0;k<3;++k){Check(std::isfinite(out[i][k]),"fire-edge output remains finite");worst=std::max(worst,std::abs(out[i][k]/gain-ref[i][k]));}
                }
                printf("film edge intensity%.0f max native-grade error %.8f\n",intensity,worst);
                // Hardware bilinear weights have subtexel precision; stay below one UNORM code value.
                Check(std::isfinite(worst)&&worst<1.f/255,"HDR Film filters the same clipped texels as native SDR at fire edges");
            }
            std::string bad=original;auto at=bad.find("float4 ft = t0.Sample(s0, uv);");bad.erase(at,1);Check(!condemned2::TransformHdrPixelSource(code.data(),code.size(),bad),"changed film translator layout refused");
        }
    }
    {
        auto code=Microcode(0x21A8C);gpu::ShaderInfo info;gpu::g_shader_hooks=&hooks;
        Raster motion(gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info));
        auto inputs=Inputs();inputs[0].assign(N,Pixel{8,4,2,.37f});inputs[1].assign(N,Pixel{.5f,.5f,0,0});inputs[2].assign(N,Pixel{4,2,1,.8f});
        auto c=Constants(904);auto hdr=motion.Draw(inputs,c,true),sdr=motion.Draw(inputs,c,false);
        for(unsigned k=0;k<3;++k){Check(hdr[0][k]>1,"production motion history preserves high-range channels");Near(sdr[0][k],1,0,"motion SDR path retains its native clamp");}
        Near(hdr[0][3],sdr[0][3],0,"motion alpha byte policy unchanged");printf("motion HDR %.6f %.6f %.6f / SDR %.6f %.6f %.6f\n",hdr[0][0],hdr[0][1],hdr[0][2],sdr[0][0],sdr[0][1],sdr[0][2]);
    }
    const std::string present=std::string(gpu::kHdrPresentationHlsl)+R"(
cbuffer P:register(b0){float4 c[256];};Texture2D<float4> image:register(t0);Texture2D<float4> gamma:register(t1);SamplerState samp:register(s0);
struct O{float4 p:SV_Position;float4 v[16]:TEXCOORD0;};float4 main(O i):SV_Target{float4 raw=image.SampleLevel(samp,i.v[0].xy,0);float3 ref=gamma.SampleLevel(samp,i.v[0].xy,0).rgb;return float4(C2HdrPresent(raw.rgb,ref,c[0]),raw.a);})";
    Raster presentGPU(present);std::array<Pixel,ConstantCount> c{};auto inputs=Inputs();
    // HDR brightness must not recolor the native graded highlight (including fire).
    for(Pixel reference:{Pixel{1,1,1,1},Pixel{1,.9f,.6f,1},Pixel{.4f,.8f,1,1}}){
        c[0]={1,1,200.f/80,1000.f/80};
        inputs[0].assign(N,Pixel{4,2,1,.37f});inputs[1].assign(N,reference);
        auto colored=presentGPU.Draw(inputs,c);
        for(unsigned k=1;k<3;++k)Near(colored[0][k]/colored[0][0],Linear(reference[k])/Linear(reference[0]),.0001f,"HDR preserves native graded highlight chromaticity");
        Check(colored[0][0]>Linear(reference[0])*200.f/80,"hue-preserving highlight retains HDR headroom");
    }
    for(float white:{100.f,200.f,400.f})for(float peak:{400.f,1000.f,2000.f}){
        if(peak<white)continue;c[0]={1,1,white/80,peak/80};
        for(unsigned i=0;i<N;++i){float source=8.f*(i%W)/(W-1);inputs[0][i]={source,.5f*source,.25f*source,.37f};inputs[1][i]={std::min(source,1.f),std::min(source*.5f,1.f),std::min(source*.25f,1.f),1};}
        auto out=presentGPU.Draw(inputs,c);float previous=-1;
        for(unsigned i=0;i<W;++i){float maximum=0,baseLuma=0,extraLuma=0;Pixel expected{};constexpr float luma[]={.2126f,.7152f,.0722f};for(unsigned k=0;k<3;++k){expected[k]=Linear(inputs[1][i][k]);baseLuma+=expected[k]*luma[k];extraLuma+=std::max(Linear(inputs[0][i][k])-Linear(std::min(inputs[0][i][k],1.f)),0.f)*luma[k];}
            float gain=1+extraLuma/std::max(baseLuma,.00001f);for(unsigned k=0;k<3;++k){expected[k]*=gain;maximum=std::max(maximum,expected[k]);}
            float mapped=maximum;if(maximum>1){float range=peak/white-1;mapped=range>.0001f?1+range*(1-std::exp(-(maximum-1)/range)):1;}
            for(unsigned k=0;k<3;++k){float expectedValue=expected[k]*(maximum>1?mapped/maximum:1)*white/80;Near(out[i][k],expectedValue,.00012f,"production HDR shader matches numeric shoulder");Check(out[i][k]>=0&&out[i][k]<=peak/80+.0001f,"scRGB bounded by configured peak");}
            Check(out[i][0]+.0001f>=previous,"presentation headroom monotonic");previous=out[i][0];Near(out[i][3],.37f,0,"presentation alpha untouched");
        }
        printf("present white%.0f peak%.0f input8 = %.5f nits\n",white,peak,out[W-1][0]*80);
        c[0][1]=0;out=presentGPU.Draw(inputs,c);for(unsigned i=0;i<W;++i)for(unsigned k=0;k<3;++k)Near(out[i][k],Linear(inputs[1][i][k])*white/80,.00003f,"SDR/FMV ignores high-range scene marker");
    }
    // Execute every production display body at a half-texel boundary, as happens during scaling.
    for(const std::string api:{"d3d12","d3d11","vulkan"}){
        std::string body=gpu::kResolveHlsl;
        if(api!="d3d12"){
            std::ifstream file("sdk/runtime/gpu/"+api+".cpp");std::string source{std::istreambuf_iterator<char>(file),{}};
            const std::string marker="const char* kPassHlsl = R\"(";const auto begin=source.find(marker),end=source.find(")\";",begin);
            Check(begin!=std::string::npos&&end!=std::string::npos,"production display shader found");
            body=source.substr(begin+marker.size(),end-begin-marker.size());
        }
        const std::string entry=api=="d3d12"?"ps":"resolve";
        const std::string signature="float4 "+entry+"(O i) : SV_Target {";
        const auto at=body.find(signature);Check(at!=std::string::npos,"production display entry found");
        body.insert(at+signature.size(),"\n i.uv = i.uv * float2("+std::to_string(W)+","+std::to_string(H)+") + float2(0.5,0);\n");
        Raster display("#define MS 0\n#define FILTER 1\n#define DISPLAY_GAMMA 1\n#define HDR_OUTPUT 1\n#define "+entry+" main\n"+gpu::kHdrPresentationHlsl+body);
        c={};const unsigned ramp=api=="d3d12"?2:4;
        c[2][0]=std::bit_cast<float>(0x688u); // Identity guest swizzle for DX11/Vulkan.
        for(unsigned i=0;i<256;++i)c[ramp+i]={i/255.f,i/255.f,i/255.f,1};
        c[ramp+256]={1,1,200.f/80,1000.f/80};
        inputs=Inputs();for(unsigned i=0;i<N;++i)inputs[0][i]=i%2?Pixel{0,0,0,.37f}:Pixel{8,1,1,.37f};
        auto result=display.Draw(inputs,c);
        printf("%s scaled HDR edge RGB %.8f %.8f %.8f\n",api.c_str(),result[0][0],result[0][1],result[0][2]);
        for(unsigned i=0;i<N-1;++i)if(i%W<W-1){
            Near(result[i][1],result[i][0],.0001f,"scaled HDR white edge must not become red");
            Near(result[i][2],result[i][0],.0001f,"scaled HDR white edge must not become pink");
            Check(result[i][0]>200.f/80&&result[i][0]<=1000.f/80,"scaled fire edge retains bounded HDR brightness");
            Near(result[i][3],.37f,0,"display filtering preserves alpha");
        }
        for(bool outputHdr:{false,true}){
            c[ramp+256]={outputHdr?1.f:0.f,0,200.f/80,1000.f/80};
            result=display.Draw(inputs,c);
            for(unsigned k=0;k<3;++k){float native=k==0?1.f:.5f;
                Near(result[0][k],outputHdr?Linear(native)*200.f/80:native,.00003f,"SDR and video display bypass HDR scene reconstruction");}
        }
    }
    // Exact SDR UI premultiplied source to linear paper-white conversion.
    Raster ui(std::string(gpu::kHdrPresentationHlsl)+"\n#define ps main\n"+gpu::kHdrUiHlsl);c={};c[0][0]=200.f/80;
    for(unsigned i=0;i<N;++i){float a=float(i%W)/(W-1);inputs[0][i]={.8f*a,.4f*a,.1f*a,a};}
    auto out=ui.Draw(inputs,c);for(unsigned i=0;i<N;++i){float a=inputs[0][i][3];for(unsigned k=0;k<3;++k)Near(out[i][k],Linear(a>0?inputs[0][i][k]/a:0)*a*200/80,.00002f,"host UI premultiplied linear conversion");Near(out[i][3],a,.000001f,"host UI alpha preserved");}
    printf("PASS %u HDR actual D3D12/WARP shader readback checks\n",checks);return 0;
}
