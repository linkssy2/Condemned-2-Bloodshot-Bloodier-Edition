#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "app/host_window.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "input.h"
#include "settings_menu.h"
#include "graphics_settings.h"
#include "view_settings.h"
#include "native_options.h"
#include "save_history.h"
#include "native_option_shapes.h"
#include "native_prompts.h"
#include "controller_prompt_art.h"
#include "draw_tutorial_diagram.h"
#include "audio/xaudio2.h"
#include "gpu/hdr.h"
#include "gpu/renderer.h"
#include "performance_diagnostics.h"
#include "ui_text_imgui.h"

namespace condemned2 {
namespace {
constexpr uintptr_t kPreviewTimer = 0xC202;
constexpr uint64_t kPreviewMs = 15000;
constexpr uint64_t kOpeningDelayMs = 150;
struct Graphics {
    app::DisplayMode mode;
    uint32_t width, height, scale, cap, aniso, msaa;
    bool vsync, motion_blur, film_grain, ragdoll_changes, show_fps;
    bool hdr;
    uint32_t hdr_peak_nits, hdr_paper_white_nits;
    int ambient_occlusion;
    app::AspectMode aspect;
    uint32_t audio_output, language;
    ViewPreferences view;
    app::Renderer renderer = app::Renderer::D3D12;
    bool flashlight_shadows = false;
    bool pause_on_focus_loss = true;
    bool operator==(const Graphics&) const = default;
};
Graphics ReadGraphics() {
    const auto& s = app::Get();
    return {s.display_mode, s.width, s.height, s.render_percent, s.fps_cap, s.aniso, s.msaa,
            s.vsync, MotionBlurEnabled(), FilmGrainEnabled(), RagdollChangesEnabled(), gShowFps, s.hdr, s.hdr_peak_nits, s.hdr_paper_white_nits,
            AmbientOcclusionQuality(), s.aspect_mode, s.audio_output, s.language, GetViewPreferences(), s.renderer, FlashlightShadowsEnabled(),
            app::FocusPauseSetting().load()};
}
void WriteGraphics(const Graphics& g) {
    auto& s = app::Get();
    s.display_mode = g.mode; s.width = g.width; s.height = g.height;
    s.render_percent = g.scale; s.fps_cap = g.cap; s.aniso = g.aniso; s.msaa = g.msaa; s.vsync = g.vsync;
    s.hdr = g.hdr; s.hdr_peak_nits = g.hdr_peak_nits; s.hdr_paper_white_nits = g.hdr_paper_white_nits;
    SetMotionBlurEnabled(g.motion_blur);
    SetFilmGrainEnabled(g.film_grain);
    SetRagdollChangesEnabled(g.ragdoll_changes);
    SetFlashlightShadowsEnabled(g.flashlight_shadows);
    SetAmbientOcclusionQuality(g.ambient_occlusion);
    gShowFps = g.show_fps; s.aspect_mode = g.aspect; s.audio_output = g.audio_output; s.language = g.language;
    audio::SetOutputMode(g.audio_output);
    SetViewPreferences(g.view);
    app::FocusPauseSetting().store(g.pause_on_focus_loss);
    if (s.renderer != g.renderer) { s.renderer = g.renderer; gpu::RequestRenderer(g.renderer); }
}
bool DisplayChanged(const Graphics& a, const Graphics& b) {
    return a.renderer != b.renderer || a.mode != b.mode || a.width != b.width || a.height != b.height || a.aspect != b.aspect ||
           a.hdr != b.hdr || (a.hdr && (a.hdr_peak_nits != b.hdr_peak_nits || a.hdr_paper_white_nits != b.hdr_paper_white_nits));
}
bool native_visible = false, opened = false, focus_first = false, preview = false;
bool main_menu = false;
uint64_t opened_at = 0;
int page = 0, graphics_section = 4, binding = -1, binding_slot = 0;
Graphics draft{}, previous{};
InputPreferences controls{}, previous_controls{};
bool opening_release = false, pc_suspended = false;
bool browse_preview = false, native_ready = false;
uint64_t save_generation = 0;
uint32_t selected_save = UINT32_MAX;
bool save_selection_initialized = false;
struct SaveLoadConfirmation { uint64_t generation; NativeSaveEntry entry; bool deleting=false; uint64_t history_revision=0; };
std::optional<SaveLoadConfirmation> save_confirmation;
uint64_t save_current_request = 0;
uint64_t save_delete_request = 0;
enum class NativePhase { Idle, Applying, Restoring, Recovery };
NativePhase native_phase = NativePhase::Idle;
NativeOptionsValues native_draft{}, previous_native{};
uint64_t native_generation = 0, native_request = 0;
bool native_bound = false, close_after_restore = false;
uint64_t preview_deadline = 0;
std::string status;
bool status_error = false;
const char* HdrUnavailable(gpu::HdrState state) {
    switch (state) {
    case gpu::HdrState::Unsupported: return "HDR is not supported on this display or platform.";
    case gpu::HdrState::DisabledInSystem: return "Enable HDR in your system display settings first.";
    case gpu::HdrState::Failed: return "HDR output failed. Switch HDR Off, apply, then try again.";
    default: return nullptr;
    }
}
bool ValidateHdrDraft() {
    if (draft.hdr_peak_nits < 200 || draft.hdr_peak_nits > 4000 ||
        draft.hdr_paper_white_nits < 80 || draft.hdr_paper_white_nits > 400 ||
        draft.hdr_paper_white_nits > draft.hdr_peak_nits) {
        status = "HDR luminance is outside its valid range."; status_error = true; return false;
    }
    if (draft.hdr && gpu::ActiveRenderer() == draft.renderer) {
        if (const auto* error = HdrUnavailable(gpu::GetHdrStatus().state)) {
            status = error; status_error = true; return false;
        }
    }
    return true;
}
ImFont* font = nullptr;
ImFont* bold_font = nullptr;
app::HostWindow host_window = nullptr;
void StopPreviewTimer() {
#ifdef _WIN32
    KillTimer(host_window,kPreviewTimer);
#endif
}
bool StartPreviewTimer() {
#ifdef _WIN32
    return SetTimer(host_window,kPreviewTimer,200,nullptr)!=0;
#else
    // The SDL main loop polls the same deadline even when guest draws pause.
    return host_window!=nullptr;
#endif
}
std::vector<app::Mode> resolutions;
#ifdef _WIN32
HMONITOR resolution_monitor = nullptr;
#endif

struct PerformanceHistory {
    std::array<float, 180> times{};
    int next = 0, count = 0;
    void Record(float seconds) {
        const float ms = seconds * 1000.f;
        if (!std::isfinite(ms) || ms <= 0) { *this = {}; return; }
        times[next] = ms;
        next = (next + 1) % int(times.size());
        count = std::min(count + 1, int(times.size()));
    }
    float Latest() const { return count ? times[(next + int(times.size()) - 1) % int(times.size())] : 0; }
};
PerformanceHistory performance_history;
uint64_t save_notice_serial = 0, save_notice_since = 0;

void DrawSaveNotice() {
    const auto notice=GetSaveNotice();
    const auto now=app::HostTicks();
    if(notice.serial!=save_notice_serial) { save_notice_serial=notice.serial;save_notice_since=now; }
    const uint64_t lifetime=notice.kind==SaveNoticeKind::Saved?3000:notice.kind==SaveNoticeKind::Error?6000:0;
    if(notice.kind==SaveNoticeKind::None || notice.text.empty() || (lifetime&&now-save_notice_since>=lifetime) ||
       native_visible || opened || browse_preview || !InteractContextActive(false)) return;
    const auto size=ImGui::GetIO().DisplaySize;
    if(font)ImGui::PushFont(font);
    ImGui::SetNextWindowPos({size.x*.5f,size.y-64.f},ImGuiCond_Always,{.5f,1.f});
    ImGui::SetNextWindowBgAlpha(.8f);
    ImGui::PushStyleColor(ImGuiCol_Text,notice.kind==SaveNoticeKind::Error?ImVec4{1,.65f,.6f,1}:ImVec4{.72f,.83f,.87f,1});
    ImGui::PushStyleColor(ImGuiCol_WindowBg,{.04f,.10f,.13f,1});
    ImGui::Begin("Save status",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|
                 ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SetWindowFontScale(24.f/ImGui::GetFont()->FontSize);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+std::min(640.f,size.x-48.f));
    localized_ui::TextUnformatted(notice.text.c_str());
    ImGui::PopTextWrapPos();ImGui::End();ImGui::PopStyleColor(2);
    if(font)ImGui::PopFont();
}

struct NativePrompt { float x, y, width, height, alpha; std::string key; NativePromptKind kind; int press = -1; };
std::mutex prompt_lock;
std::vector<NativePrompt> pending_prompts;
float pending_header_alpha = 0;
struct NativePromptFrame {
    uint64_t id = 0;
    std::vector<NativePrompt> prompts;
    float header_alpha = 0;
};
std::deque<NativePromptFrame> prompt_frames;
NativePromptFrame drawing_prompts;
uint64_t next_prompt_frame = 0;
constexpr size_t kPromptFrames = 8; // The runtime normally has at most two outstanding.

void ClearNativePromptFrames() {
    std::lock_guard lock(prompt_lock);
    pending_prompts.clear(); pending_header_alpha = 0;
    prompt_frames.clear(); drawing_prompts = {};
    // Do not reuse IDs while old presents may still be in flight.
}

void DrawMainMenuHeader() {
    float alpha;
    { std::lock_guard lock(prompt_lock); alpha = drawing_prompts.header_alpha; drawing_prompts.header_alpha = 0; }
    if (alpha <= 0 || native_visible || opened) return;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    if (size.x <= 0 || size.y <= 0) return;
    const auto safe = app::GuestViewport(size.x, size.y);
    const float width = safe.width, height = safe.height;
    const float sx = width / 1280.f, sy = height / 720.f;
    const ImVec2 origin{safe.x, safe.y};
    auto* draw = ImGui::GetBackgroundDrawList();
    auto* face = font ? font : ImGui::GetFont();
    constexpr const char* title = "Condemned 2 Bloodshot: Bloodier Edition";
    float font_size = 34.f * std::min(sx, sy);
    const float text_width = face->CalcTextSizeA(font_size, 10000.f, 0, title).x;
    if (text_width > 1030.f * sx) font_size *= 1030.f * sx / text_width;
    const ImVec2 at{origin.x + 124.f * sx, origin.y + 45.f * sy};
    draw->PushClipRect(origin, {origin.x + width, origin.y + height}, true);
    draw->AddText(face, font_size, {at.x + 2.f * sx, at.y + 2.f * sy}, IM_COL32(0, 0, 0, int(245 * alpha)), title);
    draw->AddText(face, font_size, at, IM_COL32(231, 226, 219, int(255 * alpha)), title);
    draw->AddLine({at.x, origin.y + 86.f * sy}, {origin.x + 1154.f * sx, origin.y + 86.f * sy},
                  IM_COL32(116, 22, 19, int(190 * alpha)), std::max(1.f, sy));
    draw->PopClipRect();
}

int MousePromptButton(const std::string& key) {
    return key=="LMB"?1:key=="RMB"?2:key=="MMB"?3:key=="Mouse4"?4:key=="Mouse5"?5:0;
}
void DrawMousePrompt(ImDrawList* draw, ImVec2 lo, ImVec2 hi, float alpha, double time,int pressed=0,int press=-1) {
    const auto flags=draw->Flags;
    if(pressed)draw->Flags&=~ImDrawListFlags_AntiAliasedLinesUseTex;
    const float scale = pressed?std::min((hi.x-lo.x)/38.f,(hi.y-lo.y)/52.f):std::min(hi.x-lo.x, hi.y-lo.y)/64.f;
    const double phase = std::fmod(time, 2.4)*6.283185307179586/2.4;
    const ImVec2 center{(lo.x+hi.x)*.5f + (pressed?0.f:float(std::sin(phase))*6.f*scale),
                        (lo.y+hi.y)*.5f + (pressed?3.f:float(std::sin(phase*2))*3.f)*scale};
    auto point = [&](float x,float y){return ImVec2{center.x+(x-32)*scale,center.y+(y-32)*scale};};
    auto color = [&](int r,int g,int b,int a=255){return IM_COL32(r,g,b,int(a*alpha));};
    const ImU32 button_color=press==0?color(114,60,48):press==1?color(255,219,133):color(188,43,29);
    auto body = [&] {
        draw->PathLineTo(point(32,14));
        draw->PathBezierCubicCurveTo(point(43,14),point(47,20),point(47,30),12);
        draw->PathBezierCubicCurveTo(point(47,44),point(42,53),point(32,53),12);
        draw->PathBezierCubicCurveTo(point(22,53),point(17,44),point(17,30),12);
        draw->PathBezierCubicCurveTo(point(17,20),point(21,14),point(32,14),12);
        draw->_Path.pop_back(); // Closed fill/stroke supplies the final edge.
    };
    // Only the mouse moves. The title still draws its original red direction arrows.
    draw->PushClipRect(lo,hi,true);
    draw->PathLineTo(point(32,14));
    draw->PathBezierCubicCurveTo(point(29,7),point(40,11),point(38,5),12);
    draw->PathStroke(color(28,30,29),0,3.8f*scale);
    draw->PathLineTo(point(32,14));
    draw->PathBezierCubicCurveTo(point(29,7),point(40,11),point(38,5),12);
    draw->PathStroke(color(221,220,207),0,1.6f*scale);
    const int first_body_vertex=draw->VtxBuffer.Size;
    body();draw->PathFillConvex(color(225,224,209));
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw,first_body_vertex,draw->VtxBuffer.Size,
        point(21,20),point(44,45),color(225,224,209),color(108,112,105));
    if(pressed==1||pressed==2) {
        const auto button=[&](float x,float y){return point(pressed==1?x:64-x,y);};
        draw->PathLineTo(button(31,15));draw->PathLineTo(button(31,30));draw->PathLineTo(button(18,28));
        draw->PathBezierCubicCurveTo(button(18,20),button(22,15),button(31,15),12);
        if(pressed==2)std::reverse(draw->_Path.Data,draw->_Path.Data+draw->_Path.Size);
        draw->PathFillConvex(button_color);
    }
    body();draw->PathStroke(color(24,27,26),ImDrawFlags_Closed,3.8f*scale);
    body();draw->PathStroke(color(232,231,216),ImDrawFlags_Closed,1.6f*scale);
    draw->AddLine(point(32,15),point(32,30),color(35,38,36),1.4f*scale);
    draw->PathLineTo(point(18,29));
    draw->PathBezierCubicCurveTo(point(25,32),point(39,32),point(46,29),12);
    draw->PathStroke(color(35,38,36),0,1.4f*scale);
    draw->AddRectFilled(point(pressed?29:30,pressed?18:19),point(pressed?35:34,pressed?28:27),pressed==3?button_color:color(31,34,32),2.f*scale);
    draw->AddLine(point(32,20),point(32,25),color(227,225,211),1.2f*scale);
    if(pressed==4||pressed==5) {
        for(int side=4;side<=5;++side) {
            const float y=side==4?42.f:33.f; // Mouse 4 is the rear thumb button.
            draw->AddRectFilled(point(14,y),point(19,y+7),pressed==side?button_color:color(70,73,69),scale);
            draw->AddRect(point(14,y),point(19,y+7),color(232,231,216),scale,0,scale);
        }
    }
    draw->PopClipRect();
    draw->Flags=flags;
}

ImFontAtlas* controller_prompt_atlas = nullptr;
int controller_prompt_rect = -1;

const char* ControllerSelectName(input::PadFamily family) {
    return family == input::PadFamily::PlayStation ? "Cross" : family == input::PadFamily::Nintendo ? "B" : "A";
}
const char* ControllerBackName(input::PadFamily family) {
    return family == input::PadFamily::PlayStation ? "Circle" : family == input::PadFamily::Nintendo ? "A" : "B";
}

ImVec2 ControllerSpriteOffset(unsigned index) {
    return index < 32 ? ImVec2{float(index % 8 * 64), float(index / 8 * 64)}
                      : ImVec2{float((index - 32) * 128), 256.f};
}

void InstallControllerPromptArt() {
    auto* atlas = ImGui::GetIO().Fonts;
    if (controller_prompt_atlas != atlas || controller_prompt_rect < 0 ||
        controller_prompt_rect >= atlas->CustomRects.Size) {
        controller_prompt_atlas = atlas;
        controller_prompt_rect = atlas->AddCustomRectRegular(512, 320);
    }
    // AddCustomRectRegular does not invalidate an already-built ImGui 1.91 atlas.
    // Rebuild once at startup after the final font and custom rectangle additions.
    // Packing includes a one-pixel border: a 512-wide custom rectangle cannot
    // fit the 512-wide texture selected automatically for a small font set.
    atlas->TexDesiredWidth = std::max(atlas->TexDesiredWidth, 1024);
    if (!atlas->Build()) return;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsRGBA32(&pixels, &width, &height);
    const auto* rect = atlas->GetCustomRectByIndex(controller_prompt_rect);
    if (!pixels || !rect->IsPacked() || rect->X + rect->Width > width || rect->Y + rect->Height > height) return;
    for (int y = 0; y < rect->Height; ++y)
        std::memset(pixels + ((rect->Y + y) * width + rect->X) * 4, 0, rect->Width * 4);
    for (const auto family : {input::PadFamily::PlayStation, input::PadFamily::Nintendo}) {
        for (unsigned button = 0; button <= unsigned(ControllerPromptButton::BothTriggers); ++button) {
            const auto sprite = ControllerPromptPixels(ControllerPromptToken(family, ControllerPromptButton(button)));
            if (!sprite.rgba) continue;
            const auto at = ControllerSpriteOffset(sprite.index);
            for (unsigned y = 0; y < sprite.height; ++y)
                std::memcpy(pixels + ((rect->Y + unsigned(at.y) + y) * width + rect->X + unsigned(at.x)) * 4,
                            sprite.rgba + y * sprite.width * 4, sprite.width * 4);
        }
    }
    atlas->TexPixelsUseColors = true;
}

void DrawControllerGlyph(ImDrawList* draw, std::string_view key, float alpha, ImVec2 lo, ImVec2 hi) {
    auto* atlas = ImGui::GetIO().Fonts;
    if (controller_prompt_atlas != atlas || controller_prompt_rect < 0 || controller_prompt_rect >= atlas->CustomRects.Size) return;
    const auto sprite = ControllerPromptPixels(key);
    const auto* rect = atlas->GetCustomRectByIndex(controller_prompt_rect);
    if (!sprite.rgba || !rect->IsPacked() || atlas->TexWidth <= 0 || atlas->TexHeight <= 0) return;
    const auto offset = ControllerSpriteOffset(sprite.index);
    const ImVec2 uv0{(rect->X + offset.x) / atlas->TexWidth, (rect->Y + offset.y) / atlas->TexHeight};
    const ImVec2 uv1{uv0.x + float(sprite.width) / atlas->TexWidth, uv0.y + float(sprite.height) / atlas->TexHeight};
    const float scale = std::min((hi.x - lo.x) / sprite.width, (hi.y - lo.y) / sprite.height);
    const ImVec2 size{sprite.width * scale, sprite.height * scale};
    const ImVec2 at{(lo.x + hi.x - size.x) * .5f, (lo.y + hi.y - size.y) * .5f};
    draw->AddImage(atlas->TexID, at, {at.x + size.x, at.y + size.y}, uv0, uv1,
                   IM_COL32(255, 255, 255, int(255.f * alpha)));
}

void DrawControllerPrompt(ImDrawList* draw, const NativePrompt& prompt, ImVec2 lo, ImVec2 hi) {
    if (const auto* diagram = tutorial::FindDiagram(prompt.key)) {
        const bool ps = prompt.key == diagram->playstation;
        const auto family = ps ? input::PadFamily::PlayStation : input::PadFamily::Nintendo;
        tutorial::DrawDiagram(draw, *diagram, ps, lo, hi, prompt.alpha,
            [&](ControllerPromptButton button, ImVec2 a, ImVec2 b) {
                DrawControllerGlyph(draw, ControllerPromptToken(family, button), prompt.alpha, a, b);
            });
    } else DrawControllerGlyph(draw, prompt.key, prompt.alpha, lo, hi);
}

void DrawNativePrompts() {
    std::vector<NativePrompt> prompts;
    { std::lock_guard lock(prompt_lock); prompts.swap(drawing_prompts.prompts); }
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    if (size.x <= 0 || size.y <= 0) return;
    if (opened && !pc_suspended) return;
    const bool controller = ActivePromptDevice() == PromptDevice::Controller;
    const auto controller_family = controller ? GetGpsPromptSnapshot().family : input::PadFamily::Xbox;
    // Match D3D12Backend::BlitToSwap, including side/letterbox bars.
    const auto safe = app::GuestViewport(size.x, size.y);
    const float width = safe.width, height = safe.height;
    const float sx = width / 1280.f, sy = height / 720.f;
    const ImVec2 origin{safe.x, safe.y};
    auto* draw = ImGui::GetBackgroundDrawList();
    auto* face = font ? font : ImGui::GetFont();
    draw->PushClipRect(origin, {origin.x + width, origin.y + height}, true);
    for (const auto& prompt : prompts) {
        if (prompt.kind != NativePromptKind::TitleText && (prompt.kind == NativePromptKind::ControllerButton) != controller) continue;
        if (prompt.kind == NativePromptKind::ControllerButton) {
            if ((controller_family != input::PadFamily::PlayStation || !prompt.key.starts_with("PS_")) &&
                (controller_family != input::PadFamily::Nintendo || !prompt.key.starts_with("Switch_"))) continue;
            const ImVec2 lo{origin.x + prompt.x * sx, origin.y + prompt.y * sy};
            DrawControllerPrompt(draw, prompt, lo, {lo.x + prompt.width * sx, lo.y + prompt.height * sy});
            continue;
        }
        if(prompt.kind==NativePromptKind::TitleText) {
            const float font_size=prompt.height*.8f*std::min(sx,sy);
            const ImVec2 text=face->CalcTextSizeA(font_size,10000.f,0,UiText(prompt.key.c_str()));
            const ImVec2 at{origin.x+(prompt.x+prompt.width/2)*sx-text.x/2,
                            origin.y+(prompt.y+prompt.height/2)*sy-text.y/2};
            const int alpha=int(255.f*prompt.alpha);
            draw->AddText(face,font_size,{at.x+sy,at.y+sy},IM_COL32(0,0,0,alpha),UiText(prompt.key.c_str()));
            draw->AddText(face,font_size,at,IM_COL32(224,231,232,alpha),UiText(prompt.key.c_str()));
            continue;
        }
        if(prompt.kind==NativePromptKind::MouseMove) {
            const ImVec2 lo{origin.x+prompt.x*sx,origin.y+prompt.y*sy};
            DrawMousePrompt(draw,lo,{lo.x+prompt.width*sx,lo.y+prompt.height*sy},prompt.alpha,ImGui::GetTime());
            continue;
        }
        const int mouse_button=MousePromptButton(prompt.key);
        if(prompt.kind==NativePromptKind::MouseButton) {
            const ImVec2 lo{origin.x+prompt.x*sx,origin.y+prompt.y*sy};
            const float inset=prompt.press==1?2.f*sy:0.f;
            DrawMousePrompt(draw,{lo.x+inset,lo.y+inset*2},{lo.x+prompt.width*sx-inset,lo.y+prompt.height*sy},prompt.alpha,0,mouse_button,prompt.press);
            continue;
        }
        const char* label = prompt.key == "Backspace" ? "Bksp" : UiText(prompt.key.c_str());
        float font_size = std::clamp(prompt.height * 0.62f, 14.f, prompt.height > 48.f ? 40.f : 16.f) * std::min(sx, sy);
        ImVec2 text = mouse_button?ImVec2{}:face->CalcTextSizeA(font_size, 10000.f, 0, label);
        if((prompt.kind==NativePromptKind::InlineKeycap||prompt.kind==NativePromptKind::ResponseKeycap)&&text.x>(prompt.width-6.f)*sx) {
            font_size*=(prompt.width-6.f)*sx/text.x;text=face->CalcTextSizeA(font_size,10000.f,0,label);
        }
        const float h = std::max(prompt.height * sy, text.y + 4.f * sy);
        const float w = mouse_button?std::max(prompt.width*sx,h*.8f):prompt.kind==NativePromptKind::InlineKeycap&&prompt.key.size()==1
            ? h : std::max(prompt.width * sx, text.x + 6.f * sx);
        const ImVec2 lo{origin.x + (prompt.x + prompt.width / 2) * sx - w / 2,
                        origin.y + (prompt.y + prompt.height / 2) * sy - h / 2};
        const ImVec2 hi{lo.x + w, lo.y + h};
        const int alpha = int(255.f * prompt.alpha);
        const bool response=prompt.kind==NativePromptKind::ResponseKeycap;
        draw->AddRectFilled(lo, hi, prompt.press==1?IM_COL32(114,60,24,alpha):response?IM_COL32(26,34,23,alpha):IM_COL32(8,12,14,alpha), (response?6.f:2.f)*sy);
        draw->AddRect(lo, hi, response?IM_COL32(194,216,164,alpha):IM_COL32(113,129,138,alpha), (response?6.f:2.f)*sy, 0, std::max(1.f, sy));
        if(mouse_button) {DrawMousePrompt(draw,lo,hi,prompt.alpha,0,mouse_button);continue;}
        const ImVec2 at{lo.x + (w - text.x) / 2, lo.y + (h - text.y) / 2};
        draw->AddText(face, font_size, {at.x + sy, at.y + sy}, IM_COL32(0, 0, 0, alpha), label);
        draw->AddText(face, font_size, at, IM_COL32(224, 231, 232, alpha), label);
    }
    draw->PopClipRect();
}

void EndBinding() { binding = -1; EndSettingsKeyCapture(); }
void GamepadNavigation();
void FinishClose();
void ReturnToBrowse();
void RestoreNative() {
    const auto state=GetNativeOptionsState();
    if (!native_bound || !state.active || state.generation!=native_generation ||
        (state.values==previous_native && native_phase!=NativePhase::Recovery && state.result!=NativeOptionsResult::RollbackFailed)) {
        native_phase=NativePhase::Idle;
        if(close_after_restore)ReturnToBrowse();
        return;
    }
    native_request=RequestNativeOptionsApply(native_generation,previous_native);
    native_phase=native_request?NativePhase::Restoring:NativePhase::Recovery;
    if(!native_request){status="Could not restore game settings. Select Retry.";status_error=true;}
}
void ReleaseSettingsPopups() {
    if (!ImGui::GetCurrentContext()) return;
    const auto* owner = ImGui::FindWindowByName("Condemned Options");
    if (!owner) return;
    const auto owned = [owner](const ImGuiWindow* window) {
        for (; window; window=window->ParentWindow) if (window==owner) return true;
        return false;
    };
    for (int i=0;i<GImGui->OpenPopupStack.Size;++i) {
        const auto& popup=GImGui->OpenPopupStack[i];
        if (owned(popup.Window) || owned(popup.RestoreNavWindow)) {
            ImGui::ClosePopupToLevel(i,false); break;
        }
    }
    if (owned(GImGui->ActiveIdWindow)) ImGui::ClearActiveID();
    if (owned(GImGui->NavWindow)) ImGui::FocusWindow(nullptr);
}
void RevertPreview() {
    if (!preview) return;
    preview = false;
    StopPreviewTimer();
    WriteGraphics(previous);
    SetInputPreferences(previous_controls);
    app::ApplyDisplay();
    draft = previous; controls = previous_controls;
    native_draft=previous_native;
    status = "Display changes reverted."; status_error = false;
    RestoreNative();
    LOGR("settings menu: display preview reverted");
}
void CheckDisplayPreview() {
    if (!preview) return;
    if (const auto error = gpu::RendererFailure(); !error.empty()) {
        RevertPreview(); status = error; status_error = true; return;
    }
    if (draft.hdr && gpu::ActiveRenderer() == draft.renderer) {
        if (const auto* error = HdrUnavailable(gpu::GetHdrStatus().state)) {
            RevertPreview(); status = error; status_error = true; return;
        }
    }
    if (app::HostTicks() >= preview_deadline) RevertPreview();
}
void FinishClose() {
    if (preview) {
        preview = false; StopPreviewTimer();
        WriteGraphics(previous); SetInputPreferences(previous_controls); app::ApplyDisplay();
    }
    EndBinding(); ReleaseSettingsPopups(); opened = browse_preview = false;
    save_confirmation.reset();save_current_request=save_delete_request=0;
    opening_release = pc_suspended = false;
    native_bound=close_after_restore=false;native_generation=native_request=0;native_phase=NativePhase::Idle;
    native_ready=false;
    SetSettingsMenuOpen(false);
    if (ImGui::GetCurrentContext()) GamepadNavigation();
}
void ReturnToBrowse() {
    const int selected=page,graphics=graphics_section;const bool main=main_menu;
    FinishClose();
    if(PreviewPcSettings(selected,main))graphics_section=graphics;
}
void Close() {
    if(native_phase!=NativePhase::Idle||(page==4&&GetNativeSavesState().pending))return;
    if (preview) {close_after_restore=true;RevertPreview();return;}
    ReturnToBrowse();
}
void Persist() {
    std::string error;
    if (app::Save(&error)) {
        status = "Settings saved."; status_error = false;
        LOGR("settings menu: settings saved");
    } else {
        WriteGraphics(previous); SetInputPreferences(previous_controls);
        if (DisplayChanged(draft, previous)) app::ApplyDisplay();
        status = "Could not save settings: " + error; status_error = true;
        LOGE("settings menu: save failed: %s", error.c_str());
        RestoreNative();
    }
}
bool KeepPreview() {
    CheckDisplayPreview();
    if (!preview) return true;
    if (draft.renderer != gpu::ActiveRenderer() ||
        draft.hdr != (gpu::GetHdrStatus().state == gpu::HdrState::Active)) {
        status = "Waiting for the display change. Settings have not been saved."; status_error = false; return false;
    }
    preview = false; StopPreviewTimer(); Persist(); return true;
}
void CommitSettings() {
    // Native settings may have completed asynchronously after the capability check in Apply.
    if (!ValidateHdrDraft()) { RestoreNative(); return; }
    if (!SetInputPreferences(controls, &status)) { status_error = true; RestoreNative(); return; }
    WriteGraphics(draft);
    if (DisplayChanged(draft, previous)) {
        preview = true; preview_deadline = app::HostTicks() + kPreviewMs;
        // The window timer also recovers a display preview when rendering is paused on focus loss.
        if (!StartPreviewTimer()) {
            RevertPreview(); status = "Cannot start the display recovery timer."; status_error = true; return;
        }
        app::ApplyDisplay();
        LOGR("settings menu: display preview started");
    } else Persist();
}
void Apply() {
    if (!opened || pc_suspended || preview || native_phase!=NativePhase::Idle) return;
    if (!ValidateHdrDraft()) return;
    if (!native_bound && draft.language != app::Get().language) {
        status = "Text language is available in Options > Controls."; status_error = true; return;
    }
    if (!ValidateViewPreferences(draft.view, &status)) { status_error = true; return; }
    previous = ReadGraphics(); previous_controls = GetInputPreferences();
    close_after_restore=false;
    if(native_bound){
        const auto state=GetNativeOptionsState();
        if(!state.active||!state.ready||state.pending||state.suspended||state.generation!=native_generation)return;
        native_draft.text_language = app::ResolveLanguage(draft.language);
        if(!ValidateNativeOptions(native_draft)){status="Game settings are outside their valid range.";status_error=true;return;}
        previous_native=state.values;
        if(native_draft!=state.values){
            native_request=RequestNativeOptionsApply(native_generation,native_draft);
            if(native_request){native_phase=NativePhase::Applying;status="Applying settings...";status_error=false;}
            else{status="Could not apply game settings. Try Apply again.";status_error=true;}
            return;
        }
    }
    CommitSettings();
}
void PumpNativeOptions(){
    if(!opened||!native_bound)return;
    const auto state=GetNativeOptionsState();
    if(!state.active||state.generation!=native_generation){FinishClose();return;}
    if(native_phase==NativePhase::Idle||native_phase==NativePhase::Recovery||state.pending||state.request!=native_request)return;
    const auto phase=native_phase;native_phase=NativePhase::Idle;
    if(state.result!=NativeOptionsResult::Applied){
        status=state.error.empty()?"Game settings could not be changed. Try again.":state.error;status_error=true;close_after_restore=false;
        if(state.result==NativeOptionsResult::RollbackFailed||phase==NativePhase::Restoring)native_phase=NativePhase::Recovery;
        return;
    }
    if(phase==NativePhase::Applying)CommitSettings();
    else if(phase==NativePhase::Restoring&&close_after_restore)ReturnToBrowse();
}
void EnumerateResolutions() {
    resolutions = {{0, 0}};
#ifdef _WIN32
    resolution_monitor = MonitorFromWindow(host_window, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{}; info.cbSize = sizeof(info);
    if (GetMonitorInfoW(resolution_monitor, &info)) {
        DEVMODEW mode{}; mode.dmSize = sizeof(mode);
        for (DWORD i = 0; EnumDisplaySettingsW(info.szDevice, i, &mode); ++i) {
            if (mode.dmPelsWidth < 640 || mode.dmPelsHeight < 480) continue;
            app::Mode value{mode.dmPelsWidth, mode.dmPelsHeight};
            if (std::none_of(resolutions.begin(), resolutions.end(), [&](auto r) {
                return r.width == value.width && r.height == value.height;
            })) resolutions.push_back(value);
        }
    }
#else
    for(const auto value:app::HostDisplayModes())resolutions.push_back(value);
#endif
    // Windowed sizes need not be monitor modes; keep the current size selectable.
    for (app::Mode value : {app::Mode{1280, 720}, app::Mode{1600, 900}, app::Mode{1920, 1080},
                           app::Mode{2560, 1440}, app::Mode{3840, 2160}, app::Mode{draft.width, draft.height}})
        if (std::none_of(resolutions.begin(), resolutions.end(), [&](auto r) {
            return r.width == value.width && r.height == value.height;
        })) resolutions.push_back(value);
    std::sort(resolutions.begin() + 1, resolutions.end(), [](auto a, auto b) {
        return a.width == b.width ? a.height < b.height : a.width < b.width;
    });
}
bool Activate() {
    return !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) && ImGui::IsItemFocused() &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_E));
}
ImU32 Ink(int r, int g, int b, int a = 255) { return IM_COL32(r,g,b,int(a * ImGui::GetStyle().Alpha)); }
void ScreenText(ImDrawList* draw, ImVec2 position, const char* text, ImFont* face = nullptr, float size = 0, float max_width = 0) {
    const auto translated=UiDisplayText(text);text=translated.c_str();
    if (!face) face = ImGui::GetFont();
    if (!size) size = ImGui::GetFontSize();
    const float width=face->CalcTextSizeA(size,10000,0,text).x;
    if(max_width>0&&width>max_width)size*=max_width/width;
    const float shadow = size / 12.f;
    draw->AddText(face,size,{position.x+shadow,position.y+shadow},Ink(30,57,77),text);
    draw->AddText(face,size,position,Ink(184,211,222),text);
}
void ControlFrame(ImDrawList* draw, ImVec2 lo, ImVec2 hi, bool selected) {
    using namespace native_option_shapes;
    const auto point = [&](float x,float y) { return ImVec2{lo.x+(x-kCategoryXMin)*(hi.x-lo.x)/(kCategoryXMax-kCategoryXMin),
                                                           lo.y+(y-kCategoryYMin)*(hi.y-lo.y)/(kCategoryYMax-kCategoryYMin)}; };
    auto path = [&] {
        for (const auto& segment : kSelectedCategory) {
            if (segment.op == 'Q') draw->PathBezierQuadraticCurveTo(point(segment.cx,segment.cy),point(segment.x,segment.y));
            else draw->PathLineTo(point(segment.x,segment.y));
        }
    };
    path();
    draw->PathFillConvex(selected ? Ink(69,162,185,185) : Ink(13,33,43,100));
    path(); draw->PathStroke(selected ? Ink(185,229,250) : Ink(25,59,72,180),ImDrawFlags_Closed,std::max(1.f,(hi.y-lo.y)/24.f));
}
bool Button(const char* label, ImVec2 size, bool current = false) {
    ImGui::PushStyleColor(ImGuiCol_Button, {0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_Text, {0,0,0,0});
    const bool pressed = ImGui::Button(label,size) || Activate();
    ImGui::PopStyleColor(4);
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    ControlFrame(draw,lo,hi,current || ImGui::IsItemHovered() || ImGui::IsItemFocused());
    const char* end = std::strstr(label,"##");
    const std::string original(label,end ? end : label+std::strlen(label));
    const std::string shown=UiDisplayText(original);
    float height=ImGui::GetFontSize();
    ImVec2 text=ImGui::GetFont()->CalcTextSizeA(height,10000,0,shown.c_str());
    if(text.x>hi.x-lo.x-16){height*=std::max(1.f,hi.x-lo.x-16)/text.x;text=ImGui::GetFont()->CalcTextSizeA(height,10000,0,shown.c_str());}
    ScreenText(draw,{lo.x+(hi.x-lo.x-text.x)*.5f,lo.y+(hi.y-lo.y-text.y)*.5f},shown.c_str(),nullptr,height);
    return pressed;
}
void Cycle(const char* label, int& index, const std::vector<std::string>& choices, float scale, float height = 39) {
    ImGui::PushID(label);
    bool next = Button("###value", {650 * scale, height * scale});
    if (focus_first) { ImGui::SetKeyboardFocusHere(-1); focus_first = false; }
    bool focused = !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) && ImGui::IsItemFocused();
    int delta = next || (focused && (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight))) ? 1 : 0;
    const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    if (next && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemHovered() &&
        ImGui::GetIO().MousePos.x >= lo.x+315*scale && ImGui::GetIO().MousePos.x < lo.x+365*scale) delta = -1;
    if (focused && (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft))) delta = -1;
    const bool wheel_adjust=!ImGui::GetCurrentWindow()->ScrollbarY&&ImGui::GetScrollMaxY()==0;
    if(wheel_adjust)ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    if (wheel_adjust && ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0)
        delta = ImGui::GetIO().MouseWheel > 0 ? -1 : 1;
    if (delta) index = (index + delta + int(choices.size())) % int(choices.size());
    auto* draw = ImGui::GetWindowDrawList();
    const float y = lo.y+(hi.y-lo.y-ImGui::GetFontSize())*.5f;
    ScreenText(draw,{lo.x+12*scale,y},label,nullptr,0,300*scale);
    const std::string value = UiDisplayText(choices[size_t(index)]);
    const ImVec2 text = ImGui::CalcTextSize(value.c_str());
    ScreenText(draw,{lo.x+490*scale-std::min(text.x,245*scale)*.5f,y},value.c_str(),nullptr,0,245*scale);
    const float mid = (lo.y+hi.y)*.5f;
    draw->AddTriangleFilled({lo.x+327*scale,mid},{lo.x+340*scale,mid-10*scale},{lo.x+340*scale,mid+10*scale},Ink(69,162,185));
    draw->AddTriangleFilled({hi.x-12*scale,mid},{hi.x-25*scale,mid-10*scale},{hi.x-25*scale,mid+10*scale},Ink(69,162,185));
    ImGui::PopID();
}
template<size_t N>
void ValueCycle(const char* label, uint32_t& value, const std::array<uint32_t, N>& values,
                const std::vector<std::string>& names, float scale, float height = 39) {
    auto found = std::find(values.begin(), values.end(), value);
    std::vector<std::string> displayed = names;
    int index = int(found - values.begin());
    if (found == values.end()) displayed.push_back("Custom (" + std::to_string(value) + ")");
    int before = index;
    Cycle(label, index, displayed, scale, height);
    if (index != before && size_t(index) < N) value = values[size_t(index)];
}
void DisplayPage(float scale) {
    constexpr float row_height = 27;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8 * scale, 2 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10 * scale, 1 * scale});

    int mode = int(draft.mode);
    Cycle("Display mode", mode, {"Fullscreen", "Borderless", "Windowed"}, scale, 30);
    draft.mode = app::DisplayMode(mode);
