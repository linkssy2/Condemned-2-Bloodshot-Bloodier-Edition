#include "save_hooks.h"
#include "native_gfx.h"
#include "common/save_history.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>

PPC_EXTERN_FUNC(__imp__sub_823549D0);
PPC_EXTERN_FUNC(__imp__sub_8232B198);
PPC_EXTERN_FUNC(__imp__sub_823000B8);
PPC_EXTERN_FUNC(__imp__sub_82326D08);
PPC_EXTERN_FUNC(__imp__sub_82709480);

namespace {
constexpr uint32_t kSaveManager=0x82938FF8, kSaveVtable=0x8201BF78;
struct ArchiveLoad { std::string key; uint32_t manager=0,client=0; bool world_selected=false,rejected=false,queued=false; };
std::mutex archive_mutex;
ArchiveLoad archive_load;
std::string archive_error;

bool Range(uint32_t at,uint32_t bytes) {
    if(!kernel::g_base||!at||!bytes||at>UINT32_MAX-bytes)return false;
    for(uint64_t p=at;p<uint64_t(at)+bytes;p=(p&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(p)))return false;
    return mem::IsCommitted(at+bytes-1);
}
uint32_t Manager() {
    if(!Range(kSaveManager,4))return 0;
    const uint32_t manager=kernel::R32(kSaveManager);
    return Range(manager,0x248D)&&kernel::R32(manager)==kSaveVtable?manager:0;
}
uint32_t LocalPlayer(condemned2::gfx::Movie& movie) {
    if(!Range(0x82936328,4)||kernel::R32(0x82936328)!=2||!Range(0x829343AC,4))return 0;
    const uint32_t client=kernel::R32(0x829343AC);
    if(!Range(client,0x26C))return 0;
    const uint32_t player=uint32_t(movie.Native(0x822CFE88,{client}));
    return Range(player,0xCE0)?player:0;
}
bool ArchiveKey(std::string_view key) {
    if(key.size()!=19||key.substr(0,2)!="C2"||(key[2]!='C'&&key[2]!='M'))return false;
    for(char c:key.substr(3))if(!((c>='0'&&c<='9')||(c>='A'&&c<='F')))return false;
    return true;
}
bool SaveFilename(std::string_view name) {
    return name=="Checkpoint.sav"||name=="Quick.sav"||
        (name.ends_with(".sav")&&ArchiveKey(name.substr(0,name.size()-4)));
}
bool Records(uint32_t manager,uint32_t& begin,uint32_t& end) {
    if(!manager)return false;
    begin=kernel::R32(manager+0x2480);end=kernel::R32(manager+0x2484);
    return end>=begin&&(end-begin)%0x230==0&&(end-begin)/0x230<=65536&&
        (begin==end||Range(begin,end-begin));
}
uint32_t Record(uint32_t manager,std::string_view key) {
    if(!manager||key.empty()||key.size()>=256)return 0;
    uint32_t begin,end;if(!Records(manager,begin,end))return 0;
    for(uint32_t p=begin;p<end;p+=0x230){
        if(std::memcmp(kernel::g_base+p,key.data(),key.size())==0&&kernel::R8(p+uint32_t(key.size()))==0)return p;
    }
    return 0;
}
int RecordMission(condemned2::gfx::Movie& movie,uint32_t record) {
    if(!record||!kernel::R8(record+0x11C))return -1;
    bool terminated=false;
    for(unsigned i=0;i<260;++i)if(!kernel::R8(record+0x11C+i)){terminated=true;break;}
    if(!terminated)return -1;
    const int32_t mission=int32_t(movie.Native(0x82426A80,{0,record+0x11C}));
    return mission>=0&&mission<=255?mission:-1;
}
void TraceSaveFailure(condemned2::gfx::Movie& movie,uint32_t manager,uint32_t player) {
    const auto word=[](uint32_t at){return Range(at,4)?kernel::R32(at):UINT32_MAX;};
    const auto byte=[](uint32_t at){return Range(at,1)?uint32_t(kernel::R8(at)):UINT32_MAX;};
    const uint32_t game=word(0x82935230),p134=word(player+0x134),pd0=word(player+0xD0),pd8=word(player+0xD8),pf4=word(player+0xF4);
    const std::array<uint32_t,14> state{
        uint8_t(movie.Native(0x826AF500,{})),uint8_t(movie.Native(0x82307340,{player})),uint8_t(movie.Native(0x823024A0,{player})),
        byte(manager+0x2478),byte(game+0x120),byte(game+0x121),word(player+0xCDC),word(player+0x140),p134,
        word(p134+0x8D0),word(pd0+0x25C),byte(pd8+0x5E0),word(pf4+0x144),byte(pf4+0x129)};
    static std::array<uint32_t,14> previous{};static unsigned reports=0;
    std::lock_guard lock(archive_mutex);
    if(reports>=16||(reports&&state==previous))return;
    previous=state;++reports;
    LOGR("native saves: rejected gates rules=%u player_safe=%u active=%u saving=%u mission120=%u mission121=%u cdc=%u player140=%u player134=%08X attach=%08X mode=%u d8=%u f4_144=%u f4_129=%u",
        state[0],state[1],state[2],state[3],state[4],state[5],state[6],state[7],state[8],state[9],state[10],state[11],state[12],state[13]);
}
void Fail(const char* error,bool aborted=false) {
    if(archive_load.rejected&&!aborted)return;
    if(aborted)archive_load={};else archive_load.rejected=true;
    archive_error=error;
}
void CheckLoadLifetime() {
    if(archive_load.key.empty()||!archive_load.queued)return;
    if(!Range(0x829343AC,4)||kernel::R32(0x829343AC)!=archive_load.client||!Range(archive_load.client+0xF18+0x230,4)){
        Fail("The selected save load was cancelled. Reopen Saves to try again.",true);return;
    }
    const uint32_t phase=kernel::R32(archive_load.client+0xF18+0x230);
    // Final-load entry82300D20 changes10 to13 before requesting the same key.
    if(phase!=10&&phase!=13)
        Fail("The selected save load was cancelled. Reopen Saves to try again.");
    else if(Manager()!=archive_load.manager)Fail("The save manager changed while loading. Reopen Saves to try again.");
}
void RetireAbandonedLoad() {
    CheckLoadLifetime();
    if(archive_load.key.empty()||!archive_load.rejected)return;
    const uint32_t phase=kernel::R32(archive_load.client+0xF18+0x230);
    // Reopening Saves or explicitly requesting another load may retire a
    // replaced owner/request. Per-frame polling alone never enables fallback.
    if(Manager()!=archive_load.manager||(phase!=10&&phase!=13))archive_load={};
}
void RefreshSelectedLoadArtwork(const PPCContext& context) {
    constexpr uint32_t interface=0x82935E60,handle_at=interface+0x3A4,name_at=interface+0x3A8;
    if(uint32_t(context.lr)!=0x8231F838||uint32_t(context.r[3])!=interface||uint32_t(context.r[4])!=3||
       !Range(interface,0x428)||kernel::R32(interface)!=0x82019B8C)return;
    std::string selected;
    uint32_t owner=0,client=0;
    {
        std::lock_guard lock(archive_mutex);CheckLoadLifetime();
        if(archive_load.key.empty()||archive_load.rejected||!archive_load.world_selected||
           archive_load.manager!=Manager())return;
        selected=archive_load.key;owner=archive_load.manager;client=archive_load.client;
    }
    const uint32_t handle=kernel::R32(handle_at),sp=uint32_t(context.r[1]);
    if(!handle||sp<0x5000||!Range(sp-0x5000,0x5000))return;
    std::array<char,128> previous{},desired{};
    std::memcpy(previous.data(),kernel::g_base+name_at,previous.size());
    const auto filename=[](const auto& bytes) {
        const auto end=std::find(bytes.begin(),bytes.end(),'\0');
        if(end==bytes.end()||end==bytes.begin())return std::string_view{};
        for(auto at=bytes.begin();at!=end;++at)if(uint8_t(*at)<32||uint8_t(*at)>126)return std::string_view{};
        return std::string_view(bytes.data(),size_t(end-bytes.begin()));
    };
    if(filename(previous).empty())return;
    const auto call=[&](uint32_t function) {
        PPCContext query=context;query.r[1]=(sp-0x4000)&~15u;
        kernel::W32(uint32_t(query.r[1]),sp);
        return function==0x82324268?kernel::CallGuest(query,function,{interface,3}):
                                   kernel::CallGuest(query,function,{interface,3,0});
    };
    // The resolver writes its result into the cached name. Restore that name
    // before releasing only a mismatched bundle through the native owner.
    const uint32_t resolved=uint32_t(call(0x82325C08));
    if(kernel::R32(interface)!=0x82019B8C||kernel::R32(handle_at)!=handle)return;
    std::memcpy(desired.data(),kernel::g_base+name_at,desired.size());
    std::memcpy(kernel::g_base+name_at,previous.data(),previous.size());
    if(resolved!=name_at||filename(desired).empty())return;
    const auto fold=[](char c){return c>='A'&&c<='Z'?char(c+'a'-'A'):c;};
    const auto old_name=filename(previous),new_name=filename(desired);
    if(std::equal(old_name.begin(),old_name.end(),new_name.begin(),new_name.end(),
                  [&](char a,char b){return fold(a)==fold(b);}))return;
    {
        std::lock_guard lock(archive_mutex);CheckLoadLifetime();
        if(archive_load.rejected||!archive_load.world_selected||archive_load.key!=selected||
           archive_load.manager!=owner||archive_load.client!=client||Manager()!=owner)return;
    }
    call(0x82324268);
    LOGR("native saves: chapter artwork bundle changed from %s to %s",previous.data(),desired.data());
}
}

