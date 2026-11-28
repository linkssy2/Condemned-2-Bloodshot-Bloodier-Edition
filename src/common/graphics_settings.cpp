#include "graphics_settings.h"
#include "app/app.h"

namespace condemned2 {
bool gMotionBlur = true;
bool gFilmGrain = true;
bool gShowFps = false;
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
}