#ifdef _WIN32
    std::vector<app::Renderer> apis;
    std::vector<std::string> api_names;
    int api_index = 0;
    for (auto api : {app::Renderer::D3D12, app::Renderer::D3D11, app::Renderer::Vulkan}) {
        // Probing another renderer may initialize its driver. Browsing just shows the active API.
        if (api != gpu::ActiveRenderer() && (!opened || !gpu::Supported(api))) continue;
        if (api == draft.renderer) api_index = int(apis.size());
        apis.push_back(api); api_names.emplace_back(app::RendererName(api));
    }
    if (!apis.empty()) {
        const int before = api_index;
        Cycle("Graphics API", api_index, api_names, scale, row_height);
        if (api_index != before) draft.renderer = apis[size_t(api_index)];
    }
#endif
    // A read-only hover only needs the current label. Query the monitor on first edit.
    if (opened && resolutions.empty()) EnumerateResolutions();
    const app::Mode current{draft.width, draft.height};
    const std::span<const app::Mode> choices = opened ? std::span<const app::Mode>(resolutions)
                                                      : std::span<const app::Mode>(&current, 1);
    int resolution = 0;
    std::vector<std::string> names;
    for (size_t i = 0; i < choices.size(); ++i) {
        auto r = choices[i];
        names.push_back(r.width ? std::to_string(r.width) + " x " + std::to_string(r.height) : "Desktop");
        if (r.width == draft.width && r.height == draft.height) resolution = int(i);
    }
    int old_resolution = resolution;
    Cycle("Resolution", resolution, names, scale, row_height);
    if (resolution != old_resolution) {
        draft.width = choices[size_t(resolution)].width; draft.height = choices[size_t(resolution)].height;
    }
    uint32_t aspect = uint32_t(draft.aspect);
    ValueCycle("Aspect ratio", aspect,
               std::array<uint32_t, 4>{uint32_t(app::AspectMode::Widescreen), uint32_t(app::AspectMode::Display),
                                       uint32_t(app::AspectMode::Ultrawide), uint32_t(app::AspectMode::Superwide)},
               {"Original 16:9", "Match display", "21:9", "32:9"}, scale, row_height);
    draft.aspect = app::AspectMode(aspect);
    int sync = draft.vsync ? 1 : 0;
    Cycle("Vertical sync", sync, {"Off", "On"}, scale, row_height); draft.vsync = sync != 0;
    ValueCycle("Frame limit", draft.cap, std::array<uint32_t, 9>{1, 30, 60, 90, 120, 144, 165, 240, 0},
               {"Display refresh", "30 FPS", "60 FPS", "90 FPS", "120 FPS", "144 FPS", "165 FPS", "240 FPS", "Unlimited"}, scale, row_height);
    int counter = draft.show_fps ? 1 : 0;
    Cycle("FPS / frame time", counter, {"Off", "On"}, scale, row_height); draft.show_fps = counter != 0;
    int pause = draft.pause_on_focus_loss;
    Cycle("Pause on focus loss", pause, {"Off", "On"}, scale, row_height); draft.pause_on_focus_loss = pause != 0;
    const auto hdr_state = gpu::GetHdrStatus().state;
    const auto* hdr_error = HdrUnavailable(hdr_state);
    int hdr = draft.hdr ? 1 : 0;
    ImGui::BeginDisabled(!draft.hdr && hdr_error != nullptr && draft.renderer == gpu::ActiveRenderer());
    Cycle("HDR", hdr, {"Off", "On"}, scale, row_height); draft.hdr = hdr != 0;
    ImGui::EndDisabled();
    if (draft.hdr) {
        ValueCycle("Peak brightness (nits)", draft.hdr_peak_nits,
                   std::array<uint32_t, 11>{200, 300, 400, 500, 600, 800, 1000, 1500, 2000, 3000, 4000},
                   {"200", "300", "400", "500", "600", "800", "1000", "1500", "2000", "3000", "4000"}, scale, row_height);
        draft.hdr_paper_white_nits = std::min(draft.hdr_paper_white_nits, draft.hdr_peak_nits);
        std::vector<uint32_t> whites;
        std::vector<std::string> white_names;
        int white = 0;
        for (const auto value : {80u, 100u, 120u, 160u, 200u, 250u, 300u, 350u, 400u}) {
            if (value > draft.hdr_peak_nits) continue;
            if (value == draft.hdr_paper_white_nits) white = int(whites.size());
            whites.push_back(value); white_names.push_back(std::to_string(value));
        }
        if (std::find(whites.begin(), whites.end(), draft.hdr_paper_white_nits) == whites.end()) {
            white = int(whites.size()); whites.push_back(draft.hdr_paper_white_nits);
            white_names.push_back(std::to_string(draft.hdr_paper_white_nits));
        }
        Cycle("Paper white (nits)", white, white_names, scale, row_height);
        draft.hdr_paper_white_nits = whites[size_t(white)];
        ImGui::Spacing(); localized_ui::TextWrapped("Match peak to your display. Paper white sets reference brightness.");
    } else {
        ImGui::Spacing();
        if (hdr_error) localized_ui::TextWrapped("%s", hdr_error);
        localized_ui::TextWrapped("Ultrawide is experimental; menus and HUD stay centered. Display and driver limits affect FPS.");
    }
    ImGui::PopStyleVar(2);
}
void Percentage(const char* label, uint32_t& value, int low, int high, float scale) {
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(650 * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8*scale,5*scale});
    ImGui::PushStyleColor(ImGuiCol_FrameBg,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrab,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_Text,{0,0,0,0});
    const int original = int(value);
    int selected = original;
    ImGui::SliderInt("##value", &selected, low, high, "%d%%", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    ImGui::PopStyleColor(6); ImGui::PopStyleVar();
    if (focus_first) { ImGui::SetKeyboardFocusHere(-1); focus_first = false; }
    const bool wheel_adjust=!ImGui::GetCurrentWindow()->ScrollbarY&&ImGui::GetScrollMaxY()==0;
    if(wheel_adjust)ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    if (wheel_adjust && ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0)
        selected += ImGui::GetIO().MouseWheel > 0 ? 1 : -1;
    value = uint32_t(std::clamp(selected, low, high));
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 lo=ImGui::GetItemRectMin(), hi=ImGui::GetItemRectMax();
    const float mid=(lo.y+hi.y)*.5f;
    if (ImGui::IsItemClicked()) {
        if (ImGui::GetIO().MousePos.x < lo.x+30*scale) value=uint32_t(std::max(low,original-1));
        if (ImGui::GetIO().MousePos.x > hi.x-30*scale) value=uint32_t(std::min(high,original+1));
    }
    ControlFrame(draw,lo,hi,ImGui::IsItemHovered() || ImGui::IsItemFocused());
    const ImVec2 start{lo.x+34*scale,lo.y+6*scale}, end{hi.x-34*scale,hi.y-6*scale};
    draw->AddRectFilled(start,end,Ink(0,0,0,90));
    const float amount=float(int(value)-low)/float(high-low);
    const ImVec2 filled{start.x+(end.x-start.x)*amount,end.y};
    draw->AddRectFilledMultiColor(start,filled,Ink(69,174,197,210),Ink(169,208,210,220),Ink(69,174,197,180),Ink(45,110,133,210));
    draw->AddTriangleFilled({lo.x+9*scale,mid},{lo.x+23*scale,mid-11*scale},{lo.x+23*scale,mid+11*scale},Ink(69,162,185));
    draw->AddTriangleFilled({hi.x-9*scale,mid},{hi.x-23*scale,mid-11*scale},{hi.x-23*scale,mid+11*scale},Ink(69,162,185));
    const auto caption=std::to_string(value)+"%"; const ImVec2 text=ImGui::CalcTextSize(caption.c_str());
    ScreenText(draw,{lo.x+(hi.x-lo.x-text.x)*.5f,mid-text.y*.5f},caption.c_str());
    if (bold_font) ImGui::PushFont(bold_font);
    ImGui::SetCursorPosX(std::max(0.f,(650*scale-ImGui::CalcTextSize(UiText(label)).x)*.5f));
    localized_ui::TextUnformatted(label);
    if (bold_font) ImGui::PopFont();
    ImGui::PopID();
}
void NativePercentage(const char* label,double& value,float scale) {
    const uint32_t before=uint32_t(std::lround(value*100));uint32_t shown=before;
    Percentage(label,shown,0,100,scale);
    if(shown!=before)value=shown/100.0;
}
void ResetGraphicsSection() {
    const ViewPreferences original;
    if (graphics_section == 0) { draft.scale = 100; draft.aniso = draft.msaa = 0; draft.motion_blur = draft.film_grain = draft.ragdoll_changes = true; draft.ambient_occlusion = 0; draft.flashlight_shadows = false; native_draft.gamma=.5; }
    else if (graphics_section == 1) {
        draft.view.world_fov_percent = original.world_fov_percent;
        draft.view.weapon_fov_percent = original.weapon_fov_percent;
    } else if (graphics_section == 2) {
        draft.view.show_hud = original.show_hud;
    } else if (graphics_section == 3) {
        draft.view.movie_fill = original.movie_fill;
        draft.view.cutscene_borders = original.cutscene_borders;
        draft.view.movie_zoom_percent = original.movie_zoom_percent;
        draft.view.skip_intro = original.skip_intro;
    } else {
        draft.mode = app::DisplayMode::Borderless; draft.width = draft.height = 0;
        draft.renderer = app::Renderer::D3D12;
        draft.aspect = app::AspectMode::Widescreen; draft.cap = 1; draft.vsync = true; draft.show_fps = false;
        draft.hdr = false; draft.hdr_peak_nits = 1000; draft.hdr_paper_white_nits = 200;
        draft.pause_on_focus_loss = true;
    }
}
void GraphicsPage(float scale) {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8 * scale, 2 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10 * scale, 3 * scale});
    const char* sections[] = {"Quality", "Camera", "HUD", "Cinematics", "Display"};
    const int section_order[] = {4,0,1,2,3};
    for (int i = 0; i < 5; ++i) {
        if (i) ImGui::SameLine();
        const int section=section_order[i];
        if (Button(sections[section], {122 * scale, 32 * scale},graphics_section == section)) { graphics_section = section; focus_first = true; }
    }
    ImGui::Spacing();
    if (graphics_section == 4) DisplayPage(scale);
    else if (graphics_section == 1) {
        Percentage("World field of view", draft.view.world_fov_percent, 50, 200, scale);
        Percentage("Weapon field of view", draft.view.weapon_fov_percent, 50, 150, scale);
        ImGui::Spacing(); localized_ui::TextWrapped("100%% preserves the original view. Weapon FOV changes hand and weapon framing.");
    } else if (graphics_section == 2) {
        int hud = draft.view.show_hud;
        Cycle("Status HUD", hud, {"Off", "On"}, scale); draft.view.show_hud = hud != 0;
        ImGui::Spacing(); localized_ui::TextWrapped("Prompts and subtitles stay visible with HUD Off.");
    } else if (graphics_section == 3) {
        int fill = draft.view.movie_fill;
        Cycle("Movie scaling", fill, {"Original aspect", "Fill frame"}, scale); draft.view.movie_fill = fill != 0;
        Percentage("Movie zoom", draft.view.movie_zoom_percent, 100, 150, scale);
        int borders = draft.view.cutscene_borders;
        Cycle("Cutscene borders", borders, {"Off", "On"}, scale); draft.view.cutscene_borders = borders != 0;
        int skip = draft.view.skip_intro;
        Cycle("Skip intro", skip, {"Off", "On"}, scale); draft.view.skip_intro = skip != 0;
        ImGui::Spacing(); localized_ui::TextWrapped("Fill uses the selected display aspect. Zoom crops movie edges while keeping proportions. Border Off removes drawn bars; bars inside a video need zoom.");
    } else {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10 * scale, 1 * scale});
    ValueCycle("Render scale", draft.scale, std::array<uint32_t, 7>{50, 75, 100, 125, 150, 175, 200},
               {"50%", "75%", "100%", "125%", "150%", "175%", "200%"}, scale, 28);
    ValueCycle("Texture filtering", draft.aniso, std::array<uint32_t, 5>{0, 2, 4, 8, 16},
               {"Game default", "2x anisotropic", "4x anisotropic", "8x anisotropic", "16x anisotropic"}, scale, 28);
    ValueCycle("Multisample AA", draft.msaa, std::array<uint32_t, 4>{0, 2, 4, 8},
               {"Off", "2x", "4x", "8x"}, scale, 28);
    int blur = draft.motion_blur ? 1 : 0;
    Cycle("Motion blur", blur, {"Off", "On"}, scale, 28); draft.motion_blur = blur != 0;
    int grain = draft.film_grain ? 1 : 0;
    Cycle("Film grain", grain, {"Off", "On"}, scale, 28); draft.film_grain = grain != 0;
    Cycle("Ambient occlusion", draft.ambient_occlusion, {"Off", "Low", "Medium", "High"}, scale, 28);
    int ragdolls = draft.ragdoll_changes;
    Cycle("Ragdoll changes", ragdolls, {"Off", "On"}, scale, 28); draft.ragdoll_changes = ragdolls != 0;
    int flashlight = draft.flashlight_shadows;
    Cycle("Flashlight shadows", flashlight, {"Off", "On"}, scale, 28); draft.flashlight_shadows = flashlight != 0;
    NativePercentage("Brightness",native_draft.gamma,scale);
    localized_ui::TextWrapped("Ragdoll changes add body grabs, walking pushes and weapon contacts. Off restores original interactions.");
    ImGui::PopStyleVar();
    }
    ImGui::PopStyleVar(2);
}
const char* AudioModeName(uint32_t mode) {
    switch (mode) {
    case audio::kOutputSurround: return "5.1 surround";
    case audio::kOutputSurround71: return "7.1 surround";
    case audio::kOutputMono: return "Mono";
    default: return "Stereo";
    }
}
void AudioPage(float scale) {
    NativePercentage("Sound effects volume",native_draft.sound_fx,scale);
    NativePercentage("Music volume",native_draft.music,scale);
    NativePercentage("Speech volume",native_draft.speech,scale);
    ValueCycle("Speaker output", draft.audio_output,
               std::array<uint32_t, 5>{audio::kOutputAuto, audio::kOutputStereo, audio::kOutputSurround,
                                      audio::kOutputSurround71, audio::kOutputMono},
               {"Automatic", "Stereo", "5.1 surround", "7.1 surround", "Mono"}, scale);
    ImGui::Spacing();
    const auto output = audio::GetOutputStatus();
    if (!output.ready) localized_ui::TextWrapped("No audio output is available. Reconnect your output device to retry.");
    else {
        localized_ui::Text("Active output: %s", AudioModeName(output.active_mode));
    }
    if (output.pending) localized_ui::TextWrapped("Output will update when audio resumes.");
    if (output.fallback) localized_ui::TextWrapped("Your current device does not support the selected layout. A supported layout is active.");
    if (output.error) {
        if (output.ready) localized_ui::TextWrapped("The last output change failed. The previous routing is still active.");
        localized_ui::Text("Output error: %08X", uint32_t(output.error));
    }
    ImGui::Spacing();
    localized_ui::TextWrapped("7.1 expands the original 5.1 mix. Configure surround speakers in your system sound settings.");
}
NativeSavesState SaveCatalog() {
    auto catalog=GetNativeSavesState();
    if(catalog.generation!=save_generation){save_generation=catalog.generation;selected_save=UINT32_MAX;save_selection_initialized=false;save_confirmation.reset();save_current_request=save_delete_request=0;}
    if(catalog.ready&&!save_selection_initialized){
        if(!catalog.entries.empty())selected_save=catalog.entries.front().id;
        save_selection_initialized=true;
    }
    if(selected_save!=UINT32_MAX&&std::none_of(catalog.entries.begin(),catalog.entries.end(),[](const auto& entry){return entry.id==selected_save;}))selected_save=UINT32_MAX;
    return catalog;
}
bool SaveControlsReady(const NativeSavesState& catalog) {
    return opened&&page==4&&!pc_suspended&&!opening_release&&catalog.ready&&!catalog.pending&&
        !preview&&native_phase==NativePhase::Idle&&binding<0&&
        catalog.generation==save_generation;
}
bool CanLoadSave(const NativeSavesState& catalog) {
    return !save_confirmation&&SaveControlsReady(catalog)&&std::any_of(catalog.entries.begin(),catalog.entries.end(),[](const auto& entry){return entry.id==selected_save&&entry.loadable&&(entry.id==0||!entry.key.empty());});
}
bool CanSaveCurrent(const NativeSavesState& catalog) {
    return !main_menu&&!save_confirmation&&catalog.can_save&&SaveControlsReady(catalog);
}
bool CanDeleteSave(const NativeSavesState& catalog) {
    const auto notice=GetSaveNotice().kind;
    return !save_confirmation&&SaveControlsReady(catalog)&&notice!=SaveNoticeKind::Saving&&
        notice!=SaveNoticeKind::Loading&&notice!=SaveNoticeKind::PreparingLoad&&
        std::any_of(catalog.entries.begin(),catalog.entries.end(),[](const auto& entry){return entry.id==selected_save&&entry.id!=0&&!entry.key.empty();});
}
void DeleteSelectedSave() {
    const auto catalog=GetNativeSavesState();if(!CanDeleteSave(catalog))return;
    const auto selected=std::find_if(catalog.entries.begin(),catalog.entries.end(),[](const auto& entry){return entry.id==selected_save;});
    save_confirmation=SaveLoadConfirmation{catalog.generation,*selected,true,GetSaveHistory().revision};
}
void LoadSelectedSave() {
    const auto catalog=GetNativeSavesState();
    if(!CanLoadSave(catalog))return;
    const auto selected=std::find_if(catalog.entries.begin(),catalog.entries.end(),[](const auto& entry){return entry.id==selected_save;});
    save_confirmation=SaveLoadConfirmation{catalog.generation,*selected};
}
void ConfirmSaveLoad() {
    if(!save_confirmation)return;
    const auto confirmation=*save_confirmation;save_confirmation.reset();
    const auto catalog=GetNativeSavesState();
    if(confirmation.deleting){
        save_delete_request=SaveControlsReady(catalog)&&catalog.generation==confirmation.generation&&
            GetSaveHistory().revision==confirmation.history_revision?
            RequestNativeSaveDelete(confirmation.generation,confirmation.entry.id,confirmation.entry.key,confirmation.history_revision):0;
        status_error=!save_delete_request;
        status=status_error?"The selected save changed or is busy. Select it again and retry.":"Deleting selected save...";
        return;
    }
    if(!SaveControlsReady(catalog)||catalog.generation!=confirmation.generation||
       !RequestNativeSaveLoad(confirmation.generation,confirmation.entry.id,confirmation.entry.key)) {
        status="The save is no longer available. Select it again and retry.";status_error=true;return;
    }
    status="Loading save...";status_error=false;
}
void SaveCurrent() {
    const auto catalog=GetNativeSavesState();
    if(!CanSaveCurrent(catalog))return;
    save_current_request=RequestNativeSaveCurrent(catalog.generation);
    status=save_current_request?"Saving current progress...":"Saving is no longer available. Try again after resuming the game.";
    status_error=!save_current_request;
}
void SavesPage(float scale) {
    const auto catalog=SaveCatalog();
    if(!catalog.pending&&!catalog.error.empty()){status=catalog.error;status_error=true;}
    if(save_current_request&&!catalog.pending){
        const auto state=GetNativeOptionsState();
        if(state.generation==catalog.generation&&state.request==save_current_request&&state.result!=NativeOptionsResult::None){
            status_error=state.result!=NativeOptionsResult::Applied;
            status=status_error?(state.error.empty()?"The game could not create a save. Try again.":state.error):"Save created.";
            save_current_request=0;
        }
    }
    if(save_delete_request&&!catalog.pending){
        const auto state=GetNativeOptionsState();
        if(state.generation==catalog.generation&&state.request==save_delete_request&&state.result!=NativeOptionsResult::None){
            status_error=state.result!=NativeOptionsResult::Applied;
            status=status_error?(state.error.empty()?"The save could not be deleted. Try again.":state.error):"Save deleted.";
            save_delete_request=0;
        }
    }
    localized_ui::TextWrapped("Select a save to load or delete.");
    ImGui::Spacing();
    if(!catalog.error.empty())localized_ui::TextWrapped("%s",catalog.error.c_str());
    if(!opened&&!catalog.ready&&!catalog.entries.empty()){
        for(const auto& entry:catalog.entries){
            localized_ui::TextWrapped("%s",entry.label.c_str());
            localized_ui::TextWrapped("%s",entry.detail.c_str());
            ImGui::Spacing();
        }
        return;
    }
    if(!catalog.ready||(!catalog.error.empty()&&catalog.entries.empty()))localized_ui::TextWrapped(catalog.error.empty()?"Reading saves...":"Saves are unavailable. Reopen Saves to retry.");
    else if(catalog.entries.empty())localized_ui::TextWrapped("No saves are available yet.");
    else {
        ImGui::BeginDisabled(catalog.pending);
        ImGui::BeginChild("saved checkpoints",{650*scale,230*scale},ImGuiChildFlags_NavFlattened,
            !opened?(ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing):ImGuiWindowFlags_None);
        ImGui::SetWindowFontScale(scale);
        for(const auto& entry:catalog.entries) {
            ImGui::PushID(int(entry.id));
            const std::string label=entry.label+"###checkpoint";
            if(Button(label.c_str(),{625*scale,39*scale},selected_save==entry.id))selected_save=entry.id;
            if(focus_first){ImGui::SetKeyboardFocusHere(-1);focus_first=false;}
            if(!entry.detail.empty())localized_ui::TextWrapped("%s",entry.detail.c_str());
            if(!entry.loadable)localized_ui::TextUnformatted("Unavailable");
            ImGui::Spacing();ImGui::PopID();
        }
        ImGui::EndChild();ImGui::EndDisabled();
    }
    ImGui::Spacing();
    if(catalog.pending)localized_ui::TextWrapped(save_delete_request?"Deleting selected save...":catalog.saving?"Saving current progress...":"Loading the selected save...");
    else if(!main_menu&&!catalog.can_save)localized_ui::TextWrapped("%s",catalog.save_unavailable.empty()?"Saving is not available right now.":catalog.save_unavailable.c_str());
    else localized_ui::TextWrapped(main_menu?"Your saves stay inside this game folder.":"Save now creates a new save of your current progress.");
    if(selected_save==0)localized_ui::TextWrapped("The current checkpoint is managed by the game. Archived copies can be deleted.");
}
void CheatsPage(float scale, const CampaignCheats& cheats) {
    scale=std::min(scale,ImGui::GetContentRegionAvail().x/660.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{ImGui::GetStyle().ItemSpacing.x,4*scale});
    auto choice=[&](const char* label,CampaignCheat action,bool enabled,const char* active="On resume") {
        int index=enabled;
        Cycle(label,index,{"Off",active},scale,30);
        if (bool(index)!=enabled) ToggleCampaignCheat(native_generation,action);
    };
    choice("God mode",CampaignCheat::GodMode,cheats.god,"On");
    choice("Infinite ammo",CampaignCheat::InfiniteAmmo,cheats.infinite,"On");
    choice("Ghost mode",CampaignCheat::Ghost,cheats.ghost,"On");
    choice("Refill health",CampaignCheat::Health,cheats.health);
    choice("Refill ammo",CampaignCheat::Ammo,cheats.ammo);
    choice("Refill armor",CampaignCheat::Armor,cheats.armor);
    choice("Give all weapons",CampaignCheat::Weapons,cheats.weapons);
    choice("Give all gear",CampaignCheat::Gear,cheats.gear);
    choice("Give all mods",CampaignCheat::Mods,cheats.mods);
    localized_ui::TextWrapped("Ghost mode hides you from sight. Enemies can still hear you.");
    localized_ui::Text("Armor remaining  %d / 100",int(std::ceil(cheats.armor_points)));
    ImGui::PopStyleVar();
}
void ControlsPage(float scale) {
    // Keep the native-width rows inside the single page's scrollbar.
    scale=std::min(scale,ImGui::GetContentRegionAvail().x/660.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{ImGui::GetStyle().ItemSpacing.x,4*scale});
    auto toggle=[&](const char* label,bool& value){int index=value;Cycle(label,index,{"Disabled","Enabled"},scale,30);value=index!=0;};
    toggle("Invert controller Y",native_draft.invert_y);
    toggle("Targeting Crosshairs",native_draft.crosshairs);
    toggle("Auto aim / lock-on",controls.auto_aim);
    toggle("Subtitles",native_draft.subtitles);
    toggle("Controller vibration",native_draft.vibration);
    int prompts=int(controls.controller_prompts);
    Cycle("Controller prompts",prompts,{"Auto","Xbox","PlayStation","Nintendo"},scale,30);
    controls.controller_prompts=ControllerPrompts(prompts);
    toggle("Show fist upgrades",controls.fist_upgrades_visible);
    NativePercentage("Controller look speed",native_draft.look_speed,scale);
    int scheme=int(native_draft.control_scheme);Cycle("Controller layout",scheme,{"A","B","C"},scale,30);native_draft.control_scheme=uint32_t(scheme);
    constexpr uint32_t text_languages[]{app::kEnglish, app::kSpanish, app::kFrench, app::kItalian};
    int language = 0;
    for (int i = 0; i < 4; ++i)
        if (text_languages[i] == app::ResolveLanguage(draft.language)) language = i;
    const int previous_language = language;
    ImGui::BeginDisabled(!native_bound || !native_ready);
    Cycle("Text language", language, {app::RussianInstalled() ? "Русский" : "English", "Espa\xC3\xB1ol", "Fran\xC3\xA7" "ais", "Italiano"}, scale,30);
    ImGui::EndDisabled();
    if (language != previous_language) draft.language = text_languages[language];
    ImGui::PopStyleVar();
    localized_ui::TextWrapped(native_bound && native_ready ?
        "Choose Apply to change the language of menus, prompts and subtitles." :
        "Text language is available in the game's Options menu.");
    ImGui::Spacing();
    float multiplier = controls.sensitivity / 0.002f;
    ImGui::AlignTextToFramePadding(); localized_ui::TextUnformatted("Mouse sensitivity"); ImGui::SameLine(300 * scale);
    ImGui::SetNextItemWidth(350 * scale);
    if (ImGui::SliderFloat("##sensitivity", &multiplier, 0.1f, 5.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp))
        controls.sensitivity = multiplier * 0.002f;
    localized_ui::Checkbox("Invert mouse Y", &controls.invert_y);
    localized_ui::Checkbox("Mouse wheel walk speed (campaign)", &controls.wheel_walk_speed);
    localized_ui::TextWrapped("Select a binding to change it. Cancel leaves it unchanged.");
    ImGui::Spacing();
    if (ImGui::BeginTable("bindings", 3, ImGuiTableFlags_SizingFixedFit, {660 * scale, 0})) {
        ImGui::TableSetupColumn(UiText("Action"), ImGuiTableColumnFlags_WidthFixed, 278 * scale);
        ImGui::TableSetupColumn(UiText("Primary"), ImGuiTableColumnFlags_WidthFixed, 170 * scale);
        ImGui::TableSetupColumn(UiText("Alternate"), ImGuiTableColumnFlags_WidthFixed, 170 * scale);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < kInputActionCount; ++i) {
            if (InputAction(i)==InputAction::LeanLeft || InputAction(i)==InputAction::LeanRight) continue;
            ImGui::PushID(int(i)); ImGui::TableNextRow(); ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding(); localized_ui::TextUnformatted(InputActionName(InputAction(i)));
            for (int slot = 0; slot < 2; ++slot) {
                ImGui::TableNextColumn(); ImGui::PushID(slot);
                auto key = slot ? controls.bindings[i].alternate : controls.bindings[i].primary;
                std::string binding_label = InputKeyName(key) + "###binding";
                if (Button(binding_label.c_str(), {158 * scale, 32 * scale})) {
                    binding = int(i); binding_slot = slot; BeginSettingsKeyCapture();
                }
                if (focus_first) { ImGui::SetKeyboardFocusHere(-1); focus_first = false; }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    localized_ui::TextWrapped("Menu keys remain available after rebinding.");
}
void GamepadNavigation() {
    auto pad = SettingsMenuPad();
    auto& io = ImGui::GetIO();
    if (pad.connected) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    // ImGui uses the left stick for free scrolling, not focus navigation.
    // Share D-pad navigation so stick movement follows the focused control.
    if(pad.ly>12000)pad.buttons|=input::kDpadUp;
    if(pad.ly<-12000)pad.buttons|=input::kDpadDown;
    if(pad.lx<-12000)pad.buttons|=input::kDpadLeft;
    if(pad.lx>12000)pad.buttons|=input::kDpadRight;
    const std::pair<ImGuiKey, uint16_t> buttons[] = {
        {ImGuiKey_GamepadDpadUp, input::kDpadUp}, {ImGuiKey_GamepadDpadDown, input::kDpadDown},
        {ImGuiKey_GamepadDpadLeft, input::kDpadLeft}, {ImGuiKey_GamepadDpadRight, input::kDpadRight},
        {ImGuiKey_GamepadFaceDown, input::kA}, {ImGuiKey_GamepadFaceRight, input::kB},
    };
    for (auto [key, mask] : buttons) io.AddKeyEvent(key, (pad.buttons & mask) != 0);
    for(const auto key:{ImGuiKey_GamepadLStickUp,ImGuiKey_GamepadLStickDown,ImGuiKey_GamepadLStickLeft,ImGuiKey_GamepadLStickRight})
        io.AddKeyAnalogEvent(key,false,0);
}
} // namespace

void QueueMainMenuHeader(float alpha) {
    if (!std::isfinite(alpha) || alpha <= 0) return;
    std::lock_guard lock(prompt_lock);
    pending_header_alpha = std::max(pending_header_alpha, std::min(alpha, 1.f));
}

bool RequestDesktopQuit() {
    std::lock_guard lock(app::UiLock());
    if (!host_window || opened || native_visible || preview || binding >= 0) return false;
    // Let the window thread restore display mode and run normal shutdown.
    if (!app::PostHostMessage(host_window, WM_CLOSE, 0, 0)) {
#ifdef _WIN32
        LOGE("desktop quit: window close request failed (%u)", unsigned(GetLastError()));
#else
        LOGE("desktop quit: window close request failed");
#endif
        return false;
    }
    LOGR("desktop quit: window close requested");
    return true;
}

void QueueNativePrompt(float x, float y, float width, float height, std::string key, float alpha, NativePromptKind kind, int press) {
    if(press < -1 || press > 1) return;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height) ||
        !std::isfinite(alpha) || width <= 0 || height <= 0 || width > 1280 || height > 720 ||
        x < -1280 || x > 2560 || y < -720 || y > 1440 || alpha <= 0 ||
        (kind!=NativePromptKind::Keycap&&kind!=NativePromptKind::MouseMove&&
         kind!=NativePromptKind::ResponseKeycap&&kind!=NativePromptKind::InlineKeycap&&kind!=NativePromptKind::TitleText&&kind!=NativePromptKind::MouseButton&&kind!=NativePromptKind::ControllerButton)||
        (kind!=NativePromptKind::MouseMove&&key.empty()) || key.size() > 64 ||
        (kind==NativePromptKind::InlineKeycap&&width<=6.f)||
        (kind==NativePromptKind::MouseButton&&!MousePromptButton(key))||
        (kind==NativePromptKind::ControllerButton&&!IsControllerPromptToken(key)&&!tutorial::FindDiagram(key))) return;
    std::lock_guard lock(prompt_lock);
    for (const auto& prompt : pending_prompts)
        if (prompt.x == x && prompt.y == y && prompt.width == width && prompt.height == height && prompt.key == key && prompt.kind == kind) return;
    if (pending_prompts.size() < 128) pending_prompts.push_back({x, y, width, height, std::min(alpha, 1.f), std::move(key), kind, press});
}

