#include "shader_prep_assets.h"
#include <array>
#include <cstdio>
#include <cstring>
unsigned checks=0;
void Check(bool v,const char* label){++checks;if(!v){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
template<class F> void Reject(F f,const char* label){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}Check(rejected,label);}
void Word(std::vector<uint8_t>& b,size_t at,uint32_t word){for(unsigned i=0;i<4;++i)b.at(at+i)=uint8_t(word>>(24-i*8));}
int main(int argc,char** argv) {
    using namespace c2shader;
    Check(Be32(std::array<uint8_t,4>{1,2,3,4},0)==0x01020304,"big-endian word");
    Reject([]{Be32(std::array<uint8_t,3>{},0);},"truncated word");
    Reject([]{Be32(std::array<uint8_t,4>{},UINT64_MAX);},"overflowed word address");
    Reject([]{XMem({},1);},"missing XMem frame");
    Reject([]{XMem(std::array<uint8_t,2>{255,1},1);},"short XMem header");
    Reject([]{XMem(std::array<uint8_t,3>{0,2,0},32768);},"short XMem payload");
    Reject([]{XMem(std::array<uint8_t,3>{0,1,0},0);},"zero output rejected");
    Check(Parse(std::array<uint8_t,36>{}).empty(),"unrelated bytes have no containers");
    std::array<uint8_t,36> invalid{};invalid[0]=0x10;invalid[1]=0x2a;invalid[2]=0x11;
    Reject([&]{Parse(invalid);},"container magic with invalid bounds fails");
    std::vector<uint8_t> container(96);
    Word(container,0,0x102a1101);Word(container,4,84);Word(container,24,36);
    Word(container,40,12);Word(container,56,1u<<5);Word(container,72,0x300);
    auto parsed=Parse(container);Check(parsed.size()==1&&parsed[0].code.size()==3&&parsed[0].semantics==std::vector<uint32_t>{0x300},"valid bounded vertex container");
    auto damaged=container;Word(damaged,36,UINT32_MAX);Reject([&]{Parse(damaged);},"microcode offset outside file");
    damaged=container;Word(damaged,40,13);Reject([&]{Parse(damaged);},"microcode must contain whole instructions");
    damaged=container;Word(damaged,56,17u<<5);Reject([&]{Parse(damaged);},"interpolator count bounded");
    damaged=container;Word(damaged,60,65);Reject([&]{Parse(damaged);},"vertex declaration skip bounded");
    damaged=container;Word(damaged,64,4);Reject([&]{Parse(damaged);},"vertex semantics must fit virtual section");
    damaged=container;Word(damaged,0,0x102a1100);Word(damaged,44,1u<<18);Word(damaged,48,255u<<8);
    Reject([&]{Parse(damaged);},"invalid VPOS register rejected");
    const auto fixture=std::filesystem::path("evidence/windows-launcher-113/shader-fixtures");
    std::filesystem::create_directories(fixture);
    std::vector<uint8_t> archive(112+container.size());
    Word(archive,0,0x5241544c);Word(archive,4,3);Word(archive,8,16);Word(archive,12,1);Word(archive,16,1);
    std::memcpy(archive.data()+48,"test.shaderlib",15);Word(archive,72,112);Word(archive,80,uint32_t(container.size()));Word(archive,88,uint32_t(container.size()));Word(archive,108,1);
    std::copy(container.begin(),container.end(),archive.begin()+112);
    auto read_fixture=[&](const std::vector<uint8_t>& data){auto path=fixture/"bounds.Arch02";{std::ofstream f(path,std::ios::binary|std::ios::trunc);f.write(reinterpret_cast<const char*>(data.data()),data.size());}return ReadArchive(path);};
    Check(read_fixture(archive)[0].bytes==container,"uncompressed archive library exact bytes");
    auto broken=archive;Word(broken,72,UINT32_MAX);Reject([&]{read_fixture(broken);},"archive data range rejected");
    broken=archive;Word(broken,92,5);Reject([&]{read_fixture(broken);},"unknown compression rejected");
    broken=archive;Word(broken,108,2);Reject([&]{read_fixture(broken);},"archive file counts checked");
    broken=archive;Word(broken,64,16);Reject([&]{read_fixture(broken);},"archive name bounds checked");
    broken=archive;std::fill(broken.begin()+48,broken.begin()+64,'a');Reject([&]{read_fixture(broken);},"unterminated archive name rejected");
    broken=archive;Word(broken,8,UINT32_MAX);Reject([&]{read_fixture(broken);},"archive table allocation bounded");
    broken=archive;Word(broken,92,9);Word(broken,112,UINT32_MAX);Reject([&]{read_fixture(broken);},"compressed block range rejected");
    Shader vs{gpu::ShaderStage::Vertex,{}, {0x300,0x401}},ps{gpu::ShaderStage::Pixel,{}, {0x500,0x601}};
    auto link=Link(vs,ps);Check(link.export_map[3]==5&&link.export_map[4]==6,"semantic linking matches declared registers");
    Check(link.export_map[5]!=5&&link.export_map[6]!=6,"unlinked outputs avoid taken registers");
    if(argc==3) {
        auto libraries=ReadArchive(argv[1]);Check(!libraries.empty(),"original archive discovers shader library");
        auto expected=ReadFile(argv[2]);Check(libraries[0].bytes==expected,"native LZX extraction matches retained original bytes exactly");
        auto shaders=Parse(libraries[0].bytes);Check(shaders.size()==1162,"all original shader containers parsed");
        size_t vertices=0,pixels=0;for(const auto& s:shaders){vertices+=s.stage==gpu::ShaderStage::Vertex;pixels+=s.stage==gpu::ShaderStage::Pixel;}
        Check(vertices==772&&pixels==390,"original stage counts match native evidence");
        std::printf("CORPUS %zu bytes, %zu vertex, %zu pixel\n",expected.size(),vertices,pixels);
    }
    std::printf("PASS: %u shader preparation checks\n",checks);
}
