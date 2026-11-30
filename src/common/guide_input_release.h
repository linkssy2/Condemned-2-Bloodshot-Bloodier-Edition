#pragma once

#include <imgui.h>

namespace condemned2 {
inline void ReleaseStaleGuideAltKeys(bool left_down, bool right_down) {
    auto& io = ImGui::GetIO();
    // Windows can lose Alt's release during task switching. Never synthesize a press.
    if (!left_down && ImGui::IsKeyDown(ImGuiKey_LeftAlt)) io.AddKeyEvent(ImGuiKey_LeftAlt, false);
    if (!right_down && ImGui::IsKeyDown(ImGuiKey_RightAlt)) io.AddKeyEvent(ImGuiKey_RightAlt, false);
    if (!left_down && !right_down && io.KeyAlt) io.AddKeyEvent(ImGuiMod_Alt, false);
}
}
