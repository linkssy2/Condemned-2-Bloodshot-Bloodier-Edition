// Isolated production hook and native ABI fixture. No game process/save access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "xdk/hle.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace fixture {
unsigned checks=0,calls=0,lookups=0,class_checks=0;
constexpr uint32_t stack=0x30000,name=0x40000,object=0x50000;
std::vector<uint32_t> pages;
std::string expected_name;
uint32_t lookup_status=0,lookup_object=object;bool right_class=true;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
}
namespace mem {bool IsCommitted(uint32_t at){return std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char*,...) {}}
#include "../src/game/emitter_sound_hooks.cpp"
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t count) {
    using namespace fixture;++calls;
    Check(ctx.r[1]<stack&&ctx.r[1]>stack-0x10050,"native helper uses separate preserved guest frame");
    Check(count==2,"native lookup/class-check argument count");
    uint32_t result=0;
    if(fn==0x824359A0){
        ++lookups;Check(std::string(reinterpret_cast<char*>(g_base+args[0]))==expected_name,"only exact mapped actual speaker is queried");
        W32(args[1],lookup_object);result=lookup_status;
    } else if(fn==0x82435A40){
        ++class_checks;Check(args[0]==lookup_object&&args[1]==0x828FB4CC,"target must be native SoundFX class, not RTTI or unrelated Speaker class");
        result=right_class;
    } else Check(false,"only proven native methods called");
    std::memset(g_base+uint32_t(ctx.r[1])-0x1000,0xCD,0x1000);
    std::memset(&ctx,0xAB,sizeof(ctx));return result;
}
}
namespace fixture {
PPCContext Setup(unsigned alias=0) {
    for(auto p:pages)std::memset(kernel::g_base+p,0,4096);
    std::memset(kernel::g_base+stack-0x10050,0x5A,0x10050);
    calls=lookups=class_checks=0;lookup_status=0;lookup_object=object;right_class=true;
    std::memcpy(kernel::g_base+name,kAliases[alias].missing.data(),kAliases[alias].missing.size());
    expected_name=kAliases[alias].actual;
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=stack;ctx.r[3]=0;ctx.r[24]=name;return ctx;
}
void Run(PPCContext& ctx,bool accepted,unsigned expected_calls) {
    auto expected=ctx;if(accepted)expected.r[3]=lookup_object;
    std::array<uint8_t,0x10050> saved;std::memcpy(saved.data(),kernel::g_base+stack-saved.size(),saved.size());
    std::array<uint8_t,4096> name_saved;std::memcpy(name_saved.data(),kernel::g_base+name,name_saved.size());
    Check(ResolveEmitterSoundAlias(ctx,kernel::g_base)==accepted,"only missing, mapped SoundFX targets are substituted");
    Check(std::memcmp(&ctx,&expected,sizeof(ctx))==0,"only accepted recipient r3 changes; all other CPU state preserved");
    Check(std::memcmp(saved.data(),kernel::g_base+stack-saved.size(),saved.size())==0,"borrowed native stack restored on success/failure");
    Check(std::memcmp(name_saved.data(),kernel::g_base+name,name_saved.size())==0,"original authored name and asset buffers unchanged");
    Check(calls==expected_calls,"unrelated/valid original lookup requires no extra native calls");
}
void NativeImage() {
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"retained exact TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        // MSG registration -> handler -> actual recipient resolver.
        {0x828FDA70,0x82037DE4},{0x82037DE4,0x4D534700},
        {0x828906C0,0x3BEBDA70},{0x82890704,0x3927F1C8},{0x82890708,0x913F0018},
        {0x824FF1D0,0x38A00000},{0x824FF1D4,0x4BFFF904},
        {0x824FED3C,0x7FE4FB78},{0x824FED48,0x4BFFBF39},
        {0x824FAC8C,0x7C982378},{0x824FAC90,0x7CBE2B78},
        // Original name resolution occurs before hook; native capacity/append remains.
        {0x824FAF98,0x7F04C378},{0x824FAFA4,0x816B01B8},{0x824FAFAC,0x4E800421},
        {0x824FAFB0,0x2B030000},{0x824FAFB4,0x419A002C},{0x824FAFB8,0x817E0008},
        {0x824FAFC4,0x4098001C},{0x824FAFD0,0x7C6B512E},{0x824FAFDC,0x917E0008},
        {0x824FED60,0x7C7E582E},{0x824FED88,0x4BFFFA19},
        // Original singular lookup and actual SoundFX class definition/stop path.
        {0x82435A08,0x816A01B8},{0x828FB4CC,0x820333F8},
        {0x824D58EC,0x817F0014}
    };
    for(auto [at,wanted]:words){uint8_t bytes[4]{};f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(bytes),4);if(!f||ppc_ld32(bytes)!=wanted)std::fprintf(stderr,"native word %08X actual=%08X expected=%08X\n",at,ppc_ld32(bytes),wanted);Check(f&&ppc_ld32(bytes)==wanted,"native MSG registration/lookup/append/class ABI instruction");}
    std::ifstream config("config/native_emitter_sound.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    Check(text.find("at = 0x824FAFB0")!=std::string::npos&&text.find("on_true = 0x824FAFB8")!=std::string::npos,"accepted fallback resumes native recipient append");
    Check(text.find("regs = [\"r1\", \"r3\", \"r24\"]")!=std::string::npos,"hook supplies exact proven registers");
    Check(text.find("824359B4")==std::string::npos,"unused standalone resolver is not hooked");
}
}
int main(){
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base,"reserve isolated guest space");
    for(uint32_t p=stack-0x11000;p<stack;p+=4096)pages.push_back(p);pages.push_back(name);
    for(auto p:pages)Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");
    for(unsigned i=0;i<3;++i){auto ctx=Setup(i);Run(ctx,true,2);Check(lookups==1&&class_checks==1,"one verified native fallback per missing alias");}
    auto ctx=Setup();ctx.r[3]=0x98765432;Run(ctx,false,0);
    ctx=Setup();kernel::W8(name,'X');Run(ctx,false,0);
    ctx=Setup();kernel::W8(name+uint32_t(kAliases[0].missing.size()),'X');Run(ctx,false,0);
    ctx=Setup();kernel::W8(name+12,'3');Run(ctx,false,0); // Other prefab not included.
    ctx=Setup();ctx.r[24]=0;Run(ctx,false,0);
    ctx=Setup();ctx.r[24]=0x60000;Run(ctx,false,0);
    ctx=Setup();ctx.r[24]=UINT32_MAX-4;Run(ctx,false,0);
    ctx=Setup();ctx.r[1]=0x1000;Run(ctx,false,0);
    ctx=Setup();ctx.r[1]=0x90000;Run(ctx,false,0);
    ctx=Setup();lookup_status=61;lookup_object=0;Run(ctx,false,1);
    ctx=Setup();lookup_status=61;Run(ctx,false,1);
    ctx=Setup();lookup_object=0;Run(ctx,false,1);
    ctx=Setup();right_class=false;Run(ctx,false,2);
    // No cached pointers or persistent once flag: native world reload may reuse names.
    ctx=Setup();lookup_object=0x60000;Run(ctx,true,2);
    NativeImage();VirtualFree(kernel::g_base,0,MEM_RELEASE);
    std::printf("PASS: %u emitter target/native MSG ABI checks\n",checks);
}
