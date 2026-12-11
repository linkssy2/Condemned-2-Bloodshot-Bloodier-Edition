#include "xdk/hle.h"
#include "app/app.h"
#include "common/input.h"
#include "input_hooks.h"
#include "common/native_prompts.h"
#include "common/controller_prompt_art.h"
#include "common/settings_menu.h"
#include "native_gfx.h"
#include "tutorial_mask.h"
#include "menu_mouse_hooks.h"
#include "main_menu_availability.h"
#include "quit_hooks.h"
#include "view_hud_hooks.h"
#include "options_bridge.h"
#include "save_notice.h"
#include "forensic_input.h"
#include "tool_wheel.h"
#include "text_language.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

PPC_EXTERN_FUNC(__imp__sub_8221AE28);

namespace {
using condemned2::InputAction;
using condemned2::PromptState;
using ControllerButton = condemned2::ControllerPromptButton;
using condemned2::gfx::Value;
using condemned2::gfx::Movie;

thread_local std::vector<uint32_t> padded_pause_backdrops;

bool ControllerPrompts(const PromptState& state) {
    return state.device==condemned2::PromptDevice::Controller;
}
std::string ControllerKey(const PromptState& state, ControllerButton button) {
    const auto token=condemned2::ControllerPromptToken(state.family,button);
    return token?token:"";
}

// Gather original stage coordinates before this scope; restore them before
// mouse dispatch. The widened world keeps native UI in its centered16:9 area.
struct PresentationDraw {
    Movie& movie;
    double x=0,scale=100;
    bool changed=false;
    std::vector<std::string> parked_markers;
    static inline thread_local std::vector<uint32_t> active;
    explicit PresentationDraw(Movie& target):movie(target) {
        const double aspect=app::PresentationAspect(),base=16.0/9.0;
        if(!movie||!std::isfinite(aspect)||aspect<=base+0.00001||aspect>32.0/9.0+0.00001||
           std::find(active.begin(),active.end(),movie.Object())!=active.end()||active.size()>=16||
           !movie.LiveClip("_root"))return;
        double rotation;
        if(!movie.Number("_root._x",x)||!movie.Number("_root._xscale",scale)||
           !movie.Number("_root._rotation",rotation)||rotation!=0||scale<=0)return;
        const double ratio=base/aspect;
        if(!movie.Set("_root._xscale",Value::Number(scale*ratio)))return;
        if(!movie.Set("_root._x",Value::Number(640+(x-640)*ratio))) {
            movie.Set("_root._xscale",Value::Number(scale));return;
        }
        changed=true;active.push_back(movie.Object());
        // player_hud.gfx parks these two distance-counter placeholders beyond
        // its 1280-wide stage. Root compression otherwise exposes their "00"
        // frames. Hide only the authored parking positions for this draw;
        // gameplay-owned markers moved elsewhere retain native visibility.
        for(const char* root:{"_root.HUD_Container","_root.player.c_PlayerHUD.m_Root"})
            for(unsigned i=0;i<2;++i) {
                const std::string path=std::string(root)+".navMarker"+std::to_string(i);
                double mx,my;
                if(movie.LiveClip(path)&&movie.Visible(path)&&movie.Number(path+"._x",mx)&&movie.Number(path+"._y",my)&&
                   std::abs(mx-(i?1402.9:1403.75))<0.02&&std::abs(my-(i?217.25:290.05))<0.02&&
                   movie.Set(path+"._visible",Value::Bool(false)))parked_markers.push_back(path);
            }
    }
    ~PresentationDraw() {
        if(!changed)return;
        for(const auto& path:parked_markers)
            if(movie.LiveClip(path))movie.Set(path+"._visible",Value::Bool(true));
        movie.Set("_root._x",Value::Number(x));
        movie.Set("_root._xscale",Value::Number(scale));
        active.pop_back();
    }
};

std::string Key(const PromptState& state, InputAction action) {
    if(ControllerPrompts(state)) {
        switch(action) {
        case InputAction::Interact:return ControllerKey(state,ControllerButton::A);
        case InputAction::Flashlight:return ControllerKey(state,ControllerButton::B);
        case InputAction::Forensics:return ControllerKey(state,ControllerButton::X);
        case InputAction::CheckAmmo:return ControllerKey(state,ControllerButton::Y);
        case InputAction::Objectives:return ControllerKey(state,ControllerButton::Back);
        case InputAction::Sprint:return ControllerKey(state,ControllerButton::LeftShoulder);
        case InputAction::Throw:return ControllerKey(state,ControllerButton::RightShoulder);
        case InputAction::Hook:return ControllerKey(state,ControllerButton::LeftThumb);
        case InputAction::Kick:return ControllerKey(state,ControllerButton::RightThumb);
        case InputAction::PrimaryAttack:return ControllerKey(state,state.melee?ControllerButton::LeftTrigger:ControllerButton::RightTrigger);
        case InputAction::SecondaryAttack:return ControllerKey(state,state.melee?ControllerButton::RightTrigger:ControllerButton::LeftTrigger);
        case InputAction::Block:return ControllerKey(state,ControllerButton::BothTriggers);
        case InputAction::MoveForward:case InputAction::MoveBackward:case InputAction::MoveLeft:case InputAction::MoveRight:
        case InputAction::Walk:return ControllerKey(state,ControllerButton::StickLeft);
        case InputAction::LookUp:case InputAction::LookDown:case InputAction::LookLeft:case InputAction::LookRight:
            return ControllerKey(state,ControllerButton::StickRight);
        default:return {}; // Direction-only D-pad artwork is already correct for every family.
        }
    }
    const auto binding = state.preferences.bindings[size_t(action)];
    const uint32_t key = binding.primary ? binding.primary : binding.alternate;
    switch (key) {
    case 0: return "Unbound";
    case 1: return "LMB";
    case 2: return "RMB";
    case 4: return "MMB";
    case 5: return "Mouse4";
    case 6: return "Mouse5";
    default: return condemned2::InputKeyName(key);
    }
}
std::string TokenKey(const PromptState& state, const std::string& token) {
    if (token == "<Activate>") return Key(state, InputAction::Interact);
    if (token == "<Back>") return Key(state, InputAction::Flashlight);
    if (token == "<Start>") return ControllerPrompts(state)?ControllerKey(state,ControllerButton::Start):"F1";
    if (token == "<Status>") return Key(state, InputAction::CheckAmmo);
    if (token == "<Objectives>") return Key(state, InputAction::Objectives);
    if (token == "<Inventory>") return Key(state, InputAction::Forensics);
    if (token == "<Sprint>") return Key(state, InputAction::Sprint);
    if (token == "<Throw>") return Key(state, InputAction::Throw);
    if (token == "<LFire>") return Key(state, state.melee ? InputAction::PrimaryAttack : InputAction::SecondaryAttack);
    if (token == "<RFire>") return Key(state, state.melee ? InputAction::SecondaryAttack : InputAction::PrimaryAttack);
    if (token == "<Modifier>") return Key(state, InputAction::Hook);
    if (token == "<Kick>") return Key(state, InputAction::Kick);
    if (token == "<Taser>") return Key(state, InputAction::Stun);
    if (token == "<Drop>") return Key(state, InputAction::Drop);
    if (token == "<RLean>") return Key(state, InputAction::LeanRight);
    if (token == "<LLean>") return Key(state, InputAction::LeanLeft);
    if (token == "<Block>") return Key(state, InputAction::Block);
    if (token == "<Look>") return ControllerPrompts(state)?ControllerKey(state,ControllerButton::StickRight):"Mouse";
    if (token == "<Move>"&&ControllerPrompts(state))return ControllerKey(state,ControllerButton::StickLeft);
    if (token == "<Move>") return Key(state, InputAction::MoveForward) + Key(state, InputAction::MoveLeft) +
        Key(state, InputAction::MoveBackward) + Key(state, InputAction::MoveRight);
    return {};
}
bool MouseBinding(const std::string& key) {
    return key=="LMB"||key=="RMB"||key=="MMB"||key=="Mouse4"||key=="Mouse5";
}
bool InlineBinding(const PromptState& state,const std::string& token) {
    return (ControllerPrompts(state)||token!="<Move>")&&!TokenKey(state,token).empty();
}
constexpr char kQuietWalkingText[]="WALKING QUIET: To walk quietly, push slightly on the <Move>. If you can hear your footsteps so can the enemy.";
std::string KeyboardText(std::string source, const PromptState& state) {
    if(ControllerPrompts(state))return source;
    const bool quiet_walk=source==kQuietWalkingText;
    if(quiet_walk)source="WALKING QUIET: To walk quietly, hold <Move> while moving. If you can hear your footsteps so can the enemy.";
    const std::string block = "<Block> together to block";
    if (const auto p = source.find(block); p != std::string::npos) source.replace(p, block.size(), "<Block> to block");
    for (size_t p = 0; (p = source.find('<', p)) != std::string::npos;) {
        const auto end = source.find('>', p);
        if (end == std::string::npos) break;
        const auto key = TokenKey(state, source.substr(p, end + 1 - p));
        // Keep the native parser's icon-sized gap and line wrapping for this hint.
        if (InlineBinding(state,source.substr(p,end+1-p))||(quiet_walk&&source.substr(p,end+1-p)=="<Move>")) { p = end + 1; continue; }
        if (key.empty()) { p = end + 1; continue; }
        source.replace(p, end + 1 - p, "[" + key + "]"); p += key.size() + 2;
    }
    return source;
}
struct ParserCache { std::string source; std::vector<std::pair<unsigned, std::string>> tokens; };
bool TitlePromptVisible(Movie& movie) {
    std::string node="_root.c_Prompts.m_RootObject.start_m";
    double frame;
    if(!movie.LiveClip(node)||!movie.Number(node+"._currentframe",frame)||
       frame<1||frame>8||std::floor(frame)!=frame)return false;
    for(unsigned depth=0;depth<16;++depth) {
        double alpha;
        if(!movie.Visible(node)||!movie.Number(node+"._alpha",alpha)||alpha<=0)return false;
        if(node=="_root"||node=="_level0")return true;
        std::string parent;
        if(!movie.Text(node+"._parent",parent)||parent==node||
           (!parent.starts_with("_root")&&!parent.starts_with("_level0")))return false;
        node=std::move(parent);
    }
    return false;
}
struct Cache {
    std::unordered_map<std::string, ParserCache> parsers;
    std::unordered_map<std::string, bool> reported;
    unsigned reflows = 0;
};
thread_local std::unordered_map<uint32_t, Cache> movies;

bool VideoOwnsPromptFrame() {
    return condemned2::FullscreenVideoActive();
}

void MainMenuHeader(Movie& movie) {
    double frame, alpha, text_alpha, root_alpha;
    // Main timeline persists during attract video; native menu+880 tracks it.
    if (!movie.Number("_root.Menu_main_m._currentframe", frame) || frame != 129 ||
        !mem::IsCommitted(0x829361D8) || kernel::R8(0x829361D8) ||
        !movie.Visible("_root") || !movie.Visible("_root.Menu_main_m") ||
        !movie.Visible("_root.Menu_main_m.StartMenuText") ||
        !movie.Number("_root._alpha", root_alpha) || !movie.Number("_root.Menu_main_m._alpha", alpha) ||
        !movie.Number("_root.Menu_main_m.StartMenuText._alpha", text_alpha)) return;
    condemned2::QueueMainMenuHeader(float(std::clamp(alpha / 100.0, 0.0, 1.0) *
        std::clamp(text_alpha / 100.0, 0.0, 1.0) * std::clamp(root_alpha / 100.0, 0.0, 1.0)));
}

class Prompts {
    Movie& movie;
    Cache& cache;
    const PPCContext& context;
    std::vector<std::pair<std::string, std::string>> restore_text;
    std::vector<std::string> restore_glyphs;
    struct HiddenLabel { uint32_t character, multiplier, addend; };
    std::vector<HiddenLabel> restore_labels;
    uint32_t masked_clip=0, mask_character=0;
    std::string mask_path, art_path, replacement_stage;
    uint32_t original_art=0;
    std::array<uint32_t,2> original_alpha{};
    uint32_t pause_backdrop=0;
    std::array<uint32_t,6> backdrop_matrix{};
    struct PreparedBadge {
        float x,y,w,h,alpha;
        std::string key;
        condemned2::NativePromptKind kind;
        int press = -1;
        void Queue() const { condemned2::QueueNativePrompt(x,y,w,h,key,alpha,kind,press); }
    };
    static bool Readable(uint32_t p,uint32_t n) {
        return p&&p<=UINT32_MAX-n&&mem::IsCommitted(p)&&mem::IsCommitted(p+n-1);
    }
    static uint32_t Method(uint32_t p,uint32_t offset,uint32_t slot) {
        if(!Readable(p,offset+4))return 0;
        const uint32_t table=kernel::R32(p+offset);
        return Readable(table,slot+4)?kernel::R32(table+slot):0;
    }
    uint32_t RetainSprite(const std::string& path) {
        const uint32_t view=kernel::R32(movie.Object()+4);
        if(!Readable(view,40))return 0;
        const uint32_t root=kernel::R32(view+36),get_environment=Method(root,0,64);
        if(!get_environment)return 0;
        const uint32_t environment=uint32_t(movie.Native(get_environment,{root}));
        if(!Readable(environment,136))return 0;
        const uint32_t strings=kernel::R32(environment+132);
        const uint32_t scratch=((uint32_t(context.r[1])-0x4000)&~15u)+0x2000;
        if(!Readable(strings,536)||!Readable(scratch,0x120)||path.size()>=0x100)return 0;
        std::memcpy(kernel::HostPtr(scratch),path.c_str(),path.size()+1);
        const uint32_t node=uint32_t(movie.Native(0x822775E8,{strings+532,scratch}));
        if(!Readable(node,16)||kernel::R32(node)==UINT32_MAX)return 0;
        const uint32_t handle=scratch+0x100,value=scratch+0x110;
        kernel::W32(node,kernel::R32(node)+1);kernel::W32(handle,node);
        std::memset(kernel::HostPtr(value),0,16);
        uint32_t result=0;
        if(movie.Native(0x8225E9B0,{environment,handle,value,0,0,0,0})&&kernel::R8(value)==6) {
            const uint32_t candidate=uint32_t(movie.Native(0x8227B4F0,{value,environment}));
            if(Readable(candidate,425)&&Method(candidate,8,0)&&Method(candidate,8,4)&&
               movie.Native(0x82287AE0,{candidate+100})==candidate) {
                movie.Native(Method(candidate,8,0),{candidate});result=candidate;
            }
        }
        if(kernel::R8(value)>=4)movie.Native(0x8227BF48,{value});
        kernel::W32(node,kernel::R32(node)-1);
        if(!kernel::R32(node))movie.Native(0x82277360,{node});
        return result;
    }
    void ReleaseSprite(uint32_t sprite) {
        if(sprite)movie.Native(Method(sprite,8,4),{sprite});
    }
    bool ResponseDepth(const std::string& parent,Value& depth) {
        const uint32_t sprite=RetainSprite(parent);
        if(!sprite)return false;
        // Same display-list query and authored-depth conversion as this TU's
        // getNextHighestDepth (82251748), without public AS method dispatch.
        const int32_t highest=int32_t(movie.Native(0x8229F340,{sprite+152}));
        ReleaseSprite(sprite);
        const int64_t next=std::max<int64_t>(0,int64_t(highest)-16383);
        if(next>=1048576)return false;
        depth=Value::Number(double(next));return true;
    }
    bool PrepareResponseMask(const std::string& parent,bool forensic=false) {
        replacement_stage="prepare mask "+parent;
        mask_path=parent+(forensic?".__pc_forensic_mask":".__pc_response_mask");
        Value existing;bool attempted=false,ready=false;
        if(movie.LiveClip(mask_path)) {
            Value marker;
            ready=movie.LiveClip(mask_path)&&movie.Get(mask_path+".c2ResponseMask",marker)&&marker.type==2&&marker.number;
        } else {
            Value depth;
            const bool valid_depth=ResponseDepth(parent,depth);
            attempted=valid_depth;
            const auto name=forensic?"__pc_forensic_mask":"__pc_response_mask";
            if(valid_depth)movie.Invoke(parent+".createEmptyMovieClip",{Value::String(name),depth});
            bool created=valid_depth&&movie.LiveClip(mask_path);
            if(valid_depth&&!movie.LiveClip(mask_path)) {
                // Class-owned clips may not expose MovieClip's creation method.
                const uint32_t sprite=RetainSprite(parent);
                const uint32_t scratch=((uint32_t(context.r[1])-0x4000)&~15u)+0x2000;
                if(sprite)condemned2::tutorial::CreateMask(movie,scratch,sprite,name,depth.number);
                ReleaseSprite(sprite);
                created=movie.LiveClip(mask_path);
            }
            const bool usable=created&&movie.LiveClip(mask_path)&&
                movie.Set(mask_path+"._visible",Value::Bool(false));
            replacement_stage="mask create depth="+std::to_string(depth.number)+" created="+std::to_string(created)+" usable="+std::to_string(usable);
            if(usable) {
                auto polygon=[&](const std::vector<std::pair<double,double>>& points) {
                    replacement_stage="mask beginFill";
                    if(!movie.Invoke(mask_path+".beginFill",{Value::Number(0xFFFFFF),Value::Number(100)}))return false;
                    for(size_t i=0;i<points.size();++i) {
                        replacement_stage=i?"mask lineTo":"mask moveTo";
                        if(!movie.Invoke(mask_path+(i?".lineTo":".moveTo"),{Value::Number(points[i].first),Value::Number(points[i].second)}))return false;
                    }
                    replacement_stage="mask endFill";
                    return movie.Invoke(mask_path+".endFill",{});
                };
                // Include the forensic button's desaturated rim and filtered
                // texel footprint; the surrounding crow stays original artwork.
                const double x=forensic?9.5:257,y=forensic?-226.25:-230,r=forensic?21.5:55;
                ready=polygon({{-640,-720},{640,-720},{640,y-r},{-640,y-r}})&&
                    polygon({{-640,y+r},{640,y+r},{640,0},{-640,0}})&&
                    polygon({{-640,y-r},{x-r,y-r},{x-r,y+r},{-640,y+r}})&&
                    polygon({{x+r,y-r},{640,y-r},{640,y+r},{x+r,y+r}});
                for(int sx:{-1,1})for(int sy:{-1,1}) {
                    std::vector<std::pair<double,double>> points{{x+sx*r,y+sy*r}};
                    for(unsigned i=0;i<=16;++i) {
                        const double a=i*3.14159265358979323846/32;
                        points.emplace_back(x+sx*r*std::cos(a),y+sy*r*std::sin(a));
                    }
                    ready=ready&&polygon(points);
                }
                const uint32_t mask=ready?RetainSprite(mask_path):0;
                ready=mask&&kernel::R32(mask+416)!=0;
                ReleaseSprite(mask);
                if(!ready)replacement_stage="mask drawing context absent";
                ready=ready&&movie.Set(mask_path+".c2ResponseMask",Value::Bool(true));
            }
        }
        if(!ready) {
            // Invoke can create the clip before return-value conversion fails.
            if(attempted&&movie.LiveClip(mask_path))movie.Invoke(mask_path+".removeMovieClip",{});
            return false;
        }
        return true;
    }
    bool PrepareResponseArt(const std::string& tutorial,const std::string& parent,bool forensic=false) {
        replacement_stage="prepare art "+parent;
        art_path=parent+(forensic?".__pc_forensic_art":".__pc_response_art");Value existing,marker;
        if(movie.LiveClip(art_path))
            return movie.LiveClip(art_path)&&movie.Get(art_path+".c2ResponseArt",marker)&&marker.type==2&&marker.number;
        Value depth;
        replacement_stage="art next depth "+parent;
        if(!ResponseDepth(parent,depth))return false;
        // Validate the created clip itself; Invoke's MovieClip result is not a string.
        const bool created=movie.Invoke(tutorial+".duplicateMovieClip",{Value::String(forensic?"__pc_forensic_art":"__pc_response_art"),depth});
        replacement_stage="art duplicate="+std::to_string(created)+" depth="+std::to_string(depth.number);
        bool ready=created&&
            movie.LiveClip(art_path)&&movie.Set(art_path+"._visible",Value::Bool(false))&&
            movie.Invoke(art_path+".gotoAndStop",{Value::Number(forensic?185:36)});
        const uint32_t clone=ready?RetainSprite(art_path):0;
        replacement_stage+=" ready="+std::to_string(ready)+" clone="+std::to_string(clone);
        ready=ready&&clone;
        // Sprite125 has only Stop frame actions, no class/onLoad script. Its
        // private clone contributes shape104/119 alone; backing art/text stay native.
        for(unsigned depth:{5u,6u,11u,12u,13u,14u,15u,16u,17u,18u,19u,20u,21u,24u}) {
            if(!ready)break;
            const uint32_t child=uint32_t(movie.Native(0x82250A90,{clone,depth}));
            replacement_stage="art child depth="+std::to_string(depth)+" child="+std::to_string(child);
            if(!Readable(child,76)||!Method(child,0,20)){ready=false;break;}
            kernel::W32(child+68,0);kernel::W32(child+72,0);movie.Native(Method(child,0,20),{child,0});
        }
        ReleaseSprite(clone);
        ready=ready&&movie.Set(art_path+".c2ResponseArt",Value::Bool(true));
        if(!ready&&movie.LiveClip(art_path))movie.Invoke(art_path+".removeMovieClip",{});
        return ready;
    }
    bool MaskResponseButton(const std::string& tutorial,bool forensic=false) {
        struct Trace {
            std::string& detail;
            const char* stage="retain tutorial";
            ~Trace(){static thread_local unsigned count=0;if(diag::Enabled()&&count++<8)LOGR("tutorial replacement: %s detail=%s",stage,detail.c_str());}
        } trace{replacement_stage};
        const uint32_t native_tutorial=RetainSprite(tutorial);
        if(!native_tutorial)return false;
        trace.stage="native mask guard";
        // Do not defeat an existing native clip mask or a reentrant scope.
        if(kernel::R32(native_tutorial+420)||kernel::R16(native_tutorial+36)||(kernel::R8(native_tutorial+424)&64)) {
            ReleaseSprite(native_tutorial);return false;
        }
        const uint32_t original=uint32_t(movie.Native(0x82250A90,{native_tutorial,8}));
        trace.stage="original artwork guard";
        if(!Readable(original,76)||!Method(original,8,0)||!Method(original,8,4)||!Method(original,0,20)||
           kernel::R32(original+68)!=0x3F800000||kernel::R32(original+72)!=0) {
            ReleaseSprite(native_tutorial);return false;
        }
        if(forensic) {
            // ForensicIntro frame185: exact shape119 at depth8, placed with an
            // identity matrix. Reject any other art before creating or hiding it.
            if(!Readable(original,100)||kernel::R32(original)!=0x8200FF08||kernel::R32(original+20)!=119) {
                ReleaseSprite(native_tutorial);return false;
            }
            for(unsigned i=0;i<6;++i)if(kernel::R32(original+76+i*4)!=((i==0||i==4)?0x3F800000:0)) {
                ReleaseSprite(native_tutorial);return false;
            }
        }
        movie.Native(Method(original,8,0),{original});ReleaseSprite(native_tutorial);
        std::string parent;
        trace.stage="parent or helper creation";
        if(!movie.Text(tutorial+"._parent",parent)||
           (!parent.starts_with("_root")&&!parent.starts_with("_level0"))||!movie.LiveClip(parent)||
           !PrepareResponseArt(tutorial,parent,forensic)||!PrepareResponseMask(parent,forensic)) {
            ReleaseSprite(original);return false;
        }
        bool transformed=true;
        trace.stage="helper transform or mask guard";
        for(const char* field:{"._x","._y","._xscale","._yscale","._rotation","._alpha"}) {
            double value;
            transformed=transformed&&movie.Number(tutorial+field,value)&&movie.Set(art_path+field,Value::Number(value))&&
                movie.Set(mask_path+field,Value::Number(value));
        }
        const uint32_t target=transformed?RetainSprite(art_path):0,mask=transformed?RetainSprite(mask_path):0;
        const uint32_t copy=target?uint32_t(movie.Native(0x82250A90,{target,8})):0;
        if(!target||!mask||!Readable(copy,76)||!Method(copy,0,20)||
           (forensic&&(kernel::R32(copy)!=0x8200FF08||kernel::R32(copy+20)!=119))||
           kernel::R32(target+420)||kernel::R16(target+36)||(kernel::R8(target+424)&64)||
           kernel::R32(mask+420)||kernel::R16(mask+36)||(kernel::R8(mask+424)&64)) {
            ReleaseSprite(mask);ReleaseSprite(target);ReleaseSprite(original);return false;
        }
        for(unsigned i=0;i<8;++i)kernel::W32(copy+44+i*4,kernel::R32(original+44+i*4));
        movie.Native(Method(copy,0,20),{copy,0});
        masked_clip=target;mask_character=mask;original_art=original;
        original_alpha={kernel::R32(original+68),kernel::R32(original+72)};
        // Exact native setter owns mask retention and role flags.
        movie.Native(0x822513C0,{target,mask});
        trace.stage="native mask application";
        if(kernel::R32(target+420)!=mask||!movie.Set(mask_path+"._visible",Value::Bool(true))||
           !movie.Set(art_path+"._visible",Value::Bool(true)))return false;
        kernel::W32(original+68,0);kernel::W32(original+72,0);movie.Native(Method(original,0,20),{original,0});
        trace.stage="applied";
        return true;
    }

public:
    Prompts(Movie& m, Cache& c, const PPCContext& ctx) : movie(m), cache(c), context(ctx) {}
    ~Prompts() {
        if(pause_backdrop) {
            for(unsigned i=0;i<6;++i)kernel::W32(pause_backdrop+76+i*4,backdrop_matrix[i]);
            std::erase(padded_pause_backdrops,pause_backdrop);
            ReleaseSprite(pause_backdrop);
        }
        if(masked_clip) {
            if(kernel::R32(masked_clip+420)==mask_character)movie.Native(0x822513C0,{masked_clip,0});
            if(movie.LiveClip(mask_path))movie.Set(mask_path+"._visible",Value::Bool(false));
            if(movie.LiveClip(art_path))movie.Set(art_path+"._visible",Value::Bool(false));
            if(original_art) {
                kernel::W32(original_art+68,original_alpha[0]);kernel::W32(original_art+72,original_alpha[1]);
                movie.Native(Method(original_art,0,20),{original_art,0});ReleaseSprite(original_art);
            }
            ReleaseSprite(mask_character);ReleaseSprite(masked_clip);
        }
        for (auto it = restore_text.rbegin(); it != restore_text.rend(); ++it)
            movie.Invoke(it->first + ".SetText", {Value::String(it->second)});
        for(auto it=restore_labels.rbegin();it!=restore_labels.rend();++it) {
            kernel::W32(it->character+68,it->multiplier);kernel::W32(it->character+72,it->addend);
            movie.Native(Method(it->character,0,20),{it->character,0});ReleaseSprite(it->character);
        }
        for(auto it=restore_glyphs.rbegin();it!=restore_glyphs.rend();++it)
            if(movie.LiveClip(*it))movie.Set(*it+"._visible",Value::Bool(true));
    }
    // Convert the actual native glyph through its complete MovieClip ancestry.
    // Only the keycap is host-drawn; native action labels and timers stay intact.
    bool Badge(const std::string& group, const std::string& key, double x, double y, double w, double h, bool hide_glyph = false,
               condemned2::NativePromptKind kind = condemned2::NativePromptKind::Keycap, const std::string& second_key = {},
               const std::array<double,6>* local=nullptr,float local_alpha=1,std::vector<PreparedBadge>* prepared=nullptr,int press=-1) {
        if(key.empty()||(hide_glyph&&!movie.LiveClip(group)))return false;
        std::array<std::pair<double, double>, 4> points{{{x,y},{x+w,y},{x,y+h},{x+w,y+h}}};
        if(local)for(auto& [px,py]:points) {
            const double xx=px,yy=py;
            px=(*local)[0]*xx+(*local)[1]*yy+(*local)[2];
            py=(*local)[3]*xx+(*local)[4]*yy+(*local)[5];
        }
        std::string node = group;
        double opacity = local_alpha;
        bool stage = false;
        for (unsigned depth = 0; depth < 16; ++depth) {
            if (!movie.Visible(node)) return false;
            double tx, ty, sx, sy, rotation, alpha;
            if (!movie.Number(node + "._x", tx) || !movie.Number(node + "._y", ty) ||
                !movie.Number(node + "._xscale", sx) || !movie.Number(node + "._yscale", sy) ||
                !movie.Number(node + "._rotation", rotation) || !movie.Number(node + "._alpha", alpha)) return false;
            opacity *= std::clamp(alpha / 100.0, 0.0, 1.0);
            if (opacity <= 0) return false;
            const double angle = rotation * 3.14159265358979323846 / 180;
            const double c = std::cos(angle), n = std::sin(angle);
            for (auto& [px, py] : points) {
                const double xx = px * sx / 100, yy = py * sy / 100;
                px = tx + c * xx - n * yy; py = ty + n * xx + c * yy;
            }
            if (node == "_root" || node == "_level0") { stage = true; break; }
            std::string parent;
            if (!movie.Text(node + "._parent", parent) || parent == node ||
                (!parent.starts_with("_level") && !parent.starts_with("_root"))) return false;
            node = std::move(parent);
        }
        if (!stage) return false;
        double left = points[0].first, right = left, top = points[0].second, bottom = top;
        for (const auto& [px, py] : points) {
            left = std::min(left, px); right = std::max(right, px);
            top = std::min(top, py); bottom = std::max(bottom, py);
        }
        if (!std::isfinite(left + top + right + bottom) || right <= left || bottom <= top ||
            right <= 0 || bottom <= 0 || left >= 1280 || top >= 720 || right - left > 1024 || bottom - top > 720) return false;
        if(kind==condemned2::NativePromptKind::ResponseKeycap&&!MaskResponseButton(group))return false;
        if(hide_glyph) {
            // A fading keycap cannot cover a simultaneously fading native glyph.
            // Hide only this pure icon for Display, preserving all native state.
            if(!movie.Set(group+"._visible",Value::Bool(false)))return false;
            restore_glyphs.push_back(group);
        }
        const auto queue=[&](float x,float y,float w,float h,const std::string& bound) {
            const auto draw_kind=condemned2::IsControllerPromptToken(bound)?condemned2::NativePromptKind::ControllerButton:kind;
            PreparedBadge badge{x,y,w,h,float(opacity),bound,draw_kind,press};
            if(prepared)prepared->push_back(std::move(badge));else badge.Queue();
        };
        if(second_key.empty())
            queue(float(left), float(top), float(right-left), float(bottom-top), key);
        else {
            // Both keys replace one native D-pad; publish neither unless its
            // complete transform and draw-scoped glyph hide succeeded.
            const float width=float((right-left)*0.45),gap=float((right-left)*0.1);
            queue(float(left),float(top),width,float(bottom-top),key);
            queue(float(left)+width+gap,float(top),width,float(bottom-top),second_key);
        }
        if (diag::Enabled() && !prepared && cache.reported.size() < 32 && !cache.reported[group]) {
            cache.reported[group] = true;
            LOGR("native prompt: movie=%08X glyph=%s key=%s stage=(%.1f,%.1f,%.1f,%.1f) alpha=%.2f",
                movie.Object(), group.c_str(), key.c_str(), left, top, right-left, bottom-top, opacity);
        }
        return true;
    }
    uint32_t RetainChild(const std::string& group,uint32_t depth) {
        const uint32_t parent=RetainSprite(group);
        if(!parent)return 0;
        const uint32_t label=uint32_t(movie.Native(0x82250A90,{parent,depth}));
        if(!Readable(label,76)||!Method(label,8,0)||!Method(label,8,4)||!Method(label,0,20)) {
            ReleaseSprite(parent);return 0;
        }
        movie.Native(Method(label,8,0),{label});ReleaseSprite(parent);
        return label;
    }
    void PauseBackdrop() {
        const std::string menus="_root.player.c_PlayerMenus.Menus_m",parent=menus+".Menu_Pause_m";
        double frame;
        if(!movie.LiveClip(menus)||!movie.Visible(menus)||
           !movie.Number(menus+"._currentframe",frame)||frame!=2||
           !movie.LiveClip(parent)||!movie.Visible(parent))return;
        const uint32_t backdrop=RetainChild(parent,4);
        if(!backdrop)return;
        if(!Readable(backdrop,100)||kernel::R32(backdrop)!=0x8200FF08||kernel::R32(backdrop+20)!=170||kernel::R16(backdrop+36)||
           std::find(padded_pause_backdrops.begin(),padded_pause_backdrops.end(),backdrop)!=padded_pause_backdrops.end()) {
            ReleaseSprite(backdrop);return;
        }
        std::array<float,6> matrix;
        for(unsigned i=0;i<6;++i) {
            backdrop_matrix[i]=kernel::R32(backdrop+76+i*4);
            matrix[i]=std::bit_cast<float>(backdrop_matrix[i]);
            if(!std::isfinite(matrix[i])){ReleaseSprite(backdrop);return;}
        }
        // Shape170's painted art spans y2..720; its declared y769 includes
        // opaque white texture padding. Map the art to -2..722. Native display
        // composes +76 each draw, so no AS setter/cache mutation is needed.
        constexpr float sx=1284.0f/1279.0f,sy=724.0f/718.0f,dx=-40.0f,dy=-40.0f-40.0f*sy;
        const std::array<float,6> padded={matrix[0]*sx,matrix[1]*sy,matrix[2]+matrix[0]*dx+matrix[1]*dy,
            matrix[3]*sx,matrix[4]*sy,matrix[5]+matrix[3]*dx+matrix[4]*dy};
        if(!std::all_of(padded.begin(),padded.end(),[](float value){return std::isfinite(value);})) {
            ReleaseSprite(backdrop);return;
        }
        pause_backdrop=backdrop;padded_pause_backdrops.push_back(backdrop);
        for(unsigned i=0;i<6;++i)kernel::W32(backdrop+76+i*4,std::bit_cast<uint32_t>(padded[i]));
    }
    void HideChild(uint32_t label) {
        restore_labels.push_back({label,kernel::R32(label+68),kernel::R32(label+72)});
        kernel::W32(label+68,0);kernel::W32(label+72,0);movie.Native(Method(label,0,20),{label,0});
    }
    void ChainBadge(const std::string& group,const std::string& key,bool left) {
        const std::string trigger=group+(left?".ltrigger":".rtrigger");
        if(!movie.LiveClip(trigger)||!movie.Visible(trigger))return;
        // Authored sprites529/536: bloodSplat is depth1, animated trigger is
        // depth3, and the separate LT/RT lettering bitmap is depth7.
        const uint32_t label=RetainChild(group,7);
        if(!label)return;
        const bool mouse=MouseBinding(key);
        double frame=0;
        // Shipped sprites527/534 swap to pressed artwork at frames6/7 respectively.
        const int press=movie.Number(trigger+"._currentframe",frame)&&std::isfinite(frame)&&
            frame>=1&&frame<=11&&std::floor(frame)==frame ? int(frame>=(left?6:7)) : -1;
        // Center on the shipped trigger's nontransparent pixels, not its
        // offset lettering. The trigger's ancestry supplies native fades.
        const double width=mouse?52:56,height=mouse?70:56,cx=left?66:55;
        if(!Badge(trigger,key,cx-width/2,65-height/2,width,height,true,mouse?
                  condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap,{},nullptr,1,nullptr,press)) {
            ReleaseSprite(label);return;
        }
        HideChild(label);
    }
    void Menus(const std::string& root,const PromptState& state) {
        if (!movie.Visible(root + ".m_RootObject")) return;
        struct Slot { const char* name; const char* key; unsigned sprite; };
        static constexpr Slot slots[] = {
            {"down_prompt", "Enter", 43}, {"down_right_prompt", "Enter", 34}, {"down_prompt_mid", "Enter", 34},
            {"right_prompt", "Esc", 56}, {"up_prompt_mid", "1", 39}, {"up_prompt_left", "1", 47},
            {"left_prompt_left", "2", 52}, {"start_m", "F1", 61},
            {"dialog.down_mid_prompt", "Enter", 34}, {"dialog.down_prompt", "Enter", 43},
            {"dialog.right_prompt", "Esc", 56}, {"dialog.upper_prompt", "Enter", 34}, {"dialog.lower_prompt", "Esc", 56},
            {"dialog.right_mid_prompt", "Esc", 56}, {"as_dialog.down_mid_prompt", "Enter", 34},
            {"as_dialog.down_prompt", "Enter", 43}, {"as_dialog.right_prompt", "Esc", 56},
            {"as_dialog.upper_prompt", "Enter", 34}, {"as_dialog.lower_prompt", "Esc", 56}, {"as_dialog.right_mid_prompt", "Esc", 56}
        };
        // Native placement plus nonzero texture-alpha bounds; the 64px ABXY
        // quads have transparent padding. Start is a separate 32px glyph.
        for (const auto& slot : slots) {
            const std::string group=root+".m_RootObject."+slot.name;
            // These slots remain visible after their authored "off" frame
            // removes the icon AND caption. Parent visibility alone is stale.
            const unsigned last_frame=slot.sprite==61?8:
                (slot.sprite==34||slot.sprite==43||slot.sprite==56)?16:1;
            double frame;
            if(!movie.Number(group+"._currentframe",frame)||frame<1||frame>last_frame||std::floor(frame)!=frame)continue;
            double x = 0, y = 0, size = 35;
            switch (slot.sprite) {
            case 34: x = -47.45 + 13; y = 3.5 + 13; break;
            case 39: x = -79.75 + 14; y = 2.25 + 14; size = 34; break;
            case 43: x = 209.55 + 13; y = 3.5 + 13; break;
            case 47: x = 238.25 + 14; y = 2.25 + 14; size = 34; break;
            case 52: x = -169.5 + 13; y = -23.25 + 13; size = 36; break;
            case 56: x = -107.75 + 14; y = 8.25 + 13; break;
            case 61:
                if(ControllerPrompts(state)) {
                    const uint32_t glyph=RetainChild(group,1);
                    if(glyph) {
                        if(Badge(group,ControllerKey(state,ControllerButton::Start),241.3,3,48,32))HideChild(glyph);
                        else ReleaseSprite(glyph);
                    }
                } else Badge(group,"Press Any Key to continue",110,2,400,32,true,condemned2::NativePromptKind::TitleText);
                continue;
            }
            if(ControllerPrompts(state)) {
                const auto button=slot.sprite==56?ControllerButton::B:slot.sprite==52?ControllerButton::X:
                    (slot.sprite==39||slot.sprite==47)?ControllerButton::Y:ControllerButton::A;
                // The native disc and its round backing are separate children.
                // Transparent replacement art must hide both, never the caption.
                const uint32_t glyph=RetainChild(group,1),backing=RetainChild(group,2);
                if(glyph&&backing&&Badge(group,ControllerKey(state,button),x,y,size,size)) {
                    HideChild(glyph);HideChild(backing);
                } else {ReleaseSprite(glyph);ReleaseSprite(backing);}
            } else Badge(group, slot.key, x, y, size, size);
        }
    }
    void Inline(const std::string& parser, const PromptState& input_state, bool menu_owned=false) {
        Value owner;
        if (!movie.Get(parser, owner) || owner.type != 4) return;
        std::string text;
        if (!movie.Text(parser + ".currText", text) || text.empty()) return;
        auto state = input_state;
        // Firearm lessons describe gun controls even if the popup interrupted
        // the weapon-state refresh while fists/a tool were still active.
        // Original ShowTutorialText stores the authored UIElement here;
        // HideTutorialText clears visibility but may retain the previous label.
        Value tutorial_visible, lesson;
        if (parser == "_root.player.c_PlayerHUD.tutorialTextParse" &&
            movie.Get("_root.player.c_PlayerHUD.TutorialTextVisible", tutorial_visible) &&
            tutorial_visible.type == 2 && tutorial_visible.number != 0 &&
            movie.Get("_root.player.c_PlayerHUD.TutorialTextHolder", lesson) && lesson.type == 4 &&
            (lesson.text == "AimMode" || lesson.text == "Firearm")) state.melee = false;
        const bool quiet_walk=!ControllerPrompts(state)&&text==kQuietWalkingText;
        auto& parsed = cache.parsers[parser];
        if (parsed.source != text) {
            std::vector<std::pair<unsigned, std::string>> tokens;
            double count;
            if (!movie.Number(parser + ".words.length", count) || count < 0 || count > 256) return;
            for (unsigned i = 0; i < unsigned(count); ++i) {
                std::string word;
                if (!movie.Text(parser + ".words." + std::to_string(i), word)) return;
                const size_t start = word.find('<'), end = word.find('>', start);
                if (start != std::string::npos && end != std::string::npos)
                    tokens.emplace_back(i, word.substr(start, end + 1 - start));
            }
            parsed.source = text; parsed.tokens = std::move(tokens);
        }
        // Let the original parser lay out full key names with its own fonts,
        // line widths and shadows. Closed tutorials have removed icon clips.
        Value icons;
        if (!movie.Get(parser + ".icons", icons) || icons.type != 4) return;
        bool visible = false;
        for (const auto& [index, token] : parsed.tokens) {
            if (TokenKey(state, token).empty()) continue;
            const std::string path = parser + ".icons." + std::to_string(index);
            // ClearText retains icons[] handles after removing their characters.
            if (movie.LiveClip(path) && movie.Visible(path)) {
                if(menu_owned) {
                    if(movie.Set(path+"._visible",Value::Bool(false)))restore_glyphs.push_back(path);
                } else { visible = true; break; }
            }
        }
        if (!visible) return;
        const std::string translated = KeyboardText(text, state);
        if(translated!=text) {
            if(!movie.Invoke(parser + ".SetText", {Value::String(translated)}))return;
            restore_text.emplace_back(parser, text);
            if (diag::Enabled() && cache.reflows++ < 3) LOGR("native prompt: movie=%08X inline=%s text=%s", movie.Object(), parser.c_str(), translated.c_str());
        }
        // Re-read after native reflow: another binding can change word indices.
        if(std::none_of(parsed.tokens.begin(),parsed.tokens.end(),[&](const auto& token){return InlineBinding(state,token.second)||(quiet_walk&&token.second=="<Move>");} ))return;
        double count;
        if(!movie.Number(parser+".words.length",count)||count<0||count>256||std::floor(count)!=count)return;
        for(unsigned i=0;i<unsigned(count);++i) {
            std::string word;
            if(!movie.Text(parser+".words."+std::to_string(i),word))continue;
            const size_t begin=word.find('<'),end=word.find('>',begin);
            if(begin==std::string::npos||end==std::string::npos)continue;
            const auto token=word.substr(begin,end+1-begin);
            const bool walk_icon=quiet_walk&&token=="<Move>";
            const auto key=walk_icon?Key(state,InputAction::Walk):TokenKey(state,token);
            if((!InlineBinding(state,token)&&!walk_icon)||key.empty())continue;
            const std::string icon=parser+".icons."+std::to_string(i);
            double height,width=64;
            // IconTextParse places each native glyph at textY-height/3.
            // Reuse its reserved gap and replace the pure icon, never the text.
            if(!movie.LiveClip(icon)||!movie.Number(icon+"._height",height)||height<=0||height>720)continue;
            if(token!="<Objectives>"&&token!="<Back>"&&
               (!movie.Number(icon+"._width",width)||width<=6||width>1280))continue;
            const auto kind=ControllerPrompts(state)?condemned2::NativePromptKind::ControllerButton:
                token=="<Look>"?condemned2::NativePromptKind::MouseMove:
                MouseBinding(key)?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap;
            // Leave breathing room inside the native text gap; mouse art already has its own inset.
            const double inset=kind==condemned2::NativePromptKind::InlineKeycap?std::min(6.,width/8.):0;
            const double cap_height=kind==condemned2::NativePromptKind::InlineKeycap?std::min(28.,width-2*inset):28;
            if(cap_height<18)continue;
            Badge(icon,key,inset,height/3.+(28-cap_height)/2,width-2*inset,cap_height,true,kind);
        }
    }
    void Gameplay(const PromptState& state) {
        const std::string hud = "_root.player.c_PlayerHUD";
        Value player;double hud_state=0;
        const bool native_hud_state=movie.Get("_root.player",player)&&player.type==4&&
            movie.Number("_root.player.current_Hudstate",hud_state);
        const bool settings=condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen();
        const std::string menu_overlay=hud+".m_Root.menu_overlay";
        const bool menu_owned=settings||(native_hud_state&&(hud_state==1||hud_state==6))||
            (movie.LiveClip(menu_overlay)&&movie.Visible(menu_overlay));
        // These aliases belong to independent native movies, which can remain
        // visible while the ordinary weapon HUD is faded out during dialogue.
        const std::string response=hud+".m_SyncRoot.optionalAction_m.a_icon";
        if(!menu_owned)Badge(response,Key(state,InputAction::Interact),-35.15,27.6,35,35,true);
        else if(movie.LiveClip(response)&&movie.Visible(response)&&movie.Set(response+"._visible",Value::Bool(false)))
            restore_glyphs.push_back(response);
        Inline(hud+".tutorialTextParse",state,menu_owned);
        Inline(hud+".MissionNoteTextParse",state,menu_owned);
        if (!movie.Visible(hud + ".m_Root")) return;
        std::string action;
        movie.Text(hud + ".activateObjectClipState", action);
        const bool antenna=action=="ReleaseAntenna";
        if(antenna) {
            const std::string arrows=hud+".m_Root.LTriggerPrompt.radioTVarrow";
            std::string canonical;Value stick;
            // Authored sprite593: depth1 is the red arrows; depth2 is the
            // unnamed right-stick sprite239. Replace only that pure glyph.
            if(movie.LiveClip(arrows)&&movie.Text(arrows,canonical)&&
               (canonical.starts_with("_root.")||canonical.starts_with("_level0."))&&
               movie.Invoke(arrows+".getInstanceAtDepth",{Value::Number(2-16384)},&stick)&&
               stick.type==4&&stick.text.starts_with(canonical+'.'))
                Badge(stick.text,ControllerPrompts(state)?ControllerKey(state,ControllerButton::StickRight):"Mouse",-2,0,64,64,true,condemned2::NativePromptKind::MouseMove);
        }
        // Exact authored bitmap-alpha bounds; action text and response timer
        // stay in the native movie while keycaps cover only the button glyphs.
        // The antenna Release caption is a sibling of this pure trigger glyph.
        const auto right_fire=TokenKey(state,"<RFire>");
        const bool mouse_release=antenna&&MouseBinding(right_fire);
        Badge(hud + ".m_Root.RTriggerPrompt.RTrigger",right_fire,ControllerPrompts(state)?5.5:mouse_release?5.5:12,15,ControllerPrompts(state)?28:mouse_release?28:15,35,antenna||ControllerPrompts(state),
              mouse_release?condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::Keycap);
        Badge(hud + ".m_Root.magnet_Select.a_icon", Key(state, InputAction::Interact), -36.15, 27.6, 35, 35,true);
        if(!menu_owned) {
            const std::string movement=hud+".m_Root.magnet_Move";
            if(const uint32_t glyph=RetainChild(movement,14)) {
                const auto key=ControllerPrompts(state)?ControllerKey(state,ControllerButton::StickLeft):
                    Key(state,InputAction::MoveForward)+"/"+Key(state,InputAction::MoveLeft)+"/"+
                    Key(state,InputAction::MoveBackward)+"/"+Key(state,InputAction::MoveRight);
                if(Readable(glyph,100)&&kernel::R32(glyph)==0x8200FF08&&kernel::R32(glyph+20)==601&&
                   Badge(movement,key,227.55,-17.1,64,64,false,condemned2::NativePromptKind::InlineKeycap))HideChild(glyph);
                else ReleaseSprite(glyph);
            }
        }
        // The weapon glyph can remain alive beneath pause. Fresh native HUD
        // state covers the transition before backend gameplay ownership updates;
        // ownership in turn keeps closing menus covered until gameplay resumes.
        // player_all is an AS owner, not a MovieClip. HUDSTATE_PLAYING is9.
        const std::string pickup=hud+".m_Root.weapon_stats_m.a_icon";
        if(state.gameplay&&!settings&&native_hud_state&&hud_state==9)
            Badge(pickup, Key(state, InputAction::Interact), -36.15, 27.6, 35, 35, true);
        // Pause ownership changes before the native pickup finishes fading.
        // Keep its A hidden for this draw even when no PC keycap is eligible.
        else if(movie.LiveClip(pickup)&&movie.Visible(pickup)&&movie.Set(pickup+"._visible",Value::Bool(false)))
            restore_glyphs.push_back(pickup);
        // StartMenu/EndMenu own this overlay; camera input can also be disabled
        // during a required finisher, so gameplay ownership is not a menu test.
        if(menu_owned) {
            for(const char* side:{".chain_L",".chain_R"}) {
                const std::string group=hud+".m_Root"+side;
                if(movie.LiveClip(group)&&movie.Visible(group)&&movie.Set(group+"._visible",Value::Bool(false)))
                    restore_glyphs.push_back(group);
            }
        } else {
            // Activate-object Block state is independent of the chain's
            // current left/right step and must not override its attack binding.
            ChainBadge(hud + ".m_Root.chain_L", TokenKey(state, "<LFire>"),true);
            ChainBadge(hud + ".m_Root.chain_R", TokenKey(state, "<RFire>"),false);
        }
        Inline(hud+".iconParse",state,menu_owned);
    }
    void ForensicActions(const PromptState& state,bool examine,bool dismiss,bool submit=false,bool exit=false) {
        if(condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen())return;
        const auto aim=ControllerPrompts(state)?ControllerKey(state,ControllerButton::LeftTrigger):Key(state,InputAction::SecondaryAttack),
            use=ControllerPrompts(state)?ControllerKey(state,ControllerButton::B):Key(state,InputAction::Interact);
        const auto kind=[](const std::string& key) {return MouseBinding(key)?
            condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap;};
        // Evidence sprite141 owns both the LT lettering and animated trigger;
        // Examine is a sibling caption. Replace the whole controller symbol.
        if(examine)Badge("_root.player.c_PlayerEvidence.LTriggerPrompt.LTrigger",aim,
                         MouseBinding(aim)?36:29,30,MouseBinding(aim)?56:70,70,true,kind(aim));
        // HUD sprite590 is the pure B symbol/backing. The forensic hint text
        // and Dismiss caption belong to its parent and keep their native fade.
        if(dismiss)Badge("_root.player.c_PlayerHUD.m_Root.m_forensicHintbox.b_prompt",use,
                         -93.75,21.25,35,35,true,kind(use));
        // Evidence sprite57 keeps Submit text separate from y_icon and its
        // round gradient backing at depth3. Native Y uses CheckAmmo's binding.
        if(submit) {
            const std::string parent="_root.player.c_PlayerEvidence.Notepad_m.f_DetailBackground.ActivateY_m";
            const auto glyph=parent+".y_icon",bound=Key(state,InputAction::CheckAmmo);
            if(movie.LiveClip(glyph)&&movie.Visible(glyph)) {
                if(const uint32_t backing=RetainChild(parent,3)) {
                    if(Badge(glyph,bound,-4.15,-0.15,35,35,true,kind(bound)))HideChild(backing);
                    else ReleaseSprite(backing);
                }
            }
        }
        // Evidence sprite147 names its pure RT bitmap 'LTrigger'. The Exit
        // caption is a sibling; native RT uses the PrimaryAttack binding.
        if(exit&&movie.LiveClip("_root.player.c_PlayerEvidence.RTriggerPrompt")) {
            const auto bound=ControllerPrompts(state)?ControllerKey(state,ControllerButton::RightTrigger):Key(state,InputAction::PrimaryAttack);
            Badge("_root.player.c_PlayerEvidence.RTriggerPrompt.LTrigger",bound,
                  MouseBinding(bound)?10:6.5,14.5,MouseBinding(bound)?28:35,35,true,kind(bound));
        }
    }
    void QuestionList(const PromptState& state,const std::string& list,bool decision) {
        if(!movie.LiveClip(list))return;
        const auto key=[&](InputAction action) {
            if(ControllerPrompts(state))return Key(state,action);
            const auto bound=condemned2::KeyboardBindingKey(state.preferences,action);
            return bound?condemned2::InputKeyName(bound):std::string("Unbound");
        };
        // Evidence and SCU dialogue own separate copies of the same captions.
        // Their A backings and D-pad bitmap centers differ in the native art.
        const auto select=list+".EVD_Select.a_icon";
        if(movie.LiveClip(select)&&movie.Visible(select)) {
            if(const uint32_t backing=RetainChild(list+".EVD_Select",decision?13:12)) {
                if(Badge(select,key(InputAction::Interact),-49.5,14.5,35,35,true))HideChild(backing);
                else ReleaseSprite(backing);
            }
        }
        if(ControllerPrompts(state)) {
            if(movie.LiveClip(list+".EVD_Scroll"))
                Badge(list+".EVD_Scroll.EVDLIST_Input_selector",ControllerKey(state,ControllerButton::DpadVertical),decision?-11.1:-14.15,decision?-0.1:0.85,35,35,true);
            if(!decision&&movie.LiveClip(list+".EVD_Step"))
                Badge(list+".EVD_Step.EVDLIST_Input_selector",ControllerKey(state,ControllerButton::DpadHorizontal),-14.15,0.85,35,35,true);
            return;
        }
        if(movie.LiveClip(list+".EVD_Scroll"))
            Badge(list+".EVD_Scroll.EVDLIST_Input_selector",key(InputAction::MoveForward),decision?-23.6:-26.65,decision?3.4:4.35,60,28,true,
                  condemned2::NativePromptKind::InlineKeycap,key(InputAction::MoveBackward));
        if(!decision&&movie.LiveClip(list+".EVD_Step"))
            Badge(list+".EVD_Step.EVDLIST_Input_selector",key(InputAction::MoveLeft),-26.65,4.35,60,28,true,
                  condemned2::NativePromptKind::InlineKeycap,key(InputAction::MoveRight));
    }
    void Forensics(const PromptState& state,bool visible) {
        if(!visible||condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen())return;
        if(movie.LiveClip("_root.player.c_PlayerEvidence.EvidenceList_m"))
            QuestionList(state,"_root.player.c_PlayerEvidence.EvidenceList_m.EVDLIST_List_mc",false);
    }
    void Decisions(const PromptState& state) {
        if(condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen()||!condemned2::DecisionPromptsVisible(movie))return;
        if(movie.LiveClip("_root.player.c_PlayerDecision.DecisionList_m"))
            QuestionList(state,"_root.player.c_PlayerDecision.DecisionList_m.DECLIST_List_mc",true);
    }
    void Challenge(const PromptState& state) {
        if(condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen()||
           !condemned2::ChallengePromptsVisible(movie))return;
        for(const bool accept:{true,false}) {
            const std::string group=std::string("_root.player.c_PlayerChallenge.")+(accept?"accept":"back");
            double frame;
            if(!movie.LiveClip(group)||!movie.Number(group+"._currentframe",frame)||(frame!=1&&frame!=10))continue;
            if(const uint32_t glyph=RetainChild(group,1)) {
                const auto key=ControllerPrompts(state)?ControllerKey(state,accept?ControllerButton::A:ControllerButton::B):
                    accept?"Enter":"Backspace";
                if(Badge(group,key,13,13,35,35))HideChild(glyph);else ReleaseSprite(glyph);
            }
        }
    }
    void Camera(const PromptState& state) {
        if(condemned2::SettingsMenuDrawReady()||condemned2::PcSettingsOpen()||!condemned2::CameraPromptsVisible(movie))return;
        const std::string camera="_root.player.c_PlayerCameraHUD";
        // The three glyphs share unnamed sprite88 at depth21; all captions
        // and the moving focus marker are separate native siblings.
        const uint32_t glyphs=RetainChild(camera,21);
        if(!glyphs)return;
        const auto sprite=[&](uint32_t p) {
            // The native AS-object cast dereferences its vtable at +100.
            // Prove Sprite type before passing an unnamed display-list child.
            return Readable(p,425)&&kernel::R32(p)==0x8200DCC8&&movie.Native(0x82287AE0,{p+100})==p&&
                !kernel::R16(p+36)&&!kernel::R32(p+420)&&!(kernel::R8(p+424)&64);
        };
        const auto shape=[](uint32_t p,uint32_t id) {
            return Readable(p,100)&&kernel::R32(p)==0x8200FF08&&kernel::R32(p+20)==id&&!kernel::R16(p+36)&&
                kernel::R32(p+68)==0x3F800000&&kernel::R32(p+72)==0;
        };
        if(!sprite(glyphs)){ReleaseSprite(glyphs);return;}
        const uint32_t buttons=uint32_t(movie.Native(0x82250A90,{glyphs,3})),stick=uint32_t(movie.Native(0x82250A90,{glyphs,4}));
        if(!shape(buttons,87)||!sprite(stick)||kernel::R32(stick+68)!=0x3F800000||kernel::R32(stick+72)!=0||
           !shape(uint32_t(movie.Native(0x82250A90,{stick,1})),27)){ReleaseSprite(glyphs);return;}
        const float alpha=std::bit_cast<float>(kernel::R32(glyphs+68));
        if(!std::isfinite(alpha)||alpha<=0||alpha>1||kernel::R32(glyphs+72)){ReleaseSprite(glyphs);return;}
        std::array<double,6> matrix;
        for(unsigned i=0;i<6;++i)matrix[i]=std::bit_cast<float>(kernel::R32(glyphs+76+i*4));
        if(!std::all_of(matrix.begin(),matrix.end(),[](double v){return std::isfinite(v);})) {ReleaseSprite(glyphs);return;}
        matrix[2]/=20;matrix[5]/=20;
        const auto key=[&](InputAction action) {return Key(state,action);};
        const auto kind=[](const std::string& key) {return MouseBinding(key)?
            condemned2::NativePromptKind::MouseButton:condemned2::NativePromptKind::InlineKeycap;};
        const auto up=key(InputAction::MoveForward),down=key(InputAction::MoveBackward),
            take=key(InputAction::Interact),exit=key(InputAction::Forensics);
        std::vector<PreparedBadge> prepared;
        // Prepare all slots before hiding the combined art. A rejected layout
        // must keep the full native fallback, never a partial set of caps.
        const bool focus_ready=ControllerPrompts(state)?
            Badge(camera,ControllerKey(state,ControllerButton::StickLeft),14.1,14.2,35,35,false,
                  condemned2::NativePromptKind::ControllerButton,{},&matrix,alpha,&prepared):
            Badge(camera,up,1.6,17.7,27,28,false,kind(up),{},&matrix,alpha,&prepared)&&
            Badge(camera,down,34.6,17.7,27,28,false,kind(down),{},&matrix,alpha,&prepared);
        const bool ready=focus_ready&&
            Badge(camera,take,MouseBinding(take)?17.6:14.1,59.7,MouseBinding(take)?28:35,35,false,kind(take),{},&matrix,alpha,&prepared)&&
            Badge(camera,exit,MouseBinding(exit)?17.7:14.2,104.95,MouseBinding(exit)?28:35,35,false,kind(exit),{},&matrix,alpha,&prepared);
        if(!ready){ReleaseSprite(glyphs);return;}
        HideChild(glyphs);
        for(const auto& badge:prepared)badge.Queue();
    }
    void Tutorial(const PromptState& state) {
        const std::string tutorial = "_root.player.c_PlayerTutorialScreen.tutorial_m_cont";
        // The tutorial owns a separate native fade and can outlive the HUD.
        if(!movie.LiveClip(tutorial))return;
        // Opt-in startup verification builds hidden helpers without displaying or
        // advancing the user's tutorial, so native creation can be checked safely.
        if(diag::Requested("C2_TUTORIAL_PROBE")&&!cache.reported["tutorial helper probe"]) {
            cache.reported["tutorial helper probe"]=true;
            std::string parent;
            const bool ready=movie.Text(tutorial+"._parent",parent)&&movie.LiveClip(parent)&&
                PrepareResponseArt(tutorial,parent)&&PrepareResponseMask(parent);
            LOGR("tutorial helper probe: ready=%u detail=%s",ready,replacement_stage.c_str());
        }
        Badge(tutorial + ".b_prompt", ControllerPrompts(state)?ControllerKey(state,ControllerButton::B):Key(state, InputAction::Interact), -107.75 + 14, 8.25 + 13, 35, 35, true);
        double tutorial_frame;
        // Keep the original controller/arrow/ring bitmap. Mask only the enlarged
        // button face, so the bound key sits in a real opening instead of over A.
        if (!movie.Number(tutorial + "._currentframe", tutorial_frame))return;
        if (tutorial_frame == 36)
            Badge(tutorial, Key(state, InputAction::Interact), 221, -266, 72, 72,false,
                  condemned2::NativePromptKind::ResponseKeycap);
        else if(tutorial_frame==185) {
            const auto key=Key(state,InputAction::Interact);
            std::vector<PreparedBadge> prepared;
            // The shared keycap plate also backs mouse glyphs, covering the
            // entire removed button disk without exposing a circular gap.
            if(Badge(tutorial,key,-12,-247.75,43,43,false,condemned2::NativePromptKind::InlineKeycap,
                     {},nullptr,1,&prepared)&&MaskResponseButton(tutorial,true))
                for(const auto& badge:prepared)badge.Queue();
        }
    }
};
}

