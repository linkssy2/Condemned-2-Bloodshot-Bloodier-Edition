#include "tool_wheel_hooks.h"
#include "common/input.h"

namespace {
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
}

void CommitToolWheelMouseSelection(PPCContext& ctx,uint8_t*) {
    // Only the original ToggleTools release call. Script/controller cancels and
    // directional commits retain their original arguments and equip lifecycle.
    if(uint32_t(ctx.r[30])!=0x74||uint32_t(ctx.r[4])!=0)return;
    const uint32_t component=uint32_t(ctx.r[3]),player=uint32_t(ctx.r[31]);
    if(!Range(player,0xFC)||!Range(component,0x1D)||
       kernel::R32(player+0xF8)!=component||kernel::R32(component+4)!=player||
       kernel::R8(component+0x1C)!=1)return;
    // The host owns focus/pause cancellation and consumes only a fresh release
    // from this observed component. Native close still validates/equips the tool.
    const uint32_t selection=condemned2::ConsumeToolWheelSelection(component);
    if(selection>=1&&selection<=4)ctx.r[4]=selection;
}
