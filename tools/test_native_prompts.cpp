// Production GFx bridge; guest calls are replaced by a typed movie-property host.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <sstream>
#include <map>
#include <set>
#include "xdk/hle.h"
#include "app/app.h"
#include "common/input.h"
#include "common/native_prompts.h"
#include "common/save_history.h"
#include "common/view_settings.h"

namespace kernel { uint8_t* g_base = nullptr; }
namespace logx { void Write(Level, const char*, ...) {} }
namespace {
constexpr uint32_t object = 0x10000, stack = 0x20000, top = 0x40000, strings = 0x50000;
unsigned checks, originals, guest_calls, quit_updates;
bool bad_stack = false;
bool bad_attract = false;
bool settings_draw_ready=false,pc_settings_open=false;
bool main_menu_active=false;
bool rex_online=false;
float presentation_aspect=16.f/9.f;
uint32_t observed_title_owner=0;
bool observed_title_visible=false;
uint32_t observed_forensic_owner=0;
uint32_t observed_camera_owner=0;
bool observed_camera_active=false;
bool observed_forensic_active=false;
condemned2::ForensicInputMode observed_forensic_mode=condemned2::ForensicInputMode::Questions;
std::string saving_localization="Saving content. Please don't turn off your console.",rejected_set;
std::string antenna_stick;
PPCContext expected;
condemned2::PromptState input_state;
condemned2::ViewPreferences view_preferences;
std::function<void()> during_draw;
std::function<void()> during_mouse;
std::function<void(const std::string&,const std::string&)> during_set_text;
struct QueuedPrompt { float x, y, w, h, alpha; std::string key; condemned2::NativePromptKind kind; int press; };
std::vector<QueuedPrompt> queued;
std::vector<float> headers;
void Check(bool value, const char* reason) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); }
}
}
namespace app { float PresentationAspect() { return presentation_aspect; } }
namespace mem {
bool IsCommitted(uint32_t address) {
    if(address>=0x8200DCC8&&address<0x8200DD00)return true;
    if(address>=0x8200F000&&address<0x82010000)return true;
    if (address >= 0x82936000 && address < 0x82937000) return !bad_attract;
    return address >= object && address < 0x60000 && !(bad_stack && address >= stack && address < top);
}
}
namespace condemned2 {
bool RexLivelessOnline() { return rex_online; }
namespace gfx { class Movie; }
// Save behavior has its own bridge/storage harnesses; prompt cases expose no saves.
SaveHotkey TakeSaveHotkey() { return SaveHotkey::None; }
bool SaveHotkeyPending() { return false; }
SaveHistoryState GetSaveHistory() { return {}; }
bool ValidateHistorySave(const std::string&,std::string&) { return false; }
void ReportSaveHistoryError(std::string) {}
bool RefreshNativeSaveCatalog(gfx::Movie&,std::string&) { return false; }
int NativeSaveMission(gfx::Movie&,std::string_view) { return -1; }
bool NativeArchiveLoadPending() { return false; }
std::string TakeNativeArchiveLoadError() { return {}; }
bool NativeSaveAllowed(gfx::Movie&) { return false; }
bool BeginNativeArchiveLoad(gfx::Movie&,const std::string&,std::string&) { Check(false,"prompt cases must not dispatch archive loads");return false; }
bool BeginNativeLatestLoad(gfx::Movie&,std::string&) { Check(false,"prompt cases must not dispatch latest loads");return false; }
bool BeginNativeCheckpointLoad(gfx::Movie&,std::string&) { Check(false,"prompt cases must not dispatch checkpoint loads");return false; }
bool BeginNativeMenuArchiveLoad(gfx::Movie&,const std::string&,std::string&) { Check(false,"prompt cases must not dispatch main-menu archive loads");return false; }
bool BeginNativeMenuCheckpointLoad(gfx::Movie&,std::string&) { Check(false,"prompt cases must not dispatch main-menu checkpoint loads");return false; }
bool BeginNativeSaveCurrent(gfx::Movie&,std::string&) { Check(false,"prompt cases must not dispatch saves");return false; }
bool NativeProfileSaveReady(gfx::Movie&,bool&,std::string&) { Check(false,"prompt cases must not query a save transaction");return false; }
bool DeleteHistorySave(const std::string&,uint64_t,std::string&) { Check(false,"prompt cases must not delete saves");return false; }
void CancelNativeOptionsLoadExit() {}
void ProcessMenuMouse(gfx::Movie&) { if (during_mouse) during_mouse(); }
void RefreshPlayerMenuInput(gfx::Movie&) {}
bool CanActivateMainMenu(gfx::Movie&) { return main_menu_active; }
bool CanActivateMultiplayerMenu(gfx::Movie&) { return false; }
bool SettingsMenuDrawReady() { return settings_draw_ready; }
bool PcSettingsOpen() { return pc_settings_open; }
bool OpenPcSettings(int,bool) { return false; }
bool PreviewPcSettings(int,bool) { return false; }
bool ActivatePcSettings(bool) { return false; }
bool PrepareNativeSaveLoad() { return false; }
void SetPcSettingsSuspended(bool) {}
ViewPreferences GetViewPreferences() { return view_preferences; }
void UpdateMainMenuQuit(gfx::Movie&) { ++quit_updates; }
// Tool ownership/geometry has its own exact-GFx bridge fixture.
void UpdateToolWheel(gfx::Movie&) {}
void RefreshNativeTextOnDisplay(gfx::Movie&) {}
uint32_t NativeTextLanguage() { return 1; }
bool ApplyNativeTextLanguage(gfx::Movie&,uint32_t language,std::string& error) { error.clear();return language==1; }
PromptState GetPromptState() { return input_state; }
// The native input-hook suite covers the full video-owner predicate.
bool FullscreenVideoActive() {
    return mem::IsCommitted(0x829361D8) && (kernel::R8(0x829361D8) ||
        (kernel::R32(0x82936328)==2 && kernel::R32(0x829363CC)));
}
void ObserveTitleScreen(uint32_t owner,bool visible) { observed_title_owner=owner;observed_title_visible=visible; }
void ObserveForensicQuestions(uint32_t owner,bool active,ForensicInputMode mode) {
    observed_forensic_owner=owner;observed_forensic_active=active;observed_forensic_mode=mode;
}
void ObserveCameraInput(uint32_t owner,bool active) {observed_camera_owner=owner;observed_camera_active=active;}
uint32_t KeyboardBindingKey(const InputPreferences& preferences,InputAction action) {
    const auto binding=preferences.bindings[size_t(action)];
    for(const auto key:{binding.primary,binding.alternate})
        if(key&&key!=1&&key!=2&&key!=4&&key!=5&&key!=6)return key;
    return 0;
}
void QueueMainMenuHeader(float alpha) { headers.push_back(alpha); }
void QueueNativePrompt(float x, float y, float w, float h, std::string key, float alpha, NativePromptKind kind, int press) {
    queued.push_back({x,y,w,h,alpha,std::move(key),kind,press});
}
std::string InputKeyName(uint32_t key) {
    if (key == 9) return "Tab";
    if (key == 32) return "Space";
    if (key == 16) return "Shift";
    if (key == 17) return "Ctrl";
    if (key == 37) return "Left";
    if (key == 39) return "Right";
    return key >= 32 && key < 127 ? std::string(1, char(key)) : "Key";
}
}
PPC_FUNC(__imp__sub_8221AE28) {
    ++originals;
    if (during_draw) during_draw();
    const auto sp = ctx.r[1];
    std::memset(&ctx, 0x5A, sizeof(ctx)); ctx.r[1] = sp; expected = ctx;
}
#include "../src/game/view_hud_hooks.cpp"
#include "../src/common/native_options.cpp"
#include "../src/game/options_bridge.cpp"
#include "../src/game/save_notice.cpp"
#include "../src/game/forensic_input.cpp"
#include "../src/game/main_menu_availability.cpp"
#include "../src/game/prompt_hooks.cpp"

