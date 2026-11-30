#include "graphics_settings.h"
#include "app/app.h"
#include <algorithm>
#include <atomic>

namespace condemned2 {
bool gMotionBlur = true;
bool gFilmGrain = true;
bool gRagdollChanges = true;
namespace {
std::atomic<bool> ragdoll_changes{true};
std::atomic<uint64_t> ragdoll_revision{0};
}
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
bool RagdollChangesEnabled() { return ragdoll_changes.load(std::memory_order_acquire); }
uint64_t RagdollChangesRevision() { return ragdoll_revision.load(std::memory_order_acquire); }
void SetRagdollChangesEnabled(bool enabled) {
    std::lock_guard lock(app::UiLock());
    gRagdollChanges = enabled;
    if (ragdoll_changes.exchange(enabled, std::memory_order_acq_rel) != enabled)
        ragdoll_revision.fetch_add(1, std::memory_order_release);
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
