#include "gpu/compiler.h"
#include "core/log.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdarg>
#include <iterator>
namespace {std::filesystem::path root;unsigned checks=0;
void Check(bool v,const char* label){++checks;if(!v){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
std::string Read(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
namespace app {std::filesystem::path ExeDir(){return root;}}
namespace logx {void Write(Level,const char* fmt,...){va_list args;va_start(args,fmt);std::vfprintf(stderr,fmt,args);va_end(args);std::fputc('\n',stderr);}}
int main(int argc,char** argv){
    Check(argc>=3,"mode and fresh fixture directory supplied");root=argv[2];
    Check(!std::filesystem::exists(root),"fixture directory must be fresh");std::filesystem::create_directories(root);
    const std::string mode=argv[1];std::vector<uint8_t> dxil;size_t entries=0;std::string error;
    if(mode=="prepared"){
        Check(argc==5,"prepared cache and captured HLSL directory supplied");
        std::filesystem::create_directory(root/"cache");std::filesystem::copy_file(argv[3],root/"cache/shaders.bin");
        size_t found=0,total=0;
        for(const auto& p:std::filesystem::directory_iterator(argv[4]))if(p.path().extension()==".hlsl"){
            auto hlsl=Read(p.path());++total;
            if(gpu::FindHlsl(hlsl,hlsl.find("SV_Target")!=std::string::npos?L"ps_6_0":L"vs_6_0",dxil))++found;
            else std::printf("MISS %s\n",p.path().filename().string().c_str());
        }
        std::printf("CAPTURE %zu/%zu exact runtime HLSL cache hits\n",found,total);
        Check(total&&found==total,"all captured guest HLSL use prepared cache");
        Check(gpu::FlushShaderCache(entries,error)&&entries>0,"prepared cache verified through runtime API");
    }else{
        Check(mode=="positive"||mode=="blocked","known mode");
        if(mode=="blocked"){std::ofstream f(root/"cache");f<<"sentinel";}
        const std::string hlsl="float4 main(float4 p:POSITION):SV_Position{return p;}";
        Check(gpu::CompileHlsl(hlsl,L"vs_6_0",dxil)&&!dxil.empty(),"actual DXC compiles shader");
        auto expected=dxil;dxil.clear();Check(gpu::FindHlsl(hlsl,L"vs_6_0",dxil)&&dxil==expected,"runtime finds exact compiled bytes");
        if(mode=="blocked"){
            Check(!gpu::FlushShaderCache(entries,error)&&!error.empty(),"write failure cannot report successful preparation");
            Check(Read(root/"cache")=="sentinel","blocked cache sentinel preserved");
        }else{
            Check(gpu::FlushShaderCache(entries,error)&&entries==1,"compiled cache flushed and read back");
            std::fstream f(root/"cache/shaders.bin",std::ios::binary|std::ios::in|std::ios::out);f.seekg(-1,std::ios::end);char b=0;f.read(&b,1);b^=1;f.seekp(-1,std::ios::end);f.write(&b,1);f.close();
            Check(!gpu::FlushShaderCache(entries,error)&&!error.empty(),"post-write corruption rejected");
        }
    }
    std::printf("PASS: %u shader cache checks\n",checks);return 0;
}
