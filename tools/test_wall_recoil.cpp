// Production helper + exact TU ABI. No game process, save or physics changes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <vector>
#include "xdk/hle.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
unsigned checks=0,starts=0,native_calls=0,refreshes=0,clears=0,resets=0;
unsigned early_calls=0,effect_calls=0;
// 0=miss, 1=verified solid, 2=unqualified actor hit, 3=no native FX record,
// 4=exception after the FX gate, 5=exception before query completion.
unsigned early_mode=0,early_depth=0;
std::vector<std::string> logs;
std::vector<uint32_t> pages;
bool allowed=true,existing_recoil=false,existing_timer=false,missing_unarmed=false,missing_record=false,bad_props=false;
bool global_attack_missing=false,weapon_attack_missing=false,type_missing=false,melee_weapon=true;
bool body_locked=false,post_missing=false,post_bad_duration=false,conditional_mode=false;
uint32_t conditional_hand=821,conditional_phase=848;
uint32_t current_action=0;
uint32_t type=121,captured_type=121,context_type=0,property=14,selected_clip=17,current_clip=5,clip_status=0,missing_page=UINT32_MAX;
uint32_t caller_sp=0x18000;
uint32_t caller_extra=0;
double duration=.7;
constexpr uint32_t stack=0x18000,body=0x20000,player=0x22000,model=0x24000,camera=0x25000,input=0x26000;
constexpr uint32_t inventory=0x27000,weapon=0x28000,recoil=0x29000,context=0x2A000,tree=0x2B000;
constexpr uint32_t manager=0x2C000,arsenal=0x2D000,models=0x2E000,model_api=0x2F000,api_table=0x30000;
constexpr uint32_t unarmed=0x31000,record=0x32000,get_clip=0x82100000;
constexpr uint32_t parsed=0x33000,name=0x33100,attack=0x33200,type_name=0x33300,db=0x33400,db_table=0x33500,weapon_data=0x33600;
constexpr uint32_t get_type=0x82100004,get_attribute=0x82100008,get_link=0x8210000C;
constexpr uint32_t get_index=0x82100010,get_length=0x82100014,post_tree=0x2B400,post_leaf=0x2B500,post_name=0x2B600;
constexpr uint32_t conditional_manager=player+0x400,descriptor=tree+0x700,stages=tree+0x800,fire_name=tree+0x900;
constexpr uint8_t tracker=23;
void Check(bool v,const char* why){++checks;if(!v){std::fprintf(stderr,"FAIL %u: %s\n",checks,why);std::exit(1);}}
void Commit(uint32_t p){Check(VirtualAlloc(kernel::g_base+p,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated guest page");pages.push_back(p);}
std::vector<uint8_t> Bytes(){std::vector<uint8_t> out;for(auto p:pages)out.insert(out.end(),kernel::g_base+p,kernel::g_base+p+4096);return out;}
}
namespace mem {bool IsCommitted(uint32_t a){return (a&~4095u)!=fixture::missing_page&&std::find(fixture::pages.begin(),fixture::pages.end(),a&~4095u)!=fixture::pages.end();}}
namespace logx {void Write(Level,const char* format,...) {char line[1024];va_list ap;va_start(ap,format);std::vsnprintf(line,sizeof(line),format,ap);va_end(ap);fixture::logs.emplace_back(line);}}
namespace condemned2 {bool InteractContextActive(bool refresh){if(refresh)++fixture::refreshes;return fixture::allowed;}}
void TraceMeleeImpactEffect(PPCContext&,uint8_t*) {}
#ifdef WALL_RECOIL_LEGACY_SOURCE
#include WALL_RECOIL_LEGACY_SOURCE
#else
#include "../src/game/wall_recoil.cpp"
#endif
namespace kernel {
uint64_t CallGuest(PPCContext& q,uint32_t fn,const uint32_t* a,size_t count) {
    using namespace fixture;++native_calls;
    Check((q.r[1]==((caller_sp-0x400-caller_extra)&~15u)||(early_depth&&q.r[1]==((caller_sp-0xC00)&~15u)))&&mem::IsCommitted(uint32_t(q.r[1])-0x1000),"private native frame has validated callee headroom");
    W32(uint32_t(q.r[1])-128,0x12345678); // A real callee may spill below its frame.
    q.r[31]=0xDEADBEEF;q.f[30]=123.5;
    if(fn==0x823A62E0) {
        Check(count==1&&a[0]==body&&early_query,"exact native camera-impact query, scoped to stored fist episode");
        ++early_calls;Check(!early_depth,"early query cannot recurse");
        const uint32_t old_sp=caller_sp;const auto old_extra=caller_extra;
        struct Restore {uint32_t sp,extra;~Restore(){caller_sp=sp;caller_extra=extra;--early_depth;}} restore{old_sp,old_extra};
        // Model the runtime's real CallGuest link area AND native prologue.
        ++early_depth;q.r[1]-=0x50+0x120;q.r[30]=body;caller_sp=uint32_t(q.r[1]);caller_extra=0;
        PPCContext unrelated=q;unrelated.r[1]-=0x120;
        Check(!SkipEarlyWallMeleeEffect(unrelated,nullptr)&&!early_query->dispatching,"unrelated nested effect preserves original dispatch and cannot mark the outer probe");
        unrelated=q;unrelated.r[30]=body+4;
        Check(!SkipEarlyWallMeleeEffect(unrelated,nullptr)&&!early_query->dispatching,"another body retains its native effect during the scoped probe");
        if(early_mode==5)throw std::runtime_error("native query fixture unwind");
        if(early_mode==1||early_mode==3||early_mode==4)TryWallRecoil(q,nullptr,body);
        if(early_mode==1||early_mode==2||early_mode==4) {
            const bool skip=SkipEarlyWallMeleeEffect(q,nullptr);
            if(early_mode==4)throw std::runtime_error("native FX fixture unwind");
            if(!skip)++effect_calls;
        }
        EndWallRecoilImpact(q);
        return 0;
    }
    if(fn==0x826C2D38){Check(count==2&&a[0]==arsenal&&a[1]==0x820208D0,"native Unarmed record lookup");return missing_unarmed?0:unarmed;}
    if(fn==0x826C3450){Check(count==2&&a[0]==arsenal&&a[1]==name,"authored MELEEATTACK token1 native global collider lookup");return global_attack_missing?0:attack;}
    if(fn==0x826C2EC0){Check(count==3&&a[0]==arsenal&&a[1]==unarmed&&a[2]==0,"exact client current weapon-data mode0");return weapon_data;}
    if(fn==get_attribute){Check(count==4&&a[1]==db&&a[2]==weapon_data&&a[3]==name,"native named weapon attribute explicit out8 ABI");W32(a[0],0xAABBCCDD);W32(a[0]+4,0x11223344);return a[0];}
    if(fn==get_link){Check(count==4&&a[0]==db&&!a[2]&&!a[3]&&R32(a[1])==0xAABBCCDD&&R32(a[1]+4)==0x11223344,"native copied attribute handle link lookup");return weapon_attack_missing?0:attack;}
    if(fn==get_type){Check(count==5&&a[0]==db&&a[1]==attack&&a[2]==0x82094F7C&&!a[3]&&a[4]==0x82091AD3,"native collider Type field/default ABI");return type_missing?0:type_name;}
    if(fn==0x826B7D90){Check(count==1&&a[0]==type_name,"native enum conversion of authored Type string");return type;}
    if(fn==0x82302DB0){Check(count==1&&a[0]==weapon,"native current held weapon MeleeWeapon predicate");return melee_weapon;}
    if(fn==0x82373098){Check(count==1&&a[0]==player+0x400,"native body-controller lock guard");return body_locked;}
    if(fn==0x823AECE0){Check(count==2&&a[0]==body&&a[1]==0,"only native Action request cancellation");++clears;for(unsigned off:{1048u,1192u,1336u})W32(body+off+4,0);return 0;}
    if(fn==0x826E3260){Check(count==1&&a[0]==context&&clears==1,"exact active emitting context reset after request cancellation");++resets;W32(context+632,2);return 0;}
    if(fn==0x82708310){Check(count==1&&a[0]==recoil+28,"native recoil tracker activity query");return existing_recoil;}
    if(fn==0x82382E80){Check(count==1&&a[0]==recoil,"native timer activity query");return existing_timer?17:UINT32_MAX;}
    if(fn==get_clip){Check(count==4&&a[0]==model_api&&a[1]==model&&a[2]==tracker,"native exact emitting tracker/clip ABI");W32(a[3],current_clip);return clip_status;}
    if(fn==0x826E3430){Check(count==2&&(a[0]==context||((caller_extra==0x800||early_depth)&&a[0]==a[1]+512&&R32(a[0]+12)==model)),"current native context or isolated copied properties, never requested/overlay properties");for(unsigned i=0;i<18;++i){W32(a[1]+i*8,i);W32(a[1]+i*8+4,0);}W32(a[1]+4,current_action);W32(a[1]+76,context_type);W32(a[1]+108,property);if(conditional_mode){W32(a[1]+60,conditional_hand);W32(a[1]+68,conditional_phase);}if(bad_props)W32(a[1]+40,999);return 0;}
    if(fn==0x82706C60){Check(count==3&&a[0]==post_tree&&a[1]==post_leaf&&R32(a[2]+4)==(conditional_mode?0:544)&&R32(a[2]+108)==property,"native tree searches PostFire retaining held weapon property");return post_missing?0:post_leaf;}
    if(fn==0x82706968){Check(count==4&&a[0]==post_tree&&R32(a[1]+4)==(conditional_mode?0:544)&&R32(a[2])==0&&!a[3],"native exact PostFire tree selection uses bounded explicit variation");return conditional_mode?(conditional_hand==821?(R32(a[1]+68)==848?108:109):(R32(a[1]+68)==848?113:99)):77;}
    if(fn==0x827064B8){Check(conditional_mode&&count==3&&a[0]==post_tree,"native authored conditional metadata output");
        for(unsigned i=0;i<18;++i){Check(R32(a[2]+i*8)==i,"native metadata reset retains initialized IDs");W32(a[2]+i*8+4,0);}
        W32(a[2]+60,conditional_hand);W32(a[2]+68,a[1]==108||a[1]==113?848:849);W32(a[2]+108,14);return 1;}
    if(fn==0x82706780){Check(count==3&&a[0]==post_tree&&(conditional_mode||a[1]==77)&&!a[2],"native selected PostFire name route");return conditional_mode&&(a[1]==108||a[1]==113)?fire_name:post_name;}
    if(fn==get_index){Check(count==4&&a[0]==model_api&&a[1]==model&&(a[2]==post_name||(conditional_mode&&a[2]==fire_name)),"validate authored PostFire on exact first-person model");W32(a[3],conditional_mode?(a[2]==fire_name?(conditional_hand==821?513:506):(conditional_hand==821?514:507)):27);return 0;}
    if(fn==get_length){Check(count==4&&a[0]==model_api&&a[1]==model&&a[2]==(conditional_mode?(conditional_hand==821?514:507):27),"validate positive duration for exact PostFire clip");W32(a[3],post_bad_duration?0:conditional_mode?(conditional_hand==821?300:467):250);return 0;}
    if(fn==0x826A5E70){Check(count==2&&a[0]==models&&a[1]==0x8203013C,"exact BlockedRecoil category lookup");return missing_record?0:record;}
    if(fn==0x826E1458){Check(count==1,"native property constructor");for(unsigned i=0;i<18;++i){W32(a[0]+i*8,i);W32(a[0]+i*8+4,0);}return a[0];}
    if(fn==0x826E16E8){Check(count==3&&a[1]<18,"native property setter");W32(a[0]+a[1]*8,a[1]);W32(a[0]+a[1]*8+4,a[2]);return 0;}
    if(fn==0x827083B0){Check(count==2&&a[0]==recoil+28,"native local animation-tree lookup");for(unsigned i=0;i<18;++i){const uint32_t want=i==0?632:i==9?captured_type:i==13?14:i==4?109:0;Check(R32(a[1]+i*8)==i&&R32(a[1]+i*8+4)==want,"only exact original selector groups populated; authored episode hand/type retained");}return selected_clip;}
    if(fn==0x827084A0){Check(count==2&&a[0]==recoil+28&&a[1]==selected_clip,"native selected clip duration validation");q.f[1]=duration;return 0;}
    if(fn==0x82382B28){Check(count==3&&a[0]==recoil&&a[1]==record&&a[2]==selected_clip,"complete native LOCAL entry, no server/combat/pose bypass");++starts;return 0;}
    Check(false,"unexpected native function (no damage/physics/raw animation mutation permitted)");return 0;
}
}
namespace fixture {
PPCContext Setup() {
    for(auto p:pages)std::memset(kernel::g_base+p,0,4096);
    starts=native_calls=refreshes=clears=resets=0;allowed=true;existing_recoil=existing_timer=missing_unarmed=missing_record=bad_props=body_locked=false;
    early_calls=effect_calls=early_mode=early_depth=0;early_query=nullptr;
    type=captured_type=121;context_type=0;property=14;selected_clip=17;current_clip=5;clip_status=0;duration=.7;missing_page=UINT32_MAX;caller_sp=stack;
    global_attack_missing=weapon_attack_missing=type_missing=false;melee_weapon=true;
    post_missing=post_bad_duration=conditional_mode=false;conditional_hand=821;conditional_phase=848;current_action=0;
    attacks={};impact={};withdrawal={};conditional_contact={};serial=0;caller_extra=0;
    using kernel::W32;using kernel::W8;
    W32(0x82936328,2);W32(0x829343AC,manager);W32(manager+604,player);
    W32(body+4,player);W32(body+320,model);W32(body+296,context);
    W32(player+216,body);W32(player+320,1);W32(player+208,camera);W32(player+260,input);
    W32(player+200,inventory);W32(player+268,recoil);W32(input+4,player);W8(input+60,1);
    W32(player+256,player+0x400);
    W32(inventory+464,0);W32(inventory+472,weapon);W32(weapon+20,player);W32(weapon+24,inventory);
    W32(weapon+524,unarmed);W32(weapon+580,14);
    W32(recoil,0x8201EC04);W32(recoil+4,player);W32(recoil+40,model);W32(recoil+44,tree);
    W32(context+12,model);W32(context+632,5);W8(context+836,tracker);
    W32(0x82967140,arsenal);W32(0x829644D4,models);W32(0x829644F0,model_api);W32(model_api,api_table);W32(api_table+172,get_clip);
    W32(stack+1620,body);W32(stack+1628,model);W8(stack+1639,tracker);W32(stack+1644,parsed);
    W32(parsed,2);W32(parsed+16,name);std::memcpy(kernel::g_base+name,"Player_FistRightJab",19);std::memcpy(kernel::g_base+type_name,"MAT_RightJab",13);
    W32(0x82966CA8,db);W32(db,db_table);W32(db_table+112,get_attribute);W32(db_table+176,get_type);W32(db_table+252,get_link);
    PPCContext ctx;std::memset(&ctx,0xA6,sizeof(ctx));ctx.r[1]=stack;ctx.r[3]=body;return ctx;
}
void Capture(PPCContext& ctx,bool begin=true) {
    const auto bytes=Bytes();const auto original=ctx;
    if(begin){BeginWallRecoilAttack(ctx,nullptr);captured_type=type;}CaptureWallRecoilAttack(ctx,nullptr);
    Check(ctx.r[3]==body&&std::memcmp(&ctx,&original,sizeof(ctx))==0&&Bytes()==bytes,"event captures preserve all CPU and guest memory");
    native_calls=0; // Subsequent failure checks count only the gate/activation.
}
bool Attempt(PPCContext& ctx) {
    const auto bytes=Bytes();const auto original=ctx;bool result=false;caller_sp=uint32_t(ctx.r[1]);
#ifndef WALL_RECOIL_NATIVE_BEFORE
    result=TryWallRecoil(ctx,nullptr,body);
#endif
    Check(std::memcmp(&ctx,&original,sizeof(ctx))==0,"all native call clobbers isolated from caller");
    Check(Bytes()==bytes,"private frame and callee stack restored; no direct guest-state writes");
    Check(refreshes==0,"eligibility does not reenter guest input under a host lock");return result;
}
bool Gate(PPCContext& ctx){const auto before=Bytes();const auto cpu=ctx;const bool yes=WallRecoilAttackEligible(ctx,nullptr,body);Check(Bytes()==before&&std::memcmp(&ctx,&cpu,sizeof(ctx))==0,"pre-query gate restores every private stack/context bit");return yes;}
bool MeleeGate(PPCContext& ctx){const auto before=Bytes();const auto cpu=ctx;const bool yes=MeleeImpactAttackEligible(ctx,nullptr,body);Check(Bytes()==before&&std::memcmp(&ctx,&cpu,sizeof(ctx))==0,"held melee gate preserves native memory and caller state");return yes;}
PPCContext QueueWithdrawal(uint32_t weaponProperty=14) {
    auto ctx=Setup();duration=0;current_action=478;property=weaponProperty;
    kernel::W32(weapon+580,property);kernel::W8(model+16,1);kernel::W8(context+46,1);
    kernel::W32(context+868,tree+0x300);kernel::W32(context+872,tree+0x304);kernel::W32(tree+0x300,post_tree);
    kernel::W32(post_tree+116,post_leaf);kernel::W16(post_leaf+4,1);
    std::memcpy(kernel::g_base+post_name,"Pl_Atk_Hands_Right_Post",23);
    kernel::W32(api_table+164,get_index);kernel::W32(api_table+128,get_length);
    for(unsigned off:{1048u,1192u,1336u})kernel::W32(body+off+4,478);
    Capture(ctx);Check(Attempt(ctx)&&!starts&&!clears&&!resets&&withdrawal.event.serial,"confirmed contact queues withdrawal without changing animation during the key callback");
    ctx.r[27]=body;ctx.r[28]=weapon;ctx.r[16]=context;ctx.r[25]=1;return ctx;
}
bool Consume(PPCContext& ctx) {
    const auto bytes=Bytes();const auto cpu=ctx;const auto state=kernel::R32(context+632);
    uint32_t actions[3]{};unsigned i=0;for(unsigned off:{1048u,1192u,1336u})actions[i++]=kernel::R32(body+off+4);
    caller_extra=0x800;caller_sp=uint32_t(ctx.r[1]);const bool yes=BeginSolidMeleePostFire(ctx,nullptr);caller_extra=0;
    Check(std::memcmp(&ctx,&cpu,sizeof(ctx))==0,"withdrawal hook isolates full guest CPU while returning branch decision");
    if(yes) {
        Check(clears==1&&resets==1&&kernel::R32(context+632)==2,"request clear then exact context reset forces native reselection");
        for(unsigned off:{1048u,1192u,1336u})Check(kernel::R32(body+off+4)==0,"held Fire request cannot block priority-zero native PostFire");
    } else Check(!clears&&!resets,"rejected withdrawal makes no native animation/request mutation");
    kernel::W32(context+632,state);i=0;for(unsigned off:{1048u,1192u,1336u})kernel::W32(body+off+4,actions[i++]);
    Check(Bytes()==bytes,"only allowed native state changes survive; complete private stack restored");
    Check(!withdrawal.event.serial,"next native Fire update consumes contact once");return yes;
}
PPCContext PrepareConditional(uint32_t hand=821) {
    auto ctx=Setup();conditional_mode=true;conditional_hand=hand;current_clip=hand==821?513:506;duration=0;
    kernel::W8(model+16,1);kernel::W8(context+46,1);
    kernel::W32(context+868,tree+0x300);kernel::W32(context+872,tree+0x304);kernel::W32(tree+0x300,post_tree);
    kernel::W32(post_tree+116,post_leaf);kernel::W16(post_leaf+4,1);
    std::strcpy(reinterpret_cast<char*>(kernel::g_base+post_name),hand==821?"Pl_Atk_Hands_LeftJab_Post":"Pl_Atk_Hands_Right_Post");
    std::strcpy(reinterpret_cast<char*>(kernel::g_base+fire_name),hand==821?"Pl_Atk_Hands_LeftJab_Fire":"Pl_Atk_Hands_Right_Fire");
    kernel::W32(api_table+164,get_index);kernel::W32(api_table+128,get_length);
    using kernel::W32;
    W32(conditional_manager+4,player);W32(conditional_manager+8,descriptor);W32(conditional_manager+12,stages);
    W32(conditional_manager+24,848);W32(conditional_manager+28,hand);W32(conditional_manager+32,848);
    W32(conditional_manager+36,14);W32(conditional_manager+40,2);W32(conditional_manager+52,context);
    W32(conditional_manager+64,0x41234567);W32(conditional_manager+68,0x89ABCDEF);
    W32(descriptor+12,hand);W32(descriptor+24,stages);W32(descriptor+28,2);W32(stages,848);W32(stages+44,849);
    return ctx;
}
PPCContext QueueConditional(uint32_t hand=821) {
    auto ctx=PrepareConditional(hand);
    Capture(ctx);Check(Attempt(ctx)&&conditional_contact.hit.event.serial&&!withdrawal.event.serial&&!starts&&!clears&&!resets,
        "real Action=None fist Main contact queues without changing native animation inside model key callback");
    ctx.r[31]=conditional_manager;return ctx;
}
bool ConsumeConditional(PPCContext& ctx) {
    const auto cpu=ctx;const auto bytes=Bytes();caller_extra=0x800;caller_sp=uint32_t(ctx.r[1]);
    const bool yes=BeginSolidConditionalPost(ctx,nullptr);caller_extra=0;
    Check(std::memcmp(&ctx,&cpu,sizeof(ctx))==0&&Bytes()==bytes,"conditional hook preserves all CPU/guest memory; native branch owns stage transition");
    Check(!starts&&!clears&&!resets,"conditional recovery never calls generic Action cancellation or directly changes model animation");
    return yes;
}
void Exact() {
    std::ifstream f("evidence/updated-image.bin",std::ios::binary);Check(bool(f),"own TU available");
    const std::pair<uint32_t,uint32_t> words[]={
        {0x823ADF40,0x83E10654},{0x823AD310,0x4BFF8FD1},
        {0x823A62F8,0x9421FEE0},{0x823A6540,0x4BF87BF1},{0x823A6544,0x38210120},
        {0x823A6958,0x7CAB502E},{0x823A6624,0x4833CE0D},
        {0x823B27F4,0x93DF020C},{0x823B2898,0x907F0244},
        {0x823A8068,0x4831ACD1},{0x823AADC8,0x806B010C},
        {0x8254AA5C,0x48196C8D},{0x8254AA88,0x481BD929},
        {0x82317748,0x807E010C},{0x8231774C,0x4806B3DD},
        {0x823ADF00,0x4BFD5071},
        {0x823BA010,0x38A001DE},{0x823BA0A8,0x572B063E},
        {0x823BA0B8,0x38A00220},{0x823BA0C4,0x4BFF45E5},
        {0x823BA0CC,0x4BFFE86D},{0x823BA0D4,0x4BFFE865},
        {0x82377FAC,0x40990024},{0x82377FB0,0x7FE3FB78},{0x82377FB8,0x4BFFD4E1},{0x82377FCC,0x4BFFFDA5},
        {0x82375C60,0x81630008},{0x82375C74,0x4BFFF824}};
    for(auto [at,w]:words){uint8_t b[4];f.seekg(8ull+at-0x82000000);f.read(reinterpret_cast<char*>(b),4);Check(bool(f)&&ppc_ld32(b)==w,"exact dispatcher/current property/full local lifecycle instruction");}
    for(auto [index,name]:std::array<std::pair<uint32_t,const char*>,4>{{{14,"WEAP_Hands"},{109,"DDIR_Front"},{120,"MAT_LeftJab"},{632,"ACT_BlockedRecoil"}}}) {
        uint8_t b[4];f.seekg(8ull+0x8290F050+index*4-0x82000000);f.read(reinterpret_cast<char*>(b),4);const uint32_t address=ppc_ld32(b);
        f.seekg(8ull+address-0x82000000);std::string s;std::getline(f,s,'\0');Check(s==name,"own native enum table, no invented pose/hand index");
    }
    std::ifstream config("config/native_wall_melee.toml");const std::string hooks((std::istreambuf_iterator<char>(config)),{});
    Check(hooks.find("at = 0x823BA010\ncall = \"BeginSolidMeleePostFire\"\non_true = 0x823BA0A8")!=std::string::npos,
          "production hook enters exact current-Fire site and preserves original PostFire continuation");
    Check(hooks.find("at = 0x82377FAC\ncall = \"BeginSolidConditionalPost\"\non_true = 0x82377FB0\nregs = [\"r1\", \"r31\"]")!=std::string::npos,
          "conditional hook preserves native elapsed branch/advance and serializes caller frame/manager");
    Check(hooks.find("at = 0x823AD310\ncall = \"CaptureWallRecoilAttack\"\non_true = 0x823AD314")!=std::string::npos,
          "only an actually dispatched early effect may skip the later native query");
    Check(hooks.find("at = 0x823A6540\ncall = \"SkipEarlyWallMeleeEffect\"\non_true = 0x823A6544\nregs = [\"r1\", \"r3\", \"r4\", \"r30\"]")!=std::string::npos,
          "early effect gate precedes only the FX call and preserves native cleanup");
    std::ifstream tracing("config/native_melee_trace.toml");const std::string tracehooks((std::istreambuf_iterator<char>(tracing)),{});
    Check(tracehooks.find("at = 0x823A6540")==std::string::npos,"only one hook owns the native effect call");
}
}
int main(int argc,char**) {
    const bool trace=argc>1;_putenv_s("C2_MELEE_TRACE",trace?"1":"0");
    using namespace fixture;kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,1ull<<32,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"isolated guest reservation");
    for(uint32_t p=0x13000;p<=0x33000;p+=4096)Commit(p);
    for(uint32_t p:{0x82100000u,0x82934000u,0x82936000u,0x82964000u,0x82966000u,0x82967000u})Commit(p);
    Exact();auto ctx=Setup();
    Capture(ctx);Check(MeleeGate(ctx),"fists share exact local melee query eligibility");
    for(unsigned p:{2u,3u,15u,20u}){ctx=Setup();kernel::W32(weapon+580,p);property=p;type=118;Capture(ctx);Check(MeleeGate(ctx)&&!Gate(ctx),"native melee weapon admits query correction without reusing fist recoil");}
    ctx=Setup();Capture(ctx);melee_weapon=false;Check(!MeleeGate(ctx),"native ranged weapon classification rejects held melee correction");
    ctx=Setup();Capture(ctx);kernel::W32(weapon+524,unarmed+4);Check(!MeleeGate(ctx),"held weapon record swap invalidates captured episode");
    ctx=Setup();Capture(ctx);property=15;Check(!MeleeGate(ctx),"held weapon and active body property must agree");
    for(unsigned t:{130u,131u,132u,133u,134u}){ctx=Setup();type=t;Capture(ctx);Check(!MeleeGate(ctx),"block/taser/throw/rear/kick keys cannot correct held swing query");}
    ctx=Setup();
    const auto logged=[](const char* s){return std::any_of(logs.begin(),logs.end(),[&](const auto& line){return line.find(s)!=std::string::npos;});};
    Capture(ctx,false);Check(!Gate(ctx)&&!native_calls,"missing episode diagnostics do not invoke guest or admit contact");
    Check(logged("capture no matching episode")==trace,"diagnostic identifies missing captured episode only when enabled");
    ctx=Setup();Capture(ctx);kernel::W32(context+632,14);Check(!Gate(ctx)&&!native_calls,"inactive context diagnostic preserves first rejection");
    Check(logged("gate context state/model") == trace && logged("state=14") == trace,"diagnostic records exact rejecting tracker context state");
    ctx=Setup();Capture(ctx);Check(Gate(ctx)&&!starts,"live state5 group9 zero keeps authored fist Type eligibility");
    Check(logged("gate current properties") == trace && logged("detail=00000000/0000000E") == trace,"diagnostic distinguishes native type0/hands from lifecycle failure");
    ctx=Setup();Capture(ctx);allowed=false;Check(!Gate(ctx)&&!native_calls,"host policy diagnostic remains before all guest calls");
    Check(logged("gate host input") == trace,"diagnostic distinguishes host input policy");
    Check(trace||logs.empty(),"disabled trace emits no lines");
    ctx=Setup();Capture(ctx);Check(Gate(ctx),"authored unarmed attack passes query gate");Check(Attempt(ctx)&&starts==1,"valid static contact selects full native local recoil");
    Capture(ctx,false);Check(!Attempt(ctx)&&starts==1,"repeat impact within same native attack cannot restart recoil");
    Capture(ctx);Check(Attempt(ctx)&&starts==2,"new native MELEEATTACK re-arms identical clip/hand without a guessed timeout");
    ctx=Setup();Capture(ctx,false);Check(!WallRecoilAttackEligible(ctx,nullptr,body)&&!Attempt(ctx),"impact without native attack episode cannot invent recoil");
    ctx=Setup();Capture(ctx);EndWallRecoilImpact(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"native effect exit clears captured eligibility without inventing a later hit");Capture(ctx,false);Check(Attempt(ctx),"exit cleanup preserves the unconsumed native attack episode");
    for(unsigned t=118;t<=129;++t){ctx=Setup();type=t;Capture(ctx);Check(Attempt(ctx)&&starts==1,"each native fist type resolves its own recoil clip");}
    for(unsigned t:{120u,121u}){ctx=Setup();type=t;Capture(ctx);Check(kernel::R32(context+632)==5&&context_type==0&&Gate(ctx)&&Attempt(ctx)&&starts==1,"actual live state5 MAT_None context uses authored left/right jab Type and full native recoil");}
    ctx=Setup();type=121;Capture(ctx);type=120;context_type=118;Check(Gate(ctx)&&Attempt(ctx),"same episode retains its authored right jab even when generic context differs");
    ctx=Setup();global_attack_missing=true;Capture(ctx);Check(Gate(ctx)&&Attempt(ctx),"native weapon-specific collider attribute fallback preserves authored type");
    ctx=Setup();global_attack_missing=weapon_attack_missing=true;Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"missing global and weapon collider fail closed");
    ctx=Setup();type_missing=true;Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"missing native Type never substitutes a hand");
    for(unsigned count:{0u,1u,65u,UINT32_MAX}){ctx=Setup();kernel::W32(parsed,count);Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"missing or oversized authored argument list rejected");}
    ctx=Setup();kernel::W32(parsed+16,0);Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"null authored name rejected");
    ctx=Setup();std::memset(kernel::g_base+name,'x',256);Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"unterminated authored name rejected without native lookup");
    ctx=Setup();Capture(ctx);kernel::W8(stack+1639,tracker+1);Capture(ctx,false);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"another tracker cannot reuse captured authored type");
    ctx=Setup();Capture(ctx);kernel::W32(weapon+524,unarmed+4);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"weapon record replacement invalidates earlier authored episode");
    for(unsigned t:{0u,1u,117u,130u,131u,132u,134u,UINT32_MAX}){ctx=Setup();type=t;Capture(ctx);Check(!WallRecoilAttackEligible(ctx,nullptr,body)&&!Attempt(ctx)&&!starts,"non-fist properties never change native behavior");}
    for(unsigned off:{4u,40u,44u}){ctx=Setup();kernel::W32(recoil+off,0);Capture(ctx);Check(!Attempt(ctx)&&!starts,"broken recoil owner/model/tree rejected");}
    for(unsigned off:{20u,24u,524u,580u}){ctx=Setup();kernel::W32(weapon+off,0);Capture(ctx);Check(!Attempt(ctx)&&!starts,"armed or foreign weapon rejected");}
    for(unsigned off:{216u,320u,208u,260u,200u,268u}){ctx=Setup();kernel::W32(player+off,0);Capture(ctx);Check(!Attempt(ctx)&&!starts,"missing local player component rejected");}
    for(unsigned off:{376u,0xF70u}){ctx=Setup();kernel::W32(player+off,1);Capture(ctx);Check(!Attempt(ctx)&&!starts,"special movement/script/tutorial rejected");}
    for(unsigned off:{371u,552u}){ctx=Setup();kernel::W8(player+off,1);Capture(ctx);Check(!Attempt(ctx)&&!starts,"native suppressed player rejected");}
    ctx=Setup();allowed=false;Capture(ctx);Check(!Attempt(ctx)&&!native_calls,"menu/focus/settings/antenna host policy rejects before native calls");
    ctx=Setup();property=15;Capture(ctx);Check(!Gate(ctx)&&!Attempt(ctx)&&!starts,"current authored weapon property must still be hands");
    ctx=Setup();kernel::W32(0x829343AC,0xFFFFFF00);Capture(ctx);Check(!Attempt(ctx)&&!native_calls,"manager arithmetic overflow rejected before guest reads");
    ctx=Setup();kernel::W32(stack+1628,model+4);Capture(ctx);Check(!Attempt(ctx)&&!starts,"event model must match current first-person model");
    ctx=Setup();kernel::W8(0x829363E4,1);Capture(ctx);Check(!Attempt(ctx)&&!starts,"loading rejected");
    ctx=Setup();kernel::W32(camera+604,1);Capture(ctx);Check(!Attempt(ctx)&&!starts,"chase/script camera rejected");
    ctx=Setup();kernel::W32(manager+604,player+4);Capture(ctx);Check(!Attempt(ctx)&&!starts,"foreign/split player rejected");
    ctx=Setup();kernel::W32(body+304,context);Capture(ctx);Check(!Attempt(ctx)&&!starts,"ambiguous duplicated tracker rejected");
    ctx=Setup();kernel::W8(context+836,tracker+1);Capture(ctx);Check(!Attempt(ctx)&&!starts,"unmatched event tracker rejected");
    ctx=Setup();kernel::W32(context+632,14);Capture(ctx);Check(!Attempt(ctx)&&!starts,"native inactive context rejected");
    ctx=Setup();kernel::W8(context+989,2);Capture(ctx);Check(!Attempt(ctx)&&!starts,"native disabled context rejected");
    for(unsigned mode=0;mode<7;++mode){ctx=Setup();existing_recoil=mode==0;existing_timer=mode==1;missing_unarmed=mode==2;missing_record=mode==3;bad_props=mode==4;clip_status=mode==5?60:0;current_clip=mode==6?UINT32_MAX:5;Capture(ctx);Check(!Attempt(ctx)&&!starts,"native lookup/recoil/property/clip failure preserves behavior");}
    for(double v:{0.,-1.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}){ctx=Setup();duration=v;Capture(ctx);Check(!Attempt(ctx)&&!starts,"invalid native duration rejected before full entry");}
    ctx=Setup();selected_clip=UINT32_MAX;Capture(ctx);Check(!Attempt(ctx)&&!starts,"missing authored recoil animation fails closed");
    ctx=Setup();Capture(ctx);ctx.r[1]=0x17050;missing_page=0x12000;Check(Attempt(ctx)&&starts==1,"near-bottom validated window keeps native prologues above its bottom boundary");
    ctx=Setup();Capture(ctx);missing_page=0x14000;Check(!Attempt(ctx)&&!native_calls,"uncommitted private stack page rejects before native calls");
    for(unsigned p:{14u,2u,3u,15u,20u}){ctx=QueueWithdrawal(p);Check(Consume(ctx),"native fist and melee-weapon PostFire use their own model/property");}
    ctx=QueueWithdrawal();kernel::W32(context+632,3);Check(Consume(ctx),"documented native cancel state3 supports same request-reset lifecycle");
    for(unsigned state:{0u,1u,2u,4u,6u,14u}){ctx=QueueWithdrawal();kernel::W32(context+632,state);Check(!Consume(ctx),"nonplaying/waiting/special native context states preserve original branch");}
    for(unsigned reg:{16u,27u,28u}){ctx=QueueWithdrawal();ctx.r[reg]+=4;Check(!Consume(ctx),"another native weapon-update owner cannot consume animation state");}
    ctx=QueueWithdrawal();ctx.r[25]=0;Check(!Consume(ctx),"weapon without authored UsePostFire keeps original behavior");
    ctx=QueueWithdrawal();current_clip++;Check(!Consume(ctx),"changed clip invalidates previously confirmed attack contact");
    ctx=QueueWithdrawal();kernel::W32(weapon+524,unarmed+4);Check(!Consume(ctx),"new weapon record cannot inherit queued withdrawal");
    ctx=QueueWithdrawal();kernel::W8(context+46,0);Check(!Consume(ctx),"disabled native context cannot request an unplayed PostFire");
    ctx=QueueWithdrawal();kernel::W32(body+1192+4,544);Check(!Consume(ctx),"another requested action is not canceled");
    ctx=QueueWithdrawal();body_locked=true;Check(!Consume(ctx),"locked native body preserves action requests and animation");
    ctx=QueueWithdrawal();melee_weapon=false;Check(!Consume(ctx),"ranged weapon never uses melee withdrawal");
    ctx=QueueWithdrawal();existing_recoil=true;Check(!Consume(ctx),"active native recoil is not interrupted");
    ctx=QueueWithdrawal();existing_timer=true;Check(!Consume(ctx),"native recoil cleanup timer is respected");
    ctx=QueueWithdrawal();post_missing=true;Check(!Consume(ctx),"missing authored PostFire cannot trigger cancellation");
    ctx=QueueWithdrawal();post_bad_duration=true;Check(!Consume(ctx),"zero-duration PostFire cannot trigger cancellation");
    ctx=QueueWithdrawal();current_action=544;Check(!Consume(ctx),"already-finished Fire cannot be restarted by queued contact");
    ctx=QueueWithdrawal();missing_page=0x14000;Check(!Consume(ctx),"uncommitted larger native stack refuses withdrawal");
    ctx=QueueWithdrawal();Capture(ctx);Check(!withdrawal.event.serial&&!Consume(ctx),"new authored attack invalidates previous contact without a guessed timeout");
    ctx=QueueWithdrawal();Check(Consume(ctx),"first confirmed attack withdraws");clears=resets=0;Check(!Consume(ctx),"same contact cannot reset animation a second time");
    for(uint32_t hand:{821u,822u}){ctx=QueueConditional(hand);Check(ConsumeConditional(ctx),"captured native left/right fist Main advances to its positive-duration authored Post");Check(!ConsumeConditional(ctx),"same conditional contact is consumed once");}
    ctx=QueueConditional();ctx.r[31]+=4;Check(!ConsumeConditional(ctx)&&conditional_contact.hit.event.serial,"another manager update cannot steal pending contact");ctx.r[31]=conditional_manager;Check(ConsumeConditional(ctx),"correct native manager later consumes its contact");
    for(unsigned mode=0;mode<22;++mode){ctx=QueueConditional();switch(mode){
        case 0:kernel::W32(conditional_manager+8,descriptor+4);break;
        case 1:kernel::W32(conditional_manager+12,stages+44);break;
        case 2:kernel::W32(conditional_manager+16,descriptor);break;
        case 3:kernel::W32(conditional_manager+24,849);break;
        case 4:kernel::W32(conditional_manager+32,849);break;
        case 5:kernel::W32(conditional_manager+36,15);break;
        case 6:kernel::W8(conditional_manager+44,1);break;
        case 7:kernel::W32(conditional_manager+52,context+4);break;
        case 8:kernel::W32(conditional_manager+68,1);break;
        case 9:kernel::W32(stages+44,850);break;
        case 10:kernel::W8(stages+48,1);break;
        case 11:kernel::W32(descriptor+28,65);break;
        case 12:current_clip++;break;
        case 13:post_bad_duration=true;break;
        case 14:post_missing=true;break;
        case 15:kernel::W32(context+632,14);break;
        case 16:kernel::W8(context+46,0);break;
        case 17:existing_recoil=true;break;
        case 18:allowed=false;break;
        case 19:kernel::W32(weapon+524,unarmed+4);break;
        case 20:kernel::W32(player+256,conditional_manager+4);break;
        case 21:conditional_phase=849;break;
    }Check(!ConsumeConditional(ctx)&&!conditional_contact.hit.event.serial,"changed conditional ownership/stage/clip/validity leaves original elapsed-stage branch intact");}
    ctx=QueueConditional();Capture(ctx);Check(!conditional_contact.hit.event.serial&&!ConsumeConditional(ctx),"new authored attack clears old conditional contact");
    for(uint32_t hand:{821u,822u}) {
        ctx=PrepareConditional(hand);early_mode=1;
        const auto cpu=ctx;const auto bytes=Bytes();BeginWallRecoilAttack(ctx,nullptr);
        Check(early_calls==1&&effect_calls==1&&conditional_contact.hit.event.serial,"authored attack-start solid query queues valid Post and emits exactly one native effect");
        Check(std::memcmp(&ctx,&cpu,sizeof(ctx))==0&&Bytes()==bytes&&!early_query,"early original-query call restores full caller CPU and private native stack");
        Check(CaptureWallRecoilAttack(ctx,nullptr)&&CaptureWallRecoilAttack(ctx,nullptr),"same episode's later or repeated impact FX key is suppressed after actual early dispatch");
        Check(effect_calls==1,"later-key dedup does not dispatch another effect");
        ctx.r[31]=conditional_manager;Check(ConsumeConditional(ctx),"normal conditional update still owns the actual early queued stage transition");
        early_mode=0;BeginWallRecoilAttack(ctx,nullptr);
        Check(early_calls==2&&effect_calls==1&&!CaptureWallRecoilAttack(ctx,nullptr),"new same-hand episode with an early miss preserves its later native impact key");
        Check(!SkipEarlyWallMeleeEffect(ctx,nullptr),"ordinary later FX dispatch is never blocked by a prior early query");
    }
    for(unsigned mode:{0u,2u,3u}) {
        ctx=PrepareConditional();early_mode=mode;const auto cpu=ctx;const auto bytes=Bytes();BeginWallRecoilAttack(ctx,nullptr);
        Check(early_calls==1&&!effect_calls&&!CaptureWallRecoilAttack(ctx,nullptr),"early miss, actor, or missing native effect record cannot consume the later authored effect");
        Check(std::memcmp(&ctx,&cpu,sizeof(ctx))==0&&Bytes()==bytes&&!early_query,"rejected or effect-less early probe fully restores CPU/stack and TLS");
    }
    for(unsigned mode=0;mode<6;++mode) {
        ctx=PrepareConditional();early_mode=1;
        switch(mode){case 0:post_missing=true;break;case 1:post_bad_duration=true;break;case 2:existing_recoil=true;break;case 3:existing_timer=true;break;case 4:current_clip++;break;case 5:conditional_phase=849;break;}
        BeginWallRecoilAttack(ctx,nullptr);
        Check(!effect_calls&&!conditional_contact.hit.event.serial&&!CaptureWallRecoilAttack(ctx,nullptr),"unplayable Post, unrelated clip/phase, or active native recoil cannot cause an early effect or consume the late key");
    }
    for(unsigned mode=0;mode<7;++mode) {
        ctx=PrepareConditional();early_mode=1;
        switch(mode){case 0:property=15;kernel::W32(weapon+580,15);break;case 1:allowed=false;break;case 2:type=130;break;case 3:missing_unarmed=true;break;case 4:kernel::W32(conditional_manager+32,849);break;case 5:kernel::W32(conditional_manager+16,descriptor);break;case 6:kernel::W8(context+46,0);break;}
        BeginWallRecoilAttack(ctx,nullptr);Check(!early_calls&&!effect_calls,"armed weapons, suppressed input, nonpunches and foreign animation states keep the original attack route");
    }
    for(unsigned mode:{4u,5u}) {
        ctx=PrepareConditional();early_mode=mode;const auto cpu=ctx;const auto bytes=Bytes();bool threw=false;
        try{BeginWallRecoilAttack(ctx,nullptr);}catch(const std::runtime_error&){threw=true;}
        Check(threw&&!early_query&&!conditional_contact.hit.event.serial&&!effect_calls,"unwound native query/effect never leaves pending recovery or a false dispatched flag");
        Check(std::memcmp(&ctx,&cpu,sizeof(ctx))==0&&Bytes()==bytes&&!CaptureWallRecoilAttack(ctx,nullptr),"unwind restores original CPU, complete scratch window and eligibility for the later key");
    }
    std::printf("PASS: %u wall recoil production/ABI checks; live animation acceptance pending\n",checks);
    VirtualFree(kernel::g_base,0,MEM_RELEASE);return 0;
}
