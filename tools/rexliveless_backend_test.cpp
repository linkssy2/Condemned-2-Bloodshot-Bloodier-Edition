#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <nlohmann/json.hpp>
#include "../third_party/rexliveless/src/backend.h"
#include "core/log.h"

// Standalone backend fixture: no guest runtime or real account credentials.
namespace logx {
void Write(Level, const char* format, ...) {
    va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args);
    std::fputc('\n', stderr);
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const auto directory = std::filesystem::absolute(argv[1]) /
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(directory);
    constexpr auto endpoint = "http://127.0.0.1:1";
#ifdef _WIN32
    _putenv_s("REXLIVELESS_SERVER", endpoint);
#else
    setenv("REXLIVELESS_SERVER", endpoint, 1);
#endif
    using namespace rexglue_guide;
    const auto account = directory / "account.json";
    const nlohmann::json fixture = {{"server", endpoint}, {"token", "local-fixture-token"},
        {"gamertag", "Fixture User"}, {"xuid", "0009000000001234"}, {"gamerpic", 1}};
    std::ofstream(account) << fixture;
    {
        auto backend = CreateServerBackend(directory);
        assert(!backend->signed_in() && !backend->Snapshot().signed_in);
        assert(backend->remembered_gamertag() == "Fixture User");
        bool finished = false;
        backend->SignInRemembered([&](const Result& result) { assert(result.ok); finished = true; });
        const auto start = std::chrono::steady_clock::now();
        while (!finished && std::chrono::steady_clock::now() - start < std::chrono::seconds(20)) {
            backend->Update(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        assert(finished && backend->signed_in() && !backend->connected());
        assert(backend->Snapshot().me.xuid == 0x0009000000001234ULL);
        backend->SignOut();
        assert(!backend->signed_in() && !backend->Snapshot().signed_in);
        const auto saved = nlohmann::json::parse(std::ifstream(account));
        assert(saved.at("token").get<std::string>().empty());
    }
    {
        auto backend = CreateServerBackend(directory);
        assert(!backend->signed_in() && backend->remembered_gamertag().empty());
        bool rejected = false;
        backend->SignInRemembered([&](const Result& result) { rejected = !result.ok; });
        assert(rejected);
    }
    auto bad = fixture;
    bad["xuid"] = "0009000000001234trailing";
    std::ofstream(account) << bad;
    {
        auto backend = CreateServerBackend(directory);
        assert(!backend->signed_in() && backend->remembered_gamertag().empty());
    }
    std::puts("Guide account: opt-in, offline fallback, persistent sign-out and malformed profile rejection passed.");
}
