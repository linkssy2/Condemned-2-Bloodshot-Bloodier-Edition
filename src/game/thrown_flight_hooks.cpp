#include "thrown_weapon_hooks.h"
#include "corpse_grab_hooks.h"
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
bool Range(uint32_t at,uint32_t size) {
    if(!kernel::g_base||!at||!size||at>UINT32_MAX-size)return false;
    for(uint64_t p=at;p<uint64_t(at)+size;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+size-1);
}
float F(uint32_t at){return std::bit_cast<float>(kernel::R32(at));}
void F(uint32_t at,float value){kernel::W32(at,std::bit_cast<uint32_t>(value));}
struct Scratch {
    uint32_t low=0,frame=0,data=0;
    std::array<uint8_t,0x4050> bytes{};
    explicit Scratch(uint32_t sp) {
        if(sp>=0x5000&&Range(sp-0x4050,0x4050)) {
            low=sp-0x4050;frame=(sp-0x400)&~15u;data=frame+0x100;
            std::memcpy(bytes.data(),kernel::g_base+low,bytes.size());
        }
    }
    ~Scratch(){if(low)std::memcpy(kernel::g_base+low,bytes.data(),bytes.size());}
};
struct Flight {
    uint32_t sp=0,projectile=0,object=0,body=0,raw=0,thrower=0,world=0,client_world=0;
    uint64_t destination=0;
    std::array<uint8_t,12> saved{},original{};
    float from[3]{},to[3]{};
    CorpseSegmentHit hit;
    bool redirected=false;
};
thread_local std::array<Flight,8> flights{};
Flight* Find(uint32_t sp){for(auto& f:flights)if(f.sp==sp)return &f;return nullptr;}
bool BodyBacklink(uint32_t raw,uint32_t body) {
    if(!Range(raw,128))return false;
    const uint32_t entries=kernel::R32(raw+116),count=kernel::R32(raw+120);
    const uint32_t capacity=kernel::R32(raw+124)&0x3FFFFFFF;
    if(!count||count>64||count>capacity||!Range(entries,count*16))return false;
    bool found=false;
    for(uint32_t i=0;i<count;++i)if(!kernel::R32(entries+i*16)) {
        if(found||kernel::R32(entries+i*16+8)||kernel::R32(entries+i*16+12)!=body)return false;
        found=true;
    }
    return found;
}
bool Identity(const Flight& f) {
    return Range(f.projectile,560)&&kernel::R32(f.projectile)==0x820327AC&&
        kernel::R32(f.projectile+4)==f.object&&kernel::R32(f.projectile+480)==f.body&&
        kernel::R32(f.projectile+48)==f.thrower&&!kernel::R8(f.projectile+556)&&
        Range(f.object,72)&&!(kernel::R16(f.object+70)&0x400)&&
        // 824C85E0 creates a standalone rigid body, then stores its handle at
        // projectile+480. Its native owner is zero, unlike model ragdoll limbs.
        Range(f.body,24)&&!kernel::R32(f.body+8)&&kernel::R32(f.body+12)&&
        kernel::R32(f.body+16)==f.raw&&BodyBacklink(f.raw,f.body)&&
        (!f.world||kernel::R32(f.raw+8)==f.world);
}
bool Contact(const CorpseSegmentHit& h,const float from[3],const float to[3]) {
    if(!h.object||!h.client||!h.body||!std::isfinite(h.fraction)||h.fraction<0||h.fraction>=1)return false;
    double normal2=0;
    for(unsigned i=0;i<3;++i) {
        const double expected=double(from[i])+(double(to[i])-from[i])*h.fraction;
        if(!std::isfinite(h.point[i])||!std::isfinite(h.normal[i])||std::abs(expected-h.point[i])>0.02)return false;
        normal2+=double(h.normal[i])*h.normal[i];
    }
    return std::isfinite(normal2)&&std::abs(normal2-1)<0.01;
}
void Report(const char* reason,const Flight& f) {
    static const bool enabled=diag::Requested("C2_CORPSE_TRACE");
    static std::atomic<unsigned> count{0};
    if(enabled&&count.fetch_add(1)<256)
        LOGR("thrown flight: %s projectile=%08X object=%08X corpse=%08X client=%08X body=%08X fraction=%.6f point=(%.3f,%.3f,%.3f)",
             reason,f.projectile,f.object,f.hit.object,f.hit.client,f.hit.body,f.hit.fraction,f.hit.point[0],f.hit.point[1],f.hit.point[2]);
}
struct Attempt {
    const Flight& flight;
    const char* reason="projectile ownership";
    CorpseSegmentTrace trace;
    bool enabled=false;
    explicit Attempt(const Flight& f):flight(f) {
        static const bool trace_enabled=diag::Requested("C2_CORPSE_TRACE");
        if(!trace_enabled)return;
        struct Seen {uint32_t object=0;unsigned count=0;};
        static thread_local std::array<Seen,32> seen{};
        static thread_local unsigned next=0;
        static std::atomic<unsigned> budget{0};
        Seen* item=nullptr;for(auto& s:seen)if(s.object==f.projectile){item=&s;break;}
        if(!item){item=&seen[next++%seen.size()];*item={f.projectile,0};}
        const unsigned count=++item->count;
        enabled=(count<=4||count%64==0)&&budget.fetch_add(1)<128;
    }
    ~Attempt() {
        if(enabled)LOGR("thrown flight query: projectile=%08X object=%08X body=%08X reason=%s helper=%s worlds=%08X/%08X registry=%u eligible=%u bodies=%u hits=%u",
            flight.projectile,flight.object,flight.body,reason,trace.reason,trace.client_world,trace.world,trace.registered,trace.eligible,trace.bodies,trace.hits);
    }
};
void Restore(PPCContext& ctx,Flight& f) {
    if(!f.redirected)return;
    ctx.r[30]=f.destination;
    if(Range(f.sp+0x100,12))std::memcpy(kernel::g_base+f.sp+0x100,f.saved.data(),12);
    f.redirected=false;
}
}

