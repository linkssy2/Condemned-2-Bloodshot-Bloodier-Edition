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
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include "game/corpse_grab_hooks.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
constexpr uint32_t sp=0x30000,projectile=0x40000,object=0x41000,body=0x42000,
    target=0x43000,api=0x44000,table=0x45000,fn=0x46000,owner=0x47000,
    server=0x48000,client=0x49000,corpsebody=0x4A000,raw=0x4B000,property=0x4C000;
std::vector<uint32_t> pages;
unsigned checks=0,helpers=0,queries=0,logs=0,total_logs=0;
bool admit=true,native_hit=false,throw_helper=false,throw_query=false;
bool bad_world=false,bad_body=false,changed_point=false,changed_interface=false;
bool solver_registered=false,solver_handles_target=true;
float native_fraction=.75f;
uint32_t missing=UINT32_MAX;
CorpseSegmentHit answer{server,.25f,{0,0,25},{0,0,-1},client,corpsebody};
void Check(bool yes,const char* why){++checks;if(!yes){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void F(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}
float F(uint32_t at){return std::bit_cast<float>(kernel::R32(at));}
std::vector<uint8_t> Bytes(){std::vector<uint8_t> out;for(auto p:pages)out.insert(out.end(),kernel::g_base+p,kernel::g_base+p+4096);return out;}
}
namespace mem {bool IsCommitted(uint32_t at){return (at&~4095u)!=fixture::missing&&std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char*,...){++fixture::logs;++fixture::total_logs;}}
bool CorpseWeaponSolverHandlesBody(uint32_t owner,CorpseWeaponKind kind,uint32_t target_body) {
    return owner==fixture::projectile&&kind==CorpseWeaponKind::Thrown&&fixture::solver_registered&&
        fixture::solver_handles_target&&target_body==fixture::corpsebody;
}
bool TraceThrownCorpse(PPCContext& ctx,uint32_t ignored,const float from[3],const float to[3],float limit,CorpseSegmentHit& hit,CorpseSegmentTrace* trace) {
    using namespace fixture;++helpers;
    Check(ignored==owner,"native thrower excluded");Check(limit==1,"full ordinary flight is shape-tested");
    Check(from[0]==0&&from[1]==0&&from[2]==0&&to[0]==0&&to[1]==0&&to[2]==100,"exact original movement endpoints");
    std::memset(kernel::g_base+uint32_t(ctx.r[1])-0x300,0xB7,128);
    if(throw_helper)throw std::runtime_error("shape query failed");
    hit=answer;if(helpers>1&&bad_body)hit.body+=4;if(helpers>1&&changed_point)hit.point[2]+=.03f;
    if(trace){trace->world=0x73000+(helpers>1&&bad_world?4:0);trace->client_world=0x74000;}
    std::memset(&ctx,0xD7,sizeof(ctx));return admit;
}
#ifdef THROWN_FLIGHT_OWNER_BEFORE
#include "../evidence/windows-corpse-71/thrown-flight-owner-before.cpp"
#else
#include "../src/game/thrown_flight_hooks.cpp"
#endif
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t address,const uint32_t* args,size_t count) {
    using namespace fixture;++queries;
    Check(address==fn&&count==3&&args[0]==api,"same native query virtual interface");
    const uint32_t q=args[1],result=args[2];
    Check(R32(q+24)==7&&R32(q+28)==0x824C2FB0,"native SOLID filter and flags preserved");
    Check(!R32(q+32)&&!R32(q+36)&&!R32(q+40)&&!R32(q+44),"native optional query fields remain zero");
    for(unsigned i=0;i<6;++i)Check(fixture::F(q+i*4)==(i==5?100.f:0.f),"same complete movement segment");
    std::memset(g_base+uint32_t(ctx.r[1])-0x100,0xC3,128);
    if(throw_query)throw std::runtime_error("native query failed");
    if(changed_interface)W32(0x829644F8,api+4);
    fixture::F(result,0);fixture::F(result+4,0);fixture::F(result+8,native_fraction*100);
    W32(result+28,0x50000);std::memset(&ctx,0xBD,sizeof(ctx));return native_hit?1:0;
}
}
namespace fixture {
PPCContext Setup() {
    for(auto p:pages)std::memset(kernel::g_base+p,0xCD,4096);
    flights={};helpers=queries=logs=0;admit=true;native_hit=throw_helper=throw_query=bad_world=bad_body=changed_point=changed_interface=false;
    native_fraction=.75f;missing=UINT32_MAX;solver_registered=false;solver_handles_target=true;answer={server,.25f,{0,0,25},{0,0,-1},client,corpsebody};
    kernel::W32(projectile,0x820327AC);kernel::W32(projectile+4,object);kernel::W32(projectile+480,body);
    kernel::W32(projectile+48,owner);kernel::W8(projectile+556,0);kernel::W32(body+8,0);kernel::W32(body+12,1);
    kernel::W16(object+70,0);kernel::W32(body+16,raw);kernel::W32(raw+8,0x73000);
    kernel::W32(raw+116,property);kernel::W32(raw+120,1);kernel::W32(raw+124,0x80000001);
    kernel::W32(property,0);kernel::W32(property+8,0);kernel::W32(property+12,body);
    kernel::W32(0x829644F8,api);kernel::W32(api,table);kernel::W32(table+148,fn);
    for(unsigned i=0;i<3;++i){F(object+20+i*4,0);F(target+i*4,i==2?100.f:0.f);}
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=sp;ctx.r[31]=projectile;ctx.r[30]=target;
    return ctx;
}
void Prepare(PPCContext& ctx) {
#ifndef THROWN_FLIGHT_BEFORE
    PrepareThrownFlight(ctx,kernel::g_base);
#endif
}
void Move(PPCContext& ctx,float actual=25.f) {
    Check(ctx.r[30]==uint32_t(ctx.r[1])+0x100,"native MoveObject receives local contact destination");
    Check(F(uint32_t(ctx.r[30]))==0&&F(uint32_t(ctx.r[30])+4)==0&&F(uint32_t(ctx.r[30])+8)==25,"clamp is actual native ragdoll shape point");
    RestoreThrownFlightTarget(ctx,kernel::g_base);
    const auto frame=uint32_t(ctx.r[1]);F(frame+0x60,0);F(frame+0x64,0);F(frame+0x68,actual);
    F(object+20,0);F(object+24,0);F(object+28,actual);
}
void Rejected(PPCContext& ctx,unsigned h=0,unsigned q=0) {
    const auto before=ctx;const auto bytes=Bytes();Prepare(ctx);
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"pre-move rejection preserves all registers");
    Check(Bytes()==bytes,"pre-move rejection restores all private guest scratch");
    Check(helpers==h&&queries==q&&!Find(uint32_t(ctx.r[1])),"rejected path leaves no flight scope");
}
void Accepted(bool nearer_native,bool registered_unhandled=false) {
    auto ctx=Setup();native_hit=nearer_native;solver_registered=registered_unhandled;solver_handles_target=!registered_unhandled;
    const auto before=ctx;const auto bytes=Bytes();
    std::array<uint8_t,12> saved{};std::memcpy(saved.data(),kernel::g_base+sp+0x100,12);
    Prepare(ctx);Check(Find(sp)!=nullptr,"ordinary unblocked flight now stages corpse contact");
    auto wanted=before;wanted.r[30]=sp+0x100;Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"only desired-position register redirected");
    Check(F(target+8)==100,"caller destination remains untouched");
    Move(ctx);Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"exact original CPU restored before native movement comparison");
    Check(std::memcmp(saved.data(),kernel::g_base+sp+0x100,12)==0,"temporary local slot restored");
    const auto pre_complete=Bytes();
    Check(CompleteThrownFlight(ctx,kernel::g_base),"ordinary flight reaches native bounce/contact continuation");
    wanted=before;wanted.f[30]=0;wanted.f[31]=1;
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"only skipped native constants f30/f31 initialized");
    Check(F(sp+0x80)==0&&F(sp+0x84)==0&&F(sp+0x88)==25,"native impact point supplied");
    Check(F(sp+0x8C)==0&&F(sp+0x90)==0&&F(sp+0x94)==-1&&F(sp+0x98)==-25,"normal and plane equation supplied");
    Check(kernel::R32(sp+0x9C)==server&&kernel::R32(sp+0xA0)==UINT32_MAX&&kernel::R32(sp+0xA4)==UINT32_MAX&&!kernel::R32(sp+0xA8),"native impact receives authoritative server object without fake polygons");
    Check(helpers==2&&queries==1&&!Find(sp),"shape lifetime rechecked once and consumed before callbacks");
    std::array<uint8_t,44> written{};std::memcpy(written.data(),kernel::g_base+sp+0x80,44);
    for(size_t p=0;p<pages.size();++p)if(pages[p]==sp)std::memcpy(kernel::g_base+sp+0x80,pre_complete.data()+p*4096+0x80,44);
    Check(Bytes()==pre_complete,"completion writes only native IntersectInfo");
    Check(!CompleteThrownFlight(ctx,kernel::g_base),"duplicate callback cannot dispatch second impact");
    EndThrownFlight(ctx,kernel::g_base);Check(!Find(sp),"normal epilogue is idempotent");
}
void AfterMoveRejected(unsigned kind) {
    auto ctx=Setup();Prepare(ctx);Move(ctx,kind==0?20.f:25.f);
    if(kind==1)bad_body=true;if(kind==2)bad_world=true;if(kind==3)changed_point=true;
    if(kind==4)kernel::W32(projectile+480,body+4);
    if(kind==5)F(target+8,110);if(kind==6)kernel::W8(projectile+556,1);
    if(kind==7)admit=false;if(kind==8)ctx.r[31]+=4;
    if(kind==9)kernel::W32(property+12,body+4);
    if(kind==10)kernel::W32(body+16,raw+4);
    if(kind==11)kernel::W32(body+12,0);
    if(kind==12)kernel::W32(body+8,object);
    const auto before=ctx;const auto bytes=Bytes();
    Check(!CompleteThrownFlight(ctx,kernel::g_base),"changed/blocked movement keeps original native branch");
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0&&Bytes()==bytes,"completion rejection has no native result or CPU changes");
    Check(!Find(sp),"failed completion consumes scoped state");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact title update image available");
    const std::pair<uint32_t,uint32_t> words[]={
        {0x824C86A8,0x9421FE70},{0x824C86B0,0x7C7F1B78},{0x824C86B4,0x7C9E2378},
        {0x824C86CC,0x48045D9D},{0x824C86E4,0x7FC5F378},{0x824C8738,0x7FC5F378},
        {0x824C8774,0x3FA08294},{0x824C877C,0x38A10060},{0x824C87E8,0x409A0364},
        {0x824C881C,0xC3CAC238},{0x824C888C,0xC3EB23B4},{0x824C8894,0xC1810090},
        {0x824C89CC,0x816B00C0},{0x824C8A3C,0xC0010060},{0x824C8A94,0x4E800421},
        {0x824C8AB4,0x38A10050},{0x824C8B4C,0x38210190},{0x820327AC+0xC0,0x824CB6F8},
        {0x824C94F4,0x809F01E0},{0x824C95C8,0x388100A0},{0x824C9600,0x4BFFF099},
        {0x824CB71C,0x897E022C},{0x8209C238,0},{0x820023B4,0x3F800000},
        {0x824C85D8,0x816B003C},{0x824C85E0,0x4E800421},{0x824C85E4,0x907E01E0},
        {0x828E42C0,0x8200AD80},{0x8200ADBC,0x82208AF8},
        {0x82208B60,0x39400000},{0x82208B6C,0x91410050}, // descriptor owner0
        {0x821E8D58,0x907E0010},{0x821E8D78,0x7BC50020},{0x821E8D7C,0x38800000},
        {0x821E8D80,0x483A7821},{0x821E8DA4,0x817F0000},{0x821E8DA8,0x917E0008}
    };
    for(auto [address,word]:words){uint8_t b[4];image.seekg(8ull+address-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"native hook/continuation instruction matches exact TU");}
    std::ifstream config("config/native_thrown_weapon.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    for(const auto* site:{"at = 0x824C86CC","at = 0x824C8774","at = 0x824C87E8","on_true = 0x824C8894","at = 0x824C8B4C"})Check(text.find(site)!=std::string::npos,"exact flight hook configured");
    Check(text.find("\"f30\", \"f31\"")!=std::string::npos,"native floating constants synchronized");
}
}
int main(int argc,char**) {
    using namespace fixture;
    _putenv_s("C2_CORPSE_TRACE",argc>1?"1":"0");
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve guest address space");
    for(uint32_t p=0x20000;p<=0x50000;p+=4096)pages.push_back(p);pages.push_back(0x82964000);
    for(auto p:pages)Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");
    Accepted(false);Accepted(true);
    Accepted(false,true);Accepted(true,true);
    auto solver=Setup();solver_registered=true;Rejected(solver,1,0);
    solver=Setup();Prepare(solver);Move(solver);solver_registered=true;
    const auto solver_before=solver;const auto solver_bytes=Bytes();
    Check(!CompleteThrownFlight(solver,kernel::g_base)&&!Find(sp),"native solver enabled during movement prevents duplicate manual impact");
    Check(std::memcmp(&solver,&solver_before,sizeof(solver))==0&&Bytes()==solver_bytes,"solver takeover preserves native movement context and result");
    auto ctx=Setup();admit=false;Rejected(ctx,1,0);
    for(float f:{0.f,.2f,.25f,-1.f,1.5f,std::numeric_limits<float>::quiet_NaN()}){ctx=Setup();native_hit=true;native_fraction=f;Rejected(ctx,1,1);}
    for(float f:{-1.f,1.f,std::numeric_limits<float>::quiet_NaN()}){ctx=Setup();answer.fraction=f;Rejected(ctx,1,0);}
    ctx=Setup();answer.normal[2]=2;Rejected(ctx,1,0);
    ctx=Setup();answer.point[2]=99;Rejected(ctx,1,0);
    ctx=Setup();kernel::W32(projectile,0x820322CC);Rejected(ctx);
    ctx=Setup();kernel::W8(projectile+556,1);Rejected(ctx);
    ctx=Setup();kernel::W32(projectile+480,0);Rejected(ctx);
    ctx=Setup();kernel::W32(body+8,object+4);Rejected(ctx);
    ctx=Setup();kernel::W32(body+8,object);Rejected(ctx);
    ctx=Setup();kernel::W32(body+12,0);Rejected(ctx);
    ctx=Setup();kernel::W32(property+12,body+4);Rejected(ctx);
    ctx=Setup();kernel::W32(property+8,1);Rejected(ctx);
    ctx=Setup();kernel::W32(property,7);Rejected(ctx);
    ctx=Setup();kernel::W32(raw+120,65);Rejected(ctx);
    ctx=Setup();kernel::W32(raw+124,0);Rejected(ctx);
    ctx=Setup();kernel::W32(raw+120,2);kernel::W32(raw+124,2);kernel::W32(property+16,0);kernel::W32(property+24,0);kernel::W32(property+28,body);Rejected(ctx);
    ctx=Setup();fixture::F(target+8,0);Rejected(ctx);
    ctx=Setup();fixture::F(target,std::numeric_limits<float>::infinity());Rejected(ctx);
    ctx=Setup();ctx.r[30]=sp+0x110;Rejected(ctx);
    ctx=Setup();ctx.r[1]=UINT32_MAX-200;Rejected(ctx);
    ctx=Setup();missing=sp-0x4000;Rejected(ctx);
    ctx=Setup();kernel::W32(0x829644F8,0);Rejected(ctx,1,0);
    ctx=Setup();kernel::W32(raw+8,0x74000);Rejected(ctx,1,0);
    ctx=Setup();kernel::W16(object+70,0x400);Rejected(ctx);
    for(unsigned k=0;k<13;++k)AfterMoveRejected(k);
    ctx=Setup();Prepare(ctx);const auto staged=ctx;const auto bytes=Bytes();Prepare(ctx);Check(std::memcmp(&ctx,&staged,sizeof(ctx))==0&&Bytes()==bytes&&helpers==1,"same-frame reentry cannot overwrite outer flight");
    EndThrownFlight(ctx,kernel::g_base);Check(ctx.r[30]==target&&!Find(sp),"epilogue restores abandoned redirect");
    ctx=Setup();Prepare(ctx);Check(!CompleteThrownFlight(ctx,kernel::g_base)&&ctx.r[30]==target&&!Find(sp),"missing post-move restore fails closed and restores pointer");
    ctx=Setup();Prepare(ctx);PPCContext nested=ctx;nested.r[1]=sp-0x1000;nested.r[30]=target;Prepare(nested);Check(Find(sp)&&Find(sp-0x1000),"nested calls have independent flight scopes");EndThrownFlight(nested,kernel::g_base);Check(Find(sp)&&!Find(sp-0x1000)&&nested.r[30]==target,"nested cleanup leaves outer scope intact");EndThrownFlight(ctx,kernel::g_base);
    for(bool helper:{true,false}){ctx=Setup();throw_helper=helper;throw_query=!helper;const auto before=ctx;const auto bytes2=Bytes();bool caught=false;try{Prepare(ctx);}catch(const std::runtime_error&){caught=true;}Check(caught&&std::memcmp(&ctx,&before,sizeof(ctx))==0&&Bytes()==bytes2&&!Find(sp),"guest failure restores scratch without a staged destination");}
    ExactImage();Check(argc>1?total_logs>0:total_logs==0,"diagnostic logs follow trace setting");
    std::printf("PASS: %u thrown ordinary-flight and exact native ABI checks\n",checks);VirtualFree(kernel::g_base,0,MEM_RELEASE);
}
