// Independent FP32 recurrence probe. Raster setup adapted from test_afterimage_shader.cpp
// F9B342FB2BB1F188F1004558A1A7F5322A307B6EF2FE6E28886D30631F7D94D7.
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
#include "common/afterimage_shader.h"
#include <limits>
#include <bit>
#include "core/log.h"

namespace logx { void Write(Level, const char* f, ...) { va_list a;va_start(a,f);vfprintf(stderr,f,a);va_end(a);fputs("\n",stderr); } }
namespace {
using Microsoft::WRL::ComPtr;
using Pixel=std::array<float,4>;
constexpr unsigned W=256,H=2,N=W*H;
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
    ComPtr<ID3D12Resource> out,read,cb,drawcb;D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{},out_footprint{};UINT64 bytes=0,out_bytes=0;
    ComPtr<ID3D12Resource> Buffer(UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES hp{type};D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)),"buffer");return r;
    }
    void Barrier(ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);}
    Raster(const std::string& pixel){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI factory");HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"WARP adapter");HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)),"D3D12 WARP device");
        D3D12_COMMAND_QUEUE_DESC q{};HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");HR(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");HR(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"command list");HR(list->Close(),"initial close");HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,3,0,0,0};D3D12_ROOT_PARAMETER params[3]{};params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[0].Descriptor.ShaderRegister=0;params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[1].DescriptorTable={1,&range};params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[2].Descriptor.ShaderRegister=2;
        D3D12_STATIC_SAMPLER_DESC samplers[3]{};for(unsigned i=0;i<3;++i){auto& d=samplers[i];d.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;d.AddressU=d.AddressV=d.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;d.MaxLOD=D3D12_FLOAT32_MAX;d.ShaderRegister=i;d.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;}
        D3D12_ROOT_SIGNATURE_DESC rd{3,params,3,samplers,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};ComPtr<ID3DBlob> blob,error;HR(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error),"serialize root");HR(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
        auto vs=Compile("struct O {float4 p:SV_Position;float4 v[16]:TEXCOORD0;};O main(uint id:SV_VertexID){O o;float2 uv=float2(id&1,id>>1);o.p=float4(uv.x*2-1,1-uv.y*2,0,1);[unroll]for(uint i=0;i<16;i++)o.v[i]=float4(uv,0,0);return o;}",L"vs_6_0"),ps=Compile(pixel,L"ps_6_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};pd.pRootSignature=root.Get();pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pd.PS={ps->GetBufferPointer(),ps->GetBufferSize()};pd.SampleMask=~0u;pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pd.RasterizerState.DepthClipEnable=true;pd.BlendState.RenderTarget[0].RenderTargetWriteMask=15;pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pd.NumRenderTargets=1;pd.RTVFormats[0]=DXGI_FORMAT_R32G32B32A32_FLOAT;pd.SampleDesc.Count=1;HR(dev->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&pipeline)),"native shader pipeline");
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)),"SRV heap");hd={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};HR(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)),"RTV heap");
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=W;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;d.SampleDesc.Count=1;
        dev->GetCopyableFootprints(&d,0,1,0,&footprint,nullptr,nullptr,&bytes);D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};auto at=views->GetCPUDescriptorHandleForHeapStart();UINT step=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for(unsigned i=0;i<3;++i){HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&tex[i])),"input texture");D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=d.Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;dev->CreateShaderResourceView(tex[i].Get(),&v,at);at.ptr+=step;upload[i]=Buffer(bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);}
        d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;dev->GetCopyableFootprints(&d,0,1,0,&out_footprint,nullptr,nullptr,&out_bytes);d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;HR(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&out)),"output");dev->CreateRenderTargetView(out.Get(),nullptr,rtvs->GetCPUDescriptorHandleForHeapStart());read=Buffer(out_bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);cb=Buffer(256*sizeof(Pixel),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);drawcb=Buffer(sizeof(gpu::DrawConstants),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    }
    ~Raster(){CloseHandle(event);}
    std::vector<Pixel> Draw(const std::vector<Pixel>& current,const std::vector<Pixel>& history,float velocity,float weight,float sample_scale=0,float alpha_weight=-1,float precision=1,float exponent=1){
        HR(allocator->Reset(),"reset allocator");HR(list->Reset(allocator.Get(),pipeline.Get()),"reset list");
        std::vector<Pixel> vel(N,Pixel{velocity,velocity,0,0});const Pixel* inputs[]={current.data(),vel.data(),history.data()};
        for(unsigned i=0;i<3;++i){void* p;D3D12_RANGE none{0,0};HR(upload[i]->Map(0,&none,&p),"map input");for(unsigned y=0;y<H;++y)std::memcpy(static_cast<char*>(p)+y*footprint.Footprint.RowPitch,inputs[i]+y*W,W*sizeof(Pixel));upload[i]->Unmap(0,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);D3D12_TEXTURE_COPY_LOCATION from{upload[i].Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};from.PlacedFootprint=footprint;D3D12_TEXTURE_COPY_LOCATION to{tex[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(tex[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
        std::array<Pixel,256> c{};c[219][0]=weight;c[220][0]=alpha_weight<0?weight:alpha_weight;c[221][0]=sample_scale;c[252]={.176033f,.0269955f,0,0};c[253]={0,.199471f,-.018f,1};c[254]={-.5f,.00876415f,.036f,.120985f};c[255]={1.2f,.2f,.0196078f,.0647588f};void* p;D3D12_RANGE none{0,0};HR(cb->Map(0,&none,&p),"map constants");std::memcpy(p,c.data(),sizeof(c));cb->Unmap(0,nullptr);gpu::DrawConstants draw{};draw.ext[0]=precision;draw.ext[1]=exponent;HR(drawcb->Map(0,&none,&p),"map draw constants");std::memcpy(p,&draw,sizeof(draw));drawcb->Unmap(0,nullptr);
        ID3D12DescriptorHeap* heaps[]={views.Get()};list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(root.Get());list->SetGraphicsRootConstantBufferView(0,cb->GetGPUVirtualAddress());list->SetGraphicsRootConstantBufferView(2,drawcb->GetGPUVirtualAddress());list->SetGraphicsRootDescriptorTable(1,views->GetGPUDescriptorHandleForHeapStart());
        D3D12_VIEWPORT vp{0,0,float(W),float(H),0,1};D3D12_RECT sc{0,0,W,H};list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);auto rt=rtvs->GetCPUDescriptorHandleForHeapStart();list->OMSetRenderTargets(1,&rt,false,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);list->DrawInstanced(4,1,0,0);
        Barrier(out.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION from{out.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};D3D12_TEXTURE_COPY_LOCATION to{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=out_footprint;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);Barrier(out.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);HR(list->Close(),"close list");ID3D12CommandList* lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);HR(queue->Signal(fence.Get(),++sequence),"signal fence");HR(fence->SetEventOnCompletion(sequence,event),"wait fence");Check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"GPU completes");
        HR(read->Map(0,nullptr,&p),"read pixels");std::vector<Pixel> result(N);for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)for(unsigned c=0;c<4;++c)result[y*W+x][c]=reinterpret_cast<float*>(static_cast<unsigned char*>(p)+y*out_footprint.Footprint.RowPitch)[x*4+c];read->Unmap(0,&none);return result;
    }
};
}

