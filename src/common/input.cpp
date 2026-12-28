#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "app/host_window.h"
#include <imgui.h>
#include <toml++/toml.hpp>
#include <array>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <mutex>

#include "app/app.h"
#include "core/log.h"
#include "input.h"
#include "native_options.h"
#include "menu_cursor.h"
#include "../game/input_hooks.h"

namespace condemned2 {
namespace {
constexpr uint32_t kCaptureMessage = WM_APP + 0x362;
struct Key {
    bool down = false, pending = false, suppress = false;
    uint64_t minimum_until = 0;
};
std::array<Key, 256> keys;
app::HostWindow window = nullptr;
uint64_t window_thread = 0;
bool raw_ready = false, gameplay = false, melee = true;
bool tutorial = false;
uint32_t forensic_owner = 0;
uint32_t camera_owner = 0;
uint64_t forensic_seen = 0;
ForensicInputMode forensic_mode = ForensicInputMode::Questions;
uint32_t tool_movie = 0, tool_component = 0;
uint64_t tool_seen = 0, tool_release_time = 0;
MouseDelta tool_offset;
bool tool_mouse_owned = false;
uint32_t tool_release_component = 0, tool_release_selection = 0;
bool controller_interact = false, controller_interact_gate = true;
bool captured = false, released_cursor = false, capture_posted = false;
bool cursor_flag_owned = false;
bool cursor_in_client = false, cursor_overridden = false;
bool cursor_recheck = false;
bool fullscreen_video = false;
bool settings_open = false, capture_key = false;
bool guide_open = false;
bool settings_menu_mouse = false;
uint32_t captured_key = 0;
std::array<bool, 256> host_down{}, capture_ignore{}, close_ignore{};
std::array<bool, 256> gun_melee_press{};
enum class GunMeleePhase { Idle, Hook, Strike };
GunMeleePhase gun_melee_phase = GunMeleePhase::Idle;
uint32_t gun_melee_player = 0, gun_melee_weapon = 0;
uint64_t gun_melee_deadline = 0;
bool gun_melee_triggered = false;
std::array<bool, 256> save_movement{};
bool save_paused = false;
bool load_input_blocked = false;
SaveHotkey save_hotkey = SaveHotkey::None;
input::Pad settings_pad;
std::array<input::Pad, app::kPorts> previous_pads{};
std::array<bool, app::kPorts> pad_release_gate{};
MouseDelta motion;
bool antenna_active=false,antenna_mouse_owned=false;
MouseDelta antenna_motion,antenna_position;
std::array<MenuMouseEvent, 128> menu_events;
size_t menu_event_count = 0;
uint64_t menu_generation = 1, menu_sequence = 0;
bool menu_activity = false;
bool menu_position_valid = false;
int menu_x = 0, menu_y = 0, menu_width = 0, menu_height = 0;
uint8_t menu_buttons = 0;
std::array<uint16_t, 32> menu_pulses{};
size_t menu_pulse_head = 0, menu_pulse_count = 0;
enum class PulsePhase { Idle, Held, Gap };
PulsePhase menu_pulse_phase = PulsePhase::Idle;
uint16_t menu_pulse_buttons = 0;
uint64_t menu_pulse_until = 0;
uint32_t title_owner = 0;
uint64_t title_seen = 0;
bool title_consumed = false;
bool absolute_valid = false;
int32_t absolute_x = 0, absolute_y = 0;
InputPreferences preferences = DefaultInputPreferences();
constexpr int kWalkStrength = 12000, kFullStrength = 32767, kWalkIntervals = 5;
struct WheelWalk {
    uint32_t player = 0;
    int step = kWalkIntervals, remainder = 0;
} wheel_walk;
const auto initial_pad = []() -> std::string_view {
    const char* managed = std::getenv("RECOMPLAUNCHER");
    const char* pad = std::getenv("RECOMPLAUNCHER_PAD");
    if (managed && std::string_view(managed) == "1" && pad) {
        if (std::string_view(pad) == "playstation") return "playstation";
        if (std::string_view(pad) == "xbox") return "xbox";
    }
    return {};
}();
std::atomic<PromptDevice> prompt_device{initial_pad.empty() ? PromptDevice::KeyboardMouse : PromptDevice::Controller};
input::PadFamily prompt_family = initial_pad == "playstation" ? input::PadFamily::PlayStation : input::PadFamily::Xbox;
bool pointer_position_valid = false;
int pointer_x = 0, pointer_y = 0;

constexpr std::pair<int, uint16_t> aliases[] = {
    {VK_F1, input::kStart}, {VK_BACK, input::kB},
    {VK_UP, input::kDpadUp}, {VK_DOWN, input::kDpadDown},
    {VK_LEFT, input::kDpadLeft}, {VK_RIGHT, input::kDpadRight},
    {VK_NUMPAD0, input::kA}, {VK_NUMPAD1, input::kB},
    {VK_NUMPAD2, input::kX}, {VK_NUMPAD3, input::kY},
    {VK_NUMPAD4, input::kLeftShoulder}, {VK_NUMPAD6, input::kRightShoulder},
    {VK_NUMPAD7, input::kLeftThumb}, {VK_NUMPAD9, input::kRightThumb},
    {VK_NUMPAD5, input::kBack}, {VK_NUMPAD8, input::kStart},
};
struct ActionInfo { const char* key; const char* name; uint32_t primary, alternate; uint16_t button; };
// Shipped Profile/Inputs/Xenon/Buttons: evidence/input-xenon-default-bindings.json.
constexpr ActionInfo actions[] = {
    {"move_forward", "Move forward", 'W', 0, 0}, {"move_backward", "Move backward", 'S', 0, 0},
    {"move_left", "Move left", 'A', 0, 0}, {"move_right", "Move right", 'D', 0, 0},
    {"look_up", "Look / tool up", 'I', 0, 0}, {"look_down", "Look / tool down", 'K', 0, 0},
    {"look_left", "Look / tool left", 'J', 0, 0}, {"look_right", "Look / tool right", 'L', 0, 0},
    {"walk", "Walk", VK_CONTROL, 0, 0}, {"sprint", "Sprint", VK_SHIFT, 0, input::kLeftShoulder},
    {"interact", "Interact / use", 'E', 0, input::kA}, {"flashlight", "Flashlight", 'F', 0, input::kB},
    {"kick", "Kick", VK_SPACE, 0, input::kRightThumb}, {"hook", "Hook modifier", 'Q', 0, input::kLeftThumb},
    {"throw", "Throw", 'G', 0, input::kRightShoulder}, {"drop", "Drop weapon", 'B', VK_DOWN, input::kDpadDown},
    {"stun", "Stun gun", 'T', VK_UP, input::kDpadUp}, {"check_ammo", "Check health / ammo", 'H', 0, input::kY},
    {"forensics", "Forensic tools", 'R', 0, input::kX}, {"objectives", "Objectives", VK_TAB, 0, input::kBack},
    {"lean_left", "Lean left", VK_LEFT, 0, input::kDpadLeft}, {"lean_right", "Lean right", VK_RIGHT, 0, input::kDpadRight},
    {"primary_attack", "Left melee / gun fire", VK_LBUTTON, 0, 0},
    {"secondary_attack", "Right melee / gun aim", VK_RBUTTON, 0, 0},
    {"block", "Melee block", VK_MBUTTON, 0, 0},
    {"quick_save", "Quick Save", VK_F5, 0, 0},
    {"quick_load", "Quick Load", VK_F9, 0, 0},
    {"gun_melee", "Gun melee", 'V', 0, 0},
};
static_assert(std::size(actions) == kInputActionCount);

std::array<uint32_t,9> GpsPromptKeys(const InputPreferences& value) {
    constexpr std::array order{InputAction::MoveForward,InputAction::MoveBackward,
        InputAction::MoveLeft,InputAction::MoveRight,InputAction::LookUp,InputAction::LookDown,
        InputAction::Interact,InputAction::Throw,InputAction::Sprint};
    std::array<uint32_t,9> result{};
    for (size_t i=0;i<order.size();++i) {
        const auto& binding=value.bindings[size_t(order[i])];
        result[i]=binding.primary?binding.primary:binding.alternate;
    }
    return result;
}
// Writers already own UiLock. GPU readers only take this short copy lock,
// so there is no renderer -> UiLock path or reversed lock order.
std::mutex gps_prompt_mutex;
std::array<uint32_t,9> gps_prompt_keys=GpsPromptKeys(preferences);
ControllerPrompts controller_prompts=ControllerPrompts::Auto;
std::atomic<bool> fist_upgrades_visible{true};
input::PadFamily EffectivePromptFamily(input::PadFamily detected) {
    switch(controller_prompts) {
    case ControllerPrompts::Xbox: return input::PadFamily::Xbox;
    case ControllerPrompts::PlayStation: return input::PadFamily::PlayStation;
    case ControllerPrompts::Nintendo: return input::PadFamily::Nintendo;
    default: return detected;
    }
}
void PublishGpsPromptKeys() {
    const auto next=GpsPromptKeys(preferences);
    std::lock_guard lock(gps_prompt_mutex);
    gps_prompt_keys=next;
    controller_prompts=preferences.controller_prompts;
    fist_upgrades_visible.store(preferences.fist_upgrades_visible,std::memory_order_release);
}

bool TraceEnabled() {
    static const bool enabled = diag::Requested("C2_INPUT_TRACE");
    return enabled;
}
bool Trace() {
    static uint32_t count = 0;
    return TraceEnabled() && count++ < 256;
}
bool MouseKey(uint32_t key) {
    return key == VK_LBUTTON || key == VK_RBUTTON || key == VK_MBUTTON ||
           key == VK_XBUTTON1 || key == VK_XBUTTON2;
}
bool InteractKey(uint32_t key) {
    const auto& binding=preferences.bindings[size_t(InputAction::Interact)];
    return key&&(key==binding.primary||key==binding.alternate);
}
bool Mapped(uintptr_t key) {
    for (auto [code, button] : aliases) if (key == uintptr_t(code)) return true;
    for (const auto& binding : preferences.bindings)
        if (key && (key == binding.primary || key == binding.alternate)) return true;
    return (key >= 'A' && key <= 'Z') || (key >= '1' && key <= '3') ||
           key == VK_RETURN || key == VK_ESCAPE || key == VK_CONTROL || key == VK_SPACE;
}
uint32_t Blocked(bool mouse = false) {
    app::HostWindow active = static_cast<app::HostWindow>(app::Window());
    uint32_t reason = !active || app::FocusedWindow() != active ? 1 : 0;
    if (active && (app::Minimized(active) || !app::Visible(active))) reason |= 2;
    if (ImGui::GetCurrentContext() && (ImGui::GetIO().WantCaptureKeyboard ||
        (mouse && ImGui::GetIO().WantCaptureMouse))) reason |= 4;
    if (input::KeyboardPort() < 0) reason |= 8;
    if (settings_open) reason |= 16;
    if (NativeLoadPreparing()) reason |= 32;
    if (guide_open) reason |= 64;
    return reason;
}
bool ForensicQuestionsActive() { return forensic_owner && forensic_mode!=ForensicInputMode::Examine; }
bool ForensicAimingActive() { return forensic_owner && forensic_mode!=ForensicInputMode::Questions; }
bool AimKey(uint32_t key) {
    const auto& aim=preferences.bindings[size_t(InputAction::SecondaryAttack)];
    return key && (key==aim.primary || key==aim.alternate);
}
bool InteractAllowed() { return gameplay&&!tutorial&&!forensic_owner&&!tool_component&&!settings_open&&!antenna_active&&!(Blocked(true)&~8u); }
bool GunMeleeAllowed() { return gameplay&&!melee&&!tutorial&&!forensic_owner&&!camera_owner&&!tool_component&&!settings_open&&!antenna_active&&!save_paused&&!capture_key&&!released_cursor&&!Blocked(true); }
void TraceGunMelee(const char* event) {
    static unsigned reports=0;
    if (TraceEnabled() && reports++<64)
        LOGR("gun melee: %s player=%08X weapon=%08X phase=%u trigger=%u",event,
            gun_melee_player,gun_melee_weapon,unsigned(gun_melee_phase),gun_melee_triggered);
}
void ReleaseGunMeleeHold(const char* reason="cancel") {
    // Invalidate only this action. A rebound W/E/Space must remain usable by
    // fixed menu controls, and key-up must not revive an ineligible short tap.
    if (gun_melee_phase!=GunMeleePhase::Idle) TraceGunMelee(reason);
    gun_melee_press={};
    gun_melee_phase=GunMeleePhase::Idle;
    gun_melee_deadline=0;
    gun_melee_triggered=false;
}
bool SaveHotkeyAllowed() { return gameplay&&!tutorial&&!ForensicQuestionsActive()&&!tool_component&&!capture_key&&!released_cursor&&!antenna_active&&!Blocked(true); }
void ObserveSaveHotkey(uint32_t key, bool fresh) {
    if (!SaveHotkeyAllowed()) { save_hotkey = SaveHotkey::None; return; }
    if (!fresh || close_ignore[key] || keys[key].suppress || (MouseKey(key)&&!captured) || save_hotkey!=SaveHotkey::None) return;
    for (auto [action, hotkey] : {std::pair{InputAction::QuickSave,SaveHotkey::Save},
                                std::pair{InputAction::QuickLoad,SaveHotkey::Load}}) {
        const auto& binding = preferences.bindings[size_t(action)];
        if (key && (key==binding.primary || key==binding.alternate)) { save_hotkey=hotkey; return; }
    }
}
void ReleaseInteractHold() {
    controller_interact=false;controller_interact_gate=true;
    for(uint32_t key=1;key<keys.size();++key)if(InteractKey(key)) {
        keys[key]={};if(host_down[key])close_ignore[key]=true;
    }
}
void ReleaseForensicAim() {
    for(uint32_t key=1;key<keys.size();++key)if(AimKey(key)) {
        keys[key]={};if(host_down[key])close_ignore[key]=true;
    }
}
void ResetToolWheel() {
    tool_movie = tool_component = tool_release_component = tool_release_selection = 0;
    tool_offset = {};
    tool_mouse_owned = false;
}
void ClearMouse() {
    save_hotkey = SaveHotkey::None;
    wheel_walk.remainder = 0;
    motion = {};
    antenna_active=antenna_mouse_owned=false;antenna_motion=antenna_position={};
    ResetToolWheel();
    absolute_valid = false;
    for (uint32_t key = 0; key < keys.size(); ++key) if (MouseKey(key)) keys[key] = {};
}
void ResetMenuMouse() {
    menu_event_count = 0;
    menu_activity = false;
    ++menu_generation;
    menu_position_valid = false;
    menu_buttons = 0;
    menu_pulse_head = menu_pulse_count = 0;
    menu_pulse_phase = PulsePhase::Idle;
    menu_pulse_buttons = 0;
    for (uint32_t key = 0; key < host_down.size(); ++key)
        if (MouseKey(key) && host_down[key]) close_ignore[key] = true;
}
void ClearInput() { keys = {}; ReleaseGunMeleeHold(); save_movement = {}; save_paused = false; forensic_owner = 0; ClearMouse(); ResetMenuMouse(); }
void ReleaseContextInput() {
    ReleaseInteractHold();
    ClearInput();
    for (size_t key = 1; key < host_down.size(); ++key)
        if (host_down[key]) close_ignore[key] = true;
}
void ReleaseForensicInput() {
    if (ForensicQuestionsActive()) ReleaseContextInput();
    else { ReleaseInteractHold(); ReleaseForensicAim(); forensic_owner=0; }
}
void SyncForensicInput() {
    if (forensic_owner && (!gameplay || tutorial || settings_open || save_paused ||
        Blocked(true) || app::HostTicks() - forensic_seen > 250)) ReleaseForensicInput();
}
bool ToolWheelAllowed() {
    return gameplay && !tutorial && !ForensicQuestionsActive() && !settings_open && !released_cursor &&
        captured && !Blocked(true);
}
void SyncToolWheel() {
    if (tool_component && (!ToolWheelAllowed() || app::HostTicks() - tool_seen > 250)) {
        ReleaseContextInput();
    }
    if (tool_release_component && (!ToolWheelAllowed() || app::HostTicks() - tool_release_time > 250))
        tool_release_component = tool_release_selection = 0;
}
uint32_t ToolDirection() {
    if (std::hypot(tool_offset.x,tool_offset.y) < .25f) return 0;
    if (std::abs(tool_offset.x) > std::abs(tool_offset.y)) return tool_offset.x < 0 ? 2 : 3;
    return tool_offset.y < 0 ? 1 : 4;
}
void ObserveToolRelease(uint32_t key, bool down, bool was_down) {
    if (down || !was_down || !tool_component || !tool_mouse_owned || !ToolWheelAllowed() ||
        prompt_device.load(std::memory_order_relaxed) != PromptDevice::KeyboardMouse) return;
    const auto& binding = preferences.bindings[size_t(InputAction::Forensics)];
    if (!key || (key != binding.primary && key != binding.alternate)) return;
    // Releasing one of two held bindings does not release the native command.
    if ((binding.primary && host_down[binding.primary]) || (binding.alternate && host_down[binding.alternate])) return;
    tool_release_component = tool_component;
    tool_release_selection = ToolDirection();
    tool_release_time = app::HostTicks();
}
bool MenuMouseAllowed(bool pointer_events = false) {
    uint32_t blocked = Blocked(true);
    if (pointer_events && settings_open && settings_menu_mouse) blocked &= ~(4u | 16u);
    return !gameplay && !save_paused && !captured && !blocked;
}
bool HasMenuInput() {
    return menu_activity || menu_event_count || menu_buttons || menu_position_valid || menu_pulse_count || menu_pulse_phase != PulsePhase::Idle;
}
uint16_t PollMenuButton(uint64_t now) {
    if (!MenuMouseAllowed()) { if (HasMenuInput()) ResetMenuMouse(); return 0; }
    if (menu_pulse_phase == PulsePhase::Held) {
        if (now < menu_pulse_until) return menu_pulse_buttons;
        menu_pulse_phase = PulsePhase::Gap;
        menu_pulse_until = now + 50;
        return 0;
    }
    if (menu_pulse_phase == PulsePhase::Gap) {
        if (now < menu_pulse_until) return 0;
        menu_pulse_phase = PulsePhase::Idle;
    }
    if (!menu_pulse_count) return 0;
    menu_pulse_buttons = menu_pulses[menu_pulse_head];
    menu_pulse_head = (menu_pulse_head + 1) % menu_pulses.size();
    --menu_pulse_count;
    menu_pulse_phase = PulsePhase::Held;
    menu_pulse_until = now + 50;
    if (TraceEnabled() && title_consumed && menu_pulse_buttons == input::kStart) {
        static unsigned reports=0;
        if(reports++<8)LOGR("title input: Start delivered owner=%08X age=%llu",title_owner,
                           static_cast<unsigned long long>(now-title_seen));
    }
    return menu_pulse_buttons;
}
void QueueMenuMouse(MenuMouseKind kind, int x, int y, int delta = 0) {
    if (!MenuMouseAllowed(true)) {
        if (HasMenuInput()) ResetMenuMouse();
        return;
    }
    app::HostRect client;
    if (!window || !app::ClientRect(window, &client) || client.right <= client.left || client.bottom <= client.top) {
        ResetMenuMouse(); return;
    }
    const int width = client.right - client.left, height = client.bottom - client.top;
    if (kind == MenuMouseKind::Move && menu_position_valid &&
        menu_x == x && menu_y == y && menu_width == width && menu_height == height) return;
    const uint8_t button = kind == MenuMouseKind::LeftDown || kind == MenuMouseKind::LeftUp ? 1 :
        kind == MenuMouseKind::RightDown || kind == MenuMouseKind::RightUp ? 2 : 0;
    const bool down = kind == MenuMouseKind::LeftDown || kind == MenuMouseKind::RightDown;
    if (button && (down == bool(menu_buttons & button))) return; // Ignore duplicate downs and unmatched releases.
    if (menu_event_count == menu_events.size()) {
        ResetMenuMouse(); return; // Cancel the batch rather than lose a button release.
    }
    if (button) menu_buttons = down ? menu_buttons | button : menu_buttons & ~button;
    menu_x = x; menu_y = y; menu_width = width; menu_height = height; menu_position_valid = true;
    if (x >= 0 && x < width && y >= 0 && y < height) menu_activity = true;
    MenuMouseEvent event{kind, x, y, width, height, delta, ++menu_sequence, menu_generation};
    if (kind == MenuMouseKind::Move && menu_event_count && menu_events[menu_event_count - 1].kind == MenuMouseKind::Move)
        menu_events[menu_event_count - 1] = event;
    else menu_events[menu_event_count++] = event;
}
bool WantCapture() { return raw_ready && gameplay && !released_cursor && !Blocked(true); }
bool WheelWalkAllowed() {
    return preferences.wheel_walk_speed && captured && !tutorial && !fullscreen_video &&
        !forensic_owner && !camera_owner && !tool_component && !antenna_active &&
        !save_paused && !capture_key && WantCapture();
}
int KeyboardMoveStrength() {
    // Validate the campaign owner on the guest input path, including after a
    // pause or a mode switch. Only the toggle is persisted across sessions.
    if (!WheelWalkAllowed()) {
        wheel_walk.remainder = 0;
        return kFullStrength;
    }
    const uint32_t player = CampaignWalkPlayer();
    if (player != wheel_walk.player) wheel_walk = {player};
    return kWalkStrength + (kFullStrength - kWalkStrength) * wheel_walk.step / kWalkIntervals;
}
void TraceCapture(const char* site) {
    if (!TraceEnabled()) return;
    const uint32_t blocked = Blocked(true);
    const uint32_t state = raw_ready | (uint32_t(gameplay) << 1) | (uint32_t(captured) << 2) |
        (uint32_t(released_cursor) << 3) | (blocked << 8);
    static uint32_t previous = ~0u, count = 0;
    if (state != previous && count++ < 96) {
        previous = state;
        LOGR("input: mouse state %s raw=%u gameplay=%u captured=%u released=%u blocked=%u (1=focus 2=hidden 4=host-ui 8=port 16=settings 32=loading 64=guide)",
             site, raw_ready, gameplay, captured, released_cursor, blocked);
    }
}
void UpdateCursor() {
    const app::HostWindow active = static_cast<app::HostWindow>(app::Window());
    const bool active_client = cursor_in_client &&
        active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active);
    const bool menu_cursor = !captured && (!gameplay || settings_open || guide_open) && active_client;
    const bool hide = captured || (active_client && fullscreen_video && !settings_open && !guide_open) ||
        (menu_cursor && prompt_device.load(std::memory_order_relaxed) == PromptDevice::Controller);
    const auto custom = menu_cursor && !hide ? MenuCursor() : nullptr;
    if (hide || custom) {
        if (ImGui::GetCurrentContext() && !(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange)) {
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            cursor_flag_owned = true;
        }
#ifdef _WIN32
        SetCursor(hide ? nullptr : custom);
#else
        if(hide)SDL_HideCursor();else {SDL_ShowCursor();if(custom)SDL_SetCursor(custom);}
#endif
        cursor_overridden = true;
    } else {
#ifdef _WIN32
        if (cursor_overridden) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512))); // IDC_ARROW
