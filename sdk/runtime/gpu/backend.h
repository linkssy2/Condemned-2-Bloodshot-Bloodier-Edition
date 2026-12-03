#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

#include "gpu/state.h"
#include "gpu/shader_object.h"
#include "gpu/gamma_ramp.h"

namespace gpu {

class Backend;
using BackendFactory = std::function<std::unique_ptr<Backend>()>;
enum class ReplaceResult { Unavailable, Switched, Restored, Failed };

constexpr uint32_t kQuerySlots = 4096;  // occlusion query numbers wrap at this

// what the title's Direct3D hands the renderer: CreateShader and Info on the title's thread, the rest in order on the
// render thread once Threaded wraps it; calls other than Info come one at a time
class Backend {
public:
    virtual ~Backend() = default;
    // the title's back buffer size, the output window may differ
    virtual bool Init(uint32_t width, uint32_t height) = 0;
    // the title's microcode in host order, kept for the shader's life; State::ps may be null for depth only draws
    virtual Shader* CreateShader(ShaderStage stage, const uint32_t* code, size_t dwords) = 0;
    virtual const ShaderInfo& Info(const Shader* s) const { return s->info; }
    virtual void Adopt(Shader&, const std::string&) {}
    virtual void Draw(const State& s, const DrawArgs& a) = 0;
    // flags kClear*; rect in the target's pixels, null for the whole target, either within the scissor
    virtual void Clear(const State& s, uint32_t flags, const float color[4], float z, uint32_t stencil,
                       const Rect* rect) = 0;
    virtual void Resolve(const State& s, const ResolveArgs& r) = 0;
    // the title copies a texture through guest memory, which holds no resolve the renderer keeps; with no destination
    // the title's CPU reads src from now on, so resolves to it land in guest memory
    virtual void Copy(const CopyArgs&) {}
    // front: the frame buffer's texture fetch constant, host order
    virtual void Present(const uint32_t front[6], uint64_t ui_frame = 0) = 0;
    // Ordered with presents; the title's display adjustment, not a monitor setting.
    virtual void SetGammaRamp(const GammaRamp&) {}
    // occlusion: pixels passing between Begin and End, false while the GPU is not past them; the caller numbers them
    virtual void BeginQuery(uint32_t query) = 0;
    virtual void EndQuery(uint32_t query) = 0;
    virtual bool QueryResult(uint32_t query, uint32_t& samples) = 0;
    // a big endian fence stored at where once the commands before have run, as the GPU writes one; never lowered
    virtual void Signal(uint32_t* where, uint32_t value) { *where = value; }
    // the title waits on a fence: every one signalled so far passes now
    virtual void PassSignals() {}
    // Finish reading guest memory for commands recorded so far before a caller
    // frees their resources. This does not request an additional GPU-idle fence.
    virtual void DrainGuestReads() {}
    virtual bool Lost() { return false; }
    virtual uint64_t MakeUiTexture(uint32_t, uint32_t, const uint8_t*) { return 0; }
    virtual void QueueUiTextureDelete(uint64_t) {}
    // Called under the title's graphics lock. The threaded renderer drains all
    // commands, replaces the device, and restores the previous API on failure.
    virtual ReplaceResult Replace(const BackendFactory&, const BackendFactory&) {
        return ReplaceResult::Unavailable;
    }
};

std::unique_ptr<Backend> CreateBackend();
// Host ImGui RGBA8 textures. Creation is valid only inside GameInfo::ui on the
// render thread; zero reports failure. Destroy queues retirement behind GPU work.
uint64_t CreateUiTexture(uint32_t width, uint32_t height, const uint8_t* rgba);
void DestroyUiTexture(uint64_t texture);
// records on the title's thread and runs inner on a render thread (threaded.cpp)
std::unique_ptr<Backend> Threaded(std::unique_ptr<Backend> inner);

// F3: save the next frame, every draw and target, under diag::CaptureDir
inline std::atomic<bool> g_capture{false};

}  // namespace gpu
