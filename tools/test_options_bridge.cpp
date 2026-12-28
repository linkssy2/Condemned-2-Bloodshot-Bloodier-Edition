// Production queue and native bridge, isolated GFx host. No running game or files.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <limits>
#include "xdk/hle.h"
#include "common/save_history.h"
#include "common/input.h"
namespace kernel { uint8_t* g_base = nullptr; }
namespace logx { void Write(Level,const char*,...) {} }
namespace {
constexpr uint32_t wrapper=0x10000,other=0x11000,view=0x12000,top=0x50000,strings=0x60000;
unsigned checks=0,abis=0,gets=0,saves=0,exits=0;
uint32_t text_language=1;
unsigned language_changes=0, language_failures=0;
bool pending_text_refresh=false;
std::string fail_path,missing;
int fail_count=0;
bool refuse_child_exit=false;
bool pc_open=false,pc_suspend=false,open_ok=true,bad_attach=false,bad_field=false,bad_readback=false;
int opened_page=-1,opens=0,attaches=0;
int preview_page=-1,previews=0;
bool prepare_ok=true,challenge=false,after_transition=false;
unsigned prepares=0,single_entries=0,loads=0,confirmations=0;
condemned2::SaveHistoryState history;
bool native_can_save=true,history_valid=true,catalog_refresh_ok=true,archive_pending=false;
unsigned catalog_refreshes=0,archive_loads=0,quick_saves=0,menu_closes=0;
std::string loaded_key,archive_error;
condemned2::SaveHotkey save_hotkey=condemned2::SaveHotkey::None;
bool host_playing=false,latest_available=true;
unsigned latest_loads=0,checkpoint_loads=0;
unsigned menu_loads=0,main_closes=0;
bool checkpoint_load_ok=true,menu_load_ok=true;
bool profile_ready=true,profile_read_ok=true;
unsigned deleted_saves=0;
bool deferred_pause_exit=false,quiet_exit_pending=false;
std::string checkpoint="Rock Bottom|November 25, 2026 7:00 PM";
std::string mission_name="Rock Bottom",localized_name="Rock Bottom";
double checkpoint_mission=0;
bool opened_main=false;
double clone_depth=10;
void Check(bool v,const char* text){++checks;if(!v){std::fprintf(stderr,"FAIL %u: %s\n",checks,text);std::exit(1);}}
void Abi(bool v,const char* text){++abis;if(!v){std::fprintf(stderr,"FAIL ABI %u: %s\n",abis,text);std::exit(1);}}
}
namespace mem { bool IsCommitted(uint32_t p){return p>=0x10000&&p<0x70000;} }
namespace condemned2 {
bool SaveHotkeyPending(){return save_hotkey!=SaveHotkey::None;}
SaveHotkey TakeSaveHotkey(){const auto value=save_hotkey;save_hotkey=SaveHotkey::None;return value;}
PromptState GetPromptState(){PromptState state;state.gameplay=host_playing;return state;}
SaveHistoryState GetSaveHistory(){return history;}
bool ValidateHistorySave(const std::string& key,std::string& error){
    const bool valid=history_valid&&std::any_of(history.entries.begin(),history.entries.end(),[&](const auto& e){return e.key==key;});
    error=valid?"":"Saved file is unavailable.";return valid;
}
bool DeleteHistorySave(const std::string& key,uint64_t revision,std::string& error){
    if(revision!=history.revision){error="The save list changed. Select the save again.";return false;}
    if(!ValidateHistorySave(key,error))return false;
    std::erase_if(history.entries,[&](const auto& e){return e.key==key;});++history.revision;++deleted_saves;return true;
}
void ReportSaveHistoryError(std::string error){history.error=std::move(error);++history.revision;}
namespace gfx { class Movie; }
uint32_t NativeTextLanguage(){return text_language;}
bool ApplyNativeTextLanguage(gfx::Movie&,uint32_t language,std::string& error){
    if(language==text_language&&!pending_text_refresh){error.clear();return true;}
    if(language_failures){--language_failures;error="Text language could not be loaded.";return false;}
    if(language!=text_language)++language_changes;
    text_language=language;pending_text_refresh=false;error.clear();return true;
}
bool RefreshNativeSaveCatalog(gfx::Movie&,std::string& error){++catalog_refreshes;error=catalog_refresh_ok?"":"Native catalog is unavailable.";return catalog_refresh_ok;}
int NativeSaveMission(gfx::Movie&,std::string_view){return 0;}
bool BeginNativeArchiveLoad(gfx::Movie&,const std::string& key,std::string& error){
    Abi(!archive_pending,"archive request is one-shot");++archive_loads;loaded_key=key;archive_pending=true;after_transition=true;error.clear();return true;
}
bool NativeArchiveLoadPending(){return archive_pending;}
bool NativeSaveAllowed(gfx::Movie&){return native_can_save;}
bool BeginNativeSaveCurrent(gfx::Movie&,std::string& error){
    Abi(menu_closes==1||host_playing,"save starts after native menu close or from gameplay");
    if(!native_can_save||fail_path=="_root.player.objMonolithSave.QuickSave"){
        error="The native game could not request a save.";return false;
    }
    ++quick_saves;error.clear();return true;
}
bool BeginNativeLatestLoad(gfx::Movie&,std::string& error){
    if(!latest_available){error="No completed save is available.";return false;}
    ++latest_loads;archive_pending=true;after_transition=true;error.clear();return true;
}
bool BeginNativeCheckpointLoad(gfx::Movie&,std::string& error){
    if(!checkpoint_load_ok){error="Checkpoint is unavailable.";return false;}
    ++checkpoint_loads;archive_pending=true;after_transition=true;error.clear();return true;
}
bool BeginNativeMenuArchiveLoad(gfx::Movie& movie,const std::string& key,std::string& error){
    Abi(main_closes==1&&!single_entries&&!host_playing,"main archive prepares session after final Options cleanup without a mission-menu detour");
    if(!menu_load_ok){error="Single-player session could not start.";return false;}
    ++menu_loads;return BeginNativeArchiveLoad(movie,key,error);
}
bool BeginNativeMenuCheckpointLoad(gfx::Movie& movie,std::string& error){
    Abi(main_closes==1&&!single_entries&&!host_playing,"main checkpoint uses its own session preparation after final Options cleanup");
    if(!menu_load_ok){error="Single-player session could not start.";return false;}
    ++menu_loads;return BeginNativeCheckpointLoad(movie,error);
}
std::string TakeNativeArchiveLoadError(){auto out=std::move(archive_error);archive_error.clear();return out;}
bool PcSettingsOpen(){return pc_open;}
bool OpenPcSettings(int page,bool main){++opens;opened_page=page;opened_main=main;if(open_ok)pc_open=true;return open_ok;}
bool PreviewPcSettings(int page,bool main){++previews;if(!pc_open){preview_page=page;opened_main=main;}return true;}
bool ActivatePcSettings(bool pointer){Abi(!pointer,"native Enter does not impersonate a pointer click");return OpenPcSettings(preview_page,opened_main);}
bool PrepareNativeSaveLoad(){++prepares;if(prepare_ok)pc_open=false;return prepare_ok;}
void SetPcSettingsSuspended(bool value){pc_suspend=value;}
}
#include "../src/common/native_options.cpp"
#include "../src/game/options_bridge.cpp"
using namespace condemned2;
using gfx::Movie;
using gfx::Value;
namespace condemned2 {
bool CloseNativeOptionsForLoad(Movie& movie,bool main,std::string& error){
    quiet_exit_pending=true;
    const bool closed=movie.Invoke(main?"_root.c_options.ExitRootOptionsMenu":"_root.player.CloseMenus",{});
    if(!closed)quiet_exit_pending=false;
    error=closed?"":"The game could not leave Options. Try loading again.";
    return closed;
}
void CancelNativeOptionsLoadExit(){quiet_exit_pending=false;}
bool NativeProfileSaveReady(Movie&,bool& ready,std::string& error){
    ready=profile_ready;error=profile_read_ok?"":"Profile storage is unavailable.";return profile_read_ok;
}
}
namespace {
std::map<std::string,Value> properties;
std::vector<std::string> calls;
std::vector<std::string> string_conversions;
std::string option,prompts;
int main_state=6;
std::string String(uint32_t p){return static_cast<const char*>(kernel::HostPtr(p));}
Value Decode(uint32_t p){Value v;v.type=kernel::R32(p);if(v.type==2)v.number=kernel::R8(p+8)!=0;
    if(v.type==3)v.number=std::bit_cast<double>(kernel::R64(p+8));if(v.type==4)v.text=String(kernel::R32(p+8));return v;}
void Encode(uint32_t p,const Value& v){kernel::W32(p,v.type);kernel::W64(p+8,0);
    if(v.type==2)kernel::W8(p+8,v.number!=0);if(v.type==3)kernel::W64(p+8,std::bit_cast<uint64_t>(v.number));
    if(v.type==4){std::memcpy(kernel::HostPtr(strings),v.text.c_str(),v.text.size()+1);kernel::W32(p+8,strings);}}
void Object(const std::string& p){properties[p]=Value::String(p);}
void Clip(const std::string& p){Object(p);properties[p+"._visible"]=Value::Bool(true);}
void FieldValues(const NativeOptionsValues& v){const std::string p=option+".m_MonolithOptions.";
    for(auto [n,x]:{std::pair{"SoundFXVolume",v.sound_fx},{"MusicVolume",v.music},{"SpeechVolume",v.speech},{"Gamma",v.gamma},{"AimSensitivity",v.look_speed}})properties[p+n]=Value::Number(x);
    for(auto [n,x]:{std::pair{"InvertYAxis",v.invert_y},{"Crosshairs",v.crosshairs},{"Subtitles",v.subtitles},{"Vibration",v.vibration}})properties[p+n]=Value::Bool(x);
    properties[p+"ControlScheme"]=Value::Number(v.control_scheme);
}
PPCContext Context(){PPCContext c{};c.r[1]=top;c.r[3]=wrapper;c.r[9]=0x12345678;c.lr=0x8221AE28;return c;}
void Reset(bool main=true){native_options::End(wrapper);native_options::Begin(wrapper,main);properties.clear();calls.clear();fail_path.clear();missing.clear();fail_count=0;refuse_child_exit=false;gets=saves=exits=0;main_state=6;
    text_language=1;language_changes=language_failures=0;pending_text_refresh=false;
    history={};save_watch={};load_watch={};catalog_history_revision=0;native_can_save=history_valid=catalog_refresh_ok=true;archive_pending=false;deleted_saves=0;
    deferred_pause_exit=quiet_exit_pending=false;
    save_hotkey=SaveHotkey::None;host_playing=false;latest_available=checkpoint_load_ok=menu_load_ok=profile_ready=profile_read_ok=true;latest_loads=checkpoint_loads=menu_loads=main_closes=0;PublishSaveNotice(SaveNoticeKind::None,{});
    catalog_refreshes=archive_loads=quick_saves=menu_closes=0;loaded_key.clear();archive_error.clear();
    save_handoff={};prepare_ok=true;challenge=after_transition=false;prepares=single_entries=loads=confirmations=0;checkpoint="Rock Bottom|November 25, 2026 7:00 PM";
    mission_name=localized_name="Rock Bottom";checkpoint_mission=0;
    string_conversions.clear();
    pc_open=pc_suspend=bad_attach=bad_field=bad_readback=opened_main=false;open_ok=true;opened_page=-1;opens=attaches=0;clone_depth=10;
    preview_page=-1;previews=0;
    option=main?"_root.c_options":"_root.player.c_Options";prompts=main?"_root.c_Prompts":"_root.player.c_Prompts";
    kernel::W32(wrapper,0x8200B5A0);kernel::W32(wrapper+4,view);kernel::W32(other,0x8200B5A0);kernel::W32(other+4,view+0x1000);
    Clip("_root.Menu_main_m");properties["_root.Menu_main_m._currentframe"]=Value::Number(136);Object("_root.player");properties["_root.player.MenuIndex"]=Value::Number(1);
    Clip("_root.Menu_main_m.mainOptionsScreen_MC");properties["_root.Menu_main_m.mainOptionsScreen_MC._currentframe"]=Value::Number(30);
    Clip("_root.player.optionsScreen_MC");properties["_root.player.optionsScreen_MC._currentframe"]=Value::Number(30);
    Clip(option);properties[option+".m_bFirstGammaMenu"]=Value::Bool(false);properties[option+".generalFocus"]=Value::Number(0);
    properties[main?"_root.allowUserInput":"_root.player.allowUserInput"]=Value::Bool(true);
    properties[option+".LAST_MENU_BUTTON"]=Value::Number(2);Object(option+".g_Menu");properties[option+".g_Menu.m_nFocusIndex"]=Value::Number(0);
    Clip(option+".mainOptionsMenu_MC");Clip(option+".mainMenu_MC");properties[option+".mainMenu_MC._target"]=Value::String(option+".mainMenu_MC");
    for(int d:{27,28,30,31,33,34,37,38}){Clip(option+".mainMenu_MC.field"+std::to_string(d));properties[option+".mainMenu_MC.field"+std::to_string(d)+".text"]=Value::String("native original");}
    for(auto [key,value]:{std::pair{"_x",11.0},{"_y",20.0},{"_xscale",100.0},{"_yscale",100.0},{"_rotation",0.0}})properties[option+".mainMenu_MC."+key]=Value::Number(value);
    for(const char* child:{"m_audio","m_video","m_controls","m_controlschemes","deviceMsgs_MC","mainOptionsMenuPS3_MC"})Clip(option+'.'+child);
    const std::string events=main?"_root.objMonolithGlobalEvents":"_root.player.objGlobalEvents";Object(events);properties[events+".m_bMessageBoxEnabled"]=Value::Bool(false);
    Object(option+".m_MonolithOptions");FieldValues({});
    for(auto [owner,field]:{std::pair{"g_AudioOptions","m_SoundFXVol"},{"g_AudioOptions","m_MusicVol"},{"g_AudioOptions","m_SpeechVol"},{"g_VideoOptions","m_Gamma"},{"g_ControlOptions","m_LookSpeed"}}){Object(option+'.'+owner);Object(option+'.'+owner+'.'+field);properties[option+'.'+owner+'.'+field+".m_nValue"]=Value::Number(50);}
    Clip(option+".m_controls");for(const char* row:{"invertaxis","crosshairs","subtitles","vibration"}){Clip(option+".m_controls."+row);Clip(option+".m_controls."+row+".button");properties[option+".m_controls."+row+".button._currentframe"]=Value::Number(2);}
    Clip(prompts);Clip(prompts+".m_RootObject");for(const char* child:{"toolTip","down_right_prompt","down_prompt_mid","up_prompt_mid","down_prompt","up_prompt_left","left_prompt_left","right_prompt","start_m","dialog","as_dialog"})Clip(prompts+".m_RootObject."+child);
    Clip("nativePdaGlass");Clip("nativePdaHands");
    properties[prompts+".m_RootObject.toolTip.txt.text"]=Value::String("native tooltip");
    Object(main?"_root.objMonolithSave":"_root.player.objMonolithSave");Object("_root.player.objMonolithPlayer");
    Object(main?"_root.objMonolithMenu":"_root.player.objMonolithMenu");
    properties["_root.player.objMonolithPlayer.IsMultiplayerGame"]=Value::Bool(false);
}
bool SameProperties(const std::map<std::string,Value>& before){if(before.size()!=properties.size())return false;for(auto [p,v]:before){auto i=properties.find(p);if(i==properties.end()||i->second.type!=v.type||i->second.number!=v.number||i->second.text!=v.text)return false;}return true;}
bool Ready(){return properties.contains(option+"._c2PcReady")&&properties[option+"._c2PcReady"].number;}
void InstallRows(Movie& movie){OptionsDrawScope draw(movie,false);Check(Ready()&&GetNativeOptionsState().ready,"unified categories install after a complete native snapshot");}
void Erase(const std::string& prefix){for(auto i=properties.begin();i!=properties.end();)if(i->first==prefix||i->first.starts_with(prefix+'.'))i=properties.erase(i);else++i;}
auto Stock(){auto result=properties;for(auto i=result.begin();i!=result.end();)if(i->first.find("._c2Pc")!=std::string::npos)i=result.erase(i);else++i;return result;}
unsigned Calls(const std::string& p){return unsigned(std::count(calls.begin(),calls.end(),p));}
}
namespace kernel {
uint64_t CallGuest(PPCContext& context,uint32_t function,const uint32_t* args,size_t count){
    Abi(!after_transition||(function==0x8221A8E0&&String(args[1])=="_root.player.objMonolithSave.QuickSave"),"no native queries after transition except the original CloseMenus/QuickSave sequence");
    Abi(context.r[1]==top-0x4000,"private copied PPC stack");context.r[9]=0xBAD;context.lr=0xBAD;
    if(function==0x82323AB8){Abi(count==1&&String(args[0]).starts_with('#'),"native localization receives the actual mission or checkpoint token");
        std::memcpy(HostPtr(strings),localized_name.c_str(),localized_name.size()+1);return strings;}
    Abi(function==0x8221A2A0||function==0x8221A288||function==0x8221A8E0,"exact supplied TU GFx wrappers");
    Abi(args[0]==wrapper,"only owning Options movie is queried");
    std::string path=String(args[1]);
    const std::string canonical="_level0.actual.sidebar";
    if(path.starts_with(canonical+"._c2PcMenu.")||path.starts_with(canonical+"._c2PcCheats."))path=option+path.substr(canonical.size());
    calls.push_back(path);
    Abi(!path.starts_with("_root.unrelated"),"unvalidated clone/text paths are never traversed");
    Abi(missing.empty()||!path.starts_with(missing+'.'),"no property traversal through a missing intermediate object");
    if(path==fail_path&&fail_count){--fail_count;return 0;}
    if(function==0x8221A2A0||function==0x8221A288){Abi(count==3,"Get/Set exact argument count");
        if(function==0x8221A2A0){auto i=properties.find(path);if(i==properties.end())return 0;++gets;const auto conversion=R32(args[2]);
            Abi(!conversion||conversion==i->second.type+16,"exact requested conversion");
            if(conversion==20)string_conversions.push_back(path);
            Encode(args[2],bad_readback&&path.find("._c2PcMenu.field")!=std::string::npos?Value::String("wrong label"):i->second);}
        else properties[path]=Decode(args[2]);return 1;}
    Abi(count==5,"Invoke exact argument count");std::vector<Value> values;for(unsigned i=0;i<args[4];++i)values.push_back(Decode(args[3]+16*i));
    if(path=="_root.GetCurrentMenu"){Encode(args[2],Value::Number(main_state));return 1;}
    if(path.ends_with(".objMonolithSave.GetCheckpointSaveData")){
        Abi(values.empty(),"native checkpoint metadata getter takes no arguments");
        properties[path.substr(0,path.size()-22)+".SaveFileMissionNumber"]=Value::Number(checkpoint.empty()?-1:checkpoint_mission);
        Encode(args[2],Value::String(checkpoint));return 1;}
    if(path.ends_with(".objMonolithMenu.GetMissionInfo")){
        Abi(values.empty(),"native mission metadata getter takes no arguments");
        const auto owner=path.substr(0,path.size()-15);::Object(owner+".MissionNames");
        properties[owner+".MissionNames.length"]=Value::Number(11);
        properties[owner+".MissionNames."+std::to_string(int(checkpoint_mission))]=Value::String(mission_name);
        return 1;}
    if(path=="_root.player.objMonolithPlayer.IsInChallengeMode"){Encode(args[2],Value::Bool(challenge));return 1;}
    if(path=="_root.player.objMonolithSave.CanSaveGame"){
        Abi(values.size()==1&&values[0].type==3&&values[0].number==1,"Save now queries original mode1 player safety restrictions");
        Encode(args[2],Value::Bool(native_can_save));return 1;}
    if(path=="_root.player.CloseMenus"){
        Abi(values.empty(),"native CloseMenus takes no arguments");++menu_closes;
        // Original StateChanged/EndMenu kills Options through Term.
        if(deferred_pause_exit){after_transition=true;return 1;}
        native_options::End(wrapper);properties["_root.player.allowUserInput"]=Value::Bool(true);
        host_playing=true;after_transition=true;return 1;
    }
    if(path=="_root.c_options.ExitRootOptionsMenu"){
        Abi(values.empty(),"authored final main Options cleanup takes no arguments");++main_closes;
        native_options::End(wrapper);properties["_root.allowUserInput"]=Value::Bool(true);
        main_state=2;properties["_root.Menu_main_m._currentframe"]=Value::Number(129);
        after_transition=true;return 1;
    }
    if(path=="_root.player.objMonolithSave.QuickSave"){Abi(values.empty()&&menu_closes==1,"QuickSave follows native CloseMenus exactly once");++quick_saves;return 1;}
    if(path=="_root.StartSingleplayerMenu"){
        ++single_entries;main_state=25;properties["_root.Menu_main_m._currentframe"]=Value::Number(145);
        ::Object("_root.g_SingleMenu");::Object("_root.objMonolithMenu");properties["_root.objMonolithMenu.MissionNames.length"]=Value::Number(11);
        properties["_root.g_SingleMenu.m_FrameLabels.length"]=Value::Number(2);
        properties["_root.g_SingleMenu.m_FrameLabels.0"]=Value::String("continue");properties["_root.g_SingleMenu.m_FrameLabels.1"]=Value::String("replay");
        after_transition=true;return 1;}
    if(path=="_root.g_SingleMenu.SetCurSelectedMission"){Abi(values.size()==1&&values[0].number==0,"actual checkpoint mission is selected through native method");return 1;}
    if(path=="_root.g_SingleMenu.UpdateFocus"||path=="_root.player.g_PauseMenu.UpdateFocus")return 1;
    if(path=="_root.HandleKeyDown"){Abi(values.size()==1&&values[0].number==13,"load uses original root Enter dispatch");++loads;after_transition=true;return 1;}
    if(path=="_root.player.MenuKeyDown"){
        Abi(values.size()==1&&values[0].number==13,"pause opens original checkpoint confirmation through native Enter");
        properties["_root.player.g_PauseMenu.m_bIsConfirmBoxEnabled"]=Value::Bool(true);++confirmations;after_transition=true;return 1;}
    const std::string clone=option+(path.starts_with(option+"._c2PcCheats.")?"._c2PcCheats":"._c2PcMenu");
    if(path==option+".getNextHighestDepth"){Abi(values.empty(),"depth allocation takes no arguments");Encode(args[2],Value::Number(clone_depth+attaches));return 1;}
    if(path==option+".mainOptionsMenu_MC.duplicateMovieClip"){
        Abi(values.size()==2&&(values[0].text=="_c2PcMenu"||values[0].text=="_c2PcCheats")&&values[1].number==clone_depth+attaches,"native clone uses private name and allocated depth");++attaches;
        const auto attached=option+'.'+values[0].text;
        if(!bad_attach){Clip(attached);for(int d=33;d<=40;++d){Clip(attached+".field"+std::to_string(d));properties[attached+".field"+std::to_string(d)+".text"]=Value::String("original");}
            for(int d:{1,7,13,19})Clip(attached+".button"+std::to_string(d));}
        Encode(args[2],Value::String(bad_attach?"_root.unrelated.clone":attached));return 1;}
    if(path==clone+".getInstanceAtDepth"){
        Abi(values.size()==1&&values[0].type==3,"text lookup uses authored depth");const int depth=int(values[0].number)+16384;
        Abi((depth>=33&&depth<=40)||depth==7||depth==13||depth==19,"only authored text and lower button depths are queried");
        Encode(args[2],Value::String(bad_field?"_root.unrelated.field":properties[clone].text+(depth<33?".button":".field")+std::to_string(depth)));return 1;}
    if(path==option+".mainMenu_MC.getInstanceAtDepth"){
        Abi(values.size()==1&&values[0].type==3,"stock labels use exact depth lookup");const int d=int(values[0].number)+16384;
        const int last=int(properties[option+".LAST_MENU_BUTTON"].number);
        Abi(last==2?(d==27||d==28||d==30||d==31):(d==33||d==34||d==37||d==38),"only original Audio/Video paired labels are renamed");
        Encode(args[2],Value::String(properties[option+".mainMenu_MC"].text+".field"+std::to_string(d)));return 1;}
    if(path==option+".m_audio.getInstanceAtDepth"||path==option+".m_video.getInstanceAtDepth"){
        Abi(values.size()==1&&values[0].type==3,"native preview heading uses exact authored depth");
        const bool audio=path==option+".m_audio.getInstanceAtDepth";const int depth=int(values[0].number)+16384;
        Abi(audio?(depth==10||depth==11):depth==25,"only authored Audio/Video heading depths are queried");
        const auto field=properties[option+(audio?".m_audio":".m_video")].text+".field"+std::to_string(depth);
        if(!properties.contains(field))return 0;Encode(args[2],Value::String(field));return 1;}
    if(path.ends_with(".__set__Value")){
        Abi(values.size()==1&&values[0].type==3&&values[0].number>=0&&values[0].number<=100,"native slider receives normalized numeric percentage");
        properties[path.substr(0,path.size()-13)+".m_nValue"]=values[0];return 1;}
    const std::string model=option+".m_MonolithOptions.";
    if(path==option+".g_AudioOptions.ApplySettings"){
        for(auto [field,slider]:{std::pair{"SoundFXVolume","m_SoundFXVol"},{"MusicVolume","m_MusicVol"},{"SpeechVolume","m_SpeechVol"}})
            properties[model+field]=Value::Number(properties[option+".g_AudioOptions."+slider+".m_nValue"].number/100);
        ++saves;return 1;}
    if(path==option+".g_VideoOptions.ApplySettings"){properties[model+"Gamma"]=Value::Number(properties[option+".g_VideoOptions.m_Gamma.m_nValue"].number/100);++saves;return 1;}
    if(path.starts_with(option+".m_controls.")&&path.ends_with(".button.gotoAndStop")){
        Abi(values.size()==1&&values[0].type==3&&(values[0].number==1||values[0].number==2),"native checkbox uses exact numeric frame1 true/frame2 false");
        properties[path.substr(0,path.size()-12)+"._currentframe"]=values[0];return 1;}
    if(path==option+".g_ControlOptions.ApplySettings"){
        properties[model+"AimSensitivity"]=Value::Number(properties[option+".g_ControlOptions.m_LookSpeed.m_nValue"].number/100);
        for(auto [name,row]:{std::pair{"InvertYAxis","invertaxis"},{"Crosshairs","crosshairs"},{"Subtitles","subtitles"},{"Vibration","vibration"}})
            properties[model+name]=Value::Bool(properties[option+".m_controls."+row+".button._currentframe"].number==1);
        ++saves;return 1;}
    if(path==model+"SetOptions_NoSave"){Abi(values.empty(),"native scheme applies without saving or exiting Options");++saves;return 1;}
    if(path==model+"GetOptions")return 1;
    if(path==clone+".removeMovieClip"){Erase(clone);return 1;}
    if(path==clone+".gotoAndStop"||path==option+".mainMenu_MC.gotoAndStop"){
        Abi(values.size()==1&&values[0].type==4,"row highlight uses native timeline label");properties[path.substr(0,path.size()-12)+".frameName"]=values[0];return 1;}
    if(path==option+".UpdateFocus"||path==option+".UpdateToolTips"||path==option+".m_AudioManager.playKitFocusSnd")return 1;
    if(path==prompts+".displayToolTip"){Abi(values.size()==2&&values[0].type==2&&values[1].type==4,"tooltip follows original ABI");properties[prompts+".m_RootObject.toolTip.txt.text"]=values[1];return 1;}
    if(path==option+".HandleKeyDown"||path==option+".HandleKeyUp"){
        Abi(values.size()==1&&values[0].number==27,"native child cleanup uses original Back key");
        if(save_handoff.movie){properties[GetNativeOptionsState().main_menu?"_root.allowUserInput":"_root.player.allowUserInput"]=Value::Bool(false);++exits;after_transition=true;return 1;}
        if(path.ends_with("Down")&&!refuse_child_exit)properties[option+".generalFocus"]=Value::Number(0);return 1;}
    Abi(false,"unexpected native method");return 0;
}
}
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest space");
    Check(VirtualAlloc(kernel::g_base+0x10000,0x60000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixture");
    Reset();auto context=Context();const auto original=context;Movie movie(context,wrapper),other_movie(context,other);
    Reset(false);
    for(double frame:{1.,15.,29.}){
        properties["_root.player.optionsScreen_MC._currentframe"]=Value::Number(frame);
        {OptionsDrawScope draw(movie,false);
            Check(Ready()&&!properties[option+".m_audio._visible"].number,"opening keeps native category art but hides the old left preview");
            Check(pc_suspend&&!previews&&!pc_open,"pause host content waits for the authored PDA stop frame");}
        Check(properties[option+".m_audio._visible"].number,"opening draw restores original native visibility");
        Check(!NativeMergedOptionsReady(movie)&&!FocusNativePcOption(movie,2),"opening screen cannot activate pointer editing or change private focus");
        for(uint32_t key:{13u,38u,40u})Check(HandleNativeOptionsKey(movie,key),"opening navigation is consumed instead of entering an old native pane");
        Check(!opens&&!previews&&!HandleNativeOptionsKey(movie,27),"native Back remains available while opening");
        ProcessNativeOptions(movie);Check(pc_suspend&&!previews,"after-draw processing cannot prematurely release opening suspension");
    }
    properties["_root.player.optionsScreen_MC._currentframe"]=Value::Number(30);
    {OptionsDrawScope draw(movie,false);}Check(!pc_suspend&&previews==1&&preview_page==3&&NativeMergedOptionsReady(movie),"authored frame30 immediately admits Audio preview without a timer");
    properties["_root.player.allowUserInput"]=Value::Bool(false);{OptionsDrawScope draw(movie,false);}
    Check(pc_suspend&&previews==1,"closing input transition hides host content even before the PDA frame reverses");
    Reset(false);missing="_root.player.optionsScreen_MC";Erase(missing);
    {OptionsDrawScope draw(movie,false);}Check(pc_suspend&&!previews,"missing PDA owner is guarded before nested frame access");
    Reset();missing="_root.player.optionsScreen_MC";Erase(missing);InstallRows(movie);
    Check(!pc_suspend&&previews==1,"main-menu readiness does not depend on the pause PDA alias");
    Reset();
    for(double frame:{1.,25.,26.,29.}){
        properties["_root.Menu_main_m.mainOptionsScreen_MC._currentframe"]=Value::Number(frame);
        {OptionsDrawScope draw(movie,false);
            Check(pc_suspend&&!previews&&!pc_open,"main host content waits for its own authored PDA stop frame");
            Check(Ready()&&!properties[option+".m_audio._visible"].number,"main opening preserves native category art while suppressing the old left preview");}
        Check(properties[option+".m_audio._visible"].number,"main opening draw restores original native visibility");
        Check(!NativeMergedOptionsReady(movie)&&!FocusNativePcOption(movie,2),"main opening blocks host pointer editing and private focus changes");
        for(uint32_t key:{13u,38u,40u})Check(HandleNativeOptionsKey(movie,key),"main opening consumes navigation instead of entering old native panes");
        Check(!opens&&!previews&&!HandleNativeOptionsKey(movie,27),"main native Back remains available during opening");
        ProcessNativeOptions(movie);Check(pc_suspend&&!previews,"main after-draw processing cannot release opening suspension early");
    }
    properties["_root.Menu_main_m.mainOptionsScreen_MC._currentframe"]=Value::Number(30);
    {OptionsDrawScope draw(movie,false);}Check(!pc_suspend&&previews==1&&preview_page==3&&NativeMergedOptionsReady(movie),"main authored frame30 admits Audio immediately without an elapsed-time delay");
    properties["_root.allowUserInput"]=Value::Bool(false);{OptionsDrawScope draw(movie,false);}
    Check(pc_suspend&&previews==1,"main closing input transition hides host content before frame reversal");
    Reset();missing="_root.Menu_main_m.mainOptionsScreen_MC";Erase(missing);
    {OptionsDrawScope draw(movie,false);}Check(pc_suspend&&!previews,"missing main PDA clip is guarded before nested frame access");
    for(bool main:{false,true}) {
        Reset(main);const auto stock=Stock();const std::string clone=option+"._c2PcMenu";
        // Live slash-style _target aliases remain valid: the unified clone
        // copies the actual transform and never traverses synthesized paths.
        properties[option+".mainMenu_MC._target"]=Value::String("/native/actual/menu");
        properties[option+".mainMenu_MC"]=Value::String("_level0.actual.native.menu");
        const auto before_install=Stock();InstallRows(movie);
        Check(GetNativeOptionsState().ready&&NativeMergedOptionsReady(movie),"all native fields captured before merged category routing");
        Check(!pc_open&&preview_page==3&&previews==1,"opening native Options immediately previews Audio without taking edit ownership");
        Check(properties[clone+"._x"].number==11&&properties[clone+"._y"].number==20,"unified bar exactly overlays original category placement");
        for(int i=0;i<8;++i)Check(properties[clone+".field"+std::to_string(33+i)+".text"].text==std::array{"Audio","Graphics","Controls","Saves"}[i%4],"four category names update both original foreground and shadow text layers");
        bool same=true;for(const auto& [p,v]:before_install)if(p!=prompts+".m_RootObject.toolTip.txt.text")same &= properties[p].type==v.type&&properties[p].number==v.number&&properties[p].text==v.text;
        Check(same,"installation preserves every original category object, label, field and settings value");
        const auto before=properties;{OptionsDrawScope draw(movie,false);
            for(const char* child:{"m_audio","m_video","m_controls","m_controlschemes","deviceMsgs_MC","mainOptionsMenu_MC","mainOptionsMenuPS3_MC"})
                Check(!properties[option+'.'+child+"._visible"].number,"browse preview hides each old native pane and category strip");
            Check(properties[clone+"._visible"].number&&properties["nativePdaGlass._visible"].number&&properties["nativePdaHands._visible"].number,"unified categories keep original PDA artwork visible");
            Check(properties[prompts+".m_RootObject.right_prompt._visible"].number,"browse preview retains native Select/Back prompts");}
        Check(SameProperties(before),"preview draw restores every native visibility property");
        pc_open=true;{OptionsDrawScope draw(movie,true);
            Check(!properties[prompts+".m_RootObject.right_prompt._visible"].number&&properties[prompts+".m_RootObject.dialog._visible"].number,"editing conceals ordinary native footer without hiding dialogs");}
        Check(SameProperties(before),"editing draw restores concealed native properties");pc_open=false;
        Check(HandleNativeOptionsKey(movie,38)&&NativePcOptionsFocus(movie)==3&&preview_page==4,"Up from Audio wraps directly to Saves preview");
        Check(HandleNativeOptionsKey(movie,40)&&NativePcOptionsFocus(movie)==0&&preview_page==3,"Down from Saves wraps directly to Audio preview");
        for(int i=0;i<4;++i){Check(FocusNativePcOption(movie,i)&&NativePcOptionsFocus(movie)==i&&preview_page==std::array{3,0,1,4}[i],"each category focus selects its matching preview");
            Check(!pc_open&&HandleNativeOptionsKey(movie,13)&&pc_open&&opened_page==preview_page&&opened_main==main,"Enter activates the current preview with correct main/pause offset");
            Check(!HandleNativeOptionsKey(movie,40),"native category keyboard dispatch stays blocked while host edits");pc_open=false;}
        Check(!FocusNativePcOption(movie,-1)&&!FocusNativePcOption(movie,4)&&!properties.contains(option+"._c2PcCheats"),"main menu and non-campaign pause have only four categories");
        open_ok=false;FocusNativePcOption(movie,1);Check(HandleNativeOptionsKey(movie,13)&&!pc_open,"failed activation never falls through into the old native Graphics pane");
        Check(!HandleNativeOptionsKey(movie,27)&&!HandleNativeOptionsKey(movie,39),"native Back retains original save/exit flow and unrelated keys pass through");
        Check(properties[option+".g_Menu.m_nFocusIndex"].number==0&&properties[option+".LAST_MENU_BUTTON"].number==2,"private categories never alter retail dispatch index or array length");
        const int old_attaches=attaches;{OptionsDrawScope draw(movie,false);}Check(attaches==old_attaches,"repeated draw never duplicates the unified category artwork");
        const int original_focus=NativePcOptionsFocus(movie);
        properties[clone]=Value::String("_level0.actual.sidebar._c2PcMenu");
        for(auto language:{4u,5u,6u,1u}){
            text_language=language;{OptionsDrawScope draw(movie,false);}
            for(int i=0;i<8;++i)Check(properties[clone+".field"+std::to_string(33+i)+".text"].text==UiText(std::array{"Audio","Graphics","Controls","Saves"}[i%4],language),"existing category labels follow language without reattachment");
            Check(attaches==old_attaches&&NativePcOptionsFocus(movie)==original_focus,"language refresh preserves focus and movie objects");
        }
    }
    {
        Reset(false);
        const auto row=option+"._c2PcCheats",strip=option+"._c2PcMenu";
        const auto campaign=[](){native_options::Publish(GetNativeOptionsState().generation,{},0x123400);};
        campaign();InstallRows(movie);
        Check(attaches==2&&properties.at(row+"._visible").number&&properties.at(row+".button1._visible").number,"campaign adds one visible native Cheats row");
        Check(properties.at(row+"._x").number==11&&std::abs(properties.at(row+"._y").number-230.05)<1e-6,"Cheats sits one native row below Saves");
        for(int d:{7,13,19,34,35,36,38,39,40})Check(!properties.at(row+(d<33?".button":".field")+std::to_string(d)+"._visible").number,"unused clone rows and both label layers are hidden");
        Check(HandleNativeOptionsKey(movie,38)&&NativePcOptionsFocus(movie)==4&&preview_page==5&&!pc_open,"campaign Up from Audio previews Cheats");
        Check(properties.at(strip+".frameName").text=="inactive"&&properties.at(row+".frameName").text=="audio","only the Cheats row is highlighted");
        properties[row]=Value::String("_level0.actual.sidebar._c2PcCheats");
        for(auto language:{4u,5u,6u,1u}){
            text_language=language;InstallRows(movie);
            for(int d:{33,37})Check(properties.at(row+".field"+std::to_string(d)+".text").text==UiText("Cheats",language),"Cheats shadow and foreground follow language changes");
        }
        Check(attaches==2&&HandleNativeOptionsKey(movie,13)&&pc_open&&opened_page==5&&!opened_main,"Enter opens Cheats directly without recreating the strip");
        pc_open=false;
        Check(HandleNativeOptionsKey(movie,40)&&NativePcOptionsFocus(movie)==0&&preview_page==3&&properties.at(row+".frameName").text=="inactive","Down from Cheats returns to Audio and clears extra highlight");
        Check(FocusNativePcOption(movie,3)&&HandleNativeOptionsKey(movie,40)&&NativePcOptionsFocus(movie)==4&&preview_page==5,"Down from Saves previews Cheats");
        Check(!FocusNativePcOption(movie,5)&&FocusNativePcOption(movie,4)&&preview_page==5,"Cheats is the last selectable category");
        native_options::Publish(GetNativeOptionsState().generation,{});
        InstallRows(movie);
        Check(!FocusNativePcOption(movie,4)&&NativePcOptionsFocus(movie)!=4&&preview_page!=5&&(!properties.contains(row)||!properties.at(row+"._visible").number),"losing campaign eligibility removes the active Cheats category and preview");
        Reset(false);campaign();properties[option+".mainMenu_MC._yscale"]=Value::Number(50);properties[option+".mainMenu_MC._rotation"]=Value::Number(90);InstallRows(movie);
        Check(std::abs(properties.at(row+"._x").number+94.025)<1e-6&&std::abs(properties.at(row+"._y").number-20)<1e-6,"fifth row offset follows native scale and rotation");
        Reset(false);campaign();fail_path=row+".button13._visible";fail_count=10;InstallRows(movie);
        Check(attaches>=2&&(!properties.contains(row)||!properties.at(row+"._visible").number)&&!FocusNativePcOption(movie,4),"incomplete extra artwork cannot leave a visible or selectable Cheats row");
        Check(HandleNativeOptionsKey(movie,38)&&NativePcOptionsFocus(movie)==3&&preview_page==4,"failed Cheats installation preserves the four ordinary categories");
    }
    Reset();properties[option+".mainMenu_MC._yscale"]=Value::Number(50);properties[option+".mainMenu_MC._rotation"]=Value::Number(90);InstallRows(movie);
    Check(properties[option+"._c2PcMenu._x"].number==11&&properties[option+"._c2PcMenu._y"].number==20&&properties[option+"._c2PcMenu._yscale"].number==50&&properties[option+"._c2PcMenu._rotation"].number==90,"clone preserves actual scale, rotation and translation without row offset");
    Reset();InstallRows(movie);properties[option+".generalFocus"]=Value::Number(1);Check(!FocusNativePcOption(movie,1)&&!HandleNativeOptionsKey(movie,13)&&!Calls(option+".HandleKeyDown"),"unexpected native child mode is never forcibly rewritten");
    Reset();{OptionsDrawScope draw(other_movie,true);}Check(calls.empty()&&!attaches,"another wrapper cannot own Options even when referencing the same view");
    native_options::End(wrapper);native_options::Begin(view,true);{OptionsDrawScope draw(movie,true);}Check(calls.empty(),"underlying GFx view pointer is not the callback wrapper identity");native_options::End(view);
    for(int guard=0;guard<6;++guard){Reset();if(guard==0)main_state=2;if(guard==1)properties["_root.Menu_main_m._currentframe"]=Value::Number(129);
        if(guard==2)properties[option+".m_bFirstGammaMenu"]=Value::Bool(true);if(guard==3)properties[option+"._visible"]=Value::Bool(false);
        if(guard==4)properties["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);if(guard==5){missing=option;Erase(option);}
        const auto before=properties;{OptionsDrawScope draw(movie,true);}Check(!attaches&&SameProperties(before)&&pc_suspend,"inactive, first-gamma, modal and missing owner keep original lifecycle and release host ownership");
        Check(!HandleNativeOptionsKey(movie,13)&&!FocusNativePcOption(movie,0),"unsafe context cannot activate or focus a unified page");}
    for(bool main:{false,true}){Reset(main);InstallRows(movie);properties[main?"_root.allowUserInput":"_root.player.allowUserInput"]=Value::Bool(false);Check(!FocusNativePcOption(movie,0)&&!HandleNativeOptionsKey(movie,40),"native animation input gate blocks page focus and activation");}
    for(int failure=0;failure<5;++failure){Reset();const auto stock=Stock();
        if(failure==0)bad_attach=true;if(failure==1)bad_field=true;if(failure==2)bad_readback=true;
        if(failure==3){fail_path=option+"._c2PcMenu.field37.text";fail_count=10;}if(failure==4)clone_depth=std::numeric_limits<double>::quiet_NaN();
        for(int attempt=0;attempt<5;++attempt){OptionsDrawScope draw(movie,true);}
        Check(!Ready()&&!properties.contains(option+"._c2PcMenu")&&Stock().size()==stock.size(),"failed clone, text or readback removes private artwork and retains original menu");
        bool preserved=true;for(const auto& [path,value]:stock)preserved &= properties[path].type==value.type&&properties[path].number==value.number&&properties[path].text==value.text;
        Check(preserved,"installation failure preserves every original property");
        ProcessNativeOptions(movie);Check(GetNativeOptionsState().ready&&!NativeMergedOptionsReady(movie),"ready snapshot cannot redirect controls after failed category installation");
        Check(properties[option+"._c2PcAttempts"].number==3&&attaches<=3,"installation retry remains bounded");}
    Reset();bad_readback=true;{OptionsDrawScope draw(movie,false);}bad_readback=false;InstallRows(movie);Check(attaches==2,"transient category installation failure retries successfully");
    for(const auto& field:std::array{"SoundFXVolume","MusicVolume","SpeechVolume","Gamma","AimSensitivity","InvertYAxis","Crosshairs","Subtitles","Vibration","ControlScheme"}){
        Reset();const std::string path=option+".m_MonolithOptions."+field;properties[path]=Value::String("invalid");
        {OptionsDrawScope draw(movie,false);}Check(!GetNativeOptionsState().ready&&!Ready()&&pc_suspend&&!opens,"incomplete or wrong-type native snapshot prevents installation and host activation");
        FieldValues({});InstallRows(movie);Check(!pc_suspend,"complete native recapture releases suspension and shows new preview");}
    for(double value:{-1.,1.1,std::numeric_limits<double>::quiet_NaN()}){
        Reset();properties[option+".m_MonolithOptions.AimSensitivity"]=Value::Number(value);{OptionsDrawScope draw(movie,false);}Check(!Ready(),"invalid native normalized sensitivity is rejected");}
    for(double value:{-1.,3.,1.5,std::numeric_limits<double>::infinity()}){
        Reset();properties[option+".m_MonolithOptions.ControlScheme"]=Value::Number(value);{OptionsDrawScope draw(movie,false);}Check(!Ready(),"native scheme requires exact valid A/B/C integer");}
    Reset();InstallRows(movie);auto wanted=NativeOptionsValues{};wanted.sound_fx=.2;wanted.music=.4;wanted.speech=.6;wanted.gamma=.7;wanted.look_speed=.8;wanted.invert_y=wanted.crosshairs=wanted.subtitles=true;wanted.vibration=false;wanted.control_scheme=2;
    auto generation=GetNativeOptionsState().generation;
    Check(RequestNativeOptionsApply(generation,wanted)!=0,"all native preferences queue one checked Apply");ProcessNativeOptions(movie);
    Check(GetNativeOptionsState().result==NativeOptionsResult::Applied&&GetNativeOptionsState().values==wanted&&saves==4,"all ten preferences apply through native owners with full readback");
    Check(!Calls(option+".m_MonolithOptions.SetOptions")&&!exits,"Apply never crosses native exit/save boundary");
    for(const std::string tail:{"g_VideoOptions.ApplySettings","g_ControlOptions.ApplySettings","m_MonolithOptions.ControlScheme","m_MonolithOptions.SetOptions_NoSave"}){
        const auto prior=GetNativeOptionsState().values;auto changed=prior;changed.music=prior.music==.8?.4:.8;changed.look_speed=.2;changed.crosshairs=false;changed.control_scheme=1;
        fail_path=option+'.'+tail;fail_count=1;RequestNativeOptionsApply(generation,changed);ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().result==NativeOptionsResult::Failed&&GetNativeOptionsState().values==prior,"later native failure restores all earlier audio/video/controller changes");}
    fail_path=option+".g_ControlOptions.ApplySettings";fail_count=2;wanted.music=.9;RequestNativeOptionsApply(generation,wanted);ProcessNativeOptions(movie);
    Check(GetNativeOptionsState().result==NativeOptionsResult::RollbackFailed&&!GetNativeOptionsState().ready,"failed rollback invalidates native snapshot before recovery");
    ProcessNativeOptions(movie);Check(GetNativeOptionsState().ready&&GetNativeOptionsState().result==NativeOptionsResult::RollbackFailed,"actual full recapture enables recovery without erasing failure");
    RequestNativeOptionsApply(generation,wanted);properties["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);const auto before_saves=saves;
    ProcessNativeOptions(movie);Check(pc_suspend&&GetNativeOptionsState().pending&&saves==before_saves,"native dialog retains queued Apply and releases host capture");
    properties["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(false);ProcessNativeOptions(movie);
    Check(!pc_suspend&&!GetNativeOptionsState().pending&&GetNativeOptionsState().result==NativeOptionsResult::Applied,"dialog dismissal resumes the same full native Apply");
    for(bool main:{true,false}){
        Reset(main);InstallRows(movie);generation=GetNativeOptionsState().generation;
        auto translated=GetNativeOptionsState().values;translated.text_language=5;
        Check(RequestNativeOptionsApply(generation,translated)!=0,"language change queues in both main and pause Options");
        Check(text_language==1,"queued language leaves live text intact until native dispatch");
        ProcessNativeOptions(movie);
        Check(text_language==5&&language_changes==1&&GetNativeOptionsState().values==translated&&
              GetNativeOptionsState().result==NativeOptionsResult::Applied&&!exits,
              "language applies inside the current Options lifetime without a restart or exit");
        RequestNativeOptionsApply(generation,translated);ProcessNativeOptions(movie);
        Check(language_changes==1,"reapplying unchanged language does not reload text");
        auto rejected=translated;rejected.text_language=1;rejected.music=.17;language_failures=1;
        RequestNativeOptionsApply(generation,rejected);ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().result==NativeOptionsResult::Failed&&
              GetNativeOptionsState().values==translated&&text_language==5,
              "language load failure restores earlier native preferences and keeps prior text");
        RequestNativeOptionsApply(generation,rejected);ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().result==NativeOptionsResult::Applied&&text_language==1&&
              GetNativeOptionsState().values==rejected&&GetNativeOptionsState().generation==generation,
              "retry switches back to English in the same main or pause Options session");
        pending_text_refresh=true;language_failures=2;
        RequestNativeOptionsApply(generation,rejected);ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().result==NativeOptionsResult::RollbackFailed&&pending_text_refresh,
              "failed refresh and rollback cannot report success merely because the language ID matches");
        ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().ready,"recapture allows retry after text refresh recovery failure");
        RequestNativeOptionsApply(generation,rejected);ProcessNativeOptions(movie);
        Check(GetNativeOptionsState().result==NativeOptionsResult::Applied&&!pending_text_refresh,
              "same-value recovery retries text refresh before acknowledging success");
    }
    const auto show_saves=[&](bool main=true){Reset(main);InstallRows(movie);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);pc_open=true;};
    for(bool main:{true,false}){
        Reset(main);checkpoint="worlds\\sp\\mission_01\\m01.wld|[ERROR: Invalid string ID]";
        mission_name="#Level_M01";InstallRows(movie);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);
        const auto actual=GetNativeSavesState();
        Check(actual.entries.size()==1&&actual.entries[0].label=="Rock Bottom"&&actual.entries[0].detail=="Latest checkpoint","actual level metadata replaces raw world path and invalid native date localization in main and pause");
        Check(Calls(main?"_root.objMonolithMenu.GetMissionInfo":"_root.player.objMonolithMenu.GetMissionInfo")==1,"catalog uses the matching live native mission owner once");
        const auto id=RequestNativeSaveLoad(actual.generation,0);const auto command=native_options::Take(actual.generation);
        Check(id&&command.request==id&&command.save_record==checkpoint,"friendly display never changes the raw checkpoint used to validate a load");
    }
    const auto refresh_saves=[&](){FocusNativePcOption(movie,0);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);return GetNativeSavesState().entries[0];};
    show_saves();checkpoint="Service elevator|11/25/2026 7:00 PM";mission_name="Prestons Hotel";checkpoint_mission=4;
    auto displayed=refresh_saves();
    Check(displayed.label=="Prestons Hotel"&&displayed.detail=="Service elevator\n11/25/2026 7:00 PM","saved mission index resolves actual level and retains distinct checkpoint description plus real slash-formatted date");
    Check(Calls("_root.objMonolithMenu.MissionNames.4")==1,"saved mission index is used without adding one or deriving it from the world filename");
    checkpoint="worlds\\sp\\mission_01\\m01.wld|[ERROR: Invalid string ID]";
    for(const std::string invalid:{"[ERROR: StringEditRuntime Not Initialized]","worlds/sp/mission_01/m01.wld","#Unresolved", "", "   "}){
        mission_name=invalid;localized_name="#Unresolved";displayed=refresh_saves();
        Check(displayed.label=="Latest checkpoint"&&displayed.detail.empty(),"invalid native names and dates produce a friendly fallback without inventing metadata");
    }
    for(bool main:{true,false}){
        show_saves(main);checkpoint="worlds/sp/mission_01/m01.wld|[ERROR: Invalid string ID]";
        missing=main?"_root.objMonolithMenu":"_root.player.objMonolithMenu";Erase(missing);displayed=refresh_saves();
        Check(displayed.label=="Latest checkpoint"&&displayed.detail.empty()&&displayed.loadable,"missing mission owner is guarded and does not invalidate a real checkpoint");
    }
    show_saves();checkpoint="worlds/sp/mission_01/m01.wld|[ERROR: Invalid string ID]";
    fail_path="_root.objMonolithMenu.GetMissionInfo";fail_count=1;displayed=refresh_saves();
    Check(displayed.label=="Latest checkpoint"&&displayed.detail.empty(),"failed native mission refresh does not reuse stale metadata");
    mission_name="Rock Bottom";fail_path="_root.objMonolithMenu.MissionNames";fail_count=1;displayed=refresh_saves();
    Check(displayed.label=="Latest checkpoint","missing array is checked before nested index access");
    fail_path="_root.objMonolithMenu.MissionNames.0";fail_count=1;displayed=refresh_saves();
    Check(displayed.label=="Latest checkpoint","missing name element keeps checkpoint usable with a safe label");
    show_saves();auto catalog=GetNativeSavesState();
    Check(catalog.ready&&catalog.entries.size()==1&&catalog.entries[0].id==0&&catalog.entries[0].label=="Rock Bottom"&&catalog.entries[0].detail=="Latest checkpoint\nNovember 25, 2026 7:00 PM","catalog retains actual native date alongside the level and latest checkpoint label");
    Check(!RequestNativeSaveLoad(catalog.generation+1,0)&&!RequestNativeSaveLoad(catalog.generation,1),"load rejects stale catalog and invented slot ID");
    checkpoint.clear();FocusNativePcOption(movie,0);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);catalog=GetNativeSavesState();
    Check(catalog.ready&&catalog.entries.empty()&&!RequestNativeSaveLoad(catalog.generation,0),"empty native checkpoint string produces an empty non-loadable catalog");
    show_saves(false);challenge=true;FocusNativePcOption(movie,0);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);catalog=GetNativeSavesState();
    Check(catalog.entries.size()==1&&!catalog.entries[0].loadable&&!RequestNativeSaveLoad(catalog.generation,0),"challenge mode lists real checkpoint but preserves native reload restriction");
    Reset(false);properties["_root.player.objMonolithPlayer.IsMultiplayerGame"]=Value::Bool(true);InstallRows(movie);
    Check(!properties.contains(option+"._c2PcCheats")&&!FocusNativePcOption(movie,4),"multiplayer omits Cheats artwork and rejects direct focus");
    Check(!FocusNativePcOption(movie,3)&&NativePcOptionsFocus(movie)==0,"multiplayer Saves rejects mouse focus");
    Check(properties[option+"._c2PcMenu.field36._alpha"].number==30&&properties[option+"._c2PcMenu.field40._alpha"].number==30,"both authored Saves labels are visibly disabled");
    Check(HandleNativeOptionsKey(movie,38)&&NativePcOptionsFocus(movie)==2,"multiplayer Up wraps from Audio to Controls");
    Check(HandleNativeOptionsKey(movie,40)&&NativePcOptionsFocus(movie)==0,"multiplayer Down skips Saves");
    ProcessNativeOptions(movie);catalog=GetNativeSavesState();
    Check(!catalog.ready&&catalog.entries.empty(),"multiplayer never queries or publishes the Saves catalog");
    show_saves();missing="_root.objMonolithSave";Erase(missing);FocusNativePcOption(movie,0);FocusNativePcOption(movie,3);ProcessNativeOptions(movie);
    Check(GetNativeSavesState().ready&&!GetNativeSavesState().error.empty()&&GetNativeSavesState().entries.empty(),"missing native save owner reports unavailable without nested queries");
    show_saves();catalog=GetNativeSavesState();auto load_request=RequestNativeSaveLoad(catalog.generation,0);
    Check(load_request&&GetNativeSavesState().pending&&!RequestNativeSaveLoad(catalog.generation,0),"load queue admits one request and rejects duplicates");
    ProcessNativeOptions(other_movie);Check(GetNativeSavesState().pending&&!prepares,"unrelated draw cannot consume a checkpoint load");
    checkpoint="Rock Bottom|A newer checkpoint";ProcessNativeOptions(movie);
    Check(!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty()&&!prepares&&!exits,"changed checkpoint is rejected before editor close or native exit");
    show_saves();prepare_ok=false;RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);
    Check(!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty()&&!exits&&pc_open,"host close refusal preserves page and provides load retry error");
    show_saves();RequestNativeSaveLoad(GetNativeSavesState().generation,0);
    Check(ProcessNativeOptions(movie)&&prepares==1&&main_closes==1&&!exits&&!GetNativeOptionsState().active&&!checkpoint_loads&&GetSaveNotice().kind==SaveNoticeKind::PreparingLoad,"main load closes Options with a Loading presentation while the profile writer drains");
    after_transition=false;Check(ProcessNativeOptions(movie)&&checkpoint_loads==1&&menu_loads==1&&!single_entries&&!loads&&load_watch.active,"first safe draw starts exact checkpoint after profile completion without mission-selection detour");
    Check(!save_handoff.movie&&!GetNativeSavesState().pending,"load continuation is one-shot and survives Options destruction");
    after_transition=false;ProcessNativeOptions(movie);Check(checkpoint_loads==1&&menu_loads==1,"later draws cannot repeat a completed load");
    show_saves();fail_path="_root.c_options.ExitRootOptionsMenu";fail_count=1;RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);
    Check(!main_closes&&!menu_loads&&GetNativeOptionsState().active&&!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty(),"failed final main cleanup leaves save selection available for retry");
    show_saves();RequestNativeSaveLoad(GetNativeSavesState().generation,0);menu_load_ok=false;ProcessNativeOptions(movie);after_transition=false;
    Check(ProcessNativeOptions(movie)&&!menu_loads&&!load_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error&&!save_handoff.movie,"main session preparation failure is visible and cannot remain stuck loading");
    show_saves(false);RequestNativeSaveLoad(GetNativeSavesState().generation,0);
    Check(ProcessNativeOptions(movie)&&menu_closes==1&&!exits&&!GetNativeOptionsState().active&&!checkpoint_loads,
          "confirmed pause load closes Options while keeping load preparation visible");
    after_transition=false;Check(ProcessNativeOptions(movie)&&checkpoint_loads==1&&!confirmations&&!loads&&!latest_loads&&load_watch.active,"drained profile permits exact pause checkpoint without a second confirmation or newer manual fallback");
    after_transition=false;ProcessNativeOptions(movie);Check(checkpoint_loads==1&&!save_handoff.movie,"confirmed checkpoint starts only once");
    show_saves(false);deferred_pause_exit=true;RequestNativeSaveLoad(GetNativeSavesState().generation,0);
    ProcessNativeOptions(movie);after_transition=false;
    for(int frame=0;frame<4;++frame)Check(ProcessNativeOptions(movie)&&GetNativeOptionsState().active&&quiet_exit_pending&&
        !checkpoint_loads&&GetSaveNotice().kind==SaveNoticeKind::PreparingLoad,"pause load waits across native updates for delayed Options.Term without exposing a saving notice");
    native_options::End(wrapper);host_playing=true;profile_ready=false;quiet_exit_pending=false;
    Check(ProcessNativeOptions(movie)&&!checkpoint_loads&&GetSaveNotice().kind==SaveNoticeKind::PreparingLoad,"deferred teardown still waits for its actual settings write");
    profile_ready=true;Check(ProcessNativeOptions(movie)&&checkpoint_loads==1&&!quiet_exit_pending,"completed deferred teardown loads exact checkpoint once");
    for(bool modal_failure:{false,true}){
        show_saves(false);deferred_pause_exit=true;RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);after_transition=false;
        if(modal_failure)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        else save_handoff.started-=std::chrono::seconds(11);
        ProcessNativeOptions(movie);
        Check(!save_handoff.movie&&!quiet_exit_pending&&!checkpoint_loads&&!GetNativeSavesState().pending&&GetSaveNotice().kind==SaveNoticeKind::Error,
              "modal failure or timeout during deferred pause cleanup cancels quiet-save intent and reveals recovery");
    }
    for(bool main:{true,false}){
        show_saves(main);RequestNativeSaveLoad(GetNativeSavesState().generation,0);
        const std::string modal=main?"_root.objMonolithGlobalEvents.m_bMessageBoxEnabled":"_root.player.objGlobalEvents.m_bMessageBoxEnabled";
        properties[modal]=Value::Bool(true);
        Check(!ProcessNativeOptions(movie)&&!main_closes&&!menu_closes&&!checkpoint_loads,"real native modal prevents cleanup and load, retaining original input handling");
        properties.erase(modal);
        Check(!ProcessNativeOptions(movie)&&!main_closes&&!menu_closes&&!checkpoint_loads,"unreadable native modal flag cannot be bypassed by direct loading");
        properties[modal]=Value::Bool(false);
        Check(ProcessNativeOptions(movie)&&save_handoff.movie,"queued confirmation resumes once real modal clears");
        after_transition=false;profile_ready=false;
        for(int i=0;i<4;++i)Check(ProcessNativeOptions(movie)&&!checkpoint_loads&&GetSaveNotice().kind==SaveNoticeKind::PreparingLoad,"real pending profile write is allowed to finish without starting a conflicting read");
        profile_ready=true;Check(ProcessNativeOptions(movie)&&checkpoint_loads==1,"selected load starts once writer actually drains");
    }
    show_saves(false);RequestNativeSaveLoad(GetNativeSavesState().generation,0);checkpoint_load_ok=false;ProcessNativeOptions(movie);after_transition=false;ProcessNativeOptions(movie);
    Check(!checkpoint_loads&&!load_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"native checkpoint dispatch failure reports its error without pretending to load");
    show_saves(false);RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);after_transition=false;checkpoint="replacement during profile flush";ProcessNativeOptions(movie);
    Check(!checkpoint_loads&&GetSaveNotice().kind==SaveNoticeKind::Error&&!save_handoff.movie,"selected checkpoint identity is revalidated after real profile completion");
    show_saves(false);fail_path="_root.player.CloseMenus";fail_count=1;RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);
    Check(!menu_closes&&!checkpoint_loads&&GetNativeOptionsState().active&&!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty(),"failed immediate native menu cleanup remains retryable without starting a load");
    show_saves();RequestNativeSaveLoad(GetNativeSavesState().generation,0);
    native_options::End(wrapper);native_options::Begin(wrapper,true);ProcessNativeOptions(movie);
    Check(!save_handoff.movie&&!single_entries&&!loads,"new Options generation cancels stale pending native load continuation");
    for(int failure=0;failure<4;++failure){
        show_saves();RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);after_transition=false;
        if(failure==0)profile_read_ok=false;
        if(failure==1)properties["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(failure==2)save_handoff.started-=std::chrono::seconds(11);
        if(failure==3){native_options::Begin(wrapper,true);}
        ProcessNativeOptions(movie);
        Check(!checkpoint_loads&&!save_handoff.movie&&GetSaveNotice().kind==SaveNoticeKind::Error,"storage error, native modal, timeout or new generation cancels load preparation and reveals recovery UI");
    }
    for(bool failed:{false,true}){
        show_saves();save_watch={};save_watch.active=true;save_watch.started=std::chrono::steady_clock::now();save_watch.revision=history.revision;
        RequestNativeSaveLoad(GetNativeSavesState().generation,0);ProcessNativeOptions(movie);after_transition=false;profile_ready=false;
        if(failed)ReportSaveHistoryError("Prior save failed.");
        else {history.entries.push_back({"C2M0000000000000004",true,"now",128});++history.revision;}
        ProcessNativeOptions(movie);
        Check(!save_watch.active&&!checkpoint_loads,"prior write completion cannot dispatch before profile storage drains");
        Check(failed?(!save_handoff.movie&&GetSaveNotice().kind==SaveNoticeKind::Error):
            (save_handoff.movie&&GetSaveNotice().kind==SaveNoticeKind::PreparingLoad),"successful prior save preserves load cover; prior save failure cancels it and reveals the error");
    }
    const auto return_to_pause=[&](){
        after_transition=false;native_options::End(wrapper);properties["_root.player.allowUserInput"]=Value::Bool(true);
        properties["_root.player.MenuIndex"]=Value::Number(0);Object("_root.player.c_PlayerMenus");Clip("_root.player.c_PlayerMenus.Menus_m");
        properties["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(2);Object("_root.player.g_PauseMenu");
        properties["_root.player.g_PauseMenu.m_bIsConfirmBoxEnabled"]=Value::Bool(false);
    };
    show_saves();Check(!GetNativeSavesState().can_save&&!RequestNativeSaveCurrent(GetNativeSavesState().generation),"main menu cannot save a nonexistent current world");
    show_saves(false);Check(GetNativeSavesState().can_save,"safe story gameplay exposes Save now from native mode1 predicate");
    native_can_save=false;RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);
    Check(!quick_saves&&!exits&&!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty(),"native safety restriction is rechecked before requesting Options exit");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);return_to_pause();native_can_save=false;
    ProcessNativeOptions(movie);Check(!quick_saves&&!menu_closes&&!history.error.empty(),"changed safety state after Options exit leaves native pause intact");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);return_to_pause();
    properties["_root.player.MenuIndex"]=Value::Number(2);ProcessNativeOptions(movie);
    Check(!quick_saves&&!menu_closes&&!save_handoff.movie,"unexpected native menu cannot dispatch Save now");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);after_transition=false;
    Check(ProcessNativeOptions(movie)&&!quick_saves,"Save now waits for original Options close animation");return_to_pause();
    Check(ProcessNativeOptions(movie)&&quick_saves==1&&menu_closes==1&&save_watch.active,"Save now resumes through authored CloseMenus then QuickSave and waits for persistence");
    after_transition=false;ProcessNativeOptions(movie);Check(save_watch.active&&quick_saves==1,"successful native Invoke is not reported as a completed save");
    history.entries.push_back({"C2C0000000000000001",false,"now",128});++history.revision;ProcessNativeOptions(movie);
    Check(save_watch.active,"an unrelated checkpoint completion does not satisfy manual save request");
    history.entries.push_back({"C2M0000000000000002",true,"now",128});++history.revision;ProcessNativeOptions(movie);
    Check(!save_watch.active&&quick_saves==1,"only a newly persisted manual archive completes Save now");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);return_to_pause();
    fail_path="_root.player.objMonolithSave.QuickSave";fail_count=1;ProcessNativeOptions(movie);
    Check(!save_watch.active&&!history.error.empty(),"failed native save callback reports retryable error without claiming persistence");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);return_to_pause();ProcessNativeOptions(movie);
    after_transition=false;save_watch.started-=std::chrono::seconds(31);ProcessNativeOptions(movie);
    Check(!save_watch.active&&!history.error.empty(),"unobserved native write completion times out visibly and releases Save now retry");
    show_saves(false);RequestNativeSaveCurrent(GetNativeSavesState().generation);ProcessNativeOptions(movie);return_to_pause();ProcessNativeOptions(movie);
    after_transition=false;ReportSaveHistoryError("Archive write failed: disk full.");ProcessNativeOptions(movie);
    Check(!save_watch.active&&history.error=="Archive write failed: disk full.","specific storage completion error is retained and immediately releases save retry");
    const std::string archived="C2C0123456789ABCDEF";
    for(bool main:{true,false}){
        Reset(main);InstallRows(movie);
        const std::string mission_info=main?"_root.objMonolithMenu.GetMissionInfo":"_root.player.objMonolithMenu.GetMissionInfo";
        history.entries={{archived,false,"2026-11-27 17:05",128},{"C2M0123456789ABCDEE",true,"2026-11-27 17:04",128},
                         {"C2C0123456789ABCDED",false,"2026-11-27 17:03",128},{"C2C0123456789ABCDEC",false,"2026-11-27 17:02",128}};
        ++history.revision;
        const auto hover=[&](){
            FocusNativePcOption(movie,0);ProcessNativeOptions(movie);
            FocusNativePcOption(movie,3);ProcessNativeOptions(movie);ProcessNativeOptions(movie);
            return GetNativeSavesState();
        };
        for(int i=0;i<7;++i)catalog=hover();
        Check(!catalog.ready&&!catalog_refreshes&&!Calls(mission_info)&&catalog.entries.size()==3&&
              catalog.entries[0].label=="Checkpoint"&&catalog.entries[0].detail=="2026-11-27 17:05"&&catalog.entries[1].label=="Manual save",
              "seven Saves hovers preview recent history without opening native storage or reading mission metadata");
        Check(!RequestNativeSaveLoad(catalog.generation,1,archived)&&!RequestNativeSaveDelete(catalog.generation,1,archived,history.revision)&&
              !RequestNativeSaveCurrent(catalog.generation),"preview rows cannot dispatch save actions");
        Check(HandleNativeOptionsKey(movie,13)&&pc_open&&opened_page==4,"Enter opens the previewed Saves page");
        ProcessNativeOptions(movie);catalog=GetNativeSavesState();
        Check(catalog.ready&&catalog_refreshes==1&&Calls(mission_info)==1&&catalog.entries.size()==5&&
              catalog.entries[1].key==archived&&catalog.entries[1].loadable&&catalog.entries[1].label=="Rock Bottom",
              "first activation resolves every archive and builds the native mission list once");
        pc_open=false;catalog=hover();HandleNativeOptionsKey(movie,13);ProcessNativeOptions(movie);
        Check(catalog.ready&&catalog.entries.size()==5&&catalog_refreshes==1&&Calls(mission_info)==1,
              "returning to unchanged Saves reuses the complete catalog");
        pc_open=false;text_language=5;mission_name="Otro nivel";catalog=hover();
        Check(!catalog.ready&&catalog.entries[0].label==UiText("Checkpoint",5)&&catalog_refreshes==1,
              "language change refreshes the localized preview without accessing storage");
        HandleNativeOptionsKey(movie,13);ProcessNativeOptions(movie);catalog=GetNativeSavesState();
        Check(catalog.ready&&catalog.entries[1].label=="Otro nivel"&&catalog_refreshes==2,"new language rebuilds the active catalog");
        pc_open=false;history.entries.erase(history.entries.begin());++history.revision;catalog=hover();
        Check(!catalog.ready&&catalog.entries[0].label==UiText("Manual save",5)&&catalog_refreshes==2,"history revision invalidates earlier selections during preview");
        catalog_refresh_ok=false;HandleNativeOptionsKey(movie,13);ProcessNativeOptions(movie);ProcessNativeOptions(movie);
        Check(!GetNativeSavesState().error.empty()&&catalog_refreshes==3,"failed activation reports the error once");
        pc_open=false;catalog_refresh_ok=true;hover();HandleNativeOptionsKey(movie,13);ProcessNativeOptions(movie);catalog=GetNativeSavesState();
        Check(catalog.ready&&catalog.entries.size()==4&&catalog.error.empty()&&catalog_refreshes==4,"reopening retries a failed scan with current history");
    }
    const auto archive_catalog=[&](bool main){show_saves(main);history.entries={{archived,false,"2026-11-27 17:05",128}};++history.revision;ProcessNativeOptions(movie);};
    archive_catalog(false);catalog=GetNativeSavesState();
    Check(catalog_refreshes==1&&catalog.entries.size()==2&&catalog.entries[1].key==archived&&catalog.entries[1].label=="Rock Bottom"&&catalog.entries[1].loadable,"history revision refreshes original metadata and lists immutable archives by stable key");
    RequestNativeSaveLoad(catalog.generation,1,archived);history_valid=false;ProcessNativeOptions(movie);
    Check(!archive_loads&&!exits&&!GetNativeSavesState().error.empty(),"unavailable archive fails before closing Options");
    archive_catalog(false);catalog=GetNativeSavesState();RequestNativeSaveLoad(catalog.generation,1,archived);
    ProcessNativeOptions(movie);after_transition=false;
    Check(ProcessNativeOptions(movie)&&archive_loads==1&&loaded_key==archived&&menu_closes==1&&!loads&&!confirmations,"confirmed pause archive closes menus and dispatches selected key without latest-checkpoint fallback");
    after_transition=false;ProcessNativeOptions(movie);Check(archive_loads==1,"later draws cannot repeat selected archive request");
    archive_catalog(true);catalog=GetNativeSavesState();RequestNativeSaveLoad(catalog.generation,1,archived);
    ProcessNativeOptions(movie);after_transition=false;
    Check(ProcessNativeOptions(movie)&&archive_loads==1&&menu_loads==1&&main_closes==1&&loaded_key==archived&&!menu_closes&&!single_entries&&!loads,"fresh main draw prepares original session and loads selected archive directly without Continue fallback");
    after_transition=false;ProcessNativeOptions(movie);Check(archive_loads==1&&menu_loads==1,"main archive session and load dispatch only once");
    archive_catalog(false);catalog=GetNativeSavesState();RequestNativeSaveLoad(catalog.generation,1,archived);history_valid=false;ProcessNativeOptions(movie);
    Check(!archive_loads&&!menu_closes&&!GetNativeSavesState().error.empty(),"archive disappearance after confirmation is rejected before cleanup or dispatch");
    archive_catalog(false);catalog_refresh_ok=false;++history.revision;ProcessNativeOptions(movie);const auto attempts=catalog_refreshes;ProcessNativeOptions(movie);
    Check(!GetNativeSavesState().error.empty()&&catalog_refreshes==attempts,"failed original catalog refresh is reported and not retried every frame");
    for(bool main:{true,false}){
        archive_catalog(main);catalog=GetNativeSavesState();
        Check(!RequestNativeSaveDelete(catalog.generation,0,catalog.entries[0].key,history.revision)&&
              !RequestNativeSaveDelete(catalog.generation+1,1,archived,history.revision)&&
              !RequestNativeSaveDelete(catalog.generation,1,"another save",history.revision),"delete rejects native current checkpoint, stale owner and changed selection");
        Check(RequestNativeSaveDelete(catalog.generation,1,archived,history.revision)&&
              !RequestNativeSaveLoad(catalog.generation,1,archived)&&!RequestNativeSaveCurrent(catalog.generation),"confirmed delete owns the queue and excludes save/load");
        ProcessNativeOptions(other_movie);Check(!deleted_saves,"foreign movie cannot perform deletion");
        Check(ProcessNativeOptions(movie)&&deleted_saves==1&&history.entries.empty()&&GetNativeSavesState().entries.size()==1&&
              GetNativeOptionsState().active&&!menu_closes&&!main_closes&&!prepares,"delete refreshes the save list while keeping Options open without a settings save");
    }
    for(int failure=0;failure<6;++failure){
        archive_catalog(false);catalog=GetNativeSavesState();
        RequestNativeSaveDelete(catalog.generation,1,archived,history.revision);
        if(failure==0)++history.revision;
        if(failure==1)history_valid=false;
        if(failure==2)profile_ready=false;
        if(failure==3)profile_read_ok=false;
        if(failure==4)archive_pending=true;
        if(failure==5){save_watch.active=true;save_watch.started=std::chrono::steady_clock::now();save_watch.revision=history.revision;}
        ProcessNativeOptions(movie);
        Check(!deleted_saves&&!GetNativeSavesState().pending&&!GetNativeSavesState().error.empty()&&GetNativeOptionsState().active,
              "stale, replaced, unreadable or busy save deletion fails without closing Options");
    }
    for(auto notice:{SaveNoticeKind::Saving,SaveNoticeKind::Loading,SaveNoticeKind::PreparingLoad}){
        archive_catalog(false);catalog=GetNativeSavesState();PublishSaveNotice(notice,"Busy");
        Check(!RequestNativeSaveDelete(catalog.generation,1,archived,history.revision),"active save/load presentation rejects deletion before queueing");
    }
    const auto playing=[&]{Reset(false);native_options::End(wrapper);host_playing=true;};
    playing();save_hotkey=SaveHotkey::Save;
    Check(ProcessNativeOptions(movie)&&quick_saves==1&&menu_closes==0&&save_watch.active,"gameplay Quick Save dispatches once without closing an absent menu");
    Check(GetSaveNotice().kind==SaveNoticeKind::Saving,"queued native save displays Saving until persisted");
    ProcessNativeOptions(movie);Check(quick_saves==1,"a later draw does not repeat a consumed save key");
    save_hotkey=SaveHotkey::Load;ProcessNativeOptions(movie);
    Check(!latest_loads&&GetSaveNotice().kind==SaveNoticeKind::Saving,"Quick Load cannot interrupt pending save persistence");
    history.entries.push_back({"C2M0000000000000003",true,"now",128});++history.revision;ProcessNativeOptions(movie);
    Check(!save_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Saved,"Saved notice requires actual completed manual archive");
    playing();native_can_save=false;save_hotkey=SaveHotkey::Save;ProcessNativeOptions(movie);
    Check(!quick_saves&&!save_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"blocked native save produces a visible hotkey error");
    playing();save_hotkey=SaveHotkey::Save;fail_path="_root.player.objMonolithSave.QuickSave";ProcessNativeOptions(movie);
    Check(!save_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"native enqueue refusal never displays Saving or Saved");
    playing();save_hotkey=SaveHotkey::Save;ProcessNativeOptions(movie);
    ReportSaveHistoryError("Save storage is full.");ProcessNativeOptions(movie);
    Check(!save_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error&&GetSaveNotice().text==history.error,"real storage failure replaces pending hotkey message");
    playing();save_hotkey=SaveHotkey::Save;ProcessNativeOptions(movie);save_watch.started-=std::chrono::seconds(31);ProcessNativeOptions(movie);
    Check(!save_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"timed-out hotkey save clears Saving and permits retry");
    playing();save_hotkey=SaveHotkey::Load;Check(ProcessNativeOptions(movie)&&latest_loads==1&&load_watch.active,"Quick Load selects latest completed native save directly");
    Check(GetSaveNotice().kind==SaveNoticeKind::Loading&&catalog_refreshes==1,"Quick Load refreshes native catalog and reports Loading");
    after_transition=false;save_hotkey=SaveHotkey::Save;ProcessNativeOptions(movie);Check(!quick_saves,"save key cannot interrupt a pending load");
    host_playing=false;ProcessNativeOptions(movie);archive_pending=false;host_playing=true;ProcessNativeOptions(movie);
    Check(!load_watch.active&&GetSaveNotice().kind==SaveNoticeKind::None,"load notice clears only after gameplay returns from loading");
    playing();save_hotkey=SaveHotkey::Load;latest_available=false;ProcessNativeOptions(movie);
    Check(!latest_loads&&!load_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"missing latest save is reported without a load transition");
    playing();save_hotkey=SaveHotkey::Load;catalog_refresh_ok=false;ProcessNativeOptions(movie);
    Check(!latest_loads&&GetSaveNotice().kind==SaveNoticeKind::Error,"catalog failure prevents stale Quick Load selection");
    playing();save_hotkey=SaveHotkey::Load;ProcessNativeOptions(movie);after_transition=false;archive_error="Selected save could not load.";ProcessNativeOptions(movie);
    Check(!load_watch.active&&GetSaveNotice().kind==SaveNoticeKind::Error,"asynchronous native load error reaches the hotkey HUD");
    playing();save_hotkey=SaveHotkey::Save;challenge=true;ProcessNativeOptions(movie);
    Check(!quick_saves&&GetSaveNotice().kind==SaveNoticeKind::Error,"hotkeys preserve native story-mode restrictions");
    playing();save_hotkey=SaveHotkey::Save;host_playing=false;ProcessNativeOptions(movie);
    Check(!quick_saves&&save_hotkey==SaveHotkey::None,"queued action is discarded if gameplay ownership changes before dispatch");
    playing();save_hotkey=SaveHotkey::Save;properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);ProcessNativeOptions(movie);
    Check(!quick_saves,"native modal never dispatches a gameplay save action");
    Check(std::memcmp(&context,&original,sizeof(context))==0,"every native bridge query preserves caller PPC registers");
    std::printf("PASS: %u unified native category checks + %u exact GFx ABI checks\n",checks,abis);VirtualFree(kernel::g_base,0,MEM_RELEASE);
}
