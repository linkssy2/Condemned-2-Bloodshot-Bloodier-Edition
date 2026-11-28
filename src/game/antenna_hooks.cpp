#include "antenna_hooks.h"
#include "common/input.h"
#include <cstdlib>

PPC_EXTERN_FUNC(__imp__sub_823D3E08);
namespace {
thread_local uint32_t active_antenna=0,active_player=0;
bool Range(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
void Reset() { condemned2::MouseDelta axes;condemned2::ApplyAntennaMouse(false,axes);active_antenna=active_player=0; }
bool LocalPlayer(uint32_t player) {
    if(!player||(player&3)||!Range(0x829343AC,4))return false;
    const uint32_t manager=kernel::R32(0x829343AC);
    if(!manager||(manager&3)||manager>UINT32_MAX-620||!Range(manager+604,16))return false;
    for(uint32_t offset=604;offset<620;offset+=4)
        if(const uint32_t entry=kernel::R32(manager+offset))return entry==player;
    return false;
}
}
// Successful native Grab sets +264 at this point; reset even if an object
// address is reused, before the first tuning-axis read of the new interaction.
void ResetNativeAntennaMouse(PPCContext& ctx,uint8_t*) {
    if(LocalPlayer(uint32_t(ctx.r[26])))Reset();
}
// Own TU823D574C/575C queried tuning axes124(Y)/123(X). Inject immediately
// before their native stack stores; target matching and completion stay native.
void ApplyNativeAntennaMouse(PPCContext& ctx,uint8_t*) {
    if(!Range(0x82936328,4)||!Range(0x829363E4,1)||kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4)) {Reset();return;}
    const uint32_t antenna=uint32_t(ctx.r[31]),player=uint32_t(ctx.r[17]);
    if(!LocalPlayer(player)){if(antenna==active_antenna)Reset();return;}
    if(!antenna||(antenna&3)||antenna>UINT32_MAX-266||!Range(antenna+264,2)||
       !kernel::R8(antenna+264)||kernel::R8(antenna+265)) {Reset();return;}
    if(player>UINT32_MAX-264||!Range(player+260,4)){Reset();return;}
    const uint32_t input=kernel::R32(player+260);
    if(!input||(input&3)||input>UINT32_MAX-61||!Range(input,61)||kernel::R32(input+4)!=player||!kernel::R8(input+60)){Reset();return;}
    if(active_antenna!=antenna||active_player!=player){Reset();active_antenna=antenna;active_player=player;}
    condemned2::MouseDelta axes{float(ctx.f[30]),float(ctx.f[31])};
    if(!condemned2::ApplyAntennaMouse(true,axes))return;
    ctx.f[30]=axes.x;ctx.f[31]=axes.y;
    static const bool trace=diag::Requested("C2_INPUT_TRACE");
    static thread_local unsigned count=0;
    static thread_local condemned2::MouseDelta previous{2,2};
    if(trace&&count<64&&(axes.x!=previous.x||axes.y!=previous.y)) {
        ++count;previous=axes;LOGR("antenna input: object=%08X player=%08X stick=(%.4f,%.4f)",antenna,player,axes.x,axes.y);
    }
}
// Native release clears the grabbed/releasing bytes at823D3E38/3E3C.
PPC_FUNC(sub_823D3E08) {
    const uint32_t antenna=uint32_t(ctx.r[3]);
    __imp__sub_823D3E08(ctx,base);
    if(antenna==active_antenna)Reset();
}
