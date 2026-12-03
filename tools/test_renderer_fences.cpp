#include "gpu/latency.h"
#include "core/log.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <mutex>

namespace logx { void Write(Level, const char*, ...) {} }
namespace {
std::atomic<bool> release_first{false};
std::atomic<unsigned> destroyed{0};
std::mutex lock;
std::vector<uint64_t> waited;
struct Fence final : gpu::latency::FrameFence {
    explicit Fence(uint64_t tag):tag(tag) {}
    uint64_t tag;
    ~Fence() override { ++destroyed; }
    void Wait(uint64_t value) override {
        while(tag==1000 && !release_first) std::this_thread::yield();
        std::lock_guard guard(lock); waited.push_back(tag+value);
    }
};
void Check(bool ok,const char* why) {
    if(!ok) { std::fprintf(stderr,"FAIL: %s\n",why); std::_Exit(1); }
}
}
int main() {
    gpu::latency::Enable(true);
    auto first=std::make_shared<Fence>(1000), second=std::make_shared<Fence>(2000);
    gpu::latency::Submitted(first,91);
    gpu::latency::Submitted(second,1);
    gpu::latency::Submitted(second,2);
    first.reset(); second.reset();
    Check(destroyed==0,"queued frames own their originating device fence");
    release_first=true;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(destroyed<2 && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Check(destroyed==2,"old renderer fence released after completion");
    { std::lock_guard guard(lock); Check(waited==std::vector<uint64_t>({1091,2001,2002}),"device switches preserve each fence timeline"); }
    gpu::latency::Enable(false);
    auto unused=std::make_shared<Fence>(3000);
    gpu::latency::Submitted(unused,3); unused.reset();
    Check(destroyed==3,"disabled latency does not retain fences");
    std::puts("PASS: renderer fence ownership, independent timelines, retirement and disabled mode");
    std::fflush(stdout);
    std::_Exit(0); // Production worker remains process-owned.
}
