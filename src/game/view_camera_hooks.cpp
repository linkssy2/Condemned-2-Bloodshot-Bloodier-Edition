#include "view_camera_hooks.h"
#include "common/view_settings.h"
#include "common/graphics_settings.h"
#include "app/app.h"
#include "gpu/state.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>

PPC_EXTERN_FUNC(__imp__sub_822D88A8);
PPC_EXTERN_FUNC(__imp__sub_823A7D00);
PPC_EXTERN_FUNC(__imp__sub_823B6ED8);
PPC_EXTERN_FUNC(__imp__sub_82123230);
PPC_EXTERN_FUNC(__imp__sub_821236D8);
PPC_EXTERN_FUNC(__imp__sub_8212B1D0);
PPC_EXTERN_FUNC(__imp__sub_821234F8);
PPC_EXTERN_FUNC(__imp__sub_8213F480);
PPC_EXTERN_FUNC(__imp__sub_821456F8);
PPC_EXTERN_FUNC(__imp__sub_82145600);
PPC_EXTERN_FUNC(__imp__sub_82146250);

namespace {
struct ViewFrame {
    bool in_frame=false, eligible=false, rendering=false, world_anchored=false, capture_projection=false;
    uint32_t player=0, camera=0, scene=0;
    uint32_t world=100, weapon=100;
    float applied_world=1, aspect_scale=1;
    std::array<uint32_t,32> models{};
    unsigned model_count=0;
};
thread_local ViewFrame view;
thread_local float tangent_scale=1, clip_scale=1;
thread_local bool projection_scope=false;
template<class T> struct Restore {
    T& value; T previous;
    Restore(T& target,T replacement):value(target),previous(target){value=replacement;}
    ~Restore(){value=previous;}
};
bool Trace() { static const bool enabled=diag::Requested("C2_INPUT_TRACE"); return enabled; }
bool Range(uint32_t address,uint32_t size) {
    if (!address || !size || address>UINT32_MAX-size) return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at))) return false;
    return mem::IsCommitted(address+size-1);
}
float Float(uint32_t address){return std::bit_cast<float>(kernel::R32(address));}
void PutFloat(uint32_t address,float value){kernel::W32(address,std::bit_cast<uint32_t>(value));}
gpu::SceneProjection ReadSceneProjection(uint32_t scene) {
    gpu::SceneProjection result;
    if(!Range(scene,408) || kernel::R8(scene+320)) return result;
    result.tan_x=Float(scene+352);result.tan_y=Float(scene+356);
    result.offset_x=Float(scene+360);result.offset_y=Float(scene+364);result.near_z=Float(scene+368);
    result.viewport={int32_t(kernel::R32(scene+392)),int32_t(kernel::R32(scene+396)),
                     int32_t(kernel::R32(scene+400)),int32_t(kernel::R32(scene+404))};
    const auto& r=result.viewport;
    result.valid=std::isfinite(result.tan_x)&&std::isfinite(result.tan_y)&&
        std::isfinite(result.offset_x)&&std::isfinite(result.offset_y)&&std::isfinite(result.near_z)&&
        result.tan_x>0&&result.tan_y>0&&result.near_z>0&&
        r.x1>=0&&r.y1>=0&&r.x2>r.x1&&r.y2>r.y1&&r.x2<=16384&&r.y2<=16384;
    return result.valid?result:gpu::SceneProjection{};
}
bool SameProjection(const gpu::SceneProjection& a,const gpu::SceneProjection& b) {
    return a.valid&&b.valid&&a.tan_x==b.tan_x&&a.tan_y==b.tan_y&&a.offset_x==b.offset_x&&
        a.offset_y==b.offset_y&&a.near_z==b.near_z&&a.viewport.x1==b.viewport.x1&&
        a.viewport.y1==b.viewport.y1&&a.viewport.x2==b.viewport.x2&&a.viewport.y2==b.viewport.y2;
}
void Remember(uint32_t object,const char* kind) {
    if(!object || !Range(object,17) || view.model_count==view.models.size() ||
       std::find(view.models.begin(),view.models.begin()+view.model_count,object)!=view.models.begin()+view.model_count) return;
    view.models[view.model_count++]=object;
    static std::atomic<unsigned> reports{0};
    if(Trace() && reports.fetch_add(1)<16) LOGR("view FOV: %s model=%08X player=%08X",kind,object,view.player);
}
bool Model(uint32_t object) {
    return object && std::find(view.models.begin(),view.models.begin()+view.model_count,object)!=view.models.begin()+view.model_count;
}
bool WorldAnchoredInteraction(uint32_t player) {
    // Native owners retain these active references through entry, movement and
    // exit. A nearby ladder/TV or an unrelated special move does not qualify.
    const uint32_t ladder=kernel::R32(player+220);
    if(Range(ladder,72) && kernel::R32(ladder)==0x8201A760 && kernel::R32(ladder+4)==player) {
        const uint32_t active=kernel::R32(ladder+68);
        if(Range(active,4) && kernel::R32(active)==0x8202468C) return true;
    }
    const uint32_t movement=kernel::R32(player+232);
    if(!Range(movement,96) || kernel::R32(movement)!=0x8201A998 || kernel::R32(movement+4)!=player) return false;
    const uint32_t active=kernel::R32(movement+92);
    return Range(active,4) && kernel::R32(active)==0x82022B74;
}
float ModelClipScale() {
    // Hands touching world geometry must share its projection, including a
    // non-default world FOV. The stored weapon preference remains unchanged.
    return view.world_anchored ? 1.f : view.applied_world*100.f/view.weapon;
}
bool MainProjection(const PPCContext& ctx) {
    return (view.eligible || view.aspect_scale>1) && uint32_t(ctx.r[30])==view.camera;
}
void ScaleClip(PPCContext& ctx,const char* kind) {
    if(clip_scale==1) return;
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Range(sp,160)) return;
    // Native row-major ObjectToClip is freshly multiplied at sp+96. Changing
    // only clip X/Y leaves depth, near-plane behavior, bones and physics alone.
    std::array<float,8> result{};
    for(unsigned i=0;i<result.size();++i) {
        const float value=Float(sp+96+4*i);
        result[i]=value*clip_scale;
        if(!std::isfinite(value)||!std::isfinite(result[i])) return;
    }
    for(unsigned i=0;i<result.size();++i) PutFloat(sp+96+4*i,result[i]);
    static std::atomic<unsigned> reports{0};
    if(Trace() && reports.fetch_add(1)<24)
        LOGR("view FOV: %s first-person clip world=%u weapon=%u ratio=%.6f",kind,view.world,view.weapon,clip_scale);
}
}

