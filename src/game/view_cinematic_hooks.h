#pragma once
#include "xdk/hle.h"

void TimeAlleyAttackerReveal(PPCContext& ctx, uint8_t* base);
void HoldFilmBurnBoundary(PPCContext& ctx, uint8_t* base);
void ApplyFrontendMovieFill(PPCContext& ctx, uint8_t* base);
void ApplyIngameMovieFill(PPCContext& ctx, uint8_t* base);
void DrawFrontendMovieBars(PPCContext& ctx, uint8_t* base);
void DrawIngameMovieBars(PPCContext& ctx, uint8_t* base);
