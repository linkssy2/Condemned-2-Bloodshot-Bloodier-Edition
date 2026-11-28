#include "wall_surface.h"
#include "xdk/hle.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace wall_surface {
#include "dumpster_material_data.h"
constexpr uint32_t kManager=0x8297121C, kWorld=0x8292787C;
// Per attack: bounded metadata, then only overlapping sections' triangles.
constexpr uint32_t kRegions=256,kEntries=8192,kLocalSections=64,kTriangles=16384;
struct Vec {double x,y,z;};
Vec operator+(Vec a,Vec b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec operator-(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec operator*(Vec a,double b){return {a.x*b,a.y*b,a.z*b};}
double Dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec Cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
bool Finite(Vec p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
bool Range(uint64_t address,uint64_t bytes) {
    if(!kernel::g_base||address<0x10000||!bytes||address+bytes>uint64_t(UINT32_MAX)+1)return false;
    for(uint64_t p=address;p<address+bytes;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return true;
}
float F(uint32_t a){return std::bit_cast<float>(kernel::R32(a));}
Vec V(uint32_t a){return {F(a),F(a+4),F(a+8)};}
bool Text(uint32_t a,const char* expected) {
    const size_t n=std::strlen(expected)+1;
    if(!Range(a,n))return false;
    for(size_t i=0;i<n;++i)if(kernel::R8(a+uint32_t(i))!=uint8_t(expected[i]))return false;
    return true;
}
bool Box(Vec start,Vec direction,Vec lo,Vec hi,double limit) {
    double first=0,last=limit;
    const double a[]={start.x,start.y,start.z},d[]={direction.x,direction.y,direction.z};
    const double l[]={lo.x,lo.y,lo.z},h[]={hi.x,hi.y,hi.z};
    for(unsigned i=0;i<3;++i){
        if(std::abs(d[i])<1.e-12){if(a[i]<l[i]||a[i]>h[i])return false;continue;}
        double p=(l[i]-a[i])/d[i],q=(h[i]-a[i])/d[i];if(p>q)std::swap(p,q);
        first=std::max(first,p);last=std::min(last,q);if(first>last)return false;
    }
    return true;
}
bool Triangle(Vec start,Vec direction,Vec a,Vec b,Vec c,double limit,double& fraction,Vec& normal) {
    const Vec e=b-a,f=c-a,p=Cross(direction,f);const double det=Dot(e,p);
    // Match the native front-face policy. Degenerate/back-facing triangles do not collide.
    const Vec n=Cross(e,f);const double n2=Dot(n,n),d2=Dot(direction,direction);
    if(!std::isfinite(det)||!std::isfinite(n2)||n2<1.e-12||det<=1.e-10*std::sqrt(n2*d2))return false;
    const Vec t=start-a;const double u=Dot(t,p)/det;if(u<0||u>1)return false;
    const Vec q=Cross(t,e);const double v=Dot(direction,q)/det;if(v<0||u+v>1)return false;
    const double distance=Dot(f,q)/det;if(!std::isfinite(distance)||distance<=0||distance>=limit)return false;
    fraction=distance;normal=n*(1/std::sqrt(n2));return true;
}
// Exact material lookup8213E5CC; shader name8213683C, scalar descriptor82130938.
// Restrict to the demonstrated opaque family, not glow/alpha/decal artwork.
enum class Result {Skip,Complete,Invalid};
Result Material(uint32_t model,uint32_t index,uint32_t& material,uint32_t& surface) {
    if(!Range(model,12))return Result::Invalid;
    const uint32_t array=kernel::R32(model+4),count=kernel::R32(model+8);
    if(!count||count>4096||index>=count||!Range(array,uint64_t(count)*4))return Result::Invalid;
    material=kernel::R32(array+index*4);if(!Range(material,48))return Result::Invalid;
    const uint32_t shader=kernel::R32(material+24);if(!Range(shader,200))return Result::Invalid;
    const uint32_t shader_name=kernel::R32(shader+196);
    if(!Range(shader_name,34))return Result::Invalid;
    if(!Text(shader_name,"shaders\\solid\\specular_detail.fxo"))return Result::Skip;
    const uint32_t params=kernel::R32(material+32),n=kernel::R8(material+38)&127;
    if(!n||n>64||!Range(params,uint64_t(n)*4))return Result::Invalid;
    for(uint32_t i=0;i<n;++i){
        const uint32_t p=kernel::R32(params+i*4);if(!Range(p,20))return Result::Invalid;
        const uint32_t descriptor=kernel::R32(p+4);if(!Range(descriptor,4))return Result::Invalid;
        if(kernel::R16(descriptor)!=4||!Text(descriptor+4,"SurfaceFlags"))continue;
        const uint32_t value=kernel::R32(p+16);
        if(kernel::R32(p+12)!=4||!Range(value,4))return Result::Invalid;
        surface=kernel::R32(value);return surface>0&&surface<=255?Result::Complete:Result::Skip;
    }
    return Result::Skip;
}
bool Mesh(uint32_t model,uint32_t& mesh) {
    if(!Range(model,12))return false;
    const uint32_t ref=kernel::R32(model);if(!Range(ref,12))return false;
    mesh=kernel::R32(ref+8);
    if(!mesh){
        const uint32_t managed=kernel::R32(ref);if(!Range(managed,28))return false;
        const uint32_t cache=kernel::R32(managed+24);if(!Range(cache,8))return false;
        const uint32_t bundle=kernel::R32(cache+4);if(!Range(bundle,4))return false;
        const uint64_t candidate=uint64_t(kernel::R32(bundle))+uint64_t(kernel::R16(ref+4))*36;
        if(!Range(candidate,36))return false;mesh=uint32_t(candidate);
    }
    return Range(mesh,36);
}
uint64_t FingerprintWord(uint64_t hash,uint32_t word) {return (hash^word)*1099511628211ull;}
bool BrushMatches(uint32_t polygons,const DumpsterBrush& brush) {
    uint64_t hash=14695981039346656037ull;
    for(uint32_t i=0;i<brush.count;++i) {
        const uint32_t index=brush.polys[i],poly=kernel::R32(polygons+index*4);
        if(!Range(poly,32))return false;
        const uint32_t n=kernel::R8(poly+3),normal=kernel::R32(poly+28);
        if(n<3||n>5||kernel::R32(poly)>>8!=index||!Range(poly,32+n*4)||!Range(normal,12))return false;
        for(uint32_t j=0;j<7;++j)hash=FingerprintWord(hash,kernel::R32(poly+j*4));
        for(uint32_t j=0;j<3;++j)hash=FingerprintWord(hash,kernel::R32(normal+j*4));
        for(uint32_t j=0;j<n;++j) {
            const uint32_t vertex=kernel::R32(poly+32+j*4);if(!Range(vertex,12))return false;
            for(uint32_t k=0;k<3;++k)hash=FingerprintWord(hash,kernel::R32(vertex+k*4));
        }
    }
    return hash==brush.geometry;
}
// A captured triangle wholly inside this exact brush ties its correction to
// the live material. Section/material numbers alone are not an association.
bool MaterialWitness(uint32_t model,const DumpsterBrush& brush,uint32_t& surface) {
    uint32_t mesh=0;if(!Mesh(model,mesh))return false;
    const uint32_t sections=kernel::R32(mesh+8),count=kernel::R32(mesh+12);
    if(count<=brush.section||count>65536||!Range(sections,uint64_t(count)*24))return false;
    const uint32_t s=sections+brush.section*24;
    const uint32_t first=kernel::R32(s),base=kernel::R32(s+4),n=kernel::R32(s+8),vf=kernel::R8(s+18);
    if(n!=brush.triangles||kernel::R16(s+16)!=48||base&0x80000000)return false;
    const uint32_t formats=kernel::R32(mesh),format_count=kernel::R32(mesh+4);
    if(!format_count||format_count>32||vf>=format_count||!Range(formats,uint64_t(format_count)*8))return false;
    const uint32_t stride=kernel::R32(formats+vf*8),decl=kernel::R32(formats+vf*8+4);
    if(stride<12||stride>256||!Range(decl,0x34))return false;
    const uint32_t elements=kernel::R32(decl+0x18);
    if(!elements||elements>64||!Range(uint64_t(decl)+0x34,uint64_t(elements)*12))return false;
    uint32_t offset=UINT32_MAX;
    for(uint32_t i=0;i<elements;++i) {
        const uint32_t e=decl+0x34+i*12;if(kernel::R8(e+9)||kernel::R8(e+10))continue;
        if(offset!=UINT32_MAX||kernel::R16(e)||kernel::R32(e+4)!=0x002A23B9)return false;
        offset=kernel::R16(e+2);
    }
    if(offset==UINT32_MAX||offset+12>stride)return false;
    const uint32_t vb=kernel::R32(mesh+16),ib=kernel::R32(mesh+20);
    if(!Range(vb,28)||!Range(ib,28)||(kernel::R32(ib)&0x80000000))return false;
    const uint32_t vertices=kernel::R32(vb+24)&~3u,indices=kernel::R32(ib+24);
    const uint64_t index_offset=(uint64_t(first)+uint64_t(brush.triangle)*3)*2;
    if(index_offset+6>kernel::R32(mesh+24)||!Range(uint64_t(indices)+index_offset,6))return false;
    uint64_t hash=14695981039346656037ull;
    for(uint32_t i=0;i<3;++i) {
        const uint32_t index=kernel::R16(uint32_t(uint64_t(indices)+index_offset)+i*2);
        const uint64_t at=(uint64_t(base)+index)*stride+offset;
        if(at+12>kernel::R32(mesh+28)||!Range(uint64_t(vertices)+at,12))return false;
        for(uint32_t j=0;j<3;++j)hash=FingerprintWord(hash,kernel::R32(uint32_t(uint64_t(vertices)+at)+j*4));
    }
    uint32_t material=0;
    return hash==brush.visible&&Material(model,48,material,surface)==Result::Complete;
}
Result Section(uint32_t model,uint32_t section,Vec start,Vec direction,
               uint32_t& tested,WallSurfaceHit& best,bool& found) {
    uint32_t mesh=0;if(!Mesh(model,mesh))return Result::Invalid;
    const uint32_t sections=kernel::R32(mesh+8),count=kernel::R32(mesh+12);
    if(!count||count>65536||section>=count||!Range(sections,uint64_t(count)*24))return Result::Invalid;
    const uint32_t s=sections+section*24;
    uint32_t material=0,surface=0;
    const auto material_result=Material(model,kernel::R16(s+16),material,surface);
    if(material_result!=Result::Complete)return material_result;
    const uint32_t first=kernel::R32(s),base=kernel::R32(s+4),n=kernel::R32(s+8),vf=kernel::R8(s+18);
    const uint32_t vf_array=kernel::R32(mesh),vf_count=kernel::R32(mesh+4);
    if(base&0x80000000)return Result::Skip; // Native alternate primitive mode, not triangle list.
    if(!n||n>8192||tested+n>kTriangles||!vf_count||vf_count>32||vf>=vf_count||!Range(vf_array,uint64_t(vf_count)*8))return Result::Invalid;
    const uint32_t stride=kernel::R32(vf_array+vf*8),decl=kernel::R32(vf_array+vf*8+4);
    if(stride<12||stride>256||!Range(decl,0x34))return Result::Invalid;
    const uint32_t elements=kernel::R32(decl+0x18);
    if(!elements||elements>64||!Range(uint64_t(decl)+0x34,uint64_t(elements)*12))return Result::Invalid;
    uint32_t offset=UINT32_MAX;
    for(uint32_t i=0;i<elements;++i){
        const uint32_t e=decl+0x34+i*12;
        if(kernel::R8(e+9)||kernel::R8(e+10))continue;
        if(offset!=UINT32_MAX||kernel::R16(e)||kernel::R32(e+4)!=0x002A23B9)return Result::Skip;
        offset=kernel::R16(e+2);
    }
    if(offset==UINT32_MAX||offset+12>stride)return Result::Skip;
    const uint32_t vb=kernel::R32(mesh+16),ib=kernel::R32(mesh+20);
    if(!Range(vb,28)||!Range(ib,28))return Result::Invalid;
    if(kernel::R32(ib)&0x80000000)return Result::Skip; // Verified native16-bit path only.
    const uint32_t vertices=kernel::R32(vb+24)&~3u,indices=kernel::R32(ib+24);
    const uint32_t vertex_bytes=kernel::R32(mesh+28),index_bytes=kernel::R32(mesh+24);
    const uint64_t begin=uint64_t(first)*2,bytes=uint64_t(n)*6;
    if(begin+bytes>index_bytes||!Range(uint64_t(indices)+begin,bytes))return Result::Invalid;
    tested+=n;
    for(uint32_t i=0;i<n;++i){
        Vec v[3];
        for(uint32_t j=0;j<3;++j){
            const uint32_t index=kernel::R16(uint32_t(uint64_t(indices)+begin)+i*6+j*2);
            const uint64_t at=(uint64_t(base)+index)*stride+offset;
            if(at+12>vertex_bytes||!Range(uint64_t(vertices)+at,12))return Result::Invalid;
            v[j]=V(uint32_t(uint64_t(vertices)+at));if(!Finite(v[j]))return Result::Invalid;
        }
        double t=0;Vec normal{};
        if(!Triangle(start,direction,v[0],v[1],v[2],best.fraction,t,normal))continue;
        const Vec point=start+direction*t;best.fraction=float(t);
        best.point[0]=float(point.x);best.point[1]=float(point.y);best.point[2]=float(point.z);
        best.normal[0]=float(normal.x);best.normal[1]=float(normal.y);best.normal[2]=float(normal.z);
        best.surface=surface;best.material=material;best.model=model;best.section=section;best.triangle=i;found=true;
    }
    return Result::Complete;
}
}

bool ResolveDumpsterSurface(uint32_t world_owner,uint32_t world_resource,uint32_t polygon,uint32_t& surface) {
    using namespace wall_surface;
    const DumpsterBrush* brush=nullptr;
    for(const auto& b:kDumpsterBrushes)for(uint32_t i=0;i<b.count;++i)if(b.polys[i]==polygon)brush=&b;
    if(!brush||!Range(0x82936328,4)||!Range(0x829363E4,1)||kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4)||
       !Range(kWorld,4)||kernel::R32(kWorld)!=world_owner||!Range(world_owner,4)||kernel::R32(world_owner)!=0x820058A8||
       !Range(0x82928158,8)||kernel::R32(0x82928158)!=world_resource||!kernel::R32(0x8292815C)||
       !Range(world_resource,40)||kernel::R16(world_resource)!=0||!(kernel::R16(world_resource+2)&1)||
       kernel::R32(world_resource+8)!=94267)return false;
    const uint32_t polygons=kernel::R32(world_resource+12);
    if(!Range(polygons,94267*4)||!BrushMatches(polygons,*brush)||!Range(kManager,8))return false;
    const uint32_t regions=kernel::R32(kManager),count=kernel::R32(kManager+4);
    if(!count||count>kRegions||!Range(regions,uint64_t(count)*20))return false;
    uint32_t entries=0,value=0;bool found=false;
    for(uint32_t r=0;r<count&&!found;++r) {
        const uint32_t region=regions+r*20,n=kernel::R16(region+6),array=kernel::R32(region+16);
        if(n>kEntries-entries)return false;entries+=n;
        if(!n)continue;if(!Range(array,uint64_t(n)*48))return false;
        for(uint32_t i=0;i<n&&!found;++i) {
            const uint32_t entry=array+i*48;
            if(kernel::R8(entry+39)==0&&kernel::R16(entry+36)==brush->section)
                found=MaterialWitness(kernel::R32(entry+32),*brush,value);
        }
    }
    if(!found||kernel::R32(kWorld)!=world_owner||kernel::R32(0x82928158)!=world_resource||
       kernel::R32(world_resource+12)!=polygons||kernel::R32(kManager)!=regions||kernel::R32(kManager+4)!=count||
       kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4))return false;
    surface=value;return true;
}

bool TraceWallSurface(const float from[3],const float to[3],float max_fraction,WallSurfaceHit& hit) {
    using namespace wall_surface;
    if(!from||!to||!std::isfinite(max_fraction)||max_fraction<=0||max_fraction>1)return false;
    const Vec start{from[0],from[1],from[2]},end{to[0],to[1],to[2]},direction=end-start;
    const double length2=Dot(direction,direction);
    if(!Finite(start)||!Finite(end)||length2<1.e-8||length2>1000.*1000.)return false;
    if(!Range(0x82936328,4)||!Range(0x829363E4,1)||kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4)||
       !Range(kWorld,4)||!Range(kManager,8))return false;
    const uint32_t world=kernel::R32(kWorld),regions=kernel::R32(kManager),count=kernel::R32(kManager+4);
    if(!Range(world,4)||kernel::R32(world)!=0x820058A8||!count||count>kRegions||!Range(regions,uint64_t(count)*20))return false;
    WallSurfaceHit best{};best.fraction=max_fraction;best.world_owner=world;
    bool found=false;uint32_t entries=0,local=0,tested=0;
    for(uint32_t r=0;r<count;++r){
        const uint32_t region=regions+r*20,n=kernel::R16(region+6),array=kernel::R32(region+16);
        if(n>kEntries-entries)return false;entries+=n;
        if(!n)continue;if(!Range(array,uint64_t(n)*48))return false;
        for(uint32_t i=0;i<n;++i){
            const uint32_t entry=array+i*48;const Vec lo=V(entry),hi=V(entry+16);
            if(!Finite(lo)||!Finite(hi)||lo.x>hi.x||lo.y>hi.y||lo.z>hi.z)return false;
            if(kernel::R8(entry+39)!=0||!Box(start,direction,lo,hi,best.fraction))continue;
            if(++local>kLocalSections)return false;
            if(Section(kernel::R32(entry+32),kernel::R16(entry+36),start,direction,tested,best,found)==Result::Invalid)return false;
        }
    }
    if(!found||kernel::R32(kWorld)!=world||kernel::R32(kManager)!=regions||kernel::R32(kManager+4)!=count||
       kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4)||best.fraction>=max_fraction)return false;
    hit=best;return true;
}
