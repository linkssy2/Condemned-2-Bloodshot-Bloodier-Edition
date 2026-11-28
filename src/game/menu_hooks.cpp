#include "xdk/hle.h"
#include "common/settings_menu.h"
#include "common/native_options.h"
#include "menu_hooks.h"
#include "native_gfx.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

PPC_EXTERN_FUNC(__imp__sub_82425E98);
PPC_EXTERN_FUNC(__imp__sub_82426538);
PPC_EXTERN_FUNC(__imp__sub_82425710);
PPC_EXTERN_FUNC(__imp__sub_824341A0);

namespace {
std::atomic<uint32_t> options_movie{0};
struct LoadExit {
    uint32_t movie=0;
    uint64_t generation=0;
    std::chrono::steady_clock::time_point deadline{};
};
std::mutex load_exit_mutex;
LoadExit pending_load_exit;
thread_local uint32_t load_exit_movie=0, settings_save_movie=0, paused_save_movie=0;
struct MovieScope {
    uint32_t& slot;
    uint32_t previous;
    MovieScope(uint32_t& value,uint32_t movie):slot(value),previous(value){slot=movie;}
    ~MovieScope(){slot=previous;}
};

void CancelLoadExit(uint32_t movie=0,uint64_t generation=0) {
    std::lock_guard lock(load_exit_mutex);
    if((!movie||pending_load_exit.movie==movie)&&(!generation||pending_load_exit.generation==generation))
        pending_load_exit={};
}

bool TakeLoadExit(uint32_t movie) {
    const auto state=condemned2::GetNativeOptionsState();
    std::lock_guard lock(load_exit_mutex);
    if(!pending_load_exit.movie)return false;
    if(std::chrono::steady_clock::now()>=pending_load_exit.deadline||
       !state.active||state.generation!=pending_load_exit.generation||options_movie.load()!=pending_load_exit.movie){
        pending_load_exit={};return false;
    }
    if(pending_load_exit.movie!=movie)return false;
    pending_load_exit={};
    return true;
}

// The title's own boolean getter (82425008) uses this GFx bridge ABI:
// movie.vtable[11](movie, path, {type=18, value=0}); result type=2, bool at +8.
bool MovieBoolean(const PPCContext& context, uint32_t movie, const char* path) {
    if (!movie || !mem::IsCommitted(movie)) return false;
    const uint32_t vtable = kernel::R32(movie);
    if (!vtable || !mem::IsCommitted(vtable + 44)) return false;
    const uint32_t getter = kernel::R32(vtable + 44);
    const uint32_t sp = uint32_t(context.r[1]);
    if (!getter || sp < 0x200) return false;
    const uint32_t scratch = (sp - 0x100) & ~15u;
    if (!mem::IsCommitted(scratch - 0x50) || !mem::IsCommitted(sp - 1)) return false;

    PPCContext query = context;
    query.r[1] = scratch;
    kernel::W32(scratch, sp);
    const uint32_t name = scratch + 0x60, value = scratch + 0xC0;
    std::memcpy(kernel::HostPtr(name), path, std::strlen(path) + 1);
    kernel::W32(value, 18);
    kernel::W32(value + 4, 0);
    kernel::W64(value + 8, 0);
    kernel::CallGuest(query, getter, {movie, name, value});
    return kernel::R32(value) == 2 && kernel::R8(value + 8) != 0;
}

bool PausedOptionsSave(const PPCContext& context,uint32_t movie) {
    const auto state=condemned2::GetNativeOptionsState();
    const uint32_t owner=options_movie.load(),native=condemned2::native_options::Movie();
    if(state.active ? state.main_menu||owner!=movie||native!=movie : owner||native)return false;
    // ExitRootOptionsMenu.Term is followed by player.ExitOptionsMenu.Term.
    // The first callback ends our host UI, but both precede removeSprite.
    // Resolve the real clip each time; a retained removed AS handle is unsafe
    // to query for _visible and must not inherit the completed save's policy.
    condemned2::gfx::Movie view(context,movie);
    return view&&view.LiveClip("_root.player.c_Options")&&view.Visible("_root.player.c_Options");
}

void EndOptions(uint32_t movie) {
    if(movie)CancelLoadExit(movie);
    if (movie && options_movie.compare_exchange_strong(movie, 0)) {
        condemned2::native_options::End(movie);
        condemned2::SetNativeOptionsVisible(false);
        LOGR("native options: closed");
    }
}
}

// GetOptions also runs outside Options. Only the movie clips created by the
// shipped StartOptionsMenu functions qualify; OnConstruct is startup lifetime.
PPC_FUNC(sub_82425E98) {
    const uint32_t movie = uint32_t(ctx.r[4]);
    __imp__sub_82425E98(ctx, base);
    if (options_movie.load() != 0) return;
    const bool main = MovieBoolean(ctx, movie, "_root.c_options._visible");
    const bool pause = !main && MovieBoolean(ctx, movie, "_root.player.c_Options._visible");
    uint32_t empty = 0;
    if ((main || pause) && options_movie.compare_exchange_strong(empty, movie)) {
        CancelLoadExit();
        condemned2::native_options::Begin(movie,main);
        condemned2::SetNativeOptionsVisible(true, main);
        LOGR("native options: opened from %s wrapper=%08X vtable=%08X view=%08X", main ? "main menu" : "pause menu",
            movie,kernel::R32(movie),mem::IsCommitted(movie+4) ? kernel::R32(movie+4) : 0);
    }
}

