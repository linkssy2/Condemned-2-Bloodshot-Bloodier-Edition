#include "shader_prep_assets.h"
#include "gpu/compiler.h"
#include "gpu/hdr_output.h"
#include "gpu/hdr_ui_shader.h"
#include "common/ambient_occlusion_shader.h"
#include "../src/common/afterimage_shader.cpp"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace app { std::filesystem::path ExeDir(){return std::filesystem::current_path()/"out/build/release";} }
namespace logx { void Write(Level,const char* text,...){va_list a;va_start(a,text);vfprintf(stderr,text,a);va_end(a);fputc('\n',stderr);} }
// Resource routing has separate GPU tests; this fixture uses production shader hooks.
namespace condemned2 {
struct AmbientOcclusion::Impl {};
AmbientOcclusion::AmbientOcclusion(int (*)()) {}
AmbientOcclusion::~AmbientOcclusion()=default;
void AmbientOcclusion::Reset(gpu::Context&) {}
bool AmbientOcclusion::Bound(gpu::Context&,const gpu::State&,gpu::Target*,gpu::Target*) { return false; }
bool AmbientOcclusion::BoundScene(gpu::SceneContext&,const gpu::State&,gpu::Target*,gpu::Target*) { return false; }
void AmbientOcclusion::Present(gpu::Context&) {}
void AmbientOcclusion::Resolve(gpu::Context&,const gpu::State&,gpu::Target&,const gpu::ResolveArgs&) {}
void AmbientOcclusion::ResetScene() {}
void AmbientOcclusion::ResolveScene(gpu::SceneContext&,const gpu::State&,gpu::Target&,gpu::Target*,const gpu::ResolveArgs&) {}
}
int main(){
    unsigned checks=0, failures=0;
    auto compile=[&](const std::string& source,const char* name,const wchar_t* stage,gpu::ShaderTarget target){
        const std::wstring profile=std::wstring(stage)+(target==gpu::ShaderTarget::Dxbc?L"_5_0":L"_6_0");
        std::vector<uint8_t> code;
        ++checks;
        if(!gpu::CompileHlsl(source,profile.c_str(),code,target)||code.empty()){
            fprintf(stderr,"FAIL: %s target=%u\n",name,unsigned(target));++failures;
        }
    };
    Afterimage extension{nullptr};gpu::g_shader_hooks=extension.Shaders();
    const auto shaders=c2shader::Parse(c2shader::ReadFile("evidence/xdk-shader-verified/yeti.shaderlib"));
    if(shaders.empty())return 2;
    for(auto target:{gpu::ShaderTarget::Dxil,gpu::ShaderTarget::Dxbc,gpu::ShaderTarget::Spirv}){
        unsigned selected=0;
        for(const auto& shader:shaders){
            if(shader.stage!=gpu::ShaderStage::Pixel ||
               (condemned2::IdentifyHdrProgram(shader.code.data(),shader.code.size())==condemned2::HdrProgram::Other &&
                !MotionProgram(shader.code.data(),shader.code.size())))continue;
            gpu::ShaderInfo info;gpu::ShaderOptions options;options.vpos_reg=shader.vpos;
            auto source=gpu::TranslateShader(shader.stage,shader.code.data(),shader.code.size(),options,info,target);
            compile(source,"native HDR/motion program",L"ps",target);++selected;
        }
        if(selected<6){fprintf(stderr,"Missing native effect programs\n");return 2;}
        for(const auto* entry:{"ResolveDepth","ResolveDepthMS","FFX_CACAO_PrepareNativeDepthsAndMips",
            "FFX_CACAO_PrepareNativeNormals","FFX_CACAO_GenerateQ0","FFX_CACAO_GenerateQ1",
            "FFX_CACAO_GenerateQ2","FFX_CACAO_EdgeSensitiveBlur2","FFX_CACAO_Apply","FFX_CACAO_NonSmartApply"})
            compile(condemned2::AmbientOcclusionShader(entry,2,target),entry,L"cs",target);
        compile(std::string(gpu::kHdrPresentationHlsl)+"\nfloat4 main(float4 p:SV_Position):SV_Target{return float4(C2HdrPresent(p.xyz,p.xyz,float4(1,1,2.5,12.5)),1);}","HDR presentation",L"ps",target);
        compile(std::string("#define ps main\n")+gpu::kHdrPresentationHlsl+gpu::kHdrUiHlsl,"HDR UI",L"ps",target);
    }
    gpu::g_shader_hooks=nullptr;
    // Compile the actual native display/resolve/UI sources, not only helper snippets.
    for(const char* api:{"d3d11","vulkan"}) {
        std::ifstream file(std::string("sdk/runtime/gpu/")+api+".cpp");std::ostringstream text;text<<file.rdbuf();
        const auto source=text.str();const std::string marker="const char* kPassHlsl = R\"(";
        const auto start=source.find(marker),end=source.find(")\";",start);
        if(start==std::string::npos || end==std::string::npos)return 2;
        const auto hlsl=source.substr(start+marker.size(),end-start-marker.size());
        const auto target=std::string(api)=="d3d11"?gpu::ShaderTarget::Dxbc:gpu::ShaderTarget::Spirv;
        for(const char* entry:{"resolve","ui_composite","ao_composite"}) {
            const auto defs=std::string("#define MS 0\n#define FILTER 1\n#define DISPLAY_GAMMA 1\n#define ")+entry+" main\n";
            compile(defs+gpu::kHdrPresentationHlsl+hlsl,api,L"ps",target);
        }
    }
    printf("%s: %u cross-API effect shader checks, %u failures\n",failures?"FAIL":"PASS",checks,failures);
    return failures?1:0;
}
