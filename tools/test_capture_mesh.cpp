#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include "gpu/capture_mesh.h"

namespace {
unsigned checks;
void Check(bool value, const char* message) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL %u: %s\n", checks, message); std::exit(1); }
}
}

int main() {
    using namespace gpu::capture_mesh;
    Check(ShadowVolume(0, 0xE07C0793), "captured opposing z-fail stencil volume selected");
    Check(!ShadowVolume(15, 0xE07C0793), "color-writing draw excluded");
    Check(!ShadowVolume(0, 0xE07C0797), "depth-writing draw excluded");
    Check(!ShadowVolume(0, 0x00700223), "stencil-tested light draw excluded");
    const char* invalid[]{nullptr, "", "0", "65537", "4294967296", "-1", "+1", " 1", "1 ", "1x", "1.0", "0x10"};
    for (const char* bad : invalid)
        Check(ParseCount(bad) == 0, "invalid/absent environment disables raw capture");
    Check(ParseCount("1") == 1 && ParseCount("65536") == 65536 && ParseCount("02322") == 2322,
          "decimal original-count selection accepts endpoints and leading zeros");
    uint32_t selected = 0;
    Check(Select(2322, 0, selected) == Match::No && selected == 0, "disabled capture consumes no quota");
    Check(Select(2323, 2322, selected) == Match::No && selected == 0, "other counts consume no quota");
    for (unsigned i = 0; i < 8; ++i)
        Check(Select(2322, 2322, selected) == Match::Selected && selected == i + 1, "only eight matching draws selected");
    Check(Select(2322, 2322, selected) == Match::Limit && selected == 9, "one limit message after eight matches");
    for (unsigned i = 0; i < 16; ++i)
        Check(Select(2322, 2322, selected) == Match::No && selected == 9, "subsequent matches neither dump nor spam");
    selected = 0;
    Check(Select(2322, 2322, selected) == Match::Selected, "next F3 frame has a fresh quota");

    Range r;
    Check(StreamRange(0, 320, 32, 2, 4, 1, false, r) && r.first == 96 && r.end == 192,
          "indexed range includes base vertex and last full stride");
    Check(StreamRange(96, 192, 32, 2, 4, 1, false, r) && r.first == 96 && r.end == 192,
          "detached stream uses first offset, not a pointer to vertex zero");
    Check(!StreamRange(97, 192, 32, 2, 4, 1, false, r), "truncated beginning rejected before pointer arithmetic");
    Check(!StreamRange(96, 191, 32, 2, 4, 1, false, r), "truncated last stride rejected before read");
    Check(StreamRange(0, 16, 0, 0, 3, 0, false, r) && r.first == 0 && r.end == 16,
          "zero stride follows upload path's minimum four bytes");
    Check(StreamRange(0, 320, 32, 0, 3, -2, false, r) && r.first == 0 && r.end == 64,
          "negative base clamps low and high like UploadStreams");
    Check(!StreamRange(0, 320, 32, 0, 1, -2, false, r), "fully negative vertex range rejected as empty");
    Check(!StreamRange(100, 99, 4, 0, 1, 0, true, r), "reversed source window rejected even with relative fetches");
    Check(!StreamRange(100, 100, 4, 0, 1, 0, true, r), "empty source window rejected");
    Check(!StreamRange(0, 100, 4, 4, 3, 0, false, r), "reversed index range rejected");
    Check(StreamRange(124, 220, 40, 100, 120, 20, true, r) && r.first == 124 && r.end == 220,
          "relative fetches capture exactly available source window");
    Check(!StreamRange(0, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, INT32_MAX, false, r),
          "64-bit vertex-times-stride overflow rejected");
    Check(!StreamRange(0, 128, 16, UINT32_MAX, UINT32_MAX, 0, false, r),
          "large valid arithmetic cannot wrap into a small source window");

    uint64_t product = 7;
    Check(!Multiply(UINT64_MAX, 2, product) && product == 7, "failed multiplication leaves result untouched");
    Check(Multiply(UINT64_MAX, 1, product) && product == UINT64_MAX, "largest valid product retained");
    Check(Contains(80, 112, 96, 16), "last valid preview fits exactly");
    Check(!Contains(80, 112, 97, 16) && !Contains(80, 112, 79, 16), "preview cannot cross either source boundary");
    Check(!Contains(0, UINT64_MAX, UINT64_MAX - 7, 16), "window bounds avoid addition overflow");

    uint64_t total = 0, offset = 99;
    Check(Reserve(4096, total, offset) && offset == 0 && total == 4096, "section records exact starting offset");
    Check(Reserve(kMaxBytes - 4096, total, offset) && offset == 4096 && total == kMaxBytes,
          "all sections share one exact 1 MiB budget");
    offset = 77;
    Check(!Reserve(1, total, offset) && total == kMaxBytes && offset == 77, "oversize rejected without partial accounting");
    total = 0;
    Check(!Reserve(UINT64_MAX, total, offset) && total == 0, "huge requested section cannot overflow budget");
    total = UINT64_MAX;
    Check(!Reserve(1, total, offset), "invalid prior budget cannot wrap");
    uint8_t source[4096], snapshot[4096];
    std::memset(source, 0xA5, sizeof(source));
    const uint64_t partial[2]{1, uint64_t(1) << 63};
    SnapshotConstants(source, snapshot, partial);
    Check(snapshot[0] == 0xA5 && snapshot[31] == 0xA5 && snapshot[4064] == 0xA5 && snapshot[4095] == 0xA5,
          "held first and last constant blocks copied exactly");
    bool unknown_zero = true, source_same = true;
    for (unsigned i = 32; i < 4064; ++i) unknown_zero &= snapshot[i] == 0;
    for (uint8_t v : source) source_same &= v == 0xA5;
    Check(unknown_zero, "all unheld constant blocks represented as unknown zero-fill");
    Check(source_same, "snapshot leaves actual constant cache unchanged");
    const uint64_t full[2]{UINT64_MAX, UINT64_MAX};
    SnapshotConstants(source, snapshot, full);
    Check(std::memcmp(source, snapshot, sizeof(source)) == 0, "fully held banks retain every exact bit");
    std::printf("capture mesh: %u checks passed\n", checks);
}
