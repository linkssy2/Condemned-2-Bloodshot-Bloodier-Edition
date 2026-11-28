// Production callback regression: guest GFx reads and original callbacks are isolated.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include "xdk/hle.h"
#include "../src/common/native_options.cpp"
PPC_FUNC(sub_82426538);
PPC_FUNC(sub_824341A0);

namespace kernel { uint8_t* g_base = nullptr; }
namespace logx { void Write(Level, const char*, ...) {} }
namespace {
constexpr uint32_t kMovie = 0x10000, kOther = 0x11000, kTable = 0x12000;
constexpr uint32_t kStack = 0x20000, kTop = kStack + 0x10000, kGetter = 0x82400000;
constexpr uint32_t kProfile=0x13000, kNativeMovieTable=0x8200B5A0;
constexpr uint32_t kWriter=0x14000,kWriterGlobal=0x829344F4;
constexpr uint32_t kRoot=0x14100,kRootTable=0x14200,kEnvironment=0x14300,
    kStrings=0x14400,kNode=0x14700,kCharacter=0x14800,kEnvironmentGetter=0x82400004;
bool main_visible, pause_visible, host_visible, host_main_menu;
enum class PauseClip { Missing, Object, Removed, Live };
PauseClip pause_clip=PauseClip::Missing;
unsigned opens, closes, original_get, original_set, original_destroy, reads, assertions;
unsigned profile_calls, invoke_calls;
uint32_t observed_show, observed_force, observed_profile, save_lr=0x82426528, save_show=1;
bool invoke_success=true, invoke_original=true, invoke_main=true, foreign_movie=false, nested_foreign=false;
unsigned busy_calls;
bool writer_busy=false, starts_during_read=false, replace_writer=false, global_readable=true;
PPCContext expected, profile_input, profile_request;
void Check(bool ok, const char* label) {
    ++assertions;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
void Original(PPCContext& ctx) {
    const auto sp = ctx.r[1];
    std::memset(&ctx, 0x5A, sizeof(ctx));
    ctx.r[1] = sp;
    expected = ctx;
}
}
namespace mem {
bool IsCommitted(uint32_t address) {
    return (address >= kMovie && address < kWriter + 0x1000) ||
           (global_readable&&address>=0x82934000&&address<0x82935000)||
           (address >= kStack && address < kTop);
}
}
namespace condemned2 {
void SetNativeOptionsVisible(bool visible, bool main_menu) {
    host_visible = visible;
    host_main_menu = main_menu;
    visible ? ++opens : ++closes;
}
}
namespace kernel {
uint64_t CallGuest(PPCContext& ctx, uint32_t fn, const uint32_t* args, size_t count) {
    if(fn==kEnvironmentGetter){
        Check(count==1&&args[0]==kRoot,"live Options resolves exact root environment");
        return kEnvironment;
    }
    if(fn==0x822775E8){
        Check(count==2&&args[0]==kStrings+532&&
            std::strcmp(static_cast<const char*>(HostPtr(args[1])),"_root.player.c_Options")==0,
            "live Options interns only authored pause clip path");
        return kNode;
    }
    if(fn==0x8225E9B0){
        Check(count==7&&args[0]==kEnvironment&&R32(args[1])==kNode&&
            !args[3]&&!args[4]&&!args[5]&&!args[6],"live Options uses exact native AS resolver");
        W8(args[2],pause_clip==PauseClip::Missing?0:pause_clip==PauseClip::Object?5:6);
        return pause_clip!=PauseClip::Missing;
    }
    if(fn==0x8227B4F0){
        Check(count==2&&R8(args[0])==6&&args[1]==kEnvironment,
            "live Options resolves original MovieClip handle before visibility query");
        return pause_clip==PauseClip::Live?kCharacter:0;
    }
    if(fn==0x8227BF48){
        Check(count==1&&R8(args[0])>=4,"live Options releases temporary AS value");
        return 0;
    }
    if(fn==0x8221A2A0){
        Check(count==3&&args[0]==kMovie&&pause_clip==PauseClip::Live&&
            std::strcmp(static_cast<const char*>(HostPtr(args[1])),"_root.player.c_Options._visible")==0,
            "only live paused Options is queried for visibility");
        Check(R32(args[2])==18,"visibility uses original boolean conversion");
        W32(args[2],2);W8(args[2]+8,pause_visible);
        std::memset(&ctx,0xCC,sizeof(ctx));
        return 1;
    }
    if(fn==0x826DD498){
        ++busy_calls;
        Check(count==1&&args[0]==kWriter,"native writer busy check uses exact original owner");
        if(replace_writer)W32(kWriterGlobal,kWriter+0x100);
        return writer_busy||(starts_during_read&&busy_calls>1);
    }
    if(fn==0x8221A8E0){
        ++invoke_calls;
        Check(count==5&&args[0]==kMovie&&args[4]==0,"teardown uses original no-argument movie Invoke ABI");
        const char* path=static_cast<const char*>(HostPtr(args[1]));
        Check(std::strcmp(path,invoke_main?"_root.c_options.ExitRootOptionsMenu":"_root.player.CloseMenus")==0,
            "load teardown uses exact authored main/pause method");
        if(invoke_original){
            PPCContext callback=ctx;callback.r[4]=foreign_movie?kOther:kMovie;
            sub_82426538(callback,g_base);
        }
        return invoke_success;
    }
    ++reads;
    Check(fn == kGetter && count == 3 && args[0] == kMovie, "exact GFx getter ABI");
    Check(ctx.r[1] < kTop && args[1] > ctx.r[1] && args[2] > args[1], "scratch belongs to private guest frame");
    Check(R32(args[2]) == 18 && R64(args[2] + 8) == 0, "boolean conversion input matches title ABI");
    const char* path = static_cast<const char*>(HostPtr(args[1]));
    bool value = false;
    if (std::strcmp(path, "_root.c_options._visible") == 0) value = main_visible;
    else if (std::strcmp(path, "_root.player.c_Options._visible") == 0) value = pause_visible;
    else Check(false, "only script-proven Options paths queried");
    W32(args[2], 2);
    W8(args[2] + 8, value);
    std::memset(&ctx, 0xCC, sizeof(ctx));
    return 1;
}
}
PPC_FUNC(__imp__sub_82425E98) { ++original_get; Original(ctx); }
PPC_FUNC(__imp__sub_82426538) {
    ++original_set;
    if(invoke_calls){
        if(nested_foreign&&uint32_t(ctx.r[4])==kMovie){
            PPCContext other=ctx;other.r[4]=kOther;sub_82426538(other,base);
            Check(observed_show==save_show,"nested unrelated movie retains original notice");
        }
        PPCContext saving=ctx;saving.r[3]=kProfile;saving.r[4]=1;saving.r[5]=save_show;saving.lr=save_lr;
        profile_request=saving;
        sub_824341A0(saving,base);
        Check(std::memcmp(&saving,&expected,sizeof(saving))==0,"profile wrapper preserves full original output context");
    }
    Original(ctx);
}
PPC_FUNC(__imp__sub_82425710) { ++original_destroy; Original(ctx); }
PPC_FUNC(__imp__sub_824341A0) {
    profile_input=ctx;
    ++profile_calls;observed_profile=uint32_t(ctx.r[3]);observed_force=uint32_t(ctx.r[4]);observed_show=uint32_t(ctx.r[5]);
    Original(ctx);
}

#include "../src/game/menu_hooks.cpp"

namespace {
void Run(PPCFunc* hook, unsigned& count, uint32_t movie = kMovie) {
    PPCContext ctx{};
    ctx.r[1] = kTop;
    ctx.r[4] = movie;
    const unsigned before = count;
    hook(ctx, kernel::g_base);
    Check(count == before + 1, "original callback runs exactly once");
    Check(std::memcmp(&ctx, &expected, sizeof(ctx)) == 0, "helper preserves full original output context");
}
}
int main() {
    kernel::g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, size_t{1} << 32, MEM_RESERVE, PAGE_NOACCESS));
    Check(kernel::g_base != nullptr, "reserve guest space");
    Check(VirtualAlloc(kernel::g_base + kMovie, 0x5000, MEM_COMMIT, PAGE_READWRITE) != nullptr, "commit movie pages");
    Check(VirtualAlloc(kernel::g_base+0x82934000,0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit writer global");
    Check(VirtualAlloc(kernel::g_base + kStack, 0x10000, MEM_COMMIT, PAGE_READWRITE) != nullptr, "commit stack");
    kernel::W32(kMovie, kTable);
    kernel::W32(kOther, kTable);
    kernel::W32(kTable + 44, kGetter);

    Run(sub_82425E98, original_get);
    Check(!host_visible && opens == 0, "startup and unrelated GetOptions do not open settings");
    main_visible = true;
    Run(sub_82425E98, original_get);
    Check(host_visible && host_main_menu && opens == 1, "main Options opens settings with main-menu alignment");
    unsigned read_count = reads;
    Run(sub_82425E98, original_get);
    Check(opens == 1 && reads == read_count, "tab refresh does not re-open or query again");
    host_visible = false; // Host Game Options tab exposes the untouched original menu.
    Run(sub_82425E98, original_get);
    Check(!host_visible && opens == 1, "original Game Options remains usable during same lifetime");
    Run(sub_82426538, original_set, kOther);
    Check(closes == 0, "unrelated movie save does not end Options lifetime");
    Run(sub_82426538, original_set);
    Check(!host_visible && closes == 1, "Options Term closes and clears latch");

    main_visible = false;
    pause_visible = true;
    Run(sub_82425E98, original_get);
    Check(host_visible && !host_main_menu && opens == 2, "pause Options opens with pause-menu alignment");
    Run(sub_82425710, original_destroy);
    Check(!host_visible && closes == 2, "movie destruction clears active settings");
    Run(sub_82425710, original_destroy);
    Check(closes == 2, "repeated destructor is harmless");

    Run(sub_82425E98, original_get, 0);
    Run(sub_82425E98, original_get, 0xDEAD0000);
    Check(!host_visible && opens == 2, "null or unmapped bridge cannot open settings");
    kernel::W32(kTable + 44, 0);
    Run(sub_82425E98, original_get);
    Check(!host_visible, "missing getter leaves original menu available");
    kernel::W32(kTable + 44, kGetter);
    Run(sub_82425E98, original_get);
    Check(host_visible && opens == 3, "clean re-entry after destruction works");

    // Quieting is scoped to a confirmed load's original Term -> SetOptions ->
    // profile Save call; it never substitutes the no-save settings callback.
    kernel::W32(kProfile,0x8202A5A4);
    kernel::W32(kMovie,kNativeMovieTable);kernel::W32(kMovie+4,kOther);
    kernel::W32(kOther+36,kRoot);kernel::W32(kRoot,kRootTable);
    kernel::W32(kRootTable+64,kEnvironmentGetter);kernel::W32(kEnvironment+132,kStrings);
    kernel::W32(kNode,1);
    PPCContext context{};context.r[1]=kTop;
    condemned2::gfx::Movie movie(context,kMovie);
    Check(bool(movie),"valid native movie fixture");
    std::string error="old error";
    const auto open=[&](){
        condemned2::native_options::End(kMovie);
        options_movie.store(kMovie);condemned2::native_options::Begin(kMovie,invoke_main);
        main_visible=invoke_main;pause_visible=!invoke_main;
        pause_clip=invoke_main?PauseClip::Missing:PauseClip::Live;
    };
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error)&&error.empty(),"confirmed main load invokes original exit");
    Check(profile_calls==1&&observed_show==0&&observed_force==1&&observed_profile==kProfile,
        "quiet main load still calls original profile writer once with unchanged profile and force flag");
    Check(!load_exit_movie&&!settings_save_movie,"scope cleared after successful teardown");
    invoke_main=false;open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==0,"confirmed pause load preserves write without saving notice");
    unsigned writes=profile_calls;
    Check(!condemned2::CloseNativeOptionsForLoad(movie,false,error)&&profile_calls==writes&&!error.empty(),
        "closed Options cannot be reused for another quiet save");
    open();save_lr=0x82433754;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==1,"other profile save callsite keeps original notice");
    open();save_lr=0x82426528;foreign_movie=true;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==1,"other movie callback keeps original notice");
    foreign_movie=false;open();nested_foreign=true;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==0,"nested foreign callback restores matching save scope");
    nested_foreign=false;open();save_show=0;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==0,"already quiet original write remains quiet");
    save_show=1;open();kernel::W32(kProfile,0xDEADBEEF);
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&observed_show==1,"unknown profile implementation remains original");
    kernel::W32(kProfile,0x8202A5A4);open();invoke_success=false;invoke_original=false;
    Check(!condemned2::CloseNativeOptionsForLoad(movie,false,error)&&!error.empty()&&!load_exit_movie&&!settings_save_movie,
        "failed invocation reports error and clears quiet scope for retry");
    invoke_success=true;invoke_original=true;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&error.empty()&&observed_show==0,"retry after rejected invocation writes normally");
    PPCContext saving{};saving.r[3]=kProfile;saving.r[4]=1;saving.r[5]=1;saving.lr=0x82426528;
    sub_824341A0(saving,kernel::g_base);
    Check(observed_show==1&&std::memcmp(&saving,&expected,sizeof(saving))==0,"normal profile save preserves notice and original output context");

    // The user-attachment path persists defaults when no native profile was
    // loaded. Only that exact callsite/state may omit the informational notice.
    PPCContext first_profile{};first_profile.r[1]=kTop;first_profile.r[3]=kProfile;
    first_profile.r[4]=1;first_profile.r[5]=1;first_profile.lr=0x82433948;
    kernel::W8(kProfile+0x338,0);
    auto quiet_profile=first_profile;quiet_profile.r[5]=0;
    writes=profile_calls;saving=first_profile;sub_824341A0(saving,kernel::g_base);
    Check(profile_calls==writes+1&&std::memcmp(&profile_input,&quiet_profile,sizeof(quiet_profile))==0,
        "first-run defaults retain original save and all input arguments except notice flag");
    Check(std::memcmp(&saving,&expected,sizeof(saving))==0,"quiet first-run save preserves full original output context");
    kernel::W8(kProfile+0x338,1);saving=first_profile;sub_824341A0(saving,kernel::g_base);
    Check(observed_show==1,"loaded profile cannot qualify as first-run defaults");
    kernel::W8(kProfile+0x338,0);saving=first_profile;saving.lr=0x82433944;sub_824341A0(saving,kernel::g_base);
    Check(observed_show==1,"neighboring save callsite retains original notice");
    kernel::W32(kProfile,0xDEADBEEF);saving=first_profile;sub_824341A0(saving,kernel::g_base);
    Check(observed_show==1,"unknown first-run profile implementation retains original notice");
    kernel::W32(kProfile,0x8202A5A4);
    for(const uint32_t invalid_profile:{0u,0xDEAD0000u,0xFFFFFFFEu}){
        saving=first_profile;saving.r[3]=invalid_profile;sub_824341A0(saving,kernel::g_base);
        Check(observed_show==1,"invalid first-run profile cannot change notice policy");
    }
    saving=first_profile;saving.r[5]=0;sub_824341A0(saving,kernel::g_base);
    Check(observed_show==0,"already quiet first-run save stays quiet");
    PPCContext invalid{};condemned2::gfx::Movie invalid_movie(invalid,0);
    const auto invoked=invoke_calls;
    Check(!condemned2::CloseNativeOptionsForLoad(invalid_movie,false,error)&&invoke_calls==invoked,"invalid movie never enters native teardown");

    // Ordinary paused Options.Term must retain the native write without the
    // modal notice that stops the existing pause menu's background loop.
    open();writes=profile_calls;
    Run(sub_82426538,original_set);
    auto quiet_pause=profile_request;quiet_pause.r[5]=0;
    Check(profile_calls==writes+1&&observed_show==0&&
        std::memcmp(&profile_input,&quiet_pause,sizeof(quiet_pause))==0,
        "ordinary pause exit keeps original profile write and every argument except notice flag");
    Check(!load_exit_movie&&!settings_save_movie&&!options_movie.load()&&!condemned2::GetNativeOptionsState().active,
        "ordinary paused save clears only its completed Options lifetime");
    // Authored ExitRootOptionsMenu calls Term, then player.ExitOptionsMenu
    // calls Term again before removeSprite(c_Options). Host lifetime has ended,
    // but the same native clip is still live for this second original save.
    writes=profile_calls;Run(sub_82426538,original_set);
    quiet_pause=profile_request;quiet_pause.r[5]=0;
    Check(profile_calls==writes+1&&observed_show==0&&
        std::memcmp(&profile_input,&quiet_pause,sizeof(quiet_pause))==0,
        "authored second Term keeps original write quiet after host Options has closed");
    Check(!options_movie.load()&&!condemned2::GetNativeOptionsState().active&&
        !load_exit_movie&&!settings_save_movie&&!paused_save_movie,"second Term never revives completed host Options");
    pause_clip=PauseClip::Removed;Run(sub_82426538,original_set);
    Check(observed_show==1,"removed native clip cannot quiet a retained AS reference");
    for(const PauseClip clip:{PauseClip::Missing,PauseClip::Object,PauseClip::Removed}){
        open();pause_clip=clip;Run(sub_82426538,original_set);
        Check(observed_show==1,"active host owner alone cannot quiet missing, nonclip, or removed Options");
    }
    open();pause_visible=false;Run(sub_82426538,original_set);
    Check(observed_show==1,"hidden live Options retains original notice");
    open();Run(sub_82426538,original_set);pause_visible=false;Run(sub_82426538,original_set);
    Check(observed_show==1,"hidden late callback cannot inherit first Term quiet policy");
    Check(kernel::R32(kNode)==1,"native clip queries balance all temporary string references");
    invoke_main=true;open();Run(sub_82426538,original_set);
    Check(observed_show==1&&std::memcmp(&profile_input,&profile_request,sizeof(profile_input))==0,
        "ordinary main menu save retains notice and all original arguments");
    invoke_main=false;open();
    saving=first_profile;saving.lr=0x82426528;sub_824341A0(saving,kernel::g_base);
    Check(observed_show==1,"active pause Options alone cannot quiet an unscoped profile save");
    Run(sub_82426538,original_set,kOther);
    Check(observed_show==1&&options_movie.load()==kMovie,
        "foreign ordinary callback retains notice and current pause owner");
    open();options_movie.store(0);Run(sub_82426538,original_set);
    Check(observed_show==1,"inconsistent active hook owner cannot qualify as ordinary paused save");
    open();condemned2::native_options::End(kMovie);Run(sub_82426538,original_set);
    Check(observed_show==1,"inconsistent inactive native owner cannot qualify as ordinary paused save");
    open();condemned2::native_options::End(kMovie);condemned2::native_options::Begin(kOther,false);
    Run(sub_82426538,original_set);
    Check(observed_show==1&&condemned2::native_options::Movie()==kOther,
        "mismatched native owner retains notice without ending the other movie");
    condemned2::native_options::End(kOther);
    open();save_lr=0x82426524;Run(sub_82426538,original_set);
    Check(observed_show==1,"neighboring ordinary save callsite retains notice");
    save_lr=0x82426528;open();kernel::W32(kProfile,0xDEADBEEF);Run(sub_82426538,original_set);
    Check(observed_show==1,"unknown ordinary profile implementation retains notice");
    kernel::W32(kProfile,0x8202A5A4);open();save_show=2;Run(sub_82426538,original_set);
    Check(observed_show==2,"non-boolean original notice flag is not rewritten");
    open();save_show=0;Run(sub_82426538,original_set);
    Check(observed_show==0,"already quiet ordinary paused save remains quiet");
    save_show=1;open();nested_foreign=true;writes=profile_calls;
    PPCContext nested{};nested.r[1]=kTop;nested.r[4]=kMovie;
    sub_82426538(nested,kernel::g_base);
    Check(profile_calls==writes+2&&observed_show==0&&!settings_save_movie&&!paused_save_movie&&
        std::memcmp(&nested,&expected,sizeof(nested))==0,
        "nested foreign ordinary save restores paused scope and both original callbacks");
    nested_foreign=false;

    // The authored pause CloseMenus only requests StateChanged. Options.Term
    // and its real profile write arrive on a subsequent movie update.
    open();invoke_original=false;
    writes=profile_calls;
    Check(condemned2::CloseNativeOptionsForLoad(movie,false,error)&&profile_calls==writes&&options_movie.load()==kMovie,
        "deferred pause exit accepts request without pretending Term already ran");
    Check(!load_exit_movie&&!settings_save_movie&&pending_load_exit.movie==kMovie,
        "pending intent survives Invoke without leaving a thread-local quiet scope armed");
    Run(sub_82425710,original_destroy,0);
    Check(pending_load_exit.movie==kMovie,"null unrelated destruction cannot cancel an owned teardown");
    const auto before_duplicate=invoke_calls;
    Check(!condemned2::CloseNativeOptionsForLoad(movie,false,error)&&invoke_calls==before_duplicate,
        "duplicate close request cannot enqueue another teardown");
    Run(sub_82426538,original_set,kOther);
    Check(observed_show==1&&pending_load_exit.movie==kMovie,"unrelated delayed callback preserves matching intent and its normal notice");
    std::thread delayed([](){Run(sub_82426538,original_set);});delayed.join();
    Check(observed_show==0&&profile_calls==writes+2&&!pending_load_exit.movie&&!options_movie.load(),
        "later matching callback on another thread writes once quietly and closes Options");
    pause_clip=PauseClip::Removed;
    Run(sub_82426538,original_set);
    Check(observed_show==1,"consumed intent cannot quiet a callback after native clip removal");

    // Main-menu ordinary exits still show the notice, keeping these intent
    // expiry/cancellation checks independent of the paused-save policy.
    invoke_main=true;open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"arm cancellable deferred main teardown");
    condemned2::CancelNativeOptionsLoadExit();
    Run(sub_82426538,original_set);
    Check(observed_show==1&&!pending_load_exit.movie,"cancelled handoff retains original eventual write and restores notice");
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"arm bounded deferred main teardown");
    pending_load_exit.deadline=std::chrono::steady_clock::now()-std::chrono::milliseconds(1);
    Run(sub_82426538,original_set);
    Check(observed_show==1&&!pending_load_exit.movie,"expired intent cannot quiet a late original write");
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"arm old generation deferred teardown");
    open();Run(sub_82426538,original_set);
    Check(observed_show==1&&!pending_load_exit.movie,"new Options generation cannot consume an older quiet intent");
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"arm teardown before movie destruction");
    Run(sub_82425710,original_destroy);
    Check(!pending_load_exit.movie,"movie destruction cancels deferred intent");
    open();Run(sub_82426538,original_set);
    Check(observed_show==1,"normal exit after destruction retains original notice");
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"arm teardown before stale generation replacement");
    open();
    Check(condemned2::CloseNativeOptionsForLoad(movie,true,error),"new confirmed generation may replace stale pending intent");
    Run(sub_82426538,original_set);
    Check(observed_show==0&&!pending_load_exit.movie,"replacement generation is independently one-shot and quiet");
    open();invoke_success=false;
    Check(!condemned2::CloseNativeOptionsForLoad(movie,true,error)&&!pending_load_exit.movie,
        "failed deferred invocation cancels intent immediately");
    invoke_success=true;Run(sub_82426538,original_set);
    Check(observed_show==1,"late callback after rejected invocation keeps original notice");
    invoke_original=true;invoke_main=false;open();
    const auto before_wrong_owner=invoke_calls;
    Check(!condemned2::CloseNativeOptionsForLoad(movie,true,error)&&invoke_calls==before_wrong_owner,
        "pause owner cannot invoke a main menu teardown");
    condemned2::CancelNativeOptionsLoadExit();
    bool ready=true;
    kernel::W32(kWriterGlobal,kWriter);kernel::W32(kWriter,0x8206B830);
    kernel::W32(kWriter+4,kWriter+4);kernel::W32(kWriter+8,kWriter+4);
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&ready&&error.empty()&&busy_calls==2,
        "drained original writer is ready after two locked busy checks");
    writer_busy=true;ready=true;
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready&&error.empty(),"active profile write defers load without error");
    writer_busy=false;kernel::W32(kWriter+4,kWriter+0x100);ready=true;
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready&&error.empty(),"queued profile write defers load without error");
    kernel::W32(kWriter+4,kWriter+4);kernel::W32(kWriter+8,kWriter+0x100);ready=true;
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready,"nonempty opposite link cannot report ready");
    kernel::W32(kWriter+8,kWriter+4);busy_calls=0;starts_during_read=true;ready=true;
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready&&busy_calls==2,"worker taking queued item during read cannot report ready");
    starts_during_read=false;replace_writer=true;
    Check(!condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready&&!error.empty(),"replaced native writer fails closed");
    replace_writer=false;kernel::W32(kWriterGlobal,kWriter);kernel::W32(kWriter,0xDEADBEEF);
    Check(!condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready,"wrong writer implementation fails closed");
    kernel::W32(kWriter,0x8206B830);kernel::W32(kWriter+4,0xDEAD0000);
    Check(!condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready,"unreadable queued link fails closed");
    kernel::W32(kWriter+4,kWriter+4);global_readable=false;
    Check(!condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready,"unreadable writer global fails closed");
    global_readable=true;kernel::W32(kWriterGlobal,0);
    Check(!condemned2::NativeProfileSaveReady(movie,ready,error)&&!ready,"missing writer fails closed");
    kernel::W32(kWriterGlobal,kWriter);
    Check(condemned2::NativeProfileSaveReady(movie,ready,error)&&ready&&error.empty(),"drained retry clears prior error");
    Check(!condemned2::NativeProfileSaveReady(invalid_movie,ready,error)&&!ready,"invalid native context cannot report ready");
    VirtualFree(kernel::g_base, 0, MEM_RELEASE);
    std::printf("PASS: %u production native-menu assertions\n", assertions);
}
