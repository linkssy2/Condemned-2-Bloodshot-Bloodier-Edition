#pragma once
#include "gpu/ext.h"
#include <array>
namespace condemned2 {
enum class HdrProgram { Other, Downsample, Blur, BlurSecond, Exposure, Film };
HdrProgram IdentifyHdrProgram(const uint32_t* code, size_t count);
std::string HdrPixelOutput(const uint32_t* code, size_t count);
bool TransformHdrPixelSource(const uint32_t* code, size_t count, std::string& source);
// Only a semantic main scene and its recognized postprocess chain may carry HDR color.
class HdrScene {
    struct SurfaceState { gpu::Surface surface{}; bool seeded=false, preserve=false; };
    std::array<SurfaceState,4> surfaces_{};
    size_t count_=0;
    bool enabled_=false, failed_=false, frame_=false;
    HdrProgram program_=HdrProgram::Other;
    unsigned captures_=0;
    uint32_t width_=0,height_=0;
    bool Same(const gpu::Surface&,const gpu::Surface&) const;
    SurfaceState* Find(const gpu::Surface&);
public:
    static constexpr uint64_t kTarget=0x433248445253434Eull;
    void Reset(gpu::SceneContext&);
    void Present(gpu::SceneContext&);
    void Begin(const gpu::State&,const uint32_t*,size_t,const gpu::ShaderInfo*);
    bool Selected(const gpu::Surface&,bool depth) const;
    bool Bound(gpu::SceneContext&,gpu::Target*);
    bool Failed(uint64_t key);
    bool Active() const { return frame_ && !failed_; }
    uint64_t SourceKey() const { return Active()?kTarget:0; }
    void Resolve(const gpu::Target&,const gpu::ResolveArgs&,uint64_t&,DXGI_FORMAT&);
    void Capture(gpu::SceneContext&,gpu::Target&,const gpu::ResolveArgs&);
};
}
