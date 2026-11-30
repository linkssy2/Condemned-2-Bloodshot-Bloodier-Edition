// Isolated production logic/native ABI fixture. No game process or save writes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <limits>
#include <stdexcept>
#include <vector>
#include "xdk/hle.h"
#include "cpu/dispatch.h"
#include "app/app.h"
#include "../src/common/graphics_settings.cpp"
namespace app { std::recursive_mutex& UiLock(){static std::recursive_mutex mutex;return mutex;} }
namespace kernel {uint8_t* g_base=nullptr;}
namespace logx {void Write(Level,const char*,...) {}}
namespace fixture {
std::atomic<unsigned> checks{0};
unsigned impulses=0,actions=0,releases=0,queries=0,refreshes=0,activations=0,unpins=0,client_mode_calls=0,restored_modes=0;
unsigned wakes=0;
unsigned committed_queries=0;
bool active=true,held=false,fail_action=false,fail_callback=false,malformed_ray=false,update_result=true,fail_impulse=false,fail_count=false,fail_lookup=false;
bool simulation_allowed=true,fail_activation=false,fail_unpin=false,replace_activated_body=false;
bool fail_client_mode=false,revive_restored=false,fail_restore_mode=false;
bool proxy_obstruction=false;
bool throwing=false;
float server_pose_offset=0;
std::array<float,3> ray_normal{0,0,-1};
std::array<float,4> body_rotation{0,0,0,1};
float wall=1,force_x=0,force_y=0,force_z=0;
std::array<float,3> bounds_center{0,0,100};
bool fail_bounds=false;
unsigned proxy_updates=0;
constexpr uint32_t player=0x20000,camera=0x22000,fx=0x24000,object=0x26000,model=0x28000;
constexpr uint32_t bsp=0x30000,sim=0x31000,world=0x32000,client=0x33000,clienttable=0x34000;
constexpr uint32_t bodies[]={0x40000,0x41000},raws[]={0x42000,0x43000},shapes[]={0x44000,0x45000},rawshapes[]={0x46000,0x47000};
constexpr uint32_t shapetable=0x48000,rawtable=0x49000,action=0x4A000;
constexpr uint32_t fncamera=0x82100000,fnshape=0x82100004,fnray=0x82100008;
constexpr uint32_t manager=0x50000,move=0x51000,playerfx=0x52000;
constexpr uint32_t saved[]={0x53000,0x54000},bodyarray=0x55000;
constexpr uint32_t corpseproxy=0x56000,selfproxy=0x57000;
constexpr uint32_t island=0x58000;
constexpr uint32_t serverobject=0x59000,serversim=0x5A000,serverworld=0x5B000,servermanager=0x5C000,serverowner=0x5D000;
constexpr uint32_t serverbodies[]={0x5E000,0x5F000},serverraws[]={0x60000,0x61000};
constexpr uint32_t serverisland=0x62000,serverarray=0x63000,serverentries=0x70000;
constexpr uint32_t stack=0x18000;
std::vector<uint32_t> pages;
std::vector<PPCFunc*> thunks;
uint32_t callback=0,actionbody=0,actionphysics=0;
std::array<float,2> depth{100,150},mass{10,12};
std::array<float,7> camera_pose{0,0,0,0,0,0,1};
std::array<unsigned,4> refs{1,1,1,1};
uint32_t Body(unsigned i){return i<2?bodies[i]:serverbodies[i-2];}
std::atomic<bool> block_impulse{false},impulse_entered{false},allow_impulse{false},destroyed{false};
void Check(bool ok,const char* reason){const unsigned n=checks.fetch_add(1)+1;if(!ok){std::fprintf(stderr,"FAIL %u: %s\n",n,reason);std::exit(1);}}
bool Near(float a,float b){return std::abs(a-b)<0.0001f*std::max(1.f,std::abs(b));}
void F(uint32_t a,float f){kernel::W32(a,std::bit_cast<uint32_t>(f));}
void Commit(uint32_t page){
#ifdef _WIN32
    Check(VirtualAlloc(kernel::g_base+page,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated guest page");
#else
    Check(mprotect(kernel::g_base+page,4096,PROT_READ|PROT_WRITE)==0,"commit isolated guest page");
#endif
    pages.push_back(page);
}
}
namespace mem {bool IsCommitted(uint32_t a){++fixture::committed_queries;return std::find(fixture::pages.begin(),fixture::pages.end(),a&~4095u)!=fixture::pages.end();}}
namespace condemned2 {
bool InteractHeld(){return fixture::active&&fixture::held;}
bool InteractContextActive(bool refresh){if(refresh)++fixture::refreshes;return fixture::active;}
}
namespace dispatch {
uint32_t HostThunk(PPCFunc* fn){auto& t=fixture::thunks;auto it=std::find(t.begin(),t.end(),fn);if(it==t.end()){t.push_back(fn);return 0xF0000000+uint32_t(t.size()-1)*4;}return 0xF0000000+uint32_t(it-t.begin())*4;}
}
#include "../src/game/corpse_grab_hooks.cpp"

namespace fixture {void Reset();void End();void ServerPair();PPCContext Context();void TickSafe(double);}
#include "test_corpse_walk.inc"
#include "test_weapon_contact.inc"

namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* a,size_t count) {
    using namespace fixture;
    Check(ctx.r[1]==stack-0x400,"native calls use private frame with callee headroom");
    ctx.r[31]=0xDEADBEEF; // Production must isolate native callee register clobbers.
    uint64_t walk_result=0;if(fixture::WeaponNativeCall(ctx,fn,a,count,walk_result)||fixture::WalkNativeCall(ctx,fn,a,count,walk_result))return walk_result;
    auto bodyindex=[&](uint32_t b){for(unsigned i=0;i<2;++i){if(b==bodies[i])return i;if(b==serverbodies[i])return i+2;}Check(false,"known retained body");return 0u;};
    if(fn==fncamera){Check(count==3&&a[0]==client&&a[1]==0x12345678,"exact camera GetObjectTransform ABI");for(unsigned i=0;i<camera_pose.size();++i)F(a[2]+i*4,camera_pose[i]);return 0;}
    if(fn==0x822090F8){Check(count==3&&a[0]==kPhysics&&a[1]==object,"native body count ABI");W32(a[2],2);return fail_count?60:0;}
    if(fn==0x82209130){Check(count==4&&a[2]<2,"native indexed body ABI");if(fail_lookup)return 60;unsigned i=a[2]+(a[1]==serverobject?2:0);Check(a[0]==(i>=2?kServerPhysics:kPhysics),"body lookup uses matching native physics interface");++refs[i];W32(Body(i)+12,refs[i]);W32(a[3],Body(i));return 0;}
    if(fn==0x82206F88){unsigned i=bodyindex(a[1]);Check(refs[i]>1,"no body reference underflow");W32(Body(i)+12,--refs[i]);++releases;return 0;}
    if(fn==0x821AC110){Check(count==1&&a[0]==object,"native simulation authority predicate ABI");return simulation_allowed&&((R16(object+18)==UINT16_MAX||!(R16(object+70)&0x400))||(R16(object+68)&0x40));}
    if(fn==0x826F2B50){Check(count==3&&a[0]==object&&a[1]==0x82014B40&&a[2]==1,"original full client ragdoll API and token");++client_mode_calls;if(fail_client_mode)return 0;W16(object+68,R16(object+68)|0x40);return 2;}
    if(fn==0x822024B0){Check(count==5&&a[1]==object&&a[2]==1&&a[3]==0&&a[4]==0x40,"restore only our native client-physics flag");++restored_modes;if(fail_restore_mode)return 60;W16(object+68,R16(object+68)&~0x40);W8(object+328,0);return 0;}
    if(fn==0x821AD2D0){Check(count==1&&a[0]==object,"native whole-model activation ABI");++activations;if(fail_activation)return 0;W8(object+328,1);for(unsigned i=0;i<2;++i)if(R8(bodies[i]+1)&16){W8(bodies[i]+1,0);W8(raws[i]+0xD8,R8(saved[i]+8));W32(raws[i]+0x19C,R32(saved[i]+0xCC));W32(raws[i]+0x1E8,0);}if(replace_activated_body)W32(bodyarray,bodies[1]);return 0;}
    if(fn==0x82206FD0){Check(count==3&&a[0]==kPhysics&&a[2]==0,"native unpin preserves original dynamic motion ABI");unsigned i=bodyindex(a[1]);++unpins;if(fail_unpin)return 60;W8(bodies[i]+1,0);W8(raws[i]+0xD8,R8(saved[i]+8));W32(raws[i]+0x19C,R32(saved[i]+0xCC));W32(raws[i]+0x1E8,0);return 0;}
    if(fn==0x82209D30){unsigned i=bodyindex(a[1]);std::memset(HostPtr(a[2]),0,28);F(a[2]+8,depth[i%2]+(i>=2?server_pose_offset:0));for(unsigned j=0;j<4;++j)F(a[2]+12+j*4,body_rotation[j]);return 0;}
    if(fn==fnshape){for(unsigned i=0;i<2;++i)if(a[0]==shapes[i])return rawshapes[i];Check(false,"shape wrapper ownership");}
    if(fn==fnray) {
        Check(count==4&&a[1]>=rawshapes[0]&&a[1]<=rawshapes[1],"hkBool hidden result + raw shape + input + output ABI");
        const uint32_t input=a[2],out=a[3];Check(input%16==0&&out%16==0,"native ray buffers aligned");
        Check(R32(out+64)==0&&R32(out+32)==UINT32_MAX&&R32(out+60)==UINT32_MAX,"native output key stack initialized");
        const float start=Float(input+8),end=Float(input+24),hit=(-.15f-start)/(end-start);
        const Vec delta=Vector(input+16)-Vector(input);if(!throwing)Check(Near(Dot(delta,delta),2.5f*2.5f),"shape ray converted from250cm to2.5m");
        const bool yes=hit>=0&&hit<Float(out+16);W8(a[0],yes);
        if(yes){F(out+16,malformed_ray?std::numeric_limits<float>::quiet_NaN():hit);for(unsigned j=0;j<3;++j)F(out+j*4,ray_normal[j]);}
        return a[0];
    }
    if(fn==0x82206E20){unsigned i=a[1]==shapes[0]?0:1;F(a[2],mass[i]);return 0;}
    if(fn==0x821B5850) {
        ++queries;Check(count==3&&a[0]==bsp&&R32(a[1]+24)==7,"original world and solid-object obstruction query");
        const uint32_t filter=R32(a[1]+28);Check(filter>=0xF0000000,"SDK host thunk used for filter");
        PPCContext q{};q.r[3]=object;thunks[(filter-0xF0000000)/4](q,g_base);Check(q.r[3]==0,"body-resolved corpse excluded from bounding-box blockers");
        q.r[3]=0xDEAD0000;thunks[(filter-0xF0000000)/4](q,g_base);Check(q.r[3]==1,"world/living actor/prop remains obstruction");
        q.r[3]=selfproxy;thunks[(filter-0xF0000000)/4](q,g_base);Check(q.r[3]==0,"native player's own validated hitbox is excluded");
        if(proxy_obstruction){q.r[3]=corpseproxy;thunks[(filter-0xF0000000)/4](q,g_base);if(q.r[3]){std::memset(HostPtr(a[2]),0,44);F(a[2]+8,20);W32(a[2]+28,corpseproxy);return 1;}}
        if(wall==1)return 0;
        std::memset(HostPtr(a[2]),0,44);F(a[2]+8,250*wall);return 1;
    }
    if(fn==0x82207E28){Check(count==2,"native CreateAction ABI");if(fail_action)return 0;actionbody=a[1];actionphysics=a[0];unsigned i=bodyindex(actionbody);Check(a[0]==(i>=2?kServerPhysics:kPhysics),"action attaches to selected body native world");W32(Body(i)+12,++refs[i]);++actions;return action;}
    if(fn==0x82207F10){Check(count==4&&a[1]==action&&a[3]==0,"native action callback ABI");if(fail_callback)return 60;callback=a[2];return 0;}
    if(fn==0x82207EC8){Check(a[1]==action&&actions==1,"release exactly owned native action");unsigned i=bodyindex(actionbody);W32(Body(i)+12,--refs[i]);--actions;callback=0;return 0;}
    if(fn==0x8258F1E8){Check(count==1&&a[0]==R32(actionbody+16)&&callback,"native wake uses retained selected raw body after callback registration");Check(R32(a[0]+8)==grab.world&&!R32(grab.world+0x84),"native wake runs only in current noncritical world");Check(R8(a[0]+0xD8)==2||R8(a[0]+0xD8)==4,"wake never changes pinned or fixed motion");W8(R32(a[0]+0xB8)+0x28,0x10);++wakes;return 0;}
    if(fn==0x82208D80||fn==0x82208DE0){std::memset(HostPtr(a[2]),0,12);return 0;}
    if(fn==0x82208C90){unsigned i=bodyindex(a[1]);std::memset(HostPtr(a[2]),0,12);F(a[2]+8,depth[i%2]);return 0;}
    if(fn==0x822073E0){Check(count==4&&a[0]==actionphysics&&a[1]==actionbody,"native impulse body/point/vector ABI");if(fail_impulse)return 60;force_x=Float(a[3]);force_y=Float(a[3]+4);force_z=Float(a[3]+8);Check(std::isfinite(force_x)&&std::isfinite(force_y)&&std::isfinite(force_z),"only finite native impulse");if(block_impulse){impulse_entered=true;impulse_entered.notify_all();allow_impulse.wait(false);}++impulses;return 0;}
    if(fn==0x821ACDD0){Check(count==4&&a[0]==serverobject&&a[1]==1&&a[3]==1,"native authored bounds-node world pose queried on authoritative model");if(fail_bounds)return 0;for(unsigned i=0;i<3;++i)F(a[2]+i*4,bounds_center[i]);return 1;}
    if(fn==0x823978B8){Check(count==2&&a[0]==fx+2844,"native hitbox offset setter exact helper and vector ABI");for(unsigned i=0;i<3;++i)W32(a[0]+32+i*4,R32(a[1]+i*4));return 0;}
    if(fn==0x82397B70){Check(count==1&&a[0]==fx+2844,"original hitbox update preserves native dimensions and flags");Pose p;Check(ObjectPose(object,p),"native hitbox owner pose valid");Put(corpseproxy+20,p.position+Rotate(p,Vector(fx+2876)));++proxy_updates;return 0;}
    std::fprintf(stderr,"Unexpected native call %08X\n",fn);Check(false,"no guessed native calls");return 60;
}
}
PPC_EXTERN_FUNC(__imp__sub_822EB468){ctx.r[3]=fixture::update_result;}
PPC_EXTERN_FUNC(__imp__sub_821A6D48){fixture::destroyed=true;ctx.r[3]=0;}
PPC_EXTERN_FUNC(__imp__sub_822E9080){fixture::destroyed=true;ctx.r[3]=0;}
PPC_EXTERN_FUNC(__imp__sub_822E3F38){fixture::revive_restored=(kernel::R16(fixture::object+68)&0x40)==0;kernel::W8(fixture::fx+70,0);ctx.r[3]=0;}
PPC_EXTERN_FUNC(__imp__sub_821FE740){kernel::W8(uint32_t(ctx.r[3]),fixture::native_pair_result);ctx.r[11]=0x12345678;}
PPC_EXTERN_FUNC(__imp__sub_821FE8B8){kernel::W8(uint32_t(ctx.r[3]),fixture::native_pair_result);ctx.r[11]=0x12345678;}