// Save/restore also handles nested draws and exceptional unwinding. No model
// address, camera projection or eligibility survives its native frame call.
PPC_FUNC(sub_822D88A8) {
    Restore frame(view,ViewFrame{.in_frame=true});
    Restore scene_projection(gpu::current_scene_projection,gpu::SceneProjection{});
    Restore tangent(tangent_scale,1.f),clip(clip_scale,1.f);
    Restore projection(projection_scope,false);
    __imp__sub_822D88A8(ctx,base);
}

void BeginViewProjection(PPCContext& ctx, uint8_t* base) {
    const bool active=view.in_frame;
    view={.in_frame=active};
    if(!active) return;
    const uint32_t player=uint32_t(ctx.r[24]);
    if(!Range(player,324)) return;
    const uint32_t camera=kernel::R32(player+208);
    if(!Range(camera,608) || kernel::R32(camera+4)!=player) return;
    // These exact main-viewport callers also project native cinematic modes.
    // Expand only their horizontal view; gameplay FOV and model overrides keep
    // their original mode guards below. Secondary/reflection scenes never enter
    // this matched caller scope, and no persistent camera field is changed.
    view.player=player;view.camera=camera;
    const float aspect=app::PresentationAspect();
    if(std::isfinite(aspect) && aspect>16.f/9.f && aspect<=32.f/9.f)
        view.aspect_scale=aspect/(16.f/9.f);
    if(kernel::R32(0x82936328)!=2 || kernel::R8(0x829363E4) || kernel::R32(camera+604)!=0) return;
    const auto preferences=condemned2::GetViewPreferences();
    if(preferences.world_fov_percent<50 || preferences.world_fov_percent>200 ||
       preferences.weapon_fov_percent<50 || preferences.weapon_fov_percent>150) return;
    view.eligible=true;
    view.world=preferences.world_fov_percent;view.weapon=preferences.weapon_fov_percent;
    view.world_anchored=WorldAnchoredInteraction(player);
    static std::atomic<unsigned> reports{0};
    if(Trace() && reports.fetch_add(1)<12)
        LOGR("view FOV: viewport player=%08X camera=%08X world=%u weapon=%u",player,camera,view.world,view.weapon);
}

