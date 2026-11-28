#include "xdk/hle.h"
#include <array>
#include <atomic>
#include <cstring>
#include <string_view>

namespace {
constexpr std::string_view kSwitch = "Bum_Gate.Switch";
constexpr std::string_view kOldCommand = "msg Bum_Gate.Switch remove;msg Bum_Gate.Gate_02_KF on;msg Bum_Gate.Latch_02_KF on;msg Bum_Gate.Open on;";
// The original coordinated action owns alignment and the Gate_01 keyframers.
// A late interaction intentionally does not award the timed-response score.
constexpr std::string_view kLateCommand = "msg Bum_Gate.Switch remove;msg M01_Emo_SFX on;msg player (fadein .3);msg M01_GetOutOfTheWay_SA activate;msg M01_GetOutOfTheWay_DO on;";

bool Range(uint32_t at, uint32_t size) {
    if (!kernel::g_base || !at || !size || at > UINT32_MAX-size) return false;
    for (uint64_t p=at; p<uint64_t(at)+size; p=(p&~uint64_t(4095))+4096)
        if (!mem::IsCommitted(uint32_t(p))) return false;
    return mem::IsCommitted(at+size-1);
}
bool Equals(uint32_t at, std::string_view text) {
    return Range(at,uint32_t(text.size()+1)) &&
        std::memcmp(kernel::g_base+at,text.data(),text.size())==0 && kernel::R8(at+uint32_t(text.size()))==0;
}

// Command processing uses a 6688-byte frame and may recurse through message
// handlers. Preserve a validated 64KB lower stack window and the caller CPU.
struct Native {
    PPCContext original;
    uint32_t low=0, frame=0, data=0;
    std::array<uint8_t,0x10050> saved{};
    explicit Native(const PPCContext& ctx):original(ctx) {
        const uint32_t sp=uint32_t(ctx.r[1]);
        if (sp>=0x11000 && Range(sp-uint32_t(saved.size()),uint32_t(saved.size()))) {
            low=sp-uint32_t(saved.size());frame=(sp-0x400)&~15u;data=frame+0x100;
            std::memcpy(saved.data(),kernel::g_base+low,saved.size());
        }
    }
    ~Native(){if(low)std::memcpy(kernel::g_base+low,saved.data(),saved.size());}
    explicit operator bool()const{return frame!=0;}
    uint32_t Call(uint32_t fn,std::initializer_list<uint32_t> args) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        return uint32_t(kernel::CallGuest(q,fn,args));
    }
    uint32_t Name(std::string_view name,uint32_t cls) {
        std::memcpy(kernel::g_base+data,name.data(),name.size());kernel::W8(data+uint32_t(name.size()),0);
        kernel::W32(data+0x100,0);
        if(Call(0x824359A0,{data,data+0x100})!=0)return 0;
        const uint32_t object=kernel::R32(data+0x100);
        return object && Call(0x82435A40,{object,cls}) ? object : 0;
    }
};
thread_local uint32_t active_switch=0;
struct Scope {uint32_t previous;explicit Scope(uint32_t value):previous(active_switch){active_switch=value;}~Scope(){active_switch=previous;}};
void Report(const char* why,uint32_t object,uint32_t partner=0,uint32_t sync=0) {
    static std::atomic<unsigned> count{0};
    if(count.fetch_add(1)<32)LOGR("late gate: %s switch=%08X partner=%08X sync=%08X",why,object,partner,sync);
}
}

// TU0x201 SlidingSwitch PowerOn, immediately before its direct command-manager
// call. true skips that call only; the switch's original epilogue still runs.
bool AnimateLateGate(PPCContext& ctx,uint8_t*) {
    const uint32_t instance=uint32_t(ctx.r[31]), command=uint32_t(ctx.r[27]);
    if(!Equals(command,kOldCommand)||!Range(instance,0x198)||kernel::R32(instance)!=0x820335FC)return false;
    const uint32_t object=kernel::R32(instance+4);
    if(!object)return false;
    // A nested command must not also start the old Gate_02 sequence.
    if(active_switch==object)return true;
    if(!Range(0x8294F74C,4)||kernel::R32(0x8294F74C)!=uint32_t(ctx.r[28])||!ctx.r[28])return false;
    Native native(ctx);if(!native){Report("original: stack unavailable",object);return false;}
    const uint32_t player=native.Call(0x824F81E8,{});
    if(!Range(player,1980)||player!=uint32_t(ctx.r[5])||player!=uint32_t(ctx.r[26])||
       (kernel::R8(player+544)&1)||kernel::R32(player+1976)){Report("original: player unavailable or occupied",object);return false;}
    // Named objects are resolved by the current server world. Comparing the
    // current switch handle rejects another mission, stale instance or mod.
    if(native.Name(kSwitch,0x828FB7C4)!=object ||
       !native.Name("M01_GetOutOfTheWay_SA",0x828F532C) ||
       !native.Name("M01_GetOutOfTheWay_DO",0x828F64DC)){Report("original: mission objects unavailable",object);return false;}
    const uint32_t partner_object=native.Name("OAlley_Bum",0x828F4CFC);
    const uint32_t partner=partner_object?native.Call(0x8244CEB8,{partner_object}):0;
    if(!Range(partner,1980)||kernel::R32(partner+4)!=partner_object){Report("original: partner unavailable",object);return false;}
    const uint32_t sync=kernel::R32(partner+1976);
    // 8245AB74 sets this death bit; 8253CDE4/CDF0 installs a shared
    // two-participant sync context and 8253D080 clears it on release. Ordinary
    // single-actor AI animation is not a reason to interrupt a separate sync.
    if((kernel::R8(partner+544)&1)||sync){Report("original: partner dead or occupied",object,partner,sync);return false;}
    Scope scope(object);
    std::memcpy(kernel::g_base+native.data,kLateCommand.data(),kLateCommand.size());
    kernel::W8(native.data+uint32_t(kLateCommand.size()),0);
    // The manager copies parsed arguments into owned strings before queuing
    // (82505178/82110520), so it does not retain this temporary stack text.
    const bool queued=native.Call(0x82505008,{uint32_t(ctx.r[28]),native.data,uint32_t(ctx.r[5]),uint32_t(ctx.r[26]),0})!=0;
    Report(queued?"queued coordinated late Use":"command queue failed",object,partner,sync);
    // A parser/allocation failure may have queued a prefix; never append the
    // incompatible Gate_02 sequence after a partially submitted action.
    return true;
}
