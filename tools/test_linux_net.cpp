// Real POSIX loopback sockets through the production guest-export ABI; no remote traffic.
#include "../sdk/runtime/xam/net.cpp"
#include <cassert>
#include <cstdarg>
#include <iostream>

namespace {
auto& Functions() { static std::unordered_map<uint32_t, kernel::ExportFn> functions; return functions; }
std::array<uint8_t, 65536> memory{};
int checks = 0;
void Check(bool result) { ++checks; assert(result); }
uint32_t Call(uint32_t ordinal, std::initializer_list<uint32_t> values) {
    PPCContext ctx{}; ctx.r[1] = 0x8000;
    uint32_t index = 0;
    for (auto value : values) {
        if (index < kernel::kRegisterArgs) ctx.r[3 + index] = value;
        else kernel::W64(uint32_t(ctx.r[1]) + kernel::kFirstStackArg - 4 + (index - kernel::kRegisterArgs) * kernel::kStackSlot, value);
        ++index;
    }
    Functions().at(ordinal)(ctx, memory.data());
    return uint32_t(ctx.r[3]);
}
}
namespace logx {
void Write(Level, const char* format, ...) { va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args); std::fputc('\n', stderr); }
}
namespace app {
Settings& Get() { static Settings settings; return settings; }
std::recursive_mutex& UiLock() { static std::recursive_mutex mutex; return mutex; }
int Instance() { return 1; }
}
namespace kernel {
uint8_t* g_base = memory.data();
void RegisterExport(Library, uint32_t ordinal, ExportFn fn) { Functions()[ordinal] = fn; }
std::string ReadCString(uint32_t at, size_t size) { std::string value; while (size-- && R8(at)) value += char(R8(at++)); return value; }
const xex::Image& LoadedImage() { static xex::Image image; return image; }
ObjectRef FromHandle(uint32_t) { return {}; }
uint32_t NewHandle(ObjectRef) { return 1; }
int32_t SetEvent(Object& object) { return object.signal = 1; }
int32_t ResetEvent(Object& object) { return object.signal = 0; }
uint32_t Wait(const std::vector<ObjectRef>&, bool, int64_t, bool) { return kTimeout; }
}
namespace mem {
uint32_t AllocSystem(uint32_t, uint32_t) { return 0x4000; }
void FreeSystem(uint32_t) {}
void Unwatch(uint32_t, uint32_t) {}
}

