// Isolated production-hook/native-call fixture. No game process/save access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "xdk/hle.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
unsigned checks=0,commands=0;bool reenter=false,missing=false,bad_class=false,queue_success=true;std::string missing_name,last_log;
constexpr uint32_t stack=0x30000,instance=0x40000,object=0x50000,partner=0x60000,partner_object=0x61000,player=0x70000,command=0x80000,manager=0x90000;
uint32_t current_switch=object,primary_player=player;std::vector<uint32_t> pages;PPCContext nested{};
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
}
namespace mem {bool IsCommitted(uint32_t at){return std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char* format,...){
    va_list args;va_start(args,format);fixture::last_log=va_arg(args,const char*);va_end(args);
}}
#include "../src/game/gate_hooks.cpp"
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t count) {
    using namespace fixture;
    Check(ctx.r[1]<stack&&ctx.r[1]>stack-0x10050,"native calls use preserved private guest stack");
    if(fn==0x824F81E8){Check(count==0,"same native primary-player lookup as cinematic action");return primary_player;}
    if(fn==0x824359A0){
        Check(count==2,"native named object ABI");const std::string name(reinterpret_cast<char*>(g_base+args[0]));
        uint32_t value=0;
        if(name=="Bum_Gate.Switch")value=current_switch;
        else if(name=="M01_GetOutOfTheWay_SA")value=0x51000;
        else if(name=="M01_GetOutOfTheWay_DO")value=0x52000;
        else if(name=="OAlley_Bum")value=partner_object;
        else Check(false,"only exact M01 object names queried");
        if(name==missing_name)value=0;W32(args[1],value);return value?0:61;
    }
    if(fn==0x82435A40){
        Check(count==2,"native class check ABI");
        const uint32_t cls=args[0]==current_switch?0x828FB7C4:args[0]==0x51000?0x828F532C:args[0]==0x52000?0x828F64DC:0x828F4CFC;
        Check(args[1]==cls,"each named object must have its exact authored class");return !bad_class;
    }
    if(fn==0x8244CEB8){Check(count==1&&args[0]==partner_object,"verified actor converted natively");return missing?0:partner;}
    if(fn==0x82505008){
        ++commands;Check(count==5,"native command manager ABI");
        Check(args[0]==manager&&args[2]==player&&args[3]==player&&args[4]==0,"original manager/sender/target/options preserved");
        const std::string text(reinterpret_cast<char*>(g_base+args[1]));
        Check(text==kLateCommand,"exact replacement command dispatched once");
        Check(text.find("PROGRESS")==std::string::npos&&text.find("NumResponses")==std::string::npos,"late Use awards no response score");
        Check(text.find("Gate_02_KF")==std::string::npos&&text.find("Bum_Gate.Open")==std::string::npos,"old keyframers/early partner release do not run alongside action");
        if(reenter){reenter=false;Check(AnimateLateGate(nested,g_base),"reentrant switch skips old command");Check(commands==1,"reentrant dispatch cannot replay animation");}
        current_switch=0; // First original remove command owns once-only lifecycle.
        std::memset(g_base+uint32_t(ctx.r[1])-0x3000,0xCD,0x3000);std::memset(&ctx,0xAB,sizeof(ctx));return queue_success;
    }
    Check(false,"no guessed native entry point");return 0;
}
}
namespace fixture {
PPCContext Setup() {
    for(auto p:pages)std::memset(kernel::g_base+p,0,4096);
    std::memset(kernel::g_base+stack-0x10050,0x5A,0x10050);
    commands=0;missing=bad_class=reenter=false;queue_success=true;missing_name.clear();current_switch=object;primary_player=player;active_switch=0;
    kernel::W32(instance,0x820335FC);kernel::W32(instance+4,object);kernel::W32(partner+4,partner_object);
    kernel::W32(0x8294F74C,manager);
    std::memcpy(kernel::g_base+command,kOldCommand.data(),kOldCommand.size());
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=stack;ctx.r[5]=player;ctx.r[26]=player;ctx.r[27]=command;ctx.r[28]=manager;ctx.r[31]=instance;nested=ctx;return ctx;
}
void Run(PPCContext& ctx,bool expected) {
    const auto before=ctx;std::array<uint8_t,0x10050> bytes;std::memcpy(bytes.data(),kernel::g_base+stack-bytes.size(),bytes.size());
    Check(AnimateLateGate(ctx,kernel::g_base)==expected,"hook selects expected original/coordinated route");
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"caller CPU context preserved");
    Check(std::memcmp(bytes.data(),kernel::g_base+stack-bytes.size(),bytes.size())==0,"private native stack fully restored");
    Check(active_switch==0,"reentrant scope cleared after dispatch");
    Check(commands==unsigned(expected),"only accepted late Use executes new command");
}
void NativeImage() {
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"exact TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x82443EA4,0x816B00BC},{0x82443EB0,0x7C7B1B78},{0x82443EF4,0x838BF74C},
        {0x82443F18,0x7C651B78},{0x82443F1C,0x7F64DB78},{0x82443F20,0x7F83E378},
        {0x82443F24,0x7F46D378},{0x82443F28,0x38E00000},{0x82443F2C,0x480C10DD},{0x82443F30,0x3D608296},
        {0x824581B0,0x89630220},{0x82458C60,0x93DF07B8},{0x8244CC50,0x816307B8},
        {0x8245DACC,0x4809A71D},{0x8245DB2C,0x48052735},{0x8245DB34,0x4BFEF385},
        {0x82505014,0x9421E5E0},{0x82505178,0x4BC0B3A9},{0x825051DC,0x4BE98C65},
        {0x82110600,0x4844C529},{0x82110608,0x939F0014},{0x82110620,0x7D4BE1AE},
        {0x828FB7C4,0x820336D0},{0x828F532C,0x8202CAB4},{0x828F64DC,0x820186C0},{0x828F4CFC,0x8202C4CC},
        {0x820335FC,0x824D70C8},{0x8253CDE4,0x939807B8},{0x8253CDF0,0x939207B8},
        {0x8245AB74,0x997E0220},{0x8253D080,0x93E307B8}
    };
    for(auto [at,wanted]:words){uint8_t bytes[4]{};f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(bytes),4);Check(f&&ppc_ld32(bytes)==wanted,"verified native hook/actor/anchor ABI instruction");}
    std::ifstream config("config/native_gate.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    Check(text.find("at = 0x82443F1C")!=std::string::npos&&text.find("on_true = 0x82443F30")!=std::string::npos,"accepted branch skips entire original call and reaches original epilogue");
}
}
int main() {
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base,"reserve guest address space");
    for(uint32_t p=stack-0x11000;p<stack;p+=4096)pages.push_back(p);
    for(uint32_t p:{instance,object,partner,partner_object,player,command,manager,0x8294F000u})pages.push_back(p);
    for(auto p:pages)Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");
    auto ctx=Setup();Run(ctx,true);
    ctx=Setup();reenter=true;Run(ctx,true);
    ctx=Setup();queue_success=false;Run(ctx,true); // Partial queue must not also run the incompatible original sequence.
    Check(last_log=="command queue failed","native parser failure is reported without claiming animation queued");
    for(const char* name:{"Bum_Gate.Switch","M01_GetOutOfTheWay_SA","M01_GetOutOfTheWay_DO","OAlley_Bum"}){ctx=Setup();missing_name=name;Run(ctx,false);}
    ctx=Setup();current_switch=0x51000;Run(ctx,false);
    ctx=Setup();bad_class=true;Run(ctx,false);
    ctx=Setup();missing=true;Run(ctx,false);
    ctx=Setup();kernel::W8(partner+544,1);Run(ctx,false);
    ctx=Setup();kernel::W32(partner+1976,0xA0000);Run(ctx,false);
    ctx=Setup();kernel::W32(partner+4,0);Run(ctx,false);
    ctx=Setup();primary_player=0;Run(ctx,false);
    ctx=Setup();ctx.r[5]=partner;Run(ctx,false);
    ctx=Setup();ctx.r[26]=partner;Run(ctx,false);
    ctx=Setup();kernel::W8(player+544,1);Run(ctx,false);
    ctx=Setup();kernel::W32(player+1976,0xA0000);Run(ctx,false);
    ctx=Setup();kernel::W32(instance,0);Run(ctx,false);
    ctx=Setup();kernel::W32(instance+4,0);Run(ctx,false);
    ctx=Setup();kernel::W32(0x8294F74C,0);Run(ctx,false);
    ctx=Setup();kernel::W8(command,'X');Run(ctx,false);
    ctx=Setup();kernel::W8(command+uint32_t(kOldCommand.size()),'X');Run(ctx,false);
    ctx=Setup();ctx.r[1]=0x1000;Run(ctx,false);
    // A new loaded world can reuse addresses; there is no persistent once flag.
    ctx=Setup();Run(ctx,true);ctx=Setup();Run(ctx,true);
    NativeImage();VirtualFree(kernel::g_base,0,MEM_RELEASE);std::printf("PASS: %u late-gate native ABI/route checks\n",checks);
}
