#include "main_menu_availability.h"
#include "menu_mouse_hooks.h"
#include "native_gfx.h"
#include <array>

namespace condemned2 {
namespace {
using gfx::Movie;
using gfx::Value;
constexpr const char* owner="_root.g_MainMenu";
constexpr const char* slide="_root.Menu_main_m.mainMenuDisplay_MC.mainMenuSlideOut_MC";
const std::string preview=std::string(slide)+".imageSpace_MC";
const std::string label=preview+".Main_Unavailable_MC";
const std::string filters="_root.c_Prompts.m_RootObject.left_prompt_left";
constexpr std::array names{"multiplayer","instantaction","fightclub"};
constexpr std::array rows{"Main_MultiPlayer_MC","Main_InstantAction_MC","Main_FightClub_MC"};

int UnavailableFocus(Movie& movie) {
    double focus;
    if(!movie.Number(std::string(owner)+".m_nFocusIndex",focus))return -1;
    for(int i=0;i<int(names.size());++i){
        std::string name;
        if(focus==i+1&&movie.Text(std::string(owner)+".m_FrameLabels."+std::to_string(i+1),name)&&name==names[i])return i;
    }
    return -1;
}

bool LabelReady(Movie& movie) {
    Value ready;std::string text;
    return movie.LiveClip(label)&&movie.Get(label+"._c2Ready",ready,18)&&ready.type==2&&ready.number&&
        movie.Text(label+".baseText_MC.label_Txt.text",text)&&text=="TBD";
}

bool InstallLabel(Movie& movie) {
    const std::string attempts=preview+"._c2UnavailableAttempts";
    double tries=0;movie.Number(attempts,tries);
    if(tries>=3||!movie.Set(attempts,Value::Number(tries+1)))return false;
    Value depth,attached;
    if(!movie.Invoke(preview+".getNextHighestDepth",{},&depth)||depth.type!=3||
       !std::isfinite(depth.number)||depth.number<0||depth.number>1048575)return false;
    if(!movie.Invoke(preview+".attachMovie",{Value::String("menuItem_MC"),Value::String("Main_Unavailable_MC"),depth},&attached)||
       attached.type!=4||(!attached.text.starts_with("_root")&&!attached.text.starts_with("_level"))||
       !attached.text.ends_with(".imageSpace_MC.Main_Unavailable_MC")){
        if(movie.LiveClip(label)){movie.Set(label+"._visible",Value::Bool(false));movie.Invoke(label+".removeMovieClip",{});}
        return false;
    }
    bool okay=movie.Set(label+"._visible",Value::Bool(false));
    // GFx Null(type1) masks only this clone's inherited animation callback.
    Value handler;
    okay=okay&&movie.Set(label+".onEnterFrame",Value{1})&&movie.Get(label+".onEnterFrame",handler)&&handler.type==1;
    for(const char* child:{"selectedSplatter_MC","degradedText_1_MC","degradedText_2_MC"})
        if(okay)okay=movie.Set(label+"."+child+"._visible",Value::Bool(false));
    const std::string text=label+".baseText_MC.label_Txt";
    okay=okay&&movie.Set(text+".wordWrap",Value::Bool(false))&&movie.Set(text+".multiline",Value::Bool(false))&&
        movie.Set(text+".autoSize",Value::String("left"))&&
        movie.Set(label+".theLabel",Value::String("TBD"))&&movie.Set(text+".text",Value::String("TBD"))&&
        movie.Set(text+".textColor",Value::Number(0xCCCCCC))&&movie.Set(text+".selectable",Value::Bool(false));
    double width=0,height=0;
    // Keep the native autosized field bounds, including its font spacing.
    // Forcing them to textWidth/textHeight + 4 can clip the final glyph.
    okay=okay&&movie.Number(text+"._width",width)&&movie.Number(text+"._height",height)&&
        width>0&&width<512&&height>0&&height<256;
    // All three authored preview shapes are centered on (0,0), 1024x512.
    okay=okay&&movie.Set(label+".baseText_MC._x",Value::Number(0))&&movie.Set(label+".baseText_MC._y",Value::Number(0))&&
        movie.Set(text+"._x",Value::Number(-width/2))&&movie.Set(text+"._y",Value::Number(-height/2))&&
        movie.Set(label+"._x",Value::Number(0))&&movie.Set(label+"._y",Value::Number(0))&&
        movie.Set(label+"._xscale",Value::Number(150))&&movie.Set(label+"._yscale",Value::Number(150))&&
        movie.Set(label+"._alpha",Value::Number(100))&&movie.Set(label+"._c2Ready",Value::Bool(true))&&LabelReady(movie);
    if(!okay){movie.Set(label+"._visible",Value::Bool(false));movie.Invoke(label+".removeMovieClip",{});}
    return okay;
}
}

MainMenuAvailabilityDraw::MainMenuAvailabilityDraw(gfx::Movie& target):movie(target) {
    if(!CanActivateMainMenu(movie)||UnavailableFocus(movie)!=1||
       !movie.LiveClip(filters)||!movie.Visible(filters))return;
    std::string text;
    constexpr const char* token="#ScreenMulti_FiltersTab";
    if(!movie.Text(filters+".txt.text",text)||(text!=token&&text!=movie.Localize(token)))return;
    // CMainMenu.UpdatePrompts authors Filters in LEFT_LEFT only for Instant
    // Action. Hide its entire caption/glyph clip for this draw in either input
    // mode, then restore the native state before menu actions can change focus.
    restore_filters=movie.Set(filters+"._visible",Value::Bool(false));
}

MainMenuAvailabilityDraw::~MainMenuAvailabilityDraw() {
    if(restore_filters&&movie.LiveClip(filters))movie.Set(filters+"._visible",Value::Bool(true));
}

void UpdateMainMenuAvailability(gfx::Movie& movie) {
    if(!CanActivateMainMenu(movie)){
        if(movie.LiveClip(label))movie.Set(label+"._visible",Value::Bool(false));
        return;
    }
    for(size_t i=0;i<rows.size();++i){
        std::string name;
        if(!movie.Text(std::string(owner)+".m_FrameLabels."+std::to_string(i+1),name)||name!=names[i])continue;
        const std::string row=std::string(owner)+".m_mcMenu."+rows[i];
        if(movie.LiveClip(row)){
            movie.Set(row+"._alpha",Value::Number(30));
            movie.Set(row+".baseText_MC.label_Txt.textColor",Value::Number(0x888888));
        }
    }
    const int focus=UnavailableFocus(movie);
    std::string state,name;
    const bool show=focus>=0&&movie.LiveClip(preview)&&movie.Text(std::string(slide)+".displayState",state)&&state=="static"&&
        movie.Text(std::string(slide)+".m_sFrameName",name)&&name==names[focus];
    if(show){
        if(LabelReady(movie)||InstallLabel(movie))movie.Set(label+"._visible",Value::Bool(true));
    }else if(movie.LiveClip(label))movie.Set(label+"._visible",Value::Bool(false));
}

bool HandleUnavailableMainMenuKey(gfx::Movie& movie,uint32_t key) {
    if((key!=13&&key!=16)||!CanActivateMainMenu(movie))return false;
    const int focus=UnavailableFocus(movie);
    return focus>=0&&(key==13||focus==1);
}
}
