#include "xdk/hle.h"
#include "common/graphics_settings.h"
#include "corpse_grab_hooks.h"

#include <atomic>

// The original MaxFPS wait follows the complete frame update. The runtime paces
// presents, so this avoids two independent caps without changing simulation time.
bool UseHostFrameLimiter(PPCContext& ctx, uint8_t* base) {
    TickCorpseGrab(ctx, base);
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) LOGR("frame pacing: using the PC frame limit and V-sync");
    return true;
}

// TU 0x201: f13 feeds only k_fSampleScale at 8212FA98. Keep the shared pass
// and its separate afterimage/HDR values: the sonic controller animates those.
void ApplyMotionBlurSetting(PPCContext& ctx, uint8_t*) {
    const double native = ctx.f[13];
    const bool enabled = condemned2::MotionBlurEnabled();
    if (!enabled) ctx.f[13] = 0;

    const unsigned state = (unsigned(enabled) << 1) | unsigned(native != 0);
    static std::atomic<unsigned> previous{~0u}, logged{0};
    if (previous.exchange(state) != state && logged.fetch_add(1) < 32)
        LOGR("motion blur: requested=%u native_scale=%.6f effective_scale=%.6f; native damage effects preserved",
             unsigned(enabled), native, ctx.f[13]);
}
