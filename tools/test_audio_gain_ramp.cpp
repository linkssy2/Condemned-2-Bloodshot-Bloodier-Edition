#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include "xdk/hle.h"
#undef HLE_FUNC
#define HLE_FUNC(name) static uint64_t hle_##name(PPCContext& ctx, const ::kernel::Args& a)
#include "../sdk/runtime/xdk/xaudio.cpp"
namespace kernel { uint8_t* g_base=nullptr; }
namespace mem { void FreeSystem(uint32_t) {} }
namespace logx { void Write(Level,const char*,...) {} }
namespace audio {
struct XmaDecoder::Impl {}; XmaDecoder::~XmaDecoder()=default;
void XmaDecoder::Packet(const uint8_t*,std::vector<int16_t>&){std::abort();}
void XmaDecoder::Flush(std::vector<int16_t>&){std::abort();}
void XmaDecoder::Packet(const uint8_t*,std::vector<float>&){std::abort();}
void XmaDecoder::Flush(std::vector<float>&){std::abort();}
void XmaDecoder::Reset(){std::abort();}
}
namespace {
unsigned checks=0;
void Check(bool condition,const char* message){++checks;if(!condition){std::fprintf(stderr,"FAIL %u: %s\n",checks,message);std::exit(1);}}
}
int main(){
    using namespace xaudio;
    Voice source;source.channels=1;source.outputs=DefaultOutputs(1);
    for(auto& map:source.outputs[0].map)map.volume=.75f;
    std::array<float,kFrame> signal;signal.fill(.25f);
    std::vector<float> master(kFrame*kMasterChannels,0);
    Route(source,signal.data(),1,master);
    Check(master.front()==.1875f&&master[(kFrame-1)*kMasterChannels]==.1875f,"initial routing gain has no invented fade-in");
    const float previous=master[(kFrame-1)*kMasterChannels];
    for(auto& map:source.outputs[0].map)map.volume=.25f;
    std::fill(master.begin(),master.end(),0);
    Route(source,signal.data(),1,master);
    const float boundary=std::abs(master.front()-previous);
    std::printf("route change: old-step=0.125 boundary=%.9g endpoint=%.9g\n",boundary,master[(kFrame-1)*kMasterChannels]);
    Check(boundary<=.125f/kFrame+1e-7f,"steady-signal routing change is spread across one block instead of a full boundary step");
    Check(master[(kFrame-1)*kMasterChannels]==.0625f,"routing ramp reaches exact requested target at block end");
    for(uint32_t i=1;i<kFrame;++i)Check(master[i*kMasterChannels]<=master[(i-1)*kMasterChannels]&&
        std::abs(master[i*kMasterChannels]-master[(i-1)*kMasterChannels])<=.125f/kFrame+1e-7f,"routing ramp is monotone with bounded per-sample steps");
    std::fill(master.begin(),master.end(),0);Route(source,signal.data(),1,master);
    for(uint32_t i=0;i<kFrame;++i)Check(master[i*kMasterChannels]==.0625f,"unchanged target remains exact on the next block");
    for(float first:{0.f,.5f,1.f,-1.f}){
        Voice fresh;fresh.outputs=DefaultOutputs(1);for(auto& m:fresh.outputs[0].map)m.volume=first;
        std::fill(master.begin(),master.end(),0);Route(fresh,signal.data(),1,master);
        for(uint32_t s=0;s<kFrame;++s)Check(master[s*kMasterChannels]==.25f*first,"new routes honor exact initial gain including zero and signed gain");
        std::fill(signal.begin(),signal.end(),0);for(auto& m:fresh.outputs[0].map)m.volume=.75f;
        std::fill(master.begin(),master.end(),0);Route(fresh,signal.data(),1,master);
        Check(std::all_of(master.begin(),master.end(),[](float v){return v==0;}),"gain ramp cannot create audio from a silent input");signal.fill(.25f);
    }
    for(uint32_t channels:{1u,2u,6u}){
        Voice volume;volume.volume=.75f;std::vector<float> samples(kFrame*channels,.25f);
        ApplyVolume(volume,samples.data(),channels);
        Check(std::all_of(samples.begin(),samples.end(),[](float v){return v==.1875f;}),"initial source-independent submix/master gain has no fade-in");
        volume.volume=.25f;std::fill(samples.begin(),samples.end(),.25f);ApplyVolume(volume,samples.data(),channels);
        for(uint32_t s=0;s<kFrame;++s)for(uint32_t c=0;c<channels;++c)
            Check(samples[s*channels+c]==.25f*std::lerp(.75f,.25f,float(s+1)/kFrame),"submix/master volume ramps equally across all channels");
        Check(samples.back()==.0625f&&volume.volume==.25f,"rendered target is exact while API target remains unchanged");
        volume.volume=0;std::fill(samples.begin(),samples.end(),.25f);ApplyVolume(volume,samples.data(),channels);
        Check(samples.back()==0&&samples.front()>0,"mute reaches zero at the end of one block");
        std::fill(samples.begin(),samples.end(),.25f);ApplyVolume(volume,samples.data(),channels);
        Check(std::all_of(samples.begin(),samples.end(),[](float v){return v==0;}),"unchanged zero gain remains silent");
    }
    std::array<uint8_t,8192> memory{};kernel::g_base=memory.data();
    constexpr uint32_t pcm=0x100;
    for(uint32_t i=0;i<kFrame*3;++i)PF(pcm+i*4,.25f);
    Voice pcm_source;pcm_source.source=true;pcm_source.type=kTypeFloat;pcm_source.volume=.75f;
    pcm_source.packets.push_back({pcm,kFrame*3*4});
    std::array<float,kFrame> rendered{};RenderSource(pcm_source,rendered.data());
    Check(rendered.front()==.1875f&&rendered.back()==.1875f,"source gain is immediate on first decoded block");
    pcm_source.volume=.25f;RenderSource(pcm_source,rendered.data());
    Check(std::abs(rendered.front()-.1875f)<=.125f/kFrame+1e-7f&&rendered.back()==.0625f,"source volume uses the same bounded linear ramp before effects");
    Check(pcm_source.frame==kFrame*2&&pcm_source.played==kFrame*2&&pcm_source.packets.size()==1&&g_done.empty(),"source ramp preserves decoding position, packet queue and callbacks");
    // Drive the real setters; ordinary positional updates and same-route
    // replacement must keep the last rendered endpoint.
    constexpr uint32_t handle=0x1000;
    auto routed=std::make_unique<Voice>();routed->handle=handle;routed->outputs=DefaultOutputs(1);
    for(auto& m:routed->outputs[0].map)m.volume=.5f;
    auto& actual=*routed;g_voices[handle]=std::move(routed);
    std::fill(master.begin(),master.end(),0);Route(actual,signal.data(),1,master);
    kernel::W8(0x20,1);kernel::W32(0x24,0x30);kernel::W32(0x30,0);kernel::W32(0x34,0x40);
    kernel::W8(0x40,2);kernel::W32(0x44,0x50);
    for(uint32_t i=0;i<2;++i){kernel::W8(0x50+i*8,0);kernel::W8(0x51+i*8,uint8_t(i));PF(0x54+i*8,.25f);}
    PPCContext ctx{};ctx.r[3]=handle;ctx.r[4]=0x20;
    Check(hle_XAudioVoice_SetVoiceOutput(ctx,kernel::Args{ctx})==0,"native whole-map setter accepted");
    std::fill(master.begin(),master.end(),0);Route(actual,signal.data(),1,master);
    Check(master.front()==.25f*std::lerp(.5f,.25f,1.f/kFrame)&&master[(kFrame-1)*kMasterChannels]==.0625f,"same-route replacement preserves smoothing history");
    kernel::W8(0x80,1);kernel::W32(0x84,0x90);kernel::W8(0x90,0);kernel::W32(0x94,0xA0);
    kernel::W8(0xA0,2);kernel::W32(0xA4,0xB0);
    for(uint32_t i=0;i<2;++i){kernel::W8(0xB0+i*8,uint8_t(i));PF(0xB4+i*8,.75f);}
    ctx.r[4]=0x80;Check(hle_XAudioVoice_SetVoiceOutputVolume(ctx,kernel::Args{ctx})==0,"native positional map-volume update accepted");
    std::fill(master.begin(),master.end(),0);Route(actual,signal.data(),1,master);
    Check(master.front()==.25f*std::lerp(.25f,.75f,1.f/kFrame)&&master[(kFrame-1)*kMasterChannels]==.1875f,"positional updates ramp from prior rendered endpoint");
    kernel::W8(0x51,2);ctx.r[4]=0x20;hle_XAudioVoice_SetVoiceOutput(ctx,kernel::Args{ctx});
    std::fill(master.begin(),master.end(),0);Route(actual,signal.data(),1,master);
    Check(master[2]==.0625f&&master[0]==0,"new destination channel starts at target and cannot inherit another route's ramp");
    GainRamp finite;finite.Begin(1);const auto invalid=finite.Begin(std::numeric_limits<float>::quiet_NaN());
    Check(std::isnan(invalid.At(0)),"nonfinite target is preserved for existing diagnostic handling");
    const auto recovered=finite.Begin(.5f);Check(recovered.At(0)==.5f&&recovered.At(kFrame-1)==.5f,"finite target after invalid gain does not retain poisoned ramp state");
    // Fresh positional submixes render silent blocks with their default unity
    // map before the title supplies the sound's actual distance attenuation.
    Voice onset;onset.outputs.push_back({nullptr,{{0,0,1,{}},{1,1,1,{}}}});
    std::array<float,kFrame*2> stereo{};
    for(uint32_t s=0;s<kFrame;++s)stereo[s*2+1]=.5f;
    std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    for(auto& m:onset.outputs[0].map)m.volume=.0000341779f;
    stereo.fill(.5f);std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    std::printf("onset: silent-channel=%.9g continuous-channel=%.9g native-target=%.9g\n",master[0],master[1],.5f*.0000341779f);
    Check(master[0]==.5f*.0000341779f,"first audible mapped input uses native attenuation immediately after silence");
    Check(master[1]==.5f*std::lerp(1.f,.0000341779f,1.f/kFrame),"other continuously audible input retains smooth gain ramp");
    onset.outputs[0].map[0].volume=0;std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    onset.outputs[0].map[0].volume=1;std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    Check(master[0]==.5f/kFrame&&master[(kFrame-1)*kMasterChannels]==.5f,"gain-zero output with nonzero input preserves unmute ramp");
    Voice volume_onset;std::array<float,kFrame> quiet{};ApplyVolume(volume_onset,quiet.data(),1);
    volume_onset.volume=.001f;quiet.fill(.5f);ApplyVolume(volume_onset,quiet.data(),1);
    Check(quiet.front()==.0005f&&quiet.back()==.0005f,"submix/master volume after silent input applies native target immediately");
    volume_onset.volume=0;quiet.fill(.5f);ApplyVolume(volume_onset,quiet.data(),1);
    quiet.fill(.5f);ApplyVolume(volume_onset,quiet.data(),1);volume_onset.volume=1;
    quiet.fill(.5f);ApplyVolume(volume_onset,quiet.data(),1);
    Check(quiet.front()==.5f/kFrame&&quiet.back()==.5f,"submix/master unmute still ramps when input remained nonzero");
    Voice source_onset;source_onset.source=true;source_onset.type=kTypeFloat;source_onset.packets.push_back({pcm,kFrame*6*4});
    for(uint32_t i=kFrame;i<kFrame*6;++i)PF(pcm+i*4,.25f);
    for(uint32_t i=0;i<kFrame;++i)PF(pcm+i*4,0);
    RenderSource(source_onset,quiet.data());source_onset.volume=.001f;RenderSource(source_onset,quiet.data());
    Check(quiet.front()==.00025f&&quiet.back()==.00025f,"decoded source onset after an entirely silent block honors target immediately");
    source_onset.volume=0;RenderSource(source_onset,quiet.data());RenderSource(source_onset,quiet.data());
    source_onset.volume=1;RenderSource(source_onset,quiet.data());
    Check(quiet.front()==.25f/kFrame&&quiet.back()==.25f,"source unmute still ramps when decoded input remained nonzero");
    onset.outputs[0].map[0].volume=1;stereo.fill(std::numeric_limits<float>::quiet_NaN());
    std::fill(master.begin(),master.end(),0);Route(onset,stereo.data(),2,master);
    Check(onset.outputs[0].map[0].gain.initialized,"nonfinite input is not misclassified as silence");
    g_voices.clear();
    std::printf("PASS: %u production audio gain checks\n",checks);
}
