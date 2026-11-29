// Exercise the production export body with isolated guest memory and boot-language source.
#include <array>
#include <cstdio>
#include <cstdlib>
#include "app/app.h"
#include "kernel/exports.h"

#undef KERNEL_EXPORT
#define KERNEL_EXPORT(ord, name) static uint64_t gimpl_##name([[maybe_unused]] PPCContext& ctx, [[maybe_unused]] const ::kernel::Args& a)
#undef KERNEL_DATA
#define KERNEL_DATA(ord, name, size) static constexpr uint32_t kdata_##name = 0
#include "../sdk/runtime/kernel/xboxkrnl.cpp"

namespace {
std::array<uint8_t, 512> guest;
uint32_t boot_language = app::kEnglish;
unsigned calls, checks;
constexpr uint32_t kValue = 128, kRequired = 64;
void Check(bool value, const char* reason) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); }
}
uint64_t Query(uint32_t category, uint32_t setting, uint32_t output, uint32_t size, uint32_t required) {
    PPCContext ctx{};
    ctx.r[3] = category; ctx.r[4] = setting; ctx.r[5] = output; ctx.r[6] = size; ctx.r[7] = required;
    return kernel::gimpl_ExGetXConfigSetting(ctx, kernel::Args{ctx});
}
void Reset() { guest.fill(0xA5); calls = 0; }
void CheckSize(uint16_t expected) {
    Check(kernel::R16(kRequired) == expected, "required size is guest-endian uint16");
    Check(guest[kRequired - 1] == 0xA5 && guest[kRequired + 2] == 0xA5, "required-size write stays within two bytes");
}
}
namespace kernel {
uint8_t* g_base = guest.data();
uint32_t ExportAddress(Library, uint32_t) { std::abort(); }
void InitCriticalSection(uint32_t) { std::abort(); }
int64_t GuestNs() { std::abort(); }
int64_t Now100ns() { std::abort(); }
}
namespace mem { uint32_t AllocSystem(uint32_t, uint32_t) { std::abort(); } }
namespace app { uint32_t BootLanguage() { ++calls; return boot_language; } }
namespace logx { void Write(Level, const char*, ...) {} }

int main() {
    for (auto language : {app::kEnglish, app::kSpanish}) {
        Reset(); boot_language = language;
        Check(Query(3, 9, kValue, 4, kRequired) == kernel::kSuccess, "language request succeeds");
        Check(kernel::R32(kValue) == language, "export uses boot language");
        Check(guest[kValue] == 0 && guest[kValue + 1] == 0 && guest[kValue + 2] == 0 && guest[kValue + 3] == language,
              "language bytes match the PPC ABI");
        Check(guest[kValue - 1] == 0xA5 && guest[kValue + 4] == 0xA5, "language write stays within four bytes");
        Check(calls == 1, "boot language queried exactly once");
        CheckSize(4);
    }
    for (uint32_t size = 0; size < 4; ++size) {
        Reset();
        Check(Query(3, 9, kValue, size, kRequired) == kernel::kBufferTooSmall, "short buffer rejected");
        Check(kernel::R32(kValue) == 0xA5A5A5A5, "short buffer untouched");
        Check(calls == 0, "short buffer does not resolve boot language");
        CheckSize(0);
    }
    Reset();
    Check(Query(3, 9, 0, 0, kRequired) == kernel::kSuccess, "null zero-capacity size probe succeeds");
    Check(calls == 0, "size probe does not resolve boot language");
    CheckSize(4);
    Reset();
    Check(Query(3, 9, 0, 4, kRequired) == 0xC00000F1, "null nonzero-capacity buffer reports invalid parameter three");
    Check(calls == 0, "invalid buffer does not resolve boot language");
    CheckSize(0);
    Reset();
    Check(Query(0x10003, 0x10009, kValue, 0x10020, kRequired) == kernel::kSuccess, "word arguments discard high bits");
    Check(kernel::R32(kValue) == app::kSpanish && guest[kValue + 4] == 0xA5, "large buffer receives only the language word");
    CheckSize(4);
    Reset();
    Check(Query(3, 9, kValue, 4, 0) == kernel::kSuccess, "required-size pointer is optional");
    Check(guest[0] == 0xA5, "null required-size pointer is not written");
    Reset();
    Check(Query(3, 10, kValue, 8, kRequired) == kernel::kSuccess, "unrelated setting retains existing fallback");
    Check(kernel::R64(kValue) == 0 && guest[kValue + 8] == 0xA5, "unrelated fallback still clears requested bytes only");
    Check(calls == 0, "unrelated setting does not resolve boot language");
    CheckSize(8);
    std::printf("PASS %u production XConfig language ABI checks\n", checks);
}
