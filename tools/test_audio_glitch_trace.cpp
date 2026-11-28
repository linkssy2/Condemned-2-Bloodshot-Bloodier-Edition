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
#include "../sdk/runtime/xdk/audio_glitch_trace.h"
void Check(bool okay, const char* message) {
    ++checks; if (!okay) { std::fprintf(stderr, "FAIL %u: %s\n%s\n", checks, message, last.c_str()); std::exit(1); }
}
std::array<double, 5> Times(double start) { return {start, start + .001, start + .003, start + .004, start + .005}; }
int main() {
    using namespace xaudio;
    AudioGainUpdates updates;
    updates.Change(0, .5f, true); updates.Change(.5f, .5f, true); updates.Change(.5f, -.5f, true);
    updates.Change(1, .75f, false); updates.Change(0, std::numeric_limits<float>::infinity(), true);
    Check(updates.routing == 2 && updates.voice == 1 && updates.nonfinite == 1, "only changed finite gains counted; invalid gains separate");
    Check(updates.routing_delta == 1 && updates.voice_delta == .25f, "absolute gain deltas include sign reversal");
    const float a[]{0, 0, .25f, .1f}, b[]{1.25f, .1f, 1.5f, .1f};
    const float c[]{std::numeric_limits<float>::quiet_NaN(), .1f, 0, .1f};
    float copy[4]; std::memcpy(copy, b, sizeof b);
    AudioGlitchTrace trace;
    trace.Record(Times(0), 0, 4, true, updates, a, 2, 2);
    trace.Record(Times(.2), 1, 4, true, {}, b, 2, 2);
    trace.Record(Times(.4), 0, 5, true, {}, c, 2, 2);
    trace.Record(Times(.6), 0, 6, true, {}, a, 2, 2);
    trace.Record(Times(.8), 2, 6, true, {}, a, 2, 2);
    Check(logs == 0, "no summary more frequently than once per second");
    trace.Record(Times(1.001), 0, 7, true, {}, a, 2, 2);
    Check(logs == 1 && last.find("blocks=6") != std::string::npos, "one summary covers all rendered blocks");
    Check(last.find("empty_transitions=2") != std::string::npos, "startup ignored; repeated empty counts once; recovery permits second transition");
    Check(last.find("queue_min=0 target_max=7") != std::string::npos, "observed queue and actual target retained");
    Check(last.find("callbacks=1.000 mix=2.000 done=1.000 submit=1.000") != std::string::npos, "callback, mixer, completion and submit delays separated");
    Check(last.find("route_changes=2 route_delta=1 voice_changes=1 voice_delta=0.25 gain_nonfinite=1") != std::string::npos, "per-window gain statistics reported exactly");
    Check(last.find("peak=1.5 boundary_jump=1 interior_jump=0.25 over_full_scale=2 nonfinite=1") != std::string::npos, "boundary jump distinguished from interior waveform and invalid/full-scale samples");
    Check(std::memcmp(copy, b, sizeof b) == 0, "diagnostics leave source samples unchanged");
    trace.Record(Times(2.01), 0, 7, true, {}, a, 2, 2);
    Check(logs == 2 && last.find("empty_transitions=0") != std::string::npos && last.find("route_changes=0") != std::string::npos, "window counters reset but empty-queue episode does not double-count");
    Check(last.find("boundary_jump=0.25") != std::string::npos, "last sample retained across summary windows");
    AudioGlitchTrace recovery; logs = 0;
    recovery.Record(Times(10), 1, 3, true, {}, a, 2, 2);
    recovery.Record(Times(10.2), 0, 3, false, {}, a, 2, 2);
    recovery.Record(Times(11.01), 0, 3, true, {}, a, 2, 2);
    Check(last.find("empty_transitions=0 unavailable=1") != std::string::npos, "device loss and first unprimed recovery are not counted as queue starvation");
    recovery.Record(Times(12.02), 0, 3, true, {}, nullptr, 0, 0);
    Check(last.find("boundary_jump=0 interior_jump=0") != std::string::npos, "missing waveform safely excludes stale boundary data");
    recovery.Expire(130);
    Check(!recovery.Active(), "120-second wall limit expires while playback is paused");
    const unsigned before = logs;
    recovery.Record(Times(140), 0, 3, true, updates, b, 2, 2);
    Check(logs == before, "expired trace cannot resume or log late samples");
    AudioGlitchTrace bounded; logs = 0;
    for (unsigned i = 0; i < 200; ++i) bounded.Record(Times(i * 1.01), 1, 3, true, {}, a, 2, 2);
    Check(!bounded.Active() && logs <= 120 && logs > 100, "total launch capture and log count bounded");
    std::printf("PASS: %u audio glitch diagnostic checks\n", checks);
}