namespace condemned2 {
bool RefreshNativeSaveCatalog(gfx::Movie& movie,std::string& error) {
    const uint32_t manager=Manager();
    bool pending;{std::lock_guard lock(archive_mutex);RetireAbandonedLoad();pending=!archive_load.key.empty();}
    if(!manager||pending){
        error="The game is still preparing saved games. Try again shortly.";return false;
    }
    // The original storage enumeration parses each .sav header and owns the
    // cache strings/allocations. Do not manufacture records or restore profiles.
    if(!movie.Native(0x823569F8,{manager})||Manager()!=manager||!kernel::R8(manager+0x248C)){
        error="The game could not refresh saved games. Reopen Saves to retry.";return false;
    }
    error.clear();return true;
}
int NativeSaveMission(gfx::Movie& movie,std::string_view key) {
    if(!ArchiveKey(key))return -1;
    // 82426A80 consumes r4 only, matching the world against authored missions.
    return RecordMission(movie,Record(Manager(),std::string(key)+".sav"));
}
static bool BeginSelectedLoad(gfx::Movie& movie,const std::string& filename,std::string& error,bool prepare_session=false) {
    const uint32_t manager=Manager();
    std::unique_lock lock(archive_mutex);
    RetireAbandonedLoad();
    if(!archive_load.key.empty()){
        error="A saved game is already loading.";return false;
    }
    const uint32_t client=Range(0x829343AC,4)?kernel::R32(0x829343AC):0;
    if(!SaveFilename(filename)||!Record(manager,filename)||!client||client>UINT32_MAX-0x114C||!Range(client+0xF18+0x230,4)){
        error="This saved game is unavailable. Reopen Saves to refresh the list.";return false;
    }
    const uint32_t connection=prepare_session&&Range(0x82938A58,4)?kernel::R32(0x82938A58):0;
    if(prepare_session&&(!Range(connection,0x2D88)||kernel::R32(connection)!=0x8201A5A0)){
        error="The game could not prepare a single-player session. Reopen Saves to retry.";return false;
    }
    archive_error.clear();archive_load={filename,manager,client,false};
    lock.unlock();
    if(prepare_session){
        // Menu load callbacks prepare the original SinglePlayer session before
        // queuing a world load. In-session type10 callers need no recreation.
        const bool prepared=uint8_t(movie.Native(0x823352B0,{connection,0}))!=0;
        lock.lock();
        if(!prepared||kernel::R32(0x82938A58)!=connection||Manager()!=manager||
           kernel::R32(0x829343AC)!=client||archive_load.key!=filename||archive_load.rejected||!Record(manager,filename)){
            Fail("The game could not prepare a single-player session. Reopen Saves to retry.",true);
            error=archive_error;return false;
        }
        LOGR("native saves: main-menu single-player session prepared filename=%s",filename.c_str());
        lock.unlock();
    }
    // Normal type10 load: selects its world first, then requests mode4 with
    // the same key. Both selection call sites below retain native failure paths.
    const bool queued=movie.Native(0x822FF348,{0,10,0,0,0})!=0;
    lock.lock();
    if(!queued){Fail("The game could not start loading this save.",true);error=archive_error;return false;}
    if(!archive_load.key.empty())archive_load.queued=true;
    LOGR("native saves: selected load queued filename=%s",filename.c_str());
    error.clear();return true;
}
bool BeginNativeArchiveLoad(gfx::Movie& movie,const std::string& key,std::string& error) {
    if(!ArchiveKey(key)){error="This saved game is unavailable. Reopen Saves to refresh the list.";return false;}
    return BeginSelectedLoad(movie,key+".sav",error);
}
bool BeginNativeMenuArchiveLoad(gfx::Movie& movie,const std::string& key,std::string& error) {
    if(!ArchiveKey(key)){error="This saved game is unavailable. Reopen Saves to refresh the list.";return false;}
    return BeginSelectedLoad(movie,key+".sav",error,true);
}
static bool BeginCheckpointLoad(gfx::Movie& movie,std::string& error,bool prepare_session) {
    if(NativeArchiveLoadPending()){error="A saved game is already loading.";return false;}
    const uint32_t manager=Manager();
    if(!manager||!kernel::R8(manager+0x248C)){
        error="The game could not read saved games. Reopen Saves to retry.";return false;
    }
    if(RecordMission(movie,Record(manager,"Checkpoint.sav"))<0){
        error="No checkpoint is available. Reopen Saves to refresh the list.";return false;
    }
    if(kernel::R8(manager+0x2478)||!uint8_t(movie.Native(0x823544E8,{manager}))){
        error="The game is busy saving or loading. Try again when it finishes.";return false;
    }
    if(Manager()!=manager){error="The save manager changed. Reopen Saves to retry.";return false;}
    // Pin the checkpoint in both native type10/mode4 phases; a newer manual
    // save or recently loaded archive must not change this menu action.
    return BeginSelectedLoad(movie,"Checkpoint.sav",error,prepare_session);
}
bool BeginNativeCheckpointLoad(gfx::Movie& movie,std::string& error) { return BeginCheckpointLoad(movie,error,false); }
bool BeginNativeMenuCheckpointLoad(gfx::Movie& movie,std::string& error) { return BeginCheckpointLoad(movie,error,true); }
bool BeginNativeLatestLoad(gfx::Movie& movie,std::string& error) {
    if(NativeArchiveLoadPending()){error="A saved game is already loading.";return false;}
    uint32_t begin,end;const uint32_t manager=Manager();
    if(!Records(manager,begin,end)||!kernel::R8(manager+0x248C)){
        error="The game could not read saved games. Reopen Saves to retry.";return false;
    }
    if(begin==end){error="No checkpoint or manual save is available.";return false;}
    if(kernel::R8(manager+0x2478)||!uint8_t(movie.Native(0x823544E8,{manager}))){
        error="The game is busy saving or loading. Try again when it finishes.";return false;
    }
    std::string latest;int64_t latest_time=INT64_MIN;
    for(uint32_t p=begin;p<end;p+=0x230){
        const char* filename=reinterpret_cast<const char*>(kernel::g_base+p);
        const char* nul=static_cast<const char*>(std::memchr(filename,0,256));
        if(!nul||!SaveFilename(std::string_view(filename,size_t(nul-filename))))continue;
        // +228 is refreshed on load; +220 remains the serialized save time.
        const int64_t saved_at=int64_t(kernel::R64(p+0x220));
        if((!latest.empty()&&saved_at<=latest_time)||RecordMission(movie,p)<0)continue;
        latest.assign(filename,size_t(nul-filename));latest_time=saved_at;
    }
    if(latest.empty()){error="No checkpoint or manual save is available.";return false;}
    if(ArchiveKey(std::string_view(latest).substr(0,latest.size()-4))&&
       !ValidateHistorySave(latest.substr(0,latest.size()-4),error))return false;
    if(Manager()!=manager){error="The save manager changed. Reopen Saves to retry.";return false;}
    return BeginSelectedLoad(movie,latest,error);
}
bool NativeSaveAllowed(gfx::Movie& movie) {
    // Multiplayer has no single-player save context; its mode1 predicate can
    // dereference absent mission data even when a local player exists.
    if(uint8_t(movie.Native(0x8232D238,{})))return false;
    const uint32_t manager=Manager(),player=LocalPlayer(movie);
    if(!manager||!player)return false;
    if(!uint8_t(movie.Native(0x823540F8,{manager,player,1}))){TraceSaveFailure(movie,manager,player);return false;}
    return true;
}
bool BeginNativeSaveCurrent(gfx::Movie& movie,std::string& error) {
    if(uint8_t(movie.Native(0x8232D238,{}))){
        error="Saving is unavailable in this session.";return false;
    }
    const uint32_t manager=Manager(),player=LocalPlayer(movie);
    // Same mode1, slot0 and empty native UTF16 name as QuickSave82426940.
    if(!manager||!player||!Range(0x82091B4C,2)||kernel::R16(0x82091B4C)||
       !uint8_t(movie.Native(0x82355D60,{manager,player,1,0,0x82091B4C}))){
        error="The game cannot save in the current state. Try again after returning to normal play.";return false;
    }
    LOGR("native saves: current-world save request accepted filename=Quick.sav");
    error.clear();return true; // Completion still requires an observed file commit.
}
bool NativeArchiveLoadPending(){std::lock_guard lock(archive_mutex);CheckLoadLifetime();return !archive_load.key.empty();}
std::string TakeNativeArchiveLoadError(){std::lock_guard lock(archive_mutex);CheckLoadLifetime();auto result=std::move(archive_error);archive_error.clear();return result;}
}