uint64_t CaptureNativePromptFrame() {
    std::lock_guard lock(prompt_lock);
    NativePromptFrame frame;
    frame.id = ++next_prompt_frame;
    frame.prompts.swap(pending_prompts);
    frame.header_alpha = pending_header_alpha;
    pending_header_alpha = 0;
    // Overflow drops a whole old frame. Its ID will resolve to empty, never to
    // another frame's prompts. Empty frames are captured too.
    if (prompt_frames.size() == kPromptFrames) prompt_frames.pop_front();
    prompt_frames.push_back(std::move(frame));
    return next_prompt_frame;
}

void BeginNativePromptFrame(uint64_t id) {
    std::lock_guard lock(prompt_lock);
    drawing_prompts = {};
    while (!prompt_frames.empty() && prompt_frames.front().id <= id) {
        if (prompt_frames.front().id == id) drawing_prompts = std::move(prompt_frames.front());
        prompt_frames.pop_front();
    }
}

void SetNativeOptionsVisible(bool visible, bool mainMenu) {
    std::lock_guard lock(app::UiLock());
    if (visible == native_visible) return;
    native_visible = visible;
    if (!visible) FinishClose();
}
bool PreviewPcSettings(int selected_page, bool mainMenu) {
    std::lock_guard lock(app::UiLock());
    if (!native_visible || selected_page < 0 || selected_page == 2 || selected_page > 5) return false;
    const auto state=GetNativeOptionsState();
    if(selected_page==5&&(mainMenu||state.main_menu||!state.active||!state.ready||!GetCampaignCheats().player))return false;
    if(opened)return page==selected_page&&main_menu==mainMenu;
    const bool changed=!browse_preview||page!=selected_page||main_menu!=mainMenu;
    const bool needs_native=selected_page!=4;
    draft = ReadGraphics(); controls = GetInputPreferences();
    main_menu = mainMenu;page = selected_page;
    if(changed){status.clear();status_error=false;graphics_section=4;}
    focus_first=false;browse_preview=true;
    native_bound=needs_native;native_generation=needs_native?state.generation:0;native_request=0;
    native_phase=NativePhase::Idle;close_after_restore=false;
    native_ready=!needs_native||(state.active&&state.ready&&!state.pending&&!state.suspended);
    if(needs_native&&native_ready)native_draft=previous_native=state.values;
    return true;
}
bool ActivatePcSettings(bool pointer){
    std::lock_guard lock(app::UiLock());
    if(!native_visible||!browse_preview||opened||pc_suspended)return false;
    if(!PreviewPcSettings(page,main_menu)||!native_ready)return false;
#ifndef _WIN32
    if (page == 0) resolutions.clear(); // Refresh the SDL host list on each edit.
#endif
    opening_release=!pointer;opened_at=app::HostTicks();focus_first=!pointer;
    // The native click arrives before ImGui's next NewFrame. Remove the prior
    // preview's input flags now so that same click can hit its real control.
    if(pointer&&ImGui::GetCurrentContext()) {
        auto* owner=ImGui::FindWindowByName("Condemned Options");
        for(auto* window:GImGui->Windows) {
            for(auto* parent=window;parent;parent=parent->ParentWindow) {
                if(parent==owner) {window->Flags&=~ImGuiWindowFlags_NoInputs;break;}
            }
        }
    }
    opened=true;SetSettingsMenuOpen(true);
    SetSettingsMenuMousePassthrough(true);
    LOGR("settings menu: PC page editing page=%d main=%u pointer=%u",page,main_menu,pointer);
    return true;
}
bool OpenPcSettings(int selected_page,bool mainMenu){
    std::lock_guard lock(app::UiLock());
    return !opened&&PreviewPcSettings(selected_page,mainMenu)&&ActivatePcSettings(false);
}
bool ActivatePcSettingsAt(float x,float y){
    std::lock_guard lock(app::UiLock());
    if(!std::isfinite(x)||!std::isfinite(y))return false;
    x-=main_menu?44.f:0.f;y-=main_menu?-10.f:0.f;
    return x>=170&&x<830&&y>=200&&y<580&&ActivatePcSettings(true);
}
bool PcSettingsOpen() { std::lock_guard lock(app::UiLock()); return opened; }
bool PcSettingsDrawReady() {
    std::lock_guard lock(app::UiLock());
    return (opened||browse_preview) && !pc_suspended;
}
bool SettingsMenuDrawReady() { return PcSettingsDrawReady(); }
void SetPcSettingsSuspended(bool suspended) {
    std::lock_guard lock(app::UiLock());
    if ((!opened&&!browse_preview) || pc_suspended == suspended) return;
    pc_suspended = suspended;
    // Resume also waits for the native dialog's closing press to release.
    if (!suspended&&opened) opening_release = true;
    else { ReleaseSettingsPopups(); save_confirmation.reset(); }
    EndBinding(); SetSettingsMenuOpen(opened&&!suspended);
    SetSettingsMenuMousePassthrough(opened&&!suspended);
    if (suspended && ImGui::GetCurrentContext()) GamepadNavigation();
}
bool ClosePcSettingsForNativeMenu(bool hovering) {
    std::lock_guard lock(app::UiLock());
    if (!opened || pc_suspended || opening_release || preview || native_phase!=NativePhase::Idle || binding >= 0 || save_confirmation || (page==4&&GetNativeSavesState().pending)) return false;
    if (hovering) {
        // Crossing the native category strip must not discard an edited draft
        // or end a control drag. Explicit category clicks retain Back behavior.
        if (ImGui::GetCurrentContext() && (ImGui::IsAnyItemActive() || ImGui::IsAnyMouseDown())) return false;
        const auto live_controls = GetInputPreferences();
        if (draft != ReadGraphics() || controls.sensitivity != live_controls.sensitivity ||
            controls.invert_y != live_controls.invert_y || controls.auto_aim != live_controls.auto_aim ||
            controls.wheel_walk_speed != live_controls.wheel_walk_speed ||
            controls.controller_prompts != live_controls.controller_prompts ||
            controls.fist_upgrades_visible != live_controls.fist_upgrades_visible ||
            !std::equal(controls.bindings.begin(),controls.bindings.end(),live_controls.bindings.begin(),
                [](const auto& a,const auto& b){return a.primary==b.primary&&a.alternate==b.alternate;})) return false;
        if (native_bound) {
            const auto native = GetNativeOptionsState();
            if (!native.active || !native.ready || native.pending || native.suspended ||
                native.generation != native_generation || native_draft != native.values) return false;
        }
    }
    Close();
    return true;
}
bool PrepareNativeSaveLoad() {
    std::lock_guard lock(app::UiLock());
    if (!opened || page != 4 || pc_suspended || opening_release || preview ||
        native_phase != NativePhase::Idle || binding >= 0 || save_confirmation) return false;
    // The native load command owns the following Options exit/confirmation.
    // Do not recreate a browse preview while that exit animation runs.
    FinishClose();
    return true;
}
void SettingsWindow(void* window) {
    resolutions.clear();
    host_window = static_cast<app::HostWindow>(window); InputWindow(window);
#ifdef _WIN32
    wchar_t executable[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr,executable,MAX_PATH)) {
        const auto directory = std::filesystem::path(executable).parent_path() / "fonts";
        auto load = [&](const char* name) -> ImFont* {
            const auto path = directory/name;
            if (!std::filesystem::exists(path)) return nullptr;
            const auto utf8 = path.u8string();
            return ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()),24.f);
        };
        font=load("MiramontePro.ttf"); bold_font=load("MiramonteProBold.ttf");
    }
    wchar_t directory[MAX_PATH]{};
    if (!font && GetWindowsDirectoryW(directory, MAX_PATH)) {
        auto path = std::filesystem::path(directory) / "Fonts" / "Candara.ttf";
        // The installed humanist face keeps the title's proportions without distributing a system font.
        if (std::filesystem::exists(path)) font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.string().c_str(), 24.f);
    }