#else
        if(cursor_overridden){SDL_ShowCursor();SDL_SetCursor(SDL_GetDefaultCursor());}
#endif
        if (cursor_flag_owned && ImGui::GetCurrentContext())
            ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        cursor_flag_owned = cursor_overridden = false;
    }
    if (TraceEnabled()) {
        const bool imgui_cursor_blocked = ImGui::GetCurrentContext() &&
            (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange);
        const uint32_t state = uint32_t(fullscreen_video) | (uint32_t(settings_open) << 1) |
            (uint32_t(guide_open) << 2) | (uint32_t(active_client) << 3) |
            (uint32_t(cursor_in_client) << 4) | (uint32_t(gameplay) << 5) |
            (uint32_t(captured) << 6) | (uint32_t(menu_cursor) << 7) |
            (uint32_t(hide) << 8) | (uint32_t(custom != nullptr) << 9) |
            (uint32_t(cursor_overridden) << 10) | (uint32_t(imgui_cursor_blocked) << 11);
        static uint32_t previous = ~0u, count = 0;
        if (state != previous && count < 96) {
            previous = state;
            ++count;
            LOGR("input: cursor policy video=%u settings=%u guide=%u active_client=%u in_client=%u gameplay=%u captured=%u menu=%u hide=%u custom=%u override=%u imgui_block=%u",
                fullscreen_video, settings_open, guide_open, active_client, cursor_in_client,
                gameplay, captured, menu_cursor, hide, custom != nullptr, cursor_overridden, imgui_cursor_blocked);
        }
    }
}
void LocateCursor() {
#ifdef _WIN32
    POINT point; app::HostRect client;
    cursor_in_client = window && GetCursorPos(&point) && ScreenToClient(window, &point) &&
        app::ClientRect(window, &client) && point.x >= client.left && point.x < client.right &&
        point.y >= client.top && point.y < client.bottom;
#else
    float x=0,y=0;SDL_GetMouseState(&x,&y);app::HostRect client;
    cursor_in_client=window&&SDL_GetMouseFocus()==window&&app::ClientRect(window,&client)&&x>=0&&y>=0&&x<client.right&&y<client.bottom;
#endif
}
void ReleaseMouse() {
    bool was_captured = captured;
    captured = false;
    if (was_captured) {
#ifdef _WIN32
        ClipCursor(nullptr);
#else
        SDL_SetWindowRelativeMouseMode(window,false);
        SDL_SetWindowMouseGrab(window,false);
#endif
    }
    UpdateCursor();
    ClearMouse();
    TraceCapture("release");
}
// Guest hooks post requests; cursor ownership changes only on the window thread.
void ReconcileCapture() {
    capture_posted = false;
    if (std::exchange(cursor_recheck, false)) LocateCursor();
    if (!WantCapture()) { ReleaseMouse(); return; }
#ifdef _WIN32
    app::HostRect client;
    POINT top, bottom;
    if (!app::ClientRect(window, &client) || client.right <= client.left || client.bottom <= client.top) {
        if (Trace()) LOGR("input: mouse clip failed: client rectangle error=%lu", GetLastError());
        ReleaseMouse(); return;
    }
    top = {client.left, client.top}; bottom = {client.right, client.bottom};
    if (!ClientToScreen(window, &top) || !ClientToScreen(window, &bottom)) {
        if (Trace()) LOGR("input: mouse clip failed: coordinate conversion error=%lu", GetLastError());
        ReleaseMouse(); return;
    }
    RECT clip = {top.x, top.y, bottom.x, bottom.y};
    bool fresh = !captured;
    if (!ClipCursor(&clip)) {
        if (Trace()) LOGR("input: mouse clip failed: ClipCursor error=%lu", GetLastError());
        ReleaseMouse(); return;
    }
#else
    const bool fresh=!captured;
    if(!SDL_SetWindowRelativeMouseMode(window,true)) {
        if(Trace())LOGR("input: relative mouse failed: %s",SDL_GetError());
        ReleaseMouse();return;
    }
    SDL_SetWindowMouseGrab(window,true);
#endif
    captured = true;
    if (fresh) ClearMouse();
    // ImGui handles WM_SETCURSOR first; ownership also prevents its NewFrame cursor reset.
    UpdateCursor();
    TraceCapture("capture");
}
void RequestCapture() {
    if (!window) return;
    if (app::HostThread() == window_thread) ReconcileCapture();
    else if (!capture_posted) capture_posted = app::PostHostMessage(window, kCaptureMessage, 0, 0);
}
void SetPromptDevice(PromptDevice device, input::PadFamily family = input::PadFamily::Xbox) {
    bool changed;
    {
        // Writers own UiLock; the GPU snapshot also needs the device and its
        // family together, without taking that UI lock from the render thread.
        std::lock_guard lock(gps_prompt_mutex);
        if (device == PromptDevice::Controller) prompt_family = family;
        changed = prompt_device.exchange(device, std::memory_order_relaxed) != device;
    }
    if (changed)
        RequestCapture(); // Cursor ownership stays on the window thread, including controller polling.
}
void SetKey(uint32_t key, bool down, bool repeat = false) {
    Key& state = keys[key];
    if (state.suppress) { if (!down) state = {}; return; }
    if (down && repeat && !state.down) return; // Do not resurrect a hold cleared by a focus/menu transition.
    if (down && !state.down && !repeat) {
        state.pending = true;
        state.minimum_until = app::HostTicks() + 50;
    }
    state.down = down;
    if (!GunMeleeAllowed()) ReleaseGunMeleeHold();
}
void ObserveHostKey(uint32_t key, bool down, bool repeat = false) {
    if (key >= host_down.size()) return;
    const bool was_down = host_down[key];
    host_down[key] = down;
    if (down && !repeat && !was_down) gun_melee_press[key]=GunMeleeAllowed();
    if (!down) { capture_ignore[key] = false; close_ignore[key] = false; save_movement[key] = false; }
    const app::HostWindow active = static_cast<app::HostWindow>(app::Window());
    const bool focused = active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active);
    if (focused && down && !repeat && !was_down)
        SetPromptDevice(PromptDevice::KeyboardMouse);
    if(down&&NativeLoadPreparing())close_ignore[key]=true;
    if (settings_open && capture_key && !NativeLoadPreparing() && focused && down && !repeat && !was_down && !capture_ignore[key] && !captured_key)
        captured_key = key;
}
bool PadHeld(const input::Pad& pad) {
    return pad.buttons || pad.left_trigger > 30 || pad.right_trigger > 30 ||
        std::abs(int(pad.lx)) > 8000 || std::abs(int(pad.ly)) > 8000 ||
        std::abs(int(pad.rx)) > 8000 || std::abs(int(pad.ry)) > 8000;
}
void SyncLoadInput() {
    const bool preparing=NativeLoadPreparing();
    if(preparing==load_input_blocked)return;
    load_input_blocked=preparing;
    ReleaseInteractHold();ClearInput();settings_pad={};
    for(size_t key=0;key<host_down.size();++key)if(host_down[key])close_ignore[key]=true;
    for(size_t port=0;port<previous_pads.size();++port)pad_release_gate[port]=PadHeld(previous_pads[port]);
    RequestCapture();
}
bool PadActuated(const input::Pad& pad, const input::Pad& previous) {
    if (!pad.connected) return false;
    if (pad.buttons & ~previous.buttons) return true;
    auto axis = [](int current, int before, int deadzone, int change) {
        return std::abs(current) > deadzone &&
               (std::abs(before) <= deadzone || std::abs(current - before) >= change);
    };
    return axis(pad.left_trigger, previous.left_trigger, 30, 8) ||
        axis(pad.right_trigger, previous.right_trigger, 30, 8) ||
        axis(pad.lx, previous.lx, 8000, 1024) || axis(pad.ly, previous.ly, 8000, 1024) ||
        axis(pad.rx, previous.rx, 8000, 1024) || axis(pad.ry, previous.ry, 8000, 1024);
}
bool Held(uint32_t key, uint64_t now) {
    const Key& state = keys[key];
    if (state.suppress || (MouseKey(key) && (!captured || !WantCapture()))) return false;
    return state.down || state.pending || now < state.minimum_until;
}
bool ForensicAimHeld(uint64_t now) {
    if(!ForensicAimingActive())return false;
    const auto& aim=preferences.bindings[size_t(InputAction::SecondaryAttack)];
    for(uint32_t key:{aim.primary,aim.alternate})
        if(key && host_down[key] && keys[key].down && !close_ignore[key] && Held(key,now))return true;
    return false;
}
#ifdef _WIN32
void RawMouse(const RAWMOUSE& raw) {
#else
void RawMouse(const float* raw) {
#endif
    if (!captured || !WantCapture()) { ClearMouse(); RequestCapture(); return; }
    const auto before=motion;
#ifdef _WIN32
    if (raw.usFlags & MOUSE_MOVE_ABSOLUTE) {
        bool desktop = (raw.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
        LONG x = LONG(double(raw.lLastX) * GetSystemMetrics(desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN) / 65535.0);
        LONG y = LONG(double(raw.lLastY) * GetSystemMetrics(desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN) / 65535.0);
        if (absolute_valid) {
            motion.x += float(x - absolute_x); motion.y += float(y - absolute_y);
            if (x != absolute_x || y != absolute_y)
                SetPromptDevice(PromptDevice::KeyboardMouse);
        }
        absolute_x = x; absolute_y = y; absolute_valid = true;
    } else if (raw.lLastX || raw.lLastY) {
        // Button-only packets may omit MOUSE_MOVE_ABSOLUTE; keep the absolute device's baseline.
        absolute_valid = false;
        motion.x += float(raw.lLastX); motion.y += float(raw.lLastY);
        SetPromptDevice(PromptDevice::KeyboardMouse);
    }
#else
    if(raw&&std::isfinite(raw[0])&&std::isfinite(raw[1])&&(raw[0]||raw[1])) {
        motion.x+=raw[0];motion.y+=raw[1];
        SetPromptDevice(PromptDevice::KeyboardMouse);
    }
#endif
    if(antenna_active) {
        antenna_motion.x=std::clamp(antenna_motion.x+motion.x-before.x,-10000.f,10000.f);
        antenna_motion.y=std::clamp(antenna_motion.y+motion.y-before.y,-10000.f,10000.f);
    }
    if (tool_component && ToolWheelAllowed()) {
        const float dx = motion.x-before.x, dy = motion.y-before.y;
        if (dx || dy) {
            tool_mouse_owned = true;
            tool_offset.x += dx / 120.f;
            tool_offset.y += dy / 120.f;
            const float length = std::hypot(tool_offset.x,tool_offset.y);
            if (length > 1.f) { tool_offset.x /= length; tool_offset.y /= length; }
        }
        motion = {};
    }
}
} // namespace

PromptDevice ActivePromptDevice() { return prompt_device.load(std::memory_order_relaxed); }
MenuMouseBatch ConsumeMenuMouseEvents() {
    std::lock_guard lock(app::UiLock());
    if (!MenuMouseAllowed(true) && HasMenuInput()) ResetMenuMouse();
    MenuMouseBatch batch{menu_generation, {menu_events.begin(), menu_events.begin() + menu_event_count}, menu_activity};
    menu_event_count = 0;
    menu_activity = false;
    return batch;
}
void PulseMenuButton(uint16_t buttons) {
    std::lock_guard lock(app::UiLock());
    if (settings_open) return;
    constexpr uint16_t allowed = input::kA | input::kB | input::kX | input::kY | input::kStart |
        input::kDpadUp | input::kDpadDown | input::kDpadLeft | input::kDpadRight;
    if (!MenuMouseAllowed()) { if (HasMenuInput()) ResetMenuMouse(); return; }
    if (!buttons || (buttons & ~allowed)) return;
    if (menu_pulse_count == menu_pulses.size()) { ResetMenuMouse(); return; }
    menu_pulses[(menu_pulse_head + menu_pulse_count) % menu_pulses.size()] = buttons;
    ++menu_pulse_count;
}
bool MenuButtonPending() {
    std::lock_guard lock(app::UiLock());
    if (!MenuMouseAllowed(true) && HasMenuInput()) ResetMenuMouse();
    return menu_pulse_count || menu_pulse_phase != PulsePhase::Idle;
}
void ObserveTitleScreen(uint32_t movie, bool visible) {
    std::lock_guard lock(app::UiLock());
    if (!movie) return;
    const bool was_visible=title_owner!=0;
    if (visible) {
        if (!title_owner) {
            title_consumed = false;
            for (size_t key=0;key<keys.size();++key) if(host_down[key]) {
                keys[key]={};close_ignore[key]=true;
            }
        }
        title_owner = movie; title_seen = app::HostTicks();
    } else if (title_owner == movie) {
        title_owner = 0; title_seen = 0; title_consumed = false;
    }
    if (TraceEnabled() && was_visible!=(title_owner!=0)) {
        static unsigned reports=0;
        if(reports++<32)LOGR("title input: visibility movie=%08X visible=%u owner=%08X",movie,visible,title_owner);
    }
}
void ObserveForensicQuestions(uint32_t movie, bool active, ForensicInputMode mode) {
    std::lock_guard lock(app::UiLock());
    if (!movie) return;
    active = active && gameplay && !tutorial && !settings_open && !save_paused && !Blocked(true);
    const uint32_t previous = forensic_owner;
    if (active) {
        if (forensic_owner != movie || forensic_mode != mode) {
            ReleaseGunMeleeHold();
            // Zoom requires an uninterrupted native LT level. Preserve only
            // already-held aim keys across this evidence owner's phase change.
            std::array<std::pair<uint32_t,Key>,2> aim_hold{};
            if(forensic_owner==movie && ForensicAimingActive() && mode!=ForensicInputMode::Questions) {
                const auto& aim=preferences.bindings[size_t(InputAction::SecondaryAttack)];
                unsigned index=0;
                for(uint32_t key:{aim.primary,aim.alternate})
                    if(key && host_down[key] && keys[key].down && !close_ignore[key] && Held(key,app::HostTicks()))
                        aim_hold[index++]={key,keys[key]};
            }
            if (ForensicQuestionsActive() || mode!=ForensicInputMode::Examine) ReleaseContextInput();
            else { ReleaseInteractHold(); ReleaseForensicAim(); }
            for(const auto& [key,value]:aim_hold)if(key) {keys[key]=value;close_ignore[key]=false;}
        }
        forensic_owner = movie;
        forensic_mode = mode;
        forensic_seen = app::HostTicks();
    } else if (forensic_owner == movie) ReleaseForensicInput();
    if (TraceEnabled() && previous != forensic_owner) {
        static unsigned reports = 0;
        if (reports++ < 32) LOGR("forensic input: movie=%08X active=%u mode=%u", movie, forensic_owner != 0,unsigned(mode));
    }
}
void ObserveCameraInput(uint32_t movie,bool active) {
    std::lock_guard lock(app::UiLock());
    if (!movie) return;
    const uint32_t next=active&&gameplay?movie:camera_owner==movie?0:camera_owner;
    if (camera_owner!=next) {ReleaseGunMeleeHold();camera_owner=next;}
}
void ObserveToolWheel(uint32_t movie, uint32_t component, bool active) {
    std::lock_guard lock(app::UiLock());
    if (!movie) return;
    active = active && component && ToolWheelAllowed();
    if (active) {
        if (tool_movie != movie || tool_component != component) {
            ReleaseGunMeleeHold();
            ResetToolWheel();
            ReleaseInteractHold(); motion = {}; absolute_valid = false;
            const auto& binding = preferences.bindings[size_t(InputAction::Forensics)];
            for (size_t key = 1; key < keys.size(); ++key) {
                if (key == binding.primary || key == binding.alternate || key == VK_ESCAPE || key == VK_F1) continue;
                keys[key] = {};
                if (host_down[key]) close_ignore[key] = true;
            }
        }
        tool_movie = movie; tool_component = component; tool_seen = app::HostTicks();
    } else if (tool_movie == movie) ReleaseContextInput();
}
ToolWheelPointerState GetToolWheelPointer() {
    std::lock_guard lock(app::UiLock());
    SyncToolWheel();
    return {tool_component != 0 && prompt_device.load(std::memory_order_relaxed) == PromptDevice::KeyboardMouse,
            tool_offset, int(ToolDirection())};
}
uint32_t ConsumeToolWheelSelection(uint32_t component) {
    std::lock_guard lock(app::UiLock());
    SyncToolWheel();
    const uint32_t result = component && component == tool_component && component == tool_release_component &&
        prompt_device.load(std::memory_order_relaxed) == PromptDevice::KeyboardMouse ? tool_release_selection : 0;
    tool_release_component = tool_release_selection = 0;
    if (result) ReleaseContextInput();
    return result;
}
uint32_t KeyboardBindingKey(const InputPreferences& value, InputAction action) {
    if (size_t(action) >= value.bindings.size()) return 0;
    const auto& binding = value.bindings[size_t(action)];
    for (uint32_t key : {binding.primary, binding.alternate})
        if (key && !MouseKey(key)) return key;
    return 0;
}
PromptState GetPromptState() {
    std::lock_guard lock(app::UiLock());
    return {ActivePromptDevice(), gameplay, melee, preferences, EffectivePromptFamily(prompt_family)};
}
GpsPromptSnapshot GetGpsPromptSnapshot() {
    std::lock_guard lock(gps_prompt_mutex);
    return {gps_prompt_keys,ActivePromptDevice(),EffectivePromptFamily(prompt_family)};
}

InputPreferences DefaultInputPreferences() {
    InputPreferences result;
    for (size_t i = 0; i < kInputActionCount; ++i) result.bindings[i] = {actions[i].primary, actions[i].alternate};
    return result;
}
InputPreferences GetInputPreferences() { std::lock_guard lock(app::UiLock()); return preferences; }
bool AutoAimEnabled() { std::lock_guard lock(app::UiLock()); return preferences.auto_aim; }
bool FistUpgradesVisible() { return fist_upgrades_visible.load(std::memory_order_acquire); }
input::PadFamily ControllerPromptFamily(input::PadFamily detected) {
    std::lock_guard lock(gps_prompt_mutex);
    return EffectivePromptFamily(detected);
}
bool InteractContextActive(bool refresh_tutorial) {
    if(refresh_tutorial)RefreshTutorialInput();
    std::lock_guard lock(app::UiLock());
    // Tutorials and evidence lists own Use for native dismissal/submission.
    // Gameplay eligibility queries must not erase that event.
    if(!InteractAllowed()){if((!tutorial&&!forensic_owner)||Blocked(true))ReleaseInteractHold();return false;}
    return true;
}
bool InteractHeld() {
    RefreshTutorialInput();
    std::lock_guard lock(app::UiLock());
    if(!InteractAllowed()){if((!tutorial&&!forensic_owner)||Blocked(true))ReleaseInteractHold();return false;}
    if(controller_interact)return true;
    if(input::KeyboardPort()<0)return false;
    const auto& binding=preferences.bindings[size_t(InputAction::Interact)];
    for(uint32_t key:{binding.primary,binding.alternate})
        if(key&&host_down[key]&&keys[key].down&&!keys[key].suppress&&!close_ignore[key]&&
           (!MouseKey(key)||(captured&&WantCapture())))return true;
    return false;
}
bool AntennaInputActive() { std::lock_guard lock(app::UiLock());return antenna_active; }
SaveHotkey TakeSaveHotkey() {
    RefreshTutorialInput();
    std::lock_guard lock(app::UiLock());
    const auto result = SaveHotkeyAllowed() ? save_hotkey : SaveHotkey::None;
    save_hotkey = SaveHotkey::None;
    return result;
}
bool SaveHotkeyPending() {
    std::lock_guard lock(app::UiLock());
    if (!SaveHotkeyAllowed()) save_hotkey=SaveHotkey::None;
    return save_hotkey!=SaveHotkey::None;
}
bool ApplyAntennaMouse(bool active,MouseDelta& axes) {
    std::lock_guard lock(app::UiLock());
    active=active&&gameplay&&!tutorial&&captured&&WantCapture()&&std::isfinite(axes.x)&&std::isfinite(axes.y);
    if(active!=antenna_active) {
        ReleaseGunMeleeHold();
        save_hotkey = SaveHotkey::None;
        antenna_active=active;antenna_mouse_owned=false;antenna_motion=antenna_position={};motion={};
        ReleaseInteractHold();
    }
    if(!active)return false;
    if(axes.x!=0||axes.y!=0) {
        antenna_position=axes;antenna_motion={};antenna_mouse_owned=false;return false;
    }
    if(antenna_motion.x||antenna_motion.y) {
        // Default sensitivity traverses the full stick radius in 250 counts.
        const float scale=preferences.sensitivity*2;
        antenna_position.x+=antenna_motion.x*scale;
        antenna_position.y-=antenna_motion.y*scale;
        const float length=std::hypot(antenna_position.x,antenna_position.y);
        if(length>1){antenna_position.x/=length;antenna_position.y/=length;}
        antenna_mouse_owned=true;antenna_motion={};
    }
    if(antenna_mouse_owned)axes=antenna_position;
    return antenna_mouse_owned;
}
const char* InputActionName(InputAction action) {
    return size_t(action) < kInputActionCount ? actions[size_t(action)].name : "Unknown action";
}
const char* InputActionKey(InputAction action) {
    return size_t(action) < kInputActionCount ? actions[size_t(action)].key : "unknown";
}
bool IsBindableKey(uint32_t key) {
    if (!key) return true;
    if (MouseKey(key)) return true;
    if (key == VK_RETURN || key == VK_ESCAPE || key == VK_BACK || key == VK_DELETE ||
        key == VK_F1 || key == VK_F3 || key == VK_F10 || (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) ||
        (key >= '1' && key <= '3')) return false;
    return (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') ||
        (key >= VK_F1 && key <= VK_F24) || (key >= VK_PRIOR && key <= VK_DOWN) ||
        key == VK_INSERT || key == VK_SPACE || key == VK_TAB || key == VK_SHIFT || key == VK_CONTROL ||
        key == VK_CAPITAL || key == VK_MULTIPLY || key == VK_ADD || key == VK_SUBTRACT ||
        key == VK_DECIMAL || key == VK_DIVIDE || (key >= VK_OEM_1 && key <= VK_OEM_3) ||
        (key >= VK_OEM_4 && key <= VK_OEM_8) || key == VK_OEM_102;
}
bool SetInputPreferences(const InputPreferences& value, std::string* error) {
    std::lock_guard lock(app::UiLock());
    if (error) error->clear();
    auto fail = [&](std::string reason) { if (error) *error = std::move(reason); return false; };
    if(uint32_t(value.controller_prompts)>uint32_t(ControllerPrompts::Nintendo))
        return fail("Unsupported controller prompt style.");
    if (!std::isfinite(value.sensitivity) || value.sensitivity <= 0 || value.sensitivity > 0.1f)
        return fail("Mouse sensitivity must be greater than zero and at most 0.1.");
    std::array<int, 256> owner;
    owner.fill(-1);
    for (size_t i = 0; i < kInputActionCount; ++i) {
        for (uint32_t key : {value.bindings[i].primary, value.bindings[i].alternate}) {
            if (!IsBindableKey(key)) return fail(InputKeyName(key) + " is reserved or unsupported.");
            if (!key) continue;
            if (owner[key] >= 0) return fail(InputKeyName(key) + " is assigned to both " + actions[owner[key]].name + " and " + actions[i].name + ".");
            owner[key] = int(i);
        }
    }
    if (preferences.wheel_walk_speed != value.wheel_walk_speed) wheel_walk = {};
    preferences = value;
    PublishGpsPromptKeys();
    ReleaseInteractHold();
    ClearInput();
    return true;
}
void SetSettingsMenuOpen(bool open) {
    std::lock_guard lock(app::UiLock());
    if (settings_open == open) return;
    settings_open = open;
    ReleaseInteractHold();
    capture_key = false; captured_key = 0;
    if (!open) {
        settings_menu_mouse = false;
        close_ignore = host_down;
        for (size_t i = 0; i < previous_pads.size(); ++i) pad_release_gate[i] = PadHeld(previous_pads[i]);
    }
    ClearInput(); RequestCapture();
}
void SetGuideInputOpen(bool open) {
    std::lock_guard lock(app::UiLock());
    if (guide_open == open) return;
    guide_open = open;
    cursor_recheck = true; // Recheck after ImGui's mouse-capture handoff, on the window thread.
    ReleaseInteractHold();
    ClearInput(); ResetMenuMouse();
    close_ignore = host_down;
    if (!open)
        for (size_t i = 0; i < previous_pads.size(); ++i) pad_release_gate[i] = PadHeld(previous_pads[i]);
    RequestCapture();
}
void SetSettingsMenuMousePassthrough(bool enabled) {
    std::lock_guard lock(app::UiLock());
    enabled = enabled && settings_open;
    if (enabled == settings_menu_mouse) return;
    settings_menu_mouse = enabled; ResetMenuMouse();
}
input::Pad SettingsMenuPad() {
    std::lock_guard lock(app::UiLock());
    app::HostWindow active = static_cast<app::HostWindow>(app::Window());
    return !NativeLoadPreparing() && settings_open && active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active)
        ? settings_pad : input::Pad{};
}
void BeginSettingsKeyCapture() {
    std::lock_guard lock(app::UiLock());
    save_hotkey = SaveHotkey::None;
    capture_ignore = host_down; captured_key = 0; capture_key = settings_open;
}
uint32_t TakeSettingsKey() {
    std::lock_guard lock(app::UiLock());
    uint32_t result = captured_key; captured_key = 0; return result;
}
void EndSettingsKeyCapture() { std::lock_guard lock(app::UiLock()); capture_key = false; captured_key = 0; }

void InputWindow(void* value) {
    std::lock_guard lock(app::UiLock());
    window = static_cast<app::HostWindow>(value);
    window_thread = app::HostThread();
    LocateCursor();
#ifdef _WIN32
    RAWINPUTDEVICE device{0x01, 0x02, 0, window};
    raw_ready = RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
#else
    raw_ready=window!=nullptr;
#endif
    LOGR("input: raw mouse registration %s", raw_ready ? "ready" : "failed; keyboard/controller remain available");
    RequestCapture();
}
void RefreshVideoCursor() {
    std::lock_guard lock(app::UiLock());
    const bool active = FullscreenVideoActive();
    if (fullscreen_video == active) return;
    fullscreen_video = active;
    RequestCapture();
}
void SetGameplayInput(bool active, bool save_only_pause) {
    std::lock_guard lock(app::UiLock());
    const bool was_save_paused = save_paused;
    save_only_pause = save_only_pause && !active && !tutorial && !Blocked(true);
    const bool resume = active && save_paused && !tutorial && !Blocked(true);
    auto movement = save_movement;
    if (save_only_pause && gameplay && !ForensicQuestionsActive() && !tool_component) {
        // Only a continuous pre-save keyboard hold may survive. No new press,
        // mouse attack, Use hold or menu navigation is replayed after saving.
        for (InputAction action : {InputAction::MoveForward, InputAction::MoveBackward,
                InputAction::MoveLeft, InputAction::MoveRight, InputAction::Walk, InputAction::Sprint}) {
            const auto& binding = preferences.bindings[size_t(action)];
            for (uint32_t key : {binding.primary, binding.alternate})
                if (key && !MouseKey(key) && keys[key].down && host_down[key] &&
                    !keys[key].suppress && !close_ignore[key]) movement[key] = true;
        }
    }
    if (!save_only_pause && !resume) movement = {};
    const bool changed = gameplay != active;
    if (!active) camera_owner=0;
    if (changed || (save_paused && !save_only_pause)) {
        gameplay = active; released_cursor = false; ReleaseInteractHold(); ClearInput();
    }
    save_paused = save_only_pause;
    if (save_only_pause) save_movement = movement;
    unsigned restored = 0;
    if (resume) for (size_t key = 1; key < keys.size(); ++key)
        if (movement[key] && host_down[key] && !close_ignore[key]) { keys[key].down = true; ++restored; }
    if (TraceEnabled() && was_save_paused != save_paused) {
        static unsigned reports = 0;
        if (reports++ < 32) LOGR("input: save pause active=%u gameplay=%u retained=%u restored=%u",
            save_paused,gameplay,unsigned(std::count(movement.begin(),movement.end(),true)),restored);
    }
    TraceCapture("gameplay");
    if (changed || WantCapture() != captured) RequestCapture();
}
void SetTutorialInput(bool active) {
    std::lock_guard lock(app::UiLock());
    if(tutorial==active)return;
    tutorial=active;
    ReleaseGunMeleeHold();
    save_hotkey = SaveHotkey::None;
    if (active && save_paused) ClearInput();
    // Opening/closing the popup must not reuse a held Interact press in either
    // context. Mouse bindings also bypass native click routing while it is up.
    ReleaseInteractHold();
    ResetMenuMouse();
    if(active)ClearMouse();
}
void SetMeleeInput(bool value) {
    std::lock_guard lock(app::UiLock());
    if (melee!=value) ReleaseGunMeleeHold();
    melee=value;
}
void ObserveGunMelee(uint32_t player, uint32_t weapon, bool ready) {
    std::lock_guard lock(app::UiLock());
    if (player!=gun_melee_player || weapon!=gun_melee_weapon) ReleaseGunMeleeHold("identity changed");
    gun_melee_player=player;gun_melee_weapon=weapon;
    if (!player || !weapon || !GunMeleeAllowed()) {
        ReleaseGunMeleeHold();return;
    }
    if (gun_melee_phase!=GunMeleePhase::Idle && app::HostTicks()>=gun_melee_deadline) {
        ReleaseGunMeleeHold("timeout");return;
    }
    // Readiness from before the Hook report cannot authorize a later request.
    if (gun_melee_phase==GunMeleePhase::Hook && ready) {
        gun_melee_phase=GunMeleePhase::Strike;TraceGunMelee("ready");
    } else if (gun_melee_phase==GunMeleePhase::Strike && !ready) ReleaseGunMeleeHold("readiness lost");
}
bool CompleteGunMelee(uint32_t player, uint32_t weapon) {
    std::lock_guard lock(app::UiLock());
    if (gun_melee_phase==GunMeleePhase::Strike && gun_melee_triggered &&
        player==gun_melee_player && weapon==gun_melee_weapon && GunMeleeAllowed() &&
        app::HostTicks()<gun_melee_deadline) {
        ReleaseGunMeleeHold("dispatch consumed");return true;
    }
    return false;
}
MouseDelta ConsumeMouseDelta() {
    std::lock_guard lock(app::UiLock());
    SyncForensicInput();
    SyncToolWheel();
    // Evidence lists take the navigation keys while the mouse still aims at clues.
    if ((forensic_owner && forensic_mode == ForensicInputMode::Questions) || tool_component) { motion = {}; return {}; }
    if (!WantCapture() || !captured) { motion = {}; RequestCapture(); return {}; }
    MouseDelta result = motion; motion = {};
    if(antenna_active)return {};
    if ((result.x || result.y) && Trace()) LOGR("input: raw mouse dx=%.0f dy=%.0f", result.x, result.y);
    return result;
}
float MouseRadiansPerCount() { std::lock_guard lock(app::UiLock()); return preferences.sensitivity; }
bool InvertMouseY() { std::lock_guard lock(app::UiLock()); return preferences.invert_y; }
void LoadInputSettings(const void* value) {
    std::lock_guard lock(app::UiLock());
    const auto& table = *static_cast<const toml::table*>(value);
    if (auto v = table["mouse_sensitivity"].value<double>(); v && std::isfinite(*v) && *v > 0 && *v <= 0.1)
        preferences.sensitivity = float(*v);
    if (auto v = table["mouse_invert_y"].value<bool>()) preferences.invert_y = *v;
    if (table["wheel_walk_speed"].is_boolean()) preferences.wheel_walk_speed = *table["wheel_walk_speed"].value<bool>();
    if (table["auto_aim"].is_boolean()) preferences.auto_aim = *table["auto_aim"].value<bool>();
    if(auto v=table["controller_prompts"].value<uint32_t>();v&&*v<=uint32_t(ControllerPrompts::Nintendo))
        preferences.controller_prompts=ControllerPrompts(*v);
    if(auto v=table["fist_upgrades_visible"].value<bool>()) preferences.fist_upgrades_visible=*v;
    PublishGpsPromptKeys();
    if (auto bindings = table["input_bindings"].as_table()) {
        InputPreferences next = preferences;
        bool valid = true;
        for (size_t i = 0; i < kInputActionCount; ++i) {
            if (!bindings->contains(actions[i].key)) continue;
            auto values = (*bindings)[actions[i].key].as_array();
            if (!values || values->size() != 2) { valid = false; break; }
            auto primary = (*values)[0].value<uint32_t>(), alternate = (*values)[1].value<uint32_t>();
            if (!primary || !alternate) { valid = false; break; }
            next.bindings[i] = {*primary, *alternate};
        }
        // New defaults must not invalidate an older player's custom bindings.
        for (InputAction action : {InputAction::QuickSave,InputAction::QuickLoad,InputAction::GunMelee}) {
            const auto i=size_t(action);
            if (bindings->contains(actions[i].key)) continue;
            auto& added=next.bindings[i];
            for (size_t other=0;other<kInputActionCount;++other) if (other!=i)
                for (uint32_t key : {next.bindings[other].primary,next.bindings[other].alternate}) {
                    if (key&&added.primary==key) added.primary=0;
                    if (key&&added.alternate==key) added.alternate=0;
                }
        }
        std::string error;
        if (!valid || !SetInputPreferences(next, &error))
            LOGR("input: invalid saved bindings ignored: %s", valid ? error.c_str() : "expected two key codes per action");
    }
}
void SaveInputSettings(void* value) {
    std::lock_guard lock(app::UiLock());
    auto& table = *static_cast<toml::table*>(value);
    table.insert_or_assign("mouse_sensitivity", double(preferences.sensitivity));
    table.insert_or_assign("mouse_invert_y", preferences.invert_y);
    table.insert_or_assign("wheel_walk_speed", preferences.wheel_walk_speed);
    table.insert_or_assign("auto_aim", preferences.auto_aim);
    table.insert_or_assign("controller_prompts",int64_t(preferences.controller_prompts));
    table.insert_or_assign("fist_upgrades_visible",preferences.fist_upgrades_visible);
    toml::table bindings;
    for (size_t i = 0; i < kInputActionCount; ++i)
        bindings.insert(actions[i].key, toml::array{int64_t(preferences.bindings[i].primary), int64_t(preferences.bindings[i].alternate)});
    table.insert_or_assign("input_bindings", std::move(bindings));
}

bool KeyboardMessage(void*, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result) {
    RefreshVideoCursor();
    if((message>=WM_KEYFIRST&&message<=WM_KEYLAST)||(message>=WM_LBUTTONDOWN&&message<=WM_XBUTTONDBLCLK))
        RefreshTutorialInput();
    std::lock_guard lock(app::UiLock());
    SyncLoadInput();
    SyncForensicInput();
    SyncToolWheel();
    if (message == kCaptureMessage) { ReconcileCapture(); return false; }
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATE && LOWORD(key) == WA_INACTIVE)) {
        title_owner = 0; title_seen = 0; title_consumed = false;
        cursor_in_client = false;
        ReleaseInteractHold();
        ClearInput(); released_cursor = true; ReconcileCapture();
        host_down = {}; capture_ignore = {}; close_ignore = {}; settings_pad = {};
        pointer_position_valid = false;
        if (capture_key) { capture_key = false; captured_key = VK_ESCAPE; }
        if (Trace()) LOGR("input: keyboard and mouse cleared on focus loss");
        return false;
    }
    if (message == WM_DESTROY) {
        title_owner = 0; title_seen = 0; title_consumed = false;
        cursor_in_client = false;
        gameplay = false; ReleaseInteractHold(); ClearInput(); ReconcileCapture();
#ifdef _WIN32
        if (raw_ready) { RAWINPUTDEVICE device{0x01, 0x02, RIDEV_REMOVE, nullptr}; RegisterRawInputDevices(&device, 1, sizeof(device)); }
#endif
        raw_ready = false; window = nullptr;
        return false;
    }
    // ImGui releases its temporary capture on every mouse-up; that is not a gameplay focus loss.
    if (message == WM_CAPTURECHANGED && flags && reinterpret_cast<app::HostWindow>(flags) != window) {
        ResetMenuMouse();
        if (captured) { released_cursor = true; ReleaseGunMeleeHold(); ReleaseMouse(); }
        return false;
    }
    if (message == WM_SIZE || message == WM_MOVE || message == WM_ACTIVATE || message == WM_SETFOCUS) {
        if (message == WM_SIZE) ResetMenuMouse();
        LocateCursor(); RequestCapture();
    }
    if (message == WM_SETCURSOR) {
        cursor_in_client = LOWORD(flags) == HTCLIENT;
        UpdateCursor();
        if (captured || (cursor_in_client && cursor_overridden)) { if (result) *result = 1; return true; }
    }
    if (message == WM_INPUT) {
#ifdef _WIN32
        RAWINPUT raw{}; UINT size = sizeof(raw);
        UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(flags), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
        if (TraceEnabled()) {
            static uint32_t menu_packets = 0, game_packets = 0;
            uint32_t& packets = gameplay ? game_packets : menu_packets;
            if (packets++ < (gameplay ? 32u : 4u))
                LOGR("input: WM_INPUT gameplay=%u read=%u size=%u type=%lu flags=%04X xy=(%ld,%ld) captured=%u blocked=%u",
                     gameplay, read, size, raw.header.dwType, raw.data.mouse.usFlags,
                     raw.data.mouse.lLastX, raw.data.mouse.lLastY, captured, Blocked(true));
        }
        if (read != UINT(-1) && read >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) && raw.header.dwType == RIM_TYPEMOUSE)
            RawMouse(raw.data.mouse);
