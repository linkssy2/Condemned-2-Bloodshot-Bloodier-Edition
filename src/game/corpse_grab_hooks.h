#pragma once
#include "xdk/hle.h"

// Called after the completed native frame, outside the Havok simulation step.
void TickCorpseGrab(PPCContext& ctx, uint8_t* base);

// Supplements only the verified thrown-weapon sweeps. Native world/living hits
// remain the upper distance bound; the caller retains native impact handling.
struct CorpseSegmentHit {
    uint32_t object=0;
    float fraction=1;
    float point[3]{}, normal[3]{};
    uint32_t client=0, body=0; // Trace identities only; no retained ownership.
};
// Optional host-only observation; never changes native query or ownership.
struct CorpseSegmentTrace {
    const char* reason="not called";
    uint32_t client_world=0,world=0,critical=0;
    uint32_t client=0,object=0,body=0;
    unsigned registered=0,eligible=0,invalid_models=0,bodies=0,hits=0;
    float nearest=1;
};
bool TraceThrownCorpse(PPCContext& ctx, uint32_t ignored_object,
    const float from[3], const float to[3], float max_fraction, CorpseSegmentHit& hit,
    CorpseSegmentTrace* trace=nullptr);

// Native standalone weapon-body lifetime. Owners are CThrownWeapon instances
// or WeaponItemStateMachine instances; callers keep original native callbacks.
enum class CorpseWeaponKind { Thrown, Dropped };
bool RegisterCorpseWeaponBody(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind);
bool IsRegisteredCorpseWeapon(uint32_t owner,CorpseWeaponKind kind);
bool CorpseWeaponSolverHandlesBody(uint32_t owner,CorpseWeaponKind kind,uint32_t corpse_body);
void ForgetCorpseWeaponBody(uint32_t owner,CorpseWeaponKind kind);
void ObserveCorpseWeaponContact(uint32_t owner,CorpseWeaponKind kind,
    uint32_t body_a,uint32_t body_b,const float normal[3],bool ignored);
bool HasCorpseWeaponSupport(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind);
