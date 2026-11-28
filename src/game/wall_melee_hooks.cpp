#include "wall_melee_hooks.h"
#include "wall_surface.h"
#include "wall_recoil.h"
#include "melee_trace.h"
#include "melee_impact_filter.h"
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>

namespace {
bool Range(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||!size||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
float F(uint32_t at){return std::bit_cast<float>(kernel::R32(at));}
void F(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}

// The primary world spans the native spatial root. Read its intrusive list,
// using the same link-to-object offset as821BB01C; never invent an HOBJECT.
uint32_t MainWorld(uint32_t world) {
    if(!Range(0x8292787C,4)||kernel::R32(0x8292787C)!=world||
       !Range(world,420)||kernel::R32(world)!=0x820058A8)return 0;
    const uint32_t root=kernel::R32(world+416);
    if(!Range(root,24))return 0;
    uint32_t previous=root,link=kernel::R32(root+4);
    for(unsigned count=0;link!=root&&count<1024;++count) {
        if(link<196||!Range(link,8)||kernel::R32(link)!=previous)return 0;
        const uint32_t object=link-196;
        if(!Range(object,220))return 0;
        if(kernel::R32(object)==0x82005A78&&kernel::R8(object+16)==2&&
           kernel::R32(object+52)==0x8292C1C4) {
            const uint32_t resource=kernel::R32(object+216);
            // Exact native GetWorldModelType82206550 returns86 for this bit.
            if(Range(resource,4)&&kernel::R16(resource)==0&&(kernel::R16(resource+2)&1))return object;
        }
        previous=link;link=kernel::R32(link+4);
    }
    return 0;
}

struct Pending {
    uint32_t sp=0,body=0,world=0,object=0,surface=0;
    std::array<uint32_t,11> result{};
};
thread_local std::array<Pending,8> pending{};
thread_local unsigned depth=0;
// PPC stacks grow down. Drop this frame and abandoned deeper frames, retaining
// an outer invocation when a native resolver recursively enters another one.
void Drop(uint32_t sp){while(depth&&pending[depth-1].sp<=sp)--depth;}

void Complete(PPCContext& ctx,uint8_t* base) {
    const uint32_t sp=uint32_t(ctx.r[1]),body=uint32_t(ctx.r[30]);
    Drop(sp);
    if(depth==pending.size()||!Range(sp,0xF0)||!body)return;
    const uint32_t query=sp+0xC0,result=sp+0x60;
    if(kernel::R32(query+24)!=7||kernel::R32(query+28)!=0)return;
    PPCContext check=ctx;
    if(!WallRecoilAttackEligible(check,base,body))return;
    float from[3],to[3];double direction[3],length2=0;
    for(unsigned i=0;i<3;++i) {
        from[i]=F(query+i*4);to[i]=F(query+12+i*4);
        if(!std::isfinite(from[i])||!std::isfinite(to[i]))return;
        direction[i]=double(to[i])-from[i];length2+=direction[i]*direction[i];
    }
    if(!std::isfinite(length2)||length2<=0)return;
    const bool native_hit=uint8_t(ctx.r[3])!=0;
    const uint32_t native_object=native_hit?kernel::R32(result+28):0;
    float limit=1;
    if(native_hit) {
        double along=0;
        for(unsigned i=0;i<3;++i) {
            const float value=F(result+i*4);if(!std::isfinite(value))return;
            along+=(double(value)-from[i])*direction[i];
        }
        const double fraction=along/length2;
        if(!std::isfinite(fraction)||fraction<=0||fraction>1)return;
        limit=float(fraction);
    }
    WallSurfaceHit hit{};
    if(!TraceWallSurface(from,to,limit,hit)||!hit.surface||hit.surface>255||
       !std::isfinite(hit.fraction)||hit.fraction<=0||hit.fraction>=limit)return;
    const uint32_t object=MainWorld(hit.world_owner);if(!object)return;
    double normal2=0,plane=0;float point[3];
    for(unsigned i=0;i<3;++i) {
        if(!std::isfinite(hit.normal[i]))return;
        normal2+=double(hit.normal[i])*hit.normal[i];
        point[i]=float(double(from[i])+direction[i]*hit.fraction);
        plane+=double(point[i])*hit.normal[i];
        if(!std::isfinite(point[i]))return;
    }
    if(!std::isfinite(normal2)||std::abs(normal2-1)>0.01||!std::isfinite(float(plane)))return;
    for(unsigned i=0;i<3;++i){F(result+i*4,point[i]);F(result+12+i*4,hit.normal[i]);}
    F(result+24,float(plane));kernel::W32(result+28,object);
    kernel::W32(result+32,UINT32_MAX);kernel::W32(result+36,UINT32_MAX);kernel::W32(result+40,0);
    auto& scope=pending[depth++];scope={sp,body,hit.world_owner,object,hit.surface};
    for(unsigned i=0;i<11;++i)scope.result[i]=kernel::R32(result+i*4);
    ctx.r[3]=1;
    static const bool trace=diag::Requested("C2_MELEE_TRACE");
    static std::atomic<unsigned> logs{0};
    if(trace&&logs.fetch_add(1)<256)
        LOGR("wall melee: body=%08X native_hit=%u native_object=%08X world=%08X section=%u triangle=%u material=%08X surface=%u fraction=%.6f limit=%.6f point=(%.3f,%.3f,%.3f)",
             body,unsigned(native_hit),native_object,object,hit.section,hit.triangle,hit.material,hit.surface,hit.fraction,limit,point[0],point[1],point[2]);
}
}

void CompleteWallMeleeQuery(PPCContext& ctx,uint8_t* base) {
    TraceMeleeImpactQuery(ctx,base); // Preserve the original collision evidence.
    FilterMeleeImpactQuery(ctx,base);
    Complete(ctx,base);
}
void CompleteWallMeleeSurface(PPCContext& ctx,uint8_t* base) {
    TraceMeleeImpactSurface(ctx,base);
    const uint32_t sp=uint32_t(ctx.r[1]),body=uint32_t(ctx.r[30]);
    if(!depth||pending[depth-1].sp!=sp) {
        // Native world/prop geometry has a real surface already. Ray-only
        // interaction proxies and character models cannot request withdrawal.
        if(!Range(sp,0x8C))return;
        const uint32_t object=kernel::R32(sp+0x7C);
        if(Range(object,72)&&kernel::R32(object)==0x82005A78&&
           kernel::R8(object+16)==2&&(kernel::R32(object+60)&0x20)) {
            // These shipped dumpster brushes use the default surface despite
            // enclosing the visible metal mesh. Correct only its material;
            // the original point, normal, HPOLY and nearest object stay native.
            if(uint32_t(ctx.r[3])==0&&kernel::R32(sp+0x84)==0&&Range(object,220)&&
               Range(0x8292787C,4)&&MainWorld(kernel::R32(0x8292787C))==object) {
                PPCContext eligibility=ctx;uint32_t surface=0;
                if(MeleeImpactAttackEligible(eligibility,base,body)&&
                   ResolveDumpsterSurface(kernel::R32(0x8292787C),kernel::R32(object+216),kernel::R32(sp+0x80),surface)) {
                    ctx.r[3]=surface;
                    static const bool trace=diag::Requested("C2_MELEE_TRACE");
                    static std::atomic<unsigned> logs{0};
                    if(trace&&logs.fetch_add(1)<64)
                        LOGR("wall melee: native dumpster polygon=%08X material surface=%u (collision unchanged)",kernel::R32(sp+0x80),surface);
                }
            }
            PPCContext recoil=ctx;TryWallRecoil(recoil,base,body);
        }
        return;
    }
    const Pending scope=pending[--depth];
    if(scope.body!=body||!Range(sp,0x8C)||MainWorld(scope.world)!=scope.object)return;
    for(unsigned i=0;i<11;++i)if(kernel::R32(sp+0x60+i*4)!=scope.result[i])return;
    // Native826B68C0 cannot resolve a render-only triangle's invalid HPOLY.
    // Supply its actual material SurfaceFlags only for this validated result.
    ctx.r[3]=scope.surface;
    PPCContext recoil=ctx;TryWallRecoil(recoil,base,body);
}
void EndWallMeleeImpact(PPCContext& ctx,uint8_t*) {
    Drop(uint32_t(ctx.r[1]));EndWallRecoilImpact(ctx);
}
