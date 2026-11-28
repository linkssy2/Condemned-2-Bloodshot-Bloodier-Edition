#include "thrown_weapon_hooks.h"
#include "corpse_grab_hooks.h"
#include <bit>
#include <cmath>

namespace {
bool Readable(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
}

// 824C5EF0 has stored the body's completed native collision notifier at+448.
// The registry checks the exact CThrownWeapon/body/notifier/world identities.
void RegisterThrownCorpseContact(PPCContext& ctx,uint8_t*) {
    PPCContext probe=ctx;
    RegisterCorpseWeaponBody(probe,uint32_t(ctx.r[31]),CorpseWeaponKind::Thrown);
}

// Forget before the native body is detached/released, including replacement.
void ForgetThrownCorpseContact(PPCContext& ctx,uint8_t*) {
    ForgetCorpseWeaponBody(uint32_t(ctx.r[3]),CorpseWeaponKind::Thrown);
}

// End of the game's existing physics notifier, AFTER native impact policy.
// An ignored contact cannot establish support. The registry verifies both real
// bodies and later uses a native closest-shape query before delaying retirement.
void ObserveThrownCorpseContact(PPCContext& ctx,uint8_t*) {
    const uint32_t normal=uint32_t(ctx.r[26]),ignored=uint32_t(ctx.r[24]);
    if(!Readable(normal,12)||!Readable(ignored,1))return;
    float n[3];
    for(unsigned i=0;i<3;++i) {
        n[i]=std::bit_cast<float>(kernel::R32(normal+i*4));
        if(!std::isfinite(n[i]))return;
    }
    ObserveCorpseWeaponContact(uint32_t(ctx.r[28]),CorpseWeaponKind::Thrown,
        uint32_t(ctx.r[30]),uint32_t(ctx.r[29]),n,kernel::R8(ignored)!=0);
}

// Only the low-motion retirement branch is intercepted. A missing pickup,
// stale body or absent shape support keeps the game's original cleanup.
bool PreserveThrownCorpseSupport(PPCContext& ctx,uint8_t*) {
    PPCContext probe=ctx;
    return HasCorpseWeaponSupport(probe,uint32_t(ctx.r[31]),CorpseWeaponKind::Thrown);
}
