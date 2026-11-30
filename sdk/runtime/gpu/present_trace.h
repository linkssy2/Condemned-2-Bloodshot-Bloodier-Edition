#pragma once
#include <array>
#include <chrono>
#include <cstdlib>
#include "core/log.h"

namespace gpu {
// Opt-in CPU timings only: preserve submission order, fences, and DXGI arguments.
struct PresentTrace {
    struct Sample {
        std::array<double, 14> at{};
        uint32_t sync = 0, flags = 0, result = 0;
    };
    static bool Enabled() {
        static const bool on = diag::Enabled();
        return on;
    }
    static double Now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool Active() const { return Enabled(); }
    void Record(const Sample& sample) {
        // A missing/minimized swap can leave phases unset; don't report negative timings.
        for (size_t i=1;i<sample.at.size();++i) if(sample.at[i]<sample.at[i-1]) return;
        if (!frames) start = sample.at[0];
        for (size_t i = 0; i < phases.size(); ++i) phases[i] += sample.at[i + 1] - sample.at[i];
        ++frames;
        if (sample.at.back() - start < 1.0) return;
        const double ms = 1000.0 / frames;
        LOGR("present timing: sync=%u flags=%08X hr=%08X frames=%u | avg ms resize=%.3f blit=%.3f ui=%.3f close=%.3f execute=%.3f signal=%.3f dxgi=%.3f queued=%.3f hash=%.3f fence=%.3f readback=%.3f recycle=%.3f settings=%.3f",
             sample.sync, sample.flags, sample.result, frames,
             phases[0] * ms, phases[1] * ms, phases[2] * ms, phases[3] * ms,
             phases[4] * ms, phases[5] * ms, phases[6] * ms, phases[7] * ms,
             phases[8] * ms, phases[9] * ms, phases[10] * ms, phases[11] * ms, phases[12] * ms);
        frames = 0; phases = {};
    }
private:
    uint32_t frames = 0;
    double start = 0;
    std::array<double, 13> phases{};
};
}
