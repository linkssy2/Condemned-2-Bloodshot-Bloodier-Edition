#include "corpse_grab_hooks.h"
#include "common/input.h"
#include "common/graphics_settings.h"
#include "cpu/dispatch.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <mutex>

PPC_EXTERN_FUNC(__imp__sub_822EB468);
PPC_EXTERN_FUNC(__imp__sub_822E9080);
PPC_EXTERN_FUNC(__imp__sub_822E3F38);
PPC_EXTERN_FUNC(__imp__sub_821A6D48);
PPC_EXTERN_FUNC(__imp__sub_821FE740);
PPC_EXTERN_FUNC(__imp__sub_821FE8B8);

namespace {
constexpr uint32_t kPhysics=0x828E3930, kServerPhysics=0x828E42C0, kCharacterTable=0x82014E34;
constexpr float kReach=250, kStretch=300, kLift=18;
struct Vec { float x=0,y=0,z=0; };
Vec operator+(Vec a,Vec b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec operator-(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec operator*(Vec a,float b){return {a.x*b,a.y*b,a.z*b};}
float Dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec Cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
bool Finite(Vec a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
Vec Limit(Vec a,float cap){const float d=Dot(a,a);return d>cap*cap?a*(cap/std::sqrt(d)):a;}
struct Pose { Vec position, q; float w=1; };
Vec Rotate(const Pose& p,Vec v,bool inverse=false){const Vec q=p.q*(inverse?-1.f:1.f);return v+Cross(q,Cross(q,v)+v*p.w)*2.f;}
bool Range(uint32_t address,uint32_t size) {
    if(!address||!size||address>UINT32_MAX-size)return false;
    for(uint64_t a=address;a<uint64_t(address)+size;a=(a&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(a)))return false;
    return mem::IsCommitted(address+size-1);
}
float Float(uint32_t a){return std::bit_cast<float>(kernel::R32(a));}
void Put(uint32_t a,float f){kernel::W32(a,std::bit_cast<uint32_t>(f));}
Vec Vector(uint32_t a){return {Float(a),Float(a+4),Float(a+8)};}
void Put(uint32_t a,Vec v){Put(a,v.x);Put(a+4,v.y);Put(a+8,v.z);}
double Now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
bool Trace(){static const bool enabled=diag::Requested("C2_CORPSE_TRACE");return enabled;}
void Report(const char* reason,uint32_t object=0,uint32_t body=0){static std::atomic<unsigned> n{0};if(Trace()&&n.fetch_add(1)<512)LOGR("corpse grab: %s object=%08X body=%08X",reason,object,body);}

// Private guest stack. Arguments/results remain above the call frame; original
// CPU registers and the original frame are never modified by these calls.
struct Native {
    PPCContext original;
    uint32_t frame=0, data=0;
    explicit Native(const PPCContext& ctx):original(ctx) {
        const uint32_t sp=uint32_t(ctx.r[1]);
        // Keep the validated lower stack available for CallGuest and native callees.
        if(sp>=0x5000&&Range(sp-0x4050,0x4050)){frame=(sp-0x400)&~15u;data=frame+0x100;}
    }
    explicit operator bool()const{return frame!=0;}
    uint32_t Call(uint32_t address,std::initializer_list<uint32_t> args) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        return uint32_t(kernel::CallGuest(q,address,args));
    }
    uint32_t CallFloats(uint32_t address,std::initializer_list<uint32_t> args,
                        float f1,float f2=0,float f3=0) {
        PPCContext q=original;q.r[1]=frame;kernel::W32(frame,uint32_t(original.r[1]));
        q.f[1]=f1;q.f[2]=f2;q.f[3]=f3;
        return uint32_t(kernel::CallGuest(q,address,args));
    }
    bool PoseOf(uint32_t body,Pose& p) {
        if(Call(0x82209D30,{kPhysics,body,data})!=0)return false;
        p={Vector(data),Vector(data+12),Float(data+24)};
        const float norm=Dot(p.q,p.q)+p.w*p.w;
        return Finite(p.position)&&Finite(p.q)&&std::isfinite(p.w)&&std::abs(norm-1)<0.01f;
    }
    bool BodyVector(uint32_t fn,uint32_t body,Vec& v) {
        if(Call(fn,{kPhysics,body,data})!=0)return false;
        v=Vector(data);return Finite(v);
    }
};
struct Character {uint32_t fx=0,object=0;};
struct Grab {
    Character character;
    uint32_t body=0,action=0,world=0,player=0;
    uint32_t object=0,physics=kPhysics,client_world=0,body_index=0;
    Vec local_point,target,target_velocity;
    float distance=0,mass=0;
    double target_time=0;
};
struct ProxyFollow {
    Character character;
    uint32_t object=0,proxy=0,world=0,client_world=0;
    Vec authored,baseline,last;
};
std::mutex state_mutex;
std::mutex physics_mutex;
std::array<Character,256> characters{};
std::array<ProxyFollow,256> proxies{};
Grab grab;
std::atomic<bool> stop{false};
bool held_before=false, latched=false;
double hold_started=0;
uint32_t last_world=0;
std::atomic<uint64_t> settings_revision{0};

bool Eligible(Character c) {
    return Range(c.fx,180)&&kernel::R32(c.fx)==kCharacterTable&&kernel::R32(c.fx+4)&&
        kernel::R32(c.fx+36)==c.object&&c.object&&kernel::R8(c.fx+40)==0&&
        kernel::R8(c.fx+69)==0&&kernel::R8(c.fx+70)==1&&kernel::R32(c.fx+176)==0;
}
uint32_t World() {
    if(!Range(0x8292787C,4))return 0;
    uint32_t bsp=kernel::R32(0x8292787C);
    if(!Range(bsp,456)||kernel::R32(bsp)!=0x820058A8)return 0;
    uint32_t simulation=kernel::R32(bsp+452);
    return Range(simulation,36)?kernel::R32(simulation+32):0;
}
bool DynamicBody(uint32_t body,uint32_t object,uint32_t world) {
    if(!world||!Range(body,24)||kernel::R32(body+8)!=object||!kernel::R32(body+12)||
       (kernel::R8(body+1)&16))return false; // Native IsRigidBodyPinned bit.
    const uint32_t raw=kernel::R32(body+16);
    if(!Range(raw,0x1C0)||kernel::R32(raw+8)!=world)return false;
    const unsigned type=kernel::R8(raw+0xD8);
    const float inverse_mass=Float(raw+0x19C);
    // Exact native dynamic creation chooses sphere(2)/box(4).
    return (type==2||type==4)&&inverse_mass>0&&std::isfinite(inverse_mass);
}
float BodyMass(uint32_t body) {
    // Motion+C0.w is the inverse mass used by the original impulse integrator.
    const float mass=1.f/Float(kernel::R32(body+16)+0x19C);
    return std::isfinite(mass)&&mass>0&&mass<=500?mass:0;
}
bool BodyModel(Character c) {
    if(!Eligible(c)||!Range(c.object,312)||kernel::R8(c.object+16)!=1||!kernel::R32(c.object+308))return false;
    const uint32_t model=kernel::R32(c.object+236);
    return Range(model,12)&&kernel::R32(model+8)>0&&kernel::R32(model+8)<=128;
}
bool SavedDynamicBody(uint32_t body,uint32_t object,uint32_t world) {
    if(!world||!Range(body,24)||kernel::R32(body+8)!=object||!kernel::R32(body+12)||
       !(kernel::R8(body+1)&16))return false;
    const uint32_t raw=kernel::R32(body+16);
    if(!Range(raw,0x1EC)||kernel::R32(raw+8)!=world||kernel::R8(raw+0xD8)!=6)return false;
    const uint32_t saved=kernel::R32(raw+0x1E8);
    if(!Range(saved,0x120))return false;
    const unsigned type=kernel::R8(saved+8);
    const float inverse_mass=Float(saved+0xCC),mass=1.f/inverse_mass;
    return (type==2||type==4)&&inverse_mass>0&&std::isfinite(inverse_mass)&&
        std::isfinite(mass)&&mass>0&&mass<=500;
}
bool FullRagdoll(Character c) {
    // The original helper can deliberately hold/keyframe one limb. Do not
    // compete with that scripted constraint or change a partial weightset.
    return BodyModel(c)&&Range(c.fx,3916)&&!kernel::R32(c.fx+3792+120)&&
        Range(c.object,360)&&kernel::R32(c.object+332)==UINT32_MAX&&
        (kernel::R16(c.object+68)&0x60)&&kernel::R32(c.object+304)==kernel::R32(c.object+236)&&
        Range(kernel::R32(c.object+312),kernel::R32(kernel::R32(c.object+236)+8)*4);
}
bool ServerMirror(Character c) {
    return Range(c.object,72)&&(kernel::R16(c.object+70)&0x400)&&
        kernel::R16(c.object+18)!=UINT16_MAX&&(kernel::R16(c.object+68)&0x60)==0x20;
}
uint32_t ServerWorld() {
    if(!Range(0x82930764,4))return 0;
    const uint32_t owner=kernel::R32(0x82930764);
    if(!Range(owner,452)||kernel::R32(owner)!=0x82009230)return 0;
    const uint32_t simulation=kernel::R32(owner+448);
    return Range(simulation,36)?kernel::R32(simulation+32):0;
}
uint32_t ServerObject(Character c) {
    if(!FullRagdoll(c)||!ServerMirror(c)||!Range(0x8292BB70,4))return 0;
    const uint32_t manager=kernel::R32(0x8292BB70);
    if(!Range(manager,1792))return 0;
    const uint32_t first=kernel::R32(manager+1784),last=kernel::R32(manager+1788);
    const uint32_t id=kernel::R16(c.object+18);
    if(!first||last<first||(last-first)%8||(last-first)/8>65536||id>=(last-first)/8)return 0;
    const uint32_t entry=first+id*8;
    if(!Range(entry,8)||kernel::R32(entry)!=1)return 0;
    const uint32_t object=kernel::R32(entry+4);
    if(object==c.object||!Range(object,360)||kernel::R32(object)!=0x820054D0||
       kernel::R8(object+16)!=1||kernel::R16(object+18)!=id||
       (kernel::R16(object+70)&0x401)||kernel::R16(object+68)&0x40||
       !(kernel::R16(object+68)&0x20)||kernel::R32(object+236)!=kernel::R32(c.object+236)||
       kernel::R32(object+304)!=kernel::R32(object+236)||kernel::R32(object+332)!=UINT32_MAX||
       !kernel::R8(object+328))return 0;
    const uint32_t world=ServerWorld(),simulation=kernel::R32(object+308);
    const uint32_t count=kernel::R32(kernel::R32(object+236)+8);
    if(!world||world==World()||!Range(simulation,36)||kernel::R32(simulation+32)!=world||
       !Range(kernel::R32(object+312),count*4))return 0;
    return object;
}
bool GrabValid(const Grab& g) {
    if(!FullRagdoll(g.character)||World()!=g.client_world)return false;
    if(g.physics==kServerPhysics) {
        if(ServerObject(g.character)!=g.object||ServerWorld()!=g.world)return false;
    } else if(g.object!=g.character.object||g.world!=g.client_world)return false;
    return DynamicBody(g.body,g.object,g.world)&&
        g.body_index<kernel::R32(kernel::R32(g.object+236)+8)&&
        kernel::R32(kernel::R32(g.object+312)+g.body_index*4)==g.body;
}
bool SelectServerBody(Native& n,Grab& selected) {
    std::lock_guard physics_lock(physics_mutex);
    const uint32_t object=ServerObject(selected.character),world=ServerWorld();
    if(!object||!Range(world,0x88)||kernel::R32(world+0x84))return false;
    const uint32_t count=kernel::R32(kernel::R32(object+236)+8);
    // The native packet identifies every limb by the same model body index.
    // Validate the complete authoritative articulation before retaining a part.
    for(uint32_t i=0;i<count;++i) {
        const uint32_t body=kernel::R32(kernel::R32(object+312)+i*4);
        if(!DynamicBody(body,object,world)||!BodyMass(body)||kernel::R16(body+2)!=i)return false;
    }
    if(selected.body_index>=count||kernel::R16(selected.body+2)!=selected.body_index)return false;
    kernel::W32(n.data,0);
    if(n.Call(0x82209130,{kServerPhysics,object,selected.body_index,n.data})!=0)return false;
    const uint32_t body=kernel::R32(n.data);
    if(!body)return false;
    if(ServerObject(selected.character)!=object||!DynamicBody(body,object,world)||
       kernel::R32(kernel::R32(object+312)+selected.body_index*4)!=body||
       kernel::R32(body+4)!=kernel::R32(selected.body+4)) {
        n.Call(0x82206F88,{kServerPhysics,body});return false;
    }
    n.Call(0x82206F88,{kPhysics,selected.body});
    selected.body=body;selected.object=object;selected.world=world;selected.physics=kServerPhysics;
    Report("selected authoritative server corpse",object,body);
    return true;
}
bool ActivateRagdoll(Native& n,Character c,uint32_t selected,uint32_t world) {
    if(DynamicBody(selected,c.object,world))return true;
    std::lock_guard physics_lock(physics_mutex);
    if(!FullRagdoll(c)||!Range(world,0x88)||kernel::R32(world+0x84))return false;
    if(!n.Call(0x821AC110,{c.object}))return false;
    const uint32_t simulation=kernel::R32(c.object+308);
    if(!Range(simulation,36)||kernel::R32(simulation+32)!=world)return false;
    const uint32_t count=kernel::R32(kernel::R32(c.object+236)+8);
    std::array<uint32_t,128> retained{};
    struct Cleanup {Native& n;std::array<uint32_t,128>& bodies;~Cleanup(){for(auto b:bodies)if(b)n.Call(0x82206F88,{kPhysics,b});}} cleanup{n,retained};
    bool found=false;
    // Validate the complete articulated body before waking any part. Handles
    // and native saved motion stay owned by the title throughout activation.
    for(unsigned i=0;i<count;++i) {
        kernel::W32(n.data,0);
        if(n.Call(0x82209130,{kPhysics,c.object,i,n.data})!=0)return false;
        const uint32_t b=retained[i]=kernel::R32(n.data);
        if(!b||(!DynamicBody(b,c.object,world)&&!SavedDynamicBody(b,c.object,world))||
           (DynamicBody(b,c.object,world)&&!BodyMass(b)))return false;
        found|=b==selected;
    }
    if(!found||!FullRagdoll(c)||World()!=world)return false;
    // Original object activation restores native model joints as well as
    // per-weightset motion. Calling SetWeightSet(FFFFFFFF) alone is a no-op
    // when the corpse already has that weightset.
    if(!kernel::R8(c.object+328))n.Call(0x821AD2D0,{c.object});
    if(!kernel::R8(c.object+328))return false;
    for(unsigned i=0;i<count;++i) {
        const uint32_t b=retained[i];
        if(kernel::R32(kernel::R32(c.object+312)+i*4)!=b)return false;
        if(DynamicBody(b,c.object,world))continue;
        if(!SavedDynamicBody(b,c.object,world)||n.Call(0x82206FD0,{kPhysics,b,0})!=0)return false;
        if(!DynamicBody(b,c.object,world)||!BodyMass(b))return false;
    }
    Report("reactivated native full ragdoll",c.object,selected);
    return Eligible(c)&&DynamicBody(selected,c.object,world);
}
bool PlayerReady(uint32_t player) {
    return Range(0x82936328,4)&&Range(0x829363E4,1)&&kernel::R32(0x82936328)==2&&
        !kernel::R8(0x829363E4)&&Range(player,0xF74)&&kernel::R32(player+320)==1&&
        !kernel::R8(player+371)&&!kernel::R8(player+552)&&!kernel::R32(player+376)&&
        !kernel::R32(player+0xF70);
}
uint32_t Player() {
    if(!Range(0x829343AC,4))return 0;
    uint32_t manager=kernel::R32(0x829343AC);
    if(!Range(manager,620))return 0;
    for(uint32_t at=manager+604;at<manager+620;at+=4)if(uint32_t p=kernel::R32(at))return p;
    return 0;
}
bool Camera(Native& n,uint32_t player,Vec& origin,Vec& direction) {
    if(!PlayerReady(player))return false;
    const uint32_t camera=kernel::R32(player+208);
    if(!Range(camera,608)||kernel::R32(camera+4)!=player||kernel::R32(camera+604))return false;
    const uint32_t object=kernel::R32(camera+188);
    const uint32_t client=kernel::R32(0x82932814);
    if(!object||!Range(client,4))return false;
    const uint32_t table=kernel::R32(client);
    if(!Range(table,88))return false;
    if(n.Call(kernel::R32(table+84),{client,object,n.data})!=0)return false;
    const Pose p{Vector(n.data),Vector(n.data+12),Float(n.data+24)};
    if(!Finite(p.position)||!Finite(p.q)||!std::isfinite(p.w)||std::abs(Dot(p.q,p.q)+p.w*p.w-1)>0.01f)return false;
    origin=p.position;direction=Rotate(p,{0,0,1});return Finite(direction);
}
void Forget(uint32_t fx) {
    std::lock_guard lock(state_mutex);
    for(auto& c:characters)if(c.fx==fx)c={};
    if(grab.character.fx==fx)stop=true;
}
void Observe(uint32_t fx) {
    Character c{fx,Range(fx,40)?kernel::R32(fx+36):0};
    if(!Eligible(c)){Forget(fx);return;}
    std::lock_guard lock(state_mutex);
    for(auto& old:characters)if(old.fx==fx){if(old.object!=c.object&&grab.character.fx==fx)stop=true;old=c;return;}
    for(auto& old:characters)if(!old.fx){old=c;return;}
}
void Release(Native& n,const char* reason) {
    // Retained handles cannot be released while our action is using them.
    std::lock_guard physics_lock(physics_mutex);
    Grab old;
    {std::lock_guard lock(state_mutex);old=grab;grab={};stop=false;}
    if(old.action)n.Call(0x82207EC8,{old.physics,old.action});
    if(old.body)n.Call(0x82206F88,{old.physics,old.body});
    if(old.body)Report(reason,old.character.object,old.body);
}

// A native shape ray uses hkBool's hidden result pointer. Exact sphere/capsule/
// box virtual methods share input vec4s+0/+16 and output fraction+16, key level+64.
int BodyRay(Native& n,uint32_t body,Vec from,Vec to,float& fraction,Vec& local,Vec* normal=nullptr) {
    Pose p;if(!n.PoseOf(body,p))return -1;
    const uint32_t shape=kernel::R32(body+4);
    if(!Range(shape,56))return -1;
    const uint32_t wrapper_table=kernel::R32(shape);
    if(!Range(wrapper_table,24))return -1;
    const uint32_t raw=n.Call(kernel::R32(wrapper_table+20),{shape});
    if(!Range(raw,16))return -1;
    const uint32_t table=kernel::R32(raw);
    if(!Range(table,36))return -1;
    const uint32_t input=n.data,output=n.data+0x80,result=n.data+0x100;
    std::memset(kernel::HostPtr(input),0,0x110);
    const Vec a=Rotate(p,from-p.position,true),b=Rotate(p,to-p.position,true);
    if(!Finite(a)||!Finite(b))return -1;
    Put(input,a*0.01f);Put(input+16,b*0.01f);Put(output+16,fraction);
    for(unsigned j=0;j<8;++j)kernel::W32(output+32+j*4,UINT32_MAX);
    n.Call(kernel::R32(table+32),{result,raw,input,output});
    const float hit=Float(output+16);
    if(!std::isfinite(hit)||hit<0||hit>fraction)return -1;
    if(!kernel::R8(result)||hit>=fraction)return 0;
    fraction=hit;local=a+(b-a)*hit;if(!Finite(local))return -1;
    if(normal) {
        const Vec world_normal=Rotate(p,Vector(output));
        const float length2=Dot(world_normal,world_normal);
        if(!Finite(world_normal)||!std::isfinite(length2)||length2<0.99f||length2>1.01f)return -1;
        *normal=world_normal*(1.f/std::sqrt(length2));
    }
    return 1;
}
thread_local std::array<uint32_t,2*256+3> ray_ignored{};
thread_local unsigned ray_ignored_count=0;
uint32_t Hitbox(Character c) {
    if(!Range(c.fx,2876)||kernel::R32(c.fx+2872)!=c.object)return 0;
    const uint32_t proxy=kernel::R32(c.fx+2856);
    return Range(proxy,20)&&kernel::R8(proxy+16)==0?proxy:0;
}
bool ObjectPose(uint32_t object,Pose& p) {
    if(!Range(object,48))return false;
    p={Vector(object+20),Vector(object+32),Float(object+44)};
    return Finite(p.position)&&Finite(p.q)&&std::isfinite(p.w)&&std::abs(Dot(p.q,p.q)+p.w*p.w-1)<0.01f;
}
bool BoundsPoint(Native& n,uint32_t object,Vec& point) {
    if(!Range(object,360))return false;
    const uint32_t model=kernel::R32(object+236);
    if(!Range(model,88)||!kernel::R16(object+342))return false;
    const uint32_t node=kernel::R16(model+86);
    if(node>=kernel::R32(model+32)||n.Call(0x821ACDD0,{object,node,n.data,1})==0)return false;
    point=Vector(n.data);return Finite(point);
}
bool Same(Vec a,Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
bool TrackProxy(Native& n,const Grab& g) {
    if(!condemned2::RagdollChangesEnabled())return false;
    if(g.physics!=kServerPhysics)return true;
    {std::lock_guard lock(state_mutex);for(const auto& p:proxies)
        if(p.character.fx==g.character.fx&&p.character.object==g.character.object&&p.object==g.object&&p.world==g.world&&p.proxy==Hitbox(g.character))return true;}
    const uint32_t proxy=Hitbox(g.character);
    Pose owner;Vec center;
    if(!proxy||!Range(g.character.fx+2876,12)||!ObjectPose(g.character.object,owner)||!BoundsPoint(n,g.object,center))return false;
    const Vec authored=Vector(g.character.fx+2876),baseline=Rotate(owner,center-owner.position,true);
    if(!Finite(authored)||!Finite(baseline))return false;
    std::lock_guard lock(state_mutex);
    auto slot=std::find_if(proxies.begin(),proxies.end(),[](const auto& p){return !p.character.fx;});
    if(slot==proxies.end())return false;
    *slot={g.character,g.object,proxy,g.world,g.client_world,authored,baseline,authored};
    return true;
}
void RestoreProxy(Native& n,uint32_t fx) {
    ProxyFollow old;
    {std::lock_guard lock(state_mutex);for(auto& p:proxies)if(p.character.fx==fx){old=p;p={};break;}}
    if(!old.character.fx||World()!=old.client_world||!Range(fx,2888)||kernel::R32(fx)!=kCharacterTable||
       kernel::R32(fx+36)!=old.character.object||Hitbox(old.character)!=old.proxy)return;
    // A newer authored message owns any value that no longer equals our write.
    if(!Same(Vector(fx+2876),old.last))return;
    Put(n.data,old.authored);n.Call(0x823978B8,{fx+2844,n.data});
    n.Call(0x82397B70,{fx+2844});
}
void DiscardProxy(uint32_t fx) {
    std::lock_guard lock(state_mutex);for(auto& p:proxies)if(p.character.fx==fx)p={};
}
void UpdateProxy(PPCContext& ctx,uint32_t fx) {
    std::lock_guard physics_lock(physics_mutex);
    ProxyFollow old;
    {std::lock_guard lock(state_mutex);for(const auto& p:proxies)if(p.character.fx==fx){old=p;break;}}
    if(!old.character.fx)return;
    Native n(ctx);if(!n)return;
    if(!condemned2::RagdollChangesEnabled()){RestoreProxy(n,fx);return;}
    if(!FullRagdoll(old.character)||World()!=old.client_world||ServerWorld()!=old.world||
       ServerObject(old.character)!=old.object||Hitbox(old.character)!=old.proxy){RestoreProxy(n,fx);return;}
    Pose owner;Vec center;
    if(!ObjectPose(old.character.object,owner)||!BoundsPoint(n,old.object,center)){RestoreProxy(n,fx);return;}
    const Vec current=Vector(fx+2876);
    if(!Finite(current)){RestoreProxy(n,fx);return;}
    const Vec local_center=Rotate(owner,center-owner.position,true);
    // A fresh native message may already include movement. Honor that exact
    // authored value now and follow only movement after the new baseline.
    if(!Same(current,old.last)){old.authored=current;old.baseline=local_center;}
    const Vec offset=old.authored+local_center-old.baseline;
    if(!Finite(offset)){RestoreProxy(n,fx);return;}
    Put(n.data,offset);n.Call(0x823978B8,{fx+2844,n.data});
    n.Call(0x82397B70,{fx+2844});
    old.last=offset;
    {std::lock_guard lock(state_mutex);for(auto& p:proxies)if(p.character.fx==fx){p=old;break;}}
    static std::atomic<unsigned> reports{0};
    if(Trace()&&reports.fetch_add(1)<32)LOGR("corpse grab: native interaction proxy=%08X server=%08X center=(%.2f,%.2f,%.2f) local_offset=(%.2f,%.2f,%.2f)",old.proxy,old.object,center.x,center.y,center.z,offset.x,offset.y,offset.z);
}
void ObstructionFilter(PPCContext& ctx,uint8_t*) {
    const uint32_t object=uint32_t(ctx.r[3]);
    ctx.r[3]=std::find(ray_ignored.begin(),ray_ignored.begin()+ray_ignored_count,object)==ray_ignored.begin()+ray_ignored_count;
}
float Obstruction(Native& n,uint32_t player,Vec from,Vec to,const std::array<Character,256>& candidates) {
    ray_ignored_count=0;
    const uint32_t fx=kernel::R32(player+308),movement=kernel::R32(player+216);
    auto ignore=[](uint32_t object){if(object&&ray_ignored_count<ray_ignored.size())ray_ignored[ray_ignored_count++]=object;};
    if(Range(fx,40)){const Character self{fx,kernel::R32(fx+36)};ignore(self.object);ignore(Hitbox(self));}
    if(Range(movement,324))ignore(kernel::R32(movement+320));
    // Native CharacterHitBox proxies can extend well beyond a corpse's limbs.
    // Replace only verified dead-owner proxies with the same native body rays.
    for(auto c:candidates)if(c.fx&&BodyModel(c)){ignore(c.object);ignore(Hitbox(c));}
    const uint32_t query=n.data,info=n.data+0x80;
    std::memset(kernel::HostPtr(query),0,0xC0);Put(query,from);Put(query+12,to);
    kernel::W32(query+24,7);kernel::W32(query+28,dispatch::HostThunk(ObstructionFilter));
    const bool hit=n.Call(0x821B5850,{kernel::R32(0x8292787C),query,info})!=0;
    ray_ignored_count=0;
    if(!hit)return 1;
    Vec point=Vector(info),delta=to-from;
    static std::atomic<unsigned> traces{0};
    if(Trace()&&traces.fetch_add(1)<512){const uint32_t object=kernel::R32(info+28);
        LOGR("corpse grab: obstruction object=%08X type=%u flags=%08X point=(%.2f,%.2f,%.2f) polygon=(%08X,%08X)",
             object,Range(object,64)?kernel::R8(object+16):UINT8_MAX,Range(object,64)?kernel::R32(object+60):0,
             point.x,point.y,point.z,kernel::R32(info+32),kernel::R32(info+36));}
    if(!Finite(point))return 0;
    return std::clamp(Dot(point-from,delta)/Dot(delta,delta),0.f,1.f);
}
void PhysicsStep(PPCContext& ctx,uint8_t*) {
    std::lock_guard physics_lock(physics_mutex);
    Grab g;{std::lock_guard lock(state_mutex);g=grab;}
    if(!g.body||uint32_t(ctx.r[3])!=g.body||stop)return;
    if(!condemned2::RagdollChangesEnabled()||settings_revision!=condemned2::RagdollChangesRevision()){stop=true;return;}
    const float dt=float(ctx.f[1]);
    if(!condemned2::InteractContextActive(false)||!PlayerReady(g.player)||!GrabValid(g)||
       !(dt>0&&dt<=1.f/30.f)||Now()-g.target_time>0.25){stop=true;return;}
    Native n(ctx);Pose p;Vec velocity,angular;
    if(!n||!n.PoseOf(g.body,p)||!n.BodyVector(0x82208D80,g.body,velocity)||
       !n.BodyVector(0x82208DE0,g.body,angular)){stop=true;return;}
    const Vec offset=Rotate(p,g.local_point),point=p.position+offset;
    Vec center;if(!n.BodyVector(0x82208C90,g.body,center)){stop=true;return;}
    const Vec error=g.target-point;
    if(!Finite(error)||Dot(error,error)>kStretch*kStretch){stop=true;return;}
    velocity=velocity+Cross(angular,point-center);
    // Stronger, nearly critically damped follow makes dragging easier without
    // changing the native limb masses or the existing impulse limit.
    const Vec acceleration=Limit(error*180.f+(g.target_velocity-velocity)*26.f,12000.f);
    const float mass=BodyMass(g.body);
    const Vec impulse=acceleration*(mass*dt);
    if(!mass||!Finite(impulse)){stop=true;return;}
    Put(n.data,point);Put(n.data+16,impulse);
    if(n.Call(0x822073E0,{g.physics,g.body,n.data,n.data+16})!=0){stop=true;return;}
    static std::atomic<unsigned> steps{0};
    const unsigned step=steps.fetch_add(1);
    if(Trace()&&(step<8||(step<30000&&step%120==0)))
        LOGR("corpse grab: physics step body=%08X dt=%.6f point=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) impulse=(%.2f,%.2f,%.2f)",
             g.body,dt,point.x,point.y,point.z,g.target.x,g.target.y,g.target.z,impulse.x,impulse.y,impulse.z);
}
void WakeGrab(Native& n) {
    std::lock_guard physics_lock(physics_mutex);
    Grab g;{std::lock_guard lock(state_mutex);g=grab;}
    if(!g.body||stop)return;
    if(!condemned2::RagdollChangesEnabled()||settings_revision!=condemned2::RagdollChangesRevision()){stop=true;return;}
    if(!condemned2::InteractContextActive(false)||!PlayerReady(g.player)||
       !GrabValid(g)){
        stop=true;return;
    }
    const uint32_t raw=kernel::R32(g.body+16),island=kernel::R32(raw+0xB8);
    if(!Range(island,0x29)||!Range(g.world,0x88)){stop=true;return;}
    if(kernel::R8(island+0x28)&0x30)return;
    if(kernel::R32(g.world+0x84))return; // Retry after native critical operations finish.
    // Adding a native action does not activate its sleeping island. Wake from
    // the completed frame so that action can run, including after held settling.
    n.Call(0x8258F1E8,{raw});
    Report("woke sleeping corpse island",g.character.object,g.body);
}
void Acquire(Native& n,uint32_t player,uint32_t world,Vec origin,Vec direction,double now) {
    std::array<Character,256> list;{std::lock_guard lock(state_mutex);list=characters;}
    const Vec end=origin+direction*kReach;
    float nearest=Obstruction(n,player,origin,end,list);
    Grab chosen;chosen.player=player;chosen.world=world;chosen.client_world=world;
    unsigned models=0,bodies=0,hits=0,dynamic=0,pinned=0,frozen=0;
    uint32_t hit_object=0,hit_body=0,hit_type=0,hit_active=0,hit_flags=0,hit_weight=0,hit_helper=0;
    static std::atomic<unsigned> detail_lines{0};
    for(auto c:list) {
        if(!c.fx||!BodyModel(c))continue;
        ++models;
        if(Trace()&&detail_lines.fetch_add(1)<512&&Range(c.object,336)&&Range(c.fx,3916))
            LOGR("corpse grab: candidate object=%08X active=%u flags=%04X local=%04X id=%04X weightset=%08X helper=%08X",
                 c.object,kernel::R8(c.object+328),kernel::R16(c.object+68),kernel::R16(c.object+70),kernel::R16(c.object+18),
                 kernel::R32(c.object+332),kernel::R32(c.fx+3912));
        const uint32_t count_at=n.data;
        const uint32_t count_result=n.Call(0x822090F8,{kPhysics,c.object,count_at});
        const unsigned count=kernel::R32(count_at);
        if(count_result||!count||count>128){
            if(chosen.body)n.Call(0x82206F88,{kPhysics,chosen.body});
            Report("native corpse body count invalid");return;
        }
        for(unsigned i=0;i<count;++i) {
            kernel::W32(n.data,0);
            if(n.Call(0x82209130,{kPhysics,c.object,i,n.data})!=0){
                if(chosen.body)n.Call(0x82206F88,{kPhysics,chosen.body});
                Report("native corpse body lookup failed");return;
            }
            const uint32_t body=kernel::R32(n.data);if(!body)continue;
            ++bodies;
            bool keep=false;
            const uint32_t raw=Range(body,24)?kernel::R32(body+16):0;
            if(!Range(raw,0x1C0)||kernel::R32(body+8)!=c.object||kernel::R32(raw+8)!=world) {
                n.Call(0x82206F88,{kPhysics,body});
                if(chosen.body)n.Call(0x82206F88,{kPhysics,chosen.body});
                Report("corpse body changed during selection");return;
            }
            Vec local;float hit=nearest;
            dynamic+=DynamicBody(body,c.object,world);pinned+=(kernel::R8(body+1)&16)!=0;
            const int ray=BodyRay(n,body,origin,end,hit,local);
            if(ray<0) {
                n.Call(0x82206F88,{kPhysics,body});
                if(chosen.body)n.Call(0x82206F88,{kPhysics,chosen.body});
                Report("native corpse shape query invalid");return;
            }
            if(ray>0) {
                ++hits;
                hit_object=c.object;hit_body=body;hit_type=kernel::R8(raw+0xD8);
                if(Range(c.object,336)){hit_active=kernel::R8(c.object+328);hit_flags=kernel::R16(c.object+68);hit_weight=kernel::R32(c.object+332);}
                hit_helper=Range(c.fx,3916)?kernel::R32(c.fx+3912):UINT32_MAX;
                nearest=hit;
                if(chosen.body)n.Call(0x82206F88,{kPhysics,chosen.body});
                chosen.body=0;
                const bool moving=FullRagdoll(c)&&DynamicBody(body,c.object,world);
                const bool waking=!moving&&FullRagdoll(c)&&SavedDynamicBody(body,c.object,world);
                frozen+=waking;
                if(moving||waking) {
                    const float mass=moving?BodyMass(body):1.f/Float(kernel::R32(raw+0x1E8)+0xCC);
                    if(mass) {
                        nearest=hit;chosen.character=c;chosen.object=c.object;chosen.body=body;chosen.body_index=i;chosen.local_point=local;
                        chosen.mass=mass;keep=true;
                    }
                }
            }
            if(!keep)n.Call(0x82206F88,{kPhysics,body});
        }
    }
    static std::atomic<unsigned> attempts{0};
    if(Trace()&&attempts.fetch_add(1)<512)
        LOGR("corpse grab: selection models=%u bodies=%u hits=%u dynamic=%u pinned=%u frozen=%u fraction=%.5f selected=%08X nearest_object=%08X nearest_body=%08X type=%u active=%u flags=%04X weightset=%08X helper=%08X",
             models,bodies,hits,dynamic,pinned,frozen,nearest,chosen.body,hit_object,hit_body,hit_type,hit_active,hit_flags,hit_weight,hit_helper);
    if(!chosen.body){Report("no unobstructed dynamic corpse part");return;}
    const bool activated=ServerMirror(chosen.character)?SelectServerBody(n,chosen):
        ActivateRagdoll(n,chosen.character,chosen.body,world);
    if(!activated) {
        n.Call(0x82206F88,{kPhysics,chosen.body});Report("native ragdoll activation rejected",chosen.character.object,chosen.body);return;
    }
    chosen.mass=BodyMass(chosen.body);
    if(!chosen.mass){n.Call(0x82206F88,{chosen.physics,chosen.body});return;}
    chosen.distance=std::clamp(nearest*kReach,40.f,200.f);
    chosen.target=origin+direction*chosen.distance+Vec{0,kLift,0};chosen.target_time=now;
    chosen.action=n.Call(0x82207E28,{chosen.physics,chosen.body});
    if(!chosen.action){n.Call(0x82206F88,{chosen.physics,chosen.body});Report("native action creation failed");return;}
    {std::lock_guard lock(state_mutex);grab=chosen;stop=false;}
    if(n.Call(0x82207F10,{chosen.physics,chosen.action,dispatch::HostThunk(PhysicsStep),0})!=0)Release(n,"native callback registration failed");
    else if(!TrackProxy(n,chosen))Release(n,"native corpse interaction tracking unavailable");
    else Report("acquired native corpse part",chosen.character.object,chosen.body);
}
#include "corpse_walk.h"
#include "corpse_weapon_contact.h"

void Tick(PPCContext& ctx,double now) {
    Native n(ctx);if(!n){stop=true;return;}
    const uint32_t world=World(),player=Player();
    if(world!=last_world){Release(n,"world changed");std::lock_guard lock(state_mutex);characters={};proxies={};last_world=world;held_before=false;latched=true;}
    const uint64_t revision=condemned2::RagdollChangesRevision();
    if(settings_revision!=revision) {
        Release(n,"ragdoll setting changed");
        TickWalk(n,player,false);
        std::lock_guard physics_lock(physics_mutex);
        std::array<ProxyFollow,256> old;{std::lock_guard lock(state_mutex);old=proxies;}
        for(const auto& p:old)if(p.character.fx)RestoreProxy(n,p.character.fx);
        {std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts){r.ready=false;r.support={};r.support_next=0;}}
        settings_revision=revision;held_before=false;latched=true;
    }
    if(!condemned2::RagdollChangesEnabled()) {
        Release(n,"ragdoll changes disabled");
        TickWalk(n,player,false);
        TickWeaponContacts(n);
        held_before=false;latched=true;
        return;
    }
    Vec origin,direction;
    const bool active=condemned2::InteractContextActive()&&world&&Camera(n,player,origin,direction);
    TickWalk(n,player,active);
    TickWeaponContacts(n);
    const bool held=active&&condemned2::InteractHeld();
    if(!active){Release(n,"input or player context ended");held_before=false;latched=true;return;}
    Grab g;{std::lock_guard lock(state_mutex);g=grab;}
    if(g.body&&(stop||g.player!=player||!GrabValid(g)))Release(n,"native body no longer eligible");
    if(!held){held_before=false;latched=false;}
    else if(!held_before){held_before=true;hold_started=now;}
    else if(!latched&&now-hold_started>=0.6) {
        latched=true;
        {std::lock_guard lock(state_mutex);g=grab;}
        if(g.body)Release(n,"released by600ms Use toggle");else Acquire(n,player,world,origin,direction,now);
    }
    {std::lock_guard lock(state_mutex);
        if(grab.body){const Vec target=origin+direction*grab.distance+Vec{0,kLift,0};const double dt=now-grab.target_time;
            grab.target_velocity=dt>0&&dt<0.25?Limit((target-grab.target)*(1.f/float(dt)),800.f):Vec{};
            grab.target=target;grab.target_time=now;}
    }
    WakeGrab(n);
}
}

void TickCorpseGrab(PPCContext& ctx,uint8_t*) {Tick(ctx,Now());}

bool RegisterCorpseWalkBody(PPCContext& ctx,uint8_t*) {return RegisterWalkBody(uint32_t(ctx.r[30]),uint32_t(ctx.r[31]));}
void BeforeCorpseContactSimulationReset(PPCContext& ctx,uint8_t*) {
    const uint32_t simulation=uint32_t(ctx.r[3]);
    std::lock_guard physics_lock(physics_mutex);
    if(Range(simulation,36))ResetWeaponContacts(kernel::R32(simulation+32));
    if(walk_body.body&&walk_body.simulation==simulation&&Range(simulation,36)&&
       kernel::R32(simulation+32)==walk_body.world) {
        Native n(ctx);if(n)ReleaseWalk(n);else walk_enabled=false;
    }
}

PPC_FUNC(sub_821FE740) {
    const uint32_t output=uint32_t(ctx.r[3]),a=uint32_t(ctx.r[5]),b=uint32_t(ctx.r[6]);
    __imp__sub_821FE740(ctx,base);
    int result=WalkPair(a,b);
    if(result<0)result=WeaponCorpsePair(a,b);
    if(result>=0&&Range(output,1))kernel::W8(output,uint8_t(result));
}

bool RegisterCorpseWeaponBody(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind) {
    std::lock_guard physics_lock(physics_mutex);
    Native n(ctx);if(!n)return false;
    WeaponContactRecord record;record.owner=owner;record.kind=kind;record.world=ServerWorld();
    if(!WeaponOwnerFields(owner,kind,record.object,record.body,record.notifier)||!Range(record.body,24))return false;
    record.raw=kernel::R32(record.body+16);
    if(!WeaponIdentity(record))return false;
    {
        std::lock_guard lock(weapon_contact_mutex);
        auto slot=std::find_if(weapon_contacts.begin(),weapon_contacts.end(),[&](const auto& r){return r.owner==owner&&r.kind==kind;});
        if(slot==weapon_contacts.end())slot=std::find_if(weapon_contacts.begin(),weapon_contacts.end(),[](const auto& r){return !r.owner;});
        if(slot==weapon_contacts.end())return false;
        if(SameWeapon(*slot,record)&&slot->ready)return condemned2::RagdollChangesEnabled();
        if(!condemned2::RagdollChangesEnabled())record.ready=true;
        *slot=record;
    }
    if(!condemned2::RagdollChangesEnabled())return false;
    return RefreshWeaponContact(n,record);
}
bool IsRegisteredCorpseWeapon(uint32_t owner,CorpseWeaponKind kind) {
    if(!condemned2::RagdollChangesEnabled())return false;
    WeaponContactRecord record;return WeaponRecord(owner,kind,record)&&record.ready;
}
bool CorpseWeaponSolverHandlesBody(uint32_t owner,CorpseWeaponKind kind,uint32_t corpse_body) {
    if(!condemned2::RagdollChangesEnabled())return false;
    WeaponContactRecord record;WeaponCorpseSupport corpse;
    if(!WeaponRecord(owner,kind,record)||!record.ready||!WeaponCorpse(corpse_body,record.world,corpse))return false;
    const uint32_t weapon_info=kernel::R32(record.raw+44),corpse_info=kernel::R32(corpse.raw+44);
    return !((weapon_info&0xFFFF0000)&&(weapon_info&0xFFFF0000)==(corpse_info&0xFFFF0000))&&
        !(weapon_info&corpse_info&0x20);
}
void ForgetCorpseWeaponBody(uint32_t owner,CorpseWeaponKind kind) {
    std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(r.owner==owner&&r.kind==kind)r={};
}
void ObserveCorpseWeaponContact(uint32_t owner,CorpseWeaponKind kind,uint32_t body_a,
    uint32_t body_b,const float normal[3],bool ignored) {
    if(!condemned2::RagdollChangesEnabled()||ignored||!normal)return;
    const Vec direction{normal[0],normal[1],normal[2]};
    if(!Finite(direction)||std::abs(Dot(direction,direction)-1)>0.01f)return;
    WeaponContactRecord record;if(!WeaponRecord(owner,kind,record)||!(record.ready||record.refreshing))return;
    if(body_a==body_b||(body_a!=record.body&&body_b!=record.body))return;
    WeaponCorpseSupport support;
    if(!WeaponCorpse(body_a==record.body?body_b:body_a,record.world,support))return;
    {std::lock_guard lock(weapon_contact_mutex);for(auto& r:weapon_contacts)if(SameWeapon(r,record)){
        auto slot=std::find_if(r.support.begin(),r.support.end(),[&](const auto& old){return old.body==support.body;});
        if(slot==r.support.end())slot=r.support.begin()+(r.support_next++%r.support.size());
        *slot=support;break;}}
    static std::atomic<unsigned> reports{0};
    if(Trace()&&reports.fetch_add(1)<64)LOGR("weapon corpse: native contact owner=%08X kind=%u weapon=%08X corpse=%08X limb=%08X",owner,unsigned(kind),record.body,support.object,support.body);
}
bool HasCorpseWeaponSupport(PPCContext& ctx,uint32_t owner,CorpseWeaponKind kind) {
    if(!condemned2::RagdollChangesEnabled())return false;
    std::lock_guard physics_lock(physics_mutex);
    WeaponContactRecord record;if(!WeaponRecord(owner,kind,record)||!record.ready)return false;
    if(kind==CorpseWeaponKind::Thrown&&!WeaponPickup(owner))return false;
    Native n(ctx);if(!n||!Range(record.world,0x88)||kernel::R32(record.world+0x84))return false;
    WeaponBodyReference weapon_reference{n};if(!RetainWeaponBody(n,record,weapon_reference))return false;
    const uint32_t input=kernel::R32(record.world+108);
    if(!Range(input,8))return false;
    const float tolerance=Float(input+4)*100.f;
    if(!std::isfinite(tolerance)||tolerance<0)return false;
    for(const auto& prior:record.support)if(prior.body) {
        WeaponCorpseSupport current;
        if(!WeaponCorpse(prior.body,record.world,current)||current.raw!=prior.raw||current.object!=prior.object||
           current.character.fx!=prior.character.fx||current.character.object!=prior.character.object||current.index!=prior.index)continue;
        WeaponBodyReference corpse_reference{n};
        if(kernel::R32(current.body+12)==UINT32_MAX||n.Call(0x82206F60,{kServerPhysics,current.body})!=0)continue;
        corpse_reference.body=current.body;
        Put(n.data+16,std::numeric_limits<float>::quiet_NaN());
        if(n.Call(0x82209468,{kServerPhysics,record.body,current.body,n.data,n.data+16})!=0)continue;
        const float distance=Float(n.data+16);WeaponCorpseSupport after;
        const bool supported=Finite(Vector(n.data))&&std::isfinite(distance)&&distance<=tolerance&&CurrentWeaponRecord(record)&&WeaponIdentity(record)&&
            !kernel::R32(record.world+0x84)&&(kind!=CorpseWeaponKind::Thrown||WeaponPickup(owner))&&
            WeaponCorpse(current.body,record.world,after)&&after.raw==current.raw&&after.object==current.object&&
            after.character.fx==current.character.fx&&after.character.object==current.character.object&&after.index==current.index;
        static std::atomic<unsigned> reports{0};
        if(Trace()&&reports.fetch_add(1)<64)LOGR("weapon corpse: support check owner=%08X kind=%u supported=%u distance_cm=%.5f tolerance_cm=%.5f",owner,unsigned(kind),unsigned(supported),distance,tolerance);
        if(supported)return true;
    }
    return false;
}
PPC_FUNC(sub_821FE8B8) {
    const uint32_t output=uint32_t(ctx.r[3]),candidate=uint32_t(ctx.r[6]);
    __imp__sub_821FE8B8(ctx,base);
    const uint32_t raw=walk_raw.load(std::memory_order_acquire);
    if(raw&&candidate==raw+16&&Range(output,1))kernel::W8(output,0);
}

bool TraceThrownCorpse(PPCContext& ctx,uint32_t ignored_object,const float from[3],
    const float to[3],float max_fraction,CorpseSegmentHit& hit,CorpseSegmentTrace* trace) {
    if(trace)*trace={};
    const auto reject=[&](const char* reason){if(trace)trace->reason=reason;return false;};
    if(!condemned2::RagdollChangesEnabled())return reject("ragdoll changes disabled");
    if(!from||!to||!std::isfinite(max_fraction)||max_fraction<=0||max_fraction>1)return reject("invalid segment bound");
    const Vec start{from[0],from[1],from[2]},end{to[0],to[1],to[2]},delta=end-start;
    const float length2=Dot(delta,delta);
    if(!Finite(start)||!Finite(end)||!std::isfinite(length2)||length2<=1.e-8f)return reject("invalid segment");
    // Share the existing body/owner lifetime barrier, without changing grab,
    // proxy, activation, collision flags, or native impulse policy.
    std::lock_guard physics_lock(physics_mutex);
    Native n(ctx);if(!n)return reject("native scratch unavailable");
    const uint32_t client_world=World(),world=ServerWorld();
    if(trace){trace->client_world=client_world;trace->world=world;trace->nearest=max_fraction;}
    if(!client_world||!world||!Range(world,0x88))return reject("world unavailable");
    const uint32_t critical=kernel::R32(world+0x84);
    if(trace)trace->critical=critical;
    if(critical)return reject("world critical operations");
    std::array<Character,256> list;{std::lock_guard lock(state_mutex);list=characters;}
    struct Retained {
        Native& n;uint32_t body=0;
        ~Retained(){if(body)n.Call(0x82206F88,{kServerPhysics,body});}
    } selected{n};
    Grab candidate;candidate.physics=kServerPhysics;candidate.client_world=client_world;candidate.world=world;
    Vec point,normal;float nearest=max_fraction;
    for(const auto c:list) {
        if(trace&&c.fx)++trace->registered;
        if(!c.fx||(ignored_object&&(c.object==ignored_object||Hitbox(c)==ignored_object)))continue;
        if(trace)trace->client=c.object;
        const uint32_t object=ServerObject(c);
        if(trace)trace->object=object;
        if(!object||object==ignored_object)continue;
        if(trace)++trace->eligible;
        const uint32_t count=kernel::R32(kernel::R32(object+236)+8),array=kernel::R32(object+312);
        bool valid=true;
        for(uint32_t i=0;i<count;++i) {
            const uint32_t body=kernel::R32(array+i*4);
            if(trace)trace->body=body;
            if(!DynamicBody(body,object,world)||kernel::R16(body+2)!=i){valid=false;break;}
        }
        if(!valid){if(trace)++trace->invalid_models;continue;}
        for(uint32_t i=0;i<count;++i) {
            kernel::W32(n.data,0);
            const uint32_t status=n.Call(0x82209130,{kServerPhysics,object,i,n.data});
            Retained current{n,kernel::R32(n.data)};
            if(trace)trace->body=current.body;
            if(status||!current.body||ServerObject(c)!=object||
               current.body!=kernel::R32(array+i*4)||!DynamicBody(current.body,object,world))return reject("body lookup or lifetime changed");
            float fraction=nearest;Vec local,world_normal;
            if(trace)++trace->bodies;
            const int found=BodyRay(n,current.body,start,end,fraction,local,&world_normal);
            if(found<0)return reject("invalid native shape result");
            if(found) {
                if(trace){++trace->hits;trace->nearest=fraction;}
                std::swap(selected.body,current.body);
                candidate.character=c;candidate.object=object;candidate.body=selected.body;candidate.body_index=i;
                nearest=fraction;point=start+delta*fraction;normal=world_normal;
            }
        }
    }
    if(!selected.body)return reject("no nearer corpse shape");
    if(!GrabValid(candidate)||!Finite(point))return reject("selected body no longer valid");
    const uint32_t final_critical=kernel::R32(world+0x84);
    if(trace)trace->critical=final_critical;
    if(final_critical)return reject("world became critical");
    hit={candidate.object,nearest,{point.x,point.y,point.z},{normal.x,normal.y,normal.z},candidate.character.object,selected.body};
    if(trace)trace->reason="accepted";
    return true;
}
PPC_FUNC(sub_822EB468) {
    const uint32_t fx=uint32_t(ctx.r[3]);
    __imp__sub_822EB468(ctx,base);
    if(uint8_t(ctx.r[3])){Observe(fx);UpdateProxy(ctx,fx);}
    else {Forget(fx);std::lock_guard physics_lock(physics_mutex);Native n(ctx);if(n)RestoreProxy(n,fx);else DiscardProxy(fx);}
}
PPC_FUNC(sub_822E9080) {
    Forget(uint32_t(ctx.r[3]));
    // Stop future callbacks and wait for any current callback before owner free.
    {std::lock_guard physics_lock(physics_mutex);Native n(ctx);if(n)RestoreProxy(n,uint32_t(ctx.r[3]));else DiscardProxy(uint32_t(ctx.r[3]));}
    __imp__sub_822E9080(ctx,base);
}
PPC_FUNC(sub_822E3F38) {
    Forget(uint32_t(ctx.r[3]));
    {std::lock_guard physics_lock(physics_mutex);Native n(ctx);if(n)RestoreProxy(n,uint32_t(ctx.r[3]));else DiscardProxy(uint32_t(ctx.r[3]));}
    __imp__sub_822E3F38(ctx,base);
}
PPC_FUNC(sub_821A6D48) {
    {std::lock_guard lock(state_mutex);if(grab.body&&grab.physics==kServerPhysics&&grab.object==uint32_t(ctx.r[4]))stop=true;}
    {std::lock_guard physics_lock(physics_mutex);
        Native n(ctx);
        {std::array<uint32_t,256> owners{};unsigned count=0;
            {std::lock_guard lock(state_mutex);for(const auto& p:proxies)if(p.character.fx&&p.object==uint32_t(ctx.r[4]))owners[count++]=p.character.fx;}
            for(unsigned i=0;i<count;++i){if(n)RestoreProxy(n,owners[i]);else DiscardProxy(owners[i]);}
        }
    }
    __imp__sub_821A6D48(ctx,base);
}
