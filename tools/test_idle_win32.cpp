#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cstdio>

namespace {
EXECUTION_STATE requested;
HWND foreground;
BOOL visible = TRUE, minimized = FALSE;
EXECUTION_STATE TestExecutionState(EXECUTION_STATE state) { requested = state; return ES_CONTINUOUS; }
HWND TestForeground() { return foreground; }
BOOL TestVisible(HWND) { return visible; }
BOOL TestIconic(HWND) { return minimized; }
}
#define SetThreadExecutionState TestExecutionState
#define GetForegroundWindow TestForeground
#define IsWindowVisible TestVisible
#define IsIconic TestIconic
#include "app/idle_win32.h"

int main() {
    auto window = reinterpret_cast<HWND>(1);
    foreground = window;
    assert(!app::HandleIdleMessage(window, WM_ACTIVATE, WA_ACTIVE));
    assert(requested == (ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED));
    assert(app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_SCREENSAVE));
    assert(app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_SCREENSAVE | 1));
    assert(app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_MONITORPOWER));
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_CLOSE));
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_MINIMIZE));
    foreground = nullptr;
    assert(!app::HandleIdleMessage(window, WM_ACTIVATE, WA_INACTIVE));
    assert(requested == ES_CONTINUOUS);
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_SCREENSAVE));
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_MONITORPOWER));
    foreground = window;
    visible = FALSE;
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_SCREENSAVE));
    visible = TRUE; minimized = TRUE;
    assert(!app::HandleIdleMessage(window, WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 1)));
    assert(requested == ES_CONTINUOUS);
    assert(!app::HandleIdleMessage(window, WM_SYSCOMMAND, SC_SCREENSAVE));
    minimized = FALSE;
    app::HandleIdleMessage(window, WM_ACTIVATE, WA_CLICKACTIVE);
    assert(requested == (ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED));
    app::HandleIdleMessage(window, WM_DESTROY, 0);
    assert(requested == ES_CONTINUOUS);
    puts("Windows idle policy: focused, background, minimized, restored and destroyed checks passed");
}
