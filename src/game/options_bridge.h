#pragma once
#include "native_gfx.h"
#include <utility>

namespace condemned2 {
class OptionsDrawScope {
    gfx::Movie& movie;
    std::vector<std::pair<std::string,gfx::Value>> restore;
public:
    OptionsDrawScope(gfx::Movie& movie, bool hide);
    ~OptionsDrawScope();
    OptionsDrawScope(const OptionsDrawScope&) = delete;
    OptionsDrawScope& operator=(const OptionsDrawScope&) = delete;
};
// Call after every draw scope has restored native properties. A true result
// means native exit was dispatched; make no further calls on this movie.
bool ProcessNativeOptions(gfx::Movie& movie);
int NativePcOptionsFocus(gfx::Movie& movie);
bool NativeMergedOptionsReady(gfx::Movie& movie);
bool FocusNativePcOption(gfx::Movie& movie,int index);
void ClearNativePcOptionsFocus(gfx::Movie& movie);
bool HandleNativeOptionsKey(gfx::Movie& movie,uint32_t key);
}
