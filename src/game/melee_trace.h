#pragma once
#include "xdk/hle.h"

// Optional observation only: no register, guest-memory or collision changes.
void TraceMeleeImpactEvent(PPCContext& ctx, uint8_t* base);
void TraceMeleeImpactQuery(PPCContext& ctx, uint8_t* base);
void TraceMeleeImpactSurface(PPCContext& ctx, uint8_t* base);
void TraceMeleeImpactEffect(PPCContext& ctx, uint8_t* base);
void TraceMeleePhysicsContact(PPCContext& ctx, uint8_t* base);
void TraceMeleePhysicsResolved(PPCContext& ctx, uint8_t* base);
