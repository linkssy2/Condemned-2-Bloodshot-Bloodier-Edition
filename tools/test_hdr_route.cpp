#define NOMINMAX
#include <dxgi1_6.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <vector>
#include "../src/common/afterimage_shader.cpp"
namespace logx { void Write(Level,const char* f,...) { va_list a;va_start(a,f);vfprintf(stderr,f,a);va_end(a);fputs("\n",stderr); } }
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
unsigned checks;
void Check(bool v,const char* why) { ++checks;if(!v){fprintf(stderr,"FAIL: %s\n",why);exit(1);} }
struct Context : gpu::Context {
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    bool hdr=false, frame_hdr=false; bool seed=true; unsigned calls=0;uint64_t last_key=0;uint32_t last_samples=0;
    bool HdrEnabled() const override{return hdr;}
    void SetFrameHdr(bool value) override{frame_hdr=value;}
    ID3D12Device* Device() override{return device.Get();}
    ID3D12GraphicsCommandList* List() override{return nullptr;}
    void Transition(ID3D12Resource*,D3D12_RESOURCE_STATES&,D3D12_RESOURCE_STATES) override{}
    void Release(Microsoft::WRL::ComPtr<ID3D12Resource>) override{}
    D3D12_CPU_DESCRIPTOR_HANDLE View(const gpu::Target&) override{return {};}
    void Unbind() override{}
    ID3D12Resource* Feedback(gpu::Target&) override{return nullptr;}
    bool SeedTarget(gpu::Target& t,uint64_t key) override{++calls;last_key=key;last_samples=t.samples;return seed;}
    void Blit(ID3D12Resource*,DXGI_FORMAT,const float[4],bool,bool,uint32_t,float,DXGI_FORMAT) override{}
    void Pass(const char*,const char*,DXGI_FORMAT,D3D12_CPU_DESCRIPTOR_HANDLE,uint32_t,uint32_t,ID3D12Resource*const[3],const DXGI_FORMAT[3],const float[8],float) override{}
    void Capture(gpu::Target&,const char*,float) override{}
    float Scale()const override{return 2;}
    void GuestSize(uint32_t&w,uint32_t&h)const override{w=1280;h=720;}
    uint64_t Presents()const override{return 0;}
};
void Store(uint8_t*p,uint32_t word){word=_byteswap_ulong(word);memcpy(p,&word,4);}
struct Fixture {
    Afterimage extension{nullptr};Context context;gpu::State s;gpu::ShaderInfo info;std::vector<uint32_t> code;
    std::array<uint8_t,32*24> fetch{};std::array<uint8_t,512*16> constants{};
    gpu::Surface surface{0,0,2,880};gpu::Target precise,normal;
    Fixture(){
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;Microsoft::WRL::ComPtr<IDXGIAdapter> warp;
        Check(SUCCEEDED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))),"factory");
        Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))),"WARP");
        Check(SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&context.device))),"device");
        std::ifstream in("evidence/xdk-shader-verified/yeti.shaderlib",std::ios::binary);
        std::vector<uint8_t>b{std::istreambuf_iterator<char>(in),{}};
        auto be=[&](size_t p){return ReadBE(b.data()+p);};
        const size_t p=0x21a8c,i=p+be(p+24),offset=p+be(p+4)+be(i),count=be(i+4)/4;
        code.resize(count);for(size_t k=0;k<count;++k)code[k]=be(offset+k*4);
        gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
        Check(info.unknown==0&&info.textures.size()==3&&info.exports==1,"native program contract");
        const uint32_t words[3][6]={{0x8A024802,0x1E597086,0x0059E4FF,0x00280C14,3,0x218},
            {0x82824802,0x1E13D086,0x0016613F,0x00280C14,3,0x218},
            {0x8A024802,0x1E1FF086,0x0059E4FF,0x00280C14,3,0x218}};
        for(unsigned t=0;t<3;++t)for(unsigned w=0;w<6;++w)Store(fetch.data()+info.textures[t].fetch*24+w*4,words[t][w]);
        s.fetch=fetch.data();s.consts=constants.data();s.tiled_width=1280;s.tiled_height=720;
        s.regs[gpu::kRbSurfaceInfo-gpu::kRegFirst]=0x0E010370;
        s.regs[gpu::kRbColorMask-gpu::kRegFirst]=15;
        s.regs[gpu::kRbDepthControl-gpu::kRegFirst]=0x400;
        precise.surface=normal.surface=surface;precise.width=normal.width=1280;precise.height=normal.height=720;
        precise.w=normal.w=2560;precise.h=normal.h=1440;precise.scale=normal.scale=2;
        precise.key=kHistoryTarget;precise.fmt=kHistoryFormat;precise.samples=1;
        normal.key=0;normal.fmt=DXGI_FORMAT_R8G8B8A8_UNORM;normal.samples=8;
        extension.Reset(context);
    }
    void Begin(){extension.BeginDraw(s,code.data(),code.size(),&info);}
    uint64_t Key(){uint64_t key=0;Check(extension.TargetKey(surface,false,key),"target allowed");return key;}
    void Draw(){Begin();Check(Key()==kHistoryTarget,"exact motion promotes target");
        Check(extension.Bound(context,s,&precise,nullptr),"motion requests rebind");extension.EndDraw();}
    gpu::ResolveArgs Resolve(uint32_t address,int first=0,int last=640){gpu::ResolveArgs r;r.dst_base=address;r.rect={first,0,last,720};r.dst_x=first;r.dst_pitch=1280;r.dst_height=720;return r;}
    void ExpectRoute(const gpu::ResolveArgs&r,DXGI_FORMAT wanted){uint64_t key=precise.key;auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
        extension.ResolveDestination(precise,r,key,fmt);Check(key==0,"resolve remains native address key0");Check(fmt==wanted,"resolve format matches destination role");}
};
}

