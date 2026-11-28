#include "emitter_sound_hooks.h"
#include <array>
#include <atomic>
#include <cstring>
#include <string_view>

namespace {
struct Alias { std::string_view missing, actual; };
constexpr Alias kAliases[] = {
    {"M01_Emitter00.Speaker", "Speaker_01.Speaker"},
    {"M01_Emitter01.Speaker", "Speaker_02.Speaker"},
    {"M01_Emitter02.Speaker", "Speaker_03.Speaker"},
};
constexpr uint32_t kSoundFXClass = 0x828FB4CC;

bool Range(uint32_t at, uint32_t size) {
    if (!kernel::g_base || !at || !size || at > UINT32_MAX-size) return false;
    for (uint64_t p=at; p<uint64_t(at)+size; p=(p&~uint64_t(4095))+4096)
        if (!mem::IsCommitted(uint32_t(p))) return false;
    return mem::IsCommitted(at+size-1);
}
bool Equals(uint32_t at, std::string_view text) {
    return Range(at,uint32_t(text.size()+1)) &&
        std::memcmp(kernel::g_base+at,text.data(),text.size())==0 &&
        kernel::R8(at+uint32_t(text.size()))==0;
}

// Use the existing title-hook convention: keep native calls off the interrupted
// frame and restore all borrowed guest stack bytes before publishing the result.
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
    uint32_t Call(uint32_t fn,std::initializer_list<uint32_t> args) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        return uint32_t(kernel::CallGuest(q,fn,args));
    }
    uint32_t Resolve(std::string_view name,uint32_t& object) {
        std::memcpy(kernel::g_base+data,name.data(),name.size());
        kernel::W8(data+uint32_t(name.size()),0);kernel::W32(data+0x100,0);
        const uint32_t status=Call(0x824359A0,{data,data+0x100});
        object=kernel::R32(data+0x100);return status;
    }
};
}

// TU0x201 MSG recipient lookup, immediately after the original server lookup.
// The three M01 destruction commands target missing prefab names. Substitute
// only a verified SoundFX object, then resume native recipient append/dispatch.
bool ResolveEmitterSoundAlias(PPCContext& ctx,uint8_t*) {
    if (uint32_t(ctx.r[3])!=0) return false; // A valid native/mod target wins.
    const uint32_t name=uint32_t(ctx.r[24]);
    const Alias* alias=nullptr;
    for (const auto& candidate:kAliases) if(Equals(name,candidate.missing)){alias=&candidate;break;}
    if (!alias) return false;
    uint32_t object=0;
    {
        Native native(ctx);if(!native.frame)return false;
        if(native.Resolve(alias->actual,object)!=0 || !object ||
           !native.Call(0x82435A40,{object,kSoundFXClass})) return false;
    }
    ctx.r[3]=object;
    static std::atomic<unsigned> reports{0};
    if(reports.fetch_add(1)<12)
        LOGR("emitter sound: resolved %s -> %s object=%08X",alias->missing.data(),alias->actual.data(),object);
    return true;
}
