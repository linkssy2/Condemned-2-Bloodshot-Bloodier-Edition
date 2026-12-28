#include "view_cinematic_hooks.h"
#include "app/app.h"
#include "common/view_settings.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

PPC_EXTERN_FUNC(__imp__sub_82350658);

namespace {
bool Trace() { static const bool enabled = diag::Requested("C2_INPUT_TRACE"); return enabled; }
bool Range(uint32_t address, uint32_t size) {
    if (!address || !size || address > UINT32_MAX-size) return false;
    for (uint32_t i=0; i<size; ++i) if (!mem::IsCommitted(address+i)) return false;
    return true;
}
float ReadFloat(uint32_t address) { return std::bit_cast<float>(kernel::R32(address)); }
void WriteFloat(uint32_t address, float value) { kernel::W32(address,std::bit_cast<uint32_t>(value)); }
struct Vertex { float x,y,z; uint32_t color; float u,v; };
static_assert(sizeof(Vertex)==24);
struct MovieBars {
    uint32_t stack=0,width=0,height=0;
    std::array<uint8_t,4*sizeof(Vertex)> quad{};
};
thread_local std::array<MovieBars,2> movie_bars;

uint64_t PrimitiveCall(const PPCContext& original,uint32_t frame,uint32_t function,std::initializer_list<uint32_t> args) {
    PPCContext call=original;call.r[1]=frame;
    kernel::W32(frame,uint32_t(original.r[1]));
    return kernel::CallGuest(call,function,args);
}

void DrawMovieBars(PPCContext& ctx,unsigned quad_offset) {
    auto& pending=movie_bars[quad_offset==112?0:1];
    const auto bars=pending;pending={};
    const uint32_t sp=uint32_t(ctx.r[1]),primitive=uint32_t(ctx.r[3]);
    if(!bars.stack||bars.stack!=sp||sp<0x6000||!Range(sp+quad_offset,uint32_t(bars.quad.size()))||
       std::memcmp(kernel::HostPtr(sp+quad_offset),bars.quad.data(),bars.quad.size())||!Range(primitive,53)||
       kernel::R32(primitive)!=0x820921F8||kernel::R8(primitive+52)!=3)return;
    constexpr uint32_t mode=0x82125FB0,draw=0x82126470;
    const uint32_t frame=(sp-0x4000)&~15u,quad=frame+0x100;
    if(!Range(frame-0x1000,0x3000))return;
    const float left=ReadFloat(sp+quad_offset),top=ReadFloat(sp+quad_offset+4);
    const float right=ReadFloat(sp+quad_offset+24),bottom=ReadFloat(sp+quad_offset+52);
    const float correction=quad_offset==112?.5f:0.f;
    std::array<std::array<float,4>,2> rectangles;
    // Native letterbox82350658 overscans the outside by10 pixels. Shared inner
    // edges match the corrected movie quad, leaving its pixels/fade untouched.
    if(left+correction>.001f)
        rectangles={{{-10,-10,left,float(bars.height)+10},{right,-10,float(bars.width)+10,float(bars.height)+10}}};
    else if(top+correction>.001f)
        rectangles={{{-10,-10,float(bars.width)+10,top},{-10,bottom,float(bars.width)+10,float(bars.height)+10}}};
    else return;
    // Both exact hook sites have already drawn the film in textured mode3.
    // Switching modes clears the material at primitive+12 (82125FB0), so this
    // must run after the film draw, never between texture setup and that draw.
    // The native black-bar routine proves mode2/+60 uses XY,Z,ARGB (no UVs).
    // Its default sampler differs from the three retained film-plane samplers.
    struct RestoreMode {
        const PPCContext& context;uint32_t frame,mode,primitive;
        ~RestoreMode(){PrimitiveCall(context,frame,mode,{primitive,3});}
    } restore{ctx,frame,mode,primitive};
    PrimitiveCall(ctx,frame,mode,{primitive,2});
    for(const auto& r:rectangles) {
        const std::array<float,4> x{r[0],r[2],r[2],r[0]},y{r[1],r[1],r[3],r[3]};
        for(unsigned i=0;i<4;++i) {
            WriteFloat(quad+16*i,x[i]);WriteFloat(quad+16*i+4,y[i]);
            WriteFloat(quad+16*i+8,1);kernel::W32(quad+16*i+12,0xFF000000);
        }
        PrimitiveCall(ctx,frame,draw,{primitive,quad,1});
    }
}

// Both exact TU paths finish a four-vertex video-only quad before this hook.
// Crop its existing UV range (including padding/half-texel choices), leaving
// native decode, audio, subtitles, HUD and all subsequent draws untouched.
void FillMovie(PPCContext& ctx, unsigned quad_offset, unsigned width_offset, unsigned height_offset,
               unsigned source_width_offset, unsigned source_height_offset, const char* path) {
    auto& pending=movie_bars[quad_offset==112?0:1];pending={};
    const auto preferences = condemned2::GetViewPreferences();
    const bool fill = preferences.movie_fill;
    const uint32_t zoom = preferences.movie_zoom_percent;
    if (zoom<100 || zoom>150) return;
    const bool trace = Trace();
    const bool frontend = quad_offset==112;
    const double presentation=app::PresentationAspect();
    if(!std::isfinite(presentation)||presentation<=0)return;
    const bool wide=presentation>16.0/9.0+0.00001;
    const bool edit = fill || zoom!=100 || frontend || wide;
    if (!edit && !trace) return;
    const uint32_t sp=uint32_t(ctx.r[1]);
    if (!Range(sp,quad_offset+4*sizeof(Vertex))) return;
    const uint32_t width=kernel::R32(sp+width_offset),height=kernel::R32(sp+height_offset);
    const uint32_t source_width=kernel::R32(sp+source_width_offset),source_height=kernel::R32(sp+source_height_offset);
    for (uint32_t dimension : {width,height,source_width,source_height}) if (!dimension || dimension>16384) return;
    std::array<Vertex,4> vertices{};
    for (unsigned i=0;i<4;++i) {
        const uint32_t at=sp+quad_offset+i*sizeof(Vertex);
        vertices[i]={ReadFloat(at),ReadFloat(at+4),ReadFloat(at+8),kernel::R32(at+12),ReadFloat(at+16),ReadFloat(at+20)};
        for (float value : {vertices[i].x,vertices[i].y,vertices[i].z,vertices[i].u,vertices[i].v})
            if (!std::isfinite(value)) return;
    }
    const auto& a=vertices[0];const auto& b=vertices[1];const auto& c=vertices[2];const auto& d=vertices[3];
    if (!(a.x<b.x && a.y<d.y) || b.x!=c.x || a.x!=d.x || a.y!=b.y || c.y!=d.y ||
        a.u!=d.u || b.u!=c.u || a.v!=b.v || c.v!=d.v || a.u<0 || a.v<0 || b.u>1 || c.v>1 ||
        !(a.u<b.u && a.v<c.v)) return;
    const float original_x=a.x,original_y=a.y,original_width=b.x-a.x,original_height=d.y-a.y;
    if (edit) {
        const double destination_aspect=wide?presentation:double(width)/height,source_aspect=double(source_width)/source_height;
        const double zoom_crop=100.0/zoom;
        const double crop_u=(fill?std::min(1.0,destination_aspect/source_aspect):1.0)*zoom_crop;
        const double crop_v=(fill?std::min(1.0,source_aspect/destination_aspect):1.0)*zoom_crop;
        const double center_u=(double(a.u)+b.u)*0.5,center_v=(double(a.v)+c.v)*0.5;
        const double half_u=(double(b.u)-a.u)*crop_u*0.5,half_v=(double(c.v)-a.v)*crop_v*0.5;
        const float u0=float(center_u-half_u),u1=float(center_u+half_u),v0=float(center_v-half_v),v1=float(center_v+half_v);
        const double fit_w=fill?1.0:std::min(1.0,source_aspect/destination_aspect);
        const double fit_h=fill?1.0:std::min(1.0,destination_aspect/source_aspect);
        const float left=float((1-fit_w)*width/2),top=float((1-fit_h)*height/2);
        const float right=float((1+fit_w)*width/2),bottom=float((1+fit_h)*height/2);
        const std::array<float,4> x{left,right,right,left},y{top,top,bottom,bottom};
        const std::array<float,4> u{u0,u1,u1,u0},v{v0,v0,v1,v1};
        for (unsigned i=0;i<4;++i) {
            const uint32_t at=sp+quad_offset+i*sizeof(Vertex);
            if (fill||wide) { WriteFloat(at,x[i]);WriteFloat(at+4,y[i]); }
            WriteFloat(at+16,u[i]);WriteFloat(at+20,v[i]);
        }
    }
    // Frontend videos use integer edges with D3D9 pixel centres. Compensate
    // the rasterizer's half-pixel offset so upscaling cannot expose the menu.
    if (frontend) for (unsigned i=0;i<4;++i) {
        const uint32_t at=sp+quad_offset+i*sizeof(Vertex);
        WriteFloat(at,ReadFloat(at)-0.5f);WriteFloat(at+4,ReadFloat(at+4)-0.5f);
    }
    if(wide&&!fill) {
        pending.stack=sp;pending.width=width;pending.height=height;
        std::memcpy(pending.quad.data(),kernel::HostPtr(sp+quad_offset),pending.quad.size());
    }
    static std::atomic<unsigned> reports{0};
    static thread_local std::array<uint64_t,2> previous{~uint64_t(0),~uint64_t(0)};
    uint64_t signature=fill;
    for (uint32_t value : {width,height,source_width,source_height,zoom}) signature=(signature^value)*1099511628211ull;
    auto& last=previous[quad_offset==112?0:1];
    const bool changed=signature!=last;last=signature;
    if (trace && changed && reports.fetch_add(1)<32)
        LOGR("cinematic view: path=%s mode=%s zoom=%u source=%ux%u target=%ux%u native_quad=(%.2f,%.2f,%.2f,%.2f) applied=%u",
             path,fill?"Fill":"Fit",zoom,source_width,source_height,width,height,original_x,original_y,original_width,original_height,unsigned(edit));
}
}

