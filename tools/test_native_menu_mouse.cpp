// Production native menu bridge, exact guest GFx ABI, isolated property/movie host.
// No game process, OS input, display changes, or game files are touched.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <map>
#include <tuple>
#include "xdk/hle.h"
#include "app/app.h"
#include "common/input.h"
#include "common/native_options.h"
#include "common/view_settings.h"
#include "game/forensic_input.h"
#include "game/tool_wheel.h"
#include "game/tool_arrow_pixels.h"

namespace kernel { uint8_t* g_base = nullptr; }
namespace app {
float test_presentation_aspect=16.f/9.f;
float PresentationAspect() { return test_presentation_aspect; }
bool Widescreen() { return true; }
}
namespace logx { void Write(Level, const char*, ...) {} }
namespace {
constexpr uint32_t object = 0x10000, other_object = 0x11000, stack = 0x20000, top = 0x40000, strings = 0x50000;
constexpr uint32_t clip_table=0x14000,clip_strings=0x16000,clip_node=0x17000,clip_character=0x18000,get_environment=0x82FFF000;
constexpr uint32_t sprite_ref_table=0x14400,sprite_retain=0x82FFF100,sprite_release=0x82FFF104;
const std::string wheel_panel="_root.player.c_PlayerToolpanel",wheel_art=wheel_panel+".tools";
const std::array<std::string,3> arrow_arts{{wheel_panel+".__c2ArrowBefore",wheel_panel+".__c2ArrowMove",wheel_panel+".__c2ArrowAfter"}};
const std::array<std::string,3> arrow_masks{{arrow_arts[0]+".__c2ArrowMask",arrow_arts[1]+".__c2ArrowMask",arrow_arts[2]+".__c2ArrowMask"}};
const std::string arrow_base_mask=wheel_panel+".__c2ArrowBaseMask";
const std::array<std::string,5> arrow_effects{{wheel_panel+".__c2ArrowGlowFar",wheel_panel+".__c2ArrowGlowNear",
    wheel_panel+".__c2ArrowDark",wheel_panel+".__c2ArrowMid",wheel_panel+".__c2ArrowLight"}};
const std::array<std::string,5> effect_masks{{arrow_effects[0]+".__c2ArrowMask",arrow_effects[1]+".__c2ArrowMask",
    arrow_effects[2]+".__c2ArrowMask",arrow_effects[3]+".__c2ArrowMask",arrow_effects[4]+".__c2ArrowMask"}};
std::map<uint32_t,unsigned> sprite_refs;
std::map<uint32_t,unsigned> display_depths;
std::string fail_invoke_path;
bool failed_entry_leaves_main=false;
bool fail_mask_link=false;
uint32_t fail_mask_target=0;
uint32_t SpriteFor(const std::string& path) {
    if(path==wheel_panel)return 0x41000;
    if(path==wheel_art)return 0x41200;
    for(unsigned i=0;i<arrow_arts.size();++i) {
        if(path==arrow_arts[i])return 0x41400+0x400*i;
        if(path==arrow_masks[i])return 0x41600+0x400*i;
    }
    if(path==arrow_base_mask)return 0x42000;
    for(unsigned i=0;i<arrow_effects.size();++i) {
        if(path==arrow_effects[i])return 0x42400+0x400*i;
        if(path==effect_masks[i])return 0x42600+0x400*i;
    }
    return clip_character;
}
constexpr const char* unavailable_slide="_root.Menu_main_m.mainMenuDisplay_MC.mainMenuSlideOut_MC";
const std::string unavailable_preview=std::string(unavailable_slide)+".imageSpace_MC";
const std::string unavailable_label=unavailable_preview+".Main_Unavailable_MC";
std::string resolved_clip;
uint32_t resolved_movie=object;
unsigned resolved_values=0,released_values=0;
std::vector<std::string> dead_clips;
double unavailable_text_width=60,unavailable_text_height=30,unavailable_field_width=76,unavailable_field_height=38;
unsigned checks = 0, abi_checks = 0, consumes = 0, gameplay_refreshes = 0;
unsigned desktop_requests = 0, native_key_originals = 0;
unsigned attract_resets = 0;
bool desktop_request_ok = true, attach_ok = true, bad_frontend = false;
bool rex_online=false;
bool skip_intro=false, intro_video=false, guide_open=false;
bool pc_settings_open=false,pc_close_allowed=true,merged_options_ready=false;
bool pc_last_close_hover=false;
bool pc_body_enabled=false;
bool production_options_readiness=false;
int pc_option_focus=-1;
unsigned pc_focus_calls=0,pc_key_calls=0,pc_close_calls=0;
unsigned pc_body_calls=0;
double next_depth = 17;
std::string attached_frame = "exit", fail_set_path;
PPCContext original_key_context{};
bool bad_stack = false, pulse_pending = false, fail_update = false, option_mode_allowed = true;
int apply_failures = 0, setter_failures = 0, create_failures = 0, lobby_failures = 0;
bool disconnect_player = false;
double applied_value = 25;
std::string last_slider;
std::string extras_list_owner;
const std::string extras_bar="_root.Menu_main_m.extrasScrollbar";
condemned2::MenuMouseBatch queued{1,{}};
uint64_t sequence = 0;
std::vector<uint16_t> pulses;
condemned2::ToolWheelPointerState tool_pointer;
bool tool_host_allowed = true, tool_observed_active = false;
uint32_t tool_observed_movie = 0, tool_observed_component = 0;
unsigned tool_observations = 0;
void Check(bool ok, const char* label) {
    ++checks;
    if (!ok) { std::fprintf(stderr,"FAIL %u: %s\n",checks,label); std::exit(1); }
}
void Abi(bool ok,const char* label) {
    ++abi_checks;
    if (!ok) { std::fprintf(stderr,"FAIL ABI %u: %s\n",abi_checks,label); std::exit(1); }
}
}
namespace mem {
bool IsCommitted(uint32_t address) {
    if ((address >= 0x82936000 && address < 0x82937000) || (address >= 0x82934000 && address < 0x82935000)) return !bad_frontend;
    return address >= object && address < 0x60000 && !(bad_stack && address >= stack && address < top);
}
}
namespace condemned2 {
bool RexLivelessOnline() { return rex_online; }
bool RexLivelessInputHeld() { return guide_open; }
bool FullscreenVideoActive() { return intro_video; }
ViewPreferences GetViewPreferences() { ViewPreferences v;v.skip_intro=skip_intro;return v; }
bool observed_player_menu=false;
void ObservePlayerMenu(uint32_t, bool active) { observed_player_menu=active; }
void RefreshGameplayInput() { ++gameplay_refreshes; }
bool RequestDesktopQuit() { ++desktop_requests; return desktop_request_ok; }
MenuMouseBatch ConsumeMenuMouseEvents() {
    Abi(gameplay_refreshes != 0,"native display refreshes gameplay capture state before consuming mouse events");
    ++consumes; MenuMouseBatch batch{queued.generation, std::move(queued.events), queued.activity};
    queued.events.clear(); queued.activity=false; return batch;
}
void PulseMenuButton(uint16_t button) { pulses.push_back(button); pulse_pending = true; }
bool MenuButtonPending() { return pulse_pending; }
void ObserveToolWheel(uint32_t movie,uint32_t component,bool active) {
    ++tool_observations;tool_observed_movie=movie;tool_observed_component=component;tool_observed_active=active;
    tool_pointer.active=active&&tool_host_allowed;
}
ToolWheelPointerState GetToolWheelPointer() { return tool_pointer; }
}
#include "../src/game/menu_mouse_hooks.cpp"
namespace condemned2::tool_wheel { bool Tint(gfx::Movie&,const std::string&,double,int,bool); }
namespace condemned2 {
bool ProductionNativeMergedOptionsReady(gfx::Movie&);
bool OpenPcSettings(int,bool) { return false; }
bool PreviewPcSettings(int,bool) { return false; }
bool ActivatePcSettings(bool) { return false; }
bool PrepareNativeSaveLoad() { return false; }
void SetPcSettingsSuspended(bool) {}
bool PcSettingsOpen() { return pc_settings_open; }
bool ActivatePcSettingsAt(float x,float y) { ++pc_body_calls;if(!pc_body_enabled||x<170||x>=830||y<200||y>=580)return false;pc_settings_open=true;return true; }
bool ClosePcSettingsForNativeMenu(bool hovering) { ++pc_close_calls;pc_last_close_hover=hovering;if(!pc_close_allowed)return false;pc_settings_open=false;return true; }
bool NativeMergedOptionsReady(gfx::Movie& movie) { return production_options_readiness?ProductionNativeMergedOptionsReady(movie):merged_options_ready; }
int NativePcOptionsFocus(gfx::Movie&) { return pc_option_focus; }
bool FocusNativePcOption(gfx::Movie&,int index) { ++pc_focus_calls;pc_option_focus=index;return true; }
void ClearNativePcOptionsFocus(gfx::Movie&) { pc_option_focus=-1; }
bool HandleNativeOptionsKey(gfx::Movie&,uint32_t key) { if(key!=13||pc_option_focus<0)return false;++pc_key_calls;pc_settings_open=true;return true; }
}
PPC_FUNC(__imp__sub_8221A630) { ++native_key_originals; original_key_context=ctx; ctx.r[3]=0xA630; }
#include "../src/game/quit_hooks.cpp"
using condemned2::gfx::Value;
using condemned2::gfx::Movie;
using condemned2::MenuMouseKind;
namespace {
using Properties = std::map<std::string,Value>;
std::map<uint32_t,Properties> properties;
std::map<uint32_t,int> active_context;
struct Rect { double left,top,right,bottom; };
std::map<std::pair<uint32_t,std::string>,Rect> bounds;
std::map<std::tuple<uint32_t,std::string,int>,std::string> depths;
struct Invocation { uint32_t movie; std::string path; std::vector<Value> args; };
std::vector<Invocation> invocations;
std::vector<std::pair<std::string,Value>> assignments;
std::vector<std::string> forbidden_queries;
std::string ReadString(uint32_t address) { return static_cast<const char*>(kernel::HostPtr(address)); }
Value Decode(uint32_t address) {
    Value value; value.type = kernel::R32(address);
    if (value.type==2) value.number = kernel::R8(address+8)!=0;
    if (value.type==3) value.number = std::bit_cast<double>(kernel::R64(address+8));
    if (value.type==4) value.text = ReadString(kernel::R32(address+8));
    return value;
}
void Encode(uint32_t address,const Value& value) {
    kernel::W32(address,value.type); kernel::W64(address+8,0);
    if (value.type==2) kernel::W8(address+8,value.number!=0);
    if (value.type==3) kernel::W64(address+8,std::bit_cast<uint64_t>(value.number));
    if (value.type==4) { std::memcpy(kernel::HostPtr(strings),value.text.c_str(),value.text.size()+1); kernel::W32(address+8,strings); }
}
void Clip(const std::string& path,const std::string& parent="_root",uint32_t movie=object) {
    auto& p=properties[movie];
    p[path+"._visible"]=Value::Bool(true); p[path+"._alpha"]=Value::Number(100);
    if (path!="_root") p[path+"._parent"]=Value::String(parent);
    p[path+"._x"]=p[path+"._y"]=p[path+"._rotation"]=Value::Number(0);
    p[path+"._xscale"]=p[path+"._yscale"]=Value::Number(100);
}
void Box(const std::string& path,Rect rect,const std::string& parent="_root",uint32_t movie=object) {
    Clip(path,parent,movie); bounds[{movie,path}]=rect;
}
void Reset(bool main=true,bool player=false) {
    rex_online=false;
    skip_intro=intro_video=guide_open=false;
    properties.clear(); bounds.clear(); depths.clear(); invocations.clear(); assignments.clear(); pulses.clear();forbidden_queries.clear();
    active_context={{object,2},{other_object,2}};
    bad_stack=pulse_pending=fail_update=false; option_mode_allowed=true; consumes=gameplay_refreshes=attract_resets=0;
    queued.events.clear(); queued.activity=false; ++queued.generation;
    apply_failures=setter_failures=create_failures=lobby_failures=0;disconnect_player=false;applied_value=25;last_slider.clear();extras_list_owner.clear();
    desktop_requests=native_key_originals=0;desktop_request_ok=attach_ok=true;bad_frontend=false;
    pc_settings_open=merged_options_ready=false;pc_close_allowed=true;pc_option_focus=-1;pc_focus_calls=pc_key_calls=pc_close_calls=0;
    pc_last_close_hover=false;
    pc_body_enabled=false;pc_body_calls=0;
    production_options_readiness=false;
    tool_pointer={};tool_host_allowed=true;tool_observed_active=false;tool_observed_movie=tool_observed_component=tool_observations=0;
    sprite_refs.clear();display_depths.clear();fail_invoke_path.clear();failed_entry_leaves_main=false;fail_mask_link=false;fail_mask_target=0;
    for(uint32_t sprite=0x41000;sprite<=0x43600;sprite+=0x200) {
        std::memset(kernel::HostPtr(sprite),0,512);
        kernel::W32(sprite,clip_table);kernel::W32(sprite+8,sprite_ref_table);
    }
    kernel::W32(sprite_ref_table,sprite_retain);kernel::W32(sprite_ref_table+4,sprite_release);
    kernel::W32(clip_table+20,0x8227F1D8);
    condemned2::native_options::End(condemned2::native_options::Movie());
    next_depth=17;attached_frame="exit";fail_set_path.clear();
    resolved_clip.clear();resolved_movie=object;resolved_values=released_values=0;dead_clips.clear();
    unavailable_text_width=60;unavailable_text_height=30;unavailable_field_width=76;unavailable_field_height=38;
    condemned2::mouse_menu::state={};
    kernel::W8(0x829361D8,0);
    kernel::W8(0x829361E8,0);
    kernel::W32(0x82936328,1);kernel::W8(0x829363E4,0);
    kernel::W32(0x829363CC,0);
    kernel::W32(0x829343AC,0);
    kernel::W32(clip_table+64,get_environment);kernel::W32(clip_node,3);
    for(auto id:{object,other_object}) {
        const uint32_t offset=id==object?0:0x100;
        kernel::W32(id,0x8200B5A0);kernel::W32(id+4,0x12000+offset);
        kernel::W32(0x12000+offset+36,0x13000+offset);kernel::W32(0x13000+offset,clip_table);
        kernel::W32(0x15000+offset+132,clip_strings);Clip("_root","",id);
    }
    if (main) properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(129);
    if (player) {
        Clip("_root.player");properties[object]["_root.player.MenuIndex"]=Value::Number(0);
        Clip("_root.player.c_PlayerMenus");
        Clip("_root.player.c_PlayerMenus.Menus_m","_root.player.c_PlayerMenus");
        Clip("_root.player.c_PlayerMenus.Menus_m.lobbyMenu_m","_root.player.c_PlayerMenus.Menus_m");
        properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(2);
    }
}
void Menu(const std::string& owner,const std::string& clip,const std::vector<std::pair<std::string,std::string>>& rows) {
    if(owner=="_root.g_SingleMenu") { active_context[object]=25;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(145); }
    if(owner=="_root.g_ExtrasScreen") { active_context[object]=12;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(140); }
    Clip(clip); auto& p=properties[object];
    p[owner+".m_FrameLabels.length"]=Value::Number(rows.size());
    p[owner+".m_nFocusIndex"]=Value::Number(0); p[owner+".m_bChangedFramesLastTick"]=Value::Bool(false);
    for(size_t i=0;i<rows.size();++i) {
        p[owner+".m_FrameLabels."+std::to_string(i)]=Value::String(rows[i].first);
        Box(clip+"."+rows[i].second,{100,100.+100*i,400,150.+100*i},clip);
    }
}
std::string ExtrasScrollFixture(bool unlock=false,int count=41,int selected=0) {
    Reset();auto& p=properties[object];
    extras_list_owner=unlock?"_root.g_UnlockablesMenu":"_root.g_AchievementsMenu";
    const auto& owner=extras_list_owner;
    active_context[object]=unlock?30:29;Clip("_root.Menu_main_m");
    p["_root.Menu_main_m._currentframe"]=Value::Number(unlock?150:149);
    p[owner]=Value::String(owner);p[owner+".scrollbar_MC"]=Value::String(extras_bar);
    Clip(extras_bar,"_root.Menu_main_m");p[extras_bar]=Value::String(extras_bar);
    p[extras_bar+"._x"]=Value::Number(unlock?193.85:87.8);p[extras_bar+"._y"]=Value::Number(unlock?433.5:452.4);
    p[owner+".m_nMaxIndex"]=Value::Number(count);p[owner+".m_nIndex"]=p[owner+".mock_index"]=Value::Number(selected);
    p[owner+".m_nFirstDisplayed"]=Value::Number(std::max(0,selected-14));
    p[owner+".m_Fields.m_CurNumVisible"]=Value::Number(std::min(count,15));
    p[owner+".ScrollTrackTop_Num"]=Value::Number(-82.4);
    p[owner+".scrollSpeed_Num"]=Value::Number((196.5498046875-27)/std::max(1,count));
    for(const auto& name:{"scrollableTrack_MC","scrollThumb_MC","scrollUpArrow_MC","scrollDownArrow_MC"})Clip(extras_bar+"."+name,extras_bar);
    p[extras_bar+".scrollableTrack_MC._x"]=Value::Number(6.3);p[extras_bar+".scrollableTrack_MC._y"]=Value::Number(-98.4);
    p[extras_bar+".scrollThumb_MC._y"]=Value::Number(-82.4+selected*p[owner+".scrollSpeed_Num"].number);
    p[extras_bar+".scrollUpArrow_MC._x"]=Value::Number(32);p[extras_bar+".scrollUpArrow_MC._y"]=Value::Number(-107.7);
    p[extras_bar+".scrollUpArrow_MC._xscale"]=p[extras_bar+".scrollUpArrow_MC._yscale"]=Value::Number(-100);
    p[extras_bar+".scrollDownArrow_MC._y"]=Value::Number(107.3);
    return owner;
}
void Main() {
    Menu("_root.g_MainMenu","_root.g_MainMenu.m_mcMenu",{{"singleplayer","Main_SinglePlayer_MC"},{"options","Main_Options_MC"}});
    unsigned row=0;
    for (const char* item : {"Main_SinglePlayer_MC","Main_Options_MC"}) {
        const std::string outer=std::string("_root.g_MainMenu.m_mcMenu.")+item,base=outer+".baseText_MC";
        Clip(base,outer);Box(base+".label_Txt",bounds.at({object,outer}),base);
        properties[object][base+"._currentframe"]=Value::Number(1);
        properties[object][base+".label_Txt._x"]=Value::Number(100);properties[object][base+".label_Txt._y"]=Value::Number(100+100*row++);
    }
}
void AuthoredMain() {
    // Exact supplied main.gfx 0x4154B/0x40D79 and MenuItems.gfx sprite18.
    // All outer art deliberately overlaps; only the transformed leaf text is clickable.
    const std::string shell="_root.Menu_main_m",menu="_root.g_MainMenu.m_mcMenu";
    Clip(shell);properties[object][shell+"._x"]=Value::Number(32.15);properties[object][shell+"._y"]=Value::Number(31.65);
    Clip(menu,shell);properties[object][menu+"._x"]=Value::Number(88.05);properties[object][menu+"._y"]=Value::Number(81.35);
    properties[object][menu+"._xscale"]=Value::Number(100.0274658203125);properties[object][menu+"._yscale"]=Value::Number(100.02593994140625);
    const std::pair<const char*,const char*> rows[]={{"singleplayer","Main_SinglePlayer_MC"},{"multiplayer","Main_MultiPlayer_MC"},
        {"instantaction","Main_InstantAction_MC"},{"fightclub","Main_FightClub_MC"},{"options","Main_Options_MC"},
        {"extras","Main_Extras_MC"},{"customlevel","Main_CustomLevel_MC"}};
    properties[object]["_root.g_MainMenu.m_FrameLabels.length"]=Value::Number(std::size(rows));
    properties[object]["_root.g_MainMenu.m_nFocusIndex"]=Value::Number(0);properties[object]["_root.g_MainMenu.m_bChangedFramesLastTick"]=Value::Bool(false);
    for(size_t i=0;i<std::size(rows);++i) {
        properties[object]["_root.g_MainMenu.m_FrameLabels."+std::to_string(i)]=Value::String(rows[i].first);
        const std::string outer=menu+"."+rows[i].second,base=outer+".baseText_MC",leaf=base+".label_Txt";
        Box(outer,{0,0,1280,720},menu);properties[object][outer+"._x"]=Value::Number(130.05);properties[object][outer+"._y"]=Value::Number(19.75+59.4*i);
        Clip(base,outer);properties[object][base+"._currentframe"]=Value::Number(1);
        Clip(leaf,base);properties[object][leaf+"._x"]=Value::Number(-124.45);properties[object][leaf+"._y"]=Value::Number(-14.75);
    }
}
void OptionsFixture(bool player=false) {
    if(player) properties[object]["_root.player.MenuIndex"]=Value::Number(1);
    else { active_context[object]=6;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(136); }
    const std::string option=player?"_root.player.c_Options":"_root.c_options",tabs=option+".mainMenu_MC";
    const std::string screen=player?"_root.player.optionsScreen_MC":"_root.Menu_main_m.mainOptionsScreen_MC";
    Clip(screen);properties[object][screen]=Value::String(screen);
    properties[object][screen+"._currentframe"]=Value::Number(30);
    Clip(option);properties[object][option]=Value::String(option);
    Menu(option+".g_Menu",tabs,{{"audio_menu","audio"},{"video_menu","video"}});
    for(int i=0;i<2;++i) {
        const auto path=tabs+(i?".video":".audio");
        Box(path,{100.+250*i,50,300.+250*i,90},tabs);
        depths[{object,tabs,33+i-16384}]=path;
    }
    properties[object][option+".generalFocus"]=Value::Number(0);
    properties[object][option+".MAIN_MENU"]=Value::Number(0);
    properties[object][option+".SETTINGS_MENUS"]=Value::Number(1);
    Menu(option+".g_AudioOptions",option+".m_audio",{{"soundfx","sfxRArrow_MC"},{"music","musicRArrow_MC"}});
    Box(option+".m_audio.sfxRArrow_MC",{500,200,600,250},option+".m_audio");
    Box(option+".m_audio.musicRArrow_MC",{500,300,600,350},option+".m_audio");
}
condemned2::mouse_menu::Target SliderFixture() {
    OptionsFixture();
    condemned2::mouse_menu::Target target;
    target.owner="_root.c_options.g_AudioOptions";target.slider_object=target.owner+".m_SoundFXVol";
    const std::string parent="_root.c_options.m_audio",bar=target.slider_object+".m_mcBar";
    Clip(bar,parent);
    properties[object][target.slider_object+".m_nBarX"]=Value::Number(104.15);
    properties[object][target.slider_object+".m_nBarY"]=Value::Number(201.8);
    properties[object][target.slider_object+".m_nBarWidth"]=Value::Number(726.85);
    properties[object][target.slider_object+".m_nBarHeight"]=Value::Number(39.2);
    properties[object][target.slider_object+".m_nMin"]=Value::Number(0);
    properties[object][target.slider_object+".m_nMax"]=Value::Number(100);
    properties[object][target.slider_object+".m_nValue"]=Value::Number(25);
    return target;
}
std::string FirstGammaFixture() {
    active_context[object]=35;properties[object].erase("_root.Menu_main_m._currentframe");
    const std::string option="_root.c_options_firstGamma",owner=option+".g_VideoOptions",menu=option+".m_video",slider=owner+".m_Gamma";
    const std::string holder="_root.firstGammaHolder_MC",screen=holder+".c_options_mc";
    Clip(holder);properties[object][holder]=Value::String(holder);Clip(screen,holder);properties[object][screen]=Value::String(screen);
    Clip(option,screen);properties[object][option]=Value::String(option);
    properties[object][option+".m_bFirstGammaMenu"]=Value::Bool(true);
    properties[object][option+".generalFocus"]=properties[object][option+".SETTINGS_MENUS"]=Value::Number(1);
    Clip(option+".mainMenu_MC",option);properties[object][option+".mainMenu_MC._visible"]=Value::Bool(false);
    Clip(menu,option);properties[object][owner]=Value::String(owner);
    properties[object][owner+".m_FrameLabels.length"]=Value::Number(2);
    properties[object][owner+".m_FrameLabels.0"]=Value::String("Base");
    properties[object][owner+".m_FrameLabels.1"]=Value::String("firstGamma");
    properties[object][owner+".m_nFocusIndex"]=Value::Number(1);
    Box(menu+".arrow_l",{40,200,90,240},menu);Box(menu+".arrow_r",{850,200,900,240},menu);
    Clip(slider+".m_mcBar",menu);
    properties[object][slider+".m_nBarX"]=Value::Number(104.15);properties[object][slider+".m_nBarY"]=Value::Number(201.8);
    properties[object][slider+".m_nBarWidth"]=Value::Number(726.85);properties[object][slider+".m_nBarHeight"]=Value::Number(39.2);
    properties[object][slider+".m_nMin"]=Value::Number(0);properties[object][slider+".m_nMax"]=Value::Number(100);
    properties[object][slider+".m_nValue"]=Value::Number(25);
    return slider;
}
const std::string pause_scroll_owner="_root.player.g_PauseMenu",pause_scroll_menu=pause_scroll_owner+".m_mcMenu";
std::string PauseScrollFixture(int frame=3,double segments=10.25) {
    Reset(false,true);
    auto& p=properties[object];
    p[pause_scroll_owner]=Value::String(pause_scroll_owner);
    Clip(pause_scroll_menu,"_root.player.c_PlayerMenus.Menus_m");p[pause_scroll_menu]=Value::String(pause_scroll_menu);
    p[pause_scroll_menu+"._currentframe"]=Value::Number(frame);
    const std::array<const char*,9> labels{{"combos","advanced","resume","checkpoint","restart","options","quit","forensics","upgrades"}};
    p[pause_scroll_owner+".m_FrameLabels.length"]=Value::Number(labels.size());
    for(unsigned i=0;i<labels.size();++i)p[pause_scroll_owner+".m_FrameLabels."+std::to_string(i)]=Value::String(labels[i]);
    p[pause_scroll_owner+".m_nFocusIndex"]=Value::Number(frame==3?0:frame==4?1:frame==11?7:frame==12?8:2);
    p[pause_scroll_owner+".m_bChangedFramesLastTick"]=Value::Bool(false);
    p[pause_scroll_owner+".currentScrollPos"]=Value::Number(0);p[pause_scroll_owner+".numScrollSegments"]=Value::Number(segments);
    p[pause_scroll_owner+".scrollMin"]=Value::Number(176.4);p[pause_scroll_owner+".scrollMax"]=Value::Number(520.4);
    p[pause_scroll_owner+".scrollBarShiftPerScroll"]=Value::Number(343.6/segments);
    p[pause_scroll_owner+".tipScrollIncrement"]=Value::Number(45);
    const std::string content=pause_scroll_menu+(frame==3?".comboText":frame==4?".advancedText":frame==11?".forensicTips":".upgradeTips");
    Clip(content,pause_scroll_menu);p[content+"._y"]=Value::Number(100);
    Clip(pause_scroll_menu+".scroller",pause_scroll_menu);
    p[pause_scroll_menu+".scroller._x"]=Value::Number(118.8);p[pause_scroll_menu+".scroller._y"]=Value::Number(176.4);
    p[pause_scroll_menu+".scroller._height"]=Value::Number(32);
    return content;
}
void Event(MenuMouseKind kind,int x=150,int y=120,int wheel=0) {
    queued.events.push_back({kind,x,y,1280,720,wheel,++sequence,queued.generation});
    if(x>=0&&x<1280&&y>=0&&y<720)queued.activity=true;
}
void Run(uint32_t id=object) {
    PPCContext context{}; context.r[1]=top; context.r[3]=id;
    const PPCContext before=context; Movie movie(context,id); condemned2::ProcessMenuMouse(movie);
    Check(std::memcmp(&before,&context,sizeof(context))==0,"native bridge preserves original guest context");
}
void Click(int x=150,int y=120) { Event(MenuMouseKind::LeftDown,x,y); Event(MenuMouseKind::LeftUp,x,y); Run(); }
unsigned Calls(const std::string& suffix) {
    return unsigned(std::count_if(invocations.begin(),invocations.end(),[&](const auto& call){return call.path.ends_with(suffix);}));
}
}
namespace kernel {
uint64_t CallGuest(PPCContext& context,uint32_t function,const uint32_t* args,size_t count) {
    Abi(context.r[1]==top-0x4000,"GFx query uses bounded private guest stack");
    if(function==0x8234DF48) {
        Abi(count==1&&args[0]==0x82935E68,"attract timer uses the exact native frontend receiver");
        ++attract_resets;return 0;
    }
    if(function==sprite_retain||function==sprite_release) {
        Abi(count==1&&args[0]>=0x41000&&args[0]<=0x43600&&(args[0]&511)==0,"native arrow retains only resolved live sprites");
        if(function==sprite_retain)++sprite_refs[args[0]];
        else {Abi(sprite_refs[args[0]]>0,"native sprite release balances retention");--sprite_refs[args[0]];}
        return 0;
    }
    if(function==0x82287AE0) {
        Abi(count==1,"native sprite type check uses its AS object");return args[0]-100;
    }
    if(function==0x8227F1D8) {
        Abi(count==2&&args[1]==0&&std::any_of(arrow_effects.begin(),arrow_effects.end(),[&](const auto& p){return args[0]==SpriteFor(p);}),
            "Color.setTransform invalidates only the retained private source effect");
        Abi(sprite_refs[args[0]]>0,"color application retains its native sprite");return 0;
    }
    if(function==0x8229F340) {
        Abi(count==1&&args[0]>=0x41000+152&&args[0]<=0x43400+152&&((args[0]-152)&511)==0,"native arrow depth comes from its owning display list");
        return uint32_t(next_depth+display_depths[args[0]-152]+16383);
    }
    if(function==0x822513C0) {
        bool owned=count==2&&args[0]==SpriteFor(wheel_art)&&(!args[1]||args[1]==SpriteFor(arrow_base_mask));
        for(unsigned i=0;i<arrow_arts.size();++i)
            owned=owned||(count==2&&args[0]==SpriteFor(arrow_arts[i])&&(!args[1]||args[1]==SpriteFor(arrow_masks[i])));
        for(unsigned i=0;i<arrow_effects.size();++i)
            owned=owned||(count==2&&args[0]==SpriteFor(arrow_effects[i])&&(!args[1]||args[1]==SpriteFor(effect_masks[i])));
        Abi(owned,"native mask links only exact original-cutout or private strip pair");
        Abi(sprite_refs[args[0]]>0&&(!args[1]||sprite_refs[args[1]]>0),"mask link retains both sprites across native call");
        if(!fail_mask_link&&(!fail_mask_target||fail_mask_target!=args[0])) {
            const uint32_t prior=R32(args[0]+420);
            if(prior)W8(prior+424,R8(prior+424)&~64);
            W32(args[0]+420,args[1]);
            if(args[1])W8(args[1]+424,R8(args[1]+424)|64);
        }
        return 0;
    }
    if(function==get_environment) {
        Abi(count==1&&(args[0]==0x13000||args[0]==0x13100),"live clip lookup uses owning native root environment");
        resolved_movie=args[0]==0x13000?object:other_object;return args[0]+0x2000;
    }
    if(function==0x822775E8) {
        Abi(count==2&&args[0]==clip_strings+532,"live clip name uses native string manager ABI");
        resolved_clip=ReadString(args[1]);return clip_node;
    }
    if(function==0x8225E9B0) {
        Abi(count==7&&args[0]==(resolved_movie==object?0x15000u:0x15100u)&&R32(args[1])==clip_node&&
            args[3]==0&&args[4]==0&&args[5]==0&&args[6]==0,"live clip resolver retains exact native environment and handle ABI");
        Abi(R32(clip_node)==4&&R64(args[2])==0&&R64(args[2]+8)==0,"live clip lookup starts empty with one retained string reference");
        if(!properties[resolved_movie].contains(resolved_clip+"._visible"))return 0;
        W8(args[2],6);W32(args[2]+4,SpriteFor(resolved_clip));++resolved_values;return 1;
    }
    if(function==0x8227B4F0) {
        Abi(count==2&&R8(args[0])==6&&R32(args[0]+4)==SpriteFor(resolved_clip)&&args[1]==(resolved_movie==object?0x15000u:0x15100u),
            "native character resolves retained internal MovieClip before public property access");
        return std::find(dead_clips.begin(),dead_clips.end(),resolved_clip)==dead_clips.end()?SpriteFor(resolved_clip):0;
    }
    if(function==0x8227BF48) { Abi(count==1&&R8(args[0])==6,"internal MovieClip value reference is released");++released_values;return 0; }
    if(function==0x82323AB8) {
        const auto token=ReadString(args[0]);
        Abi(count==1 && token=="#ScreenMulti_FiltersTab","Quit caption must not send its GFx token to native database lookup");
        const char* localized="Filters";
        std::memcpy(HostPtr(strings),localized,std::strlen(localized)+1);return strings;
    }
    Abi(count>=3 && (args[0]==object || args[0]==other_object),"GFx call targets owning movie");
    const auto id=args[0]; const std::string path=ReadString(args[1]);
    Abi(path.find("@depth")==std::string::npos,"synthetic authored-depth identity must never be queried in native GFx");
    for(const auto& prefix:forbidden_queries) Abi(!path.starts_with(prefix),"inactive or destroyed native owner must never be queried");
    for(const auto& prefix:dead_clips) {
        if(path.starts_with(prefix+"."))std::fprintf(stderr,"Removed clip query: %s under %s\n",path.c_str(),prefix.c_str());
        Abi(!path.starts_with(prefix+"."),"removed retained clip is never accessed through public GFx properties");
    }
    if(function==0x8221A2A0) {
        Abi(count==3,"GetVariable exact argument count");
        const auto it=properties[id].find(path); if(it==properties[id].end()) return 0;
        const uint32_t conversion=R32(args[2]);
        if(conversion && conversion!=it->second.type+16) return 0;
        Encode(args[2],it->second);
    } else if(function==0x8221A288) {
        Abi(count==3,"SetVariable exact argument count");
        if(path==fail_set_path) { fail_set_path.clear();return 0; }
        properties[id][path]=Decode(args[2]);assignments.emplace_back(path,properties[id][path]);
    } else if(function==0x8221A8E0) {
        Abi(count==5,"Invoke exact result, arguments, and count ABI");
        std::vector<Value> values; for(unsigned i=0;i<args[4];++i) values.push_back(Decode(args[3]+i*16));
        invocations.push_back({id,path,values});
        if(path==fail_invoke_path) {
            fail_invoke_path.clear();
            if(failed_entry_leaves_main&&path=="_root.StartMultiplayerMenu"){
                active_context[id]=5;properties[id]["_root.Menu_main_m._currentframe"]=Value::Number(131);
                forbidden_queries.push_back("_root.g_MainMenu");
            }
            return 0;
        }
        if(path=="_root.GetCurrentMenu") {
            Abi(values.empty(),"native active menu query takes no arguments");if(active_context[id]<0)return 0;Encode(args[2],Value::Number(active_context[id]));
        } else if(path=="_root.StartMultiplayerMenu") {
            Abi(values.size()==1&&values[0].type==2&&values[0].number,
                "offline menu entry preserves the native animated multiplayer database and menu-stack lifecycle");
        } else if(path=="_root.objAudioManager.playInputSelectSnd"||path=="_root.objAudioManager.stopMainMenuBGAudio"||
                  path=="_root.objAudioManager.startMainMenuBGAudio") {
            Abi(values.empty(),"native menu audio selection and recovery retain exact zero-argument contract");
        } else if(path.ends_with(".getNextHighestDepth")) {
            Abi(values.empty(),"native row allocation queries next free depth without arguments");Encode(args[2],Value::Number(next_depth));
        } else if(path==wheel_art+".duplicateMovieClip") {
            Abi(values.size()==2&&values[0].type==4&&values[1].type==3&&values[1].number==next_depth+display_depths[SpriteFor(wheel_panel)],
                "arrow replacement clones original native art at a distinct free sibling depth");
            const std::string target=wheel_panel+'.'+values[0].text;
            Abi(std::find(arrow_arts.begin(),arrow_arts.end(),target)!=arrow_arts.end()||std::find(arrow_effects.begin(),arrow_effects.end(),target)!=arrow_effects.end(),
                "only three native strips and five source-pixel effects are cloned");
            Abi(!R32(SpriteFor(wheel_art)+420),"source has no cutout mask while native art is cloned");
            if(!attach_ok)return 0;
            ++display_depths[SpriteFor(wheel_panel)];Clip(target,wheel_panel,id);
            for(unsigned word=44;word<100;word+=4)W32(SpriteFor(target)+word,R32(SpriteFor(wheel_art)+word));
            Encode(args[2],Value::String(target));
        } else if(path.ends_with(".createEmptyMovieClip")&&path.starts_with(wheel_panel)) {
            const auto parent=path.substr(0,path.size()-21);
            Abi(values.size()==2&&values[0].type==4&&values[1].type==3&&values[1].number==next_depth+display_depths[SpriteFor(parent)],
                "arrow mask uses its exact parent's next free depth");
            const auto target=parent+'.'+values[0].text;
            Abi(target==arrow_base_mask||std::find(arrow_masks.begin(),arrow_masks.end(),target)!=arrow_masks.end()||
                std::find(effect_masks.begin(),effect_masks.end(),target)!=effect_masks.end(),
                "only original cutout and matching child masks are drawn; visible effects are native bitmaps");
            ++display_depths[SpriteFor(parent)];Clip(target,parent,id);W32(SpriteFor(target)+416,0x123400);Encode(args[2],Value::String(target));
        } else if((path.ends_with(".clear")||path.ends_with(".endFill"))&&path.starts_with(wheel_panel)) {
            Abi(values.empty(),"mask clear/endFill takes no arguments");
        } else if(path.ends_with(".beginFill")&&path.starts_with(wheel_panel)) {
            Abi(values.size()==2&&values[0].type==3&&values[1].type==3&&
                values[0].number==0xFFFFFF&&values[1].number==100,
                "all drawn geometry is opaque stencil coverage, never visible colored arrow artwork");
        } else if((path.ends_with(".moveTo")||path.ends_with(".lineTo"))&&path.starts_with(wheel_panel)) {
            Abi(values.size()==2&&values[0].type==3&&values[1].type==3&&std::isfinite(values[0].number)&&std::isfinite(values[1].number)&&
                values[0].number>=-160&&values[0].number<=832&&values[1].number>=-16&&values[1].number<=544,"mask geometry stays inside padded complete native tools bounds");
        } else if(path.ends_with(".attachMovie")) {
            const bool preview=path==unavailable_preview+".attachMovie";
            Abi(values.size()==3 && values[0].type==4 && values[0].text=="menuItem_MC" && values[1].type==4 && values[1].text==(preview?"Main_Unavailable_MC":"Main_Exit_MC") &&
                values[2].type==3 && values[2].number==next_depth,"owned row attaches exact original menu export at native free depth");
            if(!attach_ok) return 0;
            const std::string row=preview?unavailable_label:"_root.Menu_main_m.StartMenuText.Main_Exit_MC";
            Clip(row,preview?unavailable_preview:"_root.Menu_main_m.StartMenuText",id);properties[id][row+".m_sFrameName"]=Value::String(attached_frame);
            if(preview) {
                properties[id][row+".onEnterFrame"]=Value::String("native inherited animation");
                properties[id][row+".baseText_MC.label_Txt.textWidth"]=Value::Number(unavailable_text_width);
                properties[id][row+".baseText_MC.label_Txt.textHeight"]=Value::Number(unavailable_text_height);
                properties[id][row+".baseText_MC.label_Txt._width"]=Value::Number(unavailable_field_width);
                properties[id][row+".baseText_MC.label_Txt._height"]=Value::Number(unavailable_field_height);
            }
            Encode(args[2],Value::String(row));
        } else if(path.ends_with(".removeMovieClip")) {
            Abi(values.empty(),"failed native row removal takes no arguments");
            const auto row=path.substr(0,path.size()-16);
            if(row.starts_with(wheel_panel+".__c2")) {
                Abi(!R32(SpriteFor(row)+420),"owned art detaches its native mask before removal");
                if(row==arrow_base_mask)Abi(R32(SpriteFor(wheel_art)+420)!=SpriteFor(row),"source cutout mask is never removed while linked to original art");
            }
            for(auto it=properties[id].begin();it!=properties[id].end();) {
                if(it->first.starts_with(row+".")) it=properties[id].erase(it);else ++it;
            }
        } else if(path=="_root.c_Prompts.displayToolTip") {
            Abi(values.size()==2 && values[0].type==2 && values[0].number && values[1].type==4 && values[1].text=="Quit to the desktop",
                "Exit tooltip removes redundant qualifier and preserves exact argument order");
            properties[id]["_root.c_Prompts.m_RootObject.toolTip._visible"]=values[0];
            properties[id]["_root.c_Prompts.m_RootObject.toolTip.txt.text"]=values[1];
        } else if(path.ends_with(".hitTest")) {
            Abi(values.size()==3 && values[0].type==3 && values[1].type==3 && values[2].type==2 && !values[2].number,
                  "hitTest receives stage coordinates and shapeFlag false");
            const auto hit_path=path.substr(0,path.size()-8);
            if(!extras_list_owner.empty()&&hit_path.starts_with(extras_bar+".")) {
                const bool track=hit_path.ends_with("scrollableTrack_MC");
                const double width=track?18.146575927734375:32,lo=track?0:-16,hi=track?196.5498046875:16;
                std::array<condemned2::mouse_menu::Point,4> corners{{{0,lo},{width,lo},{width,hi},{0,hi}}};
                auto node=hit_path;const auto& p=properties[id];
                for(unsigned depth=0;depth<20;++depth) {
                    const double angle=p.at(node+"._rotation").number*3.14159265358979323846/180;
                    for(auto& c:corners) {
                        const double x=c.x*p.at(node+"._xscale").number/100,y=c.y*p.at(node+"._yscale").number/100;
                        c={p.at(node+"._x").number+x*std::cos(angle)-y*std::sin(angle),p.at(node+"._y").number+x*std::sin(angle)+y*std::cos(angle)};
                    }
                    if(node=="_root")break;node=p.at(node+"._parent").text;
                }
                double left=corners[0].x,right=left,top=corners[0].y,bottom=top;
                for(const auto& c:corners){left=std::min(left,c.x);right=std::max(right,c.x);top=std::min(top,c.y);bottom=std::max(bottom,c.y);}
                Encode(args[2],Value::Bool(values[0].number>=left&&values[0].number<right&&values[1].number>=top&&values[1].number<bottom));return 1;
            }
            const auto it=bounds.find({id,hit_path});
            if(it==bounds.end()) return 0;
            const auto& r=it->second; const auto x=values[0].number,y=values[1].number;
            Encode(args[2],Value::Bool(x>=r.left && x<r.right && y>=r.top && y<r.bottom));
        } else if(path.ends_with(".getInstanceAtDepth")) {
            Abi(values.size()==1 && values[0].type==3,"instance lookup uses native authored depth argument");
            const auto it=depths.find({id,path.substr(0,path.size()-19),int(values[0].number)});
            if(it==depths.end()) return 0; Encode(args[2],Value::String(it->second));
        } else if(path.ends_with(".EnablePlayerList")) {
            Abi(values.size()==1 && values[0].type==3,"lobby enters player list with exact combined numeric index");
            const auto owner=path.substr(0,path.size()-17);properties[id][owner+".m_LobbyState"]=Value::Number(1);
            properties[id][owner+".m_nFocusIndex"]=values[0];
        } else if(path.ends_with(".EnableSelectionList")) {
            Abi(values.empty(),"lobby ordinary list return takes no arguments");
            const auto owner=path.substr(0,path.size()-20);properties[id][owner+".m_LobbyState"]=Value::Number(0);
            properties[id][owner+".m_nFocusIndex"]=Value::Number(0);
        } else if(path.ends_with(".UpdateCursor")) {
            Abi(values.empty(),"lobby player cursor refresh takes no arguments");
            if(disconnect_player) properties[id][path.substr(0,path.size()-13)+".m_LobbyState"]=Value::Number(0);
            if(lobby_failures>0) { --lobby_failures;return 0; }
        } else if(path.ends_with(".PlayPlayerOptionFrame")) {
            Abi(values.empty(),"lobby player option frame refresh takes no arguments");
            if(lobby_failures>0) { --lobby_failures;return 0; }
        } else if(path.ends_with(".SwitchGameMode")) {
            Abi(values.size()==1 && values[0].type==2 && !values[0].number,"Create mode switch preserves exact non-initializing boolean argument");
            if(create_failures>0) { --create_failures;return 0; }
        } else if(path.ends_with(".ChangeOptionFocus")) {
            Abi(values.empty(),"Create option refresh takes no arguments");
            if(create_failures>0) { --create_failures;return 0; }
        } else if(path.ends_with(".UpdateFocus") || path.ends_with(".UpdateInteractiveState") || path.ends_with(".RespondToInput")) {
            Abi(values.empty(),"UpdateFocus takes no arguments"); if(fail_update) return 0;
        } else if(path.ends_with(".setBullseyeAnim")) {
            Abi(values.size()==1 && values[0].type==3 && std::isfinite(values[0].number),"pause marker uses native animation with one finite local row-center argument");
        } else if(path.ends_with(".__set__Value")) {
            Abi(values.size()==1 && values[0].type==3 && std::isfinite(values[0].number),"native slider setter receives a finite numeric value");
            if(setter_failures>0) { --setter_failures;return 0; }
            last_slider=path.substr(0,path.size()-13);
            properties[id][last_slider+".m_nValue"]=values[0];
        } else if(path.ends_with(".ApplySettings")) {
            Abi(values.empty(),"native slider ApplySettings takes no arguments");
            if(apply_failures>0) { --apply_failures;return 0; }
            applied_value=properties[id][last_slider+".m_nValue"].number;
        } else if(path.ends_with(".gotoAndStop")) {
            Abi(values.size()==1 && values[0].type==4,"difficulty frame selection uses native label");
        } else if(path.ends_with(".GetIndex")) {
            Abi(values.empty(),"native list index getter takes no arguments");
            Encode(args[2],properties[id][path.substr(0,path.size()-9)+".mock_index"]);
        } else if(path.ends_with(".SetIndex")) {
            Abi(values.size()==1 && values[0].type==3,"native list selection takes one numeric index");
            properties[id][path.substr(0,path.size()-9)+".mock_index"]=values[0];
            if(!extras_list_owner.empty()&&path==extras_list_owner+".SetIndex") {
                auto& p=properties[id];const double value=values[0].number;
                Abi(std::isfinite(value)&&value==std::floor(value)&&value>=0&&value<p[extras_list_owner+".m_nMaxIndex"].number,
                    "Extras uses a valid native selected index, never an unchecked drag coordinate");
                p[extras_list_owner+".m_nIndex"]=values[0];
                const double first=p[extras_list_owner+".m_nFirstDisplayed"].number,visible=p[extras_list_owner+".m_Fields.m_CurNumVisible"].number;
                if(value<first)p[extras_list_owner+".m_nFirstDisplayed"]=values[0];
                else if(value>=first+visible)p[extras_list_owner+".m_nFirstDisplayed"]=Value::Number(value-visible+1);
            }
        } else if(path.ends_with(".updateScrollbar") || path.ends_with(".UpdateToolTip") || path.ends_with(".ShowPopup")) {
            Abi(values.empty(),"native list presentation callbacks take no arguments");
            if(!extras_list_owner.empty()&&path==extras_list_owner+".updateScrollbar") {
                auto& p=properties[id];p[extras_bar+".scrollThumb_MC._y"]=Value::Number(p[extras_list_owner+".ScrollTrackTop_Num"].number+
                    p[extras_list_owner+".m_nIndex"].number*p[extras_list_owner+".scrollSpeed_Num"].number);
            }
        } else if(path.ends_with("KeyDown") || path.ends_with("KeyUp")) {
            Abi(values.size()==1 && values[0].type==3,"native AS key path receives exact numeric code");
            if(path=="_root.player.MenuKeyDown" && (values[0].number==38 || values[0].number==40) && properties[id].contains(pause_scroll_owner)) {
                auto& p=properties[id];
                const int index=int(p[pause_scroll_owner+".m_nFocusIndex"].number);
                const auto label=p[pause_scroll_owner+".m_FrameLabels."+std::to_string(index)].text;
                const std::string content=pause_scroll_menu+(label=="combos"?".comboText":label=="advanced"?".advancedText":label=="forensics"?".forensicTips":".upgradeTips");
                const double pos=p[pause_scroll_owner+".currentScrollPos"].number;
                const bool down=values[0].number==40;
                if(down?pos<p[pause_scroll_owner+".numScrollSegments"].number:pos>0) {
                    p[pause_scroll_owner+".currentScrollPos"]=Value::Number(pos+(down?1:-1));
                    p[content+"._y"].number+=(down?-1:1)*p[pause_scroll_owner+".tipScrollIncrement"].number;
                    p[pause_scroll_menu+".scroller._y"].number=std::clamp(p[pause_scroll_menu+".scroller._y"].number+
                        (down?1:-1)*p[pause_scroll_owner+".scrollBarShiftPerScroll"].number,
                        p[pause_scroll_owner+".scrollMin"].number,p[pause_scroll_owner+".scrollMax"].number);
                }
            }
            if(option_mode_allowed && path=="_root.g_CreateMenu.HandleKeyDown" && values[0].number==32) {
                auto& p=properties[id];const std::string owner="_root.g_CreateMenu";
                if(p[owner+".menuState"].text=="Modes") {
                    p[owner+".menuState"]=Value::String("Settings");p[owner+".storedModeIndex"]=p[owner+".m_nFocusIndex"];
                    p[owner+".m_nFocusIndex"]=Value::Number(4);p[owner+".m_menuFocus"]=Value::Number(0);
                } else {
                    p[owner+".menuState"]=Value::String("Modes");p[owner+".m_nFocusIndex"]=p[owner+".storedModeIndex"];
                    p[owner+".m_menuFocus"]=Value::Number(4294967295.);
                }
            }
            if(option_mode_allowed && (path=="_root.c_options.HandleKeyDown" || path=="_root.player.c_Options.HandleKeyDown")) {
                const auto option=path.substr(0,path.size()-14);
                if(values[0].number==13) properties[id][option+".generalFocus"]=properties[id][option+".SETTINGS_MENUS"];
                if(values[0].number==27) properties[id][option+".generalFocus"]=properties[id][option+".MAIN_MENU"];
            }
        } else Abi(false,"only verified native menu AS calls invoked");
    } else Abi(false,"only exact TU GFx entry points called");
    std::memset(&context,0xCC,sizeof(context)); return 1;
}
}
int main() {
#ifdef _WIN32
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t{1}<<32,MEM_RESERVE,PAGE_NOACCESS));
    Check(kernel::g_base!=nullptr,"reserve isolated guest address space");
    Check(VirtualAlloc(kernel::g_base+object,0x50000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit bounded movie/stack fixture");
    Check(VirtualAlloc(kernel::g_base+0x82936000,0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit exact attract flag page");
    Check(VirtualAlloc(kernel::g_base+0x82934000,0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit exact local-player lookup page");
#else
    kernel::g_base=static_cast<uint8_t*>(mmap(nullptr,size_t{1}<<32,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    Check(kernel::g_base!=MAP_FAILED,"reserve isolated guest address space");
    Check(mprotect(kernel::g_base+object,0x50000,PROT_READ|PROT_WRITE)==0,"commit bounded movie/stack fixture");
    Check(mprotect(kernel::g_base+0x82936000,0x1000,PROT_READ|PROT_WRITE)==0,"commit exact attract flag page");
    Check(mprotect(kernel::g_base+0x82934000,0x1000,PROT_READ|PROT_WRITE)==0,"commit exact local-player lookup page");
#endif
    using namespace condemned2::mouse_menu;
    for(float aspect:{7.f/3.f,3440.f/1440.f,32.f/9.f})for(const auto size:{std::pair{1920,1080},std::pair{3440,1440},std::pair{5120,1440}}) {
        app::test_presentation_aspect=aspect;
        const auto ui=app::GuestViewport(float(size.first),float(size.second));
        condemned2::MenuMouseEvent wide{};wide.width=size.first;wide.height=size.second;
        Point mapped;
        for(const auto stage:{Point{640,360},Point{200,200},Point{1000,500}}) {
            wide.x=int(std::round(ui.x+stage.x*ui.width/1280));
            wide.y=int(std::round(ui.y+stage.y*ui.height/720));
            Check(Stage(wide,mapped)&&std::abs(mapped.x-stage.x)<=640/ui.width+.001&&
                  std::abs(mapped.y-stage.y)<=360/ui.height+.001,
                  "wide mouse maps original stage within half a physical pixel across selected/output aspect mismatches");
        }
        wide.x=int(std::ceil(ui.x))-1;wide.y=size.second/2;
        Check(!Stage(wide,mapped),"wide world beyond centered UI cannot activate left menu edge");
        wide.x=size.first/2;wide.y=int(std::ceil(ui.y))-1;
        Check(!Stage(wide,mapped),"presentation letterbox cannot activate native menus");
    }
    app::test_presentation_aspect=16.f/9.f;
    Point point; condemned2::MenuMouseEvent e{}; e.width=1920;e.height=1080;e.x=960;e.y=540;
    Check(Stage(e,point)&&point.x==640&&point.y==360,"native 16:9 stage center scales from client pixels");
    e.width=3440;e.height=1440;e.x=1720;e.y=720;
    Check(Stage(e,point)&&point.x==640&&point.y==360,"ultrawide client accounts for pillarboxes");
    e.x=439;Check(!Stage(e,point),"left pillarbox never hits native menu");
    e.x=3000;Check(!Stage(e,point),"right pillarbox never hits native menu");
    e.width=1280;e.height=1024;e.x=640;e.y=151;Check(!Stage(e,point),"top letterbox never hits native menu");
    e.y=512;Check(Stage(e,point)&&point.y==360,"tall client subtracts letterbox offset");
    e.x=-1;Check(!Stage(e,point),"client leave is outside stage");
    e.x=0;e.width=0;Check(!Stage(e,point),"zero client dimensions rejected");
    struct ClientShape { int width,height,x,y; double scale; };
    for(const auto shape : {ClientShape{1024,768,0,96,.8},ClientShape{1280,720,0,0,1},
                           ClientShape{1720,720,220,0,1},ClientShape{1920,1080,0,0,1.5}}) {
        e.width=shape.width;e.height=shape.height;
        for(const auto anchor : {Point{640,360},Point{200,200},Point{1000,500}}) {
            e.x=int(shape.x+anchor.x*shape.scale);e.y=int(shape.y+anchor.y*shape.scale);
            Check(Stage(e,point) && std::abs(point.x-anchor.x)<.0001 && std::abs(point.y-anchor.y)<.0001,
                  "native mouse exactly inverts centered picture coordinates across resized client aspects");
        }
        e.x=shape.x;e.y=shape.y;const bool top_left=Stage(e,point);
        if(!top_left || std::abs(point.x)>.0001 || std::abs(point.y)>.0001)
            std::fprintf(stderr,"aspect %dx%d top-left accepted=%u stage=(%.17g,%.17g)\n",shape.width,shape.height,top_left,point.x,point.y);
        Check(top_left&&std::abs(point.x)<.0001&&std::abs(point.y)<.0001,"game-picture top-left remains clickable");
        e.x=shape.x+int(1280*shape.scale);Check(!Stage(e,point),"right game-picture edge and bar are excluded");
        e.x=shape.x;e.y=shape.y+int(720*shape.scale);Check(!Stage(e,point),"bottom game-picture edge and bar are excluded");
        if(shape.x){e.x=shape.x-1;e.y=shape.height/2;Check(!Stage(e,point),"resized pillarbox cannot activate native controls");}
        if(shape.y){e.x=shape.width/2;e.y=shape.y-1;Check(!Stage(e,point),"resized letterbox cannot activate native controls");}
    }
    Reset();PPCContext geometry_context{};geometry_context.r[1]=top;Movie geometry_movie(geometry_context,object);
    const std::array<Point,4> collapsed{{{0,0},{0,0},{0,0},{0,0}}};
    Check(!Rectangle(geometry_movie,"_root",collapsed,{500,400}),"collapsed quad cannot hit arbitrary background point");
    const std::array<Point,4> collinear{{{0,0},{10,0},{20,0},{30,0}}};
    Check(!Rectangle(geometry_movie,"_root",collinear,{15,0}),"zero-area collinear quad cannot capture pointer");
    const std::array<Point,4> nonfinite{{{0,0},{NAN,0},{10,10},{0,10}}};
    Check(!Rectangle(geometry_movie,"_root",nonfinite,{5,5}),"nonfinite authored corner rejected");
    Reset(false); Event(MenuMouseKind::Move); Run(other_object);
    Check(!consumes&&queued.events.size()==1,"unrelated movie cannot steal pending menu events");
    Check(gameplay_refreshes==1,"valid unrelated display refreshes stale gameplay capture without camera or HUD callbacks");
    const auto splash=[] {
        Reset();skip_intro=intro_video=true;active_context[object]=0;
        properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(1);
    };
    splash();Run();
    Check(Calls("_root.HandleKeyDown")==1 && invocations.back().args[0].number==13 && pulses.empty() && !attract_resets,
        "intro skip uses the original splash handler with no queued title input");
    active_context[object]=1;Run();Run(other_object);
    Check(Calls("_root.HandleKeyDown")==1 && pulses.empty(),"skip stops on the title screen even before the old video disappears");
    for(int guard=0;guard<12;++guard) {
        splash();
        if(guard==0)skip_intro=false;
        if(guard==1)intro_video=false;
        if(guard==2)guide_open=true;
        if(guard==3)kernel::W8(0x829361D8,1);
        if(guard==4)kernel::W8(0x829361E8,1);
        if(guard==5)kernel::W8(0x829363E4,1);
        if(guard==6)kernel::W32(0x82936328,2);
        if(guard==7)active_context[object]=31;
        if(guard==8)active_context[object]=30;
        if(guard==9)properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(2);
        if(guard==10)active_context[object]=-1;
        if(guard==11)bad_frontend=true;
        Run();
        Check(!Calls("_root.HandleKeyDown") && pulses.empty(),
            "intro skip respects disabled, hidden, Guide, attract, locked, loading, campaign, legal, Extras and invalid states");
    }
    Reset();Main();Run();Check(gameplay_refreshes==1,"active frontend display refreshes gameplay capture even with no queued mouse event");
    Check(!attract_resets,"idle menu frames leave the native attract countdown running");
    Event(MenuMouseKind::Move,900,500);Run();
    Check(attract_resets==1&&pulses.empty(),"real pointer movement resets native inactivity without a fabricated action");
    Run();Run();Check(attract_resets==1,"idle redraws cannot keep the attract movie disabled");
    queued.activity=true;Run();Check(attract_resets==2,"fresh keyboard activity resets inactivity without a mouse event");
    pulse_pending=true;Event(MenuMouseKind::Move,150,220);Run();
    Check(attract_resets==3,"real pointer activity during a pending native tap still resets inactivity");
    pulse_pending=false;Run();Check(attract_resets==3,"deferred hover catch-up is not new input activity");
    Event(MenuMouseKind::Move,-1,-1);Run();Check(attract_resets==3,"leaving the client does not renew menu activity");
    Reset();Main();kernel::W8(0x829361D8,1);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"pointer activity cannot reset or dismiss a playing attract movie");
    Reset();Main();kernel::W32(0x82936328,2);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"fullscreen movie state is excluded from menu inactivity reset");
    Reset();Main();kernel::W32(0x82936328,3);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"retained frontend in gameplay cannot reset the attract timer");
    Reset();Main();kernel::W8(0x829363E4,1);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"loading state is excluded from menu inactivity reset");
    Reset();Main();kernel::W8(0x829361E8,1);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"native input lock is respected by the activity bridge");
    Reset();Main();bad_frontend=true;Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"unreadable native frontend state fails closed");
    Reset(false,true);Event(MenuMouseKind::Move);Run();
    Check(!attract_resets,"pause-menu activity cannot touch frontend inactivity");
    Reset();AuthoredMain();Click(199,381);
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==4 && pulses==std::vector<uint16_t>{input::kA},
          "live Options point199,381 selects authored Options leaf despite overlapping multiplayer art");
    Check(!Calls("_MC.hitTest"),"main-menu hit test never queries broad outer MovieClip art");
    for(int row=0;row<7;++row) {
        Reset();AuthoredMain();
        const int y=int(std::round(31.65+81.35+(19.75+59.4*row-14.75+24.625)*1.0002593994140625));
        Click(199,y);
        Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==row && pulses==std::vector<uint16_t>{input::kA},
              "every authored main-row center selects its own label with all outer art overlapping");
    }
    Reset();AuthoredMain();active_context[object]=5;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(131);
    forbidden_queries={"_root.g_MainMenu","_root.g_SingleMenu","_root.c_options","_root.g_ExtrasScreen","_root.g_UnlockablesMenu"};
    Click(199,381);Check(pulses.empty(),"Multiplayer transition never probes inactive destroyed main or sibling menu owners");
    Reset();AuthoredMain();Click(199,145);active_context[object]=5;forbidden_queries={"_root.g_MainMenu"};
    pulse_pending=false;Run();Check(pulses.size()==1,"deferred hover catch-up after native transition never queries stale main owner");
    for(auto [menu_state,movie_frame]:{std::pair{2,131},std::pair{25,129},std::pair{6,129},std::pair{12,129},std::pair{-1,129}}) {
        Reset();AuthoredMain();active_context[object]=menu_state;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(movie_frame);
        forbidden_queries={"_root.g_MainMenu","_root.g_SingleMenu","_root.c_options","_root.g_ExtrasScreen","_root.g_UnlockablesMenu"};
        Click(199,381);Check(pulses.empty(),"missing or transitioning native context cannot query any inactive menu class");
    }
    Reset(false,true);properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(1);
    forbidden_queries={"_root.player.g_PauseMenu"};Click();Check(pulses.empty(),"default player index zero after EndMenu cannot query destroyed pause owner");
    Reset(false,true);properties[object]["_root.player.MenuIndex"]=Value::Number(12);
    forbidden_queries={"_root.player.g_PauseMenu"};Click();Check(pulses.empty(),"multiplayer lobby player index never probes singleplayer pause owner");
    Reset();Main();properties[other_object]=properties[object];
    Event(MenuMouseKind::LeftDown);Run();Run(other_object);Event(MenuMouseKind::LeftUp);Run();
    Check(pulses==std::vector<uint16_t>{input::kA},"empty draw from second eligible main movie cannot erase first movie press");
    Event(MenuMouseKind::Move,150,220);Run();Run(other_object);pulse_pending=false;Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1,"second eligible movie empty draw preserves pending hover catch-up for owner");
    Reset(); Main(); Event(MenuMouseKind::Move,150,220); Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1 &&
          properties[object]["_root.g_MainMenu.m_bChangedFramesLastTick"].number==1 && Calls(".UpdateFocus")==1,
          "hover updates exact native focus index and changed-frame state");
    Event(MenuMouseKind::Move,151,221);Run();Check(Calls(".UpdateFocus")==1,"same hovered row does not repeat native focus mutation");
    properties[object]["_root.g_MainMenu.m_nFocusIndex"]=Value::Number(0);
    Event(MenuMouseKind::Move,152,222);Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1,"real pointer motion reclaims hovered row after controller focus changes");
    Reset();Main();fail_update=true;Event(MenuMouseKind::Move,150,220);Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==0 && !properties[object]["_root.g_MainMenu.m_bChangedFramesLastTick"].number,
          "failed UpdateFocus restores native focus and changed state");
    Reset();Main();Click();Check(pulses==std::vector<uint16_t>{input::kA} && !Calls("KeyDown"),"menu activation uses deferred native A instead of synchronous transition");
    Event(MenuMouseKind::Move,150,220);Click(150,220);
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==0 && pulses.size()==1,"pending activation freezes clicked row and drains additional clicks");
    pulse_pending=false;Event(MenuMouseKind::Move,150,220);Run();Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1,"hover resumes after native activation finishes");
    Reset();Main();Event(MenuMouseKind::LeftDown);Event(MenuMouseKind::LeftUp,150,220);Run();Check(pulses.empty(),"release on a different row cannot activate");
    Reset();Main();Event(MenuMouseKind::LeftDown);Run();++queued.generation;Event(MenuMouseKind::LeftUp);Run();Check(pulses.empty(),"generation change cancels admitted mouse press");
    Reset();Main();Event(MenuMouseKind::LeftDown);Event(MenuMouseKind::Move,-1,-1);Event(MenuMouseKind::LeftUp);Run();Check(pulses.empty(),"client leave cancels press before returning release");
    Reset();Main();Event(MenuMouseKind::RightDown);Event(MenuMouseKind::RightUp);Run();Check(pulses==std::vector<uint16_t>{input::kB},"right click uses native Back semantics");
    Reset();Main();properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
    Click();Check(pulses.empty(),"active modal blocks underlying main menu rows");
    Box("_root.c_Prompts.m_RootObject.dialog.down_prompt",{100,100,400,150});Click();
    Check(pulses==std::vector<uint16_t>{input::kA},"modal confirmation prompt activates through native A");
    Reset();Box("_root.c_Prompts.m_RootObject.start_m",{100,100,400,150});Click(900,600);
    Check(pulses==std::vector<uint16_t>{input::kStart},"title start screen click uses native Start");
    Reset();kernel::W8(0x829361D8,1);Click();Check(pulses==std::vector<uint16_t>{input::kStart},"attract movie click exits through native Start guard");
    Reset(false,true);Box("_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt",{100,100,400,150});Click();
    Check(pulses==std::vector<uint16_t>{input::kB},"tutorial dismissal uses native B before AS menu dispatch");
    Reset(false,true);Menu("_root.player.g_PauseMenu","_root.player.g_PauseMenu.m_mcMenu",{{"resume","resume_txf"},{"options","options_txf"}});Click(150,220);
    Check(pulses==std::vector<uint16_t>{input::kA} && properties[object]["_root.player.g_PauseMenu.m_nFocusIndex"].number==1,"pause movie owns native focus and A activation");
    const std::string pause_owner="_root.player.g_PauseMenu",pause_menu=pause_owner+".m_mcMenu";
    auto pause_marker_fixture=[&] {
        Reset(false,true);Menu(pause_owner,pause_menu,{{"resume","resume_txf"},{"options","options_txf"},{"quit","quit_txf"}});
        auto& p=properties[object];
        p[pause_menu+".selectedBullseye_MC"]=Value::String(pause_menu+".selectedBullseye_MC");
        p[pause_menu+".selectedBullseye_MC._y"]=Value::Number(157.4);
        for(const char* row:{"resume_txf","options_txf","quit_txf"}) {
            p[pause_menu+"."+row]=Value::String(pause_menu+"."+row);
            p[pause_menu+"."+row+"._height"]=Value::Number(33.25);
        }
        p[pause_menu+".options_txf._y"]=Value::Number(227.5);
        p[pause_menu+".quit_txf._y"]=Value::Number(300);
    };
    pause_marker_fixture();Event(MenuMouseKind::Move,150,220);Run();
    Check(properties[object][pause_owner+".m_nFocusIndex"].number==1 && Calls(".setBullseyeAnim")==1,
          "changed pause mouse focus also starts the authored selection-marker animation");
    const auto marker_call=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& c){return c.path.ends_with(".setBullseyeAnim");});
    Check(marker_call!=invocations.rend() && marker_call->args[0].number==244.125,
          "pause marker targets live text y plus half height in menu-local coordinates");
    Check(properties[object][pause_menu+".selectedBullseye_MC._y"].number==157.4,
          "host does not snap marker position or replace native easing");
    Event(MenuMouseKind::Move,151,221);Run();Click(151,221);
    Check(Calls(".setBullseyeAnim")==1 && pulses==std::vector<uint16_t>{input::kA},
          "stationary hover and clicking the same row do not restart marker animation");
    pulse_pending=false;Event(MenuMouseKind::Wheel,151,221,-120);Run();
    Check(pulses.back()==input::kDpadDown && Calls(".setBullseyeAnim")==1,
          "wheel keeps native keyboard navigation and its own marker animation");
    for(int guard=0;guard<5;++guard) {
        pause_marker_fixture();
        if(guard==0) {properties[object].erase(pause_menu+".selectedBullseye_MC");forbidden_queries={pause_menu+".selectedBullseye_MC."};}
        if(guard==1) {properties[object].erase(pause_menu+".options_txf");}
        if(guard==2) properties[object][pause_menu+".options_txf._height"]=Value::Number(-1);
        if(guard==3) properties[object][pause_menu+".options_txf._y"]=Value::Number(std::numeric_limits<double>::quiet_NaN());
        if(guard==4) fail_update=true;
        Event(MenuMouseKind::Move,150,220);Run();
        Check(!Calls(".setBullseyeAnim"),"missing marker/row, invalid row geometry or failed native focus cannot start marker animation");
    }
    pause_marker_fixture();properties[object][pause_owner+".m_bIsConfirmBoxEnabled"]=Value::Bool(true);
    Event(MenuMouseKind::Move,150,220);Run();
    Check(!Calls(".setBullseyeAnim") && properties[object][pause_owner+".m_nFocusIndex"].number==0,
          "pause confirmation retains ownership and does not move selection marker");
    Reset(true,true);Menu("_root.player.g_PauseMenu","_root.player.g_PauseMenu.m_mcMenu",{{"resume","resume_txf"},{"options","options_txf"}});
    forbidden_queries={"_root.g_MainMenu","_root.GetCurrentMenu"};Click(150,220);
    Check(pulses==std::vector<uint16_t>{input::kA} && properties[object]["_root.player.g_PauseMenu.m_nFocusIndex"].number==1,
          "visible player pause owns input even when a retained main timeline field exists");
    for(int pause_frame:{2,10}) {
    Reset(true,true);OptionsFixture(true);
    Clip("_root.player.c_PlayerMenus");
    properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(pause_frame);
    PPCContext options_context{};options_context.r[1]=top;
    Movie options_movie(options_context,object);
    condemned2::RefreshPlayerMenuInput(options_movie);
    Check(condemned2::observed_player_menu,"single and multiplayer Options keep input ownership without consuming a mouse batch");
    forbidden_queries={"_root.g_MainMenu","_root.c_options","_root.GetCurrentMenu"};Click(550,320);
    Check(properties[object]["_root.player.c_Options.generalFocus"].number==1 && Calls("_root.player.MenuKeyDown")==1 && !Calls("_root.HandleKeyDown"),
          "retained main timeline cannot steal player Options slider dispatch");
    properties[object]["_root.player.c_PlayerMenus._visible"]=Value::Bool(false);
    condemned2::RefreshPlayerMenuInput(options_movie);
    Check(!condemned2::observed_player_menu,"hidden Options releases player menu ownership");
    properties[object]["_root.player.c_PlayerMenus._visible"]=Value::Bool(true);
    properties[object]["_root.player.c_Options._visible"]=Value::Bool(false);
    condemned2::RefreshPlayerMenuInput(options_movie);
    Check(!condemned2::observed_player_menu,"hidden Options cannot retain input through a visible player-menu container");
    properties[object]["_root.player.c_Options._visible"]=Value::Bool(true);
    dead_clips={"_root.player.c_Options"};
    condemned2::RefreshPlayerMenuInput(options_movie);
    Check(!condemned2::observed_player_menu,"removed Options with retained MenuIndex=1 releases movement without querying removed properties");
    properties[object].erase("_root.player.c_Options");
    condemned2::RefreshPlayerMenuInput(options_movie);
    Check(!condemned2::observed_player_menu,"undefined Options after native exit releases movement despite retained menu index and timeline");
    }
    Reset(true,true);properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(1);Main();
    forbidden_queries={"_root.player.g_PauseMenu","_root.player.c_Options"};Click(150,220);
    Check(pulses==std::vector<uint16_t>{input::kA} && properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1,
          "stale inactive player root after Quit cannot steal actual main-menu input");
    PauseScrollFixture();Click(134,152);
    Check(pulses==std::vector<uint16_t>{input::kDpadUp},"pause information-page upper arrow invokes native Up");
    PauseScrollFixture();Click(134,572);
    Check(pulses==std::vector<uint16_t>{input::kDpadDown},"pause information-page lower arrow invokes native Down");
    for(const int frame:{3,4,11,12}) {
        const auto content=PauseScrollFixture(frame);Event(MenuMouseKind::Move,134,352);Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==0 && !Calls("_root.player.MenuKeyDown"),
              "hovering any pause info scrollbar leaves native content unchanged");
        Click(134,352);
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==5 && properties[object][content+"._y"].number==-125 &&
              Calls("_root.player.MenuKeyDown")==5 && Calls("_root.player.MenuKeyUp")==5 && pulses.empty(),
              "each pause info track click moves native text and thumb through paired native key calls");
        const double y=properties[object][pause_scroll_menu+".scroller._y"].number;
        Event(MenuMouseKind::LeftDown,134,int(y+5));Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==5,
              "grabbing a thumb away from its center does not recenter or jump");
        Event(MenuMouseKind::Move,250,660);Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==11 &&
              properties[object][pause_scroll_menu+".scroller._y"].number==520.4,
              "held pause thumb clamps beyond track to final fractional native segment");
        Event(MenuMouseKind::Move,250,90);Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==0 &&
              properties[object][pause_scroll_menu+".scroller._y"].number==176.4 && properties[object][content+"._y"].number==100,
              "reverse drag returns all native content to the first segment without overscroll");
        Event(MenuMouseKind::LeftUp,250,90);Run();Event(MenuMouseKind::Move,134,530);Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==0,"released pause thumb stops following pointer");
    }
    for(const int frame:{2,3,4,5,6,7,8,9,10,11,12})for(const bool next:{false,true}) {
        PauseScrollFixture(frame);Click(next?1173:100,77);
        const auto down=std::find_if(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.player.MenuKeyDown";});
        Check(down!=invocations.end() && down->args[0].number==(next?39:37) && Calls("_root.player.MenuKeyUp")==1 && pulses.empty(),
              "both authored header arrows use native tab cycling across every visible pause frame");
    }
    for(const int frame:{1,5,12}) {
        PauseScrollFixture(frame);
        if(frame==12)properties[object][pause_scroll_owner+".m_FrameLabels.8"]=Value::String("quit");
        Click(134,352);
        Check(!Calls("_root.player.MenuKeyDown") && pulses.empty(),"ordinary, inactive and mismatched pause pages do not expose scrollbar hit regions");
    }
    PauseScrollFixture();properties[object][pause_scroll_menu+"._x"]=Value::Number(100);
    properties[object][pause_scroll_menu+"._y"]=Value::Number(50);
    properties[object][pause_scroll_menu+"._xscale"]=Value::Number(125);
    properties[object][pause_scroll_menu+"._yscale"]=Value::Number(75);
    Click(267,314);
    Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==5,"pause track hit and pointer inversion follow live translated nonuniform native scale");
    PauseScrollFixture();properties[object][pause_scroll_menu+"._x"]=Value::Number(800);
    properties[object][pause_scroll_menu+"._rotation"]=Value::Number(90);
    Event(MenuMouseKind::LeftDown,608,134);Run();Event(MenuMouseKind::Move,200,134);Run();
    Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==11,"pause thumb dragging inverts rotated native menu axes");
    for(const auto shape:{ClientShape{1920,1080,0,0,1.5},ClientShape{1720,720,220,0,1},ClientShape{1280,1024,0,152,1}}) {
        PauseScrollFixture();Event(MenuMouseKind::LeftDown,shape.x+int(134*shape.scale),shape.y+int(352*shape.scale));
        queued.events.back().width=shape.width;queued.events.back().height=shape.height;Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==5,"pause scrollbar follows game-picture scaling and letterbox offsets");
    }
    for(const double segments:{1.,10.,10.25}) {
        PauseScrollFixture(3,segments);Event(MenuMouseKind::LeftDown,134,550);Run();Event(MenuMouseKind::Move,134,600);Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==std::ceil(segments),"integer and fractional native segment limits remain reachable");
        Event(MenuMouseKind::Move,134,450);Run();Event(MenuMouseKind::LeftUp,134,450);Run();
        const double position=properties[object][pause_scroll_owner+".currentScrollPos"].number,y=properties[object][pause_scroll_menu+".scroller._y"].number;
        Event(MenuMouseKind::LeftDown,134,int(y+3));Run();Event(MenuMouseKind::Move,134,int(y+3));Run();
        Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==position,"regrabbing after native final-segment clamping preserves actual thumb position");
    }
    for(int guard=0;guard<12;++guard) {
        const auto content=PauseScrollFixture();Event(MenuMouseKind::LeftDown,134,192);Run();
        if(guard==0) {properties[object][pause_scroll_owner+".m_nFocusIndex"]=Value::Number(1);forbidden_queries={pause_scroll_menu+".comboText"};}
        if(guard==1) {properties[object][pause_scroll_menu+"._currentframe"]=Value::Number(4);forbidden_queries={pause_scroll_menu+".comboText"};}
        if(guard==2) {properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(1);forbidden_queries={pause_scroll_owner};}
        if(guard==3) properties[object][pause_scroll_owner+".m_bIsConfirmBoxEnabled"]=Value::Bool(true);
        if(guard==4) ++queued.generation;
        if(guard==5) properties[object][pause_scroll_menu+"._visible"]=Value::Bool(false);
        if(guard==6) properties[object][content+"._visible"]=Value::Bool(false);
        if(guard==7) pc_settings_open=true;
        if(guard==8) properties[object][pause_scroll_owner+".numScrollSegments"]=Value::Number(std::numeric_limits<double>::quiet_NaN());
        if(guard==9) properties[object].erase(pause_scroll_owner);
        if(guard==10) {Event(MenuMouseKind::Move,-1,-1);Run();}
        if(guard==11) Box("_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt",{600,600,680,660});
        Event(MenuMouseKind::Move,134,500);Event(MenuMouseKind::LeftUp,134,500);Run();
        Check(!Calls("_root.player.MenuKeyDown") && properties[object][content+"._y"].number==100,
              "tab, owner, context, modal, focus, visibility, geometry and client-leave changes cancel retained pause drags");
    }
    for(const double segments:{0.,-1.,4097.,std::numeric_limits<double>::infinity()}) {
        PauseScrollFixture(3,segments);Click(134,352);
        Check(!Calls("_root.player.MenuKeyDown") && pulses.empty(),"non-scrollable or invalid segment ranges cannot enter native key loops");
    }
    PauseScrollFixture();Event(MenuMouseKind::LeftDown,134,192);Run();fail_invoke_path="_root.player.MenuKeyDown";
    Event(MenuMouseKind::Move,134,500);Run();const auto failed_scroll_calls=Calls("_root.player.MenuKeyDown");
    Event(MenuMouseKind::Move,134,550);Run();
    Check(failed_scroll_calls==1 && Calls("_root.player.MenuKeyDown")==failed_scroll_calls && Calls("_root.player.MenuKeyUp")==1,
          "failed pause native key call still releases and cancels drag instead of retrying indefinitely");
    PauseScrollFixture();Event(MenuMouseKind::LeftDown,134,192);Run();fail_invoke_path="_root.player.MenuKeyUp";
    Event(MenuMouseKind::Move,134,500);Run();Event(MenuMouseKind::Move,134,550);Run();
    Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==1 && Calls("_root.player.MenuKeyDown")==1,
          "failed native release cancels further drag steps after the already accepted scroll");
    PauseScrollFixture();properties[object][pause_scroll_menu+".scroller._y"]=Value::Number(176.39999);Click(134,352);
    Check(properties[object][pause_scroll_owner+".currentScrollPos"].number==5,"native twip conversion rounding at scroll limit does not disable mouse controls");
    PauseScrollFixture();Event(MenuMouseKind::LeftDown,134,572);Run();
    properties[object][pause_scroll_owner+".m_nFocusIndex"]=Value::Number(1);properties[object][pause_scroll_menu+"._currentframe"]=Value::Number(4);
    Clip(pause_scroll_menu+".advancedText",pause_scroll_menu);Event(MenuMouseKind::LeftUp,134,572);Run();
    Check(pulses.empty(),"arrow press cannot activate a different information page after a keyboard tab change");
    Reset();Main();Event(MenuMouseKind::Wheel,150,120,60);Run();Check(pulses.empty(),"partial wheel motion waits for complete detent");
    Event(MenuMouseKind::Wheel,150,120,60);Run();Check(pulses==std::vector<uint16_t>{input::kDpadUp},"completed wheel detent uses native menu direction");
    properties[object]["_root.g_MainMenu.m_nFocusIndex"]=Value::Number(1);pulse_pending=false;Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1,"wheel completion does not snap native selection back to stationary pointer row");
    Event(MenuMouseKind::Wheel,150,120,-120);Run();
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1 && pulses.back()==input::kDpadDown,"repeated wheel navigation preserves current native focus before next detent");
    Reset();
    const std::string single="_root.g_SingleMenu.m_mcMenu";
    Menu("_root.g_SingleMenu",single,{{"continue","unused"}});bounds.clear();
    properties[object][single+"._currentframe"]=Value::Number(1);
    properties[object][single+"._x"]=Value::Number(200);properties[object][single+"._y"]=Value::Number(100);
    Click(320,125);Check(pulses==std::vector<uint16_t>{input::kA},"unnamed authored Continue text uses original depth rectangle and live parent transform");
    Reset();Menu("_root.g_SingleMenu",single,{{"continue","unused"}});bounds.clear();
    properties[object][single+"._currentframe"]=Value::Number(25);Click(120,25);
    Check(pulses.empty(),"authored Continue rectangle is unavailable outside its exact native frame range");
    Reset();
    const std::string extras="_root.g_ExtrasScreen.m_mcMenu",field=extras+".Host_txt";
    Menu("_root.g_ExtrasScreen",extras,{{"achievements","Host_txt"}});bounds.clear();
    properties[object][extras+"._currentframe"]=Value::Number(1);
    properties[object][extras+"._x"]=Value::Number(100);properties[object][extras+"._y"]=Value::Number(100);
    properties[object][field+"._x"]=Value::Number(50);properties[object][field+"._y"]=Value::Number(20);
    Click(175,130);Check(pulses==std::vector<uint16_t>{input::kA},"named authored text fallback follows live field transform rather than assuming top-left registration");
    pulse_pending=false;pulses.clear();properties[object][field+"._visible"]=Value::Bool(false);Click(175,130);
    Check(pulses.empty(),"hidden native text cannot become clickable through authored fallback");
    Reset();Clip("_root.parent");Clip("_root.parent.child","_root.parent");
    properties[object]["_root.parent._x"]=Value::Number(100);properties[object]["_root.parent._y"]=Value::Number(100);
    properties[object]["_root.parent._xscale"]=properties[object]["_root.parent._yscale"]=Value::Number(200);
    properties[object]["_root.parent.child._x"]=Value::Number(10);
    properties[object]["_root.parent.child._rotation"]=Value::Number(45);
    PPCContext context{};context.r[1]=top;Movie movie(context,object);
    const std::array<Point,4> square{{{0,0},{10,0},{10,10},{0,10}}};
    Check(Rectangle(movie,"_root.parent.child",square,{120,114}),"authored rectangle composes nested translation scale and rotation");
    Check(!Rectangle(movie,"_root.parent.child",square,{134,101}),"rotated rectangle rejects bounding-box corner outside actual polygon");
    properties[object]["_root.parent.child._xscale"]=Value::Number(-100);
    Check(Rectangle(movie,"_root.parent.child",square,{106,100}),"negative native scale preserves mirrored polygon hit testing");
    properties[object]["_root.parent._alpha"]=Value::Number(0);
    Check(!Rectangle(movie,"_root.parent.child",square,{106,100}),"invisible ancestor blocks geometric hit testing");
    properties[object]["_root.parent._alpha"]=Value::Number(100);properties[object]["_root.parent.child._xscale"]=Value::Number(0);
    Check(!Rectangle(movie,"_root.parent.child",square,{120,100}),"zero-scale native clip cannot capture mouse");
    properties[object]["_root.parent.child._xscale"]=Value::Number(100);properties[object]["_root.parent._x"]=Value::Number(NAN);
    Check(!Rectangle(movie,"_root.parent.child",square,{120,100}),"nonfinite transform rejected before native hit test");
    properties[object]["_root.parent._x"]=Value::Number(100);properties[object]["_root.parent._parent"]=Value::String("_root.parent.child");
    Check(!Rectangle(movie,"_root.parent.child",square,{120,100}),"cyclic native parent chain has bounded failure");
    Reset();OptionsFixture();Click(550,320);
    Check(properties[object]["_root.c_options.generalFocus"].number==1 && properties[object]["_root.c_options.g_AudioOptions.m_nFocusIndex"].number==1,
          "audio slider focus enters native settings mode and selects actual row");
    Check(Calls("_root.c_options.HandleKeyDown")==1 && Calls(".UpdateInteractiveState")==1 && Calls("_root.HandleKeyDown")==1 && pulses.empty(),
          "bounded slider action preserves native mode entry and child focus update without transition pulse");
    auto last_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& call){return call.path=="_root.HandleKeyDown";});
    Check(last_key!=invocations.rend() && last_key->args[0].number==39,"right audio arrow sends exact native Right key");
    Event(MenuMouseKind::Wheel,550,320,-120);Run();last_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& call){return call.path=="_root.HandleKeyDown";});
    Check(last_key!=invocations.rend() && last_key->args[0].number==37 && pulses.empty(),"wheel down over slider decrements native setting without menu navigation");
    Click(400,70);
    Check(properties[object]["_root.c_options.generalFocus"].number==0 && properties[object]["_root.c_options.g_Menu.m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA},
          "tab click exits child through native Back cleanup before deferred tab activation");
    Reset();OptionsFixture();properties[object]["_root.c_options.generalFocus"]=Value::Number(1);option_mode_allowed=false;
    Click(400,70);Check(properties[object]["_root.c_options.g_Menu.m_nFocusIndex"].number==0 && pulses.empty(),"first gamma or native mode refusal prevents forced tab selection");
    Reset(false,true);OptionsFixture(true);Click(550,320);
    Check(properties[object]["_root.player.c_Options.generalFocus"].number==1 && Calls("_root.player.MenuKeyDown")==1,
          "pause options use player-owned native key route");
    Reset();OptionsFixture();pc_settings_open=true;pc_close_allowed=false;
    Event(MenuMouseKind::Move,400,70);Run();Click(400,70);
    Check(pc_settings_open && pc_close_calls==1 && properties[object]["_root.c_options.g_Menu.m_nFocusIndex"].number==0 && !Calls(".UpdateFocus") && pulses.empty(),
          "PC preview or popup refusal preserves native category focus across hover and click");
    Click(550,320);Event(MenuMouseKind::Wheel,550,320,-120);Event(MenuMouseKind::RightDown);Event(MenuMouseKind::RightUp);Run();
    Check(!Calls("_root.HandleKeyDown") && pulses.empty() && pc_settings_open,
          "PC pointer passthrough cannot activate hidden native sliders or duplicate host Back and wheel");
    pc_close_allowed=true;Click(400,70);
    Check(!pc_settings_open && pc_close_calls==2 && properties[object]["_root.c_options.g_Menu.m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA},
          "allowed category switch closes host first then focuses and activates the original native row");
    auto unified_options=[&](bool player=false){
        OptionsFixture(player);const std::string owner=player?"_root.player.c_Options":"_root.c_options",clone=owner+"._c2PcMenu";
        properties[object][owner+"._c2PcReady"]=Value::Bool(true);Clip(clone);
        properties[object][clone+"._currentframe"]=Value::Number(1);properties[object][clone+"._x"]=Value::Number(900);properties[object][clone+"._y"]=Value::Number(300);
        merged_options_ready=true;
    };
    for(bool player:{false,true}) {
        Reset(!player,player);unified_options(player);pc_body_enabled=true;
        Event(MenuMouseKind::Move,700,266);Run();
        Check(pc_settings_open && pc_body_calls==1 && !pc_key_calls && pulses.empty() && !Calls(".ApplySettings"),
              "hovering a ready main or pause Options body enters editing without activating a control");
        Event(MenuMouseKind::Move,701,267);Run();
        Check(pc_body_calls==1 && pc_settings_open,"continued body hover does not reopen the active editor");
        pc_option_focus=1;
        Event(MenuMouseKind::Move,950,383);Run();
        Check(pc_settings_open && !pc_close_calls && pc_option_focus==1,
              "hovering the currently edited category preserves its open editor without closing");
        Event(MenuMouseKind::Move,950,330);Run();
        Check(!pc_settings_open && pc_close_calls==1 && pc_last_close_hover && pc_option_focus==0 && pulses.empty() && !Calls(".ApplySettings"),
              "hovering a different category closes through the guarded hover path then selects its preview only");
        pc_settings_open=true;pc_close_allowed=false;
        Event(MenuMouseKind::Move,950,383);Run();
        Check(pc_settings_open && pc_close_calls==2 && pc_last_close_hover && pc_option_focus==0 && pulses.empty(),
              "refused hover close preserves editor and category focus without executing an action");
    }
    for(int guard=0;guard<4;++guard) {
        Reset();unified_options();pc_body_enabled=true;
        if(guard==0)merged_options_ready=false;
        if(guard==1)properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==2)pulse_pending=true;
        if(guard==3){active_context[object]=2;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(129);}
        Event(MenuMouseKind::Move,700,266);Run();
        Check(!pc_body_calls && !pc_settings_open && pulses.empty(),"unready, modal, pending native action or another context cannot activate Options from hover");
    }
    for(bool player:{false,true}){
        Reset(!player,player);unified_options(player);
        for(int i=0;i<4;++i){Click(950,330+int(52.5*i));Check(pc_option_focus==i&&!pc_settings_open&&!pc_key_calls&&pulses.empty(),"every native category click selects only its matching unified preview");}
        const std::string cheats=std::string(player?"_root.player.c_Options":"_root.c_options")+"._c2PcCheats";
        Clip(cheats);properties[object][cheats+"._currentframe"]=Value::Number(41);
        properties[object][cheats+"._x"]=Value::Number(900);properties[object][cheats+"._y"]=Value::Number(510.05);
        Click(950,540);
        Check(pc_option_focus==(player?4:3)&&!pc_settings_open&&!pc_key_calls&&pulses.empty(),"only pause Options can preview the separate Cheats row");
        const auto before_focus=pc_focus_calls;
        Click(950,593);Check(pc_focus_calls==before_focus,"unused rows of the second strip are not interactive");
        properties[object][cheats+"._visible"]=Value::Bool(false);
        Click(950,540);Check(pc_focus_calls==before_focus,"hidden Cheats cannot be selected");
        Click(550,320);Check(pc_focus_calls==before_focus&&!Calls(".ApplySettings")&&!Calls("_root.HandleKeyDown")&&pulses.empty(),"installed categories never expose the original hidden Audio/Video/Controls widgets");
        pc_body_enabled=true;Click(700,266);
        Check(pc_settings_open&&pc_body_calls>0&&!pc_key_calls&&pulses.empty(),"fresh preview body mouse down transfers the same click to host editing without native activation");
        const auto body_calls=pc_body_calls;Click(700,266);Check(pc_body_calls==body_calls,"already editing body does not reopen or duplicate activation");
    }
    for(bool player:{false,true}) {
        Reset(!player,player);unified_options(player);production_options_readiness=true;pc_body_enabled=true;
        const std::string root=player?"_root.player":"_root",owner=player?"_root.player.c_Options":"_root.c_options";
        const std::string screen=player?"_root.player.optionsScreen_MC":"_root.Menu_main_m.mainOptionsScreen_MC";
        properties[object][player?"_root.player":"_root.Menu_main_m"]=Value::String(player?"_root.player":"_root.Menu_main_m");
        properties[object][root+".allowUserInput"]=Value::Bool(true);
        properties[object][owner+".m_bFirstGammaMenu"]=Value::Bool(false);
        properties[object][owner+"._c2PcMenu"]=Value::String(owner+"._c2PcMenu");
        condemned2::native_options::Begin(object,!player);
        condemned2::native_options::Publish(condemned2::GetNativeOptionsState().generation,{});
        properties[object][screen+"._currentframe"]=Value::Number(29);
        Event(MenuMouseKind::Move,700,266);Run();
        Click(700,266);
        Check(!pc_body_calls&&!pc_settings_open&&pulses.empty(),"real native presentation readiness blocks main and pause preview hover and clicks before PDA frame30");
        properties[object][screen+"._currentframe"]=Value::Number(30);
        Event(MenuMouseKind::Move,700,266);Run();
        Check(pc_body_calls==1&&pc_settings_open&&pulses.empty(),"real native frame30 readiness permits body hover to activate editing");
    }
    Reset();unified_options();pc_settings_open=true;pc_close_allowed=false;
    Event(MenuMouseKind::Move,950,330);Run();Click(950,330);
    Check(!pc_focus_calls&&!pc_key_calls&&pc_option_focus==-1&&pc_settings_open,
          "blocked edit-to-category switch preserves private focus on hover and mouse release");
    pc_close_allowed=true;Click(950,330);
    Check(pc_focus_calls==1&&!pc_key_calls&&pc_option_focus==0&&!pc_settings_open&&pulses.empty(),
          "successful category click closes editing and shows preview without reactivating or pulsing native A");
    Reset();unified_options();pc_body_enabled=true;
    properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);Click(700,266);
    Check(!pc_body_calls&&!pc_settings_open,"native modal forbids preview body activation");
    Reset();unified_options();pc_body_enabled=true;Event(MenuMouseKind::LeftUp,700,266);Run();
    Check(!pc_body_calls&&!pc_settings_open,"orphan mouse release cannot activate preview editing");
    Reset();OptionsFixture();merged_options_ready=true;Click(550,320);
    Check(Calls("_root.HandleKeyDown")==1&&pulses.empty(),"ready snapshot without installed categories preserves existing native fallback widgets");
    Reset();auto first_gamma=FirstGammaFixture();Click(65,220);
    Check(Calls("_root.HandleKeyDown")==1&&Calls("_root.HandleKeyUp")==1&&pulses.empty(),
          "first-time gamma left arrow dispatches native press and release despite hidden category strip");
    Reset();first_gamma=FirstGammaFixture();Click(875,220);
    Check(Calls("_root.HandleKeyDown")==1&&Calls("_root.HandleKeyUp")==1&&pulses.empty(),
          "first-time gamma right arrow dispatches native press and release");
    Reset();first_gamma=FirstGammaFixture();Click(463,220);
    Check(applied_value==50&&Calls("_root.c_options_firstGamma.g_VideoOptions.ApplySettings")==1&&pulses.empty()&&
          properties[object]["_root.c_options_firstGamma.g_VideoOptions.m_nFocusIndex"].number==1,
          "first-time gamma track sets brightness through native setter/apply without switching to Base or confirming");
    for (const int frame : {0,129,136,150}) {
        Reset();first_gamma=FirstGammaFixture();properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(frame);
        Click(875,220);
        Check(std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyDown"&&call.args[0].number==39;})&&
              std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyUp"&&call.args[0].number==39;}),
              "first gamma uses native right key pair independently of underlying main timeline frame");
    }
    Reset();first_gamma=FirstGammaFixture();Click(65,220);
    Check(std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyDown"&&call.args[0].number==37;})&&
          std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyUp"&&call.args[0].number==37;}),
          "first gamma left arrow uses paired native left key without injecting controller confirm");
    Reset();first_gamma=FirstGammaFixture();Event(MenuMouseKind::Move,463,220);Run();
    Check(applied_value==25&&!Calls(".ApplySettings")&&pulses.empty(),"first gamma hover alone never changes or accepts brightness");
    Event(MenuMouseKind::LeftDown,100,220);Run();Check(applied_value==0,"first gamma full track starts at exact zero");
    Event(MenuMouseKind::Move,1000,220);Run();Check(applied_value==100,"first gamma held drag clamps beyond full track end");
    Event(MenuMouseKind::LeftUp,1000,220);Run();Event(MenuMouseKind::Move,463,220);Run();
    Check(applied_value==100&&pulses.empty(),"first gamma released drag stops without confirmation");
    Reset();first_gamma=FirstGammaFixture();
    const std::string native_gamma="_root.c_options_firstGamma.m_video.gammaSlider";
    Clip(native_gamma,"_root.c_options_firstGamma.m_video");
    properties[object][native_gamma+"._x"]=Value::Number(134.05);properties[object][native_gamma+"._y"]=Value::Number(514.2);
    properties[object][native_gamma+"._xscale"]=Value::Number(84.44976806640625);
    properties[object][first_gamma+".m_mcBar._parent"]=Value::String(native_gamma);
    properties[object][first_gamma+".m_nBarX"]=properties[object][first_gamma+".m_nBarY"]=Value::Number(0);
    Click(437,530);Check(applied_value==50,"first gamma reuses authored scaled track geometry rather than fixed screen bounds");
    for (const int invalid : {0,1,2,3,4,5,6,7,8,9,10}) {
        Reset();first_gamma=FirstGammaFixture();const std::string option="_root.c_options_firstGamma",owner=option+".g_VideoOptions";
        if(invalid==0) { properties[object]["_root.firstGammaHolder_MC._visible"]=Value::Bool(false);forbidden_queries={option}; }
        if(invalid==1) { properties[object].erase("_root.firstGammaHolder_MC.c_options_mc");forbidden_queries={"_root.firstGammaHolder_MC.c_options_mc."}; }
        if(invalid==2) { properties[object].erase(option);forbidden_queries={option+"."}; }
        if(invalid==3) { properties[object].erase(owner);forbidden_queries={owner+"."}; }
        if(invalid==4) properties[object][option+".m_bFirstGammaMenu"]=Value::Bool(false);
        if(invalid==5) properties[object][owner+".m_nFocusIndex"]=Value::Number(0);
        if(invalid==6) properties[object][first_gamma+".m_mcBar._visible"]=Value::Bool(false);
        if(invalid==7) properties[object][option+".m_video._alpha"]=Value::Number(0);
        if(invalid==8) properties[object][option+".m_video._xscale"]=Value::Number(0);
        if(invalid==9) properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(invalid==10) pc_settings_open=true;
        Click(463,220);
        Check(!Calls(".__set__Value")&&!Calls(".ApplySettings")&&pulses.empty(),
              "first gamma refuses missing owners, wrong mode, hidden art, invalid transforms, modal or host ownership");
    }
    Reset();first_gamma=FirstGammaFixture();Event(MenuMouseKind::LeftDown,200,220);Run();const double gamma_before_exit=applied_value;
    OptionsFixture();forbidden_queries={"_root.c_options_firstGamma"};Event(MenuMouseKind::Move,700,220);Run();Event(MenuMouseKind::LeftUp,700,220);Run();
    Check(applied_value==gamma_before_exit,"first gamma to ordinary Options cancels held drag before stale owner access");
    Reset();first_gamma=FirstGammaFixture();Event(MenuMouseKind::LeftDown,200,220);Run();const double gamma_before_hide=applied_value;
    properties[object]["_root.firstGammaHolder_MC._visible"]=Value::Bool(false);properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(129);
    forbidden_queries={"_root.c_options_firstGamma"};Event(MenuMouseKind::Move,700,220);Run();
    Check(applied_value==gamma_before_hide,"native cleanup hiding first gamma cancels drag without touching retained aliases");
    Reset();first_gamma=FirstGammaFixture();Event(MenuMouseKind::LeftDown,463,220);Run(other_object);
    Check(consumes==0&&!queued.events.empty(),"imported child movie cannot consume first-gamma mouse events");
    Run();Check(applied_value==50&&consumes==1,"owning first-gamma shell consumes mouse events without Menu_main timeline");
    Reset();first_gamma=FirstGammaFixture();Box("_root.c_Prompts.m_RootObject.down_right_prompt",{900,650,1100,700});Click(1000,670);
    Check(pulses==std::vector<uint16_t>{input::kA}&&!Calls(".ApplySettings"),"first gamma native Continue prompt retains deferred controller confirm");
    Reset();active_context[object]=35;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(136);
    forbidden_queries={"_root.c_options."};Click(700,266);
    Check(pulses.empty()&&!pc_body_calls,"first gamma cannot traverse a missing ordinary Options owner");
    Reset();active_context[object]=25;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(145);
    const std::string difficulty="_root.g_SingleMenu",diff_menu=difficulty+".difficultyMenu_Ref";
    properties[object][difficulty+".m_bChoosingDifficulty"]=Value::Bool(true);
    properties[object][difficulty+".m_DifficultyFrames.length"]=Value::Number(2);
    properties[object][difficulty+".m_DifficultyFrames.0"]=Value::String("easy");properties[object][difficulty+".m_DifficultyFrames.1"]=Value::String("normal");
    properties[object][difficulty+".m_CurDiffSelected"]=Value::Number(0);Clip(diff_menu);Box(diff_menu+".medium_Txt",{100,200,400,250},diff_menu);
    Click(150,220);Check(properties[object][difficulty+".m_CurDiffSelected"].number==1 && Calls(".gotoAndStop")==1 && Calls(".RespondToInput")==1 && pulses==std::vector<uint16_t>{input::kA},
          "difficulty click updates native selection frame and description before deferred confirm");
    Reset();auto slider=SliderFixture();PPCContext drag_context{};drag_context.r[1]=top;Movie drag_movie(drag_context,object);
    std::string track_parent;double track_x,track_y,track_width,track_height;
    Check(Track(drag_movie,slider.slider_object,track_parent,track_x,track_y,track_width,track_height) &&
          std::abs(track_x-100)<0.00001 && std::abs(track_y-200)<0.00001 && track_width==726.85 && track_height==39.2,
          "native bar registration converts exact original art union offsets to full visible track");
    Check(Drag(drag_movie,slider,{100,220}) && applied_value==0 && Calls(".ApplySettings")==1,"drag track start reaches exact minimum and applies native setting");
    Check(Drag(drag_movie,slider,{826.85,220}) && applied_value==100,"drag track end reaches exact maximum");
    Check(Drag(drag_movie,slider,{463.425,220}) && std::abs(applied_value-50)<0.00001,"full track midpoint maps linearly through native setter");
    Check(Drag(drag_movie,slider,{100+726.85*0.4982,220}) && applied_value==50,"fractional pointer position rounds to native integer slider increments");
    unsigned before_apply=Calls(".ApplySettings");
    Check(Drag(drag_movie,slider,{463.425,220}) && Calls(".ApplySettings")==before_apply,"unchanged drag value avoids redundant native apply");
    Check(Drag(drag_movie,slider,{-500,220}) && applied_value==0 && Drag(drag_movie,slider,{2000,220}) && applied_value==100,"drag clamps beyond both track ends");
    properties[object]["_root.c_options.m_audio._x"]=Value::Number(1000);properties[object]["_root.c_options.m_audio._y"]=Value::Number(100);
    properties[object]["_root.c_options.m_audio._rotation"]=Value::Number(90);properties[object]["_root.c_options.m_audio._xscale"]=Value::Number(200);
    Check(Drag(drag_movie,slider,{780,1026.85}) && std::abs(applied_value-50)<0.00001,"drag inverts rotated nonuniformly scaled parent before finding slider value");
    Reset();slider=SliderFixture();apply_failures=1;
    Check(!Drag(drag_movie,slider,{831,220}) && properties[object][slider.slider_object+".m_nValue"].number==25 && applied_value==25 && Calls(".ApplySettings")==2,
          "failed native ApplySettings restores prior setter value and reapplies previous setting");
    Reset();slider=SliderFixture();setter_failures=1;
    Check(!Drag(drag_movie,slider,{831,220}) && applied_value==25 && !Calls(".ApplySettings"),"failed native setter cannot apply partial slider change");
    Reset();slider=SliderFixture();properties[object][slider.slider_object+".m_nMax"]=Value::Number(0);
    Check(!Drag(drag_movie,slider,{831,220}) && !Calls(".__set__Value"),"invalid native min max range rejects drag");
    Reset();slider=SliderFixture();Event(MenuMouseKind::LeftDown,200,220);Run();Event(MenuMouseKind::Move,800,220);Run();
    const double held_value=applied_value;Check(held_value>90 && pulses.empty(),"held native track drag updates setting without controller activation");
    Event(MenuMouseKind::LeftUp,800,220);Run();Event(MenuMouseKind::Move,300,220);Run();
    Check(applied_value==held_value,"released track no longer follows pointer");
    Reset();slider=SliderFixture();Event(MenuMouseKind::LeftDown,200,220);Run();const double before_modal=applied_value;
    properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
    Event(MenuMouseKind::Move,800,220);Run();Check(applied_value==before_modal,"native modal appearing mid-drag cancels further slider writes");
    Reset();slider=SliderFixture();Event(MenuMouseKind::LeftDown,200,220);Run();const double before_generation=applied_value;
    ++queued.generation;Event(MenuMouseKind::Move,800,220);Run();Check(applied_value==before_generation,"input generation reset cancels native slider drag");
    Reset();active_context[object]=28;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(148);
    Menu("_root.g_DifficultyMenu","_root.g_DifficultyMenu.m_mcMenu",{{"easy","easy_Txt"},{"normal","medium_Txt"}});
    Click(150,220);
    Check(properties[object]["_root.g_DifficultyMenu.m_nFocusIndex"].number==1 && Calls(".UpdateFocus")==1 && pulses==std::vector<uint16_t>{input::kA},
          "standalone difficulty retains native focus icon update and deferred game launch");
    Reset();active_context[object]=27;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(147);
    Clip("_root.g_FightClubMenu.m_mcMenu");Box("_root.g_FightClubMenu.m_mcMenu.select_r",{100,100,400,150},"_root.g_FightClubMenu.m_mcMenu");
    Click();Check(Calls("_root.HandleKeyDown")==1 && Calls("_root.HandleKeyUp")==1 && pulses.empty(),"FightClub right arrow uses paired native challenge navigation");
    properties[object]["_root.g_FightClubMenu.m_bMessageBoxActive"]=Value::Bool(true);
    Click();Check(Calls("_root.HandleKeyDown")==1,"FightClub leaderboard warning blocks background challenge arrows");
    for(bool unlock:{false,true}) {
        const int x=unlock?210:104,y=unlock?433:452;
        ExtrasScrollFixture(unlock);Click(x,y-107);
        Check(pulses==std::vector<uint16_t>{input::kDpadUp},"Extras upper scrollbar arrow invokes native Up");
        ExtrasScrollFixture(unlock);Click(x,y+107);
        Check(pulses==std::vector<uint16_t>{input::kDpadDown},"Extras lower scrollbar arrow invokes native Down");
        const auto owner=ExtrasScrollFixture(unlock);Event(MenuMouseKind::Move,x,y);Run();
        Check(!Calls(".SetIndex")&&pulses.empty(),"Extras scrollbar hover does not change selected item");
        Event(MenuMouseKind::LeftDown,x,y);Run();
        Check(properties[object][owner+".m_nIndex"].number==20&&properties[object][owner+".m_nFirstDisplayed"].number==6&&
              Calls(owner+".SetIndex")==1&&Calls(owner+".updateScrollbar")==1&&pulses.empty(),
              "Extras track click uses native selected-index pitch and lets SetIndex scroll visible rows");
        Check(Calls(owner+".UpdateToolTip")==unsigned(!unlock)&&Calls(owner+".ShowPopup")==unsigned(!unlock),
              "Extras drag refreshes native achievement detail without inventing unlockable activation");
        Event(MenuMouseKind::Move,x,700);Run();Event(MenuMouseKind::LeftUp,x,700);Run();
        Check(properties[object][owner+".m_nIndex"].number==40&&pulses.empty(),"Extras drag clamps to last item and release never activates it");
        Event(MenuMouseKind::Move,x,200);Run();
        Check(properties[object][owner+".m_nIndex"].number==40,"released Extras thumb no longer follows mouse");

        ExtrasScrollFixture(unlock,41,20);
        const int grab_y=int(properties[object][extras_bar+"._y"].number+properties[object][extras_bar+".scrollThumb_MC._y"].number+5);
        Event(MenuMouseKind::LeftDown,x,grab_y);Run();
        Check(!Calls(".SetIndex")&&condemned2::mouse_menu::state.pressed.list_scroll,"Extras off-center thumb grab preserves its fractional native position");
        Event(MenuMouseKind::Move,x,grab_y+8);Run();
        Check(properties[object][owner+".m_nIndex"].number==22,"Extras thumb drag preserves grab offset and original native pitch");
        Event(MenuMouseKind::Move,x,100);Run();Event(MenuMouseKind::LeftUp,x,100);Run();
        Check(properties[object][owner+".m_nIndex"].number==0&&pulses.empty(),"Extras out-of-track drag clamps to first item without arrow activation");

        ExtrasScrollFixture(unlock,41,40);
        const int overlap_y=int(properties[object][extras_bar+"._y"].number+95);
        Event(MenuMouseKind::LeftDown,x,overlap_y);Run();
        Check(condemned2::mouse_menu::state.pressed.list_scroll&&!Calls(".SetIndex"),"last Extras thumb wins overlapping lower arrow according to native depth");
        Event(MenuMouseKind::Move,x,overlap_y-40);Run();Event(MenuMouseKind::LeftUp,x,overlap_y-40);Run();
        Check(properties[object][owner+".m_nIndex"].number==30&&pulses.empty(),"lower-edge thumb grab drags upward without emitting native Down");

        ExtrasScrollFixture(unlock,200);properties[object][extras_bar+".scrollThumb_MC._y"]=Value::Number(-83.6);
        Event(MenuMouseKind::LeftDown,x,y-80);Run();
        Check(!Calls(".SetIndex")&&condemned2::mouse_menu::state.pressed.list_scroll,"authored pre-update thumb does not snap to a different list entry on grab");

        for(int count:{1,2}) {
            ExtrasScrollFixture(unlock,count);Click(x,y);
            Check(properties[object][owner+".m_nIndex"].number==count-1&&pulses.empty(),"short Extras lists preserve original NumValues pitch and valid endpoints");
        }
        for(const auto& malformed:std::vector<std::pair<std::string,double>>{
            {".m_nMaxIndex",0},{".m_nMaxIndex",-1},{".m_nMaxIndex",1.5},{".m_nMaxIndex",2147483648.},
            {".m_nMaxIndex",NAN},{".m_nIndex",-1},{".m_nIndex",41},{".m_nIndex",.5},{".m_nIndex",NAN},
            {".scrollSpeed_Num",0},{".scrollSpeed_Num",-1},{".scrollSpeed_Num",INFINITY},{".ScrollTrackTop_Num",NAN}}) {
            ExtrasScrollFixture(unlock);properties[object][owner+malformed.first]=Value::Number(malformed.second);Click(x,y);
            Check(!Calls(".SetIndex")&&pulses.empty()&&!condemned2::mouse_menu::state.pressed,"invalid Extras list state cannot select or activate a row");
        }
        // Validate held gestures even with no pointer events: controller modal/
        // fullscreen transitions can open and close while the mouse is still.
        for(int invalidation=0;invalidation<12;++invalidation) {
            ExtrasScrollFixture(unlock,41,20);Event(MenuMouseKind::LeftDown,x,y+5);Run();
            const auto original=properties[object];
            switch(invalidation) {
                case 0: properties[object][extras_bar+"._visible"]=Value::Bool(false);break;
                case 1: properties[object][extras_bar+".scrollThumb_MC._visible"]=Value::Bool(false);break;
                case 2: dead_clips.push_back(extras_bar);break;
                case 3: dead_clips.push_back(extras_bar+".scrollThumb_MC");break;
                case 4: properties[object].erase(owner);break;
                case 5: properties[object][owner+".m_nMaxIndex"]=Value::Number(42);break;
                case 6: properties[object][owner+".scrollbar_MC"]=Value::String("_root.removedBar");break;
                case 7: properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);break;
                case 8: pc_settings_open=true;break;
                case 9: ++queued.generation;break;
                case 10: active_context[object]=12;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(140);break;
                case 11: if(unlock)properties[object]["_global.CUnlockablesMenu.m_bIsFullscreen"]=Value::Bool(true);
                         else properties[object].erase("_root.Menu_main_m._currentframe");break;
            }
            Run();Check(!condemned2::mouse_menu::state.pressed,"idle Extras owner draw cancels stale or unavailable scrollbar gesture");
            properties[object]=original;dead_clips.clear();pc_settings_open=false;active_context[object]=unlock?30:29;
            Event(MenuMouseKind::Move,x,650);Run();Event(MenuMouseKind::LeftUp,x,650);Run();
            Check(!Calls(".SetIndex")&&pulses.empty(),"restored Extras view cannot resume canceled thumb gesture");
        }
        for(const auto& method:{"SetIndex","updateScrollbar"}) {
            ExtrasScrollFixture(unlock,41,20);Event(MenuMouseKind::LeftDown,x,y+5);Run();
            fail_invoke_path=owner+"."+method;Event(MenuMouseKind::Move,x,y+40);Run();
            Check(!condemned2::mouse_menu::state.pressed&&properties[object][owner+".m_nIndex"].number==20,
                "failed Extras setter or refresh restores native selection and cancels drag");
            const auto calls=Calls(".SetIndex");Event(MenuMouseKind::Move,x,650);Run();Event(MenuMouseKind::LeftUp,x,650);Run();
            Check(Calls(".SetIndex")==calls&&pulses.empty(),"failed Extras gesture cannot retry implicitly or activate on release");
            Click(x,y+40);Check(properties[object][owner+".m_nIndex"].number==(unlock?29:30),"new Extras gesture works after native failure recovery");
        }
        ExtrasScrollFixture(unlock);
        const auto row=owner+".m_Fields.m_MC.0",field=row+(unlock?".name_txt":".item_txt");
        Clip(row);properties[object][row+"._currentframe"]=Value::Number(1);Clip(field,row);
        properties[object][field+"._x"]=Value::Number(300);properties[object][field+"._y"]=Value::Number(400);
        Event(MenuMouseKind::LeftDown,x,y);Run();Event(MenuMouseKind::LeftUp,310,410);Run();
        Check(pulses.empty()&&!condemned2::mouse_menu::state.pressed,"Extras scrollbar release over a real row never opens an unlockable");
        Click(310,410);Check(pulses==(unlock?std::vector<uint16_t>{input::kA}:std::vector<uint16_t>{}),
            "fresh row click retains original unlockable activation and achievement information behavior");
    }
    for(const auto shape:{ClientShape{1920,1080,0,0,1.5},ClientShape{1720,720,220,0,1},ClientShape{1280,1024,0,152,1}}) {
        const auto owner=ExtrasScrollFixture();
        Event(MenuMouseKind::LeftDown,shape.x+int(104*shape.scale),shape.y+int(452*shape.scale));
        queued.events.back().width=shape.width;queued.events.back().height=shape.height;Run();
        Check(properties[object][owner+".m_nIndex"].number==20,"Extras track uses letterboxed client-to-stage coordinates");
        Event(MenuMouseKind::Move,shape.x+int(104*shape.scale),shape.y+int(650*shape.scale));
        queued.events.back().width=shape.width;queued.events.back().height=shape.height;Run();
        Check(properties[object][owner+".m_nIndex"].number==40,"Extras drag keeps client scaling and clamps original list end");
    }
    for(bool rotated:{false,true}) {
        const auto owner=ExtrasScrollFixture();auto& p=properties[object];
        p[extras_bar+"._x"]=Value::Number(500);p[extras_bar+"._y"]=Value::Number(400);
        p[extras_bar+"._rotation"]=Value::Number(rotated?90:0);
        p[extras_bar+"._xscale"]=Value::Number(125);p[extras_bar+"._yscale"]=Value::Number(75);
        Event(MenuMouseKind::LeftDown,rotated?500:520,rotated?420:400);Run();
        Check(p[owner+".m_nIndex"].number==20,"Extras track follows translated rotated nonuniform native parent transform");
        Event(MenuMouseKind::Move,rotated?200:520,rotated?420:700);Run();
        Check(p[owner+".m_nIndex"].number==40,"Extras drag inverts current bar transform before applying native pitch");
    }
    Reset();active_context[object]=29;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(149);
    const std::string achievements="_root.g_AchievementsMenu";
    properties[object][achievements+".m_Fields.m_CurNumVisible"]=Value::Number(2);
    properties[object][achievements+".m_nFirstDisplayed"]=Value::Number(10);
    properties[object][achievements+".m_nMaxIndex"]=Value::Number(40);
    properties[object][achievements+".mock_index"]=Value::Number(10);
    for(int i=0;i<2;++i) {
        const auto row=achievements+".m_Fields.m_MC."+std::to_string(i);Clip(row);
        properties[object][row+"._currentframe"]=Value::Number(1);Clip(row+".item_txt",row);
        properties[object][row+".item_txt._x"]=Value::Number(100);properties[object][row+".item_txt._y"]=Value::Number(100+100*i);
    }
    Event(MenuMouseKind::Move,150,220);Run();
    Check(properties[object][achievements+".mock_index"].number==11 && Calls(".SetIndex")==1 && Calls(".updateScrollbar")==1 &&
          Calls(".UpdateToolTip")==1 && Calls(".ShowPopup")==1,"achievement row hover uses original visible index and refreshes tooltip collectible popup");
    Click(150,220);Check(pulses.empty() && Calls(".SetIndex")==1,"achievement information selection does not invent an activation action");
    properties[object][achievements+".m_nMaxIndex"]=Value::Number(11);properties[object][achievements+".mock_index"]=Value::Number(10);
    Event(MenuMouseKind::Move,151,220);Run();Check(properties[object][achievements+".mock_index"].number==10,"stale visible list slots beyond native data count cannot capture selection");
    for(const auto& prompt : std::array<std::pair<const char*,uint16_t>,3>{{{"up_prompt_mid",input::kY},{"up_prompt_left",input::kY},{"left_prompt_left",input::kX}}}) {
        Reset();Box(std::string("_root.c_Prompts.m_RootObject.")+prompt.first,{100,100,400,150});Click();
        Check(pulses==std::vector<uint16_t>{prompt.second},"visible native prompt preserves exact X or Y action");
    }
    struct MpCase { int state,frame;const char* owner;const char* first;const char* second;const char* first_leaf;const char* second_leaf; };
    const MpCase mp_cases[]={{5,131,"_root.g_MultiMenu","systemlink","xboxlive","Join_txt","Host_txt"},
        {9,132,"_root.g_XBoxLiveMenu","createranked","mpleaderboards","option_3_Txt","option_4_Txt"},
        {10,133,"_root.g_SystemLinkMenu","creatematch","joinmatch","option_2_Txt","option_1_Txt"},
        {16,144,"_root.g_RankedMenu","ranked","unranked","option_2_Txt","option_1_Txt"}};
    for(const auto& c:mp_cases) {
        Reset();active_context[object]=c.state;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(c.frame);
        Menu(c.owner,std::string(c.owner)+".m_mcMenu",{{c.first,c.first_leaf},{c.second,c.second_leaf}});
        forbidden_queries={"_root.g_MainMenu"};Click(150,220);
        Check(properties[object][std::string(c.owner)+".m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA} && Calls(".UpdateFocus")==1,
              "multiplayer row resolves runtime ordering and uses native focus then deferred A");
        Reset();active_context[object]=c.state;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(c.frame+1);
        forbidden_queries={c.owner};Click();Check(pulses.empty(),"mismatched multiplayer timeline cannot query a destroyed owner");
    }
    for(const char* flag:{"m_bNoEthernetMessageBoxVisible","m_bQueryingMPAllowed","m_bIsMessageBoxVisible"}) {
        Reset();active_context[object]=5;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(131);
        properties[object][std::string("_root.g_MultiMenu.")+flag]=Value::Bool(true);
        forbidden_queries={"_root.g_MultiMenu.m_mcMenu"};Click();Check(pulses.empty(),"multiplayer availability modal blocks underlying rows");
    }
    for(const char* flag:{"m_bIsQuerying","m_bIsQueryDialogUp","m_bIsFailedDialogUp","m_bIsJoining"}) {
        Reset();active_context[object]=9;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(132);
        properties[object][std::string("_root.g_XBoxLiveMenu.")+flag]=Value::Bool(true);
        forbidden_queries={"_root.g_XBoxLiveMenu.m_mcMenu"};Click();Check(pulses.empty(),"Xbox Live pending request or dialog blocks underlying rows");
    }
    const std::string join="_root.g_JoinMenu",filter="_global.CJoinMenu.m_FilterScreen";
    auto join_fixture=[&](int mode) {
        Reset();active_context[object]=19;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(139);
        properties[object]["_global.CJoinMenu.m_State"]=Value::Number(mode);
    };
    join_fixture(0);Clip(join+".m_mcMenu");properties[object][join+".m_Fields.m_CurNumVisible"]=Value::Number(2);
    properties[object][join+".m_nFirstDisplayed"]=Value::Number(5);properties[object][join+".m_nMaxIndex"]=Value::Number(10);
    properties[object][join+".mock_index"]=Value::Number(5);
    for(int i=0;i<2;++i) {
        const auto row=join+".m_Fields.m_MC."+std::to_string(i);Clip(row);properties[object][row+"._currentframe"]=Value::Number(1);
        Clip(row+".gameMode_txt",row);properties[object][row+".gameMode_txt._x"]=Value::Number(100);
        properties[object][row+".gameMode_txt._y"]=Value::Number(100+100*i);
    }
    forbidden_queries={filter};Click(150,210);
    Check(properties[object][join+".mock_index"].number==6 && Calls(".SetIndex")==1 && !Calls(".updateScrollbar") && pulses==std::vector<uint16_t>{input::kA},
          "server row uses visible offset and native SetIndex without nonexistent scrollbar method");
    pulse_pending=false;pulses.clear();properties[object][join+".m_nMaxIndex"]=Value::Number(6);Click(150,210);
    Check(pulses.empty(),"server row beyond actual data count is not selectable");
    for(int mode:{1,3,4}) {
        join_fixture(mode);forbidden_queries={join,filter};Click();Check(pulses.empty(),"searching joining or exiting cannot access stale server or filter rows");
    }
    join_fixture(2);Menu(filter,"_root.joinFilters",{{"mapName","mapName_txt"},{"gameMode","gameMode_txt"}});
    properties[object][filter+".m_mcMenu._target"]=Value::String("_root.joinFilters");
    for(const char* leaf:{"mapName_txt","gameMode_txt"}) properties[object][filter+".m_mcMenu."+leaf+"._target"]=Value::String(std::string("_root.joinFilters.")+leaf);
    forbidden_queries={join};Click(150,220);
    auto filter_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& call){return call.path=="_root.HandleKeyDown";});
    Check(properties[object][filter+".m_nFocusIndex"].number==1 && pulses.empty() && filter_key!=invocations.rend() && filter_key->args[0].number==39,
          "native filter overlay uses actual runtime label ordering and bounded Right action");
    properties[object][filter+".m_FrameLabels.length"]=Value::Number(1);invocations.clear();Click(150,220);
    Check(!Calls("_root.HandleKeyDown"),"removed native filter option cannot receive a value change");
    const std::string main_filter="_global.CMainMenu.m_FilterScreen",main_filter_clip="_root.Menu_main_m.filters_m";
    auto main_filters=[&] {
        // The object's GFx ConvertBoolean result, matching CMainMenu's undefined guard.
        properties[object][main_filter]=Value::Bool(true);
        Menu(main_filter,main_filter_clip,{{"gameMode","gameMode_txt"},{"mapName","mapName_txt"},{"ranked","ranked_txt"}});
        Clip("_root.Menu_main_m");Clip(main_filter_clip,"_root.Menu_main_m");
        properties[object][main_filter+".m_mcMenu._target"]=Value::String(main_filter_clip);
        properties[object][main_filter+".m_mcMenu._currentframe"]=Value::Number(1);
        for(const auto& field:condemned2::native_menu_geometry::kTextFields) {
            if(field.parent!=522 || std::string_view(field.asset)!="main" || !*field.name)continue;
            const auto path=main_filter_clip+"."+field.name;Clip(path,main_filter_clip);bounds.erase({object,path});
            properties[object][path+"._x"]=Value::Number(field.tx);properties[object][path+"._y"]=Value::Number(field.ty);
            properties[object][main_filter+".m_mcMenu."+field.name+"._target"]=Value::String(path);
        }
    };
    Reset();Main();main_filters();
    Event(MenuMouseKind::Move,150,220);Click(150,220);
    Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==0 && pulses.empty() && !Calls("_root.HandleKeyDown"),
          "Instant Action filters block underlying main menu hover and activation");
    for(const auto& [y,index]:std::array<std::pair<int,int>,3>{{{263,0},{306,1},{350,2}}}) {
        invocations.clear();Click(650,y);
        Check(properties[object][main_filter+".m_nFocusIndex"].number==index &&
              std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyDown"&&call.args[0].number==39;}) && pulses.empty(),
              "Instant Action authored Game Mode Map and Type labels select native filters then advance once");
    }
    invocations.clear();Event(MenuMouseKind::Wheel,400,325,-120);Run();
    Check(std::any_of(invocations.begin(),invocations.end(),[](const auto& call){return call.path=="_root.HandleKeyDown"&&call.args[0].number==37;}) &&
          properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==0,"Instant Action filter value wheel dispatches native Left without touching parent focus");
    properties[object][main_filter+".m_FrameLabels.length"]=Value::Number(2);invocations.clear();Click(650,350);
    Check(!Calls("_root.HandleKeyDown"),"removed Instant Action Type option cannot receive mouse changes");
    properties[object]["_root.g_MainMenu.m_bIsQueryDialogUp"]=Value::Bool(true);invocations.clear();Click(650,263);
    Check(!Calls("_root.HandleKeyDown"),"native query dialog takes priority over Instant Action filters");
    Reset();Main();Box("_root.c_Prompts.m_RootObject.down_prompt",{900,600,1000,650});
    Event(MenuMouseKind::LeftDown,950,620);Run();main_filters();Event(MenuMouseKind::LeftUp,950,620);Run();
    Check(pulses.empty(),"opening Instant Action filters cancels a retained parent prompt press");
    Event(MenuMouseKind::LeftDown,950,620);Run();properties[object].erase(main_filter);Event(MenuMouseKind::LeftUp,950,620);Run();
    Check(pulses.empty(),"closing Instant Action filters cancels a retained filter prompt press");
    Click(150,220);Check(properties[object]["_root.g_MainMenu.m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA},
                        "closing Instant Action filters restores ordinary main menu mouse input");
    struct PlayerCase { int index,frame;const char* owner;const char* flag;const char* label0;const char* label1;const char* leaf0;const char* leaf1; };
    const PlayerCase pcases[]={{6,5,"_root.player.g_MultiTeamSelect","bSelectedTeam","team0","team1","team_zero","team_one"},
        {7,6,"_root.player.g_MultiModelSelect","bSelectedModel","model0","model1","model0_txt","model1_txt"},
        {8,7,"_root.player.g_MultiLoadoutSelect","bSelectedLoadout","loadout0","loadout1","loadout0_txt","loadout1_txt"}};
    for(const auto& c:pcases) {
        Reset(false,true);properties[object]["_root.player.MenuIndex"]=Value::Number(c.index);
        properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(c.frame);
        const std::string owner=c.owner,clip=owner+".m_mcMenu";Menu(owner,clip,{{c.label0,c.leaf0},{c.label1,c.leaf1}});
        if(c.index==6) { depths[{object,clip,2-16384}]=clip+"."+c.leaf0;depths[{object,clip,3-16384}]=clip+"."+c.leaf1; }
        forbidden_queries={"_root.player.g_PauseMenu"};Click(150,220);
        Check(properties[object][owner+".m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA},"player team model or loadout row dispatches exact native selection");
        pulse_pending=false;pulses.clear();properties[object][owner+"."+c.flag]=Value::Bool(true);forbidden_queries.push_back(clip);Click(150,120);
        Check(pulses.empty() && properties[object][owner+".m_nFocusIndex"].number==1,"pending player selection cannot be changed by mouse hover");
        properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(c.frame+1);forbidden_queries={owner};Click();
        Check(pulses.empty(),"mismatched player selection timeline never dereferences its owner");
    }
    for(int type=0;type<3;++type) for(int initial_state:{0,1}) {
        Reset(false,true);properties[object]["_root.player.MenuIndex"]=Value::Number(10+type);
        properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(10);
        const std::string owner=type==1?"_root.player.g_PostGameLobbyMenu":"_root.player.g_LobbyMenu";
        Menu(owner,owner+".m_mcMenu",{{"model","player_model_txt"},{"options","menuLabel_Options_Txt"}});
        properties[object][owner+".m_LobbyType"]=Value::Number(type);properties[object][owner+".m_LobbyState"]=Value::Number(initial_state);
        PPCContext ownership_context{};ownership_context.r[1]=top;Movie ownership_movie(ownership_context,object);
        condemned2::RefreshPlayerMenuInput(ownership_movie);
        Check(condemned2::observed_player_menu,"visible multiplayer lobby owns menu input");
        properties[object]["_root.player.c_PlayerMenus.Menus_m.lobbyMenu_m._visible"]=Value::Bool(false);
        condemned2::RefreshPlayerMenuInput(ownership_movie);
        Check(!condemned2::observed_player_menu,"multiplayer EndMenu releases movement with retained index, frame10 and visible parent");
        forbidden_queries={owner};Click(150,220);
        Check(pulses.empty(),"hidden multiplayer lobby cannot consume clicks or query its inactive owner");
        properties[object]["_root.player.c_PlayerMenus.Menus_m.lobbyMenu_m._visible"]=Value::Bool(true);
        condemned2::RefreshPlayerMenuInput(ownership_movie);
        Check(condemned2::observed_player_menu,"reopening retained multiplayer lobby restores mouse ownership");
        forbidden_queries={"_root.player.g_PauseMenu"};Click(150,220);
        Check(pulses==std::vector<uint16_t>{input::kA} && properties[object][owner+".m_nFocusIndex"].number==1 && !Calls(".RespondToInput"),
              "each lobby type selects runtime row without duplicating virtual RespondToInput");
        Check(properties[object][owner+".m_LobbyState"].number==0 && Calls(owner+".EnableSelectionList")==size_t(initial_state==1),
              "mouse moves from the player list to lobby buttons through the native selection-list handoff");
        pulse_pending=false;pulses.clear();properties[object][owner+".m_bOptionsOptionDisabled"]=Value::Bool(true);Click(150,220);
        Check(pulses.empty(),"disabled lobby Options row cannot activate");
        properties[object][owner+".m_LobbyState"]=Value::Number(3);forbidden_queries.push_back(owner+".m_mcMenu");Click(150,120);
        Check(pulses.empty(),"read-only lobby settings never expose ordinary lobby rows");
    }
    Reset(false,true);properties[object]["_root.player.MenuIndex"]=Value::Number(9);properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(9);
    const std::string failed="_root.player.g_FailedSelectMenu",failed_clip=failed+".m_mcMenu";
    Menu(failed,failed_clip,{{"reload","reload_leaf"},{"loadSave","load_leaf"},{"leaveGame","leave_leaf"}});
    depths[{object,failed_clip,2-16384}]=failed_clip+".reload_leaf";depths[{object,failed_clip,3-16384}]=failed_clip+".load_leaf";
    depths[{object,failed_clip,4-16384}]=failed_clip+".leave_leaf";Click(150,220);
    Check(properties[object][failed+".m_nFocusIndex"].number==1 && pulses==std::vector<uint16_t>{input::kA},"death menu click selects exact runtime load-save action");
    pulse_pending=false;pulses.clear();properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(1);
    forbidden_queries={failed};Click();Check(pulses.empty(),"inactive death timeline never queries destroyed failed-select owner");
    const std::string create="_root.g_CreateMenu";
    auto create_fixture=[&] {
        Reset();active_context[object]=17;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(142);
        Clip(create+".m_mcMenu");properties[object][create+".menuState"]=Value::String("Modes");
        properties[object][create+".m_nFocusIndex"]=Value::Number(0);properties[object][create+".m_menuFocus"]=Value::Number(4294967295.);
        properties[object][create+".numOptions"]=Value::Number(2);
        Box(create+".m_mcMenu.bumrush_txt",{100,100,400,150},create+".m_mcMenu");
        for(int i=0;i<2;++i) {
            const auto row=create+".optionsStack.m_MC."+std::to_string(i);Clip(row);
            Box(row+".arrow_l",{500.,200.+100*i,550.,250.+100*i},row);
            Box(row+".arrow_r",{600.,200.+100*i,650.,250.+100*i},row);
        }
    };
    create_fixture();dead_clips={create+".optionsStack.m_MC.0",create+".optionsStack.m_MC.1"};Click(620,320);
    Check(pulses.empty() && !Calls("_root.HandleKeyDown"),"removed Create option rows are resolved as dead without public property traversal or activation");
    create_fixture();dead_clips={create+".m_mcMenu"};Click();
    Check(pulses.empty() && !Calls(".SwitchGameMode"),"removed Create menu rejects mouse targets during Back transition");
    create_fixture();Click();
    Check(properties[object][create+".m_nFocusIndex"].number==1 && Calls(".SwitchGameMode")==1 && !Calls(".ChangeOptionFocus") && pulses==std::vector<uint16_t>{input::kY},
          "Create mode click selects through native mode rebuild then Y for settings, never hosts through A");
    create_fixture();Click(620,320);
    Check(properties[object][create+".menuState"].text=="Settings" && properties[object][create+".m_menuFocus"].number==1 &&
          Calls("_root.g_CreateMenu.HandleKeyDown")==1 && Calls("_root.g_CreateMenu.HandleKeyUp")==1 && Calls("_root.HandleKeyDown")==1 && pulses.empty(),
          "Create setting click enters settings through native mode switch and changes selected option");
    auto create_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& c){return c.path=="_root.HandleKeyDown";});
    Check(create_key!=invocations.rend() && create_key->args[0].number==39,"Create right arrow uses native Right");
    Click(520,320);create_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& c){return c.path=="_root.HandleKeyDown";});
    Check(create_key!=invocations.rend() && create_key->args[0].number==37,"Create left arrow uses native Left");
    create_fixture();create_failures=1;Click();
    Check(properties[object][create+".m_nFocusIndex"].number==0 && pulses.empty(),"failed mode rebuild restores prior native mode and prevents activation");
    create_fixture();option_mode_allowed=false;Click(620,320);
    Check(properties[object][create+".menuState"].text=="Modes" && !Calls("_root.HandleKeyDown"),"native refusal to enter settings blocks value changes");
    create_fixture();create_failures=1;Event(MenuMouseKind::Move,620,320);Run();
    Check(properties[object][create+".menuState"].text=="Modes" && properties[object][create+".m_nFocusIndex"].number==0,"failed settings focus restores native original mode");
    create_fixture();properties[object][create+".m_bIsSaving"]=Value::Bool(true);forbidden_queries={create+".m_mcMenu",create+".optionsStack"};Click();
    Check(pulses.empty(),"saving Create state cannot access transitioning row objects");
    Reset();active_context[object]=17;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(143);forbidden_queries={create};Click();
    Check(pulses.empty(),"mismatched Create timeline never queries its inactive owner");
    create_fixture();option_mode_allowed=false;Event(MenuMouseKind::Wheel,620,320,120);Run();
    Check(!Calls("_root.HandleKeyDown") && pulses.empty(),"failed slider focus cannot apply wheel to a different current native option");
    const std::string lobby="_root.player.g_LobbyMenu";
    auto lobby_fixture=[&](int mode) {
        Reset(false,true);properties[object]["_root.player.MenuIndex"]=Value::Number(10);
        properties[object]["_root.player.c_PlayerMenus.Menus_m._currentframe"]=Value::Number(10);
        properties[object][lobby+".m_LobbyType"]=Value::Number(0);properties[object][lobby+".m_LobbyState"]=Value::Number(mode);
        properties[object][lobby+".m_nFocusIndex"]=Value::Number(0);
        properties[object][lobby+".m_CurNumPlayersTeam1"]=Value::Number(1);properties[object][lobby+".m_CurNumPlayersTeam2"]=Value::Number(1);
        properties[object][lobby+".m_RefIdentifier"]=Value::String("PlayerInfoPregame");
        for(int team=1;team<=2;++team) {
            const auto list=lobby+".m_Team"+std::to_string(team)+"List",row=list+".m_MC.0";
            properties[object][list+".m_CurNumVisible"]=Value::Number(1);Clip(row);properties[object][row+"._currentframe"]=Value::Number(1);
            Clip(row+".name_txt",row);properties[object][row+".name_txt._x"]=Value::Number(100);
            properties[object][row+".name_txt._y"]=Value::Number(100*team);
        }
    };
    lobby_fixture(0);Click(150,210);
    Check(properties[object][lobby+".m_LobbyState"].number==1 && properties[object][lobby+".m_nFocusIndex"].number==1 &&
          Calls(".EnablePlayerList")==1 && Calls(".UpdateCursor")>=1 && pulses==std::vector<uint16_t>{input::kA},
          "lobby player click enters native list using combined team offset then activates native context menu");
    lobby_fixture(1);Event(MenuMouseKind::Move,150,210);Run();
    Check(properties[object][lobby+".m_nFocusIndex"].number==1 && !Calls(".EnablePlayerList") && Calls(".UpdateCursor")==1,
          "active player list hover updates cursor without reentering mode");
    lobby_fixture(0);disconnect_player=true;Click(150,210);
    Check(properties[object][lobby+".m_LobbyState"].number==0 && pulses.empty(),"disconnect during cursor resolution never sends A to a replacement native menu");
    lobby_fixture(1);lobby_failures=1;Event(MenuMouseKind::Move,150,210);Run();
    Check(properties[object][lobby+".m_nFocusIndex"].number==0 && Calls(".UpdateCursor")==2,"failed list cursor update restores prior player focus and refreshes it");
    lobby_fixture(1);properties[object][lobby+".m_Team2List.m_CurNumVisible"]=Value::Number(0);Click(150,210);
    Check(pulses.empty() && !Calls(".UpdateCursor"),"stale lobby player slot outside visible stack is inaccessible");
    lobby_fixture(2);properties[object][lobby+".m_PlayerOptionLabels.length"]=Value::Number(4);
    properties[object][lobby+".m_nOptionsFocusIndex"]=Value::Number(0);
    const char* context_labels[]={"return","view","kick","switch teams"};
    for(int i=0;i<4;++i) properties[object][lobby+".m_PlayerOptionLabels."+std::to_string(i)]=Value::String(context_labels[i]);
    const std::string context_panel=lobby+".m_mcBackgroundMenu.playerContextMenus_MC.PlayerOptionsHost_m";
    Clip(context_panel);properties[object][context_panel+"._currentframe"]=Value::Number(1);
    Box(context_panel+".kick_player_txt",{500,200,750,230},context_panel);
    Box(context_panel+".team_select_txt",{500,300,750,330},context_panel);
    forbidden_queries={lobby+".m_mcMenu",lobby+".m_Team1List",lobby+".m_Team2List"};Click(600,210);
    Check(properties[object][lobby+".m_nOptionsFocusIndex"].number==2 && Calls(".PlayPlayerOptionFrame")==1 && pulses==std::vector<uint16_t>{input::kA},
          "player context resolves runtime option order and refreshes native selection frame");
    pulse_pending=false;pulses.clear();properties[object][lobby+".m_bHostsKickOptionDisabled"]=Value::Bool(true);Click(600,210);
    Check(pulses.empty(),"disabled host kick cannot be activated through mouse");
    pulse_pending=false;pulses.clear();Event(MenuMouseKind::Move,100,120);Run();
    Check(properties[object][lobby+".m_nOptionsFocusIndex"].number==1,"unnamed native View text uses authored geometry without querying synthetic depth path");
    lobby_failures=1;Event(MenuMouseKind::Move,600,310);Run();
    Check(properties[object][lobby+".m_nOptionsFocusIndex"].number==1,"failed context frame update rolls back prior option");
    lobby_fixture(0);properties[object][lobby+".isSelectingModel"]=Value::Bool(true);
    const std::string arrows=lobby+".m_mcMenu.lAndRModelArrows_MC";Clip(arrows);
    Box(arrows+".left",{100,100,150,150},arrows);Box(arrows+".right",{300,100,350,150},arrows);
    depths[{object,arrows,1-16384}]=arrows+".left";depths[{object,arrows,3-16384}]=arrows+".right";
    forbidden_queries={lobby+".m_Team1List",lobby+".m_Team2List"};Click(320,120);
    auto cycle_key=std::find_if(invocations.rbegin(),invocations.rend(),[](const auto& c){return c.path=="_root.player.MenuKeyDown";});
    Check(cycle_key!=invocations.rend() && cycle_key->args[0].number==39 && pulses.empty() && !Calls(".UpdateFocus"),
          "active lobby model arrow cycles native selection without switching ordinary or player focus");
    Reset();Main();Event(MenuMouseKind::LeftDown,150,220);Run();
    properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
    Box("_root.c_Prompts.m_RootObject.dialog.down_prompt",{100,200,400,250});Event(MenuMouseKind::LeftUp,150,220);Run();
    Check(pulses.empty(),"modal appearance cancels an older background mouse press before confirmation");
    Reset();Main();Event(MenuMouseKind::RightDown);Run();Menu("_root.g_SingleMenu","_root.g_SingleMenu.m_mcMenu",{{"continue","continue_txt"}});
    Event(MenuMouseKind::RightUp);Run();Check(pulses.empty(),"native context change cancels a held right-click before it can Back out of the new menu");
    const std::string tutorial_clip="_root.player.c_PlayerTutorialScreen.tutorial_m_cont",tutorial_button=tutorial_clip+".b_prompt";
    auto tutorial_fixture=[&](int frame) {
        Reset(false,true);Clip(tutorial_clip);properties[object][tutorial_clip+"._currentframe"]=Value::Number(frame);
        properties[object][tutorial_clip+"._x"]=Value::Number(640);properties[object][tutorial_clip+"._y"]=Value::Number(720);
        Box(tutorial_button,{550,630,590,670},tutorial_clip);
    };
    tutorial_fixture(5);Click(750,650);Check(pulses==std::vector<uint16_t>{input::kB},"authored tutorial Dismiss caption activates native B");
    tutorial_fixture(5);Event(MenuMouseKind::LeftDown,750,650);Event(MenuMouseKind::LeftUp,570,650);Run();
    Check(pulses==std::vector<uint16_t>{input::kB},"tutorial caption press and button icon release share one native dismissal target");
    tutorial_fixture(5);Click(750,600);Check(pulses.empty(),"tutorial background outside caption and icon does not dismiss");
    tutorial_fixture(1);Click(750,650);Check(pulses.empty(),"tutorial caption cannot hit before its authored frame5 placement");
    tutorial_fixture(5);properties[object][tutorial_button+"._visible"]=Value::Bool(false);Click(750,650);
    Check(pulses.empty(),"hidden tutorial prompt prevents caption dismissal");
    Reset();Main();bad_stack=true;Event(MenuMouseKind::LeftDown);Run();Check(!consumes,"uncommitted query stack cannot consume input");
    Check(!gameplay_refreshes,"invalid native movie cannot refresh gameplay state");
    const std::string quit_owner="_root.g_MainMenu",quit_menu="_root.Menu_main_m.StartMenuText",quit_row=quit_menu+".Main_Exit_MC";
    const std::string quit_labels=quit_owner+".m_FrameLabels",quit_ready=quit_owner+"._c2DesktopQuitReady";
    auto quit_fixture=[&] {
        Reset();Clip("_root.Menu_main_m");Clip(quit_menu,"_root.Menu_main_m");
        properties[object]["_root.allowUserInput"]=Value::Bool(true);
        properties[object][quit_labels+".length"]=Value::Number(6);
        properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(0);
        properties[object]["_root.c_Prompts.m_RootObject.toolTip._visible"]=Value::Bool(true);
        properties[object]["_root.c_Prompts.m_RootObject.toolTip.txt.text"]=Value::String("#IDS_SINGLEPLAYER_TOOLTIP");
        const char* stock[]={"singleplayer","multiplayer","instantaction","fightclub","options","extras"};
        for(int i=0;i<6;++i) properties[object][quit_labels+"."+std::to_string(i)]=Value::String(stock[i]);
    };
    auto update_quit=[&](uint32_t id=object) {
        PPCContext context{};context.r[1]=top;context.r[3]=id;const auto before=context;Movie movie(context,id);
        condemned2::UpdateMainMenuQuit(movie);
        Check(std::memcmp(&context,&before,sizeof(context))==0,"Quit row preparation preserves guest display context");
    };
    auto quit_key=[&](uint32_t key,bool consumed) {
        PPCContext context;std::memset(&context,0x31,sizeof(context));context.r[1]=top;context.r[3]=object;context.r[4]=key;
        const auto before=context;const auto old_originals=native_key_originals,old_requests=desktop_requests;
        sub_8221A630(context,kernel::g_base);
        auto after=before;after.r[3]=consumed?1:0xA630;
        Check(std::memcmp(&context,&after,sizeof(context))==0,"Quit dispatch preserves all registers except its documented result");
        Check(native_key_originals==old_originals+!consumed && desktop_requests==old_requests+consumed,
              "only verified Exit Enter consumes original native handler and requests host shutdown");
        if(!consumed) Check(std::memcmp(&original_key_context,&before,sizeof(before))==0,"original key handler receives completely untouched input context once");
    };
    auto unavailable_key=[&](uint32_t key,bool consumed) {
        PPCContext context;std::memset(&context,0x52,sizeof(context));context.r[1]=top;context.r[3]=object;context.r[4]=key;
        const auto before=context;const auto old_originals=native_key_originals,old_requests=desktop_requests;
        sub_8221A630(context,kernel::g_base);
        auto after=before;after.r[3]=consumed?1:0xA630;
        Check(std::memcmp(&context,&after,sizeof(context))==0,"main-menu availability dispatch preserves all registers except its documented result");
        Check(native_key_originals==old_originals+!consumed && desktop_requests==old_requests,
              "availability routing consumes only the intended native action without requesting desktop exit");
        if(!consumed) Check(std::memcmp(&original_key_context,&before,sizeof(before))==0,"unmodified native main-menu key reaches original handler exactly once");
    };
    auto availability_fixture=[&](int focus=2) {
        quit_fixture();properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(focus);
        const char* clips[]={"Main_SinglePlayer_MC","Main_MultiPlayer_MC","Main_InstantAction_MC","Main_FightClub_MC","Main_Options_MC","Main_Extras_MC"};
        for(const auto* clip:clips) {
            const std::string row=quit_owner+".m_mcMenu."+clip;Clip(row);
            properties[object][row+".onEnterFrame"]=Value::String("stock animation");
            properties[object][row+".baseText_MC.label_Txt.textColor"]=Value::Number(0xFFFFFF);
        }
        Clip("_root.Menu_main_m.mainMenuDisplay_MC","_root.Menu_main_m");
        Clip(unavailable_slide,"_root.Menu_main_m.mainMenuDisplay_MC");Clip(unavailable_preview,unavailable_slide);
        properties[object][std::string(unavailable_slide)+".displayState"]=Value::String("static");
        properties[object][std::string(unavailable_slide)+".m_sFrameName"]=properties[object][quit_labels+"."+std::to_string(focus)];
    };
    const std::string filter_prompt="_root.c_Prompts.m_RootObject.left_prompt_left";
    const std::string select_prompt="_root.c_Prompts.m_RootObject.left_prompt";
    auto filter_fixture=[&](int focus=2) {
        availability_fixture(focus);Clip(filter_prompt);Clip(select_prompt);
        properties[object][filter_prompt+".txt.text"]=Value::String("#ScreenMulti_FiltersTab");
        properties[object][filter_prompt+".y_icon._visible"]=Value::Bool(true);
    };
    auto filter_draw=[&](bool during,bool after) {
        PPCContext context{};context.r[1]=top;context.r[3]=object;const auto before=context;Movie movie(context,object);
        {
            condemned2::MainMenuAvailabilityDraw scope(movie);
            Check(bool(properties[object][filter_prompt+"._visible"].number)==during,"Filters visibility is scoped to the correct native draw");
            Check(properties[object][select_prompt+"._visible"].number && properties[object][filter_prompt+".y_icon._visible"].number,
                  "Filters suppression leaves Select and authored glyph state unchanged");
        }
        Check(bool(properties[object][filter_prompt+"._visible"].number)==after,"Filters native visibility is restored after drawing");
        Check(std::memcmp(&context,&before,sizeof(context))==0,"Filters draw preserves guest context");
    };
    for(const char* text:{"#ScreenMulti_FiltersTab","Filters"}) {
        filter_fixture();properties[object][filter_prompt+".txt.text"]=Value::String(text);
        filter_draw(false,true);filter_draw(false,true);
        Check(properties[object][filter_prompt+".txt.text"].text==text,"Filters caption remains native for later menu contexts");
    }
    filter_fixture();rex_online=true;filter_draw(true,true);
    for(int focus:{0,1,3,4,5,6}){filter_fixture(focus);filter_draw(true,true);}
    filter_fixture();properties[object][quit_labels+".2"]=Value::String("other");filter_draw(true,true);
    filter_fixture();properties[object][filter_prompt+".txt.text"]=Value::String("Other action");filter_draw(true,true);
    filter_fixture();properties[object].erase(filter_prompt+".txt.text");filter_draw(true,true);
    filter_fixture();properties[object][filter_prompt+"._visible"]=Value::Bool(false);filter_draw(false,false);
    filter_fixture();fail_set_path=filter_prompt+"._visible";filter_draw(true,true);
    filter_fixture();{
        PPCContext context{};context.r[1]=top;Movie movie(context,object);
        {condemned2::MainMenuAvailabilityDraw scope(movie);dead_clips={filter_prompt};}
        Check(!properties[object][filter_prompt+"._visible"].number,"destroyed Filters clip is not accessed during restoration");
    }
    for(int focus:{2}) {
        availability_fixture(focus);update_quit();
        for(const char* clip:{"Main_InstantAction_MC"}) {
            const std::string row=quit_owner+".m_mcMenu."+clip;
            Check(properties[object][row+"._alpha"].number==30 && properties[object][row+".baseText_MC.label_Txt.textColor"].number==0x888888 &&
                  properties[object][row+".onEnterFrame"].text=="stock animation","online-only Instant Action stays dim while original row animation handlers remain intact");
        }
        for(const char* clip:{"Main_SinglePlayer_MC","Main_MultiPlayer_MC","Main_FightClub_MC","Main_Options_MC","Main_Extras_MC"}) {
            const std::string row=quit_owner+".m_mcMenu."+clip;
            Check(properties[object][row+"._alpha"].number==100 && properties[object][row+".baseText_MC.label_Txt.textColor"].number==0xFFFFFF,
                  "available main-menu row styling is unchanged");
        }
        update_quit();
        Check(Calls(unavailable_preview+".attachMovie")==0,"Instant Action never creates a TBD placeholder");
        properties[object][quit_owner+".m_mcMenu.Main_InstantAction_MC._alpha"]=Value::Number(100);update_quit();
        Check(properties[object][quit_owner+".m_mcMenu.Main_InstantAction_MC._alpha"].number==30,"native per-frame selected-row alpha is corrected before drawing");
        Check(resolved_values==released_values && kernel::R32(clip_node)==3,"availability lifecycle balances native MovieClip and interned string references");
    }
    availability_fixture();update_quit();rex_online=true;update_quit();
    Check(properties[object][quit_owner+".m_mcMenu.Main_InstantAction_MC._alpha"].number==100&&
          properties[object][quit_owner+".m_mcMenu.Main_InstantAction_MC.baseText_MC.label_Txt.textColor"].number==0xFFFFFF&&
          !properties[object][unavailable_label+"._visible"].number,"connected LIVE restores authored Instant Action appearance and removes TBD");
    unavailable_key(13,false);unavailable_key(16,false);
    rex_online=false;update_quit();unavailable_key(13,true);
    Check(properties[object][quit_owner+".m_mcMenu.Main_InstantAction_MC._alpha"].number==30,"connection loss blocks and dims Instant Action again");
    for(int focus:{1,2,3}) {
        quit_fixture();properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(focus);
        unavailable_key(13,focus!=3);
        Check(Calls("_root.StartMultiplayerMenu")==size_t(focus==1),"only Multiplayer uses native entry; Fight Club keeps native unlock checks");
        unavailable_key(16,focus==2);
        for(uint32_t key:{27u,38u,40u,32u}) unavailable_key(key,false);
        properties[object][quit_labels+"."+std::to_string(focus)]=Value::String("unexpected");
        unavailable_key(13,false);unavailable_key(16,false);
    }
    availability_fixture(1);unavailable_key(13,true);
    std::vector<std::string> entry_calls;
    for(const auto& call:invocations)
        if(call.path.starts_with("_root.objAudioManager.")||call.path=="_root.StartMultiplayerMenu")entry_calls.push_back(call.path);
    Check(entry_calls==std::vector<std::string>{"_root.objAudioManager.playInputSelectSnd",
          "_root.objAudioManager.stopMainMenuBGAudio","_root.StartMultiplayerMenu"},
          "offline entry preserves native selection audio and invokes the complete multiplayer entry once in order");
    for(const char* failure:{"_root.objAudioManager.stopMainMenuBGAudio","_root.StartMultiplayerMenu"}) {
        availability_fixture(1);fail_invoke_path=failure;unavailable_key(13,true);
        const bool start_failed=std::string(failure)=="_root.StartMultiplayerMenu";
        Check(Calls("_root.StartMultiplayerMenu")==size_t(start_failed)&&
              Calls("_root.objAudioManager.startMainMenuBGAudio")==size_t(start_failed),
              "failed native offline entry is consumed without online fallback and restores stopped main-menu ambience");
    }
    availability_fixture(1);fail_invoke_path="_root.StartMultiplayerMenu";failed_entry_leaves_main=true;
    unavailable_key(13,true);
    Check(!Calls("_root.objAudioManager.startMainMenuBGAudio"),"entry failure after a native state change never queries the old main owner or restarts its ambience");
    const std::string multi_owner="_root.g_MultiMenu";
    const std::string multi_clip="_root.Menu_main_m.multiMenuS1_MC.theMenu_MC";
    auto offline_multiplayer_fixture=[&](double focus=0) {
        Reset();active_context[object]=5;
        properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(131);
        properties[object]["_root.allowUserInput"]=Value::Bool(true);
        Clip("_root.Menu_main_m");Clip("_root.Menu_main_m.multiMenuS1_MC","_root.Menu_main_m");
        Clip(multi_clip,"_root.Menu_main_m.multiMenuS1_MC");
        properties[object][multi_owner+".m_FrameLabels.0"]=Value::String("xboxlive");
        properties[object][multi_owner+".m_FrameLabels.1"]=Value::String("systemlink");
        properties[object][multi_owner+".m_nFocusIndex"]=Value::Number(focus);
        for(const char* field:{"Host_txt","Host_txt2","Join_txt","Join_txt2"})
            properties[object][multi_owner+".m_mcMenu."+field+"._alpha"]=Value::Number(100);
        forbidden_queries={quit_owner};
    };
    offline_multiplayer_fixture();update_quit();unavailable_key(13,true);
    for(const char* field:{"Host_txt","Host_txt2"})
        Check(properties[object][multi_owner+".m_mcMenu."+field+"._alpha"].number==30,"only online Xbox Live text layers stay dim");
    for(const char* field:{"Join_txt","Join_txt2"})
        Check(properties[object][multi_owner+".m_mcMenu."+field+"._alpha"].number==100,"System Link keeps native enabled styling");
    rex_online=true;update_quit();unavailable_key(13,false);
    for(const char* field:{"Host_txt","Host_txt2","Join_txt","Join_txt2"})
        Check(properties[object][multi_owner+".m_mcMenu."+field+"._alpha"].number==100,"connected LIVE restores Xbox Live and preserves System Link styling");
    rex_online=false;update_quit();unavailable_key(13,true);
    for(uint32_t key:{16u,27u,32u,37u,38u,39u,40u})unavailable_key(key,false);
    offline_multiplayer_fixture(1);update_quit();unavailable_key(13,false);
    Check(!Calls("_root.StartMultiplayerMenu")&&!Calls("_root.StartSystemLinkMenu"),
          "System Link selection reaches the original native cable check and LAN-only entry without direct hosting");
    for(double focus:{-1.,0.5,2.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
        offline_multiplayer_fixture(focus);unavailable_key(13,false);
    }
    for(const char* label_index:{"0","1"}) {
        offline_multiplayer_fixture();properties[object][multi_owner+".m_FrameLabels."+label_index]=Value::String("unexpected");
        unavailable_key(13,false);unavailable_key(27,false);update_quit();
        Check(properties[object][multi_owner+".m_mcMenu.Host_txt._alpha"].number==100,
              "unknown multiplayer layout receives no guessed online block or styling");
    }
    for(int guard=0;guard<14;++guard) {
        offline_multiplayer_fixture();
        if(guard==0) {kernel::W32(0x82936328,2);forbidden_queries.push_back(multi_owner);}
        if(guard==1) {kernel::W8(0x829363E4,1);forbidden_queries.push_back(multi_owner);}
        if(guard==2) {kernel::W8(0x829361D8,1);forbidden_queries.push_back(multi_owner);}
        if(guard==3) {active_context[object]=10;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(133);forbidden_queries.push_back(multi_owner);}
        if(guard==4) properties[object]["_root.allowUserInput"]=Value::Bool(false);
        if(guard==5) properties[object][multi_clip+"._visible"]=Value::Bool(false);
        if(guard==6) properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==7) properties[object][multi_owner+".m_bIsMessageBoxVisible"]=Value::Bool(true);
        if(guard==8) properties[object][multi_owner+".m_bNoEthernetMessageBoxVisible"]=Value::Bool(true);
        if(guard==9) properties[object][multi_owner+".m_bQueryingMPAllowed"]=Value::Bool(true);
        if(guard==10) {properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(132);forbidden_queries.push_back(multi_owner);}
        if(guard==11) properties[object]["_root.Menu_main_m.multiMenuS1_MC._alpha"]=Value::Number(0);
        if(guard==12) Clip("_root.c_Prompts.m_RootObject.as_dialog.down_prompt");
        if(guard==13) bad_frontend=true;
        unavailable_key(13,false);update_quit();
        Check(properties[object][multi_owner+".m_mcMenu.Host_txt._alpha"].number==100,
              "inactive, modal, hidden, loading and mismatched multiplayer frames retain native input and styling");
    }
    for(double focus:{-1.,0.,1.5,4.,5.,7.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
        quit_fixture();properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(focus);
        unavailable_key(13,false);unavailable_key(16,false);
    }
    for(int focus:{1,2,3}) {
        Reset();AuthoredMain();Clip(quit_menu,"_root.Menu_main_m");properties[object]["_root.allowUserInput"]=Value::Bool(true);
        const int y=int(std::round(31.65+81.35+(19.75+59.4*focus-14.75+24.625)*1.0002593994140625));
        Click(199,y);
        Check(properties[object][quit_owner+".m_nFocusIndex"].number==focus && pulses==std::vector<uint16_t>{input::kA},
              "mouse focuses a mode and routes activation through the normal deferred A event");
        unavailable_key(13,focus!=3);
        Check(Calls("_root.StartMultiplayerMenu")==size_t(focus==1),"mouse opens the offline menu through the same guarded native entry");
    }
    for(int focus:{1,2})for(int guard=0;guard<10;++guard) {
        filter_fixture(focus);
        if(guard==0) { kernel::W32(0x82936328,2);forbidden_queries={quit_owner}; }
        if(guard==1) { kernel::W8(0x829363E4,1);forbidden_queries={quit_owner}; }
        if(guard==2) { kernel::W8(0x829361D8,1);forbidden_queries={quit_owner}; }
        if(guard==3) { active_context[object]=25;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(145);forbidden_queries={quit_owner}; }
        if(guard==4) properties[object]["_root.allowUserInput"]=Value::Bool(false);
        if(guard==5) properties[object][quit_menu+"._visible"]=Value::Bool(false);
        if(guard==6) properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==7) properties[object][quit_owner+".m_bIsMessageBoxVisible"]=Value::Bool(true);
        if(guard==8) properties[object]["_global.CMainMenu.m_FilterScreen"]=Value::Bool(true);
        if(guard==9) bad_frontend=true;
        unavailable_key(13,false);unavailable_key(16,false);filter_draw(true,true);
    }
    quit_fixture();update_quit();
    Check(properties[object][quit_labels+".length"].number==7 && properties[object][quit_labels+".6"].text=="exit" && properties[object][quit_ready].number==1 && Calls(".attachMovie")==1,
          "native Quit row appends exactly one exit label after complete attachment");
    Check(properties[object][quit_row+"._x"].number==130.05 && properties[object][quit_row+"._y"].number==376.15 && properties[object][quit_row+"._visible"].number==1,
          "native Quit row uses original contiguous menu position and becomes visible");
    for(const char* field:{".theLabel",".baseText_MC.label_Txt.text",".degradedText_1_MC.mask_Txt.text",".degradedText_2_MC.mask_Txt.text"})
        Check(properties[object][quit_row+field].text=="Quit to Desktop","every original Quit text layer has exact desktop label");
    auto append_at=std::find_if(assignments.begin(),assignments.end(),[&](const auto& a){return a.first==quit_labels+".6";});
    auto last_text=std::find_if(assignments.begin(),assignments.end(),[&](const auto& a){return a.first==quit_row+".degradedText_2_MC.mask_Txt.text";});
    Check(last_text!=assignments.end() && append_at!=assignments.end() && last_text<append_at,"native action is exposed only after foreground and both masks are initialized");
    update_quit();properties[other_object]=properties[object];update_quit(other_object);
    Check(Calls(".attachMovie")==1,"actual movie marker prevents duplicate row attachment across wrapper aliases");
    properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(6);update_quit();update_quit();
    Check(Calls(".displayToolTip")==1 && desktop_requests==0,"Exit hover replaces retail custom-level tooltip once without quitting");
    const std::string tooltip_text="_root.c_Prompts.m_RootObject.toolTip.txt.text",tooltip_visible="_root.c_Prompts.m_RootObject.toolTip._visible";
    properties[object][tooltip_text]=Value::String("Custom levels are for development only.");update_quit();
    Check(Calls(".displayToolTip")==2 && properties[object][tooltip_text].text=="Quit to the desktop",
          "late native tooltip overwrite is corrected while focus remains on Exit");
    update_quit();Check(Calls(".displayToolTip")==2,"correct Exit tooltip is not reset on subsequent frames");
    properties[object][tooltip_text]=Value::String("Quit to the desktop");update_quit();
    Check(Calls(".displayToolTip")==2,"correct localized Exit tooltip is not reset each frame");
    properties[object][tooltip_visible]=Value::Bool(false);update_quit();
    Check(Calls(".displayToolTip")==3 && properties[object][tooltip_visible].number==1,"hidden Exit tooltip is restored even when its text was correct");
    properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(0);properties[object][tooltip_text]=Value::String("#IDS_SINGLEPLAYER_TOOLTIP");update_quit();
    Check(Calls(".displayToolTip")==3 && properties[object][tooltip_text].text=="#IDS_SINGLEPLAYER_TOOLTIP","stock row tooltip remains controlled by native menu");
    properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(6);update_quit();
    Check(Calls(".displayToolTip")==4,"returning to Exit refreshes tooltip after stock row focus");
    quit_key(13,true);desktop_request_ok=false;quit_key(13,true);
    Check(native_key_originals==0,"failed desktop close is consumed and never falls through to retail custom levels");
    for(uint32_t key:{27u,38u,40u,32u}) quit_key(key,false);
    for(int i=0;i<6;++i) {
        properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(i);
        if(i==1||i==2)unavailable_key(13,true);else quit_key(13,false);
    }
    properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(6);properties[object][quit_labels+".6"]=Value::String("customlevel");quit_key(13,false);
    quit_fixture();properties[object][quit_labels+".1"]=Value::String("changed");update_quit();
    Check(!Calls(".attachMovie") && properties[object][quit_labels+".length"].number==6,"unexpected stock label layout cannot receive a guessed appended action");
    quit_fixture();attach_ok=false;forbidden_queries={quit_row};update_quit();
    Check(Calls(".attachMovie")==1 && properties[object][quit_labels+".length"].number==6,"failed native row attachment never queries nonexistent row children");
    quit_fixture();next_depth=NAN;update_quit();Check(!Calls(".attachMovie"),"nonfinite native depth cannot attach a row");
    for(const std::string& failed_field:std::vector<std::string>{quit_row+".baseText_MC.label_Txt.text",quit_row+".degradedText_2_MC.mask_Txt.text",quit_ready}) {
        quit_fixture();fail_set_path=failed_field;update_quit();
        Check(properties[object][quit_labels+".length"].number==6 && properties[object][quit_ready].number==0 && Calls(".removeMovieClip")==1,
              "failed Quit initialization removes incomplete clip and restores stock menu length");
        update_quit();Check(properties[object][quit_ready].number==1 && Calls(".attachMovie")==2,"rolled-back native row installation can retry safely");
    }
    quit_fixture();attached_frame="customlevel";for(int i=0;i<4;++i)update_quit();
    Check(Calls(".attachMovie")==3 && Calls(".removeMovieClip")==3 && properties[object][quit_labels+".length"].number==6,
          "unexpected row constructor frame rolls back and bounds retries to three");
    for(int guard=0;guard<10;++guard) {
        quit_fixture();update_quit();properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(6);
        if(guard==0) { kernel::W32(0x82936328,2);forbidden_queries={quit_owner}; }
        if(guard==1) { kernel::W8(0x829363E4,1);forbidden_queries={quit_owner}; }
        if(guard==2) { kernel::W8(0x829361D8,1);forbidden_queries={quit_owner}; }
        if(guard==3) { active_context[object]=25;properties[object]["_root.Menu_main_m._currentframe"]=Value::Number(145);forbidden_queries={quit_owner}; }
        if(guard==4) properties[object]["_root.allowUserInput"]=Value::Bool(false);
        if(guard==5) properties[object][quit_menu+"._visible"]=Value::Bool(false);
        if(guard==6) properties[object]["_root.objMonolithGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==7) properties[object][quit_owner+".m_bIsMessageBoxVisible"]=Value::Bool(true);
        if(guard==8) properties[object]["_global.CMainMenu.m_FilterScreen"]=Value::Bool(true);
        if(guard==9) bad_frontend=true;
        quit_key(13,false);
        const auto attachments=Calls(".attachMovie"),requests=desktop_requests;update_quit();
        Check(Calls(".attachMovie")==attachments && desktop_requests==requests,"inactive, transitioning, hidden, modal, loading or attract menu cannot install or activate Quit");
    }
    quit_fixture();update_quit();properties[object][quit_owner+".m_nFocusIndex"]=Value::Number(6);bad_stack=true;quit_key(13,false);
    const std::string forensic_owner="_root.player.c_PlayerEvidence",forensic_list=forensic_owner+".EvidenceList_m";
    const std::string forensic_choices=forensic_list+".EVDLIST_List_mc";
    auto forensic_fixture=[&] {
        Reset(false,true);kernel::W32(0x82936328,2);
        properties[object]["_root.player"]=Value::String("[object Object]");
        properties[object]["_root.player.current_Hudstate"]=Value::Number(9);
        properties[object]["_root.player.MinIndex"]=Value::Number(0);
        properties[object]["_root.player.MaxIndex"]=Value::Number(2);
        properties[object]["_root.player.FocusIndex"]=Value::Number(0);
        properties[object][forensic_owner+".SelectionMode"]=Value::Number(1);
        properties[object][forensic_owner+".b_isSubmittingEvidence"]=Value::Bool(false);
        properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(false);
        Clip(forensic_owner);Clip(forensic_list,forensic_owner);Clip(forensic_choices,forensic_list);
        Clip(forensic_choices+".evd_items",forensic_choices);Clip(forensic_choices+".EVD_Select",forensic_choices);
        for(int i=1;i<=3;++i)Clip(forensic_choices+".evd_items.item"+std::to_string(i),forensic_choices+".evd_items");
    };
    auto forensic_state=[&](bool owned,bool active,uint32_t id=object) {
        PPCContext query{};query.r[1]=top;query.r[3]=id;const auto before=query;
        const auto old_assignments=assignments.size(),old_calls=invocations.size();Movie current(query,id);
        const auto result=condemned2::ReadForensicQuestionState(current);
        Check(result.owned==owned && result.active==active,"native forensic question ownership and active state match the authoritative UI context");
        Check(std::memcmp(&query,&before,sizeof(query))==0 && assignments.size()==old_assignments && invocations.size()==old_calls,
              "forensic eligibility only reads native state without dispatching actions or changing guest registers");
        Check(resolved_values==released_values && kernel::R32(clip_node)==3,"forensic eligibility releases all temporary native clip and string references");
    };
    forensic_fixture();forensic_state(true,true);forensic_state(false,false,other_object);
    for(int focus:{1,2}) { properties[object]["_root.player.FocusIndex"]=Value::Number(focus);forensic_state(true,true); }
    forensic_fixture();properties[object]["_root.player.MaxIndex"]=Value::Number(0);forensic_state(true,true);
    Check(!properties[object].contains(forensic_choices+".EVD_Scroll._visible"),"a one-choice question remains eligible without a Scroll group");
    for(int guard=0;guard<10;++guard) {
        forensic_fixture();
        if(guard==0)kernel::W32(0x82936328,1);
        if(guard==1)kernel::W8(0x829363E4,1);
        if(guard==2)kernel::W32(0x829363CC,1);
        if(guard==3)kernel::W8(0x829361D8,1);
        if(guard==4)properties[object]["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==5)properties[object]["_root.player.current_Hudstate"]=Value::Number(6);
        if(guard==6)properties[object][forensic_owner+".b_isSubmittingEvidence"]=Value::Bool(true);
        if(guard==7)properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==8) { Clip("_root.player.c_PlayerTutorialScreen");Clip("_root.player.c_PlayerTutorialScreen.tutorial_m_cont"); }
        if(guard==9)bad_frontend=true;
        forensic_state(true,false);
    }
    forensic_fixture();Clip("_root.player.c_PlayerTutorialScreen");properties[object]["_root.player.c_PlayerTutorialScreen._alpha"]=Value::Number(0);
    forensic_state(true,true);
    forensic_fixture();Clip("_root.player.c_PlayerTutorialScreen");forensic_state(true,true);
    for(const auto& flag:std::vector<std::string>{forensic_owner+".b_isSubmittingEvidence","_root.player.objGlobalEvents.m_bMessageBoxEnabled"}) {
        forensic_fixture();properties[object].erase(flag);forensic_state(true,false);
        forensic_fixture();properties[object][flag]=Value::Number(0);forensic_state(true,false);
    }
    for(double mode:{0.,2.,3.,1.5,std::numeric_limits<double>::quiet_NaN()}) {
        forensic_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);forensic_state(true,false);
    }
    for(const auto& [field,value]:std::vector<std::pair<std::string,double>>{{"MinIndex",1},{"MaxIndex",-1},{"MaxIndex",5},{"MaxIndex",1.5},
            {"MaxIndex",std::numeric_limits<double>::infinity()},{"FocusIndex",-1},{"FocusIndex",3},{"FocusIndex",.5},
            {"FocusIndex",std::numeric_limits<double>::quiet_NaN()}}) {
        forensic_fixture();properties[object]["_root.player."+field]=Value::Number(value);forensic_state(true,false);
    }
    for(const std::string& path:std::vector<std::string>{"_root",forensic_owner,forensic_list,forensic_choices,forensic_choices+".evd_items",
            forensic_choices+".EVD_Select",forensic_choices+".evd_items.item1"}) {
        forensic_fixture();properties[object][path+"._visible"]=Value::Bool(false);forensic_state(true,false);
        forensic_fixture();properties[object][path+"._alpha"]=Value::Number(0);forensic_state(true,false);
        forensic_fixture();dead_clips={path};forensic_state(path!="_root",false);
    }
    forensic_fixture();properties[object].erase("_root.player");forensic_state(false,false);
    forensic_fixture();bad_stack=true;forensic_state(false,false);
    const std::string forensic_hud="_root.player.c_PlayerHUD",forensic_hud_root=forensic_hud+".m_Root";
    const std::string forensic_hint=forensic_hud_root+".m_forensicHintbox",forensic_lt=forensic_owner+".LTriggerPrompt";
    const std::string forensic_tutorial="_root.player.c_PlayerTutorialScreen";
    auto forensic_action_fixture=[&](bool dismiss=false) {
        forensic_fixture();
        std::erase_if(properties[object],[&](const auto& entry){return entry.first.starts_with(forensic_list);});
        properties[object][forensic_owner+".SelectionMode"]=Value::Number(0);
        properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(true);
        properties[object][forensic_hud+".suppressActivation"]=Value::Bool(dismiss);
        Clip(forensic_hud);Clip(forensic_hud_root,forensic_hud);Clip(forensic_hint,forensic_hud_root);
        Clip(forensic_hint+".b_prompt",forensic_hint);Clip(forensic_lt,forensic_owner);Clip(forensic_lt+".LTrigger",forensic_lt);
        properties[object][forensic_hint+"._visible"]=Value::Bool(dismiss);
        properties[object][forensic_lt+"._visible"]=Value::Bool(!dismiss);
    };
    auto forensic_actions=[&](bool examine,bool dismiss,uint32_t id=object,int aiming=-1,int submit=-1) {
        PPCContext query{};query.r[1]=top;query.r[3]=id;const auto before=query;
        const auto old_assignments=assignments.size(),old_calls=invocations.size();Movie current(query,id);
        const auto result=condemned2::ReadForensicExamineState(current);
        Check(result.examine==examine && result.dismiss==dismiss,"authored Examine and blocking Continue eligibility remain separate");
        if(aiming>=0)Check(result.aiming==bool(aiming),"native examination hold eligibility follows the semantic evidence phase rather than prompt visibility");
        if(submit>=0)Check(result.submit==bool(submit),"visible native Submit glyph qualifies independently of examination activation");
        Check(std::memcmp(&query,&before,sizeof(query))==0 && assignments.size()==old_assignments && invocations.size()==old_calls,
              "forensic action eligibility never dispatches input, changes native properties or clobbers guest registers");
        Check(resolved_values==released_values && kernel::R32(clip_node)==3,"forensic action eligibility balances native temporary references");
    };
    forensic_action_fixture();forensic_actions(true,false);forensic_actions(false,false,other_object);
    Check(!properties[object].contains(forensic_choices+"._visible"),"Examine works without a question list or selected answer");
    forensic_action_fixture(true);forensic_actions(false,true);
    properties[object][forensic_lt+"._visible"]=Value::Bool(true);forensic_actions(true,true,object,0);
    properties[object][forensic_lt+"._visible"]=Value::Bool(false);
    properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(false);forensic_actions(false,true);
    properties[object][forensic_owner+".SelectionMode"]=Value::Number(1);forensic_actions(false,true);
    // HUD captions have a different owner from the evidence prompt; hiding those does not disable Examine.
    forensic_action_fixture();properties[object][forensic_hud+"._visible"]=Value::Bool(false);forensic_actions(true,false);
    for(bool dismiss:{false,true}) {
        for(int guard=0;guard<15;++guard) {
            forensic_action_fixture(dismiss);
            if(guard==0)kernel::W32(0x82936328,1);
            if(guard==1)kernel::W8(0x829363E4,1);
            if(guard==2)kernel::W32(0x829363CC,1);
            if(guard==3)kernel::W8(0x829361D8,1);
            if(guard==4)properties[object]["_root.player.current_Hudstate"]=Value::Number(1);
            if(guard==5)properties[object]["_root.player.current_Hudstate"]=Value::Number(6);
            if(guard==6)properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
            if(guard==7){Clip(forensic_tutorial);Clip(forensic_tutorial+".tutorial_m_cont",forensic_tutorial);}
            if(guard==8)bad_frontend=true;
            if(guard==9)properties[object].erase("_root.player");
            if(guard==10)properties[object]["_root.player"]=Value::Bool(true);
            if(guard==11)bad_stack=true;
            if(guard==12)Clip(forensic_hud_root+".menu_overlay");
            if(guard==13){Clip(forensic_hud_root+".menu_overlay");properties[object][forensic_hud_root+".menu_overlay._alpha"]=Value::Number(0);}
            if(guard==14)properties[object].erase("_root.player.current_Hudstate");
            forensic_actions(false,false);
        }
        for(const auto& flag:std::vector<std::string>{forensic_hud+".suppressActivation","_root.player.objGlobalEvents.m_bMessageBoxEnabled"}) {
            const bool visible_examine=!dismiss&&flag==forensic_hud+".suppressActivation";
            forensic_action_fixture(dismiss);properties[object].erase(flag);forensic_actions(visible_examine,false,object,0);
            forensic_action_fixture(dismiss);properties[object][flag]=Value::Number(dismiss?1:0);forensic_actions(visible_examine,false,object,0);
        }
        for(const auto& path:std::vector<std::string>{"_root",dismiss?forensic_hud:forensic_owner,
                dismiss?forensic_hud_root:forensic_lt,dismiss?forensic_hint:forensic_lt+".LTrigger"}) {
            forensic_action_fixture(dismiss);properties[object][path+"._visible"]=Value::Bool(false);forensic_actions(false,false);
            forensic_action_fixture(dismiss);properties[object][path+"._alpha"]=Value::Number(0);forensic_actions(false,false);
            forensic_action_fixture(dismiss);properties[object].erase(path+"._alpha");forensic_actions(false,false);
            forensic_action_fixture(dismiss);dead_clips={path};forensic_actions(false,false);
        }
        forensic_action_fixture(dismiss);Clip(forensic_tutorial);Clip(forensic_tutorial+".tutorial_m_cont",forensic_tutorial);
        properties[object][forensic_tutorial+"._visible"]=Value::Bool(false);forensic_actions(!dismiss,dismiss);
        forensic_action_fixture(dismiss);Clip(forensic_hud_root+".menu_overlay");dead_clips={forensic_hud_root+".menu_overlay"};
        forensic_actions(!dismiss,dismiss);
    }
    for(double mode:{1.,2.,3.,.5,std::numeric_limits<double>::quiet_NaN()}) {
        forensic_action_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);forensic_actions(true,false);
    }
    for(const auto& flag:std::vector<std::string>{forensic_owner+".EvidenceMode",forensic_owner+".b_isSubmittingEvidence"}) {
        forensic_action_fixture();properties[object].erase(flag);forensic_actions(true,false,object,0);
        forensic_action_fixture();properties[object][flag]=Value::Number(0);forensic_actions(true,false,object,0);
    }
    forensic_action_fixture();properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(false);forensic_actions(true,false,object,0);
    forensic_action_fixture();properties[object][forensic_owner+".b_isSubmittingEvidence"]=Value::Bool(true);forensic_actions(true,false,object,1);
    forensic_action_fixture();properties[object][forensic_hud+".suppressActivation"]=Value::Bool(true);forensic_actions(true,false,object,0);
    forensic_action_fixture(true);properties[object][forensic_hud+".suppressActivation"]=Value::Bool(false);forensic_actions(false,false);
    for(int guard=0;guard<4;++guard) {
        forensic_action_fixture(true);
        if(guard==0)properties[object][forensic_hint+".b_prompt._visible"]=Value::Bool(false);
        if(guard==1)properties[object][forensic_hint+".b_prompt._alpha"]=Value::Number(0);
        if(guard==2)dead_clips={forensic_hint+".b_prompt"};
        if(guard==3)properties[object].erase(forensic_hint+".b_prompt._alpha");
        forensic_actions(false,false);
    }
    // One held examination spans the LT-caption fade, question entry and score/accept animation.
    forensic_action_fixture();forensic_actions(true,false,object,1);
    properties[object][forensic_lt+"._visible"]=Value::Bool(false);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+".SelectionMode"]=Value::Number(1);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+"._alpha"]=Value::Number(0);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+"._visible"]=Value::Bool(false);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+".b_isSubmittingEvidence"]=Value::Bool(true);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+".SelectionMode"]=Value::Number(0);forensic_actions(false,false,object,1);
    properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(false);forensic_actions(false,false,object,0);
    // EnterCameraMode hides evidence without clearing its mode/selection flags.
    // The visible camera owns W/S focus and A/TakePicture, so E must not remain
    // suppressed by a hidden forensic Examine owner.
    const std::string camera_owner="_root.player.c_PlayerCameraHUD";
    for(double mode:{0.,1.}) {
        forensic_action_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);
        properties[object][forensic_owner+"._visible"]=Value::Bool(false);
        properties[object][forensic_hud+"._visible"]=Value::Bool(false);
        Clip(camera_owner);forensic_actions(false,false,object,0);
        properties[object][camera_owner+"._visible"]=Value::Bool(false);forensic_actions(false,false,object,1);
        properties[object][camera_owner+"._visible"]=Value::Bool(true);
        properties[object][camera_owner+"._alpha"]=Value::Number(0);forensic_actions(false,false,object,1);
        properties[object][camera_owner+"._alpha"]=Value::Number(100);dead_clips={camera_owner};
        forensic_actions(false,false,object,1);
    }
    for(double mode:{0.,1.}) {
        forensic_action_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);
        dead_clips={forensic_lt};forensic_actions(false,false,object,1);
        for(int guard=0;guard<17;++guard) {
            forensic_action_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);
            if(guard==0)kernel::W32(0x82936328,1);
            if(guard==1)kernel::W8(0x829363E4,1);
            if(guard==2)kernel::W32(0x829363CC,1);
            if(guard==3)kernel::W8(0x829361D8,1);
            if(guard==4)properties[object]["_root.player.current_Hudstate"]=Value::Number(1);
            if(guard==5)properties[object]["_root.player.current_Hudstate"]=Value::Number(6);
            if(guard==6)properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
            if(guard==7){Clip(forensic_tutorial);Clip(forensic_tutorial+".tutorial_m_cont",forensic_tutorial);}
            if(guard==8)bad_frontend=true;
            if(guard==9)properties[object].erase("_root.player");
            if(guard==10)bad_stack=true;
            if(guard==11)Clip(forensic_hud_root+".menu_overlay");
            if(guard==12)properties[object][forensic_hud+".suppressActivation"]=Value::Bool(true);
            if(guard==13)dead_clips={forensic_owner};
            if(guard==14)dead_clips={forensic_hud};
            if(guard==15)properties[object]["_root._visible"]=Value::Bool(false);
            if(guard==16)properties[object]["_root._alpha"]=Value::Number(0);
            forensic_actions(guard==12,false,object,0);
        }
    }
    for(const auto& flag:std::vector<std::string>{forensic_owner+".EvidenceMode",forensic_owner+".b_isSubmittingEvidence",
            forensic_hud+".suppressActivation","_root.player.objGlobalEvents.m_bMessageBoxEnabled"}) {
        const bool visible_examine=flag!="_root.player.objGlobalEvents.m_bMessageBoxEnabled";
        forensic_action_fixture();properties[object].erase(flag);forensic_actions(visible_examine,false,object,0);
        forensic_action_fixture();properties[object][flag]=Value::Number(0);forensic_actions(visible_examine,false,object,0);
    }
    for(double mode:{2.,3.,-.5,.5,std::numeric_limits<double>::quiet_NaN()}) {
        forensic_action_fixture();properties[object][forensic_owner+".SelectionMode"]=Value::Number(mode);forensic_actions(true,false,object,0);
    }
    forensic_action_fixture();properties[object].erase(forensic_owner+".SelectionMode");forensic_actions(true,false,object,0);
    forensic_action_fixture(true);forensic_actions(false,true,object,0);
    // Phone-style questions remain valid keyboard questions without granting forensic LT ownership.
    forensic_fixture();Clip(forensic_hud);properties[object][forensic_hud+".suppressActivation"]=Value::Bool(false);
    properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(false);
    forensic_state(true,true);forensic_actions(false,false,object,0);
    properties[object][forensic_owner+".EvidenceMode"]=Value::Bool(true);
    forensic_state(true,true);forensic_actions(false,false,object,1);
    const std::string forensic_notebook=forensic_owner+".Notepad_m",forensic_detail=forensic_notebook+".f_DetailBackground";
    const std::string forensic_submit=forensic_detail+".ActivateY_m",forensic_y=forensic_submit+".y_icon";
    auto forensic_submit_fixture=[&](bool dismiss=false) {
        forensic_action_fixture(dismiss);properties[object][forensic_lt+"._visible"]=Value::Bool(false);
        Clip(forensic_notebook,forensic_owner);Clip(forensic_detail,forensic_notebook);
        Clip(forensic_submit,forensic_detail);Clip(forensic_y,forensic_submit);
    };
    forensic_submit_fixture();forensic_actions(false,false,object,1,1);
    forensic_submit_fixture(true);properties[object][forensic_lt+"._visible"]=Value::Bool(true);
    forensic_actions(true,true,object,0,1);
    for(const auto& field:std::vector<std::string>{"EvidenceMode","SelectionMode","b_isSubmittingEvidence"}) {
        forensic_submit_fixture();properties[object].erase(forensic_owner+'.'+field);forensic_actions(false,false,object,0,1);
    }
    for(const auto& path:std::vector<std::string>{forensic_owner,forensic_notebook,forensic_detail,forensic_submit,forensic_y}) {
        forensic_submit_fixture();properties[object][path+"._visible"]=Value::Bool(false);forensic_actions(false,false,object,1,0);
        forensic_submit_fixture();properties[object][path+"._alpha"]=Value::Number(0);forensic_actions(false,false,object,1,0);
        forensic_submit_fixture();properties[object].erase(path+"._alpha");forensic_actions(false,false,object,1,0);
        forensic_submit_fixture();dead_clips={path};forensic_actions(false,false,object,path==forensic_owner?0:1,0);
    }
    for(int guard=0;guard<14;++guard) {
        forensic_submit_fixture();
        if(guard==0)kernel::W32(0x82936328,1);
        if(guard==1)kernel::W8(0x829363E4,1);
        if(guard==2)kernel::W32(0x829363CC,1);
        if(guard==3)kernel::W8(0x829361D8,1);
        if(guard==4)properties[object]["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==5)properties[object]["_root.player.current_Hudstate"]=Value::Number(6);
        if(guard==6)properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==7){Clip(forensic_tutorial);Clip(forensic_tutorial+".tutorial_m_cont",forensic_tutorial);}
        if(guard==8)Clip(forensic_hud_root+".menu_overlay");
        if(guard==9)properties[object].erase("_root.player");
        if(guard==10)bad_stack=true;
        if(guard==11)dead_clips={forensic_hud};
        if(guard==12)properties[object]["_root._visible"]=Value::Bool(false);
        if(guard==13)properties[object]["_root._alpha"]=Value::Number(0);
        forensic_actions(false,false,object,0,0);
    }
    const std::string tool_panel="_root.player.c_PlayerToolpanel",tool_art=tool_panel+".tools";
    constexpr uint32_t tool_manager=0x1A000,tool_player=0x1B000,tool_component=0x1C000;
    auto tool_fixture=[&] {
        Reset(false,true);kernel::W32(0x82936328,2);kernel::W32(0x829343AC,tool_manager);
        for(uint32_t slot=604;slot<620;slot+=4)kernel::W32(tool_manager+slot,0);
        kernel::W32(tool_manager+604,tool_player);kernel::W32(tool_player+0xF8,tool_component);
        kernel::W32(tool_component+4,tool_player);kernel::W8(tool_component+0x1C,1);
        properties[object]["_root.player"]=Value::String("[object Object]");
        properties[object]["_root.player.current_Hudstate"]=Value::Number(9);
        properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(false);
        Clip(tool_panel);Clip(tool_art,tool_panel);
        properties[object][tool_art+"._x"]=Value::Number(383.9);properties[object][tool_art+"._y"]=Value::Number(59.9);
        // Distinct legal source color/matrix values catch writes to original art.
        constexpr std::array<float,14> words{{.9f,2.f,.8f,3.f,.7f,4.f,.6f,5.f,1.f,0.f,7678.f,0.f,1.f,1198.f}};
        for(unsigned i=0;i<words.size();++i)kernel::W32(SpriteFor(wheel_art)+44+4*i,std::bit_cast<uint32_t>(words[i]));
    };
    auto tool_update=[&](bool observed,bool active,bool highlighted,uint32_t id=object,int glow_highlighted=-1) {
        PPCContext query{};query.r[1]=top;query.r[3]=id;const auto before=query;
        const auto old_calls=invocations.size();
        Properties original;
        std::array<uint32_t,14> original_words{};
        for(unsigned i=0;i<original_words.size();++i)original_words[i]=kernel::R32(SpriteFor(wheel_art)+44+4*i);
        for(const auto& [path,value]:properties[id])
            if(path.starts_with(wheel_art+"._")&&!path.starts_with(wheel_art+".__c2")&&!path.starts_with(wheel_art+"._c2"))original[path]=value;
        const unsigned old_observations=tool_observations;
        Movie current(query,id);condemned2::UpdateToolWheel(current);
        Check(tool_observations-old_observations==unsigned(observed)&&(!observed||tool_observed_active==active),"native tool selector observes only its recognized owner and authoritative active context");
        const auto shown=[&](const std::string& path) {
            const auto it=properties[id].find(path+"._visible");return it!=properties[id].end()&&it->second.type==2&&it->second.number;
        };
        for(unsigned i=0;i<arrow_arts.size();++i) {
            Check(shown(arrow_arts[i])==highlighted&&shown(arrow_masks[i])==highlighted,"all native replacement strips and their masks appear atomically");
            if(highlighted) {
                Check(kernel::R32(SpriteFor(arrow_arts[i])+420)==SpriteFor(arrow_masks[i])&&
                    (kernel::R8(SpriteFor(arrow_masks[i])+424)&64),"each strip is clipped by its own retained child mask");
                for(unsigned word=0;word<6;++word)
                    Check(kernel::R32(SpriteFor(arrow_arts[i])+44+4*word)==original_words[word],"replacement keeps the exact source RGB transform without tint");
                Check(properties[id].at(arrow_arts[i]+"._alpha").number==properties[id].at(wheel_art+"._alpha").number,
                      "replacement shares source fade without independent alpha pulse");
                Check(properties[id].at(arrow_arts[i]+"._parent").text==wheel_panel&&
                      properties[id].at(arrow_masks[i]+"._parent").text==arrow_arts[i],"strip shares original parent and mask inherits strip transform exactly once");
            }
        }
        Check(shown(arrow_base_mask)==highlighted,"source cutout appears only with the complete replacement");
        const bool emphasized=glow_highlighted<0?highlighted:bool(glow_highlighted);
        for(unsigned i=0;i<arrow_effects.size();++i) {
            const auto& effect=arrow_effects[i];
            Check(shown(effect)==(i<2?emphasized:highlighted),"source-shaped glow clears independently while complete core survives failed source restoration");
            if(!highlighted || (i<2&&!emphasized))continue;
            Check(properties[id].at(effect+"._parent").text==wheel_panel&&properties[id].at(effect_masks[i]+"._parent").text==effect,
                "native source effect and child mask inherit tool-panel transforms exactly once");
            Check(kernel::R32(SpriteFor(effect)+420)==SpriteFor(effect_masks[i]),"each visible effect is masked original bitmap art");
            auto color=[&](unsigned word){return std::bit_cast<float>(kernel::R32(SpriteFor(effect)+44+word*4));};
            if(i>=2&&!emphasized)for(unsigned word=0;word<6;++word)
                Check(kernel::R32(SpriteFor(effect)+44+4*word)==original_words[word],"failed source restore keeps original untinted core with no hole");
            else {
                Check(color(0)==color(2)&&color(2)==color(4)&&std::abs(color(0)-(i<2?.3f:.65f))<1e-6,
                    "source intensity remains in native RGB multipliers");
                if(i<2)Check(color(1)==220&&color(3)==215&&color(5)==175,"halo copies use warm native color transform");
                else {
                    const double pulse=(color(1)-80)/30;
                    const double lower=i==2?32:i==3?112:176;
                    Check(pulse>=-1e-6&&pulse<=1.000001&&std::abs(color(3)-(lower*.65+78+25*pulse))<.0001&&
                        std::abs(color(5)-(lower*.65+48+25*pulse))<.0001,
                        "three measured source-intensity bands share one bounded warm pulse");
                }
            }
            if(i>=2)for(const char* field:{"._x","._y","._xscale","._yscale","._rotation","._alpha"})
                Check(properties[id].at(effect+field).number==properties[id].at(arrow_arts[1]+field).number,
                    "replacement core follows complete moving arrow transform and original alpha exactly");
            if(i<2) {
                const double opacity=properties[id].at(effect+"._alpha").number/properties[id].at(wheel_art+"._alpha").number;
                Check(opacity>=(i==0?.098:.182)-1e-6&&opacity<=(i==0?.14:.26)+1e-6,"source-pixel halo remains translucent and pulses with source fade");
            }
        }
        if(id==object) {
            const uint32_t linked=kernel::R32(SpriteFor(wheel_art)+420);
            Check(highlighted?linked==SpriteFor(arrow_base_mask):linked!=SpriteFor(arrow_base_mask),"original source cutout is restored whenever replacement is hidden");
        }
        Check(std::memcmp(&query,&before,sizeof(query))==0,"native arrow preserves guest caller context");
        for(unsigned i=0;i<original_words.size();++i)
            Check(original_words[i]==kernel::R32(SpriteFor(wheel_art)+44+4*i),"original artwork color and matrix words remain untouched");
        for(const auto& [path,value]:original) {
            const auto& after=properties[id].at(path);
            Check(after.type==value.type&&after.text==value.text&&(after.number==value.number||(std::isnan(after.number)&&std::isnan(value.number))),
                  "native replacement leaves original placement, visibility and fade unchanged");
        }
        for(size_t i=old_calls;i<invocations.size();++i)
            Check(invocations[i].path.find("SelectInventory")==std::string::npos&&invocations[i].path.find("RespondToInput")==std::string::npos,
                  "visual selection never invokes a native equip/input callback");
        Check(resolved_values==released_values&&kernel::R32(clip_node)==3,"tool arrow releases all native temporary handles");
        Check(std::all_of(sprite_refs.begin(),sprite_refs.end(),[](const auto& item){return item.second==0;}),"native arrow retains no sprite after update");
    };
    struct PatchRect {double l,t,r,b;};
    using PatchPoint=std::pair<double,double>;
    auto close_coord=[](double a,double b){return std::abs(a-b)<1e-7;};
    auto polygons=[&](const std::string& mask) {
        std::vector<std::vector<PatchPoint>> points;
        for(const auto& call:invocations) {
            if(call.path==mask+".clear")points.clear();
            if(call.path==mask+".moveTo")points.push_back({{call.args[0].number,call.args[1].number}});
            if(call.path==mask+".lineTo") {Check(!points.empty(),"native mask line follows a move");points.back().emplace_back(call.args[0].number,call.args[1].number);}
        }
        std::vector<PatchRect> rectangles;
        for(const auto& p:points) {
            Check(p.size()==5&&p.front()==p.back()&&p[0].first==p[3].first&&p[1].first==p[2].first&&
                p[0].second==p[1].second&&p[2].second==p[3].second&&p[0].first<p[1].first&&p[0].second<p[3].second,
                "native masks use closed positive rectangles rather than partial inner triangles");
            rectangles.push_back({p[0].first,p[0].second,p[2].first,p[2].second});
        }
        return rectangles;
    };
    auto map_local=[&](const std::string& path,PatchPoint p) {
        auto n=[&](const char* f){return properties[object].at(path+f).number;};
        const double a=n("._rotation")*3.14159265358979323846/180,c=std::cos(a),s=std::sin(a);
        const double x=p.first*n("._xscale")/100,y=p.second*n("._yscale")/100;
        return PatchPoint{n("._x")+c*x-s*y,n("._y")+s*x+c*y};
    };
    auto to_source=[&](const std::string& path,PatchPoint p) {
        const auto q=map_local(path,p);
        const double x=q.first-properties[object].at(wheel_art+"._x").number,y=q.second-properties[object].at(wheel_art+"._y").number;
        const double a=properties[object].at(wheel_art+"._rotation").number*3.14159265358979323846/180,c=std::cos(a),s=std::sin(a);
        return PatchPoint{(c*x+s*y)*100/properties[object].at(wheel_art+"._xscale").number,
                          (-s*x+c*y)*100/properties[object].at(wheel_art+"._yscale").number};
    };
    auto check_geometry=[&](int selection) {
        const bool vertical=selection==1||selection==4;
        const double sign=selection<=2?-1:1;
        // Independently measured colored arrow extents from the original bitmap,
        // not copied from the replacement patch boundaries.
        constexpr std::array<PatchRect,4> arrow_bounds{{{242,173,272,190},{185,231,203,261},{313,229,331,260},{242,302,272,318}}};
        std::array<PatchRect,3> source{},target{};
        for(unsigned i=0;i<3;++i) {
            const auto rects=polygons(arrow_masks[i]);Check(!rects.empty(),"native strip retains background coverage");source[i]=rects[0];
            for(const auto& rect:rects) {source[i].l=std::min(source[i].l,rect.l);source[i].t=std::min(source[i].t,rect.t);
                source[i].r=std::max(source[i].r,rect.r);source[i].b=std::max(source[i].b,rect.b);}
            if(i!=1)Check(rects.size()==1,"flanking strips remain unchanged native rectangles");
            const auto& r=source[i];const std::array<PatchPoint,4> corners{{{r.l,r.t},{r.r,r.t},{r.r,r.b},{r.l,r.b}}};
            std::array<PatchPoint,4> mapped{};
            for(unsigned p=0;p<4;++p)mapped[p]=to_source(arrow_arts[i],corners[p]);
            Check(close_coord(mapped[0].first,mapped[3].first)&&close_coord(mapped[1].first,mapped[2].first)&&
                  close_coord(mapped[0].second,mapped[1].second)&&close_coord(mapped[2].second,mapped[3].second),"all strips remain aligned in original coordinates under rotation and nonuniform scale");
            target[i]={mapped[0].first,mapped[0].second,mapped[2].first,mapped[2].second};
            Check(target[i].l<target[i].r&&target[i].t<target[i].b,"flank deformation never flips or collapses native art");
            if(i==1) {
                const double dx=mapped[0].first-r.l,dy=mapped[0].second-r.t,delta=vertical?dy:dx;
                Check(sign*delta>=2-1e-7&&sign*delta<=4+1e-7&&close_coord(vertical?dx:dy,0),"complete original arrow moves two to four pixels only toward selected tool");
                for(unsigned p=1;p<4;++p)
                    Check(close_coord(mapped[p].first-corners[p].first,dx)&&close_coord(mapped[p].second-corners[p].second,dy),"entire arrow moves rigidly without stretching or clipping");
                const auto& full=arrow_bounds[selection-1];
                Check(r.l<full.l&&r.t<full.t&&r.r>full.r&&r.b>full.b,"moving middle strip includes full arrow and its edge texels");
            }
        }
        const PatchRect patch{source[0].l,source[0].t,source[2].r,source[2].b};
        for(unsigned i=0;i<3;++i) {
            Check(close_coord(vertical?target[i].l:target[i].t,vertical?patch.l:patch.t)&&
                  close_coord(vertical?target[i].r:target[i].b,vertical?patch.r:patch.b),"transverse patch bounds remain fixed");
            if(i<2) {
                Check(close_coord(vertical?source[i].b:source[i].r,vertical?source[i+1].t:source[i+1].l),"source strips exactly partition the original patch");
                Check(close_coord(vertical?target[i].b:target[i].r,vertical?target[i+1].t:target[i+1].l),"deformed strips meet exactly without overlap or gap");
            }
        }
        Check(close_coord(target[0].l,patch.l)&&close_coord(target[0].t,patch.t)&&close_coord(target[2].r,patch.r)&&close_coord(target[2].b,patch.b),"outer patch edges stay stationary while arrow moves");
        auto rest=polygons(arrow_base_mask);Check(rest.size()==4,"original artwork cutout uses four disjoint native rectangles");
        for(const char* field:{"._x","._y","._xscale","._yscale","._rotation"})
            Check(properties[object].at(arrow_base_mask+field).number==properties[object].at(wheel_art+field).number,"source complement has exact original local transform");
        Check(properties[object].at(arrow_base_mask+"._alpha").number==100,"source stencil stays opaque through native artwork fade");
        auto area=[](PatchRect r){return (r.r-r.l)*(r.b-r.t);};
        auto overlap=[](PatchRect a,PatchRect b){return std::max(0.0,std::min(a.r,b.r)-std::max(a.l,b.l))*std::max(0.0,std::min(a.b,b.b)-std::max(a.t,b.t));};
        double total=0;
        for(const auto& r:rest) {
            Check(r.l>=-160&&r.t>=-16&&r.r<=832&&r.b<=544&&overlap(r,patch)<1e-7,"source cutout preserves padded authored bounds and excludes all original arrow pixels");
        }
        rest.insert(rest.end(),target.begin(),target.end());
        for(unsigned i=0;i<rest.size();++i) {
            total+=area(rest[i]);
            for(unsigned j=0;j<i;++j)Check(overlap(rest[i],rest[j])<1e-7,"source and replacement render every patch pixel at most once");
        }
        Check(close_coord(total,992.0*560.0),"source complement and three strips cover all authored content without geometric holes");
        std::array<std::vector<PatchRect>,5> effect_rects;
        for(unsigned i=0;i<5;++i)effect_rects[i]=polygons(effect_masks[i]);
        const auto middle_rects=polygons(arrow_masks[1]);
        auto coverage=[](const std::vector<PatchRect>& rects,double x,double y) {
            return std::count_if(rects.begin(),rects.end(),[&](const auto& r){return x>=r.l&&x<r.r&&y>=r.t&&y<r.b;});
        };
        const auto core=condemned2::tool_wheel::ArrowCore(selection);
        const auto runs=condemned2::tool_wheel::ArrowRuns(selection);
        const auto fringe=condemned2::tool_wheel::ArrowRows(selection);
        for(int y=int(source[1].t);y<int(source[1].b);++y)for(int x=int(source[1].l);x<int(source[1].r);++x) {
            const bool selected=std::any_of(core.begin(),core.end(),[&](const auto& r){return y==r.y&&x>=r.left&&x<r.right;});
            int bodies=0;
            for(unsigned i=2;i<5;++i) {
                const bool band=std::any_of(runs.begin(),runs.end(),[&](const auto& r){return y==r.y&&x>=r.left&&x<r.right&&r.band==i-2;});
                const auto count=coverage(effect_rects[i],x+.5,y+.5);
                Check(count==unsigned(band),"native core mask contains only its original bitmap intensity band");bodies+=int(count);
            }
            const auto background=coverage(middle_rects,x+.5,y+.5);
            Check(background==unsigned(!selected)&&background+bodies==1,"source fringe plus three core masks cover every moving pixel exactly once");
        }
        for(unsigned i=0;i<2;++i) {
            Check(effect_rects[i].size()==fringe.size(),"glow mask uses every measured original arrow scanline");
            for(unsigned row=0;row<fringe.size();++row) {
                const auto& r=effect_rects[i][row];const auto& f=fringe[row];
                Check(r.l==f.left&&r.r==f.right&&r.t==f.y&&r.b==f.y+1,"glow follows source texture silhouette, not an independent triangle");
            }
            const double scale=i==0?1.30:1.14;
            Check(close_coord(properties[object].at(arrow_effects[i]+"._xscale").number,properties[object].at(arrow_arts[1]+"._xscale").number*scale)&&
                close_coord(properties[object].at(arrow_effects[i]+"._yscale").number,properties[object].at(arrow_arts[1]+"._yscale").number*scale),
                "two bounded halo copies grow the actual bitmap silhouette under any native scale");
            double left=512,right=0;
            for(const auto& row:fringe){left=std::min(left,double(row.left));right=std::max(right,double(row.right));}
            const PatchPoint center{(left+right)/2,(fringe.front().y+fringe.back().y+1)/2.0};
            const auto a=map_local(arrow_effects[i],center),b=map_local(arrow_arts[1],center);
            Check(close_coord(a.first,b.first)&&close_coord(a.second,b.second),"halo and actual moved arrow share center under rotation and nonuniform scale");
        }
    };
    tool_fixture();tool_update(true,true,false);
    Check(tool_observed_movie==object&&tool_observed_component==tool_component,"exact native component token accompanies ownership observation");
    Check(!properties[object].contains(arrow_arts[0]+"._visible")&&Calls(".duplicateMovieClip")==0,"neutral tool wheel creates no replacement clips");
    tool_update(false,false,false,other_object);
    for(int selection=1;selection<=4;++selection) {
        tool_fixture();tool_pointer.selection=selection;tool_pointer.offset=selection==1?condemned2::MouseDelta{0,-1}:
            selection==2?condemned2::MouseDelta{-1,0}:selection==3?condemned2::MouseDelta{1,0}:condemned2::MouseDelta{0,1};
        tool_update(true,true,true);check_geometry(selection);
        Check(Calls(".duplicateMovieClip")==8&&Calls(".createEmptyMovieClip")==9,"fixed eight source-art clones and nine masks cover motion, core and glow");
        const auto duplicates=Calls(".duplicateMovieClip"),clears=Calls(".clear");
        tool_update(true,true,true);check_geometry(selection);
        Check(Calls(".duplicateMovieClip")==duplicates&&Calls(".clear")==clears,"stable direction reuses native art and mask geometry");
        tool_pointer.selection=selection%4+1;tool_update(true,true,true);check_geometry(tool_pointer.selection);
        Check(Calls(".duplicateMovieClip")==duplicates&&Calls(".clear")==clears+9,"direction change updates source cutout and eight bitmap masks");
        tool_pointer.selection=0;tool_update(true,true,false);
        tool_pointer.selection=selection;tool_host_allowed=false;tool_update(true,true,false);
        tool_host_allowed=true;tool_update(true,true,true);
        properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);tool_update(true,false,false);
        properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(false);tool_update(true,true,true);
        kernel::W8(tool_component+0x1C,0);tool_update(true,false,false);
    }
    for(int selection=1;selection<=4;++selection) {
        tool_fixture();tool_pointer.selection=selection;
        properties[object][tool_panel+"._xscale"]=Value::Number(50);properties[object][tool_panel+"._yscale"]=Value::Number(65);
        properties[object][tool_art+"._xscale"]=Value::Number(75);properties[object][tool_art+"._yscale"]=Value::Number(125);
        properties[object][tool_art+"._rotation"]=Value::Number(30);
        properties[object][tool_panel+"._rotation"]=Value::Number(60);properties[object][tool_panel+"._x"]=Value::Number(800);
        properties[object][tool_panel+"._alpha"]=Value::Number(40);properties[object][tool_art+"._alpha"]=Value::Number(55);
        tool_update(true,true,true);check_geometry(selection);
    }
    for(int guard=0;guard<20;++guard) {
        tool_fixture();tool_pointer.selection=1;
        if(guard==0)kernel::W8(tool_component+0x1C,0);
        if(guard==1)kernel::W32(tool_component+4,0);
        if(guard==2)kernel::W32(tool_player+0xF8,tool_component+1);
        if(guard==3)kernel::W32(tool_manager+604,0);
        if(guard==4)kernel::W32(0x829343AC,tool_manager+1);
        if(guard==5)kernel::W32(0x829343AC,0xFFFFFE00);
        if(guard==6)kernel::W32(0x82936328,1);
        if(guard==7)kernel::W8(0x829363E4,1);
        if(guard==8)kernel::W32(0x829363CC,1);
        if(guard==9)kernel::W8(0x829361D8,1);
        if(guard==10)properties[object]["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==11)properties[object]["_root.player.current_Hudstate"]=Value::Number(6);
        if(guard==12)properties[object]["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==13)properties[object].erase("_root.player.objGlobalEvents.m_bMessageBoxEnabled");
        if(guard==14)properties[object][tool_art+"._parent"]=Value::String(tool_art);
        if(guard==15)properties[object][tool_panel+"._parent"]=Value::String(tool_art);
        if(guard==16)properties[object][tool_art+"._xscale"]=Value::Number(0);
        if(guard==17)properties[object][tool_art+"._rotation"]=Value::Number(std::numeric_limits<double>::quiet_NaN());
        if(guard==18)properties[object][tool_art+"._x"]=Value::Number(2000);
        if(guard==19)bad_frontend=true;
        tool_update(true,false,false);
    }
    for(const auto& path:std::vector<std::string>{tool_art,tool_panel,"_root"}) {
        tool_fixture();properties[object][path+"._visible"]=Value::Bool(false);tool_update(true,false,false);
        tool_fixture();properties[object][path+"._alpha"]=Value::Number(0);tool_update(true,false,false);
        tool_fixture();dead_clips={path};tool_update(path!="_root",false,false);
    }
    tool_fixture();tool_host_allowed=false;tool_update(true,true,false);
    tool_fixture();tool_pointer.selection=5;tool_update(true,true,false);
    tool_fixture();tool_pointer.selection=1;tool_pointer.offset={2,0};tool_update(true,true,false);
    tool_fixture();tool_pointer.selection=1;tool_pointer.offset={std::numeric_limits<float>::quiet_NaN(),0};tool_update(true,true,false);
    tool_fixture();kernel::W32(tool_manager+604,0);kernel::W32(tool_manager+608,tool_player);tool_update(true,true,false);
    tool_fixture();properties[object].erase("_root.player");tool_update(false,false,false);
    tool_fixture();bad_stack=true;tool_update(false,false,false);
    tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
    PPCContext tint_context{};tint_context.r[1]=top;Movie tint_movie(tint_context,object);
    for(unsigned band=0;band<3;++band) {
        std::array<float,2> red{},green{};
        for(unsigned phase=0;phase<2;++phase) {
            Check(condemned2::tool_wheel::Tint(tint_movie,arrow_effects[band+2],phase,int(band),false),"native source tint accepts both exact pulse endpoints");
            red[phase]=std::bit_cast<float>(kernel::R32(SpriteFor(arrow_effects[band+2])+48));
            green[phase]=std::bit_cast<float>(kernel::R32(SpriteFor(arrow_effects[band+2])+56));
        }
        Check(std::abs(red[1]-red[0]-30)<.0001&&std::abs(green[1]-green[0]-25)<.0001,"pulse visibly changes warm source channels without changing shape or alpha");
    }
    // Reject an unknown native color application ABI before writing private RGB.
    tool_fixture();tool_pointer.selection=1;kernel::W32(clip_table+20,0);tool_update(true,true,false);
    kernel::W32(clip_table+20,0x8227F1D8);tool_update(true,true,true);check_geometry(1);
    std::vector<std::string> failed_sets{wheel_art+"._c2ArrowMaskAddress",arrow_base_mask+"._x",arrow_base_mask+"._alpha",arrow_base_mask+"._c2ArrowDirection"};
    for(unsigned i=0;i<3;++i)for(const char* field:{"._x","._y","._xscale","._yscale","._rotation","._alpha","._visible","._c2ArrowReady"})
        failed_sets.push_back(arrow_arts[i]+field);
    for(const auto& art:arrow_effects)for(const char* field:{"._x","._y","._xscale","._yscale","._rotation","._alpha","._visible","._c2ArrowReady"})
        failed_sets.push_back(art+field);
    for(const auto& fail:failed_sets) {
        tool_fixture();tool_pointer.selection=1;fail_set_path=fail;tool_update(true,true,false);tool_update(true,true,true);
    }
    std::vector<std::string> failed_calls{wheel_art+".duplicateMovieClip",wheel_panel+".createEmptyMovieClip"};
    for(unsigned i=0;i<3;++i) {
        failed_calls.push_back(arrow_arts[i]+".createEmptyMovieClip");
        for(const char* method:{".clear",".beginFill",".moveTo",".lineTo",".endFill"})failed_calls.push_back(arrow_masks[i]+method);
    }
    for(const char* method:{".clear",".beginFill",".moveTo",".lineTo",".endFill"})failed_calls.push_back(arrow_base_mask+method);
    for(unsigned i=0;i<5;++i) {
        failed_calls.push_back(arrow_effects[i]+".createEmptyMovieClip");
        for(const char* method:{".clear",".beginFill",".moveTo",".lineTo",".endFill"})failed_calls.push_back(effect_masks[i]+method);
    }
    for(const auto& fail:failed_calls) {
        tool_fixture();tool_pointer.selection=1;fail_invoke_path=fail;tool_update(true,true,false);tool_update(true,true,true);
    }
    tool_fixture();tool_pointer.selection=1;fail_mask_link=true;tool_update(true,true,false);fail_mask_link=false;tool_update(true,true,true);
    for(const auto& path:std::vector<std::string>{wheel_art,arrow_arts[0],arrow_arts[1],arrow_arts[2]}) {
        tool_fixture();tool_pointer.selection=1;fail_mask_target=SpriteFor(path);tool_update(true,true,false);
        fail_mask_target=0;tool_update(true,true,true);
    }
    // Never replace or detach another subsystem's original-art mask.
    tool_fixture();tool_pointer.selection=1;kernel::W32(SpriteFor(wheel_art)+420,0x42200);tool_update(true,true,false);
    Check(kernel::R32(SpriteFor(wheel_art)+420)==0x42200&&Calls(".duplicateMovieClip")==0,"unrelated pre-existing mask remains untouched and no replacement is installed");
    tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
    kernel::W32(SpriteFor(wheel_art)+420,0x42200);tool_update(true,true,false);
    Check(kernel::R32(SpriteFor(wheel_art)+420)==0x42200,"external replacement of source mask is preserved during private cleanup");
    kernel::W32(SpriteFor(wheel_art)+420,0);kernel::W8(SpriteFor(arrow_base_mask)+424,0);tool_update(true,true,true);
    // Native mask link owns removed clips independently of AS path lookup.
    tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
    for(auto it=properties[object].begin();it!=properties[object].end();)
        if(it->first.starts_with(arrow_base_mask+'.'))it=properties[object].erase(it);else ++it;
    tool_pointer.selection=0;tool_update(true,true,false);
    Check(kernel::R32(SpriteFor(wheel_art)+420)==0,"recorded native ownership restores original after mask disappears from AS");
    tool_pointer.selection=1;tool_update(true,true,true);
    // A failed detach must retain the complete previous frame, never a cutout
    // with missing replacement strips; a later successful detach recovers.
    tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
    fail_mask_target=SpriteFor(wheel_art);tool_pointer.selection=0;tool_update(true,true,true,object,0);
    fail_mask_target=0;tool_update(true,true,false);
    for(unsigned inactive=0;inactive<3;++inactive) {
        tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
        fail_mask_target=SpriteFor(wheel_art);
        if(inactive==0)tool_host_allowed=false;
        if(inactive==1)kernel::W8(tool_component+0x1C,0);
        if(inactive==2)properties[object][tool_panel+"._alpha"]=Value::Number(0);
        // The retained fallback image prevents holes after a native detach
        // failure; the optional halo must still clear on every inactive path.
        tool_update(true,inactive==0,true,object,0);
        fail_mask_target=0;tool_update(true,inactive==0,false);
    }
    for(unsigned effect=0;effect<2;++effect) {
        tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
        fail_mask_target=SpriteFor(wheel_art);fail_set_path=arrow_effects[effect]+"._visible";tool_pointer.selection=0;
        tool_update(true,true,true,object,0);
        Check(!properties[object].contains(arrow_effects[effect]+"._visible"),"failed glow hide removes only that nonessential source copy after detaching its mask");
        fail_mask_target=0;tool_update(true,true,false);
        tool_pointer.selection=1;tool_update(true,true,true);check_geometry(1);
    }
    for(unsigned i=0;i<3;++i) {
        tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
        fail_mask_target=SpriteFor(arrow_arts[i]);fail_invoke_path=arrow_masks[i]+".lineTo";
        tool_pointer.selection=2;tool_update(true,true,false);
        Check(kernel::R32(SpriteFor(arrow_arts[i])+420)==SpriteFor(arrow_masks[i]),"failed private detach keeps its linked clip alive and hidden");
        fail_mask_target=0;tool_update(true,true,true);check_geometry(2);
    }
    for(const auto& path:std::vector<std::string>{arrow_arts[0],arrow_arts[1],arrow_arts[2],arrow_masks[0],arrow_masks[1],arrow_masks[2],arrow_base_mask,arrow_effects[0],arrow_effects[1],arrow_effects[2],arrow_effects[3],arrow_effects[4],effect_masks[0],effect_masks[1],effect_masks[2],effect_masks[3],effect_masks[4]}) {
        tool_fixture();tool_pointer.selection=1;tool_update(true,true,true);
        tool_pointer.selection=0;fail_set_path=path+"._visible";tool_update(true,true,false);
        tool_pointer.selection=1;tool_update(true,true,true);
    }
    tool_fixture();tool_pointer.selection=1;attach_ok=false;
    for(int attempt=0;attempt<5;++attempt)tool_update(true,true,false);
    Check(Calls(".duplicateMovieClip")==3,"persistent native allocation failure stops after three attempts");
#ifdef _WIN32
    VirtualFree(kernel::g_base,0,MEM_RELEASE);
#else
    munmap(kernel::g_base,size_t{1}<<32);
#endif
    kernel::g_base=nullptr;
    std::printf("PASS: %u production native mouse checks + %u exact GFx ABI checks; isolated host; no desktop/game mutation\n",checks,abi_checks);
}
