#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "xdk/hle.h"
#include "gpu/renderer.h"
namespace gpu { app::Renderer ActiveRenderer(){return app::Renderer::D3D12;} }
void MockGeometry(PPCContext&,uint8_t*);
PPC_FUNC(__imp__sub_8213E6C8){MockGeometry(ctx,base);}
namespace kernel { uint8_t* g_base=nullptr; }
namespace {
constexpr uint32_t owner=0x10000,manager=0x20000,client=0x30000,table=0x40000,setter=0x50000;
constexpr uint32_t player=0x70000,body=0x80000,model=0x90000,npc=0xA0000;
constexpr uint32_t inventory=0xB0000,weapon=0xC0000,gun=0xD0000,attachment=0xE0000;
constexpr uint32_t scene=0xF0000,draw_record=0x100000;
constexpr uint32_t pages[]={owner,manager,client,table,setter,0x60000,0x61000,player,body,model,npc,inventory,weapon,gun,attachment,scene,draw_record,0x82934000,0x82932000};
bool enabled=false; unsigned checks=0,original=0,sets=0,restores=0;uint32_t denied=0;
bool expect_skip=false,throw_collect=false;
bool expect_weapon=false;
PPCContext output{};
void Check(bool b,const char* s){++checks;if(!b){std::fprintf(stderr,"FAIL: %s\n",s);std::exit(1);}}
}
namespace mem { bool IsCommitted(uint32_t a){if((a&~4095u)==denied)return false;for(auto p:pages)if((a&~4095u)==p)return true;return false;} }
namespace logx { void Write(Level,const char*,...){} }
namespace condemned2 { bool FlashlightShadowsEnabled(){return enabled;} }
PPC_FUNC(__imp__sub_823DF4A0){++original;ctx.r[3]=0xABC;ctx.f[1]=3.5;output=ctx;}
PPC_FUNC(__imp__sub_8237BC60){++restores;Check(ctx.r[3]==owner+256,"restore original light only");ctx.r[3]=99;}
namespace kernel { uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t n) {
    ++sets;Check(fn==setter&&n==5,"native setter ABI");
    Check(args[0]==client&&args[1]==0x1234&&args[2]==0&&args[3]==2&&args[4]==2,"same light, High world/object shadows");
    ctx.r[3]=123;ctx.f[1]=99;return 0;
} }
void MockCollect(PPCContext&,uint8_t*);
PPC_FUNC(__imp__sub_82149B60){MockCollect(ctx,base);}
#include "../src/game/flashlight_shadow_hooks.cpp"
unsigned geometry_calls=0,depth_calls=0,receiver_calls=0;bool throw_geometry=false;
void MockGeometry(PPCContext& ctx,uint8_t* base){
    ++geometry_calls;
    if(gpu::current_spot_shadow.phase==1){
        ++depth_calls;
        Check(gpu::current_spot_shadow.id!=0,"map has submission ID");
        ctx.r[28]=draw_record;
        for(auto caster:{model,gun,attachment,npc}){
            kernel::W32(draw_record+8,caster);SelectFlashlightMapModel(ctx,base);
            Check(gpu::current_spot_shadow.exclude==(caster!=npc),"depth replay excludes only local body and held weapon");
        }
        ctx.r[4]=0;ctx.r[3]=123;
        if(throw_geometry)throw 1;
    }else if(gpu::current_spot_shadow.phase==2){
        ++receiver_calls;
        Check(ctx.r[4]==scene,"receiver starts from untouched native context");
        Check(!gpu::current_spot_shadow.exclude,"receiver exclusion cleared");
        ctx.r[3]=456;
    }
}
void MockCollect(PPCContext& ctx,uint8_t* base){
    ctx.r[4]=model;Check(SkipFlashlightSelfShadow(ctx,base)==expect_skip,"only own flashlight excludes body");
    ctx.r[4]=npc;Check(!SkipFlashlightSelfShadow(ctx,base),"NPC caster preserved");
    ctx.r[4]=gun;Check(SkipFlashlightSelfShadow(ctx,base)==expect_weapon,"equipped gun only excluded for own flashlight");
    ctx.r[4]=attachment;Check(SkipFlashlightSelfShadow(ctx,base)==expect_weapon,"equipped attachment excluded for own flashlight");
    Check(ctx.r[8]==2&&ctx.r[9]==2,"world and object shadow LOD unchanged");
    if(throw_collect)throw 1;
    ctx.r[3]=1;
}
void Collect(uint32_t light){
    PPCContext ctx{};ctx.r[30]=light;ctx.r[8]=ctx.r[9]=2;
    SelectFlashlightShadowLight(ctx,kernel::g_base);
    try{sub_82149B60(ctx,kernel::g_base);}catch(int){Check(throw_collect,"expected exception");}
    Check(excluded_models==Models{}&&!pending_light,"caster scope cleared after native collection");
    ctx.r[4]=model;Check(!SkipFlashlightSelfShadow(ctx,kernel::g_base),"other passes preserve body shadow");
}
void Run(){PPCContext ctx{};ctx.r[3]=owner;ctx.r[1]=0x62000;auto before=original;sub_823DF4A0(ctx,kernel::g_base);Check(original==before+1,"native update exactly once");Check(!std::memcmp(&ctx,&output,sizeof(ctx)),"native returned CPU context preserved");}
int main(){
    _putenv_s("C2_DIAGNOSTICS","1");_putenv_s("C2_FLASHLIGHT_MAP_PROTOTYPE","1");
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base,"reserve");
    for(auto p:pages)Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit");
    kernel::W32(owner+4,0x7654);kernel::W32(0x829343AC,manager);kernel::W32(manager+604,0x7654);
    kernel::W32(owner+816,0x555);kernel::W32(owner+272,0x555);kernel::W32(owner+576,1);kernel::W32(owner+352,0x1234);
    kernel::W32(0x82932814,client);kernel::W32(client,table);kernel::W32(table+280,setter);
    Run();Check(!sets&&!restores,"Off default does not touch light");
    enabled=true;Run();Check(sets==1,"On dispatches native shadow setter");
    Run();Check(sets==2,"reapplies after native light recreation/update");
    enabled=false;Run();Check(restores==1,"Off restores authored properties");Run();Check(restores==1,"Off has no recurring work");
    enabled=true;kernel::W32(owner+272,0x556);Run();Check(sets==2,"forensic override excluded");kernel::W32(owner+272,0x555);
    kernel::W32(manager+604,0x888);Run();Check(sets==2,"remote player excluded");kernel::W32(manager+604,0x7654);
    kernel::W32(owner+576,3);Run();Check(sets==2,"invalid count rejected");kernel::W32(owner+576,1);
    for(auto p:pages){if(p>=player&&p<=draw_record)continue;denied=p;Run();}Check(sets==2,"uncommitted structures and stack rejected");denied=0;
    kernel::W32(owner+4,player);kernel::W32(manager+604,player);kernel::W32(player+216,body);
    kernel::W32(body+4,player);kernel::W32(body+320,model);kernel::W8(model+16,1);
    enabled=true;Run();expect_skip=true;Collect(0x1234);
    throw_collect=true;Collect(0x1234);throw_collect=false;
    expect_skip=false;Collect(0x9999);
    enabled=false;Collect(0x1234);enabled=true;
    kernel::W32(owner+272,0x556);Collect(0x1234);kernel::W32(owner+272,0x555);
    kernel::W32(body+4,npc);Collect(0x1234);kernel::W32(body+4,player);
    kernel::W32(manager+604,npc);Collect(0x1234);kernel::W32(manager+604,player);
    kernel::W32(owner+576,3);Collect(0x1234);kernel::W32(owner+576,1);
    denied=body;Collect(0x1234);denied=0;
    kernel::W32(player+200,inventory);kernel::W32(inventory+472,weapon);
    kernel::W32(weapon+20,player);kernel::W32(weapon+24,inventory);
    kernel::W32(weapon+56,gun);kernel::W32(weapon+296,attachment);
    kernel::W8(gun+16,1);kernel::W8(attachment+16,1);
    expect_skip=expect_weapon=true;Collect(0x1234);
    expect_weapon=false;kernel::W32(inventory+464,UINT32_MAX);Collect(0x1234);
    kernel::W32(inventory+464,0);kernel::W32(weapon+20,npc);Collect(0x1234);
    kernel::W32(weapon+20,player);kernel::W32(owner+352,npc);
    auto wf=[](uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));};
    wf(scene+352,1);wf(scene+356,1);wf(scene+660,1);wf(scene+652,1);wf(scene+680,1);wf(npc+300,500);
    _putenv_s("C2_DIAGNOSTICS","1");_putenv_s("C2_FLASHLIGHT_MAP_PROTOTYPE","1");
    auto replay=[&](uint32_t caller){
        PPCContext ctx{};ctx.lr=caller;ctx.r[4]=scene;ctx.r[30]=npc;ctx.r[5]=4;
        SelectFlashlightShadowLight(ctx,kernel::g_base);pending_light=0;
        ctx.r[30]=0;SelectFlashlightMapLight(ctx,kernel::g_base);
        try{sub_8213E6C8(ctx,kernel::g_base);}catch(int){Check(throw_geometry,"expected geometry exception");}
        Check(!pending_map_light&&!gpu::current_spot_shadow.id&&map_excluded_models==Models{},"map state restored after submission");
        return ctx.r[3];
    };
    for(auto caller:{0x8214AAF0u,0x8214B528u,0x8214BC34u,0x8214DFB4u})Check(replay(caller)==456,"all native flashlight routes replay then return native result");
    Check(depth_calls==4&&receiver_calls==4,"each map has exactly one depth and receiver replay");
    auto calls=geometry_calls;enabled=false;replay(0x8214B528);enabled=true;
    Check(geometry_calls==calls+1&&depth_calls==4,"Off uses native queue once");
    wf(npc+300,0);calls=geometry_calls;replay(0x8214B528);wf(npc+300,500);
    Check(geometry_calls==calls+1&&depth_calls==4,"invalid map range retains native queue");
    throw_geometry=true;replay(0x8214B528);throw_geometry=false;
    Check(depth_calls==5&&receiver_calls==4,"failed replay restores scope");
    VirtualFree(kernel::g_base,0,MEM_RELEASE);std::printf("PASS: %u flashlight isolation, restore and ABI checks\n",checks);
}