PPC_FUNC(sub_823549D0) {
    std::unique_lock lock(archive_mutex);
    const uint32_t caller=uint32_t(ctx.lr);
    if(archive_load.key.empty()||(caller!=0x82300118&&caller!=0x823545C0)){
        lock.unlock();__imp__sub_823549D0(ctx,base);return;
    }
    const uint32_t manager=uint32_t(ctx.r[3]),out=uint32_t(ctx.r[4]),capacity=uint32_t(ctx.r[5]);
    if(archive_load.rejected||manager!=archive_load.manager||manager!=Manager()||!Record(manager,archive_load.key)||
       (caller==0x823545C0&&!archive_load.world_selected)||
       capacity<=archive_load.key.size()||!Range(out,uint32_t(archive_load.key.size()+1))){
        Fail("The selected save changed before loading. Reopen Saves and try again.");
        ctx.r[3]=0;return; // Never silently fall back to a different save.
    }
    std::memcpy(kernel::g_base+out,archive_load.key.c_str(),archive_load.key.size()+1);
    ctx.r[3]=1;
    if(caller==0x82300118)archive_load.world_selected=true;
    else archive_load={}; // Native caller now owns the key for message0xB6.
}

PPC_FUNC(sub_8232B198) {
    {std::lock_guard lock(archive_mutex);if(!archive_load.key.empty())Fail("The game could not load the selected save.",true);}
    __imp__sub_8232B198(ctx,base);
}

