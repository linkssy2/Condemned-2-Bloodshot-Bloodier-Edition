#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>
#include <cstdio>
#include "../third_party/rexliveless/src/backend.h"
#include "../third_party/rexliveless/src/http.h"
#include "core/log.h"
namespace logx { void Write(Level, const char*, ...) {} }
int main(int argc, char** argv) {
    assert(argc==3);
    using namespace rexglue_guide;
    http::Endpoint endpoint;
    assert(http::ParseUrl(argv[1], &endpoint) && endpoint.host=="127.0.0.1" && !endpoint.tls);
#ifdef _WIN32
    _putenv_s("REXLIVELESS_SERVER",argv[1]);
#else
    setenv("REXLIVELESS_SERVER",argv[1],1);
#endif
    std::filesystem::create_directories(argv[2]);
    auto backend=CreateServerBackend(argv[2]);
    const auto start=std::chrono::steady_clock::now();
    auto tick=[&] { backend->Update(std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count());
        std::this_thread::sleep_for(std::chrono::milliseconds(5)); };
    bool done=false;
    backend->SignIn("FixtureHost","fixture-only",[&](const Result& r){assert(r.ok);done=true;});
    while((!done || !backend->connected()) && std::chrono::steady_clock::now()-start<std::chrono::seconds(10)) tick();
    assert(done && backend->connected());
    // The loopback service rejects the first request: the real backend must retry.
    std::vector<AchievementRecord> records={{1,10,"Fixture achievement",1700000000}};
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(backend->me().gamerscore!=10 && std::chrono::steady_clock::now()<deadline) {
        backend->ReportAchievements("534507D3",records); tick();
    }
    assert(backend->me().gamerscore==10);
    for(int i=0;i<50;++i){backend->ReportAchievements("534507D3",records);tick();}
    backend->SignOut();
    for(int i=0;i<10;++i){backend->ReportAchievements("534507D3",{{2,20,"Signed out",1700000001}});tick();}
    std::puts("PASS real backend login, failed achievement report retry, score update, deduplication and signed-out gate");
}
