#pragma once

#include <windows.h>

namespace app {

// Call on the window thread so activation and teardown clear the same idle request.
inline bool HandleIdleMessage(HWND window, UINT message, WPARAM parameter) {
    if (message == WM_ACTIVATE) {
        const bool active = LOWORD(parameter) != WA_INACTIVE && !HIWORD(parameter);
        SetThreadExecutionState(ES_CONTINUOUS | (active ? ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : 0));
    } else if (message == WM_DESTROY) {
        SetThreadExecutionState(ES_CONTINUOUS);
    } else if (message == WM_SYSCOMMAND) {
        const auto command = parameter & 0xfff0;
        // Execution-state requests prevent display sleep, but not the screensaver.
        return (command == SC_SCREENSAVE || command == SC_MONITORPOWER) &&
               GetForegroundWindow() == window && IsWindowVisible(window) && !IsIconic(window);
    }
    return false;
}

}  // namespace app