PPC_FUNC(sub_823000B8) {
    __imp__sub_823000B8(ctx,base);
    std::lock_guard lock(archive_mutex);
    if(!archive_load.key.empty()&&!uint8_t(ctx.r[3]))Fail("The game could not prepare the selected save's level.",true);
}

PPC_FUNC(sub_82326D08) {
    RefreshSelectedLoadArtwork(ctx);
    __imp__sub_82326D08(ctx,base);
}

PPC_FUNC(sub_82709480) {
    const uint32_t object=uint32_t(ctx.r[3]),device=uint32_t(ctx.r[4]),list=uint32_t(ctx.r[5]);
    const uint32_t sp=uint32_t(ctx.r[1]);
    if(!Range(object,9304)||!Range(device,8)||!Range(list,4)||sp<0x6000||!Range(sp-0x6000,0x6000)){
        __imp__sub_82709480(ctx,base);return;
    }
    const uint32_t scratch=(sp-0x4000)&~15u,temporary=scratch+9248;
    const uint32_t handle_at=temporary+64,count_at=temporary+68,size_at=temporary+72;
    const auto call=[&](uint32_t function,std::initializer_list<uint32_t> args) {
        PPCContext query=ctx;query.r[1]=(sp-0x5000)&~15u;
        kernel::W32(uint32_t(query.r[1]),sp);
        return uint32_t(kernel::CallGuest(query,function,args.begin(),args.size()));
    };
    if(call(0x82709850,{object,device,0})==1){ctx.r[3]=0;return;}
    call(0x822F9930,{list});
    kernel::W32(object+9300,0);kernel::W32(handle_at,UINT32_MAX);kernel::W32(size_at,0);
    if(call(0x826508B8,{kernel::R32(device),kernel::R32(device+4),1,0,30,size_at,handle_at})!=0){
        ctx.r[3]=1;return; // Preserve the native creation-failure convention.
    }
    const uint32_t handle=kernel::R32(handle_at);
    uint32_t total=0;bool failed=false;
    // The native fixed buffer holds 30 entries, not the entire PC save history.
    // Keep its first page intact while appending further pages to the native list.
    for(;;){
        const uint32_t buffer=total? scratch:object+60;
        kernel::W32(count_at,0);
        const uint32_t status=call(0x82651108,{handle,buffer,9240,count_at,0});
        if(status==18)break; // ERROR_NO_MORE_FILES
        const uint32_t count=kernel::R32(count_at);
        if(status!=0||count>30||total>65536-count){failed=true;break;}
        if(!count)break;
        if(!total)kernel::W32(object+9300,count);
        for(uint32_t i=0;i<count;++i){
            const uint32_t name=buffer+i*308+264;
            if(!std::memchr(base+name,0,42)){failed=true;break;}
            call(0x821104B0,{temporary,name});
            call(0x822F9A20,{temporary+32,list,temporary});
            call(0x821103E8,{temporary});
        }
        if(failed)break;
        total+=count;
    }
    call(0x8264FEE0,{handle});
    if(failed){call(0x822F9930,{list});kernel::W32(object+9300,0);total=0;}
    LOGR("native saves: enumerated %u content entries%s",total,failed?" (failed)":"");
    ctx.r[3]=total;
}
