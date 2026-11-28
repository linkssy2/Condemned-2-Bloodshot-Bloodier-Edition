// Production scalar upload wrapper; isolated guest pages, no live game access.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "xdk/hle.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace {
constexpr uint32_t parameter=0x10000,descriptor=0x20000,value=0x30000,shader=0x40000,table=0x50000;
constexpr uint32_t pages[]={parameter,descriptor,value,shader,table,0x82970000};
unsigned checks=0,calls=0,logs=0,preference_reads=0;
uint32_t denied_page=0,uploaded=0;
bool enabled=true,throws=false;
PPCContext expected_input,native_output;
void Check(bool ok,const char* what){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,what);std::exit(1);}}
}
namespace mem { bool IsCommitted(uint32_t address){if((address&~4095u)==denied_page)return false;for(auto page:pages)if((address&~4095u)==page)return true;return false;} }
namespace logx { void Write(Level,const char*,...){++logs;} }
namespace condemned2 { bool FilmGrainEnabled(){++preference_reads;return enabled;} }
PPC_FUNC(__imp__sub_821425C0) {
    ++calls;Check(base==kernel::g_base,"original guest base preserved");
    Check(std::memcmp(&ctx,&expected_input,sizeof(ctx))==0,"all original argument/context bits preserved before native call");
    uploaded=kernel::R32(value);
    if(throws)throw std::runtime_error("native test exception");
    std::memset(&ctx,0xCA,sizeof(ctx));native_output=ctx;
}
#ifdef TEST_FILM_GRAIN_BEFORE
PPC_FUNC(sub_821425C0){__imp__sub_821425C0(ctx,base);}
#else
#include "../src/game/film_grain_hooks.cpp"
#endif
namespace {
PPCContext Fixture(uint32_t bits=0x3CA3D70A) {
    for(auto page:pages)std::memset(kernel::g_base+page,0xA7,4096);
    denied_page=0;calls=preference_reads=0;throws=false;
    kernel::W32(parameter,0x8209359C);kernel::W32(parameter+4,descriptor);
    kernel::W32(parameter+12,4);kernel::W32(parameter+20,value);
    kernel::W16(descriptor,5);std::memcpy(kernel::g_base+descriptor+4,"k_fFilmGrain",13);
    kernel::W32(value,bits);kernel::W32(0x829708A0,shader);
    kernel::W32(shader+36,table);kernel::W16(shader+40,3);
    kernel::W32(table+20+4,5);kernel::W32(table+20+12,0x82136460);
    PPCContext ctx;std::memset(&ctx,0x71,sizeof(ctx));ctx.r[3]=parameter;ctx.r[5]=0xA55A0001;return ctx;
}
void Run(PPCContext& ctx,uint32_t wanted,bool matched) {
    expected_input=ctx;
    std::array<std::array<uint8_t,4096>,std::size(pages)> before;
    for(size_t i=0;i<std::size(pages);++i)std::memcpy(before[i].data(),kernel::g_base+pages[i],4096);
    const auto previous_calls=calls,previous_reads=preference_reads;
    sub_821425C0(ctx,kernel::g_base);
    Check(calls==previous_calls+1,"native upload runs exactly once");
    Check(uploaded==wanted,"effective native upload matches requested grain setting");
    Check(std::memcmp(&ctx,&native_output,sizeof(ctx))==0,"all native output/context bits preserved");
    Check(preference_reads==previous_reads+unsigned(matched),"unrelated or unproven parameters avoid host preference lock");
    for(size_t i=0;i<std::size(pages);++i)Check(std::memcmp(before[i].data(),kernel::g_base+pages[i],4096)==0,"all guest parameter, script, descriptor and shader bytes restored exactly");
}
void ExactImage() {
    std::ifstream in("evidence/updated-image.bin",std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in),{}};
    Check(bytes.size()>8&&ppc_ld32(bytes.data())==0x00000082,"own loaded image base is little-endian 82000000");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x820935A0,0x821425C0}, // Material parameter virtual upload.
        {0x821425C4,0x80C3000C},{0x821425C8,0x54AA043E},{0x821425CC,0x80A30014},
        {0x821425D0,0x816B08A0},{0x821425D4,0x812B0024},{0x821425D8,0x806B0030},
        {0x821425DC,0x1D6A0014},{0x821425E8,0x816B000C},{0x821425F0,0x4E800420},
        {0x82136CF0,0x3A8B30D4},{0x820930E8,0x82136460}, // Type-5 normal scalar table.
        {0x82136ECC,0x936B0004},{0x82136EE0,0x914B000C},{0x82136F70,0xB2DF0028},
        {0x8213647C,0xC0050000},{0x821364E8,0x7C0B352E} // Synchronous load/copy, no retained pointer.
    };
    for(auto [address,word]:words){const size_t offset=8ull+address-0x82000000;Check(offset+4<=bytes.size(),"verified address in exact TU");Check(ppc_ld32(bytes.data()+offset)==word,"exact TU parameter upload and immediate scalar-copy instructions");}
    std::ifstream config("config/native_graphics.toml");std::string text{std::istreambuf_iterator<char>(config),{}};
    Check(text.find("NativeMaterialScalarUpload = 0x821425C0")!=std::string::npos,"production config names exact wrapper address");
}
}
int main() {
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t{1}<<32,MEM_RESERVE,PAGE_NOACCESS));
    Check(kernel::g_base!=nullptr,"reserve isolated guest space");
    for(auto page:pages)Check(VirtualAlloc(kernel::g_base+page,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit bounded fixture page");
    enabled=false;auto ctx=Fixture();Run(ctx,0,true);
    for(uint32_t bits:{0u,0x80000000u,0x3CA3D70Au,0x3F000000u,0x7FC12345u,0xFF800000u}) {
        enabled=true;ctx=Fixture(bits);Run(ctx,bits,true);
        enabled=false;ctx=Fixture(bits);Run(ctx,0,true);
    }
    enabled=false;ctx=Fixture();Run(ctx,0,true);
    kernel::W32(value,0x3D4CCCCD);ctx=expected_input;Run(ctx,0,true);
    enabled=true;ctx=expected_input;Run(ctx,0x3D4CCCCD,true);
    Check(kernel::R32(value)==0x3D4CCCCD,"Off does not erase script updates; On immediately uses latest authored value");
    for(const char* name:{"k_fFilmGrain_Scale","k_fBleachBypass","k_fDesaturation","k_fSampleScale","k_fAfterImage","k_fTVStatic","k_ffilmgrain"}) {
        enabled=false;ctx=Fixture();std::strcpy(reinterpret_cast<char*>(kernel::g_base+descriptor+4),name);Run(ctx,0x3CA3D70A,false);
    }
    ctx=Fixture();kernel::W32(parameter,0x820935A0);Run(ctx,0x3CA3D70A,false);
    ctx=Fixture();kernel::W32(parameter+12,16);Run(ctx,0x3CA3D70A,false);
    ctx=Fixture();kernel::W16(descriptor,6);Run(ctx,0x3CA3D70A,false);
    ctx=Fixture();kernel::W32(table+20+4,6);Run(ctx,0x3CA3D70A,false);
    ctx=Fixture();kernel::W32(table+20+12,0x82136670);Run(ctx,0x3CA3D70A,false);
    ctx=Fixture();ctx.r[5]=3;Run(ctx,0x3CA3D70A,false);
    for(uint32_t bad:{0u,3u,0xFFFFfff0u,0x70000u}) {
        ctx=Fixture();ctx.r[3]=bad;Run(ctx,0x3CA3D70A,false);
        ctx=Fixture();kernel::W32(parameter+4,bad);Run(ctx,0x3CA3D70A,false);
        ctx=Fixture();kernel::W32(parameter+20,bad);Run(ctx,0x3CA3D70A,false);
        ctx=Fixture();kernel::W32(0x829708A0,bad);Run(ctx,0x3CA3D70A,false);
        ctx=Fixture();kernel::W32(shader+36,bad);Run(ctx,0x3CA3D70A,false);
    }
    for(auto page:pages){ctx=Fixture();denied_page=page;Run(ctx,0x3CA3D70A,false);}
    ctx=Fixture(0x7FC12345);throws=true;expected_input=ctx;bool caught=false;
    try{sub_821425C0(ctx,kernel::g_base);}catch(const std::runtime_error&){caught=true;}
    Check(caught&&calls==1&&uploaded==0&&kernel::R32(value)==0x7FC12345,"exception also restores exact native payload");
    Check(logs<=16,"runtime evidence is bounded across preference transitions");
    ExactImage();
    VirtualFree(kernel::g_base,0,MEM_RELEASE);kernel::g_base=nullptr;
    std::printf("PASS: %u production film-grain upload, lifetime, context and exact TU checks\n",checks);
}
