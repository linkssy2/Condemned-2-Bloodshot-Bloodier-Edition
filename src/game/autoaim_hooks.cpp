#include "xdk/hle.h"
#include "common/input.h"
#include <array>
#include <atomic>
#include <cstdlib>

namespace {
void TraceMelee(unsigned site,const char* name,bool enabled,double native,double effective,double neutral) {
    static const bool trace=diag::Requested("C2_INPUT_TRACE");
    if(!trace)return;
    static std::array<std::atomic<int>,5> previous{{-1,-1,-1,-1,-1}};
    static std::array<std::atomic<unsigned>,5> logs{};
    const int state=int(enabled)*2+int(native!=neutral);
    if(previous[site].exchange(state)!=state&&logs[site].fetch_add(1)<16)
        LOGR("auto aim melee: %s requested=%u native=%.6f effective=%.6f",name,unsigned(enabled),native,effective);
}
void SoftLock(PPCContext& ctx,unsigned site,const char* name,double neutral) {
    const bool enabled=condemned2::AutoAimEnabled();
    const double native=ctx.f[1];
    if(!enabled)ctx.f[1]=neutral;
    TraceMelee(site,name,enabled,native,ctx.f[1],neutral);
}
}

// Exact TU 0x201: the normal weapon basis is complete before 823B613C.
// f26 is AimAssistMaxPercent (or GrenadeAimAssistMaxPercent); f29 is the
// native zero. Equality takes the existing no-correction path at 823B63DC.
void ApplyAutoAimSetting(PPCContext& ctx,uint8_t*) {
    const bool enabled=condemned2::AutoAimEnabled();
    const double native=ctx.f[26];
    if(!enabled)ctx.f[26]=ctx.f[29];

    static std::atomic<int> previous{-1};
    static std::atomic<unsigned> logs{0};
    if(previous.exchange(int(enabled))!=int(enabled)&&logs.fetch_add(1)<16)
        LOGR("auto aim: requested=%u native_max=%.6f effective_max=%.6f",unsigned(enabled),native,ctx.f[26]);
}

// This private boolean gates only the ordinary melee camera's target-facing
// quaternion update. Its native early exit leaves attacks and target state intact.
void ApplyMeleeFocusSetting(PPCContext& ctx,uint8_t*) {
    const bool enabled=condemned2::AutoAimEnabled();
    const uint64_t native=ctx.r[11];
    if(!enabled)ctx.r[11]=0;
    TraceMelee(0,"camera focus",enabled,double(native),double(ctx.r[11]),0);
}

// Native no-assistance values: identity for input/strafe scaling, zero for
// automatic circle-strafe yaw. Change only the current database read result.
void ApplySoftLockPitchSetting(PPCContext& ctx,uint8_t*) {SoftLock(ctx,1,"pitch damping",1);}
void ApplySoftLockYawSetting(PPCContext& ctx,uint8_t*) {SoftLock(ctx,2,"yaw damping",1);}
void ApplyCircleStrafeSetting(PPCContext& ctx,uint8_t*) {SoftLock(ctx,3,"circle yaw",0);}
void ApplyStrafingSoftLockSetting(PPCContext& ctx,uint8_t*) {SoftLock(ctx,4,"strafe damping",1);}