#else
        RawMouse(reinterpret_cast<const float*>(flags));
#endif
        return false; // DefWindowProc still performs foreground raw-input cleanup.
    }
    if (message == WM_MOUSEMOVE) {
        const app::HostWindow active = static_cast<app::HostWindow>(app::Window());
        const int x = int(short(LOWORD(flags))), y = int(short(HIWORD(flags)));
        app::HostRect client;
        cursor_in_client = window && app::ClientRect(window, &client) && x >= client.left && x < client.right &&
            y >= client.top && y < client.bottom;
        if (!captured && active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active)) {
            if (pointer_position_valid && (x != pointer_x || y != pointer_y))
                SetPromptDevice(PromptDevice::KeyboardMouse);
            pointer_x = x; pointer_y = y; pointer_position_valid = true;
        }
        UpdateCursor();
        QueueMenuMouse(MenuMouseKind::Move, x, y);
    }
    if (message == WM_MOUSELEAVE) {
        cursor_in_client = false; UpdateCursor(); QueueMenuMouse(MenuMouseKind::Move, -1, -1);
    }
    if (message == WM_MOUSEMOVE && TraceEnabled()) {
        static uint32_t menu_moves = 0, game_moves = 0;
        uint32_t& moves = gameplay ? game_moves : menu_moves;
        if (moves++ < 4)
            LOGR("input: WM_MOUSEMOVE gameplay=%u captured=%u blocked=%u xy=(%d,%d)",
                 gameplay, captured, Blocked(true), int(short(LOWORD(flags))), int(short(HIWORD(flags))));
    }
    if (message == WM_MOUSEWHEEL) {
        const app::HostWindow active = static_cast<app::HostWindow>(app::Window());
        if (short(HIWORD(key)) && active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active))
            SetPromptDevice(PromptDevice::KeyboardMouse);
        if (wheel_walk.player && WheelWalkAllowed()) {
            // Both Win32 and the SDL bridge report 120 units per notch.
            const int ticks = wheel_walk.remainder + short(HIWORD(key));
            wheel_walk.step = std::clamp(wheel_walk.step + ticks / 120, 0, kWalkIntervals);
            wheel_walk.remainder = ticks % 120;
            return false;
        }
