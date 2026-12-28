// Production movie-quad and border hooks in isolated guest memory; no game process.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include "xdk/hle.h"
#include "app/app.h"
#include "common/view_settings.h"
namespace {
std::array<uint8_t,0x9000> memory;
condemned2::ViewPreferences preferences;
unsigned checks=0,original_calls=0,logs=0;
bool committed=true,bad_scratch=false,throw_draw=false;
float presentation_aspect=16.f/9.f;
std::vector<std::array<float,4>> bar_draws;
std::vector<unsigned> bar_calls;
unsigned primitive_mode=3;
constexpr uint32_t stack=0x8000,primitive=0x1000,primitive_table=0x820921F8,mode_function=0x82125FB0,draw_function=0x82126470;
}
namespace kernel { uint8_t* g_base=memory.data(); }
namespace mem { bool IsCommitted(uint32_t address) { return committed && address>=128 && address<memory.size()&&
    !(bad_scratch&&address>=0x3000&&address<stack); } }
namespace logx { void Write(Level,const char*,...) { ++logs; } }
namespace app { float PresentationAspect() { return presentation_aspect; } }
namespace condemned2 {
ViewPreferences GetViewPreferences() { return preferences; }
}
PPC_FUNC(__imp__sub_82350658) { ++original_calls;ctx.r[3]=0x12345678;kernel::W32(stack+8,0xABCDEF01); }
#include "../src/game/view_cinematic_hooks.cpp"
namespace {
void Check(bool good,const char* reason) { ++checks;if(!good){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);} }
bool Near(double a,double b) { return std::abs(a-b)<0.00002; }
}
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t function,const uint32_t* args,size_t count) {
    Check(ctx.r[1]==stack-0x4000&&args[0]==primitive,"native bars use original interface and checked private stack");
    if(function==mode_function) {
        Check(count==2&&(args[1]==2||args[1]==3),"native primitive mode setter ABI");
        primitive_mode=args[1];bar_calls.push_back(args[1]);
    } else if(function==draw_function) {
        Check(count==3&&args[1]==stack-0x4000+0x100&&args[2]==1&&primitive_mode==2,
              "native untextured draw receives one four-vertex quad in mode2");
        bar_calls.push_back(60);
        const uint32_t q=args[1];
        for(unsigned i=0;i<4;++i)Check(ReadFloat(q+16*i+8)==1&&R32(q+16*i+12)==0xFF000000,
            "native bars use original opaque black color format and Z1 without texture UVs");
        bar_draws.push_back({ReadFloat(q),ReadFloat(q+4),ReadFloat(q+16),ReadFloat(q+36)});
        if(throw_draw)throw std::runtime_error("injected primitive draw unwind");
    } else Check(false,"only original primitive mode/quad methods invoked");
    std::memset(&ctx,0xCC,sizeof(ctx));return 0;
}
}
namespace {
struct Layout { unsigned quad,width,height,source_width,source_height;void(*call)(PPCContext&,uint8_t*); };
const Layout front{112,88,92,96,100,ApplyFrontendMovieFill},game{160,100,96,112,116,ApplyIngameMovieFill};
void Setup(const Layout& l,unsigned sw,unsigned sh,unsigned w,unsigned h,bool padded=false) {
    memory.fill(0xA5);committed=true;bad_scratch=throw_draw=false;bar_draws.clear();bar_calls.clear();primitive_mode=3;
    kernel::W32(primitive,primitive_table);kernel::W8(primitive+52,3);
    kernel::W32(stack+l.width,w);kernel::W32(stack+l.height,h);
    kernel::W32(stack+l.source_width,sw);kernel::W32(stack+l.source_height,sh);
    const double scale=std::min(double(w)/sw,double(h)/sh);
    const float width=float(std::floor(sw*scale)),height=float(std::floor(sh*scale));
    const float x=(w-width)*.5f,y=(h-height)*.5f;
    const float u0=l.quad==160?0.5f/(padded?2048.f:float(sw)):0.f,v0=l.quad==160?0.5f/(padded?2048.f:float(sh)):0.f;
    const float u1=padded?float(sw)/2048.f:1.f,v1=padded?float(sh)/2048.f:1.f;
    const float xs[]={x,x+width,x+width,x},ys[]={y,y,y+height,y+height},us[]={u0,u1,u1,u0},vs[]={v0,v0,v1,v1};
    for(unsigned i=0;i<4;++i) {
        const unsigned a=stack+l.quad+24*i;
        WriteFloat(a,xs[i]);WriteFloat(a+4,ys[i]);WriteFloat(a+8,1.f);kernel::W32(a+12,0x12345678+i);
        WriteFloat(a+16,us[i]);WriteFloat(a+20,vs[i]);
    }
}
void FillCase(const Layout& l,unsigned sw,unsigned sh,unsigned w,unsigned h,bool padded=false) {
    Setup(l,sw,sh,w,h,padded);
    preferences.movie_zoom_percent=100;
    PPCContext ctx;std::memset(&ctx,0x5A,sizeof(ctx));ctx.r[1]=stack;const auto original=ctx;
    const auto before=memory;const uint32_t q=stack+l.quad;
    const double old_u0=ReadFloat(q+16),old_u1=ReadFloat(q+24+16),old_v0=ReadFloat(q+20),old_v1=ReadFloat(q+48+20);
    preferences.movie_fill=false;l.call(ctx,kernel::g_base);
    Check(!movie_bars[l.quad==112?0:1].stack,"original16:9 Fit never schedules new movie bars");
    auto fit_expected=before;
    if(l.quad==front.quad) {
        for(unsigned i=0;i<4;++i)for(unsigned offset:{0u,4u}) {
            const unsigned at=q+24*i+offset;
            ppc_stf32(fit_expected.data()+at,ppc_ldf32(before.data()+at)-0.5f);
        }
    }
    Check(memory==fit_expected && std::memcmp(&ctx,&original,sizeof(ctx))==0,"Fit preserves data except frontend pixel-centre alignment");
    memory=before;
    preferences.movie_fill=true;l.call(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"Fill preserves all guest registers");
    const float xs[]={0,float(w),float(w),0},ys[]={0,0,float(h),float(h)};
    for(unsigned i=0;i<4;++i) {
        const float correction=l.quad==front.quad?0.5f:0.f;
        Check(ReadFloat(q+24*i)==xs[i]-correction && ReadFloat(q+24*i+4)==ys[i]-correction,"quad fills target with native pixel-centre alignment");
        Check(ReadFloat(q+24*i+8)==1 && kernel::R32(q+24*i+12)==0x12345678+i,"native Z and vertex colors retained");
    }
    const double u0=ReadFloat(q+16),u1=ReadFloat(q+40),v0=ReadFloat(q+20),v1=ReadFloat(q+68);
    Check(u0>=old_u0-1e-7 && u1<=old_u1+1e-7 && v0>=old_v0-1e-7 && v1<=old_v1+1e-7,"cropped UVs stay inside native video/padding bounds");
    Check(Near(u0+u1,old_u0+old_u1) && Near(v0+v1,old_v0+old_v1),"crop remains centered");
    const double crop_u=(u1-u0)/(old_u1-old_u0),crop_v=(v1-v0)/(old_v1-old_v0);
    Check(Near(double(sw)*crop_u/(double(sh)*crop_v),double(w)/h),"effective source aspect equals target without stretch");
    Check(Near(crop_u,1)||Near(crop_v,1),"only the excess dimension is cropped");
    bool rest=true;
    for(unsigned i=0;i<memory.size();++i) {
        bool edited=false;
        for(unsigned vertex=0;vertex<4;++vertex) {
            const unsigned at=q+24*vertex;
            edited|=(i>=at&&i<at+8)||(i>=at+16&&i<at+24);
        }
        if(!edited && memory[i]!=before[i]) rest=false;
    }
    Check(rest,"only video XY/UV bytes change; HUD, subtitle, source and global state untouched");
}
void ZoomCase(const Layout& l,bool fill,unsigned zoom) {
    // Use both padded half-texel ingame UVs and an aspect-changing4:3 movie.
    Setup(l,640,480,1280,720,true);preferences.movie_fill=fill;preferences.movie_zoom_percent=100;
    PPCContext ctx;std::memset(&ctx,0x4B,sizeof(ctx));ctx.r[1]=stack;const auto original=ctx;
    const auto native=memory;const unsigned q=stack+l.quad;
    l.call(ctx,kernel::g_base);const auto at100=memory;
    const double left=ReadFloat(q+16),right=ReadFloat(q+40),top=ReadFloat(q+20),bottom=ReadFloat(q+68);
    memory=native;preferences.movie_zoom_percent=zoom;l.call(ctx,kernel::g_base);
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"zoom preserves complete PPC context");
    const double u0=ReadFloat(q+16),u1=ReadFloat(q+40),v0=ReadFloat(q+20),v1=ReadFloat(q+68);
    Check(Near((u1-u0)/(right-left),100.0/zoom) && Near((v1-v0)/(bottom-top),100.0/zoom),"zoom crops both UV axes equally after Fit/Fill framing");
    Check(Near(u0+u1,left+right) && Near(v0+v1,top+bottom),"zoom is centered within original texture content");
    bool untouched=true;
    for(unsigned i=0;i<memory.size();++i) {
        bool uv=false;
        for(unsigned vertex=0;vertex<4;++vertex)uv|=i>=q+24*vertex+16&&i<q+24*vertex+24;
        if(!uv&&memory[i]!=at100[i])untouched=false;
    }
    Check(untouched,"zoom preserves100percent geometry,Z,colors and all non-UV memory");
    if(zoom==100)Check(memory==at100,"100percent zoom exactly preserves existing Fit/Fill output");
}
void InvalidZoom(const Layout& l,bool fill,unsigned zoom) {
    Setup(l,640,480,1280,720);preferences.movie_fill=fill;preferences.movie_zoom_percent=zoom;
    PPCContext ctx{};ctx.r[1]=stack;const auto original=ctx;const auto before=memory;l.call(ctx,kernel::g_base);
    Check(memory==before&&std::memcmp(&ctx,&original,sizeof(ctx))==0,"malformed zoom preference leaves native quad and registers unchanged");
}
void WideCase(const Layout& l,float aspect,unsigned sw,unsigned sh,bool fill,unsigned zoom) {
    Setup(l,sw,sh,1280,720,true);presentation_aspect=aspect;
    preferences.movie_fill=fill;preferences.movie_zoom_percent=zoom;
    const auto before=memory;const unsigned q=stack+l.quad;
    const double u0=ReadFloat(q+16),u1=ReadFloat(q+40),v0=ReadFloat(q+20),v1=ReadFloat(q+68);
    PPCContext ctx{};ctx.r[1]=stack;ctx.r[3]=primitive;const auto original=ctx;l.call(ctx,kernel::g_base);
    const double correction=l.quad==front.quad?.5:0;
    const double x=ReadFloat(q)+correction,y=ReadFloat(q+4)+correction;
    const double w=ReadFloat(q+24)-ReadFloat(q),h=ReadFloat(q+52)-ReadFloat(q+4);
    const double displayed_aspect=(w/1280*aspect)/(h/720),source_aspect=double(sw)/sh;
    Check(Near(displayed_aspect,fill?aspect:source_aspect),"wide FMV preserves source proportions in Fit and fills selected aspect in Fill");
    Check(std::abs(2*x+w-1280)<.0001&&std::abs(2*y+h-720)<.0001,"wide FMV remains centered within float vertex precision");
    const double ucrop=(ReadFloat(q+40)-ReadFloat(q+16))/(u1-u0);
    const double vcrop=(ReadFloat(q+68)-ReadFloat(q+20))/(v1-v0);
    Check(Near(ucrop,(fill?std::min(1.,double(aspect)/source_aspect):1.)*100/zoom)&&
          Near(vcrop,(fill?std::min(1.,source_aspect/aspect):1.)*100/zoom),
          "wide Fill crops original padded UV range by physical aspect; zoom remains equal on both axes");
    Check(bool(movie_bars[l.quad==112?0:1].stack)==!fill,"only validwideFit prepares native pre-video bar handoff");
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"wide FMV preserves every native register");
    for(unsigned i=0;i<memory.size();++i) {
        bool editable=false;
        for(unsigned vertex=0;vertex<4;++vertex) {
            const unsigned at=q+24*vertex;
            editable|=(i>=at&&i<at+8)||(i>=at+16&&i<at+24);
        }
        if(!editable)Check(memory[i]==before[i],"wide FMV edits only positions and UVs");
    }
    DrawMovieBars(ctx,l.quad);
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0&&primitive_mode==3,
          "native bars preserve every hook register and restore textured movie mode");
    if(fill)Check(bar_draws.empty()&&bar_calls.empty(),"Fill draws no black covering geometry");
    else {
        Check(bar_draws.size()==2&&bar_calls==std::vector<unsigned>({2,60,60,3}),
              "Fit draws both untextured bars after native film and before subsequent subtitles, then restores mode3");
        if(x>.001)Check(Near(bar_draws[0][2],ReadFloat(q))&&Near(bar_draws[1][0],ReadFloat(q+24)),
            "pillarbar inner edges exactly match movie with native halfpixel correction");
        else Check(Near(bar_draws[0][3],ReadFloat(q+4))&&Near(bar_draws[1][1],ReadFloat(q+52)),
            "letterbar inner edges exactly match movie with native halfpixel correction");
        const auto count=bar_calls.size();DrawMovieBars(ctx,l.quad);
        Check(bar_calls.size()==count,"post-video handoff consumed exactly once");
    }
    presentation_aspect=16.f/9.f;
}
void Rejected(const Layout& l,int kind) {
    Setup(l,640,480,1280,720);preferences.movie_fill=true;preferences.movie_zoom_percent=100;
    PPCContext ctx{};ctx.r[1]=stack;
    if(kind==0)kernel::W32(stack+l.source_width,0);
    if(kind==1)kernel::W32(stack+l.height,16385);
    if(kind==2)WriteFloat(stack+l.quad+16,std::numeric_limits<float>::quiet_NaN());
    if(kind==3)WriteFloat(stack+l.quad+24,999);
    if(kind==4)committed=false;
    if(kind==5)ctx.r[1]=0xFFFFFFF0;
    const auto old=memory;const auto original=ctx;l.call(ctx,kernel::g_base);
    Check(memory==old && std::memcmp(&ctx,&original,sizeof(ctx))==0,"invalid dimensions, memory and geometry safely preserve native data");
    Check(!movie_bars[l.quad==112?0:1].stack,"invalid movie quad never schedules black bars");committed=true;
}
void RejectedBars(const Layout& l,int kind) {
    Setup(l,1280,720,1280,720);presentation_aspect=32.f/9.f;
    preferences.movie_fill=false;preferences.movie_zoom_percent=100;
    PPCContext ctx{};ctx.r[1]=stack;ctx.r[3]=primitive;l.call(ctx,kernel::g_base);
    if(kind==0)WriteFloat(stack+l.quad,ReadFloat(stack+l.quad)+1);
    if(kind==1)ctx.r[1]+=16;
    if(kind==2)ctx.r[3]=0;
    if(kind==3)kernel::W32(primitive,0);
    if(kind==4)kernel::W8(primitive+52,2);
    if(kind==5)kernel::W32(primitive,primitive_table+4);
    if(kind==6)bad_scratch=true;
    if(kind==7){preferences.movie_zoom_percent=0;l.call(ctx,kernel::g_base);}
    const auto before=memory;const auto original=ctx;DrawMovieBars(ctx,l.quad);
    Check(bar_calls.empty()&&memory==before&&std::memcmp(&ctx,&original,sizeof(ctx))==0,
          "rejected native pre-video handoff changes no renderer, guest memory or registers");
    Check(!movie_bars[l.quad==112?0:1].stack,"failed pre-video handoff cannot replay stale bars");
    bad_scratch=false;presentation_aspect=16.f/9.f;
}
void UnwoundBars(const Layout& l) {
    Setup(l,1280,720,1280,720);presentation_aspect=32.f/9.f;
    preferences.movie_fill=false;preferences.movie_zoom_percent=100;
    PPCContext ctx{};ctx.r[1]=stack;ctx.r[3]=primitive;const auto original=ctx;l.call(ctx,kernel::g_base);
    throw_draw=true;bool caught=false;
    try {DrawMovieBars(ctx,l.quad);}catch(const std::runtime_error&){caught=true;}
    Check(caught&&primitive_mode==3&&bar_calls==std::vector<unsigned>({2,60,3})&&
          std::memcmp(&ctx,&original,sizeof(ctx))==0&&!movie_bars[l.quad==112?0:1].stack,
          "native draw unwind restores textured mode, original PPC context and consumes handoff");
    throw_draw=false;presentation_aspect=16.f/9.f;
}
void ExactImage() {
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"own exact TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x825033F8,0x38810070},{0x82503400,0x4BFFF941},{0x82502FA0,0xD01D0004},
        {0x82505AC4,0xC01F0004},{0x82505AEC,0x808B0004},
        {0x82322688,0x4099002C},{0x8232275C,0xFF00F000},{0x8232277C,0x419A0008},
        {0x82322780,0xFFE00090},{0x823227A8,0x2B1E0000},
        {0x82327DFC,0x80A10064},{0x82327E00,0x80E10074},{0x82327E04,0x80C10070},{0x82327E10,0x81210060},
        {0x82327FA0,0x81630000},{0x82328080,0x388100A0},
        {0x823677C4,0x81010058},{0x823677C8,0x80E10064},{0x823677CC,0x80C10060},{0x823677D8,0x8121005C},
        {0x8236793C,0x81630000},{0x823679A4,0x38810070},
        {0x8236799C,0x81630000},{0x82367978,0x38800003},{0x823679A8,0x816B0040},
        {0x82328078,0x81630000},{0x82328054,0x38800003},{0x82328084,0x816B0040},
        {0x823679B0,0x4E800421},{0x823679C4,0x4E800421},{0x823679C8,0x81630000},
        {0x8232808C,0x4E800421},{0x823280A0,0x4E800421},{0x823280A4,0x81630000},
        {0x8235082C,0x38800002},{0x82350830,0x816B0028},{0x8235085C,0x816B003C},
        {0x820921F8+32,0x82126108},{0x820921F8+40,0x82125FB0},{0x820921F8+60,0x82126470},{0x820921F8+64,0x82126408},
        {0x82350658,0x7D8802A6},{0x82350684,0x38ABB7F0},{0x82350748,0xEC0D0032},
        {0x82350864,0x4E800421},{0x82350900,0x4E800421},{0x823612F8,0x4BFEF361},{0x823611F0,0x4BFEE5F9}};
    for(auto [at,w]:words) {uint8_t b[4];f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(b),4);Check(bool(f)&&ppc_ld32(b)==w,"exact source dimensions, quad offsets, draw hooks and native fade caller");}
    char name[17]{};f.seekg(8ull+0x8201B7F0-0x82000000);f.read(name,16);Check(std::strcmp(name,"LetterBoxPercent")==0,"two-quad routine uses native LetterBoxPercent");
    std::ifstream cfg("config/native_cinematics.toml");std::string text((std::istreambuf_iterator<char>(cfg)),{});
    Check(text.find("at = 0x82503400\ncall = \"TimeAlleyAttackerReveal\"\nregs = [\"r4\"]")!=std::string::npos,
          "DELAY hands the parsed timer to the reveal hook before enqueue");
    Check(text.find("at = 0x82322780\ncall = \"HoldFilmBurnBoundary\"\nregs = [\"r28\", \"r29\", \"r30\", \"r31\", \"f0\", \"f30\"]")!=std::string::npos,
          "film transition runs only when the engine is retiring a key");
    Check(text.find("0x8236793C")!=std::string::npos && text.find("0x82327FA0")!=std::string::npos && text.find("regs = [\"r1\"]")!=std::string::npos,"hook config synchronizes exact native stack pointer");
    Check(text.find("0x823679C8")!=std::string::npos&&text.find("0x823280A4")!=std::string::npos&&
          text.find("0x8236799C")==std::string::npos&&text.find("0x82328078")==std::string::npos&&
          text.find("regs = [\"r1\", \"r3\"]")!=std::string::npos,"post-video hooks receive reacquired primitive, preserving film material until its draw");
}
void AlleyReveal() {
    constexpr uint32_t timer=0x500,command=0x600;
    constexpr char reveal[]="msg OAlley_Inferi (hidden 0)";
    PPCContext ctx{};ctx.r[4]=timer;
    kernel::W32(timer,0x82036924);WriteFloat(timer+4,1.f);
    kernel::W32(timer+80,command);kernel::W32(timer+96,sizeof(reveal)-1);kernel::W32(timer+100,31);
    std::memcpy(memory.data()+command,reveal,sizeof(reveal));
    auto expected=memory;
    WriteFloat(timer+4,0.3f);auto changed=memory;memory=expected;
    TimeAlleyAttackerReveal(ctx,kernel::g_base);
    Check(memory==changed,"only the M01 reveal delay changes at fade-in");
    auto unchanged=[&](const char* reason){
        const auto before=memory;TimeAlleyAttackerReveal(ctx,kernel::g_base);Check(memory==before,reason);
        memory=expected;
    };
    unchanged("already retimed reveal is unchanged");
    memory[command+sizeof(reveal)-3]='1';unchanged("leave the initial hide intact");
    memory[command+4]='X';unchanged("unrelated actor");
    WriteFloat(timer+4,11.f);unchanged("unrelated timing");
    kernel::W32(timer+96,sizeof(reveal));unchanged("longer script");
    memory[command+sizeof(reveal)-1]=';';unchanged("missing terminator");
    kernel::W32(timer+100,15);unchanged("invalid command capacity");
    kernel::W32(timer+80,UINT32_MAX-2);unchanged("invalid command address");
    kernel::W32(timer,0);unchanged("wrong timer type");
    ctx.r[4]=memory.size()-32;unchanged("truncated timer");
}
void FilmBurn() {
    constexpr uint32_t fx=0x500,node=0x600,a=0x700,b=0x800,mat=0x900;
    constexpr char path[]="fx\\overlay\\world\\burn\\filmburn_00012.mat";
    std::memcpy(memory.data()+mat,path,sizeof(path));
    kernel::W32(fx,0x820192F4);WriteFloat(fx+16,7.6f);kernel::W32(node+8,b);
    for(auto key:{a,b}) {
        kernel::W32(key,0x82096620);kernel::W32(key+20,key+64);
        kernel::W32(key+64,0x8209660C);kernel::W32(key+64+60,mat);
    }
    PPCContext ctx{};ctx.r[28]=fx;ctx.r[29]=node;ctx.r[30]=1;ctx.r[31]=a;
    auto test=[&](bool hold,const char* reason){
        auto actual=ctx,expected=ctx;const auto before=memory;
        if(hold)expected.r[30]=0;
        HoldFilmBurnBoundary(actual,kernel::g_base);
        Check(memory==before && !std::memcmp(&actual,&expected,sizeof(actual)),reason);
    };
    for(float t:{1.340f,1.702f,1.966f}) {
        ctx.f[0]=ctx.f[30]=t;WriteFloat(a+64+8,t);WriteFloat(b+64+4,t);
        test(true,"keep only the outgoing frame at equality without moving the clock");
        ctx.f[30]=std::nextafter(t,3.f);test(false,"retire on the first later update");
    }
    ctx.f[0]=ctx.f[30]=1.248f;WriteFloat(a+64+8,1.248f);WriteFloat(b+64+4,1.307f);
    test(false,"keep the authored dark gap before the continuous sequence");
    WriteFloat(b+64+4,1.248f);memory[mat]='X';test(false,"unrelated overlay");memory[mat]='f';
    WriteFloat(fx+16,10.f);test(false,"unrelated effect");WriteFloat(fx+16,7.6f);
    kernel::W32(b,0);test(false,"non-overlay successor");kernel::W32(b,0x82096620);
    ctx.r[29]=fx+4;test(false,"last key in the effect");
    ctx.r[29]=UINT32_MAX-2;test(false,"invalid list link");
}
void FrontendCoverage() {
    // F3 frame3500: video0..1280/720, native raster offset(+0.5,+0.5).
    // At2x this left the first output row/column showing the main menu.
    for(bool fill:{false,true})for(unsigned zoom:{100u,125u,150u}) {
        Setup(front,1280,720,1280,720);preferences.movie_fill=fill;preferences.movie_zoom_percent=zoom;
        PPCContext ctx{};ctx.r[1]=stack;ApplyFrontendMovieFill(ctx,kernel::g_base);
        const unsigned q=stack+front.quad;
        for(float scale:{1.f,1.5f,2.f,3.f}) {
            Check((ReadFloat(q)+0.5f)*scale==0 && (ReadFloat(q+4)+0.5f)*scale==0,
                "frontend video covers first pixel at every render scale");
            Check((ReadFloat(q+24)+0.5f)*scale==1280*scale && (ReadFloat(q+52)+0.5f)*scale==720*scale,
                "frontend video covers opposite edges without changing size");
        }
    }
}
}
int main() {
    _putenv_s("C2_INPUT_TRACE","1");ExactImage();AlleyReveal();FilmBurn();FrontendCoverage();
    for(const auto& l:{front,game}) {
        for(float aspect:{1.9f,7.f/3.f,3440.f/1440.f,32.f/9.f})for(bool fill:{false,true})for(unsigned zoom:{100u,125u,150u})
            for(const auto source:{std::pair{640u,480u},std::pair{1280u,720u},std::pair{1920u,800u}})
                WideCase(l,aspect,source.first,source.second,fill,zoom);
        for(int i=0;i<8;++i)RejectedBars(l,i);
        UnwoundBars(l);
        FillCase(l,640,480,1280,720);FillCase(l,1280,720,1280,720);FillCase(l,1920,800,1280,720);
        FillCase(l,480,640,1280,720);FillCase(l,640,480,1920,1080);FillCase(l,640,480,1280,720,true);
        for(bool fill:{false,true}) {
            for(unsigned zoom:{100u,125u,150u})ZoomCase(l,fill,zoom);
            for(unsigned zoom:{0u,99u,151u,UINT32_MAX})InvalidZoom(l,fill,zoom);
        }
        for(float aspect:{16.f/9.f,7.f/3.f,32.f/9.f}) {
            presentation_aspect=aspect;
            for(int i=0;i<6;++i)Rejected(l,i);
        }
        presentation_aspect=16.f/9.f;
    }
    PPCContext ctx;std::memset(&ctx,0x6B,sizeof(ctx));ctx.r[3]=stack;WriteFloat(stack,0.7f);
    const auto original=ctx;const auto before=memory;preferences.cutscene_borders=false;
    sub_82350658(ctx,kernel::g_base);
    Check(!original_calls && memory==before && std::memcmp(&ctx,&original,sizeof(ctx))==0,"borders Off skips only native draw and preserves fade state/context");
    preferences.cutscene_borders=true;sub_82350658(ctx,kernel::g_base);
    Check(original_calls==1 && ctx.r[3]==0x12345678 && kernel::R32(stack+8)==0xABCDEF01,"borders On forwards the exact original body/results");
    preferences.cutscene_borders=false;sub_82350658(ctx,kernel::g_base);preferences.cutscene_borders=true;sub_82350658(ctx,kernel::g_base);
    Check(original_calls==2,"border re-enable is not sticky");
    Setup(front,640,480,1280,720);ctx.r[1]=stack;preferences.movie_fill=true;preferences.movie_zoom_percent=100;
    ApplyFrontendMovieFill(ctx,kernel::g_base);const auto first=logs;
    for(unsigned i=0;i<100;++i){Setup(front,640,480,1280,720);ApplyFrontendMovieFill(ctx,kernel::g_base);}
    Check(logs==first,"steady movie dimensions/mode do not flood logs");
    std::printf("PASS: %u production cinematic checks; exact TU, frontend edge coverage, aspect-preserving crop, border isolation; no live game mutation\n",checks);
}
