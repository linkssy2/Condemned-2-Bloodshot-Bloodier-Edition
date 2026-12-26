// Exercise production hooks with original guest functions and host input replaced.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "xdk/hle.h"
#include "common/input.h"

namespace kernel { uint8_t* g_base = nullptr; }
namespace logx { void Write(Level, const char*, ...) {} }

namespace {
constexpr uint32_t kOutput = 0x10000, kPlayer = 0x20000, kManager = 0x30000;
constexpr uint32_t kInventory = 0x40000, kWeapon = 0x50000;
constexpr uint32_t kServer=0x60000;
constexpr uint32_t kComponent=0x70000;
constexpr uint32_t kMenu=0x80000;
constexpr uint32_t kConnection=0x90000,kMission=0x91000,kCamera=0x92000,kServerPlayer=0x93000;
constexpr uint32_t kZoom=0x94000,kEquipment=0x95000,kCharacter=0x96000,kRifle=0x97000,kOverride=0x98000;
constexpr uint32_t kPages[] = {kOutput, kPlayer, kManager, kInventory, kWeapon, kComponent, kServer+0xA000,
    kZoom,kEquipment,kCharacter,kRifle,kOverride,
    kConnection,kMission,kCamera,kServerPlayer,0x8292B000,0x82938000,0x82940000,0x8294D000,
    kMenu,0x82932000,0x82934000,0x82935000,0x82936000,0x8294C000,0x82964000};
using MouseDelta = decltype(condemned2::ConsumeMouseDelta());
MouseDelta pending;
bool hud, invert, weapon_melee, captured, melee, save_only_mode;
bool tutorial_active;
bool gun_mode_blocked=false;
bool dedicated_request=false;
uint32_t native_mode_result=0;
uint32_t native_mode_caller=0x823B0610;
uint32_t uncommitted_page=0;
unsigned camera_calls, hud_calls, weapon_calls, consume_calls, melee_calls, passed;
uint32_t queried_weapon;
uint32_t observed_player,observed_weapon,completed_player,completed_weapon;
unsigned gun_observations,gun_completions;
bool observed_ready;
PPCContext expected_context;

void Check(bool condition, const char* label) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
void PutFloat(uint32_t at, float value) { kernel::W32(at, std::bit_cast<uint32_t>(value)); }
void ResetNativePauseState();
void Reset() {
    for (uint32_t page : kPages) std::memset(kernel::g_base + page, 0, 0x1000);
    kernel::W32(0x82936328, 2);
    kernel::W32(0x829343AC,kManager);kernel::W32(kManager+604,kPlayer);
    kernel::W32(kPlayer + 260, kManager);
    kernel::W32(kManager + 4, kPlayer);
    kernel::W8(kManager + 60, 1);
    kernel::W32(kPlayer + 200, kInventory);
    kernel::W32(kPlayer + 216, kComponent);
    kernel::W32(kComponent + 4, kPlayer);
    kernel::W32(kInventory + 464, 0);
    kernel::W32(kInventory + 472, kWeapon);
    kernel::W32(0x82932814,0x12345678);kernel::W32(0x829644F8,0x12345678);
    kernel::W32(0x8294C9F8,kServer);
    pending = {4.0f, 3.0f};
    hud = invert = weapon_melee = captured = melee = save_only_mode = false;
    tutorial_active=false;gun_mode_blocked=false;uncommitted_page=0;dedicated_request=false;
    native_mode_caller=0x823B0610;
    camera_calls = hud_calls = weapon_calls = consume_calls = melee_calls = queried_weapon = 0;
    observed_player=observed_weapon=completed_player=completed_weapon=gun_observations=gun_completions=0;observed_ready=false;
    ResetNativePauseState();
}
}

namespace condemned2 {
void SetGameplayInput(bool active, bool save_only_pause) { captured = active; save_only_mode=save_only_pause; }
void SetTutorialInput(bool active) { tutorial_active=active; }
void SetMeleeInput(bool active) { melee = active; ++melee_calls; }
void ObserveGunMelee(uint32_t player,uint32_t weapon,bool ready) {
    ++gun_observations;observed_player=player;observed_weapon=weapon;observed_ready=ready;
}
bool CompleteGunMelee(uint32_t player,uint32_t weapon) {
    ++gun_completions;completed_player=player;completed_weapon=weapon;
    const bool result=dedicated_request;dedicated_request=false;return result;
}
MouseDelta ConsumeMouseDelta() { ++consume_calls; auto result = pending; pending = {}; return result; }
float MouseRadiansPerCount() { return 0.25f; }
bool InvertMouseY() { return invert; }
}
namespace mem {
bool IsCommitted(uint32_t address){const auto page=address&~4095u;if(page==uncommitted_page)return false;for(auto p:kPages)if(p==page)return true;return false;}
}

PPC_FUNC(__imp__sub_826B74B8) { ctx.r[3]=gun_mode_blocked;ctx.r[11]=0xDEADBEEF; }
PPC_FUNC(__imp__sub_82306DD8) {
    Check(base == kernel::g_base, "original camera receives guest memory base");
    ++camera_calls;
    uint32_t output = uint32_t(ctx.r[3]), player = uint32_t(ctx.r[4]);
    bool blocked = !player || kernel::R8(player + 371) || kernel::R8(player + 552);
    if (player) kernel::W8(player + 371, 0); // The production hook must snapshot before this clear.
    if (output) {
        PutFloat(output, blocked ? 0.0f : 1.5f);
        PutFloat(output + 4, blocked ? 0.0f : -2.0f);
    }
    std::memset(&ctx, 0x5A, sizeof(ctx));
    ctx.r[3] = output;
    std::memcpy(&expected_context, &ctx, sizeof(ctx));
}
PPC_FUNC(__imp__sub_822D3038) {
    Check(base == kernel::g_base, "original HUD query receives guest memory base");
    ++hud_calls;
    std::memset(&ctx, 0xA5, sizeof(ctx));
    ctx.r[3] = hud;
}
PPC_FUNC(__imp__sub_82302DB0) {
    Check(base == kernel::g_base, "original weapon query receives guest memory base");
    ++weapon_calls;
    queried_weapon = uint32_t(ctx.r[3]);
    std::memset(&ctx, 0xCC, sizeof(ctx));
    ctx.r[3] = weapon_melee;
}

