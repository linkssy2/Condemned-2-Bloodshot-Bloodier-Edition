// Production hooks, isolated guest pages and exact native-call fixtures.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include "xdk/hle.h"
#include "common/view_settings.h"
#include "app/app.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace logx { void Write(Level,const char*,...){} }
namespace {
constexpr uint32_t player=0x20000,camera=0x30000,body=0x40000,weapon=0x50000;
constexpr uint32_t body_model=0x60000,weapon_model=0x61000,second_model=0x62000,npc=0x63000;
constexpr uint32_t scratch=0x70000,stack=0x10000,scene_stack=0x11000,scene=scene_stack+192;
constexpr uint32_t ladder=0x71000,special=0x72000,ladder_fx=0x73000,antenna_fx=0x74000;
constexpr uint32_t pages[]={stack,scene_stack,0x12000,player,camera,body,weapon,body_model,weapon_model,second_model,npc,scratch,ladder,special,ladder_fx,antenna_fx,0x82936000};
condemned2::ViewPreferences preferences;
unsigned passed=0,frame_calls=0,body_calls=0,weapon_calls=0,begin_calls=0,motion_calls=0,tan_calls=0,render_calls=0,object_calls=0,previous_calls=0;
std::function<void(PPCContext&)> frame_script,render_script,opaque_script;
int ao_quality=0;
bool committed=true,invalid_matrix=false;
float native_h=1.5f,native_v=.9f,current_scale=1,previous_scale=1;
float presentation_aspect=16.f/9.f,current_vertical_scale=1,previous_vertical_scale=1;
std::array<float,16> current_matrix{},previous_matrix{};
void Check(bool condition,const char* reason){++passed;if(!condition){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);}}
bool Near(float a,float b){return std::abs(a-b)<0.0001f*std::max(1.f,std::abs(b));}
void WriteFloat(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}
void Reset(){
    for(auto page:pages)std::memset(kernel::g_base+page,0,4096);
    preferences={};committed=true;invalid_matrix=false;ao_quality=0;
    frame_calls=body_calls=weapon_calls=begin_calls=motion_calls=tan_calls=render_calls=object_calls=previous_calls=0;
    current_scale=previous_scale=current_vertical_scale=previous_vertical_scale=1;
    presentation_aspect=16.f/9.f;native_h=1.5f;native_v=.9f;
    kernel::W32(0x82936328,2);kernel::W32(player+208,camera);kernel::W32(player+308,0x1234);kernel::W32(player+320,1);
    kernel::W32(camera+4,player);kernel::W32(camera+604,0);kernel::W32(body+4,player);kernel::W32(body+320,body_model);
    kernel::W32(weapon+20,player);kernel::W32(weapon+56,weapon_model);kernel::W32(weapon+296,second_model);
    kernel::W32(player+220,ladder);kernel::W32(ladder,0x8201A760);kernel::W32(ladder+4,player);kernel::W32(ladder_fx,0x8202468C);
    kernel::W32(player+232,special);kernel::W32(special,0x8201A998);kernel::W32(special+4,player);kernel::W32(antenna_fx,0x82022B74);
    WriteFloat(scene+352,.9f);WriteFloat(scene+356,.5f);WriteFloat(scene+368,2.2f);
    kernel::W32(scene+400,1280);kernel::W32(scene+404,720);
    frame_script={};render_script={};opaque_script={};
}
}
namespace mem { bool IsCommitted(uint32_t at){return committed && std::find(std::begin(pages),std::end(pages),at&~4095u)!=std::end(pages);} }
namespace condemned2 { ViewPreferences GetViewPreferences(){return preferences;} int AmbientOcclusionQuality(){return ao_quality;} }
namespace app { float PresentationAspect(){return presentation_aspect;} Settings& Get(){static Settings settings;return settings;} }
#include "../src/game/view_camera_hooks.cpp"

