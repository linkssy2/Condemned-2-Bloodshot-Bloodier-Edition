#include <array>
#include <cstdarg>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include "xdk/hle.h"
#undef HLE_FUNC
#define HLE_FUNC(name) static uint64_t hle_##name(PPCContext& ctx,const ::kernel::Args& a)
#include "../sdk/runtime/xdk/xaudio.cpp"
namespace {std::vector<std::string> records;unsigned checks=0;}
namespace kernel {
uint8_t* g_base=nullptr;
uint64_t CallGuest(PPCContext&,uint32_t,const uint32_t*,size_t){std::abort();}
}
namespace mem {
bool IsCommitted(uint32_t p){return p>0&&p<0x8000;}
void FreeSystem(uint32_t){}
uint32_t AllocSystem(uint32_t,uint32_t){std::abort();}
}
namespace logx {
void Write(Level,const char* fmt,...){char b[8192];va_list a;va_start(a,fmt);std::vsnprintf(b,sizeof b,fmt,a);va_end(a);records.emplace_back(b);}
}
namespace audio {
struct XmaDecoder::Impl {};
unsigned reset_calls=0;
XmaDecoder::XmaDecoder(uint32_t,uint32_t):impl_(std::make_unique<Impl>()){}
XmaDecoder::~XmaDecoder()=default;
void XmaDecoder::Packet(const uint8_t*,std::vector<int16_t>&){std::abort();}
void XmaDecoder::Flush(std::vector<int16_t>&){std::abort();}
void XmaDecoder::Packet(const uint8_t*,std::vector<float>& pcm){pcm.push_back(.25f);}
void XmaDecoder::Flush(std::vector<float>& pcm){pcm.push_back(.5f);}
void XmaDecoder::Reset(){++reset_calls;}
}
namespace {
void Check(bool ok,const char* what){++checks;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",checks,what);std::exit(1);}}
bool Has(const char* text){return std::any_of(records.begin(),records.end(),[&](const auto& s){return s.find(text)!=std::string::npos;});}
}
int main(){
    using namespace xaudio;
    std::array<uint8_t,0x8000> memory{};kernel::g_base=memory.data();
    const float nan=std::numeric_limits<float>::quiet_NaN();
    std::array<float,8> signal{0,.5f,1,-1,1.25f,-.25f,nan,0};const auto original=signal;
    AudioSignalHistory history;auto stats=history.Read(signal.data(),4,2,1);
    Check(stats.peak==1.25f&&stats.over==1&&stats.rails==3&&stats.nonfinite==1,"finite peak, over-full-scale and near-rail are distinct");
    Check(stats.boundary==0&&stats.interior==1.5f,"interior discontinuity is channel-local and excludes first boundary");
    Check(std::memcmp(signal.data(),original.data(),sizeof signal)==0,"metrics never modify samples including NaN bits");
    std::array<float,4> next{1,.5f,0,.25f};stats=history.Read(next.data(),2,2,2);
    Check(stats.boundary==.5f,"finite boundary tracked independently from NaN channel");
    stats=history.Read(next.data(),2,2,4);Check(stats.boundary==0,"nonconsecutive blocks cannot create a fake boundary event");
    stats=history.Read(next.data(),4,1,5);Check(stats.boundary==0,"channel layout change resets boundary");
    history.Read(nullptr,0,0,6);Check(history.channels==0,"empty input invalidates old boundary");

    for(uint32_t i=0;i<1024;++i){PF(0x100+i*4,.99f);PF(0x1200+i*4,.8f);}
    auto prepare=[] {
        g_order.clear();g_voices.clear();g_done.clear();g_master=nullptr;g_submix_order_dirty=true;
        auto sub=std::make_unique<Voice>();sub->handle=0x3000;sub->channels=1;sub->volume=2;sub->mix.resize(kFrame);sub->outputs.push_back({nullptr,{{0,0,1,{}}}});
        Voice* sink=sub.get();g_voices[sub->handle]=std::move(sub);
        for(uint32_t i=0;i<2;++i){auto v=std::make_unique<Voice>();v->handle=0x1000+i*0x1000;v->source=true;v->started=true;v->type=kTypeFloat;
            v->volume=i?1.f:.25f;v->packets.push_back({i?0x1200u:0x100u,4096,0,0,0,0xA0+i});v->outputs.push_back({sink,{{0,0,1,{}}}});
            g_order.push_back(v.get());g_voices[v->handle]=std::move(v);}
        g_order.push_back(sink);auto master=std::make_unique<Voice>();master->handle=0x4000;master->volume=.5f;g_master=master.get();g_voices[master->handle]=std::move(master);
    };
    PPCContext ctx{};std::array<float,kFrame*kMasterChannels> baseline{},observed{};
    prepare();g_graph_active=false;MixFrame(ctx,baseline.data());
    // A bus created later may feed an existing bus (ambient/effect routing).
    prepare();
    auto late=std::make_unique<Voice>();late->handle=0x5000;late->channels=1;late->mix.resize(kFrame);
    late->outputs.push_back({g_voices[0x3000].get(),{{0,0,1,{}}}});
    g_voices[0x1000]->outputs[0].dest=late.get();g_order.push_back(late.get());g_voices[late->handle]=std::move(late);
    MixFrame(ctx,observed.data());
    Check(std::memcmp(baseline.data(),observed.data(),sizeof baseline)==0,"later-created submix must reach earlier downstream bus in the same block");
    Check(g_submix_order.size()==2&&g_submix_order[0]->handle==0x5000&&g_submix_order[1]->handle==0x3000,"bus processing follows sends, not allocation order");
    auto& upstream=*g_voices[0x5000];auto& downstream=*g_voices[0x3000];
    ReplaceOutputs(upstream,upstream.outputs);
    Check(!g_submix_order_dirty,"same-route volume updates do not rebuild graph");
    ReplaceOutputs(upstream,DefaultOutputs(1));
    ReplaceOutputs(downstream,{{&upstream,{{0,0,1,{}}}}});UpdateSubmixOrder();
    Check(g_submix_order.size()==2&&g_submix_order[0]==&downstream&&g_submix_order[1]==&upstream,"rerouting reverses bus schedule immediately");
    ReplaceOutputs(upstream,{{&downstream,{{0,0,1,{}}}}});UpdateSubmixOrder();
    Check(g_submix_order.size()==2&&g_submix_order[0]!=g_submix_order[1],"cyclic sends remain bounded without duplicate processing");
    Remove(0x5000);UpdateSubmixOrder();
    Check(g_submix_order.size()==1&&g_submix_order[0]==&downstream&&downstream.outputs.empty(),"removal clears cached and incoming references");
    prepare();MixFrame(ctx,baseline.data());
    const auto position=g_voices[0x1000]->frame;const auto played=g_voices[0x1000]->played;
    prepare();g_graph_active=true;AudioGraphBlock graph;graph.index=1;const auto memory_before=memory;
    MixFrame(ctx,observed.data(),nullptr,&graph);
    Check(std::memcmp(baseline.data(),observed.data(),sizeof baseline)==0,"production mixing byte-identical with graph observations enabled");
    Check(memory==memory_before&&g_voices[0x1000]->frame==position&&g_voices[0x1000]->played==played&&g_done.empty(),"observation preserves guest data, playback position and callbacks");
    Check(graph.source_peak.handle==0x1000&&graph.source_peak.input.peak==.99f&&graph.source_peak.output.peak==.99f*.25f,"raw source rail/peak precedes quarter-volume attenuation");
    Check(graph.submix.handle==0x3000&&graph.submix.input.peak==(.99f*.25f+.8f)&&graph.submix.output.peak==2*(.99f*.25f+.8f),"submix summation and gain measured separately");
    Check(graph.master_input.peak==graph.submix.output.peak&&graph.master_output.peak==baseline[0]&&graph.master_output.over==kFrame,"master input/output expose summation clipping before device clamp");
    Check(graph.source_peak.packet==0x100&&graph.source_peak.packet_end==0x100&&graph.source_peak.bytes==4096&&graph.source_peak.context==0xA0,"selected source retains packet identity across render");
    uint64_t hash=14695981039346656037ull;for(uint32_t i=0;i<64;++i){hash^=memory[0x100+i];hash*=1099511628211ull;}
    Check(graph.source_peak.hash==hash&&graph.source_peak.hash_bytes==64&&graph.source_peak.packet_host==uintptr_t(memory.data()+0x100),"bounded packet fingerprint matches unchanged first64 bytes");
    Check(graph.source_peak.route_count==1&&graph.source_peak.routes[0].destination==0x3000&&graph.source_peak.routes[0].target==1,"route records preserve contributor destination/channel/gain");
    Voice invalid;invalid.packets.push_back({0xFFFFFFF0,64});Check(GraphVoice(invalid).hash_bytes==0,"overflow packet range is not read");
    invalid.packets.front()={0x7FF0,64};Check(GraphVoice(invalid).hash_bytes==0,"unmapped packet tail is not read");
    Voice many;many.outputs.push_back({nullptr,{}});for(unsigned i=0;i<40;++i)many.outputs[0].map.push_back({0,0,float(i),{}});
    AudioGraphVoice map;GraphRoutes(many,map);Check(map.route_count==32&&map.route_total==40,"route truncation explicit and bounded");

    Voice resampled;resampled.source=true;resampled.type=kTypeFloat;resampled.rate=44100;resampled.volume=.25f;resampled.packets.push_back({0x100,4096});
    Voice untraced;untraced.source=true;untraced.type=kTypeFloat;untraced.rate=44100;untraced.volume=.25f;untraced.packets.push_back({0x100,4096});
    std::array<float,kFrame> raw{},a{},b{};RenderSource(untraced,a.data());RenderSource(resampled,b.data(),raw.data());
    Check(std::memcmp(a.data(),b.data(),sizeof a)==0&&raw[0]==.99f&&resampled.frame==untraced.frame,"resampling rounding and phase unchanged by raw observation");
    Voice xma;xma.source=true;xma.type=kTypeXma;xma.volume=.25f;xma.channels=2;
    xma.packets.push_back({0x100,2048});xma.pcm.resize((kFrame+1)*2);
    for(uint32_t i=0;i<=kFrame;++i){xma.pcm[i*2]=1.68892f;xma.pcm[i*2+1]=-1.41743f;}
    const auto decoded=xma.pcm;std::array<float,kFrame*2> xma_out{},xma_raw{};
    RenderSource(xma,xma_out.data(),xma_raw.data());
    for(uint32_t i=0;i<kFrame;++i){
        Check(xma_out[i*2]==1.68892f*.25f&&xma_out[i*2+1]==-1.41743f*.25f,"XMA over-full-scale samples reach game volume without earlier S16 clamp");
        Check(xma_raw[i*2]==1.68892f&&xma_raw[i*2+1]==-1.41743f,"raw XMA graph preserves original signed decode peaks");
    }
    Check(xma.pcm==decoded&&xma.frame==kFrame&&xma.played==kFrame&&xma.packets.size()==1,"float XMA playback preserves PCM, frame, queue and sample count");
    Voice packet;packet.packets.push_back({0x100,4,1,2});packet.frame=4;
    Check(NextPacket(packet)&&packet.trace_ends==1&&packet.trace_loops==1&&packet.frame==2,"loop diagnostic preserves native loop restart");
    Check(!NextPacket(packet)&&packet.trace_ends==2&&packet.trace_loops==1,"packet exhaustion counted without changing completion");
    auto& actual=*g_voices[0x1000];actual.started=false;
    Check(Start(actual.handle,0)==0&&actual.started&&actual.trace_starts==1,"start observed with original result");
    Check(Start(actual.handle,0)==0&&actual.trace_starts==1,"already-running start not invented twice");
    ctx.r[3]=actual.handle;ctx.r[4]=0;ctx.r[5]=1;ctx.r[6]=1;ctx.r[7]=0x40;PF(0x40,-3.5f);
    Check(hle_XAudioVoice_SetEffectParam(ctx,kernel::Args{ctx})==0,"ignored custom scalar parameter still succeeds");
    Check(actual.trace_param_mask==2&&actual.trace_params[1].bits==R32(0x40)&&actual.trace_params[1].readable&&actual.volume==.25f,"type1 reads validated float pointer and never applies parameter");
    for(unsigned i=0;i<80;++i){PF(0x40,float(i));hle_XAudioVoice_SetEffectParam(ctx,kernel::Args{ctx});}
    Check(g_graph_param_count==64&&g_graph_param_total==64&&actual.trace_params[1].bits==R32(0x40),"first64 baseline cap retains latest per-voice late values");
    ctx.r[7]=0xFFFFFFFE;hle_XAudioVoice_SetEffectParam(ctx,kernel::Args{ctx});
    Check(!actual.trace_params[1].readable&&actual.trace_params[1].bits==0,"invalid scalar pointer reported without dereference");
    ctx.r[5]=7;ctx.r[7]=0x40;hle_XAudioVoice_SetEffectParam(ctx,kernel::Args{ctx});
    Check(actual.trace_param_mask==2,"unrequested parameter indices leave snapshot bounded");
    ctx.r[3]=actual.handle;Check(hle_XAudioSourceVoice_FlushPackets(ctx,kernel::Args{ctx})==0&&actual.packets.empty()&&actual.frame==0&&actual.trace_flushes==1,"flush lifecycle unchanged and counted");

    records.clear();AudioGraphTrace trace(0);graph.source_peak.params=actual.trace_params;graph.source_peak.param_mask=actual.trace_param_mask;
    trace.Record(graph,.1);Check(records.empty(),"no per-block log storm");trace.Record(graph,1.1);
    Check(records.size()==3&&Has("master_in_peak=")&&Has("source_peak: voice=00001000")&&Has("submix: voice=00003000")&&Has("param1/effect0="),"one summary and selected metadata per-second");
    Check(!Has("source_jump:"),"same source peak/jump candidate deduplicated");
    const auto count=records.size();trace.Record(graph,301);Check(records.size()==count&&!trace.Active(300),"trace expires at300seconds");
    records.clear();AudioGraphTrace bounded(0);AudioGraphBlock param;param.param_count=64;
    bounded.Record(param,.1);bounded.Record(param,.2);Check(records.size()==64,"parameter baseline lines globally bounded");
    for(unsigned i=1;i<400;++i)bounded.Record({},double(i));
    Check(records.size()<=364,"entire recording has finite300summary bound");
    auto& reused=*g_voices[0x1000];
    reused.type=kTypeXma;reused.channels=1;reused.xma=std::make_unique<audio::XmaDecoder>(44100,1);
    Packet replacement{};replacement.buffer=0x100;replacement.bytes=kXmaPacketBytes;
    reused.packets.push_back(replacement);reused.xma_budget=1;
    Check(XmaReady(reused,1)&&reused.xma_flushed,"old sound has drained tail pending playback");
    const auto reset_before=audio::reset_calls;
    ctx.r[3]=reused.handle;hle_XAudioVoice_Stop(ctx,kernel::Args{ctx});Start(reused.handle,0);
    Check(audio::reset_calls==reset_before&&reused.xma_flushed&&reused.pcm.size()==2,
          "Stop/Start preserves queued compressed stream and delayed samples");
    ctx.r[3]=reused.handle;hle_XAudioSourceVoice_FlushPackets(ctx,kernel::Args{ctx});
    Check(audio::reset_calls==reset_before+1&&!reused.xma_flushed&&reused.pcm.empty(),
          "packet cancellation resets decoder exactly once before reuse");
    reused.packets.push_back(replacement);reused.xma_budget=1;
    Check(XmaReady(reused,1)&&reused.pcm.size()==2&&reused.pcm[1]==.5f,
          "cancelled voice reuse must play the replacement sound's delayed tail");
    g_order.clear();g_voices.clear();g_master=nullptr;
    std::printf("PASS: %u audio graph diagnostic checks\n",checks);
}
