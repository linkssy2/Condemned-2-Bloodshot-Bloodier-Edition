#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <limits>
#include <stdexcept>
#include <vector>
#include "game/melee_impact_filter.h"
#include "cpu/dispatch.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
constexpr uint32_t sp=0x30000,body=0x40000,world=0x41000,manager=0x42000,table=0x43000,
    client=0x44000,server=0x45000,metadata=0x46000,instance=0x47000,resource=0x48000,
    solid=0x49000,actor=0x4A000;
std::vector<uint32_t> pages;
unsigned checks=0,calls=0,gates=0,logs=0;
bool eligible=true,miss=false,bad_result=false,change_world=false,reenter=false,throw_guest=false;
uint32_t result_object=solid,missing=UINT32_MAX;
PPCFunc* callback=nullptr;
void Check(bool yes,const char* why){++checks;if(!yes){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void F(uint32_t at,float v){kernel::W32(at,std::bit_cast<uint32_t>(v));}
std::vector<uint8_t> Bytes(){std::vector<uint8_t> x;for(auto p:pages)x.insert(x.end(),kernel::g_base+p,kernel::g_base+p+4096);return x;}
}
namespace mem {bool IsCommitted(uint32_t at){return (at&~4095u)!=fixture::missing&&std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char*,...){++fixture::logs;}}
namespace dispatch {uint32_t HostThunk(PPCFunc* fn){fixture::callback=fn;return 0x70001000;}}
bool MeleeImpactAttackEligible(PPCContext& ctx,uint8_t*,uint32_t value){++fixture::gates;fixture::Check(value==fixture::body,"same local body reaches episode guard");std::memset(&ctx,0xBA,sizeof(ctx));return fixture::eligible;}
#include "../src/game/melee_impact_filter.cpp"
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t count) {
    using namespace fixture;++calls;
    Check(fn==0x821B5850&&count==3&&args[0]==world,"only native current-world segment query called");
    const uint32_t q=args[1],info=args[2];
    Check(R32(q+24)==7&&R32(q+28)==0x70001000&&R32(q+40)==q,"native filter and userdata ABI exact");
    Check(std::memcmp(g_base+q,g_base+sp+0xC0,28)==0,"same150cm segment and flags");
    Check(R32(q+32)==0x1177&&R32(q+36)==0x2288&&R32(q+44)==0x3399,"other native query fields preserved");
    PPCContext probe{};probe.r[3]=client;probe.r[4]=q;callback(probe,g_base);Check(probe.r[3]==0,"verified non-solid proxy ignored");
    probe.r[3]=solid;callback(probe,g_base);Check(probe.r[3]==1,"solid geometry retained");
    probe.r[3]=actor;callback(probe,g_base);Check(probe.r[3]==1,"nearer character retained");
    probe.r[3]=client;probe.r[4]=q+4;callback(probe,g_base);Check(probe.r[3]==1,"foreign filter userdata fails closed");
    if(reenter){PPCContext nested=ctx;nested.r[1]=sp;nested.r[3]=1;nested.r[30]=body;const auto before=nested;FilterMeleeImpactQuery(nested,g_base);Check(std::memcmp(&nested,&before,sizeof(nested))==0&&calls==1,"reentrant query cannot recurse");}
    if(throw_guest)throw std::runtime_error("guest failure");
    if(change_world)W32(0x8292787C,world+4);
    F(info,0);F(info+4,0);F(info+8,bad_result?200.f:75.f);F(info+12,0);F(info+16,0);F(info+20,-1);F(info+24,-75);
    W32(info+28,result_object);W32(info+32,0x88);W32(info+36,0x99);W32(info+40,0xAA);
    std::memset(&ctx,0xCC,sizeof(ctx));return miss?0:1;
}
}
namespace fixture {
PPCContext Setup(uint8_t type=1) {
    for(auto p:pages)std::memset(kernel::g_base+p,0,4096);
    calls=gates=logs=0;eligible=true;miss=bad_result=change_world=reenter=throw_guest=false;result_object=solid;missing=UINT32_MAX;active_query=0;
    using kernel::W32;using kernel::W16;using kernel::W8;
    W32(0x8292787C,world);W32(world,0x820058A8);W32(0x8292BB70,manager);W32(manager+1784,table);W32(manager+1788,table+80);
    W32(table+24,1);W32(table+28,server);
    const uint32_t vt=type==1?0x820054D0:0x82005A78;const unsigned off=type==1?236:216;
    for(uint32_t o:{client,server}){W32(o,vt);W8(o+16,type);W16(o+18,3);W32(o+60,0x1011);W32(o+off,resource);}
    W16(client+70,0x400);W32(server+56,metadata);W32(metadata+12,instance);W32(instance,type==1?0x820354CC:0x82033EE4);W32(instance+4,server);
    W32(solid,0x82005A78);W8(solid+16,2);W32(solid+60,0x31);
    W32(actor,0x820054D0);W8(actor+16,1);W32(actor+60,0x19);
    const uint32_t q=sp+0xC0;for(unsigned i=0;i<6;++i)F(q+i*4,i==5?150.f:0.f);
    W32(q+24,7);W32(q+32,0x1177);W32(q+36,0x2288);W32(q+44,0x3399);
    std::memset(kernel::g_base+sp+0x60,0xDA,44);F(sp+0x60,0);F(sp+0x64,0);F(sp+0x68,25);W32(sp+0x7C,client);
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=sp;ctx.r[3]=0x100000001ull;ctx.r[30]=body;return ctx;
}
void Rejected(PPCContext& ctx,unsigned expected_calls=0) {
    const auto cpu=ctx;const auto bytes=Bytes();FilterMeleeImpactQuery(ctx,kernel::g_base);
    Check(std::memcmp(&cpu,&ctx,sizeof(ctx))==0,"rejected filter preserves CPU");Check(Bytes()==bytes,"rejected filter preserves guest memory");Check(calls==expected_calls&&active_query==0,"bounded native calls and cleared filter scope");
}
void Accepted(uint8_t type,bool nohit=false,uint32_t found=solid) {
    auto ctx=Setup(type);miss=nohit;result_object=found;reenter=true;
    const auto bytes=Bytes();auto wanted=ctx;wanted.r[3]=nohit?0:1;
    std::array<uint8_t,4096> stack{};std::memcpy(stack.data(),kernel::g_base+sp,4096);
    FilterMeleeImpactQuery(ctx,kernel::g_base);
    Check(std::memcmp(&wanted,&ctx,sizeof(ctx))==0,"only native hit return changes");
    Check(calls==1&&gates==1&&active_query==0,"one requery and one episode gate");
    if(nohit)Check(std::memcmp(stack.data(),kernel::g_base+sp,4096)==0,"miss preserves unused original result");
    else {Check(kernel::R32(sp+0x7C)==found&&kernel::R32(sp+0x80)==0x88,"native result object and real polygon kept");std::memcpy(kernel::g_base+sp+0x60,stack.data()+0x60,44);}
    Check(Bytes()==bytes,"all scratch and unrelated guest bytes restored");
}
void Exact() {
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"exact TU image present");
    for(auto [at,value]:std::array<std::pair<uint32_t,uint32_t>,10>{{
       {0x821B5850,0x7C6B1B78},{0x821B585C,0x38AB0184},{0x821B5860,0x480045B0},
       {0x821B9CA0,0x816B001C},{0x821B9CB0,0x7FC3F378},{0x821B9CB4,0x808B0028},{0x821B9CC0,0x4E800421},
       {0x820354C8,0x820AE26C},{0x82033EE0,0x820AD6F0},{0x823A649C,0x546B063E}}}) {
        uint8_t b[4];f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(b),4);Check(bool(f)&&ppc_ld32(b)==value,"native query/filter ABI and exact class RTTI match TU");
    }
}
}
int main(int argc,char**) {
    using namespace fixture;kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,1ull<<32,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest space");
    for(uint32_t p:{sp-20480,sp-16384,sp-12288,sp-8192,sp-4096,sp,body,world,manager,table,client,server,metadata,instance,resource,solid,actor,0x82927000u,0x8292B000u}){Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");pages.push_back(p);}
    _putenv_s("C2_MELEE_TRACE",argc>1?"1":"0");
    Accepted(1);Accepted(2);Accepted(1,true);Accepted(2,false,actor);
    auto ctx=Setup();eligible=false;Rejected(ctx);
    ctx=Setup();ctx.r[3]=0;Rejected(ctx);
    ctx=Setup();kernel::W32(sp+0xD8,3);Rejected(ctx);
    ctx=Setup();kernel::W32(sp+0xDC,0x823DA768);Rejected(ctx);
    for(uint32_t flags:{0u,0x20u,0x30u,0x101u}){ctx=Setup();kernel::W32(client+60,flags);Rejected(ctx);}
    for(uint8_t type:{0u,3u}){ctx=Setup();kernel::W8(client+16,type);Rejected(ctx);}
    for(uint32_t cls:{0u,0x8206E21Cu,0x8203583Cu,0x82033EE4u}){ctx=Setup();kernel::W32(instance,cls);Rejected(ctx);}
    ctx=Setup(2);kernel::W32(instance,0x820354CC);Rejected(ctx);
    ctx=Setup();kernel::W16(client+70,0);Rejected(ctx);
    ctx=Setup();kernel::W16(client+18,UINT16_MAX);Rejected(ctx);
    ctx=Setup();kernel::W32(manager+1788,table+7);Rejected(ctx);
    ctx=Setup();kernel::W32(manager+1788,table+16);Rejected(ctx);
    ctx=Setup();kernel::W32(table+24,0);Rejected(ctx);
    ctx=Setup();kernel::W32(table+28,client);Rejected(ctx);
    ctx=Setup();kernel::W16(server+18,4);Rejected(ctx);
    ctx=Setup();kernel::W16(server+70,0x400);Rejected(ctx);
    ctx=Setup();kernel::W32(server+236,resource+4);Rejected(ctx);
    ctx=Setup(2);kernel::W32(server+216,resource+4);FilterMeleeImpactQuery(ctx,nullptr);Check(calls==1&&kernel::R32(sp+0x7C)==solid,"valid world-model identity permits separate client/server BSP copies");
    ctx=Setup();kernel::W32(instance+4,server+4);Rejected(ctx);
    for(uint32_t absent:{client,server,manager,table,metadata,instance,world,sp-16384}){ctx=Setup();missing=absent;Rejected(ctx);}
    ctx=Setup();F(sp+0xD4,0);Rejected(ctx);
    ctx=Setup();F(sp+0xC0,std::numeric_limits<float>::infinity());Rejected(ctx);
    ctx=Setup();bad_result=true;Rejected(ctx,1);
    ctx=Setup();result_object=client;Rejected(ctx,1);
    ctx=Setup();result_object=0;Rejected(ctx,1);
    ctx=Setup();throw_guest=true;const auto before=Bytes();const auto cpu=ctx;try{FilterMeleeImpactQuery(ctx,nullptr);Check(false,"guest failure propagates");}catch(const std::runtime_error&){}Check(active_query==0&&Bytes()==before&&std::memcmp(&ctx,&cpu,sizeof(ctx))==0,"exception restores scope scratch and caller");
    ctx=Setup();active_query=123;const auto outer=ctx;FilterMeleeImpactQuery(ctx,nullptr);Check(calls==0&&active_query==123&&std::memcmp(&ctx,&outer,sizeof(ctx))==0,"active outer scope is preserved on nested entry");active_query=0;
    ctx=Setup();change_world=true;const auto old=ctx;FilterMeleeImpactQuery(ctx,nullptr);Check(calls==1&&active_query==0&&std::memcmp(&ctx,&old,sizeof(ctx))==0&&kernel::R32(sp+0x7C)==client,"world unload rejects replacement without undoing native lifecycle");
    ctx=Setup();FilterMeleeImpactQuery(ctx,nullptr);PPCContext probe{};probe.r[3]=client;probe.r[4]=sp-0x300;callback(probe,nullptr);Check(probe.r[3]==1,"callback inactive outside native call");
    Check(std::async(std::launch::async,[]{return active_query;}).get()==0,"filter scope thread-local");
    Exact();VirtualFree(kernel::g_base,0,MEM_RELEASE);std::printf("PASS: %u melee impact filter/native ABI checks\n",checks);
}
