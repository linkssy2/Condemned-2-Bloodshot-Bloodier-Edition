#include "xdk/hle.h"
#include "campaign_player.h"
#include "common/input.h"
#include "input_hooks.h"
#include "app/host_window.h"

#include <atomic>
#include <bit>
#include <cstdlib>

PPC_EXTERN_FUNC(__imp__sub_82306DD8);
PPC_EXTERN_FUNC(__imp__sub_822D3038);
PPC_EXTERN_FUNC(__imp__sub_82302DB0);
PPC_EXTERN_FUNC(__imp__sub_826B74B8);
PPC_EXTERN_FUNC(__imp__sub_823B0468);

namespace {
std::atomic<bool> simulation_paused{false};
std::atomic<uint32_t> player_menu_owner{0};
std::atomic<uint64_t> player_menu_until{0};
std::atomic<uint64_t> gun_melee_firearm{0};
thread_local uint32_t pending_gun_bash=0, active_gun_bash=0;
enum class SavePause { None, Paused, Resuming };
std::atomic<SavePause> save_pause{SavePause::None};
bool TraceInput() {
    static const bool enabled = diag::Requested("C2_INPUT_TRACE");
    return enabled;
}

bool Gameplay() {
    return kernel::R32(0x82936328) == 2 && kernel::R8(0x829363E4) == 0 &&
           !simulation_paused.load(std::memory_order_relaxed) &&
           app::HostTicks() >= player_menu_until.load(std::memory_order_relaxed);
}
bool InputRange(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
bool ClientInputContext() {
    // Exact 826A1880 context0. Server callers query a separate simulation timer.
    return InputRange(0x829644F8,4) && InputRange(0x82932814,4) &&
        kernel::R32(0x82932814) && kernel::R32(0x829644F8)==kernel::R32(0x82932814);
}
uint32_t PrimaryInputPlayer() {
    if(!InputRange(0x829343AC,4))return 0;
    const uint32_t manager=kernel::R32(0x829343AC);
    if(!manager||(manager&3)||manager>UINT32_MAX-620||!InputRange(manager+604,16))return 0;
    // Exact 822CFE88/822DCCA8 local-player lookup; the first nonnull entry wins.
    for(uint32_t offset=604;offset<620;offset+=4)
        if(const uint32_t entry=kernel::R32(manager+offset))return (entry&3)?0:entry;
    return 0;
}
bool LocalInputPlayer(uint32_t player) {
    return player && PrimaryInputPlayer()==player;
}
void PublishGunMeleeWeapon(uint32_t player,uint32_t weapon) {
    const uint64_t identity=player&&weapon?(uint64_t(player)<<32)|weapon:0;
    if(gun_melee_firearm.exchange(identity,std::memory_order_relaxed)!=identity)
        condemned2::ObserveGunMelee(identity?player:0,identity?weapon:0,false);
}
uint32_t GunMeleeWeapon(uint32_t player) {
    if(!InputRange(0x82936328,4)||!InputRange(0x829363E4,1)||!Gameplay()||
       !InputRange(player,553)||kernel::R8(player+371)||kernel::R8(player+552))return 0;
    const uint32_t input=kernel::R32(player+260),inventory=kernel::R32(player+200);
    if(!input||(input&3)||!InputRange(input,61)||kernel::R32(input+4)!=player||!kernel::R8(input+60)||
       !inventory||(inventory&3)||!InputRange(inventory,476)||kernel::R32(inventory+464)==UINT32_MAX)return 0;
    const uint32_t weapon=kernel::R32(inventory+472);
    if(!weapon||(weapon&3)||!InputRange(weapon,528))return 0;
    return gun_melee_firearm.load(std::memory_order_relaxed)==((uint64_t(player)<<32)|weapon)?weapon:0;
}
void ObserveSimulationPause(bool paused) {
    const bool was_paused=simulation_paused.exchange(paused,std::memory_order_relaxed);
    if (!paused) {
        auto expected=save_pause.load(std::memory_order_relaxed);
        // Complete the save cause on the actual timer transition even when
        // packet classification was unavailable, while retaining an early
        // packet that arrives before the timer has first become paused.
        if(was_paused||expected==SavePause::Resuming)
            save_pause.compare_exchange_strong(expected,SavePause::None);
    }
}
bool SaveOnlyPause() {
    if (!InputRange(0x82936328,4) || !InputRange(0x829363E4,1) ||
        kernel::R32(0x82936328)!=2 || kernel::R8(0x829363E4)) {
        save_pause.store(SavePause::None,std::memory_order_relaxed);
        return false;
    }
    if (!simulation_paused.load(std::memory_order_relaxed) ||
        !InputRange(0x8294C9F8,4)) return false;
    const uint32_t server=kernel::R32(0x8294C9F8);
    if(!server||(server&3)||server>UINT32_MAX-0xACC4||
       !InputRange(server+0xACBC,8))return false;
    const uint32_t reasons=kernel::R32(server+0xACC0);
    // 8243AE90/8243C378 expose the native paused byte and reason mask. Some
    // checkpoints expose the pause before a packet classification is available.
    // Classify that first query before the backend clears the held keys.
    if(kernel::R8(server+0xACBC)==1&&reasons==0x200)
        save_pause.store(SavePause::Paused,std::memory_order_relaxed);
    // The client save-pause packet can arrive after server reason0x200 clears.
    // Any additional server reason still cancels held movement immediately.
    return save_pause.load(std::memory_order_relaxed)!=SavePause::None &&
        (reasons&~0x200u)==0;
}
bool BlockingTutorial() {
    if(!InputRange(0x82936328,4)||!InputRange(0x829363E4,1)||
       kernel::R32(0x82936328)!=2||kernel::R8(0x829363E4))return false;
    const uint32_t player=PrimaryInputPlayer();
    // 8231765C stores this blocking command; 823058C8 clears it on dismiss.
    return player&&player<=UINT32_MAX-0xF74&&InputRange(player+0xF70,4)&&kernel::R32(player+0xF70)!=0;
}
}

// Native release guards can reject key-up after its analogue edge latch clears.
// Stop only that direction's repeat timer before either guard; keep UI dispatch.
void C2ReleaseMenuDirection(PPCContext& ctx,uint8_t*) {
    const uint32_t owner=uint32_t(ctx.r[3]),command=uint32_t(ctx.r[4]);
    if(command<130||command>133||!owner||(owner&3)||!InputRange(owner,514))return;
    const uint32_t vtable=kernel::R32(owner);
    if(vtable!=0x8201D944&&vtable!=0x8201B71C&&vtable!=0x8201D8C4)return;
    const uint32_t timer=owner+344+(command-130)*48;
    for(uint32_t offset=8;offset<24;offset+=4)kernel::W32(timer+offset,0);
    kernel::W8(timer+24,0);kernel::W8(timer+25,0);
}

// A save can restore a melee zoom record (8236BCF8) without the sync action
// that clears it. In idle phase 3 this makes 823C3908 reject every aim attempt.
void C2RecoverRifleScope(PPCContext& ctx,uint8_t*) {
    using kernel::R32;
    const auto valid=[](uint32_t p,uint32_t size){return !(p&3)&&InputRange(p,size);};
    const uint32_t zoom=uint32_t(ctx.r[3]);
    if(!valid(zoom,309)||R32(zoom)!=0x820219D8||R32(zoom+204)!=3||
       !kernel::R8(zoom+200)||!kernel::R8(zoom+308))return;
    const uint32_t player=R32(zoom+4);
    if(!valid(player,312)||R32(player+212)!=zoom)return;
    const uint32_t equipment=R32(player+236);
    if(!valid(equipment,224))return;
    const uint32_t scripted=R32(equipment+220);
    if(!valid(scripted,24))return;
    constexpr uint32_t GrabZoom=0x49906517,StrikeZoom=0xD8FF3ADD,RifleAssault=0xDB1C5767;
    const uint32_t key=R32(scripted+20),weapon=R32(equipment+204);
    if((key!=GrabZoom&&key!=StrikeZoom)||!valid(weapon,24)||R32(weapon+20)!=RifleAssault)return;
    const uint32_t character=R32(player+308);
    if(!valid(character,2260)||R32(character+2256)||!ClientInputContext()||!LocalInputPlayer(player)||
       !InputRange(0x82936328,4)||!InputRange(0x829363E4,1)||!Gameplay()||!InputRange(0x82938A58,4))return;
    const uint32_t connection=R32(0x82938A58);
    if(valid(connection,0x29C)&&R32(connection)==0x8201A5A0&&R32(connection+0x298)==4)
        kernel::W32(equipment+220,0);
}

// Observe only after the native attack update has selected its modifier.
void C2ObserveGunMelee(PPCContext& ctx,uint8_t*) {
    if(!ClientInputContext())return;
    const uint32_t component=uint32_t(ctx.r[31]);
    if(!component||(component&3)||!InputRange(component,1588))return;
    const uint32_t player=kernel::R32(component+4);
    if(!LocalInputPlayer(player))return;
    const uint32_t weapon=GunMeleeWeapon(player);
    if(!weapon||kernel::R32(player+216)!=component) {condemned2::ObserveGunMelee(0,0,false);return;}
    const uint32_t modifier=kernel::R32(component+1584);
    condemned2::ObserveGunMelee(player,weapon,modifier==11||modifier==12);
}

// This site is reached only when native Fire dispatches to the current weapon.
void C2CompleteGunMelee(PPCContext& ctx,uint8_t*) {
    pending_gun_bash=0;
    if(!ClientInputContext())return;
    const uint32_t player=uint32_t(ctx.r[30]),weapon=uint32_t(ctx.r[28]);
    if(LocalInputPlayer(player)&&weapon&&GunMeleeWeapon(player)==weapon&&
       condemned2::CompleteGunMelee(player,weapon)) pending_gun_bash=weapon;
}

// The dispatch hook above immediately precedes this call; scope its one-shot
// authorization to this weapon invocation, including early exits and nesting.
PPC_FUNC(sub_823B0468) {
    const uint32_t request=pending_gun_bash;
    pending_gun_bash=0;
    struct Restore { uint32_t prior; ~Restore(){active_gun_bash=prior;} } restore{active_gun_bash};
    active_gun_bash=request==uint32_t(ctx.r[3])?request:0;
    __imp__sub_823B0468(ctx,base);
}

PPC_FUNC(sub_826B74B8) {
    const bool standing_bash=active_gun_bash&&uint32_t(ctx.lr)==0x823B0610&&ClientInputContext();
    __imp__sub_826B74B8(ctx,base);
    // Only the hook-attack restriction changes; native CS_Attack still owns
    // animation, damage and replication. All other mode queries stay native.
    if(standing_bash) {
        if(ctx.r[3]&&TraceInput())LOGR("gun melee: dedicated standing attack accepted weapon=%08X",active_gun_bash);
        ctx.r[3]=0;
    }
}

// 822D1620: r29 is native paused; r11 is the packet's non-save pause bit.
// Retain the save classification while the resume packet updates its timers.
void C2ObserveNativeSavePause(PPCContext& ctx, uint8_t*) {
    if (!ClientInputContext()) return;
    if (ctx.r[29]) save_pause.store(ctx.r[11]?SavePause::None:SavePause::Paused);
    else {
        auto expected=SavePause::Paused;
        save_pause.compare_exchange_strong(expected,SavePause::Resuming);
    }
}

// The shared checkpoint-preparation path alone writes loading here. Skip that
// store without clearing an existing loading state or changing the save flow.
bool C2SkipCheckpointLoadingFlag(PPCContext& ctx, uint8_t*) {
    return uint32_t(ctx.r[30])==5 && uint32_t(ctx.r[31])==0x82935E60;
}

namespace condemned2 {
void ObservePlayerMenu(uint32_t movie, bool active) {
    if (active) {
        player_menu_owner.store(movie);
        // Multiplayer menus leave the simulation running. Expire ownership if
        // their movie disappears without another display callback.
        player_menu_until.store(app::HostTicks()+250);
    } else if (player_menu_owner.load()==movie) {
        player_menu_until.store(0);
        player_menu_owner.store(0);
    }
}
bool FullscreenVideoActive() {
    // Attract keeps its menu timeline alive; gameplay movies use the separate
    // fullscreen handle tested by 82327CE8, not camera/input suppression.
    if (InputRange(0x829361D8,1) && kernel::R8(0x829361D8)) return true;
    if (!InputRange(0x82936328,4)) return false;
    const uint32_t state = kernel::R32(0x82936328);
    // 82367648 draws each live type-3 frontend layer as a full-window movie.
    constexpr uint32_t frontend = 0x82935E68;
    if (state==1 && InputRange(frontend,256) && !kernel::R8(frontend+252))
        for (uint32_t layer=0; layer<4; ++layer)
            if (kernel::R32(frontend+56+24*layer)==3 && kernel::R32(frontend+172+24*layer)) return true;
    return state==2 && InputRange(0x829363CC,4) && kernel::R32(0x829363CC)!=0;
}
uint32_t CampaignWalkPlayer() {
    // A campaign server player can stay alive while a movie or scripted camera owns input.
    const uint32_t identity=campaign::Player();
    if(!identity||!Gameplay()||FullscreenVideoActive())return 0;
    const uint32_t player=PrimaryInputPlayer();
    if(!InputRange(player,0xF74)||kernel::R32(player+320)!=1||kernel::R8(player+371)||
       kernel::R32(player+376)||kernel::R8(player+552)||kernel::R32(player+0xF70))return 0;
    const uint32_t camera=kernel::R32(player+208),input=kernel::R32(player+260);
    if((camera&3)||!InputRange(camera,608)||kernel::R32(camera+4)!=player||kernel::R32(camera+604)||
       (input&3)||!InputRange(input,61)||kernel::R32(input+4)!=player||!kernel::R8(input+60))return 0;
    return identity;
}
// Frontend draws continue after the camera and player HUD callbacks stop.
// Refresh the same authoritative title-state predicate on that surviving path.
void RefreshTutorialInput() { SetTutorialInput(BlockingTutorial()); }
void RefreshGameplayInput() { RefreshTutorialInput(); SetGameplayInput(Gameplay(),SaveOnlyPause()); }
}

// TU 0x201: observe simulation pause transitions even when the camera stops.
PPC_FUNC(sub_822D3038) {
    __imp__sub_822D3038(ctx, base);
    if (ClientInputContext()) {
        ObserveSimulationPause(uint32_t(ctx.r[3]) != 0);
        condemned2::RefreshGameplayInput();
    }
}

PPC_FUNC(sub_82306DD8) {
    const uint32_t output = uint32_t(ctx.r[3]);
    const uint32_t player = uint32_t(ctx.r[4]);
    // The original clears +371 itself; remember suppression before calling it.
    const bool suppressed = !player || kernel::R8(player + 371) || kernel::R8(player + 552);
    __imp__sub_82306DD8(ctx, base);

    PPCContext query = ctx;
    __imp__sub_822D3038(query, base);
    if (!ClientInputContext()) { condemned2::ConsumeMouseDelta(); return; }
    ObserveSimulationPause(uint32_t(query.r[3]) != 0);
    const bool gameplay = Gameplay();
    condemned2::RefreshTutorialInput();
    condemned2::SetGameplayInput(gameplay,SaveOnlyPause());
    static std::atomic<unsigned> observations{0};
    static std::atomic<uint32_t> last_state{~0u};
    const uint32_t state = kernel::R32(0x82936328) | (kernel::R8(0x829363E4) << 8) |
                           (uint32_t(query.r[3] != 0) << 16) | (uint32_t(suppressed) << 17);
    if (TraceInput() && last_state.exchange(state) != state && observations.fetch_add(1) < 32)
        LOGR("native mouse: camera player=%08X state=%u loading=%u paused=%u suppressed=%u active=%u",
             player, kernel::R32(0x82936328), kernel::R8(0x829363E4), uint32_t(query.r[3]), suppressed, gameplay);
    const auto mouse = condemned2::ConsumeMouseDelta();
    if (!gameplay || suppressed || !output) {PublishGunMeleeWeapon(0,0);return;}

    const uint32_t manager = kernel::R32(player + 260);
    if (!manager || kernel::R32(manager + 4) != player || !kernel::R8(manager + 60)) {PublishGunMeleeWeapon(0,0);return;}

    const uint32_t inventory = kernel::R32(player + 200);
    const uint32_t weapon = inventory && kernel::R32(inventory + 464) != 0xFFFFFFFF
        ? kernel::R32(inventory + 472) : 0;
    bool melee = true;
    if (weapon) {
        query = ctx;
        query.r[3] = weapon;
        __imp__sub_82302DB0(query, base);
        melee = uint32_t(query.r[3]) != 0;
    }
    condemned2::SetMeleeInput(melee);
    PublishGunMeleeWeapon(weapon&&!melee&&LocalInputPlayer(player)?player:0,weapon);

    // Native mouse output is pitch/yaw in radians; the caller applies camera restrictions.
    const float scale = condemned2::MouseRadiansPerCount();
    const float pitch = mouse.y * scale * (condemned2::InvertMouseY() ? -1.0f : 1.0f);
    const float yaw = mouse.x * scale;
    kernel::W32(output, std::bit_cast<uint32_t>(GF(output) + pitch));
    kernel::W32(output + 4, std::bit_cast<uint32_t>(GF(output + 4) + yaw));
    static std::atomic<unsigned> traces{0};
    if (TraceInput() && (mouse.x || mouse.y) && traces.fetch_add(1) < 64)
        LOGR("native mouse: counts=(%.1f,%.1f) angles=(%.5f,%.5f) melee=%d", mouse.x, mouse.y, pitch, yaw, melee);
}
