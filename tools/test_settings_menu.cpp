// Production menu transitions, real ImGui IDs, isolated timer/persistence seams.
// No game process, desktop changes, display modes, or settings files are touched.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <tuple>
#include "app/app.h"
#include "core/log.h"
#include "../src/common/input.h"
#include "../src/common/pc_save.h"
#include "../src/common/save_history.h"
#include "audio/xaudio2.h"
#include "../src/common/graphics_settings.h"
#include "../src/common/view_settings.h"
#include "gpu/hdr.h"
#include "gpu/renderer.h"

namespace {
unsigned checks, save_calls, displays, timers, kills, close_posts, direct_closes;
HWND posted_window = nullptr;
UINT posted_message = 0;
WPARAM posted_key = 0;
LPARAM posted_flags = 0;
bool post_ok = true;
std::string last_log;
unsigned performance_reports=0, performance_settings=0;
uint32_t captured_binding_key;
bool save_ok = true, timer_ok = true, settings_open = true;
bool settings_pointer = false;
bool save_notice_context = true;
uint64_t test_history_revision=1;
std::vector<bool> settings_capture_changes;
bool saved_motion_blur = true;
bool saved_film_grain = true;
bool saved_ragdoll_changes = true;
int saved_ambient_occlusion = 0;
bool saved_hdr = false;
uint32_t saved_hdr_peak = 1000, saved_hdr_white = 200;
bool saved_auto_aim = true;
uint32_t saved_language = 0;
condemned2::ViewPreferences saved_view;
uint64_t clock_ms = 1000;
condemned2::InputPreferences live_controls;
input::Pad physical_settings_pad;
std::vector<float> binding_font_sizes;
std::vector<ImGuiWindow*> binding_windows;
ImVec2 last_binding_points[2];
ImGuiID last_binding_ids[2];
void Check(bool ok, const char* message) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
UINT_PTR FakeSetTimer(HWND, UINT_PTR id, UINT, TIMERPROC) { ++timers; return timer_ok ? id : 0; }
BOOL FakeKillTimer(HWND, UINT_PTR) { ++kills; return TRUE; }
ULONGLONG FakeClock() { return clock_ms; }
BOOL FakePostMessage(HWND window, UINT message, WPARAM key, LPARAM flags) {
    ++close_posts; posted_window = window; posted_message = message; posted_key = key; posted_flags = flags;
    if (!post_ok) SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return post_ok;
}
BOOL FakeDestroyWindow(HWND) { ++direct_closes; return TRUE; }
}
namespace app {
Settings& Get() { static Settings value; return value; }
uint32_t test_system_language = kEnglish;
uint32_t ResolveLanguage(uint32_t value) {
    if (!value) value = test_system_language;
    return value == kSpanish || value == kFrench || value == kItalian ? value : kEnglish;
}
bool test_widescreen = true;
bool Widescreen() { return test_widescreen; }
float test_presentation_aspect = 0;
float PresentationAspect() { return test_presentation_aspect > 0 ? test_presentation_aspect : Widescreen() ? 16.f / 9.f : 4.f / 3.f; }
std::recursive_mutex& UiLock() { static std::recursive_mutex value; return value; }
void ApplyDisplay() { ++displays; }
bool Save(std::string* error) {
    ++save_calls;
    if (!save_ok && error) *error = "injected write failure";
    if (save_ok) { saved_hdr = Get().hdr; saved_hdr_peak = Get().hdr_peak_nits; saved_hdr_white = Get().hdr_paper_white_nits; }
    if (save_ok) { saved_motion_blur = condemned2::MotionBlurEnabled(); saved_film_grain = condemned2::FilmGrainEnabled(); saved_ragdoll_changes = condemned2::RagdollChangesEnabled(); saved_ambient_occlusion = condemned2::AmbientOcclusionQuality(); saved_view = condemned2::GetViewPreferences(); saved_auto_aim=live_controls.auto_aim; saved_language=Get().language; }
    return save_ok;
}
}
namespace gpu {
auto& test_hdr_state = g_hdr_state;
app::Renderer test_renderer = app::Renderer::D3D12;
bool defer_renderer = false;
std::string renderer_error;
unsigned renderer_probes=0;
bool Supported(app::Renderer r) { ++renderer_probes; return uint32_t(r) < 3; }
app::Renderer ActiveRenderer() { return test_renderer; }
void RequestRenderer(app::Renderer r) { renderer_error.clear(); if (!defer_renderer) test_renderer = r; }
std::string RendererFailure() { return renderer_error; }
}
namespace logx {
void Write(Level, const char* format, ...) {
    char buffer[1024]; va_list args; va_start(args,format);
    std::vsnprintf(buffer,sizeof(buffer),format,args); va_end(args); last_log=buffer;
    performance_reports+=last_log.starts_with("performance interval:");
    performance_settings+=last_log.starts_with("performance settings:");
}
}
namespace audio {
uint32_t test_output = kOutputAuto;
void SetOutputMode(uint32_t mode) { test_output = mode; }
OutputStatus GetOutputStatus() { return {.requested_mode = test_output, .ready = true}; }
}
namespace condemned2 {
PromptDevice test_prompt_device = PromptDevice::KeyboardMouse;
void RefreshVideoCursor() {}
PromptDevice ActivePromptDevice() { return test_prompt_device; }
PromptState GetPromptState() { PromptState result; result.device=test_prompt_device;result.family=physical_settings_pad.family;return result; }
GpsPromptSnapshot GetGpsPromptSnapshot() { GpsPromptSnapshot result;result.device=test_prompt_device;result.family=physical_settings_pad.family;return result; }
PcSaveInfo GetPcSaveInfo() { return {}; }
SaveHistoryState GetSaveHistory() { return {test_history_revision,{},{}}; }
InputPreferences DefaultInputPreferences() { return {}; }
InputPreferences GetInputPreferences() { return live_controls; }
bool InteractContextActive(bool) { return save_notice_context; }
bool SetInputPreferences(const InputPreferences& value, std::string* error) {
    if (!std::isfinite(value.sensitivity) || value.sensitivity <= 0) {
        if (error) *error = "invalid sensitivity";
        return false;
    }
    live_controls = value; return true;
}
const char* InputActionName(InputAction) {
    if(ImGui::GetCurrentContext()&&GImGui->CurrentTable) {
        binding_font_sizes.push_back(ImGui::GetFontSize());
        binding_windows.push_back(ImGui::GetCurrentWindow());
    }
    return "Action";
}
std::string InputKeyName(uint32_t value) {
    if(ImGui::GetCurrentContext()&&GImGui->CurrentTable) {
        const auto* table=GImGui->CurrentTable;
        if(table->CurrentRow==kInputActionCount-2&&table->CurrentColumn>=1&&table->CurrentColumn<=2) {
            const auto position=ImGui::GetCursorScreenPos();
            last_binding_points[table->CurrentColumn-1]={position.x+10,position.y+10};
            last_binding_ids[table->CurrentColumn-1]=ImGui::GetCurrentWindow()->GetID("###binding");
        }
    }
    return std::to_string(value);
}
bool IsBindableKey(uint32_t value) { return value < 256; }
void SetSettingsMenuOpen(bool value) { settings_open = value; if(!value)settings_pointer=false;settings_capture_changes.push_back(value); }
void SetSettingsMenuMousePassthrough(bool value) { settings_pointer = value && settings_open; }
input::Pad SettingsMenuPad() { return settings_open ? physical_settings_pad : input::Pad{}; }
void BeginSettingsKeyCapture() {}
uint32_t TakeSettingsKey() { auto key = captured_binding_key; captured_binding_key = 0; return key; }
void EndSettingsKeyCapture() { captured_binding_key = 0; }
void InputWindow(void*) {}
bool KeyboardMessage(void*, uint32_t, uintptr_t, intptr_t, intptr_t*) { return false; }
}
#define SetTimer FakeSetTimer
#define KillTimer FakeKillTimer
#define GetTickCount64 FakeClock
#define PostMessageW FakePostMessage
#define DestroyWindow FakeDestroyWindow
#include "../src/common/graphics_settings.cpp"
#include "../src/common/native_options.cpp"
#include "../src/common/view_settings.cpp"
#ifdef TEST_PROMPT_FRAME_BEFORE
#include "../evidence/settings-menu-prompt-before.cpp"
namespace condemned2 {
uint64_t CaptureNativePromptFrame(){static uint64_t id=0;return ++id;}
void BeginNativePromptFrame(uint64_t){}
void ClearNativePromptFrames(){pending_prompts.clear();pending_header_alpha=0;}
}
#else
#include "../src/common/settings_menu.cpp"
#endif
#undef SetTimer
#undef KillTimer
#undef GetTickCount64
#undef PostMessageW
#undef DestroyWindow

