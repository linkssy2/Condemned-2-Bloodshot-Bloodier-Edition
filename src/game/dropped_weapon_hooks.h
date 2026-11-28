#pragma once
#include "xdk/hle.h"

void RegisterDroppedWeaponBody(PPCContext& ctx, uint8_t* base);
void ForgetDroppedWeaponBody(PPCContext& ctx, uint8_t* base);
void BeginDroppedWeaponContact(PPCContext& ctx, uint8_t* base);
void EndDroppedWeaponContact(PPCContext& ctx, uint8_t* base);
bool SyncDroppedWeaponPose(PPCContext& ctx, uint8_t* base);
bool KeepDroppedWeaponSupported(PPCContext& ctx, uint8_t* base);