namespace fixture {
PPCContext Context(){PPCContext c{};c.r[1]=stack;for(unsigned i=2;i<32;++i)c.r[i]=0x98760000+i;c.lr=0x11111111;c.ctr=0x22222222;return c;}
void TickSafe(double now){auto c=Context(),before=c;Tick(c,now);Check(std::memcmp(&c,&before,sizeof(c))==0,"frame tick preserves complete guest CPU context");}
void Reset() {
    Check(actions==0,"previous test released native action");
    condemned2::SetRagdollChangesEnabled(true);settings_revision=condemned2::RagdollChangesRevision();
    for(auto p:pages)std::memset(kernel::g_base+p,0,4096);
    characters={};proxies={};grab={};stop=false;held_before=false;latched=false;hold_started=0;last_world=world;
    active=true;held=false;fail_action=fail_callback=malformed_ray=fail_impulse=fail_count=fail_lookup=false;update_result=true;wall=1;
    simulation_allowed=true;fail_activation=fail_unpin=replace_activated_body=false;
    depth={100,150};mass={10,12};refs={1,1,1,1};impulses=queries=refreshes=activations=unpins=client_mode_calls=restored_modes=0;callback=actionbody=actionphysics=0;
    camera_pose={0,0,0,0,0,0,1};
    throwing=false;server_pose_offset=0;ray_normal={0,0,-1};body_rotation={0,0,0,1};
    fail_client_mode=revive_restored=proxy_obstruction=fail_restore_mode=false;
    wakes=0;
    bounds_center={0,0,100};fail_bounds=false;proxy_updates=0;
    block_impulse=false;impulse_entered=false;allow_impulse=false;destroyed=false;
    kernel::W32(0x8292787C,bsp);kernel::W32(bsp,0x820058A8);kernel::W32(bsp+452,sim);kernel::W32(sim+32,world);
    kernel::W32(0x829343AC,manager);kernel::W32(manager+604,player);kernel::W32(0x82936328,2);
    kernel::W32(0x829644FC,client);
    kernel::W32(player+208,camera);kernel::W32(player+320,1);kernel::W32(player+308,playerfx);kernel::W32(player+216,move);
    kernel::W32(playerfx+36,0xABCD0001);kernel::W32(move+320,0xABCD0002);
    kernel::W32(playerfx+2856,selfproxy);kernel::W32(playerfx+2872,0xABCD0001);
    kernel::W32(camera+4,player);kernel::W32(camera+188,0x12345678);kernel::W32(0x82932814,client);kernel::W32(client,clienttable);kernel::W32(clienttable+84,fncamera);
    kernel::W32(fx,kCharacterTable);kernel::W32(fx+4,client);kernel::W32(fx+36,object);kernel::W8(fx+70,1);
    kernel::W32(fx+2856,corpseproxy);kernel::W32(fx+2872,object);
    kernel::W8(object+16,1);kernel::W32(object+236,model);kernel::W32(object+308,sim);kernel::W32(model+8,2);
    F(object+44,1);kernel::W32(model+32,10);kernel::W16(model+86,1);
    kernel::W32(object+304,model);kernel::W32(object+312,bodyarray);kernel::W32(object+332,UINT32_MAX);kernel::W16(object+68,0x20);kernel::W8(object+328,1);
    for(unsigned i=0;i<2;++i){kernel::W32(bodies[i]+4,shapes[i]);kernel::W32(bodies[i]+8,object);kernel::W32(bodies[i]+12,1);kernel::W32(bodies[i]+16,raws[i]);kernel::W32(raws[i]+8,world);kernel::W8(raws[i]+0xD8,2);F(raws[i]+0x19C,.1f);kernel::W32(shapes[i],shapetable);kernel::W32(rawshapes[i],rawtable);}
    for(unsigned i=0;i<2;++i){kernel::W32(bodyarray+i*4,bodies[i]);kernel::W16(bodies[i]+2,i);}
    for(auto raw:raws)kernel::W32(raw+0xB8,island);
    kernel::W8(island+0x28,0x10);
    kernel::W32(shapetable+20,fnshape);kernel::W32(rawtable+32,fnray);Observe(fx);
}
void Arm(){const double t=Now();TickSafe(t-.8);held=true;TickSafe(t-.7);TickSafe(t);}
void End(){active=false;TickSafe(Now());Check(!grab.body&&!actions&&refs==std::array<unsigned,4>{1,1,1,1},"all retained body/action refs balanced");}
void Freeze(){kernel::W8(object+328,0);for(unsigned i=0;i<2;++i){kernel::W8(bodies[i]+1,16);kernel::W8(raws[i]+0xD8,6);F(raws[i]+0x19C,0);kernel::W32(raws[i]+0x1E8,saved[i]);kernel::W8(saved[i]+8,4);F(saved[i]+0xCC,1.f/mass[i]);}}
void Mirror(){Freeze();kernel::W16(object+18,0x0BB6);kernel::W16(object+70,0x0420);}
void ServerPair(){
    Mirror();
    kernel::W32(0x8292BB70,servermanager);kernel::W32(servermanager+1784,serverentries);kernel::W32(servermanager+1788,serverentries+0xBB7*8);
    kernel::W32(serverentries+0xBB6*8,1);kernel::W32(serverentries+0xBB6*8+4,serverobject);
    kernel::W32(0x82930764,serverowner);kernel::W32(serverowner,0x82009230);kernel::W32(serverowner+448,serversim);kernel::W32(serversim+32,serverworld);
    kernel::W32(serverobject,0x820054D0);kernel::W8(serverobject+16,1);kernel::W16(serverobject+18,0xBB6);
    kernel::W16(serverobject+68,0x20);kernel::W16(serverobject+70,0x804);kernel::W32(serverobject+236,model);
    kernel::W32(serverobject+304,model);kernel::W32(serverobject+308,serversim);kernel::W32(serverobject+312,serverarray);kernel::W8(serverobject+328,1);kernel::W32(serverobject+332,UINT32_MAX);kernel::W16(serverobject+342,1);
    for(unsigned i=0;i<2;++i){kernel::W16(serverbodies[i]+2,i);kernel::W32(serverbodies[i]+4,shapes[i]);kernel::W32(serverbodies[i]+8,serverobject);kernel::W32(serverbodies[i]+12,1);kernel::W32(serverbodies[i]+16,serverraws[i]);kernel::W32(serverraws[i]+8,serverworld);kernel::W8(serverraws[i]+0xD8,4);F(serverraws[i]+0x19C,.1f);kernel::W32(serverraws[i]+0xB8,serverisland);kernel::W32(serverarray+i*4,serverbodies[i]);}
    kernel::W8(serverisland+0x28,0x10);
}
void Revive(){auto c=Context();c.r[3]=fx;auto expected=c;expected.r[3]=0;sub_822E3F38(c,nullptr);Check(std::memcmp(&c,&expected,sizeof(c))==0,"role restore preserves all registers before original native revival");}
void Step(float dt){auto c=Context(),before=c;c.r[3]=grab.body;c.f[1]=dt;before=c;unsigned prior=refreshes;PhysicsStep(c,nullptr);Check(refreshes==prior,"physics callback performs no native tutorial refresh");Check(std::memcmp(&c,&before,sizeof(c))==0,"physics callback preserves complete caller context");}
void ScheduledStep(){if(callback&&(kernel::R8(island+0x28)&0x30))Step(1.f/60);}
void ExactImage(){
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"own TU image exists");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x822158EC,0x80A30024},{0x822158F0,0xC0240008},{0x822158F4,0x8063001C},
        {0x8220740C,0x7CC43378},{0x82207410,0x4BFE0781},{0x821E7C3C,0x816B004C},
        {0x825D1138,0xD0060010},{0x825D1160,0x81660040},{0x825D1188,0x99430000},
        {0x821E8AFC,0x816B0014},{0x821E8B18,0x816A0010},{0x821B58D0,0x806301C4},
        {0x821E7F00,0xD1A40004},{0x821E7F20,0xD164000C},{0x82208C7C,0x38600000},
        {0x825A6BE0,0x396300C0},{0x825A6BF8,0x11A36A8C},{0x82207414,0x38600000},
        {0x8200B140,0x82594B40},{0x82594B50,0x4BFF4AF0},{0x8258975C,0x937D0008},
        {0x82215810,0x917E000C},{0x82594C2C,0x4BFFB8FD},{0x82215930,0x4BFD42A9},
        {0x8259BF74,0x816B0018},{0x825885E8,0x4BFFC201},
        {0x82209D38,0x9421FFA0},{0x82207E30,0x9421FF90},
        {0x8258F1F8,0x806B0008},{0x8258F204,0x81430084},{0x8258F238,0x4BFFFE19},
        {0x8258F068,0x809F00B8},{0x8258F07C,0x89640028},{0x8258F0B0,0x4800FD19},
        {0x8259EDF8,0x714A00CF},{0x8259EDFC,0x614A0010},{0x8259EE00,0x995F0028},
        {0x822158C4,0x48373B8D},{0x825A40FC,0x93BE000C},{0x82215798,0x908B0020},
        {0x8238CDE4,0x386BB1F0},{0x8238CDEC,0xC02BF3B8},{0x8201F3B8,0xC4FA0000},
        {0x8238FA5C,0xC01F0174},{0x8238FA64,0xD3A100A0},{0x8238FA68,0xD00100A4},
        {0x8238FA6C,0xD3A100A8},{0x8209C238,0x00000000},
        {0x821AD2E8,0xA15F0044},{0x821AD370,0x4BFFEDA1},{0x821AD3A0,0x4804D079},
        {0x821FA444,0x897C0018},{0x821FA454,0x817C001C},{0x821FA4DC,0x4BFEE15D},
        {0x821FA52C,0x4BFFFE3D},{0x821FA534,0x997C0018},{0x821FA3F0,0x483909B9},
        {0x82207000,0x4BFE1639},{0x825913E0,0x81230084},{0x826EDD3C,0x816B0078},
        {0x826F2C54,0x396B0020},{0x826F2D28,0x80E10064},{0x826F2D2C,0x80C10064},
        {0x826F2D30,0x38A00001},{0x826F2D60,0x38A0FFFF},{0x826F2D90,0x39600002},
        {0x821F5A04,0xA17C0044},{0x821F5A14,0x57FF07F8},{0x822E3FE4,0x9B9F0046},
        {0x82202524,0x7C6B3878},{0x82202528,0x7CC93838},{0x82202530,0x7D654B78},
        {0x8231B464,0x81230B28},{0x823DA798,0x83EB0B28},{0x82397A1C,0x809F001C},
        {0x82397A90,0x39600010},{0x82397918,0x809F000C},{0x82397958,0x4BE0D999},
        {0x821EE6D8,0x814B06F8},{0x821EE6E4,0x812B06FC},{0x821EE6FC,0x546A1838},
        {0x821EE704,0x814B0000},{0x821EE710,0x806B0004},{0x828E42C0,0x8200AD80},
        {0x8200AEEC,0x822114C8},{0x822114CC,0x806B0764},{0x821F8278,0x806301C0},
        {0x82207E64,0x816B016C},{0x822158C0,0x807D0020},{0x821F5B7C,0xA17A0002},
        {0x821F5BBC,0x7FC3F378},{0x8219D6A8,0x7FC3F378},{0x8219D6E4,0x4804BD45},
        {0x821E9668,0x4BFFE8D1},{0x821E9684,0x816B0030},{0x821A6D54,0x7C9F2378},
        {0x821AD91C,0xA08A0056},{0x821AD934,0x4BFFF49D},{0x821AD960,0x419A0074},
        {0x821ACDF0,0x816B0020},{0x821ACE38,0xA17E0156},{0x821AD024,0x38600001},
        {0x823978BC,0xD0030020},{0x823978C4,0xD0030024},{0x823978CC,0xD0030028}};
    for(auto [at,word]:words){uint8_t b[4];image.seekg(8ull+at-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image)&&ppc_ld32(b)==word,"exact TU native ABI word");}
    char token[10]{};image.seekg(8ull+0x82014B40-0x82000000);image.read(token,10);Check(std::strcmp(token,"RigidBody")==0,"exact native full-ragdoll token");
}
void StackHeadroom(){
    // Exact counterexample: the old guard accepts this stack but places the
    // native callee at13000, whose LR save/prologue touches uncommitted12xxx.
    auto ctx=Context();ctx.r[1]=0x17050;const auto before=ctx;
    Native native(ctx);Check(bool(native),"near-bottom stack with sufficient complete range accepted");
    const uint32_t call_sp=native.frame-0x50; // Exact kernel::CallGuest link area.
    Check(Range(call_sp-112,112),"native CreateAction112-byte prologue fits validated stack");
    Check(Range(call_sp-96,96),"native transform96-byte prologue fits validated stack");
    Check(call_sp-(0x17050-0x4050)>=0x3BF0,"nested callees retain bounded validated headroom");
    Check(native.data%16==0&&native.data+0x110<uint32_t(ctx.r[1]),"ray/output scratch stays below original frame");
    kernel::W32(call_sp-8,0x12345678);kernel::W32(call_sp-96,call_sp);kernel::W32(call_sp-112,call_sp);
    Check(kernel::R32(call_sp-8)==0x12345678,"real native LR-save address is writable");
    Check(std::memcmp(&ctx,&before,sizeof(ctx))==0,"scratch setup preserves original PPC context");
    ctx.r[1]=0x17000;Native insufficient(ctx);Check(!insufficient,"missing lower stack page rejects native calls");
    ctx.r[1]=0x4000;Native underflow(ctx);Check(!underflow,"stack subtraction cannot underflow");
}
void ThrownSweeps(){
    const float from[]{0,0,0},to[]{0,0,250};
    auto setup=[](){Reset();ServerPair();throwing=true;kernel::W32(object+60,0x19);kernel::W32(serverobject+60,0xC50019);kernel::W32(corpseproxy+60,0x10);};
    auto trace=[&](float cap=1.f,uint32_t ignore=0){auto c=Context(),before=c;CorpseSegmentHit out;const bool found=TraceThrownCorpse(c,ignore,from,to,cap,out);Check(std::memcmp(&c,&before,sizeof(c))==0,"thrown body supplement preserves every guest register");Check(refs==std::array<unsigned,4>{1,1,1,1},"thrown body ray balances every native body retain");Check(!actions&&!impulses&&!activations&&!unpins&&!wakes&&!client_mode_calls,"thrown supplement only supplies collision; native contact owns reaction");return std::pair{found,out};};
    setup();
    Check(!(kernel::R32(object+60)&0x20)&&!(kernel::R32(serverobject+60)&0x20)&&!(kernel::R32(corpseproxy+60)&0x20),"before regression: native thrown SOLID filter rejects observed corpse and proxy flags");
    const auto [found,hit]=trace();
    Check(found&&hit.object==serverobject&&hit.client==object&&hit.body==serverbodies[0],"thrown supplement chooses authoritative dynamic limb, never pinned client or proxy");
    Check(Near(hit.fraction,.34f)&&Near(hit.point[2],85)&&Near(hit.normal[2],-1)&&Near(hit.normal[0],0),"native limb hit yields exact segment fraction, point and surface normal");
    Check(kernel::R32(object+60)==0x19&&kernel::R32(serverobject+60)==0xC50019&&kernel::R32(corpseproxy+60)==0x10,"thrown admission never adds global SOLID flags");End();
    for(uint32_t excluded:{object,serverobject,corpseproxy}){setup();Check(!trace(1,excluded).first,"native owner exclusion includes model, authoritative counterpart and proxy");End();}
    for(float obstruction:{.2f,.34f}){setup();Check(!trace(obstruction).first,"closer or equal native wall/living hit remains authoritative");End();}
    setup();Check(trace(.8f).first,"corpse closer than original native obstruction is admitted");End();
    setup();depth={180,100};auto nearest=trace();Check(nearest.first&&nearest.second.body==serverbodies[1]&&Near(nearest.second.point[2],85),"nearest current limb wins independently of body enumeration order");End();
    setup();server_pose_offset=200;F(object+28,-500);F(serverobject+28,-500);F(corpseproxy+28,-500);auto c=Context();CorpseSegmentHit moved;const float distant_end[]{0,0,500};Check(TraceThrownCorpse(c,0,from,distant_end,1,moved)&&Near(moved.point[2],285),"after drag/drop uses current server body transform despite stale model/proxy broadphase root");Check(Near(Float(serverobject+28),-500),"sweep never moves native model or proxy roots");End();
    setup();body_rotation={0,std::sqrt(.5f),0,std::sqrt(.5f)};const float left[]{-200,0,100},right[]{200,0,100};c=Context();CorpseSegmentHit rotated;Check(TraceThrownCorpse(c,0,left,right,1,rotated)&&Near(rotated.normal[0],-1)&&std::abs(rotated.normal[2])<.0001f,"native shape normal rotates from limb space to world space");End();
    for(unsigned offset:{40u,69u,176u}){setup();kernel::W8(fx+offset,1);Check(!trace().first,"removed/player/local-player never receives added thrown collision");End();}
    setup();kernel::W8(fx+70,0);Check(!trace().first,"living or revived actor stays on original thrown path");End();
    setup();kernel::W32(fx+3912,bodies[0]);Check(!trace().first,"scripted limb controller retains collision policy");End();
    setup();kernel::W32(serverobject+332,1);Check(!trace().first,"partial server weightset never gains thrown collision");End();
    setup();kernel::W8(serverbodies[1]+1,16);Check(!trace().first,"partially pinned articulation is not altered or admitted");End();
    setup();kernel::W32(serverworld+0x84,1);Check(!trace().first,"native critical operations defer supplemental body queries");End();
    setup();kernel::W32(serversim+32,world);Check(!trace().first,"client and server world identity cannot be mixed");End();
    setup();kernel::W32(serverraws[0]+8,serverworld+4);Check(!trace().first,"foreign-world body cannot be hit through stale ownership");End();
    setup();kernel::W32(serverentries+0xBB6*8+4,object);Check(!trace().first,"invalid server map never falls back to pinned client body");End();
    setup();kernel::W16(serverbodies[0]+2,1);Check(!trace().first,"mismatched authoritative body index fails closed");End();
    setup();fail_lookup=true;Check(!trace().first,"native retained-body lookup failure preserves original sweep");End();
    setup();malformed_ray=true;Check(!trace().first,"malformed native hit never replaces original sweep");End();
    for(auto bad:std::array<std::array<float,3>,4>{{{0,0,0},{0,0,2},{0,0,std::numeric_limits<float>::infinity()},{0,0,std::numeric_limits<float>::quiet_NaN()}}}){setup();ray_normal=bad;Check(!trace().first,"invalid native shape normal fails closed");End();}
    for(float cap:{0.f,-1.f,1.1f,std::numeric_limits<float>::quiet_NaN()}){setup();Check(!trace(cap).first,"invalid original hit bounds preserve native result");End();}
    setup();c=Context();CorpseSegmentHit unchanged{0x12345678,.7f,{1,2,3},{4,5,6},7,8};const auto before=unchanged;Check(!TraceThrownCorpse(c,0,from,from,1,unchanged)&&std::memcmp(&unchanged,&before,sizeof(before))==0,"zero-length query leaves caller output untouched");c.r[1]=0x4000;Check(!TraceThrownCorpse(c,0,from,to,1,unchanged)&&std::memcmp(&unchanged,&before,sizeof(before))==0,"invalid guest scratch stack leaves native hit untouched");End();
    setup();c=Context();const auto context_before=c;CorpseSegmentHit plain,observed;CorpseSegmentTrace details;
    committed_queries=0;Check(TraceThrownCorpse(c,0,from,to,1,plain),"plain query used for diagnostic invariance comparison");const auto plain_reads=committed_queries;
    std::vector<uint8_t> bytes;for(auto page:pages)bytes.insert(bytes.end(),kernel::g_base+page,kernel::g_base+page+4096);
    committed_queries=0;Check(TraceThrownCorpse(c,0,from,to,1,observed,&details),"diagnostic query keeps original accepted result");
    Check(committed_queries==plain_reads,"diagnostic helper adds no guest memory validation/read path");
    Check(std::memcmp(&plain,&observed,sizeof(plain))==0&&std::memcmp(&c,&context_before,sizeof(c))==0,"diagnostic output cannot change native hit or caller context");
    size_t at=0;for(auto page:pages){Check(std::memcmp(bytes.data()+at,kernel::g_base+page,4096)==0,"diagnostic helper preserves all committed guest memory");at+=4096;}
    Check(std::strcmp(details.reason,"accepted")==0&&details.registered==1&&details.eligible==1&&details.bodies==2&&details.hits==1&&Near(details.nearest,.34f),"accepted observation counts real native body tests and nearest contact");End();
    setup();kernel::W32(serverworld+0x84,1);c=Context();Check(!TraceThrownCorpse(c,0,from,to,1,observed,&details)&&std::strcmp(details.reason,"world critical operations")==0&&details.critical==1&&details.bodies==0,"busy-world first rejection recorded before any native shape call");End();
    setup();c=Context();Check(!TraceThrownCorpse(c,0,from,to,.2f,observed,&details)&&std::strcmp(details.reason,"no nearer corpse shape")==0&&details.registered==1&&details.eligible==1&&details.bodies==2&&details.hits==0,"shape miss distinguishes valid candidates from admission rejection");End();
    setup();kernel::W8(serverbodies[1]+1,16);c=Context();Check(!TraceThrownCorpse(c,0,from,to,1,observed,&details)&&details.invalid_models==1&&details.bodies==0,"pinned model rejection counted without changing native policy");End();
}
}
int main(){
    using namespace fixture;
#ifdef _WIN32
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,1ull<<32,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest address space");
#else
    kernel::g_base=static_cast<uint8_t*>(mmap(nullptr,1ull<<32,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));Check(kernel::g_base!=MAP_FAILED,"reserve isolated guest address space");
#endif
    for(uint32_t p=0x13000;p<=0x18000;p+=4096)Commit(p);
    for(uint32_t p=0x20000;p<=0x76000;p+=4096)Commit(p);
    for(uint32_t p:{0x8292B000u,0x82930000u,0x82927000u,0x82932000u,0x82934000u,0x82936000u,0x82964000u})Commit(p);
    ExactImage();
    Reset();Mirror();Arm();Check(!client_mode_calls,"network corpse never diverges into client-only simulation when its server counterpart is unavailable");End();
    Reset();ServerPair();Arm();Check(grab.body==serverbodies[0]&&grab.object==serverobject&&grab.world==serverworld&&actionphysics==kServerPhysics,"same-index authoritative server limb owns the spring action");Check(!client_mode_calls&&!unpins&&!activations&&kernel::R16(object+68)==0x20&&kernel::R8(bodies[0]+1)==16,"client mirror role, joints and frozen motion remain native-owned");Check(Near(grab.local_point.z,-15)&&Near(grab.distance,85),"client shape hit maps to identical server shape-local anchor");Step(1.f/60);Check(impulses==1,"server world callback applies the existing bounded spring");End();
    Reset();ServerPair();Arm();bounds_center={20,30,300};auto proxy_ctx=Context();UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2876),20)&&Near(Float(fx+2880),30)&&Near(Float(fx+2884),200),"native hitbox follows translated physics bounds at new location");Check(Near(Float(corpseproxy+28),200),"original native updater moves actual interaction proxy");for(unsigned i=0;i<120;++i)UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),200),"proxy movement does not accumulate each frame");End();bounds_center[2]=350;UpdateProxy(proxy_ctx,fx);Check(Near(Float(corpseproxy+28),250),"proxy keeps following settling corpse after release");Revive();Check(Near(Float(fx+2876),0)&&Near(Float(fx+2884),0),"revival restores authored hitbox offset before original behavior");
    Reset();ServerPair();F(fx+2876,7);F(fx+2880,8);F(fx+2884,9);const float half=std::sqrt(.5f);F(object+36,half);F(object+44,half);Arm();bounds_center={25,0,100};const auto proxy_before=proxy_ctx;UpdateProxy(proxy_ctx,fx);Check(std::memcmp(&proxy_ctx,&proxy_before,sizeof(proxy_ctx))==0,"proxy refresh preserves every guest register");Check(Near(Float(fx+2876),7)&&Near(Float(fx+2880),8)&&Near(Float(fx+2884),34),"world movement maps through inverse owner rotation, retaining authored offset");Check(Near(Float(corpseproxy+20),34)&&Near(Float(corpseproxy+28),-7),"native forward rotation places proxy at translated world location");End();Revive();Check(Near(Float(fx+2876),7)&&Near(Float(fx+2884),9),"original rotated authored offset restored exactly");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);F(fx+2884,225);UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),225),"fresh native offset already containing movement is not translated twice");bounds_center[2]=310;UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),235),"new authored offset rebases future movement only");End();Revive();Check(Near(Float(fx+2884),225),"latest native authored message is restored on revival");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);F(fx+2884,77);End();Revive();Check(Near(Float(fx+2884),77),"unconsumed newer native offset is never overwritten by cleanup");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);End();auto remove_ctx=Context();remove_ctx.r[4]=serverobject;sub_821A6D48(remove_ctx,nullptr);Check(Near(Float(fx+2884),0)&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"server removal restores and clears dropped corpse proxy before address reuse");bounds_center[2]=500;UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),0),"reused server address cannot move an old character proxy");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);kernel::W32(fx+3912,bodies[0]);UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),0),"native scripted limb takeover restores interaction baseline");End();
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);kernel::W32(serverobject+332,1);UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),0),"partial server weightset cannot retain proxy ownership");End();
    for(unsigned offset:{18u,68u,236u,304u,308u,312u,328u,332u}){Reset();ServerPair();kernel::W32(serverobject+offset,0);Arm();Check(!grab.body&&!actions&&!client_mode_calls,"invalid authoritative object metadata fails closed without client fallback");End();}
    for(unsigned offset:{4u,8u,16u}){Reset();ServerPair();kernel::W32(serverbodies[0]+offset,0);Arm();Check(!grab.body&&!actions&&!client_mode_calls,"wrong server limb index/shape/owner/raw handle cannot receive action");End();}
    Reset();ServerPair();kernel::W16(serverbodies[0]+2,1);Arm();Check(!grab.body,"wrong same-model body index cannot bind another limb");End();
    Reset();ServerPair();kernel::W32(serverentries+0xBB6*8,0);Arm();Check(!grab.body&&!client_mode_calls,"missing native map type cannot promote client mirror");End();
    Reset();ServerPair();kernel::W32(servermanager+1788,serverentries+0xBB6*8);Arm();Check(!grab.body,"out-of-range wire ID does not read beyond native map");End();
    Reset();ServerPair();kernel::W32(serverentries+0xBB6*8+4,object);Arm();Check(!grab.body,"client object cannot masquerade as authoritative counterpart");End();
    Reset();ServerPair();kernel::W32(serversim+32,world);Arm();Check(!grab.body,"server action cannot attach to client simulation world");End();
    Reset();ServerPair();kernel::W32(serverworld+0x84,1);Arm();Check(!grab.body,"critical native world defers authoritative acquisition");End();
    Reset();ServerPair();kernel::W8(serverbodies[1]+1,16);Arm();Check(!grab.body,"partially pinned authoritative articulation is not forcibly changed");End();
    Reset();ServerPair();kernel::W8(serverraws[1]+0xD8,7);Arm();Check(!grab.body,"fixed authoritative articulation cannot be grabbed");End();
    Reset();ServerPair();fail_action=true;Arm();Check(!grab.body&&!actions&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"failed server action creates no proxy ownership");End();
    Reset();ServerPair();fail_callback=true;Arm();Check(!grab.body&&!actions&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"failed server callback creates no proxy ownership");End();
    Reset();ServerPair();fail_bounds=true;Arm();Check(!grab.body&&!actions,"failed native authored bounds lookup unwinds server action and references");End();
    Reset();ServerPair();kernel::W16(serverobject+342,0);Arm();Check(!grab.body&&!actions,"animated-only bounds cannot pretend to follow authoritative physics");End();
    Reset();ServerPair();kernel::W8(serverisland+0x28,0);Arm();Check(wakes==1&&grab.body==serverbodies[0],"sleeping server island wakes through its own retained native body");End();
    Reset();ServerPair();Arm();kernel::W32(serverentries+0xBB6*8+4,serverobject+4);Step(1.f/60);Check(stop&&!impulses,"changed server counterpart identity stops before force");End();
    Reset();ServerPair();Arm();kernel::W32(serversim+32,serverworld+4);Step(1.f/60);Check(stop&&!impulses,"server world replacement stops before force");End();
    Reset();ServerPair();Arm();Revive();Step(1.f/60);Check(stop&&!impulses&&!client_mode_calls,"native revival stops authoritative action without changing mirror flags");End();
    Reset();ServerPair();Arm();remove_ctx=Context();remove_ctx.r[4]=serverobject;sub_821A6D48(remove_ctx,nullptr);Step(1.f/60);Check(stop&&!impulses,"native authoritative owner removal stops before subsequent callback");End();
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);End();remove_ctx=Context();remove_ctx.r[1]=0x4000;remove_ctx.r[4]=serverobject;const unsigned previous_proxy_updates=proxy_updates;sub_821A6D48(remove_ctx,nullptr);Check(std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;})&&proxy_updates==previous_proxy_updates,"invalid native stack still discards all server owner references without unsafe calls");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);End();kernel::W32(serversim+32,0);UpdateProxy(proxy_ctx,fx);Check(Near(Float(fx+2884),0),"invalid server context restores still-live client authored offset");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);End();kernel::W32(sim+32,0);const unsigned stale_updates=proxy_updates;TickSafe(Now());UpdateProxy(proxy_ctx,fx);Check(proxy_updates==stale_updates&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"world unload discards records without calling stale guest objects");
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);End();update_result=false;auto failed_update=Context();failed_update.r[3]=fx;sub_822EB468(failed_update,nullptr);Check(Near(Float(fx+2884),0)&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"native character Update failure restores owned proxy before teardown");
    Reset();ServerPair();for(auto& p:proxies)p.character.fx=fx+4;Arm();Check(!grab.body&&!actions,"bounded proxy registry exhaustion unwinds authoritative grab");End();
    Reset();ServerPair();Arm();block_impulse=true;auto server_step=std::async(std::launch::async,[]{Step(1.f/60);});impulse_entered.wait(false);std::promise<void> remove_entered;auto remove_started=remove_entered.get_future();auto server_remove=std::async(std::launch::async,[&]{auto c=Context();c.r[4]=serverobject;remove_entered.set_value();sub_821A6D48(c,nullptr);});remove_started.wait();Check(server_remove.wait_for(std::chrono::milliseconds(30))==std::future_status::timeout&&!destroyed,"server destruction waits for in-flight native impulse");allow_impulse=true;allow_impulse.notify_all();server_step.get();server_remove.get();Check(stop&&destroyed,"server destruction completes only after callback barrier");End();
    StackHeadroom();
    Reset();Arm();Check(Near(grab.target.y,18)&&Near(grab.target.z,85)&&Near(grab.distance,85)&&Near(grab.local_point.z,-15),"grab raises only target18cm without changing ray distance or selected local point");End();
    Reset();Arm();const Vec first_target=grab.target;for(unsigned i=0;i<120;++i)TickSafe(Now());Check(Near(grab.target.y,18)&&Near(grab.target.z,first_target.z)&&Near(grab.target_velocity.y,0),"120 updates preserve one fixed lift without accumulation or false target velocity");Step(1.f/60);Check(force_y>0&&Near(force_y,540)&&Near(force_z,0),"native spring supplies gradual upward impulse without direct body pose writes");Check(Near(depth[0],100)&&Near(Float(raws[0]+0x110),0),"target lift never teleports the native body");End();
    Reset();camera_pose[3]=std::sin(.3f);camera_pose[6]=std::cos(.3f);Arm();Check(grab.body,"tilted-camera fixture still selects exact native limb ray");const Pose tilted{{},{camera_pose[3],0,0},camera_pose[6]};const Vec forward=Rotate(tilted,{0,0,1}),bias=grab.target-forward*grab.distance;Check(Near(bias.x,0)&&Near(bias.y,18)&&Near(bias.z,0),"camera pitch does not rotate world-up lift");TickSafe(Now());const Vec next_bias=grab.target-forward*grab.distance;Check(Near(next_bias.y,18)&&Near(next_bias.x,0)&&Near(next_bias.z,0),"continuous tilted target retains exactly one world-up lift");End();
    Reset();Arm();End();active=true;held=false;TickSafe(Now());Arm();Check(grab.body&&Near(grab.target.y,18)&&Near(grab.distance,85)&&Near(grab.local_point.z,-15),"release and regrab reset lift without changing native ray or distance");End();
    Reset();kernel::W8(island+0x28,0);Arm();ScheduledStep();Check(grab.body&&wakes==1&&impulses==1,"settled island is awakened so newly attached action actually runs");End();
    Reset();Arm();Check(!wakes,"already active island requires no extra native activation");kernel::W8(island+0x28,0);ScheduledStep();Check(!impulses,"native scheduler skips actions on sleeping islands");TickSafe(Now());ScheduledStep();Check(wakes==1&&impulses==1,"a held corpse that settles wakes again on the next completed frame");TickSafe(Now());Check(wakes==1,"awake island is not repeatedly activated");Check(Near(BodyMass(bodies[0]),10)&&kernel::R8(raws[0]+0xD8)==2&&!(kernel::R8(bodies[0]+1)&16),"wake preserves native mass, motion type and pin state");End();
    Reset();kernel::W8(island+0x28,0);kernel::W32(world+0x84,1);Arm();Check(grab.body&&!wakes,"busy native world defers wake without enqueuing a raw body");kernel::W32(world+0x84,0);TickSafe(Now());ScheduledStep();Check(wakes==1&&impulses==1,"native wake resumes after critical operations finish");End();
    Reset();kernel::W32(raws[0]+0xB8,0);Arm();Check(stop&&!wakes,"missing island fails closed before native activation");TickSafe(Now());Check(!grab.body,"invalid island releases retained action at safe tick");End();
    Reset();Arm();kernel::W8(island+0x28,0);active=false;TickSafe(Now());Check(!grab.body&&!wakes,"pause/focus/tutorial interruption releases without waking the corpse");End();
    Reset();Arm();kernel::W8(island+0x28,0);kernel::W8(fx+70,0);TickSafe(Now());Check(!grab.body&&!wakes,"revived actor is not awakened by stale grab");End();
    Reset();Arm();kernel::W8(island+0x28,0);kernel::W32(raws[0]+8,world+4);TickSafe(Now());Check(!grab.body&&!wakes,"foreign-world body is not awakened");End();
    Reset();Arm();kernel::W8(island+0x28,0);kernel::W8(bodies[0]+1,16);TickSafe(Now());Check(!grab.body&&!wakes,"native repin remains authoritative over grab wake");End();
    Reset();Arm();kernel::W8(island+0x28,0);kernel::W32(fx+3912,bodies[0]);TickSafe(Now());Check(!grab.body&&!wakes,"scripted limb takeover is not awakened");End();
    Reset();Arm();kernel::W8(island+0x28,0);stop=true;TickSafe(Now());Check(!grab.body&&!wakes,"stopped action is released before sleeping-island wake");End();
    Reset();proxy_obstruction=true;Arm();Check(grab.body==bodies[0],"native corpse hitbox proxy is replaced by exact limb rays, not near20cm obstruction");End();
    Reset();proxy_obstruction=true;kernel::W32(fx+2872,object+4);Arm();Check(!grab.body,"proxy with wrong owner remains an obstruction");End();
    Reset();proxy_obstruction=true;kernel::W8(corpseproxy+16,1);Arm();Check(!grab.body,"wrong proxy type is never excluded");End();
    Reset();proxy_obstruction=true;wall=.2f;Arm();Check(!grab.body,"actual wall remains blocking after corpse proxy exclusion");End();
    Reset();Freeze();Arm();Check(grab.body==bodies[0]&&activations==1,"settled full ragdoll reactivates through native model path");Check(Near(grab.mass,10)&&DynamicBody(bodies[1],object,world),"native saved masses and all articulated parts restored");Check(Near(grab.local_point.z,-15)&&Near(BodyMass(bodies[1]),12),"activation preserves exact selected local point and unequal native limb masses");Check(kernel::R16(object+68)==0x20&&kernel::R32(object+332)==UINT32_MAX,"activation leaves original collision flags and weightset unchanged");End();
    Reset();Freeze();kernel::W8(object+328,1);Arm();Check(grab.body==bodies[0]&&unpins==2&&activations==0,"already active articulated model uses native unpin for saved dynamic limbs");End();
    Reset();Freeze();wall=.2f;Arm();Check(!grab.body&&!activations&&!unpins,"occluded dormant corpse never activated");End();
    Reset();Freeze();kernel::W32(fx+3792+120,bodies[0]);Arm();Check(!grab.body&&!activations&&!unpins,"title scripted held/keyframed limb excludes entire corpse");End();
    Reset();Freeze();kernel::W32(object+332,3);Arm();Check(!grab.body&&!activations,"partial native weightset never overridden");End();
    Reset();Freeze();kernel::W16(object+68,0);Arm();Check(!grab.body&&!activations,"disabled native rigidbody flags never enabled");End();
    Reset();Freeze();kernel::W32(world+0x84,1);Arm();Check(!grab.body&&!activations&&!unpins,"native critical-operation scope prevents queued partial activation");End();
    Reset();Freeze();simulation_allowed=false;Arm();Check(!grab.body&&!activations&&!unpins,"native simulation authority veto retained");End();
    Reset();Freeze();kernel::W8(raws[1]+0xD8,7);Arm();Check(!grab.body&&!activations&&!unpins,"complete model preflight rejects fixed linked body before mutation");End();
    Reset();Freeze();kernel::W32(raws[0]+0x1E8,0);Arm();Check(!grab.body&&!activations,"missing saved native motion cannot invent mass");End();
    Reset();Freeze();kernel::W8(saved[0]+8,6);Arm();Check(!grab.body&&!activations,"saved keyframed motion cannot become dynamic");End();
    for(float inv:{0.f,-1.f,.001f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){Reset();Freeze();F(saved[0]+0xCC,inv);Arm();Check(!grab.body&&!activations,"invalid or excessive saved mass cannot activate");End();}
    Reset();Freeze();fail_activation=true;Arm();Check(!grab.body&&activations==1&&!actions&&!unpins,"native model activation failure fails closed with balanced references");End();
    Reset();Freeze();kernel::W8(object+328,1);fail_unpin=true;Arm();Check(!grab.body&&!actions&&unpins==1,"native unpin failure creates no action");End();
    Reset();Freeze();replace_activated_body=true;Arm();Check(!grab.body&&!actions,"activation changing indexed body cannot retain stale selected part");End();
    Reset();Freeze();Arm();kernel::W8(bodies[0]+1,16);Step(1.f/60);Check(stop&&impulses==0,"later native repin stops force rather than fighting title state");TickSafe(Now());Check(!grab.body&&activations==1,"later repin releases without repeated native activation");End();
    Reset();Arm();kernel::W32(fx+3792+120,bodies[0]);Step(1.f/60);Check(stop&&impulses==0,"new scripted limb control stops existing grab");End();
    Reset();const double t=Now();TickSafe(t);held=true;TickSafe(t+.1);TickSafe(t+.69);Check(!grab.body,"hold below600ms does not acquire");TickSafe(t+.71);Check(grab.body==bodies[0]&&actions==1,"600ms acquires nearest exact corpse part");Check(Near(grab.local_point.z,-15)&&Near(grab.distance,85),"hit point preserved in local bone coordinates");TickSafe(t+1.5);Check(grab.body==bodies[0],"one hold toggles only once");held=false;TickSafe(t+1.6);Check(grab.body!=0,"ordinary Use release keeps toggle grab");held=true;TickSafe(t+1.7);TickSafe(t+2.31);Check(!grab.body,"fresh600ms hold drops");End();
    Reset();wall=.2f;Arm();Check(!grab.body&&!actions,"solid wall/prop before body blocks acquisition");End();
    Reset();kernel::W8(bodies[0]+1,16);Arm();Check(!grab.body,"pinned front corpse part blocks dynamic part behind");End();
    Reset();kernel::W8(raws[0]+0xD8,7);Arm();Check(!grab.body,"fixed/scripted front part cannot be grabbed or bypassed");End();
    Reset();F(raws[0]+0x19C,0);Arm();Check(!grab.body,"zero inverse mass front part blocks selection");End();
    Reset();F(raws[0]+0x19C,.001f);Arm();Check(!grab.body,"unsafe excessive actual mass fails closed");End();
    Reset();fail_count=true;Arm();Check(!grab.body,"failed body count cannot bypass corpse obstruction");End();
    Reset();fail_lookup=true;Arm();Check(!grab.body,"failed body lookup cannot bypass corpse obstruction");End();
    Reset();malformed_ray=true;Arm();Check(!grab.body,"nonfinite native hit fails closed");End();
    for(unsigned offset:{4u,36u,70u}){Reset();kernel::W32(fx+offset,0);Observe(fx);Check(std::none_of(characters.begin(),characters.end(),[](auto c){return c.fx!=0;}),"invalid owner/death/client removed from registry");End();}
    for(unsigned offset:{40u,69u,176u}){Reset();kernel::W8(fx+offset,1);Observe(fx);Check(std::none_of(characters.begin(),characters.end(),[](auto c){return c.fx!=0;}),"removed/player/local-player excluded");End();}
    Reset();fail_action=true;Arm();Check(!grab.body,"failed native action creation releases retained selection");End();
    Reset();fail_callback=true;Arm();Check(!grab.body,"failed callback registration unwinds action and body");End();
    Reset();Arm();grab.target.z+=10;grab.target_time=Now();Step(1.f/60);Check(impulses==1&&Near(force_z,300),"10cm error at10kg produces native300cm-kg/s impulse at60Hz");Step(1.f/120);Check(Near(force_z,150),"same spring impulse integrates native120Hz substep");Step(1.f/30);Check(Near(force_z,600),"same spring impulse integrates native30Hz substep");End();
    Reset();F(raws[0]+0x19C,.05f);Arm();Check(Near(grab.mass,20),"actual motion mass overrides shape metadata");grab.target.z+=10;Step(1.f/60);Check(Near(force_z,600),"impulse uses actual20kg body mass");F(raws[0]+0x19C,.1f);Step(1.f/60);Check(Near(force_z,300),"native mass change respected during grab");End();
    Reset();Arm();grab.target_velocity.z=60;Step(1.f/60);Check(Near(force_z,260),"moving target gets stronger velocity follow while native mass stays unchanged");grab.target_velocity.z=0;Step(1.f/60);Check(Near(force_z,0)&&Near(BodyMass(bodies[0]),10),"stopped target leaves no residual drag force or mass change");End();
    Reset();Arm();fail_impulse=true;Step(1.f/60);Check(stop&&impulses==0,"native impulse failure defers clean release");End();
    for(float dt:{0.f,-1.f,1.f,std::numeric_limits<float>::quiet_NaN()}){Reset();Arm();Step(dt);Check(stop&&impulses==0,"invalid/oversized native timestep stops force");End();}
    Reset();Arm();grab.target.x+=100000;Step(1.f/60);Check(stop&&impulses==0,"stretched grab drops instead of teleporting");End();
    Reset();Arm();grab.target_time=Now()-1;Step(1.f/60);Check(stop&&impulses==0,"stale camera target stops force");End();
    Reset();Arm();active=false;Step(1.f/60);Check(stop&&impulses==0,"focus/menu/tutorial/antenna eligibility ends force immediately");End();
    Reset();Arm();kernel::W8(fx+70,0);Step(1.f/60);Check(stop&&impulses==0,"revived/alive actor receives no force");End();
    Reset();Arm();kernel::W32(bodies[0]+8,0);Step(1.f/60);Check(stop&&impulses==0,"detached native body receives no force");End();
    Reset();Arm();kernel::W32(raws[0]+8,world+4);Step(1.f/60);Check(stop&&impulses==0,"foreign physics world receives no force");End();
    Reset();Arm();kernel::W32(bodies[0]+8,0);kernel::W32(bodies[0]+16,0);kernel::W32(bodies[0]+4,0);kernel::W32(fx,0);TickSafe(Now());Check(!grab.body,"retained wrappers released after native owner/body detach without raw-body access");End();
    Reset();Arm();kernel::W32(sim+32,0);TickSafe(Now());Check(!grab.body&&last_world==0,"world shutdown releases retained native handles and registry");End();
    Reset();Arm();grab.target.z+=200;Step(1.f/60);Check(Near(std::sqrt(force_y*force_y+force_z*force_z),2000)&&force_y>0,"spring acceleration including lift remains capped before mass/timestep scaling");End();
    Reset();Arm();auto c=Context();c.r[3]=fx;sub_822E9080(c,nullptr);Check(stop,"destructor invalidates held corpse before native free");TickSafe(Now());Check(!grab.body,"next safe frame releases invalidated action");End();
    Reset();Arm();kernel::W8(0x829363E4,1);TickSafe(Now());Check(!grab.body,"loading immediately releases outside physics step");End();
    for(bool destructor:{false,true}) {
        Reset();Arm();block_impulse=true;
        auto stepping=std::async(std::launch::async,[]{Step(1.f/60);});
        impulse_entered.wait(false);
        std::promise<void> entered;auto entered_future=entered.get_future();
        auto cleanup=std::async(std::launch::async,[&]{auto ctx=Context();entered.set_value();if(destructor){ctx.r[3]=fx;sub_822E9080(ctx,nullptr);}else{Native n(ctx);Release(n,"concurrency fixture");}});
        entered_future.wait();
        Check(cleanup.wait_for(std::chrono::milliseconds(30))==std::future_status::timeout,"cleanup waits for in-flight physics callback");
        Check(!destroyed,"owner destructor cannot overlap native impulse");
        allow_impulse=true;allow_impulse.notify_all();stepping.get();cleanup.get();
        Check(destructor?destroyed.load():!grab.body,"deferred cleanup completes after callback");End();
    }
    Reset();held=true;active=false;TickSafe(Now());active=true;TickSafe(Now()+1);TickSafe(Now()+2);Check(!grab.body,"held key across context transition cannot toggle");held=false;TickSafe(Now()+3);Arm();Check(grab.body!=0,"fresh release rearms gesture after context transition");End();
    Reset();Arm();condemned2::SetRagdollChangesEnabled(false);Step(1.f/60);
    Check(stop&&!impulses,"Off immediately stops an active grab before safe-frame cleanup");
    TickSafe(Now());Check(!grab.body&&!actions&&refs==std::array<unsigned,4>{1,1,1,1},"Off releases action and retained body at completed native frame");
    condemned2::SetRagdollChangesEnabled(true);TickSafe(Now()+1);TickSafe(Now()+2);
    Check(!grab.body,"re-enabling cannot reuse a held Use gesture");held=false;TickSafe(Now()+3);Arm();Check(grab.body!=0,"fresh Use gesture works after re-enable");End();
    Reset();Arm();condemned2::SetRagdollChangesEnabled(false);condemned2::SetRagdollChangesEnabled(true);Step(1.f/60);
    Check(stop&&!impulses,"rapid Off/On still stops the previous grab before cleanup");TickSafe(Now());Check(!grab.body&&!actions,"rapid toggle cannot skip required safe release");End();
    Reset();ServerPair();Arm();bounds_center[2]=300;UpdateProxy(proxy_ctx,fx);
    condemned2::SetRagdollChangesEnabled(false);TickSafe(Now());
    Check(Near(Float(fx+2884),0)&&std::none_of(proxies.begin(),proxies.end(),[](auto p){return p.character.fx!=0;}),"Off restores owned interaction proxy to authored offset");
    const float off_from[]{0,0,0},off_to[]{0,0,200};CorpseSegmentHit off_hit{0x1234,.7f};CorpseSegmentTrace off_trace;auto off_ctx=Context();const auto off_before=off_hit;
    Check(!TraceThrownCorpse(off_ctx,0,off_from,off_to,1,off_hit,&off_trace)&&std::strcmp(off_trace.reason,"ragdoll changes disabled")==0&&std::memcmp(&off_hit,&off_before,sizeof(off_hit))==0,"Off keeps thrown native result and performs no supplemental corpse query");End();
    WalkSetup();WalkTick();condemned2::SetRagdollChangesEnabled(false);
    Check(WalkPair(walk_native+16,serverraws[0]+16)==0,"Off immediately disables helper collision admission");
    kernel::W32(serverworld+0x84,1);TickSafe(Now());Check(walk_body.body&&!walk_enabled&&!walk_removes,"Off defers unsafe helper removal while world is critical");
    kernel::W32(serverworld+0x84,0);TickSafe(Now());Check(!walk_body.body&&!walk_handles&&!walk_shapes,"Off removes helper and balances references once world is safe");
    condemned2::SetRagdollChangesEnabled(true);TickSafe(Now());Check(walk_body.body&&walk_creates==2,"re-enable recreates current native walking hull");WalkEnd();
    for(const auto kind:{CorpseWeaponKind::Thrown,CorpseWeaponKind::Dropped}) {
        WeaponSetup(kind);Check(WeaponRegister(),"weapon setup before toggle");WeaponTouch();
        condemned2::SetRagdollChangesEnabled(false);
        Check(!IsRegisteredCorpseWeapon(WeaponOwner(),kind)&&WeaponCorpsePair(weapon_raw+16,serverraws[0]+16)==-1&&!WeaponSupport(),"Off restores native weapon pair and retirement decisions immediately");
        TickSafe(Now());Check(weapon_refreshes==2,"Off refreshes existing native weapon pairs under original filter");TickSafe(Now());Check(weapon_refreshes==2,"stable Off does not repeat native pair refresh");
        condemned2::SetRagdollChangesEnabled(true);TickSafe(Now());Check(IsRegisteredCorpseWeapon(WeaponOwner(),kind)&&weapon_refreshes==3&&!WeaponSupport(),"re-enable refreshes existing weapons without stale support");WeaponTouch();Check(WeaponSupport(),"new native contact restores support after re-enable");WeaponEnd();
        WeaponSetup(kind);condemned2::SetRagdollChangesEnabled(false);TickSafe(Now());
        Check(!WeaponRegister()&&!weapon_refreshes,"weapons created while Off preserve native behavior");condemned2::SetRagdollChangesEnabled(true);TickSafe(Now());
        Check(IsRegisteredCorpseWeapon(WeaponOwner(),kind)&&weapon_refreshes==1,"weapon created while Off activates on re-enable");WeaponEnd();
    }
    ThrownSweeps();
    fixture::WalkingContacts();
    fixture::WeaponContacts();
    std::printf("PASS: %u corpse-grab/thrown-sweep production/native ABI checks; live movement remains separate\n",checks.load());
#ifdef _WIN32
    VirtualFree(kernel::g_base,0,MEM_RELEASE);
#else
    munmap(kernel::g_base,1ull<<32);
#endif
}
