#pragma once
#include "xdk/hle.h"

void BeginViewProjection(PPCContext& ctx, uint8_t* base);
void ObserveViewScene(PPCContext& ctx, uint8_t* base);
void ApplyViewModelClip(PPCContext& ctx, uint8_t* base);
void ApplyPreviousViewModelClip(PPCContext& ctx, uint8_t* base);
void ApplyWorldMarkerTangent(PPCContext& ctx, uint8_t* base);
