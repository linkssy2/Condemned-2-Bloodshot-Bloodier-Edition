#pragma once
#include "xdk/hle.h"

void ApplyFrontendMovieFill(PPCContext& ctx, uint8_t* base);
void ApplyIngameMovieFill(PPCContext& ctx, uint8_t* base);
void DrawFrontendMovieBars(PPCContext& ctx, uint8_t* base);
void DrawIngameMovieBars(PPCContext& ctx, uint8_t* base);
