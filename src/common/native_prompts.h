#pragma once
#include <string>

namespace condemned2 {
enum class NativePromptKind { Keycap, MouseMove, ResponseKeycap, InlineKeycap, TitleText, MouseButton, ControllerButton };
// press: -1 is static artwork; 0/1 follow the native released/pressed cue.
// Bounds after native clip transforms, in the game's 1280x720 UI stage.
void QueueNativePrompt(float x, float y, float width, float height, std::string key,
                       float alpha = 1.f, NativePromptKind kind = NativePromptKind::Keycap, int press = -1);
}
