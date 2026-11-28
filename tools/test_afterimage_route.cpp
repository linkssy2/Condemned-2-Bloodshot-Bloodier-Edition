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
namespace {
unsigned checks;
void Check(bool v,const char* why) { ++checks;if(!v){fprintf(stderr,"FAIL: %s\n",why);exit(1);} }
struct Context : gpu::Context {
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    bool seed=true; unsigned calls=0;uint64_t last_key=0;uint32_t last_samples=0;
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
    Afterimage extension;Context context;gpu::State s;gpu::ShaderInfo info;std::vector<uint32_t> code;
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
int main(){
    Fixture f;auto&e=f.extension;
    Check(!e.ChangesTextures(),"normal texture cache preserved");f.Draw();
    Check(f.context.calls==1&&f.context.last_key==0,"precision target seeded from normal source");
    float ext[4]{};e.Constants(nullptr,ext,&f.precise,1);Check(ext[0]==1&&ext[1]==1,"first frame precision native timing");
    uint32_t samples=8;e.TargetSamples(f.surface,false,samples);Check(samples==1,"only promoted pass single sampled");
    uint64_t depthkey=0;e.TargetKey(f.surface,true,depthkey);Check(depthkey==0,"depth never promoted");
    float scale=2;DXGI_FORMAT fmt=DXGI_FORMAT_R8G8B8A8_UNORM;e.MakeTarget(f.surface,false,1280,720,scale,fmt);
    Check(fmt==kHistoryFormat&&scale==2,"precision retains render scale");
    f.ExpectRoute(f.Resolve(0x1E1FF000),kHistoryFormat);f.ExpectRoute(f.Resolve(0x1E1FF000,640,1280),kHistoryFormat);
    f.ExpectRoute(f.Resolve(0x1E597000,0,1280),DXGI_FORMAT_R8G8B8A8_UNORM);
    auto bad=f.Resolve(0x1E1FF000);bad.dst_height=719;f.ExpectRoute(bad,DXGI_FORMAT_R8G8B8A8_UNORM);
    bad=f.Resolve(0x1E1FF000);bad.exp_bias=1;f.ExpectRoute(bad,DXGI_FORMAT_R8G8B8A8_UNORM);
    e.BeginDraw(f.s,nullptr,0,nullptr);Check(f.Key()==0,"ordinary draw selects normal target");
    Check(e.Bound(f.context,f.s,&f.normal,nullptr),"next normal partial draw synchronizes promoted result");
    Check(f.context.calls==2&&f.context.last_key==kHistoryTarget&&f.context.last_samples==8,"copy-back retains normal MSAA");
    e.Constants(nullptr,ext,&f.normal,1);Check(ext[0]==0,"ordinary shader no precision changes");e.EndDraw();
    Check(f.Key()==0,"completed copy-back ends promoted source selection");
    f.Draw();Check(f.context.calls==3,"new motion seeds freshly updated normal target");
    auto failed=f.Resolve(0x1E1FF000);e.ResolveFailed(f.precise,failed);Check(f.Key()==kHistoryTarget,"failed first half retains drawn FP32 source");
    Check(failed.rect.x1==0&&failed.rect.x2==1280&&failed.dst_x==0,"first-half retry fully seeds replacement native history");
    f.ExpectRoute(f.Resolve(0x1E1FF000,640,1280),DXGI_FORMAT_R8G8B8A8_UNORM);
    f.ExpectRoute(f.Resolve(0x1E597000,0,1280),DXGI_FORMAT_R8G8B8A8_UNORM);
    e.BeginDraw(f.s,nullptr,0,nullptr);e.Bound(f.context,f.s,&f.normal,nullptr);e.EndDraw();f.Begin();
    Check(f.Key()==0,"resolve failure disables future promotion");e.EndDraw();
    e.Reset(f.context);f.Begin();Check(f.Key()==kHistoryTarget,"reset rechecks capability");
    Check(e.TargetFailed(f.surface,false,kHistoryTarget),"allocation failure permits native retry");Check(f.Key()==0,"allocation retry selects native target");
    e.Reset(f.context);f.context.seed=false;f.Begin();e.Bound(f.context,f.s,&f.precise,nullptr);
    Check(f.Key()==0,"seed failure rebinds native target");e.Constants(nullptr,ext,&f.normal,1);Check(ext[0]==0,"seed failure no timing/output modification");e.EndDraw();
    f.context.seed=true;e.Reset(f.context);
    f.Draw();failed=f.Resolve(0x1E1FF000,640,1280);e.ResolveFailed(f.precise,failed);
    Check(failed.rect.x1==0&&failed.rect.x2==1280&&failed.rect.y2==720&&failed.dst_x==0&&failed.dst_y==0,
          "second-half failure reconstructs BOTH halves of replacement native history");
    Check(f.Key()==kHistoryTarget,"second-half recovery still reads completed precision target");
    e.Reset(f.context);
    for(unsigned word=0;word<f.code.size();++word){f.code[word]^=1;f.Begin();Check(f.Key()==0,"every altered program excluded");e.EndDraw();f.code[word]^=1;}
    for(uint32_t mask:{0u,7u,0xFFu}){f.s.regs[gpu::kRbColorMask-gpu::kRegFirst]=mask;f.Begin();Check(f.Key()==0,"partial/MRT mask excluded");e.EndDraw();}
    f.s.regs[gpu::kRbColorMask-gpu::kRegFirst]=15;
    f.s.regs[gpu::kRbDepthControl-gpu::kRegFirst]=0x401;f.Begin();Check(f.Key()==0,"depth-tested draw excluded");e.EndDraw();
    f.s.regs[gpu::kRbDepthControl-gpu::kRegFirst]=0x400;
    const auto old=f.s.fetch;f.s.fetch=nullptr;f.Begin();Check(f.Key()==0,"missing fetch excluded");e.EndDraw();f.s.fetch=old;
    auto lost=f.context.device;f.context.device.Reset();e.Reset(f.context);f.Begin();Check(f.Key()==0,"unsupported device native fallback");e.EndDraw();f.context.device=lost;
    e.Reset(f.context);f.Draw();e.Reset(f.context);Check(f.Key()==0,"resize/reset drops pending surface and routing");
    puts("PASS routing checks cover actual native shader/fetch, halves, current, MSAA seed/copy-back, allocation/resolve fallback and reset");
    printf("PASS %u afterimage routing checks\n",checks);
}