// options.Term calls SetOptions in both main.gfx and player_all.gfx. The
// separate SetOptions_NoSave callback is for live slider changes, not exit.
PPC_FUNC(sub_82426538) {
    const uint32_t movie = uint32_t(ctx.r[4]);
    // Pause CloseMenus requests a state change; Term runs on a later movie
    // update. Consume only that lifetime's bounded intent at the real callback.
    MovieScope quiet(load_exit_movie,TakeLoadExit(movie)?movie:0);
    MovieScope saving(settings_save_movie,movie);
    MovieScope paused(paused_save_movie,PausedOptionsSave(ctx,movie)?movie:0);
    __imp__sub_82426538(ctx, base);
    EndOptions(movie);
}

// Xenon_UserProfile::Save: r5 controls only its informational message and
// three-second minimum display. Serialization and queued storage are original.
PPC_FUNC(sub_824341A0) {
    const uint32_t profile=uint32_t(ctx.r[3]);
    const bool load_exit=load_exit_movie&&settings_save_movie==load_exit_movie&&uint32_t(ctx.lr)==0x82426528;
    // Returning from this notice stops SoundLoop, but an existing paused
    // menu's ReInit(true) never restarts it. Keep the save without that modal.
    const bool paused_options=paused_save_movie&&settings_save_movie==paused_save_movie&&uint32_t(ctx.lr)==0x82426528;
    // User attachment saves defaults only when its native profile load found
    // no stream (+338 == 0). Keep that first-run write, without its modal notice.
    const bool first_profile=uint32_t(ctx.lr)==0x82433948&&profile&&profile<=UINT32_MAX-0x338&&
        mem::IsCommitted(profile+0x338)&&kernel::R8(profile+0x338)==0;
    if((load_exit||paused_options||first_profile)&&uint8_t(ctx.r[5])==1&&profile&&profile<=UINT32_MAX-3&&
       mem::IsCommitted(profile)&&mem::IsCommitted(profile+3)&&kernel::R32(profile)==0x8202A5A4){
        ctx.r[5]=0;
        LOGR("native options: preserving profile with quiet %s save",first_profile?"first-run":load_exit?"load-exit":"paused-options");
    }
    __imp__sub_824341A0(ctx,base);
}

namespace condemned2 {
bool CloseNativeOptionsForLoad(gfx::Movie& movie,bool main,std::string& error) {
    const auto state=GetNativeOptionsState();
    if(!movie||options_movie.load()!=movie.Object()||!state.active||state.main_menu!=main){
        error="The game could not leave Options. Reopen Saves and try again.";return false;
    }
    {
        std::lock_guard lock(load_exit_mutex);
        const auto now=std::chrono::steady_clock::now();
        if(pending_load_exit.generation!=state.generation||pending_load_exit.movie!=movie.Object())pending_load_exit={};
        if(pending_load_exit.movie&&now<pending_load_exit.deadline){
            error="The game is already leaving Options. Wait for the load to finish.";return false;
        }
        pending_load_exit={movie.Object(),state.generation,now+std::chrono::seconds(10)};
    }
    if(!movie.Invoke(main?"_root.c_options.ExitRootOptionsMenu":"_root.player.CloseMenus",{})){
        CancelLoadExit(movie.Object(),state.generation);
        error="The game could not leave Options. Try loading again.";return false;
    }
    error.clear();return true;
}
void CancelNativeOptionsLoadExit() { CancelLoadExit(); }
bool NativeProfileSaveReady(gfx::Movie& movie,bool& ready,std::string& error) {
    ready=false;
    const auto readable=[](uint32_t p,uint32_t n){return p&&n&&p<=UINT32_MAX-(n-1)&&
        mem::IsCommitted(p)&&mem::IsCommitted(p+n-1);};
    const auto invalid=[&](){error="The game could not verify that settings finished saving. Reopen Saves and try again.";return false;};
    constexpr uint32_t global=0x829344F4,table=0x8206B830;
    if(!movie||!readable(global,4))return invalid();
    const uint32_t writer=kernel::R32(global);
    const auto same_writer=[&](){return readable(writer,0x58)&&kernel::R32(global)==writer&&kernel::R32(writer)==table;};
    if(!same_writer())return invalid();
    // Same writer/queue predicate as the original profile frame82433DC8.
    // The locked busy getter is checked again after the list, so a worker
    // taking the queued item cannot make an active write look complete.
    const bool busy=uint8_t(movie.Native(0x826DD498,{writer}))!=0;
    if(!same_writer())return invalid();
    const uint32_t head=writer+4,next=kernel::R32(head),previous=kernel::R32(head+4);
    if(!readable(next,8)||!readable(previous,8))return invalid();
    if(busy||next!=head||previous!=head){error.clear();return true;}
    const bool still_busy=uint8_t(movie.Native(0x826DD498,{writer}))!=0;
    if(!same_writer())return invalid();
    ready=!still_busy&&kernel::R32(head)==head&&kernel::R32(head+4)==head;
    error.clear();return true;
}
}

PPC_FUNC(sub_82425710) {
    const uint32_t movie = uint32_t(ctx.r[4]);
    __imp__sub_82425710(ctx, base);
    EndOptions(movie);
}
