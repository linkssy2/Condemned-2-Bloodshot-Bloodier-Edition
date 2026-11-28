#pragma once
#include "xdk/hle.h"

void TraceMovieAllocation(PPCContext&, uint8_t*);
void TraceMovieDecodedFrame(PPCContext&, uint8_t*);
void TraceMovieTextureBinding(PPCContext&, uint8_t*);
void FinishMovieFrameReads(PPCContext&, uint8_t*);
