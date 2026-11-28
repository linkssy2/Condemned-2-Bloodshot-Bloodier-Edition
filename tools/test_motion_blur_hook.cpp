// Test the production guest gate and the exact TU instructions it intercepts.
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include "xdk/hle.h"
#include "game/corpse_grab_hooks.h"

namespace {
bool enabled = true;
unsigned checks = 0, log_count = 0, corpse_ticks = 0;
PPCContext* expected_tick_context = nullptr;
uint8_t* expected_tick_memory = nullptr;
bool tick_arguments_match = true;
}
namespace condemned2 { bool MotionBlurEnabled() { return enabled; } }
namespace logx { void Write(Level, const char*, ...) { ++log_count; } }
void TickCorpseGrab(PPCContext& ctx, uint8_t* base) {
    ++corpse_ticks;
    tick_arguments_match &= &ctx == expected_tick_context && base == expected_tick_memory;
}
#ifdef TEST_OLD_MOTION_HOOK
#include "../evidence/graphics-hooks-motion-before.cpp"
#else
#include "../src/game/graphics_hooks.cpp"
#endif

namespace {
void Check(bool condition, const char* label) {
    ++checks;
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
void Gate(bool requested, uint64_t native_bits, uint64_t native_r27 = 0xABCDEF010000007Full) {
    enabled = requested;
    PPCContext ctx, want;
    std::memset(&ctx, 0xA5, sizeof(ctx));
    ctx.f[13] = std::bit_cast<double>(native_bits);
    ctx.f[30] = 0.625; // Native afterimage values survive either setting.
    ctx.f[31] = 1.25;
    ctx.r[27] = native_r27;
    std::memcpy(&want, &ctx, sizeof(ctx));
    if (!requested) want.f[13] = 0.0;
    std::array<uint8_t, 64> memory;
    memory.fill(0x5A);
    ApplyMotionBlurSetting(ctx, memory.data());
    Check(std::memcmp(&ctx, &want, sizeof(ctx)) == 0,
          "Off changes only sample-scale f13; On preserves exact context including r27/f30/f31");
    bool memory_unchanged = true;
    for (uint8_t byte : memory) memory_unchanged &= byte == 0x5A;
    Check(memory_unchanged, "guest memory and post-effect parameters untouched");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin", std::ios::binary);
    Check(bool(image), "exact extracted TU image available");
    uint32_t base = 0;
    image.read(reinterpret_cast<char*>(&base), 4);
    Check(base == 0x82000000, "expected TU image base");
    constexpr std::pair<uint32_t, uint32_t> instructions[] = {
        {0x8212FA50, 0xC3FE0008}, {0x8212FA58, 0xC01E000C}, // Native afterimage inputs.
        {0x8212FA60, 0xC1BE0004}, {0x8212FA68, 0xFFCCF82E}, // Sample scale f13 and afterimage f30.
        {0x8212FA6C, 0x4182002C}, {0x8212FA90, 0xEFE007F2}, {0x8212FA94, 0xEFC007B2},
        {0x8212FA98, 0x3D608209}, {0x8212FA9C, 0xD1A10050}, // New hook before f13 store.
        {0x8212FAA4, 0x388B26E8}, {0x8212FAB4, 0x4BFFA82D}, // k_fSampleScale binding.
        {0x8212FAF4, 0xD3E10050}, {0x8212FAF8, 0x388B26F8}, // k_fAfterImageColor f31.
        {0x8212FB3C, 0xD3C10050}, {0x8212FB40, 0x388B270C}, // k_fAfterImageHDR f30.
        {0x822D8B2C, 0x3D608201}, {0x822D8B30, 0x396B4464}, // MotionBlur_Enable address.
        {0x822D8C5C, 0x808100D8}, {0x822D8C68, 0x816B01F0}, // Native CVar read.
        {0x822D8C70, 0x4E800421}, {0x822D8C74, 0xC0010080},
        {0x822D8C78, 0xFF00F800}, {0x822D8C98, 0x557B063E}, // Native r27 decision.
        {0x822D8C9C, 0x2B1B0000}, {0x822D8CA0, 0x419A01EC}, // Setup gate.
        {0x822D8F08, 0x2B1B0000}, {0x822D8F0C, 0x419A0028}, // Completion gate.
        {0x82180760, 0x3D608293}, {0x82180764, 0xC00B864C}, // MaxFPS CVar read.
        {0x82180770, 0xFF006800}, {0x82180774, 0x419A0048}, // Native zero-cap bypass.
        {0x821807A4, 0x38600001}, {0x821807A8, 0x4814D439}, // Limiter-only sleep.
        {0x821807B8, 0x4198FFEC}, {0x821807BC, 0x38600000}, // Wait loop and shared return.
    };
    for (auto [address, expected] : instructions) {
        uint8_t bytes[4]{};
        image.seekg(8ull + address - base);
        image.read(reinterpret_cast<char*>(bytes), 4);
        Check(bool(image) && ppc_ld32(bytes) == expected, "exact TU hook and branch bytes");
    }
    char name[18]{};
    image.seekg(8ull + 0x82014464 - base);
    image.read(name, sizeof(name));
    Check(std::strcmp(name, "MotionBlur_Enable") == 0, "gate is bound to native MotionBlur_Enable");
    for (auto [address, expected] : std::array<std::pair<uint32_t, const char*>, 3>{{
        {0x820926E8, "k_fSampleScale"}, {0x820926F8, "k_fAfterImageColor"}, {0x8209270C, "k_fAfterImageHDR"}}}) {
        std::array<char, 32> parameter{};
        image.seekg(8ull + address - base);
        image.read(parameter.data(), std::strlen(expected) + 1);
        Check(bool(image) && std::strcmp(parameter.data(), expected) == 0, "exact native shader parameter name");
    }
}
void ExactConfig() {
    std::ifstream file("config/native_graphics.toml");
    Check(bool(file), "production native graphics hook config exists");
    std::string compact, line;
    while (std::getline(file, line)) {
        line.erase(line.find('#') == std::string::npos ? line.size() : line.find('#'));
        for (char ch : line) if (ch != ' ' && ch != '\t' && ch != '\r') compact += ch;
        compact += '\n';
    }
    const size_t call = compact.find("call=\"ApplyMotionBlurSetting\"");
    Check(call != std::string::npos, "motion sample hook is configured");
    const size_t begin = compact.rfind("[[hook]]", call);
    Check(begin != std::string::npos, "motion sample hook has own config block");
    const size_t end = compact.find("[[hook]]", call);
    const std::string hook = compact.substr(begin, end == std::string::npos ? end : end-begin);
    Check(hook.find("at=0x8212FA98\n") != std::string::npos && hook.find("regs=[\"f13\"]\n") != std::string::npos,
          "new hook synchronizes only f13 at exact sample-scale store");
    Check(compact.find("at=0x822D8C9C") == std::string::npos && compact.find("at=0x822D8F08") == std::string::npos,
          "native shared pass setup/completion remain unhooked");
    Check(compact.find("at=0x82180760\ncall=\"UseHostFrameLimiter\"\non_true=0x821807BC\nregs=[\"r1\"]") != std::string::npos,
          "completed-frame corpse calls receive the synchronized native stack pointer");
}
}

int main() {
    ExactImage();
    constexpr uint64_t one = 0x3FF0000000000000ull;
    Gate(true, one);
    Gate(true, 0);
    Gate(false, one); // Fails against the old r27 whole-pass suppression.
    Gate(false, 0);
    Gate(true, one); // No sticky disable on re-enable.
    Gate(true, 0); // Native sample disable remains disabled.
    for (uint64_t value : {0x8000000000000000ull, 0x3FD0000000000000ull, 0xC000000000000000ull,
                           0x7FF0000000000000ull, 0x7FF8000012345678ull}) {
        Gate(true, value); // Exact identity includes unusual native bit patterns.
        Gate(false, value);
    }
    Gate(false, one, 0); // No invented enable decision or native pointer predicate.
    Gate(true, one, 0);
    const unsigned before = log_count;
    Gate(true, one, 0);
    Check(log_count == before, "steady frames do not produce repeated logs");
    for (unsigned i = 0; i < 100; ++i) Gate(bool(i & 1), one);
    Check(log_count == 32, "diagnostic logging is bounded across transitions");
    ExactConfig();
    PPCContext ctx, original;
    std::memset(&ctx, 0x5A, sizeof(ctx)); std::memcpy(&original, &ctx, sizeof(ctx));
    std::array<uint8_t, 64> memory; memory.fill(0xA6);
    expected_tick_context = &ctx; expected_tick_memory = memory.data();
    for (unsigned i = 0; i < 3; ++i) {
        Check(UseHostFrameLimiter(ctx, memory.data()), "host limiter skips redundant native MaxFPS wait");
        Check(corpse_ticks == i+1 && tick_arguments_match, "completed-frame hook calls corpse tick once with original context/base");
        Check(std::memcmp(&ctx, &original, sizeof(ctx)) == 0, "frame-limit hook preserves complete guest registers");
        bool untouched = true; for (uint8_t byte : memory) untouched &= byte == 0xA6;
        Check(untouched, "frame-limit hook preserves guest memory");
    }
    std::printf("PASS: %u motion-blur/frame-limit checks; exact TU sample scale and preserved afterimage\n", checks);
}
