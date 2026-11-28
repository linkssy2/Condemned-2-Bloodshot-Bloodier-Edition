// Exercises the production ELF preparation and dispatch paths with a tiny native image.
#include "../sdk/runtime/app/game_code_linux.cpp"
#include "cpu/ppc_ops.h"
#include <cassert>
#include <cstdarg>
#include <iostream>

namespace {
std::filesystem::path test_root;
}
extern const char kImageSha1[] = "fixture-only";
namespace app {
const GameInfo kGame{.images={{"default.xex", "Host"}}};
std::filesystem::path ExeDir() { return test_root; }
}
namespace logx {
void Write(Level, const char* format, ...) { va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args); std::fputc('\n', stderr); }
void Flush() {}
}
namespace mem { bool IsCommitted(uint32_t) { return false; } }
namespace kernel { uint32_t CurrentProcessor() { return 0; } int64_t GuestNs() { return 0; } }

extern "C" void __imp__sub_00001000(PPCContext& ctx, uint8_t* base) { dispatch::Body(0)(ctx, base); }
extern "C" void __imp__sub_00001004(PPCContext& ctx, uint8_t* base) { dispatch::Body(1)(ctx, base); }
extern "C" __attribute__((weak, alias("__imp__sub_00001004"))) void sub_00001004(PPCContext&, uint8_t*);
extern "C" void sub_00001000(PPCContext& ctx, uint8_t* base) { __imp__sub_00001000(ctx, base); ctx.r[3] += 10; }

int main(int argc, char** argv) {
    assert(argc >= 3);
    test_root = std::filesystem::absolute(argv[1]);
    if (std::string(argv[2]) == "exact-override") {
        assert(dispatch::Load(test_root / "bad-exact.so"));
        dispatch::Init();
        assert(false && "an undeclared exact-callee override must abort");
    }
    using namespace app;
    const GameFiles game{test_root, {'X','E','X','2','f','i','x','t','u','r','e'}};
    assert(PrepareGameCodeOffline(game));
    const auto original = installed::Digest([&] { std::string data; assert(installed::Read(test_root / "Host.so", 1<<24, data)); return data; }());
    const auto time = std::filesystem::last_write_time(test_root / "Host.so");
    std::filesystem::last_write_time(test_root / "Host", std::filesystem::file_time_type::clock::now());
    assert(PrepareGameCodeOffline(game));
    assert(std::filesystem::last_write_time(test_root / "Host.so") == time);

    const auto lock_path = test_root / "compiler/work/prepare.lock";
    const int locked = open(lock_path.c_str(), O_RDWR);
    assert(locked >= 0 && flock(locked, LOCK_EX | LOCK_NB) == 0);
    assert(!PrepareGameCodeOffline(game));
    close(locked);

    std::ofstream(test_root / "Host", std::ios::app) << "changed-host-content";
    const auto linker = test_root / "compiler/ld.lld";
    std::filesystem::rename(linker, linker.string() + ".saved");
    std::filesystem::create_symlink("/usr/bin/false", linker);
    assert(!PrepareGameCodeOffline(game));
    std::string retained;
    assert(installed::Read(test_root / "Host.so", 1<<24, retained));
    assert(installed::Digest(retained) == original);
    std::filesystem::remove(linker);
    std::filesystem::rename(linker.string() + ".saved", linker);
    assert(PrepareGameCodeOffline(game));

    assert(!dispatch::Load(test_root / "missing-table.so"));
    assert(dispatch::EntryPoint() == 0);
    assert(dispatch::Load(test_root / "Host.so"));
    dispatch::Init();
    PPCContext ctx{};
    dispatch::Find(0x1000)(ctx, nullptr);
    assert(ctx.r[3] == 11); // Strong hook plus original protected body, no trampoline recursion.
    ctx.r[3] = 0;
    dispatch::Find(0x1004)(ctx, nullptr);
    assert(ctx.r[3] == 2); // Weak host fallback reaches the actual body; exact-callee check accepted it.
    ctx.r[3] = 0;
    dispatch::Body(0)(ctx, nullptr);
    assert(ctx.r[3] == 1); // Original bypass remains independent of the strong hook.
    assert(!dispatch::Load(test_root / "Host.so"));
    std::cout << "Native preparation, stamp, lock, failed-link preservation, ELF loading, hook/original/fallback dispatch passed\n";
}
