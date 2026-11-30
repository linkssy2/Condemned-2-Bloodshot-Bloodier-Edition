// Exercise the production Packet/Flush/Append code with deterministic decoded frames.
// No audio device, live game, or user asset is accessed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
#define private public
#include "audio/xma_decoder.h"
#undef private
#include "core/log.h"
namespace logx { void Write(Level, const char*, ...) {} }
#include "../sdk/runtime/audio/xma_decoder.cpp"

namespace {
unsigned checks=0, sends=0, receives=0, unrefs=0, flushes=0, pending=0;
bool full_once=false, allocation_failure=false, saw_null=false;
std::array<uint8_t,audio::XmaDecoder::kPacketBytes> compressed{};
std::array<float,5> left{-1.4f,-1.f,-.5f,0.f,1.4f},right{.2f,1.f,.25f,-.25f,2.f};
std::array<uint8_t*,2> planes{reinterpret_cast<uint8_t*>(left.data()),reinterpret_cast<uint8_t*>(right.data())};
AVFrame decoded{};
void Check(bool condition,const char* what) {
    ++checks;
    if(!condition){std::fprintf(stderr,"FAIL %u: %s\n",checks,what);std::exit(1);}
}
int NewPacket(AVPacket* packet,int bytes) {
    Check(bytes==compressed.size(),"production packet remains exactly 2048 bytes");
    if(allocation_failure)return AVERROR(ENOMEM);
    packet->data=compressed.data();packet->size=bytes;return 0;
}
void Unref(AVPacket*) { ++unrefs; }
int Send(AVCodecContext*,const AVPacket* packet) {
    ++sends;saw_null|=!packet;
    if(full_once){full_once=false;return AVERROR(EAGAIN);}
    ++pending;return 0;
}
int Receive(AVCodecContext*,AVFrame* frame) {
    ++receives;
    if(!pending)return AVERROR(EAGAIN);
    --pending;*frame=decoded;return 0;
}
void Flush(AVCodecContext*) { ++flushes; pending=0; }
}

int main() {
    _putenv_s("XEX_TRACE_AUDIO_GRAPH","");
    audio::XmaDecoder decoder(44100,2);
    auto& d=*decoder.impl_;
    d.Close(); // Release any real codec allocation before installing the fixture.
    audio::Av fake{};fake.av_new_packet=NewPacket;fake.av_packet_unref=Unref;
    fake.avcodec_send_packet=Send;fake.avcodec_receive_frame=Receive;fake.avcodec_flush_buffers=Flush;
    AVFrame frame{};AVPacket packet{};
    d.av=&fake;d.frame=&frame;d.packet=&packet;
    decoded.format=AV_SAMPLE_FMT_FLTP;decoded.nb_samples=int(left.size());
    decoded.ch_layout.nb_channels=2;decoded.extended_data=planes.data();
    std::array<uint8_t,audio::XmaDecoder::kPacketBytes> input{};input[0]=8;input[17]=93;
    std::vector<float> floating{42.f};std::vector<int16_t> legacy{123};
    decoder.Packet(input.data(),floating);
    decoder.Packet(input.data(),legacy);
    Check(floating.size()==11&&floating.front()==42.f&&legacy.size()==11&&legacy.front()==123,
          "both public packet overloads append their interleaved samples");
    for(size_t i=0;i<left.size();++i)for(size_t c=0;c<2;++c){
        const float source=c?right[i]:left[i];const auto at=1+i*2+c;
        Check(floating[at]==source,"float output preserves original sample and channel ordering");
        Check(legacy[at]==int16_t(std::clamp(source,-1.f,1.f)*32767.f),"legacy native output keeps exact clamp and scale");
    }
    Check(std::abs(floating[9]*.25f-.35f)<1e-6f&&
          std::abs(float(legacy[9])/32768.f*.25f-.35f)>.09f,
          "1.4 decoded peak survives later quarter gain instead of being irreversibly clipped");
    Check(compressed==input&&d.last_input==input.data()&&d.last_packet==2&&unrefs==2,
          "packet copy, latest-input identity, ordinal and unref behavior are retained");
    const auto size=floating.size();const auto sent=sends;
    pending=1;full_once=true;decoder.Packet(input.data(),floating);
    Check(sends==sent+2&&floating.size()==size+20&&!pending,"full decoder drains, resends once, and keeps both frames");
    const auto prior=floating.size();decoder.Flush(floating);
    Check(saw_null&&flushes==1&&!d.draining&&floating.size()==prior+10,"float Flush drains held samples and resets stream");
    for(size_t i=0;i<10;++i)Check(floating[prior+i]==floating[1+i],"Flush uses the same lossless float conversion");
    const auto old_legacy=legacy.size();decoder.Flush(legacy);
    Check(flushes==2&&legacy.size()==old_legacy+10,"legacy Flush still emits the same sample count");
    for(size_t i=0;i<10;++i)Check(legacy[old_legacy+i]==legacy[1+i],"legacy Flush conversion remains unchanged");
    decoder.Packet(input.data(),floating);
    Check(!d.draining&&!pending,"a packet after Flush continues through the normal input path");
    decoded.ch_layout.nb_channels=1;
    std::vector<float> mono;decoder.Packet(input.data(),mono);
    for(size_t i=0;i<left.size();++i)Check(mono[i*2]==left[i]&&mono[i*2+1]==left[i],"existing last-plane duplication remains unchanged");
    decoded.format=AV_SAMPLE_FMT_S16;const auto mono_size=mono.size();decoder.Packet(input.data(),mono);
    Check(mono.size()==mono_size,"unsupported decoded format appends nothing");
    allocation_failure=true;const auto before_send=sends,before_unref=unrefs;decoder.Packet(input.data(),mono);
    Check(sends==before_send&&unrefs==before_unref&&mono.size()==mono_size,"packet allocation failure preserves recovery path and output");
    pending=1;d.draining=true;const auto reset_sends=sends,reset_receives=receives,reset_flushes=flushes;
    decoder.Reset();
    Check(!pending&&!d.draining&&!d.last_input&&flushes==reset_flushes+1,
          "cancellation discards pending decoder state and clears stream metadata");
    Check(sends==reset_sends&&receives==reset_receives&&mono.size()==mono_size,
          "cancellation does not drain or append cancelled audio");
    allocation_failure=false;decoded.format=AV_SAMPLE_FMT_FLTP;
    const auto replaced=floating.size();decoder.Packet(input.data(),floating);decoder.Flush(floating);
    Check(floating.size()==replaced+20,"replacement stream decodes and drains after cancellation");
    d.av=nullptr;d.frame=nullptr;d.packet=nullptr;
    std::vector<float> silent{9.f};std::vector<int16_t> silent16{9};
    decoder.Packet(input.data(),silent);decoder.Packet(input.data(),silent16);
    Check(silent.size()==2049&&silent16.size()==2049,"missing codec gives identical fallback frame counts");
    Check(silent.front()==9&&silent16.front()==9&&std::all_of(silent.begin()+1,silent.end(),[](float x){return x==0;})&&
          std::all_of(silent16.begin()+1,silent16.end(),[](int16_t x){return x==0;}),"both missing-codec paths append only silence");
    decoder.Flush(silent);decoder.Flush(silent16);
    decoder.Reset();
    Check(silent.size()==2049&&silent16.size()==2049,"missing-codec Flush remains a no-op");
    std::printf("PASS: %u production XMA float/legacy packet, drain and recovery checks; no audio device or game mutation\n",checks);
}