#include "../src/game/input_hooks.cpp"

void __imp__sub_823B0468(PPCContext& ctx,uint8_t* base) {
    ctx.lr=native_mode_caller;
    sub_826B74B8(ctx,base);
    native_mode_result=uint32_t(ctx.r[3]);
    Check(ctx.r[11]==0xDEADBEEF,"mode override preserves native side effects");
}

namespace {
void ResetNativePauseState() { simulation_paused.store(false);save_pause.store(SavePause::None);gun_melee_firearm.store(0);player_menu_owner.store(0);player_menu_until.store(0); }
void CampaignWalkCases() {
    using kernel::W8;
    using kernel::W32;
    using condemned2::CampaignWalkPlayer;
    Reset();
    Check(!CampaignWalkPlayer(),"ordinary gameplay flags alone cannot authorize walk speed");
    W32(0x82938A58,kConnection);W32(kConnection,0x8201A5A0);W32(kConnection+0x298,4);
    W32(0x82940E00,kOutput);W32(kOutput,0x82006BC0);W32(0x8292BB70,kComponent);
    W32(0x82935230,kMission);
    std::strcpy(reinterpret_cast<char*>(kernel::g_base+kMission+0x1C),"worlds\\sp\\mission_01\\m01.wld");
    W32(0x8294DD10,kInventory);W32(0x8294DD14,kInventory+4);W32(kInventory,kServerPlayer);
    W32(kServerPlayer,0x82030FD4);W32(kServerPlayer+4,1);W32(kServerPlayer+484,0x820384B4);W8(kServerPlayer+0xD4C,1);
    W32(kPlayer+320,1);W32(kPlayer+208,kCamera);W32(kCamera+4,kPlayer);
    Check(CampaignWalkPlayer()==kServerPlayer,"walk speed belongs to the active campaign player");
    auto reject=[](uint32_t address,uint32_t value,const char* reason) {
        const auto old=kernel::R32(address);
        W32(address,value);
        Check(!CampaignWalkPlayer(),reason);
        W32(address,old);
    };
    reject(kConnection+0x298,2,"multiplayer connection");
    reject(kComponent+0x278,4,"multiplayer server");
    reject(kMission+0x1C,0,"local non-campaign world");
    reject(0x829363CC,1,"fullscreen video");
    reject(kCamera+604,1,"in-engine cinematic");
    reject(kCamera+4,0,"unowned camera");
    reject(kManager+4,0,"unowned input");
    reject(kPlayer+0xF70,1,"blocking tutorial");
    for(auto at:{kPlayer+371,kPlayer+552,kManager+60}) {
        const auto old=kernel::R8(at);
        W8(at,!old);Check(!CampaignWalkPlayer(),"suppressed player or disabled input");W8(at,old);
    }
    simulation_paused.store(true);Check(!CampaignWalkPlayer(),"paused campaign");
    simulation_paused.store(false);Check(CampaignWalkPlayer()==kServerPlayer,"resumed campaign");
    uncommitted_page=kCamera;Check(!CampaignWalkPlayer(),"unmapped camera");
    ++passed;std::puts("PASS: campaign walk speed requires a live, manually controlled campaign player");
}
void RifleScopeCases() {
    using kernel::W8;
    using kernel::W32;
    Reset();
    W32(0x82938A58,kConnection);W32(kConnection,0x8201A5A0);W32(kConnection+0x298,4);
    W32(kPlayer+212,kZoom);W32(kPlayer+236,kEquipment);W32(kPlayer+308,kCharacter);
    W32(kZoom,0x820219D8);W32(kZoom+4,kPlayer);W8(kZoom+200,1);W32(kZoom+204,3);W8(kZoom+308,1);
    W32(kEquipment+204,kRifle);W32(kEquipment+224,kOutput);W8(kOutput,1);
    // Native records carry their name hash at +20.
    W32(kRifle+20,0xDB1C5767);W32(kWeapon+20,0xB7BBF8B8);
    auto run=[](bool recover,const char* label,uint32_t zoom=kZoom) {
        PPCContext ctx;std::memset(&ctx,0xA7,sizeof(ctx));ctx.r[3]=zoom;ctx.r[4]=1;
        const auto before=ctx;
        uint8_t equipment[240],state[324];
        std::memcpy(equipment,kernel::g_base+kEquipment,sizeof(equipment));
        std::memcpy(state,kernel::g_base+kZoom,sizeof(state));
        if(recover)std::memset(equipment+220,0,4);
        C2RecoverRifleScope(ctx,kernel::g_base);
        Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"scope recovery preserves guest CPU context");
        Check(!std::memcmp(state,kernel::g_base+kZoom,sizeof(state)),"native zoom owns the entire transition");
        Check(!std::memcmp(equipment,kernel::g_base+kEquipment,sizeof(equipment)),label);
    };
    W32(kEquipment+220,kOverride);
    W32(kOverride+20,0x49906517);run(true,"orphaned grab clears only the override");
    run(false,"ordinary rifle aim needs no recovery");
    W32(kEquipment+220,kOverride);
    W32(kOverride+20,0xD8FF3ADD);run(true,"orphaned strike clears only the override");
    W32(kEquipment+220,kOverride);
    W32(kOverride+20,0x49151A5B);run(false,"BaseScope override is preserved");
    W32(kOverride+20,0x49906517);
    auto reject=[&](uint32_t at,uint32_t value,const char* label) {
        const auto old=kernel::R32(at);
        W32(at,value);run(false,label);W32(at,old);
    };
    reject(kCharacter+2256,kComponent,"active synchronized action retains scripted zoom");
    for(uint32_t phase:{0u,1u,2u})reject(kZoom+204,phase,"entering, zoomed and exiting phases are untouched");
    for(auto at:{kZoom+200,kZoom+308}){W8(at,0);run(false,"inactive or released aim");W8(at,1);}
    reject(kEquipment+204,kWeapon,"turret shares the optic but is not an assault rifle");
    reject(kConnection+0x298,2,"multiplayer rifle aim");
    reject(kConnection,0,"connection class mismatch");
    reject(0x829644F8,1,"server input context");
    reject(0x82936328,1,"frontend");
    W8(0x829363E4,1);run(false,"loading");W8(0x829363E4,0);
    simulation_paused.store(true);run(false,"paused");simulation_paused.store(false);
    reject(kManager+604,kServerPlayer,"foreign player");
    reject(kZoom,0,"wrong zoom component class");
    reject(kZoom+4,kServerPlayer,"wrong zoom owner");
    reject(kPlayer+212,0,"detached zoom component");
    reject(kPlayer+308,0,"missing character");
    reject(kPlayer+236,0xFFFFFFFC,"overflowing equipment pointer");
    reject(kEquipment+220,0xFFFFFFFC,"overflowing override pointer");
    run(false,"unmapped zoom component",0xFFFFFFFC);
    for(auto page:{kPlayer,kManager,kConnection,kZoom,kEquipment,kCharacter,kRifle,kOverride}) {
        uncommitted_page=page;run(false,"uncommitted guest memory prevents scope recovery");
    }
    uncommitted_page=0;
    run(true,"valid aim still recovers after rejected requests");
    ++passed;std::puts("PASS: local assault rifle recovers stale scripted zoom without changing active actions or guest context");
}
#ifndef C2_TEST_DIRECTION_CLEANUP
#define C2_TEST_DIRECTION_CLEANUP 1
#endif
void DirectionReleaseHook(PPCContext& ctx) {
    const auto before=ctx;
#if C2_TEST_DIRECTION_CLEANUP
    C2ReleaseMenuDirection(ctx,kernel::g_base);
#endif
    Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"direction release cleanup preserves every guest CPU context byte");
}
void StopDirectionTimer(uint32_t owner,uint32_t command) {
    const uint32_t timer=owner+344+(command-130)*48;
    for(uint32_t offset=8;offset<24;offset+=4)kernel::W32(timer+offset,0);
    kernel::W8(timer+24,0);kernel::W8(timer+25,0);
}
void SeedMenu(uint32_t vtable=0x8201B71C) {
    Reset();std::memset(kernel::g_base+kMenu,0x5A,1024);
    kernel::W32(kMenu,vtable);kernel::W32(kMenu+248,0);
    kernel::W32(kMenu+56,1);kernel::W32(kMenu+172,0x12345678);
    kernel::W8(kMenu+761,0);kernel::W8(kMenu+788,0);kernel::W8(kMenu+896,0);
    for(uint32_t offset=344;offset<=680;offset+=48) {
        kernel::W8(kMenu+offset+24,0);kernel::W8(kMenu+offset+25,1);
    }
}
// Exact stop/early-return contract from8234DAF8 and82366E08. This fixture
// isolates the lost-release path; it does not emulate the whole UI subsystem.
bool NativeDirectionRelease(uint32_t command,bool outer,bool interface_blocked,unsigned& events) {
    PPCContext ctx;std::memset(&ctx,0xA7,sizeof(ctx));ctx.r[3]=kMenu;ctx.r[4]=command;
    if(outer) {
        DirectionReleaseHook(ctx);
        if(kernel::R8(kMenu+896))return false;
    }
    DirectionReleaseHook(ctx);
    if(kernel::R32(kMenu+248)>4||kernel::R32(kMenu+56)!=1||!kernel::R32(kMenu+172)||
       kernel::R8(kMenu+761)||kernel::R8(kMenu+788)||interface_blocked)return false;
    StopDirectionTimer(kMenu,command);kernel::W32(kMenu+340,UINT32_MAX);++events;return true;
}
uint32_t ExpiredHorizontalRepeat() {
    // 823675A8..82367624: after the timers expire, right has precedence.
    if(kernel::R8(kMenu+488+25)||kernel::R8(kMenu+680+25))return 133;
    if(kernel::R8(kMenu+440+25)||kernel::R8(kMenu+632+25))return 132;
    return 0;
}
void DirectionCases() {
    for(uint32_t command=130;command<=133;++command)for(unsigned gate=0;gate<7;++gate) {
        SeedMenu();
        if(gate==0)kernel::W32(kMenu+248,5);
        if(gate==1)kernel::W32(kMenu+56,2);
        if(gate==2)kernel::W32(kMenu+172,0);
        if(gate==3)kernel::W8(kMenu+761,1);
        if(gate==4)kernel::W8(kMenu+788,1);
        if(gate==6)kernel::W8(kMenu+896,1);
        uint8_t expected[1024];std::memcpy(expected,kernel::g_base+kMenu,sizeof(expected));
        std::memset(expected+344+(command-130)*48+8,0,18);
        unsigned events=0;
        Check(!NativeDirectionRelease(command,true,gate==5,events),"blocked native release keeps its original false return");
        Check(!kernel::R8(kMenu+344+(command-130)*48+25),"blocked release clears native repeat timer");
        Check(!events,"blocked release never dispatches an ineligible GFx key event");
        Check(!std::memcmp(expected,kernel::g_base+kMenu,sizeof(expected)),
              "release changes only matching native timer stop fields, preserving secondary timers and last key");
    }
    for(uint32_t vtable:{0x8201D944u,0x8201D8C4u,0x8201B71Cu})for(uint32_t command=130;command<=133;++command) {
        SeedMenu(vtable);unsigned events=0;
        kernel::W8(kMenu+788,1);
        Check(!NativeDirectionRelease(command,false,false,events)&&!events&&
              !kernel::R8(kMenu+344+(command-130)*48+25),"every actual menu receiver stops repeats even when native key-up is blocked");
        SeedMenu(vtable);
        Check(NativeDirectionRelease(command,false,false,events)&&events==1,"eligible native direction release still dispatches exactly once");
        Check(kernel::R32(kMenu+340)==UINT32_MAX,"only eligible native release resets the native last-key value");
    }
    // Analogue neutral clears its edge latch before calling the release handler.
    // A transition-blocked release must therefore stop the repeat permanently.
    SeedMenu(0x8201D8C4);
    for(uint32_t offset=344;offset<=680;offset+=48)kernel::W8(kMenu+offset+25,0);
    kernel::W8(kMenu+440+25,1);kernel::W8(kMenu+730,1);kernel::W8(kMenu+761,1);
    kernel::W8(kMenu+730,0);unsigned events=0;
    Check(!NativeDirectionRelease(132,false,false,events),"analogue neutral release remains blocked by native transition timer");
    kernel::W8(kMenu+761,0);
    unsigned repeats=0;
    for(unsigned tick=0;tick<20;++tick)if(ExpiredHorizontalRepeat())++repeats;
    Check(!repeats&&!events&&!kernel::R8(kMenu+730),"neutral input cannot resume repeating after a blocked release");

    // A separate held direction must retain normal native repeat delivery.
    kernel::W8(kMenu+440+25,1);kernel::W8(kMenu+488+25,1);kernel::W8(kMenu+788,1);
    Check(!NativeDirectionRelease(132,false,false,events),"simultaneous opposite hold preserves native release eligibility");
    kernel::W8(kMenu+788,0);
    for(unsigned tick=0;tick<20;++tick)
        Check(ExpiredHorizontalRepeat()==133,"release preserves native repeating events for the still-held opposite direction");

    for(unsigned guard=0;guard<12;++guard) {
        SeedMenu();PPCContext ctx{};ctx.r[3]=kMenu;ctx.r[4]=132;
        if(guard==0)ctx.r[3]=0;
        if(guard==1)ctx.r[3]=kMenu+1;
        if(guard==2)ctx.r[3]=0xFFFFFFFCu;
        if(guard==3)uncommitted_page=kMenu;
        if(guard==4)kernel::W32(kMenu,0x12345678);
        if(guard==5)ctx.r[4]=129;
        if(guard==6)ctx.r[4]=134;
        if(guard==7)ctx.r[4]=37; // GFx key codes are not native command IDs.
        if(guard==8)ctx.r[4]=UINT32_MAX;
        if(guard==9)ctx.r[3]=kMenu+0xF00;
        if(guard==10)kernel::W32(kMenu,0x8201D6BC); // Small callback, not a menu receiver.
        uint8_t before[4096];std::memcpy(before,kernel::g_base+kMenu,sizeof(before));
        uint8_t* saved_base=kernel::g_base;
        if(guard==11)kernel::g_base=nullptr;
        DirectionReleaseHook(ctx);
        kernel::g_base=saved_base;
        Check(!std::memcmp(before,kernel::g_base+kMenu,sizeof(before)),"invalid receiver, class or command leaves guest memory untouched");
    }
    ++passed;std::puts("PASS: native directional releases stop repeats before UI guards without changing dispatch or held directions");
}
void ClassifyGun() {
    PPCContext ctx{};ctx.r[3]=kOutput;ctx.r[4]=kPlayer;sub_82306DD8(ctx,kernel::g_base);
}
void GunObservation(uint32_t component=kComponent) {
    PPCContext ctx;std::memset(&ctx,0xA7,sizeof(ctx));ctx.r[31]=component;
    const auto before=ctx;C2ObserveGunMelee(ctx,kernel::g_base);
    Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"gun readiness observation preserves the complete guest CPU context");
}
void GunCompletion(uint32_t player=kPlayer,uint32_t weapon=kWeapon) {
    PPCContext ctx;std::memset(&ctx,0xA7,sizeof(ctx));ctx.r[30]=player;ctx.r[28]=weapon;
    const auto before=ctx;C2CompleteGunMelee(ctx,kernel::g_base);
    Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"gun dispatch acknowledgement preserves the complete guest CPU context");
}
void PausePacket(bool paused,bool non_save) {
    PPCContext ctx;std::memset(&ctx,0x3C,sizeof(ctx));ctx.r[29]=paused;ctx.r[11]=non_save;
    const auto before=ctx;C2ObserveNativeSavePause(ctx,kernel::g_base);
    Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"pause packet observation preserves entire native context");
}
void PauseQuery(bool paused) {
    hud=paused;PPCContext ctx{};sub_822D3038(ctx,kernel::g_base);
    PPCContext expected;std::memset(&expected,0xA5,sizeof(expected));expected.r[3]=paused;
    Check(!std::memcmp(&ctx,&expected,sizeof(ctx)),"pause query observer preserves original return and every context byte");
}
void Run(const char* label, float pitch, float yaw, bool gameplay, bool query_weapon,
         int melee_expected = -1, uint32_t player = kPlayer, uint32_t output = kOutput) {
    PPCContext ctx{};
    ctx.r[3] = output;
    ctx.r[4] = player;
    sub_82306DD8(ctx, kernel::g_base);
    Check(camera_calls == 1 && hud_calls == 1, "original camera and fresh HUD query each run once");
    Check(consume_calls == 1 && pending.x == 0 && pending.y == 0, "mouse delta consumed even when inactive");
    Check(captured == gameplay, "capture follows current game/menu/loading state");
    Check(!output || (GF(output) == pitch && GF(output + 4) == yaw), label);
    Check(std::memcmp(&ctx, &expected_context, sizeof(ctx)) == 0,
          "HUD and weapon helper queries preserve all original camera context bytes");
    Check(weapon_calls == unsigned(query_weapon), "weapon queried only on enabled input path");
    Check(!query_weapon || queried_weapon == kWeapon, "melee predicate receives current weapon, not player");
    Check(melee_expected < 0 ? melee_calls == 0 : melee_calls == 1 && melee == bool(melee_expected),
          "weapon classification reaches backend");
    ++passed;
    std::printf("PASS: %s\n", label);
}
}

