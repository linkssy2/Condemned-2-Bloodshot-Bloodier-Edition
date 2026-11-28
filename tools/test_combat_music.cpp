// Isolated native-world fixture: no game process, files, or save writes.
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
#include <map>
#include <string>
#include <vector>
#include "xdk/hle.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace fixture {
unsigned checks=0,lookups=0,commands=0,logs=0;
constexpr uint32_t stack=0x30000,manager=0x40000,clock=0x41000,server=0x50000,command_manager=0x60000;
constexpr uint32_t counter=0x70000,audio=0x71000,start=0x72000,completion=0x81000,track=0x82000;
std::vector<uint32_t> pages;
std::map<std::string,uint32_t> objects;
bool queue_ok=true,reenter=false,lookup_error=false;
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void Commit(uint32_t at,uint32_t size=4096){
    for(uint32_t p=at&~4095u;p<at+size;p+=4096)if(std::find(pages.begin(),pages.end(),p)==pages.end()){
        Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixture page");pages.push_back(p);
    }
}
void Text(uint32_t at,std::string_view s){std::memcpy(kernel::g_base+at,s.data(),s.size());kernel::W8(at+uint32_t(s.size()),0);}
}
namespace mem {bool IsCommitted(uint32_t at){return std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char*,...){++fixture::logs;}}
#include "../src/game/combat_music_hooks.cpp"
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t count){
    using namespace fixture;
    Check(ctx.r[1]<stack&&ctx.r[1]>stack-0x10050,"native calls use separate guest frame");
    Check(R32(0x829644F8)==R32(0x82940E00),"command and lookups run in original server context");
    uint32_t result=0;
    if(fn==0x824359A0){
        ++lookups;Check(count==2,"native name lookup ABI");
        const std::string name(reinterpret_cast<char*>(g_base+args[0]));
        const auto it=objects.find(name);const uint32_t obj=it==objects.end()?0:it->second;
        W32(args[1],obj);result=lookup_error?7:obj?0:61;
    }else if(fn==0x82505008){
        ++commands;Check(count==5&&args[0]==command_manager&&args[2]==counter&&args[3]==counter&&args[4]==0,"original EventCounter command-manager sender/target ABI");
        Check(std::string(reinterpret_cast<char*>(g_base+args[1]))==kCompletion,"only original two music completion commands replayed");
        if(reenter)TickCombatMusic(ctx,g_base);
        result=queue_ok;
        if(queue_ok)Text(track+8,"amb_1_scary_1");
    }else Check(false,"only proven lookup/command methods called");
    std::memset(g_base+uint32_t(ctx.r[1])-0x1000,0xCD,0x1000);
    std::memset(&ctx,0xAB,sizeof(ctx));return result;
}
}
namespace fixture {
void Object(std::string_view name,uint32_t instance,uint32_t table){
    const uint32_t obj=instance+0x200,meta=instance+0x300,text=instance+0x400;
    objects[std::string(name)]=obj;kernel::W32(obj+56,meta);kernel::W32(meta+12,instance);kernel::W32(meta+52,text);
    kernel::W32(instance,table);kernel::W32(instance+4,obj);Text(text,name);
}
PPCContext Setup(){
    for(uint32_t p:pages)std::memset(kernel::g_base+p,0,4096);
    std::memset(kernel::g_base+stack-0x10050,0x5A,0x10050);
    state={};active=false;reset_requested=false;objects.clear();lookups=commands=logs=0;queue_ok=true;reenter=lookup_error=false;
    kernel::W32(0x82936328,2);kernel::W32(0x8294C9F8,server);kernel::W32(0x8292BB70,manager);
    kernel::W32(0x82940E00,0x828E39AC);kernel::W32(0x829644F8,0x828E39AC);kernel::W32(0x8294F74C,command_manager);
    kernel::W32(manager+0x414,clock);
    Object("WaveR_Tarman_EC",counter,0x8202DF7C);kernel::W32(counter+0xB0,3);kernel::W32(counter+0x3C,4);kernel::W32(counter+0x34,completion);Text(completion,kCompletion);
    Object("AudioSystem",audio,0x82034A64);kernel::W32(audio+0x18,track);kernel::W32(track,track+8);Text(track+8,"mu_1_tarmanroof_lp");
    Object("WaveR_Tarman_Start_Trig",start,0x82034C74);kernel::W32(start+0x68,1);
    for(unsigned i=0;i<4;++i){const uint32_t tr=0x73000+i*0x1000;Object(kSpawners[i],tr,0x82034C74);kernel::W8(tr+0x6D,1);}
    PPCContext ctx;std::memset(&ctx,0x79,sizeof(ctx));ctx.r[1]=stack;ctx.r[31]=command_manager;return ctx;
}
void Tick(PPCContext& ctx,double seconds){
    const auto bits=std::bit_cast<uint64_t>(seconds);kernel::W32(clock+0x38,uint32_t(bits>>32));kernel::W32(clock+0x3C,uint32_t(bits));
    auto original=ctx;const uint32_t original_count=kernel::R32(counter+0xB0);std::array<uint8_t,0x10050> saved;std::memcpy(saved.data(),kernel::g_base+stack-saved.size(),saved.size());
    TickCombatMusic(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"all caller CPU state preserved");
    Check(std::memcmp(saved.data(),kernel::g_base+stack-saved.size(),saved.size())==0,"all borrowed stack bytes restored");
    Check(kernel::R32(counter+0xB0)==original_count,"counter never advanced to fake a fourth kill");
}
void Wait(PPCContext& ctx,int first=0,int last=10){for(int t=first;t<=last;++t)Tick(ctx,t);}
void NativeImage(){
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"retained TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x821C56F4,0x816BBB70},{0x821C56F8,0x816B0414},{0x821C56FC,0xC82B0038},
        {0x824E0F80,0x9BBF006D},{0x824E117C,0x987C006D},{0x824E2080,0x816B0160},
        {0x8243AEAC,0x7FDF59AE},{0x82477334,0x917B00B0},{0x824773B0,0x7FC3F378},
        {0x824773B4,0x7EE6BB78},{0x824773BC,0x4808DC4D},{0x82505178,0x4BC0B3A9},
        {0x824DFC98,0x93AB0018},{0x824359FC,0x816B0E00},
        {0x821C5F1C,0x81630038},{0x821C5F20,0x806B000C},
        {0x8243D790,0x387D03B4},{0x8243D794,0x480C8F55},
        {0x825066FC,0x4BFFF385},{0x82506704,0x4BFFD595},{0x82506708,0x38600001}};
    for(auto [at,wanted]:words){uint8_t b[4]{};f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(b),4);Check(f&&ppc_ld32(b)==wanted,"native timing/lock/music/command ABI unchanged");}
    std::ifstream config("config/native_combat_music.toml");const std::string text((std::istreambuf_iterator<char>(config)),{});
    Check(text.find("at = 0x82506708")!=std::string::npos&&text.find("regs = [\"r1\", \"r31\"]")!=std::string::npos,"hook runs after native command update with manager and stack");
    Check(text.find("at = 0x8243AEAC")!=std::string::npos&&text.find("regs = [\"r30\"]")!=std::string::npos,"pause store synchronizes actual native pause value");
}
}
int main(){
    using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base,"reserve isolated guest space");
    Commit(stack-0x11000,0x11000);Commit(manager,8192);Commit(server,0xB000);Commit(command_manager);
    Commit(counter,0x7000);Commit(completion,8192);
    for(uint32_t at:{0x82936328u,0x8294C9F8u,0x8292BB70u,0x82940E00u,0x829644F8u,0x8294F74Cu})Commit(at);
    auto ctx=Setup();Wait(ctx,0,7);Check(commands==0,"authored 6.25s respawn grace is preserved");Tick(ctx,8);Check(commands==1,"saved counter3 deadlock replays completion after eight simulation seconds");Wait(ctx,9,20);Check(commands==1,"changed music record prevents duplicate completion");
    ctx=Setup();Tick(ctx,0);const unsigned calls=lookups;for(int i=1;i<100;++i)Tick(ctx,i*.001);Check(lookups==calls,"full lookups throttle to one per simulation second");
    for(auto name:kActors){ctx=Setup();objects[std::string(name)]=0x90000;Wait(ctx);Check(commands==0,"any named roof fighter, including side fighters, prevents completion");objects.erase(std::string(name));Wait(ctx,11,18);Check(commands==0,"new absence starts a full fresh grace");Tick(ctx,19);Check(commands==1,"completion can recover after last fighter removed");}
    for(unsigned i=0;i<4;++i){ctx=Setup();kernel::W8(0x73000+i*0x1000+0x6D,0);Wait(ctx);Check(commands==0,"unlocked respawn trigger blocks repair");}
    ctx=Setup();kernel::W32(start+0x68,0);Wait(ctx);Check(commands==0,"unstarted encounter ignored");
    ctx=Setup();kernel::W8(counter+0xB4,1);Wait(ctx);Check(commands==0,"locked counter ignored");
    for(uint32_t count:{0u,2u,4u}){ctx=Setup();kernel::W32(counter+0xB0,count);Wait(ctx);Check(commands==0,"only exact counter3 deadlock is repaired");}
    ctx=Setup();kernel::W32(counter+0x3C,5);Wait(ctx);Check(commands==0,"modified event threshold ignored");
    ctx=Setup();kernel::W8(completion+5,'X');Wait(ctx);Check(commands==0,"modified authored completion command preserved");
    ctx=Setup();Text(track+8,"other_combat_track");Wait(ctx);Check(commands==0,"later or unrelated music preserved");
    ctx=Setup();kernel::W32(audio,0xDEADBEEF);Wait(ctx);Check(commands==0,"wrong native object class ignored");
    ctx=Setup();objects.erase("WaveR_Tarman_EC");Wait(ctx);Check(commands==0,"other worlds ignored");
    ctx=Setup();objects.erase(std::string(kSpawners[0]));Wait(ctx);Check(commands==0,"missing spawner is not treated as locked");
    ctx=Setup();lookup_error=true;Wait(ctx);Check(commands==0,"lookup errors never count as actor absence");
    ctx=Setup();Wait(ctx,0,5);kernel::W8(server+0xACBC,1);Wait(ctx,6,12);kernel::W8(server+0xACBC,0);Wait(ctx,13,20);Check(commands==0,"pause resets grace even if raw clock advances");Tick(ctx,21);Check(commands==1,"resume receives a full new grace");
    ctx=Setup();Wait(ctx,0,5);kernel::W8(0x829363E4,1);Tick(ctx,6);kernel::W8(0x829363E4,0);Wait(ctx,7,14);Check(commands==0,"loading resets grace");Tick(ctx,15);Check(commands==1,"loaded saved deadlock can recover");
    ctx=Setup();Wait(ctx,0,5);Tick(ctx,100);Wait(ctx,101,107);Check(commands==0,"large clock jump cannot skip pending-spawn grace");Tick(ctx,108);Check(commands==1,"clock jump restarts grace");
    ctx=Setup();Wait(ctx,0,5);Tick(ctx,0);Wait(ctx,1,7);Check(commands==0,"clock rewind resets grace");Tick(ctx,8);Check(commands==1,"rewound world rechecks all conditions");
    ctx=Setup();Wait(ctx,0,5);kernel::W32(0x829644F8,0x1234);Tick(ctx,6);Check(commands==0&&state.manager==0,"client context resets without native calls or global mutation");
    ctx=Setup();Wait(ctx,0,5);ctx.r[30]=1;const auto paused_ctx=ctx;PauseCombatMusic(ctx,kernel::g_base);Check(std::memcmp(&ctx,&paused_ctx,sizeof(ctx))==0,"native pause notification preserves CPU");Wait(ctx,6,13);Check(commands==0,"pause notification resets even when no paused server updates occur");Tick(ctx,14);Check(commands==1,"resume has a fresh grace after pause notification");
    ctx=Setup();ctx.r[31]=0x9999;Wait(ctx);Check(commands==0&&lookups==0,"unrelated command manager fails closed");
    ctx=Setup();for(int i=0;i<100;++i)Tick(ctx,0);Check(commands==0,"paused simulation clock cannot accrue wall time");
    ctx=Setup();queue_ok=false;Wait(ctx,0,8);Check(commands==1,"failed command is observed");Wait(ctx,9,15);Check(commands==1,"failure does not retry every frame");queue_ok=true;Tick(ctx,16);Check(commands==2,"failed queue retains bounded retry ability");
    ctx=Setup();reenter=true;Wait(ctx);Check(commands==1,"recursive native callbacks cannot replay completion");
    ctx=Setup();ctx.r[1]=0x1000;Wait(ctx);Check(commands==0,"invalid borrowed stack fails closed");
    ctx=Setup();Tick(ctx,std::numeric_limits<double>::quiet_NaN());Check(commands==0&&state.manager==0,"nonfinite native time fails closed");
    NativeImage();VirtualFree(kernel::g_base,0,MEM_RELEASE);std::printf("PASS: %u roof music/native lifecycle checks\n",checks);
}
