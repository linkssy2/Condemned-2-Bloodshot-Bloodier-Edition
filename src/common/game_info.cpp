#include "app/app.h"
#include "input.h"
#include "settings_menu.h"
#include "rexliveless.h"
#include "graphics_settings.h"
#include "afterimage_shader.h"
#include "pc_save.h"
#include "view_settings.h"
#include "save_history.h"
#include "../game/save_storage.h"

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Condemned 2 Bloodshot: Bloodier Edition", // window and splash
    .short_title = L"Condemned2",               // message boxes
    .name = L"Condemned2",                      // window classes, crash dumps, handover event
    .log = "condemned2",                        // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xex with its folders beside it.",
    .images = {{"default.xex", "Condemned2"}},  // each recompiled xex and its exe, for title launches
    .options = {{"flashlight_shadows", &condemned2::gFlashlightShadows, nullptr}, {"motion_blur", &condemned2::gMotionBlur, nullptr}, {"film_grain", &condemned2::gFilmGrain, nullptr}, {"ragdoll_changes", &condemned2::gRagdollChanges, nullptr}, {"show_fps", &condemned2::gShowFps, nullptr}, {"ambient_occlusion", nullptr, &condemned2::gAmbientOcclusion}},
    .load = [](const void* table) { condemned2::LoadInputSettings(table); condemned2::LoadViewSettings(table); condemned2::SetAmbientOcclusionQuality(condemned2::AmbientOcclusionQuality()); condemned2::SetRagdollChangesEnabled(condemned2::gRagdollChanges); condemned2::SetFlashlightShadowsEnabled(condemned2::gFlashlightShadows); },
    .save = [](void* table) { condemned2::SaveInputSettings(table); condemned2::SaveViewSettings(table); },
    // This TU keeps its camera and GFx stage at 16:9 even in SD video mode.
    // Preserve its proportions on every display, including legacy aspect=4:3 settings.
    .init = [] {
        if (uint32_t(app::Get().aspect_mode) <= uint32_t(app::AspectMode::Standard))
            app::Get().aspect_mode = app::AspectMode::Widescreen;
        condemned2::InstallAfterimageShader(condemned2::GetGpsPromptSnapshot, condemned2::AmbientOcclusionQuality);
        condemned2::InstallSaveStorageObservers();
    },
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = condemned2::RexLivelessWindow,
    .message = condemned2::RexLivelessMessage,
    .ui = condemned2::DrawRexLiveless,
    .pad = condemned2::RexLivelessPad,        // keyboard merged with the configured controller
    .rumble = nullptr,                    // changes a rumble before it is set
    .compiler_colours = {},               // first start compiler window, 0xFFRRGGBB as the F10 menu; 0 the default
    .languages = {app::kEnglish, app::kSpanish, app::kFrench, app::kItalian},
    .data_dir = [](const std::filesystem::path& portable,std::filesystem::path& selected,std::string& error) {
        if(!condemned2::SelectPcSaveDirectory(portable,selected,error))return false;
        condemned2::InitializeSaveHistory(selected,condemned2::GetPcSaveInfo().save_folder);
        condemned2::InitializeRexLiveless(selected);
        return true;
    },
    .capture_ui_frame = condemned2::CaptureNativePromptFrame,
    .begin_ui_frame = condemned2::BeginNativePromptFrame,
    .shutdown = condemned2::ShutdownRexLiveless,
};
