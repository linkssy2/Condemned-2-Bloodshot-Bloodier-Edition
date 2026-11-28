#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "app/host_window.h"
#include "input.h"
#include <iterator>

namespace condemned2 {
std::string InputKeyName(uint32_t key) {
    switch (key) {
    case 0: return "Unbound";
    case VK_LBUTTON: return "Left mouse"; case VK_RBUTTON: return "Right mouse";
    case VK_MBUTTON: return "Middle mouse"; case VK_XBUTTON1: return "Mouse 4"; case VK_XBUTTON2: return "Mouse 5";
    case VK_SHIFT: return "Shift"; case VK_CONTROL: return "Ctrl"; case VK_SPACE: return "Space";
    case VK_TAB: return "Tab"; case VK_CAPITAL: return "Caps Lock";
    }
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, char(key));
#ifdef _WIN32
    LONG scan = LONG(MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16);
    if ((key >= VK_PRIOR && key <= VK_DOWN) || key == VK_INSERT || key == VK_DELETE || key == VK_DIVIDE) scan |= 1 << 24;
    wchar_t wide[80]{};
    char text[240]{};
    if (GetKeyNameTextW(scan, wide, int(std::size(wide))) &&
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, int(std::size(text)), nullptr, nullptr)) return text;
#else
    if(const auto code=app::SdlKey(key))if(const char* name=SDL_GetKeyName(code);name&&*name)return name;
#endif
    return "Key " + std::to_string(key);
}
}
