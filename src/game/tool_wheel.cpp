#include "tool_wheel.h"
#include "native_gfx.h"
#include "tool_arrow_pixels.h"
#include "common/input.h"
#include <algorithm>
#include <chrono>

namespace condemned2 {
namespace tool_wheel {
constexpr const char* player_path = "_root.player";
const std::string panel = std::string(player_path) + ".c_PlayerToolpanel";
const std::string tools = panel + ".tools";
const std::array<std::string,3> arts{{panel+".__c2ArrowBefore",panel+".__c2ArrowMove",panel+".__c2ArrowAfter"}};
const std::string base_mask=panel+".__c2ArrowBaseMask";
// Every visible effect samples the original bitmap. These clips contain no
// drawn triangle: their child masks trace the original arrow pixels.
const std::array<std::string,5> effects{{panel+".__c2ArrowGlowFar",panel+".__c2ArrowGlowNear",
    panel+".__c2ArrowDark",panel+".__c2ArrowMid",panel+".__c2ArrowLight"}};
const std::array<std::string,8> all_art{{arts[0],arts[1],arts[2],effects[0],effects[1],effects[2],effects[3],effects[4]}};
std::string ArtMask(const std::string& path) {return path+".__c2ArrowMask";}
std::string StripMask(unsigned i) {return arts[i]+".__c2ArrowMask";}

bool Readable(uint32_t address, uint32_t size) {
    if (!address || !size || address > UINT32_MAX - size) return false;
    for (uint64_t at = address; at < uint64_t(address) + size; at = (at & ~uint64_t(4095)) + 4096)
        if (!mem::IsCommitted(uint32_t(at))) return false;
    return mem::IsCommitted(address + size - 1);
}

uint32_t Component() {
    if (!Readable(0x829343AC, 4)) return 0;
    const uint32_t manager = kernel::R32(0x829343AC);
    if ((manager & 3) || !Readable(manager, 620)) return 0;
    // Original 822CFE88 local-player lookup: the first nonnull entry wins.
    for (uint32_t offset = 604; offset < 620; offset += 4) {
        const uint32_t player = kernel::R32(manager + offset);
        if (!player) continue;
        if ((player & 3) || !Readable(player, 0xFC)) return 0;
        const uint32_t component = kernel::R32(player + 0xF8);
        return !(component & 3) && Readable(component, 0x1D) &&
            kernel::R32(component + 4) == player ? component : 0;
    }
    return 0;
}

bool NativeStage() {
    return Readable(0x82936328, 4) && Readable(0x829363E4, 1) &&
        Readable(0x829363CC, 4) && Readable(0x829361D8, 1) &&
        kernel::R32(0x82936328) == 2 && !kernel::R8(0x829363E4) &&
        !kernel::R32(0x829363CC) && !kernel::R8(0x829361D8);
}

struct Point { double x = 0, y = 0; };
struct Transform {
    std::array<Point, 3> basis{{{0,0}, {1,0}, {0,1}}};
    double alpha = 1;
    Point Map(Point p) const {
        return {basis[0].x + (basis[1].x - basis[0].x) * p.x + (basis[2].x - basis[0].x) * p.y,
                basis[0].y + (basis[1].y - basis[0].y) * p.x + (basis[2].y - basis[0].y) * p.y};
    }
};

bool StageTransform(gfx::Movie& movie, Transform& result) {
    std::string node = tools;
    for (unsigned depth = 0; depth < 16; ++depth) {
        double x, y, sx, sy, rotation, alpha;
        if (!movie.LiveClip(node) || !movie.Visible(node) ||
            !movie.Number(node + "._x", x) || !movie.Number(node + "._y", y) ||
            !movie.Number(node + "._xscale", sx) || !movie.Number(node + "._yscale", sy) ||
            !movie.Number(node + "._rotation", rotation) || !movie.Number(node + "._alpha", alpha) ||
            sx <= 0 || sy <= 0 || alpha <= 0) return false;
        result.alpha *= std::clamp(alpha / 100.0, 0.0, 1.0);
        const double angle = rotation * 3.14159265358979323846 / 180.0;
        const double cosine = std::cos(angle), sine = std::sin(angle);
        for (auto& point : result.basis) {
            const double px = point.x * sx / 100, py = point.y * sy / 100;
            point = {x + cosine * px - sine * py, y + sine * px + cosine * py};
            if (!std::isfinite(point.x + point.y)) return false;
        }
        if (node == "_root" || node == "_level0") return result.alpha > 0;
        std::string parent;
        if (!movie.Text(node + "._parent", parent) || parent == node ||
            (!parent.starts_with("_root") && !parent.starts_with("_level"))) return false;
        node = std::move(parent);
    }
    return false;
}

// Only this source-owned address may be detached. A removed mask MovieClip can
// still be retained by its native mask link, so an AS-path lookup is insufficient.
bool RestoreOriginal(gfx::Movie& movie) {
    if (!movie.LiveClip("_root") || !movie.LiveClip(panel) || !movie.LiveClip(tools)) return true;
    const uint32_t source=movie.RetainSprite(tools);
    if (!source) return false;
    double saved=0;
    const bool recorded=movie.Number(tools+"._c2ArrowMaskAddress",saved);
    const bool valid_record=recorded && std::isfinite(saved) && saved>=0 && saved<=UINT32_MAX && saved==std::floor(saved);
    const uint32_t linked=kernel::R32(source+420);
    const uint32_t stencil=linked && movie.LiveClip(base_mask)?movie.RetainSprite(base_mask):0;
    const bool owned=linked && (stencil?linked==stencil:
        valid_record && saved>0 && linked==uint32_t(saved));
    movie.ReleaseSprite(stencil);
    // If ownership cannot be read after a private mask disappears, preserve
    // the last complete replacement until we can restore it without a hole.
    if (linked && !stencil && !valid_record && std::any_of(arts.begin(),arts.end(),[&](const auto& path){return movie.LiveClip(path);})) {
        movie.ReleaseSprite(source);return false;
    }
    if (owned) movie.Native(0x822513C0,{source,0});
    const bool okay=!owned || kernel::R32(source+420)==0;
    movie.ReleaseSprite(source);
    if (okay && saved!=0) movie.Set(tools+"._c2ArrowMaskAddress",gfx::Value::Number(0));
    return okay;
}

bool HideArrows(gfx::Movie& movie) {
    if (!movie.LiveClip("_root") || !movie.LiveClip(panel)) return true;
    bool okay=true;
    for (const auto& art:all_art) {
        if (!movie.LiveClip(art)) continue;
        okay=movie.Set(art+"._visible",gfx::Value::Bool(false)) && okay;
        const auto mask=ArtMask(art);
        if (movie.LiveClip(mask)) okay=movie.Set(mask+"._visible",gfx::Value::Bool(false)) && okay;
    }
    if (movie.LiveClip(base_mask)) okay=movie.Set(base_mask+"._visible",gfx::Value::Bool(false)) && okay;
    return okay;
}

bool RemoveArrows(gfx::Movie& movie) {
    if (!movie.LiveClip("_root") || !movie.LiveClip(panel)) return true;
    if (!RestoreOriginal(movie)) return false;
    bool okay=true;
    for (const auto& path:all_art) {
        if (!movie.LiveClip(path)) continue;
        const uint32_t target=movie.RetainSprite(path);
        if (!target) {okay=false;continue;}
        if (kernel::R32(target+420)) movie.Native(0x822513C0,{target,0});
        if (kernel::R32(target+420)) {movie.ReleaseSprite(target);okay=false;continue;}
        const bool removed=movie.Invoke(path+".removeMovieClip",{});
        movie.ReleaseSprite(target);
        okay=removed && !movie.LiveClip(path) && okay;
    }
    if (movie.LiveClip(base_mask))
        okay=movie.Invoke(base_mask+".removeMovieClip",{}) && !movie.LiveClip(base_mask) && okay;
    return okay;
}

bool NextDepth(gfx::Movie& movie,const std::string& path,gfx::Value& result) {
    const uint32_t sprite=movie.RetainSprite(path);
    if (!sprite) return false;
    const int32_t highest=int32_t(movie.Native(0x8229F340,{sprite+152}));
    movie.ReleaseSprite(sprite);
    const int64_t next=std::max<int64_t>(0,int64_t(highest)-16383);
    if (next>=1048576) return false;
    result=gfx::Value::Number(double(next));
    return true;
}

bool ArrowReady(gfx::Movie& movie) {
    if (!movie.LiveClip(base_mask)) return false;
    for (const auto& art:all_art) {
        gfx::Value ready;
        if (!movie.LiveClip(art) || !movie.LiveClip(ArtMask(art)) ||
            !movie.Get(art+"._c2ArrowReady",ready,18) || ready.type!=2 || !ready.number) return false;
    }
    return true;
}

bool AttachMask(gfx::Movie& movie,const std::string& target_path,const std::string& mask_path,bool original=false) {
    const uint32_t target=movie.RetainSprite(target_path),stencil=movie.RetainSprite(mask_path);
    bool okay=target && stencil && !kernel::R32(target+420) && !kernel::R32(stencil+420) &&
        !kernel::R16(target+36) && !kernel::R16(stencil+36) &&
        !(kernel::R8(target+424)&64) && !(kernel::R8(stencil+424)&64);
    if (okay && original)
        okay=movie.Set(tools+"._c2ArrowMaskAddress",gfx::Value::Number(stencil));
    if (okay) {
        movie.Native(0x822513C0,{target,stencil});
        okay=kernel::R32(target+420)==stencil;
    }
    movie.ReleaseSprite(stencil);movie.ReleaseSprite(target);
    return okay;
}

bool PrepareArrows(gfx::Movie& movie) {
    const uint32_t source=movie.RetainSprite(tools);
    const bool available=source && !kernel::R32(source+420) && !kernel::R16(source+36) && !(kernel::R8(source+424)&64);
    movie.ReleaseSprite(source);
    if (!available) return false;
    if (ArrowReady(movie)) return true;
    double attempts=0;
    movie.Number(tools+"._c2ArrowAttempts",attempts);
    if (attempts<0 || attempts>=3 || !movie.Set(tools+"._c2ArrowAttempts",gfx::Value::Number(attempts+1))) return false;
    if (!RemoveArrows(movie)) return false;
    gfx::Value depth;
    bool okay=true;
    for (const auto& art:all_art) {
        if (!okay) break;
        const auto name=art.substr(panel.size()+1),mask=ArtMask(art);
        // Source tools stays unmasked until the complete replacement is ready.
        // Only private clones receive child masks; none is copied recursively.
        okay=NextDepth(movie,panel,depth) &&
            movie.Invoke(tools+".duplicateMovieClip",{gfx::Value::String(name),depth}) &&
            movie.LiveClip(art) && movie.Set(art+"._visible",gfx::Value::Bool(false)) &&
            NextDepth(movie,art,depth) &&
            movie.Invoke(art+".createEmptyMovieClip",{gfx::Value::String("__c2ArrowMask"),depth}) &&
            movie.LiveClip(mask) && movie.Set(mask+"._visible",gfx::Value::Bool(false)) &&
            AttachMask(movie,art,mask) && movie.Set(art+"._c2ArrowReady",gfx::Value::Bool(true));
    }
    okay=okay && NextDepth(movie,panel,depth) &&
        movie.Invoke(panel+".createEmptyMovieClip",{gfx::Value::String("__c2ArrowBaseMask"),depth}) &&
        movie.LiveClip(base_mask) && movie.Set(base_mask+"._visible",gfx::Value::Bool(false));
    if (!okay) {HideArrows(movie);RemoveArrows(movie);}
    return okay;
}

struct Rect {double left,top,right,bottom;};
struct ArrowPatch {Rect bounds;double first,last;bool vertical;double sign;};
// Full native arrow extents, including dark edge texels, from the original 512px
// bitmap. Patches leave 8+px flanks for a maximum 4px movement (evidence 123).
constexpr std::array<ArrowPatch,4> patches{{
    {{234,163,280,202},171,193,true,-1},
    {{174,222,214,270},182,206,false,-1},
    {{302,221,342,269},310,334,false,1},
    {{233,291,282,334},299,323,true,1}
}};
Rect Strip(const ArrowPatch& patch,unsigned i) {
    Rect result=patch.bounds;
    const double edge[4]={patch.vertical?result.top:result.left,patch.first,patch.last,
        patch.vertical?result.bottom:result.right};
    if (patch.vertical) {result.top=edge[i];result.bottom=edge[i+1];}
    else {result.left=edge[i];result.right=edge[i+1];}
    return result;
}

bool Rectangle(gfx::Movie& movie,const std::string& path,Rect r) {
    const std::array<Point,5> points{{{r.left,r.top},{r.right,r.top},{r.right,r.bottom},{r.left,r.bottom},{r.left,r.top}}};
    for (unsigned i=0;i<points.size();++i)
        if (!movie.Invoke(path+(i?".lineTo":".moveTo"),{gfx::Value::Number(points[i].x),gfx::Value::Number(points[i].y)})) return false;
    return true;
}

bool Tint(gfx::Movie& movie,const std::string& art,double pulse,int band,bool restore=false) {
    const uint32_t sprite=movie.RetainSprite(art);
    const uint32_t table=sprite&&Readable(sprite,76)?kernel::R32(sprite):0;
    const bool valid=Readable(table,24)&&kernel::R32(table+20)==0x8227F1D8;
    if (!valid) {movie.ReleaseSprite(sprite);return false;}
    std::array<uint32_t,6> color{};
    if (restore) {
        const uint32_t source=movie.RetainSprite(tools);
        if (!source) {movie.ReleaseSprite(sprite);return false;}
        for (unsigned i=0;i<color.size();++i) color[i]=kernel::R32(source+44+i*4);
        movie.ReleaseSprite(source);
    } else {
        // Native Color.setTransform layout, proven in revision122. Three
        // source-intensity masks keep the bitmap's dark/mid/light texture;
        // a uniform white addend would wash the original grain away.
        constexpr std::array<double,3> lower{{32,112,176}};
        const std::array<double,3> add=band<0?std::array<double,3>{{220,215,175}}:
            std::array<double,3>{{80+30*pulse,lower[band]*.65+78+25*pulse,lower[band]*.65+48+25*pulse}};
        for (unsigned i=0;i<3;++i) {
            color[i*2]=std::bit_cast<uint32_t>(float(band<0?.3:.65));
            color[i*2+1]=std::bit_cast<uint32_t>(float(add[i]));
        }
    }
    for (unsigned i=0;i<color.size();++i) kernel::W32(sprite+44+i*4,color[i]);
    movie.Native(0x8227F1D8,{sprite,0});
    movie.ReleaseSprite(sprite);
    return true;
}

bool MiddleMask(gfx::Movie& movie,const std::string& mask,Rect strip,int selection) {
    // The three tinted source copies replace these exact pixels. Everything
    // else, including the original dark fringe, stays in the moving strip.
    double top=strip.top;
    for (const auto& row:ArrowCore(selection)) {
        if (top<row.y && !Rectangle(movie,mask,{strip.left,top,strip.right,double(row.y)})) return false;
        if (strip.left<row.left && !Rectangle(movie,mask,{strip.left,double(row.y),double(row.left),double(row.y+1)})) return false;
        if (row.right<strip.right && !Rectangle(movie,mask,{double(row.right),double(row.y),strip.right,double(row.y+1)})) return false;
        top=row.y+1;
    }
    return top>=strip.bottom || Rectangle(movie,mask,{strip.left,top,strip.right,strip.bottom});
}

bool DrawEffects(gfx::Movie& movie,int selection) {
    for (unsigned i=0;i<effects.size();++i) {
        const auto mask=ArtMask(effects[i]);
        if (!movie.Invoke(mask+".clear",{}) ||
            !movie.Invoke(mask+".beginFill",{gfx::Value::Number(0xFFFFFF),gfx::Value::Number(100)})) return false;
        if (i<2) {
            for (const auto& row:ArrowRows(selection))
                if (!Rectangle(movie,mask,{double(row.left),double(row.y),double(row.right),double(row.y+1)})) return false;
        } else {
            for (const auto& run:ArrowRuns(selection)) if(run.band==i-2)
                if (!Rectangle(movie,mask,{double(run.left),double(run.y),double(run.right),double(run.y+1)})) return false;
        }
        if (!movie.Invoke(mask+".endFill",{})) return false;
    }
    return true;
}

bool DrawMasks(gfx::Movie& movie,int selection) {
    double previous=0;
    if (movie.Number(base_mask+"._c2ArrowDirection",previous) && previous==selection) return true;
    const auto& patch=patches[selection-1];
    for (unsigned i=0;i<arts.size();++i) {
        const auto mask=StripMask(i);
        if (!movie.Invoke(mask+".clear",{}) ||
            !movie.Invoke(mask+".beginFill",{gfx::Value::Number(0xFFFFFF),gfx::Value::Number(100)}) ||
            !(i==1?MiddleMask(movie,mask,Strip(patch,i),selection):Rectangle(movie,mask,Strip(patch,i))) ||
            !movie.Invoke(mask+".endFill",{})) return false;
    }
    // Four disjoint rectangles form the complement without winding/hole rules.
    // Authored tools (including labels/decorations) bounds are
    // [-147.35,0]..[812.8,524.95]; retain padding outside that complete extent.
    constexpr Rect outer{-160,-16,832,544};
    const auto& b=patch.bounds;
    const std::array<Rect,4> rest{{{outer.left,outer.top,outer.right,b.top},
        {outer.left,b.bottom,outer.right,outer.bottom},{outer.left,b.top,b.left,b.bottom},
        {b.right,b.top,outer.right,b.bottom}}};
    if (!movie.Invoke(base_mask+".clear",{}) ||
        !movie.Invoke(base_mask+".beginFill",{gfx::Value::Number(0xFFFFFF),gfx::Value::Number(100)})) return false;
    for (const auto& rect:rest) if (!Rectangle(movie,base_mask,rect)) return false;
    return movie.Invoke(base_mask+".endFill",{}) && DrawEffects(movie,selection) &&
        movie.Set(base_mask+"._c2ArrowDirection",gfx::Value::Number(selection));
}

void ShowArrow(gfx::Movie& movie,int selection) {
    if (!PrepareArrows(movie) || !DrawMasks(movie,selection)) {RemoveArrows(movie);return;}
    constexpr std::array<const char*,5> fields{{"._x","._y","._xscale","._yscale","._rotation"}};
    std::array<double,5> original{};
    bool okay=true;
    for (unsigned i=0;i<fields.size();++i)
        okay=okay && movie.Number(tools+fields[i],original[i]) && std::isfinite(original[i]);
    double alpha=0;
    okay=okay && movie.Number(tools+"._alpha",alpha) && std::isfinite(alpha);
    const auto& patch=patches[selection-1];
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const double wave=std::sin(seconds*5),pulse=.5+.5*wave;
    const double delta=patch.sign*(3+wave);
    const double angle=original[4]*3.14159265358979323846/180;
    std::array<double,5> moving{};
    for (unsigned i=0;okay && i<arts.size();++i) {
        const Rect strip=Strip(patch,i);
        const double a=patch.vertical?strip.top:strip.left,b=patch.vertical?strip.bottom:strip.right;
        const double target_a=a+(i?delta:0),target_b=b+(i==2?0:delta);
        const double scale=(target_b-target_a)/(b-a),shift=target_a-scale*a;
        std::array<double,5> transform=original;
        // Compress/stretch only the neighboring source strips. The complete
        // actual arrow is the rigid middle strip and appears exactly once.
        const Point offset{patch.vertical?0:shift,patch.vertical?shift:0};
        transform[0]+=std::cos(angle)*offset.x*original[2]/100-std::sin(angle)*offset.y*original[3]/100;
        transform[1]+=std::sin(angle)*offset.x*original[2]/100+std::cos(angle)*offset.y*original[3]/100;
        transform[patch.vertical?3:2]*=scale;
        for (unsigned f=0;okay && f<fields.size();++f)
            okay=std::isfinite(transform[f]) && movie.Set(arts[i]+fields[f],gfx::Value::Number(transform[f]));
        okay=okay && scale>0 && movie.Set(arts[i]+"._alpha",gfx::Value::Number(std::clamp(alpha,0.0,100.0)));
        if (i==1) moving=transform;
        const uint32_t target=okay?movie.RetainSprite(arts[i]):0,stencil=okay?movie.RetainSprite(StripMask(i)):0;
        okay=okay && target && stencil && kernel::R32(target+420)==stencil;
        movie.ReleaseSprite(stencil);movie.ReleaseSprite(target);
        okay=okay && movie.Set(StripMask(i)+"._visible",gfx::Value::Bool(true)) && movie.Set(arts[i]+"._visible",gfx::Value::Bool(true));
    }
    const auto rows=ArrowRows(selection);
    double left=512,right=0;
    for (const auto& row:rows) {left=std::min(left,double(row.left));right=std::max(right,double(row.right));}
    const Point center{(left+right)/2,(rows.front().y+rows.back().y+1)/2.0};
    for (unsigned i=0;okay && i<effects.size();++i) {
        const double scale=i==0?1.30:i==1?1.14:1.0;
        auto transform=moving;
        const Point shift{center.x*(1-scale),center.y*(1-scale)};
        transform[0]+=std::cos(angle)*shift.x*moving[2]/100-std::sin(angle)*shift.y*moving[3]/100;
        transform[1]+=std::sin(angle)*shift.x*moving[2]/100+std::cos(angle)*shift.y*moving[3]/100;
        transform[2]*=scale;transform[3]*=scale;
        for (unsigned f=0;okay && f<fields.size();++f)
            okay=movie.Set(effects[i]+fields[f],gfx::Value::Number(transform[f]));
        const double opacity=i<2?(i==0?.14:.26)*(.7+.3*pulse):1;
        const auto mask=ArtMask(effects[i]);
        okay=okay && movie.Set(effects[i]+"._alpha",gfx::Value::Number(std::clamp(alpha,0.0,100.0)*opacity)) &&
            Tint(movie,effects[i],pulse,i<2?-1:int(i)-2);
        const uint32_t target=okay?movie.RetainSprite(effects[i]):0,stencil=okay?movie.RetainSprite(mask):0;
        okay=okay && target && stencil && kernel::R32(target+420)==stencil;
        movie.ReleaseSprite(stencil);movie.ReleaseSprite(target);
        okay=okay && movie.Set(mask+"._visible",gfx::Value::Bool(true)) && movie.Set(effects[i]+"._visible",gfx::Value::Bool(true));
    }
    for (unsigned f=0;okay && f<fields.size();++f)
        okay=movie.Set(base_mask+fields[f],gfx::Value::Number(original[f]));
    // Native mask coverage must not fade independently of the copied artwork.
    okay=okay && movie.Set(base_mask+"._alpha",gfx::Value::Number(100)) &&
        movie.Set(base_mask+"._visible",gfx::Value::Bool(true)) && AttachMask(movie,tools,base_mask,true);
    if (!okay && RestoreOriginal(movie)) {HideArrows(movie);RemoveArrows(movie);}
}
}

void UpdateToolWheel(gfx::Movie& movie) {
    using namespace tool_wheel;
    if (!movie) return;
    const bool restored=RestoreOriginal(movie);
    if (restored && !HideArrows(movie)) RemoveArrows(movie);
    if (!restored && movie.LiveClip("_root") && movie.LiveClip(panel)) {
        // Retain the complete replacement after a failed source detach, but
        // remove its emphasis even when a neutral/controller frame follows.
        for (unsigned i=0;i<effects.size();++i) if(movie.LiveClip(effects[i])) {
            if(i<2) {
                if(!movie.Set(effects[i]+"._visible",gfx::Value::Bool(false))) {
                    movie.Set(effects[i]+"._alpha",gfx::Value::Number(0));
                    const uint32_t sprite=movie.RetainSprite(effects[i]);
                    if(sprite) {
                        if(kernel::R32(sprite+420)) movie.Native(0x822513C0,{sprite,0});
                        if(!kernel::R32(sprite+420)) movie.Invoke(effects[i]+".removeMovieClip",{});
                        movie.ReleaseSprite(sprite);
                    }
                }
            }
            else Tint(movie,effects[i],0,int(i)-2,true);
        }
    }
    gfx::Value owner, modal;
    if (!movie.LiveClip("_root") || !movie.Get(player_path, owner) || owner.type != 4) return;
    const uint32_t component = Component();
    double hud;
    Transform transform;
    // 823C12D0 opens this native component; 823C13C0 clears it before fading.
    // HideHUD(27) only changes clip alpha; current_Hudstate remains Playing(9).
    bool active = NativeStage() && component && kernel::R8(component + 0x1C) == 1 &&
        movie.Number(std::string(player_path) + ".current_Hudstate", hud) && hud == 9 &&
        movie.Get(std::string(player_path) + ".objGlobalEvents.m_bMessageBoxEnabled", modal, 18) &&
        modal.type == 2 && modal.number == 0 && movie.LiveClip(panel) && StageTransform(movie, transform);
    if (active) {
        const auto center = transform.Map({256,244});
        active = std::isfinite(center.x + center.y) && center.x >= 0 && center.x < 1280 && center.y >= 0 && center.y < 720;
    }
    ObserveToolWheel(movie.Object(), component, active);
    const auto pointer = GetToolWheelPointer();
    if (!active || !pointer.active || pointer.selection < 0 || pointer.selection > 4 ||
        !std::isfinite(pointer.offset.x) || !std::isfinite(pointer.offset.y) ||
        std::hypot(pointer.offset.x, pointer.offset.y) > 1.001) return;
    if (restored && pointer.selection) ShowArrow(movie,pointer.selection);
}
}