#else
    const auto directory=app::ExeDir()/"fonts";
    auto load=[&](const char* name)->ImFont* {
        const auto path=directory/name;
        return std::filesystem::is_regular_file(path)?ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(),24.f):nullptr;
    };
    font=load("MiramontePro.ttf");bold_font=load("MiramonteProBold.ttf");
#endif
    if (app::RussianInstalled()) {
        const auto path = (app::RussianPack() / "Roboto-Medium.ttf").u8string();
        static const ImWchar ranges[] = {0x20,0xff, 0x400,0x45f, 0x2010,0x2026, 0x2116,0x2116, 0};
        auto& io = ImGui::GetIO();
        if (auto* ru = io.Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()), 24.f, nullptr, ranges))
            io.FontDefault = font = bold_font = ru;
    }
}
void FinalizeSettingsFonts() { InstallControllerPromptArt(); }
bool SettingsMessage(void* window, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result) {
    bool handled = KeyboardMessage(window, message, key, flags, result);
    std::lock_guard lock(app::UiLock());
#ifdef _WIN32
    if (message == WM_DISPLAYCHANGE || (message == WM_MOVE && !resolutions.empty() &&
        MonitorFromWindow(host_window, MONITOR_DEFAULTTOPRIMARY) != resolution_monitor))
        resolutions.clear();
#endif
    if (message == WM_TIMER && key == kPreviewTimer) {
        CheckDisplayPreview();
        if (result) *result = 0;
        return true;
    }
    // Focus loss releases input, but queued keycaps still belong to native
    // frames in flight; dropping them briefly exposes the covered Xbox glyphs.
    if (message == WM_KILLFOCUS && binding >= 0) EndBinding();
    if (message == WM_DESTROY) { ClearNativePromptFrames(); FinishClose(); native_visible = false; host_window = nullptr; }
    return handled;
}
void DrawSettingsMenu(double fps) {
    if (diag::Enabled()) {
        static std::optional<Graphics> previous;
        static DiagnosticFrameWindow timing;
        static bool previous_focus=false;
        const auto current=ReadGraphics();
        const auto& io=ImGui::GetIO();
        if (!previous || current!=*previous || previous_focus!=io.AppFocusLost) {
            LOGR("performance settings: cap=%u vsync=%d mode=%d size=%ux%u render=%u%% msaa=%u aniso=%u ao=%d hdr=%d aspect=%d focus_lost=%d (UI intervals, not GPU timings)",
                 current.cap,int(current.vsync),int(current.mode),current.width,current.height,current.scale,
                 current.msaa,current.aniso,current.ambient_occlusion,int(current.hdr),int(current.aspect),int(io.AppFocusLost));
            previous=current;
            previous_focus=io.AppFocusLost;
            timing={};
        }
        if (timing.Add(io.DeltaTime,current.cap)) {
            LOGR("performance interval: seconds=%.3f frames=%u mean_ms=%.3f max_ms=%.3f over_target_10pct=%u over_25ms=%u over_50ms=%u cap=%u focus_lost=%d options=%d native_menu=%d display=%.0fx%.0f",
                 timing.seconds,timing.frames,timing.seconds*1000/timing.frames,timing.worst_ms,
                 timing.over_target,timing.over_25ms,timing.over_50ms,current.cap,int(io.AppFocusLost),int(opened),int(native_visible),io.DisplaySize.x,io.DisplaySize.y);
            timing={};
        }
    }
    RefreshVideoCursor(); // FMVs can stop the native menu/player callbacks.
    PumpNativeOptions();
    if(TakeNativeLoadCover()) {
        const auto size=ImGui::GetIO().DisplaySize;
        auto* draw=ImGui::GetForegroundDrawList();
        draw->AddRectFilled({0,0},size,IM_COL32(0,0,0,255));
        ImFont* face=font?font:ImGui::GetFont();
        constexpr float height=28.f;
        const auto text=face->CalcTextSizeA(height,FLT_MAX,0,UiText("Loading..."));
        draw->AddText(face,height,{(size.x-text.x)*.5f,(size.y-text.y)*.5f},IM_COL32(184,212,222,255),UiText("Loading..."));
        return;
    }
    DrawMainMenuHeader();
    DrawNativePrompts();
    DrawSaveNotice();
    if (gShowFps) {
        // The platform NewFrame measures the interval between UI draws, including the
        // preceding presentation. This is frame time, not a GPU timer or 1/FPS.
        performance_history.Record(ImGui::GetIO().DeltaTime);
        if (font) ImGui::PushFont(font);
        ImGui::SetNextWindowPos({ImGui::GetIO().DisplaySize.x - 12.f, 12.f}, ImGuiCond_Always, {1, 0});
        ImGui::SetNextWindowBgAlpha(0.65f);
        ImGui::PushStyleColor(ImGuiCol_Text, {0.72f, 0.83f, 0.87f, 1});
        ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.04f, 0.10f, 0.13f, 1});
        ImGui::Begin("Frame rate", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::SetWindowFontScale(21.f / ImGui::GetFont()->FontSize);
        if (std::isfinite(fps) && fps > 0) localized_ui::Text("%.1f FPS", fps);
        else localized_ui::TextUnformatted("-- FPS");
        char label[64] = "-- ms";
        if (performance_history.count) {
            const auto cap = app::Get().fps_cap;
            if (cap > app::kFpsCapRefresh)
                std::snprintf(label, sizeof(label), "%.1f ms | target %.1f ms", performance_history.Latest(), 1000.0 / cap);
            else std::snprintf(label, sizeof(label), "%.1f ms | %s", performance_history.Latest(), cap ? "display refresh" : "uncapped");
        }
        ImGui::PlotLines("##Frame time", performance_history.times.data(), performance_history.count,
                         performance_history.count == int(performance_history.times.size()) ? performance_history.next : 0,
                         label, 0, 50, {260, 65});
        ImGui::End(); ImGui::PopStyleColor(2);
        if (font) ImGui::PopFont();
    } else performance_history = {};
    if ((!opened&&!browse_preview) || pc_suspended) return;
    const auto cheats=page==5?GetCampaignCheats():CampaignCheats{};
    if(page==5&&(!cheats.player||main_menu)){FinishClose();return;}
    const bool drawing_preview=!opened;
    if(opened)GamepadNavigation();
    if (!PcSettingsDrawReady()) return;
    bool release_frame = false;
    // The Enter/click/controller press that selected the native category must
    // release before it can activate a PC control, including held-key repeat.
    if (opening_release) {
        bool held = app::HostTicks()-opened_at<kOpeningDelayMs || ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
            (SettingsMenuPad().buttons & (input::kA | input::kB));
        for (const auto key : {ImGuiKey_Enter,ImGuiKey_E,ImGuiKey_Space,ImGuiKey_3,ImGuiKey_Keypad1,
                               ImGuiKey_Escape,ImGuiKey_Backspace,ImGuiKey_GamepadFaceDown,ImGuiKey_GamepadFaceRight})
            held |= ImGui::IsKeyDown(key);
        if (!held) { opening_release = false; release_frame = true; }
    }
    CheckDisplayPreview();
    const bool right_back = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    const bool key_back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                          ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    if (opened && !opening_release && !release_frame && binding < 0 && !preview && !save_confirmation && native_phase==NativePhase::Idle && (key_back || right_back)) {
        Close(); return;
    }
    ImGuiIO& io = ImGui::GetIO();
    const auto safe = app::GuestViewport(io.DisplaySize.x, io.DisplaySize.y);
    float scale = std::min(safe.width / 1280.f, safe.height / 720.f);
    ImVec2 origin{safe.x, safe.y};
    if (main_menu) { origin.x += 44 * scale; origin.y -= 10 * scale; }
    auto point = [&](float x, float y) { return ImVec2(origin.x + x * scale, origin.y + y * scale); };
    ImGui::SetNextWindowPos({0, 0}); ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8 * scale, 4 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10 * scale, 7 * scale});
    const std::pair<ImGuiCol, ImVec4> colors[] = {
        {ImGuiCol_Text, {0.72f, 0.83f, 0.87f, 1}}, {ImGuiCol_WindowBg, {0.04f, 0.10f, 0.13f, 1}},
        {ImGuiCol_ChildBg, {0, 0, 0, 0}}, {ImGuiCol_PopupBg, {0.07f, 0.16f, 0.20f, 1}},
        {ImGuiCol_Button, {0.10f, 0.24f, 0.30f, 1}}, {ImGuiCol_ButtonHovered, {0.26f, 0.48f, 0.55f, 1}},
        {ImGuiCol_ButtonActive, {0.39f, 0.61f, 0.66f, 1}}, {ImGuiCol_FrameBg, {0.08f, 0.21f, 0.26f, 1}},
        {ImGuiCol_FrameBgHovered, {0.22f, 0.41f, 0.47f, 1}}, {ImGuiCol_FrameBgActive, {0.28f, 0.49f, 0.55f, 1}},
        {ImGuiCol_SliderGrab, {0.58f, 0.75f, 0.78f, 1}}, {ImGuiCol_SliderGrabActive, {0.77f, 0.90f, 0.91f, 1}},
        {ImGuiCol_CheckMark, {0.77f, 0.90f, 0.91f, 1}}, {ImGuiCol_Header, {0.10f, 0.24f, 0.30f, 1}},
        {ImGuiCol_TableHeaderBg, {0.08f, 0.19f, 0.24f, 1}},
    };
    for (auto [id, color] : colors) ImGui::PushStyleColor(id, color);
    if (font) ImGui::PushFont(font);
    ImGui::Begin("Condemned Options", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                 (drawing_preview?(ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing):ImGuiWindowFlags_None));
    ImGui::SetWindowFontScale(scale);
    auto* draw = ImGui::GetWindowDrawList();
    const char* pages[] = {"Graphics", "Controls", "", "Audio", "Saves", "Cheats"};
    ScreenText(draw,point(148,133),pages[page],font,48*scale);
    if(drawing_preview)ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha,1.f);
    ImGui::BeginDisabled(!opened || preview || binding >= 0 || save_confirmation || native_phase!=NativePhase::Idle || opening_release || release_frame);
    ImGui::SetCursorScreenPos(point(170, 200));
    ImGui::BeginChild("option body", {660 * scale, 380 * scale}, ImGuiChildFlags_NavFlattened,
                      (page==1?ImGuiWindowFlags_AlwaysVerticalScrollbar:ImGuiWindowFlags_None)|
                      (drawing_preview?(ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoFocusOnAppearing):ImGuiWindowFlags_None));
    // Child and popup fonts already inherit their immediate parent's scale.
    ImGui::SetWindowFontScale(1.f);
    if(native_bound&&!native_ready)localized_ui::TextWrapped("Reading game settings. You can select another category or go Back.");
    else switch (page) {
    case 0: GraphicsPage(scale); break;
    case 1: ControlsPage(scale); break;
    case 3: AudioPage(scale); break;
    case 4: SavesPage(scale); break;
    case 5: CheatsPage(scale,cheats); break;
    }
    ImGui::EndChild();
    if(!drawing_preview){
    ImGui::SetCursorScreenPos(point(170, 656));
    if(page==4){
        const auto catalog=GetNativeSavesState();ImGui::BeginDisabled(!CanLoadSave(catalog));
        if(Button("Load selected",{240*scale,36*scale}))LoadSelectedSave();
        ImGui::EndDisabled();
        if(!main_menu){ImGui::SameLine();ImGui::BeginDisabled(!CanSaveCurrent(catalog));
            if(Button("Save now",{240*scale,36*scale}))SaveCurrent();
            ImGui::EndDisabled();}
        ImGui::SetCursorScreenPos(point(680,656));ImGui::BeginDisabled(!CanDeleteSave(catalog));
        if(Button("Delete selected",{240*scale,36*scale}))DeleteSelectedSave();
        ImGui::EndDisabled();
    }else if(page!=5){
    if (Button("Apply", {192 * scale, 36 * scale})) Apply();
    ImGui::SameLine();
    // Native controller defaults include unexposed fields; reset only known PC defaults.
    if (Button(page==1?"Reset PC controls":"Reset page", {(page==1?250:192) * scale, 36 * scale})) {
        if (page == 0) ResetGraphicsSection();
        else if (page == 1) controls=DefaultInputPreferences();
        else if (page == 3) {draft.audio_output = audio::kOutputAuto;native_draft.sound_fx=native_draft.music=.75;native_draft.speech=1;}
        status = page==1?"PC control defaults selected. Apply to save.":"Defaults selected. Apply to save."; status_error = false;
    }
    }
    ImGui::SetCursorScreenPos(point(955,656));
    ImGui::BeginDisabled(page==4&&GetNativeSavesState().pending);
    if (Button("Back", {192 * scale, 36 * scale})) Close();
    ImGui::EndDisabled();
    }
    ImGui::EndDisabled();
    if(drawing_preview)ImGui::PopStyleVar();
    if(opened&&native_phase==NativePhase::Recovery){ImGui::SetCursorScreenPos(point(540,656));if(Button("Retry",{192*scale,36*scale}))RestoreNative();}
    if(opened) {
        ImGui::SetCursorScreenPos(point(170,592));
        ImGui::SetWindowFontScale(18*scale/ImGui::GetFont()->FontSize);
        if (ActivePromptDevice() == PromptDevice::Controller) {
            const auto family = GetPromptState().family;
            localized_ui::Text("D-pad / left stick: move or adjust    %s: select / edit    %s: back",
                        ControllerSelectName(family), ControllerBackName(family));
        } else localized_ui::TextUnformatted("Arrow keys: move or adjust    Enter: select / edit    Esc: back");
        ImGui::SetWindowFontScale(scale);
    }
    const char* hints[] = {"Adjust your graphics settings", "Adjust your controller, keyboard and mouse", "", "Adjust volume and speaker layout", "Choose a save to load", "Single-player campaign only"};
    const auto translated_message=UiDisplayText(status.empty() ? hints[page] : status.c_str());
    const char* message=translated_message.c_str();
    auto* face=font ? font : ImGui::GetFont();
    float message_size=22*scale;
    ImVec2 extent=face->CalcTextSizeA(message_size,10000,0,message);
    if (extent.x > 1100*scale) { message_size *= 1100*scale/extent.x; extent=face->CalcTextSizeA(message_size,10000,0,message); }
    if(opened)ScreenText(draw,{point(640,622).x-extent.x*.5f,point(640,622).y},message,face,message_size);
    if (preview || binding >= 0 || save_confirmation) ImGui::OpenPopup("Confirm option");
    ImGui::SetNextWindowPos(point(640, 335), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({580 * scale, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {20 * scale, 18 * scale});
    if (ImGui::BeginPopupModal("Confirm option", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetWindowFontScale(1.f);
        if (preview) {
            auto remaining = preview_deadline > app::HostTicks() ? (preview_deadline - app::HostTicks() + 999) / 1000 : 0;
            localized_ui::Text("Keep these display settings? Reverting in %llu seconds.", (unsigned long long)remaining);
            const bool output_pending = draft.renderer != gpu::ActiveRenderer() ||
                draft.hdr != (gpu::GetHdrStatus().state == gpu::HdrState::Active);
            if (output_pending) localized_ui::TextWrapped("Waiting for the display change. Settings have not been saved.");
            ImGui::BeginDisabled(output_pending);
            if (Button("Keep changes", {250 * scale, 42 * scale}) && KeepPreview()) ImGui::CloseCurrentPopup();
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (Button("Revert", {250 * scale, 42 * scale}) || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                RevertPreview(); ImGui::CloseCurrentPopup();
            }
        } else if (binding >= 0) {
            localized_ui::Text("Bind: %s", InputActionName(InputAction(binding)));
            localized_ui::TextWrapped("Press a key or mouse button. Delete clears this slot. Escape or controller %s cancels.",
                               ControllerBackName(GetPromptState().family));
            // Keyboard input belongs to the binding; pointer and controller can use modal actions.
            const bool cancel_pressed=localized_ui::Button("Cancel binding", {250 * scale, 42 * scale});
            const bool cancel = (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ||
                (cancel_pressed && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown,false));
            ImGui::SameLine();
            const bool clear_pressed=localized_ui::Button("Clear binding", {250 * scale, 42 * scale});
            const bool clear = (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ||
                (clear_pressed && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown,false));
            const uint32_t key = TakeSettingsKey();
            if (cancel || key == VK_ESCAPE || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight)) {
                EndBinding(); ImGui::CloseCurrentPopup();
            } else if (clear || key == VK_DELETE || (key && IsBindableKey(key))) {
                auto& target = binding_slot ? controls.bindings[size_t(binding)].alternate : controls.bindings[size_t(binding)].primary;
                target = clear || key == VK_DELETE ? 0 : key;
                // Hidden legacy actions must not reserve a newly assigned key.
                if (target) for (auto action : {InputAction::LeanLeft,InputAction::LeanRight}) {
                    auto& hidden=controls.bindings[size_t(action)];
                    if (hidden.primary==target) hidden.primary=0;
                    if (hidden.alternate==target) hidden.alternate=0;
                }
                EndBinding(); ImGui::CloseCurrentPopup();
            }
        } else if(save_confirmation) {
            const bool deleting=save_confirmation->deleting;
            localized_ui::TextWrapped(deleting?"Delete %s?":"Load %s?",save_confirmation->entry.label.c_str());
            if(deleting&&!save_confirmation->entry.detail.empty())localized_ui::TextWrapped("%s",save_confirmation->entry.detail.c_str());
            localized_ui::TextWrapped(deleting?"This archived save will be permanently deleted.":"Current progress that has not been saved will be lost.");
            if(Button(deleting?"Cancel delete":"Cancel load",{250*scale,42*scale})||ImGui::IsKeyPressed(ImGuiKey_Escape)||
               ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight)||ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                save_confirmation.reset();ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemDefaultFocus();ImGui::SameLine();
            if(Button(deleting?"Delete save":"Load save",{250*scale,42*scale})){ConfirmSaveLoad();ImGui::CloseCurrentPopup();}
        } else ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::End();
    if (font) ImGui::PopFont();
    ImGui::PopStyleColor(int(std::size(colors))); ImGui::PopStyleVar(4);
}
} // namespace condemned2
