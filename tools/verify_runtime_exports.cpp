#include <array>
#include <cassert>
#include <cstdio>

#include "xam/xam.h"

// Exercise the production profile bodies directly, without starting the game runtime.
#undef XAM_EXPORT
#define XAM_EXPORT(ord, name) static uint64_t name(PPCContext& ctx, const ::kernel::Args& a)
#include "../sdk/runtime/xam/user.cpp"

namespace kernel {
uint8_t* g_base = nullptr;
}

int main() {
    alignas(4) std::array<uint8_t, 128> memory;
    kernel::g_base = memory.data();
    PPCContext ctx{};
    kernel::Args args{ctx};
    constexpr uint32_t out = 32;
    ctx.r[3] = 0;
    ctx.r[4] = 0;
    ctx.r[5] = out;
    memory.fill(0xA5);
    assert(kernel::XamUserGetSigninInfo(ctx, args) == 0);
    std::array<uint8_t, 40> expected{};
    expected[0] = 0xE0;
    expected[7] = 1;
    expected[15] = 1;
    std::memcpy(expected.data() + 24, "Player", 6);
    assert(std::memcmp(memory.data() + out, expected.data(), expected.size()) == 0);
    assert(memory[out - 1] == 0xA5 && memory[out + 40] == 0xA5);

    for (uint32_t user : {1u, 3u, 4u, 0xFFu}) {
        memory.fill(0xA5);
        ctx.r[3] = user;
        assert(kernel::XamUserGetSigninInfo(ctx, args) == 0x80070525u);
        for (size_t index = out; index < out + 40; ++index) assert(memory[index] == 0);
        assert(memory[out - 1] == 0xA5 && memory[out + 40] == 0xA5);
    }
    memory.fill(0xA5);
    ctx.r[3] = 0;
    ctx.r[5] = 0;
    assert(kernel::XamUserGetSigninInfo(ctx, args) == 0x80070057u);
    for (uint8_t value : memory) assert(value == 0xA5);

    // The spin-try export uses this existing big-endian atomic operation.
    kernel::W32(4, 0);
    assert(kernel::AtomicCompareSwap32(4, 0, 0x80001000));
    assert(kernel::R32(4) == 0x80001000);
    assert(!kernel::AtomicCompareSwap32(4, 0, 0x80002000));
    assert(kernel::R32(4) == 0x80001000);
    kernel::AtomicStore32(4, 0);
    assert(kernel::AtomicCompareSwap32(4, 0, 0x80002000));
    assert(kernel::R32(4) == 0x80002000);
    std::puts("PASS: profile ABI bytes, guard bytes, missing user, null output, atomic lock ownership and retry");
}