#ifdef _WIN32
        POINT position{short(LOWORD(flags)), short(HIWORD(flags))};
        if (short(HIWORD(key)) && window && ScreenToClient(window, &position))
            QueueMenuMouse(MenuMouseKind::Wheel, position.x, position.y, short(HIWORD(key)));
#else
        if(short(HIWORD(key))&&window)QueueMenuMouse(MenuMouseKind::Wheel,short(LOWORD(flags)),short(HIWORD(flags)),short(HIWORD(key)));
#endif
        return false;
    }
    uint32_t mouse_key = 0;
    bool mouse_down = false;
    switch (message) {
    case WM_LBUTTONDOWN: mouse_down = true; [[fallthrough]];
    case WM_LBUTTONUP: mouse_key = VK_LBUTTON; break;
    case WM_RBUTTONDOWN: mouse_down = true; [[fallthrough]];
    case WM_RBUTTONUP: mouse_key = VK_RBUTTON; break;
    case WM_MBUTTONDOWN: mouse_down = true; [[fallthrough]];
    case WM_MBUTTONUP: mouse_key = VK_MBUTTON; break;
    case WM_XBUTTONDOWN: mouse_down = true; [[fallthrough]];
    case WM_XBUTTONUP: mouse_key = HIWORD(key) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2; break;
    }
    if (mouse_key) {
        const bool was_down = host_down[mouse_key];
        const bool tool_release = was_down && !close_ignore[mouse_key] && !keys[mouse_key].suppress;
        ObserveHostKey(mouse_key, mouse_down);
        if (guide_open) { ClearMouse(); return false; }
        ObserveToolRelease(mouse_key,mouse_down,tool_release);
        if (close_ignore[mouse_key]) return false;
        if(tutorial&&InteractKey(mouse_key)) {
            if(!Blocked(true))SetKey(mouse_key,mouse_down);else keys[mouse_key]={};
            return false;
        }
        if (!gameplay && (mouse_key == VK_LBUTTON || mouse_key == VK_RBUTTON)) {
            const MenuMouseKind kind = mouse_key == VK_LBUTTON ?
                (mouse_down ? MenuMouseKind::LeftDown : MenuMouseKind::LeftUp) :
                (mouse_down ? MenuMouseKind::RightDown : MenuMouseKind::RightUp);
            QueueMenuMouse(kind, short(LOWORD(flags)), short(HIWORD(flags)));
        }
        if (Blocked(true) || !gameplay) ClearMouse();
        else {
            if (mouse_down && !captured) {
                released_cursor = false; ReconcileCapture();
                keys[mouse_key].suppress = true; // A recapture click must not attack.
            }
            SetKey(mouse_key, mouse_down);
            ObserveSaveHotkey(mouse_key, mouse_down&&!was_down);
        }
        return false;
    }
    bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    bool up = message == WM_KEYUP || message == WM_SYSKEYUP;
    bool repeat = (uintptr_t(flags) & (1ull << 30)) != 0;
    const bool was_down = key < host_down.size() && host_down[key];
    const bool tool_release = was_down && key<keys.size() && !close_ignore[key] && !keys[key].suppress;
    if (down || up) ObserveHostKey(uint32_t(key), down, repeat);
    if (key == VK_F10 && (down || up)) return false;
    if (guide_open && (down || up)) { ClearInput(); return false; }
    if (down && key > 0 && key < keys.size() && !repeat && !was_down &&
        !close_ignore[key] && MenuMouseAllowed(true)) menu_activity = true;
    if (up) ObserveToolRelease(uint32_t(key),false,tool_release);
    if (TraceEnabled() && down && !gameplay && key>0 && key<keys.size()) {
        static unsigned reports=0;
        if(reports++<48)LOGR("title input: key=%u msg=%04X owner=%08X age=%llu consumed=%u repeat=%u held=%u ignored=%u tutorial=%u settings=%u blocked=%u menu_allowed=%u",
            uint32_t(key),message,title_owner,static_cast<unsigned long long>(app::HostTicks()-title_seen),
            title_consumed,repeat,was_down,close_ignore[key],tutorial,settings_open,Blocked(true),MenuMouseAllowed());
    }
    if (down && key > 0 && key < keys.size() && title_owner &&
        app::HostTicks() - title_seen <= 250 && !gameplay && !tutorial && !settings_open) {
        const bool modifier = key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT ||
            key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ||
            key == VK_MENU || key == VK_LMENU || key == VK_RMENU || key == VK_LWIN || key == VK_RWIN;
        const bool shortcut = message == WM_SYSKEYDOWN || host_down[VK_CONTROL] ||
            host_down[VK_LCONTROL] || host_down[VK_RCONTROL] || host_down[VK_MENU] ||
            host_down[VK_LMENU] || host_down[VK_RMENU] || host_down[VK_LWIN] || host_down[VK_RWIN];
        // Native startup may ignore an early Start. A fresh retry is allowed
        // once its prior pulse and neutral gap drain, while the title still owns input.
        if (!MenuButtonPending() && !modifier && !shortcut && !repeat && !was_down &&
            !close_ignore[key] && MenuMouseAllowed()) {
            PulseMenuButton(input::kStart);
            title_consumed = true;
            if(TraceEnabled()) {
                static unsigned reports=0;
                if(reports++<8)LOGR("title input: accepted key=%u owner=%08X queued=%u",uint32_t(key),title_owner,unsigned(menu_pulse_count));
            }
        }
        // Keep a held Start/Enter/Escape (or repeated key) out of the next menu.
        keys[key] = {}; close_ignore[key] = true;
        return false;
    }
    if ((!down && !up) || key >= keys.size() || close_ignore[key] || !Mapped(key)) return false;
    uint32_t blocked = Blocked();
    if (blocked) { ClearInput(); RequestCapture(); }
    else {
        SetKey(uint32_t(key), down, repeat);
        ObserveSaveHotkey(uint32_t(key), down&&!repeat&&!was_down);
        if (key == VK_ESCAPE && down && !repeat && gameplay) { released_cursor = true; ReleaseGunMeleeHold(); ReconcileCapture(); }
    }
    if (Trace()) LOGR("input: key=%u %s repeat=%u blocked=%u", uint32_t(key), down ? "down" : "up", repeat, blocked);
    return false;
}

