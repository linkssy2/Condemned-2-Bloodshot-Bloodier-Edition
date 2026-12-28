#include "options_bridge.h"
#include "campaign_player.h"
#include "common/native_options.h"
#include "common/settings_menu.h"
#include "common/save_history.h"
#include "common/input.h"
#include "save_hooks.h"
#include "menu_hooks.h"
#include "text_language.h"
#include "common/ui_text.h"
#include <array>
#include <chrono>
#include <cmath>
#include <set>

namespace condemned2 {
namespace {
using gfx::Movie;
using gfx::Value;
constexpr std::array labels{"Audio","Graphics","Controls","Saves","Cheats"};
constexpr std::array frames{"audio","video","controls","device","inactive"};
constexpr std::array pages{3,0,1,4,5};
struct SaveHandoff {
    native_options::Command command;
    uint32_t movie=0;
    bool main=false;
    std::chrono::steady_clock::time_point started;
};
SaveHandoff save_handoff;
uint64_t catalog_history_revision=0;
uint32_t catalog_language=0;
struct SaveWatch {
    std::set<std::string> previous_manual;
    std::chrono::steady_clock::time_point started;
    uint64_t revision=0;
    bool active=false;
};
SaveWatch save_watch;
struct LoadWatch {
    std::chrono::steady_clock::time_point started;
    bool active=false,saw_inactive=false;
} load_watch;
void SaveError(std::string error) {
    CancelNativeOptionsLoadExit();
    if(save_handoff.command.kind==native_options::CommandKind::LoadCheckpoint){
        native_options::Complete(save_handoff.command,NativeOptionsResult::Failed,GetNativeOptionsState().values,error);
        save_handoff={};
    }
    PublishSaveNotice(SaveNoticeKind::Error,error);ReportSaveHistoryError(std::move(error));
}
void PollSaveResult() {
    const auto load_error=TakeNativeArchiveLoadError();
    if(!load_error.empty()){SaveError(load_error);load_watch={};}
    if(load_watch.active){
        const bool playing=GetPromptState().gameplay;
        load_watch.saw_inactive|=!playing;
        if(playing&&load_watch.saw_inactive&&!NativeArchiveLoadPending()){
            load_watch={};PublishSaveNotice(SaveNoticeKind::None,{});
        }else if(std::chrono::steady_clock::now()-load_watch.started>std::chrono::seconds(60)){
            load_watch={};SaveError("Loading has not completed. Check the game's message before trying again.");
        }
    }
    if(!save_watch.active)return;
    const auto history=GetSaveHistory();
    for(const auto& entry:history.entries)if(entry.manual&&!save_watch.previous_manual.contains(entry.key)){
        LOGR("native saves: save now persisted archive=%s",entry.key.c_str());save_watch={};
        if(!NativeLoadPreparing())PublishSaveNotice(SaveNoticeKind::Saved,"Saved");return;
    }
    if(history.revision!=save_watch.revision&&!history.error.empty()){save_watch={};SaveError(history.error);return;}
    if(std::chrono::steady_clock::now()-save_watch.started>std::chrono::seconds(30)){
        SaveError("The game did not finish saving. Return to gameplay and try Save now again.");
        LOGR("native saves: save now completion not observed");save_watch={};
    }
}
bool Exists(Movie& movie,const std::string& path) { Value v; return movie.Get(path,v) && v.type==4; }
bool Boolean(Movie& movie,const std::string& path) { Value v; return movie.Get(path,v,18) && v.type==2 && v.number!=0; }
std::string Option(const NativeOptionsState& state) { return state.main_menu?"_root.c_options":"_root.player.c_Options"; }
bool Matches(Movie& movie,const NativeOptionsState& state) {
    // Callback r4 and Display both receive the title wrapper, not its view at+4.
    return movie && state.active && movie.Object()==native_options::Movie();
}
bool Active(Movie& movie,const NativeOptionsState& state) {
    if(!Matches(movie,state))return false;
    if(state.main_menu){Value current;double frame;
        if(!movie.Invoke("_root.GetCurrentMenu",{},&current)||current.type!=3||current.number!=6||
           !Exists(movie,"_root.Menu_main_m")||!movie.Number("_root.Menu_main_m._currentframe",frame)||frame!=136)return false;
    }else{double index;if(!Exists(movie,"_root.player")||!movie.Number("_root.player.MenuIndex",index)||index!=1)return false;}
    const auto option=Option(state);Value first;
    return Exists(movie,option)&&movie.Visible(option)&&movie.Get(option+".m_bFirstGammaMenu",first,18)&&first.type==2&&!first.number;
}
bool Modal(Movie& movie,const NativeOptionsState& state) {
    const std::string events=state.main_menu?"_root.objMonolithGlobalEvents":"_root.player.objGlobalEvents";
    Value v;return Exists(movie,events)&&(!movie.Get(events+".m_bMessageBoxEnabled",v,18)||v.type!=2||v.number!=0);
}
bool InputAllowed(Movie& movie,const NativeOptionsState& state) {
    return Boolean(movie,state.main_menu?"_root.allowUserInput":"_root.player.allowUserInput");
}
bool PresentationReady(Movie& movie,const NativeOptionsState& state) {
    // Both supplied PDA timelines stop at frame30: main sprite765
    // (DoAction0x2CFD9) and optionskit sprite60 (DoAction0x78E3).
    // Menu state and allowUserInput are already set while their PDAs rise.
    const std::string screen=state.main_menu?"_root.Menu_main_m.mainOptionsScreen_MC":"_root.player.optionsScreen_MC";double frame;
    return Exists(movie,screen)&&movie.Number(screen+"._currentframe",frame)&&frame==30;
}
bool Installed(Movie& movie,const std::string& option) {
    return Boolean(movie,option+"._c2PcReady")&&Exists(movie,option+"._c2PcMenu");
}
int Focus(Movie& movie,const std::string& option) {
    double focus;if(!Installed(movie,option)||!movie.Number(option+"._c2PcFocus",focus)||focus<0||focus>=pages.size()||focus!=std::floor(focus))return -1;
    return int(focus);
}
bool Install(Movie& movie,const std::string& option,bool cheats=false) {
    const auto attempts=option+(cheats?"._c2CheatAttempts":"._c2PcAttempts");
    double tries=0;movie.Number(attempts,tries);
    if(tries>=3||!movie.Set(attempts,Value::Number(tries+1)))return false;
    const std::string name=cheats?"_c2PcCheats":"_c2PcMenu";
    const std::string source=option+".mainOptionsMenu_MC",active=option+".mainMenu_MC",clone=option+'.'+name;
    Value depth,attached;double x,y,xs,ys,rotation;
    bool ok=Exists(movie,source)&&Exists(movie,active)&&movie.Number(active+"._x",x)&&movie.Number(active+"._y",y)&&
        movie.Number(active+"._xscale",xs)&&movie.Number(active+"._yscale",ys)&&movie.Number(active+"._rotation",rotation)&&
        movie.Invoke(option+".getNextHighestDepth",{},&depth)&&depth.type==3&&std::isfinite(depth.number)&&depth.number>=0&&depth.number<=1048575&&
        movie.Invoke(source+".duplicateMovieClip",{Value::String(name),depth},&attached)&&attached.type==4&&
        (attached.text.starts_with("_root.")||attached.text.starts_with("_level0."))&&attached.text.ends_with('.'+name);
    std::string failure="clone";
    if(ok){
        // Sprite 131 has four rows. Place the extra strip's first row one
        // authored interval below Saves (167.05 + 52.50 - 9.50).
        if(cheats){
            const double shift=210.05*ys/100,angle=rotation*3.141592653589793/180;
            x-=std::sin(angle)*shift;y+=std::cos(angle)*shift;
        }
        ok=movie.Set(clone+"._visible",Value::Bool(false))&&movie.Set(clone+"._x",Value::Number(x))&&
            movie.Set(clone+"._y",Value::Number(y))&&movie.Set(clone+"._xscale",Value::Number(xs))&&
            movie.Set(clone+"._yscale",Value::Number(ys))&&movie.Set(clone+"._rotation",Value::Number(rotation))&&
            movie.Invoke(clone+".gotoAndStop",{Value::String("inactive")});
        const auto child=[&](int depth,Value& field){
            failure="child depth"+std::to_string(depth);
            return movie.Invoke(clone+".getInstanceAtDepth",{Value::Number(depth-16384)},&field)&&field.type==4&&
                field.text.starts_with(attached.text+'.')&&field.text.size()>attached.text.size()+1;
        };
        if(cheats)for(int depth:{7,13,19}){
            Value body;ok=ok&&child(depth,body)&&movie.Set(body.text+"._visible",Value::Bool(false));
        }
        for(unsigned i=0;ok&&i<8;++i){
            Value field;std::string text;
            ok=child(33+i,field);
            if(cheats&&i%4)ok=ok&&movie.Set(field.text+"._visible",Value::Bool(false));
            else {
                const auto caption=UiText(labels[cheats?4:i%4],NativeTextLanguage());
                ok=ok&&movie.Set(field.text+".text",Value::String(caption))&&movie.Text(field.text+".text",text)&&text==caption;
            }
            if(!ok)LOGR("native options: category text unavailable depth=%u type=%u path=%s",33+i,field.type,field.text.c_str());
        }
        if(!cheats)ok=ok&&movie.Set(option+"._c2PcFocus",Value::Number(0))&&movie.Set(option+"._c2PcReady",Value::Bool(true));
        ok=ok&&movie.Set(clone+"._visible",Value::Bool(true));
    }
    if(!ok){if(!cheats)movie.Set(option+"._c2PcReady",Value::Bool(false));
        if(Exists(movie,clone)){movie.Set(clone+"._visible",Value::Bool(false));movie.Invoke(clone+".removeMovieClip",{});}
        LOGR("native options: category installation deferred at %s attempt=%.0f",failure.c_str(),tries+1);return false;}
    LOGR("native options: unified %s wrapper=%08X",cheats?"Cheats":"Audio/Graphics/Controls/Saves",movie.Object());return true;
}
bool SavesEnabled(Movie& movie,const NativeOptionsState& state) {
    if(state.main_menu)return true;
    Value multi;
    return movie.Get("_root.player.objMonolithPlayer.IsMultiplayerGame",multi)&&multi.type==2&&!multi.number;
}
bool CampaignMenu(Movie& movie,const NativeOptionsState& state) {
    return !state.main_menu&&state.ready&&GetCampaignCheats().player&&SavesEnabled(movie,state);
}
int CategoryCount(Movie& movie,const NativeOptionsState& state) {
    if(!SavesEnabled(movie,state))return 3;
    return CampaignMenu(movie,state)&&movie.Visible(Option(state)+"._c2PcCheats")?5:4;
}
void HighlightStrip(Movie& movie,const std::string& option,int focus,bool cheats,bool saves) {
    // GFx returns the canonical display-list path, not the c_options alias.
    const std::string suffix=cheats?"._c2PcCheats":"._c2PcMenu",strip=option+suffix;
    std::string clone;
    const bool valid_clone=movie.Text(strip,clone)&&
        (clone.starts_with("_root.")||clone.starts_with("_level0."))&&clone.ends_with(suffix);
    // Refresh our literal captions too; native database refresh handles only # tokens.
    for(unsigned i=0;i<8;i+=cheats?4:1){
        Value field;std::string text;
        if(movie.Invoke(strip+".getInstanceAtDepth",{Value::Number(int(33+i)-16384)},&field)&&field.type==4&&
           valid_clone&&field.text.starts_with(clone+".")){
            const char* caption=UiText(labels[cheats?4:i%4],NativeTextLanguage());
            if(movie.Text(field.text+".text",text)&&text!=caption)movie.Set(field.text+".text",Value::String(caption));
            if(!cheats&&i%4==3)movie.Set(field.text+"._alpha",Value::Number(saves?100:30));
        }
    }
    std::string previous;
    const auto frame=cheats?(focus==4?"audio":"inactive"):frames[focus];
    if(!movie.Text(strip+"._c2PcHighlight",previous)||previous!=frame)
        if(movie.Invoke(strip+".gotoAndStop",{Value::String(frame)}))movie.Set(strip+"._c2PcHighlight",Value::String(frame));
}
void Highlight(Movie& movie,const NativeOptionsState& state) {
    const auto option=Option(state);int focus=Focus(movie,option);if(focus<0)return;
    const int count=CategoryCount(movie,state);
    if(focus>=count){
        if(!movie.Set(option+"._c2PcFocus",Value::Number(0)))return;
        focus=0;
    }
    HighlightStrip(movie,option,focus,false,count>=4);
    if(count==5)HighlightStrip(movie,option,focus,true,true);
    const std::string prompt=state.main_menu?"_root.c_Prompts":"_root.player.c_Prompts";
    if(Exists(movie,prompt)&&Exists(movie,prompt+".m_RootObject")&&Exists(movie,prompt+".m_RootObject.toolTip")){
        std::string text;const std::string source=std::string("Configure ")+labels[focus]+".";
        const std::string wanted=UiText(source.c_str(),NativeTextLanguage());
        if(movie.Text(prompt+".m_RootObject.toolTip.txt.text",text)&&text!=wanted)
            movie.Invoke(prompt+".displayToolTip",{Value::Bool(true),Value::String(wanted)});
    }
    PreviewPcSettings(pages[focus],state.main_menu);
}
struct NumberField { const char* name;double NativeOptionsValues::*member; };
struct BoolField { const char* name;const char* clip;bool NativeOptionsValues::*member; };
constexpr NumberField numbers[]={{"SoundFXVolume",&NativeOptionsValues::sound_fx},{"MusicVolume",&NativeOptionsValues::music},
    {"SpeechVolume",&NativeOptionsValues::speech},{"Gamma",&NativeOptionsValues::gamma},{"AimSensitivity",&NativeOptionsValues::look_speed}};
constexpr BoolField booleans[]={{"InvertYAxis","invertaxis",&NativeOptionsValues::invert_y},{"Crosshairs","crosshairs",&NativeOptionsValues::crosshairs},
    {"Subtitles","subtitles",&NativeOptionsValues::subtitles},{"Vibration","vibration",&NativeOptionsValues::vibration}};
bool ReadSettings(Movie& movie,const std::string& option,NativeOptionsValues& values,std::string& failure) {
    const std::string model=option+".m_MonolithOptions";failure="m_MonolithOptions missing";if(!Exists(movie,model))return false;
    for(const auto& field:numbers){Value v;failure=std::string(field.name)+" number/range";
        if(!movie.Get(model+'.'+field.name,v)||v.type!=3||!std::isfinite(v.number)||v.number<0||v.number>1)return false;
        values.*field.member=v.number;}
    for(const auto& field:booleans){Value v;failure=std::string(field.name)+" boolean";
        if(!movie.Get(model+'.'+field.name,v)||v.type!=2)return false;
        values.*field.member=v.number!=0;}
    Value scheme;failure="ControlScheme integer/range";
    if(!movie.Get(model+".ControlScheme",scheme)||scheme.type!=3||!std::isfinite(scheme.number)||scheme.number<0||scheme.number>2||scheme.number!=std::floor(scheme.number))return false;
    values.control_scheme=uint32_t(scheme.number);
    values.text_language=NativeTextLanguage();failure.clear();return true;
}
bool SameSettings(const NativeOptionsValues& a,const NativeOptionsValues& b,std::string& failure) {
    for(const auto& field:numbers)if(std::abs(a.*field.member-b.*field.member)>1e-6){failure=std::string(field.name)+" readback";return false;}
    for(const auto& field:booleans)if(a.*field.member!=b.*field.member){failure=std::string(field.name)+" readback";return false;}
    if(a.control_scheme!=b.control_scheme){failure="ControlScheme readback";return false;}
    if(a.text_language!=b.text_language){failure="Text language readback";return false;}
    failure.clear();return true;
}
bool ApplySettings(Movie& movie,const std::string& option,const NativeOptionsValues& values,NativeOptionsValues& observed,std::string& failure) {
    const std::string audio=option+".g_AudioOptions",video=option+".g_VideoOptions",control=option+".g_ControlOptions",model=option+".m_MonolithOptions";
    const auto exists=[&](const std::string& path){failure=path+" missing";return Exists(movie,path);};
    if(!ValidateNativeOptions(values)){failure="requested values out of range";return false;}
    if(!exists(audio)||!exists(video)||!exists(control)||!exists(model)||!exists(option+".m_controls"))return false;
    for(const char* field:{"m_SoundFXVol","m_MusicVol","m_SpeechVol"})if(!exists(audio+'.'+field))return false;
    if(!exists(video+".m_Gamma")||!exists(control+".m_LookSpeed"))return false;
    for(const auto& field:booleans)if(!exists(option+".m_controls."+field.clip)||!exists(option+".m_controls."+field.clip+".button"))return false;
    const auto invoke=[&](const std::string& path,std::initializer_list<Value> args){failure=path;return movie.Invoke(path,args);};
    if(!invoke(audio+".m_SoundFXVol.__set__Value",{Value::Number(values.sound_fx*100)})||
       !invoke(audio+".m_MusicVol.__set__Value",{Value::Number(values.music*100)})||
       !invoke(audio+".m_SpeechVol.__set__Value",{Value::Number(values.speech*100)})||!invoke(audio+".ApplySettings",{})||
       !invoke(video+".m_Gamma.__set__Value",{Value::Number(values.gamma*100)})||!invoke(video+".ApplySettings",{})||
       !invoke(control+".m_LookSpeed.__set__Value",{Value::Number(values.look_speed*100)}))return false;
    for(const auto& field:booleans)
        if(!invoke(option+".m_controls."+field.clip+".button.gotoAndStop",{Value::Number(values.*field.member?1:2)}))return false;
    if(!invoke(control+".ApplySettings",{}))return false;
    // Scheme SaveData would save/close this Options lifetime. The same model's
    // NoSave callback applies the scheme without crossing that boundary.
    failure="ControlScheme setter";if(!movie.Set(model+".ControlScheme",Value::Number(values.control_scheme)))return false;
    if(!invoke(model+".SetOptions_NoSave",{})||!invoke(model+".GetOptions",{}))return false;
    if(!ApplyNativeTextLanguage(movie,values.text_language,failure))return false;
    return ReadSettings(movie,option,observed,failure)&&SameSettings(values,observed,failure);
}
void TraceValues(const char* action,uint64_t id,const NativeOptionsValues& v) {
    LOGR("native options: %s id=%llu sound_fx=%.6f music=%.6f speech=%.6f gamma=%.6f look_speed=%.6f invert_y=%u crosshairs=%u subtitles=%u vibration=%u control_scheme=%u text_language=%u",
        action,static_cast<unsigned long long>(id),v.sound_fx,v.music,v.speech,v.gamma,v.look_speed,v.invert_y,v.crosshairs,v.subtitles,v.vibration,v.control_scheme,v.text_language);
}
bool CanReload(Movie& movie,bool main);
bool Capture(Movie& movie,const NativeOptionsState& state) {
    NativeOptionsValues values;std::string failure;
    if(ReadSettings(movie,Option(state),values,failure)){
        const uint32_t player=state.main_menu?0:campaign::Player();
        native_options::Publish(state.generation,values,player&&CanReload(movie,false)?player:0);
        TraceValues("captured",state.generation,values);return true;}
    static uint64_t failed_generation=0;static unsigned failures=0;
    if(failed_generation!=state.generation){failed_generation=state.generation;failures=0;}
    if(failures++<3)LOGR("native options: snapshot unavailable generation=%llu field=%s",static_cast<unsigned long long>(state.generation),failure.c_str());
    return false;
}
bool Checkpoint(Movie& movie,bool main,std::string& record,double& mission,std::string& error) {
    const std::string owner=main?"_root.objMonolithSave":"_root.player.objMonolithSave";
    Value value;error="The game could not read checkpoint information.";
    if(!Exists(movie,owner)||!movie.Invoke(owner+".GetCheckpointSaveData",{},&value)||value.type!=4)return false;
    record=value.text;mission=-1;
    if(!record.empty()&&(!movie.Number(owner+".SaveFileMissionNumber",mission)||mission<0||mission>255||mission!=std::floor(mission)))return false;
    error.clear();return true;
}
bool CanReload(Movie& movie,bool main) {
    if(main)return true;
    const std::string owner="_root.player.objMonolithPlayer";Value multi,challenge;
    return Exists(movie,owner)&&movie.Get(owner+".IsMultiplayerGame",multi)&&multi.type==2&&!multi.number&&
        movie.Invoke(owner+".IsInChallengeMode",{},&challenge)&&challenge.type==2&&!challenge.number;
}
bool CanSaveNow(Movie& movie,bool main) {
    if(main||save_watch.active||load_watch.active||NativeArchiveLoadPending()||!CanReload(movie,false))return false;
    return NativeSaveAllowed(movie);
}
bool StartCurrentSave(Movie& movie,bool close_menus) {
    SaveWatch watch;watch.started=std::chrono::steady_clock::now();watch.active=true;
    const auto history=GetSaveHistory();watch.revision=history.revision;
    for(const auto& entry:history.entries)if(entry.manual)watch.previous_manual.insert(entry.key);
    // The original Save menu closes itself before dispatch. A gameplay hotkey
    // already has gameplay ownership and must not manufacture a menu transition.
    std::string error;
    if((close_menus&&!movie.Invoke("_root.player.CloseMenus",{}))||!BeginNativeSaveCurrent(movie,error)){
        SaveError(error.empty()?"The game could not request a save. Return to gameplay and try again.":error);return true;
    }
    save_watch=std::move(watch);PublishSaveNotice(SaveNoticeKind::Saving,"Saving...");
    LOGR("native saves: save now requested; waiting for native file completion");return true;
}
bool ProcessSaveHotkey(Movie& movie) {
    if(!SaveHotkeyPending())return false;
    if(!Exists(movie,"_root.player")||!Exists(movie,"_root.player.objMonolithSave"))return false;
    const auto hotkey=TakeSaveHotkey();if(hotkey==SaveHotkey::None)return false;
    if(!GetPromptState().gameplay||GetNativeOptionsState().active||PcSettingsOpen()||
       !InputAllowed(movie,NativeOptionsState{})||Modal(movie,NativeOptionsState{}))return false;
    if(save_watch.active||load_watch.active||NativeArchiveLoadPending())return false;
    if(!CanReload(movie,false)){
        PublishSaveNotice(SaveNoticeKind::Error,"Saving and loading are unavailable in this game mode.");return false;
    }
    if(hotkey==SaveHotkey::Save){
        if(!CanSaveNow(movie,false)){
            PublishSaveNotice(SaveNoticeKind::Error,"Cannot save during this action. Try again when it finishes.");return false;
        }
        return StartCurrentSave(movie,false);
    }
    std::string error;
    if(!RefreshNativeSaveCatalog(movie,error)||!BeginNativeLatestLoad(movie,error)){
        PublishSaveNotice(SaveNoticeKind::Error,error.empty()?"No completed save is available to load.":error);return false;
    }
    load_watch={std::chrono::steady_clock::now(),true,false};
    PublishSaveNotice(SaveNoticeKind::Loading,"Loading...");return true;
}
std::string DisplaySaveText(Movie& movie,const std::string& text,bool name) {
    const std::string result=movie.Localize(text);
    if(result.empty()||result.front()=='#'||result.find("[ERROR:")!=std::string::npos||
       result.find_first_of("\r\n\t|")!=std::string::npos||result.find_first_not_of(' ')==std::string::npos)return {};
    // A failed native name lookup falls back to the internal world filename.
    // Dates may legitimately contain '/' and are not interpreted as filenames.
    if(name&&(result.find_first_of("/\\")!=std::string::npos||result.ends_with(".wld")||result.ends_with(".dat")))return {};
    return result;
}
void CaptureSaves(Movie& movie,const NativeOptionsState& state) {
    std::string record,error;double mission;
    const auto history=GetSaveHistory();
    catalog_history_revision=history.revision;
    catalog_language=NativeTextLanguage();
    std::vector<NativeSaveEntry> entries;
    if(!history.entries.empty()&&!PcSettingsOpen()){
        // Browsing needs no guest storage reads. These recent dates are display
        // only. Opening Saves requests the real, selectable native catalog.
        for(const auto& saved:history.entries){
            entries.push_back({uint32_t(entries.size()+1),UiText(saved.manual?"Manual save":"Checkpoint",catalog_language),saved.saved_at,false});
            if(entries.size()==3)break;
        }
        native_options::PublishSaves(state.generation,std::move(entries),{},history.error,false);
        return;
    }
    const bool refreshed=history.entries.empty()||RefreshNativeSaveCatalog(movie,error);
    if(!refreshed){native_options::PublishSaves(state.generation,{}, {},error);return;}
    if(!Checkpoint(movie,state.main_menu,record,mission,error)){
        native_options::PublishSaves(state.generation,{}, {},error);LOGR("native saves: catalog unavailable %s",error.c_str());return;
    }
    // Build the native mission selector's localized names once per catalog.
    const std::string owner=state.main_menu?"_root.objMonolithMenu":"_root.player.objMonolithMenu";
    const std::string names=owner+".MissionNames";double count=0;
    const bool has_names=(!record.empty()||!history.entries.empty())&&Exists(movie,owner)&&
        movie.Invoke(owner+".GetMissionInfo",{})&&Exists(movie,names)&&movie.Number(names+".length",count)&&
        std::isfinite(count)&&count>=1&&count<=256&&count==std::floor(count);
    const auto mission_name=[&](int index)->std::string {
        Value value;
        if(!has_names||index<0||index>=count||!movie.Get(names+'.'+std::to_string(index),value)||value.type!=4)return {};
        return DisplaySaveText(movie,value.text,true);
    };
    if(!record.empty()){
        const auto separator=record.find('|');
        const std::string name=DisplaySaveText(movie,record.substr(0,separator),true);
        const std::string date=separator==std::string::npos?"":DisplaySaveText(movie,record.substr(separator+1),false);
        const std::string level=mission_name(int(mission));
        const std::string title=!level.empty()?level:(!name.empty()?name:UiText("Latest checkpoint",NativeTextLanguage()));
        std::string detail=!name.empty()&&name!=title?name:UiText("Latest checkpoint",NativeTextLanguage());
        if(title==detail)detail.clear();
        if(!date.empty()){if(!detail.empty())detail+='\n';detail+=date;}
        const bool loadable=CanReload(movie,state.main_menu);
        entries.push_back({0,title,detail,loadable});
        if(!loadable)error="Load this checkpoint from the main menu. This game mode cannot reload a story checkpoint.";
    }
    uint32_t id=1;
    const bool reloadable=CanReload(movie,state.main_menu);
    for(const auto& saved:history.entries){
        const int saved_mission=NativeSaveMission(movie,saved.key);
        const std::string name=mission_name(saved_mission);
        const std::string kind=UiText(saved.manual?"Manual save":"Checkpoint",NativeTextLanguage());
        std::string detail=kind;
        if(!saved.saved_at.empty())detail+='\n'+saved.saved_at;
        entries.push_back({id++,name.empty()?kind:name,detail,reloadable&&saved_mission>=0,saved.key});
    }
    if(error.empty())error=history.error;
    const bool can_save=CanSaveNow(movie,state.main_menu);
    native_options::PublishSaves(state.generation,std::move(entries),record,error,true,can_save,
        state.main_menu?"Save now is available while playing.":can_save?"":"Saving is unavailable during this action. Return to gameplay and try again.");
    LOGR("native saves: catalog generation=%llu checkpoint=%u mission=%.0f",static_cast<unsigned long long>(state.generation),!record.empty(),mission);
}
bool PauseReady(Movie& movie) {
    double index,frame;const std::string menus="_root.player.c_PlayerMenus.Menus_m";
    return Exists(movie,"_root.player")&&movie.Number("_root.player.MenuIndex",index)&&index==0&&
        Exists(movie,"_root.player.c_PlayerMenus")&&Exists(movie,menus)&&movie.Number(menus+"._currentframe",frame)&&frame==2&&
        Exists(movie,"_root.player.g_PauseMenu")&&!Boolean(movie,"_root.player.g_PauseMenu.m_bIsConfirmBoxEnabled");
}
void DispatchSelectedLoad(Movie& movie,const native_options::Command& command,bool main) {
    std::string error;
    // Native() uses the saved PPC context, never the Options movie being closed.
    const bool started=main?
        (command.save_key.empty()?BeginNativeMenuCheckpointLoad(movie,error):BeginNativeMenuArchiveLoad(movie,command.save_key,error)):
        (command.save_key.empty()?BeginNativeCheckpointLoad(movie,error):BeginNativeArchiveLoad(movie,command.save_key,error));
    if(!started)SaveError(error);
    else {load_watch={std::chrono::steady_clock::now(),true,false};PublishSaveNotice(SaveNoticeKind::Loading,"Loading...");}
}
bool ContinueSaveHandoff(Movie& movie) {
    const bool loading=save_handoff.movie&&save_handoff.command.kind==native_options::CommandKind::LoadCheckpoint;
    if(loading&&std::chrono::steady_clock::now()-save_handoff.started>std::chrono::seconds(10)){
        SaveError("The game did not finish preparing this load. Reopen Saves to try again.");return true;
    }
    if(!movie||!save_handoff.movie||movie.Object()!=save_handoff.movie)return false;
    const auto state=GetNativeOptionsState();
    if(state.generation!=save_handoff.command.generation){
        if(loading)SaveError("The save selection changed. Reopen Saves to try again.");else save_handoff={};return false;
    }
    if(loading){
        // CloseMenus schedules pause teardown on a later native update.
        // Wait for its callback without querying the retiring Options clip.
        if(Modal(movie,NativeOptionsState{.main_menu=save_handoff.main})){
            SaveError("The game could not prepare the load. Check its message and try again.");return true;
        }
        if(state.active)return true;
        std::string error;bool ready=false;
        if(!NativeProfileSaveReady(movie,ready,error)){
            SaveError(error);return true;
        }
        if(!ready)return true;
        const auto command=save_handoff.command;const bool main=save_handoff.main;
        std::string record;double mission;
        const bool valid=CanReload(movie,main)&&(!command.save_key.empty()?ValidateHistorySave(command.save_key,error):
            Checkpoint(movie,main,record,mission,error)&&!record.empty()&&record==command.save_record);
        save_handoff={};
        CancelNativeOptionsLoadExit();
        if(valid)DispatchSelectedLoad(movie,command,main);
        else SaveError(error.empty()?"The selected save changed or is unavailable. Reopen Saves and try again.":error);
        return true;
    }
    if(state.active){
        if(Active(movie,state)&&Modal(movie,state))return false;
        if(Active(movie,state)&&!InputAllowed(movie,state))return true; // Original Options closing animation.
        native_options::Complete(save_handoff.command,NativeOptionsResult::Failed,state.values,"The game did not leave Options. Try loading the checkpoint again.");
        save_handoff={};return false;
    }
    const bool main=save_handoff.main;
    if(!main&&!Exists(movie,"_root.player")){save_handoff={};return false;}
    if(Modal(movie,NativeOptionsState{.main_menu=main}))return false;
    if(!InputAllowed(movie,NativeOptionsState{.main_menu=main}))return true;
    if(save_handoff.command.kind==native_options::CommandKind::SaveCurrent){
        if(main||!PauseReady(movie)||!CanSaveNow(movie,false)){
            ReportSaveHistoryError("The game cannot save during this action. Return to gameplay and try again.");save_handoff={};return false;
        }
        save_handoff={};
        // Retained CSaveMenu uses exactly CloseMenus followed by QuickSave.
        return StartCurrentSave(movie,true);
    }
    save_handoff={};return false;
}
}

int NativePcOptionsFocus(gfx::Movie& movie) {
    const auto state=GetNativeOptionsState();return Active(movie,state)&&!Modal(movie,state)?Focus(movie,Option(state)):-1;
}
bool NativeMergedOptionsReady(gfx::Movie& movie) {
    const auto state=GetNativeOptionsState();return state.ready&&!state.suspended&&Active(movie,state)&&!Modal(movie,state)&&InputAllowed(movie,state)&&PresentationReady(movie,state)&&Installed(movie,Option(state));
}
bool FocusNativePcOption(gfx::Movie& movie,int index) {
    const auto state=GetNativeOptionsState();if(index<0||!Active(movie,state)||Modal(movie,state)||!InputAllowed(movie,state)||!PresentationReady(movie,state))return false;
    if(index>=CategoryCount(movie,state))return false;
    const auto option=Option(state);if(!Installed(movie,option))return false;
    const int previous=Focus(movie,option);
    double mode;if(!movie.Number(option+".generalFocus",mode)||mode!=0||!movie.Set(option+"._c2PcFocus",Value::Number(index)))return false;
    if(index==3&&previous!=3){
        // Keep a successful archive listing within this Options session. Retry
        // failures on re-entry and reread a lone, mutable native checkpoint.
        const auto catalog=GetNativeSavesState();
        if(!catalog.error.empty()||catalog.entries.empty()||catalog.entries.back().id==0)
            native_options::PublishSaves(state.generation,{}, {},{},false);
    }
    Highlight(movie,state);return true;
}
void ClearNativePcOptionsFocus(gfx::Movie&) { /* Original category fallback has no private selection to clear. */ }
bool HandleNativeOptionsKey(gfx::Movie& movie,uint32_t key) {
    const auto state=GetNativeOptionsState();if(!Active(movie,state)||Modal(movie,state)||!InputAllowed(movie,state)||PcSettingsOpen())return false;
    const auto option=Option(state);if(!Installed(movie,option))return false;
    double mode;if(!movie.Number(option+".generalFocus",mode)||mode!=0)return false;
    const int focus=Focus(movie,option);if(focus<0)return false;
    if(!PresentationReady(movie,state))return key==13||key==38||key==40;
    const int count=CategoryCount(movie,state);
    if(key==13){if(focus>=count)return true;const bool opened=ActivatePcSettings();LOGR("native options: editing category=%s opened=%u",labels[focus],opened);return true;}
    if(key!=38&&key!=40)return false; // Native Back retains its exit animation/save path.
    if(FocusNativePcOption(movie,(focus+(key==38?count-1:1))%count))movie.Invoke(option+".m_AudioManager.playKitFocusSnd",{});
    return true;
}

OptionsDrawScope::OptionsDrawScope(gfx::Movie& target,bool) : movie(target) {
    auto state=GetNativeOptionsState();if(!Matches(movie,state))return;
    const bool active=Active(movie,state),modal=active&&Modal(movie,state);
    bool suspended=!active||modal||!InputAllowed(movie,state);
    if(!suspended&&!state.ready){suspended=!Capture(movie,state);state=GetNativeOptionsState();}
    const auto option=Option(state);
    if(!suspended&&!Installed(movie,option))Install(movie,option);
    if(!suspended&&!state.main_menu&&Installed(movie,option)){
        const auto extra=option+"._c2PcCheats";
        if(CampaignMenu(movie,state)){
            if(!Exists(movie,extra))Install(movie,option,true);
        }else if(Exists(movie,extra)){
            movie.Set(extra+"._visible",Value::Bool(false));
            movie.Invoke(extra+".removeMovieClip",{});
        }
    }
    suspended=suspended||!PresentationReady(movie,state);
    native_options::Suspend(state.generation,suspended);SetPcSettingsSuspended(suspended);
    static uint64_t last_generation=0;static bool last_ready=false;
    if(last_generation!=state.generation||last_ready!=!suspended){
        LOGR("native options: presentation generation=%llu main=%u ready=%u",static_cast<unsigned long long>(state.generation),state.main_menu,!suspended);
        last_generation=state.generation;last_ready=!suspended;
    }
    if(!active||modal)return;
    if(!Installed(movie,option))return;
    if(!suspended)Highlight(movie,state);
    const auto conceal=[&](const std::string& path){if(!Exists(movie,path))return;Value visible;
        if(movie.Get(path+"._visible",visible,18)&&visible.type==2&&visible.number&&movie.Set(path+"._visible",Value::Bool(false)))restore.emplace_back(path+"._visible",visible);};
    // The PDA glass, hands and screen noise are outside these child clips.
    for(const char* child:{"m_audio","m_video","m_controls","m_controlschemes","deviceMsgs_MC","mainOptionsMenu_MC","mainOptionsMenuPS3_MC"})conceal(option+'.'+child);
    if(!PcSettingsOpen())return; // Browsing keeps the native Select/Back prompts.
    const std::string prompt=state.main_menu?"_root.c_Prompts":"_root.player.c_Prompts";
    if(Exists(movie,prompt)&&Exists(movie,prompt+".m_RootObject"))
        for(const char* child:{"toolTip","down_right_prompt","down_prompt_mid","up_prompt_mid","down_prompt","up_prompt_left","left_prompt_left","right_prompt","start_m"})conceal(prompt+".m_RootObject."+child);
}
OptionsDrawScope::~OptionsDrawScope(){for(auto it=restore.rbegin();it!=restore.rend();++it)movie.Set(it->first,it->second);}
bool ProcessNativeOptions(gfx::Movie& movie) {
    PollSaveResult();
    if(ContinueSaveHandoff(movie))return true;
    if(ProcessSaveHotkey(movie))return true;
    const auto state=GetNativeOptionsState();if(!Matches(movie,state))return false;
    const bool suspended=!Active(movie,state)||Modal(movie,state)||!InputAllowed(movie,state)||!PresentationReady(movie,state);
    native_options::Suspend(state.generation,suspended);SetPcSettingsSuspended(suspended);
    if(suspended)return false;
    const auto option=Option(state);
    if(!state.ready){if(!Capture(movie,state)){native_options::Suspend(state.generation,true);SetPcSettingsSuspended(true);}return false;}
    if(Focus(movie,option)==3&&SavesEnabled(movie,state)){
        const auto catalog=GetNativeSavesState();
        const bool needs_capture=!catalog.ready&&(catalog.entries.empty()||PcSettingsOpen());
        if(!catalog.pending&&(needs_capture||catalog_history_revision!=GetSaveHistory().revision||catalog_language!=NativeTextLanguage()))
            CaptureSaves(movie,state);
    }
    const auto command=native_options::Take(state.generation);if(command.kind==native_options::CommandKind::None)return false;
    if(command.kind==native_options::CommandKind::DeleteSave){
        std::string error;bool writer_ready=false;
        const bool available=SavesEnabled(movie,state)&&Focus(movie,option)==3&&!save_watch.active&&!load_watch.active&&!NativeArchiveLoadPending()&&!NativeLoadPreparing();
        const bool ready=available&&NativeProfileSaveReady(movie,writer_ready,error)&&writer_ready;
        const bool deleted=ready&&DeleteHistorySave(command.save_key,command.history_revision,error);
        if(!deleted&&error.empty())error="Saving or loading is still active. Wait, then try deleting again.";
        native_options::Complete(command,deleted?NativeOptionsResult::Applied:NativeOptionsResult::Failed,state.values,error);
        if(deleted)CaptureSaves(movie,GetNativeOptionsState());
        return true;
    }
    if(command.kind==native_options::CommandKind::LoadCheckpoint||command.kind==native_options::CommandKind::SaveCurrent){
        std::string record,error;double mission;
        const bool saving=command.kind==native_options::CommandKind::SaveCurrent;
        const bool available=saving?CanSaveNow(movie,state.main_menu):!command.save_key.empty()?
            CanReload(movie,state.main_menu)&&ValidateHistorySave(command.save_key,error):
            Checkpoint(movie,state.main_menu,record,mission,error)&&!record.empty()&&record==command.save_record&&CanReload(movie,state.main_menu);
        if(!SavesEnabled(movie,state)||Focus(movie,option)!=3||!available){
            native_options::Complete(command,NativeOptionsResult::Failed,state.values,saving?
                "The game cannot save during this action. Return to gameplay and try again.":
                error.empty()?"The save changed or is unavailable in this game mode. Reopen Saves and try again.":error);return false;}
        if(!PrepareNativeSaveLoad()){
            native_options::Complete(command,NativeOptionsResult::Failed,state.values,"Finish editing before using this save action, then try again.");return false;}
        if(!saving){
            // Keep Loading visible while the real profile write drains. The
            // original writer and save reader share their native mount name.
            PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
            const bool exiting=CloseNativeOptionsForLoad(movie,state.main_menu,error);
            if(exiting){
                save_handoff={command,movie.Object(),state.main_menu,std::chrono::steady_clock::now()};
            }
            else {
                native_options::Complete(command,NativeOptionsResult::Failed,state.values,error);
                SaveError(error);
            }
            LOGR("native saves: direct load after Options cleanup=%u",exiting);return true;
        }
        save_handoff={command,movie.Object(),state.main_menu};
        const bool exiting=movie.Invoke(option+".HandleKeyDown",{Value::Number(27)});
        if(!exiting){save_handoff={};native_options::Complete(command,NativeOptionsResult::Failed,state.values,"The game could not leave Options. Try loading again.");}
        LOGR("native saves: original Options exit requested=%u for Save now",exiting);return true;
    }
    if(command.kind!=native_options::CommandKind::Apply){native_options::Complete(command,NativeOptionsResult::Failed,state.values,"Use the native Back action to leave Options.");return false;}
    NativeOptionsValues before,observed;std::string failure;
    if(!ReadSettings(movie,option,before,failure)){
        native_options::Complete(command,NativeOptionsResult::Failed,state.values,"Could not read "+failure+". No native values were changed.");
        LOGR("native options: apply unavailable field=%s",failure.c_str());return false;}
    const bool unchanged=SameSettings(before,command.values,failure);
    // A failed text refresh can need recovery even when the database ID is unchanged.
    if(unchanged?ApplyNativeTextLanguage(movie,before.text_language,failure):ApplySettings(movie,option,command.values,observed,failure)){
        native_options::Complete(command,NativeOptionsResult::Applied,unchanged?before:observed);TraceValues("applied",command.request,unchanged?before:observed);
    }else{
        const std::string rejected=failure;std::string rollback_failure;
        const bool restored=ApplySettings(movie,option,before,observed,rollback_failure);
        native_options::Complete(command,restored?NativeOptionsResult::Failed:NativeOptionsResult::RollbackFailed,restored?observed:before,
            restored?"The game rejected "+rejected+". Previous values were restored; try Apply again.":
                "The game could not restore "+rollback_failure+". Choose Retry to restore previous settings.");
        LOGR("native options: apply failed field=%s rollback=%u rollback_field=%s",rejected.c_str(),restored,rollback_failure.c_str());
        if(restored)TraceValues("restored",command.request,observed);
    }
    return false;
}
}
