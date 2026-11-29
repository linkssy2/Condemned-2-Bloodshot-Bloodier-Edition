#pragma once
#include <cstdint>

namespace condemned2 {
extern bool gMotionBlur; // GameInfo option storage; live access uses the functions below.
extern bool gFilmGrain;
extern bool gShowFps;
extern uint32_t gAmbientOcclusion;
bool MotionBlurEnabled();
void SetMotionBlurEnabled(bool enabled);
bool FilmGrainEnabled();
void SetFilmGrainEnabled(bool enabled);
int AmbientOcclusionQuality(); // 0 Off, 1 Low, 2 Medium, 3 High.
void SetAmbientOcclusionQuality(int quality);
}