void KeyboardPad(int port, input::Pad& pad) {
    if(port==input::KeyboardPort())RefreshTutorialInput();
    std::lock_guard lock(app::UiLock());
    SyncLoadInput();
    SyncForensicInput();
    SyncToolWheel();
    int keyboard = input::KeyboardPort();
    if (!GunMeleeAllowed()) ReleaseGunMeleeHold();
    if (port >= 0 && port < app::kPorts) {
        const app::HostWindow active = static_cast<app::HostWindow>(app::Window());
        if (port == 0 && active && app::FocusedWindow() == active && !app::Minimized(active) && app::Visible(active) &&
            PadActuated(pad, previous_pads[port])) {
            SetPromptDevice(PromptDevice::Controller, pad.family);
            tool_offset = {}; tool_mouse_owned = false;
            tool_release_component = tool_release_selection = 0;
        }
        previous_pads[port] = pad;
        if(load_input_blocked) {
            pad_release_gate[port]=PadHeld(pad);
            const bool connected=pad.connected||port==keyboard;
            pad={};pad.connected=connected;settings_pad={};return;
        }
        if(port==0) {
            const bool down=pad.connected&&(pad.buttons&input::kA);
            if(!InteractAllowed()||pad_release_gate[port]) {controller_interact=false;controller_interact_gate=true;}
            else {
                if(!down)controller_interact_gate=false;
                controller_interact=down&&!controller_interact_gate;
            }
        }
        if (port == 0) settings_pad = pad;
        if (settings_open || guide_open || pad_release_gate[port]) {
            if (!settings_open && !guide_open && !PadHeld(pad)) pad_release_gate[port] = false;
            else {
                bool connected = pad.connected || port == keyboard;
                pad = {}; pad.connected = connected;
                return;
            }
        }
    }
    if (keyboard < 0) { ClearInput(); RequestCapture(); }
    if (port < 0 || port != keyboard) return;
    pad.connected = true;
    uint32_t blocked = Blocked();
    if (blocked) { ClearInput(); RequestCapture(); return; }
    if (WantCapture() != captured) RequestCapture();
    if (save_paused) return; // Native simulation pause is not a navigable menu.
    uint64_t now = app::HostTicks();
    const bool examine=forensic_owner && forensic_mode==ForensicInputMode::Examine;
    // Keep examination aim separate from attack/alias mappings. The native
    // evidence listener still performs the original focus and zoom validation.
    auto held = [now,examine](int key) {
        return !((tutorial||examine)&&InteractKey(uint32_t(key))) &&
            !(ForensicAimingActive()&&AimKey(uint32_t(key))) && Held(key, now);
    };
    auto action_held = [&](InputAction action) {
        const auto& binding = preferences.bindings[size_t(action)];
        auto active = [&](uint32_t key) {
            return key && (action!=InputAction::GunMelee || gun_melee_press[key]) && held(key);
        };
        return active(binding.primary) || active(binding.alternate);
    };
    if (tool_component) {
        if (action_held(InputAction::Forensics)) pad.buttons |= input::kX;
        if (held(VK_ESCAPE) || held(VK_F1)) pad.buttons |= input::kStart;
        // The original movement-stick quadrant selects a tool immediately.
        // Keep explicit keyboard navigation until the mouse owns the wheel;
        // a held movement key from before opening was already release-gated.
        if (!tool_mouse_owned) {
            const int x = int(action_held(InputAction::MoveRight))-int(action_held(InputAction::MoveLeft));
            const int y = int(action_held(InputAction::MoveForward))-int(action_held(InputAction::MoveBackward));
            if (x) pad.lx = int16_t(x * 32767);
            if (y) pad.ly = int16_t(y * 32767);
        }
        for (Key& state : keys) state.pending = false;
        return;
    }
    if (ForensicQuestionsActive()) {
        // Original evidence listener owns D-pad navigation and A/Activate
        // submission. A body examination additionally holds native LT; mouse
        // buttons never navigate or submit an answer.
        auto keyboard_held = [&](InputAction action) {
            const auto& binding = preferences.bindings[size_t(action)];
            return (binding.primary && !MouseKey(binding.primary) && held(binding.primary)) ||
                   (binding.alternate && !MouseKey(binding.alternate) && held(binding.alternate));
        };
        if (keyboard_held(InputAction::MoveForward)) pad.buttons |= input::kDpadUp;
        if (keyboard_held(InputAction::MoveBackward)) pad.buttons |= input::kDpadDown;
        if (keyboard_held(InputAction::Interact)) pad.buttons |= input::kA;
        if (ForensicAimingActive()) {
            // EvidenceMode owns native previous/next tabs and RT Exit;
            // phone questions have neither action.
            if (keyboard_held(InputAction::MoveLeft)) pad.buttons |= input::kDpadLeft;
            if (keyboard_held(InputAction::MoveRight)) pad.buttons |= input::kDpadRight;
            if (action_held(InputAction::PrimaryAttack)) pad.right_trigger=255;
        }
        if (ForensicAimHeld(now)) pad.left_trigger=255;
        if (held(VK_ESCAPE) || held(VK_F1)) pad.buttons |= input::kStart;
        for (Key& state : keys) state.pending = false;
        return;
    }
    uint16_t pressed = 0;
    if(tutorial) {
        const auto& use=preferences.bindings[size_t(InputAction::Interact)];
        for(uint32_t key:{use.primary,use.alternate})if(key&&!keys[key].suppress&&!close_ignore[key]&&!Blocked(MouseKey(key))) {
            const auto& state=keys[key];
            if(state.down||state.pending||now<state.minimum_until)pressed|=input::kB;
        }
    }
    for (auto [key, button] : aliases)
        if ((!gameplay || key < VK_LEFT || key > VK_DOWN) && held(key)) pressed |= button;
    if (held(VK_RETURN)) pressed |= input::kA;
    if (held(VK_ESCAPE)) pressed |= gameplay ? input::kStart : input::kB;
    if (held('1')) pressed |= input::kY;
    if (held('2')) pressed |= input::kX;
    if (held('3')) pressed |= input::kA;
    if (gameplay) {
        for (size_t i = 0; i < kInputActionCount; ++i)
            if (actions[i].button && action_held(InputAction(i))) pressed |= actions[i].button;
        bool left = action_held(InputAction::MoveLeft), right = action_held(InputAction::MoveRight);
        bool up = action_held(InputAction::MoveForward), down = action_held(InputAction::MoveBackward);
        int strength = KeyboardMoveStrength();
        if (action_held(InputAction::Walk)) strength = kWalkStrength;
        else if (action_held(InputAction::Sprint)) strength = kFullStrength;
        if (left || right) pad.lx = int16_t((int(right) - int(left)) * strength);
        if (up || down) pad.ly = int16_t((int(up) - int(down)) * strength);
        if (left != right || up != down) {
            // Shipped movement applies the native 7849/32768 deadzone per axis;
            // normalize after that remap, then invert it for the XInput report.
            constexpr int deadzone = 7849;
            const int x = std::max(0, std::abs(int(pad.lx)) - deadzone);
            const int y = std::max(0, std::abs(int(pad.ly)) - deadzone);
            const float length = std::hypot(float(x), float(y));
            if (length > strength - deadzone) {
                const float scale = (strength - deadzone) / length;
                if (x) pad.lx = int16_t(std::copysign(deadzone + x * scale, float(pad.lx)));
                if (y) pad.ly = int16_t(std::copysign(deadzone + y * scale, float(pad.ly)));
            }
        }
        bool look_left = action_held(InputAction::LookLeft), look_right = action_held(InputAction::LookRight);
        bool look_up = action_held(InputAction::LookUp), look_down = action_held(InputAction::LookDown);
        if (look_left || look_right) pad.rx = int16_t((int(look_right) - int(look_left)) * 32767);
        if (look_up || look_down) pad.ry = int16_t((int(look_up) - int(look_down)) * 32767);
        bool primary = action_held(InputAction::PrimaryAttack), secondary = action_held(InputAction::SecondaryAttack);
        bool block = melee && action_held(InputAction::Block);
        if (examine) {
            if(ForensicAimHeld(now))pad.left_trigger=255;
            if(primary)pad.right_trigger=255;
        } else {
            if ((melee ? primary : secondary) || block) pad.left_trigger = 255;
            if ((melee ? secondary : primary) || block) pad.right_trigger = 255;
            if (GunMeleeAllowed()) {
                if (gun_melee_phase!=GunMeleePhase::Idle && now>=gun_melee_deadline) ReleaseGunMeleeHold("timeout");
                if (gun_melee_phase==GunMeleePhase::Idle && action_held(InputAction::GunMelee)) {
                    if (gun_melee_player && gun_melee_weapon) {
                        gun_melee_phase=GunMeleePhase::Hook;
                        gun_melee_deadline=now+500; // Abort only; time never authorizes RT.
                        TraceGunMelee("arm");
                    }
                    gun_melee_press={}; // One request per fresh press, including short taps.
                }
                if (gun_melee_phase!=GunMeleePhase::Idle) pressed|=input::kLeftThumb;
                if (gun_melee_phase==GunMeleePhase::Strike) {
                    pad.right_trigger=255;
                    gun_melee_triggered=true;
                }
            }
        }
    } else {
        pressed |= PollMenuButton(now);
        bool left = held('A'), right = held('D'), up = held('W'), down = held('S');
        if (held(VK_SPACE) || held('E')) pressed |= input::kA;
        if (up) pressed |= input::kDpadUp;
        if (down) pressed |= input::kDpadDown;
        if (left) pressed |= input::kDpadLeft;
        if (right) pressed |= input::kDpadRight;
    }
    pad.buttons |= pressed;
    // Keep real down/up pulses through one poll and at least 50 ms.
    for (Key& state : keys) state.pending = false;
    static uint16_t previous = 0;
    if (pressed != previous) {
        previous = pressed;
        if (Trace()) LOGR("input: keyboard poll port=%d buttons=%04X merged=%04X", port, pressed, pad.buttons);
    }
}
} // namespace condemned2

