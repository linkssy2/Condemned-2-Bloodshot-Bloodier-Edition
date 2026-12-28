#include "rexliveless.h"
#include "input.h"
#include "settings_menu.h"
#include "ui_text.h"
#include "guide_input_release.h"
#include "app/app.h"
#include "app/host_events.h"
#include "app/host_window.h"
#include "core/input.h"
#include "gpu/backend.h"
#include <atomic>
#include <rex/ui/ui_system.h>
#include <rexglue_guide/guide.h>
#include "../../third_party/rexliveless/src/guest.h"
#include "../../third_party/rexliveless/src/live.h"
#include "../../third_party/rexliveless/src/input.h"

namespace condemned2 {
namespace {
rex::ui::IUISystem ui;
std::atomic<bool> input_held{false};
bool installed = false;

void Observe(int port, const input::Pad& pad) {
    rexglue_guide::ObservePad(port, pad.buttons, pad.left_trigger, pad.right_trigger,
                            pad.lx, pad.ly, int(ControllerPromptFamily(pad.family)));
}
}

void RexLivelessWindow(void* window) {
    SettingsWindow(window);
    auto* atlas = ImGui::GetIO().Fonts;
    const int first_guide_font = atlas->ConfigData.Size;
    rexglue_guide::ConfigureFonts(atlas);
    if (app::RussianInstalled()) {
        static const ImWchar cyrillic[] = {0x400,0x45f, 0x2116,0x2116, 0};
        const auto path = (app::RussianPack() / "Roboto-Medium.ttf").u8string();
        const int end = atlas->ConfigData.Size;
        for (int i = first_guide_font; i < end; ++i) {
            ImFontConfig config;
            config.MergeMode = true;
            config.DstFont = atlas->ConfigData[i].DstFont;
            atlas->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()),
                                      atlas->ConfigData[i].SizePixels, &config, cyrillic);
        }
    }
    // Adding Guide fonts invalidates the atlas; install color sprites last.
    FinalizeSettingsFonts();
}

void InitializeRexLiveless(const std::filesystem::path& data_dir) {
    std::lock_guard lock(app::UiLock());
    if (installed) return;
    rexglue_guide::Config config;
    config.translate=[](std::string_view text){return UiDisplayText(text);};
    config.title_name = "Condemned 2: Bloodshot";
    config.data_dir = data_dir / "rexliveless";
    config.sign_in_at_startup = [] { return false; };
    config.create_texture = [](uint32_t width, uint32_t height, const uint8_t* rgba) {
        return ImTextureID(gpu::CreateUiTexture(width, height, rgba));
    };
    config.destroy_texture = [](ImTextureID texture) { gpu::DestroyUiTexture(uint64_t(texture)); };
    rexglue_guide::Install(ui, std::move(config));
    rexglue_guide::guest::InstallExports();
    installed = true;
}

bool RexLivelessMessage(void* window, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result) {
    // ImGui already received F10; consume system-key forms too so Windows cannot arm its menu.
    if (key == VK_F10 && (message == WM_KEYDOWN || message == WM_KEYUP ||
                         message == WM_SYSKEYDOWN || message == WM_SYSKEYUP)) {
        SettingsMessage(window, message, key, flags, result);
        if (result) *result = 0;
        return true;
    }
    return SettingsMessage(window, message, key, flags, result);
}

void DrawRexLiveless(double fps) {
    DrawSettingsMenu(fps);
    if (!installed) return;
#ifdef _WIN32
    ReleaseStaleGuideAltKeys((GetAsyncKeyState(VK_LMENU) & 0x8000) != 0,
                            (GetAsyncKeyState(VK_RMENU) & 0x8000) != 0);
#endif
    const auto window = static_cast<app::HostWindow>(app::Window());
    const bool focused = window && app::FocusedWindow() == window && !app::Minimized(window);
    for (int port = 0; port < app::kPorts; ++port)
        Observe(port, focused ? input::PollController(port) : input::Pad{});
    ui.Draw();
    const bool held = rexglue_guide::IsOpen();
    if (input_held.exchange(held) != held) {
        SetGuideInputOpen(held);
        SetPcSettingsSuspended(held);
    }
}

void RexLivelessPad(int port, input::Pad& pad) {
    std::lock_guard lock(app::UiLock());
    Observe(port, pad);
    KeyboardPad(port, pad);
}

bool RexLivelessInputHeld() { return input_held.load(); }
bool RexLivelessOnline() { return rexglue_guide::live::Online(); }

void ShutdownRexLiveless() {
    {
        std::lock_guard lock(app::UiLock());
        if (!installed) return;
        rexglue_guide::Shutdown();
        input_held = false;
        SetGuideInputOpen(false);
        installed = false;
    }
    rexglue_guide::guest::Shutdown();
}
}
