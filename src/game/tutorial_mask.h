#pragma once
#include "native_gfx.h"

namespace condemned2::tutorial {

// The caller retains parent and reserves 0x90 bytes outside Movie's marshalling
// area. This only creates the private empty mask; the caller checks its live path.
inline bool CreateMask(gfx::Movie& movie, uint32_t scratch, uint32_t parent,
                       const std::string& name, double depth) {
    auto readable=[](uint32_t p,uint32_t n) {
        return p&&n&&p<=UINT32_MAX-n&&mem::IsCommitted(p)&&mem::IsCommitted(p+n-1);
    };
    if(name.empty()||name.size()>63||name.find('\0')!=std::string::npos||
       !std::isfinite(depth)||depth<0||depth>=1048576||std::floor(depth)!=depth||
       !readable(scratch,0x90)||!readable(parent,425)||
       movie.Native(0x82287AE0,{parent+100})!=parent)return false;
    const uint32_t view=kernel::R32(movie.Object()+4);
    if(!readable(view,40))return false;
    const uint32_t root=kernel::R32(view+36);
    if(!readable(root,4))return false;
    const uint32_t table=kernel::R32(root);
    if(!readable(table,68)||!kernel::R32(table+64))return false;
    const uint32_t environment=uint32_t(movie.Native(kernel::R32(table+64),{root}));
    if(!readable(environment,136))return false;
    const uint32_t strings=kernel::R32(environment+132);
    if(!readable(strings,536))return false;
    std::memset(kernel::HostPtr(scratch),0,0x90);
    std::memcpy(kernel::HostPtr(scratch),name.c_str(),name.size()+1);
    const uint32_t node=uint32_t(movie.Native(0x822775E8,{strings+532,scratch}));
    if(!readable(node,16)||kernel::R32(node)==UINT32_MAX)return false;
    const uint32_t handle=scratch+0x40,number=scratch+0x48,result=scratch+0x50,call=scratch+0x60;
    kernel::W32(node,kernel::R32(node)+1);
    kernel::W32(handle,node);
    kernel::W64(number,std::bit_cast<uint64_t>(depth));
    // TU82236410 pushes arguments in reverse; TU8227CC90 indexes them backwards.
    movie.Native(0x82235500,{environment,number});
    movie.Native(0x82233C50,{environment+8,handle});
    const uint32_t current=kernel::R32(environment+8),base=kernel::R32(environment+12),
                   pages=kernel::R32(environment+32);
    const int64_t delta=int64_t(current)-base;
    const int64_t index=delta/16+(int64_t(pages)-1)*32;
    bool created=false;
    if(readable(current,16)&&pages&&delta>=0&&delta%16==0&&index>=1&&index<=UINT32_MAX) {
        // Exact FnCall layout from TU8225E078. No FunctionRef is owned here.
        kernel::W32(call,0x8200C334);kernel::W32(call+4,result);
        kernel::W32(call+8,parent+100);kernel::W32(call+24,environment);
        kernel::W32(call+28,2);kernel::W32(call+32,uint32_t(index));
        movie.Native(0x82257210,{call});
        created=kernel::R8(result)==6&&kernel::R32(result+4)!=0;
    }
    movie.Native(0x82235340,{environment+8,2});
    if(kernel::R8(result)>=4)movie.Native(0x8227BF48,{result});
    kernel::W32(node,kernel::R32(node)-1);
    if(!kernel::R32(node))movie.Native(0x82277360,{node});
    return created;
}
}
