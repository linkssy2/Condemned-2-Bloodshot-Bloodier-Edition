// Compare both production output contracts on a bounded original XMA asset.
// This reads files only and never opens an audio device.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include "audio/xma_decoder.h"
#include "core/log.h"
namespace logx {
void Write(Level,const char* fmt,...) {
    va_list args;va_start(args,fmt);std::vfprintf(stderr,fmt,args);va_end(args);std::fputc('\n',stderr);
}
}
int main(int argc,char** argv) {
    if(argc!=6)return 2;
    const auto offset=std::strtoull(argv[2],nullptr,0),bytes=std::strtoull(argv[3],nullptr,0);
    const auto rate=unsigned(std::strtoul(argv[4],nullptr,0)),channels=unsigned(std::strtoul(argv[5],nullptr,0));
    if(!bytes||bytes%audio::XmaDecoder::kPacketBytes||bytes>1024*1024||!rate||!channels||channels>8)return 2;
    std::ifstream file(argv[1],std::ios::binary|std::ios::ate);
    if(!file||offset>uint64_t(file.tellg())||bytes>uint64_t(file.tellg())-offset)return 2;
    std::vector<uint8_t> data(bytes);file.seekg(offset);
    if(!file.read(reinterpret_cast<char*>(data.data()),data.size()))return 2;
    audio::XmaDecoder floating(rate,channels),legacy(rate,channels);
    std::vector<float> pcm;std::vector<int16_t> pcm16;
    for(size_t at=0;at<data.size();at+=audio::XmaDecoder::kPacketBytes){
        floating.Packet(data.data()+at,pcm);legacy.Packet(data.data()+at,pcm16);
        if(pcm.size()!=pcm16.size()){std::fprintf(stderr,"FAIL packet output lengths differ\n");return 1;}
        std::printf("packet=%zu frames=%zu\n",at/audio::XmaDecoder::kPacketBytes,pcm.size()/channels);
    }
    const auto before_flush=pcm.size();floating.Flush(pcm);legacy.Flush(pcm16);
    if(pcm.size()!=pcm16.size()){std::fprintf(stderr,"FAIL drain output lengths differ\n");return 1;}
    size_t clipped=0,nonfinite=0,mismatches=0,nonzero=0;
    double peak=0,legacy_peak=0,quarter_peak=0,old_quarter_peak=0,quarter_error=0;
    for(size_t i=0;i<pcm.size();++i){
        const float value=pcm[i];
        if(!std::isfinite(value)){++nonfinite;continue;}
        clipped+=std::abs(value)>1;nonzero+=value!=0;
        peak=std::max(peak,double(std::abs(value)));
        const double old=pcm16[i]/32768.0;
        legacy_peak=std::max(legacy_peak,std::abs(old));quarter_peak=std::max(quarter_peak,std::abs(value*.25));
        old_quarter_peak=std::max(old_quarter_peak,std::abs(old*.25));
        quarter_error=std::max(quarter_error,std::abs(value*.25-old*.25));
        mismatches+=pcm16[i]!=int16_t(std::clamp(value,-1.f,1.f)*32767.f);
    }
    std::printf("asset=%s offset=0x%llX bytes=%llu rate=%u channels=%u frames=%zu flush_frames=%zu nonzero=%zu float_peak=%.9g legacy_peak=%.9g preclamp_over=%zu nonfinite=%zu legacy_mismatches=%zu quarter_gain_peak=%.9g old_quarter_gain_peak=%.9g max_quarter_gain_loss=%.9g\n",
        argv[1],offset,bytes,rate,channels,pcm.size()/channels,(pcm.size()-before_flush)/channels,nonzero,peak,legacy_peak,clipped,nonfinite,mismatches,quarter_peak,old_quarter_peak,quarter_error);
    return !nonzero||nonfinite||mismatches?1:0;
}
