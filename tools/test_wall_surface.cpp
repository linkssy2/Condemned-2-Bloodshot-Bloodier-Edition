#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>
#include "xdk/hle.h"
#include "wall_surface_capture.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
unsigned checks=0;std::set<uint32_t> pages;uint32_t denied=0;bool change_world=false;
void Check(bool ok,const char* why){++checks;if(!ok){printf("FAIL %u: %s\n",checks,why);std::exit(1);}}
void Commit(uint32_t a,uint32_t n){for(uint64_t p=a&~4095u;p<uint64_t(a)+n;p+=4096){if(pages.insert(uint32_t(p)).second)Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit fixture page");}}
void F(uint32_t a,float v){kernel::W32(a,std::bit_cast<uint32_t>(v));}
void Text(uint32_t a,const char* s){std::memcpy(kernel::g_base+a,s,strlen(s)+1);}
constexpr uint32_t world=0x10000,regions=0x11000,entries=0x12000,model=0x13000,ref=0x14000;
constexpr uint32_t mesh=0x15000,sections=0x16000,vf=0x17000,decl=0x18000,vb=0x19000,ib=0x1A000;
constexpr uint32_t material=0x1B000,shader=0x1C000,param=0x1D000,descriptor=0x1E000,value=0x1F000;
constexpr uint32_t vertex_data=0xF0000000,index_data=0xF0100000;
}
namespace mem {bool IsCommitted(uint32_t a){if(fixture::change_world&&(a&~4095u)==fixture::vertex_data){kernel::W32(0x8292787C,0);fixture::change_world=false;}return (a&~4095u)!=fixture::denied&&fixture::pages.contains(a&~4095u);}}
#include "../src/game/wall_surface.cpp"
namespace fixture {
void Setup(){
    denied=0;change_world=false;
    Commit(0x10000,0x20000);Commit(0x82971000,4096);Commit(0x82927000,4096);Commit(0x82936000,4096);
    Commit(vertex_data,100000);Commit(index_data,10000);
    std::memset(kernel::g_base+0x10000,0,0x20000);
    kernel::W32(0x82936328,2);kernel::W8(0x829363E4,0);kernel::W32(0x8292787C,world);kernel::W32(world,0x820058A8);
    kernel::W32(0x8297121C,regions);kernel::W32(0x82971220,1);kernel::W16(regions+6,2);kernel::W32(regions+16,entries);
    kernel::W32(model,ref);kernel::W32(ref+8,mesh);kernel::W32(model+4,model+32);kernel::W32(model+8,1);kernel::W32(model+32,material);
    kernel::W32(material+24,shader);kernel::W32(shader+196,shader+256);Text(shader+256,"shaders\\solid\\specular_detail.fxo");
    kernel::W32(material+32,material+64);kernel::W8(material+38,1);kernel::W32(material+64,param);
    kernel::W32(param+4,descriptor);kernel::W16(descriptor,4);Text(descriptor+4,"SurfaceFlags");kernel::W32(param+12,4);kernel::W32(param+16,value);kernel::W32(value,31);
    kernel::W32(mesh,vf);kernel::W32(mesh+4,1);kernel::W32(mesh+8,sections);kernel::W32(mesh+12,2);kernel::W32(mesh+16,vb);kernel::W32(mesh+20,ib);
    kernel::W32(vf,36);kernel::W32(vf+4,decl);kernel::W32(decl+0x18,1);kernel::W16(decl+0x34,0);kernel::W16(decl+0x36,0);kernel::W32(decl+0x38,0x002A23B9);
    kernel::W32(vb+24,vertex_data|1);kernel::W32(ib+24,index_data);kernel::W32(ib,0x20100002);
    unsigned vertex=0,index=0;
    for(unsigned s=0;s<2;++s){const auto& c=capture::sections[s];const uint32_t entry=entries+s*48,section=sections+s*24;
        float lo[]={INFINITY,INFINITY,INFINITY},hi[]={-INFINITY,-INFINITY,-INFINITY};
        for(unsigned i=0;i<c.triangles*3;++i){for(unsigned j=0;j<3;++j){const float v=c.vertices[i*3+j];F(vertex_data+(vertex+i)*36+j*4,v);lo[j]=std::min(lo[j],v);hi[j]=std::max(hi[j],v);}kernel::W16(index_data+(index+i)*2,uint16_t(i));}
        for(unsigned j=0;j<3;++j){F(entry+j*4,lo[j]);F(entry+16+j*4,hi[j]);}
        kernel::W32(entry+32,model);kernel::W16(entry+36,uint16_t(s));kernel::W8(entry+39,0);
        kernel::W32(section,index);kernel::W32(section+4,vertex);kernel::W32(section+8,c.triangles);kernel::W32(section+12,0x05290098);kernel::W16(section+16,0);kernel::W8(section+18,0);
        vertex+=c.triangles*3;index+=c.triangles*3;
    }
    kernel::W32(mesh+24,index*2);kernel::W32(mesh+28,vertex*36);
}
const capture::Ray& Ray44(){for(const auto& r:capture::rays)if(r.event==44)return r;std::abort();}
bool Trace(WallSurfaceHit& h,float limit=1){const auto& r=Ray44();return TraceWallSurface(r.from,r.to,limit,h);}
void Reject(const char* label){WallSurfaceHit h;std::memset(&h,0x42,sizeof(h));const auto original=h;Check(!Trace(h),label);Check(std::memcmp(&h,&original,sizeof(h))==0,"failure leaves result untouched");}
}
#include "test_dumpster_surface.inc"
int main(){using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t(1)<<32,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest address space");Setup();
    WallSurfaceHit h{};Check(Trace(h),"captured native BSP miss finds actual opaque brick triangle");
    Check(std::abs(h.fraction-.1252221935764f)<.00001f&&std::abs(h.point[0]-1120)<.001f,"event44 exact contact distance and plane");
    Check(std::abs(h.point[1]+1114.503689f)<.002f&&std::abs(h.point[2]-7739.928203f)<.002f,"event44 exact world contact");
    Check(h.normal[0]==1&&h.normal[1]==0&&h.normal[2]==0&&h.surface==31&&h.section==1&&h.triangle==28,"native material and actual front-face normal");
    for(const auto& r:capture::rays){WallSurfaceHit q{};Check(TraceWallSurface(r.from,r.to,1,q),"all42 logged rays find real134/142 triangles");Check(q.surface==31&&q.fraction>0&&q.fraction<1,"real brick surface result");}
    Check(!Trace(h,.1f),"closer native obstacle remains authoritative");Check(Trace(h,.2f),"farther native obstacle may yield nearer actual brick");
    Check(!Trace(h,h.fraction),"equal-distance native hit remains authoritative");
    const auto r=Ray44();Check(!TraceWallSurface(r.to,r.from,1,h),"backface rejected");
    const float empty_from[]={1138,-1111,9000},empty_to[]={990,-1136,9000};Check(!TraceWallSurface(empty_from,empty_to,1,h),"no geometry invented outside native bounds");
    for(const auto& q:capture::rays)if(q.native_hit){const float floor=(-1280-q.from[1])/(q.to[1]-q.from[1]);WallSurfaceHit f{};Check(TraceWallSurface(q.from,q.to,floor,f)&&f.fraction<floor,"nearer brick correctly precedes native floor behind it");Check(!TraceWallSurface(q.from,q.to,f.fraction*.5f,f),"nearer floor or world hit is preserved");}
    Text(shader+256,"shaders\\translucent\\glow.fxo");Reject("glow cards excluded even if their triangles cross the ray");Setup();
    kernel::W8(entries+39,1);kernel::W8(entries+48+39,1);Reject("nonopaque native render classifications excluded");Setup();
    kernel::W32(value,0);Reject("missing native surface excluded");Setup();kernel::W32(value,256);Reject("out-of-range surface excluded");Setup();
    denied=material;Reject("unreadable relevant material fails closed");Setup();denied=vertex_data;Reject("unreadable geometry fails closed");Setup();
    kernel::W32(mesh+24,1);Reject("index range cannot exceed native buffer");Setup();kernel::W32(mesh+28,1);Reject("vertex range cannot exceed native buffer");Setup();
    kernel::W32(vb+24,0xFFFFFFF0);Reject("vertex address overflow rejected");Setup();kernel::W32(ib+24,0xFFFFFFF0);Reject("index address overflow rejected");Setup();
    kernel::W32(ib,0x80000000);Reject("unproven32bit indices left native");Setup();kernel::W32(sections+4,0x80000000);kernel::W32(sections+28,0x80000000);Reject("alternate native primitive mode excluded");Setup();
    kernel::W16(decl+0x34,1);Reject("secondary vertex stream unsupported");Setup();kernel::W32(decl+0x38,0);Reject("nonFLOAT3 positions excluded");Setup();
    kernel::W32(decl+0x38,0x102A23B9);Reject("unproven position packing flags excluded despite FLOAT3 lowbits");Setup();
    kernel::W32(0x82971220,257);Reject("region cap enforced");Setup();kernel::W16(regions+6,8193);Reject("metadata count cap enforced");Setup();
    F(entries,std::numeric_limits<float>::quiet_NaN());Reject("nonfinite bounds fail closed");Setup();F(vertex_data,std::numeric_limits<float>::infinity());Reject("nonfinite vertices fail closed");Setup();
    kernel::W32(0x82936328,1);Reject("frontend cannot query freed level");Setup();kernel::W8(0x829363E4,1);Reject("loading cannot query transient level");Setup();
    change_world=true;Reject("world lifetime change discards partial hit");Setup();
    // Original lazy mesh resolution branch, never a guest call or host cache.
    kernel::W32(ref+8,0);kernel::W32(ref,ref+64);kernel::W32(ref+64+24,ref+128);kernel::W32(ref+128+4,ref+192);kernel::W32(ref+192,mesh);kernel::W16(ref+4,0);Check(Trace(h),"native lazy mesh chain resolves safely");Setup();
    for(float f:{0.f,-1.f,2.f,std::numeric_limits<float>::quiet_NaN()})Check(!Trace(h,f),"invalid segment limit rejected");
    Check(!TraceWallSurface(r.from,r.from,1,h),"zero-length ray rejected");
    const float clear_floor_from[]={500,-1150,9000},clear_floor_to[]={500,-1300,9000};
    Check(!TraceWallSurface(clear_floor_from,clear_floor_to,.8666667f,h),"clear floor ray outside brick bounds leaves native floor unchanged");
    const float on_plane[]={1120,-1114.5f,7739.9f},behind_plane[]={1100,-1114.5f,7739.9f};
    Check(!TraceWallSurface(on_plane,behind_plane,1,h),"start on surface does not invent native front-side crossing");
    // Populate the actual2333-entry metadata cost; distant entries never read meshes.
    kernel::W16(regions+6,2333);
    constexpr uint32_t many=0x100000;Commit(many,2333*48);std::memcpy(kernel::g_base+many,kernel::g_base+entries,96);kernel::W32(regions+16,many);
    for(unsigned i=2;i<2333;++i)for(unsigned j=0;j<3;++j){F(many+i*48+j*4,30000);F(many+i*48+16+j*4,30100);}
    const auto before=std::chrono::steady_clock::now();unsigned success=0;
    for(unsigned i=0;i<100;++i)success+=Trace(h);
    const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count()/100;
    Check(success==100,"2333-entry bounded scan retains same result");printf("metadata2333 +774 triangles: %.1f us/query (fixture, not live profiling)\n",us);
    DumpsterTests();printf("PASS %u wall surface checks\n",checks);VirtualFree(kernel::g_base,0,MEM_RELEASE);return 0;
}