PPC_EXTERN_FUNC(__imp__sub_822D88A8){++frame_calls;if(frame_script)frame_script(ctx);ctx.r[3]=0x12345678;}
PPC_EXTERN_FUNC(__imp__sub_823A7D00){++body_calls;ctx.r[3]=0xABCD;}
PPC_EXTERN_FUNC(__imp__sub_823B6ED8){++weapon_calls;ctx.r[3]=0xDCBA;}
PPC_EXTERN_FUNC(__imp__sub_8212B1D0){
    ++tan_calls;const uint32_t out=uint32_t(ctx.r[3]);
    WriteFloat(out,std::tan(native_h*.5f));WriteFloat(out+4,std::tan(native_v*.5f));ctx.r[11]=0xAABBCCDD;
}
PPC_EXTERN_FUNC(__imp__sub_82123230){
    ++begin_calls;const uint64_t lr=ctx.lr;
    ctx.r[3]=scratch;ctx.lr=0x821232A8;sub_8212B1D0(ctx,base);
    current_scale=Float(scratch)/std::tan(native_h*.5f);
    current_vertical_scale=Float(scratch+4)/std::tan(native_v*.5f);ctx.lr=lr;ctx.r[3]=1;
}
PPC_EXTERN_FUNC(__imp__sub_821236D8){
    ++motion_calls;const uint64_t lr=ctx.lr;
    ctx.lr=0x82123700;ctx.r[30]=0xBEEF;sub_82123230(ctx,base);
    ctx.lr=0x82123710;ctx.r[3]=scratch+16;sub_8212B1D0(ctx,base);
    previous_scale=Float(scratch+16)/std::tan(native_h*.5f);
    previous_vertical_scale=Float(scratch+20)/std::tan(native_v*.5f);ctx.lr=lr;ctx.r[3]=1;
}
PPC_EXTERN_FUNC(__imp__sub_821234F8){
    ++render_calls;ctx.r[1]=scene_stack;ObserveViewScene(ctx,base);
    if(render_script)render_script(ctx);ctx.r[3]=1;
}
PPC_EXTERN_FUNC(__imp__sub_82145600){if(opaque_script)opaque_script(ctx);ctx.r[3]=0x4321;}
PPC_EXTERN_FUNC(__imp__sub_82146250){}
PPC_EXTERN_FUNC(__imp__sub_8213F480){
    ++object_calls;ctx.r[1]=stack;
    for(unsigned i=0;i<16;++i)WriteFloat(stack+96+4*i,(i+1.f)/(i<4?current_scale:i<8?current_vertical_scale:1));
    if(invalid_matrix)WriteFloat(stack+96+12,std::numeric_limits<float>::infinity());
    const auto before=ctx;ApplyViewModelClip(ctx,base);
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"current draw hook preserves complete PPC context");
    for(unsigned i=0;i<16;++i)current_matrix[i]=Float(stack+96+4*i);ctx.r[3]=0x1234;
}
PPC_EXTERN_FUNC(__imp__sub_821456F8){
    ++previous_calls;ctx.r[1]=stack;
    for(unsigned i=0;i<16;++i)WriteFloat(stack+96+4*i,(i+101.f)/(i<4?previous_scale:i<8?previous_vertical_scale:1));
    const auto before=ctx;ApplyPreviousViewModelClip(ctx,base);
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"previous draw hook preserves complete PPC context");
    for(unsigned i=0;i<16;++i)previous_matrix[i]=Float(stack+96+4*i);ctx.r[3]=0x5678;
}
namespace {
void Viewport(PPCContext& ctx){ctx.r[24]=player;BeginViewProjection(ctx,kernel::g_base);}
void Models(PPCContext& ctx){
    ctx.r[3]=body;ctx.r[4]=player;sub_823A7D00(ctx,kernel::g_base);
    ctx.r[3]=weapon;ctx.r[4]=player;sub_823B6ED8(ctx,kernel::g_base);
}
void Projection(PPCContext& ctx,bool motion){
    ctx.r[30]=camera;ctx.lr=motion?0x822D8E08:0x822D8F00;
    if(motion)sub_821236D8(ctx,kernel::g_base);else{sub_82123230(ctx,kernel::g_base);previous_scale=current_scale;previous_vertical_scale=current_vertical_scale;}
}
void Draw(PPCContext& ctx,uint32_t object,bool wrong_scene=false,uint32_t kind=0,bool wrong_caller=false){
    ctx.r[7]=wrong_scene?scene+4:scene;ctx.r[4]=kind;ctx.r[31]=object;ctx.lr=wrong_caller?0:0x8213ED68;
    sub_8213F480(ctx,kernel::g_base);
    ctx.r[22]=wrong_scene?scene+4:scene;ctx.r[3]=kind;ctx.r[4]=object;ctx.lr=wrong_caller?0:0x8213ED50;
    sub_821456F8(ctx,kernel::g_base);
}
void Render(PPCContext& ctx,bool other=false){ctx.r[31]=camera;ctx.lr=other?0:0x8233C274;sub_821234F8(ctx,kernel::g_base);}
void MatrixExpected(float horizontal,float vertical){
    for(unsigned i=0;i<16;++i){
        Check(Near(current_matrix[i],(i+1.f)/(i<4?horizontal:i<8?vertical:1)),"current projection XY independent; Z/W native");
        Check(Near(previous_matrix[i],(i+101.f)/(i<4?horizontal:i<8?vertical:1)),"previous projection XY independent; Z/W native");
    }
}
void MatrixExpected(float divisor){MatrixExpected(divisor,divisor);}
void Frame(){PPCContext ctx{};ctx.r[1]=stack;sub_822D88A8(ctx,kernel::g_base);Check(ctx.r[3]==0x12345678,"original frame return preserved");Check(!view.in_frame&&!view.eligible&&!view.rendering&&view.model_count==0,"frame scope releases all guest references");}
}
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t(1)<<32,MEM_RESERVE,PAGE_READWRITE));
    if(!kernel::g_base)return 2;
    for(auto page:pages)if(!VirtualAlloc(kernel::g_base+page,4096,MEM_COMMIT,PAGE_READWRITE))return 3;
    for(float aspect:{16.f/9.f,7.f/3.f,3440.f/1440.f,32.f/9.f})for(bool motion:{false,true})
    for(uint32_t world:{50u,100u,150u,200u})for(uint32_t weapons:{50u,100u,150u}){
        Reset();presentation_aspect=aspect;preferences.world_fov_percent=world;preferences.weapon_fov_percent=weapons;
        const float wide=aspect/(16.f/9.f);
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,motion);
            Check(Near(current_scale,(world/100.f)*wide)&&Near(previous_scale,(world/100.f)*wide),"ultrawide adds horizontal view to both current and previous main projections");
            Check(Near(current_vertical_scale,world/100.f)&&Near(previous_vertical_scale,world/100.f),"ultrawide preserves native vertical FOV and selected world FOV");Render(ctx);};
        render_script=[&](PPCContext& ctx){for(auto object:{body_model,weapon_model,second_model}){Draw(ctx,object);MatrixExpected((weapons/100.f)*wide,weapons/100.f);}Draw(ctx,npc);MatrixExpected((world/100.f)*wide,world/100.f);};
        Frame();
    }
    // Main cinematic projections use the same native viewport callers before
    // the mode dispatcher. Only aspect expands there; gameplay sliders do not.
    for(bool motion:{false,true})for(uint32_t mode=0;mode<=6;++mode){
        Reset();presentation_aspect=32.f/9.f;preferences.world_fov_percent=150;preferences.weapon_fov_percent=50;
        kernel::W32(camera+604,mode);
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,motion);
            const float world=mode?1.f:1.5f;
            Check(Near(current_scale,2*world)&&Near(previous_scale,2*world)&&Near(current_vertical_scale,world)&&Near(previous_vertical_scale,world),"main native cinematic modes widen horizontally without gameplay FOV override");
            Check(view.eligible==!mode && view.model_count==(mode?0:3),"cinematic modes never enroll gameplay weapon models");};Frame();
    }
    for(unsigned gate=0;gate<4;++gate){
        Reset();presentation_aspect=7.f/3.f;preferences.world_fov_percent=200;preferences.weapon_fov_percent=50;
        if(gate==0)kernel::W32(0x82936328,1);if(gate==1)kernel::W8(0x829363E4,1);
        if(gate==2)preferences.world_fov_percent=201;if(gate==3)preferences.weapon_fov_percent=151;
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,true);
            Check(!view.eligible&&view.model_count==0&&Near(current_scale,(7.f/3.f)/(16.f/9.f))&&Near(current_vertical_scale,1),"valid main viewport aspect survives gameplay preference/state rejection");};Frame();
    }
    for(unsigned guard=0;guard<7;++guard){
        Reset();presentation_aspect=32.f/9.f;
        if(guard==0)kernel::W32(camera+4,player+4);if(guard==1)kernel::W32(player+208,0);
        if(guard==2)kernel::W32(player+208,0xFFFFFF00);if(guard==3)committed=false;
        frame_script=[&](PPCContext& ctx){if(guard!=4)Viewport(ctx);
            ctx.r[30]=guard==5?camera+4:camera;ctx.lr=guard==6?0:0x822D8F00;sub_82123230(ctx,kernel::g_base);
            Check(Near(current_scale,1)&&Near(current_vertical_scale,1),"invalid, foreign, unobserved or secondary projection does not widen");};Frame();
    }
    for(float invalid:{4.f/3.f,0.f,-1.f,4.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){
        Reset();presentation_aspect=invalid;
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Projection(ctx,true);Check(Near(current_scale,1)&&Near(previous_scale,1)&&Near(current_vertical_scale,1),"invalid or narrower presentation preserves native projection");};Frame();
    }
    for(bool antenna:{false,true})for(bool motion:{false,true}){
        Reset();presentation_aspect=32.f/9.f;preferences.world_fov_percent=150;preferences.weapon_fov_percent=50;
        kernel::W32(antenna?special+92:ladder+68,antenna?antenna_fx:ladder_fx);
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,motion);Render(ctx);};
        render_script=[&](PPCContext& ctx){for(auto object:{body_model,weapon_model,second_model,npc}){Draw(ctx,object);MatrixExpected(3,1.5f);}};Frame();
    }
    Reset();presentation_aspect=32.f/9.f;preferences.world_fov_percent=150;
    frame_script=[&](PPCContext& ctx){Viewport(ctx);presentation_aspect=16.f/9.f;Projection(ctx,true);
        Check(Near(current_scale,3)&&Near(previous_scale,3)&&Near(current_vertical_scale,1.5f),"one viewport snapshots aspect for both motion projections");
        Viewport(ctx);Projection(ctx,true);Check(Near(current_scale,1.5f),"next viewport observes changed presentation without stale aspect");};Frame();
    Reset();presentation_aspect=32.f/9.f;
    frame_script=[&](PPCContext& ctx){Viewport(ctx);Projection(ctx,true);ctx.lr=0;sub_82123230(ctx,kernel::g_base);
        Check(Near(current_scale,1)&&Near(current_vertical_scale,1),"nested reflection or offscreen scene retains native aspect");};Frame();
    for(bool motion:{false,true})for(uint32_t world:{50u,100u,150u,200u})for(uint32_t weapons:{50u,100u,150u}){
        Reset();preferences.world_fov_percent=world;preferences.weapon_fov_percent=weapons;
        const auto original_player=std::array<uint32_t,3>{kernel::R32(player+208),kernel::R32(camera+292),kernel::R32(camera+296)};
        render_script=[&](PPCContext& ctx){for(auto object:{body_model,weapon_model,second_model}){Draw(ctx,object);MatrixExpected(weapons/100.f);}Draw(ctx,npc);MatrixExpected(world/100.f);};
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,motion);Check(Near(current_scale,world/100.f)&&Near(previous_scale,world/100.f),"world current/previous native tangent scaling agrees");Render(ctx);};
        Frame();Check(frame_calls==1&&body_calls==1&&weapon_calls==1&&begin_calls==1&&motion_calls==unsigned(motion)&&tan_calls==1+unsigned(motion)&&render_calls==1&&object_calls==4&&previous_calls==4,"every original called exactly once per requested native operation");
        Check(kernel::R32(player+208)==original_player[0]&&kernel::R32(camera+292)==original_player[1]&&kernel::R32(camera+296)==original_player[2],"persistent camera/model inputs untouched");
    }
    // Exact native active references, not a weapon enum or the grabbed byte:
    // entry and release must align hands with geometry too. Both projections
    // follow the current world slider, then ordinary weapon FOV resumes.
    for(bool antenna:{false,true})for(bool motion:{false,true})for(uint32_t world:{50u,100u,150u,200u})for(uint32_t weapons:{50u,100u,130u,150u}){
        Reset();preferences.world_fov_percent=world;preferences.weapon_fov_percent=weapons;
        const auto saved=preferences;
        const uint32_t ref=antenna?special+92:ladder+68,active=antenna?antenna_fx:ladder_fx;
        bool anchored=false;
        render_script=[&](PPCContext& ctx){for(auto object:{body_model,weapon_model,second_model}){Draw(ctx,object);MatrixExpected((anchored?world:weapons)/100.f);}Draw(ctx,npc);MatrixExpected(world/100.f);};
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Check(view.world_anchored==anchored,"only active native ladder/antenna owns world projection");Models(ctx);Projection(ctx,motion);Render(ctx);};
        Frame(); // Merely standing near an available interaction does nothing.
        anchored=true;kernel::W32(ref,active);
        Frame(); // Entry, before antenna grabbed flag is set.
        kernel::W8(antenna_fx+264,1);Frame();
        kernel::W8(antenna_fx+264,0);kernel::W8(antenna_fx+265,1);Frame();
        anchored=false;kernel::W32(ref,0);Frame();
        Check(preferences.world_fov_percent==saved.world_fov_percent&&preferences.weapon_fov_percent==saved.weapon_fov_percent,"interaction never changes either saved FOV setting");
    }
    for(bool antenna:{false,true})for(unsigned guard=0;guard<6;++guard){
        Reset();preferences.world_fov_percent=150;preferences.weapon_fov_percent=130;
        const uint32_t component=antenna?special:ladder,owner_slot=player+(antenna?232:220),ref=component+(antenna?92:68),active=antenna?antenna_fx:ladder_fx;
        kernel::W32(ref,active);
        if(guard==0)kernel::W32(owner_slot,0);
        if(guard==1)kernel::W32(component+4,player+4);
        if(guard==2)kernel::W32(component,0x82000000);
        if(guard==3)kernel::W32(ref,0x75000);
        if(guard==4)kernel::W32(active,0x82000000);
        if(guard==5)kernel::W32(owner_slot,0xFFFFFFE0);
        frame_script=[&](PPCContext& ctx){Viewport(ctx);Check(!view.world_anchored,"foreign/invalid interaction references cannot override weapon FOV");Models(ctx);Projection(ctx,true);Render(ctx);};
        render_script=[&](PPCContext& ctx){Draw(ctx,body_model);MatrixExpected(1.3f);};Frame();
    }
    for(unsigned guard=0;guard<10;++guard){
        Reset();preferences.world_fov_percent=200;preferences.weapon_fov_percent=50;
        if(guard==0)kernel::W32(0x82936328,1);if(guard==1)kernel::W8(0x829363E4,1);
        if(guard==2)kernel::W32(camera+604,2);if(guard==3)kernel::W32(camera+4,player+4);
        if(guard==4)kernel::W32(player+208,0);if(guard==5)preferences.world_fov_percent=201;
        if(guard==6)preferences.weapon_fov_percent=151;if(guard==7)committed=false;
        render_script=[&](PPCContext& ctx){Draw(ctx,body_model);MatrixExpected(1);};
        frame_script=[&](PPCContext& ctx){if(guard!=8)Viewport(ctx);Models(ctx);if(guard==9){ctx.r[30]=camera;ctx.lr=0;sub_82123230(ctx,kernel::g_base);}else Projection(ctx,true);Render(ctx,guard==9);};
        Frame();Check(Near(current_scale,1),"frontend/loading/cutscene/invalid/unrelated calls retain native world projection");
    }
    for(unsigned mismatch=0;mismatch<5;++mismatch){
        Reset();preferences.world_fov_percent=150;preferences.weapon_fov_percent=50;
        render_script=[&](PPCContext& ctx){Draw(ctx,mismatch==0?npc:body_model,mismatch==1,mismatch==2?1:0,mismatch==3);MatrixExpected(1.5f);};
        frame_script=[&](PPCContext& ctx){Viewport(ctx);if(mismatch!=4)Models(ctx);Projection(ctx,true);Render(ctx);};Frame();
    }
    // Native zoom changes angle inputs each frame; neither slider replaces them.
    Reset();preferences.world_fov_percent=150;preferences.weapon_fov_percent=125;
    frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,true);Check(Near(Float(scratch),std::tan(native_h*.5f)*1.5f),"native zoom tangent retained under world ratio");Render(ctx);};
    render_script=[&](PPCContext& ctx){Draw(ctx,weapon_model);MatrixExpected(1.25f);};
    native_h=.4f;native_v=.25f;Frame();native_h=1.5f;native_v=.9f;Frame();
    // An unrelated nested scene cannot overwrite main-camera compensation.
    Reset();preferences.world_fov_percent=200;preferences.weapon_fov_percent=100;
    frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Projection(ctx,true);const float old=view.applied_world;ctx.lr=0;sub_82123230(ctx,kernel::g_base);Check(view.applied_world==old,"unrelated BeginScene cannot overwrite tracked main projection");current_scale=previous_scale=current_vertical_scale=previous_vertical_scale=old;Render(ctx);};
    render_script=[&](PPCContext& ctx){Draw(ctx,body_model);MatrixExpected(1);};Frame();
    // Viewport resets remove stale handles; exceptional unwinding clears scope.
    Reset();frame_script=[&](PPCContext& ctx){Viewport(ctx);Models(ctx);Check(view.model_count==3,"exact first-person body and both weapon handles observed");Viewport(ctx);Check(view.model_count==0,"next viewport clears old first-person handles");throw std::runtime_error("native exception fixture");};
    try{Frame();Check(false,"fixture must throw");}catch(const std::runtime_error&){}
    Check(!view.in_frame&&!view.eligible&&!projection_scope&&clip_scale==1&&tangent_scale==1,"unwinding restores all thread-local state");
    // Default hooks are bit-identical even for exceptional native bit patterns.
    Reset();PPCContext ctx;std::memset(&ctx,0x5A,sizeof(ctx));ctx.r[1]=stack;const auto before=ctx;
    for(unsigned i=0;i<16;++i)kernel::W32(stack+96+i*4,0x7F800000u+i);
    std::array<uint8_t,64> bits{};std::memcpy(bits.data(),kernel::g_base+stack+96,64);
    ApplyViewModelClip(ctx,kernel::g_base);ApplyPreviousViewModelClip(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0&&std::memcmp(bits.data(),kernel::g_base+stack+96,64)==0,"100% clip hooks preserve exact register/matrix bits");
    // Marker tangents use the same ratio before native screen visibility tests.
    for(uint32_t percent:{50u,100u,150u,200u}){
        Reset();preferences.world_fov_percent=percent;ctx={};ctx.r[31]=camera;ctx.f[1]=.75;
        const auto native=ctx;ApplyWorldMarkerTangent(ctx,kernel::g_base);auto expected=native;expected.f[1]=float(.75f*(percent/100.f));
        Check(std::memcmp(&ctx,&expected,sizeof(ctx))==0,"world marker tangent matches renderer; every other register retained");
    }
    for(unsigned guard=0;guard<7;++guard){Reset();preferences.world_fov_percent=200;ctx={};ctx.r[31]=camera;ctx.f[1]=.75;
        if(guard==0)kernel::W32(0x82936328,1);if(guard==1)kernel::W8(0x829363E4,1);if(guard==2)kernel::W32(camera+604,2);if(guard==3)kernel::W32(player+320,0);if(guard==4)kernel::W32(player+208,0);if(guard==5)ctx.f[1]=std::numeric_limits<double>::quiet_NaN();if(guard==6)committed=false;
        const auto native=ctx;ApplyWorldMarkerTangent(ctx,kernel::g_base);Check(std::memcmp(&ctx,&native,sizeof(ctx))==0,"invalid/non-player marker projection remains native");}
    Reset();preferences.world_fov_percent=50;ctx={};ctx.r[31]=camera;ctx.f[1]=std::numeric_limits<float>::denorm_min();
    const auto subnormal=ctx;ApplyWorldMarkerTangent(ctx,kernel::g_base);Check(std::memcmp(&ctx,&subnormal,sizeof(ctx))==0,"marker underflow cannot introduce zero tangent");
    Reset();preferences.world_fov_percent=200;preferences.weapon_fov_percent=50;invalid_matrix=true;
    frame_script=[&](PPCContext& c){Viewport(c);Models(c);Projection(c,false);Render(c);};
    render_script=[&](PPCContext& c){Draw(c,body_model);Check(current_matrix[0]==.5f&&current_matrix[1]==1.f&&std::isinf(current_matrix[3]),"nonfinite clip matrix is rejected atomically without partial row edits");};Frame();
    // Default tangent conversion still invokes native once, preserving its bits.
    Reset();ctx={};ctx.r[3]=scratch;ctx.lr=0x821232A8;native_h=std::numeric_limits<float>::infinity();
    sub_8212B1D0(ctx,kernel::g_base);const auto native_nan=kernel::R32(scratch);
    Check(tan_calls==1&&std::isnan(Float(scratch))&&native_nan==std::bit_cast<uint32_t>(std::tan(native_h*.5f)),"unscoped native conversion preserves nonfinite result bits");
    Reset();preferences.world_fov_percent=50;native_h=std::numeric_limits<float>::denorm_min();
    frame_script=[&](PPCContext& c){Viewport(c);Projection(c,false);Check(Float(scratch)==0&&view.applied_world==1,"nonpositive/underflowed native tangent is not promoted to an applied scale");};Frame();
    // Foreign actors' callbacks cannot enroll objects in this viewport.
    Reset();preferences.weapon_fov_percent=50;kernel::W32(body+4,player+4);kernel::W32(weapon+20,player+4);
    frame_script=[&](PPCContext& c){Viewport(c);Models(c);Check(view.model_count==0,"foreign body and weapon owners excluded");Projection(c,false);Render(c);};
    render_script=[&](PPCContext& c){Draw(c,body_model);MatrixExpected(1);};Frame();
    // AO consumes an immutable, native main-camera snapshot only in the
    // matching opaque pass. Menu/weapon/reflection projections stay untagged.
    uint64_t last_scene_id=0;
    for(unsigned reject=0;reject<15;++reject){
        Reset();ao_quality=reject==1?0:2;
        if(reject==2)kernel::W8(scene+320,1);
        if(reject==3)WriteFloat(scene+352,0);
        if(reject==4)WriteFloat(scene+356,std::numeric_limits<float>::infinity());
        if(reject==5)WriteFloat(scene+360,std::numeric_limits<float>::quiet_NaN());
        if(reject==6)WriteFloat(scene+368,-1);
        if(reject==7)kernel::W32(scene+400,0);
        if(reject==8)kernel::W32(scene+404,16385);
        if(reject==14)kernel::W32(camera+604,1);
        frame_script=[&](PPCContext& c){Viewport(c);Render(c,reject==9);};
        render_script=[&](PPCContext& c){
            auto snapshot=gpu::current_scene_projection;
            Check(!snapshot.opaque_pass,"scene snapshot alone does not authorize AO");
            if(reject==10)WriteFloat(scene+368,.01f);
            if(reject==11)WriteFloat(scene+352,1.2f);
            c.lr=reject==12?0:0x82141CEC;c.r[4]=reject==13?scene+4:scene;
            sub_82145600(c,kernel::g_base);
            Check(c.r[3]==0x4321,"native opaque-pass return preserved");
            Check(gpu::current_scene_projection.id==snapshot.id&&!gpu::current_scene_projection.opaque_pass,
                  "leaving opaque pass restores metadata and excludes later light/HUD passes");
            c.lr=reject==12?0:0x82141CFC;c.r[4]=reject==13?scene+4:scene;
            sub_82146250(c,kernel::g_base);
            Check(gpu::current_scene_projection.lighting_complete==(reject==0),
                  "only matching world lighting completion enables contact composition");
        };
        opaque_script=[&](PPCContext&){
            const auto p=gpu::current_scene_projection;
            Check(p.opaque_pass==(reject==0),"only validated native main opaque pass qualifies");
            if(reject==0){
                Check(p.valid&&p.id>last_scene_id&&p.tan_x==.9f&&p.tan_y==.5f&&p.near_z==2.2f&&p.viewport.x2==1280&&p.viewport.y2==720,
                      "exact completed native projection and full viewport copied");
                last_scene_id=p.id;
            }
        };Frame();
        Check(!gpu::current_scene_projection.valid&&!gpu::current_scene_projection.opaque_pass&&!gpu::current_scene_projection.lighting_complete,
              "main frame exit leaves no stale scene metadata");
    }
    Reset();ao_quality=2;
    frame_script=[&](PPCContext& c){Viewport(c);Render(c);};
    render_script=[&](PPCContext& c){
        const auto outer=gpu::current_scene_projection;
        c.lr=0x82141CEC;c.r[4]=scene;
        opaque_script=[&](PPCContext&){throw std::runtime_error("opaque exception fixture");};
        try{sub_82145600(c,kernel::g_base);}catch(const std::runtime_error&){}
        Check(SameProjection(gpu::current_scene_projection,outer)&&!gpu::current_scene_projection.opaque_pass,
              "opaque exception restores main scope without authorizing later passes");
        throw std::runtime_error("scene exception fixture");
    };
    try{Frame();}catch(const std::runtime_error&){}
    Check(!gpu::current_scene_projection.valid,"exceptional main scene/frame exit clears metadata");
    VirtualFree(kernel::g_base,0,MEM_RELEASE);std::printf("PASS: %u production camera FOV checks\n",passed);
}
