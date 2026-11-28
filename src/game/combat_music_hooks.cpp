#include "combat_music_hooks.h"
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <string_view>

namespace {
constexpr std::string_view kCompletion = "msg audiosystem (musicplay 1 amb_1_scary_1 100 0);msg audiosystem (musicplay 3 amb_1_scary_27 100 0);";
constexpr std::array<std::string_view,6> kActors = {
    "WaveR_Tarman_CAI01", "WaveR_Tarman_CAI02", "WaveR_Tarman_CAI03",
    "WaveR_Tarman_CAI04", "WaveR_Tarman_CAI05", "WaveR_Tarman_CAI06"};
constexpr std::array<std::string_view,4> kSpawners = {
    "WaveR_Tarman_CAI01_Trig", "WaveR_Tarman_CAI02_Trig",
    "WaveR_Tarman_CAI03_Trig", "WaveR_Tarman_CAI04_Trig"};
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
bool Equals(uint32_t at,std::string_view text) {
    return Range(at,uint32_t(text.size()+1))&&
        std::memcmp(kernel::g_base+at,text.data(),text.size())==0&&
        kernel::R8(at+uint32_t(text.size()))==0;
}
struct Native {
    PPCContext original;
    uint32_t low=0,frame=0,data=0;
    std::array<uint8_t,0x10050> saved{};
    explicit Native(const PPCContext& ctx):original(ctx) {
        const uint32_t sp=uint32_t(ctx.r[1]);
        if(sp>=0x11000&&Range(sp-uint32_t(saved.size()),uint32_t(saved.size()))){
            low=sp-uint32_t(saved.size());frame=(sp-0x400)&~15u;data=frame+0x100;
            std::memcpy(saved.data(),kernel::g_base+low,saved.size());
        }
    }
    ~Native(){if(low)std::memcpy(kernel::g_base+low,saved.data(),saved.size());}
    uint32_t Call(uint32_t fn,std::initializer_list<uint32_t> args) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        return uint32_t(kernel::CallGuest(q,fn,args));
    }
    bool Find(std::string_view name,uint32_t& object) {
        std::memcpy(kernel::g_base+data,name.data(),name.size());
        kernel::W8(data+uint32_t(name.size()),0);kernel::W32(data+0x100,0);
        const uint32_t status=Call(0x824359A0,{data,data+0x100});
        object=kernel::R32(data+0x100);
        return (status==0&&object)||(status==61&&!object);
    }
    uint32_t Instance(std::string_view name,uint32_t table,uint32_t size) {
        uint32_t object=0;if(!Find(name,object)||!Range(object,60))return 0;
        const uint32_t metadata=kernel::R32(object+56);
        if(!Range(metadata,56)||!Equals(kernel::R32(metadata+52),name))return 0;
        const uint32_t instance=kernel::R32(metadata+12);
        return Range(instance,size)&&kernel::R32(instance)==table&&kernel::R32(instance+4)==object?instance:0;
    }
};
struct State {
    uint32_t manager=0,clock=0,counter=0,audio=0;
    double previous=0,next_check=0,empty_since=-1;
} state;
std::atomic<bool> active{false},reset_requested{false};
struct Scope {~Scope(){active.store(false);}};
void Report(bool queued) {
    static std::atomic<unsigned> count{0};
    if(count.fetch_add(1)<16)LOGR("roof music: %s original completion after eight empty simulation seconds; kill counter unchanged",
        queued?"queued":"could not queue");
}
}

