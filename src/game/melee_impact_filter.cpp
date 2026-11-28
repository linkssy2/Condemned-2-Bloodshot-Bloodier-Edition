#include "melee_impact_filter.h"
#include "wall_recoil.h"
#include "cpu/dispatch.h"
#include <array>
#include <atomic>
#include <cmath>
#include <bit>
#include <cstdlib>
#include <cstring>

namespace {
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}

// Only the exact native non-solid pickup / interaction proxy classes are
// transparent to impact FX. Their combat, pickup and activation queries stay native.
bool Transparent(uint32_t object) {
    if(!Range(object,240)||(kernel::R32(object+60)&0x30)!=0x10||
       !(kernel::R16(object+70)&0x400))return false;
    const uint8_t type=kernel::R8(object+16);
    const uint32_t vtable=kernel::R32(object);
    if((type!=1||vtable!=0x820054D0)&&(type!=2||vtable!=0x82005A78))return false;
    const uint16_t id=kernel::R16(object+18);
    if(id==UINT16_MAX||!Range(0x8292BB70,4))return false;
    const uint32_t manager=kernel::R32(0x8292BB70);
    if(!Range(manager,1792))return false;
    const uint32_t first=kernel::R32(manager+1784),last=kernel::R32(manager+1788);
    if(!first||last<first||(last-first)%8||(last-first)/8>65536||id>=(last-first)/8)return false;
    const uint32_t entry=first+uint32_t(id)*8;
    if(!Range(entry,8)||kernel::R32(entry)!=1)return false;
    const uint32_t server=kernel::R32(entry+4);
    if(server==object||!Range(server,240)||kernel::R32(server)!=vtable||
       kernel::R8(server+16)!=type||kernel::R16(server+18)!=id||
       (kernel::R16(server+70)&0x400))return false;
    // Model assets are shared; world-model BSP copies need not share an address.
    if(type==1&&(!kernel::R32(object+236)||kernel::R32(server+236)!=kernel::R32(object+236)))return false;
    const uint32_t metadata=kernel::R32(server+56);
    if(!Range(metadata,16))return false;
    const uint32_t instance=kernel::R32(metadata+12);
    if(!Range(instance,8)||kernel::R32(instance+4)!=server)return false;
    return kernel::R32(instance)==(type==1?0x820354CC:0x82033EE4);
}

thread_local uint32_t active_query=0;
struct Active {
    explicit Active(uint32_t query){active_query=query;}
    ~Active(){active_query=0;}
};
void Filter(PPCContext& ctx,uint8_t*) {
    // Native821B9C9C passes HOBJECT in r3 and query+40 userdata in r4.
    ctx.r[3]=!(active_query&&uint32_t(ctx.r[4])==active_query&&Transparent(uint32_t(ctx.r[3])));
}
struct Scratch {
    uint32_t low=0,frame=0,data=0;
    std::array<uint8_t,0x4050> saved{};
    explicit Scratch(uint32_t sp) {
        if(sp>=0x5000&&Range(sp-0x4050,0x4050)) {
            low=sp-0x4050;frame=(sp-0x400)&~15u;data=frame+0x100;
            std::memcpy(saved.data(),kernel::g_base+low,saved.size());
        }
    }
    ~Scratch(){if(low)std::memcpy(kernel::g_base+low,saved.data(),saved.size());}
};
}

void FilterMeleeImpactQuery(PPCContext& ctx,uint8_t* base) {
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(active_query||!Range(sp,0xF0)||!uint8_t(ctx.r[3]))return;
    const uint32_t query=sp+0xC0,result=sp+0x60,original=kernel::R32(result+28);
    if(kernel::R32(query+24)!=7||kernel::R32(query+28)||!Transparent(original))return;
    PPCContext check=ctx;
    if(!MeleeImpactAttackEligible(check,base,uint32_t(ctx.r[30])))return;
    double length2=0;
    for(unsigned i=0;i<3;++i) {
        const float a=std::bit_cast<float>(kernel::R32(query+i*4));
        const float b=std::bit_cast<float>(kernel::R32(query+12+i*4));
        if(!std::isfinite(a)||!std::isfinite(b))return;
        const double d=double(b)-a;length2+=d*d;
    }
    if(length2<=0||!std::isfinite(length2)||!Range(0x8292787C,4))return;
    const uint32_t world=kernel::R32(0x8292787C);
    if(!Range(world,420)||kernel::R32(world)!=0x820058A8)return;
    Scratch scratch(sp);if(!scratch.frame)return;
    const uint32_t copy=scratch.data,info=copy+0x80;
    std::memcpy(kernel::g_base+copy,kernel::g_base+query,48);
    std::memset(kernel::g_base+info,0,44);
    const uint32_t thunk=dispatch::HostThunk(Filter);if(!thunk)return;
    kernel::W32(copy+28,thunk);kernel::W32(copy+40,copy);
    PPCContext call=ctx;call.r[1]=scratch.frame;kernel::W32(scratch.frame,sp);
    bool hit=false;
    {Active active(copy);hit=uint8_t(kernel::CallGuest(call,0x821B5850,{world,copy,info}))!=0;}
    // A world change or invalid output cannot replace the caller's native result.
    if(kernel::R32(0x8292787C)!=world)return;
    if(hit) {
        const uint32_t object=kernel::R32(info+28);
        if(!Range(object,72)||Transparent(object))return;
        double along=0;
        for(unsigned i=0;i<3;++i) {
            const float a=std::bit_cast<float>(kernel::R32(query+i*4));
            const float b=std::bit_cast<float>(kernel::R32(query+12+i*4));
            const float p=std::bit_cast<float>(kernel::R32(info+i*4));
            if(!std::isfinite(p))return;
            along+=(double(p)-a)*(double(b)-a);
        }
        if(!std::isfinite(along)||along<0||along>length2)return;
        std::memcpy(kernel::g_base+result,kernel::g_base+info,44);
    }
    ctx.r[3]=hit?1:0;
    static const bool trace=diag::Requested("C2_MELEE_TRACE");
    static std::atomic<unsigned> logs{0};
    if(trace&&logs.fetch_add(1)<256)
        LOGR("melee impact filter: ignored=%08X hit=%u object=%08X",original,unsigned(hit),hit?kernel::R32(result+28):0);
}
