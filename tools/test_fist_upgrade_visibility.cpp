#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "xdk/hle.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace { bool visible=true; unsigned checks=0; }
namespace condemned2 { bool FistUpgradesVisible(){return visible;} }
namespace mem { bool IsCommitted(uint32_t a){return a>=0x10000&&a<0x12000;} }
#include "../src/game/fist_upgrade_visibility.cpp"
void Check(bool ok,const char* why){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",why);std::exit(1);}}
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));
    Check(kernel::g_base,"reserve guest space");
    Check(VirtualAlloc(kernel::g_base+0x10000,8192,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit guest fixture");
    for(size_t i=0;i<8192;++i)kernel::g_base[0x10000+i]=uint8_t(i*37);
    auto run=[&](uint32_t address,uint64_t flag,bool hide){
        PPCContext ctx{};
        for(size_t i=0;i<32;++i){ctx.r[i]=0xabcdef0000000000ull+i;ctx.f[i]=i+0.25;}
        ctx.r[6]=address;ctx.r[7]=flag;ctx.lr=0x823ADEB8;
        auto expected=ctx;if(hide)expected.r[7]=1;
        std::array<uint8_t,8192> before;std::memcpy(before.data(),kernel::g_base+0x10000,before.size());
        C2FistUpgradeVisibility(ctx,kernel::g_base);
        Check(!std::memcmp(&ctx,&expected,sizeof(ctx)),"only native hide flag may change; attack registers preserved");
        Check(!std::memcmp(before.data(),kernel::g_base+0x10000,before.size()),"all guest memory unchanged, including upgrade and damage state");
    };
    for(auto name:{"QuarterRoll_Group","Brass_Knuckles_Group","Punch_Knife_Group","Punch_Knife_Group_extra","Other_Group",""}){
        std::strcpy(reinterpret_cast<char*>(kernel::g_base+0x10000),name);
        bool upgrade=std::strcmp(name,"QuarterRoll_Group")==0||std::strcmp(name,"Brass_Knuckles_Group")==0||std::strcmp(name,"Punch_Knife_Group")==0;
        for(bool show:{true,false})for(uint64_t flag:{0ull,1ull,2ull}){
            visible=show;run(0x10000,flag,!show&&flag==0&&upgrade);
        }
    }
    visible=false;
    for(auto address:{0u,0x20000u,0xFFFFFFF0u})run(address,0,false);
    std::memcpy(kernel::g_base+0x11FF0,"Punch_Knife_Group",16);
    run(0x11FF0,0,false); // Terminator on uncommitted page: reject without reading it.
    VirtualFree(kernel::g_base,0,MEM_RELEASE);
    std::printf("PASS: %u cosmetic visibility, guest-state and attack-register preservation checks\n",checks);
}
