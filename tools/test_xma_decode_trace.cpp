#include <array>
#include <bit>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include "core/log.h"
namespace { unsigned checks = 0, logs = 0; std::string last; }
namespace logx {
void Write(Level, const char* format, ...) {
    char text[2048]; va_list args; va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args); va_end(args); last = text; ++logs;
}
}
#include "audio/xma_decode_trace.h"
void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) { std::fprintf(stderr, "FAIL %u: %s\n%s\n", checks, message, last.c_str()); std::exit(1); }
}
int main() {
    using namespace audio;
    const std::array<float, 9> samples{0, -.5f, .999f, -1, 1, 1.25f, -2,
        std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
    const auto original = samples;
    XmaSampleStats stats;
    for (float value : samples) stats.Observe(value);
    Check(stats.samples == 9 && stats.over_full_scale == 2 && stats.near_rail == 5 && stats.nonfinite == 2 && stats.peak == 2,
          "pre-clamp overload, near-rail samples and nonfinite values remain distinct");
    Check(std::memcmp(samples.data(), original.data(), sizeof samples) == 0, "analysis leaves every input bit unchanged, including NaN");
    for (float value : std::array<float, 7>{0, -.5f, .999f, -1, 1, 1.25f, -2}) {
        const int16_t before = int16_t(std::clamp(value, -1.f, 1.f) * 32767.f);
        XmaSampleStats observed; observed.Observe(value);
        const int16_t after = int16_t(std::clamp(value, -1.f, 1.f) * 32767.f);
        Check(before == after, "observing does not change the existing finite float-to-S16 conversion");
    }
    XmaSampleStats clean; clean.Observe(.25f);
    XmaSampleStats overload; overload.Observe(1.25f);
    XmaSampleStats invalid; invalid.Observe(std::numeric_limits<float>::quiet_NaN());
    const int decoder = 1, packet = 2;
    auto record = [&](XmaDecodeTrace& trace, XmaTraceVoice& voice, double now, const XmaSampleStats& values, bool flush = false) {
        return trace.Record(now, voice, values, &decoder, &packet, 7, 11, flush, 2, 512);
    };
    XmaDecodeTrace disabled(false); XmaTraceVoice voice;
    Check(!record(disabled, voice, 0, overload) && logs == 0 && voice.lines == 0, "disabled trace is silent and keeps identity state untouched");
    XmaDecodeTrace trace(true);
    Check(record(trace, voice, 10, clean), "first clean frame supplies a decoder association baseline");
    Check(!record(trace, voice, 10.1, clean), "ordinary frames do not spam the log");
    Check(record(trace, voice, 10.2, overload, true), "first anomalous decoded frame is not suppressed by a clean baseline");
    Check(last.find("decoder=") != std::string::npos && last.find("last_input=") != std::string::npos &&
          last.find("last_packet=7 decoded_frame=11 flush=1 channels=2 frames=512") != std::string::npos &&
          last.find("preclamp_peak=1.25 over_full_scale=1 near_rail=1 nonfinite=0") != std::string::npos,
          "log preserves decoder, latest-input, emission-frame, drain state and pre-clamp metrics");
    Check(!record(trace, voice, 10.9, invalid), "one decoder emits at most one anomaly per second");
    Check(record(trace, voice, 11.2, invalid) && last.find("nonfinite=1") != std::string::npos, "nonfinite-only frame is an anomaly independent of finite peak");
    for (unsigned i = 0; i < 5; ++i) Check(record(trace, voice, 13 + i, overload), "separated anomalies remain observable until per-decoder cap");
    Check(voice.lines == 8 && !record(trace, voice, 30, overload), "one noisy decoder cannot consume more than eight records");
    XmaTraceVoice other;
    Check(record(trace, other, 31, overload), "a new decoder still has budget after a noisy menu decoder");
    XmaDecodeTrace baselines(true); std::array<XmaTraceVoice, 10> voices{};
    for (unsigned i = 0; i < 8; ++i) Check(record(baselines, voices[i], 0, clean), "bounded clean baselines accepted");
    Check(!record(baselines, voices[8], 1, clean), "only eight clean baselines across all decoders");
    Check(record(baselines, voices[8], 1, overload), "baseline limit does not consume anomaly budget");
    XmaDecodeTrace bounded(true); std::array<XmaTraceVoice, 65> many{};
    const unsigned prior = logs;
    for (unsigned i = 0; i < 64; ++i) Check(record(bounded, many[i], i, overload), "distinct decoder anomalies fit global budget");
    Check(!record(bounded, many[64], 64, overload) && logs - prior == 64, "absolute global cap is64 records");
    XmaDecodeTrace timed(true); XmaTraceVoice first, second, third;
    Check(record(timed, first, 100, clean), "window begins with first decode observation");
    Check(record(timed, second, 399.999, overload), "late gameplay can still be observed inside300 seconds");
    Check(!record(timed, third, 400, overload), "exact300-second boundary closes diagnostics");
    XmaDecodeTrace empty(true); XmaTraceVoice untouched;
    Check(!record(empty, untouched, 0, {}) && untouched.lines == 0, "empty frame does not create a misleading baseline");
    std::printf("PASS: %u decoder trace checks\n", checks);
}
