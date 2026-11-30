// Production draw scope with isolated guest memory and exact native GFx ABIs.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include "xdk/hle.h"
#include "common/view_settings.h"
namespace kernel { uint8_t* g_base = nullptr; }
namespace logx { void Write(Level,const char*,...) {} }
namespace {
constexpr uint32_t wrapper=0x10000,view=0x12000,root=0x13000,root_vt=0x14000,environment=0x15000;
constexpr uint32_t manager=0x16000,node=0x17000,character=0x18000,character_vt=0x19000,ref_vt=0x1A000;
constexpr uint32_t stack_top=0x50000,string_output=0x60000;
constexpr uint32_t get_environment=0x82220000,retain=0x82220010,release=0x82220020,invalidate=0x82220030;
unsigned checks=0,abis=0,calls=0,retains=0,releases=0,invalidates=0,destructs=0,refs=1;
bool bad_stack=false,bad_character=false,resolve_ok=true;
std::string failed_set, missing_clip;
condemned2::ViewPreferences preferences;
void Check(bool value,const char* label) { ++checks; if(!value){std::fprintf(stderr,"FAIL %u: %s\n",checks,label);std::exit(1);} }
void Abi(bool value,const char* label) { ++abis; if(!value){std::fprintf(stderr,"FAIL ABI %u: %s\n",abis,label);std::exit(1);} }
}
namespace mem {
bool IsCommitted(uint32_t address) {
    if(address>=0x82936000 && address<0x82937000)return true;
    if(bad_stack && address>=0x4B000 && address<stack_top)return false;
    if(bad_character && address>=character && address<character+0x1000)return false;
    return address>=0x10000 && address<0x70000;
}
}
namespace condemned2 { ViewPreferences GetViewPreferences(){return preferences;} }
#include "../src/game/view_hud_hooks.cpp"
using condemned2::gfx::Value;
using condemned2::gfx::Movie;
using condemned2::ViewHudDraw;
namespace {
const std::string hud="_root.player.c_PlayerHUD",reticle=hud+".hud_crosshair";
std::map<std::string,Value> properties;
std::vector<std::string> invoked;
std::string ReadString(uint32_t p){return static_cast<const char*>(kernel::HostPtr(p));}
Value Decode(uint32_t p){
    Value value;value.type=kernel::R32(p);
    if(value.type==2)value.number=kernel::R8(p+8)!=0;
    if(value.type==3)value.number=std::bit_cast<double>(kernel::R64(p+8));
    if(value.type==4)value.text=ReadString(kernel::R32(p+8));
    return value;
}
void Encode(uint32_t p,const Value& value){
    kernel::W32(p,value.type);kernel::W64(p+8,0);
    if(value.type==2)kernel::W8(p+8,value.number!=0);
    if(value.type==3)kernel::W64(p+8,std::bit_cast<uint64_t>(value.number));
    if(value.type==4){std::memcpy(kernel::HostPtr(string_output),value.text.c_str(),value.text.size()+1);kernel::W32(p+8,string_output);}
}
void Visible(const std::string& path,bool visible=true){properties[path]=Value::String(path);properties[path+"._visible"]=Value::Bool(visible);}
PPCContext Context(){PPCContext context{};context.r[1]=stack_top;context.r[3]=wrapper;context.r[9]=0x12345678;context.lr=0x8221AE28;return context;}
float Color(unsigned index){return std::bit_cast<float>(kernel::R32(character+44+index*4));}
std::array<uint32_t,8> Colors(){std::array<uint32_t,8> result;for(unsigned i=0;i<8;++i)result[i]=kernel::R32(character+44+i*4);return result;}
void Reset(){
    preferences={};properties.clear();invoked.clear();failed_set.clear();missing_clip.clear();bad_stack=bad_character=false;resolve_ok=true;
    calls=retains=releases=invalidates=destructs=0;refs=1;
    std::memset(kernel::HostPtr(wrapper),0,0x60000);
    kernel::W32(wrapper,0x8200B5A0);kernel::W32(wrapper+4,view);kernel::W32(view+36,root);
    kernel::W32(root,root_vt);kernel::W32(root_vt+64,get_environment);kernel::W32(environment+132,manager);
    kernel::W32(node,2);kernel::W32(character,character_vt);kernel::W32(character+8,ref_vt);
    kernel::W32(character_vt+20,invalidate);kernel::W32(ref_vt,retain);kernel::W32(ref_vt+4,release);
    const float color[]={1,11,.5f,22,.75f,33,.4f,7};
    for(unsigned i=0;i<8;++i)kernel::W32(character+44+i*4,std::bit_cast<uint32_t>(color[i]));
    kernel::W32(0x82936328,2);kernel::W8(0x829363E4,0);
    // Authored root action0x7C1 creates a plain player_all instance; it has no
    // MovieClip visibility property. initLoad separately attaches the HUD clip.
    properties["_root.player"]=Value::String("[object Object]");Visible(hud);Visible(reticle);
    for(const char* name:{"SP_PlayerHealthbar","ammo","taser","sprintmeter","MP_Healthbar","dmgAnim"})Visible(hud+'.'+name);
    for(const char* name:{"objective_m","weapon_stats_m","chain_L","chain_R","LTriggerPrompt","RTriggerPrompt","magnet_Move","magnet_Select"})Visible(hud+'.'+name);
    for(const char* name:{"c_PlayerSyncHUD","c_PlayerTutorialScreen","c_PlayerMenus","c_Prompts","c_PlayerObjectiveScreen"})Visible(std::string("_root.player.")+name);
    properties[reticle+"._x"]=Value::Number(615.05);properties[reticle+"._y"]=Value::Number(309);
    properties[reticle+"._xscale"]=properties[reticle+"._yscale"]=Value::Number(100);
    properties[reticle+"._rotation"]=Value::Number(0);
}
bool Same(const std::map<std::string,Value>& before){
    if(before.size()!=properties.size())return false;
    for(const auto& [key,value]:before){const auto it=properties.find(key);if(it==properties.end()||it->second.type!=value.type||it->second.number!=value.number||it->second.text!=value.text)return false;}
    return true;
}
}
namespace kernel {
uint64_t CallGuest(PPCContext& context,uint32_t function,const uint32_t* args,size_t count){
    ++calls;Abi(context.r[1]==stack_top-0x4000,"every native query uses copied context and bounded private stack");
    context.r[9]=0xDEADBEEF;context.lr=0xFFFFFFFF;
    if(function==0x8221A2A0||function==0x8221A288){
        Abi(count==3&&args[0]==wrapper,"exact public GFx property ABI");
        const auto path=ReadString(args[1]);
        Abi(path!="_root.player._visible","plain player_all owner is never queried as a MovieClip");
        Abi(missing_clip.empty() || !path.starts_with(missing_clip+'.'),"never traverse a missing intermediate MovieClip");
        auto it=properties.find(path);
        if(it==properties.end()&&function==0x8221A288&&path==hud+"._c2EmptyFirearmHud")it=properties.emplace(path,Value::String("")).first;
        if(it==properties.end())return 0;
        if(function==0x8221A2A0){const auto conversion=R32(args[2]);Abi(!conversion||conversion==it->second.type+16,"typed public property conversion");Encode(args[2],it->second);return 1;}
        if(path==failed_set){failed_set.clear();return 0;}
        it->second=Decode(args[2]);return 1;
    }
    if(function==0x8221A8E0){
        Abi(count==5&&args[0]==wrapper,"HUD repair Invoke ABI");
        const auto path=ReadString(args[1]);invoked.push_back(path);
        if(path==hud+".UpdateAmmoDisplay"){
            Abi(args[4]==0,"ammo display takes no parameters");
            properties[hud+".ammo.ammoCount._currentframe"]=Value::Number(properties[hud+".n_AmmoCount"].number+1);
        } else {
            Abi(args[4]==1,"selector takes one frame label");
            properties[path]=Decode(args[3]);
        }
        return 1;
    }
    if(function==get_environment){Abi(count==1&&args[0]==root,"root virtual GetEnvironment ABI");return environment;}
    if(function==0x822775E8){Abi(count==2&&args[0]==manager+532&&ReadString(args[1])==reticle,"intern only exact reticle path");return node;}
    if(function==0x8225E9B0){
        Abi(count==7&&args[0]==environment&&R32(args[1])==node&&!args[3]&&!args[4]&&!args[5]&&!args[6],"native variable resolver exact ABI");
        Abi(R32(node)==3,"interned name reference owned during lookup");
        W8(args[2],resolve_ok?6:0);W32(args[2]+4,0x1B000);return resolve_ok;
    }
    if(function==0x8227B4F0){Abi(count==2&&R8(args[0])==6&&args[1]==environment,"resolve only internal MovieClip type6");return character;}
    if(function==retain){Abi(count==1&&args[0]==character,"retain exact named display character");++retains;++refs;return 0;}
    if(function==release){Abi(count==2&&args[0]==character&&!args[1]&&refs==2,"release retained character after draw restoration");++releases;--refs;return 0;}
    if(function==invalidate){Abi(count==2&&args[0]==character&&!args[1]&&refs==2,"native color invalidation while retained");++invalidates;return 0;}
    if(function==0x8227BF48){Abi(count==1&&R8(args[0])==6,"release temporary internal MovieClip value");++destructs;W8(args[0],0);return 0;}
    Abi(false,"unexpected native function");return 0;
}
}
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));
    Check(kernel::g_base!=nullptr,"reserve isolated guest address space");
    Check(VirtualAlloc(kernel::g_base+0x10000,0x60000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated fixtures");
    Check(VirtualAlloc(kernel::g_base+0x82936000,0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit exact title state page");
    Reset();auto context=Context();const auto original_context=context;Movie movie(context,wrapper);
    auto defaults=properties;
    {ViewHudDraw draw(context,movie);}Check(Same(defaults)&&invoked.empty(),"default preferences preserve unaffected native HUD");

    for(const char* record:{"Shotgun_Pump_Melee","Shotgun_Riot_Melee","Subgun_Street_Melee"}){
        Reset();properties[hud+".currentlyEquippedFirearm"]=Value::String(record);
        properties[hud+".n_AmmoCount"]=Value::Number(6);
        for(const char* clip:{"weaponSelector","ammoSelector","ammoCount","ammoSelector.ammocounter"})Visible(hud+".ammo."+clip);
        {ViewHudDraw draw(context,movie);}
        Check(properties[hud+".n_AmmoCount"].number==0&&properties[hud+".ammo.ammoCount._currentframe"].number==1,"empty firearm clears stale previous ammo count");
        Check(properties[hud+".ammo.weaponSelector.gotoAndStop"].text==(std::string(record)=="Subgun_Street_Melee"?"SubGun_Street":std::string(record).substr(0,std::string(record).size()-6)),"empty firearm uses its own native icon");
        const auto repaired=properties;const auto invocation_count=invoked.size();
        {ViewHudDraw draw(context,movie);}Check(Same(repaired)&&invoked.size()==invocation_count,"stable empty gun does not restart HUD timelines each frame");
        properties[hud+".currentlyEquippedFirearm"]=Value::String("Shotgun_Pump");properties[hud+".n_AmmoCount"]=Value::Number(4);
        {ViewHudDraw draw(context,movie);}Check(properties[hud+".n_AmmoCount"].number==4&&invoked.size()==invocation_count,"loaded gun ammo and display remain native");
        properties[hud+".currentlyEquippedFirearm"]=Value::String(record);
        {ViewHudDraw draw(context,movie);}Check(properties[hud+".n_AmmoCount"].number==0&&invoked.size()>invocation_count,"reacquiring same empty gun repairs again");
    }
    Reset();properties[hud+".currentlyEquippedFirearm"]=Value::String("Shotgun_Pump_Melee");
    properties[hud+".n_AmmoCount"]=Value::Number(6);
    {ViewHudDraw draw(context,movie);}Check(invoked.empty()&&properties[hud+".n_AmmoCount"].number==6,"incomplete HUD is not traversed or marked repaired");
    for(const char* clip:{"weaponSelector","ammoSelector","ammoCount","ammoSelector.ammocounter"})Visible(hud+".ammo."+clip);
    failed_set=hud+".n_AmmoCount";
    {ViewHudDraw draw(context,movie);}Check(!properties.contains(hud+"._c2EmptyFirearmHud"),"failed update is not marked repaired");
    {ViewHudDraw draw(context,movie);}Check(properties[hud+".n_AmmoCount"].number==0,"failed update retries on the next valid frame");

    Reset();preferences.show_hud=false;auto before=properties;
    {ViewHudDraw draw(context,movie);
        for(const char* name:{"SP_PlayerHealthbar","ammo","taser","sprintmeter","MP_Healthbar","dmgAnim","hud_crosshair"})Check(!properties[hud+'.'+name+"._visible"].number,"status HUD and reticle hidden only during draw");
        for(const char* name:{"objective_m","weapon_stats_m","chain_L","chain_R","LTriggerPrompt","RTriggerPrompt","magnet_Move","magnet_Select"})Check(properties[hud+'.'+name+"._visible"].number,"interaction and timed objective prompts remain visible");
        for(const char* name:{"c_PlayerSyncHUD","c_PlayerTutorialScreen","c_PlayerMenus","c_Prompts","c_PlayerObjectiveScreen"})Check(properties[std::string("_root.player.")+name+"._visible"].number,"subtitles tutorials menus and objectives remain visible");
    }Check(Same(before),"HUD visibility restores authoritative native values");
    Reset();preferences.show_hud=false;Visible(hud+".ammo",false);before=properties;
    {ViewHudDraw draw(context,movie);}Check(Same(before),"already-hidden native status never becomes visible");

    for(int guard=0;guard<4;++guard){Reset();preferences.show_hud=false;before=properties;
        if(guard==0)kernel::W32(0x82936328,1);if(guard==1)kernel::W8(0x829363E4,1);
        if(guard==2)properties["_root.player"]={1,0,{}};if(guard==3)Visible(hud,false);before=properties;
        {ViewHudDraw draw(context,movie);}Check(Same(before),"frontend loading invalid player owner and hidden native HUD gates preserve all display state");}

    for(const auto& path:{std::string("_root.player"),hud,reticle,hud+".ammo"}){
        Reset();preferences.show_hud=false;missing_clip=path;
        for(auto it=properties.begin();it!=properties.end();) {
            if(it->first==path || it->first.starts_with(path+'.'))it=properties.erase(it);else ++it;
        }
        before=properties;
        {ViewHudDraw draw(context,movie);}
        Check(Same(before),"missing player HUD reticle or status clip never probes its properties and restores survivors");
    }

    Reset();preferences.reticle_percent=200;before=properties;
    {ViewHudDraw draw(context,movie);
        Check(std::abs(properties[reticle+"._x"].number-590.1)<1e-9&&properties[reticle+"._y"].number==258,"200 percent scale preserves authored screen-center aim point");
        Check(properties[reticle+"._xscale"].number==200&&properties[reticle+"._yscale"].number==200,"native reticle alone doubles both scales");
    }Check(Same(before),"reticle transforms restore after draw");
    Reset();preferences.reticle_percent=50;properties[reticle+"._x"]=Value::Number(100);properties[reticle+"._y"]=Value::Number(200);
    properties[reticle+"._xscale"]=Value::Number(-100);properties[reticle+"._yscale"]=Value::Number(150);properties[reticle+"._rotation"]=Value::Number(90);before=properties;
    {ViewHudDraw draw(context,movie);Check(std::abs(properties[reticle+"._x"].number-61.75)<1e-9&&std::abs(properties[reticle+"._y"].number-187.525)<1e-9,"rotation mirror and nonuniform scale preserve aim anchor");}
    Check(Same(before),"nonuniform mirrored native transform restored");
    Reset();preferences.reticle_percent=200;failed_set=reticle+"._yscale";before=properties;
    {ViewHudDraw draw(context,movie);Check(Same(before),"partial scaling failure rolls back before drawing");}Check(Same(before),"failed transform leaves no persistent edits");
    Reset();preferences.reticle_percent=0;preferences.reticle_color=0x123456;before=properties;
    {ViewHudDraw draw(context,movie);Check(!properties[reticle+"._visible"].number&&properties[hud+".ammo._visible"].number,"zero percent hides only reticle");Check(retains==0,"hidden reticle avoids color ownership work");}Check(Same(before),"zero-size reticle visibility restored");

    Reset();preferences.reticle_color=0x336699;before=properties;const auto colors=Colors();
    {ViewHudDraw draw(context,movie);
        Check(Color(0)==0&&Color(1)==51&&Color(2)==0&&Color(3)==102&&Color(4)==0&&Color(5)==153,"custom RGB matches exact native Color.setRGB multiplier/add layout");
        Check(kernel::R32(character+68)==colors[6]&&kernel::R32(character+72)==colors[7],"native alpha transform and fade preserved bit-for-bit");
        Check(refs==2&&retains==1&&releases==0&&destructs==1&&kernel::R32(node)==2,"display retained while temporary AS value and interned name released");
        Check(invalidates==1,"native display invalidated after applying custom RGB");
    }
    Check(Colors()==colors&&refs==1&&releases==1&&invalidates==2,"all eight color words restored and native display invalidated before release");
    Check(Same(before),"reticle color does not change other HUD properties");
    Check(std::memcmp(&context,&original_context,sizeof(context))==0,"native queries preserve the original complete PPC context");
    Reset();preferences.reticle_color=0xABCDEF;resolve_ok=false;
    {ViewHudDraw draw(context,movie);}Check(retains==0&&releases==0&&kernel::R32(node)==2,"failed native lookup releases name without modifying or retaining anything");
    Reset();preferences.reticle_color=0xABCDEF;bad_character=true;
    {ViewHudDraw draw(context,movie);}Check(retains==0&&invalidates==0&&destructs==1&&kernel::R32(node)==2,"invalid native character cleans temporary value without color writes");
    Reset();preferences.reticle_color=0xABCDEF;preferences.reticle_percent=150;Visible(reticle,false);before=properties;
    {ViewHudDraw draw(context,movie);}Check(Same(before)&&retains==0,"native melee/evidence crosshair hiding remains authoritative");
    Reset();preferences.reticle_color=0xABCDEF;bad_stack=true;Movie invalid(context,wrapper);
    {ViewHudDraw draw(context,invalid);}Check(calls==0,"unavailable private guest stack performs no native call");
    std::printf("PASS: %u production HUD/reticle checks + %u exact GFx/native color ABI checks; no game or desktop mutation\n",checks,abis);
    VirtualFree(kernel::g_base,0,MEM_RELEASE);return 0;
}
