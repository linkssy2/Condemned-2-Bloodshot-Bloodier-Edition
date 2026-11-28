#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "core/log.h"

namespace xaudio {
struct AudioSignalStats {
    float peak=0, boundary=0, interior=0;
    uint32_t over=0, rails=0, nonfinite=0;
    float Jump() const {return std::max(boundary,interior);}
};
struct AudioSignalHistory {
    std::array<float,8> last{};
    uint64_t block=0;
    uint32_t channels=0;
    AudioSignalStats Read(const float* samples,uint32_t frames,uint32_t count,uint64_t current) {
        AudioSignalStats result;
        if(!samples||!frames||!count||count>last.size()){channels=0;return result;}
        for(uint32_t c=0;c<count;++c) {
            const float first=samples[c];
            if(block&&current==block+1&&channels==count&&std::isfinite(first)&&std::isfinite(last[c]))
                result.boundary=std::max(result.boundary,std::abs(first-last[c]));
            for(uint32_t s=0;s<frames;++s) {
                const float value=samples[size_t(s)*count+c];
                if(!std::isfinite(value)){++result.nonfinite;continue;}
                const float magnitude=std::abs(value);
                result.peak=std::max(result.peak,magnitude);
                result.over+=magnitude>1;
                result.rails+=magnitude>=32767.f/32768.f;
                if(s&&std::isfinite(samples[size_t(s-1)*count+c]))
                    result.interior=std::max(result.interior,std::abs(value-samples[size_t(s-1)*count+c]));
            }
            last[c]=samples[size_t(frames-1)*count+c];
        }
        block=current;channels=count;return result;
    }
};
struct AudioGraphRoute {uint32_t destination=0,in=0,out=0;float from=0,target=0;};
struct AudioGraphParam {uint32_t voice=0,channels=0,effect=0,param=0,pointer=0,bits=0;bool readable=false;};
struct AudioGraphVoice {
    uint32_t handle=0,type=0,channels=0,rate=0,packet=0,packet_end=0,bytes=0,context=0,hash_bytes=0;
    uint32_t starts=0,ends=0,loops=0,flushes=0,queued=0,route_count=0,route_total=0;
    uintptr_t decoder=0,packet_host=0;
    uint64_t hash=0;
    double frame=0,frame_end=0;
    float gain=0;
    bool effect=false;
    AudioSignalStats input,output;
    std::array<AudioGraphRoute,32> routes{};
    std::array<AudioGraphParam,7> params{};
    uint32_t param_mask=0;
};
struct AudioGraphBlock {
    uint64_t index=0;
    AudioGraphVoice source_peak,source_jump,submix;
    AudioSignalStats master_input,master_output;
    std::array<AudioGraphParam,64> params{};
    uint32_t param_count=0;
    void Source(const AudioGraphVoice& v) {
        if(!source_peak.handle||std::max(v.input.peak,v.output.peak)>std::max(source_peak.input.peak,source_peak.output.peak))source_peak=v;
        if(!source_jump.handle||std::max(v.input.Jump(),v.output.Jump())>std::max(source_jump.input.Jump(),source_jump.output.Jump()))source_jump=v;
    }
    void Submix(const AudioGraphVoice& v) {
        if(!submix.handle||std::max(v.input.peak,v.output.peak)>std::max(submix.input.peak,submix.output.peak))submix=v;
    }
};

// Opt-in observations only: retain one complete peak block per second plus
// its largest source discontinuity candidate. These are candidates, not proof
// that a gunshot transient is corrupt. All logging runs after audio locks.
struct AudioGraphTrace {
    static bool Enabled() {static const bool enabled=diag::Requested("XEX_TRACE_AUDIO_GRAPH");return enabled;}
    static double Now() {return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
    explicit AudioGraphTrace(double now):begun(now),window(now){}
    bool Active(double now) const {return lines<300&&now-begun<300;}
    void Record(const AudioGraphBlock& block,double now) {
        if(!Active(now))return;
        for(uint32_t i=0;i<std::min<uint32_t>(block.param_count,block.params.size())&&param_lines<64;++i,++param_lines) {
            const auto& p=block.params[i];
            LOGR("audio graph param: voice=%08X channels=%u effect=%u param=%u type=1 pointer=%08X readable=%u bits=%08X ignored=1",
                 p.voice,p.channels,p.effect,p.param,p.pointer,unsigned(p.readable),p.bits);
        }
        if(!blocks||block.master_output.peak>peak.master_output.peak||block.master_output.nonfinite>peak.master_output.nonfinite)peak=block;
        ++blocks;over+=block.master_output.over;nonfinite+=block.master_output.nonfinite;
        if(now-window<1)return;
        LOGR("audio graph: blocks=%u span=%.3f event_block=%llu master_in_peak=%g master_out_peak=%g master_boundary=%g master_interior=%g window_over=%llu window_nonfinite=%llu",
             blocks,now-window,static_cast<unsigned long long>(peak.index),peak.master_input.peak,peak.master_output.peak,
             peak.master_output.boundary,peak.master_output.interior,static_cast<unsigned long long>(over),static_cast<unsigned long long>(nonfinite));
        Voice("source_peak",peak.source_peak);
        if(peak.source_jump.handle!=peak.source_peak.handle)Voice("source_jump",peak.source_jump);
        Voice("submix",peak.submix);
        ++lines;blocks=0;over=nonfinite=0;window=now;peak={};
    }
private:
    static void Voice(const char* stage,const AudioGraphVoice& v) {
        if(!v.handle)return;
        std::string routes;char row[96];
        for(uint32_t i=0;i<v.route_count&&i<v.routes.size();++i) {
            const auto& r=v.routes[i];
            std::snprintf(row,sizeof row," %08X:%u>%u:%g>%g",r.destination,r.in,r.out,r.from,r.target);routes+=row;
        }
        for(uint32_t i=0;i<v.params.size();++i)if(v.param_mask&(1u<<i)) {
            const auto& p=v.params[i];
            std::snprintf(row,sizeof row," param%u/effect%u=%08X/read%u",i,p.effect,p.bits,unsigned(p.readable));routes+=row;
        }
        LOGR("audio graph %s: voice=%08X type=%u channels=%u rate=%u decoder=%p packet=%08X packet_host=%p end_packet=%08X bytes=%u context=%08X hash64=%016llX hash_bytes=%u frame=%.3f>%.3f queued=%u starts=%u ends=%u loops=%u flushes=%u gain=%g effect=%u | pre peak=%g boundary=%g interior=%g rails=%u over=%u nonfinite=%u | post peak=%g boundary=%g interior=%g rails=%u over=%u nonfinite=%u | routes=%u/%u%s",
             stage,v.handle,v.type,v.channels,v.rate,reinterpret_cast<void*>(v.decoder),v.packet,reinterpret_cast<void*>(v.packet_host),v.packet_end,
             v.bytes,v.context,static_cast<unsigned long long>(v.hash),v.hash_bytes,v.frame,v.frame_end,v.queued,v.starts,v.ends,v.loops,v.flushes,v.gain,unsigned(v.effect),
             v.input.peak,v.input.boundary,v.input.interior,v.input.rails,v.input.over,v.input.nonfinite,
             v.output.peak,v.output.boundary,v.output.interior,v.output.rails,v.output.over,v.output.nonfinite,v.route_count,v.route_total,routes.c_str());
    }
    double begun,window;
    uint32_t lines=0,blocks=0,param_lines=0;
    uint64_t over=0,nonfinite=0;
    AudioGraphBlock peak;
};
}