namespace {
std::map<std::string, Value> properties;
std::set<std::string> dead_clips;
unsigned set_text_calls = 0;
constexpr uint32_t native_root=0x12000,native_table=0x12100,native_environment=0x13000,
    native_strings=0x14000,native_node=0x15000,native_character=0x16000,native_get_environment=0x82FFF000;
std::string resolved_clip;
unsigned resolved_values=0,released_values=0,released_strings=0;
bool invalid_character=false;
bool artwork_present=false, rejected_mask=false;
bool chain_labels_present=true;
bool pause_backdrop_present=true;
bool submit_backing_present=true;
bool camera_glyphs_present=true;
std::map<std::string,uint32_t> fixture_characters;
std::map<std::pair<uint32_t,unsigned>,uint32_t> fixture_children;
std::set<uint32_t> fixture_native_objects,fixture_native_sprites;
uint32_t fixture_next_native=0x47000;
std::string rejected_invoke,invalid_created_result;
std::vector<std::vector<std::pair<double,double>>> mask_polygons;
std::vector<std::vector<std::pair<double,double>>> forensic_mask_polygons;
unsigned artwork_retains=0,artwork_releases=0,artwork_invalidations=0;
constexpr uint32_t native_art=0x18000,art_table=0x18100,art_ref_table=0x18200,
    art_retain=0x82FFF004,art_release=0x82FFF008,art_invalidate=0x82FFF00C,
    native_clone=0x19000,native_copy=0x1A000,native_mask=0x1B000;
constexpr uint32_t native_forensic_clone=0x44000,native_forensic_copy=0x45000,native_forensic_mask=0x46000;
constexpr uint32_t native_chain_left=0x1D100,native_chain_right=0x1D300,
    native_chain_label_left=0x1D500,native_chain_label_right=0x1D600,
    native_evidence_select=0x1D700,native_evidence_backing=0x1D900,
    native_evidence_submit=0x1DB00,native_submit_backing=0x1DD00,
    native_pause_menu=0x1E000,native_pause_backdrop=0x1E300,native_shape_table=0x8200FF08;
constexpr uint32_t native_camera=0x1E600,native_camera_glyphs=0x1E900,native_camera_buttons=0x1EC00,
    native_camera_stick=0x1EF00,native_camera_stick_shape=0x1F200,native_sprite_table=0x8200DCC8;
std::string ReadString(uint32_t address) { return static_cast<const char*>(kernel::HostPtr(address)); }
Value Decode(uint32_t address) {
    Value v; v.type = kernel::R32(address);
    if (v.type == 2) v.number = kernel::R8(address + 8) != 0;
    if (v.type == 3) v.number = std::bit_cast<double>(kernel::R64(address + 8));
    if (v.type == 4) v.text = ReadString(kernel::R32(address + 8));
    return v;
}
void Encode(uint32_t address, const Value& v) {
    kernel::W32(address, v.type); kernel::W64(address + 8, 0);
    if (v.type == 2) kernel::W8(address + 8, v.number != 0);
    if (v.type == 3) kernel::W64(address + 8, std::bit_cast<uint64_t>(v.number));
    if (v.type == 4) { std::memcpy(kernel::HostPtr(strings), v.text.c_str(), v.text.size() + 1); kernel::W32(address + 8, strings); }
}
void Clip(const std::string& path) {
    properties[path] = Value::String(path);
    properties[path + "._visible"] = Value::Bool(true);
    properties[path + "._currentframe"] = Value::Number(1);
    properties[path + "._width"] = Value::Number(40);
    properties[path + "._height"] = Value::Number(67);
    properties[path + "._rotation"] = Value::Number(0);
    for (const char* property : {"._x", "._y"}) properties[path + property] = Value::Number(100);
    for (const char* property : {"._xscale", "._yscale", "._alpha"}) properties[path + property] = Value::Number(100);
}
uint32_t NativeFixtureObject(bool sprite) {
    const uint32_t p=fixture_next_native;fixture_next_native+=0x300;
    Check(fixture_next_native<strings,"native child fixture stays outside guest scratch and string memory");
    fixture_native_objects.insert(p);if(sprite)fixture_native_sprites.insert(p);
    kernel::W32(p,art_table);kernel::W32(p+8,art_ref_table);
    kernel::W16(p+36,0);kernel::W32(p+420,0);kernel::W8(p+424,0);
    for(unsigned i=0;i<4;++i){kernel::W32(p+44+i*8,0x3F800000);kernel::W32(p+48+i*8,0);}
    return p;
}
uint32_t NativeFixtureChild(const std::string& path,unsigned depth,unsigned shape=0) {
    if(!fixture_characters.contains(path))fixture_characters[path]=NativeFixtureObject(true);
    const uint32_t child=NativeFixtureObject(false);
    fixture_children[{fixture_characters[path],depth}]=child;
    if(shape){kernel::W32(child,native_shape_table);kernel::W32(child+20,shape);}
    return child;
}
void Reset() {
    presentation_aspect=16.f/9.f;
    movies.clear(); properties.clear(); queued.clear(); headers.clear(); input_state = {}; guest_calls = originals = quit_updates = 0;
    dead_clips.clear(); set_text_calls = 0;
    fixture_characters.clear();fixture_children.clear();fixture_native_objects.clear();fixture_native_sprites.clear();fixture_next_native=0x47000;
    resolved_clip.clear();resolved_values=released_values=released_strings=0;
    invalid_character=false;
    observed_forensic_owner=0;observed_forensic_active=false;
    observed_camera_owner=0;observed_camera_active=false;
    artwork_present=false;rejected_mask=false;rejected_invoke.clear();invalid_created_result.clear();mask_polygons.clear();artwork_retains=artwork_releases=artwork_invalidations=0;
    forensic_mask_polygons.clear();
    chain_labels_present=pause_backdrop_present=submit_backing_present=camera_glyphs_present=true;
    for(uint32_t p:{native_character,native_clone,native_copy,native_mask,native_art,native_forensic_clone,native_forensic_copy,native_forensic_mask,
                   native_chain_left,native_chain_right,native_chain_label_left,native_chain_label_right,
                   native_evidence_select,native_evidence_backing,native_evidence_submit,native_submit_backing,native_pause_menu,native_pause_backdrop,
                   native_camera,native_camera_glyphs,native_camera_buttons,native_camera_stick,native_camera_stick_shape}) {
        kernel::W32(p,art_table);kernel::W32(p+8,art_ref_table);kernel::W16(p+36,0);kernel::W32(p+420,0);kernel::W8(p+424,0);
        for(unsigned i=0;i<4;++i){kernel::W32(p+44+i*8,0x3F800000);kernel::W32(p+48+i*8,0);}
    }
    kernel::W32(native_evidence_backing+68,0x3F000000);kernel::W32(native_evidence_backing+72,0);
    kernel::W32(native_submit_backing+68,0x3F000000);kernel::W32(native_submit_backing+72,0);
    kernel::W32(native_camera_buttons,native_shape_table);kernel::W32(native_camera_buttons+20,87);
    kernel::W32(native_camera_stick_shape,native_shape_table);kernel::W32(native_camera_stick_shape+20,27);
    kernel::W32(native_camera_glyphs,native_sprite_table);kernel::W32(native_camera_stick,native_sprite_table);
    kernel::W32(native_sprite_table+20,art_invalidate);
    const std::array<float,6> camera_matrix={1,0,4312,0,1,8763};
    for(unsigned i=0;i<6;++i)kernel::W32(native_camera_glyphs+76+i*4,std::bit_cast<uint32_t>(camera_matrix[i]));
    kernel::W32(native_pause_backdrop,native_shape_table);kernel::W32(native_pause_backdrop+20,170);
    kernel::W32(native_shape_table+20,0x82241910);
    kernel::W32(native_forensic_copy,native_shape_table);kernel::W32(native_forensic_copy+20,119);
    for(unsigned i=0;i<6;++i)kernel::W32(native_art+76+i*4,(i==0||i==4)?0x3F800000:0);
    for(unsigned i=0;i<6;++i)kernel::W32(native_pause_backdrop+76+i*4,std::bit_cast<uint32_t>((i==0||i==4)?1.0f:0.0f));
    for(unsigned d=0;d<=24;++d){uint32_t p=0x1C000+d*0x80;kernel::W32(p,art_table);kernel::W32(p+68,0x3F800000);kernel::W32(p+72,0);}
    kernel::W32(native_art,art_table);kernel::W32(native_art+8,art_ref_table);
    kernel::W32(art_table+20,art_invalidate);kernel::W32(art_ref_table,art_retain);kernel::W32(art_ref_table+4,art_release);
    for(unsigned i=0;i<4;++i){kernel::W32(native_art+44+i*8,0x3F800000);kernel::W32(native_art+48+i*8,0);}
    bad_stack = bad_attract = false; during_draw = {};
    settings_draw_ready=pc_settings_open=false;
    main_menu_active=false;rex_online=false;
    saving_localization="Saving content. Please don't turn off your console.";rejected_set.clear();
    antenna_stick.clear();
    during_mouse = {}; during_set_text = {}; view_preferences = {};
    kernel::W8(0x829361D8, 0);
    kernel::W32(0x82936328, 0); kernel::W8(0x829363E4, 0);
    kernel::W32(0x829363CC,0);
    kernel::W32(object, 0x8200B5A0); kernel::W32(object + 4, 0x11000);
    kernel::W32(0x11000+36,native_root);kernel::W32(native_root,native_table);
    kernel::W32(native_table+64,native_get_environment);
    kernel::W32(native_environment+132,native_strings);kernel::W32(native_node,3);
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)].primary = 'E';
    input_state.preferences.bindings[size_t(condemned2::InputAction::Kick)].primary = 32;
    input_state.preferences.bindings[size_t(condemned2::InputAction::PrimaryAttack)].primary = 1;
    input_state.preferences.bindings[size_t(condemned2::InputAction::SecondaryAttack)].primary = 2;
    input_state.preferences.bindings[size_t(condemned2::InputAction::Block)].primary = 4;
    input_state.preferences.bindings[size_t(condemned2::InputAction::Flashlight)].primary = 'F';
    input_state.preferences.bindings[size_t(condemned2::InputAction::Walk)].primary = 17;
    input_state.preferences.bindings[size_t(condemned2::InputAction::MoveForward)].primary = 'W';
    input_state.preferences.bindings[size_t(condemned2::InputAction::MoveBackward)].primary = 'S';
    input_state.preferences.bindings[size_t(condemned2::InputAction::MoveLeft)].primary = 'A';
    input_state.preferences.bindings[size_t(condemned2::InputAction::MoveRight)].primary = 'D';
}
void Run(uint32_t movie = object) {
    PPCContext ctx{}; ctx.r[1] = top; ctx.r[3] = movie;
    const unsigned count = originals;
    sub_8221AE28(ctx, kernel::g_base);
    Check(originals == count + 1, "original Display executes once");
    Check(std::memcmp(&ctx, &expected, sizeof(ctx)) == 0, "complete original context preserved after queries and restoration");
}
bool ContainsCaption(const std::string& text) {
    for (const auto& [path, value] : properties)
        if (path.ends_with(".htmlText") && value.text.find(text) != std::string::npos) return true;
    return false;
}
void Restored(const std::string& original) {
    Check(properties[original + "._visible"].number == 1, "original native glyph visibility restored");
    for (const auto& [path, value] : properties)
        if (path.find(".__pc_prompt_") != std::string::npos && path.ends_with("._visible"))
            Check(value.number == 0, "replacement hidden outside native draw");
}
}
namespace kernel {
uint64_t CallGuest(PPCContext& ctx, uint32_t fn, const uint32_t* args, size_t count) {
    ++guest_calls;
    Check(ctx.r[1] == top - 0x4000, "guest calls use private bounded stack");
    if (fn == 0x82323AB8) {
        const auto key=ReadString(args[0]);
        Check(count == 1 && (key == "#IDS_SELECT"||key=="#IDS_CHECKPOINT_SAVE"), "exact localization ABI");
        std::strcpy(static_cast<char*>(HostPtr(strings)),key=="#IDS_SELECT"?"Select":saving_localization.c_str()); return strings;
    }
    if(fn==native_get_environment) {
        Check(count==1&&args[0]==native_root,"live-character environment uses root vtable+64");return native_environment;
    }
    if(fn==0x822775E8) {
        Check(count==2&&args[0]==native_strings+532,"native AS string interning ABI");
        resolved_clip=ReadString(args[1]);return native_node;
    }
    if(fn==0x8225E9B0) {
        Check(count==7&&args[0]==native_environment&&R32(args[1])==native_node&&
            args[3]==0&&args[4]==0&&args[5]==0&&args[6]==0,"raw value resolver exact environment/string/output ABI");
        Check(R32(native_node)>0&&R64(args[2])==0&&R64(args[2]+8)==0,"raw value starts empty and interned string retained");
        if(!properties.contains(resolved_clip))return 0;
        W8(args[2],properties.contains(resolved_clip+"._visible")?6:4);W32(args[2]+4,0x17000);
        ++resolved_values;return 1;
    }
    if(fn==0x8227B4F0) {
        Check(count==2&&R8(args[0])==6&&R32(args[0]+4)==0x17000&&args[1]==native_environment,
            "live character resolves retained internal type6 handle with environment");
        return dead_clips.contains(resolved_clip)?0:invalid_character?0x70000:
            fixture_characters.contains(resolved_clip)?fixture_characters.at(resolved_clip):
            resolved_clip.ends_with(".__pc_response_art")?native_clone:resolved_clip.ends_with(".__pc_response_mask")?native_mask:
            resolved_clip.starts_with("_root.__pc_pad_")?(resolved_clip.ends_with("_art")?native_clone:native_mask):
            resolved_clip.ends_with(".__pc_forensic_art")?native_forensic_clone:resolved_clip.ends_with(".__pc_forensic_mask")?native_forensic_mask:
            resolved_clip.ends_with(".EVD_Select")?native_evidence_select:
            resolved_clip.ends_with(".ActivateY_m")?native_evidence_submit:
            resolved_clip.ends_with(".Menu_Pause_m")?native_pause_menu:
            resolved_clip.ends_with(".c_PlayerCameraHUD")?native_camera:
            resolved_clip.ends_with(".chain_L")?native_chain_left:resolved_clip.ends_with(".chain_R")?native_chain_right:native_character;
    }
    if(fn==0x8227BF48) {
        Check(count==1&&R8(args[0])>=4,"internal resolved value released on live and dead paths");++released_values;return 0;
    }
    if(fn==0x82250A90) {
        if(fixture_native_sprites.contains(args[0])) {
            Check(count==2,"registered native prompt child uses exact display-list lookup ABI");
            const auto child=fixture_children.find({args[0],args[1]});
            return child==fixture_children.end()?0:child->second;
        }
        if(args[0]==native_camera) {
            Check(count==2&&args[1]==21,"camera replacement queries only authored prompt group depth21");
            return camera_glyphs_present?native_camera_glyphs:0;
        }
        if(args[0]==native_camera_glyphs) {
            Check(count==2&&(args[1]==3||args[1]==4),"camera glyph validation checks exact button and stick children");
            return args[1]==3?native_camera_buttons:native_camera_stick;
        }
        if(args[0]==native_camera_stick) {
            Check(count==2&&args[1]==1,"camera stick validation checks its exact bitmap child");
            return native_camera_stick_shape;
        }
        if(args[0]==native_pause_menu) {
            Check(count==2&&args[1]==4,"pause coverage queries only the authored background shape depth4");
            return pause_backdrop_present?native_pause_backdrop:0;
        }
        if(args[0]==native_evidence_select) {
            Check(count==2&&args[1]==(resolved_clip.starts_with("_root.player.c_PlayerDecision.")?13:12),
                  "question Select resolves its exact authored circular backing depth");
            return native_evidence_backing;
        }
        if(args[0]==native_evidence_submit) {
            Check(count==2&&args[1]==3,"forensic Submit resolves only its separate authored circular backing depth3");
            return submit_backing_present?native_submit_backing:0;
        }
        if(args[0]==native_chain_left||args[0]==native_chain_right) {
            Check(count==2&&args[1]==7,"chain replacement resolves only the separate authored LT/RT label depth7");
            return !chain_labels_present?0:args[0]==native_chain_left?native_chain_label_left:native_chain_label_right;
        }
        Check(count==2&&(args[0]==native_character||args[0]==native_clone||args[0]==native_forensic_clone),"exact native display-list lookup parent ABI");
        const auto lesson=properties.find("_root.player.c_PlayerTutorialScreen.tutorial_m_cont._currentframe");
        const bool chain=lesson!=properties.end()&&lesson->second.number==76;
        const unsigned depth=chain?9:8;
        if(args[0]==native_character){Check(args[1]==depth,"only the authored illustration depth is touched");return artwork_present?native_art:0;}
        if(args[1]==depth)return args[0]==native_forensic_clone?native_forensic_copy:native_copy;
        Check(args[1]==5||args[1]==6||(chain&&args[1]==10)||(args[1]>=11&&args[1]<=21)||args[1]==24,"only authored clone text/backdrop depths are suppressed");
        return 0x1C000+args[1]*0x80;
    }
    if(fn==0x82287AE0) {
        Check(count==1,"native Sprite cast takes embedded AS object at+100");
        if(args[0]==native_camera_glyphs+100||args[0]==native_camera_stick+100)
            Check(R32(args[0]-100)==native_sprite_table,"unnamed camera child must prove Sprite type before dereferencing its AS vtable");
        return (fixture_native_sprites.contains(args[0]-100)||args[0]==native_character+100||args[0]==native_clone+100||args[0]==native_mask+100||
                args[0]==native_forensic_clone+100||args[0]==native_forensic_mask+100||
                args[0]==native_chain_left+100||args[0]==native_chain_right+100||args[0]==native_evidence_select+100||
                args[0]==native_evidence_submit+100||args[0]==native_pause_menu+100||args[0]==native_camera+100||
                args[0]==native_camera_glyphs+100||args[0]==native_camera_stick+100)?args[0]-100:0;
    }
    if(fn==0x8229F340) {
        Check(count==1&&args[0]==native_character+152,"native next depth queries retained parent display list");
        return 16483;
    }
    if(fn==0x822513C0) {
        const uint32_t mask=args[0]==native_forensic_clone?native_forensic_mask:native_mask;
        Check(count==2&&(args[0]==native_clone||args[0]==native_forensic_clone)&&(args[1]==0||args[1]==mask),"native mask applies only to matching isolated artwork clone, never tutorial text/backdrop");
        if(!rejected_mask){W32(args[0]+420,args[1]);W8(mask+424,args[1]?64:0);}return 0;
    }
    if(fn==art_retain||fn==art_release||fn==art_invalidate||fn==0x82241910) {
        Check(fixture_native_objects.contains(args[0])||args[0]==native_character||args[0]==native_clone||args[0]==native_copy||args[0]==native_mask||args[0]==native_art||
              args[0]==native_forensic_clone||args[0]==native_forensic_copy||args[0]==native_forensic_mask||
              args[0]==native_chain_left||args[0]==native_chain_right||args[0]==native_chain_label_left||args[0]==native_chain_label_right||
              args[0]==native_evidence_select||args[0]==native_evidence_backing||args[0]==native_pause_menu||args[0]==native_pause_backdrop||
              args[0]==native_evidence_submit||args[0]==native_submit_backing||
              args[0]==native_camera||args[0]==native_camera_glyphs||args[0]==native_camera_buttons||
              args[0]==native_camera_stick||args[0]==native_camera_stick_shape||
              (fn==art_invalidate&&args[0]>=0x1C000&&args[0]<=0x1CC00),"native lifetime/color access stays on verified tutorial objects");
        if(fn==art_retain){Check(count==1,"native character retain ABI");++artwork_retains;}
        if(fn==art_release){Check(count==1&&artwork_retains>artwork_releases,"native character release balances ownership");++artwork_releases;}
        if(fn==art_invalidate||fn==0x82241910){Check(count==2&&args[1]==0,"native Color invalidation ABI");++artwork_invalidations;}
        return 0;
    }
    if(fn==0x82277360) {
        Check(count==1&&args[0]==native_node&&R32(native_node)==0,"interned string released when count reaches zero");++released_strings;return 0;
    }
    Check(args[0] == object, "original movie object used");
    const std::string path = ReadString(args[1]);
    Check(path != "_root.player._visible", "plain player_all owner has no MovieClip visibility property");
    if (fn == 0x8221A2A0) {
        Check(count == 3, "GetVariable wrapper argument order");
        if (path.ends_with("._visible"))
            Check(!dead_clips.contains(path.substr(0,path.size()-9)), "retained removed MovieClip must not reach native _visible traversal");
        const auto it = properties.find(path);
        if (it == properties.end()) return 0;
        const uint32_t request = R32(args[2]);
        Check(request == 0 || request == it->second.type + 16, "GFx requested conversion matches property type");
        Encode(args[2], it->second);
    } else if (fn == 0x8221A288) {
        Check(count == 3, "SetVariable wrapper argument order");
        if(path.ends_with("._visible"))
            Check(!dead_clips.contains(path.substr(0,path.size()-9)), "removed MovieClip must not receive visibility restoration");
        if(path==rejected_set)return 0;properties[path] = Decode(args[2]);
    } else if (fn == 0x8221A8E0) {
        Check(count == 5, "Invoke wrapper ABI includes return value before args and count");
        std::vector<Value> values;
        for (unsigned i = 0; i < args[4]; ++i) values.push_back(Decode(args[3] + i * 16));
        const size_t dot = path.rfind('.'); const std::string parent = path.substr(0, dot), method = path.substr(dot + 1);
        if(path==rejected_invoke)return 0;
        if(method=="getNextHighestDepth") {Encode(args[2],Value::Number(100));}
        else if(method=="duplicateMovieClip"||method=="createEmptyMovieClip") {
            Check(values.size()==2&&values[0].type==4&&values[1].type==3,"native private-clip creation ABI");
            const std::string result="_root."+values[0].text;Clip(result);properties[result+"._parent"]=Value::String("_root");
            properties[result+"._x"]=properties[result+"._y"]=Value::Number(0);Encode(args[2],Value::String(result));
            if(method==invalid_created_result)W32(args[2],7); // Native creation completed; external value cannot be read.
        } else if(method=="gotoAndStop") {
            Check(values.size()==1&&((parent=="_root.__pc_response_art"&&values[0].number==36)||
                (parent=="_root.__pc_forensic_art"&&values[0].number==185)||
                parent=="_root.__pc_pad_"+std::to_string(unsigned(values[0].number))+"_art"),"isolated native illustration clone stops at its exact authored frame");properties[parent+"._currentframe"]=values[0];
        } else if(method=="removeMovieClip") {
            Check(parent.starts_with("_root.__pc_response_")||parent.starts_with("_root.__pc_forensic_")||parent.starts_with("_root.__pc_pad_"),"cleanup removes only owned helper clips");
            for(auto it=properties.begin();it!=properties.end();)if(it->first==parent||it->first.starts_with(parent+'.'))it=properties.erase(it);else ++it;
        } else if(method=="beginFill"||method=="moveTo"||method=="lineTo"||method=="endFill") {
            const bool forensic=parent=="_root.__pc_forensic_mask";
            Check(forensic||parent=="_root.__pc_response_mask"||(parent.starts_with("_root.__pc_pad_")&&parent.ends_with("_mask")),"vector drawing only builds the private native mask");
            auto& polygons=forensic?forensic_mask_polygons:mask_polygons;
            if(method=="beginFill"){Check(values.size()==2&&values[0].number==0xFFFFFF&&values[1].number==100,"opaque native mask fill");W32((forensic?native_forensic_mask:native_mask)+416,0x1D000);polygons.emplace_back();}
            else if(method=="endFill")Check(!polygons.empty()&&polygons.back().size()>=3,"mask closes an explicit filled polygon");
            else {Check(values.size()==2&&values[0].type==3&&values[1].type==3&&!polygons.empty(),"native mask vector-coordinate ABI");polygons.back().emplace_back(values[0].number,values[1].number);}
        } else if (method == "SetText") {
            ++set_text_calls;
            Check(values.size() == 1 && values[0].type == 4, "original inline parser receives full string argument");
            properties[parent + ".currText"] = values[0];
            for (auto& [path, value] : properties)
                if (path.starts_with(parent + ".icons.") && path.ends_with("._visible")) value = Value::Bool(values[0].text.find('<') != std::string::npos);
            if(during_set_text)during_set_text(parent,values[0].text);
        } else if(method=="getInstanceAtDepth") {
            Check(parent.ends_with(".LTriggerPrompt.radioTVarrow")&&values.size()==1&&values[0].type==3&&values[0].number==-16382,
                "antenna lookup uses only the exact authored right-stick depth2");
            if(antenna_stick.empty())return 0;Encode(args[2],Value::String(antenna_stick));
        } else Check(false, "only verified native AS methods invoked");
    } else Check(false, "only exact TU GFx and localization entries called");
    std::memset(&ctx, 0xCC, sizeof(ctx)); return 1;
}
}
int main() {
    kernel::g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, size_t{1} << 32, MEM_RESERVE, PAGE_NOACCESS));
    Check(kernel::g_base != nullptr, "reserve guest space");
    Check(VirtualAlloc(kernel::g_base + object, 0x50000, MEM_COMMIT, PAGE_READWRITE) != nullptr, "commit bounded movie and stack storage");
    Check(VirtualAlloc(kernel::g_base + 0x82936000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr, "commit exact native attract flag page");
    Check(VirtualAlloc(kernel::g_base + 0x8200F000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr,"commit exact native shape vtable fixture page");
    Check(VirtualAlloc(kernel::g_base + 0x8200D000, 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr,"commit exact native Sprite vtable fixture page");
    Reset(); Run(); Check(properties.empty() && queued.empty(), "unrelated movie unchanged");
    for(float aspect:{7.f/3.f,3440.f/1440.f,32.f/9.f})for(bool controller:{false,true}) {
        Reset();Clip("_root");presentation_aspect=aspect;
        if(controller)input_state.device=condemned2::PromptDevice::Controller;
        const double ratio=(16.0/9.0)/aspect;
        during_draw=[&] {
            Check(std::abs(properties["_root._x"].number-(640+(100-640)*ratio))<1e-6&&
                  std::abs(properties["_root._xscale"].number-100*ratio)<1e-6,
                  "native Display centers and compresses UI for selected physical aspect in both input modes");
            Check(properties["_root._y"].number==100&&properties["_root._yscale"].number==100,
                  "presentation keeps native vertical scale and authored position");
            PPCContext nested_context{};nested_context.r[1]=top;
            Movie nested_movie(nested_context,object);PresentationDraw nested(nested_movie);
            Check(!nested.changed,"nested Display of same movie cannot double-compress UI");
        };
        during_mouse=[&] {Check(properties["_root._x"].number==100&&properties["_root._xscale"].number==100,
            "native mouse queries see restored uncompressed coordinates");};
        Run();Check(PresentationDraw::active.empty(),"draw owner released after native Display");
    }
    for(const char* root:{"_root.HUD_Container","_root.player.c_PlayerHUD.m_Root"})
        for(float aspect:{16.f/9.f,7.f/3.f,3440.f/1440.f,32.f/9.f})
            for(int state=0;state<4;++state) {
                Reset();Clip("_root");presentation_aspect=aspect;
                const std::string a=std::string(root)+".navMarker0",b=std::string(root)+".navMarker1";
                Clip(a);Clip(b);
                properties[a+"._x"]=Value::Number(state==1?800:1403.75);
                properties[a+"._y"]=Value::Number(290.05);
                properties[b+"._x"]=Value::Number(1402.9);
                properties[b+"._y"]=Value::Number(state==1?300:217.25);
                if(state==2)properties[a+"._visible"]=properties[b+"._visible"]=Value::Bool(false);
                if(state==3){dead_clips.insert(a);dead_clips.insert(b);}
                const auto original_a=properties[a+"._visible"].number,original_b=properties[b+"._visible"].number;
                during_draw=[&] {
                    const bool hidden=state==2||(aspect>1.8f&&state==0);
                    Check(properties[a+"._visible"].number==!hidden&&properties[b+"._visible"].number==!hidden,
                          "only parked live ultrawide navigation placeholders are suppressed; active and hidden markers preserved");
                };
                Run();
                Check(properties[a+"._visible"].number==original_a&&properties[b+"._visible"].number==original_b,
                      "native navigation marker visibility restored after Display");
            }
    for(int rejection=0;rejection<5;++rejection) {
        Reset();Clip("_root");presentation_aspect=32.f/9.f;
        if(rejection==0)rejected_set="_root._xscale";
        if(rejection==1)rejected_set="_root._x";
        if(rejection==2)properties["_root._rotation"]=Value::Number(1);
        if(rejection==3)dead_clips.insert("_root");
        if(rejection==4)presentation_aspect=NAN;
        during_draw=[&] {Check(properties["_root._x"].number==100&&properties["_root._xscale"].number==100,
            "failed or unsupported presentation preserves original native transform");};
        Run();Check(PresentationDraw::active.empty(),"rejected presentation leaves no nested-owner state");
    }
    Reset();
    auto field = [](const std::string& path) {
        Clip(path);
        properties[path + "._height"] = Value::Number(28);
        properties[path + ".htmlText"] = Value::String("<P><FONT FACE=\"Miramonte Pro\" COLOR=\"#CCCCCC\">Select</FONT></P>");
        properties[path + ".text"] = Value::String("Select");
        properties[path + ".background"] = Value::Bool(false);
        properties[path + ".border"] = Value::Bool(false);
        properties[path + ".backgroundColor"] = Value::Number(0xFFFFFF);
        properties[path + ".borderColor"] = Value::Number(0);
    };
    auto equal = [](const auto& before) {
        if (before.size() != properties.size()) return false;
        for (const auto& [path, value] : before) {
            const auto& after = properties.at(path);
            if (value.type != after.type || value.number != after.number || value.text != after.text) return false;
        }
        return true;
    };
    const std::string root = "_root.c_Prompts.m_RootObject", group = root + ".down_prompt";
    auto hierarchy = [&] {
        Clip("_root"); properties["_root._x"] = Value::Number(0); properties["_root._y"] = Value::Number(0);
        Clip(root); properties[root + "._parent"] = Value::String("_root");
        Clip(group); properties[group + "._parent"] = Value::String(root);
    };
    hierarchy();
    properties[group + "._x"] = Value::Number(10); properties[group + "._y"] = Value::Number(20);
    properties[root + "._x"] = Value::Number(200); properties[root + "._y"] = Value::Number(100);
    properties[root + "._xscale"] = Value::Number(50); properties[root + "._rotation"] = Value::Number(90);
    properties[root + "._alpha"] = Value::Number(50);
    const auto before_menu = properties;
    during_draw = [&] {
        Check(equal(before_menu), "native glyph and action labels untouched by host keycap collection");
        Check(queued.size() == 1 && queued[0].key == "Enter", "visible menu action queues its exact keyboard key");
        const auto& q = queued[0];
        Check(std::abs(q.x - 128.5f) < 0.01f && std::abs(q.y - 216.275f) < 0.01f && q.w == 35 && q.h == 17.5f && q.alpha == 0.5f,
            "visible texture-alpha bounds follow ancestor translation, nonuniform scale, rotation and opacity");
    };
    Run(); Check(equal(before_menu), "menu prompt collection has no native property mutations or AS allocation");
    presentation_aspect=32.f/9.f;queued.clear();
    during_draw=[&] {
        Check(queued.size()==1&&std::abs(queued[0].x-128.5f)<.01f&&std::abs(queued[0].y-216.275f)<.01f,
              "wide host keycaps retain original stage coordinates gathered before native compression");
        Check(std::abs(properties["_root._x"].number-320)<.00001&&
              std::abs(properties["_root._xscale"].number-50)<.00001,
              "native art compression occurs only after keycap placement collection");
    };
    Run();Check(equal(before_menu),"wide prompt draw restores exact native properties");
    presentation_aspect=16.f/9.f;
    input_state.device = condemned2::PromptDevice::Controller;
    const unsigned calls = guest_calls; queued.clear();
    during_draw = [&] { Check(queued.empty() && equal(before_menu), "controller receives original glyphs and no queued keycaps"); };
    Run(); Check(set_text_calls==0&&artwork_retains==0&&resolved_values==released_values,
        "controller bypasses keyboard prompt replacement and parser reflow while ownership queries release all references");
    Reset();hierarchy();properties[group+"._currentframe"]=Value::Number(17);
    const auto off_menu=properties;Run();
    Check(queued.empty()&&equal(off_menu),"authored off frame removes menu glyph/caption despite visible parent; no ghost Enter");
    for(const auto& [slot,last]:{std::pair{"down_prompt",16},std::pair{"down_right_prompt",16},
                              std::pair{"right_prompt",16},std::pair{"start_m",8}}) {
        Reset();hierarchy();properties[group+"._visible"]=Value::Bool(false);
        const std::string path=root+"."+slot;Clip(path);properties[path+"._parent"]=Value::String(root);
        properties[path+"._currentframe"]=Value::Number(last);Run();Check(queued.size()==1,"last authored visible prompt frame retains keycap");
        queued.clear();properties[path+"._currentframe"]=Value::Number(last+1);Run();Check(queued.empty(),"first authored off frame clears keycap immediately");
        properties[path+"._currentframe"]=Value::Number(1);Run();Check(queued.size()==1,"native prompt recreation shows keycap without a cache delay");
        queued.clear();properties.erase(path+"._currentframe");Run();Check(queued.empty(),"unknown slot timeline falls back to original native art");
    }
    Reset();hierarchy();kernel::W8(0x829361D8,1);const auto attract_menu=properties;Run();
    Check(queued.empty()&&equal(attract_menu),"exact active attract movie suppresses retained menu cap without changing native input or art");
    kernel::W8(0x829361D8,0);Run();Check(queued.size()==1,"attract exit restores current native menu prompt immediately");
    Reset();hierarchy();kernel::W32(0x82936328,2);kernel::W32(0x829363CC,0x12345678);const auto video_menu=properties;Run();
    Check(queued.empty()&&equal(video_menu),"native fullscreen gameplay video suppresses retained menu caps");
    kernel::W32(0x829363CC,0);Run();Check(queued.size()==1,"native video close restores current prompt on next draw");
    queued.clear();kernel::W32(0x82936328,1);kernel::W32(0x829363CC,0x12345678);Run();
    Check(queued.size()==1,"inactive gameplay video handle does not suppress frontend input");
    for(auto device:{condemned2::PromptDevice::KeyboardMouse,condemned2::PromptDevice::Controller}) {
        Reset();hierarchy();properties[group+"._visible"]=Value::Bool(false);
        main_menu_active=true;input_state.device=device;
        properties["_root.g_MainMenu.m_nFocusIndex"]=Value::Number(2);
        properties["_root.g_MainMenu.m_FrameLabels.2"]=Value::String("instantaction");
        const auto filter=root+".left_prompt_left";Clip(filter);
        properties[filter+"._parent"]=Value::String(root);
        properties[filter+".txt.text"]=Value::String("#ScreenMulti_FiltersTab");
        during_draw=[&]{Check(!properties[filter+"._visible"].number&&queued.empty(),
            "unavailable Instant Action hides native Filters before keyboard keycap collection for either device");};
        during_mouse=[&]{Check(properties[filter+"._visible"].number,
            "Filters native state restores before subsequent menu input");};
        Run();Check(properties[filter+"._visible"].number,"Filters draw scope restores native visibility");
    }
    Reset(); hierarchy(); properties[root + "._visible"] = Value::Bool(false); Run(); Check(queued.empty(), "hidden ancestor suppresses keycap");
    Reset(); hierarchy(); properties.erase(group + "._rotation"); const auto incomplete = properties;
    Run(); Check(queued.empty() && equal(incomplete), "missing native transform falls back without changing prompt");
    Reset(); hierarchy(); properties[root + "._parent"] = Value::String(root); Run(); Check(queued.empty(), "cyclic clip ancestry rejected");
    Reset(); hierarchy(); properties[group + "._visible"] = Value::Bool(false);
    const std::string start = root + ".start_m"; Clip(start); properties[start + "._parent"] = Value::String(root);
    Run(); Check(queued.size() == 1 && queued[0].key == "Press Any Key to continue" && queued[0].kind == condemned2::NativePromptKind::TitleText, "title replaces the complete caption rather than covering Start with a wider keycap");
    Check(observed_title_owner==object&&observed_title_visible,"visible authored title registers its movie for any-key input");
    during_draw=[&]{Check(!properties[start+"._visible"].number,"whole original Start caption is hidden during PC title drawing");};Run();during_draw={};
    Check(properties[start+"._visible"].number,"native title visibility restores after drawing");
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(observed_title_visible&&queued.empty()&&properties[start+"._visible"].number,"controller artwork stays original while a fresh keyboard key can still start");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[root+"._alpha"]=Value::Number(0);Run();Check(!observed_title_visible,"fully faded title cannot arm any-key input");properties[root+"._alpha"]=Value::Number(100);
    properties[start+"._currentframe"]=Value::Number(9);Run();Check(!observed_title_visible,"native title off frame cancels any-key ownership");properties[start+"._currentframe"]=Value::Number(1);
    kernel::W8(0x829361D8,1);Run();Check(!observed_title_visible,"attract video cannot inherit retained title any-key eligibility");kernel::W8(0x829361D8,0);
    kernel::W32(0x82936328,2);kernel::W32(0x829363CC,0x12345678);Run();Check(!observed_title_visible,"fullscreen video cannot inherit retained title any-key eligibility");
    Reset(); bad_stack = true; Run(); Check(guest_calls == 0, "uncommitted private stack falls back safely");
    Check(quit_updates==0,"invalid native movie skips quit-row update");
    Reset();during_draw=[] { Check(quit_updates==1,"native quit-row update precedes original display"); };Run();
    Check(quit_updates==1,"valid display invokes quit-row update once");
    Reset();input_state.device=condemned2::PromptDevice::Controller;Run();
    Check(quit_updates==1,"controller display also updates the native Quit row");
    Reset(); kernel::W32(object, 0xDEADBEEF); Run(); Check(guest_calls == 0, "foreign wrapper cannot call TU bridge");
    Reset(); const std::string hud = "_root.player.c_PlayerHUD", activate = hud + ".m_SyncRoot.optionalAction_m.a_icon";
    properties[hud + ".m_Root._visible"] = Value::Bool(true); Clip(activate);
    const std::string action = hud + ".m_SyncRoot.optionalAction_m";
    Clip("_root"); properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    Clip(hud+".m_SyncRoot"); properties[hud+".m_SyncRoot._parent"]=Value::String("_root");
    Clip(action); properties[action+"._parent"]=Value::String(hud+".m_SyncRoot");
    properties[activate+"._parent"]=Value::String(action);
    field(action + ".activation_txt"); field(action + ".activation_txt_shadow");
    properties[action + ".activation_txt.text"] = Value::String("Slide Through");
    const auto action_style=properties[action+".activation_txt.htmlText"].text;
    const auto shadow_style=properties[action+".activation_txt_shadow.htmlText"].text;
    properties[action+".responseTimer._currentframe"]=Value::Number(42);
    const std::string parser = hud + ".tutorialTextParse";
    properties[parser] = properties[parser+".icons"] = Value::String("[object Object]");
    properties[parser]=Value::String("[object Object]");
    properties[parser+".icons"]=Value::String("[object Array]");
    properties[parser + ".currText"] = Value::String("Press <Kick> then <Block>");
    properties[parser + ".words.length"] = Value::Number(4);
    properties[parser + ".words.0"] = Value::String("Press"); properties[parser + ".words.1"] = Value::String("<Kick>");
    properties[parser + ".words.2"] = Value::String("then"); properties[parser + ".words.3"] = Value::String("<Block>");
    Clip(parser + ".icons.1"); Clip(parser + ".icons.3");
    properties.erase(parser + ".words.length"); Run();
    Check(properties[parser + ".currText"].text == "Press <Kick> then <Block>", "transient parser initialization leaves original prompt intact");
    properties[parser + ".words.length"] = Value::Number(4);
    queued.clear();
    during_draw = [&] {
        Check(queued.size()==1&&queued[0].key=="E"&&!ContainsCaption("[E]"),"response uses a drawn keycap instead of bracketed action text");
        Check(std::abs(queued[0].x-264.85f)<.01f&&std::abs(queued[0].y-327.6f)<.01f&&queued[0].w==35&&queued[0].h==35,
            "response cap covers exact authored A bitmap alpha bounds");
        Check(properties[action+".activation_txt.htmlText"].text==action_style&&properties[action+".activation_txt_shadow.htmlText"].text==shadow_style&&
            properties[action+".responseTimer._currentframe"].number==42,"response label, shadow and timing ring remain native");
        Check(properties[parser + ".currText"].text == "Press <Kick> then <Block>","parser preserves native keyboard and mouse icon slots");
    };
    Run(); Restored(activate); Restored(parser + ".icons.1");
    Check(properties[parser + ".currText"].text == "Press <Kick> then <Block>", "original parser text and glyphs restored immediately after draw");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)] = {'U', 0};
    input_state.preferences.bindings[size_t(condemned2::InputAction::Kick)] = {0, 'K'};
    queued.clear();
    during_draw = [&] { Check(queued.size()==1&&queued[0].key=="U"&&!ContainsCaption("[U]") && properties[parser + ".currText"].text == "Press <Kick> then <Block>", "primary remap updates next draw while incomplete inline geometry keeps native slots"); };
    Run();
    Check(TokenKey(input_state, "<LFire>") == "LMB" && TokenKey(input_state, "<RFire>") == "RMB", "melee left and right trigger labels follow actual backend");
    input_state.melee = false;
    Check(TokenKey(input_state, "<LFire>") == "RMB" && TokenKey(input_state, "<RFire>") == "LMB", "gun aim and fire trigger labels follow actual backend");
    Check(TokenKey(input_state, "<Unknown>").empty(), "unknown semantic icon left original");
    Check(KeyboardText("FLASHLIGHT: Press <Back> to turn on flashlight.", input_state) == "FLASHLIGHT: Press <Back> to turn on flashlight.", "flashlight retains native icon slot for keycap");
    Check(KeyboardText("WALKING QUIET: To walk quietly, push slightly on the <Move>. If you can hear your footsteps so can the enemy.", input_state) ==
        "WALKING QUIET: To walk quietly, hold <Move> while moving. If you can hear your footsteps so can the enemy.",
        "shipped analog walking instruction keeps its native icon slot for the Walk binding");
    during_draw={};queued.clear();properties[activate+"._visible"]=Value::Bool(false);Run();
    Check(queued.empty(),"hidden response action cannot leave a floating keycap");
    properties[activate+"._visible"]=Value::Bool(true);properties.erase(activate+"._rotation");Run();
    Check(queued.empty()&&properties[action+".activation_txt.htmlText"].text==action_style,
        "unavailable response transform retains untouched native label and glyph");
    properties[activate+"._rotation"]=Value::Number(0);input_state.device=condemned2::PromptDevice::Controller;
    Run();Check(queued.empty()&&properties[activate+"._visible"].number==1,"controller keeps original response glyph");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    Clip(hud+".m_Root");properties[hud+".m_Root._parent"]=Value::String("_root");
    const std::string trigger=hud+".m_Root.RTriggerPrompt.RTrigger",magnet=hud+".m_Root.magnet_Select.a_icon";
    for(const auto& glyph:{trigger,magnet}){Clip(glyph);properties[glyph+"._parent"]=Value::String(hud+".m_Root");}
    const auto original_actions=properties;
    Run();Check(queued.size()==2&&queued[0].key=="RMB"&&queued[1].key=="E","trigger and selection also use drawn keys instead of bracketed text");
    Check(queued[0].kind==condemned2::NativePromptKind::Keycap&&queued[1].kind==condemned2::NativePromptKind::Keycap,
        "ordinary trigger and action buttons retain keycap rendering");
    Check(queued[0].x==212&&queued[0].y==215&&queued[0].w==15&&queued[0].h==35&&
        std::abs(queued[1].x-163.85f)<.01f&&std::abs(queued[1].y-227.6f)<.01f&&queued[1].w==35&&queued[1].h==35,
        "trigger and selection keycaps use exact native texture-alpha bounds");
    Check(equal(original_actions),"action keycap collection makes no native mutations");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    Clip(hud+".m_Root");properties[hud+".m_Root._parent"]=Value::String("_root");
    const std::string adjust=hud+".m_Root.LTriggerPrompt",arrows=adjust+".radioTVarrow";
    Clip(adjust);properties[adjust+"._parent"]=Value::String(hud+".m_Root");
    properties[adjust+".caption.text"]=Value::String("Adjust");
    Clip(arrows);properties[arrows+"._parent"]=Value::String(adjust);
    properties[arrows+"._x"]=Value::Number(524.55);properties[arrows+"._y"]=Value::Number(21.65);
    antenna_stick=arrows+".instance37";Clip(antenna_stick);properties[antenna_stick+"._parent"]=Value::String(arrows);
    properties[antenna_stick+"._x"]=Value::Number(35.35);properties[antenna_stick+"._y"]=Value::Number(-18.65);
    properties[hud+".activateObjectClipState"]=Value::String("ReleaseAntenna");
    const auto antenna_before=properties;
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="Mouse"&&queued[0].kind==condemned2::NativePromptKind::MouseMove&&
                         !properties[antenna_stick+"._visible"].number,
        "antenna Adjust replaces its stick with the animated mouse symbol, not a boxed text keycap");
        Check(properties[arrows+"._visible"].number&&properties[adjust+".caption.text"].text=="Adjust","red adjustment arrows and native action label stay visible");};
    Run();Check(equal(antenna_before),"antenna prompt is fully restored after Display");
    Check(std::abs(queued[0].x-757.9f)<.01f&&std::abs(queued[0].y-203.f)<.01f&&queued[0].w==64&&queued[0].h==64,
        "antenna replacement uses exact stick shape bounds and authored parent placement");
    during_draw={};queued.clear();input_state.device=condemned2::PromptDevice::Controller;Run();
    Check(queued.empty()&&equal(antenna_before),"controller retains the actual antenna stick artwork unchanged");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[hud+".activateObjectClipState"]=Value::String("Activate");Run();
    Check(queued.empty(),"ordinary interaction cannot show an antenna mouse prompt");
    properties[hud+".activateObjectClipState"]=Value::String("ReleaseAntenna");
    properties[arrows+"._alpha"]=Value::Number(25);Run();
    Check(queued.size()==1&&queued[0].kind==condemned2::NativePromptKind::MouseMove&&queued[0].alpha==.25f&&properties[antenna_stick+"._visible"].number,
        "antenna mouse symbol follows native fade while its stick glyph restores afterwards");
    properties[arrows+"._alpha"]=Value::Number(100);queued.clear();
    properties[adjust+"._visible"]=Value::Bool(false);Run();
    Check(queued.empty(),"hidden native Adjust parent cannot leave a floating Mouse caption");
    properties[adjust+"._visible"]=Value::Bool(true);dead_clips.insert(arrows);Run();
    Check(queued.empty(),"removed antenna group is guarded before unnamed-child lookup");
    dead_clips.clear();dead_clips.insert(antenna_stick);Run();
    Check(queued.empty(),"removed depth-returned stick is guarded before property traversal");
    dead_clips.clear();const auto correct_stick=antenna_stick;antenna_stick.clear();Run();
    Check(queued.empty()&&equal(antenna_before),"failed native depth lookup retains the complete native prompt");
    antenna_stick="_root.unrelated.stick";Run();Check(queued.empty(),"foreign returned character path is rejected before traversal");
    antenna_stick=correct_stick;rejected_set=antenna_stick+"._visible";Run();
    Check(queued.empty()&&equal(antenna_before),"failed native stick suppression does not overlay a second glyph");
    rejected_set.clear();properties[antenna_stick+"._rotation"]=Value::Number(90);Run();
    Check(queued.size()==1&&queued[0].kind==condemned2::NativePromptKind::MouseMove&&queued[0].w==64&&queued[0].h==64&&
          std::abs(queued[0].x-695.9f)<.01f&&std::abs(queued[0].y-201.f)<.01f,
          "mouse symbol bounds follow live native glyph rotation and placement");
    properties[antenna_stick+"._rotation"]=Value::Number(0);queued.clear();during_draw=[&]{dead_clips.insert(antenna_stick);};Run();
    Check(queued.size()==1,"removed-during-Display antenna glyph safely skips restoration lookup");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    Clip(hud+".m_Root");properties[hud+".m_Root._parent"]=Value::String("_root");
    const std::string release=hud+".m_Root.RTriggerPrompt";
    Clip(release);properties[release+"._parent"]=Value::String(hud+".m_Root");
    Clip(trigger);properties[trigger+"._parent"]=Value::String(release);
    properties[release+".promptText.text"]=Value::String("Release");
    properties[release+".promptText_shadow.text"]=Value::String("Release");
    properties[hud+".activateObjectClipState"]=Value::String("ReleaseAntenna");
    const auto release_before=properties;
    during_draw=[&]{Check(queued.size()==1&&queued[0].kind==condemned2::NativePromptKind::MouseButton&&queued[0].key=="RMB"&&
        properties[trigger+"._visible"].number==0&&queued[0].w==28&&queued[0].h==35,"antenna Release replaces the original RT glyph with a full-height centered right-button mouse symbol");
        Check(properties[release+".promptText.text"].text=="Release"&&properties[release+".promptText_shadow.text"].text=="Release",
              "antenna Release caption and shadow remain native and visible");};
    Run();Check(equal(release_before),"antenna Release glyph restores after Display without changing caption or timers");
    during_draw={};queued.clear();input_state.preferences.bindings[size_t(condemned2::InputAction::SecondaryAttack)]={'V',0};Run();
    Check(queued.size()==1&&queued[0].key=="V"&&queued[0].kind==condemned2::NativePromptKind::Keycap,"antenna Release retains actual remapped input key");
    queued.clear();input_state.device=condemned2::PromptDevice::Controller;
    during_draw=[&]{Check(queued.empty()&&properties[trigger+"._visible"].number==1,"controller preserves native antenna RT during Display");};Run();
    input_state.device=condemned2::PromptDevice::KeyboardMouse;properties[hud+".activateObjectClipState"]=Value::String("Activate");
    during_draw=[&]{Check(queued.size()==1&&properties[trigger+"._visible"].number==1,"other trigger contexts keep their existing native visibility behavior");};Run();
    properties[hud+".activateObjectClipState"]=Value::String("ReleaseAntenna");during_draw={};queued.clear();
    rejected_set=trigger+"._visible";Run();Check(queued.empty()&&equal(release_before),"failed antenna Release hide retains native RT without a second overlay");
    rejected_set.clear();dead_clips.insert(trigger);Run();Check(queued.empty(),"removed antenna Release glyph is rejected before stale visibility access");
    dead_clips.clear();properties[trigger+"._visible"]=Value::Bool(false);Run();
    Check(queued.empty()&&properties[trigger+"._visible"].number==0,"natively hidden antenna Release stays hidden");
    properties[trigger+"._visible"]=Value::Bool(true);properties[release+"._alpha"]=Value::Number(25);
    during_draw=[&]{Check(queued.size()==1&&queued[0].alpha==.25f&&properties[trigger+"._visible"].number==0,"antenna Release fade never exposes the original RT texture");};Run();
    Check(properties[trigger+"._visible"].number==1,"antenna Release fade restores original glyph after native Display");
    {
        Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
        const auto place=[](const std::string& path,const std::string& parent,double x,double y) {
            Clip(path);properties[path+"._parent"]=Value::String(parent);
            properties[path+"._x"]=Value::Number(x);properties[path+"._y"]=Value::Number(y);
        };
        // player_hud.gfx sprites 711, 602, 605 and 608 in the same Display.
        const auto panel=hud+".m_Root",selection=panel+".magnet_Select",movement=panel+".magnet_Move";
        place(panel,"_root",0,0);place(selection,panel,899.25,491.9);place(magnet,selection,275.5,-31.5);
        place(movement,panel,899.05,535.4);place(release,panel,897.1,607.5);place(trigger,release,238.1,3);
        const auto glyph=NativeFixtureChild(movement,14,601);
        properties[hud+".b_magnetEnabled"]=Value::Bool(true);
        properties[release+".promptText.text"]=Value::String("Release");
        const auto before=properties;
        during_draw=[&]{
            Check(queued.size()==3&&queued[0].key=="RMB"&&queued[1].key=="E"&&queued[2].key=="W/A/S/D",
                  "all three magnet controls use current bindings");
            Check(!properties[trigger+"._visible"].number&&!properties[magnet+"._visible"].number&&kernel::R32(glyph+68)==0&&
                  queued[0].kind==condemned2::NativePromptKind::MouseButton&&properties[release+".promptText.text"].text=="Release",
                  "magnet replaces the RT, A and stick artwork while retaining the Release caption");
            const auto &use=queued[1],&move=queued[2];
            Check(std::abs(move.x-use.x)<.5f&&move.x>899.05-45.5+274.95+8&&move.h==use.h&&move.y>=use.y+use.h+8,
                  "movement cap clears the authored Move Magnet text and Activate keycap");
        };
        Run();Check(equal(before)&&kernel::R32(glyph+68)==0x3F800000,"magnet restores all three glyphs after Display");
        properties[movement+"._visible"]=properties[selection+"._visible"]=Value::Bool(false);
        input_state.preferences.bindings[size_t(condemned2::InputAction::SecondaryAttack)]={'V',0};queued.clear();
        during_draw=[&]{Check(queued.size()==1&&queued[0].key=="V"&&!properties[trigger+"._visible"].number,
                              "magnet Release still replaces RT when movement and activation are disabled");};Run();
        queued.clear();rejected_set=trigger+"._visible";
        during_draw=[&]{Check(queued.empty()&&properties[trigger+"._visible"].number,"failed magnet RT suppression keeps only the native glyph");};Run();
        rejected_set.clear();input_state.device=condemned2::PromptDevice::Controller;
        during_draw=[&]{Check(queued.empty()&&properties[trigger+"._visible"].number,"Xbox magnet Release retains its native trigger");};Run();
    }
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    Clip(hud+".m_Root");properties[hud+".m_Root._parent"]=Value::String("_root");
    const std::string weapon_stats=hud+".m_Root.weapon_stats_m",pickup=weapon_stats+".a_icon";
    Clip(weapon_stats);properties[weapon_stats+"._parent"]=Value::String(hud+".m_Root");
    properties[weapon_stats+"._x"]=Value::Number(200);properties[weapon_stats+"._y"]=Value::Number(300);
    Clip(pickup);properties[pickup+"._parent"]=Value::String(weapon_stats);
    properties[pickup+"._x"]=properties[pickup+"._y"]=Value::Number(0);
    properties[weapon_stats+".weapon_name_txt.text"]=Value::String("2x4 Nails");
    properties[weapon_stats+".damageStats._currentframe"]=Value::Number(4);
    input_state.gameplay=true;
    properties["_root.player"]=Value::String("[object Object]");
    properties["_root.player.current_Hudstate"]=Value::Number(9);
    const auto original_pickup=properties;
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="E"&&properties[pickup+"._visible"].number==0,
        "weapon pickup uses bound Interact key and suppresses only the native A glyph during Display");};
    Run();Check(equal(original_pickup),"weapon name, stats, animation and glyph visibility restore after draw");
    Check(std::abs(queued[0].x-263.85f)<.01f&&std::abs(queued[0].y-427.6f)<.01f&&queued[0].w==35&&queued[0].h==35,
          "weapon pickup keycap follows actual shared sprite566 glyph bounds and live ancestry");
    const auto blocked_pickup=[&]{Check(queued.empty()&&properties[pickup+"._visible"].number==0,
        "pause transition hides native pickup A during Display without publishing a keycap");
        Check(properties[weapon_stats+".weapon_name_txt.text"].text=="2x4 Nails"&&
              properties[weapon_stats+".damageStats._currentframe"].number==4,
              "pause suppression leaves native weapon caption and stats untouched");};
    during_draw=blocked_pickup;queued.clear();properties["_root.player.current_Hudstate"]=Value::Number(1);
    Run();Check(queued.empty()&&properties[pickup+"._visible"].number==1,
        "fresh native single-player pause blocks pickup cap even before backend gameplay changes");
    properties["_root.player.current_Hudstate"]=Value::Number(6);Run();
    Check(queued.empty(),"native multiplayer pause blocks pickup keycap");
    input_state.device=condemned2::PromptDevice::Controller;
    during_draw=[&]{Check(properties[pickup+"._visible"].number==1,"paused controller draw retains native pickup A");};Run();
    Check(queued.empty()&&properties[pickup+"._visible"].number==1,
        "paused controller mode keeps original pickup visibility unchanged");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;during_draw=blocked_pickup;
    properties["_root.player.current_Hudstate"]=Value::Number(0xffffffffu);Run();
    Check(queued.empty(),"uninitialized native HUD state cannot publish pickup cap");
    properties["_root.player.current_Hudstate"]=Value::Number(9);input_state.gameplay=false;Run();
    Check(queued.empty(),"opening and closing menu input ownership blocks a still-visible pickup");
    input_state.gameplay=true;settings_draw_ready=true;Run();
    Check(queued.empty(),"custom settings browse preview suppresses pickup cap");
    settings_draw_ready=false;pc_settings_open=true;Run();
    Check(queued.empty(),"custom settings editing suppresses pickup cap even while suspended");
    pc_settings_open=false;properties.erase("_root.player.current_Hudstate");Run();
    Check(queued.empty(),"missing native HUD state fails closed for pickup only");
    properties.erase("_root.player");Run();
    Check(queued.empty(),"missing plain player owner is rejected before nested HUD-state access");
    properties[pickup+"._visible"]=Value::Bool(false);during_draw=blocked_pickup;Run();
    Check(properties[pickup+"._visible"].number==0,"pause draw preserves a natively hidden pickup glyph after restoration");
    properties[pickup+"._visible"]=Value::Bool(true);dead_clips.insert(pickup);during_draw={};Run();
    Check(queued.empty()&&properties[pickup+"._visible"].number==1,"removed pickup during pause is rejected before visibility access");
    dead_clips.clear();rejected_set=pickup+"._visible";
    during_draw=[&]{Check(queued.empty()&&properties[pickup+"._visible"].number==1,"failed pause suppression leaves native fallback and queues no keycap");};Run();
    rejected_set.clear();during_draw=[&]{blocked_pickup();dead_clips.insert(pickup);};Run();
    Check(queued.empty()&&dead_clips.contains(pickup),"pickup removed during paused Display skips stale restoration");
    dead_clips.clear();properties[pickup+"._visible"]=Value::Bool(true);
    during_draw={};properties["_root.player"]=Value::String("[object Object]");
    properties["_root.player.current_Hudstate"]=Value::Number(9);Run();
    Check(queued.size()==1&&equal(original_pickup),"gameplay resume immediately restores pickup cap without changing native state");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={0,'F'};queued.clear();
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="F","pickup honors alternate-only Interact binding");};Run();
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={1,0};queued.clear();
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="LMB","pickup honors mouse Interact binding");};Run();
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();
    during_draw=[&]{Check(queued.empty()&&properties[pickup+"._visible"].number==1,"controller keeps native pickup A unchanged");};Run();
    input_state.device=condemned2::PromptDevice::KeyboardMouse;during_draw={};dead_clips.insert(pickup);queued.clear();Run();
    Check(queued.empty(),"removed weapon glyph is rejected before any stale property query");
    dead_clips.clear();rejected_set=pickup+"._visible";queued.clear();Run();
    Check(queued.empty()&&equal(original_pickup),"failed native glyph suppression leaves pickup and original caption intact");
    rejected_set.clear();queued.clear();
    during_draw=[&]{dead_clips.insert(pickup);};Run();
    Check(queued.size()==1&&dead_clips.contains(pickup),"glyph removed during Display skips unsafe restoration traversal");
    // Native SyncActionUIDisplay fades only the ordinary HUD; its separate
    // SyncHUD still carries required response/QTE prompts and subtitles.
    during_draw={};dead_clips.clear();properties[pickup+"._visible"]=Value::Bool(true);
    const std::string sync=hud+".m_SyncRoot",response=sync+".optionalAction_m",response_icon=response+".a_icon";
    Clip(sync);properties[sync+"._parent"]=Value::String("_root");
    Clip(response);properties[response+"._parent"]=Value::String(sync);
    Clip(response_icon);properties[response_icon+"._parent"]=Value::String(response);
    properties[sync+".subtitle.text"]=Value::String("Native cinematic subtitle");
    properties[hud+".m_Root._alpha"]=Value::Number(0);kernel::W32(0x82936328,2);
    queued.clear();Run();Check(queued.size()==1,"in-engine cinematic HUD fade hides ordinary pickup while preserving separate response/QTE cap");
    input_state.gameplay=false;queued.clear();Run();Check(queued.size()==1,"blocked camera/manual gameplay input does not hide required response/QTE");
    const auto cinematic_native=properties;kernel::W32(0x829363CC,0x12345678);queued.clear();Run();
    Check(queued.empty()&&equal(cinematic_native),"fullscreen video suppresses retained HUD/response caps without changing native subtitles or interaction state");
    kernel::W32(0x829363CC,0);input_state.gameplay=true;properties[hud+".m_Root._alpha"]=Value::Number(100);Run();
    Check(queued.size()==2,"ordinary gameplay and required response return with current native visibility after video ends");
    Reset(); Clip("_root"); properties["_root._x"] = Value::Number(0); properties["_root._y"] = Value::Number(0);
    Clip(hud + ".m_Root"); properties[hud + ".m_Root._parent"] = Value::String("_root");
    for (const char* side : {"chain_L", "chain_R"}) {
        const std::string path = hud + ".m_Root." + side;
        Clip(path); properties[path + "._parent"] = Value::String(hud + ".m_Root");
        for(const auto suffix:{".bloodSplat",side==std::string("chain_L")?".ltrigger":".rtrigger"}) {
            const std::string child=path+suffix;Clip(child);properties[child+"._parent"]=Value::String(path);
            properties[child+"._x"]=properties[child+"._y"]=Value::Number(0);
        }
    }
    const std::string chain_left=hud+".m_Root.chain_L",chain_right=hud+".m_Root.chain_R",
        left_trigger=chain_left+".ltrigger",right_trigger=chain_right+".rtrigger";
    kernel::W32(native_chain_label_right+68,0x3F400000);kernel::W32(native_chain_label_right+72,0x3E000000);
    const auto combat = properties;
    during_draw=[&] {
        Check(!properties[left_trigger+"._visible"].number&&!properties[right_trigger+"._visible"].number,
            "complete physical trigger clips are hidden during keyboard/mouse draw");
        Check(kernel::R32(native_chain_label_left+68)==0&&kernel::R32(native_chain_label_left+72)==0&&
              kernel::R32(native_chain_label_right+68)==0&&kernel::R32(native_chain_label_right+72)==0,
            "both separate native LT/RT lettering shapes are suppressed, not overlaid");
        Check(properties[chain_left+".bloodSplat._visible"].number&&properties[chain_right+".bloodSplat._visible"].number&&
              properties[left_trigger+"._currentframe"].number==1&&properties[right_trigger+"._currentframe"].number==1,
            "native splatter and trigger timing remain unchanged");
    };
    Run(); Check(queued.size() == 2 && queued[0].key == "LMB" && queued[1].key == "RMB", "combat LT/RT labels follow actual melee mapping");
    Check(queued[0].x==240&&queued[1].x==229&&queued[0].y==230&&queued[1].y==230&&
        queued[0].w==52&&queued[0].h==70&&queued[1].w==52&&queued[1].h==70&&
        queued[0].kind==condemned2::NativePromptKind::MouseButton&&queued[1].kind==condemned2::NativePromptKind::MouseButton,
        "mouse symbols replace triggers at their authored pixel centers, without adjacent duplicate caps");
    Check(equal(combat), "combat host caps leave native animation and timers untouched");
    Check(kernel::R32(native_chain_label_left+68)==0x3F800000&&kernel::R32(native_chain_label_left+72)==0&&
        kernel::R32(native_chain_label_right+68)==0x3F400000&&kernel::R32(native_chain_label_right+72)==0x3E000000&&
        artwork_retains==artwork_releases,"retained native labels restore exact alpha components and release references");
    properties[hud+".activateObjectClipState"]=Value::String("Block");queued.clear();Run();
    Check(queued.size()==2&&queued[0].key=="LMB"&&queued[1].key=="RMB",
        "default grab prompt shows both attack buttons despite the unrelated middle-mouse Block binding");
    during_draw={};properties[chain_left+"._visible"]=Value::Bool(false);queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="RMB",
        "single right finisher step ignores unrelated Block state and the default middle-mouse shortcut");
    properties[chain_left+"._visible"]=Value::Bool(true);properties[chain_right+"._visible"]=Value::Bool(false);queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="LMB","single left finisher step keeps the left attack binding");
    properties[chain_right+"._visible"]=Value::Bool(true);
    input_state.melee = false; queued.clear(); Run();
    Check(queued.size() == 2 && queued[0].key == "RMB" && queued[1].key == "LMB", "combat caps change immediately with gun context");
    during_draw={};input_state.melee=true;
    input_state.preferences.bindings[size_t(InputAction::PrimaryAttack)]={0,'Q'};
    input_state.preferences.bindings[size_t(InputAction::SecondaryAttack)]={5,0};queued.clear();Run();
    Check(queued.size()==2&&queued[0].key=="Q"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&
        queued[0].w==56&&queued[0].h==56&&queued[0].x==238&&queued[0].y==237&&
        queued[1].key=="Mouse4"&&queued[1].kind==condemned2::NativePromptKind::MouseButton,
        "keyboard alternate and remapped side mouse button use the matching bound-action symbols");
    properties[hud + ".activateObjectClipState"] = Value::String("Block");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Block)] = {'V', 0}; queued.clear(); Run();
    Check(queued.size() == 2 && queued[0].key == "Q" && queued[1].key == "Mouse4"&&
        queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&queued[1].kind==condemned2::NativePromptKind::MouseButton,
        "two-trigger grab prompt follows each attack binding even when native action is Block");
    properties[chain_left+"._visible"]=Value::Bool(false);queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="Mouse4","single right step follows its remapped attack button");
    properties[chain_left+"._visible"]=Value::Bool(true);properties[chain_right+"._visible"]=Value::Bool(false);queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="Q","single left step follows its alternate-only attack binding");
    properties[chain_right+"._visible"]=Value::Bool(true);
    properties[chain_left+"._alpha"]=Value::Number(50);properties[left_trigger+"._alpha"]=Value::Number(25);
    queued.clear();Run();Check(queued.size()==2&&queued[0].alpha==.125f&&queued[1].alpha==1,
        "replacement follows each trigger's complete native fade ancestry independently");
    for(int frame:{1,2,6,10,11}) {
        properties[left_trigger+"._currentframe"]=Value::Number(frame);const auto before=properties;queued.clear();Run();
        Check(queued.size()==2&&equal(before),"draw replacement never changes authored up/down/end frame or advances the animation");
        Check(queued[0].press==int(frame>=6)&&queued[1].press==0,"left click follows authored pressed frame independently of right");
    }
    for(int frame=1;frame<=11;++frame) {
        properties[right_trigger+"._currentframe"]=Value::Number(frame);queued.clear();Run();
        Check(queued.size()==2&&queued[1].press==int(frame>=7),"right click follows its distinct authored pressed frame");
    }
    properties[right_trigger+"._currentframe"]=Value::Number(1);
    properties[left_trigger+"._alpha"]=Value::Number(0);queued.clear();Run();
    Check(queued.size()==1&&queued[0].x==229,"fully faded left trigger cannot leave a replacement; right remains");
    properties[left_trigger+"._alpha"]=Value::Number(100);properties[chain_left+"._alpha"]=Value::Number(100);
    properties[chain_left+"._visible"]=Value::Bool(false);queued.clear();Run();
    Check(queued.size()==1,"hidden native chain side suppresses only its matching keycap");properties[chain_left+"._visible"]=Value::Bool(true);
    dead_clips.insert(left_trigger);queued.clear();Run();Check(queued.size()==1,"removed native trigger cannot leave a floating replacement");dead_clips.clear();
    rejected_set=left_trigger+"._visible";const auto failed_combat=properties;queued.clear();Run();
    Check(queued.size()==1&&equal(failed_combat)&&kernel::R32(native_chain_label_left+68)==0x3F800000&&artwork_retains==artwork_releases,
        "failed trigger hiding leaves its label and original pixels intact without leaking references");rejected_set.clear();
    chain_labels_present=false;queued.clear();Run();Check(queued.empty()&&equal(failed_combat),"missing label shape fails closed before any native art is hidden");chain_labels_present=true;
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();
    during_draw=[&]{Check(equal(failed_combat)&&kernel::R32(native_chain_label_left+68)==0x3F800000&&
        kernel::R32(native_chain_label_right+68)==0x3F400000,"controller receives both complete original triggers and lettering");};Run();
    Check(queued.empty(),"controller chain draw queues no keyboard/mouse symbols");input_state.device=condemned2::PromptDevice::KeyboardMouse;
    during_draw=[&]{const auto before=queued.size();PPCContext child{};child.r[1]=top;child.r[3]=object;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.Gameplay(input_state);}Check(queued.size()==before,"reentrant draw cannot duplicate already replaced trigger prompts");};
    queued.clear();Run();Check(queued.size()==2&&equal(failed_combat)&&artwork_retains==artwork_releases,
        "reentrant chain replacement restores every native component and balances retained shapes");during_draw={};
    properties["_root.player"]=Value::String("[object Object]");
    properties["_root.player.current_Hudstate"]=Value::Number(9);input_state.gameplay=false;
    queued.clear();Run();Check(queued.size()==2,
        "scripted camera input suppression alone keeps both required finisher bindings visible");
    const auto paused_chain=[&] {
        Check(queued.empty()&&!properties[chain_left+"._visible"].number&&!properties[chain_right+"._visible"].number,
            "pause suppresses the complete finisher prompts and queues no floating mouse symbols");
        Check(properties[left_trigger+"._visible"].number&&properties[right_trigger+"._visible"].number&&
              properties[chain_left+".bloodSplat._visible"].number&&properties[chain_right+".bloodSplat._visible"].number&&
              kernel::R32(native_chain_label_left+68)==0x3F800000&&kernel::R32(native_chain_label_right+68)==0x3F400000,
            "pause hides only chain parents, preserving child artwork and exact label alpha");
    };
    input_state.gameplay=true;during_draw=paused_chain;
    for(int paused_state:{1,6}) {
        properties["_root.player.current_Hudstate"]=Value::Number(paused_state);const auto before=properties;
        queued.clear();Run();Check(equal(before)&&artwork_retains==artwork_releases,
            "single-player and multiplayer pause suppress both sides before backend ownership changes and restore afterward");
    }
    properties["_root.player.current_Hudstate"]=Value::Number(9);
    const std::string menu_overlay=hud+".m_Root.menu_overlay";
    Clip(menu_overlay);properties[menu_overlay+"._parent"]=Value::String(hud+".m_Root");
    queued.clear();Run();Check(queued.empty(),"native menu overlay covers open and close ordering independently of HUD state");
    properties[menu_overlay+"._visible"]=Value::Bool(false);settings_draw_ready=true;queued.clear();Run();
    Check(queued.empty(),"PC settings preview suppresses finisher symbols");
    settings_draw_ready=false;pc_settings_open=true;queued.clear();Run();
    Check(queued.empty(),"PC settings editing suppresses finisher symbols");pc_settings_open=false;
    during_draw={};queued.clear();Run();Check(queued.size()==2,
        "finisher bindings return immediately after native and PC menus close");
    properties[menu_overlay+"._visible"]=Value::Bool(true);dead_clips.insert(menu_overlay);queued.clear();Run();
    Check(queued.size()==2,"removed native menu overlay is rejected before stale visibility traversal");dead_clips.clear();
    properties[menu_overlay+"._visible"]=Value::Bool(false);properties["_root.player.current_Hudstate"]=Value::Number(1);
    input_state.device=condemned2::PromptDevice::Controller;const auto paused_originals=properties;
    during_draw=[&]{Check(queued.empty()&&equal(paused_originals),"controller pause retains the original native display unchanged");};
    queued.clear();Run();input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[chain_left+"._visible"]=Value::Bool(false);during_draw=paused_chain;queued.clear();Run();
    Check(properties[chain_left+"._visible"].number==0&&properties[chain_right+"._visible"].number==1,
        "pause restoration never revives an originally hidden finisher side");properties[chain_left+"._visible"]=Value::Bool(true);
    dead_clips.insert(chain_left);during_draw={};queued.clear();Run();Check(queued.empty(),
        "removed chain parent is rejected during pause before native visibility access");dead_clips.clear();
    rejected_set=chain_left+"._visible";
    during_draw=[&]{Check(queued.empty()&&properties[chain_left+"._visible"].number&&!properties[chain_right+"._visible"].number,
        "failed native hide retains that side safely without publishing a mouse symbol");};queued.clear();Run();rejected_set.clear();
    during_draw=[&]{paused_chain();dead_clips.insert(chain_left);};queued.clear();Run();
    Check(queued.empty()&&dead_clips.contains(chain_left),"chain removed during paused Display skips unsafe restoration");
    dead_clips.clear();properties[chain_left+"._visible"]=Value::Bool(true);
    during_draw=[&]{paused_chain();PPCContext child{};child.r[1]=top;child.r[3]=object;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.Gameplay(input_state);}paused_chain();};queued.clear();Run();
    Check(queued.empty()&&properties[chain_left+"._visible"].number&&properties[chain_right+"._visible"].number,
        "nested pause draws cannot reveal a chain parent hidden by the outer scope");during_draw={};
    Reset(); Clip("_root"); properties["_root._x"] = Value::Number(0); properties["_root._y"] = Value::Number(0);
    properties[hud + ".m_Root._visible"] = Value::Bool(true);
    const std::string tutorial = "_root.player.c_PlayerTutorialScreen.tutorial_m_cont";
    Clip(tutorial); properties[tutorial + "._parent"] = Value::String("_root");
    properties[tutorial + "._x"] = Value::Number(640); properties[tutorial + "._y"] = Value::Number(720);
    properties[tutorial + "._currentframe"] = Value::Number(36);
    artwork_present=true;
    const auto original_tutorial = properties;
    during_draw=[&]{Check(kernel::R32(native_art+68)==0&&kernel::R32(native_copy+68)==0x3F800000&&kernel::R32(native_clone+420)==native_mask,
        "native art-only clone keeps original controller pixels while masking the enlarged A disk");
        Check(kernel::R32(native_character+420)==0&&kernel::R32(native_character+68)==0x3F800000,
        "original tutorial backdrop and text never receive the button mask or fade changes");};
    Run();Check(queued.size()==1&&queued[0].key=="E"&&queued[0].kind==condemned2::NativePromptKind::ResponseKeycap&&
        queued[0].x==861&&queued[0].y==454&&queued[0].w==72&&queued[0].h==72,
        "bound key replaces the enlarged button face inside the original ring");
    Check(kernel::R32(native_art+68)==0x3F800000&&kernel::R32(native_clone+420)==0&&artwork_retains==artwork_releases&&
        !properties["_root.__pc_response_art._visible"].number&&!properties["_root.__pc_response_mask._visible"].number,
        "native bitmap and mask state restore; private clips remain hidden outside Display");
    for(const auto& [path,value]:original_tutorial)Check(properties[path].type==value.type&&properties[path].number==value.number&&properties[path].text==value.text,
        "all original tutorial properties remain unchanged");
    Check(mask_polygons.size()==8,"native mask consists of four bands and four curved corners");
    auto covered=[&](double x,double y){for(const auto& poly:mask_polygons){bool inside=false;for(size_t i=0,j=poly.size()-1;i<poly.size();j=i++){
        const auto [xi,yi]=poly[i];const auto [xj,yj]=poly[j];if((yi>y)!=(yj>y)&&x<(xj-xi)*(y-yi)/(yj-yi)+xi)inside=!inside;}if(inside)return true;}return false;};
    Check(!covered(257,-230)&&!covered(257+50,-230)&&covered(257+60,-230)&&covered(-100,-230)&&covered(100,-230),
        "mask clears only enlarged button interior while preserving native controller, arrow and green rim");
    during_draw={};input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={0,'F'};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="F"&&mask_polygons.size()==8,"Use rebind updates key without recreating native art or mask");
    properties[tutorial+"._alpha"]=Value::Number(25);queued.clear();Run();Check(queued.size()==1&&queued[0].alpha==.25f&&
        properties["_root.__pc_response_art._alpha"].number==25,"original-art clone and replacement key share the native parent fade");properties[tutorial+"._alpha"]=Value::Number(100);
    during_draw=[&]{const auto before=queued.size();PPCContext child{};child.r[1]=top;child.r[3]=object;Movie m(child,object);Cache c;{Prompts nested(m,c,child);nested.Tutorial(input_state);}
        Check(queued.size()==before&&kernel::R32(native_art+68)==0,"reentrant draw does not expose old button or duplicate replacement");};queued.clear();Run();during_draw={};
    artwork_present=false;queued.clear();Run();Check(queued.empty(),"removed response art cannot leave a keycap");artwork_present=true;
    kernel::W32(native_character+420,0x17000);queued.clear();Run();Check(queued.empty()&&kernel::R32(native_character+420)==0x17000,"preexisting native mask remains authoritative");kernel::W32(native_character+420,0);
    rejected_mask=true;queued.clear();Run();Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000&&!properties["_root.__pc_response_art._visible"].number,
        "failed native mask application keeps original pixels and hides helpers");rejected_mask=false;
    for(int frame:{1,35,37,50}){properties[tutorial+"._currentframe"]=Value::Number(frame);queued.clear();Run();Check(queued.empty(),"other tutorial frames keep their original illustration");}
    properties[tutorial+"._currentframe"]=Value::Number(36);properties[tutorial+"._visible"]=Value::Bool(false);queued.clear();Run();Check(queued.empty(),"hidden tutorial has no floating key");properties[tutorial+"._visible"]=Value::Bool(true);
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000&&!properties["_root.__pc_response_art._visible"].number,
        "controller mode retains complete original artwork without private helper rendering");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    auto remove_helper=[&](const std::string& name){for(auto it=properties.begin();it!=properties.end();)if(it->first==name||it->first.starts_with(name+'.'))it=properties.erase(it);else ++it;};
    remove_helper("_root.__pc_response_mask");rejected_set="_root.__pc_response_mask._visible";queued.clear();Run();
    Check(queued.empty()&&!properties.contains("_root.__pc_response_mask")&&kernel::R32(native_art+68)==0x3F800000,
        "partially created mask is removed when initial hiding fails");rejected_set.clear();
    remove_helper("_root.__pc_response_art");rejected_set="_root.__pc_response_art._visible";queued.clear();Run();
    Check(queued.empty()&&!properties.contains("_root.__pc_response_art")&&kernel::R32(native_art+68)==0x3F800000,
        "partially duplicated artwork is removed before any failed setup can display it");rejected_set.clear();
    invalid_created_result="duplicateMovieClip";queued.clear();Run();
    Check(queued.size()==1&&properties.contains("_root.__pc_response_art")&&kernel::R32(native_art+68)==0x3F800000,
        "completed native duplicate is validated by live path without converting its object return");
    remove_helper("_root.__pc_response_mask");
    invalid_created_result="createEmptyMovieClip";queued.clear();Run();
    Check(queued.size()==1&&properties.contains("_root.__pc_response_mask")&&kernel::R32(native_art+68)==0x3F800000,
        "completed native mask is validated by live path without converting its object return");invalid_created_result.clear();
    remove_helper("_root.__pc_response_mask");
    rejected_invoke="_root.__pc_response_mask.lineTo";queued.clear();Run();
    Check(queued.empty()&&!properties.contains("_root.__pc_response_mask")&&kernel::R32(native_art+68)==0x3F800000,
        "failed mask drawing removes incomplete geometry and keeps original art");rejected_invoke.clear();
    queued.clear();Run();Check(queued.size()==1&&kernel::R32(native_clone+420)==0&&artwork_retains==artwork_releases,
        "setup failure retries cleanly without leaked native handles or mask state");
    kernel::W32(native_art,native_shape_table);kernel::W32(native_art+20,119);
    properties[tutorial+"._currentframe"]=Value::Number(185);
    const std::string forensic_art="_root.__pc_forensic_art",forensic_mask="_root.__pc_forensic_mask";
    during_draw=[&]{Check(kernel::R32(native_art+68)==0&&kernel::R32(native_forensic_copy+68)==0x3F800000&&
        kernel::R32(native_forensic_clone+420)==native_forensic_mask&&properties[forensic_art+"._visible"].number,
        "forensic draw masks only its original illustration copy, leaving the native crow outside the button disk");
        Check(kernel::R32(native_character+420)==0&&kernel::R32(native_character+68)==0x3F800000&&
            !properties["_root.__pc_response_art._visible"].number,
            "forensic art never masks tutorial text or backdrop and never displays response artwork");};
    queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="F"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&
        queued[0].x==628&&queued[0].y==472.25f&&queued[0].w==43&&queued[0].h==43,
        "forensic introduction replaces the A baked onto the crow with the current Use binding");
    Check(kernel::R32(native_art+68)==0x3F800000&&kernel::R32(native_forensic_clone+420)==0&&
        !properties[forensic_art+"._visible"].number&&!properties[forensic_mask+"._visible"].number&&artwork_retains==artwork_releases,
        "forensic draw restores original crow alpha, releases mask ownership, and hides both helpers");
    Check(forensic_mask_polygons.size()==8&&properties[forensic_art+"._currentframe"].number==185&&
        properties["_root.__pc_response_art._currentframe"].number==36,
        "response and forensic artwork have independent native timelines and mask caches");
    const auto forensic_covered=[&](double x,double y){for(const auto& poly:forensic_mask_polygons){bool inside=false;
        for(size_t i=0,j=poly.size()-1;i<poly.size();j=i++) {const auto [xi,yi]=poly[i];const auto [xj,yj]=poly[j];
            if((yi>y)!=(yj>y)&&x<(xj-xi)*(y-yi)/(yj-yi)+xi)inside=!inside;}if(inside)return true;}return false;};
    // Original texture(248,127) is a desaturated green rim texel, outside the
    // former saturated-core radius. Its far corner plus bilinear footprint
    // reaches 21.408px from the authored button center (132/crow evidence).
    Check(!forensic_covered(-7.5,-216.25)&&!forensic_covered(-8,-215.75)&&!forensic_covered(-8.85,-215.25),
        "forensic mask removes the original desaturated button rim and its full filtered texel footprint");
    Check(!forensic_covered(9.5,-226.25)&&!forensic_covered(-8,-226.25)&&!forensic_covered(9.5,-244)&&
        forensic_covered(-14,-226.25)&&forensic_covered(9.5,-250)&&forensic_covered(-170,-280)&&forensic_covered(0,-130),
        "forensic cutout is confined to the complete 43-pixel button footprint while surrounding crow art remains");
    for(const auto& polygon:forensic_mask_polygons)for(const auto& [x,y]:polygon)
        if(std::abs(x-9.5)<=21.5&&std::abs(y+226.25)<=21.5)
            Check(x+640>=queued[0].x&&x+640<=queued[0].x+queued[0].w&&
                  y+720>=queued[0].y&&y+720<=queued[0].y+queued[0].h,
                "forensic keycap plate covers every edge of the full button cutout");
    during_draw={};input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={4,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="MMB"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&
        queued[0].x==628&&queued[0].y==472.25f&&queued[0].w==43&&queued[0].h==43,
        "forensic mouse Use binding shares the centered opaque keycap plate without a circular gap");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={0,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="Unbound","forensic illustration never invents a key for an unbound action");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={0,'F'};
    properties[tutorial+"._alpha"]=Value::Number(25);properties[tutorial+"._xscale"]=Value::Number(50);
    properties[tutorial+"._yscale"]=Value::Number(50);queued.clear();Run();
    Check(queued.size()==1&&queued[0].x==634&&queued[0].y==596.125f&&queued[0].w==21.5f&&queued[0].alpha==.25f&&
        properties[forensic_art+"._xscale"].number==50&&properties[forensic_art+"._alpha"].number==25,
        "forensic key and original art share the authored transform and fade");
    properties[tutorial+"._alpha"]=properties[tutorial+"._xscale"]=properties[tutorial+"._yscale"]=Value::Number(100);
    during_draw=[&]{const auto count=queued.size();PPCContext child{};child.r[1]=top;child.r[3]=object;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.Tutorial(input_state);}
        Check(queued.size()==count&&kernel::R32(native_art+68)==0,"nested forensic draw cannot expose old A or duplicate the bound prompt");};
    queued.clear();Run();during_draw={};
    for(int guard=0;guard<8;++guard) {
        if(guard==0)kernel::W32(native_art+20,118);
        if(guard==1)kernel::W32(native_art,art_table);
        if(guard==2)kernel::W32(native_art+84,0x3F800000);
        if(guard==3)kernel::W32(native_character+420,0x17000);
        if(guard==4)artwork_present=false;
        if(guard==5)properties[tutorial+"._alpha"]=Value::Number(0);
        if(guard==6)kernel::W32(native_forensic_copy+20,118);
        if(guard==7)rejected_mask=true;
        queued.clear();Run();Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000&&
            !properties[forensic_art+"._visible"].number&&artwork_retains==artwork_releases,
            "wrong or removed art, changed transforms, existing masks, hidden tutorials and failed masking preserve native fallback");
        kernel::W32(native_art+20,119);kernel::W32(native_art,native_shape_table);kernel::W32(native_art+84,0);
        kernel::W32(native_character+420,0);artwork_present=true;properties[tutorial+"._alpha"]=Value::Number(100);
        kernel::W32(native_forensic_copy+20,119);rejected_mask=false;
    }
    for(int frame:{184,186}) {properties[tutorial+"._currentframe"]=Value::Number(frame);queued.clear();Run();
        Check(queued.empty(),"adjacent tutorial frames are not inferred as forensic artwork");}
    properties[tutorial+"._currentframe"]=Value::Number(36);queued.clear();Run();
    Check(queued.size()==1&&queued[0].kind==condemned2::NativePromptKind::ResponseKeycap&&queued[0].w==72&&
        !properties[forensic_art+"._visible"].number,"returning to response tutorial cannot reuse the forensic mask or crow");
    properties[tutorial+"._currentframe"]=Value::Number(185);queued.clear();Run();
    Check(queued.size()==1&&queued[0].w==43&&forensic_mask_polygons.size()==8,
        "returning to forensic tutorial reuses only its own original-art mask");
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000&&!properties[forensic_art+"._visible"].number,
        "controller retains the complete untouched native crow and A button");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    remove_helper(forensic_mask);rejected_set=forensic_mask+"._visible";queued.clear();Run();
    Check(queued.empty()&&!properties.contains(forensic_mask)&&kernel::R32(native_art+68)==0x3F800000,
        "failed forensic helper initialization removes incomplete private art without hiding the original");
    rejected_set.clear();queued.clear();Run();Check(queued.size()==1&&artwork_retains==artwork_releases,
        "forensic helper failure retries without leaking retained original artwork");
    kernel::W32(native_art,art_table);
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[tutorial+"._currentframe"]=Value::Number(1);
    const std::string dismiss=tutorial+".b_prompt";Clip(dismiss);properties[dismiss+"._parent"]=Value::String(tutorial);
    properties[dismiss+"._x"]=Value::Number(0);properties[dismiss+"._y"]=Value::Number(-100);
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={'E',0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="E","tutorial dismiss displays Use key rather than Backspace");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={0,'F'};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="F","tutorial dismiss follows alternate-only Use binding");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={1,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="LMB","tutorial dismiss follows mouse Use binding");
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(queued.empty(),"controller keeps original native tutorial-dismiss button");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;input_state.preferences.bindings[size_t(condemned2::InputAction::Interact)]={'E',0};
    properties[hud+".m_Root._visible"]=Value::Bool(false);
    properties[tutorial+"._alpha"]=Value::Number(25);queued.clear();
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="E"&&queued[0].alpha==.25f&&properties[dismiss+"._visible"].number==0,
        "closing tutorial keeps its fading keycap independent of HUD and removes native B underneath");};
    Run();Check(properties[dismiss+"._visible"].number==1&&properties[tutorial+"._alpha"].number==25,
        "tutorial closing animation and native glyph state restore immediately after Display");
    during_draw={};properties[tutorial+"._alpha"]=Value::Number(0);queued.clear();Run();
    Check(queued.empty()&&properties[dismiss+"._visible"].number==1,"fully faded tutorial keeps native visibility and queues no keycap");
    properties[tutorial+"._alpha"]=Value::Number(25);input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(queued.empty()&&properties[dismiss+"._visible"].number==1,"switching to controller during fade restores untouched native glyph");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    during_draw={};dead_clips.insert(dismiss);queued.clear();Run();Check(queued.empty(),"removed tutorial dismissal clip never receives stale native property queries");
    dead_clips.clear();dead_clips.insert(tutorial);queued.clear();Run();Check(queued.empty(),"removed tutorial container cannot leave or query a stale glyph");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    properties[hud+".m_Root._visible"]=Value::Bool(true);
    const std::string objectives=hud+".iconParse",objective_icon=objectives+".icons.1";
    properties[objectives]=Value::String("[object Object]");properties[objectives+".icons"]=Value::String("[object Array]");
    properties[objectives+".currText"]=Value::String("Press <Objectives> to view current objectives");
    properties[objectives+".words.length"]=Value::Number(6);
    const char* objective_words[]={"Press","<Objectives>","to","view","current","objectives"};
    for(unsigned i=0;i<6;++i)properties[objectives+".words."+std::to_string(i)]=Value::String(objective_words[i]);
    Clip(objective_icon);properties[objective_icon+"._parent"]=Value::String("_root");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Objectives)]={9,0};
    const auto objective_original=properties;
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="Tab"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&
        properties[objective_icon+"._visible"].number==0&&properties[objectives+".currText"].text=="Press <Objectives> to view current objectives",
        "objective hint uses a styled Tab in its original icon slot with unchanged native sentence");};
    Run();Check(equal(objective_original)&&set_text_calls==0&&std::abs(queued[0].y-122.33333f)<.001f&&queued[0].x==106&&queued[0].w==52&&queued[0].h==28,
        "objective hint leaves six units beside its cap without native text reflow or baseline changes and restores original icon");
    during_draw={};input_state.preferences.bindings[size_t(condemned2::InputAction::Objectives)]={0,'O'};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="O","objective cap follows alternate-only binding immediately");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Objectives)]={0,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="Unbound"&&queued[0].x==106&&queued[0].w==52&&equal(objective_original)&&set_text_calls==0,
        "long objective label stays inside the same inset bounds without rewriting the sentence");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Objectives)]={2,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="RMB"&&queued[0].x==100&&queued[0].w==64,
        "objective slot keeps the mouse picture's existing bounds and internal spacing");
    properties["_root._alpha"]=Value::Number(50);properties[objective_icon+"._alpha"]=Value::Number(25);queued.clear();Run();
    Check(queued.size()==1&&queued[0].alpha==.125f,"objective cap follows full native parent and icon fade");
    rejected_set=objective_icon+"._visible";queued.clear();Run();Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,
        "failed objective glyph suppression leaves native prompt readable without duplicate key");rejected_set.clear();
    dead_clips.insert(objective_icon);queued.clear();Run();Check(queued.empty(),"expired objective icon receives no native property access or stale key");dead_clips.clear();
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,
        "controller mode keeps original objective hint artwork and text");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[objectives+".currText"]=Value::String("Press <Back> to toggle flashlight");
    properties[objectives+".words.1"]=Value::String("<Back>");
    queued.clear();Run();Check(queued.size()==1&&queued[0].key=="F"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap,
        "flashlight uses bound F keycap in native inline icon slot");
    input_state.preferences.bindings[size_t(condemned2::InputAction::Flashlight)]={0,'G'};
    queued.clear();Run();Check(queued.size()==1&&queued[0].key=="G","flashlight keycap follows alternate rebinding");
    properties[objectives+".currText"]=Value::String("Click <Kick> to kick");
    properties[objectives+".words.1"]=Value::String("<Kick>");
    properties[objective_icon+"._width"]=Value::Number(64);
    const auto kick_original=properties;
    const auto kick_reflows=set_text_calls;
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="Space"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&
        queued[0].x==106&&queued[0].w==52&&queued[0].h==28&&properties[objective_icon+"._visible"].number==0&&
        properties[objectives+".currText"].text=="Click <Kick> to kick",
        "Kick replaces the native thumbstick with a Space keycap in the original hint slot");};
    queued.clear();Run();Check(equal(kick_original)&&set_text_calls==kick_reflows&&queued[0].alpha==.125f,
        "Kick preserves native sentence layout, fade and post-draw glyph restoration");
    during_draw={};input_state.preferences.bindings[size_t(InputAction::Kick)]={0,'K'};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="K"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap,
        "Kick keycap follows the current alternate-only keyboard binding");
    properties[objective_icon+"._width"]=Value::Number(24);queued.clear();Run();
    Check(queued.size()==1&&queued[0].x==103&&queued[0].w==18&&queued[0].h==18&&
        std::abs(queued[0].y-127.33333f)<.001f,
        "narrow inline slot keeps padding and shrinks the square cap around its original center");
    properties[objective_icon+"._width"]=Value::Number(20);queued.clear();Run();
    Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,
        "slot too narrow for readable inline cap retains the complete native fallback");
    properties[objective_icon+"._width"]=Value::Number(64);
    input_state.preferences.bindings[size_t(InputAction::Kick)]={5,0};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="Mouse4"&&queued[0].kind==condemned2::NativePromptKind::MouseButton,
        "Kick rebound to a mouse button uses the matching mouse symbol");
    input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(queued.empty()&&equal(kick_original),"controller retains the native Kick hint and thumbstick artwork");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;
    properties[objectives+".currText"]=Value::String("Press and hold <Block> to Block");
    properties[objectives+".words.1"]=Value::String("<Block>");
    properties[objective_icon+"._height"]=Value::Number(90);
    properties[objective_icon+"._width"]=Value::Number(80);
    for(const auto binding:std::array{std::pair{4u,"MMB"},std::pair{1u,"LMB"},std::pair{2u,"RMB"},std::pair{5u,"Mouse4"},std::pair{6u,"Mouse5"}}) {
        input_state.preferences.bindings[size_t(condemned2::InputAction::Block)]={binding.first,0};
        during_draw=[&]{Check(queued.size()==1&&queued[0].key==binding.second&&queued[0].kind==condemned2::NativePromptKind::MouseButton&&
            properties[objective_icon+"._visible"].number==0&&properties[objectives+".currText"].text=="Press and hold <Block> to Block",
            "Block uses a mouse-button picture in its native gap without bracket text or original trigger art");};
        queued.clear();Run();Check(queued[0].y==130&&queued[0].w==80&&queued[0].alpha==.125f&&properties[objective_icon+"._visible"].number==1,
            "Block slot follows its actual native width and height, full fade and draw restoration");
    }
    during_draw={};input_state.preferences.bindings[size_t(condemned2::InputAction::Block)]={0,'V'};queued.clear();Run();
    Check(queued.size()==1&&queued[0].key=="V"&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap,
        "keyboard rebound Block uses its keycap instead of a hardcoded mouse");
    properties[objective_icon+"._width"]=Value::Number(0);queued.clear();Run();
    Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,"invalid native Block width leaves original artwork intact");
    properties[objective_icon+"._width"]=Value::Number(80);
    properties[objective_icon+"._height"]=Value::Number(0);queued.clear();Run();
    Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,"invalid inline geometry leaves native fallback intact");
    properties[objective_icon+"._height"]=Value::Number(90);input_state.device=condemned2::PromptDevice::Controller;queued.clear();Run();
    Check(queued.empty()&&properties[objective_icon+"._visible"].number==1,"controller keeps the complete native Block prompt");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    properties[hud+".m_Root._visible"]=Value::Bool(true);
    properties[parser]=Value::String("[object Object]");properties[parser+".icons"]=Value::String("[object Array]");
    const std::string chain_text="When near an enemy, double tap <LFire> or <RFire> to start a Chain Attack.";
    properties[parser+".currText"]=Value::String(chain_text);
    const char* chain_words[]={"When","near","an","enemy,","double","tap","<LFire>","or","<RFire>","to","start","a","Chain","Attack."};
    properties[parser+".words.length"]=Value::Number(std::size(chain_words));
    for(size_t i=0;i<std::size(chain_words);++i)properties[parser+".words."+std::to_string(i)]=Value::String(chain_words[i]);
    for(unsigned i:{6u,8u}){const auto icon=parser+".icons."+std::to_string(i);Clip(icon);properties[icon+"._parent"]=Value::String("_root");properties[icon+"._x"]=Value::Number(i==6?300:400);properties[icon+"._width"]=Value::Number(i==6?36:44);}
    for(bool melee:{true,false}) {
        input_state.melee=melee;queued.clear();
        during_draw=[&]{Check(queued.size()==2&&queued[0].key==(melee?"LMB":"RMB")&&queued[1].key==(melee?"RMB":"LMB")&&
            queued[0].kind==condemned2::NativePromptKind::MouseButton&&queued[1].kind==condemned2::NativePromptKind::MouseButton&&
            queued[0].w==36&&queued[1].w==44&&queued[0].x+queued[0].w<queued[1].x&&properties[parser+".currText"].text==chain_text&&
            !properties[parser+".icons.6._visible"].number&&!properties[parser+".icons.8._visible"].number,
            "Chain Attack keeps native two-token wrapping and replaces both trigger images with correctly bound nonoverlapping mouse symbols");};Run();
    }
    during_draw={};Check(properties[parser+".icons.6._visible"].number&&properties[parser+".icons.8._visible"].number,
        "both original Chain Attack icons restore after each draw");
    const std::string firearm_localized="Viser <LFire> puis tirer <RFire>";
    auto firearm_fixture=[&](const std::string& lesson,const std::string& parser_name="tutorialTextParse",
                            const std::string& text=std::string()) {
        Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
        properties[hud+".m_Root._visible"]=Value::Bool(true);
        properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
        properties[hud+".TutorialTextHolder"]=Value::String(lesson);properties[hud+".TutorialTextVisible"]=Value::Bool(true);
        const auto path=hud+"."+parser_name;
        properties[path]=Value::String("[object Object]");properties[path+".icons"]=Value::String("[object Array]");
        properties[path+".currText"]=Value::String(text.empty()?firearm_localized:text);
        std::istringstream words(properties[path+".currText"].text);std::string word;unsigned index=0;
        while(words>>word) {
            properties[path+".words."+std::to_string(index)]=Value::String(word);
            if(word.find("<LFire>")!=std::string::npos||word.find("<RFire>")!=std::string::npos) {
                const auto icon=path+".icons."+std::to_string(index);Clip(icon);
                properties[icon+"._parent"]=Value::String("_root");properties[icon+"._width"]=Value::Number(40);
                properties[icon+"._x"]=Value::Number(100+50*index);
            }
            ++index;
        }
        properties[path+".words.length"]=Value::Number(index);
        Check(input_state.melee,"firearm fixture starts with stale melee context");
    };
    auto firearm_draw=[&](const char* first,const char* second) {
        const auto before=properties;const bool melee_before=input_state.melee;
        during_draw=[&] {
            Check(queued.size()==2&&queued[0].key==first&&queued[1].key==second,
                  "authored active firearm lesson maps aim/fire from gun actions independently of localized text and stale weapon context");
            for(const auto& prompt:queued)Check(prompt.kind==(MouseBinding(prompt.key)?condemned2::NativePromptKind::MouseButton:
                  condemned2::NativePromptKind::InlineKeycap),"firearm lesson renders the assigned mouse symbol or keycap type");
        };
        queued.clear();Run();during_draw={};
        Check(equal(before)&&set_text_calls==0&&input_state.melee==melee_before,
              "firearm context applies only to this draw and leaves original text, glyphs and cached weapon state unchanged");
    };
    for(const std::string lesson:{"AimMode","Firearm"}) {
        firearm_fixture(lesson);firearm_draw("RMB","LMB");
        input_state.preferences.bindings[size_t(InputAction::SecondaryAttack)]={0,'Q'};
        input_state.preferences.bindings[size_t(InputAction::PrimaryAttack)]={0,'Z'};
        firearm_draw("Q","Z");
        input_state.preferences.bindings[size_t(InputAction::SecondaryAttack)]={6,0};
        input_state.preferences.bindings[size_t(InputAction::PrimaryAttack)]={5,'Z'};
        firearm_draw("Mouse5","Mouse4");
        input_state.preferences.bindings[size_t(InputAction::SecondaryAttack)]={0,0};
        input_state.preferences.bindings[size_t(InputAction::PrimaryAttack)]={0,0};
        firearm_draw("Unbound","Unbound");
    }
    const std::string old_aiming_text="AIMING MODE: To bring the gun up and increase accuracy, press and hold <LFire>. Then <RFire>.";
    for(unsigned stale=0;stale<6;++stale) {
        firearm_fixture("AimMode","tutorialTextParse",old_aiming_text);
        if(stale==0)properties[hud+".TutorialTextVisible"]=Value::Bool(false);
        if(stale==1)properties.erase(hud+".TutorialTextVisible");
        if(stale==2)properties[hud+".TutorialTextVisible"]=Value::Number(1);
        if(stale==3)properties.erase(hud+".TutorialTextHolder");
        if(stale==4)properties[hud+".TutorialTextHolder"]=Value::Number(1);
        if(stale==5)properties[hud+".TutorialTextHolder"]=Value::String("");
        firearm_draw("LMB","RMB");
    }
    for(const std::string lesson:{"ChainAttack","AimModeExtra","aimmode"}) {
        firearm_fixture(lesson);firearm_draw("LMB","RMB");
    }
    for(const std::string other_parser:{"iconParse","MissionNoteTextParse"}) {
        firearm_fixture("AimMode",other_parser);firearm_draw("LMB","RMB");
    }
    firearm_fixture("ChainAttack");input_state.melee=false;firearm_draw("RMB","LMB");
    firearm_fixture("Firearm");input_state.device=condemned2::PromptDevice::Controller;
    const auto original_firearm=properties;
    during_draw=[&]{Check(queued.empty()&&equal(original_firearm),"controller keeps authored firearm lesson trigger artwork and localized text");};Run();during_draw={};
    Check(equal(original_firearm)&&set_text_calls==0&&input_state.melee,"controller firearm lesson does not change cached input context");
    for(unsigned menu=0;menu<4;++menu) {
        firearm_fixture("AimMode");
        if(menu<2)properties["_root.player.current_Hudstate"]=Value::Number(menu?6:1);
        if(menu==2)settings_draw_ready=true;
        if(menu==3)pc_settings_open=true;
        const auto before=properties;
        during_draw=[&]{Check(queued.empty()&&!properties[parser+".icons.1._visible"].number&&
            !properties[parser+".icons.4._visible"].number,"pause and settings hide firearm lesson prompts with the existing HUD ownership rules");};
        Run();during_draw={};Check(equal(before)&&set_text_calls==0,"menu suppression restores the exact native firearm lesson after Display");
    }
    Reset(); Clip("_root"); Clip("_root.Menu_main_m"); Clip("_root.Menu_main_m.StartMenuText");
    properties["_root.Menu_main_m._currentframe"] = Value::Number(129);
    properties["_root.Menu_main_m._alpha"] = Value::Number(50);
    const auto branded_menu = properties;
    Run(); Check(headers.size() == 1 && headers[0] == .5f && equal(branded_menu), "main menu branding follows native timeline and opacity without guest mutation");
    kernel::W8(0x829361D8, 1); headers.clear(); Run();
    Check(headers.empty() && kernel::R8(0x829361D8) == 1 && equal(branded_menu), "native attract flag suppresses header without changing movie or game state");
    kernel::W8(0x829361D8, 0); headers.clear(); Run();
    Check(headers.size() == 1, "ending attract restores main-menu header on next draw");
    bad_attract = true; headers.clear(); Run(); Check(headers.empty(), "unreadable native attract state suppresses header safely"); bad_attract = false;
    for (int frame : {1, 128, 130, 136}) {
        headers.clear(); properties["_root.Menu_main_m._currentframe"] = Value::Number(frame); Run();
        Check(headers.empty(), "branding excludes title, transitions and Options timeline");
    }
    properties["_root.Menu_main_m._currentframe"] = Value::Number(129);
    for (const char* path : {"_root", "_root.Menu_main_m", "_root.Menu_main_m.StartMenuText"}) {
        headers.clear(); properties[std::string(path) + "._visible"] = Value::Bool(false); Run();
        Check(headers.empty(), "hidden native main-menu ancestry suppresses branding");
        properties[std::string(path) + "._visible"] = Value::Bool(true);
    }
    input_state.device = condemned2::PromptDevice::Controller; headers.clear(); Run();
    Check(headers.size() == 1 && queued.empty(), "branding remains visible for controller without keyboard keycaps");
    Reset(); kernel::W32(0x82936328, 2);
    properties["_root.player"] = Value::String("[object Object]"); Clip(hud); Clip(hud + ".SP_PlayerHealthbar");
    Clip(hud + ".m_SyncRoot.optionalAction_m");
    view_preferences.show_hud = false;
    during_draw = [&] {
        Check(properties[hud + ".SP_PlayerHealthbar._visible"].number == 0,
              "HUD preference hides status during the actual prompt Display wrapper");
        Check(properties[hud + ".m_SyncRoot.optionalAction_m._visible"].number == 1,
              "HUD preference preserves interaction prompts during Display");
    };
    during_mouse = [&] {
        Check(properties[hud + ".SP_PlayerHealthbar._visible"].number == 1,
              "HUD state is restored before native mouse callbacks can change movie state");
    };
    Run();
    struct HelperBinding { const char* token; InputAction action; uint32_t binding; const char* key; };
    const HelperBinding helper_bindings[]={
        {"<Status>",InputAction::CheckAmmo,'H',"H"},{"<Throw>",InputAction::Throw,'G',"G"},
        {"<Sprint>",InputAction::Sprint,16,"Shift"},{"<Kick>",InputAction::Kick,32,"Space"},
        {"<Activate>",InputAction::Interact,'E',"E"},{"<Back>",InputAction::Flashlight,'F',"F"},
        {"<Start>",InputAction::Count,112,"F1"},{"<Objectives>",InputAction::Objectives,9,"Tab"},
        {"<Inventory>",InputAction::Forensics,'R',"R"},{"<Modifier>",InputAction::Hook,'Q',"Q"},
        {"<Taser>",InputAction::Stun,'T',"T"},{"<Drop>",InputAction::Drop,'B',"B"},
        {"<LLean>",InputAction::LeanLeft,37,"Left"},{"<RLean>",InputAction::LeanRight,39,"Right"},
        {"<LFire>",InputAction::PrimaryAttack,1,"LMB"},{"<RFire>",InputAction::SecondaryAttack,2,"RMB"},
        {"<Block>",InputAction::Block,4,"MMB"}
    };
    for(const char* name:{"tutorialTextParse","iconParse","MissionNoteTextParse"}) {
        Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
        properties["_root._alpha"]=Value::Number(50);properties[hud+".m_Root._visible"]=Value::Bool(true);
        properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
        const std::string parser_path=hud+"."+name,icon=parser_path+".icons.1";
        properties[parser_path]=properties[parser_path+".icons"]=Value::String("[object Object]");
        properties[parser_path+".words.length"]=Value::Number(4);
        properties[parser_path+".words.0"]=Value::String("Press");
        properties[parser_path+".words.2"]=Value::String("to");properties[parser_path+".words.3"]=Value::String("continue");
        Clip(icon);properties[icon+"._parent"]=Value::String("_root");properties[icon+"._alpha"]=Value::Number(25);
        properties[icon+"._width"]=Value::Number(80);properties[icon+"._height"]=Value::Number(90);
        for(const auto& helper:helper_bindings) {
            const std::string text=helper.action==InputAction::CheckAmmo?"Press <Status> to check status of health":
                helper.action==InputAction::Throw?"Press <Throw> to throw weapon":helper.action==InputAction::Sprint?"Press <Sprint> to sprint":
                helper.action==InputAction::Kick?"Click <Kick> to kick":"Press "+std::string(helper.token)+" to continue";
            properties[parser_path+".currText"]=Value::String(text);properties[parser_path+".words.1"]=Value::String(helper.token);
            std::istringstream words(text);std::string word;unsigned count=0;
            while(words>>word)properties[parser_path+".words."+std::to_string(count++)]=Value::String(word);
            properties[parser_path+".words.length"]=Value::Number(count);
            if(helper.action!=InputAction::Count)input_state.preferences.bindings[size_t(helper.action)]={helper.binding,0};
            std::string key=helper.key;
            auto kind=helper.binding==1||helper.binding==2||helper.binding==4?
                condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap;
            const auto before=properties;
            const auto helper_draw=[&]{Check(queued.size()==1&&queued[0].key==key&&queued[0].kind==kind&&
                !properties[icon+"._visible"].number&&properties[parser_path+".currText"].text==text,
                "every supported single-action helper replaces its native icon with the current bound symbol without bracket text");};
            during_draw=helper_draw;
            queued.clear();Run();Check(equal(before)&&set_text_calls==0&&queued[0].alpha==.125f,
                "helper keycaps preserve native sentence layout, complete fade and exact glyph restoration");
            if(helper.action==InputAction::CheckAmmo||helper.action==InputAction::Throw||
               helper.action==InputAction::Sprint||helper.action==InputAction::Kick) {
                input_state.preferences.bindings[size_t(helper.action)]={0,'V'};key="V";kind=condemned2::NativePromptKind::InlineKeycap;
                queued.clear();Run();Check(equal(before)&&set_text_calls==0,"health, throw, sprint and kick follow alternate-only keyboard rebinding");
                input_state.preferences.bindings[size_t(helper.action)]={6,0};key="Mouse5";kind=condemned2::NativePromptKind::MouseButton;
                queued.clear();Run();Check(equal(before)&&set_text_calls==0,"health, throw, sprint and kick follow mouse rebinding with a button symbol");
                input_state.preferences.bindings[size_t(helper.action)]={0,0};key="Unbound";kind=condemned2::NativePromptKind::InlineKeycap;
                queued.clear();Run();Check(equal(before)&&set_text_calls==0,"unbound helper never falls back to a hardcoded default key");
            }
            properties["_root.player.current_Hudstate"]=Value::Number(1);const auto paused=properties;
            during_draw=[&]{Check(queued.empty()&&!properties[icon+"._visible"].number&&
                properties[parser_path+".currText"].text==text&&set_text_calls==0,
                "every helper parser suppresses keyboard and original controller icons beneath pause without reflowing text");};
            queued.clear();Run();Check(equal(paused),"paused helper restores its exact native icon state after Display");
            properties["_root.player.current_Hudstate"]=Value::Number(9);during_draw=helper_draw;queued.clear();Run();
            Check(equal(before),"helper resumes with the current assigned symbol immediately after pause closes");
            properties["_root.player.current_Hudstate"]=Value::Number(1);const auto controller=properties;
            input_state.device=condemned2::PromptDevice::Controller;during_draw=[&]{Check(queued.empty()&&equal(controller),
                "paused controller helper retains the original native icon and sentence");};queued.clear();Run();
            properties["_root.player.current_Hudstate"]=Value::Number(9);
            input_state.device=condemned2::PromptDevice::KeyboardMouse;during_draw={};
        }
        const auto hidden_helper=[&]{Check(queued.empty()&&!properties[icon+"._visible"].number&&set_text_calls==0,
            "all three HUD parser paths honor each native and PC menu ownership signal");};
        properties["_root.player.current_Hudstate"]=Value::Number(6);during_draw=hidden_helper;queued.clear();Run();
        properties["_root.player.current_Hudstate"]=Value::Number(9);const std::string overlay=hud+".m_Root.menu_overlay";
        Clip(overlay);queued.clear();Run();properties[overlay+"._visible"]=Value::Bool(false);
        settings_draw_ready=true;queued.clear();Run();settings_draw_ready=false;pc_settings_open=true;queued.clear();Run();pc_settings_open=false;
        properties["_root.player.current_Hudstate"]=Value::Number(1);properties[icon+"._visible"]=Value::Bool(false);
        queued.clear();Run();Check(properties[icon+"._visible"].number==0,"paused helper restoration never revives a hidden native icon");
        properties[icon+"._visible"]=Value::Bool(true);rejected_set=icon+"._visible";
        during_draw=[&]{Check(queued.empty()&&properties[icon+"._visible"].number&&set_text_calls==0,
            "failed paused helper hide publishes no host symbol and leaves native fallback intact");};queued.clear();Run();rejected_set.clear();
        during_draw=[&]{hidden_helper();dead_clips.insert(icon);};queued.clear();Run();
        Check(dead_clips.contains(icon)&&queued.empty(),"helper removed during paused Display skips unsafe visibility restoration");
        dead_clips.clear();properties[icon+"._visible"]=Value::Bool(true);
        during_draw=[&]{hidden_helper();PPCContext child{};child.r[1]=top;child.r[3]=object;Movie m(child,object);Cache c;
            {Prompts nested(m,c,child);nested.Gameplay(input_state);}hidden_helper();};queued.clear();Run();
        Check(queued.empty()&&properties[icon+"._visible"].number,
            "nested paused helper draws retain the outer suppression until original Display completes");
        properties["_root.player.current_Hudstate"]=Value::Number(9);during_draw={};
        // Exact native ClearText removes the display character but retains
        // currText, icons[] and its old MovieClip handle/public string.
        dead_clips.insert(icon);const auto before=properties;queued.clear();Run();
        Check(queued.empty()&&set_text_calls==0&&equal(before),"removed icon retained by every parser falls back without native mutation");
        Check(resolved_values==released_values&&kernel::R32(native_node)==3,"live and dead lookups balance native value/string ownership");
        dead_clips.clear();queued.clear();Run();Check(queued.size()==1&&set_text_calls==0,"same cached helper works after native icon recreation");
        dead_clips.insert(icon);input_state.device=condemned2::PromptDevice::Controller;
        queued.clear();Run();
        Check(queued.empty()&&resolved_values==released_values&&set_text_calls==0&&equal(before),
            "controller leaves stale icon handles untouched while ownership queries release all references");
        dead_clips.clear();input_state.device=condemned2::PromptDevice::KeyboardMouse;
        properties["_root.player.current_Hudstate"]=Value::Number(1);
        for(const char* token:{"<blee>","<sob>","<sniff>","<Unknown>"}) {
            properties[parser_path+".currText"]=properties[parser_path+".words.1"]=Value::String(token);
            const auto unknown=properties;queued.clear();Run();Check(queued.empty()&&set_text_calls==0&&equal(unknown),
                "dialogue markup and unknown tags remain untouched even during pause");
        }
    }
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    properties["_root._alpha"]=Value::Number(50);properties[hud+".m_Root._visible"]=Value::Bool(true);
    properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
    const std::string movement_parser=hud+".iconParse",look_icon=movement_parser+".icons.1";
    properties[movement_parser]=properties[movement_parser+".icons"]=Value::String("[object Object]");
    properties[movement_parser+".currText"]=Value::String("Adjust <Look>.");
    properties[movement_parser+".words.length"]=Value::Number(2);
    properties[movement_parser+".words.0"]=Value::String("Adjust");properties[movement_parser+".words.1"]=Value::String("<Look>.");
    Clip(look_icon);properties[look_icon+"._parent"]=Value::String("_root");properties[look_icon+"._alpha"]=Value::Number(25);
    properties[look_icon+"._width"]=properties[look_icon+"._height"]=Value::Number(64);
    const auto look_original=properties;
    during_draw=[&]{Check(queued.size()==1&&queued[0].key=="Mouse"&&queued[0].kind==condemned2::NativePromptKind::MouseMove&&
        !properties[look_icon+"._visible"].number&&properties[movement_parser+".currText"].text=="Adjust <Look>.",
        "Look helper replaces the native stick with the mouse-movement symbol without bracket text");};Run();
    Check(equal(look_original)&&set_text_calls==0&&queued[0].w==64&&queued[0].h==28&&
        std::abs(queued[0].y-121.33333f)<.001f&&queued[0].alpha==.125f,
        "Look symbol uses the native gap and existing inline line height, full fade and restoration");
    properties["_root.player.current_Hudstate"]=Value::Number(1);
    during_draw=[&]{Check(queued.empty()&&!properties[look_icon+"._visible"].number&&set_text_calls==0,
        "paused Look helper suppresses both the host mouse and native stick without text mutation");};queued.clear();Run();
    properties["_root.player.current_Hudstate"]=Value::Number(9);
    input_state.device=condemned2::PromptDevice::Controller;during_draw=[&]{Check(queued.empty()&&equal(look_original),
        "controller Look helper keeps the original stick artwork");};queued.clear();Run();
    input_state.device=condemned2::PromptDevice::KeyboardMouse;during_draw={};dead_clips.insert(look_icon);queued.clear();Run();
    Check(queued.empty(),"expired Look icon leaves no mouse-movement symbol");
    Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
    properties["_root._alpha"]=Value::Number(50);properties[hud+".m_Root._visible"]=Value::Bool(true);
    properties[movement_parser]=properties[movement_parser+".icons"]=Value::String("[object Object]");
    const std::string quiet_original="WALKING QUIET: To walk quietly, push slightly on the <Move>. If you can hear your footsteps so can the enemy.";
    const std::string quiet_pc="WALKING QUIET: To walk quietly, hold <Move> while moving. If you can hear your footsteps so can the enemy.";
    unsigned move_word=UINT32_MAX;
    during_set_text=[&](const std::string& owner,const std::string& text) {
        Check(owner==movement_parser,"quiet-walk reflow targets only its existing native parser");
        for(const auto& [path,value]:properties)
            if(path.starts_with(owner+".icons.")&&path.ends_with("._visible"))dead_clips.insert(path.substr(0,path.size()-9));
        std::istringstream words(text);std::string word;unsigned count=0;move_word=UINT32_MAX;
        while(words>>word) {
            properties[owner+".words."+std::to_string(count)]=Value::String(word);
            if(word.find("<Move>")!=std::string::npos) {
                move_word=count;const std::string icon=owner+".icons."+std::to_string(count);
                Clip(icon);dead_clips.erase(icon);properties[icon+"._parent"]=Value::String("_root");
                properties[icon+"._x"]=Value::Number(100+25*count);properties[icon+"._alpha"]=Value::Number(25);
                properties[icon+"._width"]=properties[icon+"._height"]=Value::Number(64);
            }
            ++count;
        }
        properties[owner+".words.length"]=Value::Number(count);
    };
    properties[movement_parser+".currText"]=Value::String(quiet_original);during_set_text(movement_parser,quiet_original);
    Check(move_word==9,"shipped quiet-walk instruction begins with its Move icon at word9");
    properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(1);
    during_draw=[&]{Check(queued.empty()&&set_text_calls==0&&move_word==9&&
        !properties[movement_parser+".icons.9._visible"].number&&properties[movement_parser+".currText"].text==quiet_original,
        "paused quiet-walking helper suppresses the original stick without reflowing or queuing a Walk symbol");};Run();
    Check(properties[movement_parser+".icons.9._visible"].number,"paused quiet-walking icon restores after Display");
    properties["_root.player.current_Hudstate"]=Value::Number(9);queued.clear();
    std::string walk_key="Ctrl";auto walk_kind=condemned2::NativePromptKind::InlineKeycap;
    const std::string quiet_icon=movement_parser+".icons.6";
    during_draw=[&]{Check(queued.size()==1&&queued[0].key==walk_key&&queued[0].kind==walk_kind&&
        queued[0].x==(walk_kind==condemned2::NativePromptKind::InlineKeycap?256:250)&&
        queued[0].alpha==.125f&&move_word==6&&!properties[quiet_icon+"._visible"].number&&
        properties[movement_parser+".currText"].text==quiet_pc,
        "quiet-walk rewrite rereads the native Move slot after it moves from word9 to word6 and displays the Walk binding");};Run();
    Check(move_word==9&&properties[movement_parser+".currText"].text==quiet_original&&
        properties[movement_parser+".icons.9._visible"].number&&dead_clips.contains(quiet_icon)&&set_text_calls==2,
        "quiet-walk native text and original icon restore after draw without touching the removed replacement slot");
    input_state.preferences.bindings[size_t(InputAction::Walk)]={0,'C'};walk_key="C";queued.clear();Run();
    input_state.preferences.bindings[size_t(InputAction::Walk)]={5,0};walk_key="Mouse4";walk_kind=condemned2::NativePromptKind::MouseButton;queued.clear();Run();
    input_state.device=condemned2::PromptDevice::Controller;const unsigned quiet_calls=set_text_calls;
    during_draw=[&]{Check(queued.empty()&&set_text_calls==quiet_calls&&move_word==9&&properties[movement_parser+".currText"].text==quiet_original,
        "controller quiet-walking instruction retains its analog stick wording and artwork");};queued.clear();Run();
    input_state.device=condemned2::PromptDevice::KeyboardMouse;during_draw={};
    const std::string unrelated_move="Use <Move> to move";
    properties[movement_parser+".currText"]=Value::String(unrelated_move);during_set_text(movement_parser,unrelated_move);
    during_draw=[&]{Check(queued.empty()&&properties[movement_parser+".currText"].text=="Use [WASD] to move",
        "unidentified Move instructions retain directional bindings instead of being mislabeled as Walk");};queued.clear();Run();
    Check(properties[movement_parser+".currText"].text==unrelated_move,"unidentified Move text restores after draw");
    for(int context=0;context<4;++context) {
        Reset();Clip("_root");
        std::string text_field;
        if(context==3) {
            properties["_root.player"]=Value::String("[object Object]");
            Clip(hud);Clip(hud+".m_SaveRoot");Clip(hud+".m_SaveRoot.savingMsg");
            text_field=hud+".m_SaveRoot.savingMsg.savingText";
        }else {
            const std::string owner=context==2?"_root.player.c_Prompts":"_root.c_Prompts";
            if(context==2)properties["_root.player"]=Value::String("[object Object]");
            properties[owner]=Value::String("[object Object]");Clip(owner+".m_RootObject");
            const std::string dialog=owner+".m_RootObject."+(context==1?"as_dialog":"dialog");Clip(dialog);
            properties[dialog+".loadingActivityBar_MC._currentframe"]=Value::Number(12);
            text_field=dialog+".txt";
        }
        field(text_field);properties[text_field+".text"]=Value::String(context%2?"Saving content. Please don't turn off your console.":"#IDS_CHECKPOINT_SAVE");
        input_state.device=context%2?condemned2::PromptDevice::Controller:condemned2::PromptDevice::KeyboardMouse;
        const auto before=properties;
        during_draw=[&]{Check(properties[text_field+".text"].text=="Saving content. Please don't turn off your PC.","saving notice changes console to PC during native draw");
            Check(properties[text_field+".htmlText"].text==before.at(text_field+".htmlText").text,"saving notice retains native formatting");};
        during_mouse=[&]{Check(equal(before),"saving text restored before callbacks may unload movie");};
        Run();Check(equal(before),"saving notice leaves timing, visibility and all native state unchanged after draw");
        during_draw={};during_mouse={};
        for(const char* untouched:{"#IDS_CHECKPOINT_SAVE_PS3","#Profile_SavingMB_Text","Turn off console?","Saving content. Please don't turn off your system."}) {
            properties[text_field+".text"]=Value::String(untouched);const auto original=properties;
            Run();Check(equal(original),"unrelated saving/error/confirmation messages keep original wording");
        }
        properties[text_field+".text"]=Value::String("#IDS_CHECKPOINT_SAVE");saving_localization="Speichern...";
        auto original=properties;Run();Check(equal(original),"non-English saving localization remains intact");
        saving_localization="Saving content. Please don't turn off your console.";rejected_set=text_field+".text";
        Run();Check(equal(original),"failed saving notice rewrite retains original message");
    }
    for(bool player:{false,true})for(bool controller:{false,true}) {
        Reset();Clip("_root");
        if(player)properties["_root.player"]=Value::String("[object Object]");
        const std::string owner=player?"_root.player.c_Prompts":"_root.c_Prompts";
        const std::string body=owner+".m_RootObject",native=body+".dialog",as=body+".as_dialog";
        Clip(owner);Clip(body);properties[body+"._parent"]=Value::String("_root");
        Clip(native);Clip(as);properties[native+"._parent"]=properties[as+"._parent"]=Value::String(body);
        field(native+".txt");properties[native+".txt.text"]=Value::String("Saving content. Please don't turn off your console.");
        field(as+".txt");properties[as+".txt.text"]=Value::String("<generic dialog>");
        Clip(as+".loadingActivityBar_MC");properties[as+".loadingActivityBar_MC._currentframe"]=Value::Number(12);
        const std::string enabled=player?"_root.player.objGlobalEvents.m_bMessageBoxEnabled":"_root.objMonolithGlobalEvents.m_bMessageBoxEnabled";
        properties[enabled]=Value::Bool(true);
        for(const char* name:{"down_mid_prompt","down_prompt","right_prompt","upper_prompt","lower_prompt","right_mid_prompt"}) {
            const std::string child=as+"."+name;Clip(child);properties[child+"._parent"]=Value::String(as);
        }
        input_state.device=controller?condemned2::PromptDevice::Controller:condemned2::PromptDevice::KeyboardMouse;
        auto repaired=properties;repaired[as+"._visible"]=Value::Bool(false);
        during_draw=[&]{
            Check(!properties[as+"._visible"].number&&queued.empty(),"untouched AS dialog template is hidden before native draw and PC prompt enumeration");
            Check(properties[native+"._visible"].number&&properties[native+".txt.text"].text=="Saving content. Please don't turn off your PC.",
                "real native saving dialog remains visible while its unconfigured AS sibling is cleared");
        };
        during_mouse=[&]{Check(equal(repaired)&&properties[enabled].number,
            "template cleanup persists before menu input without clearing native message ownership or child state");};
        Run();Check(equal(repaired),"only the untouched AS dialog parent visibility persists after Display");
        during_draw={};during_mouse={};queued.clear();
        properties[as+"._visible"]=Value::Bool(true);rejected_set=as+"._visible";
        const auto failed=properties;Run();Check(equal(failed),"failed template cleanup preserves original native state");
        rejected_set.clear();queued.clear();Run();Check(equal(repaired)&&queued.empty(),"failed template cleanup retries on the next draw");
        properties[as+"._visible"]=Value::Bool(true);properties[as+".lower_prompt._visible"]=Value::Bool(false);
        const auto partial=properties;queued.clear();Run();Check(equal(partial),"partially configured AS dialog is never mistaken for the untouched template");
        properties[as+".lower_prompt._visible"]=Value::Bool(true);dead_clips.insert(as+".lower_prompt");
        const auto removed=properties;queued.clear();
        { PPCContext ctx{};ctx.r[1]=top;Movie current(ctx,object);condemned2::SaveNoticeDraw notice(current); }
        Check(equal(removed),"missing or removed native child prevents template cleanup");dead_clips.clear();
        for(const char* message:{"#IDS_SP_RELOAD_CONFIRM","Load Rock Bottom?","The save could not be loaded."}) {
            properties[as+".txt.text"]=Value::String(message);
            properties[native+".txt.text"]=Value::String("Unable to read the save.");
            const auto configured=properties;queued.clear();Run();
            Check(equal(configured)&&queued.size()==(controller?0:6),"configured AS confirmations and native errors retain all original prompts and visibility");
        }
        properties[as+"._visible"]=Value::Bool(false);properties[native+".txt.text"]=Value::String("<generic dialog>");
        const auto native_template=properties;queued.clear();Run();Check(equal(native_template),"AS template repair never changes the native message-box sibling");
    }
    const std::string evidence="_root.player.c_PlayerEvidence", evidence_list=evidence+".EvidenceList_m.EVDLIST_List_mc",
        select_glyph=evidence_list+".EVD_Select.a_icon",scroll_glyph=evidence_list+".EVD_Scroll.EVDLIST_Input_selector";
    const auto questions_fixture=[&] {
        Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
        kernel::W32(0x82936328,2);
        properties["_root.player"]=Value::String("[object Object]");
        properties["_root.player.current_Hudstate"]=Value::Number(9);
        properties["_root.player.MinIndex"]=Value::Number(0);properties["_root.player.MaxIndex"]=Value::Number(2);
        properties["_root.player.FocusIndex"]=Value::Number(0);
        properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(false);
        Clip(evidence);properties[evidence+"._parent"]=Value::String("_root");
        properties[evidence+".SelectionMode"]=Value::Number(1);
        properties[evidence+".b_isSubmittingEvidence"]=Value::Bool(false);
        for(const auto& path:{evidence+".EvidenceList_m",evidence_list,evidence_list+".evd_items",evidence_list+".evd_items.item1",
                             evidence_list+".EVD_Select",evidence_list+".EVD_Scroll",select_glyph,scroll_glyph}) {
            Clip(path);properties[path+"._parent"]=Value::String(path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[select_glyph+"._x"]=Value::Number(70);
        properties[scroll_glyph+"._x"]=Value::Number(180);
        properties[evidence_list+".EVD_Select.selectText.text"]=Value::String("Select");
        properties[evidence_list+".EVD_Scroll.item5_txt.text"]=Value::String("Scroll");
    };
    const std::string examine_parent=evidence+".LTriggerPrompt",examine_glyph=examine_parent+".LTrigger",
        hint= hud+".m_Root.m_forensicHintbox",dismiss_glyph=hint+".b_prompt";
    const auto forensic_actions_fixture=[&](bool dismiss=false) {
        questions_fixture();input_state.gameplay=true;
        properties[evidence+".SelectionMode"]=Value::Number(0);
        properties[evidence+".EvidenceList_m._visible"]=Value::Bool(false);
        properties[evidence+".EvidenceMode"]=Value::Bool(true);
        for(const auto& path:{hud,hud+".m_Root",examine_parent,examine_glyph,hint,dismiss_glyph}) {
            Clip(path);properties[path+"._parent"]=Value::String(path==hud?"_root":path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[examine_parent+"._x"]=Value::Number(60);properties[examine_parent+"._y"]=Value::Number(600);
        properties[examine_glyph+"._x"]=Value::Number(17);properties[examine_glyph+"._y"]=Value::Number(2);
        properties[examine_glyph+"._xscale"]=properties[examine_glyph+"._yscale"]=Value::Number(50);
        properties[examine_parent+".caption.text"]=Value::String("Examine");
        properties[hint+"._x"]=Value::Number(20);properties[hint+"._y"]=Value::Number(480);
        properties[dismiss_glyph+"._x"]=Value::Number(644.95);properties[dismiss_glyph+"._y"]=Value::Number(-5.4);
        properties[hint+".forensicHint.text"]=Value::String("Examine the face closely");
        properties[hint+".caption.text"]=Value::String("Dismiss");
        properties[hint+"._visible"]=Value::Bool(dismiss);
        properties[examine_parent+"._visible"]=Value::Bool(!dismiss);
        properties[hud+".suppressActivation"]=Value::Bool(dismiss);
    };
    const std::string step_parent=evidence_list+".EVD_Step",step_glyph=step_parent+".EVDLIST_Input_selector",
        exit_parent=evidence+".RTriggerPrompt",exit_glyph=exit_parent+".LTrigger";
    const auto stacked_fixture=[&] {
        questions_fixture();
        for(const auto& path:{step_parent,step_glyph}) {
            Clip(path);properties[path+"._parent"]=Value::String(path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[step_glyph+"._x"]=Value::Number(180);properties[step_glyph+"._y"]=Value::Number(70);
        properties[step_parent+".item5_txt.text"]=Value::String("Stacked");
    };
    const auto exit_fixture=[&] {
        forensic_actions_fixture();properties[examine_parent+"._visible"]=Value::Bool(false);
        for(const auto& path:{exit_parent,exit_glyph}) {
            Clip(path);properties[path+"._parent"]=Value::String(path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[exit_parent+"._x"]=Value::Number(800);properties[exit_parent+"._y"]=Value::Number(500);
        properties[exit_glyph+"._x"]=Value::Number(238.1);properties[exit_glyph+"._y"]=Value::Number(3);
        properties[exit_parent+".caption.text"]=Value::String("Exit");
    };
    // Keep all three reported regressions visible in the pre-fix test log.
    std::vector<std::pair<bool,const char*>> forensic_regressions;
    questions_fixture();properties[evidence+".SelectionMode"]=Value::Number(0);Run();
    forensic_regressions.emplace_back(queued.size()==3&&!observed_forensic_active,
        "accepted decision keeps visible Select/Scroll caps until native fade completes without retaining input");
    stacked_fixture();Run();
    forensic_regressions.emplace_back(queued.size()==5&&queued[3].key=="A"&&queued[4].key=="D",
        "visible Stacked horizontal D-pad uses the keyboard left/right bindings");
    exit_fixture();Run();
    forensic_regressions.emplace_back(queued.size()==1&&queued[0].key=="LMB"&&
        queued[0].kind==condemned2::NativePromptKind::MouseButton,
        "visible forensic RT Exit uses PrimaryAttack left mouse binding");
    bool forensic_regressions_pass=true;
    for(const auto& [passed,reason]:forensic_regressions) {
        if(!passed)std::fprintf(stderr,"REGRESSION: %s\n",reason);
        forensic_regressions_pass&=passed;
    }
    Check(forensic_regressions_pass,"forensic transition, Stacked and Exit regressions");
    forensic_actions_fixture(true);properties[examine_parent+"._visible"]=Value::Bool(true);Run();
    Check(queued.size()==2&&queued[0].key=="RMB"&&queued[1].key=="E"&&!observed_forensic_active,
          "simultaneous visible Examine and blocking Dismiss both use assigned symbols without reactivating aim input");
    const std::string submit_parent=evidence+".Notepad_m.f_DetailBackground.ActivateY_m",submit_glyph=submit_parent+".y_icon";
    const auto submit_fixture=[&] {
        forensic_actions_fixture();properties[examine_parent+"._visible"]=Value::Bool(false);
        input_state.preferences.bindings[size_t(InputAction::CheckAmmo)]={6,0};
        for(const auto& path:{evidence+".Notepad_m",evidence+".Notepad_m.f_DetailBackground",submit_parent,submit_glyph}) {
            Clip(path);properties[path+"._parent"]=Value::String(path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[submit_parent+"._x"]=Value::Number(700);properties[submit_parent+"._y"]=Value::Number(350);
        properties[submit_glyph+"._x"]=Value::Number(-43.2);properties[submit_glyph+"._y"]=Value::Number(2.15);
        properties[submit_parent+".activation_txt.text"]=Value::String("Submit");
        properties[submit_parent+".activation_txt_shadow.text"]=Value::String("Submit");
    };
    submit_fixture();const auto original_submit=properties;
    during_draw=[&] {
        Check(queued.size()==1&&queued[0].key=="Mouse5"&&queued[0].kind==condemned2::NativePromptKind::MouseButton,
              "native Y Submit shows user's actual Mouse5 CheckAmmo binding");
        Check(!properties[submit_glyph+"._visible"].number&&kernel::R32(native_submit_backing+68)==0&&
              kernel::R32(native_submit_backing+72)==0&&properties[submit_parent+".activation_txt.text"].text=="Submit"&&
              properties[submit_parent+".activation_txt_shadow.text"].text=="Submit",
              "Submit replaces only Y plus circular backing while native caption and shadow remain");
        Check(std::abs(queued[0].x-752.65f)<0.001f&&std::abs(queued[0].y-452.f)<0.001f&&
              queued[0].w==35&&queued[0].h==35,"Submit follows original bitmap alpha center through live ancestry");
    };Run();Check(equal(original_submit)&&kernel::R32(native_submit_backing+68)==0x3F000000&&
                  kernel::R32(native_submit_backing+72)==0,"Submit glyph and exact backing color restore after original Display");
    for(const auto& [binding,key]:std::vector<std::pair<condemned2::InputBinding,std::string>>{
            {{'H',0},"H"},{{0,'V'},"V"},{{1,0},"LMB"},{{2,0},"RMB"},{{4,0},"MMB"},{{5,0},"Mouse4"},{{6,0},"Mouse5"},{{0,0},"Unbound"}}) {
        submit_fixture();input_state.preferences.bindings[size_t(InputAction::CheckAmmo)]=binding;Run();
        Check(queued.size()==1&&queued[0].key==key&&queued[0].kind==
              (MouseBinding(key)?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap),
              "Submit follows current primary/alternate keyboard and all mouse bindings without an E alias");
    }
    submit_fixture();properties[examine_parent+"._visible"]=Value::Bool(true);Run();
    Check(queued.size()==2&&queued[0].key=="RMB"&&queued[1].key=="Mouse5","Examine and Submit replace both native symbols independently");
    submit_fixture();input_state.device=condemned2::PromptDevice::Controller;const auto controller_submit=properties;Run();
    Check(queued.empty()&&equal(controller_submit)&&kernel::R32(native_submit_backing+68)==0x3F000000,
          "controller keeps original Y and its backing untouched");
    input_state.device=condemned2::PromptDevice::KeyboardMouse;Run();Check(queued.size()==1&&queued[0].key=="Mouse5","device switch updates Submit on next draw");
    for(int blocked=0;blocked<7;++blocked) {
        submit_fixture();
        if(blocked==0)properties["_root.player.current_Hudstate"]=Value::Number(1);
        if(blocked==1)properties["_root.player.current_Hudstate"]=Value::Number(6);
        if(blocked==2)pc_settings_open=true;
        if(blocked==3)settings_draw_ready=true;
        if(blocked==4)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(blocked==5)Clip(hud+".m_Root.menu_overlay");
        if(blocked==6)properties[submit_parent+"._visible"]=Value::Bool(false);
        Run();Check(queued.empty(),"paused/modal/settings/hidden Submit never leaks a host symbol");
    }
    submit_fixture();properties[evidence+"._alpha"]=Value::Number(50);properties[submit_glyph+"._alpha"]=Value::Number(50);Run();
    Check(queued.size()==1&&queued[0].alpha==0.25f,"Submit follows inherited and local native fade");
    submit_fixture();rejected_set=submit_glyph+"._visible";const auto failed_submit=properties;Run();
    Check(queued.empty()&&equal(failed_submit)&&kernel::R32(native_submit_backing+68)==0x3F000000,
          "failed Y hide leaves original symbol and backing available");
    submit_fixture();submit_backing_present=false;Run();
    Check(queued.empty()&&properties[submit_glyph+"._visible"].number,"missing backing retains native Submit fallback");
    submit_fixture();during_draw=[&] {dead_clips.insert(submit_glyph);dead_clips.insert(submit_parent);};Run();
    Check(!properties[submit_glyph+"._visible"].number&&kernel::R32(native_submit_backing+68)==0x3F000000,
          "removed Submit clip is not revived while retained backing is restored safely");
    submit_fixture();during_draw=[&] {PPCContext child{};child.r[1]=top;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.ForensicActions(input_state,false,false,true);}
        Check(queued.size()==1&&!properties[submit_glyph+"._visible"].number&&kernel::R32(native_submit_backing+68)==0,
              "nested Submit replacement preserves outer hide without duplicate symbols");
    };Run();Check(properties[submit_glyph+"._visible"].number&&kernel::R32(native_submit_backing+68)==0x3F000000,
                  "outer Submit scope restores the native symbol and backing after nested Display");
    for(bool dismiss:{false,true})for(bool melee:{false,true}) {
        forensic_actions_fixture(dismiss);input_state.melee=melee;const auto original=properties;
        const auto glyph=dismiss?dismiss_glyph:examine_glyph;
        during_draw=[&] {
            Check(queued.size()==1&&queued[0].key==(dismiss?"E":"RMB")&&queued[0].kind==
                  (dismiss?condemned2::NativePromptKind::InlineKeycap:condemned2::NativePromptKind::MouseButton),
                  "Examine shows current aim while forensic Dismiss shows Use independent of previous weapon");
            Check(!properties[glyph+"._visible"].number&&properties[examine_parent+".caption.text"].text=="Examine"&&
                  properties[hint+".caption.text"].text=="Dismiss"&&properties[hint+".forensicHint.text"].text=="Examine the face closely",
                  "entire controller glyph hides while all original forensic captions stay intact");
            Check(queued[0].w==(dismiss?35:28)&&queued[0].h==35,"replacement fits original forensic controller symbol slot");
        };Run();Check(equal(original)&&observed_forensic_active==!dismiss&&
                      observed_forensic_mode==condemned2::ForensicInputMode::Examine,
                      "forensic glyphs restore and only examination claims continuous aim ownership");
    }
    for(bool dismiss:{false,true})for(const auto& [binding,expected_key]:std::vector<std::pair<condemned2::InputBinding,std::string>>{
            {{0,'V'},"V"},{{1,0},"LMB"},{{2,0},"RMB"},{{4,0},"MMB"},{{16,0},"Shift"},{{0,0},"Unbound"}}) {
        forensic_actions_fixture(dismiss);input_state.preferences.bindings[size_t(dismiss?InputAction::Interact:InputAction::SecondaryAttack)]=binding;Run();
        Check(queued.size()==1&&queued[0].key==expected_key&&
              queued[0].kind==(MouseBinding(expected_key)?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap),
              "forensic Examine/Dismiss follows independent aim/Use keyboard, alternate, mouse and unbound mappings");
    }
    for(bool dismiss:{false,true}) {
        forensic_actions_fixture(dismiss);input_state.device=condemned2::PromptDevice::Controller;const auto original=properties;Run();
        Check(queued.empty()&&equal(original),"physical controller keeps original forensic LT/B symbols unchanged");
        input_state.device=condemned2::PromptDevice::KeyboardMouse;Run();Check(queued.size()==1,"switching back replaces the current forensic glyph");
        for(int blocked=0;blocked<6;++blocked) {
            forensic_actions_fixture(dismiss);
            if(blocked==0)properties["_root.player.current_Hudstate"]=Value::Number(1);
            if(blocked==1)properties["_root.player.current_Hudstate"]=Value::Number(6);
            if(blocked==2)pc_settings_open=true;
            if(blocked==3)settings_draw_ready=true;
            if(blocked==4)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
            if(blocked==5){Clip(hud+".m_Root.menu_overlay");}
            Run();Check(queued.empty(),"paused, settings-owned and modal forensic glyphs do not leak host prompts");
        }
        forensic_actions_fixture(dismiss);const auto glyph=dismiss?dismiss_glyph:examine_glyph;
        properties[(dismiss?hint:evidence)+"._alpha"]=Value::Number(50);properties[glyph+"._alpha"]=Value::Number(50);Run();
        Check(queued.size()==1&&queued[0].alpha==0.25f,"forensic actions follow complete native opacity");
        forensic_actions_fixture(dismiss);rejected_set=glyph+"._visible";const auto fallback=properties;Run();
        Check(queued.empty()&&equal(fallback),"failed forensic glyph suppression preserves original fallback without duplicate cap");
        forensic_actions_fixture(dismiss);during_draw=[&] {dead_clips.insert(glyph);};Run();
        Check(!properties[glyph+"._visible"].number,"deleted forensic glyph is never revived after Display");
        forensic_actions_fixture(dismiss);during_draw=[&] {PPCContext child{};child.r[1]=top;Movie m(child,object);Cache c;
            {Prompts nested(m,c,child);nested.ForensicActions(input_state,!dismiss,dismiss);}
            Check(queued.size()==1&&!properties[glyph+"._visible"].number,"nested forensic actions cannot duplicate or restore an outer replacement");
        };Run();Check(properties[glyph+"._visible"].number,"outer forensic action restores after nested Display");
    }
    forensic_actions_fixture(true);properties[hud+".suppressActivation"]=Value::Bool(false);Run();
    Check(queued.empty(),"passive forensic hint does not advertise blocking Dismiss");
    forensic_actions_fixture();Run();queued.clear();
    properties[examine_parent+"._visible"]=Value::Bool(false);Run();
    Check(queued.empty()&&observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Examine,
          "native examination aim ownership survives hiding the LT caption before the answer list appears");
    properties[evidence+".SelectionMode"]=Value::Number(1);
    properties[evidence+".EvidenceList_m._visible"]=Value::Bool(true);Run();
    Check(queued.size()==3&&observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::ExamineQuestions,
          "body questions keep continuous aim ownership while showing keyboard-only Select and Scroll");
    queued.clear();properties[evidence+"._alpha"]=Value::Number(0);Run();
    Check(queued.empty()&&observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Examine,
          "native list fade cannot release a physically held examination trigger");
    properties[evidence+"._alpha"]=Value::Number(100);
    properties[evidence+".b_isSubmittingEvidence"]=Value::Bool(true);Run();
    Check(queued.size()==3&&observed_forensic_active,"answer submission retains aim ownership and visible fading question caps");
    queued.clear();
    properties[evidence+".SelectionMode"]=Value::Number(0);Run();
    Check(observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Examine,
          "accepted answer returns to examination without an inactive ownership frame");
    properties[evidence+".b_isSubmittingEvidence"]=Value::Bool(false);
    properties[evidence+".EvidenceList_m._visible"]=Value::Bool(false);queued.clear();
    properties[examine_parent+"._visible"]=Value::Bool(true);Run();
    Check(queued.size()==1&&queued[0].key=="RMB"&&observed_forensic_active,"returned Examine caption advertises the same held aim binding");
    queued.clear();properties[evidence+".EvidenceMode"]=Value::Bool(false);Run();
    Check(queued.size()==1&&queued[0].key=="RMB"&&!observed_forensic_active,
          "actual evidence exit ends aim ownership while a still-visible caption remains converted");
    queued.clear();properties[examine_parent+"._visible"]=Value::Bool(false);Run();
    Check(queued.empty()&&!observed_forensic_active,"hiding the final Examine caption removes its replacement");
    questions_fixture();const auto question_original=properties;
    during_draw=[&] {
        Check(queued.size()==3&&queued[0].key=="E"&&queued[1].key=="W"&&queued[2].key=="S",
              "forensic questions show current Select and paired Scroll keyboard caps outside the HUD owner");
        Check(!properties[select_glyph+"._visible"].number&&!properties[scroll_glyph+"._visible"].number&&
              kernel::R32(native_evidence_backing+68)==0&&kernel::R32(native_evidence_backing+72)==0&&
              properties[evidence_list+".EVD_Select.selectText.text"].text=="Select"&&
              properties[evidence_list+".EVD_Scroll.item5_txt.text"].text=="Scroll",
              "only original A and D-pad glyphs hide during Display; native labels remain");
        Check(queued[1].x+queued[1].w<queued[2].x&&queued[1].w==queued[2].w&&queued[1].h==28&&
              queued[1].kind==condemned2::NativePromptKind::InlineKeycap&&queued[2].kind==condemned2::NativePromptKind::InlineKeycap,
              "Scroll uses two separate nonoverlapping keycaps within the native D-pad slot");
    };Run();Check(equal(question_original)&&observed_forensic_owner==object&&observed_forensic_active&&
                 kernel::R32(native_evidence_backing+68)==0x3F000000&&kernel::R32(native_evidence_backing+72)==0,
                 "forensic observation is current and native glyphs restore after original Display");
    during_draw={};queued.clear();
    input_state.preferences.bindings[size_t(InputAction::Interact)]={1,'R'};
    input_state.preferences.bindings[size_t(InputAction::MoveForward)]={0,'I'};
    input_state.preferences.bindings[size_t(InputAction::MoveBackward)]={2,'K'};Run();
    Check(queued.size()==3&&queued[0].key=="R"&&queued[1].key=="I"&&queued[2].key=="K",
          "forensic caps follow keyboard remaps and keyboard alternates even when mouse is primary");
    queued.clear();input_state.preferences.bindings[size_t(InputAction::MoveForward)]={16,0};
    input_state.preferences.bindings[size_t(InputAction::MoveBackward)]={32,0};Run();
    Check(queued.size()==3&&queued[1].key=="Shift"&&queued[2].key=="Space"&&
          queued[1].kind==condemned2::NativePromptKind::InlineKeycap&&queued[2].kind==condemned2::NativePromptKind::InlineKeycap,
          "long rebound Scroll names use bounded inline caps instead of expanding into each other");
    queued.clear();input_state.preferences.bindings[size_t(InputAction::Interact)]={1,2};Run();
    Check(queued.size()==3&&queued[0].key=="Unbound","keyboard-only question controls never advertise an inactive mouse binding");
    questions_fixture();input_state.device=condemned2::PromptDevice::Controller;const auto controller_questions=properties;Run();
    Check(queued.empty()&&equal(controller_questions)&&observed_forensic_active,"controller questions retain authored A and D-pad while native ownership is observed");
    for(const auto& [path,value]:std::vector<std::pair<std::string,Value>>{
            {"_root.player.current_Hudstate",Value::Number(1)},{"_root.player.current_Hudstate",Value::Number(6)},
            {evidence+".EvidenceList_m._visible",Value::Bool(false)}}) {
        questions_fixture();properties[path]=value;const auto inactive=properties;Run();
        Check(queued.empty()&&equal(inactive)&&!observed_forensic_active,"paused and hidden evidence screens cannot leak question keycaps");
    }
    questions_fixture();properties[evidence+"._alpha"]=Value::Number(50);properties[scroll_glyph+"._alpha"]=Value::Number(50);Run();
    Check(queued.size()==3&&queued[0].alpha==0.5f&&queued[1].alpha==0.25f&&queued[2].alpha==0.25f,
          "forensic keys follow native ancestor and glyph opacity");
    for(bool drawn:{false,true}) {questions_fixture();pc_settings_open=!drawn;settings_draw_ready=drawn;Run();
        Check(queued.empty(),"PC settings suppress forensic keycaps even before native HUD ownership changes");}
    questions_fixture();rejected_set=scroll_glyph+"._visible";const auto rejected_questions=properties;Run();
    Check(queued.size()==1&&queued[0].key=="E"&&equal(rejected_questions),"failed D-pad hide queues neither Scroll key and preserves original fallback");
    questions_fixture();rejected_set=select_glyph+"._visible";Run();
    Check(queued.size()==2&&kernel::R32(native_evidence_backing+68)==0x3F000000&&properties[select_glyph+"._visible"].number,
          "failed Select hide preserves its round backing and original A while releasing the retained character");
    questions_fixture();properties[scroll_glyph+"._visible"]=Value::Bool(false);Run();
    Check(queued.size()==1&&queued[0].key=="E"&&!properties[scroll_glyph+"._visible"].number,
          "single-choice questions retain Select while a hidden Scroll glyph stays hidden");
    questions_fixture();during_draw=[&] {dead_clips.insert(select_glyph);dead_clips.insert(scroll_glyph);};Run();
    Check(dead_clips.contains(select_glyph)&&!properties[select_glyph+"._visible"].number,
          "removed forensic glyphs are never revived by restoration");
    questions_fixture();during_draw=[&] {PPCContext child{};child.r[1]=top;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.Forensics(input_state,true);}
        Check(queued.size()==3&&!properties[select_glyph+"._visible"].number&&!properties[scroll_glyph+"._visible"].number,
              "nested forensic drawing preserves outer glyph suppression without duplicate keys");};Run();
    Check(properties[select_glyph+"._visible"].number&&properties[scroll_glyph+"._visible"].number,
          "outer forensic scope restores both native glyphs after a nested draw");
    for(int transition=0;transition<6;++transition) {
        questions_fixture();
        if(transition==0)properties[evidence+".SelectionMode"]=Value::Number(0);
        if(transition==1)properties[evidence+".b_isSubmittingEvidence"]=Value::Bool(true);
        if(transition==2)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(transition==3) {
            Clip("_root.player.c_PlayerTutorialScreen");
            Clip("_root.player.c_PlayerTutorialScreen.tutorial_m_cont");
        }
        if(transition==4)properties["_root.player.FocusIndex"]=Value::Number(-1);
        if(transition==5)properties[evidence+".SelectionMode"]=Value::Number(2);
        properties[evidence+"._alpha"]=Value::Number(50);
        properties[scroll_glyph+"._alpha"]=Value::Number(50);
        const auto fading=properties;
        during_draw=[&] {
            Check(queued.size()==3&&queued[0].key=="E"&&queued[1].key=="W"&&queued[2].key=="S"&&
                  queued[0].alpha==.5f&&queued[1].alpha==.25f&&queued[2].alpha==.25f,
                  "visible authored question glyphs keep assigned caps and alpha after semantic state changes");
            Check(!properties[select_glyph+"._visible"].number&&!properties[scroll_glyph+"._visible"].number,
                  "transition frame cannot expose A or D-pad under the replacement");
        };Run();Check(!observed_forensic_active&&equal(fading),
            "presentation changes neither inactive question ownership nor the original native timeline state");
        during_draw={};queued.clear();properties[evidence+".EvidenceList_m._alpha"]=Value::Number(0);Run();
        Check(queued.empty(),"finished native fade removes caps without a presentation lifetime extension");
    }
    stacked_fixture();const auto stacked_original=properties;
    during_draw=[&] {
        Check(queued.size()==5&&!properties[step_glyph+"._visible"].number&&
              properties[step_parent+".item5_txt.text"].text=="Stacked",
              "Stacked hides only its pure horizontal D-pad and preserves native wording");
        Check(queued[3].key=="A"&&queued[4].key=="D"&&queued[3].kind==condemned2::NativePromptKind::InlineKeycap&&
              queued[3].x+queued[3].w<queued[4].x&&queued[3].w==27&&queued[4].w==27&&queued[3].h==28,
              "Stacked uses separate bounded keyboard caps inside its authored selector slot");
    };Run();Check(equal(stacked_original),"Stacked selector restores exactly after native drawing");
    stacked_fixture();input_state.preferences.bindings[size_t(InputAction::MoveLeft)]={1,'J'};
    input_state.preferences.bindings[size_t(InputAction::MoveRight)]={0,'L'};Run();
    Check(queued.size()==5&&queued[3].key=="J"&&queued[4].key=="L","Stacked respects keyboard alternates without mouse navigation");
    stacked_fixture();input_state.preferences.bindings[size_t(InputAction::MoveLeft)]={1,2};Run();
    Check(queued.size()==5&&queued[3].key=="Unbound","Stacked never advertises a mouse-only direction binding");
    for(int hidden=0;hidden<5;++hidden) {
        stacked_fixture();
        if(hidden==0)properties[step_parent+"._visible"]=Value::Bool(false);
        if(hidden==1)properties[step_glyph+"._alpha"]=Value::Number(0);
        if(hidden==2)dead_clips.insert(step_glyph);
        if(hidden==3)dead_clips.insert(step_parent);
        if(hidden==4)rejected_set=step_glyph+"._visible";
        const auto untouched=properties;Run();Check(queued.size()==3&&equal(untouched),
            "hidden, removed or unhideable Stacked selector preserves native fallback and has no duplicate caps");
    }
    stacked_fixture();properties[step_parent+"._alpha"]=Value::Number(50);properties[step_glyph+"._alpha"]=Value::Number(50);
    properties[evidence+".SelectionMode"]=Value::Number(0);Run();
    Check(queued.size()==5&&queued[3].alpha==.25f&&queued[4].alpha==.25f&&!observed_forensic_active,
          "Stacked fade remains visible after answer input ownership ends");
    for(int guard=0;guard<10;++guard) {
        stacked_fixture();
        if(guard==0)Clip(hud+".m_Root.menu_overlay");
        if(guard==1)kernel::W32(0x82936328,1);
        if(guard==2)kernel::W8(0x829363E4,1);
        if(guard==3)kernel::W32(0x829363CC,0x1234);
        if(guard==4)kernel::W8(0x829361D8,1);
        if(guard==5)properties["_root._visible"]=Value::Bool(false);
        if(guard==6)dead_clips.insert(evidence_list);
        if(guard==7)properties[evidence+".EvidenceList_m._visible"]=Value::Bool(false);
        if(guard==8)properties["_root.player"]=Value::Number(0);
        if(guard==9)properties[evidence+"._alpha"]=Value::Number(0);
        const auto guarded=properties;Run();Check(queued.empty()&&equal(guarded),
            "forensic presentation obeys exact native owner, stage, pause, loading, video and full clip ancestry");
    }
    exit_fixture();const auto exit_original=properties;
    during_draw=[&] {
        Check(queued.size()==1&&!properties[exit_glyph+"._visible"].number&&properties[exit_parent+".caption.text"].text=="Exit",
              "Exit replaces only the RT bitmap despite its authored LTrigger instance name");
        Check(std::abs(queued[0].x-1148.1f)<.001f&&std::abs(queued[0].y-617.5f)<.001f&&queued[0].w==28&&queued[0].h==35,
              "Exit uses the native 64px bitmap center and inherits its live parent placement");
    };Run();Check(equal(exit_original),"Exit native bitmap and caption restore after drawing");
    for(const auto& [binding,key]:std::vector<std::pair<condemned2::InputBinding,std::string>>{
            {{'F',0},"F"},{{0,'V'},"V"},{{2,0},"RMB"},{{4,0},"MMB"},{{5,0},"Mouse4"},{{6,0},"Mouse5"},{{0,0},"Unbound"}}) {
        exit_fixture();input_state.preferences.bindings[size_t(InputAction::PrimaryAttack)]=binding;Run();
        Check(queued.size()==1&&queued[0].key==key&&queued[0].kind==
              (MouseBinding(key)?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap),
              "Exit follows actual PrimaryAttack primary/alternate keyboard and mouse binding");
    }
    for(int hidden=0;hidden<6;++hidden) {
        exit_fixture();
        if(hidden==0)properties[exit_parent+"._visible"]=Value::Bool(false);
        if(hidden==1)properties[exit_glyph+"._alpha"]=Value::Number(0);
        if(hidden==2)dead_clips.insert(exit_glyph);
        if(hidden==3)rejected_set=exit_glyph+"._visible";
        if(hidden==4)pc_settings_open=true;
        if(hidden==5)settings_draw_ready=true;
        const auto unchanged=properties;Run();Check(queued.empty()&&equal(unchanged),
            "hidden, removed, failed or settings-owned Exit never adds a stale host prompt");
    }
    exit_fixture();properties[exit_parent+"._alpha"]=Value::Number(50);properties[exit_glyph+"._alpha"]=Value::Number(50);
    properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);Run();
    Check(queued.size()==1&&queued[0].alpha==.25f&&!observed_forensic_active,
          "still-visible Exit keeps its native fade without restoring input under a blocking message");
    for(bool exit:{false,true}) {
        if(exit)exit_fixture();else stacked_fixture();
        input_state.device=condemned2::PromptDevice::Controller;const auto controller=properties;Run();
        Check(queued.empty()&&equal(controller),"physical controller retains original Stacked and Exit glyphs");
    }
    const std::string camera="_root.player.c_PlayerCameraHUD";
    const auto camera_fixture=[&] {
        forensic_actions_fixture();properties[evidence+"._visible"]=Value::Bool(false);
        Clip(camera);properties[camera+"._parent"]=Value::String("_root");
        properties[camera+"._x"]=properties[camera+"._y"]=Value::Number(0);
        input_state.preferences.bindings[size_t(InputAction::Forensics)]={'R',0};
    };
    camera_fixture();Run();
    Check(queued.size()==4&&queued[0].key=="W"&&queued[1].key=="S"&&queued[2].key=="E"&&queued[3].key=="R",
          "native camera Focus, Take Picture and Exit replace left stick, A and X with assigned keyboard caps");
    Check(observed_camera_owner==object&&observed_camera_active,"owning visible camera suppresses the separate gun action");
    properties[camera+"._visible"]=Value::Bool(false);Run();
    Check(observed_camera_owner==object&&!observed_camera_active,"owning hidden camera releases its gun-action suppression");
    camera_fixture();const auto camera_original=properties;
    during_draw=[&] {
        Check(queued.size()==4&&kernel::R32(native_camera_glyphs+68)==0&&kernel::R32(native_camera_glyphs+72)==0&&equal(camera_original),
              "camera hides only unnamed combined glyph artwork, preserving every named clip, caption and native focus indicator");
        Check(std::abs(queued[0].x-217.2f)<.001f&&std::abs(queued[0].y-455.85f)<.001f&&queued[0].w==27&&queued[0].h==28&&
              std::abs(queued[2].x-229.7f)<.001f&&std::abs(queued[2].y-497.85f)<.001f&&queued[2].w==35&&queued[2].h==35&&
              std::abs(queued[3].x-229.8f)<.001f&&std::abs(queued[3].y-543.1f)<.001f,
              "camera keycaps match authored glyph centers, native bitmap opacity bounds and live group translation");
    };Run();Check(kernel::R32(native_camera_glyphs+68)==0x3F800000&&kernel::R32(native_camera_glyphs+72)==0&&
                  artwork_retains==artwork_releases&&equal(camera_original)&&!observed_forensic_active,
                  "camera restores exact retained artwork color without claiming evidence aim input");
    for(const auto& [binding,key]:std::vector<std::pair<condemned2::InputBinding,std::string>>{
            {{'V',0},"V"},{{0,'J'},"J"},{{1,0},"LMB"},{{2,0},"RMB"},{{5,0},"Mouse4"},{{0,0},"Unbound"}}) {
        camera_fixture();
        for(auto action:{InputAction::MoveForward,InputAction::MoveBackward,InputAction::Interact,InputAction::Forensics})
            input_state.preferences.bindings[size_t(action)]=binding;
        Run();Check(queued.size()==4&&std::all_of(queued.begin(),queued.end(),[&](const auto& q){return q.key==key&&q.kind==
              (MouseBinding(key)?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap);}),
              "camera Focus/TakePicture/Exit follow primary, alternate, mouse and unbound assignments from the active gameplay controls");
    }
    camera_fixture();input_state.preferences.bindings[size_t(InputAction::MoveBackward)]={2,0};Run();
    Check(queued.size()==4&&queued[0].kind==condemned2::NativePromptKind::InlineKeycap&&queued[1].kind==condemned2::NativePromptKind::MouseButton,
          "mixed Focus bindings independently render the correct keycap and mouse symbol");
    camera_fixture();properties[camera+"._alpha"]=Value::Number(50);kernel::W32(native_camera_glyphs+68,0x3F000000);Run();
    Check(queued.size()==4&&std::all_of(queued.begin(),queued.end(),[](const auto& q){return q.alpha==.25f;})&&
          kernel::R32(native_camera_glyphs+68)==0x3F000000,"camera native group and parent fades multiply and restore exactly");
    camera_fixture();const std::array<float,6> rotated_camera_matrix={0,-1,8000,1,0,4000};
    for(unsigned i=0;i<6;++i)kernel::W32(native_camera_glyphs+76+i*4,std::bit_cast<uint32_t>(rotated_camera_matrix[i]));
    properties[camera+"._x"]=Value::Number(700);properties[camera+"._y"]=Value::Number(50);properties[camera+"._rotation"]=Value::Number(90);Run();
    Check(queued.size()==4&&std::abs(queued[0].x-471.4f)<.001f&&std::abs(queued[0].y-404.3f)<.001f&&
          std::abs(queued[0].w-27)<.001f&&std::abs(queued[0].h-28)<.001f,
          "camera uses complete native group affine matrix followed by live parent transforms without flattening rotated bounds early");
    for(int guard=0;guard<19;++guard) {
        camera_fixture();
        if(guard==0)camera_glyphs_present=false;
        if(guard==1)kernel::W32(native_camera_buttons+20,88);
        if(guard==2)kernel::W32(native_camera_stick_shape+20,28);
        if(guard==3)kernel::W32(native_camera_glyphs+76,0x7FC00001);
        if(guard==4)kernel::W32(native_camera_glyphs+68,0);
        if(guard==5)kernel::W32(native_camera_glyphs+72,0x3F800000);
        if(guard==6)kernel::W32(native_camera_glyphs+420,native_mask);
        if(guard==7)kernel::W16(native_camera_buttons+36,1);
        if(guard==8)properties[camera+"._visible"]=Value::Bool(false);
        if(guard==9)dead_clips.insert(camera);
        if(guard==10)properties["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==11)Clip(hud+".m_Root.menu_overlay");
        if(guard==12)pc_settings_open=true;
        if(guard==13)settings_draw_ready=true;
        if(guard==14)kernel::W8(0x829363E4,1);
        if(guard==15)kernel::W32(0x829363CC,0x1234);
        // First three prepared caps fit, but Exit does not: no partial output.
        if(guard==16)kernel::W32(native_camera_glyphs+96,std::bit_cast<uint32_t>(13200.f));
        if(guard==17){kernel::W32(native_camera_glyphs,native_shape_table);kernel::W32(native_camera_glyphs+100,0x70000);}
        if(guard==18){kernel::W32(native_camera_stick,native_shape_table);kernel::W32(native_camera_stick+100,0x70000);}
        const auto before=properties;const auto mul=kernel::R32(native_camera_glyphs+68),add=kernel::R32(native_camera_glyphs+72);Run();
        Check(queued.empty()&&equal(before)&&kernel::R32(native_camera_glyphs+68)==mul&&kernel::R32(native_camera_glyphs+72)==add&&
              artwork_retains==artwork_releases,"invalid, hidden, removed, paused, loading, settings or partial camera layout preserves complete native fallback");
    }
    camera_fixture();during_draw=[&] {
        PPCContext child{};child.r[1]=top;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.Camera(input_state);}
        Check(queued.size()==4&&kernel::R32(native_camera_glyphs+68)==0,
              "nested camera draw preserves outer suppression without duplicate caps or premature restore");
    };Run();Check(kernel::R32(native_camera_glyphs+68)==0x3F800000&&artwork_retains==artwork_releases,
                  "outer camera draw restores its native group after a nested draw");
    camera_fixture();during_draw=[&]{dead_clips.insert(camera);camera_glyphs_present=false;};Run();
    Check(kernel::R32(native_camera_glyphs+68)==0x3F800000&&artwork_retains==artwork_releases,
          "removed camera parent still restores retained group without stale movie-property traversal");
    camera_fixture();input_state.device=condemned2::PromptDevice::Controller;const auto native_camera_original=properties;Run();
    Check(queued.empty()&&equal(native_camera_original)&&kernel::R32(native_camera_glyphs+68)==0x3F800000,
          "controller camera retains the original native left stick, A and X artwork");
    const std::string decision="_root.player.c_PlayerDecision",decision_panel=decision+".DecisionList_m",
        decision_list=decision_panel+".DECLIST_List_mc",decision_select=decision_list+".EVD_Select.a_icon",
        decision_scroll=decision_list+".EVD_Scroll.EVDLIST_Input_selector";
    const auto decision_fixture=[&] {
        questions_fixture();properties[evidence+"._visible"]=Value::Bool(false);
        properties[evidence+".SelectionMode"]=Value::Number(0);
        properties[decision+".Enabled"]=Value::Bool(true);
        properties[decision+".ChoiceSelected"]=Value::Number(1);
        properties["_root.player.objMonolithPlayer.DecisionListCount"]=Value::Number(3);
        for(const auto& path:{decision,decision_panel,decision_list,decision_list+".DECLIST_Item2_mc",
                decision_list+".EVD_Select",decision_select,decision_list+".EVD_Scroll",decision_scroll}) {
            Clip(path);properties[path+"._parent"]=Value::String(path==decision?"_root":path.substr(0,path.rfind('.')));
            properties[path+"._x"]=properties[path+"._y"]=Value::Number(0);
        }
        properties[decision+"._x"]=Value::Number(500);properties[decision+"._y"]=Value::Number(200);
        properties[decision_list+".EVD_Select.selectText.text"]=Value::String("Select");
        properties[decision_list+".EVD_Scroll.item5_txt.text"]=Value::String("Scroll");
    };
    decision_fixture();const auto decision_original=properties;
    during_draw=[&] {
        Check(queued.size()==3&&queued[0].key=="E"&&queued[1].key=="W"&&queued[2].key=="S",
              "SCU dialogue replaces its separate A and D-pad with bound Select and Scroll caps");
        Check(!properties[decision_select+"._visible"].number&&!properties[decision_scroll+"._visible"].number&&
              kernel::R32(native_evidence_backing+68)==0&&
              properties[decision_list+".EVD_Select.selectText.text"].text=="Select"&&
              properties[decision_list+".EVD_Scroll.item5_txt.text"].text=="Scroll",
              "dialogue hides A backing and glyphs only, preserving native captions");
        Check(std::abs(queued[1].x-476.4f)<.001f&&std::abs(queued[1].y-203.4f)<.001f&&
              queued[1].w==27&&queued[1].h==28&&queued[1].x+queued[1].w<queued[2].x,
              "dialogue Scroll caps use its own native bitmap center with separate bounded slots");
    };Run();Check(observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Questions&&
        equal(decision_original)&&kernel::R32(native_evidence_backing+68)==0x3F000000&&artwork_retains==artwork_releases,
        "dialogue activates the shared question controls and restores native artwork after drawing");
    decision_fixture();input_state.preferences.bindings[size_t(InputAction::Interact)]={5,'G'};
    input_state.preferences.bindings[size_t(InputAction::MoveForward)]={0,'I'};
    input_state.preferences.bindings[size_t(InputAction::MoveBackward)]={2,'K'};Run();
    Check(queued.size()==3&&queued[0].key=="G"&&queued[1].key=="I"&&queued[2].key=="K",
          "dialogue labels follow usable keyboard bindings including mouse-primary keyboard alternates");
    decision_fixture();input_state.preferences.bindings[size_t(InputAction::Interact)]={5,6};Run();
    Check(queued.size()==3&&queued[0].key=="Unbound","dialogue never advertises a mouse-only binding that question input excludes");
    decision_fixture();input_state.device=condemned2::PromptDevice::Controller;const auto controller_decision=properties;Run();
    Check(queued.empty()&&equal(controller_decision)&&observed_forensic_active,"controller dialogue retains native A and D-pad");
    decision_fixture();Clip(hud);properties[hud+".suppressActivation"]=Value::Bool(false);
    properties[evidence+".EvidenceMode"]=Value::Bool(true);Run();
    Check(observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Questions,
          "active dialogue never inherits held aim, Exit or horizontal tabs from stale evidence state");
    decision_fixture();properties[decision+".Enabled"]=Value::Bool(false);properties[decision+"._alpha"]=Value::Number(50);Run();
    Check(queued.size()==3&&queued[0].alpha==.5f&&!observed_forensic_active,
          "disabled dialogue keeps replacement prompts through its visible native fade without retaining input");
    for(int guard=0;guard<10;++guard) {
        decision_fixture();
        if(guard==0)properties["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==1)properties[decision+"._visible"]=Value::Bool(false);
        if(guard==2)properties[decision_panel+"._alpha"]=Value::Number(0);
        if(guard==3)dead_clips.insert(decision_list);
        if(guard==4)kernel::W32(0x82936328,1);
        if(guard==5)kernel::W8(0x829363E4,1);
        if(guard==6)kernel::W32(0x829363CC,0x1234);
        if(guard==7)Clip(hud+".m_Root.menu_overlay");
        if(guard==8)pc_settings_open=true;
        if(guard==9)settings_draw_ready=true;
        const auto unchanged=properties;Run();Check(queued.empty()&&equal(unchanged),
            "hidden, removed, paused, video and settings-owned dialogue cannot leak prompt replacements");
    }
    for(int guard=0;guard<7;++guard) {
        decision_fixture();
        if(guard==0)properties[decision+".Enabled"]=Value::Bool(false);
        if(guard==1)properties[decision+".ChoiceSelected"]=Value::Number(-1);
        if(guard==2)properties["_root.player.objMonolithPlayer.DecisionListCount"]=Value::Number(0);
        if(guard==3)properties[decision_list+".DECLIST_Item2_mc._visible"]=Value::Bool(false);
        if(guard==4)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==5){Clip("_root.player.c_PlayerTutorialScreen");Clip("_root.player.c_PlayerTutorialScreen.tutorial_m_cont");}
        if(guard==6)properties[evidence+".SelectionMode"]=Value::Number(1);
        Run();Check(!observed_forensic_active&&queued.size()==3,
            "decision ownership requires valid native selection and no competing input while presentation follows native visibility");
    }
    decision_fixture();rejected_set=decision_select+"._visible";Run();
    Check(queued.size()==2&&kernel::R32(native_evidence_backing+68)==0x3F000000&&artwork_retains==artwork_releases,
          "failed dialogue A suppression preserves its complete fallback and releases backing ownership");
    decision_fixture();rejected_set=decision_scroll+"._visible";Run();
    Check(queued.size()==1,"failed dialogue D-pad suppression cannot queue either Scroll cap");
    const auto notebook_fixture=[&](unsigned selected=0) {
        questions_fixture();
        properties[evidence+".SelectionMode"]=Value::Number(2);
        properties[evidence+".EvidenceMode"]=Value::Bool(true);
        properties["_root.player.MaxIndex"]=Value::Number(5);
        properties["_root.player.FocusIndex"]=Value::Number(selected);
        properties["_root.player.objMonolithPlayer.EvidenceNoteCount"]=Value::Number(6);
        properties[evidence_list+".evd_items._visible"]=Value::Bool(false);
        properties[evidence_list+".EVD_Select.selectText.text"]=Value::String("Swap");
        const std::string notebook=evidence+".Notepad_m";
        for(const auto& path:{notebook,notebook+".NOTEBOOK_Item"+std::to_string(selected+1)+"_mc"}) {
            Clip(path);properties[path+"._parent"]=Value::String(path.substr(0,path.rfind('.')));
        }
    };
    for(unsigned selected:{0u,5u}) {
        notebook_fixture(selected);const auto before=properties;Run();
        Check(observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Questions&&
              queued.size()==3&&queued[0].key=="E"&&queued[1].key=="W"&&queued[2].key=="S"&&equal(before),
              "notebook first and sixth Swap entries use native D-pad question routing and bound keyboard prompts without aim");
    }
    for(int guard=0;guard<13;++guard) {
        notebook_fixture(5);
        if(guard==0)properties["_root.player.objMonolithPlayer.EvidenceNoteCount"]=Value::Number(5);
        if(guard==1)properties["_root.player.objMonolithPlayer.EvidenceNoteCount"]=Value::Number(6.5);
        if(guard==2)properties["_root.player.MaxIndex"]=Value::Number(6);
        if(guard==3)properties["_root.player.FocusIndex"]=Value::Number(6);
        if(guard==4)properties[evidence+".Notepad_m._visible"]=Value::Bool(false);
        if(guard==5)properties[evidence+".Notepad_m.NOTEBOOK_Item6_mc._alpha"]=Value::Number(0);
        if(guard==6)dead_clips.insert(evidence+".Notepad_m.NOTEBOOK_Item6_mc");
        if(guard==7)properties[evidence+".b_isSubmittingEvidence"]=Value::Bool(true);
        if(guard==8)properties["_root.player.objGlobalEvents.m_bMessageBoxEnabled"]=Value::Bool(true);
        if(guard==9){Clip("_root.player.c_PlayerTutorialScreen");Clip(tutorial);}
        if(guard==10)properties["_root.player.current_Hudstate"]=Value::Number(1);
        if(guard==11)properties[evidence+"._alpha"]=Value::Number(0);
        if(guard==12)Clip(hud+".m_Root.menu_overlay");
        Run();Check(!observed_forensic_active,"notebook navigation rejects stale counts, absent selected entries, fades, pause and modal ownership");
    }
    for(const auto family:{input::PadFamily::PlayStation,input::PadFamily::Nintendo}) {
        const bool ps=family==input::PadFamily::PlayStation;
        const std::string prefix=ps?"PS_":"Switch_",accept=prefix+(ps?"Cross":"B"),cancel=prefix+(ps?"Circle":"A");
        const auto controller=[&] {input_state.device=condemned2::PromptDevice::Controller;input_state.family=family;};
        const auto buttons=[&](std::initializer_list<std::string> expected) {
            Check(queued.size()==expected.size(),"controller replacement emits exactly its visible native prompt count");
            size_t i=0;for(const auto& token:expected) {
                if(queued[i].key!=token||queued[i].kind!=condemned2::NativePromptKind::ControllerButton)
                    std::fprintf(stderr,"Controller token %zu: expected %s bitmap, got %s kind=%u\n",i,token.c_str(),queued[i].key.c_str(),unsigned(queued[i].kind));
                Check(queued[i].key==token&&queued[i].kind==condemned2::NativePromptKind::ControllerButton,
                      "controller family uses physical-position bitmap token instead of keyboard text or Xbox art");++i;
            }
        };
        for(bool decision_mode:{false,true}) {
            if(decision_mode)decision_fixture();else questions_fixture();controller();
            const auto a=decision_mode?decision_select:select_glyph,dpad=decision_mode?decision_scroll:scroll_glyph;
            const auto before=properties;
            during_draw=[&] {buttons({accept,prefix+"DpadVertical"});
                Check(!properties[a+"._visible"].number&&!properties[dpad+"._visible"].number&&
                      kernel::R32(native_evidence_backing+68)==0,
                      "family question glyphs suppress native A, D-pad and separate circular A backing during draw");};
            Run();Check(equal(before)&&artwork_retains==artwork_releases&&kernel::R32(native_evidence_backing+68)==0x3F000000,
                        "family question replacement restores all native visibility and backing state");
        }
        notebook_fixture(5);controller();Run();buttons({accept,prefix+"DpadVertical"});
        Check(observed_forensic_active&&observed_forensic_mode==condemned2::ForensicInputMode::Questions,
              "controller notebook replacement keeps native question ownership");
        stacked_fixture();controller();Run();buttons({accept,prefix+"DpadVertical",prefix+"DpadHorizontal"});
        camera_fixture();controller();const auto before_camera=properties;
        during_draw=[&] {buttons({prefix+"StickLeft",accept,prefix+(ps?"Square":"Y")});
            Check(kernel::R32(native_camera_glyphs+68)==0,"controller camera replaces the full combined Xbox glyph group");};
        Run();Check(equal(before_camera)&&kernel::R32(native_camera_glyphs+68)==0x3F800000&&artwork_retains==artwork_releases,
                    "family camera glyphs restore combined native artwork and retained handles");
        for(bool melee:{false,true}) {
            forensic_actions_fixture();controller();input_state.melee=melee;Run();buttons({prefix+(ps?"L2":"ZL")});
            forensic_actions_fixture(true);controller();input_state.melee=melee;Run();buttons({cancel});
            exit_fixture();controller();input_state.melee=melee;Run();buttons({prefix+(ps?"R2":"ZR")});
        }
        submit_fixture();controller();Run();buttons({prefix+(ps?"Triangle":"X")});
        decision_fixture();controller();rejected_set=decision_select+"._visible";Run();buttons({prefix+"DpadVertical"});
        Check(kernel::R32(native_evidence_backing+68)==0x3F000000&&artwork_retains==artwork_releases,
              "failed family A hide retains full authored fallback without a duplicate icon");
        camera_fixture();controller();camera_glyphs_present=false;Run();Check(queued.empty(),
              "invalid camera artwork keeps complete native fallback for both controller families");
        struct Lesson {int frame;unsigned shape;const char* diagram;};
        for(const auto& [frame,shape,diagram]:std::initializer_list<Lesson>{
            {6,101,"PadBlock"},{11,102,"PadPunch"},{36,104,"PadResponse"},{76,107,nullptr},
            {145,115,"PadHook"},{155,116,"PadAim"},{165,117,"PadShoot"},{185,119,nullptr},
            {205,121,nullptr},{215,122,"PadWalk"},{235,124,nullptr}}) {
            Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
            Clip(tutorial);properties[tutorial+"._parent"]=Value::String("_root");
            properties[tutorial+"._x"]=Value::Number(640);properties[tutorial+"._y"]=Value::Number(720);
            properties[tutorial+"._currentframe"]=Value::Number(frame);artwork_present=true;controller();
            properties[tutorial+"._alpha"]=Value::Number(50);
            for(auto p:{native_art,native_copy}){kernel::W32(p,native_shape_table);kernel::W32(p+20,shape);}
            const auto before=properties;
            during_draw=[&] {
                if(frame==36)buttons({prefix+diagram,accept});
                else if(frame==185)buttons({accept});
                else if(diagram)buttons({prefix+diagram});
                else buttons({prefix+(ps?"L2":"ZL"),prefix+(ps?"R2":"ZR")});
                for(const auto& item:queued)Check(item.alpha==.5f,"controller illustration follows the native fade");
                if(diagram)Check(condemned2::tutorial::FindDiagram(queued[0].key)->shape==shape&&
                    queued[0].x==240&&queued[0].y==320&&queued[0].w==800&&queued[0].h==400,
                    "diagram uses exact tutorial ancestry and matching family art");
                Check(kernel::R32(native_art+68)==0&&kernel::R32(native_character+420)==0,
                      "family helper hides baked Xbox illustration while leaving tutorial text and backdrop unmasked");
                if(frame==185)Check(kernel::R32(native_forensic_clone+420)==native_forensic_mask&&
                    !forensic_covered(9.5,-226.25)&&!forensic_covered(-7.5,-216.25)&&forensic_covered(-170,-280),
                    "family forensic crow cutout removes the complete native A disk and filtered rim while preserving surrounding crow");
                else if(frame==36||frame==215)Check(mask_polygons.empty(),"complete controller image requires no clone");
                else {
                    Check(kernel::R32(native_clone+420)==native_mask,"other artwork remains visible on a private mask");
                    if(diagram)Check(!covered(-155,-220)&&covered(203,-225),"controller removed and callout preserved");
                    else {
                        const auto [left,right,y]=condemned2::tutorial::Illustration{unsigned(frame),shape}.labels();
                        Check(!covered(left,y)&&!covered(right,y)&&covered(0,y),"LT and RT removed, central action untouched");
                    }
                }
            };
            Run();Check(kernel::R32(native_art+68)==0x3F800000&&artwork_retains==artwork_releases,
                        "family tutorial releases mask ownership and restores original illustration after draw");
            for(const auto& [path,value]:before)Check(properties[path].type==value.type&&properties[path].number==value.number&&properties[path].text==value.text,
                                                    "family helper does not alter original tutorial properties");
            during_draw={};queued.clear();
            input_state.family=input::PadFamily::Xbox;Run();
            Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000,"switching to Xbox restores native illustration");
            controller();kernel::W32(native_art+20,999);Run();
            Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000,"unknown shape does not receive partial replacement");
            kernel::W32(native_art+20,shape);properties[tutorial+"._alpha"]=Value::Number(0);Run();
            Check(queued.empty()&&artwork_retains==artwork_releases,"invisible diagram queues nothing and leaks no clip references");
            if(frame!=36&&frame!=215) {
                properties[tutorial+"._alpha"]=Value::Number(100);rejected_mask=true;Run();
                Check(queued.empty()&&kernel::R32(native_art+68)==0x3F800000,"mask failure preserves whole original tutorial");
            }
        }
        Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
        Clip(tutorial);properties[tutorial+"._parent"]=Value::String("_root");
        properties[tutorial+"._currentframe"]=Value::Number(1);Clip(tutorial+".b_prompt");
        properties[tutorial+".b_prompt._parent"]=Value::String(tutorial);controller();Run();buttons({cancel});
        const std::vector<std::pair<std::string,std::string>> controller_tokens={
            {"<Activate>",accept},{"<Back>",cancel},{"<Inventory>",prefix+(ps?"Square":"Y")},
            {"<Status>",prefix+(ps?"Triangle":"X")},{"<Sprint>",prefix+(ps?"L1":"L")},
            {"<Throw>",prefix+(ps?"R1":"R")},{"<LFire>",prefix+(ps?"L2":"ZL")},
            {"<RFire>",prefix+(ps?"R2":"ZR")},{"<Modifier>",prefix+(ps?"L3":"LS")},
            {"<Kick>",prefix+(ps?"R3":"RS")},{"<Start>",prefix+(ps?"Options":"Plus")},
            {"<Objectives>",prefix+(ps?"Back":"Minus")},{"<Move>",prefix+"StickLeft"},
            {"<Look>",prefix+"StickRight"},{"<Block>",prefix+"Block"}};
        for(const char* parser_name:{"tutorialTextParse","iconParse","MissionNoteTextParse"}) {
            Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
            properties[hud+".m_Root._visible"]=Value::Bool(true);
            properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
            const std::string parser_path=hud+"."+parser_name,icon=parser_path+".icons.1";
            properties[parser_path]=properties[parser_path+".icons"]=Value::String("[object Object]");
            properties[parser_path+".words.length"]=Value::Number(3);
            properties[parser_path+".words.0"]=Value::String("Press");properties[parser_path+".words.2"]=Value::String("now");
            Clip(icon);properties[icon+"._parent"]=Value::String("_root");
            properties[icon+"._width"]=properties[icon+"._height"]=Value::Number(64);controller();
            for(bool melee:{false,true})for(const auto& [native_token,replacement]:controller_tokens) {
                input_state.melee=melee;
                const auto sentence="Press "+native_token+" now";
                properties[parser_path+".currText"]=Value::String(sentence);properties[parser_path+".words.1"]=Value::String(native_token);
                const auto before=properties;queued.clear();
                during_draw=[&] {buttons({replacement});Check(!properties[icon+"._visible"].number&&
                    properties[parser_path+".currText"].text==sentence,
                    "all controller inline helper routes replace only the exact native icon and preserve authored text");};
                Run();Check(equal(before)&&set_text_calls==0,"family inline helpers restore native slots without text reflow");
            }
            during_draw={};
        }
        struct FamilyMenuSlot {const char* path;const char* button;unsigned last_frame;};
        const FamilyMenuSlot menu_slots[]={
            {"down_prompt","A",16},{"down_right_prompt","A",16},{"down_prompt_mid","A",16},
            {"right_prompt","B",16},{"up_prompt_mid","Y",1},{"up_prompt_left","Y",1},
            {"left_prompt_left","X",1},{"start_m","Start",8},
            {"dialog.down_mid_prompt","A",16},{"dialog.down_prompt","A",16},{"dialog.right_prompt","B",16},
            {"dialog.upper_prompt","A",16},{"dialog.lower_prompt","B",16},{"dialog.right_mid_prompt","B",16},
            {"as_dialog.down_mid_prompt","A",16},{"as_dialog.down_prompt","A",16},{"as_dialog.right_prompt","B",16},
            {"as_dialog.upper_prompt","A",16},{"as_dialog.lower_prompt","B",16},{"as_dialog.right_mid_prompt","B",16}};
        for(bool player_owner:{false,true})for(const auto& slot:menu_slots) {
            Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
            if(player_owner)properties["_root.player"]=Value::String("[object Object]");
            const std::string menu_owner=player_owner?"_root.player.c_Prompts":"_root.c_Prompts",body=menu_owner+".m_RootObject";
            Clip(menu_owner);properties[menu_owner+"._parent"]=Value::String("_root");
            Clip(body);properties[body+"._parent"]=Value::String(menu_owner);
            const auto path=body+"."+slot.path;std::string parent=body;
            if(std::string(slot.path).find('.')!=std::string::npos){parent=path.substr(0,path.rfind('.'));Clip(parent);properties[parent+"._parent"]=Value::String(body);}
            Clip(path);properties[path+"._parent"]=Value::String(parent);
            properties[path+".caption.text"]=Value::String("Native caption");
            const bool start=std::string(slot.button)=="Start";
            const auto glyph=NativeFixtureChild(path,1),backing=start?0:NativeFixtureChild(path,2);
            const auto token=start?prefix+(ps?"Options":"Plus"):std::string(slot.button)=="A"?accept:
                std::string(slot.button)=="B"?cancel:prefix+(std::string(slot.button)=="X"?(ps?"Square":"Y"):(ps?"Triangle":"X"));
            controller();const auto before=properties;
            during_draw=[&] {buttons({token});Check(equal(before)&&kernel::R32(glyph+68)==0&&
                    (!backing||kernel::R32(backing+68)==0),
                    "menu family icons hide exact unnamed glyph and backing while keeping captions and timeline visible");
                if(start) {
                    const auto& badge=queued.front();
                    Check(badge.w==(ps?26:48)&&badge.h==(ps?26:32)&&
                          std::abs(badge.x+badge.w*.5f-565.3f)<.01f&&badge.y+badge.h*.5f==319,
                          "title Options fits the caption and retains the Start center without resizing Switch Plus");
                }
            };
            Run();Check(equal(before)&&kernel::R32(glyph+68)==0x3F800000&&
                        (!backing||kernel::R32(backing+68)==0x3F800000)&&artwork_retains==artwork_releases,
                        "all menu owners and slot types restore native artwork and retained handles");
            during_draw={};
            if(std::string(slot.path)=="down_prompt") {
                input_state.family=ps?input::PadFamily::Nintendo:input::PadFamily::PlayStation;queued.clear();Run();
                buttons({ps?"Switch_B":"PS_Cross"});Check(equal(before),"family changes update existing menu slots immediately without cached keyboard or prior-controller icons");
                input_state.family=input::PadFamily::Xbox;queued.clear();Run();
                Check(queued.empty()&&equal(before)&&kernel::R32(glyph+68)==0x3F800000&&kernel::R32(backing+68)==0x3F800000,
                      "returning to Xbox immediately retains complete authored glyph and backing");
                controller();fixture_children.erase({fixture_characters.at(path),2});queued.clear();Run();
                Check(queued.empty()&&kernel::R32(glyph+68)==0x3F800000&&artwork_retains==artwork_releases,
                      "missing separate menu backing prevents a partial transparent replacement and releases retained glyph");
            }
            properties[path+"._currentframe"]=Value::Number(slot.last_frame+1);queued.clear();Run();
            Check(queued.empty(),"menu off timeline cannot leave a controller bitmap floating over a removed native slot");
        }
        const auto challenge_fixture=[&](unsigned frame) {
            Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
            properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
            kernel::W32(0x82936328,2);const std::string challenge="_root.player.c_PlayerChallenge";
            Clip(challenge);properties[challenge+"._parent"]=Value::String("_root");
            for(const char* name:{"accept","back"}){const auto path=challenge+"."+name;Clip(path);
                properties[path+"._parent"]=Value::String(challenge);properties[path+"._currentframe"]=Value::Number(frame);
                NativeFixtureChild(path,1,std::string(name)=="accept"?58:61);}
            controller();
        };
        for(unsigned frame:{1u,10u}) {
            challenge_fixture(frame);const auto before=properties;
            during_draw=[&] {buttons({accept,cancel});for(const auto& [key,child]:fixture_children)
                Check(kernel::R32(child+68)==0,"challenge replaces exact authored accept and decline bitmap children");};
            Run();Check(equal(before)&&artwork_retains==artwork_releases,"challenge family art restores native captions and ownership");
        }
        for(unsigned frame:{0u,2u,9u,11u}){challenge_fixture(frame);Run();Check(queued.empty(),"challenge transitions keep native hidden-art frames empty");}
        challenge_fixture(1);kernel::W32(0x829363CC,1);Run();Check(queued.empty(),"loading or video ownership blocks challenge replacements");
        for(bool kbm:{false,true}) {
            Reset();Clip("_root");properties["_root._x"]=properties["_root._y"]=Value::Number(0);
            Clip(hud+".m_Root");properties[hud+".m_Root._parent"]=Value::String("_root");
            properties["_root.player"]=Value::String("[object Object]");properties["_root.player.current_Hudstate"]=Value::Number(9);
            const auto movement=hud+".m_Root.magnet_Move";Clip(movement);properties[movement+"._parent"]=Value::String(hud+".m_Root");
            const auto glyph=NativeFixtureChild(movement,14,601);if(!kbm)controller();const auto before=properties;
            during_draw=[&] {if(kbm)Check(queued.size()==1&&queued[0].key=="W/A/S/D","crane movement advertises real left-stick keyboard actions");
                else buttons({prefix+"StickLeft"});Check(kernel::R32(glyph+68)==0&&equal(before),"crane replaces only its authored D-pad movement image");};
            Run();Check(kernel::R32(glyph+68)==0x3F800000&&artwork_retains==artwork_releases,"crane restores the original movement art after drawing");
            during_draw={};kernel::W32(glyph+20,602);queued.clear();Run();Check(queued.empty(),"crane rejects unrelated bitmap identity");
        }
    }
    Reset();observed_forensic_owner=object;observed_forensic_active=true;observed_camera_owner=object;observed_camera_active=true;Run();
    Check(observed_forensic_owner==object&&observed_forensic_active,"an unrelated movie cannot clear the owning question scope");
    Check(observed_camera_owner==object&&observed_camera_active,"an unrelated movie cannot clear camera suppression");
    Reset();PPCContext query{};query.r[1]=top;Movie live_movie(query,object);
    const std::string live_path="_root.testClip";Clip(live_path);
    Check(live_movie.LiveClip(live_path),"live internal MovieClip resolves successfully");
    properties["_root.plainObject"]=Value::String("[object Object]");
    Check(!live_movie.LiveClip("_root.plainObject"),"plain AS object is not a live MovieClip");
    Check(!live_movie.LiveClip("_root.absent"),"missing internal value has no character");
    invalid_character=true;Check(!live_movie.LiveClip(live_path),"uncommitted resolved character rejected");invalid_character=false;
    Check(resolved_values==released_values&&kernel::R32(native_node)==3,"failed value/type/character paths release all owned references");
    kernel::W32(native_node,UINT32_MAX);
    Check(!live_movie.LiveClip(live_path)&&kernel::R32(native_node)==UINT32_MAX,"string-reference overflow rejected without mutation");
    kernel::W32(native_node,0);
    Check(live_movie.LiveClip(live_path)&&kernel::R32(native_node)==0&&released_strings==1,"zero-count interned string released after successful lookup");
    Check(!live_movie.LiveClip(std::string(4096,'x')),"oversized path rejected before raw resolver");
    kernel::W32(0x11000+36,0x70000);const unsigned before_invalid_root=guest_calls;
    Check(!live_movie.LiveClip(live_path)&&guest_calls==before_invalid_root,"uncommitted native movie root fails before calling guest code");
    const std::string pause_menus="_root.player.c_PlayerMenus.Menus_m",pause_menu=pause_menus+".Menu_Pause_m";
    auto pause_fixture=[&] {
        Reset();Clip(pause_menus);Clip(pause_menu);
        properties[pause_menus+"._currentframe"]=Value::Number(2);
        properties[pause_menu+"._parent"]=Value::String(pause_menus);
        properties[pause_menu+"._alpha"]=Value::Number(63);
        properties[pause_menus+"._x"]=Value::Number(17);
        properties[pause_menus+"._yscale"]=Value::Number(85);
        field(pause_menu+".pauseButton_m.label");
    };
    auto backdrop_words=[] {
        std::array<uint32_t,6> words;
        for(unsigned i=0;i<6;++i)words[i]=kernel::R32(native_pause_backdrop+76+i*4);
        return words;
    };
    auto backdrop_point=[](float x,float y) {
        std::array<float,6> m;
        for(unsigned i=0;i<6;++i)m[i]=std::bit_cast<float>(kernel::R32(native_pause_backdrop+76+i*4));
        return std::pair{m[0]*x+m[1]*y+m[2],m[3]*x+m[4]*y+m[5]};
    };
    for(auto device:{condemned2::PromptDevice::KeyboardMouse,condemned2::PromptDevice::Controller}) {
        pause_fixture();input_state.device=device;const auto before=properties;const auto words=backdrop_words();
        during_draw=[&] {
            // Original bottom tiles start at y513; texel rows207..255 are
            // opaque white. Their actual artwork ends at stagey720, not the
            // shape's declared y769 bound (captured bottom8px regression).
            const auto white_padding=backdrop_point(0,14400);
            Check(white_padding.second>14420,"opaque bottom texture padding stays beyond the visible720px stage");
            const float vertical_scale=std::bit_cast<float>(kernel::R32(native_pause_backdrop+92));
            const float vertical_offset=std::bit_cast<float>(kernel::R32(native_pause_backdrop+96));
            for(float height:{720.f,1080.f,1440.f,2160.f}) {
                const float last_stage_center=720.f*(height-.5f)/height;
                const float source_y=(last_stage_center*20.f-vertical_offset)/(vertical_scale*20.f);
                Check(source_y<719.5f,"last screen pixel samples original painted art instead of the first white padding texel");
            }
            const auto first=backdrop_point(0,40),last=backdrop_point(25580,14400);
            Check(std::abs(first.first+40)<.001f&&std::abs(first.second+40)<.001f&&
                  std::abs(last.first-25640)<.01f&&std::abs(last.second-14440)<.01f,
                  "painted pause background covers beyond all four stage edges before parent transforms");
            Check(equal(before)&&queued.empty()&&kernel::R32(native_pause_backdrop+68)==0x3F800000,
                  "padding changes no controls, labels, inherited transforms, fades, or controller prompts");
        };
        Run();Check(backdrop_words()==words&&artwork_retains==artwork_releases&&padded_pause_backdrops.empty(),
                    "both input modes restore exact background matrix bits and balanced retained ownership");
    }
    pause_fixture();const std::array<float,6> local={.5f,-1.f,200.f,2.f,.25f,-100.f};
    for(unsigned i=0;i<6;++i)kernel::W32(native_pause_backdrop+76+i*4,std::bit_cast<uint32_t>(local[i]));
    auto saved_background=backdrop_words();const auto saved_pause=properties;
    during_draw=[&] {
        const auto first=backdrop_point(0,40),last=backdrop_point(25580,14400);
        Check(std::abs(first.first-220)<.001f&&std::abs(first.second+190)<.001f&&
              std::abs(last.first+1420)<.01f&&std::abs(last.second-54790)<.01f,
              "coverage padding composes with existing rotated, translated and nonuniform local transform in twips");
        const auto outer=backdrop_words();PPCContext child{};child.r[1]=top;Movie m(child,object);Cache c;
        {Prompts nested(m,c,child);nested.PauseBackdrop();Check(backdrop_words()==outer,"nested Display does not apply background padding twice");}
        Check(backdrop_words()==outer&&equal(saved_pause),"nested scope leaves outer padding and every menu property intact");
    };
    Run();Check(backdrop_words()==saved_background&&artwork_retains==artwork_releases&&padded_pause_backdrops.empty(),
                "outer scope restores transformed matrix bits after nested drawing");
    for(int guard=0;guard<9;++guard) {
        pause_fixture();
        if(guard==0)properties[pause_menus+"._currentframe"]=Value::Number(1);
        if(guard==1)properties[pause_menus+"._visible"]=Value::Bool(false);
        if(guard==2)properties[pause_menu+"._visible"]=Value::Bool(false);
        if(guard==3)dead_clips.insert(pause_menu);
        if(guard==4)pause_backdrop_present=false;
        if(guard==5)kernel::W32(native_pause_backdrop+20,171);
        if(guard==6)kernel::W32(native_pause_backdrop,art_table);
        if(guard==7)kernel::W16(native_pause_backdrop+36,1);
        if(guard==8)kernel::W32(native_pause_backdrop+76,0x7FC00001);
        const auto words=backdrop_words();during_draw=[&]{Check(backdrop_words()==words,"hidden, removed, wrong-shape, masked or invalid background remains native");};
        Run();Check(backdrop_words()==words&&artwork_retains==artwork_releases&&padded_pause_backdrops.empty(),
                    "all rejected backdrop paths preserve data and release their exact retained children");
    }
    pause_fixture();saved_background=backdrop_words();during_draw=[&]{dead_clips.insert(pause_menu);pause_backdrop_present=false;};
    Run();Check(backdrop_words()==saved_background&&artwork_retains==artwork_releases&&padded_pause_backdrops.empty(),
                "a parent removed during Display still restores the retained shape without stale AS queries");
    during_draw={};dead_clips.clear();pause_backdrop_present=true;Run();
    Check(backdrop_words()==saved_background&&artwork_retains==artwork_releases,"next valid pause draw can pad again after removal and restoration");
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);
    Check(bool(image),"own TU available for cinematic prompt predicate verification");
    for(const auto& [address,word]:{std::pair{0x822DB204u,0x3D608293u},std::pair{0x822DB208u,0x3B0B5E60u},
        std::pair{0x822DB6E0u,0x7F03C378u},std::pair{0x822DB6E4u,0x4804C605u},
        std::pair{0x82327CFCu,0x817B04C8u},std::pair{0x82327D08u,0x2F0B0002u},
        std::pair{0x82327D10u,0x817B056Cu},std::pair{0x82326128u,0x939D056Cu}}) {
        uint8_t bytes[4]{};image.seekg(8ull+address-0x82000000);image.read(reinterpret_cast<char*>(bytes),4);
        Check(bool(image)&&ppc_ld32(bytes)==word,"exact native static owner, active phase/video handle and native teardown instruction");
    }
    VirtualFree(kernel::g_base, 0, MEM_RELEASE);
    std::printf("PASS: %u production native-prompt assertions\n", checks);
}
