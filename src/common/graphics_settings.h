#pragma once

namespace condemned2 {
extern bool gMotionBlur; // GameInfo option storage; live access uses the functions below.
extern bool gFilmGrain;
extern bool gShowFps;
bool MotionBlurEnabled();
void SetMotionBlurEnabled(bool enabled);
bool FilmGrainEnabled();
void SetFilmGrainEnabled(bool enabled);
}
