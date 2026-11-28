#include "native_video_frames.h"
#include "xdk/graphics_sync.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <mutex>

namespace {
bool Trace() { static const bool value=diag::Requested("C2_VIDEO_TRACE");return value; }
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
struct Entry { uint32_t object=0;unsigned decoded=0,bindings=0; };
std::array<Entry,32> entries{};
std::mutex trace_lock;

void Record(uint32_t object,const char* stage,unsigned plane=0) {
    if(!Trace()||!Range(object,0xFC))return;
    std::lock_guard guard(trace_lock);
    Entry* e=nullptr;
    for(auto& entry:entries)if(entry.object==object){e=&entry;break;}
    if(!e)for(auto& entry:entries)if(!entry.object){e=&entry;entry.object=object;break;}
    if(!e)return;
    if(stage[0]=='a'){e->decoded=0;e->bindings=0;}
    if(stage[0]=='d'&&++e->decoded>8)return;
    if(stage[0]=='b'&&++e->bindings>24)return;
    const auto count=kernel::R32(object+0x80),current=kernel::R32(object+0x94);
    const auto bink=kernel::R32(object+0x1C);
    const auto number=Range(bink,16)?kernel::R32(bink+12):0;
    LOGR("movie frames: stage=%s object=%08X bink=%08X number=%u count=%u current=%u plane=%u decoded=%u flags=%02X/%02X/%02X path=%.260s",
         stage,object,bink,number,count,current,plane,e->decoded,kernel::R8(object+0x30),kernel::R8(object+0x31),kernel::R8(object+0x32),
         Range(kernel::R32(object+0x14),260)?reinterpret_cast<const char*>(kernel::g_base+kernel::R32(object+0x14)):"?");
    if(count<1||count>2||current>=count)return;
    for(unsigned frame=0;frame<count;++frame)for(unsigned p=0;p<3;++p){
        const unsigned at=object+0x98+frame*0x30+p*12;
        const auto allocated=kernel::R32(at),data=kernel::R32(at+4),pitch=kernel::R32(at+8);
        const auto height=kernel::R32(object+(p?0x90:0x88));
        if(!allocated||!pitch||pitch>4096||!height||height>2048||!Range(data,pitch*height))continue;
        unsigned minimum=255,maximum=0,nonzero=0;
        for(unsigned n=0;n<64;++n){const auto v=kernel::R8(data+uint32_t(uint64_t(pitch*height-1)*n/63));minimum=std::min(minimum,unsigned(v));maximum=std::max(maximum,unsigned(v));nonzero+=v!=0;}
        LOGR("movie plane: stage=%s object=%08X frame=%u plane=%u data=%08X pitch=%u height=%u min=%u max=%u nonzero=%u",
             stage,object,frame,p,data,pitch,height,minimum,maximum,nonzero);
    }
}
}
void TraceMovieAllocation(PPCContext& ctx,uint8_t*){Record(uint32_t(ctx.r[29]),"allocate");}
void TraceMovieDecodedFrame(PPCContext& ctx,uint8_t*){Record(uint32_t(ctx.r[31]),"decode");}
void TraceMovieTextureBinding(PPCContext& ctx,uint8_t*){Record(uint32_t(ctx.r[31]),"bind",unsigned(ctx.r[30]));}
void FinishMovieFrameReads(PPCContext& ctx,uint8_t*) {
    const auto object=uint32_t(ctx.r[27]);
    Record(object,"close");
    // TU0x201 frees its two Bink texture sets immediately after this hook.
    // The next logo reuses those addresses before a queued final draw reads
    // them, turning its Y/Cb/Cr samples into zero (a green frame). Preserve the
    // old frame's lifetime; the decoder, frame timing and new buffers stay native.
    if(Range(object,0xFC) && kernel::R32(object+0x1C) &&
       kernel::R32(object+0x80)>0 && kernel::R32(object+0x80)<=2) {
        d3d::DrainGuestReads();
        if(Trace())LOGR("movie frames: drained before close object=%08X",object);
    }
}