// CThrownWeapon::Move: native only tests impacts when MoveObject was blocked.
// A dead, non-SOLID character cannot block that movement. Bound the *same*
// ordinary movement by its real ragdoll shape, then enter the existing impact
// continuation. No position setter, damage, impulse or animation is replaced.
void PrepareThrownFlight(PPCContext& ctx,uint8_t*) {
    const uint32_t sp=uint32_t(ctx.r[1]);
    // A higher stack pointer means a deeper native frame has unwound. Its
    // locals are dead; discard only the host record, never write old stack data.
    for(auto& f:flights)if(f.sp&&f.sp<sp)f={};
    if(Find(sp)||!Range(sp,400))return;
    Flight* slot=nullptr;for(auto& f:flights)if(!f.sp){slot=&f;break;}
    if(!slot)return;
    Flight f;f.sp=sp;f.projectile=uint32_t(ctx.r[31]);f.destination=ctx.r[30];
    if(!Range(f.projectile,560)||!Range(uint32_t(f.destination),12))return;
    // The only temporary destination lives inside this function's unused
    // query slot. Never write the caller's vector (it may be persistent).
    if(uint32_t(f.destination)<sp+400&&uint64_t(uint32_t(f.destination))+12>sp)return;
    f.object=kernel::R32(f.projectile+4);f.body=kernel::R32(f.projectile+480);f.thrower=kernel::R32(f.projectile+48);
    Attempt attempt(f);
    if(!Range(f.body,24))return;
    f.raw=kernel::R32(f.body+16);
    if(!Identity(f))return;
    attempt.reason="invalid movement segment";
    double length2=0;
    for(unsigned i=0;i<3;++i) {
        f.from[i]=F(f.object+20+i*4);f.to[i]=F(uint32_t(f.destination)+i*4);
        if(!std::isfinite(f.from[i])||!std::isfinite(f.to[i]))return;
        const double d=double(f.to[i])-f.from[i];length2+=d*d;
    }
    if(!std::isfinite(length2)||length2<=1.e-8)return;
    std::memcpy(f.original.data(),kernel::g_base+uint32_t(f.destination),12);
    Scratch scratch(sp);if(!scratch.frame)return;
    PPCContext probe=ctx;
    attempt.reason="no eligible corpse contact";
    if(!TraceThrownCorpse(probe,f.thrower,f.from,f.to,1,f.hit,&attempt.trace)||!Contact(f.hit,f.from,f.to))return;
    f.world=attempt.trace.world;f.client_world=attempt.trace.client_world;
    attempt.reason="projectile physics world changed";
    if(!f.world||!f.client_world||!Identity(f))return;
    attempt.reason="native solver owns this corpse contact";
    if(CorpseWeaponSolverHandlesBody(f.projectile,CorpseWeaponKind::Thrown,f.hit.body))return;
    // The original flags/filter retain nearer walls, live actors and the
    // thrower. An unknown/invalid native result always wins over the extension.
    attempt.reason="native solid query unavailable";
    if(!Range(0x829644F8,4))return;
    const uint32_t api=kernel::R32(0x829644F8);
    if(!Range(api,4))return;
    const uint32_t vtable=kernel::R32(api);
    if(!Range(vtable,152))return;
    const uint32_t fn=kernel::R32(vtable+148);
    if(!Range(fn,4))return;
    const uint32_t query=scratch.data,info=query+0x80;
    std::memset(kernel::g_base+query,0,48);std::memset(kernel::g_base+info,0,44);
    for(unsigned i=0;i<3;++i){F(query+i*4,f.from[i]);F(query+12+i*4,f.to[i]);}
    kernel::W32(query+24,7);kernel::W32(query+28,0x824C2FB0);
    probe=ctx;probe.r[1]=scratch.frame;kernel::W32(scratch.frame,sp);
    const bool native=uint8_t(kernel::CallGuest(probe,fn,{api,query,info}))!=0;
    if(kernel::R32(0x829644F8)!=api||kernel::R32(api)!=vtable||kernel::R32(vtable+148)!=fn||!Identity(f))return;
    if(native) {
        attempt.reason="nearer native solid or invalid contact";
        double along=0;
        for(unsigned i=0;i<3;++i){const float p=F(info+i*4);if(!std::isfinite(p))return;along+=(double(p)-f.from[i])*(double(f.to[i])-f.from[i]);}
        const double fraction=along/length2;
        if(!std::isfinite(fraction)||fraction<0||fraction>1||f.hit.fraction>=fraction)return;
    }
    if(std::memcmp(f.original.data(),kernel::g_base+uint32_t(f.destination),12))return;
    for(unsigned i=0;i<3;++i)if(F(f.object+20+i*4)!=f.from[i])return;
    std::memcpy(f.saved.data(),kernel::g_base+sp+0x100,12);
    for(unsigned i=0;i<3;++i)F(sp+0x100+i*4,f.hit.point[i]);
    f.redirected=true;*slot=f;ctx.r[30]=sp+0x100;
    attempt.reason="staged corpse contact";
    Report("staged native movement",f);
}

