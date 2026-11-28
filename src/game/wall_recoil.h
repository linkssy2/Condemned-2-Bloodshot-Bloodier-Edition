#pragma once
#include "xdk/hle.h"

// Client animation-event thread only. These observe the exact TU dispatcher:
// MELEEATTACK 823ADF40, then MELEE_IMPACT_FX 823AD310.
void BeginWallRecoilAttack(PPCContext& ctx, uint8_t* base);
bool CaptureWallRecoilAttack(PPCContext& ctx, uint8_t* base);
void EndWallRecoilImpact(PPCContext& ctx);
// The early native query may dispatch FX only after a verified solid recovery.
// True skips the original FX call; ordinary authored impact keys stay native.
bool SkipEarlyWallMeleeEffect(PPCContext& ctx, uint8_t* base);
bool WallRecoilAttackEligible(PPCContext& ctx, uint8_t* base, uint32_t body);
// Same local MELEEATTACK/MELEE_IMPACT_FX episode, including held melee weapons.
// Uses the weapon record's native MeleeWeapon classification; excludes kicks,
// blocks, throws, tasers and ranged weapons.
bool MeleeImpactAttackEligible(PPCContext& ctx, uint8_t* base, uint32_t body);

// Call only for proven solid geometry in the native forward impact ray.
// Uses authored fist recoil if available, otherwise queues a native Fire-to-Post
// transition. No enemy combat callback, damage or physics pose is changed.
bool TryWallRecoil(PPCContext& ctx, uint8_t* base, uint32_t body);
// At823BA010, inside the original current-Fire weapon update. On true continue
// at823BA0A8, retaining the native PostFire property setter and FX cleanup.
bool BeginSolidMeleePostFire(PPCContext& ctx, uint8_t* base);
// At82377FAC, the conditional manager's elapsed-stage decision. On true enter
// the original advance/completion path82377FB0; only a proven Main->Post pair.
bool BeginSolidConditionalPost(PPCContext& ctx, uint8_t* base);
