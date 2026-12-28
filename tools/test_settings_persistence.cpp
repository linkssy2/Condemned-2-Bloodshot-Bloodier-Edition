// Exercise the production settings writer in an isolated workspace directory.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#else
#include "core/posix_file.h"
#endif
#include <toml++/toml.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "app/app.h"
#include "../src/common/view_settings.cpp"
#include "../src/common/graphics_settings.cpp"

namespace {
std::filesystem::path test_root;
bool fail_replace = false, fail_callback = false;
bool motion_blur = true;
bool film_grain = true;
int checks = 0, loads = 0;
void Check(bool ok, const char* label) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
#ifdef _WIN32
BOOL TestMove(const wchar_t* from, const wchar_t* to, DWORD flags) {
    if (fail_replace) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return MoveFileExW(from, to, flags);
}
#else
int TestRename(const char* from, const char* to) {
    if (fail_replace) { errno = EACCES; return -1; }
    return ::rename(from, to);
}
#endif
void TitleSave(void* value) {
    if (fail_callback) throw std::runtime_error("title settings callback failed");
    auto& table = *static_cast<toml::table*>(value);
    table.insert_or_assign("mouse_sensitivity", 0.003);
    table.insert_or_assign("input_bindings", toml::table{{"move_forward", toml::array{87, 0}}});
    condemned2::SaveViewSettings(value);
}
void TitleLoad(const void* value) { ++loads; condemned2::LoadViewSettings(value); condemned2::SetAmbientOcclusionQuality(condemned2::AmbientOcclusionQuality()); condemned2::SetRagdollChangesEnabled(condemned2::gRagdollChanges); }
std::string Read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void Write(const std::filesystem::path& file, const std::string& contents) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc); out << contents; out.close();
    Check(bool(out), "fixture written");
}
}
namespace app {
const GameInfo kGame{.settings = "settings.toml", .options = {{"motion_blur", &motion_blur, nullptr}, {"film_grain", &film_grain, nullptr}, {"ragdoll_changes", &condemned2::gRagdollChanges, nullptr}, {"ambient_occlusion", nullptr, &condemned2::gAmbientOcclusion}}, .load = TitleLoad, .save = TitleSave, .languages = {kEnglish, kSpanish, kFrench, kItalian}};
std::filesystem::path ExeDir() { return test_root; }
void* Window() { return nullptr; }
#ifndef _WIN32
Mode HostDesktop() { return {1280, 720}; }
#endif
std::recursive_mutex& UiLock() { static std::recursive_mutex lock; return lock; }
}
namespace audio { void SetOutputMode(uint32_t) {} }
#ifdef _WIN32
#define MoveFileExW TestMove
#else
#define rename TestRename
#endif
#include "../sdk/runtime/app/settings.cpp"
#ifndef _WIN32
#undef rename
#endif
namespace logx { void Write(Level, const char*, ...) {} }

