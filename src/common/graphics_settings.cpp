#include "graphics_settings.h"
#include "app/app.h"
#include <algorithm>

namespace condemned2 {
bool gMotionBlur = true;
bool gFilmGrain = true;
bool gShowFps = false;
uint32_t gAmbientOcclusion = 0;
bool MotionBlurEnabled() {
    std::lock_guard lock(app::UiLock());
    return gMotionBlur;
}
void SetMotionBlurEnabled(bool enabled) {
    std::lock_guard lock(app::UiLock());
    gMotionBlur = enabled;
}
bool FilmGrainEnabled() {
    std::lock_guard lock(app::UiLock());
    return gFilmGrain;
}
void SetFilmGrainEnabled(bool enabled) {
    std::lock_guard lock(app::UiLock());
    gFilmGrain = enabled;
}
int AmbientOcclusionQuality() {
    std::lock_guard lock(app::UiLock());
    return int(std::min(gAmbientOcclusion, 3u));
}
void SetAmbientOcclusionQuality(int quality) {
    std::lock_guard lock(app::UiLock());
    gAmbientOcclusion = uint32_t(std::clamp(quality, 0, 3));
}
}
