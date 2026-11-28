// Production wrappers and exact TU instructions; no live game or save access.
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>
#include <cstdarg>
#include <string>
#include "game/corpse_grab_hooks.h"
namespace fixture {
unsigned checks=0,calls=0,log_calls=0,commit_checks=0;bool admit=true,committed=true,solver_registered=false,solver_handles_target=true;
std::vector<std::string> logs;
std::vector<uint8_t> memory(0x40000);
constexpr uint32_t stack=0x10000,projectile=0x20000,owner=0x23000,server=0x30000,client=0x31000,corpsebody=0x32000;
CorpseSegmentHit answer{server,.25f,{0,0,25},{0,0,-1},client,corpsebody};
float expected_limit=1;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void F(uint32_t a,float v){kernel::W32(a,std::bit_cast<uint32_t>(v));}
float F(uint32_t a){return std::bit_cast<float>(kernel::R32(a));}
}
namespace kernel {uint8_t* g_base=fixture::memory.data();}
namespace mem {bool IsCommitted(uint32_t a){++fixture::commit_checks;return fixture::committed&&a<fixture::memory.size();}}
namespace logx {void Write(Level,const char* format,...) {++fixture::log_calls;char text[2048];va_list args;va_start(args,format);std::vsnprintf(text,sizeof(text),format,args);va_end(args);fixture::logs.emplace_back(text);}}
bool CorpseWeaponSolverHandlesBody(uint32_t owner,CorpseWeaponKind kind,uint32_t target_body) {
    return owner==fixture::projectile&&kind==CorpseWeaponKind::Thrown&&fixture::solver_registered&&
        fixture::solver_handles_target&&target_body==fixture::corpsebody;
}
bool TraceThrownCorpse(PPCContext& ctx,uint32_t ignored,const float from[3],const float to[3],float limit,CorpseSegmentHit& hit,CorpseSegmentTrace* trace) {
    using namespace fixture;++calls;
    Check(ignored==owner,"native thrower excluded from corpse query");
    Check(from[0]==0&&from[1]==0&&from[2]==0&&to[0]==0&&to[1]==0&&to[2]==100,"exact native sweep segment forwarded");
    Check(std::abs(limit-expected_limit)<1.e-6f,"original nearest world/living hit bounds the corpse query");
    if(trace){trace->reason=admit?"accepted":"no nearer corpse shape";trace->registered=2;trace->eligible=1;trace->bodies=11;trace->nearest=answer.fraction;}
    std::memset(&ctx,0xA6,sizeof(ctx)); // Even a helper cannot leak register changes.
    hit=answer;return admit;
}
#include "../src/game/thrown_weapon_hooks.cpp"
namespace fixture {
using Hook=void(*)(PPCContext&,uint8_t*);
PPCContext Setup(bool second,bool native_hit=false,float native_fraction=.5f) {
    std::fill(memory.begin(),memory.end(),0xCD);calls=0;admit=true;committed=true;solver_registered=false;solver_handles_target=true;
    answer={server,.25f,{0,0,25},{0,0,-1},client,corpsebody};expected_limit=native_hit?native_fraction:1;
    kernel::W32(projectile,0x820327AC);kernel::W32(projectile+0x30,owner);
    const uint32_t query=stack+(second?0x100:0xC0),result=stack+(second?0x80:0x70);
    for(unsigned i=0;i<6;++i)F(query+i*4,i==5?100:0);
    kernel::W32(query+24,7);kernel::W32(query+28,0x824C2FB0);
    if(native_hit){F(result,0);F(result+4,0);F(result+8,native_fraction*100);}
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=stack;ctx.r[31]=projectile;ctx.r[3]=native_hit?0x100000001ull:0;
    return ctx;
}
void Run(Hook hook,PPCContext& ctx) {
#ifndef THROWN_NATIVE_BEFORE
    hook(ctx,kernel::g_base);
#endif
}
void Rejected(Hook hook,PPCContext& ctx,unsigned expected_calls) {
    const auto original=ctx;const auto bytes=memory;Run(hook,ctx);
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"rejection preserves every original register/context bit");
    Check(memory==bytes,"rejection preserves the complete native sweep result and surrounding memory");
    Check(calls==expected_calls,"only eligible exact queries reach corpse helper");
}
void Accepted(bool second,bool native_hit,bool registered_unhandled=false) {
    const Hook hook=second?CompleteThrownMovementSweep:CompleteThrownBodySweep;
    auto ctx=Setup(second,native_hit);solver_registered=registered_unhandled;solver_handles_target=!registered_unhandled;
    auto wanted=ctx;wanted.r[3]=1;
    const auto before=memory;const uint32_t result=stack+(second?0x80:0x70);
    Run(hook,ctx);
    Check(ctx.r[3]==1,"native miss becomes a current authoritative corpse-body hit");
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"only original boolean result r3 changes");
    Check(calls==1,"exactly one bounded corpse query");
    Check(F(result)==0&&F(result+4)==0&&F(result+8)==25,"contact uses segment point at native shape fraction");
    Check(F(result+12)==0&&F(result+16)==0&&F(result+20)==-1&&F(result+24)==-25,"native world normal and plane distance supplied");
    Check(kernel::R32(result+28)==server,"original impact receives authoritative server model");
    Check(kernel::R32(result+32)==UINT32_MAX&&kernel::R32(result+36)==UINT32_MAX&&kernel::R32(result+40)==0,"body hit has no invented world polygon or surface");
    Check(std::equal(memory.begin(),memory.begin()+result,before.begin())&&std::equal(memory.begin()+result+44,memory.end(),before.begin()+result+44),"only original 44-byte IntersectInfo is written");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact TU image available");
    const std::pair<uint32_t,uint32_t> proof[]={
        {0x824C6854,0x7C7F1B78},{0x824C86B0,0x7C7F1B78}, // this -> r31
        {0x824C6ACC,0x38A10070},{0x824C6ADC,0x388100C0},
        {0x824C8828,0x38A10080},{0x824C8830,0x38810100},
        {0x824C6B00,0x4E800421},{0x824C6B04,0x546B063E},
        {0x824C887C,0x4E800421},{0x824C8880,0x546B063E},
        {0x824C6B64,0x816B00C0},{0x824C89CC,0x816B00C0},
        {0x820327AC+0xC0,0x824CB6F8},{0x820327AC+0xA0,0x824BF850},
        {0x82202358,0x8063003C},{0x82202368,0x80630040},
        {0x824C3008,0x556BDFFE},{0x821B9DC4,0x554A06B6},
        {0x821B914C,0x38600000},{0x821B9190,0x9164001C},
        {0x820060E4,0x822073E0},{0x8200AE2C,0x822073E0}
    };
    for(auto [at,word]:proof){uint8_t b[4];image.seekg(8ull+at-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"hook/native continuation ABI matches exact TU word");}
    std::ifstream config("config/native_thrown_weapon.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    Check(text.find("at = 0x824C6B04")!=std::string::npos&&text.find("at = 0x824C8880")!=std::string::npos,"both exact native post-query sites configured");
}
}
int main(int argc,char**){using namespace fixture;
    _putenv_s("C2_CORPSE_TRACE",argc>1?"1":"0");
    // This first assertion fails with untouched pre-extension native result.
    Accepted(false,false);Accepted(true,false);Accepted(false,true);Accepted(true,true);
    Accepted(false,false,true);Accepted(true,false,true);Accepted(false,true,true);Accepted(true,true,true);
    for(bool second:{false,true}) {
        const Hook hook=second?CompleteThrownMovementSweep:CompleteThrownBodySweep;
        const uint32_t query=stack+(second?0x100:0xC0),result=stack+(second?0x80:0x70);
        auto ctx=Setup(second);admit=false;Rejected(hook,ctx,1);
        ctx=Setup(second,true);solver_registered=true;Rejected(hook,ctx,1);
        ctx=Setup(second,false);solver_registered=true;Rejected(hook,ctx,1);
        ctx=Setup(second,true);answer.fraction=.75f;Rejected(hook,ctx,1);
        ctx=Setup(second,true);answer.fraction=.5f;Rejected(hook,ctx,1);
        for(float fraction:{-1.f,1.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){ctx=Setup(second);answer.fraction=fraction;Rejected(hook,ctx,1);}
        ctx=Setup(second);answer.object=0;Rejected(hook,ctx,1);
        for(float value:{0.f,2.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){ctx=Setup(second);answer.normal[2]=value;Rejected(hook,ctx,1);}
        for(uint32_t table:{0u,0x820322CCu,0x820327ADu}){ctx=Setup(second);kernel::W32(projectile,table);Rejected(hook,ctx,0);}
        ctx=Setup(second);kernel::W32(query+24,3);Rejected(hook,ctx,0);
        ctx=Setup(second);kernel::W32(query+28,0);Rejected(hook,ctx,0);
        ctx=Setup(second);F(query+20,0);Rejected(hook,ctx,0);
        ctx=Setup(second);F(query,std::numeric_limits<float>::quiet_NaN());Rejected(hook,ctx,0);
        ctx=Setup(second,true);F(result+8,std::numeric_limits<float>::infinity());Rejected(hook,ctx,0);
        ctx=Setup(second,true,1.5f);Rejected(hook,ctx,0);
        ctx=Setup(second,true,0);Rejected(hook,ctx,0);
        ctx=Setup(second);ctx.r[31]=0;Rejected(hook,ctx,0);
        ctx=Setup(second);ctx.r[1]=UINT32_MAX-32;Rejected(hook,ctx,0);
        ctx=Setup(second);committed=false;Rejected(hook,ctx,0);
        ctx=Setup(second);kernel::g_base=nullptr;Rejected(hook,ctx,0);kernel::g_base=memory.data();
    }
    Check(argc>1?log_calls>4:log_calls==0,"zero disables all diagnostic and accepted-hit logging");
    trace_projectiles={};trace_next=trace_attempts=0;logs.clear();
    auto diagnostic=Setup(false);kernel::W32(projectile,0x820322CC);commit_checks=0;
    Rejected(CompleteThrownBodySweep,diagnostic,0);
    Check(commit_checks==2,"class rejection diagnostics do not perform additional native memory checks");
    if(argc>1) {
        Check(logs.size()==2&&logs[0].find("thrown sweep begin")!=std::string::npos&&logs[1].find("reason=projectile class")!=std::string::npos&&logs[1].find("table=820322CC")!=std::string::npos,"first wrapper rejection reports native class and matched begin/end");
        logs.clear();diagnostic=Setup(false);admit=false;Rejected(CompleteThrownBodySweep,diagnostic,1);
        Check(logs.size()==2&&logs[1].find("helper=no nearer corpse shape")!=std::string::npos&&logs[1].find("registry=2 eligible=1")!=std::string::npos&&logs[1].find("bodies=11")!=std::string::npos,"helper summary records real candidate/body counts without changing rejection");
        trace_projectiles={};trace_next=trace_attempts=0;unsigned sampled=0;
        for(unsigned i=0;i<640;++i)sampled+=TraceAttempt(projectile,0xC0);
        Check(sampled==14,"one projectile samples first four and every64th query only");
        for(unsigned i=0;i<10000;++i)sampled+=TraceAttempt(0x20000+i*4,0x100);
        Check(sampled==128&&trace_attempts==128,"diagnostic attempt budget remains bounded across projectile churn");
    } else {
        Check(logs.empty()&&!TraceAttempt(projectile,0xC0)&&trace_attempts==0,"disabled trace performs no sampling or diagnostic emission");
    }
    ExactImage();std::printf("PASS: %u thrown-weapon wrapper/native ABI checks\n",checks);
}
