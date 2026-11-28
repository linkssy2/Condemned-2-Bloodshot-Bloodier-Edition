#pragma once
#include <array>
#include <chrono>
#include <cstdlib>
#include "core/log.h"

namespace d3d {
// Opt-in measurements only; no waits, frame-counter changes, or guest writes.
struct FramePacingTrace {
    static bool Enabled() {
        static const bool on = diag::Requested("XEX_TRACE_FRAME_PACING");
        return on;
    }
    static double Now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool Active() const { return Enabled() && lines < 120; }
    void Record(const std::array<double, 6>& at, uint32_t cap, bool vsync) {
        if (lines >= 120) return;
        if (!frames) start = last_end ? last_end : at[0];
        gap += last_end ? at[0] - last_end : 0;
        for (size_t i = 0; i < phases.size(); ++i) phases[i] += at[i + 1] - at[i];
        last_end = at[5];
        ++frames;
        const double elapsed = at[5] - start;
        if (elapsed < 1.0) return;
        const double ms = 1000.0 / frames;
        LOGR("frame pacing: cap=%u vsync=%u swaps=%u fps=%.2f | avg ms outside=%.3f focus=%.3f lock=%.3f prepare=%.3f backend=%.3f pace=%.3f",
             cap, unsigned(vsync), frames, frames / elapsed, gap * ms, phases[0] * ms,
             phases[1] * ms, phases[2] * ms, phases[3] * ms, phases[4] * ms);
        ++lines;
        frames = 0; gap = 0; phases = {};
    }
private:
    uint32_t frames = 0, lines = 0;
    double start = 0, last_end = 0, gap = 0;
    std::array<double, 5> phases{};
};
}