namespace {
unsigned Byte(float v) { return unsigned(std::floor(std::clamp(v,0.f,1.f)*255.f+.5f)); }
uint64_t RuntimeHash(const void* data,size_t n) {
    // Exact seed-zero gpu::Hash64 used by the capture's shader key.
    constexpr uint64_t mul=0x9E3779B97F4A7C15ull;
    auto p=static_cast<const uint8_t*>(data);uint64_t h=n*mul;size_t i=0;
    for(;i+8<=n;i+=8){uint64_t v;std::memcpy(&v,p+i,8);h=(h^v)*mul;h^=h>>29;}
    uint64_t tail=0;std::memcpy(&tail,p+i,n-i);h=(h^tail)*mul;return h^(h>>32);
}
float ExpectedWeight(float authored,float exponent) {
    return authored<.2f||authored>.900001f?authored:
        .2f+(std::pow(.9f,std::min(1.f,exponent))-.2f)*std::clamp((authored-.2f)/.7f,0.f,1.f);
}
std::vector<uint32_t> Microcode() {
    std::ifstream in("evidence/xdk-shader-verified/yeti.shaderlib",std::ios::binary);
    std::vector<unsigned char>b{std::istreambuf_iterator<char>(in),{}};
    auto be=[&](size_t p){return uint32_t(b.at(p))<<24|uint32_t(b.at(p+1))<<16|uint32_t(b.at(p+2))<<8|b.at(p+3);};
    size_t p=0x21a8c,info=p+be(p+24),off=p+be(p+4)+be(info),n=be(info+4)/4;
    std::vector<uint32_t> code(n);for(size_t i=0;i<n;++i)code[i]=be(off+i*4);return code;
}
}

