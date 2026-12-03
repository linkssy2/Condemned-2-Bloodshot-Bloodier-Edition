#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <limits>

namespace gpu::capture_mesh {

constexpr uint32_t kMaxDraws = 8;
constexpr uint64_t kMaxBytes = 1u << 20;

// Match the original DrawArgs::count, before any topology conversion.
inline uint32_t ParseCount(const char* value) {
    if (!value || !*value) return 0;
    uint32_t count = 0;
    const char* end = value + std::strlen(value);
    auto parsed = std::from_chars(value, end, count, 10);
    return parsed.ec == std::errc{} && parsed.ptr == end && count >= 1 && count <= 65536 ? count : 0;
}

enum class Match { No, Selected, Limit };
inline bool ShadowVolume(uint32_t color_mask, uint32_t depth_control) {
    // Diagnostic selection only: opposing z-fail wrap ops with no color/depth writes.
    return color_mask == 0 && (depth_control & 0x87) == 0x83 &&
           ((depth_control >> 17) & 7) == 6 && ((depth_control >> 29) & 7) == 7;
}
inline Match Select(uint32_t original, uint32_t requested, uint32_t& matches) {
    if (!requested || original != requested || matches > kMaxDraws) return Match::No;
    return matches++ < kMaxDraws ? Match::Selected : Match::Limit;
}

inline bool Multiply(uint64_t a, uint64_t b, uint64_t& result) {
    if (b && a > std::numeric_limits<uint64_t>::max() / b) return false;
    result = a * b;
    return true;
}

inline bool Contains(uint64_t first, uint64_t size, uint64_t at, uint64_t bytes) {
    return first <= size && at >= first && at <= size && bytes <= size - at;
}

struct Range { uint64_t first = 0, end = 0; };

// UploadStreams' indexed range; incomplete source windows are not dumped as complete meshes.
inline bool StreamRange(uint32_t first, uint32_t size, uint32_t stride, uint32_t min, uint32_t max,
                        int32_t base, bool anywhere, Range& range) {
    range = {};
    if (first >= size || min > max) return false;
    if (anywhere) { range = {first, size}; return true; }
    uint64_t low = uint64_t(std::max<int64_t>(int64_t(min) + base, 0));
    uint64_t high = uint64_t(std::max<int64_t>(int64_t(max) + base + 1, 0));
    uint64_t begin, end;
    stride = std::max(stride, 4u);
    if (!Multiply(low, stride, begin) || !Multiply(high, stride, end) || end <= begin ||
        !Contains(first, size, begin, end - begin)) return false;
    range = {begin, end};
    return true;
}

inline bool Reserve(uint64_t bytes, uint64_t& total, uint64_t& offset) {
    if (total > kMaxBytes || bytes > kMaxBytes - total) return false;
    offset = total;
    total += bytes;
    return true;
}

// BindFloats only fills held 32-byte blocks. Unknown blocks must not masquerade as current GPU constants.
inline void SnapshotConstants(const uint8_t* source, uint8_t* out, const uint64_t (&held)[2]) {
    for (uint32_t block = 0; block < 128; ++block) {
        if (held[block / 64] & (uint64_t(1) << (block % 64)))
            std::memcpy(out + block * 32, source + block * 32, 32);
        else std::memset(out + block * 32, 0, 32);
    }
}

}  // namespace gpu::capture_mesh
