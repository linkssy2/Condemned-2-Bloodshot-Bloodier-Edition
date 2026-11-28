#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "core/log.h"

namespace xaudio {
// Updated under the mixer's existing voice lock; copied once per rendered block.
struct AudioGainUpdates {
    uint64_t routing = 0, voice = 0, nonfinite = 0;
    float routing_delta = 0, voice_delta = 0;
    void Change(float before, float after, bool route) {
        if (!std::isfinite(before) || !std::isfinite(after)) { ++nonfinite; return; }
        if (before == after) return;
        if (route) { ++routing; routing_delta = std::max(routing_delta, std::abs(after - before)); }
        else { ++voice; voice_delta = std::max(voice_delta, std::abs(after - before)); }
    }
};

// Opt-in observations only. Queue-empty transitions are not proof of audible
// underruns; waveform jumps and gain updates likewise require a matched test.
struct AudioGlitchTrace {
    static bool Enabled() {
        static const bool enabled = diag::Requested("XEX_TRACE_AUDIO_GLITCH");
        return enabled;
    }
    static double Now() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    bool Active() const { return !finished; }
    void Expire(double now) { if (started && now - begun >= 120.0) finished = true; }
    void Record(const std::array<double, 5>& at, uint32_t queued, uint32_t target, bool ready,
                const AudioGainUpdates& updates, const float* samples, uint32_t frames, uint32_t channels) {
        Expire(at[0]);
        if (finished) return;
        if (!started) { started = true; begun = window = at[0]; }
        ++blocks;
        if (ready) {
            min_queue = std::min(min_queue, queued);
            if (queued) { primed = true; empty = false; }
            else if (primed && !empty) { ++empty_transitions; empty = true; }
        } else { ++unavailable; primed = empty = false; }
        max_target = std::max(max_target, target);
        if (have_end) outside = std::max(outside, at[0] - last_end);
        have_end = true; last_end = at[4];
        for (size_t i = 0; i < phases.size(); ++i) phases[i] = std::max(phases[i], at[i + 1] - at[i]);
        gains.routing += updates.routing; gains.voice += updates.voice; gains.nonfinite += updates.nonfinite;
        gains.routing_delta = std::max(gains.routing_delta, updates.routing_delta);
        gains.voice_delta = std::max(gains.voice_delta, updates.voice_delta);
        if (samples && frames && channels && channels <= last.size()) {
            for (uint32_t c = 0; c < channels; ++c) {
                const float first = samples[c];
                if (last_channels == channels && std::isfinite(first) && std::isfinite(last[c]))
                    boundary = std::max(boundary, std::abs(first - last[c]));
                for (uint32_t s = 0; s < frames; ++s) {
                    const float value = samples[size_t(s) * channels + c];
                    if (!std::isfinite(value)) { ++nonfinite; continue; }
                    peak = std::max(peak, std::abs(value));
                    if (std::abs(value) > 1.0f) ++over_full_scale;
                    if (s && std::isfinite(samples[size_t(s - 1) * channels + c]))
                        interior = std::max(interior, std::abs(value - samples[size_t(s - 1) * channels + c]));
                }
                last[c] = samples[size_t(frames - 1) * channels + c];
            }
            last_channels = channels;
        } else last_channels = 0;
        finished = at[4] - begun >= 120.0;
        if (at[4] - window < 1.0 && !finished) return;
        LOGR("audio glitch: blocks=%u span=%.3f queue_min=%u target_max=%u empty_transitions=%llu unavailable=%u | max_ms outside=%.3f callbacks=%.3f mix=%.3f done=%.3f submit=%.3f | route_changes=%llu route_delta=%g voice_changes=%llu voice_delta=%g gain_nonfinite=%llu | peak=%g boundary_jump=%g interior_jump=%g over_full_scale=%llu nonfinite=%llu",
             blocks, at[4] - window, min_queue == UINT32_MAX ? 0 : min_queue, max_target,
             static_cast<unsigned long long>(empty_transitions), unavailable, outside * 1000,
             phases[0] * 1000, phases[1] * 1000, phases[2] * 1000, phases[3] * 1000,
             static_cast<unsigned long long>(gains.routing), gains.routing_delta,
             static_cast<unsigned long long>(gains.voice), gains.voice_delta,
             static_cast<unsigned long long>(gains.nonfinite), peak, boundary, interior,
             static_cast<unsigned long long>(over_full_scale), static_cast<unsigned long long>(nonfinite));
        finished = finished || ++lines >= 120;
        blocks = unavailable = max_target = 0; min_queue = UINT32_MAX;
        empty_transitions = nonfinite = over_full_scale = 0;
        phases = {}; outside = 0; gains = {}; peak = boundary = interior = 0;
        window = at[4];
    }
private:
    bool started = false, finished = false, primed = false, empty = false, have_end = false;
    uint32_t blocks = 0, unavailable = 0, lines = 0, min_queue = UINT32_MAX, max_target = 0, last_channels = 0;
    uint64_t empty_transitions = 0, over_full_scale = 0, nonfinite = 0;
    double begun = 0, window = 0, last_end = 0, outside = 0;
    std::array<double, 4> phases{};
    std::array<float, 8> last{};
    AudioGainUpdates gains;
    float peak = 0, boundary = 0, interior = 0;
};
}