// M01_LookOut_DO hides the attacker while M01_RealStupid_SA positions him.
// Its one-second reveal lands after the camera has rolled up to face him.
// Reveal at the end of the scripted fade-in, while still facing the ground.
void TimeAlleyAttackerReveal(PPCContext& ctx,uint8_t*) {
    constexpr char reveal[]="msg OAlley_Inferi (hidden 0)";
    const uint32_t timer=uint32_t(ctx.r[4]);
    if(!kernel::g_base || !Range(timer,104) || kernel::R32(timer)!=0x82036924 ||
       ReadFloat(timer+4)!=1.f || kernel::R32(timer+96)!=sizeof(reveal)-1 ||
       kernel::R32(timer+100)<sizeof(reveal)-1) return;
    // The command at +76 uses heap storage for strings longer than 15 bytes.
    const uint32_t command=kernel::R32(timer+80);
    if(Range(command,sizeof(reveal)) && std::memcmp(kernel::g_base+command,reveal,sizeof(reveal))==0)
        WriteFloat(timer+4,0.3f);
}

// realityRip starts a key only after its start time but retires the previous
// one at its end. At an exact shared boundary keep the outgoing film frame
// until the next update. Leave the authored gaps, clock and final fade alone.
void HoldFilmBurnBoundary(PPCContext& ctx,uint8_t*) {
    if(ctx.f[0]!=ctx.f[30] || !kernel::g_base) return;
    const uint32_t fx=uint32_t(ctx.r[28]),next=uint32_t(ctx.r[29]);
    if(!Range(fx,20) || kernel::R32(fx)!=0x820192F4 || ReadFloat(fx+16)!=7.6f ||
       next==fx+4 || !Range(next,12)) return;
    auto film=[](uint32_t key)->uint32_t {
        if(!Range(key,24) || kernel::R32(key)!=0x82096620) return 0;
        const uint32_t props=kernel::R32(key+20);
        if(!Range(props,64) || kernel::R32(props)!=0x8209660C) return 0;
        constexpr char path[]="fx\\overlay\\world\\burn\\filmburn_";
        const uint32_t material=kernel::R32(props+60);
        return Range(material,sizeof(path)-1) &&
            std::memcmp(kernel::g_base+material,path,sizeof(path)-1)==0 ? props : 0;
    };
    const uint32_t current=film(uint32_t(ctx.r[31])),following=film(kernel::R32(next+8));
    if(current && following && ReadFloat(current+8)==ctx.f[0] && ReadFloat(following+4)==ctx.f[0])
        ctx.r[30]=0; // Native end-of-key flag, local to this update.
}

