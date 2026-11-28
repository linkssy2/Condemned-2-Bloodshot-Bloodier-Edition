#pragma once
#include "xdk/hle.h"

void CompleteWallMeleeQuery(PPCContext& ctx, uint8_t* base);
void CompleteWallMeleeSurface(PPCContext& ctx, uint8_t* base);
void EndWallMeleeImpact(PPCContext& ctx, uint8_t* base);
