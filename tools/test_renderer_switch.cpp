#include "gpu/backend.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

namespace kernel { void UseHostCores() {} }
namespace {
gpu::Shader shader{};
std::vector<int> events;
void Check(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); }
}
struct Fake final : gpu::Backend {
    int id; bool init, ready;
    Fake(int id, bool init = true, bool ready = true) : id(id), init(init), ready(ready) {}
    ~Fake() override { events.push_back(id * 100 + 9); }
    bool Init(uint32_t w, uint32_t h) override {
        Check(w == 1280 && h == 720, "guest dimensions retained");
        events.push_back(id * 100); return init;
    }
    gpu::Shader* CreateShader(gpu::ShaderStage, const uint32_t*, size_t) override { return &shader; }
    void Adopt(gpu::Shader& s, const std::string&) override {
        Check(&s == &shader, "shader address retained"); events.push_back(id * 100 + 1);
    }
    void SetGammaRamp(const gpu::GammaRamp& ramp) override {
        Check(ramp[2][100] == 12345, "gamma retained"); events.push_back(id * 100 + 2);
    }
    void Draw(const gpu::State&, const gpu::DrawArgs&) override {}
    void Clear(const gpu::State&, uint32_t, const float[4], float, uint32_t, const gpu::Rect*) override {}
    void Resolve(const gpu::State&, const gpu::ResolveArgs&) override {}
    void Present(const uint32_t[6], uint64_t frame) override {
        Check(frame == 987, "UI frame retained"); events.push_back(id * 100 + 3);
    }
    void BeginQuery(uint32_t q) override { Check(q == 4103 || q == 8, "full query identity"); events.push_back(id * 100 + 4); }
    void EndQuery(uint32_t) override { events.push_back(id * 100 + 5); }
    bool QueryResult(uint32_t, uint32_t& samples) override { samples = id; return ready; }
    void DrainGuestReads() override { events.push_back(id * 100 + 6); }
};
auto Factory(int id, bool init = true, bool ready = true) {
    return [=]() -> std::unique_ptr<gpu::Backend> { return std::make_unique<Fake>(id, init, ready); };
}
uint32_t Answer(gpu::Backend& b, uint32_t q) {
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    uint32_t n = 0;
    while (!b.QueryResult(q, n)) {
        Check(std::chrono::steady_clock::now() < end, "query completed after switch");
        std::this_thread::yield();
    }
    return n;
}
}
namespace gpu {
void ForEachShader(const std::function<void(Shader&, const std::string&)>& visit) { visit(shader, "shader"); }
}
int main() {
    auto b = gpu::Threaded(Factory(1)());
    Check(b->Init(1280, 720), "initial backend");
    gpu::GammaRamp ramp{}; ramp[2][100] = 12345; b->SetGammaRamp(ramp);
    uint32_t front[6]{}; b->Present(front, 987);
    b->BeginQuery(4103);
    b->BeginQuery(8); b->EndQuery(8);
    Check(b->Replace(Factory(2), Factory(1)) == gpu::ReplaceResult::Switched, "switch succeeds");
    Check(Answer(*b, 8) == 1, "ended query preserved");
    Check(b->Replace(Factory(3), Factory(2)) == gpu::ReplaceResult::Switched, "second switch succeeds");
    b->EndQuery(4103);
    Check(Answer(*b, 4103) == 6, "open query accumulates across two switches");
    b->BeginQuery(4103); b->EndQuery(4103);
    Check(Answer(*b, 4103) == 3, "reused slot clears carried samples");
    Check(b->Replace(Factory(4, false), Factory(3)) == gpu::ReplaceResult::Restored, "failure restores old API");
    b->Present(front, 987); b->DrainGuestReads();
    b.reset();
    auto at = [&](int event) { return std::find(events.begin(), events.end(), event) - events.begin(); };
    Check(at(103) < at(109) && at(106) < at(109) && at(109) < at(200), "present/drain/destruction/start ordering");
    Check(at(201) < at(202) && at(202) < at(204), "shader/gamma/query restoration ordering");
    Check(at(400) < at(409), "failed backend destroyed");
    b = gpu::Threaded(Factory(5, true, false)());
    Check(b->Init(1280, 720), "stalled backend");
    b->BeginQuery(8); b->EndQuery(8);
    auto start = std::chrono::steady_clock::now();
    Check(b->Replace(Factory(6), Factory(5)) == gpu::ReplaceResult::Switched, "stalled query switch");
    Check(std::chrono::steady_clock::now() - start < std::chrono::seconds(3), "bounded query wait");
    Check(Answer(*b, 8) == (1u << 24), "unavailable query does not hide geometry");
    Check(b->Replace(Factory(7, false), Factory(6, false)) == gpu::ReplaceResult::Failed, "both initializations fail explicitly");
    b.reset();
    std::puts("PASS: renderer handoff, rollback, queued frames, gamma, shader adoption, open/ended/reused/stalled queries");
}
