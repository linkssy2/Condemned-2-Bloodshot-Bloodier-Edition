#include <array>
#include <cassert>
#include <cstdio>
#include "kernel/exports.h"
#undef KERNEL_EXPORT
#undef KERNEL_DATA
#define KERNEL_EXPORT(ord, name) static uint64_t name(PPCContext& ctx, const ::kernel::Args& a)
#define KERNEL_DATA(ord, name, size)
#include "../sdk/runtime/kernel/video.cpp"

namespace kernel { uint8_t* g_base = nullptr; }
namespace app {
bool wide = true;
bool Widescreen() { return wide; }
}

int main() {
    std::array<uint8_t, 96> memory;
    kernel::g_base = memory.data();
    PPCContext ctx{};
    ctx.r[3] = 16;
    for (bool wide : {true, false}) {
        app::wide = wide;
        memory.fill(0xA5);
        kernel::VdQueryVideoMode(ctx, kernel::Args{ctx});
        assert(kernel::R32(16) == (wide ? 1280u : 640u));
        assert(kernel::R32(20) == (wide ? 720u : 480u));
        assert(kernel::R32(24) == 0);
        assert(kernel::R32(28) == uint32_t(wide));
        assert(kernel::R32(32) == uint32_t(wide));
        assert(kernel::R32(36) == 0x42700000); // 60.0f, big endian
        assert(kernel::R32(40) == 1);
        assert(kernel::R32(44) == 0x4A); // scaler clock divisor must be nonzero
        assert(kernel::R32(48) == 1);
        for (size_t at = 52; at < 64; ++at) assert(memory[at] == 0);
        assert(memory[15] == 0xA5 && memory[64] == 0xA5);
    }
    memory.fill(0xA5);
    ctx.r[3] = 16;
    ctx.r[4] = 24;
    assert(kernel::VdGetCurrentDisplayGamma(ctx, kernel::Args{ctx}) == 0);
    assert(kernel::R32(16) == 2); // HDTV/BT.709, consumed by native SetGammaRamp.
    assert(kernel::R32(24) == 0x400CCCCD); // Power is unused for type 2, but keep the ABI output initialized.
    for (size_t at = 0; at < memory.size(); ++at)
        if (!(at >= 16 && at < 20) && !(at >= 24 && at < 28)) assert(memory[at] == 0xA5);
    std::puts("PASS: video-mode ABI, timing divisor, display-gamma type, reserved bytes, output guards, both aspect profiles");
}
