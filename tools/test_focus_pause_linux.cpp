#include "../sdk/runtime/app/focus_pause_linux.cpp"
#include <cassert>
#include <cstdio>
namespace {
bool visible=true,minimized=false,focused=false,network=false;
auto* window=reinterpret_cast<SDL_Window*>(uintptr_t(1));
}
namespace app {
Settings& Get(){static Settings value;return value;}
void* Window(){return window;}
HostWindow FocusedWindow(){return focused?window:nullptr;}
bool Visible(HostWindow){return visible;}
bool Minimized(HostWindow){return minimized;}
}
namespace xam {bool InNetSession(){return network;}}
namespace audio {void SetPaused(bool){}}
namespace kernel {void HoldGuestTime(bool){}}
int main(){
    assert(!app::ShouldPause()); // Wayland has not mapped/focused the window yet.
    focused=true;assert(!app::ShouldPause());
    focused=false;assert(app::ShouldPause());
    network=true;assert(!app::ShouldPause());network=false;
    app::Get().pause_on_focus_loss=false;assert(!app::ShouldPause());
    app::Get().pause_on_focus_loss=true;focused=true;minimized=true;assert(app::ShouldPause());
    visible=false;assert(!app::ShouldPause());
    visible=true;minimized=false;assert(!app::ShouldPause());
    puts("PASS Linux first-focus startup, focus loss, minimize, hidden and multiplayer pause policy");
}
