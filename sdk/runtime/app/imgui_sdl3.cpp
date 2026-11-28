// ImGui 1.91's pinned SDL3 backend predates the stable bool names. Keep the
// dependency source unchanged; these are the two obsolete aliases it uses.
#include <SDL3/SDL.h>
#undef SDL_TRUE
#undef SDL_FALSE
#define SDL_TRUE true
#define SDL_FALSE false
#include <backends/imgui_impl_sdl3.cpp>
