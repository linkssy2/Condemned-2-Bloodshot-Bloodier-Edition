#include "app/app.h"
#include "app/host_window.h"
#include "audio/xaudio2.h"
#include "kernel/kernel.h"
#include "xam/xam.h"
#include <chrono>
#include <thread>
namespace app {
namespace {
bool ShouldPause(){auto* w=static_cast<HostWindow>(Window());return Get().pause_on_focus_loss&&!xam::InNetSession()&&Visible(w)&&(FocusedWindow()!=w||Minimized(w));}
}
void WaitWhileUnfocused(){
    if(!ShouldPause())return;
    audio::SetPaused(true);kernel::HoldGuestTime(true);
    while(ShouldPause())std::this_thread::sleep_for(std::chrono::milliseconds(20));
    kernel::HoldGuestTime(false);audio::SetPaused(false);
}
}
