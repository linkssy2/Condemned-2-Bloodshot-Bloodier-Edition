#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>
#include "game/corpse_grab_hooks.h"
namespace fixture {
std::vector<uint8_t> memory(0x10000);
unsigned checks=0,registered=0,forgotten=0,observed=0,support_queries=0;
bool support=false;uint32_t missing=UINT32_MAX;
constexpr uint32_t owner=0x2000,bodyA=0x3000,bodyB=0x4000,normal=0x5000,ignored=0x6000;
bool observed_ignore=false;std::array<float,3> observed_normal{};
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void F(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}
}
namespace kernel {uint8_t* g_base=fixture::memory.data();}
namespace mem {bool IsCommitted(uint32_t at){return at<fixture::memory.size()&&(at&~4095u)!=fixture::missing;}}
bool RegisterCorpseWeaponBody(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind) {
    fixture::Check(owner==fixture::owner&&kind==CorpseWeaponKind::Thrown,"registration forwards exact native projectile and kind");
    fixture::Check(ctx.r[1]==0x8000,"registration receives current native stack for private calls");
    ++fixture::registered;std::memset(&ctx,0xA6,sizeof(ctx));return true;
}
void ForgetCorpseWeaponBody(uint32_t owner,CorpseWeaponKind kind) {
    fixture::Check(owner==fixture::owner&&kind==CorpseWeaponKind::Thrown,"cleanup forwards original r3 before body detach");++fixture::forgotten;
}
void ObserveCorpseWeaponContact(uint32_t owner,CorpseWeaponKind kind,uint32_t a,uint32_t b,const float normal[3],bool ignored) {
    using namespace fixture;Check(owner==fixture::owner&&kind==CorpseWeaponKind::Thrown&&a==bodyA&&b==bodyB,"observation forwards native notifier identities without swapping normal");
    ++observed;observed_ignore=ignored;std::copy_n(normal,3,observed_normal.begin());
}
bool HasCorpseWeaponSupport(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind) {
    fixture::Check(owner==fixture::owner&&kind==CorpseWeaponKind::Thrown,"rest guard delegates to actual shape-support query");
    fixture::Check(ctx.r[1]==0x8000,"shape support receives current native stack for private query");
    ++fixture::support_queries;std::memset(&ctx,0xD6,sizeof(ctx));return fixture::support;
}
#include "../src/game/thrown_rest_hooks.cpp"
namespace fixture {
PPCContext Context() {
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));
    ctx.r[1]=0x8000;
    ctx.r[3]=ctx.r[28]=ctx.r[31]=owner;ctx.r[30]=bodyA;ctx.r[29]=bodyB;ctx.r[26]=normal;ctx.r[24]=ignored;
    F(normal,0);F(normal+4,1);F(normal+8,0);kernel::W8(ignored,0);return ctx;
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact TU image available");
    const std::pair<uint32_t,uint32_t> proof[]={
        {0x824C335C,0x7C7F1B78},{0x824C34E8,0x816B00C8},{0x824C34F0,0x4E800421},{0x824C34F4,0x38600001},
        {0x820327AC+0xC8,0x824C5EF0},{0x824C5F2C,0x38AB3CF0},{0x824C5F44,0x907F01C0},{0x824C5F48,0x38210070},
        {0x824C3020,0x7D8802A6},{0x824C3034,0x7C7F1B78},{0x824C3064,0x816B00C0},{0x824C308C,0x816B0044},
        {0x824C3D0C,0x7C7E1B78},{0x824C3D10,0x7C9D2378},{0x824C3D1C,0x7CDA3378},
        {0x824C3D24,0x7D184378},{0x824C3D2C,0x7D3C4B78},{0x824C4010,0x4E800421},{0x824C4014,0x98780000},
        {0x824C4018,0x382100F0},{0x824C9878,0x817F0000},{0x824C9888,0x4E800421},{0x824C988C,0x38600001},
        {0x824C9868,0x419A0010},{0x824C986C,0x817F0200},{0x824C9874,0x409A0018},
        {0x824CB7DC,0x4198029C},{0x824CBA78,0x38600000},{0x824CBA88,0x38600001},
        {0x821FE29C,0x99610050},{0x821FE2A4,0x4E800421},{0x821FE2A8,0x89610050}
    };
    for(auto [at,word]:proof){uint8_t b[4];image.seekg(8ull+at-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"exact native setup/contact/retirement ABI matches TU");}
    std::ifstream config("config/native_thrown_weapon.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    for(const auto* site:{"at = 0x824C5F48","at = 0x824C3020","at = 0x824C4018","at = 0x824C9878","on_true = 0x824C988C"})
        Check(text.find(site)!=std::string::npos,"exact lifecycle hook or original continuation configured");
    for(const auto* name:{"RegisterThrownCorpseContact","PreserveThrownCorpseSupport"}) {
        const auto begin=text.find(std::string("call = \"")+name+"\"");
        Check(begin!=std::string::npos,"native-call hook present");
        const auto end=text.find("[[hook]]",begin);
        Check(text.substr(begin,end-begin).find("regs = [\"r1\", \"r31\"]")!=std::string::npos,"private native calls synchronize original stack and owner registers");
    }
}
}
int main() {
    using namespace fixture;
    auto ctx=Context();const auto original=ctx;const auto bytes=memory;
    RegisterThrownCorpseContact(ctx,kernel::g_base);ForgetThrownCorpseContact(ctx,kernel::g_base);
    Check(registered==1&&forgotten==1&&std::memcmp(&ctx,&original,sizeof(ctx))==0&&memory==bytes,"registration/cleanup preserve guest CPU and native ownership storage");
    for(bool supported:{false,true}){support=supported;Check(PreserveThrownCorpseSupport(ctx,kernel::g_base)==supported,"only actual support can bypass native retirement");Check(std::memcmp(&ctx,&original,sizeof(ctx))==0&&memory==bytes,"support query CPU changes stay private");}
    ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==1&&!observed_ignore&&observed_normal==std::array<float,3>{0,1,0},"accepted original contact normal reaches registry");
    kernel::W8(ignored,1);ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==2&&observed_ignore,"native ignored contact remains ignored");
    F(normal+4,std::numeric_limits<float>::quiet_NaN());ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==2,"nonfinite normal cannot establish support");
    ctx=Context();missing=normal;ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==2,"unreadable normal rejected");
    missing=ignored;ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==2,"unreadable ignore flag rejected");
    missing=UINT32_MAX;ctx.r[26]=UINT32_MAX-4;ObserveThrownCorpseContact(ctx,kernel::g_base);Check(observed==2,"overflow normal rejected");
    ExactImage();std::printf("PASS: %u thrown resting-lifecycle and exact TU checks\n",checks);
}
