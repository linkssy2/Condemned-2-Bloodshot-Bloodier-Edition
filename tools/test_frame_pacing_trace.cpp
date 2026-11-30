#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "core/log.h"
namespace { unsigned checks, logs; std::string last; }
namespace logx {
void Write(Level, const char* format, ...) {
    char text[1024]; va_list args; va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args); va_end(args);
    last = text; ++logs;
}
}
#include "../sdk/runtime/xdk/frame_pacing_trace.h"
#include "../sdk/runtime/gpu/present_trace.h"
void Check(bool condition, const char* text) {
    ++checks; if (!condition) { std::fprintf(stderr, "FAIL: %s\n", text); std::exit(1); }
}
int main() {
    d3d::FramePacingTrace trace;
    // One second: 60 identical swaps, split into known phase/gap durations.
    for (unsigned i = 0; i < 60; ++i) {
        const double s = 10.0 + i / 60.0;
        trace.Record({s, s + .001, s + .002, s + .003, s + .010, s + .012}, 120, false);
    }
    Check(logs == 0, "trace does not log more frequently than one second");
    const double s = 11.0;
    trace.Record({s, s + .001, s + .002, s + .003, s + .010, s + .012}, 120, false);
    Check(logs == 1 && last.find("cap=120 vsync=0") != std::string::npos, "configured settings included without changing them");
    Check(last.find("focus=1.000 lock=1.000 prepare=1.000 backend=7.000 pace=2.000") != std::string::npos,
          "phase accounting separates backend waits and host pacing");
    Check(last.find("outside=4.590") != std::string::npos, "guest work between swaps measured separately");
    for (unsigned i = 0; i < 180; ++i) {
        const double t = 20.0 + i * 2.0;
        trace.Record({t, t, t, t, t, t + 1.0}, 0, true);
    }
    Check(logs == 181, "one-second pacing summaries continue beyond the first two minutes");
    logs = 0;
    gpu::PresentTrace present;
    gpu::PresentTrace::Sample sample;
    sample.flags = 0x200;
    sample.result = 0x087A0001;
    for (unsigned i = 0; i < 60; ++i) {
        for (size_t j = 0; j < sample.at.size(); ++j) sample.at[j] = 10.0 + i / 60.0 + j * .001;
        present.Record(sample);
    }
    Check(logs == 0, "backend trace respects one-second interval");
    for (size_t j = 0; j < sample.at.size(); ++j) sample.at[j] = 11.0 + j * .001;
    present.Record(sample);
    Check(logs == 1 && last.find("sync=0 flags=00000200 hr=087A0001 frames=61") != std::string::npos,
          "backend trace preserves actual DXGI arguments and result");
    Check(last.find("close=1.000 execute=1.000 signal=1.000 dxgi=1.000 queued=1.000 hash=1.000 fence=1.000") != std::string::npos,
          "submission, DXGI, and fence phases accounted separately");
    Check(last.find("readback=1.000 recycle=1.000 settings=1.000") != std::string::npos,
          "remaining backend phases accounted");
    for (unsigned i = 0; i < 180; ++i) {
        for (size_t j = 0; j < sample.at.size(); ++j) sample.at[j] = 20.0 + i * 2.0 + j * .1;
        present.Record(sample);
    }
    Check(logs == 181, "one-second backend summaries continue beyond the first two minutes");
    sample.at[2]=0;
    present.Record(sample);
    Check(logs==181,"incomplete presentation samples do not emit negative phase timings");
    std::printf("PASS: %u production frame-pacing diagnostic checks\n", checks);
}
