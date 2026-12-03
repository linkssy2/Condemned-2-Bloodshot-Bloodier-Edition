#include "gpu/backend.h"
#include "gpu/ui_textures.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <mutex>
#include <cstdio>
#include <cstdlib>
namespace app { std::recursive_mutex& UiLock() { static std::recursive_mutex m; return m; } }
namespace {
void Check(bool ok, const char* why) { if (!ok) { std::fprintf(stderr, "FAIL: %s\n", why); std::exit(1); } }
struct Fake : gpu::Backend {
    uint64_t next, deleted = 0; unsigned uploads = 0; bool fail = false;
    explicit Fake(uint64_t first) : next(first) {}
    bool Init(uint32_t, uint32_t) override { return true; }
    gpu::Shader* CreateShader(gpu::ShaderStage, const uint32_t*, size_t) override { return nullptr; }
    void Draw(const gpu::State&, const gpu::DrawArgs&) override {}
    void Clear(const gpu::State&, uint32_t, const float[4], float, uint32_t, const gpu::Rect*) override {}
    void Resolve(const gpu::State&, const gpu::ResolveArgs&) override {}
    void Present(const uint32_t[6], uint64_t) override {}
    void BeginQuery(uint32_t) override {}
    void EndQuery(uint32_t) override {}
    bool QueryResult(uint32_t, uint32_t&) override { return true; }
    uint64_t MakeUiTexture(uint32_t w, uint32_t h, const uint8_t* px) override {
        Check(w == 1 && h == 1 && px[0] == 7 && px[3] == 255, "CPU image retained exactly");
        if (fail) return 0;
        ++uploads; return next++;
    }
    void QueueUiTextureDelete(uint64_t id) override { deleted = id; }
};
}
int main() {
    ImGui::CreateContext();
    ImDrawList list(ImGui::GetDrawListSharedData());
    ImDrawData draws; draws.CmdLists.push_back(&list); draws.CmdListsCount = 1;
    auto command = [&](uint64_t id) {
        list.CmdBuffer.clear(); list.CmdBuffer.push_back(ImDrawCmd{});
        auto& cmd = list.CmdBuffer.back(); cmd.TextureId = ImTextureID(id); cmd.ElemCount = 6;
    };
    const uint8_t pixels[4] = {7, 9, 11, 255};
    Fake dx12(100), dx11(200), vk(300);
    Check(!gpu::CreateUiTexture(1, 1, pixels), "no creation outside UI frame");
    gpu::BeginUiTextures(dx12);
    Check(!gpu::CreateUiTexture(4097, 1, pixels) && !gpu::CreateUiTexture(0, 1, pixels) &&
          !gpu::CreateUiTexture(1, 1, nullptr), "invalid texture rejected");
    const auto id = gpu::CreateUiTexture(1, 1, pixels); Check(id && id != 100, "opaque handle");
    command(id); gpu::EndUiTextures(&draws); Check(uint64_t(list.CmdBuffer[0].TextureId) == 100, "native DX12 handle resolved");
    gpu::DetachUiTextures(dx12); gpu::BeginUiTextures(dx11);
    command(id); gpu::EndUiTextures(&draws); Check(uint64_t(list.CmdBuffer[0].TextureId) == 200, "same handle recreated on DX11");
    gpu::DetachUiTextures(dx11); vk.fail = true; gpu::BeginUiTextures(vk);
    command(id); gpu::EndUiTextures(&draws); Check(!list.CmdBuffer[0].ElemCount, "failed upload skips stale handle");
    vk.fail = false; gpu::BeginUiTextures(vk); command(id); gpu::EndUiTextures(&draws);
    Check(uint64_t(list.CmdBuffer[0].TextureId) == 300 && vk.uploads == 1, "failed upload retried");
    gpu::BeginUiTextures(vk); command(42); gpu::EndUiTextures(&draws);
    Check(uint64_t(list.CmdBuffer[0].TextureId) == 42, "font atlas left alone");
    gpu::DestroyUiTexture(id); gpu::DestroyUiTexture(id); gpu::BeginUiTextures(vk);
    Check(vk.deleted == 300 && !dx11.deleted && !dx12.deleted, "delete only current device resource once");
    command(id); gpu::EndUiTextures(&draws); Check(!list.CmdBuffer[0].ElemCount, "deleted handle cannot draw");
    gpu::DetachUiTextures(vk);
    ImGui::DestroyContext();
    std::puts("PASS: durable UI handles, device changes, upload retry, font atlas, deferred deletion");
}
