#pragma once
#include <array>
#include <string>
#include <vector>
#include "core/input.h"

namespace condemned2 {
struct MouseDelta { float x = 0, y = 0; };
struct ToolWheelPointerState {
    bool active = false;
    MouseDelta offset;
    int selection = 0; // Native tool index: 0 none, 1 up, 2 left, 3 right, 4 down.
};
void ObserveToolWheel(uint32_t movie, uint32_t component, bool active);
ToolWheelPointerState GetToolWheelPointer();
uint32_t ConsumeToolWheelSelection(uint32_t component);
enum class MenuMouseKind : uint8_t { Move, LeftDown, LeftUp, RightDown, RightUp, Wheel };
struct MenuMouseEvent {
    MenuMouseKind kind = MenuMouseKind::Move;
    int x = 0, y = 0, width = 0, height = 0, wheel = 0;
    uint64_t sequence = 0, generation = 0;
};
struct MenuMouseBatch {
    uint64_t generation = 0;
    std::vector<MenuMouseEvent> events;
    // Physical, focused menu input since the previous batch; never a guest tap
    // or deferred hover replay. Also includes fresh keyboard presses.
    bool activity = false;
};
// A changed generation cancels prior hover/held state, even when the batch is empty.
MenuMouseBatch ConsumeMenuMouseEvents();
// Native menu semantics: a bounded A/B/X/Y/Start/D-pad tap with a neutral interval between taps.
void PulseMenuButton(uint16_t buttons);
bool MenuButtonPending();
// Refreshed by the actual native title prompt; unrelated movie draws cannot clear it.
void ObserveTitleScreen(uint32_t movie, bool visible);
enum class ForensicInputMode { Questions, Examine, ExamineQuestions };
// Native evidence owns keyboard answers; body examination also requires the
// physical aim binding held continuously, including while choosing an answer.
void ObserveForensicQuestions(uint32_t movie, bool active, ForensicInputMode mode = ForensicInputMode::Questions);
// The owning player movie keeps the separate gun action out of camera tools.
void ObserveCameraInput(uint32_t movie, bool active);
enum class InputAction : uint32_t {
    MoveForward, MoveBackward, MoveLeft, MoveRight,
    LookUp, LookDown, LookLeft, LookRight, Walk, Sprint,
    Interact, Flashlight, Kick, Hook, Throw, Drop, Stun, CheckAmmo,
    Forensics, Objectives, LeanLeft, LeanRight,
    PrimaryAttack, SecondaryAttack, Block, QuickSave, QuickLoad, GunMelee, Count
};
inline constexpr size_t kInputActionCount = size_t(InputAction::Count);
struct InputBinding { uint32_t primary = 0, alternate = 0; };
enum class ControllerPrompts : uint32_t { Auto, Xbox, PlayStation, Nintendo };
struct InputPreferences {
    float sensitivity = 0.002f;
    bool invert_y = false;
    bool auto_aim = true;
    std::array<InputBinding, kInputActionCount> bindings{};
    ControllerPrompts controller_prompts = ControllerPrompts::Auto;
    bool fist_upgrades_visible = true;
};
// First keyboard binding, excluding mouse buttons; zero means unbound.
uint32_t KeyboardBindingKey(const InputPreferences& preferences, InputAction action);
enum class PromptDevice : uint8_t { KeyboardMouse, Controller };
struct PromptState {
    PromptDevice device = PromptDevice::KeyboardMouse;
    bool gameplay = false, melee = true;
    InputPreferences preferences;
    input::PadFamily family = input::PadFamily::Xbox;
};
PromptDevice ActivePromptDevice();
PromptState GetPromptState();
// GPU-safe copy: pan forward/back/left/right, zoom up/down, waypoint, floor
// next/previous. Primary binding wins; a zero primary uses its alternate.
// Unlike GetPromptState, this never acquires the application UI lock.
struct GpsPromptSnapshot {
    std::array<uint32_t,9> keys{};
    PromptDevice device = PromptDevice::KeyboardMouse;
    input::PadFamily family = input::PadFamily::Xbox;
};
GpsPromptSnapshot GetGpsPromptSnapshot();
InputPreferences DefaultInputPreferences();
InputPreferences GetInputPreferences();
bool AutoAimEnabled();
bool FistUpgradesVisible(); // Lock-free cosmetic policy; never changes upgrade levels.
input::PadFamily ControllerPromptFamily(input::PadFamily detected);
// Physical Use hold only; no tap latch or native edge consumption. Primary
// controller A and bound keys release across focus/menu/tutorial transitions.
bool InteractHeld();
// Same gameplay/focus/menu/tutorial/tuning eligibility without a held key.
// Physics callbacks must pass false: cached host policy only, no guest reads.
bool InteractContextActive(bool refresh_tutorial = true);
enum class SaveHotkey { None, Save, Load };
// One fresh eligible press, consumed once. Ownership changes cancel pending work.
SaveHotkey TakeSaveHotkey();
bool SaveHotkeyPending();
// Native antenna scope owns activation. Mouse sets a stable absolute stick
// position; nonzero native controller/keyboard axes take priority.
bool ApplyAntennaMouse(bool active, MouseDelta& axes);
bool AntennaInputActive();
bool SetInputPreferences(const InputPreferences& value, std::string* error = nullptr);
const char* InputActionName(InputAction action);
const char* InputActionKey(InputAction action);
std::string InputKeyName(uint32_t key);
bool IsBindableKey(uint32_t key);
void SetSettingsMenuOpen(bool open);
void SetGuideInputOpen(bool open);
// Pointer-only feed for the title's visible native category list. Guest pad,
// keyboard and gameplay input remain blocked; the bridge must filter targets.
void SetSettingsMenuMousePassthrough(bool enabled);
input::Pad SettingsMenuPad();
void BeginSettingsKeyCapture();
uint32_t TakeSettingsKey(); // Fresh VK; Escape/Delete are returned so the UI can cancel/clear.
void EndSettingsKeyCapture();
void InputWindow(void* window);
void RefreshVideoCursor();
void KeyboardPad(int port, input::Pad& pad);
bool KeyboardMessage(void* window, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result);
// Save-only simulation pauses retain held locomotion, never action presses.
void SetGameplayInput(bool active, bool save_only_pause = false);
void SetTutorialInput(bool active);
void SetMeleeInput(bool melee);
// Native attack-component readiness and actual Fire-dispatch completion for
// the dedicated gun-melee request; identity must match the local held weapon.
void ObserveGunMelee(uint32_t player, uint32_t weapon, bool ready);
bool CompleteGunMelee(uint32_t player, uint32_t weapon);
MouseDelta ConsumeMouseDelta();
float MouseRadiansPerCount();
bool InvertMouseY();
void LoadInputSettings(const void* table);
void SaveInputSettings(void* table);
}
