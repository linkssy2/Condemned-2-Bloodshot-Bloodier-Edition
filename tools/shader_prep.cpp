#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif
#include "shader_prep_assets.h"
#include "gpu/compiler.h"
#include "gpu/xenos_format.h"
#include "common/afterimage_shader.h"
#include "common/ambient_occlusion.h"
#include "common/gps_prompt_shader.h"
#include "core/log.h"
#include "xex/xex.h"
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <set>

namespace {
std::filesystem::path output;
std::atomic<bool> cancelled=false;
#ifdef _WIN32
BOOL WINAPI Stop(DWORD){cancelled=true;return TRUE;}
#else
void Stop(int){cancelled=true;}
static_assert(std::atomic<bool>::is_always_lock_free);
#endif
void CheckCancel(){if(cancelled)throw std::runtime_error("Shader preparation cancelled");}
std::string Escape(const std::string& value) {
    std::string s;for(unsigned char c:value) {
        if(c=='"'||c=='\\'){s+='\\';s+=char(c);}
        else if(c<32){char b[7];std::snprintf(b,sizeof(b),"\\u%04x",c);s+=b;}
        else s+=char(c);
    }return s;
}
void Progress(const char* status,size_t done,size_t total,const std::string& message) {
    std::printf("{\"phase\":\"shaders\",\"status\":\"%s\",\"completed\":%zu,\"total\":%zu,\"message\":\"%s\"}\n",
                status,done,total,Escape(message).c_str());std::fflush(stdout);
}
std::string Utf8(const std::filesystem::path& path){auto s=path.u8string();return {s.begin(),s.end()};}
std::filesystem::path NativePath(const std::filesystem::path& path) {
#ifdef _WIN32
    // Both traversal and raw Win32 inspection need the extended prefix;
    // the helper must not depend on the machine's long-path policy.
    auto native=std::filesystem::absolute(path).lexically_normal().wstring();
    if(native.rfind(L"\\\\?\\",0)!=0) {
        if(native.rfind(L"\\\\",0)==0) native=L"\\\\?\\UNC\\"+native.substr(2);
        else native=L"\\\\?\\"+native;
    }
    return native;
#else
    return path;
#endif
}
bool Reparse(const std::filesystem::path& path) {
#ifdef _WIN32
    const DWORD flags=GetFileAttributesW(NativePath(path).c_str());
    if(flags==INVALID_FILE_ATTRIBUTES) {
        const auto error=GetLastError();
        throw std::runtime_error("Could not inspect shader source path: "+Utf8(path)+
                                 " (Windows error "+std::to_string(error)+")");
    }
    return flags&FILE_ATTRIBUTE_REPARSE_POINT;
#else
    const auto status=std::filesystem::symlink_status(path);
    c2shader::Require(std::filesystem::exists(status),"Could not inspect shader source path");
    return std::filesystem::is_symlink(status);
#endif
}
struct Job {size_t shader;gpu::ShaderOptions options;};
std::vector<Job> Jobs(const std::vector<c2shader::Shader>& shaders) {
    std::vector<Job> jobs;
    for(size_t i=0;i<shaders.size();++i) {
        CheckCancel();const auto& shader=shaders[i];gpu::ShaderInfo info;
        gpu::TranslateShader(shader.stage,shader.code.data(),shader.code.size(),{},info);
        c2shader::Require(!info.unknown && !info.memexport,"Shader has unsupported instructions; preparation is incomplete");
        std::vector<unsigned> flat;
        for(unsigned t=0;t<info.textures.size();++t)if(info.textures[t].dimension==uint8_t(xenos::Dimension::D3))flat.push_back(t);
        c2shader::Require(flat.size()<=8,"Too many dynamic texture-dimension variants");
        std::set<std::array<uint8_t,16>> maps;std::array<uint8_t,16> identity{};
        for(unsigned j=0;j<16;++j)identity[j]=uint8_t(j);maps.insert(identity);
        if(shader.stage==gpu::ShaderStage::Vertex)for(const auto& ps:shaders)if(ps.stage==gpu::ShaderStage::Pixel) {
            auto linked=c2shader::Link(shader,ps);std::array<uint8_t,16> map;
            std::copy(std::begin(linked.export_map),std::end(linked.export_map),map.begin());maps.insert(map);
        }
        for(const auto& map:maps)for(unsigned bits=0;bits<(1u<<flat.size());++bits)
            for(unsigned alpha=0;alpha<(shader.stage==gpu::ShaderStage::Pixel?2u:1u);++alpha) {
                gpu::ShaderOptions opt;
                if(shader.stage==gpu::ShaderStage::Vertex)std::copy(map.begin(),map.end(),opt.export_map);
                else {opt.vpos_reg=shader.vpos;opt.alpha_test=alpha!=0;}
                for(unsigned f=0;f<flat.size();++f)opt.flat[flat[f]]=(bits>>f)&1;
                c2shader::Require(jobs.size()<100000,"Shader variant limit exceeded");jobs.push_back({i,opt});
                // The exact GPS material also has an in-surface PC prompt
                // variant. Prepare it with the same key-name/font source as
                // the runtime; device switching only changes draw constants.
                if(shader.stage==gpu::ShaderStage::Pixel && info.textures.size()==1 &&
                   condemned2::GpsPromptProgram(shader.code.data(),shader.code.size())) {
                    opt.tex_flags[0]=condemned2::kGpsPromptTexture;
                    c2shader::Require(jobs.size()<100000,"Shader variant limit exceeded");jobs.push_back({i,opt});
                }
            }
    }
    return jobs;
}
}
namespace app {std::filesystem::path ExeDir(){return output;}}
namespace logx {
void Write(Level,const char* format,...) {
    va_list args;va_start(args,format);std::vfprintf(stderr,format,args);va_end(args);std::fputc('\n',stderr);std::fflush(stderr);
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try {
        std::filesystem::path assets;
#ifdef _WIN32
        std::filesystem::path dxc;
#endif
        for(int i=1;i<argc;++i) {
            const std::wstring arg=std::filesystem::path(argv[i]).wstring();
#ifdef _WIN32
            if(arg==L"--dxc-dir"&&i+1<argc) {
                c2shader::Require(dxc.empty(),"Duplicate DXC directory");
                dxc=argv[++i];
                c2shader::Require(dxc.is_absolute(),"DXC directory must be absolute");
                continue;
            }
#endif
            if((arg==L"--assets"||arg==L"--output")&&i+1<argc) {
                auto& path=arg==L"--assets"?assets:output;c2shader::Require(path.empty(),"Duplicate shader preparation argument");path=argv[++i];
            } else throw std::runtime_error("Usage: Condemned2ShaderPrep.exe --assets <original game folder> --output <fresh staging folder>");
        }
        c2shader::Require(!assets.empty()&&!output.empty(),"Both --assets and --output are required");
        assets=NativePath(std::filesystem::canonical(NativePath(assets)));
        output=NativePath(std::filesystem::absolute(output));
        c2shader::Require(std::filesystem::is_directory(assets)&&!Reparse(assets),"Invalid original assets folder");
        std::filesystem::create_directories(output);
        c2shader::Require(!Reparse(output)&&!std::filesystem::exists(output/"cache"),"Output must have no existing cache; use a fresh staging folder");
#ifdef _WIN32
        SetConsoleCtrlHandler(Stop,TRUE);
        SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        // Bind the packaged pair before the compiler's first name-based lookup.
        if(!dxc.empty()) {
            for(const auto* name:{L"dxil.dll",L"dxcompiler.dll"}) {
                const auto file=NativePath(dxc/name);
                c2shader::Require(!Reparse(file)&&LoadLibraryExW(file.c_str(),nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32),
                    "Could not load the packaged shader compiler");
            }
        }
#else
        std::signal(SIGINT,Stop);
        std::signal(SIGTERM,Stop);
#endif
        condemned2::InstallAfterimageShader();
        Progress("discovering",0,0,"Reading original shader libraries");
        std::vector<c2shader::Shader> shaders;std::set<std::vector<uint32_t>> unique;size_t containers=0,libraries=0;uint64_t source_bytes=0;
        auto append=[&](std::span<const uint8_t> bytes,const std::string& name,bool required) {
            source_bytes+=bytes.size();c2shader::Require(source_bytes<=256ull*1024*1024,"Too many shader source bytes");
            auto found=c2shader::Parse(bytes);if(required)c2shader::Require(!found.empty(),"Original shader library contains no valid shaders");
            containers+=found.size();c2shader::Require(containers<=65536,"Too many original shader containers");
            for(auto& shader:found) {
                std::vector<uint32_t> key{uint32_t(shader.stage),uint32_t(uint8_t(shader.vpos)),uint32_t(shader.semantics.size())};
                key.insert(key.end(),shader.semantics.begin(),shader.semantics.end());key.insert(key.end(),shader.code.begin(),shader.code.end());
                if(unique.insert(std::move(key)).second)shaders.push_back(std::move(shader));
            }
            Progress("discovering",containers,0,name);
        };
        size_t paths=0;
        for(auto it=std::filesystem::recursive_directory_iterator(assets);it!=std::filesystem::recursive_directory_iterator();++it) {
            CheckCancel();c2shader::Require(++paths<=100000,"Too many asset paths");
            if(Reparse(it->path())){if(it->is_directory())it.disable_recursion_pending();continue;}
            if(!it->is_regular_file())continue;
            auto ext=it->path().extension().wstring();std::transform(ext.begin(),ext.end(),ext.begin(),towlower);
            if(ext==L".arch02") {
                for(const auto& library:c2shader::ReadArchive(it->path())) {CheckCancel();append(library.bytes,library.name,true);++libraries;}
            } else if(ext==L".shaderlib") {append(c2shader::ReadFile(it->path()),Utf8(it->path().filename()),true);++libraries;}
        }
        const auto executable=assets/"default.xex";
        c2shader::Require(std::filesystem::is_regular_file(executable)&&!Reparse(executable),"Original default.xex is missing");
        auto xex_bytes=c2shader::ReadFile(executable);
        c2shader::Require(c2shader::Be32(xex_bytes,0)==0x58455832 &&
            c2shader::Be32(xex_bytes,uint64_t(c2shader::Be32(xex_bytes,16))+4)<=128u*1024*1024,"Invalid original XEX image size");
        xex::Image image;std::string error;
        if(!image.Load(xex_bytes,error))throw std::runtime_error(error.empty()?"Could not read original XEX":error);
        append(image.memory,"Original executable shaders",false);
        c2shader::Require(libraries && !shaders.empty(),"No original shader libraries were found");
        auto jobs=Jobs(shaders);size_t compiled=0,cached=0;
        Progress("compiling",0,jobs.size(),"Compiling original guest shaders to DXIL");
        for(size_t i=0;i<jobs.size();++i) {
            CheckCancel();const auto& job=jobs[i];const auto& shader=shaders[job.shader];gpu::ShaderInfo info;
            auto hlsl=gpu::TranslateShader(shader.stage,shader.code.data(),shader.code.size(),job.options,info);
            c2shader::Require(!info.unknown&&!info.memexport,"Unsupported shader variant");
            const wchar_t* profile=shader.stage==gpu::ShaderStage::Vertex?L"vs_6_0":L"ps_6_0";std::vector<uint8_t> dxil;
            if(gpu::FindHlsl(hlsl,profile,dxil))++cached;
            else {c2shader::Require(gpu::CompileHlsl(hlsl,profile,dxil),"Shader compilation failed; see diagnostic log");++compiled;}
            if((i+1)%8==0||i+1==jobs.size())Progress("compiling",i+1,jobs.size(),"Compiling original guest shaders to DXIL");
        }
        CheckCancel();
        c2shader::Require(condemned2::PrepareAmbientOcclusionShaders(),"Ambient occlusion shader preparation failed");
        size_t entries=0;if(!gpu::FlushShaderCache(entries,error))throw std::runtime_error(error);
        const auto bytes=std::filesystem::file_size(output/"cache"/"shaders.bin");
        std::ofstream manifest(output/"shader-preparation.json",std::ios::binary|std::ios::trunc);
        manifest<<"{\"schema\":1,\"scope\":\"guest-dxil\",\"libraries\":"<<libraries<<",\"containers\":"<<containers
                <<",\"unique_shaders\":"<<shaders.size()<<",\"variants\":"<<jobs.size()<<",\"compiled\":"<<compiled
                <<",\"reused\":"<<cached<<",\"cache_entries\":"<<entries<<",\"cache_bytes\":"<<bytes
                <<",\"host_variants\":12,\"driver_pso_prepared\":false}\n";
        manifest.close();c2shader::Require(bool(manifest),"Could not save shader preparation result");
        Progress("complete",jobs.size(),jobs.size(),"Guest shader preparation complete; driver pipelines are created during play");return 0;
    } catch(const std::exception& e) {
        Progress(cancelled?"cancelled":"error",0,0,e.what());std::fprintf(stderr,"Shader preparation: %s\n",e.what());return cancelled?2:1;
    }
}
