#include "dropped_weapon_hooks.h"
#include "corpse_grab_hooks.h"
#include <array>
#include <bit>
#include <cmath>
#include <mutex>

namespace {
constexpr auto kind=CorpseWeaponKind::Dropped;
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
struct Pose {
    uint32_t state=0,body=0,raw=0;
    std::array<uint32_t,7> values{};
};
std::mutex pose_mutex;
std::array<Pose,256> poses{};
bool ReadPose(uint32_t state,Pose& out) {
    if(!IsRegisteredCorpseWeapon(state,kind)||!Range(state,32))return false;
    const uint32_t body=kernel::R32(state+8);
    if(!Range(body,20))return false;
    const uint32_t raw=kernel::R32(body+16);
    if(!Range(raw,352))return false;
    out={state,body,raw};
    // The native accessor 821E7EE0 reads exactly these position/quaternion fields.
    for(unsigned i=0;i<7;++i) {
        out.values[i]=kernel::R32(raw+(i<3?272+i*4:336+(i-3)*4));
        if(!std::isfinite(std::bit_cast<float>(out.values[i])))return false;
    }
    return true;
}
struct Contact {
    uint32_t frame=0,state=0,a=0,b=0,normal=0,ignore=0;
};
thread_local std::array<Contact,8> contacts{};
}

void RegisterDroppedWeaponBody(PPCContext& ctx,uint8_t*) {
    const uint32_t state=uint32_t(ctx.r[31]);
    PPCContext probe=ctx;
    if(!RegisterCorpseWeaponBody(probe,state,kind))return;
    Pose pose;if(!ReadPose(state,pose))return;
    std::lock_guard lock(pose_mutex);
    for(auto& old:poses)if(old.state==state){old=pose;return;}
    for(auto& old:poses)if(old.state&&!IsRegisteredCorpseWeapon(old.state,kind))old={};
    for(auto& old:poses)if(!old.state){old=pose;return;}
}
void ForgetDroppedWeaponBody(PPCContext& ctx,uint8_t*) {
    const uint32_t state=uint32_t(ctx.r[3]);
    ForgetCorpseWeaponBody(state,kind);
    std::lock_guard lock(pose_mutex);
    for(auto& pose:poses)if(pose.state==state)pose={};
}
void BeginDroppedWeaponContact(PPCContext& ctx,uint8_t*) {
    const uint32_t frame=uint32_t(ctx.r[1]);
    for(auto& old:contacts)if(old.frame&&old.frame<=frame)old={};
    const uint32_t state=uint32_t(ctx.r[9]);
    if(!frame||!IsRegisteredCorpseWeapon(state,kind))return;
    const Contact value{frame,state,uint32_t(ctx.r[30]),uint32_t(ctx.r[29]),
                        uint32_t(ctx.r[27]),uint32_t(ctx.r[8])};
    if(!Range(value.normal,12)||!Range(value.ignore,1))return;
    for(auto& slot:contacts)if(!slot.frame){slot=value;return;}
}
void EndDroppedWeaponContact(PPCContext& ctx,uint8_t*) {
    for(auto& slot:contacts)if(slot.frame==uint32_t(ctx.r[1])&&slot.frame) {
        const Contact c=slot;slot={};
        if(!Range(c.normal,12)||!Range(c.ignore,1))return;
        float normal[3];for(unsigned i=0;i<3;++i)normal[i]=std::bit_cast<float>(kernel::R32(c.normal+i*4));
        ObserveCorpseWeaponContact(c.state,kind,c.a,c.b,normal,kernel::R8(c.ignore)!=0);
        return;
    }
}
bool SyncDroppedWeaponPose(PPCContext& ctx,uint8_t*) {
    Pose current;if(!ReadPose(uint32_t(ctx.r[31]),current))return false;
    std::lock_guard lock(pose_mutex);
    for(auto& old:poses)if(old.state==current.state) {
        const bool changed=old.body==current.body&&old.raw==current.raw&&old.values!=current.values;
        old=current;return changed;
    }
    // A weapon created while the feature was off starts observing on re-enable.
    for(auto& old:poses)if(old.state&&!IsRegisteredCorpseWeapon(old.state,kind))old={};
    for(auto& old:poses)if(!old.state){old=current;break;}
    return false;
}
bool KeepDroppedWeaponSupported(PPCContext& ctx,uint8_t*) {
    PPCContext probe=ctx;
    return HasCorpseWeaponSupport(probe,uint32_t(ctx.r[31]),kind);
}