namespace {
constexpr uint64_t hdr_key=condemned2::HdrScene::kTarget;
std::vector<uint32_t> Program(size_t p) {
    std::ifstream in("evidence/xdk-shader-verified/yeti.shaderlib",std::ios::binary);
    std::vector<uint8_t> b{std::istreambuf_iterator<char>(in),{}};
    Check(p+28<b.size(),"own-TU shader header present");
    auto be=[&](size_t at){Check(at+4<=b.size(),"bounded own-TU shader read");return ReadBE(b.data()+at);};
    const size_t i=p+be(p+24),offset=p+be(p+4)+be(i),count=be(i+4)/4;
    Check(count<4096&&offset+count*4<=b.size(),"bounded own-TU shader code");
    std::vector<uint32_t> words(count);
    for(size_t k=0;k<count;++k) words[k]=be(offset+k*4);
    return words;
}
void Main(gpu::State& s) {
    s.scene_projection={};s.scene_projection.id=1;s.scene_projection.valid=true;s.scene_projection.opaque_pass=true;
    s.scene_projection.viewport={0,0,1280,720};s.scene_projection.near_z=2.2f;
    s.regs[gpu::kRbColorInfo-gpu::kRegFirst]=0;
}
}
int main(){
    Fixture f;auto&e=f.extension;
    gpu::ShaderInfo scene_info;scene_info.exports=1;
    Main(f.s);
    e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==0,"HDR off keeps native target");e.EndDraw();
    f.context.hdr=true;e.Reset(f.context);
    // Actual live ordering: valid quarter-size velocity camera precedes the opaque main scene.
    f.s.scene_projection.viewport={0,0,320,180};f.s.scene_projection.opaque_pass=false;
    f.s.regs[gpu::kRbSurfaceInfo-gpu::kRegFirst]=320;f.s.tiled_width=320;f.s.tiled_height=180;
    const gpu::Surface velocity{0,0,1,320};uint64_t velocity_key=0;
    e.BeginDraw(f.s,nullptr,0,&scene_info);e.TargetKey(velocity,false,velocity_key);
    Check(velocity_key==0,"valid matching 320x180 velocity camera must not initiate HDR");e.EndDraw();
    Main(f.s);f.s.regs[gpu::kRbSurfaceInfo-gpu::kRegFirst]=0x0E010370;f.s.tiled_width=1280;f.s.tiled_height=720;
    e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==hdr_key,"following 1280x720 opaque scene initiates HDR");e.EndDraw();
    const auto valid=f.s.scene_projection;
    for(unsigned invalid=0;invalid<6;++invalid){
        Main(f.s);e.Reset(f.context);
        if(invalid==0)f.s.scene_projection.valid=false;
        if(invalid==1)f.s.scene_projection.id=0;
        if(invalid==2)f.s.scene_projection.viewport.x1=1;
        if(invalid==3)f.s.scene_projection.viewport.x2=640;
        if(invalid==4)f.s.regs[gpu::kRbColorInfo-gpu::kRegFirst]=7u<<16;
        if(invalid==5)scene_info.writes_depth=true;
        e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==0,"non-scene or velocity draw excluded");e.EndDraw();scene_info.writes_depth=false;
    }
    Main(f.s);e.Reset(f.context);
    e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==hdr_key,"semantic main scene selects HDR");
    uint64_t depth=0;e.TargetKey(f.surface,true,depth);Check(depth==0,"HDR never promotes depth");
    auto hdr=f.normal;hdr.key=hdr_key;hdr.fmt=DXGI_FORMAT_R16G16B16A16_FLOAT;
    uint32_t samples=8;e.TargetSamples(f.surface,false,samples);Check(samples==8,"HDR scene retains configured MSAA");
    DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;float scale=2;e.MakeTarget(f.surface,false,1280,720,scale,format);
    Check(format==DXGI_FORMAT_R16G16B16A16_FLOAT&&scale==2,"HDR target format and render scale");
    Check(e.Bound(f.context,f.s,&hdr,nullptr),"HDR seed requests rebind");
    Check(f.context.calls==1&&f.context.last_key==0&&f.context.frame_hdr,"main HDR seeded from native exactly once");
    Check(!e.Bound(f.context,f.s,&hdr,nullptr)&&f.context.calls==1,"rebind does not reseed");
    float ext[4]{};e.Constants(nullptr,ext,&hdr,1);Check(ext[2]==1&&ext[0]==0,"ordinary HDR shader marker only");e.EndDraw();
    f.s.scene_projection={};
    f.Draw();Check(f.context.last_key==hdr_key&&f.context.last_samples==1,"motion FP32 seeded from HDR FP16");
    e.Constants(nullptr,ext,&f.precise,1);Check(ext[0]==1&&ext[2]==1,"motion preserves native timing and HDR marker");
    auto resolve=f.Resolve(0x1E597000,0,1280);uint64_t key=f.precise.key;format=DXGI_FORMAT_R8G8B8A8_UNORM;
    e.ResolveDestination(f.precise,resolve,key,format);Check(key==0&&format==DXGI_FORMAT_R16G16B16A16_FLOAT,"motion current resolve keeps FP16 scene");
    resolve=f.Resolve(0x1E1FF000,0,1280);key=f.precise.key;format=DXGI_FORMAT_R8G8B8A8_UNORM;
    e.ResolveDestination(f.precise,resolve,key,format);Check(key==0&&format==kHistoryFormat,"motion history remains FP32");
    e.BeginDraw(f.s,nullptr,0,nullptr);Check(f.Key()==hdr_key,"ordinary draw returns to HDR");
    Check(e.Bound(f.context,f.s,&hdr,nullptr)&&f.context.last_key==kHistoryTarget,"motion copied back to HDR target");e.EndDraw();
    resolve=f.Resolve(0x1E597000,0,1280);key=hdr_key;format=DXGI_FORMAT_R8G8B8A8_UNORM;
    e.ResolveDestination(hdr,resolve,key,format);Check(key==0&&format==DXGI_FORMAT_R16G16B16A16_FLOAT,"HDR resolve keeps native address namespace");
    Check(e.ResolveByteAlpha(hdr,resolve),"HDR MSAA resolve preserves native byte alpha");
    Check(!e.ResolveByteAlpha(f.normal,resolve),"normal SDR alpha path unchanged");
    for(unsigned invalid=0;invalid<4;++invalid){auto r=resolve;if(invalid==0)r.source=4;if(invalid==1)r.dst_faces=6;if(invalid==2)r.dst_format=22;if(invalid==3)r.exp_bias=1;
        key=hdr_key;format=DXGI_FORMAT_R8G8B8A8_UNORM;e.ResolveDestination(hdr,r,key,format);Check(format==DXGI_FORMAT_R8G8B8A8_UNORM,"non-color/non-native resolve excluded");}
    const auto downsample=Program(0x1D9D8);gpu::ShaderInfo down_info;gpu::TranslateShader(gpu::ShaderStage::Pixel,downsample.data(),downsample.size(),{},down_info);
    Check(condemned2::IdentifyHdrProgram(downsample.data(),downsample.size())==condemned2::HdrProgram::Downsample,"actual native postprocess identified");
    f.s.regs[gpu::kRbColorInfo-gpu::kRegFirst]=100;f.s.regs[gpu::kRbSurfaceInfo-gpu::kRegFirst]=320;f.s.tiled_width=320;f.s.tiled_height=180;
    gpu::Surface scratch{100,0,1,320};gpu::Target scratch_target;scratch_target.surface=scratch;scratch_target.key=hdr_key;scratch_target.fmt=DXGI_FORMAT_R16G16B16A16_FLOAT;
    e.BeginDraw(f.s,downsample.data(),downsample.size(),&down_info);key=0;e.TargetKey(scratch,false,key);Check(key==hdr_key,"recognized postprocess target promoted");
    const auto seeds=f.context.calls;Check(e.Bound(f.context,f.s,&scratch_target,nullptr)&&f.context.calls==seeds,"full-screen postprocess does not seed undefined prior data");e.EndDraw();
    e.ResolveFailed(hdr,resolve);e.BeginDraw(f.s,nullptr,0,nullptr);key=0;e.TargetKey(scratch,false,key);Check(key==0,"resolve failure disables HDR target route");
    e.Bound(f.context,f.s,&f.normal,nullptr);Check(!f.context.frame_hdr,"resolve failure clears frame HDR marker");e.EndDraw();
    e.Presenting(f.context);Main(f.s);e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==0,"failed route not retried every frame");e.EndDraw();
    e.Reset(f.context);Main(f.s);f.s.regs[gpu::kRbSurfaceInfo-gpu::kRegFirst]=0x0E010370;f.s.tiled_width=1280;f.s.tiled_height=720;
    e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==hdr_key,"reset allows route retry");
    f.context.seed=false;Check(e.Bound(f.context,f.s,&hdr,nullptr),"scene seed failure requests native rebind");Check(f.Key()==0&&!f.context.frame_hdr,"failed scene seed clears HDR path");
    e.Constants(nullptr,ext,&f.normal,1);Check(ext[2]==0,"failed seed emits SDR constants");e.EndDraw();f.context.seed=true;
    e.Reset(f.context);e.BeginDraw(f.s,nullptr,0,&scene_info);Check(e.TargetFailed(f.surface,false,hdr_key)&&f.Key()==0,"HDR allocation failure selects native retry");e.EndDraw();
    e.Reset(f.context);e.BeginDraw(f.s,nullptr,0,&scene_info);e.Bound(f.context,f.s,&hdr,nullptr);e.EndDraw();e.Presenting(f.context);
    f.s.scene_projection={};e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==0,"menus next frame do not inherit scene HDR");e.EndDraw();
    f.context.hdr=false;e.Reset(f.context);Main(f.s);e.BeginDraw(f.s,nullptr,0,&scene_info);Check(f.Key()==0,"switching output off restores native routing");
    std::printf("PASS %u native-program HDR routing checks\n",checks);
}
