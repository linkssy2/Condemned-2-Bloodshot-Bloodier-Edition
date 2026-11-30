// Production lifecycle integration; shared exact-corpse identity/query has its own fixture.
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
constexpr uint32_t state=0x30000,body=0x31000,raw=0x32000,normal=0x33000,ignore=0x34000,sp=0x50000;
unsigned checks=0,registrations=0,forgets=0,observations=0,support_queries=0;
bool registered=false,allow=true,supported=false,throws=false,last_ignored=false;
uint32_t missing=UINT32_MAX,last_a=0,last_b=0;
std::array<float,3> last_normal{};
void Check(bool yes,const char* why){++checks;if(!yes){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void F(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}
std::vector<uint8_t> Bytes(){return {kernel::g_base+state,kernel::g_base+sp+4096};}
void Owner(uint32_t owner,CorpseWeaponKind k){Check(owner==state&&k==CorpseWeaponKind::Dropped,"shared API uses exact state and Dropped kind");}
}
namespace mem {bool IsCommitted(uint32_t at){return at>=fixture::state&&at<fixture::sp+4096&&(at&~4095u)!=fixture::missing;}}
bool RegisterCorpseWeaponBody(PPCContext& ctx,uint32_t owner,CorpseWeaponKind k) {
    using namespace fixture;Owner(owner,k);++registrations;std::memset(&ctx,0xA5,sizeof(ctx));
    if(throws)throw std::runtime_error("native register failed");
    return registered=allow;
}
bool IsRegisteredCorpseWeapon(uint32_t owner,CorpseWeaponKind k){return owner==fixture::state&&k==CorpseWeaponKind::Dropped&&fixture::registered;}
void ForgetCorpseWeaponBody(uint32_t owner,CorpseWeaponKind k){fixture::Owner(owner,k);++fixture::forgets;fixture::registered=false;}
void ObserveCorpseWeaponContact(uint32_t owner,CorpseWeaponKind k,uint32_t a,uint32_t b,const float n[3],bool ignored) {
    using namespace fixture;Owner(owner,k);++observations;last_a=a;last_b=b;last_normal={n[0],n[1],n[2]};last_ignored=ignored;
}
bool HasCorpseWeaponSupport(PPCContext& ctx,uint32_t owner,CorpseWeaponKind k) {
    using namespace fixture;Owner(owner,k);++support_queries;std::memset(&ctx,0x5A,sizeof(ctx));
    if(throws)throw std::runtime_error("native query failed");return registered&&supported;
}
#ifdef DROPPED_POSE_BEFORE
#define SyncDroppedWeaponPose PatchedSyncDroppedWeaponPose
#endif
#ifdef DROPPED_REST_BEFORE
#define KeepDroppedWeaponSupported PatchedKeepDroppedWeaponSupported
#endif
#include "../src/game/dropped_weapon_hooks.cpp"
#ifdef DROPPED_POSE_BEFORE
#undef SyncDroppedWeaponPose
// Original native low-speed branch skips physical-pose synchronization.
bool SyncDroppedWeaponPose(PPCContext&,uint8_t*){return false;}
#endif
#ifdef DROPPED_REST_BEFORE
#undef KeepDroppedWeaponSupported
// Original timeout unconditionally retires the dropped physical body.
bool KeepDroppedWeaponSupported(PPCContext&,uint8_t*){return false;}
#endif
namespace fixture {
PPCContext Setup() {
    poses={};contacts={};registered=false;allow=true;supported=false;throws=false;missing=UINT32_MAX;
    registrations=forgets=observations=support_queries=0;last_a=last_b=0;last_normal={};last_ignored=false;
    std::memset(kernel::g_base+state,0,sp+4096-state);
    kernel::W32(state+8,body);kernel::W32(body+16,raw);F(raw+348,1);F(normal+4,1);
    PPCContext ctx;std::memset(&ctx,0xC3,sizeof(ctx));
    ctx.r[1]=sp;ctx.r[3]=state;ctx.r[31]=state;ctx.r[9]=state;ctx.r[30]=body;ctx.r[29]=body+0x100;
    ctx.r[27]=normal;ctx.r[8]=ignore;return ctx;
}
template<class F> auto Unchanged(PPCContext& ctx,F fn) {
    const auto before=ctx;const auto bytes=Bytes();
    try {const auto result=fn();Check(std::memcmp(&ctx,&before,sizeof(ctx))==0&&Bytes()==bytes,"hook preserves native CPU and memory");return result;}
    catch(...) {Check(std::memcmp(&ctx,&before,sizeof(ctx))==0&&Bytes()==bytes,"failed native helper preserves CPU and memory");throw;}
}
void Register(PPCContext& ctx){Unchanged(ctx,[&]{RegisterDroppedWeaponBody(ctx,kernel::g_base);return 0;});}
void Poses() {
    auto ctx=Setup();Register(ctx);Check(registered&&registrations==1,"normal drop registered");
    Check(!Unchanged(ctx,[&]{return SyncDroppedWeaponPose(ctx,nullptr);}),"sleeping unchanged body keeps original rest timer");
    for(unsigned i=0;i<7;++i) {
        const auto at=raw+(i<3?272+i*4:336+(i-3)*4);F(at,std::bit_cast<float>(kernel::R32(at))+.00001f);
        Check(Unchanged(ctx,[&]{return SyncDroppedWeaponPose(ctx,nullptr);}),"subthreshold physical movement/rotation uses native display sync");
        Check(!SyncDroppedWeaponPose(ctx,nullptr),"pose cache consumes only the completed physical pose");
    }
    supported=true;Check(Unchanged(ctx,[&]{return KeepDroppedWeaponSupported(ctx,nullptr);}),"actual support restarts authored rest timer");
    supported=false;Check(!Unchanged(ctx,[&]{return KeepDroppedWeaponSupported(ctx,nullptr);}),"removed support preserves native retirement");
    F(raw+272,std::numeric_limits<float>::quiet_NaN());Check(!SyncDroppedWeaponPose(ctx,nullptr),"nonfinite physical pose fails closed");F(raw+272,0);
    missing=raw;Check(!SyncDroppedWeaponPose(ctx,nullptr),"unmapped body pose fails closed");missing=UINT32_MAX;
    kernel::W32(body+16,raw+512);F(raw+512+348,1);Check(!SyncDroppedWeaponPose(ctx,nullptr),"changed raw body does not compare against stale identity");
    Unchanged(ctx,[&]{ForgetDroppedWeaponBody(ctx,nullptr);return 0;});Check(forgets==1&&!registered&&!poses[0].state,"pickup/destruction clears physical registration and cached pose");
    Register(ctx);Check(registrations==2&&registered,"save-load reconstruction uses same native body hook");
    ctx=Setup();allow=false;Register(ctx);Check(!poses[0].state&&!SyncDroppedWeaponPose(ctx,nullptr),"registry rejection leaves native behavior intact");
    registered=true;Check(!SyncDroppedWeaponPose(ctx,nullptr)&&poses[0].state==state,"weapon enabled after creation starts with current pose baseline");F(raw+272,1);Check(SyncDroppedWeaponPose(ctx,nullptr),"weapon enabled after creation tracks later native movement");
    for(auto& p:poses)p.state=state+256;Check(!SyncDroppedWeaponPose(ctx,nullptr)&&poses[0].state==state,"re-enable reclaims stale pose slots after repeated toggle cycles");
    ctx=Setup();throws=true;bool caught=false;try{Register(ctx);}catch(const std::runtime_error&){caught=true;}Check(caught&&!poses[0].state,"registration exception leaves no pose scope");
    ctx=Setup();Register(ctx);throws=true;caught=false;try{Unchanged(ctx,[&]{return KeepDroppedWeaponSupported(ctx,nullptr);});}catch(const std::runtime_error&){caught=true;}Check(caught,"native support error propagates without guest corruption");
    ctx=Setup();for(auto& p:poses)p.state=state+256;Register(ctx);Check(poses[0].state==state,"old-world stale pose cache reclaimed before capacity is exhausted");
}
void Contacts() {
    auto ctx=Setup();Register(ctx);
    Unchanged(ctx,[&]{BeginDroppedWeaponContact(ctx,nullptr);return 0;});Check(!observations,"contact not observed before original callback");
    kernel::W8(ignore,1);Unchanged(ctx,[&]{EndDroppedWeaponContact(ctx,nullptr);return 0;});
    Check(observations==1&&last_ignored&&last_a==body&&last_b==body+256&&last_normal==std::array<float,3>{0,1,0},"postcallback ignore and original body order/normal preserved");
    EndDroppedWeaponContact(ctx,nullptr);Check(observations==1,"epilogue consumes contact once");
    kernel::W8(ignore,0);BeginDroppedWeaponContact(ctx,nullptr);PPCContext nested=ctx;nested.r[1]=sp-1024;
    BeginDroppedWeaponContact(nested,nullptr);EndDroppedWeaponContact(nested,nullptr);EndDroppedWeaponContact(ctx,nullptr);
    Check(observations==3&&!last_ignored,"nested notifications preserve both scopes");
    for(unsigned i=0;i<8;++i){nested.r[1]=sp-i*256;BeginDroppedWeaponContact(nested,nullptr);}
    nested.r[1]=sp-2048;BeginDroppedWeaponContact(nested,nullptr);EndDroppedWeaponContact(nested,nullptr);Check(observations==3,"bounded nesting overflow skips extra observation");
    BeginDroppedWeaponContact(ctx,nullptr);Check(std::count_if(contacts.begin(),contacts.end(),[](const auto& c){return c.frame!=0;})==1,"unwound and same-frame callbacks reclaim abandoned scopes");
    EndDroppedWeaponContact(ctx,nullptr);Check(observations==4,"notification resumes after unwind");
    BeginDroppedWeaponContact(ctx,nullptr);missing=normal;EndDroppedWeaponContact(ctx,nullptr);Check(observations==4,"unmapped callback outputs rejected");missing=UINT32_MAX;
    BeginDroppedWeaponContact(ctx,nullptr);missing=ignore;EndDroppedWeaponContact(ctx,nullptr);Check(observations==4,"invalid ignore flag cannot authorize contact");missing=UINT32_MAX;
    ctx.r[8]=0;BeginDroppedWeaponContact(ctx,nullptr);EndDroppedWeaponContact(ctx,nullptr);Check(observations==4,"invalid callback scope rejected at entry");
    registered=false;ctx.r[8]=ignore;BeginDroppedWeaponContact(ctx,nullptr);EndDroppedWeaponContact(ctx,nullptr);Check(observations==4,"unregistered dropped body is not observed");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact TU image available");
    const std::pair<uint32_t,uint32_t> words[]={
        {0x824E8038,0x907F0008},{0x824E80A4,0x907F000C},{0x824E80A8,0x817F0008},{0x824E8810,0x7D8802A6},
        {0x824E7734,0x7CDB3378},{0x824E773C,0x7D394B78},{0x824E78C8,0x382100F0},
        {0x824E9CC0,0x419A014C},{0x824E9CC4,0x3D60820A},{0x824E9E68,0x3D60820A},{0x824E9EB8,0x3D608295},
        {0x824E9EF0,0x4BDE6EE9},{0x824E9AAC,0x4BFFE565},{0x824E8DD8,0x4BFFF239},
        {0x821FE240,0x39010050},{0x821FE238,0x813B0010},{0x821FE2A4,0x4E800421},
        {0x821E7EE8,0xC1AB0110},{0x821E7EF8,0xC1AB0114},{0x821E7F04,0xC1AB0118},
        {0x821E7F10,0xC00B015C},{0x821E7F14,0xC1AB0158},{0x821E7F18,0xC18B0154},{0x821E7F1C,0xC16B0150},
        {0x824E9CA4,0xC00B2D4C},{0x824E9C7C,0xC00BC2F0}};
    for(auto [address,word]:words){uint8_t b[4];image.seekg(8ull+address-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"exact native hook, transform or drop/load call instruction");}
    std::ifstream cfg("config/native_dropped_weapon.toml");const std::string text((std::istreambuf_iterator<char>(cfg)),{});
    for(const char* site:{"at = 0x824E80A8","at = 0x824E8810","at = 0x824E773C","at = 0x824E78C8","at = 0x824E9CC0","on_true = 0x824E9CC4","at = 0x824E9E68","on_true = 0x824E9EB8"})Check(text.find(site)!=std::string::npos,"exact native lifecycle hook configured");
    std::ifstream main("config/game.toml");const std::string includes((std::istreambuf_iterator<char>(main)),{});Check(includes.find("native_dropped_weapon.toml")!=std::string::npos,"lifecycle hooks included in actual build");
}
}
int main() {
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve guest space");
    Check(VirtualAlloc(kernel::g_base+state,sp+4096-state,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixture");
    Poses();Contacts();ExactImage();std::printf("PASS: %u dropped weapon lifecycle and exact native ABI checks\n",checks);VirtualFree(kernel::g_base,0,MEM_RELEASE);
}
