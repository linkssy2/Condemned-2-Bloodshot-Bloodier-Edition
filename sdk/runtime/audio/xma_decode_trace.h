#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "core/log.h"

namespace audio {
struct XmaSampleStats {
    uint64_t samples = 0, over_full_scale = 0, near_rail = 0, nonfinite = 0;
    float peak = 0;
    void Observe(float sample) {
        ++samples;
        if (!std::isfinite(sample)) { ++nonfinite; return; }
        const float magnitude = std::abs(sample);
        peak = std::max(peak, magnitude);
        if (magnitude > 1.0f) ++over_full_scale;
        if (magnitude >= .999f) ++near_rail;
    }
};

struct XmaTraceVoice {
    uint32_t lines = 0;
    bool baseline = false, have_anomaly = false;
    double last_anomaly = 0;
};

// Called under the decoder trace lock. Limits apply across all decoder objects;
// per-object throttling keeps one noisy menu stream from consuming the budget.
class XmaDecodeTrace {
public:
    explicit XmaDecodeTrace(bool enabled) : enabled_(enabled) {}
    static bool Enabled() {
        static const bool enabled = diag::Requested("XEX_TRACE_AUDIO_GRAPH");
        return enabled;
    }
    static double Now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool Active(double now) {
        if (!enabled_ || lines_ >= 64) return false;
        if (!started_) { started_ = true; begun_ = now; }
        return now >= begun_ && now - begun_ < 300.0;
    }
    bool Record(double now, XmaTraceVoice& voice, const XmaSampleStats& stats,
                const void* decoder, const void* last_input, uint64_t last_packet,
                uint64_t frame, bool flush, uint32_t channels, uint32_t frames) {
        if (!Active(now) || !stats.samples || voice.lines >= 8) return false;
        const bool anomaly = stats.over_full_scale || stats.nonfinite;
        if (anomaly) {
            if (voice.have_anomaly && now - voice.last_anomaly < 1.0) return false;
            voice.have_anomaly = true; voice.last_anomaly = now;
        } else {
            if (voice.baseline || baselines_ >= 8) return false;
            voice.baseline = true; ++baselines_;
        }
        ++voice.lines; ++lines_;
        LOGR("audio graph: decoder=%p last_input=%p last_packet=%llu decoded_frame=%llu flush=%u channels=%u frames=%u preclamp_peak=%g over_full_scale=%llu near_rail=%llu nonfinite=%llu decoder_records=%u records=%u",
             decoder, last_input, static_cast<unsigned long long>(last_packet),
             static_cast<unsigned long long>(frame), unsigned(flush), channels, frames, stats.peak,
             static_cast<unsigned long long>(stats.over_full_scale), static_cast<unsigned long long>(stats.near_rail),
             static_cast<unsigned long long>(stats.nonfinite), voice.lines, lines_);
        return true;
    }
private:
    bool enabled_ = false, started_ = false;
    double begun_ = 0;
    uint32_t lines_ = 0, baselines_ = 0;
};
}