void ApplyFrontendMovieFill(PPCContext& ctx,uint8_t*) {
    FillMovie(ctx,112,88,92,96,100,"frontend");
}
void ApplyIngameMovieFill(PPCContext& ctx,uint8_t*) {
    FillMovie(ctx,160,100,96,112,116,"ingame");
}
void DrawFrontendMovieBars(PPCContext& ctx,uint8_t*) {DrawMovieBars(ctx,112);}
void DrawIngameMovieBars(PPCContext& ctx,uint8_t*) {DrawMovieBars(ctx,160);}

// Draw-only letterbox routine: exactly two black quads. Native fade state is
// updated in8234F7E8 by the caller before this function and remains untouched.
PPC_FUNC(sub_82350658) {
    const bool enabled=condemned2::GetViewPreferences().cutscene_borders;
    static std::atomic<unsigned> reports{0};
    static thread_local unsigned previous=~0u;
    if (Trace()) {
        const uint32_t object=uint32_t(ctx.r[3]);
        const float alpha=Range(object,4)?ReadFloat(object):-1.f;
        const unsigned state=(unsigned(enabled)<<1)|unsigned(alpha>0);
        if (state!=previous && reports.fetch_add(1)<24)
            LOGR("cinematic borders: enabled=%u skipped=%u native_alpha=%.4f",unsigned(enabled),unsigned(!enabled),alpha);
        previous=state;
    }
    if (enabled) __imp__sub_82350658(ctx,base);
}
