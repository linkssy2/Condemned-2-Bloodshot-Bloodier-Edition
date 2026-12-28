#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// Immutable after mount. Every handle has its own stream and the runtime's usual I/O lock.
namespace compact {
struct Archive {
    struct Run { uint64_t start, end, offset; bool literal; };
    std::string bytes;
    std::vector<Run> runs;
    uint64_t size = 0;
    bool parse(uint64_t source, uint64_t expected) {
        runs.clear();
        size=0;
        auto add=[&](uint64_t offset,uint64_t count,bool literal) {
            if (count) runs.push_back({size,size+count,offset,literal});
            size+=count;
        };
        uint64_t last=0;
        for (size_t at=0;at<bytes.size();) {
            if(bytes.size()-at<12 || runs.size()>2048) return false;
            auto word=[&](){
                uint32_t n=0;
                for(int i=0;i<4;i++) n=n*256+static_cast<unsigned char>(bytes[at++]);
                return n;
            };
            const auto lo=word(),hi=word(),len=word();
            if(lo<last || hi<lo || hi>source || len>bytes.size()-at) return false;
            add(last,lo-last,false);
            add(at,len,true);
            at+=len;
            last=hi;
        }
        add(last,source-last,false);
        return size==expected && !bytes.empty();
    }
    size_t read(FILE* fp,uint64_t pos,void* dst,size_t len) const {
        if(pos>=size || !len) return 0;
        auto it=std::upper_bound(runs.begin(),runs.end(),pos,
                    [](uint64_t x,const Run& r){return x<r.end;});
        auto out=static_cast<unsigned char*>(dst);
        size_t done=0;
        while(done<len && it!=runs.end()){
            const uint64_t offset=it->offset+(pos-it->start);
            const size_t n=std::min<size_t>(len-done,it->end-pos);
            if(it->literal) std::memcpy(out+done,bytes.data()+offset,n);
            else {
#ifdef _WIN32
                if(_fseeki64(fp,static_cast<int64_t>(offset),SEEK_SET)!=0) return done;
#else
                if(fseeko(fp,static_cast<off_t>(offset),SEEK_SET)!=0) return done;
#endif
                size_t got=std::fread(out+done,1,n,fp);
                if(got!=n) return done+got;
            }
            done+=n;
            pos+=n;
            ++it;
        }
        return done;
    }
};
inline Archive maps[2];
inline std::filesystem::path generation;
inline const Archive* lookup(const std::filesystem::path& p) {
#ifdef _WIN32
    if(generation.empty() || _wcsicmp(p.parent_path().c_str(),generation.c_str()))return nullptr;
    auto n=p.filename();
    if(!_wcsicmp(n.c_str(),L"Layer01.Arch02"))return &maps[0];
    if(!_wcsicmp(n.c_str(),L"Layer02.Arch02") && maps[1].size)return &maps[1];
#else
    if (!generation.empty() && p.parent_path() == generation && p.filename() == "Layer01.Arch02") return &maps[0];
#endif
    return nullptr;
}
}
