#pragma once
#include "xdk/hle.h"
#include <cstdint>
#include <cstring>

namespace melee_post_clip_detail {
inline bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
inline bool Name(uint32_t at) {
    if(!Range(at,1)||!kernel::R8(at))return false;
    for(unsigned i=0;i<256;++i)if(!Range(at+i,1))return false;else if(!kernel::R8(at+i))return true;
    return false;
}
}

// Caller owns/restores n.data[0..1535] and native callee stack headroom.
// Validate every variation in the first matching native tree. No fallback,
// live-context cache update or global random selection is used for this probe.
template<class Native>
bool ResolveMeleePostClip(Native& n,uint32_t context,uint32_t model,uint32_t weaponProperty,
                         uint32_t& modelClip,uint32_t& milliseconds,
                         uint32_t conditionalFireClip=UINT32_MAX) {
    using namespace melee_post_clip_detail;
    modelClip=UINT32_MAX;milliseconds=0;
    if(!Range(context,1024)||!Range(n.data,1536)||!Range(model,17)||
       kernel::R32(context+12)!=model||kernel::R8(model+16)!=1||!Range(0x829644F0,4))return false;
    const uint32_t api=kernel::R32(0x829644F0);
    if(!Range(api,4))return false;
    const uint32_t table=kernel::R32(api);
    if(!Range(table,168))return false;
    const uint32_t indexFn=kernel::R32(table+164),lengthFn=kernel::R32(table+128);
    if(!Range(indexFn,4)||!Range(lengthFn,4))return false;
    const uint32_t clone=n.data+512;
    std::memcpy(kernel::g_base+clone,kernel::g_base+context,1024);
    // Current-properties lookup may refresh context+344; query the copy too.
    n.Call(0x826E3430,{clone,n.data});
    for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+i*8)!=i)return false;
    const bool conditional=conditionalFireClip!=UINT32_MAX;
    const uint32_t action=kernel::R32(n.data+4),hand=kernel::R32(n.data+60);
    if(kernel::R32(n.data+108)!=weaponProperty)return false;
    if(conditional) {
        if(action!=0||weaponProperty!=14||hand<=1||kernel::R32(n.data+68)!=848)return false;
    } else if(action!=478)return false;
    const uint32_t begin=kernel::R32(clone+868),end=kernel::R32(clone+872);
    if(!begin||end<begin||(end-begin)%4||end-begin>64*4||!Range(begin,end-begin))return false;
    for(uint32_t at=begin;at<end;at+=4) {
        const uint32_t tree=kernel::R32(at);
        if(!Range(tree,120))return false;
        if(conditional) {
            // Fists use ConditionalAction/ConditionalSubAction (groups7/8),
            // not ACT_Fire. Match the exact playing model clip and authored
            // metadata before accepting its Main->Post family.
            kernel::W32(n.data+68,848);
            const uint32_t fire=n.Call(0x82706C60,{tree,kernel::R32(tree+116),n.data});
            if(!fire)continue;
            if(!Range(fire,6))return false;
            const uint32_t count=kernel::R16(fire+4);
            if(!count)continue;
            if(count>64)return false;
            bool current=false;
            for(uint32_t variation=0;variation<count;++variation) {
                kernel::W32(n.data+392,variation);
                const uint32_t animation=n.Call(0x82706968,{tree,n.data,n.data+392,0});
                if(animation==UINT32_MAX)return false;
                std::memcpy(kernel::g_base+n.data+208,kernel::g_base+n.data,144);
                if(!n.Call(0x827064B8,{tree,animation,n.data+208}))return false;
                for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+208+i*8)!=i)return false;
                if(kernel::R32(n.data+212)!=0||kernel::R32(n.data+268)!=hand||
                   kernel::R32(n.data+276)!=848||kernel::R32(n.data+316)!=14)return false;
                const uint32_t name=n.Call(0x82706780,{tree,animation,0});
                if(!Name(name))return false;
                kernel::W32(n.data+384,UINT32_MAX);
                if(n.Call(indexFn,{api,model,name,n.data+384})||kernel::R32(n.data+384)==UINT32_MAX)return false;
                current|=kernel::R32(n.data+384)==conditionalFireClip;
            }
            if(!current)return false;
            kernel::W32(n.data+68,849);
        } else kernel::W32(n.data+4,544); // ACT_PostFire, retaining every other group.
        const uint32_t leaf=n.Call(0x82706C60,{tree,kernel::R32(tree+116),n.data});
        if(!leaf){if(conditional)return false;continue;}
        if(!Range(leaf,6))return false;
        const uint32_t count=kernel::R16(leaf+4);
        if(!count){if(conditional)return false;continue;}
        if(count>64)return false;
        uint32_t chosen=kernel::R32(clone+812);
        if(chosen>=count)chosen=0;
        uint32_t chosenClip=UINT32_MAX,chosenMs=0;
        bool matched=false;
        for(uint32_t variation=0;variation<count;++variation) {
            kernel::W32(n.data+392,variation);
            // A valid explicit choice index bypasses 82706968's global RNG.
            const uint32_t animation=n.Call(0x82706968,{tree,n.data,n.data+392,0});
            if(animation==UINT32_MAX) {if(!variation)break;return false;}
            matched=true;
            if(conditional) {
                std::memcpy(kernel::g_base+n.data+208,kernel::g_base+n.data,144);
                if(!n.Call(0x827064B8,{tree,animation,n.data+208}))return false;
                for(uint32_t i=0;i<18;++i)if(kernel::R32(n.data+208+i*8)!=i)return false;
                if(kernel::R32(n.data+212)!=0||kernel::R32(n.data+268)!=hand||
                   kernel::R32(n.data+276)!=849||kernel::R32(n.data+316)!=14)return false;
            }
            const uint32_t name=n.Call(0x82706780,{tree,animation,0});
            if(!Name(name))return false;
            kernel::W32(n.data+384,UINT32_MAX);kernel::W32(n.data+388,0);
            if(n.Call(indexFn,{api,model,name,n.data+384})||kernel::R32(n.data+384)==UINT32_MAX)return false;
            const uint32_t clip=kernel::R32(n.data+384);
            if(conditional&&clip==conditionalFireClip)return false;
            if(n.Call(lengthFn,{api,model,clip,n.data+388}))return false;
            const uint32_t ms=kernel::R32(n.data+388);
            if(!ms||ms==UINT32_MAX)return false;
            if(variation==chosen){chosenClip=clip;chosenMs=ms;}
        }
        if(matched){modelClip=chosenClip;milliseconds=chosenMs;return true;}
        if(conditional)return false;
    }
    return false;
}
