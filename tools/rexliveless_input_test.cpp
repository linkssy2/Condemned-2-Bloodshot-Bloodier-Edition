#include <cassert>
#include <cstdio>
#include <imgui.h>
#include <SDL3/SDL_gamepad.h>
#include "../third_party/rexliveless/src/input.h"
#include "../src/common/rexliveless.h"
#include "../src/common/guide_input_release.h"
#include "app/app.h"
#include "app/host_window.h"
#include "core/input.h"
#include <rexglue_guide/guide.h>

// The real title message adapter, with unrelated host/render services isolated.
namespace {
unsigned message_calls = 0;
uint32_t seen_message = 0;
uintptr_t seen_key = 0;
intptr_t seen_flags = 0;
bool message_handled = false;
std::function<std::string(std::string_view)> translate;
}
namespace condemned2 {
void SettingsWindow(void*) {}
void FinalizeSettingsFonts() {}
bool SettingsMessage(void*, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result) {
    ++message_calls; seen_message = message; seen_key = key; seen_flags = flags;
    if (result) *result = 37;
    return message_handled;
}
void DrawSettingsMenu(double) {}
void SetGuideInputOpen(bool) {}
void SetPcSettingsSuspended(bool) {}
void KeyboardPad(int, input::Pad&) {}
}
namespace app {
Settings& Get(){static Settings settings;return settings;}
uint32_t ResolveLanguage(uint32_t value){return value?value:kEnglish;}
std::recursive_mutex& UiLock() { static std::recursive_mutex mutex; return mutex; }
void* Window() { return nullptr; }
#ifndef _WIN32
HostWindow FocusedWindow() { return nullptr; }
bool Minimized(HostWindow) { return false; }
#endif
}
namespace input { Pad PollController(int) { return {}; } }
namespace gpu {
uint64_t CreateUiTexture(uint32_t, uint32_t, const uint8_t*) { return 0; }
void DestroyUiTexture(uint64_t) {}
}
namespace rexglue_guide {
void ConfigureFonts(ImFontAtlas*) {}
void Install(rex::ui::IUISystem&, Config config) { translate=config.translate; }
void Shutdown() {}
bool IsOpen() { return false; }
namespace guest { void InstallExports() {} void Shutdown() {} }
namespace live { bool Online() { return false; } }
}

using namespace rexglue_guide;

int main() {
  condemned2::InitializeRexLiveless({});
  assert(translate);
  for(auto language:{app::kSpanish,app::kFrench,app::kItalian}){
    app::Get().language=language;
    assert(translate("Friends")!="Friends");
    assert(translate("PlayerName%123")=="PlayerName%123");
  }
  app::Get().language=app::kEnglish;assert(translate("Friends")=="Friends");
  condemned2::ShutdownRexLiveless();
    for (const uint32_t message : {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP}) {
        for (const intptr_t flags : {intptr_t(0), intptr_t(1) << 30}) {
            intptr_t result = -1;
            const unsigned before = message_calls;
            assert(condemned2::RexLivelessMessage(nullptr, message, VK_F10, flags, &result));
            assert(result == 0 && message_calls == before + 1);
            assert(seen_message == message && seen_key == VK_F10 && seen_flags == flags);
            assert(condemned2::RexLivelessMessage(nullptr, message, VK_F10, flags, nullptr));
        }
    }
    for (const uint32_t message : {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP, WM_TIMER}) {
        intptr_t result = -1;
        // Enter after F10 and ordinary system shortcuts keep the downstream result.
        message_handled = false;
        assert(!condemned2::RexLivelessMessage(nullptr, message, VK_RETURN, 0, &result));
        assert(result == 37);
        message_handled = true;
        assert(condemned2::RexLivelessMessage(nullptr, message, VK_RETURN, 0, &result));
        assert(result == 37);
    }
    message_handled = false;
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280, 720};
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    Input input;
    auto frame = [&](int controller = -1) {
        ImGui::NewFrame();
        const auto result = input.Poll(io.DeltaTime, false, controller);
        ImGui::EndFrame();
        return result;
    };

    ObservePad(0, 0, 0, 0, 0, 0, 0);
    assert(!frame().pad_held);
    ObservePad(2, 0x0400, 0, 0, 0, 0, 1);
    auto nav = frame();
    assert(nav.guide_from == 2 && nav.pad_held);
    assert(nav.pad_style.family == PadFamily::kPlayStation);
    assert(frame().guide_from == -1);
    ObservePad(2, 0, 0, 0, 0, 0, 1);
    assert(!frame().pad_held);

    ObservePad(0, 0x1000, 0, 0, 0, 0, 0);
    assert(frame().accept);
    assert(!frame().accept);
    ObservePad(0, 0, 0, 0, 0, 0, 0);
    assert(!frame().pad_held);

    io.AddKeyEvent(ImGuiKey_Escape, true);
    nav = frame();
    assert(nav.back && nav.pad_held);
    nav = frame();
    assert(!nav.back && nav.pad_held);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    assert(!frame().pad_held);

    ObservePad(0, 0x1000, 0, 0, 0, 0, 0);
    ObservePad(1, 0x2000, 0, 0, 0, 0, 2);
    ObservePad(3, 0x1000, 0, 0, 0, 0, 0);
    nav = frame(1);
    assert(nav.back && !nav.accept);
    assert(nav.pad_style.family == PadFamily::kSwitch);
    assert(nav.pad_style.face_labels[0] == SDL_GAMEPAD_BUTTON_LABEL_B);
    assert(nav.pad_style.face_labels[1] == SDL_GAMEPAD_BUTTON_LABEL_A);
    ObservePad(0, 0, 0, 0, 0, 0, 0);
    ObservePad(1, 0, 0, 0, 0, 0, 2);
    ObservePad(3, 0, 0, 0, 0, 0, 0);
    assert(!frame().pad_held);

    ObservePad(-1, 0xffff, 255, 255, 32767, 32767, 0);
    ObservePad(4, 0xffff, 255, 255, 32767, 32767, 0);
    assert(!frame().pad_held);
    // Lost Alt release after task switching must not hold the Guide drain forever.
    io.AddKeyEvent(ImGuiKey_LeftAlt, true);
    io.AddKeyEvent(ImGuiMod_Alt, true);
    assert(frame().pad_held);
    condemned2::ReleaseStaleGuideAltKeys(true, false);
    assert(frame().pad_held); // A physically held modifier stays held.
    condemned2::ReleaseStaleGuideAltKeys(false, false);
    assert(!frame().pad_held && !io.KeyAlt);
    io.AddKeyEvent(ImGuiKey_RightAlt, true);
    io.AddKeyEvent(ImGuiMod_Alt, true);
    assert(frame().pad_held);
    condemned2::ReleaseStaleGuideAltKeys(false, true);
    assert(frame().pad_held);
    condemned2::ReleaseStaleGuideAltKeys(false, false);
    assert(!frame().pad_held && !io.KeyAlt);
    io.AddKeyEvent(ImGuiKey_F10, true);
    assert(frame().pad_held);
    condemned2::ReleaseStaleGuideAltKeys(false, false);
    assert(frame().pad_held); // Closing-key release protection is preserved.
    io.AddKeyEvent(ImGuiKey_F10, false);
    assert(!frame().pad_held);
    ImGui::DestroyContext();
    std::puts("Guide input: F10 normal/system press/release routing, controller ownership, one press, keyboard release and invalid ports passed.");
}
