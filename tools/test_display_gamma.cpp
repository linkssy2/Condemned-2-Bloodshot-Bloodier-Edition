#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "gpu/gamma_ramp.h"
#include "gpu/resolve_shader.h"
#include "../sdk/runtime/gpu/threaded.cpp"

namespace kernel { void UseHostCores() {} }
namespace {
using Microsoft::WRL::ComPtr;
unsigned checks;
void Check(bool value, const char* label) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
void HR(HRESULT hr, const char* label) {
    if (FAILED(hr)) std::fprintf(stderr,"HRESULT %08X\n", unsigned(hr));
    Check(SUCCEEDED(hr),label);
}
using Pixel = std::array<float,4>;
gpu::GammaRamp Curve(float gamma) {
    gpu::GammaRamp ramp;
    for (auto& channel:ramp) for(unsigned i=0;i<256;++i)
        channel[i]=uint16_t(std::lround(65535.0*std::pow(i/255.0,1.0/gamma)));
    return ramp;
}
float Expected(const gpu::GammaRamp& ramp,unsigned c,float value) {
    float p=std::clamp(value,0.f,1.f)*255.f;
    unsigned lo=unsigned(p),hi=std::min(lo+1,255u);
    return ((1-(p-lo))*ramp[c][lo]+(p-lo)*ramp[c][hi])/65535.f;
}
struct OutputState { std::vector<gpu::GammaRamp> frames; std::vector<uint64_t> ui_frames; };
struct Output : gpu::Backend {
    std::shared_ptr<OutputState> state;
    explicit Output(std::shared_ptr<OutputState> s):state(std::move(s)) {}
    gpu::GammaRamp current=Curve(1);
    bool Init(uint32_t,uint32_t) override { return true; }
    gpu::Shader* CreateShader(gpu::ShaderStage,const uint32_t*,size_t) override { return nullptr; }
    const gpu::ShaderInfo& Info(const gpu::Shader*) const override { static gpu::ShaderInfo i;return i; }
    void Draw(const gpu::State&,const gpu::DrawArgs&) override {}
    void Clear(const gpu::State&,uint32_t,const float[4],float,uint32_t,const gpu::Rect*) override {}
    void Resolve(const gpu::State&,const gpu::ResolveArgs&) override {}
    void Present(const uint32_t[6],uint64_t id) override { state->frames.push_back(current);state->ui_frames.push_back(id); }
    void SetGammaRamp(const gpu::GammaRamp& ramp) override { current=ramp; }
    void BeginQuery(uint32_t) override {}
    void EndQuery(uint32_t) override {}
    bool QueryResult(uint32_t,uint32_t&) override { return false; }
};
void QueueTest() {
    auto state=std::make_shared<OutputState>();auto inner=std::make_unique<Output>(state);
    auto queue=gpu::Threaded(std::move(inner));Check(queue->Init(1,1),"threaded backend starts");
    uint32_t front[6]{};auto a=Curve(.25f),b=Curve(2.25f),copy=a;
    queue->Present(front,11);queue->SetGammaRamp(a);a={};queue->Present(front,12);
    queue->SetGammaRamp(b);queue->Present(front,13);
    // Destructor joins the real render queue before examining the mock's output.
    queue.reset();
    Check(state->frames.size()==3,"queued presents finish in order");
    Check(state->frames[0]==Curve(1),"no ramp starts neutral");
    Check(state->frames[1]==copy,"ramp owns a copy before guest memory changes");
    Check(state->frames[2]==b,"second ramp applies only to subsequent presents");
    Check(state->ui_frames==std::vector<uint64_t>({11,12,13}),"frame-bound UI IDs survive real render queue ordering");
}
struct Raster {
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Texture2D> src,dst,read;
    ComPtr<ID3D11ShaderResourceView> srv;ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11Buffer> cb;ComPtr<ID3D11SamplerState> sampler;
    static constexpr unsigned width=256;
    std::array<Pixel,width> pixels;
    Raster(bool gamma) {
        D3D_FEATURE_LEVEL level;
        HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,&level,&ctx),"WARP device");
        std::string source=std::string("#define MS 0\n#define FILTER 1\n#define DISPLAY_GAMMA ")+(gamma?"1\n":"0\n")+gpu::kResolveHlsl;
        auto compile=[&](const char* entry,const char* target){
            ComPtr<ID3DBlob> blob,error;
            auto result=D3DCompile(source.data(),source.size(),"production resolve_shader.h",nullptr,nullptr,entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error);
            if(error)std::fprintf(stderr,"%.*s",int(error->GetBufferSize()),static_cast<char*>(error->GetBufferPointer()));
            HR(result,"production resolve shader compiles");return blob;
        };
        auto vertex=compile("vs","vs_5_0"),pixel=compile("ps","ps_5_0");
        HR(dev->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,&vs),"vertex shader");
        HR(dev->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,&ps),"pixel shader");
        for(unsigned i=0;i<width;++i)pixels[i]={i/255.f,(255-i)/255.f,.37f,.25f+i/510.f};
        D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=1;td.MipLevels=td.ArraySize=1;
        td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{pixels.data(),sizeof(pixels),0};
        HR(dev->CreateTexture2D(&td,&data,&src),"source texture");HR(dev->CreateShaderResourceView(src.Get(),nullptr,&srv),"source view");
        td.BindFlags=D3D11_BIND_RENDER_TARGET;HR(dev->CreateTexture2D(&td,nullptr,&dst),"output texture");HR(dev->CreateRenderTargetView(dst.Get(),nullptr,&rtv),"output view");
        td.BindFlags=0;td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        HR(dev->CreateTexture2D(&td,nullptr,&read),"readback texture");
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=32+sizeof(gpu::GammaConstants);bd.Usage=D3D11_USAGE_DEFAULT;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        HR(dev->CreateBuffer(&bd,nullptr,&cb),"presentation constants");
        D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sd.MaxLOD=D3D11_FLOAT32_MAX;
        HR(dev->CreateSamplerState(&sd,&sampler),"linear clamp sampler");
        D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=true;
        ComPtr<ID3D11RasterizerState> raster;HR(dev->CreateRasterizerState(&rs,&raster),"raster state");ctx->RSSetState(raster.Get());
    }
    std::array<Pixel,width> Draw(const gpu::GammaConstants& gamma) {
        struct Constants { float rect[4],opts[4];gpu::GammaConstants gamma; } constants{{0,0,float(width),1},{1,0,0,0},gamma};
        static_assert(sizeof(constants)==32+256*16);
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&constants,0,0);
        D3D11_VIEWPORT viewport{0,0,float(width),1,0,1};ctx->RSSetViewports(1,&viewport);
        ctx->OMSetRenderTargets(1,rtv.GetAddressOf(),nullptr);ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->VSSetConstantBuffers(0,1,cb.GetAddressOf());ctx->PSSetConstantBuffers(0,1,cb.GetAddressOf());
        ctx->PSSetShaderResources(0,1,srv.GetAddressOf());ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);ctx->Draw(4,0);
        ctx->CopyResource(read.Get(),dst.Get());D3D11_MAPPED_SUBRESOURCE mapped;
        HR(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&mapped),"raster readback");
        std::array<Pixel,width> result;std::memcpy(result.data(),mapped.pData,sizeof(result));ctx->Unmap(read.Get(),0);return result;
    }
};
}
int main(int argc,char** argv) {
    bool before=argc>1&&std::string(argv[1])=="--before";
    auto native=Curve(1.25f);std::array<uint8_t,1536> bytes{};
    for(unsigned c=0;c<3;++c)for(unsigned i=0;i<256;++i){unsigned at=(c*256+i)*2;bytes[at]=uint8_t(native[c][i]>>8);bytes[at+1]=uint8_t(native[c][i]);}
    Check(gpu::ReadGammaRamp(bytes.data())==native,"big endian planar native ramp decoded exactly");
    QueueTest();Raster raster(!before);gpu::GammaConstants gamma;
    auto neutral=raster.Draw(gamma);
    for(unsigned i=0;i<256;++i)for(unsigned c=0;c<4;++c)Check(std::abs(neutral[i][c]-raster.pixels[i][c])<2e-5,"neutral output preserves RGBA without additional display encoding");
    gamma.Set(native);auto middle=raster.Draw(gamma);
    Check(middle[128][0]>neutral[128][0]+.05f,"native default gamma1.25 visibly changes presentation");
    for(float power:{.25f,1.25f,2.25f}) {
        auto ramp=Curve(power);gamma.Set(ramp);auto output=raster.Draw(gamma);
        for(unsigned i=0;i<256;++i){
            for(unsigned c=0;c<3;++c)Check(std::abs(output[i][c]-Expected(ramp,c,raster.pixels[i][c]))<2e-5,"raster matches exact authored ramp interpolation");
            Check(std::abs(output[i][3]-raster.pixels[i][3])<2e-5,"brightness leaves alpha unchanged");
        }
        std::printf("native gamma %.2f: input128=%.6f output128=%.6f\n",power,raster.pixels[128][0],output[128][0]);
    }
    auto distinct=Curve(1);std::reverse(distinct[1].begin(),distinct[1].end());distinct[2].fill(12345);gamma.Set(distinct);
    auto colors=raster.Draw(gamma);
    for(unsigned i=0;i<256;++i)for(unsigned c=0;c<3;++c)Check(std::abs(colors[i][c]-Expected(distinct,c,raster.pixels[i][c]))<2e-5,"independent native RGB ramps remain independent");
    Raster resolve(false);auto unaffected=resolve.Draw(gamma);
    for(unsigned i=0;i<256;++i)for(unsigned c=0;c<4;++c)Check(std::abs(unaffected[i][c]-resolve.pixels[i][c])<2e-5,"ordinary resolve ignores display adjustment");
    std::printf("PASS %u production gamma, queue and WARP raster checks\n",checks);
}
