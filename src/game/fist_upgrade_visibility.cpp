#include "xdk/hle.h"
#include "common/input.h"
#include <string_view>

namespace {
bool PieceName(uint32_t address,std::string_view name) {
    if(!kernel::g_base||!address||address>UINT32_MAX-name.size())return false;
    for(size_t i=0;i<=name.size();++i) {
        const uint32_t at=address+uint32_t(i);
        if(!mem::IsCommitted(at)||kernel::R8(at)!=(i==name.size()?0:uint8_t(name[i])))return false;
    }
    return true;
}
}
// This native event's r7 is SHOW/HIDE, not upgrade level or attack strength.
// Let the original visibility routine run so its cleanup/lifetime bookkeeping stays intact.
void C2FistUpgradeVisibility(PPCContext& ctx,uint8_t*) {
    if(condemned2::FistUpgradesVisible()||ctx.r[7])return;
    const uint32_t piece=uint32_t(ctx.r[6]);
    if(PieceName(piece,"QuarterRoll_Group")||PieceName(piece,"Brass_Knuckles_Group")||
       PieceName(piece,"Punch_Knife_Group"))ctx.r[7]=1;
}
