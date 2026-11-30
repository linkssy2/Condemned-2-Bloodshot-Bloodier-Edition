#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace condemned2 {
// UI draw intervals include presentation and scheduling; these are not GPU timings.
struct DiagnosticFrameWindow {
    uint32_t frames=0, over_target=0, over_25ms=0, over_50ms=0;
    double seconds=0, worst_ms=0;
    bool Add(double interval, uint32_t cap) {
        if (!std::isfinite(interval) || interval<=0) return false;
        ++frames;
        seconds+=interval;
        const double ms=interval*1000;
        worst_ms=std::max(worst_ms,ms);
        // Allow 10% scheduling tolerance; refresh-following/uncapped have no numeric target.
        over_target+=cap>1 && ms>1100.0/cap;
        over_25ms+=ms>25;
        over_50ms+=ms>50;
        return seconds>=1;
    }
};
}
