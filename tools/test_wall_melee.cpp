// Isolated production post-query integration; no game process or save access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <limits>
#include <vector>
#include "game/wall_surface.h"
#include "game/wall_recoil.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
unsigned checks=0,queries=0,recoils=0,eligibility=0,query_traces=0,surface_traces=0,logs=0,ends=0;
unsigned material_queries=0;
bool material_admit=true;
bool eligible=true,admit=true;float expected_limit=1;
constexpr uint32_t stack=0x20000,body=0x30000,world=0x31000,root=0x32000,object=0x33000,resource=0x34000;
std::vector<uint32_t> pages;
WallSurfaceHit answer{};
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void WriteFloat(uint32_t at,float f){kernel::W32(at,std::bit_cast<uint32_t>(f));}
float ReadFloat(uint32_t at){return std::bit_cast<float>(kernel::R32(at));}
}
namespace mem {bool IsCommitted(uint32_t at){return std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char*,...){++fixture::logs;}}
bool WallRecoilAttackEligible(PPCContext& ctx,uint8_t*,uint32_t value) {
    using namespace fixture;++eligibility;Check(value==body,"exact native body r30 reaches unarmed episode gate");
    std::memset(&ctx,0xA5,sizeof(ctx));return eligible;
}
bool MeleeImpactAttackEligible(PPCContext& ctx,uint8_t*,uint32_t value) {
    using namespace fixture;if(!value)return false;Check(value==body,"native local melee episode owns material correction");
    std::memset(&ctx,0xA5,sizeof(ctx));return eligible;
}
bool ResolveDumpsterSurface(uint32_t owner,uint32_t native_resource,uint32_t polygon,uint32_t& surface) {
    using namespace fixture;++material_queries;
    Check(owner==world&&native_resource==resource&&polygon==0x1E89,"material resolver sees exact unchanged world/poly identity");
    if(!material_admit)return false;surface=20;return true;
}
bool TryWallRecoil(PPCContext& ctx,uint8_t*,uint32_t value) {
    using namespace fixture;++recoils;Check(value==body,"only admitted wall body receives authored recoil");
    std::memset(&ctx,0xB6,sizeof(ctx));return true;
}
void EndWallRecoilImpact(PPCContext&){++fixture::ends;}
bool TraceWallSurface(const float from[3],const float to[3],float limit,WallSurfaceHit& hit) {
    using namespace fixture;++queries;
    Check(from[0]==0&&from[1]==0&&from[2]==0&&to[0]==0&&to[1]==0&&to[2]==150,"unchanged native150cm segment passed to render geometry");
    Check(std::abs(limit-expected_limit)<1.e-6f,"closer native result bounds supplemental geometry");hit=answer;return admit;
}
void TraceMeleeImpactQuery(PPCContext& ctx,uint8_t*) {
    using namespace fixture;++query_traces;
    Check(kernel::R32(uint32_t(ctx.r[1])+0x7C)!=object,"trace observes original native result before supplement");
}
void TraceMeleeImpactSurface(PPCContext&,uint8_t*){++fixture::surface_traces;}
void FilterMeleeImpactQuery(PPCContext&,uint8_t*){}
#include "../src/game/wall_melee_hooks.cpp"
namespace fixture {
PPCContext Setup(bool native=false,float native_fraction=.5f,bool clear=true,uint32_t sp=stack) {
    if(clear){for(auto p:pages)std::memset(kernel::g_base+p,0,4096);depth=0;queries=recoils=eligibility=query_traces=surface_traces=0;}
    eligible=admit=material_admit=true;material_queries=0;expected_limit=native?native_fraction:1;
    answer={.fraction=.25f,.normal={0,0,-1},.surface=31,.material=0x35000,.model=0x36000,.section=142,.triangle=28,.world_owner=world};
    kernel::W32(0x8292787C,world);kernel::W32(world,0x820058A8);kernel::W32(world+416,root);
    kernel::W32(root,object+196);kernel::W32(root+4,object+196);
    kernel::W32(object+196,root);kernel::W32(object+200,root);
    kernel::W32(object,0x82005A78);kernel::W8(object+16,2);kernel::W32(object+52,0x8292C1C4);
    kernel::W32(object+216,resource);kernel::W16(resource,0);kernel::W16(resource+2,1);
    const uint32_t query=sp+0xC0,result=sp+0x60;
    for(unsigned i=0;i<6;++i)WriteFloat(query+i*4,i==5?150:0);
    kernel::W32(query+24,7);kernel::W32(query+28,0);
    std::memset(kernel::g_base+result,0xCD,44);
    if(native){WriteFloat(result,0);WriteFloat(result+4,0);WriteFloat(result+8,native_fraction*150);}
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=sp;ctx.r[30]=body;ctx.r[3]=native?0x100000001ull:0;return ctx;
}
void Query(PPCContext& ctx) {
#ifndef WALL_NATIVE_BEFORE
    CompleteWallMeleeQuery(ctx,kernel::g_base);
#else
    TraceMeleeImpactQuery(ctx,kernel::g_base);
#endif
}
void Rejected(PPCContext& ctx,unsigned helper_calls=0) {
    const auto before=ctx;std::array<uint8_t,4096> bytes;std::memcpy(bytes.data(),kernel::g_base+stack,4096);
    Query(ctx);Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"rejected supplement preserves full PPC context");
    Check(std::memcmp(bytes.data(),kernel::g_base+stack,4096)==0,"rejected supplement preserves all native stack bytes");
    Check(queries==helper_calls&&depth==0&&recoils==0,"rejection cannot arm surface override or recoil");
}
void Accepted(bool native) {
    auto ctx=Setup(native);auto wanted=ctx;wanted.r[3]=1;
    std::array<uint8_t,4096> bytes;std::memcpy(bytes.data(),kernel::g_base+stack,4096);Query(ctx);
    Check(ctx.r[3]==1,"opaque render-only brick contact replaces native collision-mesh hole");
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"only boolean r3 changes after native query");
    Check(query_traces==1&&queries==1&&eligibility==1&&recoils==0,"original trace and each gate run once; recoil waits for native filters");
    Check(ReadFloat(stack+0x68)==37.5f&&ReadFloat(stack+0x74)==-1&&ReadFloat(stack+0x78)==-37.5f,"contact point, world normal and plane are exact");
    Check(kernel::R32(stack+0x7C)==object&&kernel::R32(stack+0x80)==UINT32_MAX&&kernel::R32(stack+0x84)==UINT32_MAX,"actual native main-world object and no fabricated polygon");
    Check(std::memcmp(bytes.data(),kernel::g_base+stack,0x60)==0&&std::memcmp(bytes.data()+0x8C,kernel::g_base+stack+0x8C,4096-0x8C)==0,"only original44-byte IntersectInfo changed");
    ctx.r[3]=0;wanted=ctx;wanted.r[3]=31;CompleteWallMeleeSurface(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"only actual material surface r3 changes; native recoil context is private");
    Check(surface_traces==1&&recoils==1&&depth==0,"surface scope consumed before authored recoil");
    ctx.r[3]=9;CompleteWallMeleeSurface(ctx,kernel::g_base);Check(ctx.r[3]==9&&recoils==1,"surface cannot leak to a repeated resolver");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact updated TU image available");
    const std::pair<uint32_t,uint32_t> words[]={
        {0x823A6300,0x7C7E1B78},{0x823A6498,0x4E800421},{0x823A649C,0x546B063E},
        {0x823A64AC,0x8081007C},{0x823A64C4,0x2B030056},{0x823A64F8,0x38610060},
        {0x823A64FC,0x483103C5},{0x823A6500,0x3D608296},{0x823A6540,0x4BF87BF1},
        {0x823A6544,0x38210120},{0x823AD310,0x4BFF8FD1},{0x823ADF40,0x83E10654},
        {0x821BB010,0x83DD0004},{0x821BB01C,0x387EFF3C},
        {0x821BB024,0x83DE0004},{0x82206564,0x816400D8},{0x8220656C,0xA16B0002},{0x82206570,0x556B07FE}
    };
    for(auto[at,word]:words){uint8_t b[4];image.seekg(8ull+at-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"hook/layout/native filter proof matches exactTU word");}
    std::ifstream config("config/native_wall_melee.toml");std::string s((std::istreambuf_iterator<char>(config)),{});
    for(auto address:{"0x823A649C","0x823A6500","0x823A6544","0x823AD310","0x823ADF40"})Check(s.find(address)!=std::string::npos,"exact query/surface/cleanup/attack hook configured");
}
}
int main(int argc,char**) {
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,1ull<<32,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest space");
    for(uint32_t p:{stack-4096,stack,body,world,root,object,resource,0x82927000u}){
        Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixture page");pages.push_back(p);
    }
    _putenv_s("C2_MELEE_TRACE",argc>1?"1":"0");
    Accepted(false);Accepted(true);
    auto ctx=Setup();eligible=false;Rejected(ctx);
    ctx=Setup();admit=false;Rejected(ctx,1);
    for(float fraction:{-.1f,0.f,.5f,.75f,1.f,std::numeric_limits<float>::quiet_NaN()}){ctx=Setup(true);answer.fraction=fraction;Rejected(ctx,1);}
    for(float n:{0.f,2.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){ctx=Setup();answer.normal[2]=n;Rejected(ctx,1);}
    for(uint32_t s:{0u,256u,UINT32_MAX}){ctx=Setup();answer.surface=s;Rejected(ctx,1);}
    ctx=Setup();kernel::W32(stack+0xD8,3);Rejected(ctx);
    ctx=Setup();kernel::W32(stack+0xDC,0x824C2FB0);Rejected(ctx);
    ctx=Setup();WriteFloat(stack+0xD4,0);Rejected(ctx);
    ctx=Setup();WriteFloat(stack+0xC0,std::numeric_limits<float>::quiet_NaN());Rejected(ctx);
    ctx=Setup(true);WriteFloat(stack+0x68,std::numeric_limits<float>::infinity());Rejected(ctx);
    ctx=Setup(true,0);Rejected(ctx);
    ctx=Setup(true,1.1f);Rejected(ctx);
    ctx=Setup();kernel::W32(root+4,root);Rejected(ctx,1);
    ctx=Setup();kernel::W32(object+196,object+196);Rejected(ctx,1);
    ctx=Setup();kernel::W16(resource+2,0);Rejected(ctx,1);
    ctx=Setup();kernel::W16(resource,1);Rejected(ctx,1);
    ctx=Setup();kernel::W32(object+52,0);Rejected(ctx,1);
    ctx=Setup();kernel::W8(object+16,1);Rejected(ctx,1);
    ctx=Setup();kernel::W32(world,0);Rejected(ctx,1);
    ctx=Setup();kernel::W32(0x8292787C,0);Rejected(ctx,1);
    // Native filter early exit and modified/missing ownership cannot leak a surface.
    ctx=Setup();Query(ctx);EndWallMeleeImpact(ctx,nullptr);ctx.r[3]=17;CompleteWallMeleeSurface(ctx,nullptr);Check(ctx.r[3]==17&&recoils==0&&ends==1,"native early exit clears supplemental surface and recoil capture");
    for(unsigned i=0;i<11;++i){ctx=Setup();Query(ctx);kernel::W32(stack+0x60+i*4,kernel::R32(stack+0x60+i*4)^0x10);ctx.r[3]=19;CompleteWallMeleeSurface(ctx,nullptr);Check(ctx.r[3]==19&&recoils==0&&depth==0,"every result field is scoped against replacement");}
    ctx=Setup();Query(ctx);kernel::W32(0x8292787C,0);ctx.r[3]=21;CompleteWallMeleeSurface(ctx,nullptr);Check(ctx.r[3]==21&&recoils==0,"world unload invalidates pending material");
    // Recursion keeps outer scope, consumes inner independently, then restores outer.
    ctx=Setup();Query(ctx);auto inner=Setup(false,.5f,false,stack-4096);Query(inner);Check(depth==2,"nested impact scopes retain outer frame");
    inner.r[3]=0;CompleteWallMeleeSurface(inner,nullptr);Check(inner.r[3]==31&&depth==1,"inner surface consumes only inner scope");
    ctx.r[3]=0;CompleteWallMeleeSurface(ctx,nullptr);Check(ctx.r[3]==31&&depth==0&&recoils==2,"outer surface survives nested dispatch");
    ctx=Setup();Query(ctx);admit=false;kernel::W32(stack+0x7C,0);ctx.r[3]=0;Query(ctx);Check(depth==0,"reused frame clears abandoned pending scope");
    ctx=Setup();Query(ctx);Check(std::async(std::launch::async,[]{return depth;}).get()==0,"pending surface state is thread local");EndWallMeleeImpact(ctx,nullptr);
    // Native solid prop contacts reach the same guarded recoil dispatcher;
    // proxy/actor surfaces cannot request it and the surface result stays native.
    ctx=Setup();kernel::W32(stack+0x7C,object);kernel::W32(object+60,0x20);ctx.r[3]=21;
    auto native_surface=ctx;CompleteWallMeleeSurface(ctx,nullptr);
    Check(recoils==1&&std::memcmp(&ctx,&native_surface,sizeof(ctx))==0,"native solid world-model impact queues response with no surface/CPU change");
    for(unsigned invalid=0;invalid<3;++invalid){ctx=Setup();kernel::W32(stack+0x7C,object);kernel::W32(object+60,0x20);if(invalid==0)kernel::W32(object+60,0x10);if(invalid==1)kernel::W8(object+16,1);if(invalid==2)kernel::W32(object,0x820054D0);CompleteWallMeleeSurface(ctx,nullptr);Check(recoils==0,"native proxy or character never becomes prop recoil contact");}
    // Material correction is independent of collision/recovery: only r3 may
    // differ, and even an unsupported asset retains the accepted native recoil.
    for(unsigned guard=0;guard<10;++guard){
        ctx=Setup();ctx.r[3]=0;kernel::W32(stack+0x7C,object);kernel::W32(object+60,0x20);
        kernel::W32(stack+0x80,0x1E89);kernel::W32(stack+0x84,0);
        if(guard==1)ctx.r[3]=31;
        if(guard==2)kernel::W32(stack+0x84,1);
        if(guard==3)kernel::W32(object+52,0);
        if(guard==4)eligible=false;
        if(guard==5)material_admit=false;
        if(guard==6)kernel::W32(object+60,0x10);
        if(guard==7)kernel::W8(object+16,1);
        if(guard==8)kernel::W32(stack+0x7C,0);
        if(guard==9)kernel::W32(0x8292787C,0);
        const auto before_ctx=ctx;std::array<uint8_t,4096> bytes;std::memcpy(bytes.data(),kernel::g_base+stack,4096);
        CompleteWallMeleeSurface(ctx,nullptr);auto expected=before_ctx;if(!guard)expected.r[3]=20;
        Check(std::memcmp(&ctx,&expected,sizeof(ctx))==0,"only verified native default material changes r3; all other registers preserved");
        Check(std::memcmp(bytes.data(),kernel::g_base+stack,4096)==0,"material correction preserves every collision/query/stack byte");
        Check(material_queries==unsigned(guard==0||guard==5),"nonzero surfaces, other worlds, proxies and ineligible attacks never invoke attribution");
        Check(recoils==unsigned(guard!=6&&guard!=7&&guard!=8),"material eligibility cannot change existing native solid recoil dispatch");
    }
    Check((logs>0)==(argc>1),"trace zero disables; enabled logs actual admissions");
    ExactImage();VirtualFree(kernel::g_base,0,MEM_RELEASE);
    std::printf("PASS: %u wall-melee integration/native ABI checks\n",checks);
}