// This runs in the original server command-update context. All state checks are
// read-only; the sole action replays the authored music-only completion command.
void TickCombatMusic(PPCContext& ctx,uint8_t*) {
    if(active.exchange(true))return;
    Scope scope;
    if(reset_requested.exchange(false))state={};
    if(!Range(0x82936328,4)||kernel::R32(0x82936328)!=2||
       !Range(0x829363E4,1)||kernel::R8(0x829363E4)||
       !Range(0x8294C9F8,4)||!Range(0x8292BB70,4)||
       !Range(0x82940E00,4)||!Range(0x829644F8,4)||!Range(0x8294F74C,4)||
       !kernel::R32(0x8294F74C)||uint32_t(ctx.r[31])!=kernel::R32(0x8294F74C)||
       !kernel::R32(0x82940E00)||kernel::R32(0x829644F8)!=kernel::R32(0x82940E00)){
        state={};return;
    }
    const uint32_t server=kernel::R32(0x8294C9F8),manager=kernel::R32(0x8292BB70);
    // 8243AEAC writes the authoritative server pause byte, including menu pause.
    if(!Range(server,0xACC4)||kernel::R8(server+0xACBC)||!Range(manager,0x418)){
        state={};return;
    }
    const uint32_t clock=kernel::R32(manager+0x414);
    if(!Range(clock,0x40)){state={};return;}
    // 821C56F0: the original Trigger delay clock, returned as a double.
    const double now=std::bit_cast<double>((uint64_t(kernel::R32(clock+0x38))<<32)|kernel::R32(clock+0x3C));
    if(!std::isfinite(now)||now<0){state={};return;}
    if(state.manager!=manager||state.clock!=clock||now<state.previous||now-state.previous>1.5){
        state={};state.manager=manager;state.clock=clock;
    }
    state.previous=now;
    if(now<state.next_check)return;
    state.next_check=now+1;
    Native native(ctx);if(!native.frame){state.empty_since=-1;return;}
    const uint32_t counter=native.Instance("WaveR_Tarman_EC",0x8202DF7C,0xB8);
    const uint32_t audio=native.Instance("AudioSystem",0x82034A64,0x58);
    if(!counter||!audio||kernel::R32(counter+0xB0)!=3||kernel::R8(counter+0xB4)||
       kernel::R32(counter+0x3C)!=4||!Equals(kernel::R32(counter+0x34),kCompletion)){
        state.empty_since=-1;return;
    }
    if(state.counter!=counter||state.audio!=audio){state.counter=counter;state.audio=audio;state.empty_since=-1;}
    const uint32_t track=kernel::R32(audio+0x18);
    if(!Range(track,4)||!Equals(kernel::R32(track),"mu_1_tarmanroof_lp")){
        state.empty_since=-1;return;
    }
    const uint32_t start=native.Instance("WaveR_Tarman_Start_Trig",0x82034C74,0x74);
    if(!start||!kernel::R32(start+0x68)){state.empty_since=-1;return;}
    for(auto name:kSpawners){
        const uint32_t trigger=native.Instance(name,0x82034C74,0x74);
        if(!trigger||kernel::R8(trigger+0x6D)!=1){state.empty_since=-1;return;}
    }
    for(auto name:kActors){
        uint32_t actor=0;
        if(!native.Find(name,actor)||actor){state.empty_since=-1;return;}
    }
    if(state.empty_since<0){state.empty_since=now;return;}
    // The longest authored spawn delay is 6.25 seconds. Keep a full eight-second
    // quiet window so a queued respawn or an existing side fighter wins.
    if(now-state.empty_since<8)return;
    if(!Range(0x8294F74C,4)||!Range(kernel::R32(0x8294F74C),0x34)){
        state.empty_since=now;return;
    }
    std::memcpy(kernel::g_base+native.data,kCompletion.data(),kCompletion.size());
    kernel::W8(native.data+uint32_t(kCompletion.size()),0);
    const bool queued=native.Call(0x82505008,{kernel::R32(0x8294F74C),native.data,counter,counter,0})!=0;
    Report(queued);
    // A failed parser/allocation may have accepted a prefix. Recheck the native
    // track and all safety conditions before retrying, with no per-frame spam.
    state.empty_since=now;
}

// Reset at the native pause store even if the paused server skips its update.
void PauseCombatMusic(PPCContext& ctx,uint8_t*) {
    if(uint32_t(ctx.r[30]))reset_requested.store(true);
}