int main() {
    kernel::g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, size_t{1} << 32, MEM_RESERVE, PAGE_NOACCESS));
    Check(kernel::g_base != nullptr, "reserve isolated 4 GB guest address space");
    for (uint32_t page : kPages)
        Check(VirtualAlloc(kernel::g_base + page, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr,
              "commit test guest page");

    CampaignWalkCases();
    RifleScopeCases();
    DirectionCases();

    for(bool dedicated:{false,true})for(bool blocked:{false,true})for(bool exact_site:{false,true}) {
        Reset();ClassifyGun();dedicated_request=dedicated;gun_mode_blocked=blocked;
        native_mode_caller=exact_site?0x823B0610:0x823B0508;
        GunCompletion();PPCContext ctx{};ctx.r[3]=kWeapon;
        sub_823B0468(ctx,kernel::g_base);
        Check(native_mode_result==uint32_t(blocked&&!(dedicated&&exact_site)),
              "only dedicated gun melee bypasses the exact standing restriction; LMB and other mode queries remain native");
        Check(!active_gun_bash&&!pending_gun_bash,"dispatch authorization ends when native weapon returns");
        ctx.r[3]=kWeapon;sub_823B0468(ctx,kernel::g_base);
        Check(native_mode_result==uint32_t(blocked),"subsequent ordinary fire cannot reuse the dedicated authorization");
    }
    for(bool server:{false,true}) {
        Reset();ClassifyGun();dedicated_request=true;gun_mode_blocked=true;GunCompletion();
        if(server)kernel::W32(0x829644F8,0);
        PPCContext ctx{};ctx.r[3]=server?kWeapon:kWeapon+4;sub_823B0468(ctx,kernel::g_base);
        Check(native_mode_result==1&&!pending_gun_bash&&!active_gun_bash,"server context and other weapons cannot consume a local standing override");
    }
    ++passed;std::puts("PASS: standing gun melee is scoped to one dedicated local dispatch and exact mode gate");

    Reset();kernel::W32(kComponent+1584,12);GunObservation();GunCompletion();
    Check(!observed_ready&&!gun_completions,"native modifier alone cannot authorize an unclassified firearm");
    for(uint32_t modifier:{0u,11u,12u,13u,UINT32_MAX}) {
        Reset();ClassifyGun();kernel::W32(kComponent+1584,modifier);GunObservation();
        Check(gun_observations==2&&observed_player==kPlayer&&observed_weapon==kWeapon&&observed_ready==(modifier==11||modifier==12),
              "native readiness accepts running and permitted hook attacks for the current local firearm");
        Check(kernel::R32(kComponent+1584)==modifier,"readiness observer never forces native attack state");
        GunCompletion();Check(gun_completions==1&&completed_player==kPlayer&&completed_weapon==kWeapon,
              "exact native weapon dispatch acknowledges its player and weapon");
    }
    Reset();ClassifyGun();kernel::W32(kComponent+1584,12);gun_mode_blocked=true;GunObservation();
    Check(observed_ready,"native hook authorizes dedicated standing gun melee in multiplayer");
    kernel::W32(kComponent+1584,11);GunObservation();
    Check(observed_ready,"multiplayer running gun melee remains available under native hook restriction");
    kernel::W32(kComponent+1584,0);GunObservation();
    Check(!observed_ready,"stopping the native running attack withdraws fire authorization");
    kernel::W32(kComponent+1584,12);
    gun_mode_blocked=false;GunObservation();Check(observed_ready,"allowed native mode retains gun melee");
    for(unsigned guard=0;guard<21;++guard) {
        Reset();ClassifyGun();kernel::W32(kComponent+1584,12);
        if(guard==0)kernel::W32(0x82936328,1);
        if(guard==1)kernel::W8(0x829363E4,1);
        if(guard==2)simulation_paused.store(true);
        if(guard==3)kernel::W8(kPlayer+371,1);
        if(guard==4)kernel::W8(kPlayer+552,1);
        if(guard==5)kernel::W32(kManager+4,kPlayer+4);
        if(guard==6)kernel::W8(kManager+60,0);
        if(guard==7)kernel::W32(kInventory+464,UINT32_MAX);
        if(guard==8)kernel::W32(kInventory+472,kWeapon+4);
        if(guard==9)kernel::W32(kInventory+472,0);
        if(guard==10)kernel::W32(kPlayer+200,0xFFFFFFFC);
        if(guard==11)kernel::W32(kPlayer+260,kManager+1);
        if(guard==12)uncommitted_page=kPlayer;
        if(guard==13)uncommitted_page=kInventory;
        if(guard==14)uncommitted_page=kWeapon;
        if(guard==15)uncommitted_page=0x82936000;
        if(guard==16)uncommitted_page=0x82934000;
        if(guard==17)kernel::W32(kManager+604,kPlayer+4);
        if(guard==18)kernel::W32(0x829644F8,0);
        if(guard==19) {weapon_melee=true;ClassifyGun();}
        if(guard==20) {kernel::W32(kInventory+472,kWeapon+4);ClassifyGun();kernel::W32(kInventory+472,kWeapon);}
        GunObservation();GunCompletion();
        Check(!observed_ready&&!gun_completions,"invalid ownership, context or weapon classification cannot authorize or complete gun melee");
    }
    Reset();ClassifyGun();kernel::W32(kComponent+1584,12);kernel::W32(kPlayer+216,kComponent+4);GunObservation();
    Check(gun_observations==2&&!observed_player&&!observed_ready,"detached local attack component invalidates native readiness");
    for(uint32_t component:{0u,kComponent+1,0xFFFFFFFCu}) {Reset();ClassifyGun();GunObservation(component);Check(gun_observations==1,"invalid attack pointers never reach the input sequencer");}
    Reset();ClassifyGun();GunCompletion(kPlayer,kWeapon+4);GunCompletion(kPlayer+4,kWeapon);
    Check(!gun_completions,"other player or weapon dispatches cannot consume the pending shortcut");
    Reset();ClassifyGun();kernel::W32(kComponent+1584,12);GunObservation();
    ClassifyGun();Check(observed_ready&&gun_observations==2,"unchanged camera classification preserves a current native authorization");
    kernel::W32(kInventory+472,kWeapon+4);ClassifyGun();
    Check(!observed_ready&&observed_weapon==kWeapon+4&&gun_observations==3,
          "camera weapon replacement invalidates host authorization before the next modifier callback");
    hud=true;ClassifyGun();
    Check(!observed_player&&!observed_weapon&&!observed_ready&&gun_observations==4,
          "camera input loss clears classified identity immediately");
    ++passed;std::puts("PASS: native gun-melee readiness and dispatch observe exact classified ownership without guest writes");

    for(uint8_t loading : {uint8_t(0),uint8_t(1)}) {
        Reset();kernel::W8(0x829363E4,loading);
        PPCContext ctx;std::memset(&ctx,0x3C,sizeof(ctx));
        ctx.r[30]=5;ctx.r[31]=0x82935E60;ctx.r[11]=1;
        const auto before=ctx;
        const bool skip=C2SkipCheckpointLoadingFlag(ctx,kernel::g_base);
        Check(skip,"all checkpoints use the shared operation5 loading-store bypass");
        Check(!std::memcmp(&ctx,&before,sizeof(ctx)),"checkpoint loading bypass preserves every native CPU context byte");
        // The exact instruction being bypassed is stb r11,1412(r31). The
        // optional fixture mode reproduces that original store without a hook.
        if(!skip||std::getenv("C2_TEST_CHECKPOINT_NATIVE_STORE"))
            kernel::W8(uint32_t(ctx.r[31])+1412,uint8_t(ctx.r[11]));
        Check(kernel::R8(0x829363E4)==loading,"checkpoint bypass does not set or clear existing loading state");
        condemned2::RefreshGameplayInput();
        Check(captured==!loading,"checkpoint remains gameplay while a real pre-existing load still blocks input");
    }
    for(uint32_t operation : {0u,1u,2u,3u,4u,6u,0xFFFFFFFFu}) {
        Reset();PPCContext ctx;std::memset(&ctx,0x5A,sizeof(ctx));ctx.r[30]=operation;ctx.r[31]=0x82935E60;
        const auto before=ctx;
        Check(!C2SkipCheckpointLoadingFlag(ctx,kernel::g_base),"other save operations retain the native instruction");
        Check(!std::memcmp(&ctx,&before,sizeof(ctx))&&!kernel::R8(0x829363E4),"rejected operation changes neither context nor memory");
    }
    for(uint32_t manager : {0u,0x82935E61u,0x82935E64u,0xFFFFFFFFu}) {
        Reset();PPCContext ctx;std::memset(&ctx,0xA5,sizeof(ctx));ctx.r[30]=5;ctx.r[31]=manager;
        const auto before=ctx;
        Check(!C2SkipCheckpointLoadingFlag(ctx,kernel::g_base),"unexpected interface owner retains the native instruction");
        Check(!std::memcmp(&ctx,&before,sizeof(ctx))&&!kernel::R8(0x829363E4),"rejected owner changes neither context nor memory");
    }
    ++passed;std::puts("PASS: shared checkpoint loading-store bypass preserves genuine loads and native context");

    Reset();PauseQuery(false);Check(captured,"client is active before checkpoint save");
    kernel::W8(kServer+0xACBC,1);kernel::W32(kServer+0xACC0,0x200);
    PauseQuery(true);
    Check(!captured&&save_only_mode,"exact server save pause is classified before a missing or delayed client packet");
    kernel::W8(kServer+0xACBC,0);kernel::W32(kServer+0xACC0,0);
    condemned2::RefreshGameplayInput();
    Check(save_only_mode,"server completion preserves snapshot until client timer resumes without a packet");
    PauseQuery(false);
    Check(captured&&!save_only_mode&&save_pause.load()==SavePause::None,"client paused-to-running transition clears server-derived save cause");
    PauseQuery(true);Check(!save_only_mode,"missing packet recovery cannot classify a later unrelated pause");

    Reset();PauseQuery(false);kernel::W8(kServer+0xACBC,1);kernel::W32(kServer+0xACC0,0x200);
    kernel::W32(0x829644F8,0x87654320);PausePacket(true,false);
    Check(save_pause.load()==SavePause::None,"non-client packet observation remains ignored");
    kernel::W32(0x829644F8,kernel::R32(0x82932814));PauseQuery(true);
    Check(save_only_mode,"client query recovers exact save reason when packet was observed in another context");

    Reset();PauseQuery(false);kernel::W8(kServer+0xACBC,1);kernel::W32(kServer+0xACC0,0x200);
    PauseQuery(true);PausePacket(true,false);PauseQuery(true);
    Check(save_only_mode,"client packet arriving after first paused query retains existing save snapshot");
    kernel::W8(kServer+0xACBC,0);kernel::W32(kServer+0xACC0,0);PauseQuery(false);
    Check(captured&&!save_only_mode&&save_pause.load()==SavePause::None,"delayed packet also clears on actual client resume");

    for(unsigned guard=0;guard<12;++guard) {
        Reset();PauseQuery(false);kernel::W8(kServer+0xACBC,1);kernel::W32(kServer+0xACC0,0x200);
        if(guard==0)kernel::W8(kServer+0xACBC,0);
        if(guard==1)kernel::W8(kServer+0xACBC,2);
        if(guard==2)kernel::W32(kServer+0xACC0,0);
        if(guard==3)kernel::W32(kServer+0xACC0,0x240);
        if(guard==4)kernel::W32(kServer+0xACC0,0x40);
        if(guard==5)kernel::W32(0x82936328,1);
        if(guard==6)kernel::W8(0x829363E4,1);
        if(guard==7)kernel::W32(0x8294C9F8,kServer+1);
        if(guard==8)kernel::W32(0x8294C9F8,0);
        if(guard==9)kernel::W32(0x8294C9F8,0xFFFFF000);
        if(guard==10)uncommitted_page=kServer+0xA000;
        if(guard==11)uncommitted_page=0x8294C000;
        PauseQuery(true);Check(!save_only_mode,"server fallback rejects non-save/non-paused/inactive/loading or invalid authority");
    }
    for(unsigned guard=0;guard<4;++guard) {
        Reset();PauseQuery(false);kernel::W8(kServer+0xACBC,1);kernel::W32(kServer+0xACC0,0x200);
        if(guard==0)kernel::W32(0x829644F8,0x87654320);
        if(guard==1)kernel::W32(0x82932814,0);
        if(guard==2)uncommitted_page=0x82964000;
        if(guard==3)uncommitted_page=0x82932000;
        PauseQuery(true);
        Check(captured&&!simulation_paused.load()&&save_pause.load()==SavePause::None,"server or unknown query cannot seed fallback or change input ownership");
    }
    ++passed;std::puts("PASS: missing and delayed checkpoint packet recovery uses exact server authority");

    Reset();kernel::W32(kServer+0xACC0,0x200);PausePacket(true,false);
    PauseQuery(false);Check(!save_only_mode,"packet before client timer update cannot start save input pause early");
    PauseQuery(true);Check(!captured&&save_only_mode,"actual client pause retains exact save-packet classification");
    kernel::W32(kServer+0xACC0,0);condemned2::RefreshGameplayInput();
    Check(save_only_mode,"server save completion cannot cancel still-paused client movement snapshot");
    PausePacket(false,true);condemned2::RefreshGameplayInput();
    Check(save_only_mode,"resume packet retains save reason until client timer actually resumes");
    PauseQuery(false);Check(captured&&!save_only_mode&&save_pause.load()==SavePause::None,"unpaused client query completes save recovery and clears cause");
    PauseQuery(true);Check(!save_only_mode,"later unrelated timer pause cannot reuse completed save cause");
    for(unsigned reason=0;reason<10;++reason) {
        Reset();PausePacket(true,false);PauseQuery(true);Check(save_only_mode,"save classification is independent of cleared server save bit");
        if(reason==0)PausePacket(true,true);
        if(reason==1)kernel::W32(kServer+0xACC0,0x201);
        if(reason==2)kernel::W32(0x82936328,1);
        if(reason==3)kernel::W8(0x829363E4,1);
        if(reason==4)kernel::W32(0x8294C9F8,kServer+1);
        if(reason==5)uncommitted_page=kServer+0xA000;
        if(reason==6)kernel::W32(0x8294C9F8,0);
        if(reason==7)kernel::W32(0x8294C9F8,0xFFFFF000);
        if(reason==8)uncommitted_page=0x8294C000;
        if(reason==9)kernel::W32(kServer+0xACC0,0x400);
        condemned2::RefreshGameplayInput();Check(!save_only_mode,"ordinary pause/frontend/loading or invalid manager cancels save recovery");
    }
    for(unsigned guard=0;guard<4;++guard) {
        Reset();captured=true;simulation_paused.store(false);
        if(guard==0)kernel::W32(0x829644F8,0x87654320);
        if(guard==1)kernel::W32(0x82932814,0);
        if(guard==2)uncommitted_page=0x82964000;
        if(guard==3)uncommitted_page=0x82932000;
        PausePacket(true,false);PauseQuery(true);
        Check(captured&&!simulation_paused.load()&&save_pause.load()==SavePause::None,"server/unknown-context pause cannot change host input ownership");
    }
    ++passed;std::puts("PASS: client save-only packet lifetime, delayed timers, server callers and cancellation guards");

    Reset();captured=true;hud=true;kernel::W32(0x829644F8,0x87654320);
    Run("non-client camera query preserves host ownership and drains mouse without injection",1.5f,-2,true,false);

    Reset(); Run("additive pitch/yaw and firearm classification", 2.25f, -1.0f, true, true, false);
    const uint8_t expected_bytes[] = {0x40, 0x10, 0, 0, 0xBF, 0x80, 0, 0};
    Check(std::memcmp(kernel::g_base + kOutput, expected_bytes, sizeof(expected_bytes)) == 0,
          "mouse output is guest big-endian float data");
    Reset(); invert = true; Run("host invert changes pitch only", 0.75f, -1.0f, true, true, false);
    Reset(); pending = {}; Run("zero delta preserves original look", 1.5f, -2.0f, true, true, false);
    Reset(); kernel::W8(kPlayer + 371, 1); Run("cleared original suppression flag still blocks injection", 0, 0, true, false);
    Check(kernel::R8(kPlayer + 371) == 0, "original suppression clear preserved");
    Reset(); kernel::W8(kPlayer + 552, 1); Run("persistent original suppression flag blocks injection", 0, 0, true, false);
    Reset(); kernel::W32(0x82936328, 1); Run("frontend rejects and drains mouse", 1.5f, -2, false, false);
    Reset(); hud = true; Run("current HUD menu rejects and drains mouse", 1.5f, -2, false, false);
    Reset(); kernel::W8(0x829363E4, 1); Run("loading rejects and drains mouse", 1.5f, -2, false, false);
    Reset(); kernel::W32(kPlayer + 260, 0); Run("missing manager rejects injection", 1.5f, -2, true, false);
    Reset(); kernel::W32(kManager + 4, kPlayer + 4); Run("wrong manager owner rejects injection", 1.5f, -2, true, false);
    Reset(); kernel::W8(kManager + 60, 0); Run("disabled manager rejects injection", 1.5f, -2, true, false);
    Reset(); Run("null player rejects injection", 0, 0, true, false, -1, 0);
    Reset(); Run("null output rejects injection", 0, 0, true, false, -1, kPlayer, 0);
    Reset(); weapon_melee = true; Run("current melee weapon classification", 2.25f, -1, true, true, true);
    Reset(); kernel::W32(kInventory + 464, 0xFFFFFFFF); Run("inactive weapon index defaults to unarmed melee", 2.25f, -1, true, false, true);
    Reset(); kernel::W32(kInventory + 472, 0); Run("null current weapon defaults to unarmed melee", 2.25f, -1, true, false, true);
    Reset(); kernel::W32(kPlayer + 200, 0); Run("missing inventory defaults to unarmed melee", 2.25f, -1, true, false, true);

    for (bool menu : {true, false}) {
        Reset(); hud = menu;
        PPCContext ctx{};
        sub_822D3038(ctx, kernel::g_base);
        Check(hud_calls == 1 && camera_calls == 0 && consume_calls == 0 && weapon_calls == 0,
              "standalone HUD hook calls only its original");
        Check(ctx.r[3] == uint64_t(menu) && ctx.r[4] == 0xA5A5A5A5A5A5A5A5ull && captured == !menu,
              "standalone HUD hook preserves return/context and updates capture");
        // A later camera call must refresh the observed menu, rather than retain stale state.
        hud = !menu;
        hud_calls = 0;
        Run(menu ? "fresh query clears stale menu observation" : "fresh query sees newly opened menu",
            menu ? 2.25f : 1.5f, menu ? -1.0f : -2.0f, menu, menu, menu ? 0 : -1);
    }
    Reset(); simulation_paused.store(false); captured = true;
    kernel::W32(0x82936328,1);
    condemned2::RefreshGameplayInput();
    Check(!captured && camera_calls==0 && hud_calls==0 && consume_calls==0,
          "frontend draw releases stale gameplay capture after camera and HUD callbacks stop");
    kernel::W32(0x82936328,2);condemned2::RefreshGameplayInput();
    Check(captured,"retained frontend movie cannot release capture while authoritative title state is gameplay");
    simulation_paused.store(true);condemned2::RefreshGameplayInput();
    Check(!captured,"draw refresh preserves observed native HUD menu exclusion");
    simulation_paused.store(false);kernel::W8(0x829363E4,1);condemned2::RefreshGameplayInput();
    Check(!captured,"draw refresh preserves native loading exclusion");
    ++passed;
    std::puts("PASS: draw refresh handles stopped player callbacks and retained frontend aliases");
    Reset();kernel::W32(kPlayer+0xF70,0x12345678);condemned2::RefreshTutorialInput();
    Check(tutorial_active,"blocking tutorial comes from exact native local player command");
    kernel::W32(kPlayer+0xF70,0);condemned2::RefreshTutorialInput();Check(!tutorial_active,"native dismissal clear is observed without camera or HUD callback");
    for(unsigned slot=0;slot<4;++slot){Reset();kernel::W32(kManager+604,0);kernel::W32(kManager+604+slot*4,kPlayer);kernel::W32(kPlayer+0xF70,1);condemned2::RefreshTutorialInput();Check(tutorial_active,"exact first-nonzero local player lookup supports every native array slot");}
    Reset();kernel::W32(kManager+608,kWeapon);kernel::W32(kWeapon+0xF70,1);condemned2::RefreshTutorialInput();Check(!tutorial_active,"later player's tutorial cannot override first native local player");
    for(int guard=0;guard<8;++guard){Reset();kernel::W32(kPlayer+0xF70,1);
        if(guard==0)kernel::W32(0x82936328,1);if(guard==1)kernel::W8(0x829363E4,1);if(guard==2)kernel::W32(0x829343AC,0);
        if(guard==3)kernel::W32(0x829343AC,0xFFFFFFFC);if(guard==4)kernel::W32(kManager+604,0xFFFFFFFC);
        if(guard==5)uncommitted_page=kPlayer;if(guard==6)uncommitted_page=kManager;if(guard==7)kernel::W32(kManager+604,kPlayer+1);
        condemned2::RefreshTutorialInput();Check(!tutorial_active,"invalid/inactive/loading tutorial context safely clears input remap");}
    auto* memory=kernel::g_base;kernel::g_base=nullptr;condemned2::RefreshTutorialInput();Check(!tutorial_active,"preboot input cannot read absent guest memory");kernel::g_base=memory;
    ++passed;std::puts("PASS: authoritative blocking tutorial refresh, local-player identity and range guards");
    Reset();
    Check(!condemned2::FullscreenVideoActive(),"ordinary gameplay is not a fullscreen movie");
    kernel::W8(0x829361D8,1);
    Check(condemned2::FullscreenVideoActive(),"attract movie owns presentation despite retained menu timeline");
    kernel::W8(0x829361D8,0);kernel::W32(0x829363CC,kWeapon);
    Check(condemned2::FullscreenVideoActive(),"native gameplay fullscreen handle identifies the intro movie");
    kernel::W32(0x829363CC,0);
    Check(!condemned2::FullscreenVideoActive(),"cleared gameplay movie handle restores normal presentation");
    constexpr uint32_t frontend=0x82935E68;
    for(uint32_t layer=0;layer<4;++layer) {
        Reset();kernel::W32(0x82936328,1);
        const auto type=frontend+56+24*layer,handle=frontend+172+24*layer;
        kernel::W32(type,3);
        Check(!condemned2::FullscreenVideoActive(),"unopened or failed frontend video cannot hide the cursor");
        kernel::W32(handle,kWeapon);
        Check(condemned2::FullscreenVideoActive(),"live fullscreen logo or Extras video is recognized in every layer");
        kernel::W8(frontend+252,1);
        Check(!condemned2::FullscreenVideoActive(),"disabled frontend presentation does not own cursor");
        kernel::W8(frontend+252,0);kernel::W32(0x82936328,2);
        Check(!condemned2::FullscreenVideoActive(),"retained frontend video slots cannot suppress gameplay menus");
        kernel::W32(0x82936328,1);kernel::W32(type,1);
        Check(!condemned2::FullscreenVideoActive(),"interactive GFx movie is not a video");
        kernel::W32(type,2);
        Check(!condemned2::FullscreenVideoActive(),"still-image frontend layer is not a video");
    }
    Reset();kernel::W8(kPlayer+371,1);
    Check(!condemned2::FullscreenVideoActive(),"interactive camera suppression is not mistaken for an FMV");
    uncommitted_page=0x82936000;
    Check(!condemned2::FullscreenVideoActive(),"unmapped native presentation state is ignored");
    memory=kernel::g_base;kernel::g_base=nullptr;
    Check(!condemned2::FullscreenVideoActive(),"preboot cursor refresh cannot access missing guest memory");kernel::g_base=memory;
    ++passed;std::puts("PASS: exact fullscreen FMV ownership across frontend and gameplay, shutdown and invalid memory");
    Reset();condemned2::ObservePlayerMenu(kMenu,true);condemned2::RefreshGameplayInput();
    Check(!captured && !simulation_paused.load(),"visible multiplayer menu owns mouse while simulation continues");
    condemned2::ObservePlayerMenu(kMenu+4,false);condemned2::RefreshGameplayInput();
    Check(!captured,"unrelated movie cannot clear active player menu");
    condemned2::ObservePlayerMenu(kMenu,false);condemned2::RefreshGameplayInput();
    Check(captured,"closing owning player menu restores gameplay immediately");
    condemned2::ObservePlayerMenu(kMenu,true);player_menu_until.store(app::HostTicks()-1);condemned2::RefreshGameplayInput();
    Check(captured,"disappearing player movie cannot retain input ownership indefinitely");
    ++passed;std::puts("PASS: multiplayer menu input ownership, close and expiry");
    Check(VirtualFree(kernel::g_base, 0, MEM_RELEASE) != 0, "release isolated guest address space");
    std::printf("%u native input hook cases passed\n", passed);
}
