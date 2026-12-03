#include "quit_hooks.h"
#include "main_menu_availability.h"
#include "menu_mouse_hooks.h"
#include "native_gfx.h"
#include "common/settings_menu.h"
#include "options_bridge.h"
#include "text_language.h"
#include "common/ui_text.h"
#include <array>

PPC_EXTERN_FUNC(__imp__sub_8221A630);

namespace condemned2 {
namespace {
using gfx::Movie;
using gfx::Value;
constexpr const char* owner = "_root.g_MainMenu";
constexpr const char* menu = "_root.Menu_main_m.StartMenuText";
constexpr const char* row = "_root.Menu_main_m.StartMenuText.Main_Exit_MC";
const std::string labels = std::string(owner) + ".m_FrameLabels";
const std::string ready = std::string(owner) + "._c2DesktopQuitReady";
const std::string attempts = std::string(owner) + "._c2DesktopQuitAttempts";
constexpr const char* tooltip = "_root.c_Prompts.m_RootObject.toolTip";

bool Boolean(Movie& movie, const std::string& path) {
    Value value;
    return movie.Get(path,value,18) && value.type == 2 && value.number != 0;
}
bool Installed(Movie& movie) {
    double count; std::string label;
    return Boolean(movie,ready) && movie.Number(labels + ".length",count) && count == 7 &&
        movie.Text(labels + ".6",label) && label == "exit";
}
bool Focused(Movie& movie) {
    double focus;
    return Installed(movie) && movie.Number(std::string(owner) + ".m_nFocusIndex",focus) && focus == 6;
}
bool Install(Movie& movie) {
    double count, tries = 0;
    if (!movie.Number(labels + ".length",count) || count != 6) return false;
    constexpr std::array stock{"singleplayer","multiplayer","instantaction","fightclub","options","extras"};
    for (size_t i = 0; i < stock.size(); ++i) {
        std::string label;
        if (!movie.Text(labels + "." + std::to_string(i),label) || label != stock[i]) return false;
    }
    movie.Number(attempts,tries);
    if (tries >= 3 || !movie.Set(attempts,Value::Number(tries+1))) return false;
    Value depth, attached;
    if (!movie.Invoke(std::string(menu) + ".getNextHighestDepth",{},&depth) || depth.type != 3 ||
        !std::isfinite(depth.number) || depth.number < 0 || depth.number > 1048575 ||
        !movie.Invoke(std::string(menu) + ".attachMovie",
            {Value::String("menuItem_MC"),Value::String("Main_Exit_MC"),depth},&attached) ||
        attached.type != 4 || (!attached.text.starts_with("_level") && !attached.text.starts_with("_root")) ||
        !attached.text.ends_with(".Main_Exit_MC")) {
        LOGR("native quit: original menu row attachment unavailable (attempt %.0f)",tries+1);
        return false;
    }
    // Reuse the original exported row and the hidden CustomLevel row's exact
    // position, keeping the stock59.4 spacing immediately after Extras.
    bool ok = movie.Set(std::string(row) + "._visible",Value::Bool(false)) &&
        movie.Set(std::string(row) + "._x",Value::Number(130.05)) &&
        movie.Set(std::string(row) + "._y",Value::Number(376.15)) &&
        movie.Set(std::string(row) + ".theLabel",Value::String("Quit to Desktop"));
    for (const char* field : {".baseText_MC.label_Txt.text",".degradedText_1_MC.mask_Txt.text",".degradedText_2_MC.mask_Txt.text"})
        if (ok) ok = movie.Set(std::string(row) + field,Value::String("Quit to Desktop"));
    std::string frame_name;
    ok = ok && movie.Text(std::string(row) + ".m_sFrameName",frame_name) && frame_name == "exit" &&
        movie.Set(labels + ".6",Value::String("exit")) && movie.Set(labels + ".length",Value::Number(7)) &&
        movie.Set(ready,Value::Bool(true)) && Installed(movie) && movie.Set(std::string(row) + "._visible",Value::Bool(true));
    if (!ok) {
        movie.Set(ready,Value::Bool(false));
        movie.Set(labels + ".length",Value::Number(6));
        movie.Set(std::string(row) + "._visible",Value::Bool(false));
        movie.Invoke(std::string(row) + ".removeMovieClip",{});
        LOGR("native quit: row initialization rolled back (attempt %.0f)",tries+1);
        return false;
    }
    LOGR("native quit: installed original menuItem_MC, label=Quit to Desktop, index=6");
    return true;
}
}

void UpdateMainMenuQuit(gfx::Movie& movie) {
    UpdateMainMenuAvailability(movie);
    if (!CanActivateMainMenu(movie)) return;
    if (!Installed(movie) && !Install(movie)) return;
    for(const char* field:{".theLabel",".baseText_MC.label_Txt.text",".degradedText_1_MC.mask_Txt.text",".degradedText_2_MC.mask_Txt.text"}){
        std::string text;const char* caption=UiText("Quit to Desktop",NativeTextLanguage());
        if(movie.Text(std::string(row)+field,text)&&text!=caption)movie.Set(std::string(row)+field,Value::String(caption));
    }
    if (Focused(movie)) {
        // Native RespondToInput can overwrite the tooltip while focus stays6.
        // Inspect the actual field, preserving already-correct text unchanged.
        std::string text;
        // This host-added row uses literal text, like its label and the custom
        // Options captions. The GFx '#...' token is not a native database ID.
        const char* caption = UiText("Quit to the desktop",NativeTextLanguage());
        if (movie.Text(std::string(tooltip) + ".txt.text",text) &&
            (!movie.Visible(tooltip) || text != caption))
            movie.Invoke("_root.c_Prompts.displayToolTip",{Value::Bool(true),Value::String(caption)});
    }
}

bool HandleMainMenuQuit(gfx::Movie& movie) {
    if (!CanActivateMainMenu(movie) || !Focused(movie)) return false;
    const bool posted = RequestDesktopQuit();
    LOGR("native quit: Exit Enter consumed, desktop close posted=%u",posted);
    // A failed host post must not fall through to retail index6 Custom Levels.
    return true;
}
}

// Exact TU native key event5 wrapper. Live keyboard Down40/Enter13 and the
// mouse-generated pad tap use this route before main.as calls HandleKeyDown.
PPC_FUNC(sub_8221A630) {
    condemned2::gfx::Movie options_movie(ctx,uint32_t(ctx.r[3]));
    if (options_movie && condemned2::HandleNativeOptionsKey(options_movie,uint32_t(ctx.r[4]))) { ctx.r[3]=1; return; }
    if (options_movie && condemned2::HandleUnavailableMainMenuKey(options_movie,uint32_t(ctx.r[4]))) { ctx.r[3]=1; return; }
    if (uint32_t(ctx.r[4]) == 13) {
        condemned2::gfx::Movie movie(ctx,uint32_t(ctx.r[3]));
        if (movie && condemned2::HandleMainMenuQuit(movie)) { ctx.r[3] = 1; return; }
    }
    __imp__sub_8221A630(ctx,base);
}