PPC_FUNC(sub_823A7D00) {
    const uint32_t body=uint32_t(ctx.r[3]),player=uint32_t(ctx.r[4]);
    __imp__sub_823A7D00(ctx,base);
    if(view.eligible && player==view.player && Range(body,324) && kernel::R32(body+4)==player &&
       kernel::R32(player+320)==1 && kernel::R32(player+308)) Remember(kernel::R32(body+320),"body");
}
PPC_FUNC(sub_823B6ED8) {
    const uint32_t weapon=uint32_t(ctx.r[3]),player=uint32_t(ctx.r[4]);
    __imp__sub_823B6ED8(ctx,base);
    if(view.eligible && player==view.player && Range(weapon,300) && kernel::R32(weapon+20)==player) {
        Remember(kernel::R32(weapon+56),"weapon");Remember(kernel::R32(weapon+296),"secondary weapon");
    }
}

PPC_FUNC(sub_82123230) {
    const uint32_t caller=uint32_t(ctx.lr);
    const bool main=caller==0x822D8F00 && MainProjection(ctx);
    const bool inherited=caller==0x82123700 && projection_scope;
    const float scale=main?view.world/100.f:inherited?tangent_scale:1.f;
    Restore tangent(tangent_scale,scale);
    Restore projection(projection_scope,main||inherited);
    __imp__sub_82123230(ctx,base);
}
PPC_FUNC(sub_821236D8) {
    const bool main=uint32_t(ctx.lr)==0x822D8E08 && MainProjection(ctx);
    const float scale=main?view.world/100.f:1.f;
    Restore tangent(tangent_scale,scale);
    Restore projection(projection_scope,main);
    __imp__sub_821236D8(ctx,base);
}
PPC_FUNC(sub_8212B1D0) {
    const uint32_t output=uint32_t(ctx.r[3]),caller=uint32_t(ctx.lr);
    __imp__sub_8212B1D0(ctx,base);
    if(!projection_scope || (caller!=0x821232A8 && caller!=0x82123710)) return;
    if(caller==0x821232A8) view.applied_world=1;
    if((tangent_scale==1 && view.aspect_scale==1) || !Range(output,8)) return;
    const float h=Float(output),v=Float(output+4),sh=h*tangent_scale*view.aspect_scale,sv=v*tangent_scale;
    if(!(h>0 && v>0 && sh>0 && sv>0) || !std::isfinite(sh) || !std::isfinite(sv)) return;
    PutFloat(output,sh);PutFloat(output+4,sv);
    if(caller==0x821232A8) view.applied_world=tangent_scale;
    static std::atomic<uint32_t> last_percent{0};
    static std::atomic<unsigned> reports{0};
    if(Trace() && caller==0x821232A8 && last_percent.exchange(view.world)!=view.world && reports.fetch_add(1)<24)
        LOGR("view FOV: world=%u native tangent=(%.6f,%.6f) render tangent=(%.6f,%.6f)",view.world,h,v,sh,sv);
}

