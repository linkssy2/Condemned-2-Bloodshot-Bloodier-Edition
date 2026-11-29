#pragma once
#include <cstdint>
#include <string>

namespace condemned2 {
namespace gfx { class Movie; }
uint32_t NativeTextLanguage();
// Called by the Options transaction on the game thread; cached text remains valid.
bool ApplyNativeTextLanguage(gfx::Movie& movie, uint32_t language, std::string& error);
bool RefreshNativeLocalizedText(gfx::Movie& movie, std::string& error);
void RefreshNativeTextOnDisplay(gfx::Movie& movie);
}
