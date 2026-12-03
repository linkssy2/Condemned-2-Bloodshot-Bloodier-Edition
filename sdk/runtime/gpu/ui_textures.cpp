#include "gpu/ui_textures.h"
#include "gpu/backend.h"
#include "app/app.h"
#include <imgui.h>
#include <unordered_map>
#include <vector>

namespace gpu {
namespace {
constexpr uint64_t kBudget = 256ull << 20;
constexpr uint64_t kTag = 0xc0de000000000000ull;
struct Texture {
    uint32_t width, height;
    std::vector<uint8_t> pixels;
    uint64_t native = 0;
    bool deleted = false;
};
std::unordered_map<uint64_t, Texture> textures;
uint64_t serial = 0, bytes = 0;
Backend* owner = nullptr;
thread_local Backend* frame = nullptr;
}
uint64_t CreateUiTexture(uint32_t width, uint32_t height, const uint8_t* rgba) {
    if (!frame || !rgba || !width || !height || width > 4096 || height > 4096) return 0;
    const uint64_t size = uint64_t(width) * height * 4;
    if (size > kBudget - bytes || textures.size() >= 4095 || serial == 0x0000ffffffffffffull) return 0;
    const uint64_t native = frame->MakeUiTexture(width, height, rgba);
    if (!native) return 0;
    const uint64_t id = kTag | ++serial;
    textures.emplace(id, Texture{width, height, std::vector<uint8_t>(rgba, rgba + size), native});
    bytes += size;
    return id;
}
void DestroyUiTexture(uint64_t id) {
    std::lock_guard lock(app::UiLock());
    auto it = textures.find(id);
    if (it == textures.end() || it->second.deleted) return;
    bytes -= it->second.pixels.size();
    it->second.pixels.clear();
    it->second.deleted = true;
}
void DetachUiTextures(Backend& backend) {
    if (owner != &backend) return;
    for (auto& [id, t] : textures) t.native = 0;
    owner = frame = nullptr;
}
void BeginUiTextures(Backend& backend) {
    // Defensive invalidation also handles a failed initialization before a UI
    // frame was drawn. Native resources remain owned by their old backend.
    if (owner != &backend) {
        for (auto& [id, t] : textures) t.native = 0;
        owner = &backend;
    }
    frame = &backend;
    for (auto it = textures.begin(); it != textures.end();) {
        if (!it->second.deleted) { ++it; continue; }
        if (it->second.native) backend.QueueUiTextureDelete(it->second.native);
        it = textures.erase(it);
    }
}
void EndUiTextures(ImDrawData* draws) {
    if (draws && frame) {
        for (int l = 0; l < draws->CmdListsCount; ++l) {
            for (ImDrawCmd& cmd : draws->CmdLists[l]->CmdBuffer) {
                const auto id = uint64_t(cmd.TextureId);
                if ((id & 0xffff000000000000ull) != kTag) continue; // font atlas/native ImGui texture
                auto it = textures.find(id);
                if (it == textures.end() || it->second.deleted) { cmd.ElemCount = 0; continue; }
                Texture& t = it->second;
                if (!t.native) t.native = frame->MakeUiTexture(t.width, t.height, t.pixels.data());
                if (!t.native) { cmd.ElemCount = 0; continue; } // retry next frame
                cmd.TextureId = ImTextureID(t.native);
            }
        }
    }
    frame = nullptr;
}
}
