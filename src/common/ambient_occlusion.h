#pragma once
#include "gpu/ext.h"
#include <memory>

namespace condemned2 {
bool PrepareAmbientOcclusionShaders();
// Title-specific world AO; lifetime and commands stay on the renderer thread.
class AmbientOcclusion {
public:
    explicit AmbientOcclusion(int (*quality_reader)());
    ~AmbientOcclusion();
    void Reset(gpu::Context& context);
    void Present(gpu::Context& context);
    void Resolve(gpu::Context&, const gpu::State&, gpu::Target&, const gpu::ResolveArgs&);
    void ResolveScene(gpu::SceneContext&, const gpu::State&, gpu::Target&, gpu::Target*, const gpu::ResolveArgs&);
    void ResetScene();
    bool Bound(gpu::Context&, const gpu::State&, gpu::Target*, gpu::Target*);
    bool BoundScene(gpu::SceneContext&, const gpu::State&, gpu::Target*, gpu::Target*);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
