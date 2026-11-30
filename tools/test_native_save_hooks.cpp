// Production native save selection against isolated, committed guest memory.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "xdk/hle.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace logx { void Write(Level,const char*,...) {} }
namespace mem { bool IsCommitted(uint32_t at) { MEMORY_BASIC_INFORMATION m{};return kernel::g_base&&VirtualQuery(kernel::g_base+at,&m,sizeof(m))&&m.State==MEM_COMMIT; } }
namespace {
constexpr uint32_t manager=0x100000,records=0x110000,client=0x120000,wrapper=0x130000,player=0x140000,connection=0x150000,stack=0x160000,output=0x170000;
constexpr const char* key="C2C0123456789ABCDEF";
constexpr const char* filename="C2C0123456789ABCDEF.sav";
unsigned checks=0,original_select=0,original_error=0,refreshes=0,requests=0;
bool refresh_ok=true,queue_ok=true,world_ok=true;
bool have_player=true,save_allowed=true,storage_busy=false,save_queued=true;
bool load_allowed=true,archive_valid=true;
bool require_session=false,session_ok=true,replace_connection=false;
unsigned session_prepares=0;
unsigned validations=0;
std::string validated_key;
unsigned save_requests=0;
constexpr uint32_t interface=0x82935E60,bundle=0x180000;
unsigned bundle_requests=0,bundle_resolves=0,bundle_releases=0;
std::string desired_bundle="Interface\\M01.bndl",released_bundle;
bool bundle_ok=true,resolver_ok=true,resolver_malformed=false,replace_bundle=false;
bool replace_bundle_owner=false;
PPCContext original_bundle_context{};
int mission_result=3;
unsigned catalog_size=0,catalog_offset=0,catalog_closed=0,catalog_fail_at=UINT32_MAX;
bool catalog_create_fail=false;
std::vector<std::string> catalog_names;
void Check(bool value,const char* message){++checks;if(!value){std::fprintf(stderr,"FAIL %u: %s\n",checks,message);std::exit(1);}}
void Commit(uint32_t at,size_t size){Check(VirtualAlloc(kernel::g_base+at,size,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixture");}
}
PPC_FUNC(__imp__sub_823549D0){++original_select;ctx.r[3]=0x77;}
PPC_FUNC(__imp__sub_8232B198){++original_error;ctx.r[3]=0x99;}
PPC_FUNC(__imp__sub_823000B8){ctx.r[3]=world_ok;}
PPC_FUNC(__imp__sub_82709480){Check(false,"valid catalog does not fall back to single-page routine");}
PPC_FUNC(__imp__sub_82326D08){
    ++bundle_requests;original_bundle_context=ctx;
    if(!kernel::R32(interface+0x3A4)&&bundle_ok){
        kernel::W32(interface+0x3A4,bundle);std::strcpy(reinterpret_cast<char*>(kernel::g_base+interface+0x3A8),desired_bundle.c_str());
    }
    ctx.r[3]=bundle_ok;
}
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t function,const uint32_t* args,size_t count){
    if(ctx.r[1]==stack-0x5000){
        if(function==0x82709850)return 0;
        if(function==0x822F9930){catalog_names.clear();return 0;}
        if(function==0x826508B8){Check(count==7&&args[4]==30,"catalog retains 30-item capacity");catalog_offset=0;W32(args[6],123);return catalog_create_fail?5:0;}
        if(function==0x82651108){
            Check(count==5&&args[0]==123&&args[2]==9240&&args[4]==0,"bounded synchronous catalog page");
            if(catalog_offset>=catalog_fail_at)return 5;
            if(catalog_offset==catalog_size)return 18;
            const auto n=std::min(30u,catalog_size-catalog_offset);W32(args[3],n);
            for(unsigned i=0;i<n;++i)std::snprintf(reinterpret_cast<char*>(g_base+args[1]+i*308+264),42,"Save%u",catalog_offset++);
            return 0;
        }
        if(function==0x821104B0){W32(args[0],args[1]);return args[0];}
        if(function==0x822F9A20){catalog_names.emplace_back(reinterpret_cast<char*>(g_base+R32(args[2])));return args[0];}
        if(function==0x821103E8)return 0;
        if(function==0x8264FEE0){++catalog_closed;return 0;}
        Check(false,"unexpected catalog native API");return 0;
    }
    Check(ctx.r[1]==stack-0x4000,"native query uses copied private guest stack");ctx.r[9]=0xBAD;ctx.lr=0xBAD;
    if(function==0x82325C08){
        Check(count==3&&args[0]==interface&&args[1]==3&&args[2]==0,"artwork target uses original mission-bundle filename resolver");
        ++bundle_resolves;
        if(resolver_malformed)std::memset(kernel::g_base+interface+0x3A8,'X',128);
        else std::strcpy(reinterpret_cast<char*>(kernel::g_base+interface+0x3A8),desired_bundle.c_str());
        if(replace_bundle)W32(interface+0x3A4,bundle+4);
        if(replace_bundle_owner)W32(0x82938FF8,manager+4);
        ctx.r[1]=0xBAD;
        return resolver_ok?interface+0x3A8:0;
    }
    if(function==0x82324268){
        Check(count==2&&args[0]==interface&&args[1]==3,"only the original kind3 bundle release ABI is used");
        ++bundle_releases;released_bundle=reinterpret_cast<const char*>(kernel::g_base+interface+0x3A8);
        W32(interface+0x3A4,0);W8(interface+0x3A8,0);return 0;
    }
    if(function==0x823569F8){Check(count==1&&args[0]==manager,"catalog refresh calls original manager method");++refreshes;W8(manager+0x248C,refresh_ok);return refresh_ok;}
    if(function==0x82426A80){Check(count==2&&args[0]==0&&args[1]>=records+0x11C&&(args[1]-records-0x11C)%0x230==0,"mission lookup uses actual cached world pointer");return kernel::R8(args[1])=='!'?uint32_t(-1):uint32_t(mission_result);}
    if(function==0x822FF348){Check(count==5&&args[1]==10&&args[2]==0&&args[3]==0&&args[4]==0,"archive uses original type10 request with no slot overrides");
        ++requests;W32(client+0xF18+0x230,10);return queue_ok&&(!require_session||R32(connection+0x298)==4);}
    if(function==0x823352B0){Check(count==2&&args[0]==connection&&args[1]==0,"main-menu load uses original SinglePlayer preparation ABI");
        ++session_prepares;if(session_ok)W32(connection+0x298,4);if(replace_connection)W32(0x82938A58,connection+0x1000);return session_ok;}
    if(function==0x822CFE88){Check(count==1&&args[0]==client,"native save resolves original primary local player");return have_player?player:0;}
    if(function==0x823540F8){Check(!storage_busy,"multiplayer never enters single-player save predicate");Check(count==3&&args[0]==manager&&args[1]==player&&args[2]==1,"native save availability retains original mode1 predicate");return save_allowed;}
    if(function==0x823544E8){Check(count==1&&args[0]==manager,"selected load retains original native load readiness predicate");return load_allowed;}
    if(function==0x8232D238){Check(count==0,"save availability retains native session-mode check");return storage_busy;}
    if(function==0x826AF500){Check(count==0,"failed save diagnoses original authored game-rule predicate");return 1;}
    if(function==0x82307340||function==0x823024A0){Check(count==1&&args[0]==player,"failed save diagnoses original player predicates");return 1;}
    if(function==0x82355D60){Check(count==5&&args[0]==manager&&args[1]==player&&args[2]==1&&args[3]==0&&args[4]==0x82091B4C,"current save uses exact native QuickSave mode/slot/empty-name arguments");++save_requests;return save_queued&&save_allowed&&!storage_busy;}
    Check(false,"unexpected native API");return 0;
}
}
namespace condemned2 { bool ValidateHistorySave(const std::string& key,std::string& error){++validations;validated_key=key;if(!archive_valid)error="Save payload checksum mismatch.";return archive_valid;} }
#include "../src/game/save_hooks.cpp"
using namespace condemned2;
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest space");
    Commit(0x100000,0x80000);Commit(0x82934000,0x1000);Commit(0x82935000,0x1000);Commit(0x82938000,0x1000);Commit(0x82936000,0x1000);Commit(0x82091000,0x1000);
    kernel::W32(0x82938FF8,manager);kernel::W32(manager,0x8201BF78);kernel::W32(manager+0x2480,records);kernel::W32(manager+0x2484,records+0x230);
    kernel::W32(0x829343AC,client);kernel::W32(wrapper,0x8200B5A0);kernel::W32(wrapper+4,wrapper+0x100);
    std::memcpy(kernel::g_base+records,filename,24);std::strcpy(reinterpret_cast<char*>(kernel::g_base+records+0x11C),"worlds\\sp\\mission_04\\m04.wld");
    PPCContext caller{};caller.r[1]=stack;caller.r[9]=0x12345678;caller.lr=0x1234;const auto original=caller;gfx::Movie movie(caller,wrapper);std::string error;
    Check(RefreshNativeSaveCatalog(movie,error)&&error.empty()&&refreshes==1,"native cache refresh is delegated and readiness checked");
    refresh_ok=false;Check(!RefreshNativeSaveCatalog(movie,error)&&!error.empty(),"native refresh failure is retryable");refresh_ok=true;
    Check(NativeSaveMission(movie,key)==3,"archive mission resolved through native cache metadata");
    mission_result=-1;Check(NativeSaveMission(movie,key)==-1,"unknown native world cannot be loaded from catalog");mission_result=3;
    Check(NativeSaveMission(movie,"missing")==-1,"missing cache record has no fabricated mission");
    const auto select=[&](uint32_t return_to,uint32_t cap=32,uint32_t owner=manager){PPCContext c{};c.r[3]=owner;c.r[4]=output;c.r[5]=cap;c.r[8]=0x87654321;c.lr=return_to;sub_823549D0(c,kernel::g_base);Check(c.r[8]==0x87654321&&c.lr==return_to,"selector preserves non-result registers");return c.r[3];};
    const auto aborted=[&](){PPCContext c{};sub_8232B198(c,kernel::g_base);Check(!NativeArchiveLoadPending(),"native abort releases rejected transaction");};
    Check(select(0x82300118)==0x77&&original_select==1,"unarmed selector is exactly native");
    for(const std::string bad:{"Checkpoint","C2C0123456789abcDEF","C2X0123456789ABCDEF","../C2C0123456789ABCDEF"})
        Check(!BeginNativeArchiveLoad(movie,bad,error)&&!NativeArchiveLoadPending(),"invalid archive keys never arm or dispatch");
    Check(BeginNativeArchiveLoad(movie,key,error)&&NativeArchiveLoadPending()&&requests==1,"known archive arms original load flow");
    Check(!BeginNativeArchiveLoad(movie,key,error)&&requests==1,"duplicate load cannot replace selected archive");
    Check(!RefreshNativeSaveCatalog(movie,error),"cache cannot refresh under active selection");
    Check(select(0x12345678)==0x77&&original_select==2&&NativeArchiveLoadPending(),"unrelated most-recent query remains native while loading");
    std::memset(kernel::g_base+output,0xCC,40);
    Check(select(0x82300118)==1&&std::strcmp(reinterpret_cast<char*>(kernel::g_base+output),filename)==0&&kernel::R8(output+24)==0xCC,"world selection receives exact package filename including .sav with bounded NUL write");
    Check(NativeArchiveLoadPending(),"selected key stays pinned between world selection and file request");
    kernel::W32(client+0xF18+0x230,13);
    bool pending_on_other_thread=false;uint64_t selected_on_other_thread=0;
    std::thread final_phase([&](){pending_on_other_thread=NativeArchiveLoadPending();selected_on_other_thread=select(0x823545C0);});final_phase.join();
    Check(pending_on_other_thread&&selected_on_other_thread==1&&!NativeArchiveLoadPending(),"phase13 retains and consumes same archive key across native callback threads");
    Check(select(0x82300118)==0x77,"later independent load returns to native selection");
    Check(BeginNativeArchiveLoad(movie,key,error),"load can be rearmed after completion");
    Check(select(0x823545C0)==0&&NativeArchiveLoadPending()&&!TakeNativeArchiveLoadError().empty(),"final key cannot be consumed before world selection");
    Check(TakeNativeArchiveLoadError().empty(),"load errors consumed once");
    Check(select(0x82300118)==0&&original_select==3,"rejected armed transaction cannot fall back to a different most-recent save");aborted();
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm capacity test");std::memset(kernel::g_base+output,0xCC,40);
    Check(select(0x82300118,23)==0&&kernel::R8(output)==0xCC&&NativeArchiveLoadPending(),"undersized output fails without corruption or falling back to another save");aborted();
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm stale record test");kernel::W8(records,'X');
    Check(select(0x82300118)==0&&NativeArchiveLoadPending(),"changed native catalog fails closed");kernel::W8(records,'C');aborted();
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm changed owner test");
    Check(select(0x82300118,32,manager+0x10)==0&&NativeArchiveLoadPending(),"wrong manager cannot consume selected key");aborted();
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm cancellation test");kernel::W32(client+0xF18+0x230,8);
    Check(NativeArchiveLoadPending()&&!TakeNativeArchiveLoadError().empty(),"unexpected native request rejects selection without enabling original fallback");
    Check(TakeNativeArchiveLoadError().empty(),"retained rejection does not recreate errors on every display poll");
    Check(BeginNativeArchiveLoad(movie,key,error),"explicit retry retires abandoned request and arms selected save again");aborted();
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm replacement owner test");kernel::W32(0x829343AC,client+0x10000);
    Check(!NativeArchiveLoadPending(),"definitively replaced native client releases abandoned transaction");kernel::W32(0x829343AC,client);
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm early failure test");world_ok=false;PPCContext fail{};sub_823000B8(fail,kernel::g_base);
    Check(!NativeArchiveLoadPending()&&!fail.r[3]&&!TakeNativeArchiveLoadError().empty(),"early native world rejection clears selection without changing result");world_ok=true;
    Check(BeginNativeArchiveLoad(movie,key,error),"rearm shared failure test");const auto before_error=original_error;sub_8232B198(fail,kernel::g_base);
    Check(!NativeArchiveLoadPending()&&original_error==before_error+1&&fail.r[3]==0x99,"native error callback keeps original behavior and clears selection");
    queue_ok=false;Check(!BeginNativeArchiveLoad(movie,key,error)&&!NativeArchiveLoadPending()&&!error.empty(),"rejected initial native request does not remain armed");queue_ok=true;
    kernel::W32(manager+0x2484,records+0x231);Check(!BeginNativeArchiveLoad(movie,key,error),"malformed cache stride cannot be traversed");kernel::W32(manager+0x2484,records+0x230);
    std::memset(kernel::g_base+records+0x11C,'A',260);Check(NativeSaveMission(movie,key)==-1,"unterminated native world path is rejected before calling title code");
    const auto save_record=[&](unsigned index,const char* name,int64_t saved,int64_t used,const char* world="worlds\\sp\\mission_04\\m04.wld"){
        const uint32_t at=records+index*0x230;std::memset(kernel::g_base+at,0,0x230);
        std::strcpy(reinterpret_cast<char*>(kernel::g_base+at),name);std::strcpy(reinterpret_cast<char*>(kernel::g_base+at+0x11C),world);
        kernel::W64(at+0x220,uint64_t(saved));kernel::W64(at+0x228,uint64_t(used));
    };
    const auto complete_latest=[&](const char* expected){
        Check(select(0x82300118)==1&&std::strcmp(reinterpret_cast<char*>(kernel::g_base+output),expected)==0,"latest world selection pins exact native filename");
        Check(select(0x823545C0)==1&&std::strcmp(reinterpret_cast<char*>(kernel::g_base+output),expected)==0&&!NativeArchiveLoadPending(),"latest final load uses same native filename");
    };
    kernel::W32(0x82938A58,connection);kernel::W32(connection,0x8201A5A0);kernel::W32(connection+0x298,5);
    std::strcpy(reinterpret_cast<char*>(kernel::g_base+records+0x11C),"worlds\\sp\\mission_04\\m04.wld");
    require_session=true;
    Check(!BeginNativeArchiveLoad(movie,key,error)&&!session_prepares&&!NativeArchiveLoadPending(),"in-session route preserves behavior and cannot manufacture a main-menu session");
    Check(BeginNativeMenuArchiveLoad(movie,key,error)&&session_prepares==1,"main-menu archive prepares SinglePlayer before dispatching original type10");
    Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&session_prepares==1,"duplicate archive load cannot recreate the prepared session");complete_latest(filename);
    const auto before_menu_failure=requests;
    Check(!BeginNativeMenuArchiveLoad(movie,"../bad",error)&&session_prepares==1&&requests==before_menu_failure,"invalid menu archive cannot prepare a session");
    kernel::W8(records,'X');Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&session_prepares==1&&requests==before_menu_failure,"missing menu archive cannot prepare a session");kernel::W8(records,'C');
    kernel::W32(0x82938A58,0);Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&requests==before_menu_failure,"missing connection owner cannot dispatch a menu load");kernel::W32(0x82938A58,connection);
    kernel::W32(connection,0);Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&requests==before_menu_failure,"wrong connection type cannot receive session setup");kernel::W32(connection,0x8201A5A0);
    session_ok=false;Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&!error.empty()&&!NativeArchiveLoadPending()&&requests==before_menu_failure,"failed original session preparation clears selection without queueing");session_ok=true;
    replace_connection=true;Check(!BeginNativeMenuArchiveLoad(movie,key,error)&&!NativeArchiveLoadPending()&&requests==before_menu_failure,"session owner replacement aborts the exact selected request");replace_connection=false;kernel::W32(0x82938A58,connection);
    Check(BeginNativeMenuArchiveLoad(movie,key,error)&&error.empty(),"main-menu archive can retry after preparation failure");complete_latest(filename);
    kernel::W8(manager+0x248C,1);kernel::W32(manager+0x2484,records+2*0x230);save_record(1,"Checkpoint.sav",1,1);
    kernel::W32(connection+0x298,5);const auto before_menu_checkpoint=session_prepares;
    Check(BeginNativeMenuCheckpointLoad(movie,error)&&session_prepares==before_menu_checkpoint+1,"main-menu checkpoint prepares the original session once");complete_latest("Checkpoint.sav");
    const auto before_busy_checkpoint=requests;const auto before_busy_prepare=session_prepares;
    kernel::W8(manager+0x2478,1);
    Check(!BeginNativeMenuCheckpointLoad(movie,error)&&requests==before_busy_checkpoint&&session_prepares==before_busy_prepare,"main-menu checkpoint preserves active-save guard before session setup");kernel::W8(manager+0x2478,0);
    load_allowed=false;
    Check(!BeginNativeMenuCheckpointLoad(movie,error)&&requests==before_busy_checkpoint&&session_prepares==before_busy_prepare,"main-menu checkpoint preserves native readiness before session setup");load_allowed=true;
    kernel::W32(manager+0x2484,records+0x230);
    Check(!BeginNativeMenuCheckpointLoad(movie,error)&&requests==before_busy_checkpoint&&session_prepares==before_busy_prepare,"missing main-menu checkpoint cannot initialize or load another save");
    require_session=false;const auto menu_prepares=session_prepares;
    Check(BeginNativeArchiveLoad(movie,key,error)&&session_prepares==menu_prepares,"pause archive does not repeat SinglePlayer setup");complete_latest(filename);
    kernel::W8(manager+0x248C,1);kernel::W32(manager+0x2484,records+6*0x230);
    save_record(0,filename,100,10000);save_record(1,"Checkpoint.sav",300,300);save_record(2,"Quick.sav",200,200);
    save_record(3,"Reload.sav",1000,1000);save_record(4,"C2M1111111111111111.sav",1000,1000,"!unknown");save_record(5,"Slot01.sav",2000,2000);
    Check(BeginNativeCheckpointLoad(movie,error),"checkpoint action accepts exact original checkpoint");
    Check(!BeginNativeCheckpointLoad(movie,error),"checkpoint action cannot replace an active selected load");complete_latest("Checkpoint.sav");
    save_record(0,filename,10000,10000);save_record(2,"Quick.sav",20000,20000);
    Check(BeginNativeCheckpointLoad(movie,error),"checkpoint action ignores newer manual and archive saves");complete_latest("Checkpoint.sav");
    save_record(1,"Reload.sav",300,300);const auto checkpoint_rejections=requests;
    Check(!BeginNativeCheckpointLoad(movie,error)&&requests==checkpoint_rejections&&!NativeArchiveLoadPending(),"absent checkpoint never falls back to another save");
    save_record(1,"Checkpoint.sav",300,300,"!unknown");Check(!BeginNativeCheckpointLoad(movie,error)&&requests==checkpoint_rejections,"checkpoint rejects unknown world metadata");
    save_record(1,"Checkpoint.sav",300,300);kernel::W8(manager+0x248C,0);
    Check(!BeginNativeCheckpointLoad(movie,error)&&requests==checkpoint_rejections,"checkpoint requires refreshed native catalog");kernel::W8(manager+0x248C,1);
    kernel::W8(manager+0x2478,1);Check(!BeginNativeCheckpointLoad(movie,error)&&requests==checkpoint_rejections,"checkpoint cannot load during a native save write");kernel::W8(manager+0x2478,0);
    load_allowed=false;Check(!BeginNativeCheckpointLoad(movie,error)&&requests==checkpoint_rejections,"checkpoint preserves native storage and client readiness");load_allowed=true;
    Check(BeginNativeCheckpointLoad(movie,error)&&error.empty(),"checkpoint retries successfully when native busy state clears");complete_latest("Checkpoint.sav");
    save_record(0,filename,100,10000);save_record(2,"Quick.sav",200,200);
    Check(BeginNativeLatestLoad(movie,error)&&validations==0,"latest chooses checkpoint despite older archive recently loaded and unrelated newer slot/reload");complete_latest("Checkpoint.sav");
    save_record(2,"Quick.sav",400,1);Check(BeginNativeLatestLoad(movie,error),"latest includes original manual save even without successful archive");complete_latest("Quick.sav");
    save_record(4,"C2M1111111111111111.sav",500,1);Check(BeginNativeLatestLoad(movie,error)&&validated_key=="C2M1111111111111111","latest includes validated manual archive");complete_latest("C2M1111111111111111.sav");
    archive_valid=false;const auto before_corrupt=requests;Check(!BeginNativeLatestLoad(movie,error)&&error=="Save payload checksum mismatch."&&requests==before_corrupt&&!NativeArchiveLoadPending(),"corrupt newest archive fails without silently loading an older save");archive_valid=true;
    save_record(0,filename,600,1);Check(BeginNativeLatestLoad(movie,error),"latest includes validated checkpoint archive");
    Check(!BeginNativeLatestLoad(movie,error),"latest cannot replace another selected load");complete_latest(filename);
    kernel::W32(manager+0x2484,records);const auto no_save_requests=requests;
    Check(!BeginNativeLatestLoad(movie,error)&&!error.empty()&&requests==no_save_requests,"empty native catalog does not queue a load");
    kernel::W32(manager+0x2484,records+0x230);save_record(0,"../Quick.sav",9999,9999);
    Check(!BeginNativeLatestLoad(movie,error)&&requests==no_save_requests,"unrecognized native filename cannot become latest");
    save_record(0,"Checkpoint.sav",900,900,"");Check(!BeginNativeLatestLoad(movie,error),"latest requires nonempty valid world metadata");
    std::memset(kernel::g_base+records+0x11C,'A',260);Check(!BeginNativeLatestLoad(movie,error),"latest rejects unterminated world before native mission query");
    save_record(0,"Quick.sav",900,900);kernel::W8(manager+0x248C,0);Check(!BeginNativeLatestLoad(movie,error),"latest requires refreshed catalog readiness");kernel::W8(manager+0x248C,1);
    kernel::W8(manager+0x2478,1);Check(!BeginNativeLatestLoad(movie,error),"latest cannot load while checkpoint write is active");kernel::W8(manager+0x2478,0);
    load_allowed=false;Check(!BeginNativeLatestLoad(movie,error),"latest preserves native storage/client loading safety");load_allowed=true;
    kernel::W32(manager+0x2484,records+0x231);Check(!BeginNativeLatestLoad(movie,error),"latest rejects malformed cache stride");
    Check(!NativeSaveAllowed(movie)&&!BeginNativeSaveCurrent(movie,error)&&save_requests==0,"native save refuses non-playing title state");kernel::W32(0x82936328,2);
    have_player=false;Check(!NativeSaveAllowed(movie)&&!BeginNativeSaveCurrent(movie,error)&&save_requests==0,"missing local player never dispatches save");have_player=true;
    Check(NativeSaveAllowed(movie),"native predicate accepts allowed current-world save independent of GFx receiver");
    save_allowed=false;Check(!NativeSaveAllowed(movie)&&!BeginNativeSaveCurrent(movie,error)&&!error.empty(),"native unsafe-state rejection is preserved by preflight and save request");save_allowed=true;
    storage_busy=true;{const auto before=save_requests;Check(!NativeSaveAllowed(movie)&&!BeginNativeSaveCurrent(movie,error)&&save_requests==before,"multiplayer rejects save preview and request before single-player native calls");}storage_busy=false;
    save_queued=false;Check(!BeginNativeSaveCurrent(movie,error)&&!error.empty(),"native Save failure is not mistaken for successful dispatch");save_queued=true;
    Check(BeginNativeSaveCurrent(movie,error)&&error.empty(),"native current save reports accepted request only; persistence remains observer-owned");
    kernel::W32(manager+0x2484,records+0x230);save_record(0,filename,600,1);
    kernel::W32(interface,0x82019B8C);
    const auto set_bundle=[&](const char* name,uint32_t handle=bundle){
        kernel::W32(interface+0x3A4,handle);std::memset(kernel::g_base+interface+0x3A8,0,128);
        std::strcpy(reinterpret_cast<char*>(kernel::g_base+interface+0x3A8),name);
    };
    const auto cached_bundle=[&](){return std::string(reinterpret_cast<const char*>(kernel::g_base+interface+0x3A8));};
    const auto request_bundle=[&](uint32_t return_to=0x8231F838,uint32_t kind=3,uint32_t owner=interface,uint32_t sp=stack){
        PPCContext c=caller;c.lr=return_to;c.r[1]=sp;c.r[3]=owner;c.r[4]=kind;c.r[5]=0;auto expected=c;
        const auto before=bundle_requests;sub_82326D08(c,kernel::g_base);
        Check(bundle_requests==before+1&&std::memcmp(&original_bundle_context,&expected,sizeof(c))==0,"original bundle request runs once with every caller register unchanged");
        expected.r[3]=bundle_ok;Check(std::memcmp(&c,&expected,sizeof(c))==0,"original native bundle result and non-result registers are preserved");
        return uint64_t(c.r[3]);
    };
    const auto arm_artwork=[&](){Check(BeginNativeArchiveLoad(movie,key,error),"arm artwork archive test");Check(select(0x82300118)==1,"selected save world resolves before artwork request");};
    set_bundle("Interface\\M02.bndl");request_bundle();
    Check(!bundle_resolves&&!bundle_releases&&cached_bundle()=="Interface\\M02.bndl","unselected native loads do not change bundle lifetime");
    Check(BeginNativeArchiveLoad(movie,key,error),"arm artwork before world selection");request_bundle();
    Check(!bundle_resolves&&!bundle_releases,"pinned save alone cannot release artwork before native world selection");
    Check(select(0x82300118)==1,"world selection arms exact artwork boundary");
    request_bundle(0x8231FA14);request_bundle(0x8231F838,2);request_bundle(0x8231F838,3,interface+4);
    kernel::W32(interface,0);request_bundle();kernel::W32(interface,0x82019B8C);request_bundle(0x8231F838,3,interface,0x1000);
    Check(!bundle_resolves&&!bundle_releases,"other callers, kinds, owners, interface types and invalid stacks keep original behavior");
    Check(request_bundle()==1&&bundle_resolves==1&&bundle_releases==1&&released_bundle=="Interface\\M02.bndl"&&cached_bundle()==desired_bundle,"cross-chapter selected load releases cached old name then loads actual chapter bundle");
    Check(NativeArchiveLoadPending()&&TakeNativeArchiveLoadError().empty(),"artwork refresh preserves pinned save and native completion lifecycle");
    Check(select(0x823545C0)==1&&!NativeArchiveLoadPending(),"artwork refresh cannot consume selected save before final load");
    const auto completed_resolves=bundle_resolves;set_bundle("Interface\\M02.bndl");request_bundle();
    Check(bundle_resolves==completed_resolves&&cached_bundle()=="Interface\\M02.bndl","consumed load cannot release later unrelated artwork");
    arm_artwork();set_bundle("interface\\m01.bndl");const auto same_releases=bundle_releases;request_bundle();
    Check(bundle_releases==same_releases&&cached_bundle()=="interface\\m01.bndl","same chapter compares case-insensitively and restores original cached filename");aborted();
    arm_artwork();set_bundle("",0);const auto absent_resolves=bundle_resolves;request_bundle();
    Check(bundle_resolves==absent_resolves&&bundle_releases==same_releases&&cached_bundle()==desired_bundle,"absent bundle goes directly through unchanged original request");aborted();
    arm_artwork();set_bundle("");const auto malformed_resolves=bundle_resolves;request_bundle();
    std::memset(kernel::g_base+interface+0x3A8,'X',128);request_bundle();
    set_bundle("Interface\\M02.bndl");kernel::W8(interface+0x3A8,1);request_bundle();
    Check(bundle_resolves==malformed_resolves&&bundle_releases==same_releases,"empty, unterminated and nonprintable cached filenames never release a bundle");aborted();
    arm_artwork();set_bundle("Interface\\M02.bndl");resolver_ok=false;request_bundle();resolver_ok=true;
    Check(bundle_releases==same_releases&&cached_bundle()=="Interface\\M02.bndl","failed filename resolution restores cache bytes and preserves loaded bundle");
    resolver_malformed=true;request_bundle();resolver_malformed=false;
    Check(bundle_releases==same_releases&&cached_bundle()=="Interface\\M02.bndl","unterminated target filename restores cache without a release");
    desired_bundle="";request_bundle();desired_bundle="Interface\\M01.bndl";
    Check(bundle_releases==same_releases&&cached_bundle()=="Interface\\M02.bndl","empty target filename preserves old chapter and native request");
    replace_bundle=true;request_bundle();replace_bundle=false;
    Check(bundle_releases==same_releases&&kernel::R32(interface+0x3A4)==bundle+4&&cached_bundle()==desired_bundle,"resolver-side owner replacement cannot release or overwrite the replacement bundle");aborted();
    arm_artwork();set_bundle("Interface\\M02.bndl");replace_bundle_owner=true;request_bundle();replace_bundle_owner=false;kernel::W32(0x82938FF8,manager);
    Check(bundle_releases==same_releases&&cached_bundle()=="Interface\\M02.bndl","save-manager replacement during resolution preserves original bundle and cache");aborted();
    arm_artwork();set_bundle("Interface\\M02.bndl");Check(select(0x82300118,1)==0,"reject incomplete selected-save output");
    const auto rejected_resolves=bundle_resolves;request_bundle();
    Check(bundle_resolves==rejected_resolves&&bundle_releases==same_releases,"rejected save cannot alter mission artwork ownership");aborted();
    arm_artwork();set_bundle("Interface\\M02.bndl");bundle_ok=false;
    Check(request_bundle()==0&&bundle_releases==same_releases+1&&kernel::R32(interface+0x3A4)==0,"failed original chapter request retains original false result after native release");
    Check(NativeArchiveLoadPending()&&TakeNativeArchiveLoadError().empty(),"bundle request failure leaves original native readiness and error handling in charge");
    bundle_ok=true;request_bundle();Check(cached_bundle()==desired_bundle,"original loader can retry after chapter bundle request failure");aborted();
    save_record(0,"Checkpoint.sav",700,1);set_bundle("Interface\\M02.bndl");const auto checkpoint_releases=bundle_releases;
    Check(BeginNativeMenuCheckpointLoad(movie,error)&&select(0x82300118)==1,"main-menu checkpoint pins its world before original artwork request");request_bundle();
    Check(bundle_releases==checkpoint_releases+1&&cached_bundle()==desired_bundle,"native checkpoint selection receives same narrowly scoped cross-chapter artwork refresh");
    Check(select(0x823545C0)==1&&!NativeArchiveLoadPending(),"refreshed checkpoint still completes original selected-save flow");
    Check(std::memcmp(&caller,&original,sizeof(caller))==0,"native calls preserve original caller PPC context");
    for(unsigned size:{0u,1u,30u,31u,60u,64u,128u}){
        catalog_size=size;auto c=caller;c.r[3]=manager;c.r[4]=wrapper;c.r[5]=output;
        const auto closed=catalog_closed;sub_82709480(c,kernel::g_base);
        Check(c.r[3]==size&&catalog_names.size()==size,"all catalog pages reach native filename list");
        Check(catalog_closed==closed+1,"catalog handle closed exactly once");
        for(unsigned i=0;i<size;++i)Check(catalog_names[i]=="Save"+std::to_string(i),"catalog preserves order without duplicates");
        Check(kernel::R32(manager+9300)==std::min(30u,size),"fixed object buffer count remains bounded");
        Check(c.r[1]==caller.r[1]&&c.lr==caller.lr&&c.r[9]==caller.r[9],"catalog preserves caller context");
    }
    catalog_fail_at=30;auto c=caller;c.r[3]=manager;c.r[4]=wrapper;c.r[5]=output;
    auto closed=catalog_closed;sub_82709480(c,kernel::g_base);
    Check(c.r[3]==0&&catalog_names.empty()&&catalog_closed==closed+1,"later-page failure clears partial catalog and closes handle");
    catalog_create_fail=true;c.r[3]=manager;closed=catalog_closed;sub_82709480(c,kernel::g_base);
    Check(c.r[3]==1&&catalog_names.empty()&&catalog_closed==closed,"creation failure preserves native result without closing invalid handle");
    std::printf("PASS: %u native save lifecycle and exact ABI checks\n",checks);VirtualFree(kernel::g_base,0,MEM_RELEASE);
}