// A draw-scoped replacement leaves ActionScript visibility, timers and prompt
// state unchanged. Background coverage is corrected independently of input mode.
PPC_FUNC(sub_8221AE28) {
    const uint32_t object = uint32_t(ctx.r[3]);
    Movie movie(ctx, object);
    if (movie) condemned2::RefreshNativeTextOnDisplay(movie);
    const auto questions=condemned2::ReadForensicQuestionState(movie);
    const auto forensic_actions=condemned2::ReadForensicExamineState(movie);
    const bool aiming=forensic_actions.aiming&&!questions.decision;
    const bool forensic_prompts=condemned2::ForensicPromptsVisible(movie);
    if(questions.owned)condemned2::ObserveCameraInput(object,condemned2::CameraPromptsVisible(movie));
    if(questions.owned)condemned2::ObserveForensicQuestions(object,questions.active||aiming,
        !questions.active?condemned2::ForensicInputMode::Examine:aiming?
            condemned2::ForensicInputMode::ExamineQuestions:condemned2::ForensicInputMode::Questions);
    condemned2::UpdateToolWheel(movie);
    const auto state = condemned2::GetPromptState();
    condemned2::ObserveTitleScreen(object,movie&&!VideoOwnsPromptFrame()&&TitlePromptVisible(movie));
    if (movie) { condemned2::UpdateMainMenuQuit(movie); MainMenuHeader(movie); }
    static thread_local std::unordered_map<uint32_t, unsigned> observations;
    if (diag::Enabled() && observations.size() < 64) {
        const unsigned count = observations[object]++;
        if (count == 0 || count == 120 || count == 600) {
            LOGR("native prompt: draw movie=%08X vtable=%08X sp=%08X device=%u valid=%u main=%u alias=%u pause=%u",
                object, object && mem::IsCommitted(object) ? kernel::R32(object) : 0, uint32_t(ctx.r[1]), unsigned(state.device), bool(movie),
                movie.Visible("_root.c_Prompts"), movie.Visible("_root.c_Prompts.m_RootObject"), movie.Visible("_root.player.c_Prompts"));
        }
    }
    {
        condemned2::SaveNoticeDraw save_notice(movie);
        condemned2::MainMenuAvailabilityDraw availability_draw(movie);
        condemned2::OptionsDrawScope options_draw(movie, condemned2::SettingsMenuDrawReady());
        condemned2::ViewHudDraw hud_draw(ctx, movie);
        if (movie && !VideoOwnsPromptFrame()) {
            if (movies.size() > 64) movies.clear();
            Prompts prompts(movie, movies[object],ctx);
            prompts.PauseBackdrop();
            if(state.device == condemned2::PromptDevice::KeyboardMouse||state.family!=input::PadFamily::Xbox) {
                if (movie.Visible("_root.player.c_Prompts")) prompts.Menus("_root.player.c_Prompts",state);
                else prompts.Menus("_root.c_Prompts",state);
                prompts.Gameplay(state);
                prompts.ForensicActions(state,forensic_actions.examine,forensic_actions.dismiss,forensic_actions.submit,forensic_prompts);
                prompts.Forensics(state,forensic_prompts);
                prompts.Decisions(state);
                prompts.Challenge(state);
                prompts.Camera(state);
                prompts.Tutorial(state);
            }
            PresentationDraw presentation(movie);
            __imp__sub_8221AE28(ctx, base);
        } else {
            PresentationDraw presentation(movie);
            __imp__sub_8221AE28(ctx, base);
        }
    }
    // Dispatch after draw and draw-scoped prompt restoration. A native menu
    // action may replace/unload this movie; do not use it again afterwards.
    if (movie) {
        condemned2::RefreshPlayerMenuInput(movie);
        if (!condemned2::ProcessNativeOptions(movie)) condemned2::ProcessMenuMouse(movie);
    }
}
