// Offline comparison of interrupted/reused production decoders against a fresh decoder.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#include "audio/xma_decoder.h"
#include "core/log.h"
namespace logx { void Write(Level,const char*,...) {} }
int main(int argc,char** argv) {
    if(argc!=6)return 2;
    const auto offset=std::strtoull(argv[2],nullptr,0),bytes=std::strtoull(argv[3],nullptr,0);
    const auto rate=unsigned(std::strtoul(argv[4],nullptr,0)),channels=unsigned(std::strtoul(argv[5],nullptr,0));
    if(!bytes||bytes%2048||bytes>1024*1024||!rate||!channels||channels>8)return 2;
    std::ifstream f(argv[1],std::ios::binary|std::ios::ate);
    if(!f||offset>uint64_t(f.tellg())||bytes>uint64_t(f.tellg())-offset)return 2;
    std::vector<uint8_t> input(bytes);f.seekg(offset);if(!f.read(reinterpret_cast<char*>(input.data()),bytes))return 2;
    const auto decode=[&](audio::XmaDecoder& d){std::vector<float> pcm;for(size_t p=0;p<input.size();p+=2048)d.Packet(input.data()+p,pcm);d.Flush(pcm);return pcm;};
    audio::XmaDecoder fresh(rate,channels);const auto expected=decode(fresh);
    if(expected.empty()||std::none_of(expected.begin(),expected.end(),[](float v){return v!=0;}))return 3;
    const auto same=[&](const auto& pcm){return pcm.size()==expected.size()&&!std::memcmp(pcm.data(),expected.data(),pcm.size()*sizeof(float));};
    unsigned changed_without_reset=0,cases=0;
    for(size_t cut:{size_t(1),size_t(2),input.size()/2048}) {
        if(cut>input.size()/2048)continue;
        audio::XmaDecoder reset(rate,channels),uncancelled(rate,channels);std::vector<float> discarded;
        for(size_t p=0;p<cut*2048;p+=2048){reset.Packet(input.data()+p,discarded);uncancelled.Packet(input.data()+p,discarded);}
        reset.Reset();
        if(!same(decode(reset))){std::fprintf(stderr,"FAIL: reset differs from fresh at cut=%zu\n",cut);return 1;}
        if(!same(decode(uncancelled)))++changed_without_reset;
        ++cases;
    }
    std::printf("PASS: %u interrupted/reused decoders match fresh PCM exactly; %u differ without reset; fresh_frames=%zu\n",cases,changed_without_reset,expected.size()/channels);
}
