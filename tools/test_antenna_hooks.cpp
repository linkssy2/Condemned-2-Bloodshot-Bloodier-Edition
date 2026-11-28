// Own production antenna hooks with bounded guest pages and a host-input seam.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#include "xdk/hle.h"
#include "common/input.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace logx { void Write(Level,const char*,...) {} }
namespace {
constexpr uint32_t antenna=0x10000,player=0x20000,manager=0x30000,input_manager=0x40000;
constexpr uint32_t pages[]={antenna,player,manager,input_manager,0x82934000,0x82936000};
unsigned checks=0,apply_calls=0,resets=0,releases=0;
uint32_t denied_page=0;
bool inject=true,active=false;
condemned2::MouseDelta observed;
PPCContext expected_release;
void Check(bool ok,const char* what){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);std::exit(1);}}
}
namespace mem {
bool IsCommitted(uint32_t address){if((address&~4095u)==denied_page)return false;for(auto page:pages)if((address&~4095u)==page)return true;return false;}
}
namespace condemned2 {
bool ApplyAntennaMouse(bool value,MouseDelta& axes){active=value;if(!value){++resets;return false;}++apply_calls;observed=axes;if(inject){axes={.25f,-.5f};return true;}return false;}
}
PPC_FUNC(__imp__sub_823D3E08) {
    ++releases;Check(base==kernel::g_base,"native release keeps original guest base");
    const auto object=uint32_t(ctx.r[3]);if(object==antenna){kernel::W8(antenna+264,0);kernel::W8(antenna+265,0);}
    std::memset(&ctx,0xAD,sizeof(ctx));expected_release=ctx;
}
#include "../src/game/antenna_hooks.cpp"
namespace {
PPCContext Fixture() {
    Reset();for(auto page:pages)std::memset(kernel::g_base+page,0,4096);
    denied_page=0;apply_calls=resets=releases=0;inject=true;active=false;
    kernel::W32(0x82936328,2);kernel::W32(0x829343AC,manager);kernel::W32(manager+604,player);
    kernel::W32(player+260,input_manager);kernel::W32(input_manager+4,player);kernel::W8(input_manager+60,1);
    kernel::W8(antenna+264,1);
    PPCContext ctx;std::memset(&ctx,0x31,sizeof(ctx));ctx.r[31]=antenna;ctx.r[17]=player;ctx.r[26]=player;ctx.f[30]=.125;ctx.f[31]=-.25;return ctx;
}
void Reject(PPCContext ctx,const char* label) {
    const auto before=ctx;ApplyNativeAntennaMouse(ctx,kernel::g_base);
    Check(!apply_calls&&std::memcmp(&ctx,&before,sizeof(ctx))==0,label);
}
}
int main() {
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t{1}<<32,MEM_RESERVE,PAGE_NOACCESS));
    Check(kernel::g_base!=nullptr,"reserve isolated guest address space");
    for(auto page:pages)Check(VirtualAlloc(kernel::g_base+page,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit only fixture pages");
    auto ctx=Fixture();auto expected=ctx;expected.f[30]=.25;expected.f[31]=-.5;
    ApplyNativeAntennaMouse(ctx,kernel::g_base);
    Check(apply_calls==1&&active&&observed.x==.125f&&observed.y==-.25f,"native f30 X and f31 Y reach host routing once");
    Check(std::memcmp(&ctx,&expected,sizeof(ctx))==0,"injection changes only the two native tuning axes");
    Check(kernel::R8(antenna+264)==1&&kernel::R8(antenna+265)==0,"no native grabbed/release/completion state is changed");
    const auto before=ctx;inject=false;ApplyNativeAntennaMouse(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"native controller or keyboard result remains bit-identical when host declines injection");
    const auto resets_before=resets;ResetNativeAntennaMouse(ctx,kernel::g_base);
    Check(resets==resets_before+1&&!active&&std::memcmp(&ctx,&before,sizeof(ctx))==0,"successful new native Grab resets reused object without context mutation");
    ApplyNativeAntennaMouse(ctx,kernel::g_base);ctx.r[3]=antenna;sub_823D3E08(ctx,kernel::g_base);
    Check(releases==1&&!active&&kernel::R8(antenna+264)==0&&std::memcmp(&ctx,&expected_release,sizeof(ctx))==0,"native release executes once then clears host mode preserving every original output byte");
    ctx=Fixture();kernel::W32(0x82936328,1);Reject(ctx,"frontend cannot tune");
    ctx=Fixture();kernel::W8(0x829363E4,1);Reject(ctx,"loading cannot tune");
    ctx=Fixture();kernel::W8(antenna+264,0);Reject(ctx,"ungrabbed antenna leaves native axes untouched");
    ctx=Fixture();kernel::W8(antenna+265,1);Reject(ctx,"native automatic release phase receives original axes");
    ctx=Fixture();kernel::W32(manager+604,player+4);Reject(ctx,"foreign player cannot acquire local mouse");
    ctx=Fixture();kernel::W32(manager+604,0);kernel::W32(manager+608,player);ApplyNativeAntennaMouse(ctx,kernel::g_base);
    Check(apply_calls==1,"local lookup follows native first nonnull player slot");
    ctx=Fixture();kernel::W8(input_manager+60,0);Reject(ctx,"native disabled input manager is respected");
    ctx=Fixture();kernel::W32(input_manager+4,player+4);Reject(ctx,"input manager must belong to current player");
    for(auto address:{uint32_t(0),uint32_t(3),uint32_t(0xFFFFFFF0),uint32_t(0x70000)}) {
        ctx=Fixture();ctx.r[31]=address;Reject(ctx,"invalid antenna range never reaches native memory or host input");
    }
    for(auto page:pages){ctx=Fixture();denied_page=page;Reject(ctx,"uncommitted scope memory is rejected safely");}
    ctx=Fixture();ApplyNativeAntennaMouse(ctx,kernel::g_base);kernel::W32(manager+604,0);ApplyNativeAntennaMouse(ctx,kernel::g_base);
    Check(!active,"removal of active local player cancels mouse tuning scope");
    std::ifstream file("evidence/updated-image.bin",std::ios::binary);std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    Check(bytes.size()>8,"own loaded image exists for hook-byte verification");
    uint32_t image_base;std::memcpy(&image_base,bytes.data(),4);
    constexpr std::pair<uint32_t,uint32_t> words[]={{0x823D4B90,0x997F0108},{0x823D5744,0x3880007C},{0x823D574C,0x4BF7667D},{0x823D5750,0x3880007B},{0x823D575C,0x4BF7666D},{0x823D5768,0xD3E1005C},{0x823D576C,0xD3C10058},{0x823D3E38,0x9BDF0108},{0x823D3E3C,0x9BDF0109}};
    for(auto [address,word]:words){const size_t offset=8+address-image_base;Check(offset+4<=bytes.size(),"exact hook bytes are within own loaded image");uint32_t found=0;for(int i=0;i<4;++i)found=(found<<8)|uint8_t(bytes[offset+i]);Check(found==word,"own TU hook register/axis/grab/release instruction matches");}
    VirtualFree(kernel::g_base,0,MEM_RELEASE);kernel::g_base=nullptr;
    std::printf("PASS: %u production antenna hook and exact TU checks; isolated guest memory\n",checks);
}
