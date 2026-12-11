#include "shader_prep_assets.h"
#include "gpu/compiler.h"
#include "core/log.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace app { std::filesystem::path ExeDir() { return std::filesystem::current_path()/"out/tests/shader-targets"; } }
namespace logx { void Write(Level, const char* text, ...) {
    va_list args; va_start(args,text); std::vfprintf(stderr,text,args); va_end(args); std::fputc('\n',stderr);
} }
static void Check(bool ok, const char* why) {
    if(!ok) { std::fprintf(stderr,"FAIL: %s\n",why); std::exit(1); }
}
int main() {
    using gpu::ShaderTarget;
    const std::string hlsl="float4 main(float4 p:SV_Position):SV_Target{return float4(p.xy,0,1);}";
    std::vector<uint8_t> bytes, cached;
    for(auto target:{ShaderTarget::Dxil,ShaderTarget::Dxbc,ShaderTarget::Spirv}) {
        const auto profile=target==ShaderTarget::Dxbc?L"ps_5_0":L"ps_6_0";
        Check(gpu::CompileHlsl(hlsl,profile,bytes,target),"compile requested target");
        uint32_t magic=0; Check(bytes.size()>4,"shader binary present"); std::memcpy(&magic,bytes.data(),4);
        Check(magic==(target==ShaderTarget::Spirv?0x07230203u:0x43425844u),"binary format matches target");
        Check(gpu::FindHlsl(hlsl,profile,cached,target)&&cached==bytes,"target cache round trip");
        Check(!gpu::CompileHlsl("invalid shader",profile,bytes,target)&&bytes.empty(),"failure clears stale bytecode");
        size_t entries=0; std::string error;
        Check(gpu::FlushShaderCache(entries,error,target)&&entries>0,"target cache persisted and verified");
    }
    bytes={1}; Check(!gpu::FindHlsl(hlsl,L"ps_6_0",bytes,ShaderTarget(255))&&bytes.empty(),"invalid target refused");
    auto shaders=c2shader::Parse(c2shader::ReadFile("evidence/xdk-shader-verified/yeti.shaderlib"));
    Check(!shaders.empty(),"real game shader library loaded");
    size_t count=0;
    for(const auto& shader:shaders) {
        for(auto target:{ShaderTarget::Dxil,ShaderTarget::Dxbc,ShaderTarget::Spirv}) {
            gpu::ShaderInfo info; gpu::ShaderOptions options;
            options.vpos_reg=shader.vpos;
            options.alpha_test=shader.stage==gpu::ShaderStage::Pixel;
            auto source=gpu::TranslateShader(shader.stage,shader.code.data(),shader.code.size(),options,info,target);
            const bool vertex=shader.stage==gpu::ShaderStage::Vertex;
            auto profile=target==ShaderTarget::Dxbc?(vertex?L"vs_5_0":L"ps_5_0"):(vertex?L"vs_6_0":L"ps_6_0");
            if(!gpu::CompileHlsl(source,profile,bytes,target)) {
                std::fprintf(stderr,"shader %zu target %u failed\n",count,unsigned(target)); return 1;
            }

        }
        ++count;
        if(count%100==0) { std::printf("Compiled %zu game shaders for all targets\n",count); std::fflush(stdout); }
    }
    std::printf("PASS: %zu game shaders compiled for DXIL, DXBC and SPIR-V; cache isolation and recovery checked\n",count);
}