int main() {
#ifdef _WIN32
    test_root = std::filesystem::absolute("evidence") / ("settings-save-test-" + std::to_string(GetCurrentProcessId()));
    Check(!std::filesystem::exists(test_root), "test directory is fresh");
    std::filesystem::create_directories(test_root);
    const auto file = test_root / "settings.toml";
    const auto temporary = std::filesystem::path(file.wstring() + L".tmp." + std::to_wstring(GetCurrentProcessId()));
#else
    char pattern[] = "/tmp/c2-settings-XXXXXX";
    const char* created = ::mkdtemp(pattern);
    Check(created != nullptr, "isolated test directory created");
    test_root = std::filesystem::path(created) / "portable settings \xC3\xA9";
    std::filesystem::create_directory(test_root);
    const auto file = test_root / "settings.toml";
    const auto temporary = std::filesystem::path(file.string() + ".tmp." + std::to_string(getpid()));
#endif
    std::string error = "previous error";
    app::Get().width = 1280; app::Get().height = 720; app::Get().render_percent = 75;
    Check(app::Save(&error) && error.empty(), "new settings saved and error cleared");
    auto parsed = toml::parse_file(file.string());
    Check(parsed["width"].value<uint32_t>() == 1280 && parsed["render_percent"].value<uint32_t>() == 75, "runtime graphics serialized");
    Check(parsed["mouse_sensitivity"].value<double>() == 0.003 && parsed["input_bindings"]["move_forward"].is_array(), "title controls serialized");
    Check(!std::filesystem::exists(temporary), "success leaves no temporary file");
    Check(parsed["motion_blur"].value<bool>() == true, "title option defaults to saved motion blur on");
    Check(parsed["film_grain"].value<bool>() == true, "film grain defaults to saved on");
    Check(parsed["ragdoll_changes"].value<bool>() == true && condemned2::RagdollChangesEnabled(),"ragdoll changes default On persists");
    condemned2::SetRagdollChangesEnabled(false);
    motion_blur = film_grain = false;
    Check(app::Save(&error) && toml::parse_file(file.string())["motion_blur"].value<bool>() == false,
          "motion blur off persisted by production option serializer");
    Check(toml::parse_file(file.string())["film_grain"].value<bool>() == false,"film grain off persisted");
    Check(toml::parse_file(file.string())["ragdoll_changes"].value<bool>() == false,"ragdoll changes Off persists");condemned2::SetRagdollChangesEnabled(true);
    motion_blur = film_grain = true; app::Load();
    Check(!motion_blur, "motion blur off restored through production Load");
    Check(!film_grain,"film grain off restored through production Load");
    Check(!condemned2::RagdollChangesEnabled(),"ragdoll Off reload reaches live atomic gate");condemned2::SetRagdollChangesEnabled(true);
    motion_blur = film_grain = true;
    Check(app::Save(&error), "motion blur on saved after off");
    motion_blur = film_grain = false; app::Load();
    Check(condemned2::RagdollChangesEnabled(),"ragdoll On reload reaches live atomic gate");
    Check(motion_blur, "motion blur on round trips through production Load");
    Check(film_grain,"film grain on round trips through production Load");
    Check(!condemned2::SkipIntroEnabled() && app::FocusPauseSetting().load(), "original intro and focus defaults");
    app::FocusPauseSetting().store(false);
    const condemned2::ViewPreferences custom_view{135, 110, false, 125, 0xDA1234, true, false, 125, true};
    Check(condemned2::SetViewPreferences(custom_view) && app::Save(&error), "custom view settings saved with production writer");
    condemned2::SetViewPreferences({}); app::FocusPauseSetting().store(true); app::Load();
    Check(condemned2::SkipIntroEnabled() && !app::FocusPauseSetting().load(), "skip intro and focus preference survive restart");
    Check(condemned2::GetViewPreferences() == custom_view, "camera, HUD, reticle and cinematics round trip through production Load");
    for (const char* invalid : {"world_fov_percent = -1", "weapon_fov_percent = 151", "reticle_percent = 201",
                              "reticle_color = 16777217", "show_hud = 'false'", "movie_fill = 1", "cutscene_borders = []",
                              "movie_zoom_percent = 99", "movie_zoom_percent = 151", "skip_intro = 'true'"}) {
        auto invalid_view = toml::parse(std::string("[view]\n") + invalid);
        condemned2::LoadViewSettings(&invalid_view);
        Check(condemned2::GetViewPreferences() == custom_view, "malformed or unsupported view values preserve valid live settings");
    }
    auto wrong_view = toml::parse("view = 'invalid'"); condemned2::LoadViewSettings(&wrong_view);
    Check(condemned2::GetViewPreferences() == custom_view,"invalid view section type is rejected");
    Write(file, "unknown_root = 'preserve'\n[input_bindings]\nfuture_action = [123, 0]\nmove_forward = [88, 0]\n[future_table]\nvalue = 42\n[view]\nfuture_option = 23\n");
    Check(app::Save(&error), "existing file atomically replaced");
    parsed = toml::parse_file(file.string());
    Check(parsed["unknown_root"].value<std::string>() == "preserve" && parsed["future_table"]["value"].value<int>() == 42, "unknown root and table preserved");
    Check(parsed["view"]["future_option"].value<int>() == 23 && parsed["view"]["world_fov_percent"].value<uint32_t>() == 135,
          "unknown view fields survive atomic replacement alongside current preferences");
    Check(parsed["input_bindings"]["future_action"].is_array() && parsed["input_bindings"]["move_forward"].as_array()->get(0)->value<int>() == 87,
          "nested unknown binding preserved while known binding updates");
    app::Get().width = 1; app::Load();
    Check(app::Get().width == 1280 && loads == 4, "saved settings reload with title callback");
    std::string original = Read(file);
    fail_replace = true; app::Get().width = 1920; motion_blur = film_grain = false;
    Check(!app::Save(&error) && error.find(file.string()) != std::string::npos &&
#ifdef _WIN32
          error.find("atomic replacement") != std::string::npos,
#else
          error.find("Permission denied") != std::string::npos,
#endif
          "replacement failure reports path and cause");
    Check(Read(file) == original && !std::filesystem::exists(temporary), "replacement failure preserves old file and cleans temporary");
    Check(toml::parse_file(file.string())["motion_blur"].value<bool>() == true, "failed save preserves previous motion blur option");
    Check(toml::parse_file(file.string())["film_grain"].value<bool>() == true,"failed save preserves previous film grain option");
    fail_replace = false;
    app::Get().aspect_mode = app::AspectMode::Widescreen;
    app::Get().audio_output = audio::kOutputSurround71;
    Check(app::Save(&error), "PC aspect and surround settings saved");
    app::Get().aspect_mode = app::AspectMode::Standard;
    app::Get().audio_output = audio::kOutputAuto; app::Load();
    Check(app::Get().aspect_mode == app::AspectMode::Widescreen && app::Get().audio_output == audio::kOutputSurround71,
          "aspect and 7.1 round trip through production settings");
    Check(app::Widescreen(), "16:9 selection reports widescreen");
    app::Get().aspect_mode = app::AspectMode::Standard;
    Check(app::Widescreen(), "live presentation retains the guest boot aspect until restart");
    Check(!app::IsWidescreen(app::AspectMode::Standard, {1920, 1080}), "4:3 selection overrides a wide display at boot");
    app::Get().aspect_mode = app::AspectMode::Auto; app::Get().width = 1280; app::Get().height = 720;
    Check(app::IsWidescreen(app::AspectMode::Auto, {1280, 720}), "automatic 16:9 detection");
    app::Get().width = 640; app::Get().height = 480;
    Check(!app::IsWidescreen(app::AspectMode::Auto, {640, 480}), "automatic 4:3 detection");
    for (const auto mode : {app::AspectMode::Display, app::AspectMode::Ultrawide, app::AspectMode::Superwide}) {
        app::Get().aspect_mode = mode;
        Check(app::Save(&error), "experimental aspect setting saves");
        app::Get().aspect_mode = app::AspectMode::Widescreen; app::Load();
        Check(app::Get().aspect_mode == mode, "experimental aspect setting survives restart");
        Check(app::IsWidescreen(mode, {640, 480}), "expanded host view retains the guest's widescreen mode");
    }
    Check(std::abs(app::PresentationAspect() - 32.f/9.f) < .0001f, "32:9 presentation is independent of the cached guest mode");
    app::Get().aspect_mode = app::AspectMode::Ultrawide;
    Check(std::abs(app::PresentationAspect() - 21.f/9.f) < .0001f, "21:9 presentation ratio");
    app::Get().aspect_mode = app::AspectMode::Display; app::Get().width = 3440; app::Get().height = 1440;
    Check(std::abs(app::PresentationAspect() - 3440.f/1440.f) < .0001f, "match-display preserves exact panel ratio");
    app::Get().width = 640; app::Get().height = 480;
    Check(std::abs(app::PresentationAspect() - 16.f/9.f) < .0001f, "match-display keeps original geometry on narrower output");
    for (const uint32_t language : {uint32_t(app::kEnglish), uint32_t(app::kSpanish), uint32_t(app::kFrench), uint32_t(app::kItalian), 0u}) {
        app::Get().language = language;
        Check(app::Save(&error), "text language saves through production writer");
        Check(toml::parse_file(file.string())["language"].value<uint32_t>() == language,
              "explicit and system-default language values retain their identity");
        app::Get().language = app::kJapanese; app::Load();
        Check(app::Get().language == language, "text language round trips through production Load");
    }
    Check(app::ResolveLanguage(app::kSpanish) == app::kSpanish &&
          app::ResolveLanguage(app::kEnglish) == app::kEnglish &&
          app::ResolveLanguage(app::kFrench) == app::kFrench &&
          app::ResolveLanguage(app::kItalian) == app::kItalian,
          "all shipped text languages resolve to their console language IDs");
    Check(app::ResolveLanguage(app::kJapanese) == app::kEnglish &&
          app::ResolveLanguage(999) == app::kEnglish, "unsupported languages fall back to English");
    app::Get().language = app::kSpanish;
    Check(app::BootLanguage() == app::kSpanish, "Spanish is selected at boot");
    app::Get().language = app::kEnglish;
    Check(app::Save(&error) && app::BootLanguage() == app::kSpanish,
          "saved language changes leave the active game language intact until restart");
    app::Load();
    Check(app::Get().language == app::kEnglish && app::BootLanguage() == app::kSpanish,
          "reload retains next-boot choice without changing the active language");
    Write(file,"legacy = true\n"); app::Get()={}; app::Load();
    Check(!app::Get().hdr&&app::Get().hdr_peak_nits==1000&&app::Get().hdr_paper_white_nits==200,
          "legacy settings default to SDR with safe HDR calibration");
    for(const bool enabled:{false,true}){
        app::Get().hdr=enabled;app::Get().hdr_peak_nits=1500;app::Get().hdr_paper_white_nits=250;
        Check(app::Save(&error),"HDR preference and calibration save atomically");
        parsed=toml::parse_file(file.string());
        Check(parsed["hdr"].value<bool>()==enabled&&parsed["hdr_peak_nits"].value<int>()==1500&&
              parsed["hdr_paper_white_nits"].value<int>()==250,"HDR fields serialize with correct types");
        app::Get()={};app::Load();
        Check(app::Get().hdr==enabled&&app::Get().hdr_peak_nits==1500&&app::Get().hdr_paper_white_nits==250,
              "HDR preference and calibration round trip through production Load");
    }
    Write(file,"hdr_peak_nits = 99999\nhdr_paper_white_nits = 99999\n");app::Load();
    Check(app::Get().hdr_peak_nits==4000&&app::Get().hdr_paper_white_nits==400,"HDR luminance clamps to supported maxima");
    Write(file,"hdr_peak_nits = 0\nhdr_paper_white_nits = 0\n");app::Load();
    Check(app::Get().hdr_peak_nits==200&&app::Get().hdr_paper_white_nits==80,"HDR luminance clamps to supported minima");
    Write(file,"hdr_peak_nits = 200\nhdr_paper_white_nits = 400\n");app::Load();
    Check(app::Get().hdr_paper_white_nits==200,"loaded paper white cannot exceed display peak");
    for(const char* invalid:{"-1","4294967296","'bright'","true","[]"}){
        Write(file,std::string("hdr_peak_nits = ")+invalid+"\nhdr_paper_white_nits = "+invalid+"\n");
        app::Get().hdr_peak_nits=1500;app::Get().hdr_paper_white_nits=250;app::Load();
        Check(app::Get().hdr_peak_nits==1500&&app::Get().hdr_paper_white_nits==250,
              "malformed or unrepresentable HDR luminance preserves valid state");
    }
    for(const char* invalid:{"1","'true'","[]"}){
        Write(file,std::string("hdr = ")+invalid+"\n");app::Get().hdr=false;app::Load();
        Check(!app::Get().hdr,"non-boolean HDR values cannot enable output");
    }
    app::Get().hdr=true;Check(app::Save(&error),"valid HDR state saves after malformed fixture");
    original=Read(file);fail_replace=true;app::Get().hdr=false;
    Check(!app::Save(&error)&&Read(file)==original,"HDR save failure preserves existing persisted output mode and calibration");
    fail_replace=false;
    Write(file,"unknown_legacy_setting = 1\n");
    condemned2::SetAmbientOcclusionQuality(0);app::Load();
    Check(condemned2::AmbientOcclusionQuality()==0,"legacy settings without AO retain the default Off");
    for(int quality=0;quality<=3;++quality){
        condemned2::SetAmbientOcclusionQuality(quality);
        Check(app::Save(&error),"each AO quality saves through the production writer");
        Check(toml::parse_file(file.string())["ambient_occlusion"].value<int>()==quality,"AO serializes as its numeric quality");
        condemned2::SetAmbientOcclusionQuality((quality+1)%4);app::Load();
        Check(condemned2::AmbientOcclusionQuality()==quality,"AO quality round trips through production Load");
    }
    Write(file,"ambient_occlusion = 999\n");app::Load();
    Check(condemned2::gAmbientOcclusion==3,"out-of-range stored AO quality clamps to High before persistence");
    for(const char* invalid:{"-1","4294967296","'High'","true","[]"}){
        Write(file,std::string("ambient_occlusion = ")+invalid+"\n");
        condemned2::SetAmbientOcclusionQuality(1);app::Load();
        Check(condemned2::AmbientOcclusionQuality()==1,"invalid AO types and unrepresentable integers preserve the valid setting");
    }
    condemned2::SetAmbientOcclusionQuality(2);Check(app::Save(&error),"valid AO setting replaces invalid stored input");
    fail_replace=true;condemned2::SetAmbientOcclusionQuality(3);
    Check(!app::Save(&error)&&toml::parse_file(file.string())["ambient_occlusion"].value<int>()==2,
          "failed atomic save preserves previous persisted AO quality");
    fail_replace=false;
    original = Read(file);
    std::filesystem::create_directory(temporary);
    Check(!app::Save(&error) && !error.empty(), "write failure observable");
    Check(Read(file) == original, "write failure preserves old file");
#ifndef _WIN32
    Check(std::filesystem::is_directory(temporary), "conflicting temporary owned by another operation is preserved");
    std::filesystem::remove(temporary);
    std::filesystem::create_symlink(file, temporary);
    Check(!app::Save(&error) && Read(file) == original && std::filesystem::is_symlink(temporary),
          "temporary symlink rejected without modifying target or link");
    std::filesystem::remove(temporary);
#endif
    fail_callback = true;
    Check(!app::Save(&error) && error.find("callback failed") != std::string::npos, "title callback failure observable");
    Check(Read(file) == original, "callback failure preserves old file");
    fail_callback = false;
    condemned2::SetRagdollChangesEnabled(false);Write(file,"ragdoll_changes = 'false'\n");app::Load();
    Check(!condemned2::RagdollChangesEnabled(),"malformed ragdoll setting preserves current valid preference");
    condemned2::SetRagdollChangesEnabled(true);Write(file,"unknown_root = true\n");app::Load();
    Check(condemned2::RagdollChangesEnabled(),"older settings without ragdoll option retain default On");
    Write(file, "invalid = [\n"); original = Read(file);
    Check(!app::Save(&error), "malformed original rejected without overwriting it");
    Check(Read(file) == original && !std::filesystem::exists(temporary), "malformed original unchanged and no temporary remains");
    std::filesystem::remove(file); std::filesystem::remove(test_root);
#ifndef _WIN32
    std::filesystem::remove(test_root.parent_path());
#endif
    std::printf("PASS: %d checked settings assertions; real isolated file I/O and injected replacement failure\n", checks);
}