namespace {
void PresentNativePromptFrame(){condemned2::BeginNativePromptFrame(condemned2::CaptureNativePromptFrame());}
// Compare all host-side live values when native apply/rollback becomes async.
// A scalar-only check could miss an audio, binding, HUD or view partial commit.
struct LiveSnapshot {
    condemned2::Graphics graphics;
    condemned2::InputPreferences controls;
};
LiveSnapshot initial_live;
constexpr uint32_t kOptionsMovie=0x12340000;
LiveSnapshot CaptureLive() { return {condemned2::ReadGraphics(), condemned2::GetInputPreferences()}; }
bool SameGraphics(const condemned2::Graphics& a, const condemned2::Graphics& b) {
    const auto fields = [](const condemned2::Graphics& g) {
        return std::tie(g.mode,g.width,g.height,g.scale,g.cap,g.aniso,g.msaa,g.vsync,
                        g.motion_blur,g.film_grain,g.ragdoll_changes,g.show_fps,g.hdr,g.hdr_peak_nits,g.hdr_paper_white_nits,
                        g.ambient_occlusion,g.aspect,g.audio_output,g.language,g.view,g.flashlight_shadows,g.pause_on_focus_loss);
    };
    return fields(a) == fields(b);
}
bool SameControls(const condemned2::InputPreferences& a, const condemned2::InputPreferences& b) {
    if (a.sensitivity != b.sensitivity || a.invert_y != b.invert_y || a.auto_aim != b.auto_aim ||
        a.wheel_walk_speed != b.wheel_walk_speed) return false;
    for (size_t i=0;i<a.bindings.size();++i)
        if (a.bindings[i].primary != b.bindings[i].primary || a.bindings[i].alternate != b.bindings[i].alternate) return false;
    return true;
}
bool SameLive(const LiveSnapshot& expected) {
    return SameGraphics(condemned2::ReadGraphics(),expected.graphics) &&
           SameControls(condemned2::GetInputPreferences(),expected.controls);
}
condemned2::native_options::Command TakeNative(){return condemned2::native_options::Take(condemned2::GetNativeOptionsState().generation);}
void CompleteNative(const condemned2::native_options::Command& command,
                    condemned2::NativeOptionsResult result=condemned2::NativeOptionsResult::Applied,const char* error=""){
    using namespace condemned2;
    Check(command.kind==native_options::CommandKind::Apply,"host uses only an actual native Apply command, never native Exit");
    native_options::Complete(command,result,result==NativeOptionsResult::Applied?command.values:GetNativeOptionsState().values,error);
    PumpNativeOptions();
}
void Reset() {
    using namespace condemned2;
    ClearNativePromptFrames();
    app::Get() = {};
    gpu::test_renderer = app::Renderer::D3D12; gpu::defer_renderer = false; gpu::renderer_error.clear();
    app::Get().aspect_mode = app::AspectMode::Widescreen;
    gMotionBlur = saved_motion_blur = true;
    gFilmGrain = saved_film_grain = true;
    SetRagdollChangesEnabled(true); saved_ragdoll_changes = true; SetFlashlightShadowsEnabled(false);
    SetAmbientOcclusionQuality(0); saved_ambient_occlusion = 0;
    gpu::test_hdr_state = gpu::HdrState::Unsupported;
    saved_hdr = false; saved_hdr_peak = 1000; saved_hdr_white = 200;
    saved_auto_aim=true;
    saved_language=0;app::test_system_language=app::kEnglish;
    gShowFps = false; performance_history = {}; audio::test_output = audio::kOutputAuto;
    live_controls = {};
    physical_settings_pad = {};
    SetViewPreferences({}); saved_view = {}; page = 3; graphics_section = 0;
    draft = previous = ReadGraphics();
    controls = previous_controls = live_controls;
    preview = false; opened = native_visible = true; binding = -1; status.clear(); status_error = false;
    save_calls = displays = timers = kills = close_posts = direct_closes = 0; save_ok = timer_ok = settings_open = post_ok = true;
    posted_window = nullptr; posted_message = 0; posted_key = 0; posted_flags = 0;
    last_log.clear();
    clock_ms = 1000;
    pc_suspended=opening_release=settings_pointer=browse_preview=false;settings_capture_changes.clear();native_ready=true;
    native_options::End(native_options::Movie());native_options::Begin(kOptionsMovie,false);
    native_options::Publish(GetNativeOptionsState().generation,{});
    native_bound=close_after_restore=false;native_generation=native_request=0;native_phase=NativePhase::Idle;
    native_draft=previous_native={};
    save_generation=0;selected_save=UINT32_MAX;save_selection_initialized=false;
    save_confirmation.reset();save_current_request=save_delete_request=0;
    save_notice_context=true;save_notice_serial=save_notice_since=0;PublishSaveNotice(SaveNoticeKind::None,{});
    initial_live = CaptureLive();
}
void SelectDisplay() {
    condemned2::draft.mode = app::DisplayMode::Windowed;
    condemned2::draft.width = 1280; condemned2::draft.height = 720;
    condemned2::controls.sensitivity = 0.004f;
    condemned2::draft.motion_blur = false;
    condemned2::draft.view.world_fov_percent = 125;
    condemned2::draft.view.show_hud = false;
    condemned2::draft.view.movie_fill = true;
}
void CheckRestored(const char* label) {
    Check(SameLive(initial_live) && !condemned2::preview, label);
}
}
int main() {
    {
        condemned2::DiagnosticFrameWindow timing;
        Check(!timing.Add(0,85) && !timing.Add(NAN,85) && timing.frames==0,"diagnostic timing ignores invalid intervals");
        for(int i=0;i<84;++i) Check(!timing.Add(1.0/85,85),"85 FPS window stays below one second");
        Check(timing.Add(.1,85) && timing.frames==85 && timing.over_target==1 && timing.over_25ms==1 && timing.over_50ms==1 && timing.worst_ms==100,"diagnostic timing preserves a hitch and counts target misses");
        timing={};
        Check(timing.Add(2,0) && timing.over_target==0 && timing.worst_ms==2000,"uncapped timing retains long stalls without inventing a target");
        timing={};
        Check(timing.Add(2,1) && timing.over_target==0,"refresh-following timing has no invented target");
    }
    using namespace condemned2;
    Reset(); draft.renderer = app::Renderer::D3D11; Apply();
    Check(preview && gpu::ActiveRenderer() == app::Renderer::D3D11 && !save_calls, "API change previews before persistence");
    RevertPreview();
    Check(gpu::ActiveRenderer() == app::Renderer::D3D12 && app::Get().renderer == app::Renderer::D3D12, "API preview reverts device request and setting");
    Reset(); gpu::defer_renderer = true; draft.renderer = app::Renderer::Vulkan; Apply();
    Check(preview && !KeepPreview() && !save_calls, "API cannot be saved before replacement completes");
    gpu::test_renderer = app::Renderer::Vulkan;
    Check(KeepPreview() && save_calls == 1 && app::Get().renderer == app::Renderer::Vulkan, "successful API preview persists");
    Reset(); draft.renderer = app::Renderer::D3D11; Apply(); gpu::renderer_error = "Device startup failed";
    CheckDisplayPreview();
    Check(!preview && status_error && status == "Device startup failed" && gpu::ActiveRenderer() == app::Renderer::D3D12,
          "failed API startup exits preview and reports failure after restoration");
    Reset(); draft.renderer = app::Renderer::Vulkan; Apply(); save_ok = false; KeepPreview();
    Check(status_error && gpu::ActiveRenderer() == app::Renderer::D3D12, "failed settings save requests previous API");
    for(auto api:{app::Renderer::D3D11,app::Renderer::Vulkan}) {
        Reset(); gpu::test_hdr_state=gpu::HdrState::Available;
        draft.hdr=true;draft.renderer=api;Apply();
        Check(preview && app::Get().hdr && !save_calls,"native HDR starts an unsaved display preview");
        Check(!KeepPreview() && preview && !save_calls,"native HDR waits for confirmed active output");
        gpu::test_hdr_state=gpu::HdrState::Active;
        Check(KeepPreview() && !preview && save_calls==1 && saved_hdr && gpu::ActiveRenderer()==api,
              "native HDR persists only after the requested backend confirms active output");
        Reset();gpu::test_hdr_state=gpu::HdrState::Available;draft.hdr=true;draft.renderer=api;Apply();
        gpu::test_hdr_state=gpu::HdrState::Failed;CheckDisplayPreview();
        Check(!preview && !app::Get().hdr && !save_calls && status_error && gpu::ActiveRenderer()==app::Renderer::D3D12,
              "native HDR output failure restores the previous renderer without saving");
    }
    auto quit_ready = [] {
        Reset();opened = native_visible = false;host_window = reinterpret_cast<HWND>(1);
        draft.scale = 175;controls.sensitivity = 0.007f;captured_binding_key = 'P';
    };
    quit_ready();Check(RequestDesktopQuit(),"ready main-menu request accepts queued host shutdown");
    Check(close_posts==1 && posted_window==host_window && posted_message==WM_CLOSE && !posted_key && !posted_flags && !direct_closes,
          "Quit posts exactly WM_CLOSE to window thread without direct window destruction");
    Check(!save_calls && !displays && !timers && !kills && draft.scale==175 && controls.sensitivity==0.007f && captured_binding_key=='P',
          "Quit does not save staged settings or alter display, binding, or draft state");
    quit_ready();post_ok=false;Check(!RequestDesktopQuit() && close_posts==1 && !direct_closes && !save_calls && !displays,
          "failed WM_CLOSE post returns failure without forced close or settings side effects");
    Check(last_log.find("window close request failed (1400)")!=std::string::npos,"failed close logs the actual Win32 error code");
    post_ok=true;Check(RequestDesktopQuit() && close_posts==2,"failed close request remains retryable");
    quit_ready();host_window=nullptr;Check(!RequestDesktopQuit() && !close_posts && !direct_closes,"missing host window cannot queue shutdown");
    for(int guard=0;guard<4;++guard) {
        quit_ready();
        if(guard==0) opened=true;
        if(guard==1) native_visible=true;
        if(guard==2) preview=true;
        if(guard==3) binding=0;
        Check(!RequestDesktopQuit() && !close_posts && !direct_closes,"active host options, native options, preview, or binding rejects Quit");
        Check(!save_calls && !displays && !timers && !kills && draft.scale==175 && controls.sensitivity==0.007f && captured_binding_key=='P',
              "rejected Quit preserves unsaved draft and active settings workflow");
    }
    native_visible=false;host_window=nullptr;captured_binding_key=0;
    Reset();Check(draft.language==0,"language draft preserves the automatic setting without normalizing it");
    draft.language=app::kSpanish;Close();
    Check(app::Get().language==0&&!save_calls,"Back discards an unapplied language choice");
    Reset();draft.language=app::kSpanish;Apply();
    Check(app::Get().language==0&&!save_calls&&status_error&&native_phase==NativePhase::Idle,
          "an unbound host page cannot save a language without the native reload transaction");
    auto language_page=[] {
        Reset();Close();Check(OpenPcSettings(1,false),"text-language editing opens a bound native Controls page");opening_release=false;
    };
    language_page();Apply();
    Check(app::Get().language==0&&saved_language==0&&save_calls==1&&!GetNativeOptionsState().pending,
          "unchanged automatic language saves without normalizing or reloading it");
    language_page();draft.language=app::kSpanish;Apply();
    auto language_request=TakeNative();
    Check(language_request.values.text_language==app::kSpanish&&app::Get().language==0&&!save_calls&&
          native_phase==NativePhase::Applying&&GetNativeOptionsState().values.text_language==app::kEnglish,
          "language Apply queues the resolved language and waits for native reload acknowledgement before saving");
    Apply();Close();Check(opened&&!save_calls,"pending language reload blocks duplicate Apply and Back");
    CompleteNative(language_request);
    Check(app::Get().language==app::kSpanish&&saved_language==app::kSpanish&&save_calls==1&&
          GetNativeOptionsState().values.text_language==app::kSpanish&&!preview&&!timers&&!displays&&status=="Settings saved.",
          "successful native language reload saves without requiring restart or changing display");
    Close();Check(OpenPcSettings(1,false)&&draft.language==app::kSpanish,"reopening Controls reads the applied language");
    draft.language=app::kEnglish;Apply();CompleteNative(TakeNative());
    Check(app::Get().language==app::kEnglish&&saved_language==app::kEnglish&&
          GetNativeOptionsState().values.text_language==app::kEnglish,"language switches back through another native Apply");
    language_page();draft.language=app::kSpanish;Apply();
    CompleteNative(TakeNative(),NativeOptionsResult::Failed,"Text reload failed");
    Check(SameLive(initial_live)&&!save_calls&&status_error&&status=="Text reload failed"&&
          GetNativeOptionsState().values.text_language==app::kEnglish,"native language-load failure preserves the saved and active language");
    Apply();CompleteNative(TakeNative());
    Check(saved_language==app::kSpanish&&!status_error,"native language-load failure remains retryable");
    for (auto language : {app::kFrench,app::kItalian}) {
        language_page();draft.language=language;Apply();
        auto request=TakeNative();Check(request.values.text_language==language,"additional language reaches native reload");
        CompleteNative(request);
        Check(app::Get().language==language&&saved_language==language&&!status_error,
              "additional language persists after successful native reload");
    }
    language_page();draft.language=app::kSpanish;save_ok=false;Apply();CompleteNative(TakeNative());
    Check(app::Get().language==0&&saved_language==0&&draft.language==app::kSpanish&&status_error&&
          status.find("injected write failure")!=std::string::npos&&native_phase==NativePhase::Restoring,
          "failed language save restores raw automatic preference and queues native language rollback");
    language_request=TakeNative();
    Check(language_request.values.text_language==app::kEnglish,"language rollback requests the previously active language");
    CompleteNative(language_request);
    Check(GetNativeOptionsState().values.text_language==app::kEnglish&&native_phase==NativePhase::Idle,
          "acknowledged language rollback restores the previous native text language");
    save_ok=true;Apply();CompleteNative(TakeNative());
    Check(app::Get().language==app::kSpanish&&saved_language==app::kSpanish&&!status_error&&save_calls==2,
          "failed language save can be retried without losing the choice");
    language_page();SelectDisplay();draft.language=app::kSpanish;Apply();CompleteNative(TakeNative());
    Check(preview&&app::Get().language==app::kSpanish&&saved_language==0,"combined display preview defers language persistence");
    RevertPreview();CompleteNative(TakeNative());
    CheckRestored("display preview cancellation restores language with the other settings");
    Check(GetNativeOptionsState().values.text_language==app::kEnglish,"display cancellation restores native text language too");
    language_page();SelectDisplay();draft.language=app::kSpanish;Apply();CompleteNative(TakeNative());save_ok=false;KeepPreview();
    CompleteNative(TakeNative());CheckRestored("failed display confirmation restores language and all other live settings");
    language_page();
    for(uint32_t invalid:{0u,2u,3u,7u,UINT32_MAX}) {
        auto values=GetNativeOptionsState().values;values.text_language=invalid;
        Check(!ValidateNativeOptions(values)&&!RequestNativeOptionsApply(native_generation,values)&&!GetNativeOptionsState().pending,
              "native queue rejects automatic and unsupported language IDs before admitting a request");
    }
    Reset();Check(!ReadGraphics().flashlight_shadows,"flashlight shadows default Off");
    draft.flashlight_shadows=true;Apply();Check(FlashlightShadowsEnabled()&&!preview&&!displays,"flashlight shadows apply without restart");
    draft.flashlight_shadows=false;save_ok=false;Apply();Check(FlashlightShadowsEnabled()&&status_error,"failed save restores flashlight shadows");
    Reset();draft.flashlight_shadows=true;ResetGraphicsSection();Check(!draft.flashlight_shadows,"quality reset restores flashlight shadows Off");
    Reset();Check(ReadGraphics().ragdoll_changes,"ragdoll changes default On in Graphics draft");
    draft.ragdoll_changes=false;Close();Check(RagdollChangesEnabled()&&!save_calls,"Cancel keeps current ragdoll behavior");
    Reset();draft.ragdoll_changes=false;Apply();Check(!RagdollChangesEnabled()&&!saved_ragdoll_changes&&!preview&&!displays&&save_calls==1,"ragdoll Off applies and saves without restart or display preview");
    draft.ragdoll_changes=true;Apply();Check(RagdollChangesEnabled()&&saved_ragdoll_changes,"ragdoll On applies after Off");
    Reset();draft.ragdoll_changes=false;save_ok=false;Apply();Check(RagdollChangesEnabled()&&saved_ragdoll_changes&&status_error,"failed save restores prior ragdoll preference");
    Reset();SelectDisplay();draft.ragdoll_changes=false;Apply();Check(preview&&!RagdollChangesEnabled(),"combined display preview applies staged ragdoll setting");Close();Check(RagdollChangesEnabled()&&!save_calls,"cancelled display preview restores ragdoll setting");
    Reset();draft.ragdoll_changes=false;ResetGraphicsSection();Check(draft.ragdoll_changes&&RagdollChangesEnabled()&&!save_calls,"Quality reset stages original On default");
    Reset(); Check(ReadGraphics().motion_blur, "default motion blur read into graphics draft");
    Check(ReadGraphics().film_grain, "film grain defaults on in the graphics draft");
    draft.film_grain=false;Close();Check(FilmGrainEnabled()&&!save_calls,"Cancel discards staged film grain change");
    Reset();draft.film_grain=false;Apply();
    Check(!FilmGrainEnabled()&&!saved_film_grain&&save_calls==1&&!preview,"film grain Apply commits and persists");
    Reset();draft.film_grain=false;save_ok=false;Apply();
    Check(FilmGrainEnabled()&&saved_film_grain&&status_error,"failed film grain save restores previous preference");
    Reset();SelectDisplay();draft.film_grain=false;Apply();
    Check(preview&&!FilmGrainEnabled()&&saved_film_grain,"display preview defers saving film grain");
    Close();Check(FilmGrainEnabled()&&saved_film_grain&&!save_calls,"display cancellation restores film grain");
    Reset();draft.film_grain=false;ResetGraphicsSection();
    Check(draft.film_grain&&FilmGrainEnabled()&&!save_calls,"Quality reset restores film grain default in draft");
    Reset(); Check(ReadGraphics().ambient_occlusion==0,"ambient occlusion defaults Off");
    SetAmbientOcclusionQuality(-1);Check(AmbientOcclusionQuality()==0,"negative AO quality clamps to Off");
    SetAmbientOcclusionQuality(99);Check(AmbientOcclusionQuality()==3,"AO setter clamps excessive quality to High");
    gAmbientOcclusion=UINT32_MAX;Check(AmbientOcclusionQuality()==3,"AO reader cannot expose an out-of-range renderer quality");
    Reset();draft.ambient_occlusion=3;Close();
    Check(AmbientOcclusionQuality()==0&&!save_calls,"Cancel discards staged ambient occlusion");
    for(int quality=0;quality<=3;++quality){
        Reset();draft.ambient_occlusion=quality;Apply();
        Check(AmbientOcclusionQuality()==quality&&saved_ambient_occlusion==quality&&save_calls==1&&!preview,
              "every AO quality applies and persists immediately without display preview");
    }
    Reset();SetAmbientOcclusionQuality(1);draft=ReadGraphics();draft.ambient_occlusion=3;save_ok=false;Apply();
    Check(AmbientOcclusionQuality()==1&&status_error,"failed AO persistence restores the previous nonzero quality");
    Reset();SelectDisplay();draft.ambient_occlusion=2;Apply();
    Check(preview&&AmbientOcclusionQuality()==2&&saved_ambient_occlusion==0,"display preview stages AO without saving early");
    Close();Check(AmbientOcclusionQuality()==0&&!save_calls,"display cancellation also restores AO");
    Reset();SetAmbientOcclusionQuality(3);draft=ReadGraphics();ResetGraphicsSection();
    Check(draft.ambient_occlusion==0&&AmbientOcclusionQuality()==3&&!save_calls,"Quality defaults stage AO Off without changing live state");
    Apply();Check(AmbientOcclusionQuality()==0&&saved_ambient_occlusion==0,"applying Quality defaults persists AO Off");
    Reset();
    Check(!app::Get().hdr && draft.hdr_peak_nits==1000 && draft.hdr_paper_white_nits==200,
          "HDR defaults Off with1000-nit peak and200-nit reference white");
    for (const auto unsupported : {gpu::HdrState::Unsupported, gpu::HdrState::DisabledInSystem, gpu::HdrState::Failed}) {
        Reset(); gpu::test_hdr_state=unsupported; draft.hdr=true; Apply();
        Check(!app::Get().hdr&&!preview&&!save_calls&&!displays&&status_error,
              "unavailable HDR cannot apply or silently persist On");
    }
    Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; Apply();
    Check(preview&&app::Get().hdr&&!saved_hdr&&!save_calls&&displays==1&&timers==1,
          "HDR-only changes start guarded display preview without saving");
    Check(!KeepPreview()&&preview&&!save_calls,"Keep waits for actual HDR output to become active");
    gpu::test_hdr_state=gpu::HdrState::Active;
    Check(KeepPreview()&&!preview&&saved_hdr&&save_calls==1,"confirmed HDR output can be kept and saved");
    for (const auto lost : {gpu::HdrState::Unsupported, gpu::HdrState::DisabledInSystem, gpu::HdrState::Failed}) {
        Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; Apply();
        gpu::test_hdr_state=lost; CheckDisplayPreview();
        Check(!preview&&!app::Get().hdr&&!save_calls&&status_error&&displays==2,
              "capability loss or HDR failure automatically reverts without saving");
    }
    Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; Apply();
    clock_ms=preview_deadline; intptr_t hdr_result=0; SettingsMessage(nullptr,WM_TIMER,kPreviewTimer,0,&hdr_result);
    CheckRestored("HDR timeout restores SDR even without a rendered frame");
    Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; Apply(); Close();
    CheckRestored("Back during HDR preview restores SDR");
    Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; Apply();
    gpu::test_hdr_state=gpu::HdrState::Active; save_ok=false; KeepPreview();
    Check(!app::Get().hdr&&!preview&&!saved_hdr&&status_error&&displays==2,
          "HDR save failure restores the previous SDR display request");
    Reset(); app::Get().hdr=true; gpu::test_hdr_state=gpu::HdrState::Active; draft=ReadGraphics();
    draft.hdr_peak_nits=1500; draft.hdr_paper_white_nits=250; Apply();
    Check(preview&&app::Get().hdr_peak_nits==1500&&!save_calls,"HDR calibration uses guarded preview");
    KeepPreview();
    Check(saved_hdr&&saved_hdr_peak==1500&&saved_hdr_white==250,"kept HDR calibration persists both luminance values");
    draft.hdr=false; Apply();
    Check(preview&&!app::Get().hdr&&!KeepPreview()&&preview,"SDR preview waits until HDR output has stopped");
    gpu::test_hdr_state=gpu::HdrState::Available; KeepPreview();
    Check(!preview&&!saved_hdr,"confirmed SDR output can be kept");
    Reset();app::Get().hdr=true;app::Get().hdr_peak_nits=1200;app::Get().hdr_paper_white_nits=180;
    gpu::test_hdr_state=gpu::HdrState::Active;draft=ReadGraphics();initial_live=CaptureLive();
    draft.hdr_peak_nits=1500;draft.hdr_paper_white_nits=250;Apply();save_ok=false;KeepPreview();
    CheckRestored("failed calibration save restores the previous active HDR mode and both luminance values");
    Reset(); gpu::test_hdr_state=gpu::HdrState::Available; draft.hdr=true; draft.hdr_peak_nits=200;draft.hdr_paper_white_nits=250;Apply();
    Check(!preview&&!app::Get().hdr&&!save_calls&&status_error,"reference white cannot exceed peak luminance");
    Reset(); app::Get().hdr=true;gpu::test_hdr_state=gpu::HdrState::Active;draft=ReadGraphics();
    graphics_section=4;ResetGraphicsSection();
    Check(!draft.hdr&&draft.hdr_peak_nits==1000&&draft.hdr_paper_white_nits==200&&app::Get().hdr,
          "Display defaults stage HDR Off without changing live output before Apply");
    Reset();gpu::test_hdr_state=gpu::HdrState::Available;native_bound=true;native_generation=GetNativeOptionsState().generation;
    draft.hdr=true;draft.language=app::kSpanish;Apply();
    Check(native_phase==NativePhase::Applying&&!app::Get().hdr,"native language Apply waits before committing host HDR");
    const auto hdr_native=TakeNative();gpu::test_hdr_state=gpu::HdrState::DisabledInSystem;CompleteNative(hdr_native);
    Check(!app::Get().hdr&&!preview&&!save_calls&&status_error&&native_phase==NativePhase::Restoring,
          "capability lost during asynchronous native Apply rejects HDR and restores native settings");
    CompleteNative(TakeNative());
    Check(GetNativeOptionsState().values.text_language==app::kEnglish,"HDR rejection restores the previous native language");
    Reset();
    Check(controls.auto_aim&&live_controls.auto_aim,"Auto aim defaults on without changing native behavior");
    controls.auto_aim=false;Close();Check(live_controls.auto_aim&&!save_calls,"Cancel discards staged Auto aim change");
    Reset();controls.auto_aim=false;Apply();
    Check(!live_controls.auto_aim&&!saved_auto_aim&&save_calls==1&&!preview,"Auto aim Apply commits and persists in existing controls transaction");
    Reset();controls.auto_aim=false;save_ok=false;Apply();
    Check(live_controls.auto_aim&&saved_auto_aim&&status_error,"failed Auto aim persistence restores previous live preference");
    Reset();SelectDisplay();controls.auto_aim=false;Apply();
    Check(preview&&!live_controls.auto_aim&&saved_auto_aim,"display preview stages Auto aim without prematurely saving it");
    Close();Check(live_controls.auto_aim&&saved_auto_aim&&!save_calls,"display preview cancellation restores Auto aim with other controls");
    Reset(); SelectDisplay(); controls.sensitivity = -1; Apply();
    CheckRestored("invalid controls cannot partially apply graphics");
    Check(status_error && !save_calls && !timers && !displays, "validation failure does not persist or change display");

    Reset(); draft.scale = 150; draft.motion_blur = false; controls.sensitivity = 0.004f; Apply();
    Check(app::Get().render_percent == 150 && live_controls.sensitivity == 0.004f && save_calls == 1 &&
          !MotionBlurEnabled() && !saved_motion_blur && !preview && !timers && !displays,
          "non-display changes including motion blur persist without display preview");

    Reset(); SelectDisplay(); Apply();
    Check(preview && timers == 1 && displays == 1 && save_calls == 0 && !MotionBlurEnabled() && saved_motion_blur,
          "display preview applies motion blur without saving until kept");
    clock_ms = preview_deadline - 1;
    intptr_t result = -1;
    Check(SettingsMessage(nullptr, WM_TIMER, kPreviewTimer, 0, &result) && preview && result == 0,
          "timer before deadline preserves preview");
    clock_ms = preview_deadline;
    SettingsMessage(nullptr, WM_TIMER, kPreviewTimer, 0, &result);
    CheckRestored("timer restores display and input without a rendering frame");
    Check(displays == 2 && kills == 1 && save_calls == 0, "timeout changes display back without saving rejected settings");

    Reset(); SelectDisplay(); timer_ok = false; Apply();
    CheckRestored("timer creation failure cannot leave preview applied");
    Check(status_error && !save_calls && status.find("recovery timer") != std::string::npos, "timer failure is visible");

    Reset(); SelectDisplay(); Apply(); Close();
    CheckRestored("closing during preview reverts graphics and controls");
    Check(!opened && !settings_open && save_calls == 0, "cancel closes and never persists preview");

    Reset(); SelectDisplay(); Apply(); KeepPreview();
    Check(!preview && save_calls == 1 && kills == 1 && app::Get().width == 1280 &&
          live_controls.sensitivity == 0.004f && !MotionBlurEnabled() && !saved_motion_blur,
          "keep save_calls display, motion blur and input together");

    Reset(); SelectDisplay(); Apply(); save_ok = false; KeepPreview();
    CheckRestored("keep write failure restores live display and input");
    Check(status_error && status.find("injected write failure") != std::string::npos && displays == 2,
          "keep failure remains visible and reapplies previous display");
    save_ok = true; Apply(); KeepPreview();
    Check(app::Get().width == 1280 && save_calls == 2 && !status_error && !MotionBlurEnabled() && !saved_motion_blur,
          "failed display and motion blur save can be retried");

    Reset(); draft.scale = 150; draft.motion_blur = false; controls.sensitivity = 0.004f; save_ok = false; Apply();
    Check(app::Get().render_percent == 100 && live_controls.sensitivity == 0.002f && status_error && MotionBlurEnabled() && saved_motion_blur,
          "non-display write failure restores motion blur, graphics and controls");
    Reset(); draft.scale = 150; draft.motion_blur = false; controls.sensitivity = 0.004f; Close();
    Check(app::Get().render_percent == 100 && live_controls.sensitivity == 0.002f && !save_calls && MotionBlurEnabled(),
          "cancel discards un-applied motion blur and other drafts");

    Reset(); draft.view = {125, 115, false, 150, 0x12ABCD, true, false, 125}; Apply();
    Check(GetViewPreferences() == draft.view && saved_view == draft.view && save_calls == 1 && !preview,
          "all view settings apply and save together without a display preview");
    const auto applied_view = GetViewPreferences();
    draft.view.world_fov_percent = 0; Apply();
    Check(GetViewPreferences() == applied_view && save_calls == 1 && status_error,
          "invalid view draft cannot change live state or write settings");
    Reset(); draft.view = {125, 115, false, 150, 0x12ABCD, true, false, 125}; save_ok = false; Apply();
    Check(GetViewPreferences() == ViewPreferences{} && status_error && saved_view == ViewPreferences{},
          "failed save restores every live camera, HUD and cinematic setting");
    save_ok = true; Apply();
    Check(GetViewPreferences() == draft.view && saved_view == draft.view && !status_error,
          "view save failure remains retryable with the same draft");
    Reset(); draft.view.skip_intro = true; draft.pause_on_focus_loss = false;
    save_ok=false; Apply();
    Check(!SkipIntroEnabled() && app::FocusPauseSetting().load() && status_error, "failed save restores intro and focus behavior");
    save_ok=true; Apply();
    Check(SkipIntroEnabled() && !app::FocusPauseSetting().load() && !preview, "intro and focus apply without a mode change");
    graphics_section=3;ResetGraphicsSection();
    Check(!draft.view.skip_intro && !draft.pause_on_focus_loss && SkipIntroEnabled(), "Cinematics resets only the intro draft");
    graphics_section=4;ResetGraphicsSection();
    Check(draft.pause_on_focus_loss && !app::FocusPauseSetting().load(), "Display resets the focus draft only");
    Reset(); draft.view.world_fov_percent = 125; draft.view.reticle_color = 0xFF0000; Close();
    Check(GetViewPreferences() == ViewPreferences{} && !save_calls,"Cancel discards view changes");
    for (int section = 0; section < 4; ++section) {
        Reset(); graphics_section = section; draft.view = {125, 115, false, 150, 0x12ABCD, true, false, 125};
        draft.scale = 150; ResetGraphicsSection();
        Check(GetViewPreferences() == ViewPreferences{} && !save_calls,"section defaults remain a draft");
        Check(section == 0 ? draft.scale == 100 && draft.view.world_fov_percent == 125 : draft.scale == 150,
              "quality reset does not reset view sections");
        Check(section == 1 ? draft.view.world_fov_percent == 100 && draft.view.weapon_fov_percent == 100 : draft.view.world_fov_percent == 125,
              "camera reset changes only camera defaults");
        Check((section == 2 ? draft.view.show_hud : !draft.view.show_hud) &&
              draft.view.reticle_percent == 150 && draft.view.reticle_color == 0x12ABCD,
              "HUD reset changes only visible HUD defaults and preserves legacy reticle settings");
        Check(section == 3 ? !draft.view.movie_fill && draft.view.cutscene_borders && draft.view.movie_zoom_percent == 100 : draft.view.movie_fill && !draft.view.cutscene_borders && draft.view.movie_zoom_percent == 125,
              "cinematic reset changes only cinematic defaults");
    }

    // Native lifetime starts before the PDA opening animation is ready to
    // publish a preview. Rendering and editing remain separate ownership states.
    Reset();FinishClose();native_visible=false;settings_capture_changes.clear();
    Check(!OpenPcSettings(0,false),"PC page rejects opening outside native Options");
    SetNativeOptionsVisible(true,false);
    Check(native_visible && !opened && !settings_open && !PcSettingsOpen() && !PcSettingsDrawReady() && settings_capture_changes.empty(),
          "original Options entry remains native and does not claim host input or rendering");
    for(const int invalid : {-1,2,5,99})Check(!OpenPcSettings(invalid,false),"unavailable PC categories cannot open a host page");
    for(const int selected_page : {0,1,3,4}) {
        Check(OpenPcSettings(selected_page,false) && opened && settings_open && page==selected_page && graphics_section==4,
              "an added native category opens only its requested PC page");
        Check(PcSettingsDrawReady()&&opening_release,"new page draws immediately while opening input still waits for release");
        const auto unchanged=CaptureLive();draft.scale=150;
        Check(!OpenPcSettings(0,true) && page==selected_page && draft.scale==150 && !main_menu,
              "duplicate page activation cannot replace an existing draft or ownership");
        clock_ms=opened_at+kOpeningDelayMs;Check(PcSettingsDrawReady(),"host and native draw readiness share the same boundary");
        Close();Check(native_visible && !opened && !settings_open && SameLive(unchanged) && !save_calls,
              "PC Back discards its draft and returns to the still-active native Options list");
    }
    Check(OpenPcSettings(0,true) && main_menu,"main-menu native route preserves its artwork offset");
    SelectDisplay();Apply();Check(preview,"PC page starts a guarded display preview without a native value snapshot");
    SetNativeOptionsVisible(false);
    CheckRestored("native Options destruction restores an active PC display preview");
    Check(!opened && !settings_open && !native_visible && !save_calls,"native teardown cannot leave an invisible PC input owner");
    for(int guard=0;guard<4;++guard) {
        Reset();settings_pointer=true;
        if(guard==0)opening_release=true;
        if(guard==1)pc_suspended=true;
        if(guard==2){SelectDisplay();Apply();}
        if(guard==3)binding=0;
        Check(!ClosePcSettingsForNativeMenu() && opened && !save_calls,
              "native category switching cannot interrupt opening, dialog, preview or binding");
        Close();
    }
    Reset();settings_pointer=true;draft.scale=150;controls.invert_y=true;
    Check(ClosePcSettingsForNativeMenu() && native_visible && !opened && !settings_open && !settings_pointer && SameLive(initial_live) && !save_calls,
          "native category switch discards the current PC draft and releases capture without a native exit");
    Check(!ClosePcSettingsForNativeMenu(),"native category close helper cannot claim an inactive PC page");
    Reset();settings_pointer=true;
    Check(ClosePcSettingsForNativeMenu(true)&&!opened&&browse_preview&&!settings_pointer&&SameLive(initial_live)&&!save_calls,
          "clean category hover returns to preview without applying settings or leaving native Options");
    for(int change=0;change<8;++change){
        Reset();settings_pointer=true;
        if(change==0)draft.scale=150;
        if(change==1)draft.view.weapon_fov_percent=130;
        if(change==2)draft.audio_output=audio::kOutputMono;
        if(change==3)controls.sensitivity=.004f;
        if(change==4)controls.invert_y=true;
        if(change==5)controls.auto_aim=false;
        if(change==6)controls.bindings[0].alternate='Z';
        if(change==7)controls.wheel_walk_speed=true;
        const auto desired_graphics=draft;const auto desired_controls=controls;
        Check(!ClosePcSettingsForNativeMenu(true)&&opened&&settings_pointer&&SameGraphics(draft,desired_graphics)&&
              SameControls(controls,desired_controls)&&SameLive(initial_live)&&!save_calls,
              "category hover preserves unapplied graphics, audio, camera and input drafts");
    }
    Reset();draft.scale=150;Apply();
    Check(save_calls==1&&ClosePcSettingsForNativeMenu(true)&&!opened&&app::Get().render_percent==150&&save_calls==1,
          "category hover becomes available after the edited settings are applied");
    for(int guard=0;guard<8;++guard){
        Reset();page=4;
        if(guard==0)opened=false;if(guard==1)page=0;if(guard==2)pc_suspended=true;
        if(guard==3)opening_release=true;if(guard==4)preview=true;
        if(guard==5)native_phase=NativePhase::Applying;if(guard==6)native_phase=NativePhase::Recovery;
        if(guard==7)binding=0;
        Check(!PrepareNativeSaveLoad()&&!save_calls&&!displays,"native checkpoint handoff cannot abandon another page, dialog or settings transaction");
    }
    Reset();page=4;settings_pointer=true;browse_preview=true;
    Check(PrepareNativeSaveLoad()&&native_visible&&!opened&&!browse_preview&&!settings_open&&!settings_pointer&&!save_calls&&!displays,
          "selected native save handoff releases host ownership without recreating preview or exiting native Options itself");

    Reset();draft.scale=150;controls.invert_y=true;
    SetPcSettingsSuspended(true);
    Check(pc_suspended && opened && !settings_open && !PcSettingsDrawReady() && draft.scale==150 && controls.invert_y && SameLive(initial_live),
          "native dialog suspension releases host capture and preserves the PC draft");
    Apply();SetPcSettingsSuspended(true);
    Check(!save_calls && SameLive(initial_live) && settings_capture_changes==std::vector<bool>{false},
          "suspended page cannot apply and repeated suspension does not toggle the input release gate");
    SetPcSettingsSuspended(false);
    Check(settings_open && opening_release && !pc_suspended && settings_capture_changes==std::vector<bool>({false,true}) && draft.scale==150,
          "dialog dismissal reacquires input and waits for its closing press to release");
    Reset();SelectDisplay();Apply();SetPcSettingsSuspended(true);
    clock_ms=preview_deadline;SettingsMessage(nullptr,WM_TIMER,kPreviewTimer,0,&result);
    CheckRestored("window timer restores a PC preview while a native dialog owns input");
    Check(!settings_open && opened && !save_calls,"suspended preview recovery leaves the native dialog operable");
    SetPcSettingsSuspended(false);Close();
    Check(native_visible && !opened && !settings_open,"Back remains available after dialog and timeout recovery");

    // Merged Audio/Graphics stage only native volume/brightness alongside PC
    // values. Native Controls remains outside this transaction and UI.
    auto merged_page=[&](int selected=3){Reset();Close();Check(OpenPcSettings(selected,false),"merged native category opens after a verified snapshot");opening_release=false;};
    merged_page(1);native_draft.subtitles=true;draft.language=app::kSpanish;Apply();
    Check(native_phase==NativePhase::Applying&&app::Get().language==0&&!save_calls,
          "language waits for native subtitle acknowledgement before saving");
    CompleteNative(TakeNative());
    Check(saved_language==app::kSpanish&&app::Get().language==app::kSpanish&&save_calls==1,
          "acknowledged subtitles and text language commit through the existing transaction");
    merged_page(1);native_draft.subtitles=true;draft.language=app::kSpanish;save_ok=false;Apply();CompleteNative(TakeNative());
    Check(native_phase==NativePhase::Restoring&&app::Get().language==0&&saved_language==0&&status_error,
          "failed language persistence also requests rollback of the native subtitle change");
    CompleteNative(TakeNative());Check(SameLive(initial_live),"subtitle rollback leaves the complete previous language and settings intact");
    merged_page();native_draft.music=.2;
    Check(!ClosePcSettingsForNativeMenu(true)&&opened&&native_draft.music==.2&&GetNativeOptionsState().values.music==.75&&!save_calls,
          "category hover retains staged native volume instead of discarding it");
    native_draft=GetNativeOptionsState().values;
    Check(ClosePcSettingsForNativeMenu(true)&&!opened&&!save_calls,
          "unchanged native settings permit category hover");
    merged_page();native_options::Suspend(native_generation,true);
    Check(!ClosePcSettingsForNativeMenu(true)&&opened&&!save_calls,
          "category hover cannot abandon a native transaction suspended by a dialog");
    merged_page();native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,false);native_options::Publish(GetNativeOptionsState().generation,{});
    Check(!ClosePcSettingsForNativeMenu(true)&&opened&&!save_calls,
          "category hover rejects a replaced native settings owner");
    Reset();Close();native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,false);
    Check(!OpenPcSettings(0,false)&&!OpenPcSettings(3,false)&&!opened&&!settings_open,
          "unavailable native snapshot leaves original Audio and Video operable instead of showing a loading overlay");
    Check(!OpenPcSettings(1,false),"merged Controls requires its verified native snapshot before editing");
    Check(OpenPcSettings(4,false),"Saves stays independent of native volume snapshot");Close();
    native_options::Publish(GetNativeOptionsState().generation,{});native_options::Suspend(GetNativeOptionsState().generation,true);
    Check(!OpenPcSettings(3,false),"native modal cannot open a competing merged Audio page");
    const auto changed_audio=[] {NativeOptionsValues v;v.sound_fx=.2;v.music=.4;v.speech=.6;v.gamma=.7;return v;}();
    merged_page();native_draft=changed_audio;draft.audio_output=audio::kOutputSurround71;Apply();
    Check(native_phase==NativePhase::Applying&&GetNativeOptionsState().pending&&!save_calls&&SameLive(initial_live),
          "merged settings wait for native volume/brightness acknowledgement before any PC commit");
    auto request=TakeNative();Check(request.values==changed_audio,"four staged native fields are carried in one native request");
    Apply();Close();Check(!ClosePcSettingsForNativeMenu()&&opened&&settings_open&&native_phase==NativePhase::Applying,
          "pending merged apply rejects duplicate Apply, Back and category switching");
    CompleteNative(request);Check(save_calls==1&&audio::test_output==audio::kOutputSurround71&&GetNativeOptionsState().values==changed_audio,
          "native success commits speaker routing and one PC save");
    Close();Check(!opened&&native_visible&&!GetNativeOptionsState().pending&&save_calls==1,"Back after saved merged Apply returns to categories without exiting native Options");
    merged_page();native_draft=changed_audio;draft.audio_output=audio::kOutputMono;Apply();
    CompleteNative(TakeNative(),NativeOptionsResult::Failed,"native volume rejected");
    Check(SameLive(initial_live)&&!save_calls&&status_error&&status=="native volume rejected"&&opened,
          "native Apply rejection preserves host state and a retryable visible error");
    Apply();CompleteNative(TakeNative());Check(save_calls==1&&!status_error,"same native volume draft can be retried after failure");
    merged_page();native_draft=changed_audio;Apply();CompleteNative(TakeNative(),NativeOptionsResult::RollbackFailed,"brightness recovery failed");
    Check(native_phase==NativePhase::Recovery&&!GetNativeOptionsState().ready&&!save_calls&&!ClosePcSettingsForNativeMenu(),
          "unverified native rollback holds category ownership and blocks PC commit");
    RestoreNative();Check(native_phase==NativePhase::Recovery&&!GetNativeOptionsState().pending,"recovery waits for actual native recapture");
    native_options::Publish(GetNativeOptionsState().generation,changed_audio);RestoreNative();CompleteNative(TakeNative());
    Check(native_phase==NativePhase::Idle&&GetNativeOptionsState().values==NativeOptionsValues{},"recovery restores the original verified four-field snapshot");
    merged_page();native_draft=changed_audio;draft.audio_output=audio::kOutputMono;save_ok=false;Apply();CompleteNative(TakeNative());
    Check(SameLive(initial_live)&&native_phase==NativePhase::Restoring&&status_error&&save_calls==1&&opened,
          "failed PC save restores host routing and queues native volume rollback before allowing Back");
    CompleteNative(TakeNative(),NativeOptionsResult::Failed,"native restore refused");
    Check(native_phase==NativePhase::Recovery&&status_error&&settings_open,"failed native restore remains visible and retains input ownership");
    RestoreNative();CompleteNative(TakeNative());save_ok=true;Apply();CompleteNative(TakeNative());
    Check(save_calls==2&&GetNativeOptionsState().values==changed_audio&&audio::test_output==audio::kOutputMono,
          "full rollback recovery preserves the desired draft for a successful retry");
    merged_page(0);native_draft.gamma=.7;SelectDisplay();Apply();CompleteNative(TakeNative());
    Check(preview&&!save_calls&&GetNativeOptionsState().values.gamma==.7,"Graphics preview stages native brightness before committing PC display settings");
    Close();Check(!preview&&SameLive(initial_live)&&native_phase==NativePhase::Restoring&&opened&&settings_open,
          "Back restores preview immediately but waits for brightness rollback before releasing native categories");
    CompleteNative(TakeNative());Check(!opened&&native_visible&&!settings_open&&!save_calls&&!GetNativeOptionsState().pending,
          "brightness rollback acknowledgement closes only the merged PC page");
    merged_page(0);native_draft.gamma=.7;SelectDisplay();Apply();CompleteNative(TakeNative());save_ok=false;KeepPreview();
    Check(SameLive(initial_live)&&native_phase==NativePhase::Restoring&&status_error,"failed Keep restores display and queues brightness rollback");
    CompleteNative(TakeNative());Check(GetNativeOptionsState().values.gamma==.5&&opened&&status_error,"failed Keep retains error after native brightness recovers");
    merged_page(0);native_draft.gamma=.7;SelectDisplay();Apply();CompleteNative(TakeNative());
    SetPcSettingsSuspended(true);native_options::Suspend(GetNativeOptionsState().generation,true);
    clock_ms=preview_deadline;SettingsMessage(nullptr,WM_TIMER,kPreviewTimer,0,&result);
    Check(SameLive(initial_live)&&native_phase==NativePhase::Recovery&&!settings_open,
          "native dialog cannot prevent window timer from restoring a display preview");
    native_options::Suspend(GetNativeOptionsState().generation,false);SetPcSettingsSuspended(false);RestoreNative();CompleteNative(TakeNative());
    Check(GetNativeOptionsState().values.gamma==.5&&native_phase==NativePhase::Idle&&opened,"brightness recovery remains retryable after native dialog dismissal");
    merged_page();native_draft=changed_audio;controls.sensitivity=-1;Apply();CompleteNative(TakeNative());
    Check(native_phase==NativePhase::Restoring&&SameLive(initial_live)&&!save_calls,"host validation failure after native acknowledgement rolls native values back");
    CompleteNative(TakeNative());
    merged_page();native_draft=changed_audio;Apply();request=TakeNative();native_options::End(kOptionsMovie);SetNativeOptionsVisible(false);
    native_options::Begin(kOptionsMovie,false);native_options::Publish(GetNativeOptionsState().generation,{});SetNativeOptionsVisible(true);
    Check(OpenPcSettings(3,false),"replacement native Options owner can open a fresh merged page");CompleteNative(request);
    Check(!save_calls&&GetNativeOptionsState().values==NativeOptionsValues{}&&native_phase==NativePhase::Idle,
          "late completion cannot commit into a different native Options generation");
    merged_page(1);native_draft.invert_y=native_draft.crosshairs=native_draft.subtitles=true;
    native_draft.vibration=false;native_draft.look_speed=.8;native_draft.control_scheme=2;
    controls.bindings[0].primary='U';controls.sensitivity=.004f;
    const auto all_controls=native_draft;Apply();request=TakeNative();
    Check(request.values==all_controls&&native_phase==NativePhase::Applying&&SameLive(initial_live)&&!save_calls,
          "controller look, toggles and layout stage together with keyboard/mouse changes before native acknowledgement");
    CompleteNative(request);Check(GetNativeOptionsState().values==all_controls&&live_controls.bindings[0].primary=='U'&&live_controls.sensitivity==.004f&&save_calls==1,
          "complete native Controls acknowledgement commits its keyboard and mouse settings once");
    native_draft={};controls.sensitivity=.006f;save_ok=false;Apply();CompleteNative(TakeNative());
    Check(native_phase==NativePhase::Restoring&&live_controls.sensitivity==.004f&&status_error,
          "failed unified Controls save restores the previous PC controls before native rollback");
    CompleteNative(TakeNative());Check(GetNativeOptionsState().values==all_controls&&native_phase==NativePhase::Idle&&status_error,
          "unified Controls recovery restores every prior native toggle, look speed and controller layout");

    for(int guard=0;guard<8;++guard) {
        Reset();auto generation=GetNativeOptionsState().generation;
        native_options::PublishSaves(generation,{},"",{},true,true);
        if(guard==0)native_options::End(kOptionsMovie);
        if(guard==1||guard==2){
            native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,guard==2);generation=GetNativeOptionsState().generation;
            if(guard==2)native_options::Publish(generation,{});
            native_options::PublishSaves(generation,{},"",{},true,true);
        }
        if(guard==3)native_options::Suspend(generation,true);
        if(guard==4)++generation;
        if(guard==5)native_options::PublishSaves(generation,{},"",{},false,true);
        if(guard==6)native_options::PublishSaves(generation,{},"",{},true,false);
        if(guard==7)RequestNativeOptionsApply(generation,{});
        Check(!RequestNativeSaveCurrent(generation),"current-save queue rejects inactive, unready, main, suspended, stale, catalog-unready, unavailable and busy owners");
        const auto remaining=TakeNative();
        Check(remaining.kind==(guard==7?native_options::CommandKind::Apply:native_options::CommandKind::None),
              "rejected current save never replaces another queued operation");
    }
    Reset();auto direct_save_generation=GetNativeOptionsState().generation;
    native_options::PublishSaves(direct_save_generation,{{7,"Manual save","",true,"package-a"}},"latest",{},true,true);
    for(const auto& rejected:std::vector<std::pair<uint32_t,std::string>>{{7,""},{7,"package-b"},{8,"package-a"}})
        Check(!RequestNativeSaveLoad(direct_save_generation,rejected.first,rejected.second),"archive queue atomically rejects absent or mismatched captured identity");
    Check(RequestNativeSaveLoad(direct_save_generation,7,"package-a")!=0,"matching archive identity enters the queue");
    auto direct_command=TakeNative();
    native_options::PublishSaves(direct_save_generation,{{7,"Replacement","",true,"package-b"}},"changed",{},true,true);
    Check(direct_command.save_key=="package-a"&&direct_command.save_record=="latest"&&GetNativeSavesState().entries.front().key=="package-a"&&
          !RequestNativeSaveCurrent(direct_save_generation),"pending archive command retains its identity and blocks catalog replacement and concurrent save");
    native_options::Complete(direct_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"load rejected");
    Check(RequestNativeSaveCurrent(direct_save_generation)!=0,"completed archive failure releases the queue for current saving");
    direct_command=TakeNative();auto stale_command=direct_command;++stale_command.request;
    native_options::Complete(stale_command,NativeOptionsResult::Applied,{});
    Check(GetNativeSavesState().pending&&GetNativeSavesState().saving&&!RequestNativeSaveCurrent(direct_save_generation),
          "wrong request completion cannot release a current save or permit a duplicate");
    native_options::Complete(direct_command,NativeOptionsResult::Applied,{});
    Check(!GetNativeSavesState().pending&&!GetNativeSavesState().saving&&GetNativeOptionsState().result==NativeOptionsResult::Applied,
          "current-save acknowledgement clears pending and saving together");
    native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,false);native_options::Publish(GetNativeOptionsState().generation,{});
    native_options::PublishSaves(GetNativeOptionsState().generation,{},"",{},true,true);
    Check(RequestNativeSaveCurrent(GetNativeOptionsState().generation)!=0,"new native owner can create its own save request");
    auto new_save_command=TakeNative();native_options::Complete(direct_command,NativeOptionsResult::Failed,{},"stale failure");
    Check(GetNativeSavesState().pending&&GetNativeSavesState().saving&&GetNativeOptionsState().request==new_save_command.request&&GetNativeSavesState().error.empty(),
          "old generation completion cannot fail or release the new session's current save");
    native_options::Complete(new_save_command,NativeOptionsResult::Applied,{});

    ImGui::CreateContext();
    auto& io = ImGui::GetIO(); io.DisplaySize = {1280, 720}; io.DeltaTime = 1.0f / 60;
    io.IniFilename = nullptr; io.Fonts->Build();
    {
        const auto reports=performance_reports, settings=performance_settings;
        gShowFps=false;
        for(int i=0;i<120;++i) {
            ImGui::NewFrame(); DrawSettingsMenu(60); ImGui::Render();
        }
        Check(diag::Enabled() ? performance_reports>reports && performance_reports<=reports+2 && performance_settings>settings
                              : performance_reports==reports && performance_settings==settings,
              "diagnostic summaries are opt-in and bounded, independently of FPS overlay");
        const auto before=performance_settings;
        app::Get().fps_cap=85;
        ImGui::NewFrame(); DrawSettingsMenu(85); ImGui::Render();
        Check(performance_settings==before+(diag::Enabled()?1:0),"diagnostics records applied cap changes");
    }
    Reset();io.MouseDown[0]=true;
    Check(!ClosePcSettingsForNativeMenu(true)&&opened&&!save_calls,
          "crossing a category while holding a mouse button cannot end a control drag");
    io.MouseDown[0]=false;GImGui->ActiveId=123;
    Check(!ClosePcSettingsForNativeMenu(true)&&opened&&!save_calls,
          "an active ImGui control keeps ownership during category hover");
    GImGui->ActiveId=0;
    Check(ClosePcSettingsForNativeMenu(true)&&!opened&&!save_calls,
          "releasing a clean control restores category hover");
    const auto help_font_path=std::filesystem::path("resources/fonts/MiramontePro.ttf");
    auto* help_font=io.Fonts->AddFontFromFileTTF(help_font_path.string().c_str(),24.f);
    Check(help_font!=nullptr,"load the production Options font for HUD-help layout checks");
    io.Fonts->Build();
    Check(help_font->FindGlyphNoFallback(0x00F1)!=nullptr,"production Options font can render the accented language name");
    // Guide registers more fonts after SettingsWindow, invalidating an earlier atlas.
    io.Fonts->AddFontFromFileTTF(help_font_path.string().c_str(),28.f);
    io.Fonts->AddFontFromFileTTF(help_font_path.string().c_str(),56.f);
    FinalizeSettingsFonts();
    unsigned char* uploaded_pixels=nullptr; int uploaded_width=0,uploaded_height=0;
    io.Fonts->GetTexDataAsRGBA32(&uploaded_pixels,&uploaded_width,&uploaded_height);
    Check(uploaded_pixels&&uploaded_width>0&&uploaded_height>0,"backend uploads finalized atlas after Guide font registration");
    Reset();FinishClose();gShowFps=true;
    PerformanceHistory history;
    for (unsigned i=1;i<=181;++i) history.Record(float(i)/1000.f);
    Check(history.count==180&&history.next==1&&std::abs(history.Latest()-181)<.001f&&std::abs(history.times[history.next]-2)<.001f,
          "frame graph retains the latest180 real intervals in chronological ring order without averaging away spikes");
    for(float invalid:{0.f,-1.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}) {
        history.Record(.1f);history.Record(invalid);
        Check(history.count==0&&history.Latest()==0,"invalid frame interval clears stale graph instead of plotting invalid or fabricated values");
    }
    const auto old_counter_font=font;font=help_font;
    auto counter_frame=[&](double fps,float delta=1.f/60) {
        constexpr const char* path="evidence/frame-time-counter.txt";
        auto* output=std::fopen(path,"wb");Check(output!=nullptr,"open counter text capture");std::fclose(output);
        io.DeltaTime=delta;
        ImGui::NewFrame();ImGui::Begin("counter text capture");ImGui::LogToFile(-1,path);
        DrawSettingsMenu(fps);ImGui::LogFinish();ImGui::End();ImGui::Render();
        auto* input=std::fopen(path,"rb");Check(input!=nullptr,"read counter text capture");
        char text[256]{};std::fread(text,1,sizeof(text)-1,input);std::fclose(input);return std::string(text);
    };
    struct CounterCase {double fps;float delta;uint32_t cap;const char* label;const char* fps_label;};
    for(const auto& sample:std::vector<CounterCase>{{60,1.f/30,144,"33.3 ms | target 6.9 ms","60.0 FPS"},
            {144,1.f/144,1,"6.9 ms | display refresh","144.0 FPS"},{60,.1f,0,"100.0 ms | uncapped","60.0 FPS"},
            {0,1.f/60,60,"16.7 ms | target 16.7 ms","-- FPS"},{-1,1.f/60,60,"16.7 ms | target 16.7 ms","-- FPS"},
            {std::numeric_limits<double>::infinity(),1.f/60,60,"16.7 ms | target 16.7 ms","-- FPS"},
            {std::numeric_limits<double>::quiet_NaN(),1.f/60,60,"16.7 ms | target 16.7 ms","-- FPS"}}) {
        app::Get().fps_cap=sample.cap;
        counter_frame(sample.fps,sample.delta);const auto text=counter_frame(sample.fps,sample.delta);
        const auto fps_at=text.find(sample.fps_label),time_at=text.find(sample.label);
        Check(fps_at!=std::string::npos&&time_at>fps_at&&time_at!=std::string::npos&&text.find('\n',fps_at)<time_at,
              "rolling graph shows current measured frame time below sampled FPS, with honest explicit/refresh/unlimited targets");
        const auto* counter=ImGui::FindWindowByName("Frame rate");
        Check(counter&&counter->Active&&(counter->Flags&ImGuiWindowFlags_NoInputs)==ImGuiWindowFlags_NoInputs&&
              (counter->Flags&ImGuiWindowFlags_NoFocusOnAppearing)&&counter->Pos.x>=0&&counter->Pos.x+counter->Size.x<=io.DisplaySize.x&&
              counter->ContentSize.x>=260&&counter->ContentSize.y>=90,
              "compact FPS and graph panel stays inside the display and never captures input or focus");
        Check(help_font->CalcTextSizeA(21,10000,0,sample.label).x<=260-2*ImGui::GetStyle().FramePadding.x,
              "current timing and target label fit the reference-size graph with the production font");
    }
    for(ImVec2 size:{ImVec2{640,480},ImVec2{1280,720},ImVec2{2560,1440},ImVec2{3840,2160}}){
        io.DisplaySize=size;counter_frame(144);counter_frame(144);
        const auto* counter=ImGui::FindWindowByName("Frame rate");
        Check(counter->Pos.x>size.x*.5f&&counter->Pos.y==12&&std::abs(counter->Pos.x+counter->Size.x-(size.x-12))<.1f&&
              counter->Pos.y+counter->Size.y<size.y&&counter->Size.x<300,
              "reference-size panel remains at top-right clear of the health HUD across output sizes");
    }
    io.DisplaySize={1280,720};
    gShowFps=false;counter_frame(60);
    Check(!ImGui::FindWindowByName("Frame rate")->Active&&performance_history.count==0,"existing toggle hides both metrics and clears stale history");
    gShowFps=true;counter_frame(60,.02f);
    Check(performance_history.count==1&&std::abs(performance_history.Latest()-20)<.001f,"reenabled graph starts from a fresh actual frame interval");
    gShowFps=false;font=old_counter_font;io.DeltaTime=1.f/60;
    Reset();FinishClose();native_visible=false;font=help_font;
    PublishSaveNotice(SaveNoticeKind::Saving,"Saving current position...");
    Check(counter_frame(60).find("Saving current position...")!=std::string::npos,"actual pending save status is visible in gameplay");
    clock_ms+=60000;
    Check(counter_frame(60).find("Saving current position...")!=std::string::npos,"pending save stays visible until the backend reports a result");
    PublishSaveNotice(SaveNoticeKind::Saved,"Game saved.");counter_frame(60);clock_ms+=2999;
    Check(counter_frame(60).find("Game saved.")!=std::string::npos,"completed save is acknowledged for three seconds");
    ++clock_ms;Check(counter_frame(60).find("Game saved.")==std::string::npos,"completed-save notice expires without a stale persistent overlay");
    PublishSaveNotice(SaveNoticeKind::Error,"Save failed: storage unavailable.");counter_frame(60);clock_ms+=5999;
    Check(counter_frame(60).find("Save failed: storage unavailable.")!=std::string::npos,"save error remains readable for six seconds");
    ++clock_ms;Check(counter_frame(60).find("Save failed: storage unavailable.")==std::string::npos,"error notice expires after six seconds");
    PublishSaveNotice(SaveNoticeKind::Loading,"Loading saved game...");counter_frame(60);clock_ms+=60000;
    Check(counter_frame(60).find("Loading saved game...")!=std::string::npos,"load status follows backend completion instead of a guessed timer");
    for(unsigned owner=0;owner<4;++owner) {
        native_visible=owner==0;opened=owner==1;browse_preview=owner==2;save_notice_context=owner!=3;
        counter_frame(60);
        Check(!ImGui::FindWindowByName("Save status")->Active,"save notices never bleed over native menus, host Options, previews or inactive gameplay");
    }
    native_visible=opened=browse_preview=false;save_notice_context=true;
    for(ImVec2 size:{ImVec2{640,480},ImVec2{1280,720},ImVec2{2560,1440}}) {
        io.DisplaySize=size;counter_frame(60);counter_frame(60);
        const auto* notice=ImGui::FindWindowByName("Save status");
        Check(notice&&notice->Active&&(notice->Flags&ImGuiWindowFlags_NoInputs)==ImGuiWindowFlags_NoInputs&&
              (notice->Flags&ImGuiWindowFlags_NoFocusOnAppearing)&&notice->Pos.x>=0&&notice->Pos.x+notice->Size.x<=size.x&&
              std::abs(notice->Pos.x+notice->Size.x*.5f-size.x*.5f)<1&&notice->Pos.y>size.y*.5f&&
              notice->Pos.y+notice->Size.y<size.y,
              "save status is bottom-centered within the display and never captures input or focus");
    }
    PublishSaveNotice(SaveNoticeKind::None,{});counter_frame(60);
    Check(!ImGui::FindWindowByName("Save status")->Active,"backend can explicitly clear a pending save or load notice");
    PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
    Check(NativeLoadPreparing(),"confirmed-load preparation atomically blocks input without acquiring the UI mutex");
    native_visible=true;save_notice_context=false;gShowFps=true;
    for(ImVec2 size:{ImVec2{640,480},ImVec2{1280,720},ImVec2{2560,1440}}) {
        io.DisplaySize=size;counter_frame(60);
        const auto* draw=ImGui::GetForegroundDrawList();
        Check(draw->VtxBuffer.Size>4&&draw->VtxBuffer[0].pos.x==0&&draw->VtxBuffer[0].pos.y==0&&
              draw->VtxBuffer[2].pos.x==size.x&&draw->VtxBuffer[2].pos.y==size.y&&draw->VtxBuffer[0].col==IM_COL32(0,0,0,255),
              "preparing a save load covers the entire native menu with opaque Loading presentation at every output size");
        Check(!ImGui::FindWindowByName("Save status")->Active&&!ImGui::FindWindowByName("Frame rate")->Active,
              "load preparation takes presentation ownership before gameplay notices and FPS without stealing ImGui focus");
    }
    PublishSaveNotice(SaveNoticeKind::Loading,"Loading...");
    Check(!NativeLoadPreparing(),"native load handoff releases the preparation input guard");
    counter_frame(60);Check(ImGui::GetForegroundDrawList()->VtxBuffer.Size>4,"handoff retains one cover frame over the already-rendered old menu");
    counter_frame(60);Check(ImGui::GetForegroundDrawList()->VtxBuffer.empty(),"native loading screen owns presentation after that single handoff frame");
    PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
    PublishSaveNotice(SaveNoticeKind::Loading,"Loading...");counter_frame(60);
    Check(ImGui::GetForegroundDrawList()->VtxBuffer.Size>4,"immediate writer completion still covers the first host draw without a menu flash");
    for(auto kind:{SaveNoticeKind::Error,SaveNoticeKind::None}) {
        PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
        PublishSaveNotice(kind,"Load unavailable.");counter_frame(60);
        Check(!NativeLoadPreparing()&&ImGui::GetForegroundDrawList()->VtxBuffer.empty(),
              "failure or cancellation immediately removes cover and input guard to reveal original native dialogs");
    }
    native_visible=false;save_notice_context=true;gShowFps=false;
    PublishSaveNotice(SaveNoticeKind::None,{});
    io.DisplaySize={1280,720};font=old_counter_font;
    auto value_id = [](int index) {
        ImGui::NewFrame(); ImGui::Begin("test");
        Cycle("Display mode", index, {"Fullscreen", "Borderless", "Windowed"}, 1);
        ImGuiID id = GImGui->LastItemData.ID;
        ImGui::End(); ImGui::Render(); return id;
    };
    Check(value_id(0) == value_id(1), "production value cycle keeps its ImGui ID when label changes");
    Reset(); SetMotionBlurEnabled(false); draft = ReadGraphics(); page = 0;
    main_menu = false; opened_at = 0; clock_ms = 2000; resolutions = {{0, 0}};
    auto frame = [] {
        ImGui::NewFrame(); DrawSettingsMenu(60); ImGui::Render();
    };
    auto click = [&](float x,float y) {
        io.AddMousePosEvent(x,y);frame();io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();
    };
    auto body_window = [] {
        for(auto* window:GImGui->Windows)
            if(window->Active && std::string(window->Name).find("option body")!=std::string::npos)return window;
        return static_cast<ImGuiWindow*>(nullptr);
    };
    auto wheel_on = [&](float x,float y,float delta) {
        io.AddMousePosEvent(x,y);frame();io.AddMouseWheelEvent(0,delta);frame();
    };
    Reset();FinishClose();font=help_font;
    frame();frame();
    Check(!PcSettingsDrawReady()&&body_window()==nullptr&&!settings_open,
          "native Options lifetime alone never draws host content before PDA readiness publishes a preview");
    resolutions.clear();
    gpu::renderer_probes=0;
    for(int category:{3,0,1,4,1,0,3}) {
        Check(PreviewPcSettings(category,false),"category hover available");
        frame();
        Check(resolutions.empty()&&!gpu::renderer_probes,"preview never enumerates display modes or probes renderers");
    }
    Check(PreviewPcSettings(0,false)&&PcSettingsDrawReady()&&!PcSettingsOpen()&&!settings_open,
          "native category focus displays its new preview immediately without taking input");
    io.AddMousePosEvent(700,266);frame();frame();frame();
    Check(body_window()!=nullptr&&!io.WantCaptureKeyboard&&!io.WantCaptureMouse&&GImGui->NavWindow==nullptr,
          "real preview body has no mouse capture or keyboard/controller navigation focus");
    io.AddKeyEvent(ImGuiKey_RightArrow,true);frame();io.AddKeyEvent(ImGuiKey_RightArrow,false);frame();
    Check(draft.mode==app::DisplayMode::Borderless&&!save_calls&&!preview,"native browse input cannot edit a preview control");
    Check(!ActivatePcSettingsAt(169,260)&&!ActivatePcSettingsAt(830,260)&&!ActivatePcSettingsAt(NAN,260)&&!opened,
          "pointer activation rejects points outside the exact host body and nonfinite coordinates");
    io.AddMouseButtonEvent(0,true);Check(ActivatePcSettingsAt(700,266),"fresh native body click activates editing");frame();
    io.AddMouseButtonEvent(0,false);frame();
    Check(opened&&settings_open&&draft.mode==app::DisplayMode::Windowed&&!save_calls,
          "the same body click activates and edits a display value once without a second click");
    Check(resolutions.size()>=6&&gpu::renderer_probes,"full mode and renderer choices available on first edit");
    resolutions.push_back({1234,567});frame();
    Check(resolutions.back().width==1234,"editing reuses monitor modes");
    SettingsMessage(host_window,WM_DISPLAYCHANGE,0,0,nullptr);
    Check(resolutions.empty(),"display change invalidates mode list");
    frame();Check(resolutions.size()>=6&&resolutions.back().width!=1234,"refresh on next display edit frame");
    Close();frame();frame();
    Check(browse_preview&&PcSettingsDrawReady()&&!opened&&!settings_open&&draft.mode==app::DisplayMode::Borderless&&!io.WantCaptureKeyboard&&!io.WantCaptureMouse,
          "first Back discards the edit and keeps the new preview visible while native browse regains input");
    io.AddKeyEvent(ImGuiKey_Escape,true);frame();io.AddKeyEvent(ImGuiKey_Escape,false);frame();
    Check(browse_preview&&native_visible&&!opened,"second Back is left to native category navigation instead of consumed by host preview");
    PreviewPcSettings(3,false);frame();frame();Check(page==3&&!settings_open&&!save_calls,"native category movement switches new previews without activation or persistence");
    SetNativeOptionsVisible(false);frame();frame();Check(!browse_preview&&!PcSettingsDrawReady(),"native Options teardown removes the preview too");
    for(bool in_main:{false,true}) {
        Reset();Close();
        // A stale campaign snapshot must not expose Cheats on the main menu.
        if(in_main)native_options::Publish(GetNativeOptionsState().generation,{},0x37000);
        Check(!PreviewPcSettings(5,in_main)&&!OpenPcSettings(5,in_main),"Cheats cannot preview or open outside a campaign pause");
        Check(OpenPcSettings(1,in_main),"open Controls outside a campaign pause");
        clock_ms=opened_at+1000;frame();frame();frame();click(700,in_main?208:218);
        Check(native_draft.invert_y&&!save_calls,"first Controls row stays Invert Y in main and non-campaign menus");
    }
    Reset();Close();
    native_options::Publish(GetNativeOptionsState().generation,{},0x37000);
    Check(OpenPcSettings(1,false),"open campaign Controls");
    clock_ms=opened_at+1000;frame();frame();frame();click(700,218);frame();frame();
    Check(page==1&&native_draft.invert_y&&!GetCampaignCheats().god,"campaign Controls starts with Invert Y too");
    Close();
    Check(PreviewPcSettings(5,false)&&page==5&&!opened&&browse_preview,"campaign Cheats has its own category preview");
    frame();frame();
    ResetCampaignCheats();
    Check(!ActivatePcSettings(false),"an expired campaign preview cannot activate Cheats");
    frame();
    Check(!PcSettingsDrawReady(),"an expired campaign preview disappears");
    native_options::Publish(GetNativeOptionsState().generation,{},0x37000);
    Check(OpenPcSettings(5,false)&&native_generation==GetNativeOptionsState().generation,"open Cheats directly from Options");
    clock_ms=opened_at+1000;frame();frame();frame();
    for(int i=0;i<9;++i)click(700,215+34*i);
    const auto all_cheats=[] {
        const auto c=GetCampaignCheats();
        return c.god&&c.infinite&&c.ghost&&c.health&&c.ammo&&c.armor&&c.weapons&&c.gear&&c.mods;
    };
    Check(all_cheats(),"all nine campaign choices toggle through the real rows");
    for(int i=3;i<9;++i)click(700,215+34*i);
    Check(GetCampaignCheats().god&&!GetCampaignCheats().Pending(),"cancel all one-shot requests independently before resuming");
    click(266,674);click(468,674);
    Check(status.empty()&&!save_calls&&!GetNativeOptionsState().pending,"Cheats has no Apply or Reset actions");
    io.AddKeyEvent(ImGuiKey_Escape,true);frame();io.AddKeyEvent(ImGuiKey_Escape,false);frame();
    Check(!opened&&browse_preview&&page==5&&GetCampaignCheats().god&&!settings_open&&!save_calls&&SameLive(initial_live)&&TakeNative().kind==native_options::CommandKind::None,
          "one Back returns to Cheats category preview without saving or losing God mode");
    Check(ActivatePcSettings(false),"reopen Cheats from preview");
    ResetCampaignCheats();frame();
    Check(!opened&&!settings_open&&!PcSettingsDrawReady(),"loss of campaign eligibility while editing closes Cheats and releases input");
    Reset();Close();Check(OpenPcSettings(1,false),"native Controls category opens unified controller and keyboard page");
    clock_ms=opened_at+1000;binding_windows.clear();frame();frame();frame();
    Check(!binding_windows.empty()&&body_window()&&body_window()->ScrollMax.y>0&&
        std::all_of(binding_windows.begin(),binding_windows.end(),[&](auto* window){return window==body_window();}),
          "unified Controls contains every binding under its one outer scrolling page without a subsection or nested viewport");
    click(700,260);Check(native_draft.crosshairs&&!GetNativeOptionsState().values.crosshairs&&!save_calls,"new Controls stages native targeting crosshairs");
    controls.auto_aim=false;native_draft.sound_fx=.2;native_draft.gamma=.7;controls.sensitivity=.004f;controls.bindings[0].primary='U';
    controls.wheel_walk_speed=true;
    const auto native_before_reset=native_draft;click(468,674);
    Check(SameControls(controls,DefaultInputPreferences())&&native_draft==native_before_reset&&!save_calls,
          "Reset PC controls stages only known host defaults, preserving every native controller preference");
    Check(status=="PC control defaults selected. Apply to save.","Controls reset clearly describes its host-only scope and deferred Apply");
    const auto before_controls_wheel=controls;const auto before_native_wheel=native_draft;
    wheel_on(700,260,-4);frame();
    Check(body_window()->Scroll.y>0&&SameControls(controls,before_controls_wheel)&&native_draft==before_native_wheel&&!save_calls,
          "wheel over a Controls value scrolls the unified page without editing or saving that value");
    Close();font=nullptr;
    for(bool in_main:{false,true}) {
        Reset();Close();Check(OpenPcSettings(1,in_main),"Controls Auto aim is available from main and pause Options");
        clock_ms=opened_at+1000;frame();frame();frame();
        const float dx=in_main?44:0,dy=in_main?-10:0;
        click(700+dx,280+dy);
        Check(!controls.auto_aim&&live_controls.auto_aim&&!save_calls,"real Auto aim row stages disabled without changing live assistance");
        Apply();Check(!live_controls.auto_aim&&!saved_auto_aim&&save_calls==1,"main and pause Auto aim both use the checked Apply transaction");
        Close();
    }
    PreviewPcSettings(1,false);
    io.AddMousePosEvent(700,435);frame();frame();frame();
    Check(!io.WantCaptureMouse&&!io.WantCaptureKeyboard&&GImGui->NavWindow==nullptr,
          "unified Controls preview cannot capture mouse or keyboard navigation");
    auto* controls_preview=body_window();
    Check(controls_preview&&controls_preview->ScrollMax.y>0,"Controls preview actually contains the complete scrolling page");
    const float preview_scroll=controls_preview->Scroll.y;
    wheel_on(700,435,-3);frame();
    Check(controls_preview->Scroll.y==preview_scroll,"native browse wheel cannot scroll inactive Controls preview");
    SetNativeOptionsVisible(false);frame();frame();
    // Added native entries route individual pages; the PC view has no sidebar
    // replacing the original Audio, Video or Controls category list.
    Reset();Close();font=help_font;Check(OpenPcSettings(0,false),"native Graphics route opens host page");
    clock_ms=opened_at+1000;frame();frame();frame();
    Check(page==0 && graphics_section==4,"Graphics opens Display including Fullscreen");
    click(700,266);click(700,266);
    Check(draft.mode==app::DisplayMode::Fullscreen && app::Get().display_mode==app::DisplayMode::Borderless && !save_calls && !displays,
          "Fullscreen stays staged until Apply");
    click(1035,302);Check(page==0,"clicking the original category area cannot silently switch PC drafts");
    click(1051,674);Check(!opened && native_visible && !settings_open && !save_calls,"PC Back returns to the native list without exiting it");
    Check(OpenPcSettings(3,false),"native Speaker output route opens its separate PC page");
    clock_ms=opened_at+1000;frame();frame();frame();click(700,435);
    Check(draft.audio_output==audio::kOutputStereo && audio::test_output==audio::kOutputAuto && !save_calls,
          "Audio output stays staged alongside native volume controls");
    click(468,674);Check(draft.audio_output==audio::kOutputAuto && !save_calls,"Speaker reset affects only the PC output draft");
    Close();Check(OpenPcSettings(4,false),"native Saves route opens selectable save catalog");
    clock_ms=opened_at+1000;frame();frame();frame();
    const auto* footer_window=ImGui::FindWindowByName("Condemned Options");
    auto footer_ink=[&](float left,float right){unsigned count=0;for(const auto& v:footer_window->DrawList->VtxBuffer)
        count+=v.pos.x>=left&&v.pos.x<=right&&v.pos.y>=656&&v.pos.y<=692;return count;};
    Check(footer_ink(170,410)>0&&footer_ink(955,1147)>0&&footer_ink(420,660)>0,
          "pause Saves draws Load selected, Save now and Back without Apply or Reset controls");
    click(266,674);
    Check(!save_calls && !preview,"Saves cannot accidentally apply a hidden draft");
    Close();font=nullptr;
    Reset();FinishClose();font=help_font;
    auto save_gen=GetNativeOptionsState().generation;
    native_options::PublishSaves(save_gen,{{0,"Rock Bottom","Checkpoint saved 11/25/2026 10:20",true}},"Rock Bottom|11/25/2026 10:20");
    Check(PreviewPcSettings(4,false),"native Saves category previews the actual catalog");
    io.AddMousePosEvent(700,300);frame();frame();frame();
    Check(selected_save==0&&!PcSettingsOpen()&&!io.WantCaptureMouse&&!io.WantCaptureKeyboard,
          "actual saved checkpoint is selected in noncapturing browse preview");
    LoadSelectedSave();Check(!GetNativeSavesState().pending,"browse preview cannot load before editing activation");
    Check(ActivatePcSettings(false),"Saves editing activates without any native settings changes");
    clock_ms=opened_at+1000;frame();frame();frame();click(270,674);
    auto click_load_confirmation=[&](bool confirm) {
        frame();auto* popup=ImGui::FindWindowByName("Confirm option");
        Check(popup&&popup->Active,"save confirmation uses the actual host modal");
        click(popup->Pos.x+(confirm?405:145),popup->Pos.y+popup->Size.y-39);
    };
    Check(save_confirmation&&save_confirmation->entry.id==0&&!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None,
          "latest checkpoint requires the same single confirmation as archived saves");
    click_load_confirmation(false);
    Check(!save_confirmation&&opened&&!GetNativeSavesState().pending,"cancelling latest checkpoint preserves the Saves page and progress");
    click(270,674);
    native_options::PublishSaves(save_gen,{{0,"Rock Bottom","Checkpoint saved 11/25/2026 10:20",true}},"replacement checkpoint with identical label");
    click_load_confirmation(true);
    Check(!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None&&status_error,
          "latest checkpoint replaced while confirmation is open cannot silently load a different record");
    native_options::PublishSaves(save_gen,{{0,"Rock Bottom","Checkpoint saved 11/25/2026 10:20",true}},"Rock Bottom|11/25/2026 10:20");
    click(270,674);click_load_confirmation(true);
    auto load_command=TakeNative();
    Check(load_command.kind==native_options::CommandKind::LoadCheckpoint&&load_command.generation==save_gen&&
          load_command.save_record=="Rock Bottom|11/25/2026 10:20"&&GetNativeSavesState().pending&&!save_calls&&!displays,
          "Load selected queues the actual native checkpoint record without changing settings or display");
    LoadSelectedSave();Check(TakeNative().kind==native_options::CommandKind::None,"pending load cannot enqueue duplicate native requests");
    Close();Check(opened&&!ClosePcSettingsForNativeMenu(),"pending checkpoint load blocks abandoning native handoff by Back or category switch");
    native_options::Complete(load_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"Checkpoint could not be opened.");frame();
    Check(opened&&status_error&&status=="Checkpoint could not be opened."&&!GetNativeSavesState().pending&&CanLoadSave(GetNativeSavesState()),
          "early native load failure remains visible and retryable on Saves");
    click(270,674);click_load_confirmation(true);load_command=TakeNative();Check(load_command.kind==native_options::CommandKind::LoadCheckpoint,"failed native load can retry through the same selected entry");
    Check(PrepareNativeSaveLoad()&&!PcSettingsDrawReady()&&!settings_open&&GetNativeSavesState().pending,
          "native load handoff releases editor and preview without cancelling the actual queued request");
    native_options::End(kOptionsMovie);frame();Check(!GetNativeSavesState().pending&&!PcSettingsDrawReady(),"native Options end leaves no stale host save editor");
    Reset();FinishClose();Check(OpenPcSettings(4,false),"empty Saves remains a usable page");opening_release=false;
    save_gen=GetNativeOptionsState().generation;native_options::PublishSaves(save_gen,{},"");frame();frame();
    Check(selected_save==UINT32_MAX&&!CanLoadSave(GetNativeSavesState()),"empty actual catalog offers no invented checkpoint or enabled Load");
    native_options::PublishSaves(save_gen,{{0,"Unavailable checkpoint","",false}},"record");frame();for(auto* w:GImGui->Windows)if(w->Active&&std::string(w->Name).find("saved checkpoints")!=std::string::npos)click(w->Pos.x+200,w->Pos.y+18);
    Check(selected_save==0&&!CanLoadSave(GetNativeSavesState()),"unavailable native checkpoint can be inspected but cannot load");
    native_options::PublishSaves(save_gen,{{0,"Rock Bottom","Checkpoint",true}},"record");frame();
    Check(CanLoadSave(GetNativeSavesState()),"existing native checkpoint becomes loadable when native catalog permits");
    native_options::PublishSaves(save_gen,{},"");LoadSelectedSave();Check(!GetNativeSavesState().pending,"entry disappearing after drawing cannot load a stale selection");
    frame();Check(selected_save==UINT32_MAX,"disappeared native entry clears selection");
    native_options::PublishSaves(save_gen,{},"","Storage unavailable.",false);frame();
    Check(status_error&&status=="Storage unavailable."&&!CanLoadSave(GetNativeSavesState()),"unavailable native catalog exposes its error and disables Load");
    native_options::PublishSaves(save_gen,{},"","The game could not read checkpoint information.");
    ImGui::NewFrame();ImGui::Begin("save catalog text proof");ImGui::LogToBuffer();SavesPage(1);
    std::string unavailable_text=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
    Check(unavailable_text.find("unavailable")!=std::string::npos&&unavailable_text.find("No saves")==std::string::npos,
          "failed native getter renders unavailable rather than falsely claiming no saved progress");
    native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,false);native_options::PublishSaves(GetNativeOptionsState().generation,{{0,"New session checkpoint","",true}},"new record");
    LoadSelectedSave();Check(!GetNativeSavesState().pending,"a new Options generation cannot load using stale drawn selection");
    Close();font=nullptr;
    const std::vector<NativeSaveEntry> archived_saves={{0,"Latest checkpoint","Rock Bottom",true},
        {7,"Manual save","Rock Bottom - 10:21",true,"manual-7"},{8,"Earlier checkpoint","Rock Bottom - 10:20",true,"checkpoint-8"}};
    auto open_archive_saves=[&](bool in_main=false) {
        Reset();FinishClose();font=help_font;
        if(in_main){native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,true);native_options::Publish(GetNativeOptionsState().generation,{});}
        save_gen=GetNativeOptionsState().generation;
        native_options::PublishSaves(save_gen,archived_saves,"latest-record",{},true,true);
        Check(OpenPcSettings(4,in_main),"actual Saves catalog opens from main and pause menus");
        clock_ms=opened_at+1000;frame();frame();frame();
    };
    open_archive_saves();
    Check(selected_save==0&&!CanDeleteSave(GetNativeSavesState()),"native latest checkpoint is protected from deletion");
    click(800,674);Check(!save_confirmation&&TakeNative().kind==native_options::CommandKind::None,
          "disabled Delete selected cannot confirm deletion of the engine-owned checkpoint");
    ImGui::NewFrame();ImGui::Begin("protected checkpoint proof");ImGui::LogToBuffer();SavesPage(1);
    const std::string protected_text=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
    Check(protected_text.find("current checkpoint is managed by the game")!=std::string::npos,
          "Saves explains why only archived copies can be deleted");
    selected_save=7;click(800,674);frame();
    auto* delete_popup=ImGui::FindWindowByName("Confirm option");
    Check(save_confirmation&&save_confirmation->deleting&&save_confirmation->generation==save_gen&&
          save_confirmation->entry.key=="manual-7"&&save_confirmation->entry.label=="Manual save"&&
          save_confirmation->history_revision==test_history_revision&&!GetNativeSavesState().pending&&
          TakeNative().kind==native_options::CommandKind::None,
          "Delete captures the selected archive identity, label and history revision before queueing anything");
    Check(delete_popup&&GImGui->NavWindow==delete_popup&&GImGui->NavId==delete_popup->GetID("Cancel delete"),
          "delete confirmation defaults keyboard and controller focus to Cancel");
    click_load_confirmation(false);
    Check(!save_confirmation&&opened&&!GetNativeSavesState().pending&&selected_save==7&&!save_calls,
          "Cancel deletion keeps the selected archive and Saves page unchanged");
    click(800,674);io.AddKeyEvent(ImGuiKey_Escape,true);frame();
    Check(!save_confirmation&&opened&&TakeNative().kind==native_options::CommandKind::None,"Escape cancels deletion without closing Saves");
    io.AddKeyEvent(ImGuiKey_Escape,false);frame();
    click(800,674);physical_settings_pad.connected=true;physical_settings_pad.buttons=input::kB;frame();frame();
    Check(!save_confirmation&&opened&&TakeNative().kind==native_options::CommandKind::None,"controller B cancels deletion without a command");
    physical_settings_pad.buttons=0;frame();frame();physical_settings_pad.connected=false;
    click(800,674);selected_save=8;click_load_confirmation(true);auto delete_command=TakeNative();
    Check(delete_command.kind==native_options::CommandKind::DeleteSave&&delete_command.generation==save_gen&&
          delete_command.save_key=="manual-7"&&delete_command.history_revision==test_history_revision&&
          GetNativeSavesState().pending&&!save_calls&&!displays,
          "confirmed deletion queues its captured archive even if selection changes behind the modal");
    DeleteSelectedSave();LoadSelectedSave();SaveCurrent();
    Check(!save_confirmation&&!CanDeleteSave(GetNativeSavesState())&&TakeNative().kind==native_options::CommandKind::None,
          "pending deletion blocks duplicate deletes and save/load commands");
    native_options::Complete(delete_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"The save is in use.");frame();
    Check(opened&&!save_confirmation&&status_error&&status=="The save is in use."&&CanDeleteSave(GetNativeSavesState()),
          "failed deletion reveals the actual error and keeps the page usable for retry");
    selected_save=7;click(800,674);++test_history_revision;click_load_confirmation(true);
    Check(status_error&&!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None,
          "history changing after confirmation opens requires selecting and confirming again");
    click(800,674);auto delete_replacement=archived_saves;delete_replacement[1].key="replacement-7";
    native_options::PublishSaves(save_gen,delete_replacement,"latest-record",{},true,true);click_load_confirmation(true);
    Check(status_error&&!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None,
          "a reused catalog id cannot delete a different archive than the one confirmed");
    native_options::PublishSaves(save_gen,archived_saves,"latest-record",{},true,true);
    for(const auto notice:{SaveNoticeKind::Saving,SaveNoticeKind::Loading,SaveNoticeKind::PreparingLoad}) {
        PublishSaveNotice(notice,"Busy");DeleteSelectedSave();
        Check(!CanDeleteSave(GetNativeSavesState())&&!save_confirmation&&TakeNative().kind==native_options::CommandKind::None,
              "save/load preparation and active operations disable archive deletion");
    }
    PublishSaveNotice(SaveNoticeKind::None,{});click(800,674);SetPcSettingsSuspended(true);frame();frame();
    Check(!save_confirmation&&!settings_open&&!GetNativeSavesState().pending&&GImGui->OpenPopupStack.empty(),
          "native dialog suspension cancels deletion and releases its modal ownership");
    SetPcSettingsSuspended(false);clock_ms+=1000;frame();frame();frame();
    selected_save=7;click(800,674);click_load_confirmation(true);delete_command=TakeNative();
    auto deleted_catalog=archived_saves;deleted_catalog.erase(deleted_catalog.begin()+1);
    native_options::Complete(delete_command,NativeOptionsResult::Applied,GetNativeOptionsState().values);
    native_options::PublishSaves(save_gen,deleted_catalog,"latest-record",{},true,true);frame();
    Check(opened&&!GetNativeSavesState().pending&&!status_error&&status=="Save deleted."&&selected_save==UINT32_MAX&&
          !CanDeleteSave(GetNativeSavesState())&&!save_calls&&!displays,
          "successful deletion refreshes the list, clears stale selection and keeps Saves open");
    selected_save=8;Check(CanLoadSave(GetNativeSavesState())&&CanDeleteSave(GetNativeSavesState()),
          "remaining archived saves can still be loaded or deleted after completion");
    open_archive_saves(true);selected_save=8;click(844,664);click_load_confirmation(true);delete_command=TakeNative();
    Check(delete_command.kind==native_options::CommandKind::DeleteSave&&delete_command.save_key=="checkpoint-8"&&opened,
          "main-menu Saves uses the same confirmed deletion path for archived checkpoints");
    native_options::Complete(delete_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"Archive changed.");frame();
    Check(opened&&status_error&&status=="Archive changed.","main-menu deletion failure remains visible without navigating away");
    open_archive_saves();selected_save=7;click(270,674);
    Check(save_confirmation&&save_confirmation->generation==save_gen&&save_confirmation->entry.key=="manual-7"&&
          save_confirmation->entry.label=="Manual save"&&!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None,
          "archived load snapshots its generation, identity and visible label before any load request");
    Check(!ClosePcSettingsForNativeMenu()&&!PrepareNativeSaveLoad(),"confirmation cannot be bypassed by category navigation or a native load handoff");
    click_load_confirmation(false);
    Check(!save_confirmation&&opened&&!GetNativeSavesState().pending&&!save_calls,"mouse Cancel returns to Saves without discarding progress or creating a command");
    click(270,674);io.AddKeyEvent(ImGuiKey_Escape,true);frame();
    Check(!save_confirmation&&opened&&!GetNativeSavesState().pending,"Escape dismisses only archive confirmation and preserves Saves");
    io.AddKeyEvent(ImGuiKey_Escape,false);frame();
    click(270,674);physical_settings_pad.connected=true;physical_settings_pad.buttons=input::kB;frame();frame();
    Check(!save_confirmation&&opened&&!GetNativeSavesState().pending,"physical controller B cancels archive confirmation without closing the page");
    physical_settings_pad.buttons=0;frame();frame();physical_settings_pad.connected=false;
    click(270,674);selected_save=8;click_load_confirmation(true);load_command=TakeNative();
    Check(!save_confirmation&&load_command.kind==native_options::CommandKind::LoadCheckpoint&&load_command.save_key=="manual-7"&&
          load_command.generation==save_gen&&GetNativeSavesState().pending&&!save_calls&&!displays,
          "confirmed archive queues the captured save even if current selection changes while the modal is open");
    native_options::Complete(load_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"Archive is unavailable.");frame();
    Check(opened&&status_error&&status=="Archive is unavailable.","archive load failure remains visible and retryable");
    selected_save=7;click(270,674);auto changed_archives=archived_saves;changed_archives[1].key="replacement-7";
    native_options::PublishSaves(save_gen,changed_archives,"latest-record",{},true,true);click_load_confirmation(true);
    Check(!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None&&status_error,
          "reused archive id cannot load a different package than the user confirmed");
    native_options::PublishSaves(save_gen,archived_saves,"latest-record",{},true,true);click(270,674);
    changed_archives=archived_saves;changed_archives[1].loadable=false;
    native_options::PublishSaves(save_gen,changed_archives,"latest-record",{},true,true);click_load_confirmation(true);
    Check(!GetNativeSavesState().pending&&status_error,"archive becoming unavailable before confirmation cannot start a load");
    native_options::PublishSaves(save_gen,archived_saves,"latest-record",{},true,true);click(270,674);
    SetPcSettingsSuspended(true);frame();frame();
    Check(!save_confirmation&&!settings_open&&!GetNativeSavesState().pending&&GImGui->OpenPopupStack.empty(),
          "native dialog suspension cancels archive confirmation and releases its popup and input capture");
    SetPcSettingsSuspended(false);clock_ms+=1000;frame();frame();frame();click(270,674);
    native_options::End(kOptionsMovie);native_options::Begin(kOptionsMovie,false);native_options::Publish(GetNativeOptionsState().generation,{});
    native_options::PublishSaves(GetNativeOptionsState().generation,archived_saves,"latest-record",{},true,true);ConfirmSaveLoad();
    Check(!GetNativeSavesState().pending&&TakeNative().kind==native_options::CommandKind::None&&status_error,
          "old confirmation cannot load a package in a new native Options session");
    open_archive_saves();click(540,674);auto save_command=TakeNative();
    Check(save_command.kind==native_options::CommandKind::SaveCurrent&&GetNativeSavesState().pending&&GetNativeSavesState().saving&&
          status=="Saving current progress..."&&!save_calls&&!displays,
          "pause Save now queues current-world saving without applying settings or reporting premature success");
    SaveCurrent();LoadSelectedSave();Close();
    Check(opened&&!ClosePcSettingsForNativeMenu()&&TakeNative().kind==native_options::CommandKind::None,
          "pending manual save prevents duplicate saves, loads and abandoning its native handoff");
    native_options::Complete(save_command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"Could not write save.");frame();
    Check(CanSaveCurrent(GetNativeSavesState())&&status_error&&status=="Could not write save.","manual save failure stays open with its actual error and permits retry");
    click(540,674);save_command=TakeNative();native_options::Complete(save_command,NativeOptionsResult::Applied,GetNativeOptionsState().values);frame();
    Check(!GetNativeSavesState().pending&&!GetNativeSavesState().saving&&!status_error&&status=="Save created."&&!save_calls,
          "manual save reports success only after native persistence acknowledgement");
    native_options::PublishSaves(save_gen,archived_saves,"latest-record",{},true,false,"Finish the current interaction before saving.");frame();SaveCurrent();
    Check(!CanSaveCurrent(GetNativeSavesState())&&TakeNative().kind==native_options::CommandKind::None,"backend-unavailable manual saving cannot be queued");
    ImGui::NewFrame();ImGui::Begin("manual save availability proof");ImGui::LogToBuffer();SavesPage(1);
    const std::string save_availability=GImGui->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
    Check(save_availability.find("Finish the current interaction before saving.")!=std::string::npos,"pause Saves displays the backend's concrete saving restriction");
    open_archive_saves(true);const auto* main_save_window=ImGui::FindWindowByName("Condemned Options");
    Check(!CanSaveCurrent(GetNativeSavesState()),"main-menu Saves offers no Save now action even with a stale permissive catalog");
    SaveCurrent();Check(TakeNative().kind==native_options::CommandKind::None,"main-menu Save now cannot dispatch through the handler");
    selected_save=7;click(314,664);Check(save_confirmation&&!GetNativeSavesState().pending,"main-menu archive loading uses the same selected-save confirmation");
    click_load_confirmation(false);Close();font=nullptr;
    for(const auto key:{ImGuiKey_Enter,ImGuiKey_E,ImGuiKey_Space,ImGuiKey_3,ImGuiKey_Keypad1}) {
        Reset();Close();io.AddKeyEvent(key,true);frame();Check(OpenPcSettings(0,false),"held-key native selection opens PC page");
        clock_ms=opened_at+1000;
        for(int i=0;i<40;++i)frame();
        Check(opening_release && draft.mode==app::DisplayMode::Borderless && !save_calls && !preview,
              "held native selection key and auto-repeat cannot activate a PC control");
        io.AddKeyEvent(key,false);frame();frame();
        Check(!opening_release && opened && draft.mode==app::DisplayMode::Borderless,"opening key release enables PC editing without a stray action");
        Close();frame();
    }
    Reset();Close();io.AddMousePosEvent(700,266);io.AddMouseButtonEvent(0,true);frame();
    Check(OpenPcSettings(0,false),"native mouse selection opens the PC page");clock_ms=opened_at+1000;frame();frame();
    Check(opening_release && draft.mode==app::DisplayMode::Borderless,"held opening mouse press cannot click through to a display value");
    io.AddMouseButtonEvent(0,false);frame();frame();
    Check(!opening_release && draft.mode==app::DisplayMode::Borderless,"opening mouse-up is consumed before PC controls accept input");
    Close();frame();
    Reset();Close();physical_settings_pad.connected=true;physical_settings_pad.buttons=input::kA;
    Check(OpenPcSettings(0,false),"native physical-controller selection opens PC page");clock_ms=opened_at+1000;
    for(int i=0;i<40;++i)frame();
    Check(opening_release && draft.mode==app::DisplayMode::Borderless && !save_calls,"physical A held through entry cannot repeatedly cycle the selected control");
    physical_settings_pad.buttons=0;frame();frame();frame();
    Check(!opening_release && opened && draft.mode==app::DisplayMode::Borderless,"physical A release makes the PC page usable without an activation");
    physical_settings_pad.buttons=input::kB;frame();frame();
    Check(!opened && native_visible && !settings_open,"physical B closes the PC page to native Options");
    physical_settings_pad.buttons=0;frame();frame();
    Check(!ImGui::IsKeyDown(ImGuiKey_GamepadFaceRight),"PC close releases its ImGui controller navigation state");
    Reset();page=1;main_menu=false;opened_at=0;clock_ms=2000;binding=0;
    frame();frame();Check(!GImGui->OpenPopupStack.empty(),"binding modal is active before asynchronous native dialog handoff");
    SetPcSettingsSuspended(true);frame();frame();
    Check(!settings_open && binding<0 && !io.WantCaptureKeyboard && !io.WantCaptureMouse,
          "native dialog handoff releases ImGui capture even when a binding popup was open");
    SetPcSettingsSuspended(false);frame();frame();
    Close();frame();frame();
    struct ViewShape { float width, height, scale, x, y; };
    const ViewShape view_shapes[] = {{1024,768,.8f,0,96}, {1280,720,1,0,0},
                                     {1720,720,1,220,0}, {1920,1080,1.5f,0,0}};
    for(const bool in_main : {false,true}) for(const auto shape:view_shapes) {
        for(const auto category : {3,0,1,4,5,6,7,8}) {
            if(category==5&&in_main)continue;
            Reset();page=category;graphics_section=4;main_menu=in_main;
            if(category==5)native_options::Publish(GetNativeOptionsState().generation,{},0x37000);
            if(category==6){page=0;graphics_section=0;}
            if(category==7){page=0;graphics_section=4;draft.hdr=true;gpu::test_hdr_state=gpu::HdrState::Active;}
            if(category==8){page=0;graphics_section=4;draft.renderer=app::Renderer::Vulkan;gpu::test_renderer=app::Renderer::Vulkan;}
            if(category==4)native_options::PublishSaves(GetNativeOptionsState().generation,
                {{0,"Rock Bottom","Checkpoint saved 11/25/2026 10:20",true}},"Rock Bottom|11/25/2026 10:20");
            opened_at=0;clock_ms=2000;io.DisplaySize={shape.width,shape.height};font=help_font;
            binding_font_sizes.clear();binding_windows.clear();frame();frame();auto* body=body_window();
            if(category==1){
                Check(!binding_font_sizes.empty(),"production binding rows were actually drawn with the native font");
                bool matching=true;for(float size:binding_font_sizes)matching &= std::abs(size-help_font->FontSize*shape.scale)<.01f;
                Check(matching,"binding table font matches native-sized controls at each client scale");
                Check(body&&body->ScrollMax.y>0&&body->ScrollMax.x==0&&
                    std::all_of(binding_windows.begin(),binding_windows.end(),[&](auto* window){return window==body;}),
                    "all Controls content shares one vertical scroll owner with no horizontal or nested binding scroll");
                ImGui::SetScrollY(body,body->ScrollMax.y);frame();frame();
                for(int slot=0;slot<2;++slot) {
                    const auto point=last_binding_points[slot];
                    Check(body->InnerClipRect.Contains(point),"last primary and alternate bindings are visible at the bottom of the unified page");
                    click(point.x,point.y);
                    Check(binding==kInputActionCount-1&&binding_slot==slot,"last binding opens capture through its real visible button in main and pause layouts");
                    captured_binding_key=VK_ESCAPE;frame();frame();
                    Check(binding<0&&opened&&!save_calls&&SameControls(controls,initial_live.controls),"cancelling a scrolled binding preserves the page and all bindings without saving");
                }
            }
            if(category!=1&&body&&body->ScrollMax.y>0)std::fprintf(stderr,"layout page=%d main=%d size=%.0fx%.0f content=%.1f inner=%.1f scroll=%.1f\n",category,in_main,shape.width,shape.height,body->ContentSize.y,body->InnerRect.GetHeight(),body->ScrollMax.y);
            Check(category==1||(body && body->ScrollMax.y==0 && body->ContentSize.y<=body->InnerRect.GetHeight()+.01f),
                  "native-font options including AO and HDR calibration fit main and pause layouts at every tested aspect");
            const float dx=in_main?44:0,dy=in_main?-10:0;
            Check(std::abs(body->Pos.x-(shape.x+(170+dx)*shape.scale))<1.1f &&
                  std::abs(body->Pos.y-(shape.y+(200+dy)*shape.scale))<1.1f,
                  "native host controls follow the authored main-menu and pause-menu offsets");
        }
    }
    io.DisplaySize={1280,720};
    for(bool gamepad:{false,true}) {
        Reset();Close();font=help_font;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard|ImGuiConfigFlags_NavEnableGamepad;
        physical_settings_pad.connected=gamepad;
        Check(OpenPcSettings(1,false),"unified Controls opens for actual keyboard and controller navigation");
        clock_ms=opened_at+1000;frame();frame();frame();frame();
        auto* body=body_window();
        bool reached_last=false;
        for(int step=0;step<80&&!reached_last;++step) {
            if(gamepad)physical_settings_pad.buttons=input::kDpadDown;
            else io.AddKeyEvent(ImGuiKey_DownArrow,true);
            frame();frame();
            if(gamepad)physical_settings_pad.buttons=0;
            else io.AddKeyEvent(ImGuiKey_DownArrow,false);
            frame();frame();
            reached_last=GImGui->NavId==last_binding_ids[0]||GImGui->NavId==last_binding_ids[1];
        }
        Check(reached_last&&body->Scroll.y>0&&SameControls(controls,initial_live.controls)&&!save_calls,
              "keyboard Down and physical controller D-pad reach the last binding by scrolling without edits");
        if(gamepad)physical_settings_pad.buttons=input::kA;
        else io.AddKeyEvent(ImGuiKey_Enter,true);
        frame();frame();
        if(gamepad)physical_settings_pad.buttons=0;
        else io.AddKeyEvent(ImGuiKey_Enter,false);
        frame();frame();
        Check(binding==kInputActionCount-1,"keyboard Enter and physical controller A activate the scrolled last binding");
        captured_binding_key=VK_ESCAPE;frame();frame();Close();frame();
    }
    // Drive the actual production menu through the physical-pad bridge. No
    // focus injection: tests must reach controls using the navigation engine.
    auto pad_press = [&](uint16_t buttons, int16_t lx=0, int16_t ly=0) {
        physical_settings_pad={};physical_settings_pad.connected=true;
        physical_settings_pad.buttons=buttons;physical_settings_pad.lx=lx;physical_settings_pad.ly=ly;
        frame();frame();
        physical_settings_pad.buttons=0;physical_settings_pad.lx=physical_settings_pad.ly=0;
        frame();frame();
    };
    auto pad_open = [&](int category, bool in_main=false) {
        FinishClose();Reset();FinishClose();font=help_font;
        io.DisplaySize={1280,720};io.AddMousePosEvent(-100,-100);
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard|ImGuiConfigFlags_NavEnableGamepad;
        physical_settings_pad.connected=true;test_prompt_device=PromptDevice::Controller;
        if(category==5)native_options::Publish(GetNativeOptionsState().generation,{},0x37000);
        Check(OpenPcSettings(category,in_main),"controller opens the native category's custom page");
        clock_ms=opened_at+1000;frame();frame();frame();frame();
    };
    auto pad_reach = [&](ImGuiID target, uint16_t direction=input::kDpadDown, int limit=100) {
        for(int i=0;i<limit&&GImGui->NavId!=target;++i)pad_press(direction);
        if(GImGui->NavId!=target)std::fprintf(stderr,"navigation page=%d section=%d target=%08x actual=%08x dir=%x window=%s\n",page,graphics_section,target,GImGui->NavId,direction,GImGui->NavWindow?GImGui->NavWindow->Name:"none");
        Check(GImGui->NavId==target,"controller navigation reaches the requested real control");
    };
    pad_open(5);
    pad_press(input::kA);
    for(int i=1;i<9;++i){
        pad_press(input::kDpadDown);pad_press(i%2?input::kDpadRight:input::kA);
    }
    Check(all_cheats(),"controller reaches and toggles all nine Cheats rows");
    pad_press(input::kB);
    Check(!opened&&browse_preview&&page==5&&!save_calls,"controller B returns directly to Cheats preview");
    for (const bool in_main : {false, true}) {
        pad_open(1,in_main);
        app::test_system_language=app::kSpanish;
        native_draft.text_language=previous_native.text_language=app::kSpanish;
        native_options::Publish(native_generation,native_draft);
        frame();frame();
        const auto language_id=ImHashStr("###value",0,ImHashStr("Text language",0,body_window()->ID));
        pad_reach(language_id);
        Check(draft.language==0&&app::Get().language==0&&!save_calls,
              "drawing and focusing Text language preserves automatic Spanish without silently saving a choice");
        pad_press(input::kDpadRight);
        Check(draft.language==app::kFrench&&app::Get().language==0&&!save_calls,
              "controller stages French from automatic Spanish in main and pause Controls");
        pad_press(input::kDpadRight);
        Check(draft.language==app::kItalian,"controller reaches Italian");
        pad_press(input::kDpadRight);
        Check(draft.language==app::kEnglish,"controller wraps from Italian to English");
        pad_press(input::kDpadLeft);
        pad_press(input::kDpadLeft);
        pad_press(input::kDpadLeft);
        Check(draft.language==app::kSpanish,"controller selects explicit Spanish with the opposite arrow");
        ImRect row=GImGui->NavWindow->NavRectRel[ImGuiNavLayer_Main];row.Translate(GImGui->NavWindow->Pos);
        Check(row.Max.y+2*body_window()->CalcFontSize()+8<=body_window()->ClipRect.Max.y,
              "focused language row leaves room for its explanation inside the menu body");
        click(row.Max.x-15,row.GetCenter().y);
        Check(draft.language==app::kFrench&&app::Get().language==0&&!save_calls,
              "actual mouse click on Text language right arrow stages the alternate language");
        click(row.Min.x+row.GetWidth()*333.f/650.f,row.GetCenter().y);
        Check(draft.language==app::kSpanish,"actual mouse click on Text language left arrow selects Spanish");
        io.AddKeyEvent(ImGuiKey_RightArrow,true);frame();io.AddKeyEvent(ImGuiKey_RightArrow,false);frame();
        Check(draft.language==app::kFrench,"keyboard arrow adjusts the same focused text-language row");
        native_bound=false;
        click(row.Max.x-15,row.GetCenter().y);
        Check(draft.language==app::kFrench&&app::Get().language==0&&!save_calls,
              "an unbound host page disables the language row instead of promising an unsupported live switch");
        native_bound=true;frame();frame();
        Check(!ClosePcSettingsForNativeMenu(true)&&opened,"category hover cannot discard a pending language edit");
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Apply"));
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Reset PC controls"),input::kDpadRight,4);
        pad_press(input::kA);
        Check(draft.language==app::kFrench&&app::Get().language==0&&!save_calls,
              "Reset PC controls leaves the staged language unchanged");
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Apply"),input::kDpadLeft,4);
        pad_press(input::kA);
        Check(!save_calls&&app::Get().language==0&&native_phase==NativePhase::Applying,
              "controller Apply waits for the native language reload before saving");
        CompleteNative(TakeNative());
        Check(saved_language==app::kFrench&&app::Get().language==app::kFrench&&
              GetNativeOptionsState().values.text_language==app::kFrench&&save_calls==1&&status=="Settings saved."&&!preview&&!displays,
              "controller Apply saves the acknowledged active text language without restarting");
        pad_press(input::kB);
    }
    pad_open(1);
    pad_reach(ImHashStr("###value",0,ImHashStr("Text language",0,body_window()->ID)));
    pad_press(input::kDpadRight);pad_press(input::kB);
    Check(!opened&&browse_preview&&app::Get().language==0&&!save_calls,
          "controller Back discards text-language edits without changing automatic selection");
    pad_open(0);
    auto* controller_body=body_window();
    const auto display_mode_id=ImHashStr("###value",0,ImHashStr("Display mode",0,controller_body->ID));
    Check(GImGui->NavId==display_mode_id,"controller entry focuses the first display value");
    io.AddMousePosEvent(510,260);frame();frame();
    pad_press(input::kA);
    Check(draft.mode==app::DisplayMode::Windowed,"controller A advances a cycle even when the idle mouse rests over its left arrow");
    pad_press(0,-32768);
    Check(draft.mode==app::DisplayMode::Borderless,"controller left stick decreases the focused cycle");
    pad_press(0,32767);
    Check(draft.mode==app::DisplayMode::Windowed,"controller right stick increases the focused cycle");
    pad_press(input::kDpadLeft);pad_press(input::kDpadRight);
    Check(draft.mode==app::DisplayMode::Windowed,"D-pad adjustment still works after analog adjustment");
    pad_press(0,11999,11999);
    Check(GImGui->NavId==display_mode_id&&draft.mode==app::DisplayMode::Windowed,"stick drift inside the deadzone neither navigates nor changes a value");
    physical_settings_pad.lx=32767;for(int i=0;i<50;++i)frame();
    Check(GImGui->NavId==display_mode_id,"held horizontal stick adjusts the cycle without leaving its row");
    physical_settings_pad.lx=0;frame();frame();
    const auto held_mode=draft.mode;io.AddKeyEvent(ImGuiKey_Enter,true);frame();io.AddKeyEvent(ImGuiKey_Enter,false);frame();
    Check(int(draft.mode)==(int(held_mode)+1)%3,"keyboard Enter also advances with the idle mouse on the cycle's left arrow");
    const auto before_mouse=draft.mode;click(510,260);
    Check(int(draft.mode)==(int(before_mouse)+2)%3,"an actual left-arrow pointer click still decreases the cycle");
    pad_press(input::kB);
    Check(!opened&&browse_preview&&!save_calls&&SameLive(initial_live),"controller B discards staged display edits and returns to the native category");
    for(const bool in_main:{false,true}) {
        pad_open(0,in_main);gpu::test_hdr_state=gpu::HdrState::Available;frame();frame();
        pad_reach(ImHashStr("###value",0,ImHashStr("Pause on focus loss",0,body_window()->ID)));
        pad_press(input::kDpadRight);
        Check(!draft.pause_on_focus_loss && app::FocusPauseSetting().load(),"controller stages focus pause without live change");
        pad_reach(ImHashStr("###value",0,ImHashStr("HDR",0,body_window()->ID)));
        ImRect hdr_row=GImGui->NavWindow->NavRectRel[ImGuiNavLayer_Main];hdr_row.Translate(GImGui->NavWindow->Pos);
        pad_press(input::kDpadRight);
        Check(draft.hdr&&!app::Get().hdr&&!save_calls,"controller reaches and stages HDR without changing output");
        pad_reach(ImHashStr("###value",0,ImHashStr("Peak brightness (nits)",0,body_window()->ID)));
        pad_press(input::kDpadLeft);Check(draft.hdr_peak_nits==800,"controller adjusts peak luminance");
        pad_reach(ImHashStr("###value",0,ImHashStr("Paper white (nits)",0,body_window()->ID)));
        pad_press(input::kDpadRight);Check(draft.hdr_paper_white_nits==250,"controller adjusts reference white");
        click(hdr_row.Max.x-15,hdr_row.GetCenter().y);
        Check(!draft.hdr&&!app::Get().hdr,"mouse arrow switches staged HDR Off");
        gpu::test_hdr_state=gpu::HdrState::DisabledInSystem;frame();frame();
        click(hdr_row.Max.x-15,hdr_row.GetCenter().y);
        Check(!draft.hdr,"HDR mouse control stays disabled when system HDR is off");
        gpu::test_hdr_state=gpu::HdrState::Available;frame();frame();
        click(hdr_row.Max.x-15,hdr_row.GetCenter().y);
        Check(draft.hdr&&!app::Get().hdr,"mouse arrow switches staged HDR On");
        pad_press(input::kB);
        Check(!opened&&browse_preview&&!app::Get().hdr&&!save_calls,"controller Back discards HDR and calibration edits");
    }
    for(const bool in_main:{false,true}) {
        pad_open(0,in_main);
        pad_press(input::kDpadUp);
        pad_reach(body_window()->GetID("Quality"),input::kDpadRight,5);
        pad_press(input::kA);
        pad_reach(ImHashStr("###value",0,ImHashStr("Ambient occlusion",0,body_window()->ID)));
        pad_press(input::kDpadRight);
        Check(draft.ambient_occlusion==1&&AmbientOcclusionQuality()==0&&!save_calls,
              "controller navigates to AO and stages Low from main and pause menus");
        pad_press(input::kA);
        Check(draft.ambient_occlusion==2,"controller A cycles AO to Medium");
        io.AddKeyEvent(ImGuiKey_RightArrow,true);frame();io.AddKeyEvent(ImGuiKey_RightArrow,false);frame();
        Check(draft.ambient_occlusion==3,"keyboard Right cycles focused AO to High");
        ImRect ao_row=GImGui->NavWindow->NavRectRel[ImGuiNavLayer_Main];ao_row.Translate(GImGui->NavWindow->Pos);
        click(ao_row.Min.x+ao_row.GetWidth()*333.f/650.f,ao_row.GetCenter().y);
        Check(draft.ambient_occlusion==2,"mouse left arrow decreases AO quality");
        click(ao_row.Max.x-15,ao_row.GetCenter().y);
        Check(draft.ambient_occlusion==3,"mouse right arrow increases AO quality");
        pad_reach(ImHashStr("###value",0,ImHashStr("Ragdoll changes",0,body_window()->ID)));
        pad_press(input::kDpadLeft);Check(!draft.ragdoll_changes&&RagdollChangesEnabled(),"controller stages ragdoll Off in main and pause menus");
        ImRect ragdoll_row=GImGui->NavWindow->NavRectRel[ImGuiNavLayer_Main];ragdoll_row.Translate(GImGui->NavWindow->Pos);
        click(ragdoll_row.Max.x-15,ragdoll_row.GetCenter().y);Check(draft.ragdoll_changes,"mouse arrow stages ragdoll On");
        pad_press(input::kB);
        Check(!opened&&browse_preview&&AmbientOcclusionQuality()==0&&!save_calls,
              "controller Back discards AO edits without changing the live renderer");
    }
    for(const bool in_main:{false,true}) {
        pad_open(0,in_main);controller_body=body_window();
        for(const auto section:std::vector<std::pair<const char*,int>>{{"Quality",0},{"Camera",1},{"HUD",2},{"Cinematics",3},{"Display",4}}) {
            pad_press(input::kDpadUp);
            pad_reach(controller_body->GetID("Display"),input::kDpadLeft,5);
            pad_reach(controller_body->GetID(section.first),input::kDpadRight,5);
            pad_press(input::kA);
            Check(graphics_section==section.second&&opened,"controller activates every Graphics section from main and pause menus");
        }
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Apply"));
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Reset page"),input::kDpadRight,3);
        draft.cap=120;pad_press(input::kA);
        Check(draft.cap==1&&!save_calls,"controller can reach Reset page and stage defaults without saving");
        pad_press(input::kDpadLeft);pad_press(input::kA);
        Check(save_calls==1&&opened,"controller can reach Apply and persist the page");
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Back"),input::kDpadRight,4);
        pad_press(input::kA);
        Check(!opened&&browse_preview,"controller activates the visible Back button");
    }
    pad_open(3);
    const double volume_before=native_draft.sound_fx;
    pad_press(input::kA);pad_press(input::kDpadLeft);
    Check(native_draft.sound_fx<volume_before,"controller A edits an Audio slider and D-pad changes its volume");
    pad_press(input::kA);pad_press(0,0,-32768);
    Check(GImGui->NavId!=ImHashStr("##value",0,ImHashStr("Sound effects volume",0,body_window()->ID)),
          "controller A finishes slider editing and left stick navigates to the next volume");
    pad_reach(ImHashStr("###value",0,ImHashStr("Speaker output",0,body_window()->ID)));
    pad_press(input::kDpadRight);
    Check(draft.audio_output==audio::kOutputStereo,"controller changes Audio output through the actual cycle");
    pad_press(input::kB);
    Check(!opened&&!save_calls&&SameLive(initial_live),"Audio Back discards staged volume and speaker edits");
    for(bool in_main:{false,true}) {
        pad_open(1,in_main);
        pad_reach(body_window()->GetID("Mouse wheel walk speed (campaign)"));
        pad_press(input::kA);
        Check(controls.wheel_walk_speed&&!live_controls.wheel_walk_speed&&!save_calls,
              "wheel walk speed defaults off and stages from main and pause Controls");
        Apply();
        Check(live_controls.wheel_walk_speed&&save_calls==1,"Apply saves the wheel walk speed preference");
    }
    pad_open(1);
    pad_reach(last_binding_ids[0]);
    const auto last_action=kInputActionCount-1;
    controls.bindings[last_action].primary='Q';
    pad_press(input::kA);
    Check(binding==last_action,"controller enters key binding capture from its visible row");
    pad_press(input::kB);
    Check(binding<0&&opened&&controls.bindings[last_action].primary=='Q',"controller B cancels binding capture without changing or leaving Controls");
    pad_press(input::kA);pad_press(input::kA);
    Check(binding<0&&opened&&controls.bindings[last_action].primary=='Q',"controller A activates binding Cancel without assigning a controller button as a key");
    pad_press(input::kA);pad_press(input::kDpadRight);pad_press(input::kA);
    Check(binding<0&&opened&&controls.bindings[last_action].primary==0&&!save_calls,"controller can activate Clear binding and stage the cleared slot");
    pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Reset PC controls"));
    pad_press(input::kA);
    Check(SameControls(controls,DefaultInputPreferences())&&!save_calls,"controller can reach Reset PC controls from the scrolled binding table");
    pad_press(input::kB);
    for(const bool keep:{false,true}) {
        pad_open(0);pad_press(input::kDpadRight);
        pad_reach(ImGui::FindWindowByName("Condemned Options")->GetID("Apply"));pad_press(input::kA);
        Check(preview&&opened&&!save_calls,"controller Apply opens display preview before persisting");
        if(keep)pad_press(input::kA);else pad_press(input::kB);
        Check(!preview&&opened&&save_calls==unsigned(keep)&&app::Get().display_mode==(keep?app::DisplayMode::Windowed:app::DisplayMode::Borderless),
              "controller can keep or revert the timed display preview without leaving Graphics");
    }
    for(const bool in_main:{false,true}) {
        pad_open(4,in_main);
        native_options::PublishSaves(GetNativeOptionsState().generation,archived_saves,"latest-record",{},true,true);
        focus_first=true;frame();frame();frame();
        pad_press(input::kDpadDown);pad_press(input::kA);
        Check(selected_save==7,"controller selects an archived save from the actual list");
        auto* owner=ImGui::FindWindowByName("Condemned Options");
        pad_reach(owner->GetID("Load selected"));pad_press(input::kA);
        Check(save_confirmation&&!save_confirmation->deleting,"controller activates Load selected");
        pad_press(input::kA);
        Check(!save_confirmation&&opened&&TakeNative().kind==native_options::CommandKind::None,"controller A defaults to Cancel on load confirmation");
        pad_press(input::kA);pad_press(input::kDpadRight);pad_press(input::kA);
        auto command=TakeNative();
        Check(command.kind==native_options::CommandKind::LoadCheckpoint&&command.save_key=="manual-7","controller explicitly confirms loading the selected archive");
        native_options::Complete(command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"test load failure");frame();frame();
        pad_reach(owner->GetID("Delete selected"),input::kDpadRight,4);pad_press(input::kA);
        Check(save_confirmation&&save_confirmation->deleting,"controller activates Delete selected after load recovery");
        pad_press(input::kA);
        Check(!save_confirmation&&opened&&TakeNative().kind==native_options::CommandKind::None,"controller A defaults to Cancel on delete confirmation");
        pad_press(input::kA);pad_press(input::kDpadRight);pad_press(input::kA);command=TakeNative();
        Check(command.kind==native_options::CommandKind::DeleteSave&&command.save_key=="manual-7","controller explicitly confirms deleting the selected archive");
        native_options::Complete(command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"test delete failure");frame();frame();
        if(!in_main) {
            pad_reach(owner->GetID("Save now"),input::kDpadLeft,4);pad_press(input::kA);command=TakeNative();
            Check(command.kind==native_options::CommandKind::SaveCurrent,"controller activates Save now from pause Saves");
            pad_press(input::kB);Check(opened,"controller Back cannot abandon a pending save");
            native_options::Complete(command,NativeOptionsResult::Failed,GetNativeOptionsState().values,"test save failure");frame();frame();
        }
        pad_press(input::kB);Check(!opened,"controller B exits Saves after the backend finishes");
    }
    pad_open(0);physical_settings_pad.connected=false;frame();frame();
    Check(!(io.BackendFlags&ImGuiBackendFlags_HasGamepad)&&!ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown),"controller disconnect releases the host gamepad navigation state");
    pad_press(input::kB);Check(!opened,"reconnected controller can exit the current page");
    pad_open(0);
    auto navigation_text=[&] {
        constexpr const char* path="evidence/settings-navigation.txt";
        auto* output=std::fopen(path,"wb");Check(output!=nullptr,"open navigation text capture");std::fclose(output);
        ImGui::NewFrame();ImGui::Begin("navigation help capture");ImGui::LogToFile(-1,path);
        DrawSettingsMenu(60);ImGui::LogFinish();ImGui::End();ImGui::Render();
        auto* input=std::fopen(path,"rb");Check(input!=nullptr,"read navigation text capture");
        char text[4096]{};std::fread(text,1,sizeof(text)-1,input);std::fclose(input);return std::string(text);
    };
    Check(navigation_text().find("D-pad / left stick: move or adjust")!=std::string::npos,"custom menu displays controller navigation help for the active pad");
    test_prompt_device=PromptDevice::KeyboardMouse;
    Check(navigation_text().find("Arrow keys: move or adjust")!=std::string::npos,"custom menu switches help immediately when keyboard or mouse becomes active");
    FinishClose();
    test_prompt_device=PromptDevice::KeyboardMouse;
    for (const auto shape : view_shapes) {
        Reset(); page=0; graphics_section=2; main_menu=false; opened_at=0; clock_ms=2000;
        io.DisplaySize={shape.width,shape.height}; font=help_font;
        frame(); frame();
        ImGuiWindow* body=nullptr;
        for(auto* window:GImGui->Windows)
            if(window->Active && std::string(window->Name).find("option body")!=std::string::npos) body=window;
        Check(body && body->ScrollMax.y==0 && body->ContentSize.y<=body->InnerRect.GetHeight()+.01f,
              "HUD controls and prompt/subtitle guidance fit the real-font body at every tested aspect");
    }
    font=nullptr;
    for (const auto shape : view_shapes) {
        Reset(); page=0; main_menu=false; opened_at=0; clock_ms=2000;
        io.DisplaySize={shape.width,shape.height}; draft.motion_blur=false;
        frame(); frame();
        ImGuiWindow* body=nullptr;
        for (auto* window : GImGui->Windows)
            if (window->Active && std::string(window->Name).find("option body")!=std::string::npos) body=window;
        auto* parent=ImGui::FindWindowByName("Condemned Options");
        const float expected_font=ImGui::GetFont()->FontSize*io.FontGlobalScale*shape.scale;
        Check(body && parent && std::abs(body->CalcFontSize()-expected_font)<.01f &&
              std::abs(parent->CalcFontSize()-expected_font)<.01f,
              "parent and option-body fonts scale once at 4:3, 16:9 and ultrawide client sizes");
        Check(std::abs(body->Pos.x-(shape.x+170*shape.scale))<1.1f &&
              std::abs(body->Pos.y-(shape.y+200*shape.scale))<1.1f &&
              std::abs(body->Size.x-660*shape.scale)<1.1f && std::abs(body->Size.y-380*shape.scale)<1.1f,
              "actual option body follows the centered 16:9 picture");
        Check(body->Pos.y+body->Size.y<=shape.y+580*shape.scale+.1f,
              "Graphics content ends before the navigation hint at592 and status at622");
        io.AddMousePosEvent(shape.x+266*shape.scale,shape.y+674*shape.scale); frame();
        io.AddMouseButtonEvent(0,true); frame(); io.AddMouseButtonEvent(0,false); frame();
        Check(save_calls==1 && !MotionBlurEnabled() && opened,
              "actual Apply hit target stays aligned after client resizing");
        SelectDisplay(); Apply(); frame(); frame();
        auto* confirm=ImGui::FindWindowByName("Confirm option");
        Check(preview && confirm && confirm->Active && std::abs(confirm->CalcFontSize()-expected_font)<.01f,
              "confirmation modal font scales once with its parent");
        io.AddKeyEvent(ImGuiKey_Escape,true); frame(); io.AddKeyEvent(ImGuiKey_Escape,false); frame();
        Check(!preview && opened,"display-preview Escape recovery survives every tested client shape");
    }
    io.DisplaySize={1280,720}; Reset(); SetMotionBlurEnabled(false); draft=ReadGraphics(); page=0;
    main_menu=false; opened_at=0; clock_ms=2000;
    frame(); frame();
    io.AddMousePosEvent(468, 674); io.AddMouseButtonEvent(0, true); frame();
    io.AddMouseButtonEvent(0, false); frame();
    Check(draft.motion_blur && !MotionBlurEnabled() && save_calls == 0,
          "actual Reset page button stages motion blur default without applying or saving");
    Apply();
    Check(MotionBlurEnabled() && saved_motion_blur && save_calls == 1 && !preview,
          "applying reset defaults restores and save_calls motion blur");
    Reset(); page = 0; main_menu = false; opened_at = 0; clock_ms = 2000; frame(); frame();
    io.AddMousePosEvent(495, 216); frame(); io.AddMouseButtonEvent(0, true); frame(); io.AddMouseButtonEvent(0, false); frame();
    Check(graphics_section == 1 && !save_calls,"mouse opens Camera inside the Graphics page");
    io.AddMousePosEvent(627, 216); frame(); io.AddMouseButtonEvent(0, true); frame(); io.AddMouseButtonEvent(0, false); frame();
    Check(graphics_section == 2 && !save_calls,"mouse opens HUD inside the Graphics page");
    io.AddMousePosEvent(759, 216); frame(); io.AddMouseButtonEvent(0, true); frame(); io.AddMouseButtonEvent(0, false); frame();
    Check(graphics_section == 3 && !save_calls,"mouse opens Cinematics inside the Graphics page");
    io.AddMousePosEvent(570, 266); frame(); io.AddMouseButtonEvent(0, true); frame(); io.AddMouseButtonEvent(0, false); frame();
    Check(draft.view.movie_fill && !GetViewPreferences().movie_fill && !save_calls,
          "mouse stages movie fill without changing the live renderer");

    io.DisplaySize={1280,720};
    Reset(); draft.aspect = app::AspectMode::Widescreen; draft.cap = 240; draft.show_fps = true;
    draft.audio_output = audio::kOutputSurround71; Apply();
    Check(app::Get().aspect_mode == app::AspectMode::Widescreen && app::Get().fps_cap == 240 && gShowFps &&
          audio::test_output == audio::kOutputSurround71 && save_calls == 1,
          "display and surround options apply and save together");
    Reset(); draft.aspect = app::AspectMode::Standard; draft.show_fps = true;
    draft.audio_output = audio::kOutputSurround71; save_ok = false; Apply();
    KeepPreview();
    Check(app::Get().aspect_mode == app::AspectMode::Widescreen && !gShowFps && audio::test_output == audio::kOutputAuto,
          "failed save restores aspect, counter and active audio mode");
    Reset(); draft.aspect = app::AspectMode::Superwide; Apply();
    Check(preview && !save_calls && app::Get().aspect_mode == app::AspectMode::Superwide,
          "ultrawide aspect changes require timed confirmation");
    RevertPreview();
    Check(app::Get().aspect_mode == app::AspectMode::Widescreen && !save_calls,
          "aspect preview rollback restores original picture without saving");
    draft.aspect = app::AspectMode::Ultrawide; Apply(); KeepPreview();
    Check(!preview && save_calls == 1 && app::Get().aspect_mode == app::AspectMode::Ultrawide,
          "confirmed ultrawide preference persists");
    Reset(); SelectDisplay(); draft.audio_output = audio::kOutputSurround; Apply(); RevertPreview();
    Check(audio::test_output == audio::kOutputAuto && app::Get().audio_output == audio::kOutputAuto,
          "display timeout restores audio with the rest of the draft");
    for(int slot=0;slot<2;++slot) {
        Reset();main_menu=false;page=1;opened_at=0;clock_ms=2000;
        const auto hidden=size_t(slot?InputAction::LeanRight:InputAction::LeanLeft);
        live_controls.bindings[hidden]=slot?InputBinding{'J','V'}:InputBinding{'V','J'};
        controls=live_controls;const auto original=live_controls;
        binding=int(InputAction::GunMelee);binding_slot=slot;
        frame();frame();captured_binding_key='V';frame();
        const auto& changed=controls.bindings[hidden];
        Check(binding<0&&(slot?changed.primary=='J'&&!changed.alternate:!changed.primary&&changed.alternate=='J'),
              "assigning a visible action releases only the matching hidden legacy binding");
        Check(SameControls(live_controls,original)&&!save_calls,"hidden binding cleanup stays in the settings draft");
        if(slot) {
            save_ok=false;Apply();
            Check(SameControls(live_controls,original),"failed save restores the original hidden and visible bindings");
        } else {
            Apply();Check(SameControls(live_controls,controls)&&save_calls==1,"Apply saves the reassigned key and hidden-slot cleanup together");
        }
    }
    Reset(); main_menu = false; page = 1;  opened_at = 0; clock_ms = 2000;
    controls.bindings[0].primary = 'W'; binding = 0; binding_slot = 0;
    frame(); frame();
    auto* popup = ImGui::FindWindowByName("Confirm option");
    Check(popup && popup->Active, "binding capture opens a real mouse-accessible modal");
    io.AddMousePosEvent(popup->Pos.x + 145, popup->Pos.y + popup->Size.y - 39); frame();
    captured_binding_key = VK_LBUTTON; io.AddMouseButtonEvent(0, true); frame();
    Check(binding == -1 && controls.bindings[0].primary == 'W',
          "mouse Cancel wins over captured LMB and preserves the binding");
    io.AddMouseButtonEvent(0, false); frame();
    binding = 0; frame(); frame(); popup = ImGui::FindWindowByName("Confirm option");
    io.AddMousePosEvent(popup->Pos.x + 405, popup->Pos.y + popup->Size.y - 39); frame();
    captured_binding_key = VK_LBUTTON; io.AddMouseButtonEvent(0, true); frame();
    Check(binding == -1 && controls.bindings[0].primary == 0,
          "mouse Clear empties the slot rather than binding LMB");
    io.AddMouseButtonEvent(0, false); frame();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    for (const char* button : {"Cancel binding", "Clear binding"})
        for (auto [key, imgui_key] : {std::pair{uint32_t('E'), ImGuiKey_E}, std::pair{uint32_t(VK_SPACE), ImGuiKey_Space}}) {
            binding = 0; controls.bindings[0].primary = 'W'; frame(); frame();
            popup = ImGui::FindWindowByName("Confirm option");
            ImGui::FocusWindow(popup);
            ImGui::SetNavID(popup->GetID(button), ImGuiNavLayer_Main, 0, ImRect(0, 0, 100, 40));
            io.AddMousePosEvent(640, 295); io.AddKeyEvent(imgui_key, true); captured_binding_key = key; frame();
            Check(binding == -1 && controls.bindings[0].primary == key && opened,
                  "bindable keyboard key wins over focused popup button activation");
            io.AddKeyEvent(imgui_key, false); frame();
        }
    binding = 0; controls.bindings[0].primary = 'W'; frame(); frame(); captured_binding_key = VK_ESCAPE; frame();
    Check(binding == -1 && controls.bindings[0].primary == 'W' && opened,"Escape cancels capture without leaving settings");
    binding = 0; frame(); frame(); captured_binding_key = VK_DELETE; frame();
    Check(binding == -1 && controls.bindings[0].primary == 0 && opened,"Delete clears capture without leaving settings");
    binding = 0; frame(); frame();
    io.AddMousePosEvent(640, 295); frame(); captured_binding_key = VK_RBUTTON; frame();
    Check(binding == -1 && controls.bindings[0].primary == VK_RBUTTON && opened,
          "right mouse remains bindable inside capture instead of closing the page");
    frame(); io.AddMouseButtonEvent(1, true); frame();
    Check(!opened && !settings_open, "right click returns from the PC menu outside binding capture");
    io.AddMouseButtonEvent(1, false); frame();
    int wheel_choice = 1; ImVec2 cycle_center;
    auto cycle_frame = [&] {
        ImGui::NewFrame(); ImGui::SetNextWindowPos({20, 20}); ImGui::SetNextWindowSize({800, 120});
        ImGui::Begin("mouse cycle"); Cycle("Choice", wheel_choice, {"First", "Second", "Third"}, 1);
        const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
        cycle_center = {(lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f};
        ImGui::End(); ImGui::Render();
    };
    cycle_frame(); io.AddMousePosEvent(cycle_center.x, cycle_center.y); cycle_frame();
    io.AddMouseWheelEvent(0, 1); cycle_frame();
    Check(wheel_choice == 0, "wheel up selects the previous hovered option");
    io.AddMouseWheelEvent(0, -1); cycle_frame();
    Check(wheel_choice == 1, "wheel down selects the next hovered option");
    uint32_t percent_value = 100; ImVec2 percent_center;
    auto percentage_frame = [&] {
        ImGui::NewFrame(); ImGui::SetNextWindowPos({20, 20}); ImGui::SetNextWindowSize({800, 120});
        ImGui::Begin("view percentage");
        const auto slider_start=ImGui::GetCursorScreenPos();
        percent_center={slider_start.x+325,slider_start.y+(ImGui::GetFontSize()+10)*.5f};
        Percentage("Field of view", percent_value, 50, 200, 1);
        ImGui::End(); ImGui::Render();
    };
    percentage_frame(); io.AddMousePosEvent(percent_center.x, percent_center.y); percentage_frame();
    io.AddMouseWheelEvent(0, 1); percentage_frame();
    Check(percent_value == 101,"wheel adjusts the hovered FOV slider");
    percent_value = 200; io.AddMouseWheelEvent(0, 1); percentage_frame();
    Check(percent_value == 200,"FOV wheel adjustment respects the upper bound");
    Reset(); opened = false;native_visible=false;test_prompt_device=PromptDevice::KeyboardMouse;io.DisplaySize={1280,720};
    // Reproduce the real one-frame-ahead schedule: two guest swaps can be
    // submitted before the renderer consumes the first frame's host UI.
    QueueNativePrompt(50,650,32,32,"E");QueueMainMenuHeader(.4f);
    const uint64_t prompt_a=CaptureNativePromptFrame();
    QueueNativePrompt(950,650,32,32,"F");QueueMainMenuHeader(.8f);
    const uint64_t prompt_b=CaptureNativePromptFrame();
    BeginNativePromptFrame(prompt_a);ImGui::NewFrame();DrawNativePrompts();
    auto* paired_draw=ImGui::GetBackgroundDrawList();
    bool only_a=!paired_draw->VtxBuffer.empty();
    for(const auto& v:paired_draw->VtxBuffer)only_a &= v.pos.x<200;
    Check(only_a,"two frames ahead: first present cannot steal next frame's prompts");
    DrawMainMenuHeader();unsigned header_alpha=0;
    for(const auto& v:paired_draw->VtxBuffer)if(v.pos.y<120)header_alpha=std::max(header_alpha,v.col>>24);
    Check(header_alpha==102,"header and prompts share the same first frame snapshot");ImGui::Render();
    BeginNativePromptFrame(prompt_b);ImGui::NewFrame();DrawNativePrompts();
    bool only_b=!ImGui::GetBackgroundDrawList()->VtxBuffer.empty();
    for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer)only_b &= v.pos.x>900;
    Check(only_b,"second present retains its own keycap instead of flickering empty");ImGui::Render();
    ImGui::NewFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"extra RenderUi cannot duplicate a consumed frame");ImGui::Render();
    BeginNativePromptFrame(prompt_b);ImGui::NewFrame();DrawMainMenuHeader();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"repeated present ID cannot replay old prompt/header");ImGui::Render();
    QueueNativePrompt(50,650,32,32,"E");const auto skipped_prompt=CaptureNativePromptFrame();
    BeginNativePromptFrame(skipped_prompt); // Resize/device failure skips RenderUi.
    const auto empty_prompt=CaptureNativePromptFrame();BeginNativePromptFrame(empty_prompt);
    ImGui::NewFrame();DrawMainMenuHeader();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"empty next frame clears UI from a skipped or failed present");ImGui::Render();
    QueueNativePrompt(50,650,32,32,"E");CaptureNativePromptFrame(); // Null front: never submitted.
    QueueNativePrompt(950,650,32,32,"F");BeginNativePromptFrame(CaptureNativePromptFrame());
    ImGui::NewFrame();DrawNativePrompts();only_b=!ImGui::GetBackgroundDrawList()->VtxBuffer.empty();
    for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer)only_b &= v.pos.x>900;
    Check(only_b,"unsubmitted or failed older present cannot shift or contaminate the next batch");ImGui::Render();
    QueueNativePrompt(50,650,32,32,"E");auto old_prompt=CaptureNativePromptFrame();
    uint64_t newest_prompt=0;
    for(unsigned n=0;n<12;++n){QueueNativePrompt(950,650,32,32,"F");newest_prompt=CaptureNativePromptFrame();}
    BeginNativePromptFrame(old_prompt);ImGui::NewFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"bounded overflow loses only old frame, never substitutes a later one");ImGui::Render();
    BeginNativePromptFrame(newest_prompt);ImGui::NewFrame();DrawNativePrompts();
    Check(!ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"latest matching frame survives bounded overflow");ImGui::Render();
    // Alt-Tab can arrive before Capture, between Capture and Begin, or before
    // the renderer draws the snapshot. Keep each keycap with its native frame.
    for(unsigned phase=0;phase<3;++phase) {
        QueueNativePrompt(50,650,32,32,"E");QueueMainMenuHeader(.4f);
        if(phase)old_prompt=CaptureNativePromptFrame();
        if(phase==2)BeginNativePromptFrame(old_prompt);
        intptr_t result=0;SettingsMessage(nullptr,WM_KILLFOCUS,0,0,&result);
        SettingsMessage(nullptr,WM_ACTIVATE,WA_INACTIVE,0,&result);
        if(!phase)old_prompt=CaptureNativePromptFrame();
        if(phase<2)BeginNativePromptFrame(old_prompt);
        ImGui::NewFrame();DrawNativePrompts();
        Check(!ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"Alt-Tab preserves the native frame's keyboard prompt instead of exposing Xbox glyph");
        const int prompt_vertices=ImGui::GetBackgroundDrawList()->VtxBuffer.Size;
        DrawMainMenuHeader();
        Check(ImGui::GetBackgroundDrawList()->VtxBuffer.Size>prompt_vertices,"Alt-Tab keeps the title header paired with its native frame");ImGui::Render();
        BeginNativePromptFrame(CaptureNativePromptFrame());ImGui::NewFrame();DrawMainMenuHeader();DrawNativePrompts();
        Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"focus loss does not replay a consumed prompt on a later empty frame");ImGui::Render();
    }
    QueueNativePrompt(50,650,32,32,"E");QueueMainMenuHeader(1);old_prompt=CaptureNativePromptFrame();
    intptr_t close_result=0;SettingsMessage(nullptr,WM_DESTROY,0,0,&close_result);
    BeginNativePromptFrame(old_prompt);ImGui::NewFrame();DrawMainMenuHeader();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"window destruction invalidates pending snapshots without reusing IDs");ImGui::Render();
    Reset();binding=0;captured_binding_key='F';
    SettingsMessage(nullptr,WM_KILLFOCUS,0,0,&close_result);
    Check(binding==-1&&!captured_binding_key,"focus loss still cancels control rebinding and its captured key");
    Reset();opened=false;
    QueueNativePrompt(std::nanf(""), 0, 32, 32, "F1");
    QueueNativePrompt(0, 0, 0, 32, "F1");
    QueueNativePrompt(0, 0, 32, 32, "", 1);
    Check(pending_prompts.empty(), "invalid guest prompt bounds and empty keys are rejected");
    QueueNativePrompt(300, 650, 32, 32, "Enter");
    QueueNativePrompt(300, 650, 32, 32, "Enter");
    Check(pending_prompts.size() == 1, "native path aliases do not duplicate keycaps");
    ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
    Check(pending_prompts.empty() && ImGui::GetBackgroundDrawList()->VtxBuffer.Size > 0,
          "native keycaps render and consume the frame queue");
    ImGui::Render(); ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(), "keycaps cannot linger after native prompt disappears");
    ImGui::Render();
    QueueNativePrompt(300, 650, 32, 32, "Enter"); test_prompt_device = PromptDevice::Controller;
    ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
    Check(pending_prompts.empty() && ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),
          "controller switch consumes and suppresses queued keyboard prompts");
    ImGui::Render(); test_prompt_device = PromptDevice::KeyboardMouse;
    QueueNativePrompt(300, 650, 32, 32, "Enter"); opened = true;
    ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
    Check(pending_prompts.empty() && ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),
          "custom settings consume native keycaps without overlay bleed");
    ImGui::Render();
    pc_suspended=true;QueueNativePrompt(300,650,32,32,"Enter");
    ImGui::NewFrame();PresentNativePromptFrame();DrawNativePrompts();
    Check(pending_prompts.empty() && !ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),
          "suspended unified Options still renders the active native dialog's keyboard prompt");
    ImGui::Render();pc_suspended=false;QueueNativePrompt(300,650,32,32,"Enter");
    ImGui::NewFrame();PresentNativePromptFrame();DrawNativePrompts();
    Check(pending_prompts.empty() && ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),
          "resumed unified Options suppresses underlying native keycaps again");
    ImGui::Render(); opened = false;
    for (unsigned i = 0; i < 150; ++i) QueueNativePrompt(float(i), 0, 32, 32, "F1");
    Check(pending_prompts.size() == 128, "unconsumed prompt requests have a fixed bound");
    pending_prompts.clear(); io.DisplaySize = {3440, 1440};
    QueueNativePrompt(0, 0, 100, 32, "F1"); ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
    bool in_picture = true;
    float min_x = 10000, max_x = -10000;
    for (const auto& vertex : ImGui::GetBackgroundDrawList()->VtxBuffer)
        { min_x = std::min(min_x, vertex.pos.x); max_x = std::max(max_x, vertex.pos.x); }
    in_picture = min_x >= 438.f && max_x <= 642.f;
    if (!in_picture) std::fprintf(stderr, "pillarbox vertex bounds %.3f..%.3f\n", min_x, max_x);
    Check(in_picture, "keycaps follow the pillarboxed game picture on wider displays");
    ImGui::Render();
    for (const auto shape : view_shapes) {
        io.DisplaySize={shape.width,shape.height};
        QueueNativePrompt(624,344,32,32,"F"); ImGui::NewFrame(); PresentNativePromptFrame();DrawNativePrompts();
        auto* list=ImGui::GetBackgroundDrawList();
        ImVec2 lo{10000,10000},hi{-10000,-10000};
        for (const auto& vertex : list->VtxBuffer) {
            lo.x=std::min(lo.x,vertex.pos.x); lo.y=std::min(lo.y,vertex.pos.y);
            hi.x=std::max(hi.x,vertex.pos.x); hi.y=std::max(hi.y,vertex.pos.y);
        }
        Check(!list->VtxBuffer.empty() && std::abs((lo.x+hi.x)/2-shape.width/2)<.1f &&
              std::abs((lo.y+hi.y)/2-shape.height/2)<.1f,
              "actual native-prompt vertices stay centered with the reticle at every client aspect");
        Check(std::abs((hi.x-lo.x)-(hi.y-lo.y))<.1f &&
              std::abs((hi.x-lo.x)-32*shape.scale)<2.1f,
              "square native-prompt artwork scales uniformly without aspect squeezing");
        bool clip_ok=true,has_draw=false;
        for (const auto& command : list->CmdBuffer) if(command.ElemCount) {
            has_draw=true;
            clip_ok &= std::abs(command.ClipRect.x-shape.x)<.01f && std::abs(command.ClipRect.y-shape.y)<.01f &&
                std::abs(command.ClipRect.z-(shape.x+1280*shape.scale))<.01f &&
                std::abs(command.ClipRect.w-(shape.y+720*shape.scale))<.01f;
        }
        Check(has_draw && clip_ok,"actual prompt draw commands clip to the exact centered game picture");
        ImGui::Render();
    }
    for(const auto shape:view_shapes) {
        io.DisplaySize={shape.width,shape.height};ImGui::NewFrame();
        QueueNativePrompt(440,650,400,32,"Press Any Key to continue",.5f,NativePromptKind::TitleText);
        PresentNativePromptFrame();DrawNativePrompts();
        const auto* list=ImGui::GetBackgroundDrawList();bool fitted=!list->VtxBuffer.empty(),plain=true,faded=true;
        for(const auto& v:list->VtxBuffer) {
            fitted &= v.pos.x>=shape.x+440*shape.scale&&v.pos.x<=shape.x+840*shape.scale+1;
            const auto rgb=v.col&0xFFFFFF;plain &= rgb==0||rgb==(IM_COL32(224,231,232,0)&0xFFFFFF);
            faded &= (v.col>>24)<=127;
        }
        Check(fitted&&plain&&faded,"Any Key caption fits native title bounds and fade without keycap or panel artwork");
        ImGui::Render();
    }
    // Exercise generated controller pixels through the same atlas and frame queue.
    Check(ControllerPromptToken(input::PadFamily::Xbox,ControllerPromptButton::A)==nullptr&&
          ControllerPromptToken(input::PadFamily::Nintendo,ControllerPromptButton(99))==nullptr,
          "Xbox art remains native and invalid physical button cannot select an atlas cell");
    Check(std::string(ControllerPromptToken(input::PadFamily::PlayStation,ControllerPromptButton::A))=="PS_Cross"&&
          std::string(ControllerPromptToken(input::PadFamily::PlayStation,ControllerPromptButton::Back))=="PS_Back"&&
          std::string(ControllerPromptToken(input::PadFamily::Nintendo,ControllerPromptButton::A))=="Switch_B"&&
          std::string(ControllerPromptToken(input::PadFamily::Nintendo,ControllerPromptButton::X))=="Switch_Y",
          "controller tokens use physical SDL positions and Share/Create back instead of the unbound touchpad");
    Check(std::string(ControllerSelectName(input::PadFamily::PlayStation))=="Cross"&&
          std::string(ControllerBackName(input::PadFamily::PlayStation))=="Circle"&&
          std::string(ControllerSelectName(input::PadFamily::Nintendo))=="B"&&
          std::string(ControllerBackName(input::PadFamily::Nintendo))=="A",
          "PC menu navigation and binding help use the detected controller's labels");
    for (const char* invalid : {"PS_Touchpad","PS_Unknown","Switch_Cross","","LMB"})
        QueueNativePrompt(400,300,70,35,invalid,1,NativePromptKind::ControllerButton);
    Check(pending_prompts.empty(),"unknown controller tokens cannot reach the rendering queue");
    auto* controller_rect=io.Fonts->GetCustomRectByIndex(controller_prompt_rect);
    Check(controller_rect->IsPacked()&&io.Fonts->TexPixelsRGBA32,
          "controller atlas remains packed and retains its uploaded color pixels");
    uint64_t sprite_hash=1469598103934665603ull;
    for(const auto family:{input::PadFamily::PlayStation,input::PadFamily::Nintendo})
        for(unsigned button=0;button<=unsigned(ControllerPromptButton::BothTriggers);++button) {
            const char* token=ControllerPromptToken(family,ControllerPromptButton(button));
            const auto sprite=ControllerPromptPixels(token);
            Check(IsControllerPromptToken(token)&&sprite.rgba&&sprite.width<=126&&sprite.height<=60,
                  "every supported controller action resolves to an actual generated bitmap");
            bool alpha_zero=false,alpha_visible=false,copied=true;const auto offset=ControllerSpriteOffset(sprite.index);
            for(unsigned y=0;y<sprite.height;++y)for(unsigned x=0;x<sprite.width;++x) {
                const auto* pixel=sprite.rgba+(y*sprite.width+x)*4;
                alpha_zero|=pixel[3]==0;alpha_visible|=pixel[3]>200;
                const auto* installed=reinterpret_cast<const uint8_t*>(io.Fonts->TexPixelsRGBA32)+
                    ((controller_rect->Y+unsigned(offset.y)+y)*io.Fonts->TexWidth+controller_rect->X+unsigned(offset.x)+x)*4;
                copied &= std::memcmp(pixel,installed,4)==0;
                for(unsigned c=0;c<4;++c){sprite_hash^=pixel[c];sprite_hash*=1099511628211ull;}
            }
            Check(alpha_zero&&alpha_visible&&copied,"generated color/alpha pixels survive decoding and font-atlas installation exactly");
            for(const auto shape:view_shapes) {
                io.DisplaySize={shape.width,shape.height};test_prompt_device=PromptDevice::Controller;physical_settings_pad.family=family;
                ImGui::NewFrame();QueueNativePrompt(400,300,70,35,token,.5f,NativePromptKind::ControllerButton);
                PresentNativePromptFrame();DrawNativePrompts();const auto* list=ImGui::GetBackgroundDrawList();
                bool bounded=list->VtxBuffer.Size==4&&list->IdxBuffer.Size==6,faded=true,texture=true;
                for(const auto& v:list->VtxBuffer) {
                    bounded &= v.pos.x>=shape.x+400*shape.scale-.01f&&v.pos.x<=shape.x+470*shape.scale+.01f&&
                               v.pos.y>=shape.y+300*shape.scale-.01f&&v.pos.y<=shape.y+335*shape.scale+.01f;
                    faded &= (v.col>>24)==127;
                    texture &= v.uv.x>=0&&v.uv.x<=1&&v.uv.y>=0&&v.uv.y<=1;
                }
                if(list->VtxBuffer.Size==4) {
                    const auto a=list->VtxBuffer[0].pos,b=list->VtxBuffer[2].pos;
                    bounded &= std::abs((b.x-a.x)/(b.y-a.y)-float(sprite.width)/sprite.height)<.001f;
                }
                Check(bounded&&faded&&texture,"controller glyph is a bounded aspect-preserving textured quad with native fade at every viewport");
                ImGui::Render();
            }
        }
    Check(sprite_hash==0xc00273694bc75b8cull,"runtime RLE decoding matches the controller sheets and generated DualSense symbols");
    for(const auto& diagram:tutorial::diagrams)for(bool ps:{false,true})for(const auto shape:view_shapes) {
        io.DisplaySize={shape.width,shape.height};
        test_prompt_device=PromptDevice::Controller;
        physical_settings_pad.family=ps?input::PadFamily::PlayStation:input::PadFamily::Nintendo;
        ImGui::NewFrame();
        QueueNativePrompt(240,320,800,400,ps?diagram.playstation:diagram.nintendo,.5f,NativePromptKind::ControllerButton);
        PresentNativePromptFrame();DrawNativePrompts();
        const auto* list=ImGui::GetBackgroundDrawList();
        int glyphs=0;
        for(const auto& v:list->VtxBuffer) {
            Check(v.pos.x>=shape.x+240*shape.scale&&v.pos.x<=shape.x+1040*shape.scale&&
                  v.pos.y>=shape.y+320*shape.scale&&v.pos.y<=shape.y+720*shape.scale&&
                  (v.col>>24)<=127,"controller diagram stays in the tutorial and respects its fade");
            if(v.uv.x>=float(controller_rect->X)/io.Fonts->TexWidth&&
               v.uv.x<float(controller_rect->X+controller_rect->Width)/io.Fonts->TexWidth&&
               v.uv.y>=float(controller_rect->Y)/io.Fonts->TexHeight&&
               v.uv.y<float(controller_rect->Y+controller_rect->Height)/io.Fonts->TexHeight)++glyphs;
        }
        Check(glyphs>=16&&list->VtxBuffer.Size>glyphs,"each diagram combines all four face glyphs with a vector controller");
        ImGui::Render();
    }
    io.DisplaySize={1280,720};test_prompt_device=PromptDevice::KeyboardMouse;
    ImGui::NewFrame();QueueNativePrompt(400,300,70,35,"PS_Cross",1,NativePromptKind::ControllerButton);
    QueueNativePrompt(240,320,800,400,"PS_PadResponse",1,NativePromptKind::ControllerButton);PresentNativePromptFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"keyboard switch consumes stale controller glyphs");ImGui::Render();
    test_prompt_device=PromptDevice::Controller;physical_settings_pad.family=input::PadFamily::Nintendo;
    ImGui::NewFrame();QueueNativePrompt(400,300,70,35,"PS_Cross",1,NativePromptKind::ControllerButton);
    QueueNativePrompt(240,320,800,400,"PS_PadWalk",1,NativePromptKind::ControllerButton);PresentNativePromptFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"controller-family switch consumes stale previous-family glyphs");ImGui::Render();
    test_prompt_device=PromptDevice::Controller;opened=true;
    ImGui::NewFrame();QueueNativePrompt(400,300,70,35,"Switch_B",1,NativePromptKind::ControllerButton);PresentNativePromptFrame();DrawNativePrompts();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"native controller glyphs do not bleed through custom settings");ImGui::Render();opened=false;
    ImGui::NewFrame();QueueNativePrompt(440,650,400,32,"Continue",1,NativePromptKind::TitleText);PresentNativePromptFrame();DrawNativePrompts();
    Check(!ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"device-neutral title text remains available with a controller");ImGui::Render();
    test_prompt_device=PromptDevice::KeyboardMouse;
    // Render the production antenna symbol through the same queue and ImDrawList.
    QueueNativePrompt(608,328,64,64,"",1,NativePromptKind(99));
    Check(pending_prompts.empty(),"unknown native prompt kinds are rejected");
    QueueNativePrompt(608,328,64,64,"Mouse",1,NativePromptKind::Keycap);
    QueueNativePrompt(608,328,64,64,"Mouse",1,NativePromptKind::MouseMove);
    QueueNativePrompt(608,328,64,64,"Mouse",1,NativePromptKind::MouseMove);
    Check(pending_prompts.size()==2,"typed mouse symbols deduplicate without aliasing text keycaps");pending_prompts.clear();
    auto mouse_frame=[&](double time,float alpha,float delta=1.f/60) {
        io.DeltaTime=delta;ImGui::NewFrame();GImGui->Time=time;
        QueueNativePrompt(608,328,64,64,"",alpha,NativePromptKind::MouseMove);PresentNativePromptFrame();DrawNativePrompts();
        auto* list=ImGui::GetBackgroundDrawList();
        std::vector<ImDrawVert> vertices(list->VtxBuffer.begin(),list->VtxBuffer.end());
        Check(pending_prompts.empty(),"animated mouse consumes the native frame request");
        return vertices;
    };
    auto same_mesh=[](const auto& a,const auto& b) {
        if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();++i)if(std::abs(a[i].pos.x-b[i].pos.x)>.001f||
            std::abs(a[i].pos.y-b[i].pos.y)>.001f||a[i].col!=b[i].col||
            a[i].uv.x!=b[i].uv.x||a[i].uv.y!=b[i].uv.y)return false;
        return true;
    };
    io.DisplaySize={1280,720};
    // The native controller and ring remain untouched; only the inner key is host-drawn.
    auto response_frame=[&](const std::string& key,float alpha) {
        ImGui::NewFrame();QueueNativePrompt(861,454,72,72,key,alpha,NativePromptKind::ResponseKeycap);
        PresentNativePromptFrame();DrawNativePrompts();auto* list=ImGui::GetBackgroundDrawList();
        return std::vector<ImDrawVert>(list->VtxBuffer.begin(),list->VtxBuffer.end());
    };
    for(const auto shape:view_shapes)for(const char* key:{"E","Tab","Space","F1","Mouse4","Right Shift","Backspace","Unbound"}) {
        io.DisplaySize={shape.width,shape.height};auto vertices=response_frame(key,.25f);
        bool fitted=!vertices.empty(),faded=true;
        for(const auto& v:vertices){const float x=(v.pos.x-shape.x)/shape.scale-897,y=(v.pos.y-shape.y)/shape.scale-490;
            fitted &= x*x+y*y<55*55;faded &= (v.col>>24)<=63;}
        Check(fitted&&faded,"every rebound key fits wholly inside the native masked button disk and shares its fade");ImGui::Render();
        ImGui::NewFrame();QueueNativePrompt(406,300,52,28,key,1,NativePromptKind::InlineKeycap);PresentNativePromptFrame();DrawNativePrompts();
        bool inline_fit=!ImGui::GetBackgroundDrawList()->VtxBuffer.empty();
        for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer)
            inline_fit &= v.pos.x>=shape.x+406*shape.scale-1.1f&&v.pos.x<=shape.x+458*shape.scale+1.1f&&
                v.pos.x>shape.x+400*shape.scale&&v.pos.x<shape.x+464*shape.scale;
        Check(inline_fit,"short, long and unbound objective caps retain visible space on both sides without clipping text");
        if(std::strlen(key)==1) {
            float left=1.e9f,right=-1.e9f,top=1.e9f,bottom=-1.e9f;
            for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer){left=std::min(left,v.pos.x);right=std::max(right,v.pos.x);top=std::min(top,v.pos.y);bottom=std::max(bottom,v.pos.y);}
            Check(std::abs((right-left)-(bottom-top))<.1f,"single-letter inline keycap is square at every aspect ratio");
        }
        ImGui::Render();
    }
    for(const auto shape:view_shapes) {
        io.DisplaySize={shape.width,shape.height};ImGui::NewFrame();
        QueueNativePrompt(403,305,18,18,"E",1,NativePromptKind::InlineKeycap);PresentNativePromptFrame();DrawNativePrompts();
        bool fitted=!ImGui::GetBackgroundDrawList()->VtxBuffer.empty();
        for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer)
            fitted &= v.pos.x>shape.x+400*shape.scale&&v.pos.x<shape.x+424*shape.scale;
        Check(fitted,"minimum readable square inline cap stays inside the narrow native slot with space on both sides");
        ImGui::Render();
    }
    io.DisplaySize={1280,720};response_frame("E",1);
    auto* response_preview=std::fopen("evidence/tutorial-response-preview.json","wb");Check(response_preview!=nullptr,"open production tutorial key preview");
    auto* response_list=ImGui::GetBackgroundDrawList();std::fputs("{\"bounds\":[296,374,672,289],\"vertices\":[",response_preview);
    for(int i=0;i<response_list->VtxBuffer.Size;++i){const auto& v=response_list->VtxBuffer[i];std::fprintf(response_preview,"%s[%.4f,%.4f,%.7f,%.7f,%u]",i?",":"",v.pos.x,v.pos.y,v.uv.x,v.uv.y,v.col);}
    std::fputs("],\"indices\":[",response_preview);for(int i=0;i<response_list->IdxBuffer.Size;++i)std::fprintf(response_preview,"%s%u",i?",":"",unsigned(response_list->IdxBuffer[i]));
    std::fputs("]}\n",response_preview);Check(std::fclose(response_preview)==0,"write actual keycap geometry");
    unsigned char* atlas;int atlas_width,atlas_height;io.Fonts->GetTexDataAsAlpha8(&atlas,&atlas_width,&atlas_height);
    auto* atlas_file=std::fopen("evidence/tutorial-response-font.pgm","wb");Check(atlas_file!=nullptr,"open font coverage preview");std::fprintf(atlas_file,"P5\n%d %d\n255\n",atlas_width,atlas_height);
    std::fwrite(atlas,1,size_t(atlas_width)*atlas_height,atlas_file);Check(std::fclose(atlas_file)==0,"write exact font coverage");ImGui::Render();
    ImGui::NewFrame();PresentNativePromptFrame();DrawNativePrompts();Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"response key cannot outlive native frame request");ImGui::Render();
    test_prompt_device=PromptDevice::Controller;response_frame("E",1);Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"controller has only original tutorial art");ImGui::Render();test_prompt_device=PromptDevice::KeyboardMouse;
    float rear_button_y=0;
    for(const char* key:{"LMB","RMB","MMB","Mouse4","Mouse5","Q"}) {
        io.DisplaySize={1280,720};
        std::vector<ImDrawVert> released;
        for(int press:{0,1,0}) {
            ImGui::NewFrame();
            QueueNativePrompt(400,300,52,70,key,.5f,std::string(key)=="Q"?NativePromptKind::InlineKeycap:NativePromptKind::MouseButton,press);
            PresentNativePromptFrame();DrawNativePrompts();auto* list=ImGui::GetBackgroundDrawList();
            std::vector<ImDrawVert> vertices(list->VtxBuffer.begin(),list->VtxBuffer.end());
            Check(!vertices.empty(),"authored click phase renders each rebound mouse/key");
            if(released.empty())released=vertices;
            else Check(same_mesh(released,vertices)==(press==0),"press changes visible geometry/color and release restores it exactly");
            for(const auto& v:vertices)Check((v.col>>24)<=127,"click animation preserves native fade");
            ImGui::Render();
        }
    }
    for(const auto shape:view_shapes)for(const char* key:{"LMB","RMB","MMB","Mouse4","Mouse5"}) {
        io.DisplaySize={shape.width,shape.height};ImGui::NewFrame();
        QueueNativePrompt(400,300,64,28,key,.5f,NativePromptKind::MouseButton);PresentNativePromptFrame();DrawNativePrompts();
        const auto white=ImGui::GetDrawListSharedData()->TexUvWhitePixel;
        bool bounded=true,faded=true,shapes=true;float highlight_x=0,highlight_y=0;unsigned highlights=0;
        for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer) {
            bounded &= v.pos.x>=shape.x+400*shape.scale-1.1f&&v.pos.x<=shape.x+464*shape.scale+1.1f&&
                       v.pos.y>=shape.y+300*shape.scale-1.1f&&v.pos.y<=shape.y+328*shape.scale+1.1f;
            faded &= (v.col>>24)<=127;shapes &= v.uv.x==white.x&&v.uv.y==white.y;
            if((v.col&0xFFFFFF)==(IM_COL32(188,43,29,0)&0xFFFFFF)&&(v.col>>24)>0){highlight_x+=(v.pos.x-shape.x)/shape.scale;highlight_y+=(v.pos.y-shape.y)/shape.scale;++highlights;}
        }
        for(const auto& cmd:ImGui::GetBackgroundDrawList()->CmdBuffer)if(cmd.ElemCount)
            bounded &= std::abs(cmd.ClipRect.y-(shape.y+300*shape.scale))<.01f&&std::abs(cmd.ClipRect.w-(shape.y+328*shape.scale))<.01f;
        Check(bounded&&faded&&shapes&&highlights,"inline mouse button is vector geometry within native text gap, with pressed highlight and fade");
        highlight_x/=highlights;
        Check(std::string(key)=="LMB"?highlight_x<432:std::string(key)=="RMB"?highlight_x>432:std::string(key)=="MMB"?std::abs(highlight_x-432)<1:true,
            "left, right and middle binding highlight the corresponding mouse region");
        if(std::string(key)=="Mouse4")rear_button_y=highlight_y/highlights;
        if(std::string(key)=="Mouse5")Check(highlight_x<432&&rear_button_y>highlight_y/highlights+3,
            "Mouse4 highlights the rear thumb button and Mouse5 the front thumb button at every viewport scale");
        ImGui::Render();
    }
    io.DisplaySize={1280,720};ImGui::NewFrame();QueueNativePrompt(608,328,35,35,"RMB",1,NativePromptKind::Keycap);
    PresentNativePromptFrame();DrawNativePrompts();bool ordinary_highlight=false;
    for(const auto& v:ImGui::GetBackgroundDrawList()->VtxBuffer)ordinary_highlight|=(v.col&0xFFFFFF)==(IM_COL32(188,43,29,0)&0xFFFFFF);
    Check(ordinary_highlight,"existing RMB keycap requests share mouse-button artwork instead of text");ImGui::Render();
    io.DisplaySize={2560,1440};ImGui::NewFrame();
    unsigned preview_slot=0;
    for(const char* key:{"LMB","RMB","MMB","Mouse4","Mouse5"})
        QueueNativePrompt(30+preview_slot++*80,30,28,35,key,1,NativePromptKind::MouseButton);
    QueueNativePrompt(30,100,80,28,"MMB",1,NativePromptKind::MouseButton);
    PresentNativePromptFrame();DrawNativePrompts();
    auto* button_preview=std::fopen("evidence/mouse-button-preview.json","wb");Check(button_preview!=nullptr,"open natural 2x mouse button preview");
    auto* button_list=ImGui::GetBackgroundDrawList();std::fputs("{\"vertices\":[",button_preview);
    for(int i=0;i<button_list->VtxBuffer.Size;++i){const auto& v=button_list->VtxBuffer[i];std::fprintf(button_preview,"%s[%.4f,%.4f,%u]",i?",":"",v.pos.x,v.pos.y,v.col);}
    std::fputs("],\"indices\":[",button_preview);for(int i=0;i<button_list->IdxBuffer.Size;++i)std::fprintf(button_preview,"%s%u",i?",":"",unsigned(button_list->IdxBuffer[i]));
    std::fputs("]}\n",button_preview);Check(std::fclose(button_preview)==0,"write production mouse vertices at 2x display scale");ImGui::Render();io.DisplaySize={1280,720};
    auto mouse_start=mouse_frame(0,1);ImGui::Render();
    auto mouse_move=mouse_frame(.3,1);ImGui::Render();
    Check(!mouse_start.empty()&&mouse_start.size()==mouse_move.size(),"mouse silhouette renders without any text label");
    Check(std::abs(mouse_start[0].pos.x-mouse_move[0].pos.x)>2&&
          std::abs(mouse_start[0].pos.y-mouse_move[0].pos.y)>2,"mouse visibly demonstrates horizontal and vertical movement");
    auto mouse_period=mouse_frame(2.4,1);ImGui::Render();
    Check(same_mesh(mouse_start,mouse_period),"mouse demonstration loops without accumulating displacement");
    auto mouse_30=mouse_frame(.3,1,1.f/30);ImGui::Render();
    auto mouse_240=mouse_frame(.3,1,1.f/240);ImGui::Render();
    Check(same_mesh(mouse_move,mouse_30)&&same_mesh(mouse_move,mouse_240),"animation position depends on elapsed time, not frame rate");
    auto mouse_faded=mouse_frame(.3,.5f);
    bool faded=true,only_shapes=true;unsigned max_alpha=0;
    const auto white=ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    for(const auto& vertex:mouse_faded){const unsigned a=vertex.col>>24;max_alpha=std::max(max_alpha,a);faded &= a<=127;
        only_shapes &= vertex.uv.x==white.x&&vertex.uv.y==white.y;}
    Check(faded&&max_alpha==127,"all mouse geometry follows native alpha, including contour, shading and wheel");
    Check(only_shapes,"mouse symbol contains no font-atlas text or opaque keycap background");ImGui::Render();
    for(const auto shape:view_shapes)for(double time:{0.,.3,.6,1.2,1.8,2.1}) {
        io.DisplaySize={shape.width,shape.height};auto vertices=mouse_frame(time,1);
        const ImVec2 lo{shape.x+608*shape.scale,shape.y+328*shape.scale},hi{lo.x+64*shape.scale,lo.y+64*shape.scale};
        bool bounded=!vertices.empty(),clipped=true;unsigned commands=0;
        for(const auto& v:vertices)bounded &= std::isfinite(v.pos.x)&&std::isfinite(v.pos.y)&&
            v.pos.x>=lo.x&&v.pos.x<=hi.x&&v.pos.y>=lo.y&&v.pos.y<=hi.y;
        for(const auto& command:ImGui::GetBackgroundDrawList()->CmdBuffer)if(command.ElemCount){++commands;
            clipped &= std::abs(command.ClipRect.x-lo.x)<.01f&&std::abs(command.ClipRect.y-lo.y)<.01f&&
                std::abs(command.ClipRect.z-hi.x)<.01f&&std::abs(command.ClipRect.w-hi.y)<.01f;}
        Check(bounded&&clipped&&commands,"moving mouse stays inside native glyph bounds at every supported client aspect");ImGui::Render();
    }
    io.DisplaySize={1280,720};
    auto* mouse_preview=std::fopen("evidence/antenna-mouse-preview.json","wb");
    Check(mouse_preview!=nullptr,"open production mouse geometry preview");
    std::fputs("{\"bounds\":[608,328,64,64],\"frames\":[",mouse_preview);
    for(int frame=0;frame<4;++frame) {
        const double time=frame*.3;mouse_frame(time,1);auto* list=ImGui::GetBackgroundDrawList();
        std::fprintf(mouse_preview,"%s{\"time\":%.3f,\"vertices\":[",frame?",":"",time);
        for(int i=0;i<list->VtxBuffer.Size;++i){const auto& v=list->VtxBuffer[i];
            std::fprintf(mouse_preview,"%s[%.4f,%.4f,%u]",i?",":"",v.pos.x,v.pos.y,v.col);}
        std::fputs("],\"indices\":[",mouse_preview);
        for(int i=0;i<list->IdxBuffer.Size;++i)std::fprintf(mouse_preview,"%s%u",i?",":"",unsigned(list->IdxBuffer[i]));
        std::fputs("]}",mouse_preview);ImGui::Render();
    }
    std::fputs("]}\n",mouse_preview);Check(std::fclose(mouse_preview)==0,"write production mouse geometry preview");
    ImGui::NewFrame();PresentNativePromptFrame();DrawNativePrompts();Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"mouse icon cannot persist without a fresh native request");ImGui::Render();
    test_prompt_device=PromptDevice::Controller;mouse_frame(0,1);Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"controller mode consumes but does not draw mouse symbol");ImGui::Render();
    test_prompt_device=PromptDevice::KeyboardMouse;opened=true;mouse_frame(0,1);Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"active settings consume mouse symbol without overlay bleed");ImGui::Render();opened=false;
    mouse_frame(0,0);Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),"fully faded antenna publishes no mouse geometry");ImGui::Render();
    io.DeltaTime=1.f/60;
    io.DisplaySize={3440,1440};
    native_visible = opened = false; pending_header_alpha = 0;
    QueueMainMenuHeader(std::nanf("")); QueueMainMenuHeader(-1);
    Check(pending_header_alpha == 0, "invalid native header opacity rejected");
    QueueMainMenuHeader(.5f); QueueMainMenuHeader(.3f);
    Check(pending_header_alpha == .5f, "main header aliases accumulate without duplicate rendering");
    test_prompt_device = PromptDevice::Controller;
    ImGui::NewFrame(); PresentNativePromptFrame();DrawMainMenuHeader();
    Check(pending_header_alpha == 0 && ImGui::GetBackgroundDrawList()->VtxBuffer.Size > 0,
          "main branding renders for controller and consumes its frame request");
    float max_header_y = 0, min_header_x = 10000, max_header_x = 0;
    for (const auto& vertex : ImGui::GetBackgroundDrawList()->VtxBuffer) {
        min_header_x = std::min(min_header_x, vertex.pos.x); max_header_x = std::max(max_header_x, vertex.pos.x);
        max_header_y = std::max(max_header_y, vertex.pos.y);
    }
    Check(min_header_x >= 686 && max_header_x <= 2750 && max_header_y <= 175,
          "branding fits picture safe area above first native menu row at ultrawide output");
    ImGui::Render(); ImGui::NewFrame(); PresentNativePromptFrame();DrawMainMenuHeader();
    Check(ImGui::GetBackgroundDrawList()->VtxBuffer.empty(), "main header disappears without a fresh native request");
    ImGui::Render();
    for (bool original_options : {false, true}) {
        opened = !original_options; native_visible = original_options; QueueMainMenuHeader(1);
        ImGui::NewFrame(); PresentNativePromptFrame();DrawMainMenuHeader();
        Check(pending_header_alpha == 0 && ImGui::GetBackgroundDrawList()->VtxBuffer.empty(),
              "both host and original Options consume branding without header bleed");
        ImGui::Render();
    }
    app::test_presentation_aspect = 32.f / 9.f;
    io.DisplaySize = {1920, 1080};
    const auto safe_wide = app::GuestViewport(1920, 1080);
    Check(safe_wide.x == 480 && safe_wide.y == 270 && safe_wide.width == 960 && safe_wide.height == 540,
          "32:9 on a 16:9 window fits the presentation before locating the central HUD");
    Check(app::FitAspect(0, 1080, 2).width == 0 && app::FitAspect(1920, 1080, std::nanf("")).height == 0,
          "invalid viewport geometry is rejected");
    Reset(); frame();
    const auto* wide_body = body_window();
    Check(wide_body && std::abs(wide_body->Pos.x - 607.5f) <= 1 && std::abs(wide_body->Pos.y - 420.f) <= 1 &&
          std::abs(wide_body->Size.x - 495.f) <= 1 && std::abs(wide_body->Size.y - 285.f) <= 1,
          "host settings align with the compressed native menu at 32:9 on a 16:9 window");
    ClearNativePromptFrames();
    app::test_presentation_aspect = 0;
    ImGui::DestroyContext();
    std::printf("PASS: %u production menu checks; real ImGui; no desktop or game mutation\n", checks);
}
