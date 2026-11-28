// Isolated production release hook; no game process, settings or save access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include "xdk/hle.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
constexpr uint32_t player=0x10000,component=0x20000;
unsigned checks=0,consumes=0;
uint32_t candidate=0,owner=component;
bool allow=true;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
}
namespace mem {bool IsCommitted(uint32_t at){return (at&~4095u)==fixture::player||(at&~4095u)==fixture::component;}}
namespace condemned2 {
uint32_t ConsumeToolWheelSelection(uint32_t component){
    using namespace fixture;++consumes;
    if(!allow||component!=owner)return 0;
    const auto result=candidate;candidate=0;return result;
}
}
#include "../src/game/tool_wheel_hooks.cpp"
namespace fixture {
PPCContext Setup(uint32_t selected=2){
    std::memset(kernel::g_base+player,0x6A,4096);std::memset(kernel::g_base+component,0x5B,4096);
    kernel::W32(player+0xF8,component);kernel::W32(component+4,player);kernel::W8(component+0x1C,1);
    consumes=0;candidate=selected;owner=component;allow=true;
    PPCContext ctx;std::memset(&ctx,0x39,sizeof(ctx));ctx.r[3]=component;ctx.r[4]=0;ctx.r[30]=0x74;ctx.r[31]=player;return ctx;
}
void Run(PPCContext& ctx,uint32_t result,unsigned calls){
    auto expected=ctx;expected.r[4]=result;
    std::array<uint8_t,8192> saved;std::memcpy(saved.data(),kernel::g_base+player,4096);std::memcpy(saved.data()+4096,kernel::g_base+component,4096);
    CommitToolWheelMouseSelection(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&expected,sizeof(ctx))==0,"only native selection argument changes");
    Check(std::memcmp(saved.data(),kernel::g_base+player,4096)==0&&std::memcmp(saved.data()+4096,kernel::g_base+component,4096)==0,"no guest objects or stack modified");
    Check(consumes==calls,"host release queried only for eligible original owner");
}
void NativeProof(){
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"retained original TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x8231304C,0x397EFFFA},{0x82313050,0x2B0B006E},{0x82313228,0x823133E4},
        {0x823133E4,0x38800000},{0x823133E8,0x807F00F8},{0x823133EC,0x480ADFD5},
        {0x823C13D4,0x897F001C},{0x823C13EC,0x995F001C},{0x823C1474,0x57C4043E},
        {0x823C147C,0x483031FD},{0x823C1490,0x4BFFCA61}
    };
    for(auto [at,wanted]:words){uint8_t b[4]{};f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(b),4);Check(f&&ppc_ld32(b)==wanted,"original release dispatch and close/equip ABI");}
    std::ifstream c("config/native_tool_wheel.toml");const std::string text((std::istreambuf_iterator<char>(c)),{});
    Check(text.find("at = 0x823133EC")!=std::string::npos&&text.find("regs = [\"r3\", \"r4\", \"r30\", \"r31\"]")!=std::string::npos,"one exact callsite with all required registers");
    Check(text.find("on_true")==std::string::npos&&text.find("[symbols]")==std::string::npos,"original native close call is not skipped/replaced");
}
}
int main(){
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base,"reserve isolated guest address space");
    for(auto at:{player,component})Check(VirtualAlloc(kernel::g_base+at,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");
    for(uint32_t selected=1;selected<=4;++selected){auto ctx=Setup(selected);Run(ctx,selected,1);Check(candidate==0,"fresh release consumed once");ctx.r[4]=0;Run(ctx,0,2);}
    auto ctx=Setup(0);Run(ctx,0,1);
    ctx=Setup(5);Run(ctx,0,1);ctx=Setup(UINT32_MAX);Run(ctx,0,1);
    ctx=Setup();allow=false;Run(ctx,0,1); // Focus/pause/physical controller has no eligible host release.
    ctx=Setup();owner=component+4;Run(ctx,0,1);
    ctx=Setup();ctx.r[30]=0x75;Run(ctx,0,0);
    ctx=Setup();ctx.r[4]=3;Run(ctx,3,0); // Never override a native directional selection.
    ctx=Setup();kernel::W8(component+0x1C,0);Run(ctx,0,0);
    ctx=Setup();kernel::W8(component+0x1C,2);Run(ctx,0,0);
    ctx=Setup();kernel::W32(player+0xF8,component+4);Run(ctx,0,0);
    ctx=Setup();kernel::W32(component+4,player+4);Run(ctx,0,0);
    ctx=Setup();ctx.r[3]=0;Run(ctx,0,0);ctx=Setup();ctx.r[31]=0;Run(ctx,0,0);
    ctx=Setup();ctx.r[3]=0x30000;Run(ctx,0,0);ctx=Setup();ctx.r[31]=0x30000;Run(ctx,0,0);
    ctx=Setup();ctx.r[3]=UINT32_MAX-4;Run(ctx,0,0);ctx=Setup();ctx.r[31]=UINT32_MAX-4;Run(ctx,0,0);
    ctx=Setup();ctx.r[31]=player+4096-0x80;Run(ctx,0,0); // Cross-page read rejected before dereference.
    ctx=Setup();ctx.r[3]=component+4096-0x10;Run(ctx,0,0);
    NativeProof();VirtualFree(kernel::g_base,0,MEM_RELEASE);
    std::printf("PASS: %u native tool-wheel release checks\n",checks);
}