PPC_FUNC(sub_821234F8) {
    const bool main=view.eligible && uint32_t(ctx.lr)==0x8233C274 && uint32_t(ctx.r[31])==view.camera;
    Restore rendering(view.rendering,main);
    Restore scene(view.scene,uint32_t(0));
    Restore capture(view.capture_projection,main&&(condemned2::AmbientOcclusionQuality()>0 || app::Get().hdr));
    Restore scene_projection(gpu::current_scene_projection,gpu::SceneProjection{});
    static std::atomic<unsigned> reports{0};
    if(Trace()&&view.eligible&&reports.fetch_add(1)<8)
        LOGR("AO scope: caller=%08X camera=%08X r31=%08X main=%u capture=%u",uint32_t(ctx.lr),view.camera,uint32_t(ctx.r[31]),unsigned(main),unsigned(view.capture_projection));
    __imp__sub_821234F8(ctx,base);
}
void ObserveViewScene(PPCContext& ctx, uint8_t* base) {
    if(!view.rendering || !Range(uint32_t(ctx.r[1]),192+584)) return;
    view.scene=uint32_t(ctx.r[1])+192;
    if(!view.capture_projection) return;
    auto projection=ReadSceneProjection(view.scene);
    static std::atomic<uint64_t> next_id{0};
    if(projection.valid) projection.id=next_id.fetch_add(1,std::memory_order_relaxed)+1;
    gpu::current_scene_projection=projection;
    static std::atomic<unsigned> reports{0};
    if(Trace()&&reports.fetch_add(1)<8)
        LOGR("AO scene: address=%08X valid=%u orthographic=%u tangent=(%.9g,%.9g) offset=(%.9g,%.9g) near=%.9g viewport=(%d,%d,%d,%d)",
             view.scene,unsigned(projection.valid),unsigned(kernel::R8(view.scene+320)),Float(view.scene+352),Float(view.scene+356),
             Float(view.scene+360),Float(view.scene+364),Float(view.scene+368),int32_t(kernel::R32(view.scene+392)),
             int32_t(kernel::R32(view.scene+396)),int32_t(kernel::R32(view.scene+400)),int32_t(kernel::R32(view.scene+404)));
}
PPC_FUNC(sub_82145600) {
    auto projection=gpu::current_scene_projection;
    // This TU pass draws opaque base color, then resolves its depth at
    // 821456E0, before 82141CF8 starts later lighting. Other views and temporary
    // first-person near-plane projections must not qualify as world depth.
    const bool match=view.rendering&&view.capture_projection&&view.scene&&
        uint32_t(ctx.lr)==0x82141CEC&&uint32_t(ctx.r[4])==view.scene&&
        SameProjection(projection,ReadSceneProjection(view.scene));
    static std::atomic<unsigned> reports{0};
    if(Trace()&&view.rendering&&reports.fetch_add(1)<8)
        LOGR("AO opaque: caller=%08X scene=%08X r4=%08X capture=%u valid=%u match=%u near=%.9g",uint32_t(ctx.lr),view.scene,
             uint32_t(ctx.r[4]),unsigned(view.capture_projection),unsigned(projection.valid),unsigned(match),projection.near_z);
    if(match) projection.opaque_pass=true; else projection={};
    Restore scene_projection(gpu::current_scene_projection,projection);
    __imp__sub_82145600(ctx,base);
}
PPC_FUNC(sub_82146250) {
    const bool match=view.rendering&&view.capture_projection&&view.scene&&
        uint32_t(ctx.lr)==0x82141CFC&&uint32_t(ctx.r[4])==view.scene&&
        SameProjection(gpu::current_scene_projection,ReadSceneProjection(view.scene));
    __imp__sub_82146250(ctx,base);
    // Subsequent world draws follow the opaque lighting pass; the enclosing
    // main-scene scope clears this marker before other views and the HUD.
    if(match) gpu::current_scene_projection.lighting_complete=true;
}
PPC_FUNC(sub_8213F480) {
    const uint32_t caller=uint32_t(ctx.lr);
    const bool match=view.rendering && view.scene && uint32_t(ctx.r[7])==view.scene && uint32_t(ctx.r[4])==0 &&
        (caller==0x8213ED68 || caller==0x8213EE5C) && Model(uint32_t(ctx.r[31]));
    Restore clip(clip_scale,match?ModelClipScale():1.f);
    __imp__sub_8213F480(ctx,base);
}
PPC_FUNC(sub_821456F8) {
    const uint32_t caller=uint32_t(ctx.lr);
    const bool match=view.rendering && view.scene && uint32_t(ctx.r[22])==view.scene && uint32_t(ctx.r[3])==0 &&
        (caller==0x8213ED50 || caller==0x8213EE44) && Model(uint32_t(ctx.r[4]));
    Restore clip(clip_scale,match?ModelClipScale():1.f);
    __imp__sub_821456F8(ctx,base);
}
void ApplyViewModelClip(PPCContext& ctx, uint8_t* base) { ScaleClip(ctx,"current"); }
void ApplyPreviousViewModelClip(PPCContext& ctx, uint8_t* base) { ScaleClip(ctx,"previous"); }

// The title also projects world markers independently of the renderer. Scale
// its fresh tangent before its original screen coordinates/visibility tests.
// Do not apply aspect here: the centered 16:9 HUD already maps these native
// coordinates to the expanded world's matching pixel position.
void ApplyWorldMarkerTangent(PPCContext& ctx, uint8_t* base) {
    const uint32_t camera=uint32_t(ctx.r[31]);
    if(kernel::R32(0x82936328)!=2 || kernel::R8(0x829363E4) || !Range(camera,608) || kernel::R32(camera+604)!=0) return;
    const uint32_t player=kernel::R32(camera+4);
    if(!Range(player,324) || kernel::R32(player+208)!=camera || kernel::R32(player+320)!=1) return;
    const uint32_t percent=condemned2::GetViewPreferences().world_fov_percent;
    if(percent==100 || percent<50 || percent>200) return;
    const float native=float(ctx.f[1]),scaled=native*(percent/100.f);
    if(native>0 && scaled>0 && std::isfinite(scaled)) ctx.f[1]=scaled;
}
