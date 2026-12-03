#pragma once
#include <cstdint>

namespace condemned2 {
void SetNativeOptionsVisible(bool visible, bool mainMenu = false);
bool OpenPcSettings(int page, bool main_menu);
bool PreviewPcSettings(int page, bool main_menu);
bool ActivatePcSettings(bool pointer = false);
bool ActivatePcSettingsAt(float stage_x, float stage_y);
bool PcSettingsOpen();
bool PcSettingsDrawReady();
void SetPcSettingsSuspended(bool suspended);
bool ClosePcSettingsForNativeMenu(bool hovering = false);
bool PrepareNativeSaveLoad();
bool SettingsMenuDrawReady();
void QueueMainMenuHeader(float alpha);
bool RequestDesktopQuit();
void SettingsWindow(void* window);
void FinalizeSettingsFonts();
bool SettingsMessage(void* window, uint32_t message, uintptr_t key, intptr_t flags, intptr_t* result);
void DrawSettingsMenu(double fps);
uint64_t CaptureNativePromptFrame();
void BeginNativePromptFrame(uint64_t id);
}