int main() {
    using namespace kernel;
    // Drive pending operations explicitly; the same production completion path is used without a persistent pump thread.
    std::call_once(g_init, [] { g_local = htonl(INADDR_LOOPBACK); });
    Check(Call(1, {0, 0x202, 0x80}) == 0 && R16(0x80) == 0x202);
    for (auto [error, expected] : {std::pair{EAGAIN,10035}, {EINPROGRESS,10036}, {EADDRINUSE,10048},
         {ECONNREFUSED,10061}, {EPIPE,10058}, {EBADF,10038}, {ETIMEDOUT,10060}, {ENOPROTOOPT,10042}})
        Check(SocketErrorCode(error) == expected);
    Check(GuestMessageFlags(8) == MSG_WAITALL);
    Check(GuestMessageFlags(0x8000) == -1);
    const auto sender = Call(3, {0, 2, 2, 17});
    const auto receiver = Call(3, {0, 2, 2, 17});
    Check(sender != UINT32_MAX && receiver != UINT32_MAX);
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    PutAddr(0x100, address);
    Check(Call(0xB, {0, receiver, 0x100, 16}) == 0);
    W32(0x180, 16);
    Check(Call(9, {0, receiver, 0x100, 0x180}) == 0 && R16(0x100) == 2 && R32(0x180) == 16);
    W32(0x200, 1);
    Check(Call(6, {0, receiver, 0x8004667E, 0x200}) == 0);
    Check(Call(0x14, {0, receiver, 0x300, 32, 0, 0, 0}) == UINT32_MAX && t_error == 10035);
    std::memcpy(HostPtr(0x280), "hello", 5);
    Check(Call(0x18, {0, sender, 0x280, 5, 0, 0x100, 16}) == 5);
    W32(0x400, 1); W32(0x404, receiver); W32(0x500, 0); W32(0x504, 500000);
    Check(Call(0xF, {0, 0, 0x400, 0, 0, 0x500}) == 1 && R32(0x404) == receiver);
    Check(Call(6, {0, receiver, 0x4004667F, 0x200}) == 0 && R32(0x200) == 5);
    Check(Call(0x14, {0, receiver, 0x300, 32, 0, 0x120, 0x180}) == 5);
    Check(std::memcmp(HostPtr(0x300), "hello", 5) == 0 && R16(0x120) == 2);
    W32(0x200, 1);
    Check(Call(7, {0, sender, 0xFFFF, 0x20, 0x200, 4}) == 0);
    W32(0x204, 4);
    Check(Call(8, {0, sender, 0xFFFF, 0x20, 0x200, 0x204}) == 0 && R32(0x200) == 1);
    W32(0x204, 4);
    Check(Call(8, {0, sender, 0xFFFF, 0x1008, 0x200, 0x204}) == 0 && R32(0x200) == SOCK_DGRAM);
    W32(0x200, 250);
    Check(Call(7, {0, sender, 0xFFFF, 0x1006, 0x200, 4}) == 0);
    W32(0x204, 4);
    Check(Call(8, {0, sender, 0xFFFF, 0x1006, 0x200, 0x204}) == 0 && R32(0x200) >= 250 && R32(0x200) < 1000);
    Check(Call(7, {0, sender, 0xFFFF, 0x5555, 0x200, 4}) == UINT32_MAX && t_error == 10042);
    Check(Call(6, {0, sender, 0x5555, 0x200}) == UINT32_MAX && t_error == 10022);

    W32(0x600, 32); W32(0x604, 0x700);
    Check(Call(0x15, {0, receiver, 0x600, 1, 0x640, 0x644, 0, 0, 0x680}) == UINT32_MAX && t_error == 997);
    Check(Call(0x18, {0, sender, 0x280, 5, 0, 0x100, 16}) == 5);
    Check(Call(0x10, {0, receiver, 0x680, 0x640, 1, 0x644}) == 1 && R32(0x640) == 5 && R32(0x680) == 0);
    Check(std::memcmp(HostPtr(0x700), "hello", 5) == 0);
    Check(Call(0x15, {0, receiver, 0x600, 1, 0x640, 0x644, 0, 0, 0x680}) == UINT32_MAX && t_error == 997);
    Check(Call(0x11, {0, receiver}) == 0 && R32(0x680) == 995);

    const auto listener = Call(3, {0, 2, 1, 6});
    PutAddr(0x100, address);
    Check(Call(0xB, {0, listener, 0x100, 16}) == 0 && Call(0xD, {0, listener, 4}) == 0);
    Check(Call(9, {0, listener, 0x100, 0x180}) == 0);
    const auto client = Call(3, {0, 2, 1, 6});
    Check(Call(0xC, {0, client, 0x100, 16}) == 0);
    const auto accepted = Call(0xE, {0, listener, 0x120, 0x180});
    Check(accepted != UINT32_MAX);
    W16(0x200, 1); W16(0x202, 3);
    Check(Call(7, {0, client, 0xFFFF, 0x80, 0x200, 4}) == 0);
    W32(0x204, 4);
    Check(Call(8, {0, client, 0xFFFF, 0x80, 0x200, 0x204}) == 0 && R16(0x200) == 1 && R16(0x202) == 3);
    W32(0x200, 1);
    Check(Call(7, {0, client, 6, 1, 0x200, 4}) == 0);
    Check(Call(0x16, {0, client, 0x280, 5, 0}) == 5);
    Check(Call(0x12, {0, accepted, 0x300, 32, 2}) == 5);
    Check(Call(0x12, {0, accepted, 0x300, 32, 0}) == 5);
    Check(Call(0x16, {0, client, 0x280, 5, 0x8000}) == UINT32_MAX && t_error == 10022);

    int pair[2]; Check(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    const auto broken = AddSocket(pair[0], false, true); close(pair[1]);
    Check(Call(0x16, {0, broken, 0x280, 5, 0}) == UINT32_MAX && t_error == 10058); // No SIGPIPE.
    const int high = fcntl(Find(sender).s, F_DUPFD_CLOEXEC, FD_SETSIZE + 8);
    Check(high >= FD_SETSIZE);
    Check(AddSocket(high, true, false) == UINT32_MAX && t_error == 10024);
    Check(fcntl(high, F_GETFD) < 0 && errno == EBADF);
    xam::CloseSockets();
    Check(g_sockets.empty() && g_pending.empty());
    Check(Call(0x12, {0, sender, 0x300, 32, 0}) == UINT32_MAX && t_error == 10038);
    std::cout << checks << " native socket checks passed\n";
}
