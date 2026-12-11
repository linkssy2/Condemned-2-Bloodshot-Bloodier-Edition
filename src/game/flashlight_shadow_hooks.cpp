#include "xdk/hle.h"
#include "common/graphics_settings.h"
#include <atomic>
#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include "gpu/renderer.h"
#include "gpu/spot_shadow.h"

PPC_EXTERN_FUNC(__imp__sub_823DF4A0);
PPC_EXTERN_FUNC(__imp__sub_8237BC60);
PPC_EXTERN_FUNC(__imp__sub_82149B60);
PPC_EXTERN_FUNC(__imp__sub_8213E6C8);
namespace {
bool Range(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
bool Local(uint32_t owner) {
    if((owner&3)||!Range(owner,832)||!Range(0x829343AC,4))return false;
    const uint32_t player=kernel::R32(owner+4),manager=kernel::R32(0x829343AC);
    if(!player||(manager&3)||!Range(manager,620))return false;
    for(uint32_t offset=604;offset<620;offset+=4)
        if(const uint32_t entry=kernel::R32(manager+offset))return entry==player;
    return false;
}
thread_local bool applied=false;
std::atomic<uint32_t> local_flashlight{0};
thread_local uint32_t pending_light=0;
thread_local uint32_t pending_map_light=0;
thread_local uint32_t collected_light=0;
using Models=std::array<uint32_t,3>;
thread_local Models excluded_models{};
thread_local Models map_excluded_models{};
Models FlashlightModels(uint32_t handle) {
    if(!handle||!condemned2::FlashlightShadowsEnabled())return {};
    const uint32_t owner=local_flashlight.load(std::memory_order_relaxed);
    if(!Local(owner))return {};
    const uint32_t record=kernel::R32(owner+816),count=kernel::R32(owner+576);
    if(!record||kernel::R32(owner+272)!=record||!count||count>2)return {};
    bool match=false;
    for(uint32_t i=0;i<count;++i)match|=kernel::R32(owner+352+i*112)==handle;
    if(!match)return {};
    const uint32_t player=kernel::R32(owner+4);
    if(!Range(player,220))return {};
    const uint32_t body=kernel::R32(player+216);
    if(!Range(body,324)||kernel::R32(body+4)!=player)return {};
    Models models{kernel::R32(body+320),0,0};
    const uint32_t inventory=kernel::R32(player+200);
    if(Range(inventory,476)&&kernel::R32(inventory+464)!=UINT32_MAX) {
        const uint32_t weapon=kernel::R32(inventory+472);
        if(Range(weapon,300)&&kernel::R32(weapon+20)==player&&kernel::R32(weapon+24)==inventory) {
            models[1]=kernel::R32(weapon+56);models[2]=kernel::R32(weapon+296);
        }
    }
    for(auto& model:models)if(!Range(model,17)||kernel::R8(model+16)!=1)model=0;
    return models;
}
}
// Prototype gate remains diagnostic-only until live caster/receiver validation passes.
void SelectFlashlightMapLight(PPCContext& ctx,uint8_t*) {
    pending_map_light=collected_light;
    collected_light=0;
    static unsigned reports=0;
    if(diag::Requested("C2_FLASHLIGHT_MAP_PROTOTYPE")&&FlashlightModels(pending_map_light)[0]&&reports++<4)LOGR("flashlight map selected: light=%08X",pending_map_light);
}
PPC_FUNC(sub_8213E6C8) {
    const uint32_t caller=uint32_t(ctx.lr),scene=uint32_t(ctx.r[4]),light=pending_map_light;
    pending_map_light=0;
    const bool route=caller==0x8214AAF0||caller==0x8214B528||caller==0x8214BC34||caller==0x8214DFB4;
    const Models models=FlashlightModels(light);
    static unsigned route_reports=0;
    if(models[0]&&diag::Requested("C2_FLASHLIGHT_MAP_PROTOTYPE")&&route_reports++<8)LOGR("flashlight map route: caller=%08X scene=%08X light=%08X model=%08X mode=%u perspective=%u",caller,scene,light,models[0],uint32_t(ctx.r[5]),Range(scene,321)?kernel::R8(scene+320):255);
    if(!route||!models[0]||!diag::Requested("C2_FLASHLIGHT_MAP_PROTOTYPE")||
       gpu::ActiveRenderer()!=app::Renderer::D3D12||!Range(scene,684)||!Range(light,304)||kernel::R8(scene+320)) {
        __imp__sub_8213E6C8(ctx,base);return;
    }
    auto f=[](uint32_t at){return std::bit_cast<float>(kernel::R32(at));};
    gpu::SpotShadow snapshot;
    for(unsigned i=0;i<4;++i)snapshot.projection[i]=f(scene+352+i*4);
    const uint32_t axes[]={660,648,672};
    bool valid=true;
    for(unsigned i=0;i<3;++i) {
        float length=0;
        for(unsigned j=0;j<3;++j){const float axis=f(scene+axes[i]+j*4);length+=axis*axis;
            snapshot.light[i]+=axis*(f(light+20+j*4)-f(scene+324+j*4));}
        valid&=std::isfinite(length)&&std::abs(length-1)<.01f&&std::isfinite(snapshot.light[i]);
    }
    snapshot.light[3]=1; snapshot.range[0]=f(light+300);snapshot.range[1]=1.25f;snapshot.range[2]=.2f;
    for(float value:snapshot.projection)valid&=std::isfinite(value);
    valid&=snapshot.projection[0]>0&&snapshot.projection[1]>0&&std::isfinite(snapshot.range[0])&&snapshot.range[0]>2&&snapshot.range[0]<100000;
    static unsigned map_reports=0;
    if(map_reports++<4)LOGR("flashlight map: valid=%d caller=%08X scene=%08X light=%08X projection=%g,%g,%g,%g position=%g,%g,%g far=%g",valid,caller,scene,light,snapshot.projection[0],snapshot.projection[1],snapshot.projection[2],snapshot.projection[3],snapshot.light[0],snapshot.light[1],snapshot.light[2],snapshot.range[0]);
    if(!valid){__imp__sub_8213E6C8(ctx,base);return;}
    static std::atomic<uint64_t> serial{0};snapshot.id=++serial;
    const auto previous=gpu::current_spot_shadow;const auto previous_models=map_excluded_models;
    struct Restore {gpu::SpotShadow state;Models models;~Restore(){gpu::current_spot_shadow=state;map_excluded_models=models;}} restore{previous,previous_models};
    gpu::current_spot_shadow=snapshot;map_excluded_models=models;
    gpu::current_spot_shadow.phase=1;PPCContext depth=ctx;
    __imp__sub_8213E6C8(depth,base);
    gpu::current_spot_shadow.phase=2;gpu::current_spot_shadow.exclude=false;
    __imp__sub_8213E6C8(ctx,base);
}
void SelectFlashlightMapModel(PPCContext& ctx,uint8_t*) {
    if(gpu::current_spot_shadow.phase!=1)return;
    const uint32_t record=uint32_t(ctx.r[28]);
    const uint32_t model=Range(record,12)?kernel::R32(record+8):0;
    gpu::current_spot_shadow.exclude=model&&std::find(map_excluded_models.begin(),map_excluded_models.end(),model)!=map_excluded_models.end();
}
// All four native light paths pass r30 to the same shadow-caster collector.
void SelectFlashlightShadowLight(PPCContext& ctx,uint8_t*) {
    pending_light=uint32_t(ctx.r[30]);
    collected_light=pending_light;
}
PPC_FUNC(sub_82149B60) {
    const Models previous=excluded_models;
    excluded_models=FlashlightModels(pending_light);
    pending_light=0;
    struct Restore { Models value; ~Restore(){excluded_models=value;} } restore{previous};
    __imp__sub_82149B60(ctx,base);
}
bool SkipFlashlightSelfShadow(PPCContext& ctx,uint8_t*) {
    const uint32_t model=uint32_t(ctx.r[4]);
    const bool skip=model&&std::find(excluded_models.begin(),excluded_models.end(),model)!=excluded_models.end();
    static thread_local unsigned reports=0;
    if(skip&&reports++<8)LOGR("flashlight shadows: excluded local caster=%08X body=%08X weapon=%08X attachment=%08X",model,excluded_models[0],excluded_models[1],excluded_models[2]);
    return skip;
}
// TU 0x201 PlayerFlashlight update. Its embedded light is +256; +816 is
// the player's ordinary flashlight record saved by 823E07E8. Forensic modes
// temporarily replace +272, so require the two records to match.
PPC_FUNC(sub_823DF4A0) {
    const uint32_t owner=uint32_t(ctx.r[3]);
    __imp__sub_823DF4A0(ctx,base);
    const bool enabled=condemned2::FlashlightShadowsEnabled();
    if(!enabled&&!applied)return;
    if(!Local(owner))return;
    local_flashlight.store(owner,std::memory_order_relaxed);
    const uint32_t record=kernel::R32(owner+816),light=owner+256;
    if(!record||kernel::R32(light+16)!=record){applied=false;return;}
    const uint32_t count=kernel::R32(light+320);
    if(!count||count>2)return;
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(sp<0x2000||!Range(sp-0x2000,0x2000))return;
    PPCContext call=ctx;
    if(!enabled) {
        // Reapply the authored light parameters, including its original LOD.
        call.r[3]=light;
        __imp__sub_8237BC60(call,base);
        applied=false;
    } else {
        if(!Range(0x82932814,4))return;
        const uint32_t client=kernel::R32(0x82932814);
        if(!Range(client,4))return;
        const uint32_t table=kernel::R32(client);
        if(!Range(table,284))return;
        const uint32_t setter=kernel::R32(table+280);
        if((setter&3)||!Range(setter,4))return;
        // Exact native call at8237BD88: light, flags=0, world/object LOD=High.
        // Reapply after the native update so recreation and mode changes cannot
        // leave stale state. No additional lights, passes or network state.
        for(uint32_t i=0;i<count;++i)
            if(const uint32_t handle=kernel::R32(light+96+i*112))
                kernel::CallGuest(call,setter,{client,handle,0,2,2});
        applied=true;
    }
    static thread_local int previous=-1;
    if(previous!=int(enabled)) {
        previous=int(enabled);
        LOGR("flashlight shadows: enabled=%u owner=%08X record=%08X lights=%u",unsigned(enabled),owner,record,count);
    }
}