int main() {
    auto code=Microcode();gpu::ShaderInfo info;gpu::g_shader_hooks=nullptr;
    auto original=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
    Check(info.unknown==0,"actual native motion shader decoded");
    condemned2::InstallAfterimageShader();
    auto modified=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
    Check(info.unknown==0,"modified native motion shader decoded");
    std::ofstream("evidence/windows-emitter-54/precision-probe-shader.hlsl")<<modified;
    auto dxil=Compile(modified,L"ps_6_0");
    std::printf("precision DXIL capture Hash64=%016llX bytes=%zu\n",
        static_cast<unsigned long long>(RuntimeHash(dxil->GetBufferPointer(),dxil->GetBufferSize())),dxil->GetBufferSize());
    Raster native(original),fixed(modified);
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{DXGI_FORMAT_R32G32B32A32_FLOAT};
    HR(fixed.dev->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&support,sizeof(support)),"FP32 format support queried");
    Check((support.Support1&D3D12_FORMAT_SUPPORT1_RENDER_TARGET)!=0,"real FP32 target supported");
    Check((support.Support1&D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)!=0,"real FP32 sampling supported");
    std::printf("actual FP32 target format=%u support1=%08X\n",unsigned(DXGI_FORMAT_R32G32B32A32_FLOAT),unsigned(support.Support1));
    std::vector<Pixel> current(N),history(N);
    // Target every display byte, approaching from both extrema. Alpha endpoints
    // cover both original native conditional branches independently of RGB.
    for(unsigned i=0;i<N;++i){float c=(i%256)/255.f;current[i]={c,c,c,(i&1)?.3f:.8f};history[i]={i<256?0.f:1.f,i<256?1.f:0.f,1-c,(i&2)?.1f:.9f};}
    auto fallback=fixed.Draw(current,history,.5f,.9f,0,.4f,0,60.f/144);
    auto old=native.Draw(current,history,.5f,.9f,0,.4f,0,60.f/144);
    Check(fallback==old,"precision unavailable preserves exact native FP32 shader output");
    for(float fps:{30.f,60.f,144.f})for(float authored:{.2f,.9f}) {
        float exponent=std::min(1.f,60.f/fps),weight=ExpectedWeight(authored,exponent);
        for(unsigned i=0;i<N;++i){float c=(i%256)/255.f;current[i]={c,c,c,(i&1)?.3f:.8f};history[i]={i<256?0.f:1.f,i<256?1.f:0.f,1-c,(i&2)?.1f:.9f};}
        auto reference=history;double max_step_error=0,max_alpha_error=0;
        for(unsigned frame=0;frame<360;++frame) {
            auto next=fixed.Draw(current,history,.5f,authored,0,.4f,1,exponent);
            for(unsigned i=0;i<N;++i){
                for(unsigned c=0;c<3;++c){
                    double expected=double(current[i][c])+double(weight)*(double(history[i][c])-current[i][c]);
                    max_step_error=std::max(max_step_error,std::abs(next[i][c]-expected)*255);
                    Check(std::isfinite(next[i][c])&&next[i][c]>=-1e-6f&&next[i][c]<=1.000001f,"FP32 recurrence finite/in-range");
                    Check(std::abs(next[i][c]-expected)*255<.00015,"GPU step follows fractional recurrence, no forced one-byte convergence");
                }
                double a=history[i][3]>current[i][3]?current[i][3]+.4*(history[i][3]-current[i][3]):current[i][3];
                // Alpha policy deliberately stores the native branch rounded to
                // its byte code; exact half ties may vary by GPU conversion.
                max_alpha_error=std::max(max_alpha_error,std::abs(next[i][3]*255-std::nearbyint(a*255)));
                Check(std::abs(next[i][3]*255-std::nearbyint(next[i][3]*255))<.0001,"FP32 storage retains byte-quantized alpha");
                Check(std::abs(next[i][3]*255-std::nearbyint(a*255))<=1.0001,"alpha follows native branch/coefficient within documented one-code ties");
            }
            history=std::move(next);
        }
        double maximum=0;for(unsigned i=0;i<N;++i)for(unsigned c=0;c<3;++c){maximum=std::max(maximum,std::abs(double(history[i][c])-current[i][c])*255);Check(Byte(history[i][c])==Byte(current[i][c]),"every stationary target byte reached from bright and dark history");}
        std::printf("stationary fps%.0f authored%.1f effective%.9f maxStepErrorBytes=%.9g maxFixedErrorBytes=%.9g alphaTieDelta=%.9g\n",fps,authored,weight,max_step_error,maximum,max_alpha_error);
    }
    // Moving dark/bright and sub-byte inputs: scalar float reference, actual GPU
    // recursive readback/reupload. Uniform input must stay uniform across raster.
    for(float fps:{30.f,60.f,144.f}) {
        float exponent=std::min(1.f,60.f/fps),w=ExpectedWeight(.9f,exponent);
        history.assign(N,Pixel{0,1,.25f,.8f});double reference[3]={0,1,.25};double max_error=0;
        for(unsigned n=0;n<unsigned(fps);++n){float t=n/fps;float dark=(int(t/.1f)&1)?4/255.f:0.f;
            Pixel c{dark,1-dark,.25f+.002f*std::sin(t*20.f),.3f};current.assign(N,c);
            history=fixed.Draw(current,history,.5f,.9f,0,.9f,1,exponent);
            for(unsigned channel=0;channel<3;++channel){reference[channel]=c[channel]+double(w)*(reference[channel]-c[channel]);max_error=std::max(max_error,std::abs(history[0][channel]-reference[channel])*255);}
            for(unsigned i=1;i<N;++i)Check(history[i]==history[0],"uniform moving scene has no spatial dithering/noise");
        }
        Check(max_error<.002,"moving dark/bright/fractional input tracks float reference");
        std::printf("moving fps%.0f maxReferenceErrorBytes=%.9g\n",fps,max_error);
    }
    std::printf("PASS %u actual FP32 recursive history checks\n",checks);
    return 0;
}
