#pragma once
#include "xdk/hle.h"

void CompleteThrownBodySweep(PPCContext& ctx, uint8_t* base);
void CompleteThrownMovementSweep(PPCContext& ctx, uint8_t* base);
void PrepareThrownFlight(PPCContext& ctx, uint8_t* base);
void RestoreThrownFlightTarget(PPCContext& ctx, uint8_t* base);
bool CompleteThrownFlight(PPCContext& ctx, uint8_t* base);
void EndThrownFlight(PPCContext& ctx, uint8_t* base);
void RegisterThrownCorpseContact(PPCContext& ctx, uint8_t* base);
void ForgetThrownCorpseContact(PPCContext& ctx, uint8_t* base);
void ObserveThrownCorpseContact(PPCContext& ctx, uint8_t* base);
bool PreserveThrownCorpseSupport(PPCContext& ctx, uint8_t* base);
