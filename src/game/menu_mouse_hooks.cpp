#include "menu_mouse_hooks.h"
#include "app/app.h"
#include "native_gfx.h"
#include "native_menu_geometry.h"
#include "input_hooks.h"
#include "common/input.h"
#include "common/rexliveless.h"
#include "common/settings_menu.h"
#include "common/view_settings.h"
#include "options_bridge.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <string_view>

namespace condemned2 {
namespace mouse_menu {
using gfx::Movie;
using gfx::Value;
struct Point { double x, y; };
struct Target {
    std::string path, owner, update;
    int index = -1, key = 13;
    uint16_t pulse = 0;
    bool slider = false;
    std::string options;
    bool option_tab = false;
    std::string focus_field = "m_nFocusIndex";
    std::string frame_clip, frame_label;
    std::string slider_object;
    std::vector<std::string> after_focus;
    bool create = false;
    bool lobby = false;
    bool lobby_selection = false;
    int pc_option = -1;
    bool pause_row = false;
    int pause_frame = 0, pause_index = -1;
    bool pause_scroll = false;
    double scroll_grab = 0;
    std::string list_bar;
    int list_count = 0;
    bool list_scroll = false;
    explicit operator bool() const { return !path.empty(); }
    bool operator==(const Target& b) const {
        return path == b.path && owner == b.owner && index == b.index && key == b.key && pulse == b.pulse &&
            pause_frame == b.pause_frame && pause_index == b.pause_index && list_bar == b.list_bar && list_count == b.list_count;
    }
};
bool FocusCreate(Movie& movie, const Target& target);
bool FocusLobby(Movie& movie, const Target& target);
struct State {
    uint64_t generation = 0;
    uint32_t movie = 0;
    Target pressed, hovered;
    bool right = false;
    int wheel = 0;
    MenuMouseEvent last;
    bool catch_up = false;
    int context = -1;
    bool modal = false;
};
thread_local State state;
unsigned reports = 0;
bool Trace() { static const bool enabled = diag::Requested("C2_INPUT_TRACE"); return enabled; }
bool Flag(Movie& movie, const std::string& path);
enum class Context { Other, Main, Single, Extras, Options, Pause, Unlockables, Difficulty, FightClub, Achievements,
                     Multiplayer, XboxLive, SystemLink, Ranked, Join, PlayerTeam, PlayerModel, PlayerLoadout, FailedSelect,
                     PlayerLobby, PlayerPostLobby, PlayerPauseLobby, Create, FirstGamma, MainFilters };
Context ActiveContext(Movie& movie, bool player) {
    if (player) {
        double index;
        if (!movie.Number("_root.player.MenuIndex",index)) return Context::Other;
        // ExitOptionsMenu removes c_Options but can retain MenuIndex=1.
        if (index == 1) return movie.LiveClip("_root.player.c_Options") &&
            movie.Visible("_root.player.c_Options") ? Context::Options : Context::Other;
        double frame;
        if (!movie.Number("_root.player.c_PlayerMenus.Menus_m._currentframe",frame)) return Context::Other;
        // EndMenu deletes g_PauseMenu and returns Menus_m to frame1 while the
        // menu index can remain0. Multiplayer's index12 belongs to g_LobbyMenu.
        if (index == 0 && frame == 2) return Context::Pause;
        if (index == 6 && frame == 5) return Context::PlayerTeam;
        if (index == 7 && frame == 6) return Context::PlayerModel;
        if (index == 8 && frame == 7) return Context::PlayerLoadout;
        if (index == 9 && frame == 9) return Context::FailedSelect;
        // Multiplayer EndMenu hides this child instead of resetting frame10.
        if (frame == 10 && (index == 10 || index == 11 || index == 12) &&
            movie.LiveClip("_root.player.c_PlayerMenus.Menus_m.lobbyMenu_m") &&
            movie.Visible("_root.player.c_PlayerMenus.Menus_m.lobbyMenu_m")) {
            if(index==10)return Context::PlayerLobby;
            if(index==11)return Context::PlayerPostLobby;
            return Context::PlayerPauseLobby;
        }
        return Context::Other;
    }
    Value current; double frame;
    if (!movie.Invoke("_root.GetCurrentMenu",{},&current) || current.type != 3 ||
        !std::isfinite(current.number)) return Context::Other;
    // StartFirstGammaScreen attaches its own holder without changing Menu_main_m.
    if (current.number == 35) return Context::FirstGamma;
    if (!movie.Number("_root.Menu_main_m._currentframe",frame)) return Context::Other;
    // Exact supplied main.gfx state enums and display-frame labels. Both must
    // match before dereferencing a native menu owner; old owners can be deleted.
    // CMainMenu.HandleKeyDown delegates exclusively to this object until ShowFilters clears it.
    if (current.number == 2 && frame == 129)
        return Flag(movie,"_global.CMainMenu.m_FilterScreen") ? Context::MainFilters : Context::Main;
    if (current.number == 25 && frame == 145) return Context::Single;
    if (current.number == 12 && frame == 140) return Context::Extras;
    if (current.number == 6 && frame == 136) return Context::Options;
    if (current.number == 30 && frame == 150) return Context::Unlockables;
    if (current.number == 28 && frame == 148) return Context::Difficulty;
    if (current.number == 27 && frame == 147) return Context::FightClub;
    if (current.number == 29 && frame == 149) return Context::Achievements;
    if (current.number == 5 && frame == 131) return Context::Multiplayer;
    if (current.number == 9 && frame == 132) return Context::XboxLive;
    if (current.number == 10 && frame == 133) return Context::SystemLink;
    if (current.number == 16 && frame == 144) return Context::Ranked;
    if (current.number == 19 && frame == 139) return Context::Join;
    if (current.number == 17 && frame == 142) return Context::Create;
    return Context::Other;
}

bool Stage(const MenuMouseEvent& event, Point& point) {
    if (event.width <= 0 || event.height <= 0 || event.x < 0 || event.y < 0) return false;
    const auto ui = app::GuestViewport(float(event.width),float(event.height));
    if (ui.width <= 0 || ui.height <= 0) return false;
    point = {(event.x-ui.x)*1280/ui.width, (event.y-ui.y)*720/ui.height};
    return point.x >= 0 && point.x < 1280 && point.y >= 0 && point.y < 720;
}
bool Flag(Movie& movie, const std::string& path) {
    Value value;
    return movie.Get(path, value, 18) && value.type == 2 && value.number != 0;
}
std::string Canonical(Movie& movie, const std::string& path) {
    std::string value;
    if (movie.Text(path + "._target", value) && (value.starts_with("_root") || value.starts_with("_level"))) return value;
    if (movie.Text(path, value) && (value.starts_with("_root") || value.starts_with("_level"))) return value;
    return path;
}
bool Shown(Movie& movie, std::string path) {
    path = Canonical(movie, path);
    for (unsigned i = 0; i < 20; ++i) {
        double alpha;
        if (!movie.Visible(path) || !movie.Number(path + "._alpha", alpha) || alpha <= 0) return false;
        if (path == "_root" || path == "_level0") return true;
        std::string parent;
        if (!movie.Text(path + "._parent", parent) || parent == path ||
            (!parent.starts_with("_root") && !parent.starts_with("_level"))) return false;
        path = std::move(parent);
    }
    return false;
}
bool Hit(Movie& movie, const std::string& path, Point point) {
    if (!Shown(movie, path)) return false;
    Value result;
    const auto canonical = Canonical(movie, path);
    const bool called = movie.Invoke(canonical + ".hitTest", {Value::Number(point.x), Value::Number(point.y), Value::Bool(false)}, &result);
    if (called && result.type == 2) return result.number != 0;
    if (Trace() && reports < 24) { ++reports; LOGR("native mouse: hitTest unavailable movie=%08X path=%s type=%u", movie.Object(), canonical.c_str(), result.type); }
    return false;
}
bool Transform(Movie& movie, std::string node, std::array<Point, 4>& corners) {
    node = Canonical(movie, node);
    bool complete = false;
    for (unsigned depth = 0; depth < 20; ++depth) {
        double x,y,sx,sy,rotation,alpha;
        if (!movie.Visible(node) || !movie.Number(node + "._alpha", alpha) || alpha <= 0 ||
            !movie.Number(node + "._x", x) || !movie.Number(node + "._y", y) ||
            !movie.Number(node + "._xscale", sx) || !movie.Number(node + "._yscale", sy) ||
            !movie.Number(node + "._rotation", rotation) || sx == 0 || sy == 0) return false;
        const double radians = rotation * 3.14159265358979323846 / 180;
        for (auto& p : corners) {
            const double a = p.x * sx / 100, b = p.y * sy / 100;
            p = {x + std::cos(radians)*a - std::sin(radians)*b, y + std::sin(radians)*a + std::cos(radians)*b};
        }
        if (node == "_root" || node == "_level0") { complete = true; break; }
        std::string parent;
        if (!movie.Text(node + "._parent", parent) || parent == node ||
            (!parent.starts_with("_root") && !parent.starts_with("_level"))) return false;
        node = std::move(parent);
    }
    return complete;
}
bool Rectangle(Movie& movie, std::string node, std::array<Point, 4> corners, Point point) {
    if (!Transform(movie, std::move(node), corners)) return false;
    double area = 0;
    for (unsigned i = 0; i < corners.size(); ++i)
        area += corners[i].x*corners[(i+1)%corners.size()].y - corners[i].y*corners[(i+1)%corners.size()].x;
    if (!std::isfinite(area) || std::abs(area) < 0.00001) return false;
    bool positive = false, negative = false;
    for (unsigned i = 0; i < corners.size(); ++i) {
        const auto a = corners[i], b = corners[(i + 1) % corners.size()];
        const double side = (b.x-a.x)*(point.y-a.y) - (b.y-a.y)*(point.x-a.x);
        if (!std::isfinite(side)) return false;
        positive |= side > 0.001; negative |= side < -0.001;
    }
    return !(positive && negative);
}
bool LocalPoint(Movie& movie, const std::string& node, Point point, Point& local) {
    std::array<Point,4> basis{{{0,0},{1,0},{1,1},{0,1}}};
    if (!Transform(movie,node,basis)) return false;
    const Point a{basis[1].x-basis[0].x,basis[1].y-basis[0].y}, b{basis[3].x-basis[0].x,basis[3].y-basis[0].y};
    const double determinant = a.x*b.y-a.y*b.x;
    if (!std::isfinite(determinant) || std::abs(determinant) < 0.000001) return false;
    local = {((point.x-basis[0].x)*b.y-(point.y-basis[0].y)*b.x)/determinant,
             (a.x*(point.y-basis[0].y)-a.y*(point.x-basis[0].x))/determinant};
    return std::isfinite(local.x) && std::isfinite(local.y);
}
bool Track(Movie& movie, const std::string& slider, std::string& parent, double& x, double& y, double& w, double& h) {
    const bool valid = movie.Text(slider + ".m_mcBar._parent", parent) &&
        (parent.starts_with("_root") || parent.starts_with("_level")) &&
        movie.Number(slider + ".m_nBarX", x) && movie.Number(slider + ".m_nBarY", y) &&
        movie.Number(slider + ".m_nBarWidth", w) && movie.Number(slider + ".m_nBarHeight", h) && w > 0 && h > 0 &&
        Shown(movie, slider + ".m_mcBar");
    // Original sprite37's two shapes have union[-4.15,-1.8,722.7,37.4].
    // CProgressBar records the full width/height but keeps the registration x/y.
    if (valid) { x -= 4.15 / 726.85 * w; y -= 1.8 / 39.2 * h; }
    return valid;
}
bool TrackHit(Movie& movie, const std::string& slider, Point point) {
    std::string parent; double x,y,w,h;
    return Track(movie, slider, parent,x,y,w,h) && Rectangle(movie,parent,{{{x,y},{x+w,y},{x+w,y+h},{x,y+h}}},point);
}
bool Drag(Movie& movie, const Target& target, Point point) {
    std::string parent; double x,y,w,h,minimum,maximum,previous;
    if (target.slider_object.empty() || !Track(movie,target.slider_object,parent,x,y,w,h) ||
        !movie.Number(target.slider_object + ".m_nMin",minimum) || !movie.Number(target.slider_object + ".m_nMax",maximum) ||
        !movie.Number(target.slider_object + ".m_nValue",previous) || maximum <= minimum) return false;
    Point local;
    if (!LocalPoint(movie,parent,point,local)) return false;
    // All three native sliders use the integer0..100 range. CSliderAccel's
    // KeyUp343FA restores its fine increment to1 after each native key press.
    const double value = std::clamp(std::round(minimum + std::clamp((local.x-x)/w,0.,1.)*(maximum-minimum)),minimum,maximum);
    if (std::abs(value-previous) < 0.00001) return true;
    if (!movie.Invoke(target.slider_object + ".__set__Value",{Value::Number(value)})) return false;
    if (movie.Invoke(target.owner + ".ApplySettings",{})) {
        if (Trace() && reports < 256) { ++reports; LOGR("native mouse: slider=%s value=%.3f",target.slider_object.c_str(),value); }
        return true;
    }
    movie.Invoke(target.slider_object + ".__set__Value",{Value::Number(previous)});
    movie.Invoke(target.owner + ".ApplySettings",{});
    return false;
}
bool AuthoredText(Movie& movie, Point point, const std::string& menu, const char* asset,
                  unsigned parent, std::string_view name, int depth = 0) {
    double frame;
    if (!parent || !movie.Number(menu + "._currentframe", frame)) return false;
    for (const auto& field : native_menu_geometry::kTextFields) {
        if (field.parent != parent || std::string_view(field.asset) != asset || frame < field.first_frame || frame > field.last_frame ||
            (depth ? field.depth != depth : name != field.name)) continue;
        std::array<Point,4> corners{{{field.xmin,field.ymin},{field.xmax,field.ymin},
                                     {field.xmax,field.ymax},{field.xmin,field.ymax}}};
        if (*field.name) {
            // TextField registration need not be its top-left. Use the original
            // DefineEditText rectangle and the field's live transform.
            if (Rectangle(movie, menu + "." + field.name, corners, point)) return true;
        } else {
            // Unnamed static text has no AS path. Its exact authored placement
            // is selected by the current native frame, then follows live parents.
            for (auto& p : corners) p = {p.x*field.sx + p.y*field.r1 + field.tx,
                                        p.x*field.r0 + p.y*field.sy + field.ty};
            if (Rectangle(movie, menu, corners, point)) return true;
        }
    }
    return false;
}
void AnimatePauseMarker(Movie& movie, const Target& target) {
    Value marker,row;
    double y,height;
    // CPauseMenu.HandleKeyDown performs this separately from CMenu.UpdateFocus
    // (AS3F1F4..3F256). Reuse its easing, using the selected text's local center.
    if (!movie.Get(target.owner + ".m_mcMenu.selectedBullseye_MC",marker) || marker.type != 4 ||
        !movie.Get(target.path,row) || row.type != 4 ||
        !movie.Number(target.path + "._y",y) || !movie.Number(target.path + "._height",height) ||
        !std::isfinite(y) || !std::isfinite(height) || height <= 0 || !std::isfinite(y+height/2)) return;
    movie.Invoke(target.owner + ".setBullseyeAnim",{Value::Number(y+height/2)});
}
bool Focus(Movie& movie, const Target& target) {
    // The guarded category handoff releases the editor before changing focus.
    if (PcSettingsOpen() && target.option_tab && !target.options.empty()) return true;
    if (target.pc_option >= 0) return FocusNativePcOption(movie,target.pc_option);
    if (target.create) return FocusCreate(movie,target);
    if (target.lobby) return FocusLobby(movie,target);
    if (target.lobby_selection) {
        double state, player;
        if (!movie.Number(target.owner + ".m_LobbyState",state) || (state != 0 && state != 1)) return false;
        const bool from_players = state == 1;
        if (state == 1 && (!movie.Number(target.owner + ".m_nFocusIndex",player) ||
            !movie.Invoke(target.owner + ".EnableSelectionList",{}) ||
            !movie.Number(target.owner + ".m_LobbyState",state) || state != 0)) return false;
        Target ordinary = target;
        ordinary.lobby_selection = false;
        if (Focus(movie,ordinary)) return true;
        if (from_players && movie.Invoke(target.owner + ".EnablePlayerList",{Value::Number(player)}))
            movie.Invoke(target.owner + ".UpdateCursor",{});
        return false;
    }
    if (target.owner.empty() || target.index < 0) return true;
    if (target.focus_field.empty()) {
        Value current;
        if (!movie.Invoke(target.owner + ".GetIndex",{},&current) || current.type != 3) return false;
        if (current.number == target.index) return true;
        const auto refresh = [&] {
            for (const auto& method : target.after_focus) if (!movie.Invoke(target.owner + "." + method,{})) return false;
            return true;
        };
        if (movie.Invoke(target.owner + ".SetIndex",{Value::Number(target.index)}) && refresh()) return true;
        movie.Invoke(target.owner + ".SetIndex",{current});
        refresh();
        return false;
    }
    double old;
    Value changed;
    const std::string field = target.owner + "." + target.focus_field;
    if (!movie.Number(field, old)) return false;
    double previous_mode = 0, desired_mode = 0;
    if (!target.options.empty()) {
        if (!movie.Number(target.options + ".generalFocus", previous_mode) ||
            !movie.Number(target.options + (target.option_tab ? ".MAIN_MENU" : ".SETTINGS_MENUS"), desired_mode)) return false;
        if (previous_mode != desired_mode) {
            // Native child cleanup stops audio previews and applies settings;
            // first-gamma may refuse Back, so verify the resulting mode.
            const int key = target.option_tab ? 27 : 13;
            if (!movie.Invoke(target.options + ".HandleKeyDown", {Value::Number(key)})) return false;
            movie.Invoke(target.options + ".HandleKeyUp", {Value::Number(key)});
            double mode;
            if (!movie.Number(target.options + ".generalFocus", mode) || mode != desired_mode || !movie.Number(field, old)) return false;
        }
        if (target.option_tab) ClearNativePcOptionsFocus(movie);
    }
    if (old == target.index && (target.options.empty() || previous_mode == desired_mode)) return true;
    const bool ordinary = target.update.empty() && target.frame_clip.empty();
    if (ordinary && !movie.Get(target.owner + ".m_bChangedFramesLastTick", changed, 18)) return false;
    bool success = movie.Set(field, Value::Number(target.index));
    if (success && !target.frame_clip.empty()) {
        success = movie.Invoke(target.frame_clip + ".gotoAndStop", {Value::String(target.frame_label)}) && movie.Invoke(target.owner + ".RespondToInput", {});
    } else if (success) {
        if (ordinary) success = movie.Set(target.owner + ".m_bChangedFramesLastTick", Value::Bool(true));
        if (success) success = movie.Invoke(target.update.empty() ? target.owner + ".UpdateFocus" : target.update, {});
    }
    if (success) {
        if (target.pause_row) AnimatePauseMarker(movie,target);
        return true;
    }
    movie.Set(field, Value::Number(old));
    if (ordinary) movie.Set(target.owner + ".m_bChangedFramesLastTick", changed);
    return false;
}
bool Key(Movie& movie, bool player, int key) {
    if (key != 37 && key != 39) {
        const uint16_t button = key == 13 ? input::kA : key == 27 ? input::kB : key == 38 ? input::kDpadUp : key == 40 ? input::kDpadDown : 0;
        if (button) PulseMenuButton(button);
        return button != 0;
    }
    const std::string prefix = player ? "_root.player.MenuKey" : "_root.HandleKey";
    const bool down = movie.Invoke(prefix + "Down", {Value::Number(key)});
    const bool up = movie.Invoke(prefix + "Up", {Value::Number(key)});
    if (Trace() && reports < 256) { ++reports; LOGR("native mouse: key movie=%08X player=%u key=%d down=%u up=%u", movie.Object(), player, key, down, up); }
    return down && up;
}
const std::string pause_owner="_root.player.g_PauseMenu",pause_menu=pause_owner+".m_mcMenu";
bool PausePage(Movie& movie, int& frame, int& index) {
    Value object; double f,i,count;
    if (!movie.Get(pause_owner,object) || object.type != 4 || !movie.Get(pause_menu,object) || object.type != 4 ||
        !Shown(movie,pause_menu) || !movie.Number(pause_menu+"._currentframe",f) || f<2 || f>12 || f!=std::floor(f) ||
        !movie.Number(pause_owner+".m_nFocusIndex",i) || i<0 || i!=std::floor(i) ||
        !movie.Number(pause_owner+".m_FrameLabels.length",count) || count<1 || count>64 || count!=std::floor(count) || i>=count) return false;
    frame=int(f);index=int(i);return true;
}
struct PauseScroll {
    double position, segments, minimum, maximum, shift, thumb_y, thumb_height;
};
bool ReadPauseScroll(Movie& movie, int frame, int index, PauseScroll& scroll) {
    const char* label=frame==3?"combos":frame==4?"advanced":frame==11?"forensics":frame==12?"upgrades":nullptr;
    if (!label) return false;
    const char* content=frame==3?"comboText":frame==4?"advancedText":frame==11?"forensicTips":"upgradeTips";
    std::string selected;
    if (!movie.Text(pause_owner+".m_FrameLabels."+std::to_string(index),selected) || selected!=label ||
        !Shown(movie,pause_menu+"."+content) || !Shown(movie,pause_menu+".scroller")) return false;
    return movie.Number(pause_owner+".currentScrollPos",scroll.position) &&
        movie.Number(pause_owner+".numScrollSegments",scroll.segments) && scroll.segments>0 && scroll.segments<=4096 &&
        scroll.position>=0 && scroll.position<=std::ceil(scroll.segments) && scroll.position==std::floor(scroll.position) &&
        movie.Number(pause_owner+".scrollMin",scroll.minimum) && movie.Number(pause_owner+".scrollMax",scroll.maximum) && scroll.maximum>scroll.minimum &&
        movie.Number(pause_owner+".scrollBarShiftPerScroll",scroll.shift) && scroll.shift>0 &&
        movie.Number(pause_menu+".scroller._y",scroll.thumb_y) && scroll.thumb_y>=scroll.minimum-.05 && scroll.thumb_y<=scroll.maximum+.05 &&
        movie.Number(pause_menu+".scroller._height",scroll.thumb_height) && scroll.thumb_height>0;
}
Target PauseControls(Movie& movie, Point point) {
    int frame,index;
    if (!PausePage(movie,frame,index)) return {};
    const auto target=[&](const char* name,int key) {
        Target result{pause_menu+name,{},{},-1,key};result.pause_frame=frame;result.pause_index=index;return result;
    };
    const auto hit=[&](double x,double y,double right,double bottom) {
        return Rectangle(movie,pause_menu,{{{x,y},{right,y},{right,bottom},{x,bottom}}},point);
    };
    // The header arrows and scrollbar are unnamed original bitmap shapes.
    if (hit(93.55,68.75,105.55,86.5)) return target(".@previous-tab",37);
    if (hit(1167,69,1179,86.75)) return target(".@next-tab",39);
    PauseScroll scroll;
    if (!ReadPauseScroll(movie,frame,index,scroll)) return {};
    if (hit(120.75,139.55,146.75,168.55)) return target(".@scroll-up",38);
    if (hit(119.75,558.55,145.75,587.55)) return target(".@scroll-down",40);
    if (hit(121.75,173.55,146.75,553.55)) {
        Point local;
        if (!LocalPoint(movie,pause_menu,point,local)) return {};
        auto result=target(".scroller",0);result.pause_scroll=true;
        const bool thumb=Rectangle(movie,pause_menu+".scroller",{{{4,0},{27,0},{27,32},{4,32}}},point);
        result.scroll_grab=thumb?local.y-scroll.thumb_y:scroll.thumb_height/2;
        return result;
    }
    return {};
}
bool DragPauseScroll(Movie& movie, const Target& target, Point point) {
    int frame,index; PauseScroll scroll; Point local;
    if (!PausePage(movie,frame,index) || frame!=target.pause_frame || index!=target.pause_index ||
        !ReadPauseScroll(movie,frame,index,scroll) || !LocalPoint(movie,pause_menu,point,local)) return false;
    const double y=std::clamp(local.y-target.scroll_grab,scroll.minimum,scroll.maximum);
    // Native scrolling can clamp the final fractional segment; use its live
    // thumb position so grabbing it never jumps, including after scrolling up.
    const double desired=y<=scroll.minimum?0:y>=scroll.maximum?std::ceil(scroll.segments):
        std::clamp(scroll.position+std::round((y-scroll.thumb_y)/scroll.shift),0.,std::ceil(scroll.segments));
    const double initial=scroll.position;
    const int direction=desired>scroll.position?1:-1;
    for (unsigned step=0;scroll.position!=desired && step<4096;++step) {
        const double previous=scroll.position;
        const int key=direction>0?40:38;
        const bool down=movie.Invoke("_root.player.MenuKeyDown",{Value::Number(key)});
        const bool up=movie.Invoke("_root.player.MenuKeyUp",{Value::Number(key)});
        if (!down || !up || !movie.Number(pause_owner+".currentScrollPos",scroll.position) || scroll.position!=previous+direction) return false;
    }
    if (initial!=scroll.position && Trace() && reports<256) {
        ++reports;LOGR("native mouse: pause-scroll frame=%d index=%d position=%.0f",frame,index,scroll.position);
    }
    return scroll.position==desired;
}
struct Item { const char* label; const char* clip; int depth = 0; };
Target Items(Movie& movie, Point point, const std::string& owner, const std::string& menu,
             const Item* items, size_t size, const std::string& update = {}, const char* asset = "", unsigned parent = 0) {
    if (!Shown(movie, menu)) return {};
    double count;
    if (!movie.Number(owner + ".m_FrameLabels.length", count) || count < 1 || count > 64) return {};
    for (int index = 0; index < int(count); ++index) {
        std::string label;
        if (!movie.Text(owner + ".m_FrameLabels." + std::to_string(index), label)) continue;
        for (size_t j = 0; j < size; ++j) {
            if (label != items[j].label) continue;
            std::string path = menu + "." + items[j].clip;
            bool resolved = true;
            if (items[j].depth) {
                // Exact TU82251848 adds16384 to AVM1 depths before display-list lookup.
                Value field;
                if (movie.Invoke(Canonical(movie, menu) + ".getInstanceAtDepth", {Value::Number(items[j].depth - 16384)}, &field) &&
                    field.type == 4 && (field.text.starts_with("_root") || field.text.starts_with("_level"))) path = std::move(field.text);
                else { path = menu + ".@depth" + std::to_string(items[j].depth); resolved = false; }
            }
            std::string text_menu = menu, text_name = items[j].clip;
            if (!items[j].depth && text_name.find('.') != std::string::npos) {
                const size_t dot = path.rfind('.'); text_menu = path.substr(0,dot); text_name = path.substr(dot+1);
            }
            const bool authored_main_label = std::string_view(asset) == "menuitems" && parent == 18;
            if ((resolved && !authored_main_label && Hit(movie, path, point)) || AuthoredText(movie, point, text_menu, asset, parent, text_name, items[j].depth))
                return {path, owner, update, index};
        }
    }
    return {};
}
template<size_t N> Target Items(Movie& movie, Point point, const std::string& owner, const std::string& menu,
                               const Item (&items)[N], const std::string& update = {}, const char* asset = "", unsigned parent = 0) {
    return Items(movie, point, owner, menu, items, N, update, asset, parent);
}
Target Prompts(Movie& movie, Point point, bool player, bool modal) {
    const std::string root = player ? "_root.player.c_Prompts.m_RootObject" : "_root.c_Prompts.m_RootObject";
    struct Prompt { const char* name; int key; uint16_t pulse = 0; };
    static constexpr Prompt prompts[] = {
        {"dialog.down_mid_prompt",13},{"dialog.down_prompt",13},{"dialog.upper_prompt",13},
        {"dialog.right_prompt",27},{"dialog.lower_prompt",27},{"dialog.right_mid_prompt",27},
        {"as_dialog.down_mid_prompt",13},{"as_dialog.down_prompt",13},{"as_dialog.upper_prompt",13},
        {"as_dialog.right_prompt",27},{"as_dialog.lower_prompt",27},{"as_dialog.right_mid_prompt",27},
        {"down_prompt",13},{"down_right_prompt",13},{"down_prompt_mid",13},{"right_prompt",27},
        {"up_prompt_mid",0,input::kY},{"up_prompt_left",0,input::kY},{"left_prompt_left",0,input::kX}
    };
    for (const auto& prompt : prompts) {
        if (modal && !std::string_view(prompt.name).starts_with("dialog.") && !std::string_view(prompt.name).starts_with("as_dialog.")) continue;
        const std::string path = root + "." + prompt.name;
        if (Hit(movie, path, point)) return {path, {}, {}, -1, prompt.key,prompt.pulse};
    }
    return {};
}
bool FirstGammaReady(Movie& movie) {
    const std::string option="_root.c_options_firstGamma",owner=option+".g_VideoOptions";
    const std::string holder="_root.firstGammaHolder_MC",screen=holder+".c_options_mc";
    Value object;double mode,settings,index;std::string label;
    // CleanUpFirstGammaScreen hides the holder before Term clears this owner.
    if (!movie.Get(holder,object) || object.type != 4 || !Shown(movie,holder) ||
        !movie.Get(screen,object) || object.type != 4 || !Shown(movie,screen) ||
        !movie.Get(option,object) || object.type != 4 || !Flag(movie,option+".m_bFirstGammaMenu") ||
        !movie.Get(owner,object) || object.type != 4) return false;
    return movie.Number(option+".generalFocus",mode) && movie.Number(option+".SETTINGS_MENUS",settings) && mode==settings &&
        movie.Number(owner+".m_nFocusIndex",index) && index==1 &&
        movie.Text(owner+".m_FrameLabels.1",label) && label=="firstGamma" && Shown(movie,option+".m_video");
}
Target FirstGamma(Movie& movie, Point point) {
    if (!FirstGammaReady(movie)) return {};
    const std::string owner="_root.c_options_firstGamma.g_VideoOptions",menu="_root.c_options_firstGamma.m_video";
    for (const auto& arrow : {std::pair{"arrow_l",37},std::pair{"arrow_r",39}})
        if (Hit(movie,menu+"."+arrow.first,point)) {
            Target target{menu+"."+arrow.first,owner,owner+".UpdateFocus",1,arrow.second};
            target.slider=true;return target;
        }
    if (TrackHit(movie,owner+".m_Gamma",point)) {
        Target target{menu+".gammaSlider",owner,owner+".UpdateFocus",1,0};
        target.slider=true;target.slider_object=owner+".m_Gamma";return target;
    }
    return {};
}
Target Options(Movie& movie, Point point, bool player, bool categories_only = false) {
    const std::string option = player ? "_root.player.c_Options" : "_root.c_options";
    Value owner;
    if (!movie.Get(option,owner) || owner.type != 4) return {};
    const std::string pc_menu = option + "._c2PcMenu";
    if (Flag(movie,option + "._c2PcReady")) {
        for (int i=0;i<4;++i)
            if (AuthoredText(movie,point,pc_menu,"options",131,"",37+i)) {
                Target target{pc_menu + ".@depth" + std::to_string(37+i),{}, {},i};
                target.options=option; target.option_tab=true; target.pc_option=i; return target;
            }
        const auto cheats=option+"._c2PcCheats";
        if(player&&AuthoredText(movie,point,cheats,"options",131,"",37)){
            Target target{cheats+".@depth37",{}, {},4};
            target.options=option;target.option_tab=true;target.pc_option=4;return target;
        }
        return {};
    }
    const std::string tabs = option + ".mainMenu_MC";
    if (!Shown(movie, tabs)) return {};
    static constexpr Item tab_items[] = {{"audio_menu","",33},{"video_menu","",34},{"controls_menu","",35},{"control_schemes","",36}};
    static constexpr Item ps3_items[] = {{"audio_menu","",27},{"video_menu","",28},{"controls_menu","",29}};
    const bool ps3 = Canonical(movie, tabs).find("PS3") != std::string::npos;
    Target tab = ps3 ? Items(movie, point, option + ".g_Menu", tabs, ps3_items, option + ".UpdateFocus", "options",138)
                     : Items(movie, point, option + ".g_Menu", tabs, tab_items, option + ".UpdateFocus", "options",131);
    if (tab) { tab.options = option; tab.option_tab = true; return tab; }
    if (categories_only || NativePcOptionsFocus(movie) >= 0) return {};
    struct Widget { const char* page; const char* menu; const char* label; const char* clip; int key; bool slider; unsigned parent; const char* control = ""; };
    static constexpr Widget widgets[] = {
        {"g_AudioOptions","m_audio","soundfx","sfxLArrow_MC",37,true,115}, {"g_AudioOptions","m_audio","soundfx","sfxRArrow_MC",39,true,115},
        {"g_AudioOptions","m_audio","music","musicLArrow_MC",37,true,115}, {"g_AudioOptions","m_audio","music","musicRArrow_MC",39,true,115},
        {"g_AudioOptions","m_audio","speechfx","speechLArrow_MC",37,true,115}, {"g_AudioOptions","m_audio","speechfx","speechRArrow_MC",39,true,115},
        {"g_AudioOptions","m_audio","soundfx","soundFXVolSlider",0,true,115,"m_SoundFXVol"}, {"g_AudioOptions","m_audio","music","musicVolSlider",0,true,115,"m_MusicVol"},
        {"g_AudioOptions","m_audio","speechfx","speechVolSlider",0,true,115,"m_SpeechVol"},
        {"g_AudioOptions","m_audio","soundfx","soundfx_txt",0,true,115}, {"g_AudioOptions","m_audio","music","music_txt",0,true,115},
        {"g_AudioOptions","m_audio","speechfx","speech_txt",0,true,115},
        {"g_VideoOptions","m_video","Base","arrow_l",37,true,50}, {"g_VideoOptions","m_video","Base","arrow_r",39,true,50},
        {"g_VideoOptions","m_video","Base","gammaSlider",0,true,50,"m_Gamma"},
        {"g_ControlOptions","m_controls","lookspeed","lookspeed.arrow_l",37,true,0}, {"g_ControlOptions","m_controls","lookspeed","lookspeed.arrow_r",39,true,0},
        {"g_ControlOptions","m_controls","lookspeed","lookspeed.lookSpeedSlider",0,true,0,"m_LookSpeed"},
        {"g_ControlOptions","m_controls","invertaxis","invertaxis",13,false,0}, {"g_ControlOptions","m_controls","crosshairs","crosshairs",13,false,0},
        {"g_ControlOptions","m_controls","subtitles","subtitles",13,false,0}, {"g_ControlOptions","m_controls","vibration","vibration",13,false,0},
        {"g_ControlOptions","m_controls","controlschemes","controlschemes",13,false,0}
    };
    for (const auto& widget : widgets) {
        const std::string owner = option + "." + widget.page, menu = option + "." + widget.menu;
        const Item item[] = {{widget.label, widget.clip}};
        const std::string update = owner + (std::string_view(widget.page) == "g_VideoOptions" ? ".UpdateFocus" : ".UpdateInteractiveState");
        Target result = Items(movie, point, owner, menu, item, update, "options",widget.parent);
        if (*widget.control && !result && Shown(movie,menu) && TrackHit(movie,owner + "." + widget.control,point)) {
            double count;
            if (movie.Number(owner + ".m_FrameLabels.length",count) && count > 0 && count <= 64)
                for (int i=0; i<int(count); ++i) {
                    std::string label;
                    if (movie.Text(owner + ".m_FrameLabels." + std::to_string(i),label) && label == widget.label) {
                        result = {menu + "." + widget.clip,owner,update,i}; break;
                    }
                }
        }
        if (result) {
            result.options = option; result.key = widget.key; result.slider = widget.slider;
            if (*widget.control) result.slider_object = owner + "." + widget.control;
            return result;
        }
    }
    return {};
}
Target Difficulty(Movie& movie, Point point) {
    const std::string owner = "_root.g_SingleMenu", menu = owner + ".difficultyMenu_Ref";
    if (!Flag(movie, owner + ".m_bChoosingDifficulty") || !Shown(movie, menu)) return {};
    static constexpr Item items[] = {{"easy","easy_Txt"},{"normal","medium_Txt"},{"dev","devChallenge_Txt"},{"fps","fps_Txt"}};
    double count;
    if (!movie.Number(owner + ".m_DifficultyFrames.length", count) || count < 1 || count > 4) return {};
    for (int i = 0; i < int(count); ++i) {
        std::string label;
        if (!movie.Text(owner + ".m_DifficultyFrames." + std::to_string(i), label)) continue;
        for (const auto& item : items) if (label == item.label &&
            (Hit(movie, menu + "." + item.clip, point) || AuthoredText(movie, point, menu,"main",1035,item.clip))) {
            Target target{menu + "." + item.clip, owner, {}, i};
            target.focus_field = "m_CurDiffSelected"; target.frame_clip = menu; target.frame_label = label;
            return target;
        }
    }
    return {};
}
Target StackList(Movie& movie, Point point, const std::string& owner, unsigned parent, const char* field) {
    double count,first,maximum;
    if (!movie.Number(owner + ".m_Fields.m_CurNumVisible",count) || count < 0 || count > 64 || count != std::floor(count) ||
        !movie.Number(owner + ".m_nFirstDisplayed",first) || first < 0 || first > 2147483647-count || first != std::floor(first) ||
        !movie.Number(owner + ".m_nMaxIndex",maximum) || maximum < 0 || maximum > 2147483647 || maximum != std::floor(maximum)) return {};
    for (int i = 0; i < int(count) && first+i < maximum; ++i) {
        const std::string row = owner + ".m_Fields.m_MC." + std::to_string(i);
        if (AuthoredText(movie,point,row,"main",parent,field)) {
            Target target{row + "." + field,owner,{},int(first)+i};
            target.focus_field.clear(); target.after_focus = {"updateScrollbar"}; return target;
        }
    }
    return {};
}
struct ExtrasScroll {
    std::string owner, bar;
    double count, index, top, shift, thumb_y;
};
bool ReadExtrasScroll(Movie& movie, Context context, ExtrasScroll& scroll) {
    if (context!=Context::Achievements && context!=Context::Unlockables) return false;
    if (context==Context::Unlockables && Flag(movie,"_global.CUnlockablesMenu.m_bIsFullscreen")) return false;
    scroll.owner=context==Context::Achievements?"_root.g_AchievementsMenu":"_root.g_UnlockablesMenu";
    Value owner;
    if (!movie.Get(scroll.owner,owner) || owner.type!=4) return false;
    scroll.bar=Canonical(movie,scroll.owner+".scrollbar_MC");
    // Both list classes retain this real sprite1105. Check liveness before
    // querying a possibly retained, removed MovieClip for visibility.
    if (!movie.LiveClip(scroll.bar) || !Shown(movie,scroll.bar) ||
        !movie.LiveClip(scroll.bar+".scrollThumb_MC") || !Shown(movie,scroll.bar+".scrollThumb_MC")) return false;
    return movie.Number(scroll.owner+".m_nMaxIndex",scroll.count) && scroll.count>=1 && scroll.count<=2147483647 && scroll.count==std::floor(scroll.count) &&
        movie.Number(scroll.owner+".m_nIndex",scroll.index) && scroll.index>=0 && scroll.index<scroll.count && scroll.index==std::floor(scroll.index) &&
        movie.Number(scroll.owner+".ScrollTrackTop_Num",scroll.top) &&
        movie.Number(scroll.owner+".scrollSpeed_Num",scroll.shift) && scroll.shift>0 &&
        std::isfinite(scroll.top+(scroll.count-1)*scroll.shift) &&
        movie.Number(scroll.bar+".scrollThumb_MC._y",scroll.thumb_y);
}
bool SameExtrasScroll(Movie& movie, Context context, const Target& target, ExtrasScroll& scroll) {
    return ReadExtrasScroll(movie,context,scroll) && scroll.owner==target.owner &&
        scroll.bar==target.list_bar && scroll.count==target.list_count;
}
Target ExtrasControls(Movie& movie, Point point, Context context) {
    ExtrasScroll scroll;
    if (!ReadExtrasScroll(movie,context,scroll)) return {};
    const auto hit=[&](const char* child) {return movie.LiveClip(scroll.bar+child)&&Hit(movie,scroll.bar+child,point);};
    const auto target=[&](const char* child,int key) {
        Target result{scroll.bar+child,scroll.owner,{},-1,key};
        result.list_bar=scroll.bar;result.list_count=int(scroll.count);return result;
    };
    if (hit(".scrollUpArrow_MC")) return target(".scrollUpArrow_MC",38);
    const bool thumb=hit(".scrollThumb_MC");
    // Native depths put Up13 above Thumb11 above Down9. Their bounds overlap
    // at the end stops, so the visible thumb must win over the lower arrow.
    if (!thumb && hit(".scrollDownArrow_MC")) return target(".scrollDownArrow_MC",40);
    if (thumb || hit(".scrollableTrack_MC")) {
        Point local;
        if (!LocalPoint(movie,scroll.bar,point,local)) return {};
        auto result=target(".scrollThumb_MC",0);result.list_scroll=true;
        // Thumb sprite1104 is centered vertically (bounds -16..16).
        result.scroll_grab=thumb?local.y-scroll.thumb_y:0;
        return result;
    }
    return {};
}
bool DragExtrasScroll(Movie& movie, Context context, const Target& target, Point point) {
    ExtrasScroll scroll;Point local;
    if (!SameExtrasScroll(movie,context,target,scroll) || !LocalPoint(movie,scroll.bar,point,local)) return false;
    const double y=local.y-target.scroll_grab;
    // The authored initial thumb precedes its first update by1.2px. Preserve
    // its actual grab position rather than snapping on mouse-down.
    if (std::abs(y-scroll.thumb_y)<0.00001) return true;
    // Native updateScrollbar uses index * pitch with NumValues as denominator,
    // not firstDisplayed or a count-1 stretch to the full track length.
    const int index=int(std::clamp(std::round((y-scroll.top)/scroll.shift),0.,scroll.count-1));
    Target selection=target;selection.index=index;selection.focus_field.clear();
    selection.after_focus={"updateScrollbar"};
    if (context==Context::Achievements) selection.after_focus.insert(selection.after_focus.end(),{"UpdateToolTip","ShowPopup"});
    double actual;
    return Focus(movie,selection) && movie.Number(scroll.owner+".m_nIndex",actual) && actual==index;
}
#include "native_mouse_multiplayer.inl"

bool Modal(Movie& movie, bool player, Context context) {
    const std::string prefix = player ? "_root.player" : "_root";
    bool modal = Flag(movie, prefix + (player ? ".objGlobalEvents" : ".objMonolithGlobalEvents") + ".m_bMessageBoxEnabled");
    const std::string prompts = prefix + ".c_Prompts.m_RootObject";
    for (const char* dialog : {"dialog", "as_dialog"})
        for (const char* field : {"down_mid_prompt","down_prompt","upper_prompt","right_prompt","lower_prompt","right_mid_prompt"})
            modal |= Shown(movie, prompts + "." + dialog + "." + field);
    if (context == Context::Single) modal |= Flag(movie, "_root.g_SingleMenu.m_bIsOverwriteDialogUp");
    if (context == Context::Pause) modal |= Flag(movie, "_root.player.g_PauseMenu.m_bIsConfirmBoxEnabled");
    if (context == Context::Main || context == Context::MainFilters)
        for (const char* flag : {"m_bIsMessageBoxVisible","m_bIsQueryDialogUp","m_bIsNoInternetDialogUp","m_bQueryingMPAllowed","m_bIsJoining"})
        modal |= Flag(movie,std::string("_root.g_MainMenu.") + flag);
    if (context == Context::FightClub) modal |= Flag(movie,"_root.g_FightClubMenu.m_bMessageBoxActive");
    if (context == Context::Multiplayer) modal |= Flag(movie,"_root.g_MultiMenu.m_bIsMessageBoxVisible");
    if (context == Context::PlayerLobby || context == Context::PlayerPostLobby || context == Context::PlayerPauseLobby) {
        const std::string owner = context == Context::PlayerPostLobby ? "_root.player.g_PostGameLobbyMenu" : "_root.player.g_LobbyMenu";
        modal |= Flag(movie,owner + ".m_bIsConfirmBoxEnabled") || Flag(movie,owner + ".m_bNotEnoughPlayersMessageBoxActive");
    }
    modal |= MultiplayerModal(movie,context);
    return modal;
}
Target Find(Movie& movie, Point point, bool player) {
    const Context context = ActiveContext(movie,player);
    const bool modal = Modal(movie,player,context);
    // Host PC pages share the native right-hand category strip. Pointer
    // passthrough may select that strip only; hidden original widgets and
    // prompts behind the PC content never receive input. Native modals win.
    if (PcSettingsOpen() && !modal) return context == Context::Options ? Options(movie,point,player,true) : Target{};
    if (auto target = Prompts(movie, point, player, modal)) return target;
    if (modal) return {};
    const std::string tutorial = "_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt";
    if (player && Shown(movie, tutorial)) {
        if (Hit(movie, tutorial, point) || AuthoredText(movie,point,
            "_root.player.c_PlayerTutorialScreen.tutorial_m_cont","player_tutorialscreen",125,"",20))
            return {tutorial, {}, {}, -1, 0, input::kB};
        return {};
    }
    const std::string start = "_root.c_Prompts.m_RootObject.start_m";
    if (!player && ((mem::IsCommitted(0x829361D8) && kernel::R8(0x829361D8)) || Shown(movie, start)))
        return {start, {}, {}, -1, 0, input::kStart};
    if (context == Context::Options) return Options(movie,point,player);
    if (context == Context::FirstGamma) return FirstGamma(movie,point);
    if (context == Context::Multiplayer || context == Context::XboxLive || context == Context::SystemLink || context == Context::Ranked)
        return MultiplayerRows(movie,point,context);
    if (context == Context::PlayerTeam || context == Context::PlayerModel || context == Context::PlayerLoadout)
        return MultiplayerSelection(movie,point,context);
    if (context == Context::PlayerLobby || context == Context::PlayerPostLobby || context == Context::PlayerPauseLobby)
        return LobbyRows(movie,point,context == Context::PlayerLobby ? 0 : context == Context::PlayerPostLobby ? 1 : 2);
    if (context == Context::Create) return CreateRows(movie,point);
    if (context == Context::FailedSelect) {
        static constexpr Item rows[] = {{"reload","",2},{"loadSave","",3},{"leaveGame","",4}};
        return Items(movie,point,"_root.player.g_FailedSelectMenu","_root.player.g_FailedSelectMenu.m_mcMenu",rows,{},"player_menus",518);
    }
    if (context == Context::Join) {
        if (auto target = JoinFilters(movie,point)) return target;
        return JoinServerRows(movie,point);
    }
    if (context == Context::MainFilters) return FilterRows(movie,point,"_global.CMainMenu.m_FilterScreen",522);
    if (context == Context::Unlockables) {
        if (Flag(movie,"_global.CUnlockablesMenu.m_bIsFullscreen")) return {"unlockables-fullscreen",{},{},-1,27};
        if (auto target=ExtrasControls(movie,point,context)) return target;
        return StackList(movie,point,"_root.g_UnlockablesMenu",312,"name_txt");
    }
    if (context == Context::Achievements) {
        if (auto target=ExtrasControls(movie,point,context)) return target;
        Target target = StackList(movie,point,"_root.g_AchievementsMenu",372,"item_txt");
        if (target) { target.key = 0; target.after_focus = {"updateScrollbar","UpdateToolTip","ShowPopup"}; }
        return target;
    }
    if (context == Context::Difficulty) {
        static constexpr Item difficulty[] = {{"easy","easy_Txt"},{"normal","medium_Txt"},{"dev","devChallenge_Txt"},{"fps","fps_Txt"}};
        return Items(movie,point,"_root.g_DifficultyMenu","_root.g_DifficultyMenu.m_mcMenu",difficulty,{},"main",1035);
    }
    if (context == Context::FightClub) {
        const std::string menu = "_root.g_FightClubMenu.m_mcMenu";
        for (const auto& [name,key] : {std::pair{"select_l",37},std::pair{"select_r",39}})
            if (Hit(movie,menu + "." + name,point)) return {menu + "." + name,{},{},-1,key};
        if (AuthoredText(movie,point,menu + ".arenaName_MC","main",1076,"arena_name_txt2")) return {menu + ".arenaName_MC",{},{},-1,13};
        return {};
    }
    if (context == Context::Single) {
        if (Flag(movie, "_root.g_SingleMenu.m_bChoosingDifficulty")) return Difficulty(movie, point);
        for (const auto& [name,key] : {std::pair{"prevMap_m",37},std::pair{"nextMap_m",39}}) {
            const std::string path = "_root.g_SingleMenu.singlePScreen_Ref." + std::string(name);
            if (Hit(movie,path,point)) return {path,{},{},-1,key};
        }
        static constexpr Item single[] = {{"continue","",33},{"replay","",34},{"newgame","",27},{"replayonly","",27}};
        return Items(movie, point, "_root.g_SingleMenu", "_root.g_SingleMenu.m_mcMenu", single, {}, "main",1030);
    }
    if (context == Context::Main) {
        // Outer newMenuItem bounds include animated masks/art overlapping other
        // rows. Only its actual localized label is a selectable hit region.
        static constexpr Item main[] = {{"singleplayer","Main_SinglePlayer_MC.baseText_MC.label_Txt"},{"multiplayer","Main_MultiPlayer_MC.baseText_MC.label_Txt"},
            {"instantaction","Main_InstantAction_MC.baseText_MC.label_Txt"},{"fightclub","Main_FightClub_MC.baseText_MC.label_Txt"},{"options","Main_Options_MC.baseText_MC.label_Txt"},
            {"extras","Main_Extras_MC.baseText_MC.label_Txt"},{"customlevel","Main_CustomLevel_MC.baseText_MC.label_Txt"},{"exit","Main_Exit_MC.baseText_MC.label_Txt"}};
        return Items(movie, point, "_root.g_MainMenu", "_root.g_MainMenu.m_mcMenu", main,{},"menuitems",18);
    }
    if (context == Context::Extras) {
        static constexpr Item extras[] = {{"achievements","Host_txt"},{"unlockables","Join_txt"}};
        return Items(movie, point, "_root.g_ExtrasScreen", "_root.g_ExtrasScreen.m_mcMenu", extras, {}, "main",907);
    }
    if (context == Context::Pause) {
        if (auto target=PauseControls(movie,point)) return target;
        static constexpr Item pause[] = {{"resume","resume_txf"},{"checkpoint","checkpoint_txf"},{"restart","restart_txf"},
            {"options","options_txf"},{"quit","quit_txf"},{"exit","exit_txf"}};
        if (auto target = Items(movie, point, "_root.player.g_PauseMenu", "_root.player.g_PauseMenu.m_mcMenu", pause, {}, "player_menus",424)) { target.pause_row=true; return target; }
        static constexpr Item tabs[] = {{"upgrades","",1},{"forensics","",7},{"advanced","",13},{"combos","",19},
            {"resume","paused_txf"},{"checkpoint","paused_txf"},{"restart","paused_txf"}};
        if (auto target = Items(movie, point, "_root.player.g_PauseMenu", "_root.player.g_PauseMenu.m_mcMenu.menuTabs", tabs, {}, "player_menus",195)) { target.key = 0; return target; }
    }
    return {};
}
}

bool CanActivateMainMenu(gfx::Movie& movie) {
    using namespace mouse_menu;
    // Retained frontend aliases also draw during gameplay. Use the title's
    // authoritative frontend/loading/attract state before traversing owners.
    if (!movie || !mem::IsCommitted(0x82936328) || kernel::R32(0x82936328) != 1 ||
        !mem::IsCommitted(0x829363E4) || kernel::R8(0x829363E4) ||
        !mem::IsCommitted(0x829361D8) || kernel::R8(0x829361D8) ||
        ActiveContext(movie,false) != Context::Main || !Flag(movie,"_root.allowUserInput") ||
        !Shown(movie,"_root.Menu_main_m.StartMenuText") || Modal(movie,false,Context::Main)) return false;
    return true;
}

bool CanActivateMultiplayerMenu(gfx::Movie& movie) {
    using namespace mouse_menu;
    if (!movie || !mem::IsCommitted(0x82936328) || kernel::R32(0x82936328) != 1 ||
        !mem::IsCommitted(0x829363E4) || kernel::R8(0x829363E4) ||
        !mem::IsCommitted(0x829361D8) || kernel::R8(0x829361D8) ||
        ActiveContext(movie,false) != Context::Multiplayer || !Flag(movie,"_root.allowUserInput") ||
        !Shown(movie,"_root.Menu_main_m.multiMenuS1_MC.theMenu_MC") || Modal(movie,false,Context::Multiplayer)) return false;
    return true;
}

void RefreshPlayerMenuInput(gfx::Movie& movie) {
    if (!movie) return;
    const auto context=mouse_menu::ActiveContext(movie,true);
    const bool visible=movie.Visible("_root.player.c_PlayerMenus");
    const bool active=context != mouse_menu::Context::Other && visible;
    ObservePlayerMenu(movie.Object(),active);
    RefreshGameplayInput();
}

void ProcessMenuMouse(gfx::Movie& movie) {
    using namespace mouse_menu;
    if (!movie) return;
    // Imported assets draw as separate movies. Only the owning shell/player
    // movie consumes events; unrelated HUD components must not steal the queue.
    double frame = 0;
    const bool player = movie.Visible("_root.player.c_Prompts") ||
        movie.Visible("_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt") ||
        (movie.Visible("_root.player") && ActiveContext(movie,true) != Context::Other);
    const bool main = !player && (movie.Number("_root.Menu_main_m._currentframe", frame) ||
        (ActiveContext(movie,false) == Context::FirstGamma && FirstGammaReady(movie)));
    RefreshPlayerMenuInput(movie);
    if (!main && !player) {
        if (state.movie==movie.Object() && !state.pressed.list_bar.empty()) state.pressed={};
        return;
    }
    auto batch = ConsumeMenuMouseEvents();
    const bool intro = main && frame == 1 && SkipIntroEnabled() && FullscreenVideoActive() && !RexLivelessInputHeld();
    // Direct GFx mouse focus/activation bypasses the native action handler
    // 8234EB10, which restarts the attract timer through 8234DF48. Use that
    // same timer for real PC activity, before deferred hover is added below.
    // The menu lives at InterfaceMgr+8; retained movie aliases during gameplay,
    // fullscreen videos, loading and an already playing attract movie do not.
    if (main && (batch.activity || intro) && mem::IsCommitted(0x82936328) && kernel::R32(0x82936328) == 1 &&
        mem::IsCommitted(0x829363E4) && !kernel::R8(0x829363E4) &&
        mem::IsCommitted(0x829361D8) && !kernel::R8(0x829361D8) &&
        mem::IsCommitted(0x829361E8) && !kernel::R8(0x829361E8)) {
        if (batch.activity) movie.Native(0x8234DF48,{0x82935E68});
        // main.gfx HandleKeyDown (0x1288B) advances only SPLASHSCREEN on
        // frame 1. Dispatch now so no pending button can accept the title.
        Value current;
        if (intro && movie.Invoke("_root.GetCurrentMenu",{},&current) && current.type == 3 && current.number == 0) {
            movie.Invoke("_root.HandleKeyDown",{Value::Number(13)});
            return;
        }
    }
    static thread_local unsigned context_reports = 0;
    if (Trace() && !batch.events.empty() && context_reports < 64) {
        ++context_reports;
        LOGR("native mouse: batch movie=%08X player=%u context=%u events=%u generation=%llu",
            movie.Object(),player,unsigned(ActiveContext(movie,player)),unsigned(batch.events.size()),
            static_cast<unsigned long long>(batch.generation));
    }
    // Multiple wrappers for the main movie draw each frame. An idle alias must
    // not cancel the owner's mouse-down or consume its deferred hover catch-up.
    if (batch.events.empty() && batch.generation == state.generation && state.movie != movie.Object()) return;
    if (batch.generation != state.generation || state.movie != movie.Object()) {
        state = {}; state.generation = batch.generation; state.movie = movie.Object();
    }
    const auto active = ActiveContext(movie,player);
    const bool modal = !batch.events.empty() || !state.pressed.list_bar.empty() ? Modal(movie,player,active) : state.modal;
    if (state.context >= 0 && (state.context != int(active) || state.modal != modal)) {
        state.pressed = {}; state.hovered = {}; state.right = false; state.wheel = 0;
    }
    state.context = int(active); state.modal = modal;
    if (!state.pressed.list_bar.empty()) {
        ExtrasScroll scroll;
        if (modal || PcSettingsOpen() || !SameExtrasScroll(movie,active,state.pressed,scroll)) state.pressed={};
    }
    if (MenuButtonPending()) {
        for (const auto& event : batch.events) {
            if (event.kind != MenuMouseKind::Move) continue;
            state.last = event; state.last.kind = MenuMouseKind::Move;
            state.catch_up = true;
        }
        state.pressed = {}; state.right = false;
        return;
    }
    if (state.catch_up) {
        batch.events.insert(batch.events.begin(), state.last);
        state.catch_up = false;
    }
    for (const auto& event : batch.events) {
        if (event.generation != batch.generation) continue;
        state.last = event; state.last.kind = MenuMouseKind::Move;
        Point point;
        if (!Stage(event, point)) { state.pressed = {}; state.hovered = {}; state.right = false; continue; }
        if ((event.kind == MenuMouseKind::Move || event.kind == MenuMouseKind::LeftDown) && ActiveContext(movie,player) == Context::Options &&
            !Modal(movie,player,Context::Options) && NativeMergedOptionsReady(movie) && !PcSettingsOpen() &&
            ActivatePcSettingsAt(float(point.x),float(point.y))) {
            state.pressed = {}; state.right = false;
            return; // Further pointer interaction is now owned by the host editor.
        }
        if (!state.pressed.slider_object.empty() && (event.kind == MenuMouseKind::Move || event.kind == MenuMouseKind::LeftUp)) {
            const auto context = ActiveContext(movie,player);
            if ((context != Context::Options && context != Context::FirstGamma) || Modal(movie,player,context) ||
                (context == Context::FirstGamma && !FirstGammaReady(movie))) { state.pressed = {}; continue; }
            Drag(movie,state.pressed,point);
            if (event.kind == MenuMouseKind::LeftUp) state.pressed = {};
            continue;
        }
        if (state.pressed.pause_scroll && (event.kind == MenuMouseKind::Move || event.kind == MenuMouseKind::LeftUp)) {
            if (ActiveContext(movie,player)!=Context::Pause || Modal(movie,player,Context::Pause) || PcSettingsOpen() ||
                Shown(movie,"_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt") ||
                !DragPauseScroll(movie,state.pressed,point) || event.kind==MenuMouseKind::LeftUp) state.pressed={};
            continue;
        }
        if (state.pressed.list_scroll && (event.kind == MenuMouseKind::Move || event.kind == MenuMouseKind::LeftUp)) {
            const auto context=ActiveContext(movie,player);
            if (Modal(movie,player,context) || PcSettingsOpen() || !DragExtrasScroll(movie,context,state.pressed,point) ||
                event.kind==MenuMouseKind::LeftUp) state.pressed={};
            continue;
        }
        const Target target = Find(movie, point, player);
        if (event.kind == MenuMouseKind::Move && target.pc_option >= 0 && PcSettingsOpen()) {
            const int current = NativePcOptionsFocus(movie);
            if (current >= 0 && current != target.pc_option && ClosePcSettingsForNativeMenu(true)) {
                state.pressed = {}; state.right = false;
                if (Focus(movie,target)) state.hovered = target;
                return; // The next body hover activates the newly selected preview.
            }
        }
        if (Trace() && reports < 256 && (!(target == state.hovered) || event.kind == MenuMouseKind::LeftUp)) {
            ++reports;
            LOGR("native mouse: movie=%08X player=%u event=%u point=(%.1f,%.1f) target=%s owner=%s index=%d key=%d pulse=%04X",
                movie.Object(), player, unsigned(event.kind), point.x, point.y, target.path.c_str(), target.owner.c_str(), target.index, target.key, target.pulse);
        }
        bool focus_ok = true;
        if (event.kind == MenuMouseKind::Move || event.kind == MenuMouseKind::LeftDown) {
            focus_ok = Focus(movie,target);
            if (focus_ok) state.hovered = target;
        }
        if (event.kind == MenuMouseKind::LeftDown) {
            state.pressed = focus_ok ? target : Target{};
            if (focus_ok && !target.slider_object.empty()) Drag(movie,target,point);
            if (focus_ok && target.pause_scroll && !DragPauseScroll(movie,target,point)) state.pressed={};
            if (focus_ok && target.list_scroll && !DragExtrasScroll(movie,ActiveContext(movie,player),target,point)) state.pressed={};
        }
        if (event.kind == MenuMouseKind::LeftUp) {
            if (target && target == state.pressed) {
                const bool category = target.option_tab && !target.options.empty();
                const bool allowed = !category || !PcSettingsOpen() || ClosePcSettingsForNativeMenu();
                if (allowed && Focus(movie, target)) {
                    if (target.pc_option >= 0) {
                        state.pressed = {}; state.right = false;
                        return; // A category click selects its preview, never enters editing.
                    }
                    if (target.pulse) PulseMenuButton(target.pulse); else Key(movie, player, target.key);
                }
            }
            state.pressed = {};
        }
        if (event.kind == MenuMouseKind::RightDown) state.right = true;
        if (event.kind == MenuMouseKind::RightUp && state.right) {
            state.right = false;
            if (PcSettingsOpen() && !Modal(movie,player,ActiveContext(movie,player))) continue;
            if (player && Shown(movie, "_root.player.c_PlayerTutorialScreen.tutorial_m_cont.b_prompt")) PulseMenuButton(input::kB);
            else Key(movie, player, 27);
        }
        if (event.kind == MenuMouseKind::Wheel) {
            if (PcSettingsOpen() && !Modal(movie,player,ActiveContext(movie,player))) continue;
            if (target.slider && !Focus(movie,target)) continue;
            state.wheel += std::clamp(event.wheel, -1200, 1200);
            while (std::abs(state.wheel) >= 120) {
                const bool up = state.wheel > 0;
                Key(movie, player, target.slider ? (up ? 39 : 37) : (up ? 38 : 40));
                state.wheel += up ? -120 : 120;
            }
        }
        if (MenuButtonPending()) {
            // Native activation runs on its normal update, after this draw.
            // Keep the selected row stable until that tap and release finish.
            state.pressed = {}; state.right = false;
            state.catch_up = event.kind != MenuMouseKind::Wheel;
            for (const auto& remaining : batch.events) {
                if (remaining.sequence > event.sequence && remaining.kind == MenuMouseKind::Move) {
                    state.last = remaining; state.last.kind = MenuMouseKind::Move;
                    state.catch_up = true;
                }
            }
            break;
        }
    }
}
}
