#pragma once
#include "gpu/shaders.h"
#include "xex/lzx.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace c2shader {
constexpr uint64_t kMaxLibrary = 64ull << 20;
inline void Require(bool good, const char* reason) { if (!good) throw std::runtime_error(reason); }
inline uint32_t Be32(std::span<const uint8_t> b, uint64_t at) {
    Require(at <= b.size() && b.size()-at >= 4, "Truncated shader data");
    return uint32_t(b[at])<<24 | uint32_t(b[at+1])<<16 | uint32_t(b[at+2])<<8 | b[at+3];
}
inline uint64_t Be64(std::span<const uint8_t> b, uint64_t at) {
    return uint64_t(Be32(b,at))<<32 | Be32(b,at+4);
}
inline std::vector<uint8_t> Read(std::ifstream& file, uint64_t at, uint64_t size, uint64_t file_size) {
    Require(size <= kMaxLibrary && at <= file_size && size <= file_size-at, "Shader file range is invalid");
    std::vector<uint8_t> b(size);
    file.seekg(std::streamoff(at));
    Require(bool(file) && (!size || bool(file.read(reinterpret_cast<char*>(b.data()),std::streamsize(size)))),
            "Could not read shader source");
    return b;
}
inline std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary); Require(bool(f),"Could not open shader source");
    return Read(f,0,std::filesystem::file_size(path),std::filesystem::file_size(path));
}
// Arch02's XMem blocks contain one or two framed 32KiB LZX pieces.
inline std::vector<uint8_t> XMem(std::span<const uint8_t> b, size_t expected) {
    Require(expected && expected<=65536,"Invalid XMem output size");
    std::vector<uint8_t> stream; size_t at=0,output=0;
    while(at<b.size() && output<expected) {
        Require(b.size()-at>=2,"Truncated XMem frame");
        size_t out=32768,n;
        if(b[at]==255) {
            Require(b.size()-at>=5,"Truncated short XMem frame");
            out=size_t(b[at+1])<<8|b[at+2]; n=size_t(b[at+3])<<8|b[at+4];at+=5;
        } else {n=size_t(b[at])<<8|b[at+1];at+=2;}
        Require(n && n<=b.size()-at && out && out<=expected-output,"Invalid XMem frame bounds");
        stream.insert(stream.end(),b.begin()+at,b.begin()+at+n);at+=n;output+=out;
    }
    Require(output==expected && at==b.size(),"XMem frame size mismatch");
    std::vector<uint8_t> result;
    Require(xex::LzxDecompress(stream.data(),stream.size(),1u<<17,expected,result) && result.size()==expected,
            "Could not decode original shader library");
    return result;
}
struct Library { std::string name; std::vector<uint8_t> bytes; };
inline std::vector<Library> ReadArchive(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);Require(bool(f),"Could not open original archive");
    const uint64_t size=std::filesystem::file_size(path);
    auto header=Read(f,0,48,size);
    Require(Be32(header,0)==0x5241544c && Be32(header,4)==3,"Unsupported original archive format");
    const uint32_t strings=Be32(header,8),dirs=Be32(header,12),files=Be32(header,16);
    const uint64_t records=uint64_t(files)*32,table_size=uint64_t(strings)+records+uint64_t(dirs)*16;
    Require(strings && dirs<=100000 && files<=1000000 && table_size<=kMaxLibrary,"Archive table is too large");
    auto table=Read(f,48,table_size,size);std::vector<Library> result;uint64_t library_bytes=0;
    uint64_t grouped=0;
    for(uint32_t i=0;i<dirs;++i)grouped+=Be32(table,uint64_t(strings)+records+uint64_t(i)*16+12);
    Require(grouped==files,"Archive directory counts do not match");
    for(uint32_t i=0;i<files;++i) {
        uint64_t r=uint64_t(strings)+uint64_t(i)*32;uint32_t name_at=Be32(table,r);
        Require(name_at<strings,"Archive name is outside its string table");
        auto end=std::find(table.begin()+name_at,table.begin()+strings,0);
        Require(end!=table.begin()+strings,"Unterminated archive filename");
        std::string name(table.begin()+name_at,end);
        std::string lower=name;std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(!lower.ends_with(".shaderlib"))continue;
        const uint64_t offset=Be64(table,r+4),packed=Be64(table,r+12),unpacked=Be64(table,r+20);
        uint32_t flags=Be32(table,r+28);
        Require(unpacked && unpacked<=kMaxLibrary && packed<=kMaxLibrary,"Shader library is too large");
        library_bytes+=unpacked;Require(library_bytes<=256ull*1024*1024,"Too many shader library bytes in archive");
        auto data=Read(f,offset,packed,size);std::vector<uint8_t> bytes;
        if(flags==0) {Require(packed==unpacked,"Uncompressed shader library size mismatch");bytes=std::move(data);}
        else {
            Require(flags==9,"Unsupported shader library compression");bytes.reserve(unpacked);size_t at=0;
            while(bytes.size()<unpacked) {
                const size_t n=Be32(data,at);at+=4;
                Require(n && n<=data.size()-at,"Truncated compressed shader block");
                auto part=XMem(std::span(data).subspan(at,n),size_t(std::min<uint64_t>(65536,unpacked-bytes.size())));
                bytes.insert(bytes.end(),part.begin(),part.end());at+=n;
                at=(at+3)&~size_t(3);Require(at<=data.size(),"Truncated shader block padding");
            }
            Require(at==data.size(),"Unexpected bytes after shader library");
        }
        result.push_back({path.filename().string()+":"+name,std::move(bytes)});
    }
    return result;
}
struct Shader {
    gpu::ShaderStage stage;
    std::vector<uint32_t> code,semantics;
    int8_t vpos=-1;
};
inline std::vector<Shader> Parse(std::span<const uint8_t> b) {
    std::vector<Shader> shaders;uint64_t code_bytes=0;
    for(uint64_t offset=0;offset+36<=b.size();offset+=4) {
        const uint32_t magic=Be32(b,offset);
        if(magic!=0x102a1100 && magic!=0x102a1101)continue;
        const uint64_t virt=Be32(b,offset+4),info_offset=Be32(b,offset+24),info=offset+info_offset;
        Require(virt>=36 && virt<=0x100000 && virt<=b.size()-offset && info_offset>=36 &&
                info_offset<=virt && virt-info_offset>=32,"Invalid shader container metadata");
        const uint64_t code_at=offset+virt+Be32(b,info),code_size=Be32(b,info+4);
        Require(code_size && code_size<=0x100000 && code_size%12==0 && code_at<=b.size() &&
                code_size<=b.size()-code_at,"Invalid shader microcode range");
        code_bytes+=code_size;Require(code_bytes<=kMaxLibrary,"Too many shader microcode bytes");
        Shader shader{magic&1?gpu::ShaderStage::Vertex:gpu::ShaderStage::Pixel};
        shader.code.resize(code_size/4);
        for(size_t i=0;i<shader.code.size();++i)shader.code[i]=Be32(b,code_at+i*4);
        const uint32_t count=(Be32(b,info+20)>>5)&31;
        Require(count<=16,"Too many shader interpolators");
        uint64_t semantics=info+32;
        if(shader.stage==gpu::ShaderStage::Vertex) {
            Require(virt-info_offset>=36,"Truncated vertex shader metadata");
            uint32_t skip=Be32(b,info+24),elements=Be32(b,info+28);
            Require(skip<=64 && elements<=64,"Too many vertex declarations");
            semantics=info+36+uint64_t(skip+elements)*4;
        } else if((Be32(b,info+8)>>18)&1) {
            uint32_t vpos=(Be32(b,info+12)>>8)&255;Require(vpos<128,"Invalid VPOS register");shader.vpos=int8_t(vpos);
        }
        Require(semantics<=offset+virt && uint64_t(count)*4<=offset+virt-semantics,"Invalid shader semantic range");
        for(uint32_t i=0;i<count;++i)shader.semantics.push_back(Be32(b,semantics+i*4));
        Require(shaders.size()<65536,"Too many shader containers");shaders.push_back(std::move(shader));
    }
    return shaders;
}
// Same semantic linkage as runtime/xdk/d3d9.cpp::Link (native linker827448F8).
inline gpu::ShaderOptions Link(const Shader& vs,const Shader& ps) {
    gpu::ShaderOptions opt;bool taken[16]={},linked[16]={};size_t next=0;
    for(uint32_t in:ps.semantics) {
        while(next<vs.semantics.size() && (vs.semantics[next]&255)<(in&255))++next;
        if(next==vs.semantics.size())break;
        uint32_t out=vs.semantics[next++],from=(out>>8)&15,to=(in>>8)&15;
        opt.export_map[from]=uint8_t(to);linked[from]=true;taken[to]=true;
    }
    uint32_t spare=15;
    for(uint32_t i=0;i<16;++i) {
        if(linked[i]||!taken[i])continue;
        while(spare>0 && taken[spare])--spare;
        opt.export_map[i]=uint8_t(spare);taken[spare]=true;
    }
    return opt;
}
}
