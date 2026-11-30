#pragma once
#include "core/input.h"
#include <cstdint>
#include <string_view>

namespace condemned2 {
// Physical Xbox/SDL positions. Nintendo's south/east/west/north labels are B/A/Y/X.
enum class ControllerPromptButton {
    A, B, X, Y, LeftShoulder, RightShoulder, LeftTrigger, RightTrigger,
    LeftThumb, RightThumb, Start, Back, DpadVertical, DpadHorizontal,
    StickLeft, StickRight, BothTriggers
};
const char* ControllerPromptToken(input::PadFamily family, ControllerPromptButton button);
bool IsControllerPromptToken(std::string_view token);
struct ControllerPromptSprite {
    uint16_t width = 0, height = 0;
    const uint8_t* rgba = nullptr; // Tightly packed RGBA8, stable for process lifetime.
    unsigned index = 0;
};
ControllerPromptSprite ControllerPromptPixels(std::string_view token);
}
