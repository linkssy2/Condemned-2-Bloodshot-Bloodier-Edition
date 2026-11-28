#include "thrown_weapon_hooks.h"
#include "corpse_grab_hooks.h"
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <array>
#include <mutex>

namespace {
bool Range(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
float ReadFloat(uint32_t address){return std::bit_cast<float>(kernel::R32(address));}
void WriteFloat(uint32_t address,float value){kernel::W32(address,std::bit_cast<uint32_t>(value));}

bool TraceEnabled() {
    static const bool enabled=diag::Requested("C2_CORPSE_TRACE");
    return enabled;
}
struct AttemptCount {uint32_t projectile=0,kind=0;unsigned count=0;};
std::mutex trace_mutex;
std::array<AttemptCount,32> trace_projectiles{};
unsigned trace_next=0,trace_attempts=0;
bool TraceAttempt(uint32_t projectile,uint32_t kind) {
    if(!TraceEnabled())return false;
    std::lock_guard lock(trace_mutex);
    if(trace_attempts>=128)return false;
    AttemptCount* entry=nullptr;
    for(auto& item:trace_projectiles)if(item.projectile==projectile&&item.kind==kind){entry=&item;break;}
    if(!entry){entry=&trace_projectiles[trace_next++%trace_projectiles.size()];*entry={projectile,kind,0};}
    const unsigned count=++entry->count;
    if(count>4&&count%64)return false;
    ++trace_attempts;return true;
}
struct Attempt {
    uint32_t projectile,kind,sp,table=0,flags=0,filter=0,native_object=0;
    bool native_hit,enabled;
    const char* reason="projectile range";
    float from[3]{},to[3]{},limit=1;
    CorpseSegmentTrace helper;
    Attempt(uint32_t p,uint32_t k,uint32_t s,bool hit):projectile(p),kind(k),sp(s),native_hit(hit),enabled(TraceAttempt(p,k)) {
        if(enabled)LOGR("thrown sweep begin: projectile=%08X query_offset=%X sp=%08X native_hit=%u",p,k,s,unsigned(hit));
    }
    ~Attempt() {
        if(enabled)LOGR("thrown sweep end: projectile=%08X query_offset=%X reason=%s table=%08X flags=%X filter=%08X native_object=%08X limit=%.6f from=(%.3f,%.3f,%.3f) to=(%.3f,%.3f,%.3f) helper=%s worlds=%08X/%08X critical=%u registry=%u eligible=%u invalid_models=%u bodies=%u hits=%u nearest=%.6f candidate=%08X/%08X/%08X",
            projectile,kind,reason,table,flags,filter,native_object,limit,from[0],from[1],from[2],to[0],to[1],to[2],
            helper.reason,helper.client_world,helper.world,helper.critical,helper.registered,helper.eligible,helper.invalid_models,
            helper.bodies,helper.hits,helper.nearest,helper.client,helper.object,helper.body);
    }
};

void Complete(PPCContext& ctx,uint32_t query_offset,uint32_t result_offset) {
    const uint32_t projectile=uint32_t(ctx.r[31]),sp=uint32_t(ctx.r[1]);
    Attempt attempt(projectile,query_offset,sp,uint8_t(ctx.r[3])!=0);
    if(!Range(projectile,0x34))return;
    attempt.reason="projectile class";attempt.table=kernel::R32(projectile);
    if(attempt.table!=0x820327AC)return;
    attempt.reason="query or result range";
    if(sp>UINT32_MAX-query_offset-44||!Range(sp+query_offset,44)||!Range(sp+result_offset,44))return;
    const uint32_t query=sp+query_offset,result=sp+result_offset;
    // These two exact native sweeps use this filter and flags. No other
    // projectile/query gains an exception for non-solid characters.
    attempt.reason="query flags";attempt.flags=kernel::R32(query+24);
    if(attempt.flags!=7)return;
    attempt.reason="query filter";attempt.filter=kernel::R32(query+28);
    if(attempt.filter!=0x824C2FB0)return;
    attempt.reason="invalid segment";
    float from[3],to[3];double direction[3],length2=0;
    for(unsigned i=0;i<3;++i) {
        from[i]=ReadFloat(query+i*4);to[i]=ReadFloat(query+12+i*4);
        attempt.from[i]=from[i];attempt.to[i]=to[i];
        if(!std::isfinite(from[i])||!std::isfinite(to[i]))return;
        direction[i]=double(to[i])-from[i];length2+=direction[i]*direction[i];
    }
    if(!std::isfinite(length2)||length2<=0)return;
    float limit=1;
    const bool native_hit=uint8_t(ctx.r[3])!=0;
    const uint32_t native_object=native_hit?kernel::R32(result+28):0;
    attempt.native_object=native_object;
    if(native_hit) {
        attempt.reason="invalid native contact";
        double along=0;
        for(unsigned i=0;i<3;++i) {
            const float point=ReadFloat(result+i*4);
            if(!std::isfinite(point))return;
            along+=(double(point)-from[i])*direction[i];
        }
        const double fraction=along/length2;
        if(!std::isfinite(fraction)||fraction<0||fraction>1)return;
        limit=float(fraction);
        attempt.limit=limit;
        attempt.reason="native contact at segment start";
        if(limit<=0)return;
    }
    CorpseSegmentHit hit{};
    // Native helper calls use their own private guest frame; never expose their
    // register changes to the original projectile continuation.
    PPCContext probe=ctx;
    attempt.reason="corpse helper rejected";
    if(!TraceThrownCorpse(probe,kernel::R32(projectile+0x30),from,to,limit,hit,attempt.enabled?&attempt.helper:nullptr))return;
    attempt.reason="invalid helper contact";
    if(!hit.object||!std::isfinite(hit.fraction)||hit.fraction<0||hit.fraction>=limit)return;
    double normal2=0,plane=0;
    float point[3];
    for(unsigned i=0;i<3;++i) {
        if(!std::isfinite(hit.normal[i]))return;
        normal2+=double(hit.normal[i])*hit.normal[i];
        point[i]=float(double(from[i])+direction[i]*hit.fraction);
        if(!std::isfinite(point[i]))return;
        plane+=double(point[i])*hit.normal[i];
    }
    if(!std::isfinite(normal2)||std::abs(normal2-1)>0.01||!std::isfinite(plane)||
       !std::isfinite(float(plane)))return;
    attempt.reason="native solver owns this corpse contact";
    if(CorpseWeaponSolverHandlesBody(projectile,CorpseWeaponKind::Thrown,hit.body))return;
    for(unsigned i=0;i<3;++i) {
        WriteFloat(result+i*4,point[i]);WriteFloat(result+12+i*4,hit.normal[i]);
    }
    WriteFloat(result+24,float(plane));kernel::W32(result+28,hit.object);
    kernel::W32(result+32,UINT32_MAX);kernel::W32(result+36,UINT32_MAX);
    kernel::W32(result+40,0);ctx.r[3]=1;
    attempt.reason="accepted";
    static std::atomic<unsigned> logs{0};
    if(TraceEnabled()&&logs.fetch_add(1)<128)
        LOGR("thrown corpse: projectile=%08X client=%08X server=%08X body=%08X native_hit=%u native_object=%08X fraction=%.6f limit=%.6f point=(%.3f,%.3f,%.3f)",
             projectile,hit.client,hit.object,hit.body,unsigned(native_hit),native_object,hit.fraction,limit,point[0],point[1],point[2]);
}
}

// Exact TU0x201, immediately after the original segment query. Its ordinary
// bounce/contact/damage/impulse code consumes this result without replacement.
void CompleteThrownBodySweep(PPCContext& ctx,uint8_t*) {Complete(ctx,0xC0,0x70);}
void CompleteThrownMovementSweep(PPCContext& ctx,uint8_t*) {Complete(ctx,0x100,0x80);}
