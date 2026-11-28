#pragma once

#ifdef _WIN32
#include <windows.h>
#else
#include <SDL3/SDL.h>
#endif

namespace condemned2 {
// App-owned native cursor; nullptr leaves the standard cursor available.
#ifdef _WIN32
HCURSOR MenuCursor();
#else
SDL_Cursor* MenuCursor();
#endif
}