void RestoreThrownFlightTarget(PPCContext& ctx,uint8_t*) {
    if(auto* f=Find(uint32_t(ctx.r[1])))Restore(ctx,*f);
}

bool CompleteThrownFlight(PPCContext& ctx,uint8_t*) {
    auto* entry=Find(uint32_t(ctx.r[1]));if(!entry)return false;
    if(entry->redirected){Restore(ctx,*entry);*entry={};return false;}
    const Flight f=*entry;*entry={}; // Reentrant native callbacks cannot reuse it.
    if(uint32_t(ctx.r[31])!=f.projectile||ctx.r[30]!=f.destination||!Identity(f)||
       !Range(uint32_t(f.destination),12)||!Range(f.sp,400)||
       std::memcmp(kernel::g_base+uint32_t(f.destination),f.original.data(),12))return false;
    for(unsigned i=0;i<3;++i) {
        const float actual=F(f.sp+0x60+i*4);
        if(!std::isfinite(actual)||std::abs(actual-f.hit.point[i])>0.02||
           F(f.object+20+i*4)!=actual){Report("native movement stopped before corpse",f);return false;}
    }
    // MoveObject may dispatch callbacks. Reacquire and re-test the exact shape
    // through the existing physics lifetime barrier before using a saved hit.
    Scratch scratch(f.sp);if(!scratch.frame)return false;
    CorpseSegmentHit hit;CorpseSegmentTrace trace;PPCContext probe=ctx;
    if(!TraceThrownCorpse(probe,f.thrower,f.from,f.to,1,hit,&trace)||
       trace.world!=f.world||trace.client_world!=f.client_world||!Identity(f)||
       !Contact(hit,f.from,f.to)||hit.object!=f.hit.object||hit.client!=f.hit.client||hit.body!=f.hit.body) {
        Report("contact lifetime changed",f);return false;
    }
    if(CorpseWeaponSolverHandlesBody(f.projectile,CorpseWeaponKind::Thrown,hit.body))return false;
    double plane=0;
    for(unsigned i=0;i<3;++i){if(std::abs(hit.point[i]-f.hit.point[i])>0.02||F(f.object+20+i*4)!=F(f.sp+0x60+i*4))return false;plane+=double(hit.point[i])*hit.normal[i];}
    if(!std::isfinite(plane)||!std::isfinite(float(plane)))return false;
    const uint32_t info=f.sp+0x80;
    for(unsigned i=0;i<3;++i){F(info+i*4,hit.point[i]);F(info+12+i*4,hit.normal[i]);}
    F(info+24,float(plane));kernel::W32(info+28,hit.object);
    kernel::W32(info+32,UINT32_MAX);kernel::W32(info+36,UINT32_MAX);kernel::W32(info+40,0);
    ctx.f[30]=0;ctx.f[31]=1;
    Report("native impact continuation",f);return true;
}

void EndThrownFlight(PPCContext& ctx,uint8_t*) {
    if(auto* f=Find(uint32_t(ctx.r[1]))){Restore(ctx,*f);*f={};}
}
