// Production backend with host APIs replaced. Never registers a real device or moves/clips the desktop cursor.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <imgui.h>
#include <toml++/toml.hpp>
#include "app/app.h"
#include "core/input.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <tuple>
#include <atomic>
#include <thread>
#include "../src/common/native_options.cpp"

namespace {
HWND foreground = reinterpret_cast<HWND>(1);
bool minimized = false, visible = true, clip_ok = true, rect_ok = true, screen_ok = true, register_ok = true;
bool clipped = false, raw_error = false;
bool crow_ready = true;
int registrations = 0, removals = 0, checks = 0;
std::atomic<unsigned> ui_lock_calls{0};
DWORD thread_id = 1;
uint64_t clock_ms = 100;
HCURSOR cursor = reinterpret_cast<HCURSOR>(2);
POINT host_cursor_position{500,500};
RECT clip_rect{};
RAWINPUT packet{};
std::vector<UINT> posted;
uint64_t TestClock() { return clock_ms; }
HWND TestForeground() { return foreground; }
bool TestIconic(HWND) { return minimized; }
bool TestVisible(HWND) { return visible; }
DWORD TestThread() { return thread_id; }
UINT TestScan(UINT key, UINT) { return key; }
int TestKeyName(LONG, wchar_t* text, int size) { if (size < 2) return 0; text[0] = L'K'; text[1] = 0; return 1; }
BOOL TestRegister(const RAWINPUTDEVICE* d, UINT n, UINT size) {
    if (n != 1 || size != sizeof(*d) || d->usUsagePage != 1 || d->usUsage != 2) std::abort();
    if (d->dwFlags == RIDEV_REMOVE) { ++removals; if (d->hwndTarget) std::abort(); }
    else { ++registrations; if (d->dwFlags != 0 || d->hwndTarget != reinterpret_cast<HWND>(1)) std::abort(); }
    return register_ok;
}
BOOL TestRect(HWND, RECT* r) { *r = {0,0,800,600}; return rect_ok; }
BOOL TestScreen(HWND, POINT* p) { p->x += 100; p->y += 200; return screen_ok; }
BOOL TestClient(HWND, POINT* p) { p->x -= 100; p->y -= 200; return screen_ok; }
BOOL TestPosition(POINT* p) { *p = host_cursor_position; return TRUE; }
BOOL TestClip(const RECT* r) { if (r && !clip_ok) return FALSE; clipped = r != nullptr; if (r) clip_rect = *r; return TRUE; }
HCURSOR TestCursor(HCURSOR c) { auto old = cursor; cursor = c; return old; }
HCURSOR TestLoadCursor(HINSTANCE, LPCWSTR) { return reinterpret_cast<HCURSOR>(2); }
BOOL TestPost(HWND, UINT m, WPARAM, LPARAM) { posted.push_back(m); return TRUE; }
UINT TestRaw(HRAWINPUT, UINT, void* out, UINT* size, UINT) {
    if (raw_error) return UINT(-1);
    if (*size < sizeof(packet)) return UINT(-1);
    std::memcpy(out, &packet, sizeof(packet)); *size = sizeof(packet); return sizeof(packet);
}
int TestMetrics(int metric) { return metric == SM_CXVIRTUALSCREEN ? 4000 : metric == SM_CYVIRTUALSCREEN ? 2000 : metric == SM_CXSCREEN ? 2000 : 1000; }
void Check(bool condition, const char* label) {
    ++checks;
    if (!condition) { std::fprintf(stderr, "FAIL %d: %s\n", checks, label); std::exit(1); }
}
}
namespace app {
Settings& Get() { static Settings settings; return settings; }
void* Window() { return reinterpret_cast<void*>(1); }
std::recursive_mutex& UiLock() { ++ui_lock_calls; static std::recursive_mutex lock; return lock; }
}
namespace input {
int KeyboardPort() { for (int i = 0; i < app::kPorts; i++) if (app::Get().players[i].keyboard) return i; return -1; }
}
namespace condemned2 { HCURSOR MenuCursor() { return crow_ready ? reinterpret_cast<HCURSOR>(3) : nullptr; } }
namespace ImGui {
void* TestContext() { return reinterpret_cast<void*>(1); }
struct TestIo { bool WantCaptureKeyboard = false, WantCaptureMouse = false; int ConfigFlags = 0; } test_io;
TestIo& TestIO() { return test_io; }
}
#define GetForegroundWindow TestForeground
#define IsIconic TestIconic
#define IsWindowVisible TestVisible
#define GetCurrentContext TestContext
#define GetIO TestIO
#define GetTickCount64 TestClock
#define GetCurrentThreadId TestThread
#define RegisterRawInputDevices TestRegister
#define GetClientRect TestRect
#define ClientToScreen TestScreen
#define ScreenToClient TestClient
#define GetCursorPos TestPosition
#define ClipCursor TestClip
#define SetCursor TestCursor
#define LoadCursorW TestLoadCursor
#define PostMessageW TestPost
#define GetRawInputData TestRaw
#define GetSystemMetrics TestMetrics
#define MapVirtualKeyW TestScan
#define GetKeyNameTextW TestKeyName
#include "../src/common/input.cpp"
#include "../src/common/key_names.cpp"
namespace logx { void Write(Level, const char*, ...) {} }
int native_tutorial=-1;
bool native_video=false;
unsigned tutorial_refreshes=0;
namespace condemned2 {
void RefreshTutorialInput(){++tutorial_refreshes;if(native_tutorial>=0)SetTutorialInput(native_tutorial!=0);}
bool FullscreenVideoActive(){return native_video;}
}

void Message(UINT msg, uintptr_t key = 0, intptr_t flags = 0) { condemned2::KeyboardMessage(reinterpret_cast<void*>(1), msg, key, flags, nullptr); }
void Key(UINT key, bool down, bool repeat = false) { Message(down ? WM_KEYDOWN : WM_KEYUP, key, repeat ? intptr_t(1ull << 30) : 0); }
void Pump() { thread_id = 1; auto q = posted; posted.clear(); for (auto m : q) Message(m); }
void Reset(bool active = false) {
    condemned2::PublishSaveNotice(condemned2::SaveNoticeKind::None,{});
    native_tutorial=-1;tutorial_refreshes=0;native_video=false;
    thread_id = 1; condemned2::SetGuideInputOpen(false); condemned2::SetSettingsMenuOpen(false); Message(WM_KILLFOCUS); condemned2::SetGameplayInput(false);
    condemned2::SetTutorialInput(false);
    foreground = reinterpret_cast<HWND>(1); minimized = false; visible = true;
    clip_ok = rect_ok = screen_ok = register_ok = true; raw_error = false;
    crow_ready = true;
    host_cursor_position = {500,500};
    condemned2::prompt_device = condemned2::PromptDevice::KeyboardMouse;
    condemned2::prompt_family = input::PadFamily::Xbox;
    ImGui::test_io = {}; clock_ms += 1000; posted.clear();
    for (auto& p : app::Get().players) p.keyboard = false;
    app::Get().players[0].keyboard = true;
    condemned2::SetInputPreferences(condemned2::DefaultInputPreferences());
    for (int i = 0; i < app::kPorts; ++i) { input::Pad idle; condemned2::KeyboardPad(i, idle); }
    condemned2::InputWindow(reinterpret_cast<void*>(1));
    condemned2::SetGameplayInput(active); condemned2::SetMeleeInput(true);
}
input::Pad Poll(int port = 0) { input::Pad pad; condemned2::KeyboardPad(port, pad); return pad; }
void Raw(LONG x, LONG y, USHORT flags = 0) {
    packet = {}; packet.header.dwType = RIM_TYPEMOUSE; packet.data.mouse.lLastX = x;
    packet.data.mouse.lLastY = y; packet.data.mouse.usFlags = flags; Message(WM_INPUT);
}
int main() {
    {
        using namespace condemned2;
        constexpr std::array<uint32_t,9> expected{'W','S','A','D','I','K','E','G',VK_SHIFT};
        Check(GetGpsPromptSnapshot().keys==expected,"GPS binding snapshot is initialized before any settings load");
        Reset(true);
        const auto calls=ui_lock_calls.load();
        const auto initial=GetGpsPromptSnapshot();
        Check(initial.keys==expected&&ui_lock_calls.load()==calls,
              "GPU GPS snapshot copies all nine default bindings without acquiring UiLock");
        constexpr std::array order{InputAction::MoveForward,InputAction::MoveBackward,InputAction::MoveLeft,
            InputAction::MoveRight,InputAction::LookUp,InputAction::LookDown,InputAction::Interact,
            InputAction::Throw,InputAction::Sprint};
        auto remapped=DefaultInputPreferences();remapped.bindings={};
        constexpr std::array<uint32_t,9> changed{'U','O','V','N',VK_PRIOR,VK_NEXT,VK_LBUTTON,VK_XBUTTON1,VK_CONTROL};
        for(size_t i=0;i<order.size();++i)remapped.bindings[size_t(order[i])]=i%2?InputBinding{0,changed[i]}:InputBinding{changed[i],0};
        Check(SetInputPreferences(remapped)&&GetGpsPromptSnapshot().keys==changed,
              "GPS snapshot follows nine remaps, alternate-only keys and mouse bindings");
        remapped.bindings[size_t(InputAction::Interact)].alternate='Z';
        Check(SetInputPreferences(remapped)&&GetGpsPromptSnapshot().keys[6]==VK_LBUTTON,
              "GPS primary mouse binding wins over a keyboard alternate because gameplay accepts both");
        remapped.bindings[size_t(InputAction::LookDown)]={};
        Check(SetInputPreferences(remapped)&&!GetGpsPromptSnapshot().keys[5],"GPS snapshot retains explicit unbound actions");
        const auto saved_keys=GetGpsPromptSnapshot().keys;
        toml::table saved;SaveInputSettings(&saved);SetInputPreferences(DefaultInputPreferences());LoadInputSettings(&saved);
        Check(GetGpsPromptSnapshot().keys==saved_keys,"loaded binding preferences publish the same coherent GPS snapshot");
        auto invalid=remapped;invalid.bindings[size_t(InputAction::Sprint)]={VK_ESCAPE,0};
        Check(!SetInputPreferences(invalid)&&GetGpsPromptSnapshot().keys==saved_keys,
              "invalid preference transaction cannot publish partial GPS bindings");
        input::Pad controller{true};KeyboardPad(0,controller);controller={true,input::kY};KeyboardPad(0,controller);
        Check(GetGpsPromptSnapshot().device==PromptDevice::Controller,"GPS snapshot observes physical controller prompt ownership");
        ::Key('U',true);::Key('U',false);
        Check(GetGpsPromptSnapshot().device==PromptDevice::KeyboardMouse,"GPS snapshot switches back on fresh keyboard input");
        std::atomic<bool> started{false},finished{false},coherent{true};
        std::thread reader([&] {
            started=true;
            do {
                const auto keys=GetGpsPromptSnapshot().keys;
                if(keys!=saved_keys&&keys!=expected)coherent=false;
            }while(!finished.load());
        });
        while(!started.load())std::this_thread::yield();
        for(unsigned i=0;i<200;++i)SetInputPreferences(i%2?remapped:DefaultInputPreferences());
        finished=true;reader.join();
        Check(coherent.load(),"concurrent renderer reads never mix keys from separate preference publications");
        Reset(true);
    }
    auto examine = [](bool active = true, uint32_t owner = 101) {
        condemned2::ObserveForensicQuestions(owner,active,condemned2::ForensicInputMode::Examine);
    };
    auto body_questions = [](uint32_t owner = 101) {
        condemned2::ObserveForensicQuestions(owner,true,condemned2::ForensicInputMode::ExamineQuestions);
    };
    auto question = [](bool active = true, uint32_t owner = 101) { condemned2::ObserveForensicQuestions(owner,active); };
    for(bool melee:{true,false}) {
        Reset(true);condemned2::SetMeleeInput(melee);examine();Message(WM_RBUTTONDOWN);body_questions();
        for(auto [key,button]:{std::pair{'A',input::kDpadLeft},{'D',input::kDpadRight}}) {
            Key(key,true);const auto p=Poll();
            Check(p.buttons==button&&p.left_trigger==255&&!p.right_trigger&&!p.lx&&!p.ly,
                  "body-question A/D changes native forensic tabs while preserving RMB aim without movement");
            Key(key,false);clock_ms+=51;
        }
        Message(WM_LBUTTONDOWN);auto p=Poll();
        Check(p.right_trigger==255&&p.left_trigger==255&&!p.buttons,
              "body-question primary click emits native RT Exit without selecting an answer");
        Message(WM_LBUTTONUP);clock_ms+=51;Key('W',true);Key('E',true);p=Poll();
        Check(!p.right_trigger&&p.left_trigger==255&&p.buttons==(input::kDpadUp|input::kA),
              "Exit release restores ordinary W/E answer navigation and held examination");
    }
    Reset(true);Key('A',true);Key('D',true);Message(WM_LBUTTONDOWN);Poll();body_questions();
    Check(!Poll().buttons&&!Poll().right_trigger&&!Poll().lx,
          "entering body questions release-gates old movement and primary click before tabs or Exit");
    Key('A',false);Key('D',false);Message(WM_LBUTTONUP);clock_ms+=51;
    Key('D',true);Message(WM_LBUTTONDOWN);auto body_exit=Poll();
    Check(body_exit.buttons==input::kDpadRight&&body_exit.right_trigger==255,"fresh tab and Exit inputs work after the opening release gate");
    examine(false);body_exit=Poll();
    Check(!body_exit.buttons&&!body_exit.right_trigger&&!body_exit.left_trigger&&!body_exit.lx,
          "leaving body questions prevents held Exit and tab inputs spilling into combat or movement");
    Reset(true);question();Key('A',true);Key('D',true);Message(WM_LBUTTONDOWN);
    Check(!Poll().buttons&&!Poll().right_trigger&&!Poll().lx,"phone questions keep horizontal movement and mouse Exit inactive");
    Reset(true);auto tab_bindings=condemned2::DefaultInputPreferences();
    tab_bindings.bindings[size_t(condemned2::InputAction::MoveLeft)]={VK_LBUTTON,'U'};
    tab_bindings.bindings[size_t(condemned2::InputAction::MoveRight)]={0,'O'};
    tab_bindings.bindings[size_t(condemned2::InputAction::PrimaryAttack)]={0,'V'};
    tab_bindings.bindings[size_t(condemned2::InputAction::GunMelee)]={};
    Check(condemned2::SetInputPreferences(tab_bindings),"forensic tabs and Exit accept remapped keyboard alternates");body_questions();
    Message(WM_LBUTTONDOWN);Check(!Poll().buttons&&!Poll().right_trigger,"mouse-bound movement cannot navigate forensic tabs");
    Message(WM_LBUTTONUP);clock_ms+=51;
    for(auto [key,button]:{std::pair{'U',input::kDpadLeft},{'O',input::kDpadRight}}) {
        Key(key,true);Check(Poll().buttons==button&&!Poll().right_trigger,"rebound keyboard tab input matches its prompt action");
        Key(key,false);clock_ms+=51;
    }
    Key('V',true);Check(Poll().right_trigger==255&&!Poll().buttons,"rebound PrimaryAttack keyboard alternate invokes native forensic Exit only");
    Key('V',false);clock_ms+=51;Key('A',true);Key('D',true);Message(WM_LBUTTONDOWN);
    Check(!Poll().buttons&&!Poll().right_trigger,"old defaults cannot trigger remapped forensic tabs or Exit");
    for(int interruption=0;interruption<6;++interruption) {
        Reset(true);body_questions();Key('A',true);Message(WM_LBUTTONDOWN);Poll();
        if(interruption==0)condemned2::SetGameplayInput(false);
        if(interruption==1)condemned2::SetTutorialInput(true);
        if(interruption==2)condemned2::SetSettingsMenuOpen(true);
        if(interruption==3)foreground=reinterpret_cast<HWND>(2);
        if(interruption==4)condemned2::PublishSaveNotice(condemned2::SaveNoticeKind::PreparingLoad,"Loading");
        if(interruption==5)clock_ms+=251;
        const auto p=Poll();
        Check(!p.buttons&&!p.right_trigger&&!p.left_trigger&&!p.lx,
              "pause, hint, settings, focus, loading and expired ownership release forensic tabs and Exit");
    }
    Reset(true);body_questions();input::Pad body_controller{true,input::kDpadLeft|input::kDpadRight|input::kA,123,234,10000,20000,30000,4000};
    condemned2::KeyboardPad(0,body_controller);
    Check(body_controller.buttons==(input::kDpadLeft|input::kDpadRight|input::kA)&&body_controller.left_trigger==123&&
          body_controller.right_trigger==234&&body_controller.lx==10000&&body_controller.ly==20000&&body_controller.rx==30000&&body_controller.ry==4000,
          "forensic tab and Exit mappings preserve the complete original physical-controller report");
    for(bool melee:{true,false}) {
        Reset(true);condemned2::SetMeleeInput(melee);examine();Message(WM_RBUTTONDOWN);
        Check(Poll().left_trigger==255 && !Poll().right_trigger && !Poll().buttons,
              "RMB holds native examination LT independent of previous weapon");
        body_questions();
        Check(Poll().left_trigger==255,"held examination trigger survives answer-list handoff");
        Key('W',true);auto p=Poll();
        Check(p.left_trigger==255 && p.buttons==input::kDpadUp && !p.right_trigger && !p.ly,
              "held aim coexists with keyboard answer scrolling without movement");
        Key('W',false);clock_ms+=51;Key('S',true);Key('E',true);p=Poll();
        Check(p.left_trigger==255 && p.buttons==(input::kDpadDown|input::kA),"held aim coexists with answer selection");
        Check(!condemned2::InteractHeld(),"answer Select cannot also grab a body");
        examine();p=Poll();
        Check(p.left_trigger==255 && !p.buttons && !p.ly,"accepting an answer preserves held aim but releases Select and navigation");
        body_questions();Check(Poll().left_trigger==255,"repeated answer phases retain the same physical aim hold");
        Message(WM_RBUTTONUP);Check(!Poll().left_trigger,"releasing aim clears LT immediately without tap-duration tail");
        Message(WM_RBUTTONDOWN);Check(Poll().left_trigger==255,"a fresh aim press works while a body question is shown");
        question();Check(!Poll().left_trigger,"phone questions never inherit a body examination trigger");
        examine();Check(!Poll().left_trigger,"leaving phone questions cannot resurrect the old held aim");
    }
    Reset(true);Key('W',true);Message(WM_RBUTTONDOWN);Poll();examine();
    Check(Poll().ly>0 && !Poll().left_trigger,"entering examination gates old aim without stopping movement");
    Message(WM_RBUTTONUP);Message(WM_RBUTTONDOWN);Key('E',true);
    Check(Poll().left_trigger==255 && !Poll().buttons,"E does not simultaneously Activate while aiming at evidence");
    Raw(25,-20);auto examine_motion=condemned2::ConsumeMouseDelta();
    Check(examine_motion.x==25 && examine_motion.y==-20,"free examination retains mouse looking");
    Message(WM_LBUTTONDOWN);Check(Poll().right_trigger==255,"primary click uses only the other forensic trigger");
    examine(false,202);Check(Poll().left_trigger==255,"unrelated movie does not clear the held examination trigger");
    examine();Check(Poll().left_trigger==255,"same mode refresh never drops a physical aim hold");
    Message(WM_LBUTTONUP);clock_ms+=51;
    examine(false);Check(!Poll().left_trigger && !Poll().right_trigger,"actual evidence exit suppresses held aim before normal combat resumes");
    Reset(true);examine();Message(WM_RBUTTONDOWN);body_questions(202);
    Check(!Poll().left_trigger,"a replacement movie never inherits another owner's held aim");
    Reset(true);examine();Message(WM_RBUTTONDOWN);Key('W',true);clock_ms+=251;
    Check(!Poll().left_trigger && Poll().ly>0,"expired examination lease clears aim and preserves locomotion");
    Reset(true);examine();Message(WM_RBUTTONDOWN);Key('W',true);Poll();
    condemned2::SetGameplayInput(false,true);condemned2::SetGameplayInput(true);
    Check(Poll().ly>0 && !Poll().left_trigger,"save-only pause keeps movement but clears examination aim");
    for(int interruption=0;interruption<5;++interruption) {
        Reset(true);examine();Message(WM_RBUTTONDOWN);body_questions();Poll();
        if(interruption==0)condemned2::SetGameplayInput(false);
        if(interruption==1)condemned2::SetTutorialInput(true);
        if(interruption==2)condemned2::SetSettingsMenuOpen(true);
        if(interruption==3)foreground=reinterpret_cast<HWND>(2);
        if(interruption==4)condemned2::PublishSaveNotice(condemned2::SaveNoticeKind::PreparingLoad,"Loading");
        const auto p=Poll();Check(!p.left_trigger && !p.right_trigger && !p.buttons,
                                 "pause, tutorial, settings, focus and loading clear held forensic aim");
    }
    for(bool questions:{false,true}) {
        Reset(true);examine();if(questions)body_questions();
        input::Pad physical{true,input::kA|input::kB,123,234,10000,20000,30000,4000};
        condemned2::KeyboardPad(0,physical);
        Check(physical.buttons==(input::kA|input::kB) && physical.left_trigger==123 && physical.right_trigger==234 &&
              physical.lx==10000 && physical.ly==20000 && physical.rx==30000 && physical.ry==4000,
              "forensic aim and questions preserve original physical controller data");
    }
    Reset(true);examine();Key('R',true);Check((Poll().buttons&input::kX)!=0,"examination retains forensic tool activation");
    condemned2::ObserveToolWheel(102,0x123400,true);Check(condemned2::GetToolWheelPointer().active,"examination allows tool wheel");
    examine(false);Raw(120,0);Check(condemned2::GetToolWheelPointer().selection==3,"hiding examination prompt does not clear active tools");
    for(bool melee:{true,false}) {
        Reset(true);condemned2::SetMeleeInput(melee);examine();Message(WM_RBUTTONDOWN);Key('E',true);Poll();
        examine(false);auto camera=Poll();
        Check(!camera.buttons&&!camera.left_trigger&&!camera.right_trigger,
              "camera owner handoff release-gates prior examination aim and Select");
        Message(WM_RBUTTONUP);Key('E',false);clock_ms+=51;
        Key('W',true);camera=Poll();
        Check(camera.ly==32767&&!camera.buttons,"camera W uses native ForwardAxis to focus without an answer-list D-pad event");
        Key('W',false);clock_ms+=51;Key('S',true);camera=Poll();
        Check(camera.ly==-32767&&!camera.buttons,"camera S reverses native focus axis");
        Key('S',false);clock_ms+=51;Key('E',true);camera=Poll();
        Check(camera.buttons==input::kA&&!camera.ly,"camera fresh E emits native TakePhoto A after leaving Examine");
        Key('E',false);clock_ms+=51;Key('R',true);camera=Poll();
        Check(camera.buttons==input::kX,"camera R emits native ToggleTools X to exit");
    }
    for(uint32_t key:{uint32_t('V'),uint32_t(VK_LBUTTON),uint32_t(VK_RBUTTON),uint32_t(VK_MBUTTON)}) {
        Reset(true);auto bindings=condemned2::DefaultInputPreferences();
        bindings.bindings[size_t(condemned2::InputAction::SecondaryAttack)]={0,key};
        for(auto action:{condemned2::InputAction::PrimaryAttack,condemned2::InputAction::Block,condemned2::InputAction::GunMelee})
            if(bindings.bindings[size_t(action)].primary==key)bindings.bindings[size_t(action)]={};
        Check(condemned2::SetInputPreferences(bindings),"aim accepts a rebound keyboard or mouse alternate");examine();
        const UINT down=key==VK_LBUTTON?WM_LBUTTONDOWN:key==VK_RBUTTON?WM_RBUTTONDOWN:WM_MBUTTONDOWN;
        const UINT up=key==VK_LBUTTON?WM_LBUTTONUP:key==VK_RBUTTON?WM_RBUTTONUP:WM_MBUTTONUP;
        if(key=='V')Key(key,true);else Message(down);
        Check(Poll().left_trigger==255 && !Poll().right_trigger,"remapped examination aim sends only native LT");
        body_questions();Key('E',true);Check(Poll().left_trigger==255 && Poll().buttons==input::kA,"rebound hold survives keyboard Select");
        if(key=='V')Key(key,false);else Message(up);
        Check(!Poll().left_trigger,"rebound aim release is immediate");
    }
    Reset(true);auto dual_aim=condemned2::DefaultInputPreferences();
    dual_aim.bindings[size_t(condemned2::InputAction::SecondaryAttack)].alternate='V';
    dual_aim.bindings[size_t(condemned2::InputAction::GunMelee)]={};
    Check(condemned2::SetInputPreferences(dual_aim),"two aim bindings accepted");examine();Message(WM_RBUTTONDOWN);Key('V',true);
    body_questions();Message(WM_RBUTTONUP);Check(Poll().left_trigger==255,"releasing one aim binding preserves the other held binding");
    Key('V',false);Check(!Poll().left_trigger,"releasing both aim bindings removes LT");
    for (auto [key, expected] : {std::pair{'W', input::kDpadUp}, {'S', input::kDpadDown}, {'E', input::kA}}) {
        Reset(true); question(); Key(key, true); auto answer = Poll();
        Check(answer.buttons == expected && !answer.lx && !answer.ly && !answer.rx && !answer.ry &&
              !answer.left_trigger && !answer.right_trigger, "question keyboard sends native navigation/Activate without movement or attacks");
        Check(!condemned2::InteractHeld(), "question Select cannot grab or drag a body");
        question(false, 202); Check(Poll().buttons == expected, "unrelated movie cannot clear question ownership");
        question(false); Key(key, true, true); answer = Poll();
        Check(!answer.buttons && !answer.ly, "held question key cannot spill into gameplay after answer dismissal");
    }
    Reset(true); Key('W', true); Key('E', true); Poll(); question();
    Check(!Poll().buttons && !Poll().ly, "entering question list requires releasing prior movement/Use");
    Key('W', false); Key('E', false); Key('W', true);
    Check(Poll().buttons == input::kDpadUp, "fresh navigation works after entering release gate");
    Reset(true); question(); Message(WM_LBUTTONDOWN); Message(WM_RBUTTONDOWN); Message(WM_MBUTTONDOWN);
    Message(WM_MOUSEWHEEL, uintptr_t(120) << 16); Raw(25, -20);
    auto answer = Poll();
    Check(!answer.buttons && !answer.left_trigger && !answer.right_trigger && !answer.ly,
          "question list has no mouse click/wheel navigation or attacks");
    auto question_motion = condemned2::ConsumeMouseDelta();
    Check(!question_motion.x && !question_motion.y && condemned2::ConsumeMenuMouseEvents().events.empty(),
          "question screen discards camera motion and queues no mouse menu events");
    Key(VK_F5, true); Check(condemned2::TakeSaveHotkey() == condemned2::SaveHotkey::None,
                           "question navigation cannot start a gameplay save command");
    Reset(true); question(); Key(VK_ESCAPE, true);
    Check(Poll().buttons == input::kStart, "keyboard pause still works while a question owns navigation");
    Reset(true); question(); Key('S', true); clock_ms += 251;
    Check(!Poll().buttons && !Poll().ly, "expired question owner clears held keys before gameplay resumes");
    Reset(true); question(); Key('W', true); condemned2::SetGameplayInput(false); Poll();
    condemned2::SetGameplayInput(true); Key('W', true, true);
    Check(!Poll().buttons && !Poll().ly, "pause and resume never reuse question navigation as locomotion");
    Reset(true); question(); Key('W',true); Poll();
    condemned2::SetGameplayInput(false,true); condemned2::SetGameplayInput(true); Key('W',true,true);
    Check(!Poll().buttons && !Poll().ly, "checkpoint pause cannot retain question scrolling as gameplay movement");
    Reset(true); question(); Key('E', true); condemned2::SetTutorialInput(true); Poll();
    condemned2::SetTutorialInput(false); Key('E', true, true);
    Check(!Poll().buttons, "tutorial interruption cancels held question confirmation");
    Reset(true); question(); input::Pad question_controller{true,input::kA|input::kDpadDown,123,234,10000,20000,30000,4000};
    condemned2::KeyboardPad(0,question_controller);
    Check(question_controller.buttons == (input::kA|input::kDpadDown) && question_controller.left_trigger == 123 &&
          question_controller.right_trigger == 234 && question_controller.lx == 10000 && question_controller.ly == 20000 &&
          question_controller.rx == 30000 && question_controller.ry == 4000, "question keyboard routing preserves original controller report");
    Reset(true); auto question_bindings = condemned2::DefaultInputPreferences();
    question_bindings.bindings[size_t(condemned2::InputAction::MoveForward)] = {'U', 'O'};
    question_bindings.bindings[size_t(condemned2::InputAction::MoveBackward)] = {0, 'P'};
    question_bindings.bindings[size_t(condemned2::InputAction::Interact)] = {VK_LBUTTON, 'V'};
    question_bindings.bindings[size_t(condemned2::InputAction::PrimaryAttack)] = {};
    question_bindings.bindings[size_t(condemned2::InputAction::GunMelee)] = {};
    Check(condemned2::SetInputPreferences(question_bindings), "question fixture accepts remapped primary and alternate keys");
    Check(condemned2::KeyboardBindingKey(question_bindings,condemned2::InputAction::MoveForward)=='U' &&
          condemned2::KeyboardBindingKey(question_bindings,condemned2::InputAction::MoveBackward)=='P' &&
          condemned2::KeyboardBindingKey(question_bindings,condemned2::InputAction::Interact)=='V',
          "question prompts choose first keyboard binding and skip mouse primary");
    for (auto [key, expected] : {std::pair{'U',input::kDpadUp}, {'O',input::kDpadUp}, {'P',input::kDpadDown}, {'V',input::kA}}) {
        question(); Key(key, true); Check(Poll().buttons == expected, "remapped question binding sends matching native action");
        Key(key, false); clock_ms += 51; Poll();
    }
    question(); Key('W',true); Key('S',true); Key('E',true); Message(WM_LBUTTONDOWN);
    Check(!Poll().buttons, "original keys and rebound mouse button are inactive in keyboard-only questions");
    question_bindings.bindings[size_t(condemned2::InputAction::Interact)] = {VK_LBUTTON,0};
    Check(!condemned2::KeyboardBindingKey(question_bindings,condemned2::InputAction::Interact),
          "mouse-only question action has no misleading keyboard prompt");
    auto wheel = [] { Key('R',true); Poll(); condemned2::ObserveToolWheel(102,0x123400,true); };
    for (const auto [dx,dy,selection] : {std::tuple{0,-120,1}, { -120,0,2}, {120,0,3}, {0,120,4}}) {
        Reset(true); wheel(); auto pointer=condemned2::GetToolWheelPointer();
        Check(pointer.active && !pointer.offset.x && !pointer.offset.y && !pointer.selection,"tool wheel opens with a centered neutral marker");
        Raw(dx,dy); pointer=condemned2::GetToolWheelPointer();
        Check(pointer.active && pointer.selection==selection && std::abs(std::hypot(pointer.offset.x,pointer.offset.y)-1.f)<.001f,
              "tool wheel mouse position and native cardinal candidate agree");
        const auto wheel_motion=condemned2::ConsumeMouseDelta();
        Check(!wheel_motion.x&&!wheel_motion.y&&!Poll().lx&&!Poll().ly,"tool wheel mouse movement does not move camera or movement stick");
        Check(!condemned2::ConsumeToolWheelSelection(0x123400),"moving toward a tool previews without equipping before release");
        Key('R',false);
        Check(condemned2::ConsumeToolWheelSelection(0x123400)==unsigned(selection),"fresh tool-key release commits native candidate");
        Check(!condemned2::ConsumeToolWheelSelection(0x123400)&&!condemned2::GetToolWheelPointer().active,"tool selection is consumed once and overlay ends immediately");
    }
    Reset(true);wheel();Raw(12,0);Key('R',false);
    Check(!condemned2::ConsumeToolWheelSelection(0x123400),"release inside central deadzone retains original tool cancellation");
    Reset(true);wheel();Raw(100000,100000);auto pointer=condemned2::GetToolWheelPointer();
    Check(std::hypot(pointer.offset.x,pointer.offset.y)<=1.001f&&pointer.selection==4,"large diagonal input is bounded and has stable cardinal tie-break");
    Reset(true);Key('W',true);Key('E',true);wheel();
    Check(Poll().buttons==input::kX&&!Poll().ly&&!condemned2::InteractHeld(),"opening wheel gates prior movement/Use while retaining its held opener");
    Key('W',false);Key('W',true);Check(Poll().ly==32767,"fresh keyboard tool navigation remains available before mouse ownership");
    Raw(100,0);Key('W',false);Key('W',true);Message(WM_LBUTTONDOWN);
    Check(Poll().buttons==input::kX&&!Poll().ly&&!Poll().left_trigger,"mouse-owned wheel suppresses movement-stick commit and attacks");
    Key('R',false);Check(condemned2::ConsumeToolWheelSelection(0x123400)==3,"wheel candidate commits through original native index");
    Check(!Poll().ly&&!Poll().left_trigger,"held gameplay keys pressed inside wheel cannot leak after commit");
    for (unsigned cancel=0;cancel<9;++cancel) {
        Reset(true);wheel();Raw(100,0);
        if(cancel==0)Message(WM_KILLFOCUS);
        if(cancel==1)condemned2::SetGameplayInput(false);
        if(cancel==2)condemned2::SetTutorialInput(true);
        if(cancel==3)condemned2::SetSettingsMenuOpen(true);
        if(cancel==4)Key(VK_ESCAPE,true);
        if(cancel==5)clock_ms+=251;
        if(cancel==6)condemned2::PublishSaveNotice(condemned2::SaveNoticeKind::PreparingLoad,"Loading...");
        if(cancel==7){input::Pad controller{true,input::kX};condemned2::KeyboardPad(0,controller);}
        if(cancel==8)condemned2::ObserveToolWheel(102,0x123400,false);
        Key('R',false);
        Check(!condemned2::ConsumeToolWheelSelection(0x123400),"pause,focus,modal,expiry,loading,controller and closure cancel mouse tool commit");
    }
    Reset(true);wheel();Raw(100,0);Key('R',false);
    Check(!condemned2::ConsumeToolWheelSelection(0x999900)&&!condemned2::ConsumeToolWheelSelection(0x123400),
          "wrong native component cannot consume or replay mouse tool release");
    Reset(true);wheel();Raw(100,0);condemned2::ObserveToolWheel(202,0,false);
    Check(condemned2::GetToolWheelPointer().selection==3,"unrelated movie cannot clear active tool preview");
    condemned2::ObserveToolWheel(102,0x999900,true);
    Check(!condemned2::GetToolWheelPointer().selection,"new native component resets old tool candidate");
    Reset(true);wheel();Key('R',false);Key('R',true);condemned2::ObserveToolWheel(102,0x123400,false);wheel();
    Check(!condemned2::GetToolWheelPointer().selection,"reopening tool panel resets pointer to center");
    Reset(true);wheel();Raw(100,0);Key('R',false);clock_ms+=251;
    Check(!condemned2::ConsumeToolWheelSelection(0x123400),"delayed stale release never equips a tool");
    Reset(true);auto tool_bindings=condemned2::DefaultInputPreferences();
    tool_bindings.bindings[size_t(condemned2::InputAction::Forensics)]={VK_MBUTTON,'V'};
    tool_bindings.bindings[size_t(condemned2::InputAction::Block)]={};
    tool_bindings.bindings[size_t(condemned2::InputAction::GunMelee)]={};
    Check(condemned2::SetInputPreferences(tool_bindings),"tool opener accepts rebound mouse and alternate keyboard bindings");
    Message(WM_MBUTTONDOWN);Key('V',true);Poll();condemned2::ObserveToolWheel(102,0x123400,true);Raw(-120,0);
    Message(WM_MBUTTONUP);Check(!condemned2::ConsumeToolWheelSelection(0x123400),"one of two held opener bindings cannot commit prematurely");
    Key('V',false);Check(condemned2::ConsumeToolWheelSelection(0x123400)==2,"last rebound opener release commits selected tool");
    auto save_pause = [] {
#ifdef C2_TEST_LEGACY_SAVE_PAUSE
        condemned2::SetGameplayInput(false); // Exact previous checkpoint/menu decision.
#else
        condemned2::SetGameplayInput(false,true);
#endif
    };
    Reset(true);Key('W',true);Check(Poll().ly==32767,"forward held before checkpoint");
    save_pause();Key('W',true,true);save_pause();
    Check(!Poll().ly&&!Poll().buttons,"save pause emits neither movement nor menu navigation");
    condemned2::SetGameplayInput(true);Check(Poll().ly==32767,"continuous forward hold resumes after checkpoint pause");
    for (unsigned stop=0;stop<10;++stop) {
        Reset(true);Key('W',true);Poll();save_pause();
        if(stop==0){Key('W',false);Key('W',true);}
        if(stop==1)Key('W',false);
        if(stop==2){Message(WM_KILLFOCUS);Message(WM_SETFOCUS);}
        if(stop==3)condemned2::SetGameplayInput(false);
        if(stop==4){condemned2::SetTutorialInput(true);condemned2::SetTutorialInput(false);}
        if(stop==5){condemned2::SetSettingsMenuOpen(true);condemned2::SetSettingsMenuOpen(false);}
        if(stop==6)condemned2::SetInputPreferences(condemned2::GetInputPreferences());
        if(stop==7){app::Get().players[0].keyboard=false;Poll();app::Get().players[0].keyboard=true;}
        if(stop==8){ImGui::test_io.WantCaptureKeyboard=true;Poll();ImGui::test_io.WantCaptureKeyboard=false;}
        if(stop==9){minimized=true;save_pause();minimized=false;}
        save_pause();condemned2::SetGameplayInput(true);Key('W',true,true);
        Check(!Poll().ly,"release/repress or real input context change cancels checkpoint hold recovery");
    }
    Reset(true);Key('W',true);Key('E',true);Key('F',true);Message(WM_LBUTTONDOWN);Poll();save_pause();
    Message(WM_MOUSEMOVE,0,(20<<16)|10);Message(WM_RBUTTONDOWN);Key('G',true);Key('S',true);
    Check(condemned2::ConsumeMenuMouseEvents().events.empty(),"save popup receives no synthetic menu pointer input");
    Check(!Poll().buttons&&!Poll().left_trigger&&!Poll().right_trigger,"held and fresh actions are neutral while saving");
    condemned2::SetGameplayInput(true);auto resumed=Poll();
    Check(resumed.ly==32767&&!resumed.buttons&&!resumed.left_trigger&&!resumed.right_trigger&&!condemned2::InteractHeld(),
          "checkpoint resumes only prior locomotion, never Use/attack/flashlight or newly pressed movement");
    Reset(true);auto save_preferences=condemned2::GetInputPreferences();
    save_preferences.bindings[size_t(condemned2::InputAction::MoveForward)]={0,'U'};
    Check(condemned2::SetInputPreferences(save_preferences),"checkpoint fixture remaps alternate locomotion binding");
    Key('U',true);Key(VK_CONTROL,true);Poll();save_pause();condemned2::SetGameplayInput(true);
    Check(Poll().ly==12000,"alternate direction and continuously held walk modifier resume together");
    Reset(true);Key('W',true);Key(VK_SHIFT,true);Poll();save_pause();condemned2::SetGameplayInput(true);
    Check(Poll().ly==32767&&Poll().buttons==input::kLeftShoulder,"sprint modifier resumes with locomotion");
    for(uint32_t key:{uint32_t('U'),uint32_t('4'),uint32_t(VK_OEM_1),uint32_t(VK_F2),uint32_t(VK_RETURN),uint32_t(VK_ESCAPE),uint32_t(VK_F1)}) {
        Reset();condemned2::ObserveTitleScreen(10,true);condemned2::ObserveTitleScreen(11,false);
        Key(key,true);Check(Poll().buttons==input::kStart,"fresh arbitrary title key emits only native Start");
        condemned2::ObserveTitleScreen(10,false);clock_ms+=51;
        Key(key,true,true);Check(!Poll().buttons,"held title key cannot activate or cancel next menu");
        Key(key,false);
    }
    Reset();Key(VK_F1,true);condemned2::ObserveTitleScreen(10,true);
    Check(!Poll().buttons,"previously held F1 alias is release-gated when title becomes visible");
    Reset();Key('U',true);condemned2::ObserveTitleScreen(10,true);Key('U',true,true);
    Check(!Poll().buttons,"key held before title appears cannot advance it");Key('U',false);Key('U',true);
    Check(Poll().buttons==input::kStart,"release then fresh press advances title");
    Key('U',false);Key('4',true);Key('4',false);
    Check(condemned2::menu_pulse_count==0,"fresh second key cannot queue a duplicate while Start is held");
    clock_ms+=51;Check(!Poll().buttons,"Start transitions through its neutral gap");
    Key('4',true);Key('4',false);Check(condemned2::menu_pulse_count==0,"fresh second key cannot queue a duplicate during neutral gap");
    clock_ms+=51;Poll();condemned2::ObserveTitleScreen(10,true);Key('4',true);
    Check(Poll().buttons==input::kStart,"fresh retry after pulse and gap can recover an ignored early Start while title remains visible");
    clock_ms+=51;Poll();clock_ms+=51;Poll();Key('4',true,true);
    Check(!Poll().buttons,"held retry key never creates another title Start");
    Reset();condemned2::ObserveTitleScreen(10,true);clock_ms+=251;Key('4',true);
    Check(!Poll().buttons,"unloaded or stale title cannot consume unrelated input");
    Reset();condemned2::ObserveTitleScreen(10,true);Message(WM_KILLFOCUS);Key('4',true);
    Check(!Poll().buttons,"focus loss invalidates title eligibility");
    for(uint32_t modifier:{uint32_t(VK_CONTROL),uint32_t(VK_MENU),uint32_t(VK_LWIN),uint32_t(VK_SHIFT)}) {
        Reset();condemned2::ObserveTitleScreen(10,true);Key(modifier,true);
        Check(!Poll().buttons,"modifier alone leaves title screen unchanged");
        if(modifier!=VK_SHIFT){Key(VK_F1,true);Check(!Poll().buttons,"system shortcut does not start title through F1 alias");}
    }
    Reset();condemned2::ObserveTitleScreen(10,true);Message(WM_SYSKEYDOWN,VK_F4);
    Check(!Poll().buttons,"system key messages stay with Windows rather than title activation");
    for(int blocked=0;blocked<4;++blocked) {
        Reset();condemned2::ObserveTitleScreen(10,true);
        if(blocked==0)foreground=nullptr;
        if(blocked==1)minimized=true;
        if(blocked==2)ImGui::test_io.WantCaptureKeyboard=true;
        if(blocked==3)app::Get().players[0].keyboard=false;
        Key('4',true);Check(!Poll().buttons,"blocked host input cannot start title");
    }
    Reset(true);condemned2::MouseDelta tuning{};
    Check(!condemned2::ApplyAntennaMouse(true,tuning)&&condemned2::AntennaInputActive(),"native antenna entry starts neutral without inventing stick input");
    Raw(50,-25);const auto camera_tuning=condemned2::ConsumeMouseDelta();
    Check(camera_tuning.x==0&&camera_tuning.y==0,"tuning mouse is not also applied to camera");
    Check(condemned2::ApplyAntennaMouse(true,tuning)&&std::abs(tuning.x-.2f)<.00001f&&std::abs(tuning.y-.1f)<.00001f,
        "tuning axes retain independent raw delta after the camera consumes its buffer");
    tuning={};Check(condemned2::ApplyAntennaMouse(true,tuning)&&std::abs(tuning.x-.2f)<.00001f,"mouse stop holds stable absolute tuning position");
    Raw(10000,-10000);tuning={};condemned2::ApplyAntennaMouse(true,tuning);
    Check(std::abs(std::hypot(tuning.x,tuning.y)-1)<.00001f,"mouse tuning remains within the physical stick unit disk");
    tuning={.3f,.4f};Raw(500,500);
    Check(!condemned2::ApplyAntennaMouse(true,tuning)&&tuning.x==.3f&&tuning.y==.4f,"native controller or IJKL axes take priority without modification");
    tuning={};Check(!condemned2::ApplyAntennaMouse(true,tuning)&&tuning.x==0&&tuning.y==0,"native stick release is not replaced by stale mouse ownership");
    Raw(-25,25);tuning={};condemned2::ApplyAntennaMouse(true,tuning);
    Check(std::abs(tuning.x-.2f)<.00001f&&std::abs(tuning.y-.3f)<.00001f,"fresh mouse motion resumes from last real stick position");
    Key('E',true);Check(!condemned2::InteractHeld()&&!condemned2::InteractContextActive(),"antenna mode cannot start or retain a corpse Use context");
    condemned2::ApplyAntennaMouse(false,tuning);Check(!condemned2::AntennaInputActive()&&!condemned2::InteractHeld(),"leaving antenna requires Use release before another interaction hold");
    tuning={};Check(!condemned2::ApplyAntennaMouse(true,tuning)&&tuning.x==0&&tuning.y==0,"new antenna interaction discards previous position");
    Raw(10,20);Message(WM_KILLFOCUS);Check(!condemned2::AntennaInputActive(),"focus loss clears antenna input mode and motion");
    Reset(true);tuning={};condemned2::ApplyAntennaMouse(true,tuning);Raw(10,20);condemned2::SetTutorialInput(true);
    Check(!condemned2::AntennaInputActive(),"tutorial entry clears antenna mouse ownership immediately");
    Reset(true);tuning={};condemned2::ApplyAntennaMouse(true,tuning);condemned2::SetSettingsMenuOpen(true);
    Check(!condemned2::AntennaInputActive(),"settings entry clears antenna state");
    Reset(true);tuning={};condemned2::ApplyAntennaMouse(true,tuning);condemned2::SetGameplayInput(false);
    Check(!condemned2::AntennaInputActive(),"native menu or loading transition clears antenna state");
    Reset(true);tuning={NAN,0};Check(!condemned2::ApplyAntennaMouse(true,tuning)&&std::isnan(tuning.x),"invalid native axis is preserved without injecting or activating mouse");
    Reset(true);Check(condemned2::InteractContextActive()&&!condemned2::InteractHeld(),"active gameplay context does not require a held Use key");Key('E',true);
    const auto refresh_before=tutorial_refreshes;
    Check(condemned2::InteractContextActive(false)&&tutorial_refreshes==refresh_before,"physics-safe context query performs no native tutorial refresh");
    foreground=nullptr;Check(!condemned2::InteractContextActive(false)&&tutorial_refreshes==refresh_before,"cached query observes immediate focus loss without any guest call");
    foreground=reinterpret_cast<HWND>(1);Key('E',false);Key('E',true);
    Check(condemned2::InteractHeld()&&(Poll().buttons&input::kA),"physical Interact query preserves the existing native pickup edge");
    Key('E',false);
    Check(!condemned2::InteractHeld()&&(Poll().buttons&input::kA),"physical release ends hold immediately without consuming native 50ms tap latch");
    Check(condemned2::InteractContextActive(),"ordinary key release preserves toggle-grab eligibility");
    Reset(true);auto held_preferences=condemned2::DefaultInputPreferences();
    held_preferences.bindings[size_t(condemned2::InputAction::Interact)]={'U','O'};
    condemned2::SetInputPreferences(held_preferences);
    for(auto key:{'U','O'}) {Key(key,true);Check(condemned2::InteractHeld(),"primary and alternate physical Use holds are supported");Key(key,false);Check(!condemned2::InteractHeld(),"either bound Use key releases immediately");}
    for(const auto mouse:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2}) {
        Reset(true);held_preferences=condemned2::DefaultInputPreferences();
        for(auto& binding:held_preferences.bindings)if(binding.primary==uint32_t(mouse))binding={};
        held_preferences.bindings[size_t(condemned2::InputAction::Interact)]={uint32_t(mouse),0};
        condemned2::SetInputPreferences(held_preferences);
        const UINT down=mouse==VK_LBUTTON?WM_LBUTTONDOWN:mouse==VK_RBUTTON?WM_RBUTTONDOWN:mouse==VK_MBUTTON?WM_MBUTTONDOWN:WM_XBUTTONDOWN;
        const UINT up=mouse==VK_LBUTTON?WM_LBUTTONUP:mouse==VK_RBUTTON?WM_RBUTTONUP:mouse==VK_MBUTTON?WM_MBUTTONUP:WM_XBUTTONUP;
        const uintptr_t flags=mouse==VK_XBUTTON1?uintptr_t(XBUTTON1)<<16:mouse==VK_XBUTTON2?uintptr_t(XBUTTON2)<<16:0;
        Message(down,flags);Check(condemned2::InteractHeld(),"all five mouse buttons can supply held Use");
        Message(up,flags);Check(!condemned2::InteractHeld(),"mouse Use release is not extended by tap latch");
    }
    Reset(true);Key('E',true);condemned2::SetGameplayInput(false);condemned2::SetGameplayInput(true);
    Check(!condemned2::InteractHeld(),"menu transition cannot resume an old Use hold");
    Key('E',false);Key('E',true);condemned2::SetTutorialInput(true);condemned2::SetTutorialInput(false);
    Check(!condemned2::InteractHeld(),"tutorial dismissal requires release before a new gameplay Use hold");
    Key('E',false);Key('E',true);condemned2::SetSettingsMenuOpen(true);condemned2::SetSettingsMenuOpen(false);
    Check(!condemned2::InteractHeld(),"host settings release gate suppresses a held Use after close");
    Key('E',false);Key('E',true);foreground=nullptr;Check(!condemned2::InteractHeld()&&!condemned2::InteractContextActive(),"focus loss releases Use context even before a new pad poll");
    foreground=reinterpret_cast<HWND>(1);Check(!condemned2::InteractHeld(),"returning focus cannot resurrect Use");
    Key('E',false);Key('E',true);ImGui::test_io.WantCaptureMouse=true;Check(!condemned2::InteractHeld(),"ImGui ownership blocks held Use");
    ImGui::test_io.WantCaptureMouse=false;Check(!condemned2::InteractHeld(),"closing ImGui capture requires fresh physical Use press");
    Reset(true);auto physical_use=[](bool down,int port=0) {input::Pad pad{true,uint16_t(down?input::kA:0)};condemned2::KeyboardPad(port,pad);return pad;};
    physical_use(false);Check(physical_use(true).buttons==input::kA&&condemned2::InteractHeld(),"primary physical controller A holds Use without changing guest report");
    physical_use(false);Check(!condemned2::InteractHeld(),"controller release clears Use");
    physical_use(true,1);Check(!condemned2::InteractHeld(),"another player controller cannot grab for the local primary player");
    physical_use(true);condemned2::SetTutorialInput(true);Check(!condemned2::InteractHeld(),"tutorial blocks controller Use hold");
    condemned2::SetTutorialInput(false);physical_use(true);Check(!condemned2::InteractHeld(),"held controller A cannot restart Use after tutorial closes");
    physical_use(false);physical_use(true);Check(condemned2::InteractHeld(),"controller Use resumes after a real neutral sample and fresh A press");
    Message(WM_KILLFOCUS);physical_use(true);Check(!condemned2::InteractHeld(),"focus transition retains controller A release gate");
    physical_use(false);app::Get().players[0].keyboard=false;physical_use(true);
    Check(condemned2::InteractHeld(),"controller Use remains available with keyboard port disabled");
    input::Pad disconnected;condemned2::KeyboardPad(0,disconnected);Check(!condemned2::InteractHeld(),"controller disconnect releases held Use");
    Reset();
    Check(Poll().connected && !clipped, "idle keyboard connected; menu cursor free");
    Reset();condemned2::SetTutorialInput(true);Key('E',true);Key('E',false);
    Check(Poll().buttons==input::kB,"tutorial Interact tap emits only native dismiss B instead of menu A");
    clock_ms+=51;Check(!Poll().buttons,"tutorial tap releases normally");
    Key('E',true);Check(Poll().buttons==input::kB,"held tutorial Interact dismisses");
    condemned2::SetTutorialInput(false);condemned2::SetGameplayInput(true);Key('E',true,true);
    Check(!Poll().buttons,"closing tutorial consumes held Interact instead of interacting with gameplay");
    Key('E',false);Key('E',true);Check(Poll().buttons==input::kA,"fresh Interact works after tutorial dismissal release");
    Reset();Key('E',true);condemned2::SetTutorialInput(true);Key('E',true,true);
    Check(!Poll().buttons,"tutorial opening cannot reuse an already-held Interact press");
    Key('E',false);Key('E',true);Check(Poll().buttons==input::kB,"new press after opening release dismisses tutorial");
    Reset();auto tutorial_bindings=condemned2::DefaultInputPreferences();
    tutorial_bindings.bindings[size_t(condemned2::InputAction::Flashlight)]={};
    tutorial_bindings.bindings[size_t(condemned2::InputAction::Interact)]={'F','O'};
    Check(condemned2::SetInputPreferences(tutorial_bindings),"custom primary and alternate Interact bindings validate");
    condemned2::SetTutorialInput(true);Key('F',true);Key('F',false);Check(Poll().buttons==input::kB,"custom primary dismisses tutorial");
    clock_ms+=51;Key('O',true);Key('O',false);Check(Poll().buttons==input::kB,"alternate Interact dismisses tutorial");
    clock_ms+=51;Key('E',true);Check(Poll().buttons==input::kA,"unbound default E keeps ordinary menu semantics without becoming tutorial dismiss");
    for(UINT button:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2}){
        Reset();auto p=condemned2::DefaultInputPreferences();
        for(auto& binding:p.bindings)if(binding.primary==button)binding.primary=0;
        p.bindings[size_t(condemned2::InputAction::Interact)]={button,0};Check(condemned2::SetInputPreferences(p),"mouse Interact binding validates");
        condemned2::SetTutorialInput(true);
        const UINT down=button==VK_LBUTTON?WM_LBUTTONDOWN:button==VK_RBUTTON?WM_RBUTTONDOWN:button==VK_MBUTTON?WM_MBUTTONDOWN:WM_XBUTTONDOWN;
        const UINT up=button==VK_LBUTTON?WM_LBUTTONUP:button==VK_RBUTTON?WM_RBUTTONUP:button==VK_MBUTTON?WM_MBUTTONUP:WM_XBUTTONUP;
        const uintptr_t flag=button==VK_XBUTTON1?uintptr_t(XBUTTON1)<<16:button==VK_XBUTTON2?uintptr_t(XBUTTON2)<<16:0;
        Message(down,flag);Check(Poll().buttons==input::kB,"mouse-bound Interact emits tutorial B without cursor capture");
        Check(condemned2::ConsumeMenuMouseEvents().events.empty(),"mouse Interact cannot also click a native tutorial/menu target");
        condemned2::SetTutorialInput(false);condemned2::SetGameplayInput(true);Check(!Poll().buttons,"held mouse dismissal cannot interact after tutorial closes");
        Message(up,flag);Message(down,flag);Check(Poll().buttons==input::kA,"mouse Interact resumes after physical release");
    }
    Reset();condemned2::SetTutorialInput(true);condemned2::SetSettingsMenuOpen(true);Key('E',true);
    Check(!Poll().buttons,"host settings capture takes precedence over tutorial Interact");
    Reset();condemned2::SetTutorialInput(true);Key('E',true);Message(WM_KILLFOCUS);Check(!Poll().buttons,"focus loss clears tutorial dismiss input");
    Reset();condemned2::SetTutorialInput(true);input::Pad tutorial_pad{true,input::kA};condemned2::KeyboardPad(0,tutorial_pad);
    Check(tutorial_pad.buttons==input::kA,"physical controller buttons retain native tutorial behavior");
    Reset();native_tutorial=1;Key('E',true);
    Check(Poll().buttons==input::kB&&tutorial_refreshes>=2,"authoritative tutorial context refreshes on key event and keyboard poll");
    native_tutorial=0;Check(!Poll().buttons,"native tutorial dismissal is observed on next poll without camera or draw");
    Key('E',true,true);Check(!Poll().buttons,"poll-observed close gates the same held dismissal key");
    Key('E',false);Key('E',true);Check(Poll().buttons==input::kA,"fresh key after authoritative close keeps normal menu behavior");
    constexpr std::pair<int,uint16_t> common[] = {
        {VK_F1,input::kStart},{VK_BACK,input::kB},{VK_RETURN,input::kA},
        {VK_UP,input::kDpadUp},{VK_DOWN,input::kDpadDown},{VK_LEFT,input::kDpadLeft},{VK_RIGHT,input::kDpadRight},
        {VK_NUMPAD0,input::kA},{VK_NUMPAD1,input::kB},{VK_NUMPAD2,input::kX},{VK_NUMPAD3,input::kY},
        {VK_NUMPAD4,input::kLeftShoulder},{VK_NUMPAD6,input::kRightShoulder},
        {VK_NUMPAD7,input::kLeftThumb},{VK_NUMPAD9,input::kRightThumb},{VK_NUMPAD5,input::kBack},{VK_NUMPAD8,input::kStart},
        {'1',input::kY},{'2',input::kX},{'3',input::kA},
    };
    uint16_t coverage = 0;
    for (auto [key, expected] : common) { Reset(); Key(key,true); auto p = Poll(); Check(p.buttons == expected,"explicit common mapping"); coverage |= p.buttons; }
    Check(coverage == 0xF3FF, "all fourteen controller buttons covered");
    constexpr std::pair<int,uint16_t> game[] = {
        {'E',input::kA},{'F',input::kB},{'H',input::kY},{'R',input::kX},
        {VK_SHIFT,input::kLeftShoulder},{VK_SPACE,input::kRightThumb},{'G',input::kRightShoulder},
        {'B',input::kDpadDown},{'Q',input::kLeftThumb},{'T',input::kDpadUp},{VK_TAB,input::kBack},{VK_ESCAPE,input::kStart},
    };
    for (auto [key, expected] : game) { Reset(true); Key(key,true); Check(Poll().buttons == expected,"verified gameplay binding"); }
    for (int key : {int(VK_RETURN),int(VK_SPACE),int('E')}) { Reset(); Key(key,true); Check(Poll().buttons == input::kA,"menu confirm"); }
    Reset(); Key(VK_ESCAPE,true); Check(Poll().buttons == input::kB,"menu Escape back");
    Reset(); Key('W',true); Key('D',true); auto p = Poll(); Check(p.buttons == (input::kDpadUp|input::kDpadRight) && p.lx == 0,"WASD navigates menus");
    // Exact TU 821B61B8 remap; shipped movement uses the device's 7849/32768 deadzone.
    const auto native_axis=[](int raw) {
        const double value=raw/32768.0,deadzone=7849/32768.0;
        return std::copysign(std::max(0.0,(std::abs(value)-deadzone)/(1-deadzone)),value);
    };
    const auto movement_length=[&](input::Pad pad) {return std::hypot(native_axis(pad.lx),native_axis(pad.ly));};
    constexpr double movement_tolerance=1.5/(32768-7849);
    Reset(true); Key('W',true); Key('D',true); p=Poll();
    Check(std::abs(movement_length(p)-native_axis(32767))<movement_tolerance,"diagonal movement matches straight movement after native deadzone");
    Key(VK_CONTROL,true); p=Poll();
    Check(std::abs(movement_length(p)-native_axis(12000))<movement_tolerance && !p.buttons,"diagonal walk matches straight walk after native deadzone without extra actions");
    Key('A',true); Key('S',true); p=Poll(); Check(!p.lx && !p.ly,"opposing movement cancels");
    for(bool walk:{false,true})for(unsigned mask=0;mask<16;++mask) {
        Reset(true);
        const int movement_keys[]={'W','S','A','D'};
        for(unsigned i=0;i<4;++i)if(mask&(1u<<i))Key(movement_keys[i],true);
        if(walk)Key(VK_CONTROL,true);
        p=Poll();const int x=int(bool(mask&8))-int(bool(mask&4)),y=int(bool(mask&1))-int(bool(mask&2));
        const double radius=native_axis(walk?12000:32767),length=movement_length(p);
        Check(length<=radius && std::abs(length-((x||y)?radius:0))<movement_tolerance,"all movement combinations obey native run or walk speed");
        Check((x==0?p.lx==0:p.lx*x>0)&&(y==0?p.ly==0:p.ly*y>0),"movement signs and opposing keys preserved");
    }
    for(int analog:{-32768,-24000,12000,32767})for(bool walk:{false,true}) {
        Reset(true);Key('W',true);if(walk)Key(VK_CONTROL,true);
        p={};p.lx=int16_t(analog);condemned2::KeyboardPad(0,p);
        const double radius=native_axis(walk?12000:32767),length=movement_length(p);
        Check(length<=radius && radius-length<movement_tolerance && p.ly>0 && p.lx*analog>0,"mixed keyboard and controller movement obeys the same native speed cap");
        Reset(true);if(walk)Key(VK_CONTROL,true);
        p={};p.lx=int16_t(analog);p.ly=32767;condemned2::KeyboardPad(0,p);
        Check(p.lx==analog && p.ly==32767,"controller movement and Walk alone retain original analog values");
    }
    for(int analog:{-7849,-4000,0,4000,7849})for(bool walk:{false,true}) {
        Reset(true);Key('W',true);if(walk)Key(VK_CONTROL,true);
        p={};p.lx=int16_t(analog);condemned2::KeyboardPad(0,p);
        Check(p.lx==analog && p.ly==(walk?12000:32767) &&
              movement_length(p)==native_axis(walk?12000:32767),
              "controller values inside the native deadzone do not reduce keyboard cardinal speed");
    }
    Reset(true);auto movement_preferences=condemned2::DefaultInputPreferences();
    movement_preferences.bindings[size_t(condemned2::InputAction::MoveForward)]={'U','O'};
    Check(condemned2::SetInputPreferences(movement_preferences),"rebound movement accepted");
    for(int key:{'U','O'}) {
        Key(key,true);Key('D',true);p=Poll();
        Check(p.lx>0 && p.ly>0 && std::abs(movement_length(p)-native_axis(32767))<movement_tolerance,"primary and alternate bindings normalize diagonals after native deadzone");
        Key(key,false);clock_ms+=60;Poll();
    }
    Reset(true);Key('W',true);Key('S',true);p={};p.lx=-32768;p.ly=24000;condemned2::KeyboardPad(0,p);
    Check(p.lx==-32768 && p.ly==0,"opposed keyboard input cancels only its axis without normalizing physical movement");
    Reset(true); Key('I',true); Key('J',true); p=Poll(); Check(p.ry == 32767 && p.rx == -32767,"IJKL right stick fallback");
    Reset(true); Key('Z',true); Key('C',true); p=Poll(); Check(!p.left_trigger && !p.right_trigger,"unbound Z and C do not synthesize trigger fallbacks");
    condemned2::SetMeleeInput(false);p=Poll();Check(!p.left_trigger&&!p.right_trigger,"unbound Z and C stay neutral with firearms");
    Reset(true); p={true,input::kY,33,44,123,456,789,321}; Key('E',true); condemned2::KeyboardPad(0,p);
    Check(p.buttons == (input::kY|input::kA) && p.left_trigger == 33 && p.right_trigger == 44 && p.lx == 123 && p.ry == 321,"physical controller merged without idle overwrite");
    Reset(); Key(VK_RETURN,true); Key(VK_RETURN,false); clock_ms += 500; Check(Poll().buttons == input::kA,"short tap survives delayed first poll");
    Check(!Poll().buttons,"delayed tap consumed once");
    Reset(); Key(VK_RETURN,true); Key(VK_RETURN,false); Check(Poll().buttons == input::kA,"short tap first poll");
    clock_ms += 49; Check(Poll().buttons == input::kA,"tap retained minimum interval"); ++clock_ms; Check(!Poll().buttons,"tap expires after minimum interval");
    Reset(); Key(VK_RETURN,true); clock_ms+=1000; Check(Poll().buttons == input::kA,"held key not limited by minimum interval");
    Key(VK_RETURN,true,true); Key(VK_RETURN,false); Check(!Poll().buttons,"repeat does not renew pulse");
    Reset(true); Key(VK_ESCAPE,true); Poll(); condemned2::SetGameplayInput(false); Key(VK_ESCAPE,true,true);
    Check(!Poll().buttons,"held Escape repeat cannot close newly opened pause menu");
    Key(VK_ESCAPE,false); Key(VK_ESCAPE,true); Check(Poll().buttons == input::kB,"new Escape press can go back");
    Reset(true); Key('W',true); Raw(40,30); Message(WM_KILLFOCUS); Key('W',true,true);
    Check(!Poll().ly && !clipped && !condemned2::ConsumeMouseDelta().x,"focus loss clears motion and cannot resurrect repeat");
    Reset(true); Key('E',true); foreground=nullptr; Check(!Poll().buttons && !clipped,"foreground loss blocks input and unclips");
    foreground=reinterpret_cast<HWND>(1); Check(!Poll().buttons,"no stale key on return");
    Reset(true); minimized=true; Check(!Poll().buttons && !clipped,"minimized blocks input and unclips");
    Reset(true); visible=false; Check(!Poll().buttons && !clipped,"hidden blocks input and unclips");
    Reset(true); Key('W',true); ImGui::test_io.WantCaptureKeyboard=true; Check(!Poll().ly && !clipped,"host keyboard capture blocks gameplay");
    Reset(true); Raw(8,4); ImGui::test_io.WantCaptureMouse=true; auto d=condemned2::ConsumeMouseDelta(); Check(!d.x && !d.y && !clipped,"host mouse capture drops raw input");
    Reset(true); app::Get().players[0].keyboard=false; p=Poll(); Check(!p.connected && !clipped,"unassigned keyboard releases mouse");
    Reset(); Key('E',true); Check(!Poll(1).connected,"wrong port untouched");
    Check(Poll().buttons == input::kA,"wrong port does not consume pulse");
    Reset(true); Check(clipped && clip_rect.left == 100 && clip_rect.top == 200 && clip_rect.right == 900 && clip_rect.bottom == 800,"capture uses screen-space client rectangle");
    Check(!cursor && (ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange),"capture hides cursor and suppresses ImGui cursor reset");
    intptr_t result=0; Check(condemned2::KeyboardMessage(nullptr,WM_SETCURSOR,0,0,&result) && result==TRUE,"cursor message handled while captured");
    Raw(10,-5); Raw(-3,2); d=condemned2::ConsumeMouseDelta(); Check(d.x==7 && d.y==-3,"relative packets accumulated");
    Check(!condemned2::ConsumeMouseDelta().x,"raw delta consumed once");
    raw_error=true; Raw(100,100); Check(!condemned2::ConsumeMouseDelta().x,"failed raw read ignored"); raw_error=false;
    Raw(1000,2000,MOUSE_MOVE_ABSOLUTE); d=condemned2::ConsumeMouseDelta(); Check(!d.x && !d.y,"absolute first packet establishes baseline");
    Raw(2000,4000,MOUSE_MOVE_ABSOLUTE); d=condemned2::ConsumeMouseDelta(); Check(d.x==31 && d.y==31,"absolute normalized to primary screen");
    Raw(0,0); Raw(3000,6000,MOUSE_MOVE_ABSOLUTE); d=condemned2::ConsumeMouseDelta();
    Check(d.x==30 && d.y==30,"button-only relative packet preserves absolute movement baseline");
    Raw(1,1); condemned2::ConsumeMouseDelta(); Raw(1000,2000,MOUSE_MOVE_ABSOLUTE|MOUSE_VIRTUAL_DESKTOP); condemned2::ConsumeMouseDelta();
    Raw(2000,4000,MOUSE_MOVE_ABSOLUTE|MOUSE_VIRTUAL_DESKTOP); d=condemned2::ConsumeMouseDelta(); Check(d.x==61 && d.y==61,"absolute virtual desktop dimensions");
    Reset(true); Message(WM_LBUTTONDOWN); Message(WM_LBUTTONUP); p=Poll(); Check(p.left_trigger==255 && !p.right_trigger,"left mouse melee LT");
    Reset(true); Message(WM_RBUTTONDOWN); p=Poll(); Check(!p.left_trigger && p.right_trigger==255,"right mouse melee RT");
    Reset(true); Message(WM_MBUTTONDOWN); p=Poll(); Check(p.left_trigger==255 && p.right_trigger==255,"middle mouse melee block");
    Reset(true); condemned2::SetMeleeInput(false); Message(WM_LBUTTONDOWN); p=Poll(); Check(!p.left_trigger && p.right_trigger==255,"gun left mouse fires RT");
    Reset(true); condemned2::SetMeleeInput(false); Message(WM_RBUTTONDOWN); p=Poll(); Check(p.left_trigger==255 && !p.right_trigger,"gun right mouse aims LT");
    Reset(true); condemned2::SetMeleeInput(false); Message(WM_MBUTTONDOWN); p=Poll(); Check(!p.left_trigger && !p.right_trigger,"gun middle mouse does not fire");
    Reset(true); Message(WM_LBUTTONDOWN); Message(WM_CAPTURECHANGED,0,0); Message(WM_LBUTTONUP);
    Check(clipped && Poll().left_trigger==255,"ImGui mouse-up capture release does not discard attack or raw capture");
    Reset(true); Key(VK_ESCAPE,true); Check(!clipped && cursor && !(ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange),"Escape restores cursor and ImGui flag");
    Poll(); Message(WM_LBUTTONDOWN); Message(WM_LBUTTONUP); p=Poll(); Check(clipped && !p.left_trigger && !p.right_trigger,"click recaptures without attacking");
    Message(WM_LBUTTONDOWN); Check(Poll().left_trigger==255,"next click attacks normally");
    Reset(); ImGui::test_io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; condemned2::SetGameplayInput(true); condemned2::SetGameplayInput(false);
    Check(ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange,"preexisting ImGui cursor flag preserved");
    Reset(true); rect_ok=false; Message(WM_SIZE); Check(!clipped && cursor,"invalid resized rectangle releases capture");
    Reset(true); screen_ok=false; Message(WM_MOVE); Check(!clipped,"failed coordinate conversion releases capture");
    Reset(true); clip_ok=false; Message(WM_MOVE); Check(!clipped,"failed reclip releases previous clip");
    Reset(true); Message(WM_CAPTURECHANGED,0,2); Check(!clipped,"other window capture releases cursor");
    Reset(); thread_id=2; condemned2::SetGameplayInput(true); condemned2::SetGameplayInput(true);
    Check(!clipped && posted.size()==1,"guest thread posts one coalesced capture request"); Pump(); Check(clipped,"window thread performs capture");
    thread_id=2; condemned2::SetGameplayInput(false); Check(clipped,"guest thread never calls cursor APIs"); Pump(); Check(!clipped,"posted release handled");
    Reset(); register_ok=false; condemned2::InputWindow(reinterpret_cast<void*>(1)); condemned2::SetGameplayInput(true); Key('E',true);
    Check(!clipped && Poll().buttons==input::kA,"raw registration failure preserves keyboard");
    Reset(); Message(WM_MOUSEWHEEL,uintptr_t(60u<<16)); Check(!Poll().buttons,"partial wheel tick never becomes duplicate pad navigation");
    Message(WM_MOUSEWHEEL,uintptr_t(60u<<16)); Check(!Poll().buttons,"wheel reaches native mouse queue only");
    Reset(true); Message(WM_MOUSEWHEEL,uintptr_t(120u<<16)); Check(!Poll().buttons,"wheel has no invented gameplay action");
    toml::table settings{{"mouse_sensitivity",0.003},{"mouse_invert_y",true}};
    condemned2::LoadInputSettings(&settings); Check(std::abs(condemned2::MouseRadiansPerCount()-0.003f)<0.000001f && condemned2::InvertMouseY(),"mouse settings loaded");
    settings.insert_or_assign("mouse_sensitivity",-1.0); condemned2::LoadInputSettings(&settings);
    Check(std::abs(condemned2::MouseRadiansPerCount()-0.003f)<0.000001f,"invalid sensitivity ignored");
    toml::table saved; condemned2::SaveInputSettings(&saved); Check(saved["mouse_invert_y"].value<bool>()==true && saved["mouse_sensitivity"].value<double>().has_value(),"mouse settings persisted");
    Check(condemned2::AutoAimEnabled()&&saved["auto_aim"].value<bool>()==true,"auto aim defaults on and uses existing portable title serializer");
    auto aim_preferences=condemned2::GetInputPreferences();aim_preferences.auto_aim=false;
    condemned2::SetInputPreferences(aim_preferences);condemned2::SaveInputSettings(&saved);
    Check(!condemned2::AutoAimEnabled()&&saved["auto_aim"].value<bool>()==false,"auto aim off serializes as a strict boolean");
    condemned2::SetInputPreferences(condemned2::DefaultInputPreferences());condemned2::LoadInputSettings(&saved);
    Check(!condemned2::AutoAimEnabled(),"auto aim off round trips through production settings callbacks");
    for(const auto invalid:{"auto_aim=1","auto_aim='false'","auto_aim=[]"}) {
        auto bad=toml::parse(invalid);condemned2::LoadInputSettings(&bad);
        Check(!condemned2::AutoAimEnabled(),"invalid auto aim types preserve current selection");
    }
    aim_preferences.auto_aim=true;condemned2::SetInputPreferences(aim_preferences);condemned2::SaveInputSettings(&saved);
    aim_preferences.auto_aim=false;condemned2::SetInputPreferences(aim_preferences);condemned2::LoadInputSettings(&saved);
    Check(condemned2::AutoAimEnabled(),"auto aim on round trips through production settings callbacks");
    using condemned2::ControllerPrompts;
    auto cosmetic=condemned2::DefaultInputPreferences();
    Check(cosmetic.controller_prompts==ControllerPrompts::Auto&&cosmetic.fist_upgrades_visible,
          "cosmetic defaults: automatic prompts and visible fist upgrades");
    for(auto choice:{ControllerPrompts::Auto,ControllerPrompts::Xbox,ControllerPrompts::PlayStation,ControllerPrompts::Nintendo}) {
        cosmetic.controller_prompts=choice;cosmetic.fist_upgrades_visible=false;
        Check(condemned2::SetInputPreferences(cosmetic),"prompt override accepted");
        for(auto detected:{input::PadFamily::Xbox,input::PadFamily::PlayStation,input::PadFamily::Nintendo}) {
            auto expected=choice==ControllerPrompts::Auto?detected:choice==ControllerPrompts::Xbox?input::PadFamily::Xbox:
                choice==ControllerPrompts::PlayStation?input::PadFamily::PlayStation:input::PadFamily::Nintendo;
            Check(condemned2::ControllerPromptFamily(detected)==expected,"Guide prompt override preserves Auto detection");
        }
        Check(condemned2::GetPromptState().family==condemned2::GetGpsPromptSnapshot().family,"UI and GPU prompt families agree");
        toml::table persisted;condemned2::SaveInputSettings(&persisted);
        condemned2::SetInputPreferences(condemned2::DefaultInputPreferences());condemned2::LoadInputSettings(&persisted);
        Check(condemned2::GetInputPreferences().controller_prompts==choice&&!condemned2::FistUpgradesVisible(),"both cosmetic options survive reload");
    }
    cosmetic.controller_prompts=ControllerPrompts(99);
    Check(!condemned2::SetInputPreferences(cosmetic),"invalid prompt enum rejected");
    for(auto text:{"controller_prompts=99","controller_prompts=-1","controller_prompts='Xbox'","fist_upgrades_visible='false'"}) {
        auto invalid=toml::parse(text);condemned2::LoadInputSettings(&invalid);
        Check(condemned2::GetInputPreferences().controller_prompts==ControllerPrompts::Nintendo&&!condemned2::FistUpgradesVisible(),"invalid cosmetic settings preserve selection");
    }
    condemned2::SetInputPreferences(condemned2::DefaultInputPreferences());
    Check(condemned2::FistUpgradesVisible(),"reset restores visible upgrades");
    using condemned2::InputAction;
    auto index = [](InputAction a) { return size_t(a); };
    Reset(true);
    auto defaults = condemned2::DefaultInputPreferences();
    std::string error;
    Check(condemned2::SetInputPreferences(defaults,&error) && error.empty(),"all default bindings validate");
    Check(std::string(condemned2::InputActionKey(InputAction::MoveForward))=="move_forward" &&
          std::string(condemned2::InputActionName(InputAction::MoveForward))=="Move forward", "stable named actions for UI and TOML");
    auto custom=defaults; custom.bindings[index(InputAction::MoveForward)]={'U','Y'};
    Check(condemned2::SetInputPreferences(custom,&error),"primary and alternate remap accepted");
    Key('U',true); Check(Poll().ly==32767,"remapped primary moves"); Key('U',false); clock_ms+=60; Poll();
    Key('Y',true); Check(Poll().ly==32767,"remapped alternate moves"); Key('Y',false); clock_ms+=60; Poll();
    Key('W',true); Check(!Poll().ly,"old gameplay binding removed");
    condemned2::SetGameplayInput(false); Key('W',false); Key('W',true); Check(Poll().buttons==input::kDpadUp,"fixed menu navigation survives remapping");
    Reset(true); custom=defaults; custom.bindings[index(InputAction::PrimaryAttack)]={'P',0}; custom.bindings[index(InputAction::Kick)]={VK_XBUTTON1,0};
    Check(condemned2::SetInputPreferences(custom,&error),"keyboard attack and mouse action remaps accepted");
    Key('P',true); Check(Poll().left_trigger==255,"keyboard drives remapped melee attack");
    Key('P',false); clock_ms+=60; Poll(); Message(WM_XBUTTONDOWN,uintptr_t(XBUTTON1)<<16);
    Check(Poll().buttons==input::kRightThumb,"mouse side button drives remapped kick");
    Reset(true); custom=defaults; custom.bindings[index(InputAction::MoveForward)].primary='S';
    Check(!condemned2::SetInputPreferences(custom,&error) && error.find("Move backward")!=std::string::npos,"duplicate cross-action key rejected descriptively");
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='W',"invalid preferences leave current values unchanged");
    custom=defaults; custom.bindings[index(InputAction::MoveForward)].alternate='W';
    Check(!condemned2::SetInputPreferences(custom,&error),"duplicate same-action slots rejected");
    custom=defaults; custom.bindings[index(InputAction::MoveForward)].primary=VK_F1;
    Check(!condemned2::SetInputPreferences(custom,&error) && error.find("reserved")!=std::string::npos,"rescue key cannot be rebound");
    custom=defaults; custom.bindings[index(InputAction::MoveForward)].primary=999;
    Check(!condemned2::SetInputPreferences(custom,&error),"out of range key rejected without array access");
    custom=defaults; custom.sensitivity=NAN;
    Check(!condemned2::SetInputPreferences(custom,&error),"nonfinite sensitivity rejected");
    Reset(); custom=defaults; custom.bindings[index(InputAction::MoveForward)]={'U',0};
    condemned2::SetInputPreferences(custom); toml::table roundtrip; condemned2::SaveInputSettings(&roundtrip);
    condemned2::SetInputPreferences(defaults); condemned2::LoadInputSettings(&roundtrip);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U',"named bindings persist and reload");
    auto binding_table=roundtrip["input_bindings"].as_table(); binding_table->insert_or_assign("move_forward",toml::array{-1,0});
    condemned2::LoadInputSettings(&roundtrip); Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U',"negative saved key ignored");
    binding_table->insert_or_assign("move_forward",toml::array{int('S'),0}); condemned2::LoadInputSettings(&roundtrip);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U',"conflicting saved bindings ignored as a set");
    binding_table->insert_or_assign("move_forward",toml::array{int('O')}); condemned2::LoadInputSettings(&roundtrip);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U',"malformed binding array ignored");
    Reset(true);toml::table legacy;
    condemned2::SaveInputSettings(&legacy);
    auto* legacy_bindings=legacy["input_bindings"].as_table();
    legacy_bindings->insert_or_assign("left_trigger",toml::array{int('Z'),0});
    legacy_bindings->insert_or_assign("right_trigger",toml::array{int('C'),0});
    legacy_bindings->insert_or_assign("move_forward",toml::array{int('Z'),0});
    legacy_bindings->insert_or_assign("kick",toml::array{int('C'),0});
    condemned2::LoadInputSettings(&legacy);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='Z'&&
          condemned2::GetInputPreferences().bindings[index(InputAction::Kick)].primary=='C',
          "obsolete trigger settings cannot conflict with Z and C assigned to game actions");
    Key('Z',true);Key('C',true);p=Poll();
    Check(p.ly==32767&&p.buttons==input::kRightThumb&&!p.left_trigger&&!p.right_trigger,
          "legacy settings retain intended movement and kick without hidden trigger input");
    condemned2::SaveInputSettings(&legacy);legacy_bindings=legacy["input_bindings"].as_table();
    Check(!legacy_bindings->contains("left_trigger")&&!legacy_bindings->contains("right_trigger"),
          "current binding serialization omits retired trigger actions");
    Reset(true);condemned2::LoadInputSettings(&legacy);Key('Z',true);Key('C',true);p=Poll();
    Check(p.ly==32767&&p.buttons==input::kRightThumb&&!p.left_trigger&&!p.right_trigger,
          "Z and C game-action remaps survive a settings round trip");
    Reset(true); Key('W',true); Raw(10,20); condemned2::SetSettingsMenuOpen(true);
    Check(!clipped && !Poll().ly && !condemned2::ConsumeMouseDelta().x,"opening settings clears and blocks gameplay input");
    for (int port=0;port<app::kPorts;++port) {
        p={true,input::kA,255,200,30000,20000,18000,14000}; condemned2::KeyboardPad(port,p);
        Check(p.connected && !p.buttons && !p.left_trigger && !p.right_trigger && !p.lx && !p.ly && !p.rx && !p.ry,"all guest pad reports suppressed in settings");
    }
    p=condemned2::SettingsMenuPad(); Check(p.buttons==input::kA && p.lx==30000,"physical primary pad remains available to UI");
    foreground=nullptr; Check(!condemned2::SettingsMenuPad().buttons,"UI pad blocked on focus loss"); foreground=reinterpret_cast<HWND>(1);
    condemned2::SetSettingsMenuOpen(false); p={true,input::kA}; condemned2::KeyboardPad(0,p);
    Check(!p.buttons,"held physical close button gated after settings close");
    p={true}; condemned2::KeyboardPad(0,p); p={true,input::kA}; condemned2::KeyboardPad(0,p);
    Check(p.buttons==input::kA,"fresh physical press accepted after neutral report");
    Reset(true); condemned2::SetSettingsMenuOpen(true); Key(VK_RETURN,true); condemned2::SetSettingsMenuOpen(false); Key(VK_RETURN,true,true);
    Check(!Poll().buttons,"held keyboard closing control gated");
    Key(VK_RETURN,false); Key(VK_RETURN,true); Check(Poll().buttons==input::kA,"keyboard gate clears on release");
    Reset();condemned2::SetGameplayInput(false);condemned2::SetSettingsMenuOpen(true);Key(VK_ESCAPE,true);
    condemned2::SetSettingsMenuOpen(false);Key(VK_ESCAPE,true,true);
    Check(!Poll().buttons,"held edit Back cannot also leave native category browsing");
    Key(VK_ESCAPE,false);Key(VK_ESCAPE,true);
    Check(Poll().buttons==input::kB,"fresh Back after release returns to normal native menu input");
    Reset();condemned2::SetGameplayInput(false);condemned2::SetSettingsMenuOpen(true);
    p={true,input::kB};condemned2::KeyboardPad(0,p);condemned2::SetSettingsMenuOpen(false);
    p={true,input::kB};condemned2::KeyboardPad(0,p);Check(!p.buttons,"held controller Back cannot leave browsing on the edit closing press");
    p={true};condemned2::KeyboardPad(0,p);p={true,input::kB};condemned2::KeyboardPad(0,p);
    Check(p.buttons==input::kB,"fresh controller Back works after edit closing release");
    Reset(true); condemned2::SetSettingsMenuOpen(true); Message(WM_LBUTTONDOWN); condemned2::SetSettingsMenuOpen(false); Message(WM_LBUTTONUP);
    p=Poll(); Check(!p.left_trigger && !p.right_trigger,"closing mouse click cannot attack");
    Reset(); condemned2::SetSettingsMenuOpen(true); Key(VK_RETURN,true); condemned2::BeginSettingsKeyCapture();
    Key(VK_RETURN,true,true); Check(!condemned2::TakeSettingsKey(),"capture ignores held activation and repeat");
    Key(VK_RETURN,false); Key('P',true); Check(condemned2::TakeSettingsKey()=='P' && !condemned2::TakeSettingsKey(),"fresh capture key consumed once");
    condemned2::BeginSettingsKeyCapture(); Key('P',true,true); Check(!condemned2::TakeSettingsKey(),"new capture ignores already-held key");
    Key('P',false); Key(VK_DELETE,true); Check(condemned2::TakeSettingsKey()==VK_DELETE,"Delete returned for UI clearing");
    condemned2::BeginSettingsKeyCapture(); Key(VK_ESCAPE,true); Check(condemned2::TakeSettingsKey()==VK_ESCAPE,"Escape returned for UI cancellation");
    condemned2::BeginSettingsKeyCapture(); Message(WM_XBUTTONDOWN,uintptr_t(XBUTTON2)<<16);
    Check(condemned2::TakeSettingsKey()==VK_XBUTTON2,"mouse side button captured");
    condemned2::BeginSettingsKeyCapture(); Message(WM_KILLFOCUS);
    Check(condemned2::TakeSettingsKey()==VK_ESCAPE && !condemned2::TakeSettingsKey(),"focus loss cancels key capture once");
    Key('P',true); Check(!condemned2::TakeSettingsKey(),"capture disarmed after focus cancellation");
    condemned2::BeginSettingsKeyCapture(); condemned2::EndSettingsKeyCapture(); Key('O',true);
    Check(!condemned2::TakeSettingsKey(),"explicit capture end discards later keys");
    using condemned2::PromptDevice;
    auto device = condemned2::ActivePromptDevice;
    Reset(); p={true}; condemned2::KeyboardPad(0,p);
    Check(cursor==reinterpret_cast<HCURSOR>(3),"connecting an idle controller keeps the menu mouse cursor visible");
    p={true,0,5,5,7999,-7999,20,-20};condemned2::KeyboardPad(0,p);
    Check(cursor==reinterpret_cast<HCURSOR>(3),"controller drift cannot hide the menu cursor");
    p={true,input::kA};condemned2::KeyboardPad(1,p);
    Check(cursor==reinterpret_cast<HCURSOR>(3),"secondary controller cannot hide the player-one cursor");
    thread_id=2;p={true,input::kDpadDown};condemned2::KeyboardPad(0,p);
    Check(cursor==reinterpret_cast<HCURSOR>(3)&&posted.size()==1,"controller takeover queues cursor ownership on the window thread");
    Pump();Check(cursor==nullptr&&!clipped&&(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
        "controller menu navigation hides the cursor without capturing the mouse or letting ImGui restore it");
    Message(WM_SETCURSOR,0,HTCLIENT);Check(cursor==nullptr,"Windows cursor refresh cannot expose the controller menu cursor");
    Message(WM_MOUSEMOVE,0,10|(20<<16));Message(WM_MOUSEMOVE,0,10|(20<<16));
    Check(cursor==nullptr,"initial or stationary mouse coordinates cannot steal controller cursor ownership");
    Message(WM_MOUSEMOVE,0,11|(20<<16));
    Check(cursor==reinterpret_cast<HCURSOR>(3),"real mouse motion restores the crow in the same event");
    p={true,input::kDpadDown};condemned2::KeyboardPad(0,p);
    Check(cursor==reinterpret_cast<HCURSOR>(3),"unchanged held pad cannot hide the restored mouse cursor");
    p={true,input::kDpadUp};condemned2::KeyboardPad(0,p);Message(WM_LBUTTONUP);
    Check(cursor==nullptr,"unmatched mouse release cannot restore a controller-owned cursor");
    Message(WM_LBUTTONDOWN);Check(cursor==reinterpret_cast<HCURSOR>(3),"fresh mouse click immediately restores the menu cursor");Message(WM_LBUTTONUP);
    p={true,input::kDpadDown};condemned2::KeyboardPad(0,p);Message(WM_MOUSEWHEEL,uintptr_t(120u<<16));
    Check(cursor==reinterpret_cast<HCURSOR>(3),"mouse wheel immediately restores the menu cursor");
    p={true,input::kDpadUp};condemned2::KeyboardPad(0,p);Message(WM_MOUSELEAVE);
    Check(cursor==reinterpret_cast<HCURSOR>(2)&&!(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
        "controller cursor suppression releases ownership outside the client area");
    Message(WM_SETCURSOR,0,HTCLIENT);Check(cursor==nullptr,"returning to the client retains controller cursor suppression");
    foreground=nullptr;Message(WM_KILLFOCUS);
    Check(cursor==reinterpret_cast<HCURSOR>(2),"controller mode never hides another application's cursor");
    foreground=reinterpret_cast<HWND>(1);Message(WM_SETFOCUS);Check(cursor==nullptr,"refocusing a controller menu restores hidden cursor ownership");
    Key('J',true);Check(cursor==reinterpret_cast<HCURSOR>(3),"fresh keyboard use restores keyboard-mouse menu cursor ownership");
    condemned2::SetSettingsMenuOpen(true);ImGui::test_io.WantCaptureMouse=true;
    p={true,input::kA};condemned2::KeyboardPad(0,p);
    Check(cursor==nullptr&&condemned2::SettingsMenuPad().buttons==input::kA,
        "custom settings navigation hides the cursor while preserving physical pad access");
    Message(WM_RBUTTONDOWN);Check(cursor==reinterpret_cast<HCURSOR>(3),"custom settings mouse click restores cursor while ImGui owns input");
    Reset();crow_ready=false;p={true,input::kA};condemned2::KeyboardPad(0,p);
    Check(cursor==nullptr,"controller menus hide the system cursor even if crow artwork is unavailable");
    Message(WM_LBUTTONDOWN);Check(cursor==reinterpret_cast<HCURSOR>(2),"missing crow falls back to the system cursor on mouse takeover");
    Reset();native_video=true;condemned2::RefreshVideoCursor();
    Check(!cursor&&!clipped&&(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
        "FMV starts with hidden cursor and no pointer capture without requiring mouse motion");
    Message(WM_MOUSEMOVE,0,MAKELPARAM(20,20));Message(WM_MOUSEMOVE,0,MAKELPARAM(21,20));
    Check(!cursor,"moving mouse during FMV cannot reveal the cursor");
    Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);Key(VK_RETURN,true);
    Check(!cursor&&(Poll().buttons&input::kA),"FMV cursor stays hidden while native keyboard skip input remains available");Key(VK_RETURN,false);
    Message(WM_MOUSEWHEEL,uintptr_t(120u<<16));Message(WM_SETCURSOR,0,HTCLIENT);
    Check(!cursor,"wheel and Windows cursor refresh cannot expose the FMV cursor");
    condemned2::SetSettingsMenuOpen(true);
    Check(cursor==reinterpret_cast<HCURSOR>(3),"host settings retain mouse interaction over a movie");
    condemned2::SetSettingsMenuOpen(false);Check(!cursor,"closing host settings returns FMV cursor suppression");
    thread_id=2;condemned2::SetGuideInputOpen(true);Pump();
    Check(cursor==reinterpret_cast<HCURSOR>(3),"Guide opens over FMV with the host menu cursor");
    Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);
    // ImGui's capture handoff may leave a queued leave observation, while
    // GetCursorPos already reports the pointer back inside the client.
    Message(WM_MOUSELEAVE);
    Check(cursor==reinterpret_cast<HCURSOR>(2),"queued leave relinquishes the Guide cursor");
    thread_id=2;condemned2::SetGuideInputOpen(false);
    Check(cursor==reinterpret_cast<HCURSOR>(2),"Guide close leaves cursor APIs on the window thread");
    Pump();
    Check(!cursor&&(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
          "Guide close refreshes cursor location and restores FMV hiding without another mouse move");
    condemned2::SetGuideInputOpen(true);host_cursor_position={10,10};Message(WM_MOUSELEAVE);
    thread_id=2;condemned2::SetGuideInputOpen(false);Pump();
    Check(cursor==reinterpret_cast<HCURSOR>(2)&&!(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
          "Guide close keeps desktop cursor visible when the pointer really is outside the client");
    host_cursor_position={500,500};Message(WM_MOUSEMOVE,0,MAKELPARAM(22,20));
    foreground=nullptr;Message(WM_KILLFOCUS);
    Check(cursor==reinterpret_cast<HCURSOR>(2)&&!(ImGui::test_io.ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),
        "Alt-Tab during FMV restores desktop cursor and releases ImGui ownership");
    foreground=reinterpret_cast<HWND>(1);Message(WM_SETFOCUS);Check(!cursor,"refocusing FMV hides the cursor again");
    Message(WM_MOUSELEAVE);Check(cursor==reinterpret_cast<HCURSOR>(2),"leaving FMV client restores desktop cursor");
    Message(WM_MOUSEMOVE,0,MAKELPARAM(22,20));Check(!cursor,"reentering FMV client hides cursor");
    native_video=false;condemned2::RefreshVideoCursor();
    Check(cursor==reinterpret_cast<HCURSOR>(3)&&!clipped,"FMV completion restores menu pointer without mouse movement");
    native_video=true;condemned2::RefreshVideoCursor();p={true,input::kDpadDown};condemned2::KeyboardPad(0,p);
    native_video=false;condemned2::RefreshVideoCursor();
    Check(!cursor&&device()==PromptDevice::Controller,"FMV completion respects controller-owned menu cursor");
    Reset(true);native_video=true;condemned2::RefreshVideoCursor();Key(VK_ESCAPE,true);
    Check(!clipped&&!cursor,"FMV stays cursor-free when gameplay capture is released");
    native_video=false;condemned2::RefreshVideoCursor();Check(cursor!=nullptr,"ending FMV restores intentionally released gameplay pointer");
    Reset();thread_id=2;native_video=true;condemned2::RefreshVideoCursor();
    Check(cursor==reinterpret_cast<HCURSOR>(3)&&posted.size()==1,"render-thread FMV start queues visibility without touching Windows cursor");
    Pump();Check(!cursor,"window thread applies queued FMV hide");
    thread_id=2;native_video=false;condemned2::RefreshVideoCursor();
    Check(!cursor&&posted.size()==1,"render-thread FMV end queues cursor restore");
    Pump();Check(cursor==reinterpret_cast<HCURSOR>(3),"window thread restores pointer after FMV end");
    Reset(); Key('E',true); Check(device()==PromptDevice::KeyboardMouse,"fresh keyboard selects keyboard prompts");
    {
        using input::PadFamily;
        auto sample=[](PadFamily family,uint16_t buttons=0,int port=0,bool connected=true){
            input::Pad pad{connected,buttons};pad.family=family;condemned2::KeyboardPad(port,pad);return pad;
        };
        auto family=[](){return condemned2::GetPromptState().family;};
        auto gps=[](){return condemned2::GetGpsPromptSnapshot();};
        sample(PadFamily::PlayStation);
        Check(device()==PromptDevice::KeyboardMouse&&family()==PadFamily::Xbox,
              "idle PlayStation connection does not replace active keyboard prompts");
        sample(PadFamily::Nintendo,input::kA,1);
        Check(family()==PadFamily::Xbox,"secondary controller cannot change active family");
        const auto native=sample(PadFamily::PlayStation,input::kA);
        Check(native.buttons==input::kA&&native.family==PadFamily::PlayStation&&
              device()==PromptDevice::Controller&&family()==PadFamily::PlayStation&&
              gps().device==PromptDevice::Controller&&gps().family==PadFamily::PlayStation,
              "fresh primary PlayStation input publishes its family without changing the guest button");
        Key('E',false);Key('F',true);
        sample(PadFamily::PlayStation,input::kA);
        Check(device()==PromptDevice::KeyboardMouse&&family()==PadFamily::PlayStation&&
              gps().device==PromptDevice::KeyboardMouse&&gps().family==PadFamily::PlayStation,
              "held controller cannot steal keyboard ownership and retained family remains coherent");
        input::Pad drift{true,0,5,5,7999,-7999,20,-20};drift.family=PadFamily::Nintendo;
        condemned2::KeyboardPad(0,drift);
        Check(device()==PromptDevice::KeyboardMouse&&family()==PadFamily::PlayStation,
              "controller stick and trigger drift cannot change the active family");
        sample(PadFamily::Xbox,0,0,false);
        sample(PadFamily::Nintendo);
        Check(device()==PromptDevice::KeyboardMouse&&family()==PadFamily::PlayStation,
              "disconnect and idle reconnect do not select a new prompt family");
        sample(PadFamily::Nintendo,input::kX);
        Check(device()==PromptDevice::Controller&&family()==PadFamily::Nintendo&&gps().family==PadFamily::Nintendo,
              "fresh reconnected Switch input selects Nintendo prompts");
        foreground=nullptr;sample(PadFamily::Xbox,input::kY);
        Check(family()==PadFamily::Nintendo,"background controller input cannot change family");
        foreground=reinterpret_cast<HWND>(1);sample(PadFamily::Xbox,input::kY);
        Check(family()==PadFamily::Nintendo,"focus gain with unchanged controller input cannot change family");
        sample(PadFamily::Xbox);sample(PadFamily::Xbox,input::kB);
        Check(family()==PadFamily::Xbox&&gps().family==PadFamily::Xbox,
              "fresh Xbox or unknown-family input restores Xbox prompts");
        Reset();Key('E',true);
    }
    p={true,input::kA}; condemned2::KeyboardPad(1,p);
    Check(device()==PromptDevice::KeyboardMouse,"secondary physical pad cannot change player-one prompts");
    p={true,input::kA}; condemned2::KeyboardPad(0,p);
    Check(device()==PromptDevice::Controller,"fresh primary pad selects original controller prompts");
    Key('E',false); Key('F',true); Check(device()==PromptDevice::KeyboardMouse,"fresh key takes over from pad");
    p={true,input::kA}; condemned2::KeyboardPad(0,p);
    Check(device()==PromptDevice::KeyboardMouse,"steady held pad does not steal keyboard prompts");
    p={true}; condemned2::KeyboardPad(0,p);
    Check(device()==PromptDevice::KeyboardMouse,"release-only pad does not switch prompts");
    p={true,0,5,5,7999,-7999,20,-20}; condemned2::KeyboardPad(0,p);
    Check(device()==PromptDevice::KeyboardMouse,"pad stick and trigger drift ignored");
    p={true,0,0,0,16000}; condemned2::KeyboardPad(0,p);
    Check(device()==PromptDevice::Controller,"intentional stick motion selects controller");
    Message(WM_MOUSEMOVE,0,10|(20<<16));
    Check(device()==PromptDevice::Controller,"first menu mouse position is only a baseline");
    Message(WM_MOUSEMOVE,0,11|(20<<16));
    Check(device()==PromptDevice::KeyboardMouse,"real menu mouse movement selects keyboard mouse");
    p={true,input::kB}; condemned2::KeyboardPad(0,p); Key('F',true,true);
    Check(device()==PromptDevice::Controller,"keyboard autorepeat cannot steal controller prompts");
    foreground=nullptr; Key('P',true); Message(WM_MOUSEMOVE,0,50|(20<<16));
    Check(device()==PromptDevice::Controller,"unfocused host activity ignored");
    for(bool controller:{false,true}) {
        Reset();Key('E',true);
        if(controller){p={true,input::kA};condemned2::KeyboardPad(0,p);}
        const auto last_device=device();
        foreground=nullptr;Message(WM_ACTIVATE,WA_INACTIVE);Message(WM_KILLFOCUS);
        p={true,input::kX};condemned2::KeyboardPad(0,p);
        Check(device()==last_device,"Alt-Tab and background pad activity retain the last prompt device");
        foreground=reinterpret_cast<HWND>(1);Message(WM_ACTIVATE,WA_ACTIVE);Message(WM_SETFOCUS);
        p={true,input::kX};condemned2::KeyboardPad(0,p);
        Check(device()==last_device,"refocus and unchanged pad state cannot switch prompt device");
        p={true,input::kB};condemned2::KeyboardPad(0,p);
        Check(device()==PromptDevice::Controller,"fresh focused controller input still switches prompts after Alt-Tab");
        Key('F',true);Check(device()==PromptDevice::KeyboardMouse,"fresh keyboard input still switches back after Alt-Tab");
    }
    Reset(true); p={true,input::kA}; condemned2::KeyboardPad(0,p); Raw(0,0);
    Check(device()==PromptDevice::Controller,"empty raw packet cannot switch prompts");
    Raw(3,-2); Check(device()==PromptDevice::KeyboardMouse,"captured raw movement selects keyboard mouse");
    condemned2::SetMeleeInput(false); custom=defaults; custom.bindings[index(InputAction::Interact)]={'U',0};
    condemned2::SetInputPreferences(custom); auto snapshot=condemned2::GetPromptState();
    Check(snapshot.device==PromptDevice::KeyboardMouse && snapshot.gameplay && !snapshot.melee && snapshot.preferences.bindings[index(InputAction::Interact)].primary=='U',"prompt snapshot includes current mode and remapped action");
    using condemned2::MenuMouseKind;
    auto take = condemned2::ConsumeMenuMouseEvents;
    auto xy = [](int x, int y) { return intptr_t(MAKELPARAM(short(x),short(y))); };
    Reset();Check(!take().activity,"idle input does not renew native menu inactivity");
    Message(WM_MOUSEMOVE,0,xy(20,30));Check(take().activity,"focused pointer movement reports menu activity once");
    Check(!take().activity,"consuming physical activity cannot replay it on an idle frame");
    Message(WM_MOUSEMOVE,0,xy(20,30));Check(!take().activity,"duplicate stationary mouse messages do not reset inactivity");
    Message(WM_MOUSELEAVE);Check(!take().activity,"client leave is not ongoing menu activity");
    Message(WM_MOUSEWHEEL,uintptr_t(120u<<16),xy(150,260));Check(take().activity,"real mouse wheel activity resets inactivity");
    Message(WM_LBUTTONDOWN,0,xy(40,50));Check(take().activity,"real menu mouse press reports activity");
    Message(WM_LBUTTONDOWN,0,xy(40,50));Check(!take().activity,"duplicate mouse press does not renew inactivity");
    Reset();Key('J',true);Check(take().activity,"fresh unmapped keyboard input still counts as physical menu activity");
    Key('J',true,true);Check(!take().activity,"keyboard autorepeat does not manufacture fresh activity");
    Key('J',false);Check(!take().activity,"keyboard release does not extend inactivity");
    condemned2::PulseMenuButton(input::kA);Check(!take().activity,"synthetic native button pulses are not physical menu activity");
    Reset();Key('J',true);Message(WM_KILLFOCUS);Check(!take().activity,"focus loss discards queued keyboard activity");
    Reset();foreground=nullptr;Key('J',true);Message(WM_MOUSEMOVE,0,xy(20,30));Check(!take().activity,"unfocused input cannot reset menu inactivity");
    Reset(true);Key('J',true);Message(WM_MOUSEMOVE,0,xy(20,30));Check(!take().activity,"gameplay input does not create menu activity");
    Reset();Key('J',true);condemned2::SetGameplayInput(true);Check(!take().activity,"gameplay transition cancels previously queued menu activity");
    Reset(); Check(cursor==reinterpret_cast<HCURSOR>(3) && !clipped && (ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange),"menu owns custom cursor without clipping");
    Message(WM_MOUSEMOVE,0,xy(20,30)); Message(WM_MOUSEMOVE,0,xy(20,30)); Message(WM_MOUSEMOVE,0,xy(21,31));
    auto batch=take(); Check(batch.events.size()==1 && batch.events[0].kind==MenuMouseKind::Move && batch.events[0].x==21 && batch.events[0].y==31,"duplicate movement dropped and consecutive pending moves coalesced");
    Check(batch.events[0].width==800 && batch.events[0].height==600 && batch.events[0].generation==batch.generation,"menu event records client size and generation");
    auto sequence=batch.events[0].sequence;
    Check(take().events.empty(),"menu batch consumed once");
    Message(WM_LBUTTONDOWN,0,xy(40,50)); Message(WM_LBUTTONDOWN,0,xy(40,50)); Message(WM_MOUSEMOVE,0,xy(42,53));
    Message(WM_LBUTTONUP,0,xy(42,53)); Message(WM_RBUTTONDOWN,0,xy(42,53)); Message(WM_RBUTTONUP,0,xy(42,53));
    batch=take(); Check(batch.events.size()==5,"button edges preserved once alongside drag move");
    Check(batch.events[0].kind==MenuMouseKind::LeftDown && batch.events[1].kind==MenuMouseKind::Move && batch.events[2].kind==MenuMouseKind::LeftUp && batch.events[3].kind==MenuMouseKind::RightDown && batch.events[4].kind==MenuMouseKind::RightUp,"menu press, drag, release and back events ordered");
    bool ordered=true; for (const auto& event:batch.events) { ordered &= event.sequence>sequence; sequence=event.sequence; }
    Check(ordered && !Poll().buttons && !Poll().left_trigger && !Poll().right_trigger,"ordered menu mouse produces no duplicate controller actions");
    Message(WM_MOUSEWHEEL,uintptr_t(uint16_t(-60))<<16,xy(150,260)); batch=take();
    Check(batch.events.size()==1 && batch.events[0].kind==MenuMouseKind::Wheel && batch.events[0].wheel==-60 && batch.events[0].x==50 && batch.events[0].y==60,"wheel retains partial signed delta and converts screen coordinates");
    screen_ok=false; Message(WM_MOUSEWHEEL,uintptr_t(120u<<16),xy(150,260)); Check(take().events.empty(),"failed wheel coordinate conversion ignored"); screen_ok=true;
    Message(WM_LBUTTONUP); Check(take().events.empty(),"unmatched mouse release ignored");
    Message(WM_LBUTTONDOWN); auto old_generation=take().generation; Message(WM_KILLFOCUS); batch=take();
    Check(batch.generation!=old_generation && batch.events.empty(),"focus loss cancels already-delivered mouse hold via generation");
    Check(cursor==reinterpret_cast<HCURSOR>(2) && !(ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange),"focus loss restores default cursor and ImGui ownership");
    Reset(); Message(WM_LBUTTONDOWN); old_generation=take().generation; condemned2::SetGameplayInput(true); batch=take();
    Check(batch.generation!=old_generation && batch.events.empty() && clipped,"menu to gameplay clears native hover and button state");
    Message(WM_LBUTTONDOWN); p=Poll(); Check(!p.left_trigger && !p.right_trigger,"held menu mouse press cannot become gameplay attack");
    Message(WM_LBUTTONUP); Message(WM_LBUTTONDOWN); Check(Poll().left_trigger==255,"new click after transition release can attack");
    condemned2::SetGameplayInput(false); Message(WM_LBUTTONUP); Check(take().events.empty(),"gameplay release cannot click newly opened menu");
    Reset(); Message(WM_MOUSEMOVE,0,xy(5,6)); condemned2::SetSettingsMenuOpen(true); Check(take().events.empty(),"host settings clears pending native menu events");
    Message(WM_LBUTTONDOWN); Message(WM_MOUSEMOVE,0,xy(6,7)); Message(WM_MOUSEWHEEL,uintptr_t(120u<<16));
    Check(take().events.empty(),"host settings mouse stays with ImGui");
    condemned2::SetSettingsMenuOpen(false); Message(WM_LBUTTONUP); Check(take().events.empty(),"host settings closing mouse release is gated");
    Message(WM_LBUTTONDOWN); Check(take().events.size()==1,"fresh menu click works after host settings release");
    Reset();condemned2::SetSettingsMenuOpen(true);condemned2::SetSettingsMenuMousePassthrough(true);
    ImGui::test_io.WantCaptureMouse=ImGui::test_io.WantCaptureKeyboard=true;
    Message(WM_MOUSEMOVE,0,xy(25,35));Message(WM_LBUTTONDOWN,0,xy(25,35));Message(WM_LBUTTONUP,0,xy(25,35));
    Check(!condemned2::MenuButtonPending(),"PC category pointer feed never creates a native pad action");
    condemned2::PulseMenuButton(input::kA);batch=take();
    Check(batch.events.size()==3 && batch.events[1].kind==MenuMouseKind::LeftDown && batch.events[2].kind==MenuMouseKind::LeftUp,
          "explicit PC category passthrough preserves ordered pointer events despite ImGui capture");
    Check(!Poll().buttons && !Poll().left_trigger && !Poll().right_trigger,"PC pointer passthrough cannot bypass guest pad suppression");
    Key(VK_RETURN,true);p={true,input::kA,255,255,10000,10000,10000,10000};condemned2::KeyboardPad(0,p);
    Check(!p.buttons && !p.left_trigger && !p.right_trigger && !p.lx && !p.ly && !p.rx && !p.ry,
          "PC pointer passthrough preserves keyboard and physical-controller blocking");
    Key(VK_RETURN,false);Message(WM_LBUTTONDOWN,0,xy(25,35));old_generation=take().generation;
    condemned2::SetSettingsMenuMousePassthrough(false);batch=take();
    Check(batch.generation!=old_generation && batch.events.empty(),"disabling category feed cancels an outstanding native pointer hold");
    Message(WM_LBUTTONUP);Message(WM_LBUTTONDOWN);Check(take().events.empty(),"ordinary host modal retains its mouse input after passthrough is disabled");
    Message(WM_LBUTTONUP);condemned2::SetSettingsMenuMousePassthrough(true);foreground=nullptr;
    Message(WM_MOUSEMOVE,0,xy(40,50));Check(take().events.empty(),"PC category passthrough never bypasses foreground focus");
    foreground=reinterpret_cast<HWND>(1);condemned2::SetGameplayInput(true);Message(WM_MOUSEMOVE,0,xy(40,50));
    Check(take().events.empty() && !Poll().left_trigger,"PC category passthrough never routes gameplay mouse or attack");
    condemned2::SetSettingsMenuOpen(false);condemned2::SetGameplayInput(false);Message(WM_MOUSEMOVE,0,xy(50,60));
    Check(take().events.empty(),"closing PC settings revokes passthrough; normal ImGui capture remains authoritative");
    Reset(); Message(WM_LBUTTONDOWN); old_generation=take().generation; ImGui::test_io.WantCaptureMouse=true; batch=take();
    Check(batch.events.empty() && batch.generation!=old_generation,"host mouse capture cancels already-delivered native hold");
    ImGui::test_io.WantCaptureMouse=false; Message(WM_LBUTTONUP); Check(take().events.empty(),"host-captured release cannot activate native menu");
    Reset(); for(int i=0;i<300;++i) Message(WM_MOUSEMOVE,0,xy(i,20)); Check(take().events.size()==1,"large move burst coalesces within bounded queue");
    old_generation=take().generation;
    for(int i=0;i<64;++i) { Message(WM_LBUTTONDOWN); Message(WM_LBUTTONUP); }
    Message(WM_LBUTTONDOWN); batch=take(); Check(batch.events.empty() && batch.generation!=old_generation,"edge overflow cancels entire generation without stuck button");
    Message(WM_LBUTTONUP); Message(WM_LBUTTONDOWN); Message(WM_LBUTTONUP); Check(take().events.size()==2,"queue recovers after overflow and release");
    Reset(); Message(WM_MOUSEMOVE,0,xy(10,20)); take(); Message(WM_MOUSELEAVE); batch=take();
    Check(batch.events.size()==1 && batch.events[0].x==-1 && batch.events[0].y==-1 && cursor==reinterpret_cast<HCURSOR>(2),"client leave supplies native hover exit and restores system cursor");
    Message(WM_MOUSEMOVE,0,xy(10,20)); Check(cursor==reinterpret_cast<HCURSOR>(3),"client reentry restores custom cursor");
    Reset(true); Key(VK_ESCAPE,true); condemned2::SetGameplayInput(false);
    Check(cursor==reinterpret_cast<HCURSOR>(3) && !clipped,"pause transition restores custom cursor without needing mouse movement");
    Reset(); Message(WM_LBUTTONDOWN); old_generation=take().generation; Message(WM_SIZE); batch=take();
    Check(batch.generation!=old_generation && batch.events.empty(),"resize cancels held native pointer against stale layout");
    Message(WM_LBUTTONUP); Check(take().events.empty(),"resize-held release cannot activate newly laid out menu");
    Message(WM_LBUTTONDOWN); old_generation=take().generation; Message(WM_CAPTURECHANGED,0,2); batch=take();
    Check(batch.generation!=old_generation && batch.events.empty(),"another window taking capture cancels native held pointer");
    Reset(); Message(WM_LBUTTONDOWN); old_generation=take().generation; foreground=nullptr; batch=take();
    Check(batch.generation!=old_generation && batch.events.empty(),"consumer blocks unfocused event delivery even before focus message");
    Reset(); rect_ok=false; Message(WM_LBUTTONDOWN); Check(take().events.empty(),"invalid client rectangle never queues native hit test coordinates");
    Reset();
    result=0; Check(condemned2::KeyboardMessage(nullptr,WM_SETCURSOR,0,HTCLIENT,&result) && result==TRUE && cursor==reinterpret_cast<HCURSOR>(3),"client cursor message retains custom cursor");
    result=0; Check(!condemned2::KeyboardMessage(nullptr,WM_SETCURSOR,0,HTLEFT,&result) && cursor==reinterpret_cast<HCURSOR>(2),"nonclient cursor ownership returns to Windows resizing");
    Reset(); crow_ready=false; Message(WM_MOUSEMOVE,0,xy(10,20)); Check(cursor==reinterpret_cast<HCURSOR>(2) && !(ImGui::test_io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange),"missing custom asset falls back to system cursor");
    Reset(true); Message(WM_MOUSEMOVE,0,xy(10,20)); Message(WM_MOUSEWHEEL,uintptr_t(120u<<16)); Message(WM_LBUTTONDOWN); Check(take().events.empty(),"captured gameplay never emits menu mouse events");
    auto pulse = condemned2::PulseMenuButton;
    Reset(); Check(!condemned2::MenuButtonPending(),"native pulse pending starts false");
    pulse(input::kA); Check(condemned2::MenuButtonPending(),"native pulse pending includes unpolled queue"); clock_ms += 1000;
    Check(!Poll(1).buttons && Poll().buttons==input::kA,"delayed native tap starts at matching guest port poll without being lost");
    Check(condemned2::MenuButtonPending(),"native pulse pending includes active hold");
    clock_ms += 49; Check(Poll().buttons==input::kA,"native menu tap holds for fifty milliseconds from first poll");
    ++clock_ms; Check(!Poll().buttons,"native menu tap transitions to neutral after hold");
    Check(condemned2::MenuButtonPending(),"native pulse pending includes mandatory neutral interval");
    pulse(input::kA); clock_ms += 49; Check(!Poll().buttons,"queued same button cannot bridge mandatory neutral interval");
    ++clock_ms; Check(Poll().buttons==input::kA,"queued same button produces distinct new press after neutral interval");
    clock_ms += 500; Check(!Poll().buttons,"late poll still observes release before a following pulse");
    clock_ms += 100; Check(!Poll().buttons,"completed pulse never sticks");
    Check(!condemned2::MenuButtonPending(),"native pulse pending clears after final neutral interval");
    Reset(); pulse(input::kStart); pulse(input::kB); pulse(input::kDpadUp);
    Check(Poll().buttons==input::kStart,"native menu pulses retain FIFO ordering first");
    clock_ms += 50; Poll(); clock_ms += 50; Check(Poll().buttons==input::kB,"native menu pulses retain FIFO ordering second");
    clock_ms += 50; Poll(); clock_ms += 50; Check(Poll().buttons==input::kDpadUp,"native menu pulses retain FIFO ordering third");
    Reset(); pulse(input::kA); p={true,input::kY,12,34,123,456}; condemned2::KeyboardPad(0,p);
    Check(p.buttons==(input::kA|input::kY) && p.left_trigger==12 && p.right_trigger==34 && p.lx==123 && p.ly==456,"native tap merges without replacing physical controller state");
    Reset(); pulse(input::kA); pulse(input::kB); Poll(); Message(WM_KILLFOCUS); Message(WM_SETFOCUS);
    Check(!Poll().buttons && !condemned2::MenuButtonPending(),"focus loss clears active and queued native taps");
    Reset(); pulse(input::kA); condemned2::SetGameplayInput(true); p=Poll();
    Check(!p.buttons && !p.left_trigger && !p.right_trigger,"native menu tap never leaks into gameplay");
    pulse(input::kA); condemned2::SetGameplayInput(false); Check(!Poll().buttons,"gameplay cannot enqueue a deferred menu action");
    Reset(); pulse(input::kA); condemned2::SetSettingsMenuOpen(true); Check(!Poll().buttons,"host settings suppress native menu tap");
    pulse(input::kB); condemned2::SetSettingsMenuOpen(false); Check(!Poll().buttons,"opening and closing settings cancels all native taps");
    Reset(); pulse(input::kA); ImGui::test_io.WantCaptureMouse=true; take(); ImGui::test_io.WantCaptureMouse=false;
    Check(!Poll().buttons,"host mouse capture cancels native pulses even without a pad poll");
    pulse(input::kA); ImGui::test_io.WantCaptureMouse=true;
    Check(!condemned2::MenuButtonPending(),"pending query cancels stale pulses under host mouse capture");
    Reset(); pulse(input::kA); Message(WM_SIZE); Check(!Poll().buttons,"generation reset also clears menu pulses");
    Reset(); pulse(input::kX); Check(Poll().buttons==input::kX,"native left prompt emits exact X action");
    clock_ms += 50; Check(!Poll().buttons,"X prompt releases before following action");
    pulse(input::kY); clock_ms += 50; Check(Poll().buttons==input::kY,"native upper prompt emits exact Y action after neutral interval");
    Reset(); pulse(input::kY); condemned2::SetGameplayInput(true); Check(!Poll().buttons,"Y prompt cannot leak into gameplay on transition");
    Reset(); pulse(input::kLeftShoulder); pulse(input::kA|input::kLeftThumb); pulse(0); Check(!Poll().buttons,"native pulse API rejects unsupported gameplay buttons and empty input");
    Reset(); auto pulse_generation=take().generation; for(int i=0;i<33;++i) pulse(input::kA);
    Check(!Poll().buttons && take().generation!=pulse_generation,"native pulse overflow cancels bounded queue and generation safely");
    pulse(input::kB); Check(Poll().buttons==input::kB,"native pulse queue recovers after overflow");
    Reset(); app::Get().players[0].keyboard=false; app::Get().players[2].keyboard=true; pulse(input::kStart);
    Check(!Poll(0).buttons && Poll(2).buttons==input::kStart,"native pulse follows configured keyboard player without dependent poll order");
    Reset(true); int before=removals; Message(WM_DESTROY); Check(!clipped && removals==before+1 && cursor,"destroy unregisters mouse and restores cursor");
    // Corpse-grab eligibility is checked every completed frame, including while
    // the native tutorial owns the same physical Use key for dismissal.
    Reset();native_tutorial=1;Key('E',true);
    Check(!condemned2::InteractContextActive()&&!condemned2::InteractHeld(),
          "tutorial excludes corpse interaction without admitting a gameplay hold");
    Check(Poll().buttons==input::kB,
          "frame-by-frame corpse queries preserve fresh tutorial E dismissal");
    clock_ms+=100;
    Check(!condemned2::InteractContextActive(false)&&!condemned2::InteractHeld()&&Poll().buttons==input::kB,
          "repeated cached and refreshed corpse queries do not erase a held tutorial dismiss key");
    Key('E',false);clock_ms+=51;
    Check(!Poll().buttons,"tutorial dismissal releases normally after intervening corpse queries");
    Key('E',true);native_tutorial=0;condemned2::SetGameplayInput(true);
    Check(!condemned2::InteractHeld()&&!Poll().buttons,
          "closing tutorial still release-gates the dismissal key before gameplay");
    Key('E',false);Key('E',true);
    Check(condemned2::InteractHeld()&&Poll().buttons==input::kA,
          "fresh gameplay Use works after the tutorial release gate");
    for(uint32_t key:{uint32_t('O'),uint32_t(VK_LBUTTON),uint32_t(VK_RBUTTON)}) {
        Reset();auto binding=condemned2::DefaultInputPreferences();
        for(auto& action:binding.bindings)if(action.primary==key)action={};
        binding.bindings[size_t(condemned2::InputAction::Interact)]={0,key};
        Check(condemned2::SetInputPreferences(binding),"tutorial regression uses a valid alternate Use binding");
        native_tutorial=1;
        if(key=='O')Key(key,true);else Message(key==VK_LBUTTON?WM_LBUTTONDOWN:WM_RBUTTONDOWN);
        Check(!condemned2::InteractContextActive()&&!condemned2::InteractHeld()&&Poll().buttons==input::kB,
              "corpse queries preserve remapped keyboard and mouse tutorial dismissal");
        Check(condemned2::ConsumeMenuMouseEvents().events.empty(),
              "mouse-bound tutorial Use cannot also activate a native menu hit target");
    }
    Reset();native_tutorial=1;Key('E',true);foreground=nullptr;
    Check(!condemned2::InteractContextActive()&&!condemned2::InteractHeld(),
          "focus loss still rejects tutorial-owned Use during corpse queries");
    foreground=reinterpret_cast<HWND>(1);
    Check(!Poll().buttons,"focus recovery cannot resurrect an erased tutorial dismissal press");
    using condemned2::SaveHotkey;
    const auto take_save=[] { return condemned2::TakeSaveHotkey(); };
    Check(defaults.bindings[index(InputAction::QuickSave)].primary==VK_F5&&
          defaults.bindings[index(InputAction::QuickLoad)].primary==VK_F9&&
          std::string(condemned2::InputActionKey(InputAction::QuickSave))=="quick_save"&&
          std::string(condemned2::InputActionKey(InputAction::QuickLoad))=="quick_load",
          "Quick Save and Quick Load have independent persisted F5/F9 defaults");
    for(auto [key,expected]:{std::pair{VK_F5,SaveHotkey::Save},std::pair{VK_F9,SaveHotkey::Load}}) {
        Reset(true);Key(key,true);Key(key,false);
        Check(take_save()==expected&&take_save()==SaveHotkey::None,"a brief hotkey tap survives until one consumer and never repeats");
        Key(key,true);Check(take_save()==expected,"a new physical press queues the requested save action");
        Key(key,true,true);Key(key,true);
        Check(take_save()==SaveHotkey::None,"autorepeat and duplicate keydown never queue a held save action");
        p=Poll();Check(!p.buttons&&!p.left_trigger&&!p.right_trigger&&!p.lx&&!p.ly&&!p.rx&&!p.ry,
                      "save hotkeys do not synthesize controller input");
        Key(key,false);Key(key,true);Check(take_save()==expected,"release then press rearms the save action");
    }
    Reset(true);Key(VK_F5,true);Key(VK_F9,true);
    Check(condemned2::SaveHotkeyPending()&&condemned2::SaveHotkeyPending(),"cheap hotkey readiness does not consume a queued action");
    Check(take_save()==SaveHotkey::Save&&take_save()==SaveHotkey::None,"only the first outstanding save action is retained");
    Key(VK_F9,true,true);Check(take_save()==SaveHotkey::None,"discarded second press cannot replay from a hold");
    for(unsigned transition=0;transition<13;++transition) {
        Reset(true);Key(VK_F5,true);
        switch(transition) {
        case 0:condemned2::SetGameplayInput(false);break;
        case 1:condemned2::SetGameplayInput(false,true);break;
        case 2:condemned2::SetTutorialInput(true);break;
        case 3:condemned2::SetSettingsMenuOpen(true);break;
        case 4:Message(WM_KILLFOCUS);break;
        case 5:foreground=nullptr;break;
        case 6:minimized=true;break;
        case 7:visible=false;break;
        case 8:ImGui::test_io.WantCaptureKeyboard=true;break;
        case 9:ImGui::test_io.WantCaptureMouse=true;break;
        case 10:app::Get().players[0].keyboard=false;break;
        case 11:Key(VK_ESCAPE,true);break;
        case 12:native_tutorial=1;break;
        }
        Check(take_save()==SaveHotkey::None,"pending save is discarded when gameplay, focus, tutorial, menu or capture ownership changes");
        foreground=reinterpret_cast<HWND>(1);minimized=false;visible=true;ImGui::test_io={};
        app::Get().players[0].keyboard=true;native_tutorial=0;condemned2::SetSettingsMenuOpen(false);
        condemned2::SetTutorialInput(false);condemned2::SetGameplayInput(true);Message(WM_SETFOCUS);
        Key(VK_F5,true,true);
        Check(take_save()==SaveHotkey::None,"returning to gameplay never replays an earlier held save press");
    }
    Reset();Key(VK_F5,true);condemned2::SetGameplayInput(true);Key(VK_F5,true,true);
    Check(take_save()==SaveHotkey::None,"menu key holds do not become saves when gameplay begins");
    Reset(true);condemned2::SetSettingsMenuOpen(true);condemned2::BeginSettingsKeyCapture();Key(VK_F9,true);
    Check(condemned2::TakeSettingsKey()==VK_F9&&take_save()==SaveHotkey::None,"rebinding can capture F9 without loading a save");
    Reset(true);Key(VK_F5,true);condemned2::SetInputPreferences(defaults);
    Check(take_save()==SaveHotkey::None,"binding changes cancel pending save work");
    custom=defaults;custom.bindings[index(InputAction::QuickSave)]={'O',VK_XBUTTON1};
    custom.bindings[index(InputAction::QuickLoad)]={'U',VK_XBUTTON2};
    Check(condemned2::SetInputPreferences(custom),"save actions support distinct keyboard and mouse alternate bindings");
    Key(VK_F5,false);Key(VK_F5,true);Key(VK_F9,true);
    Check(take_save()==SaveHotkey::None,"old default save keys stop working after rebinding");
    for(auto [key,expected]:{std::pair{'O',SaveHotkey::Save},std::pair{'U',SaveHotkey::Load}}) {
        Key(key,true);Check(take_save()==expected,"remapped primary keyboard save action fires");Key(key,false);
    }
    for(auto [button,expected]:{std::pair{XBUTTON1,SaveHotkey::Save},std::pair{XBUTTON2,SaveHotkey::Load}}) {
        Message(WM_XBUTTONDOWN,uintptr_t(button)<<16);Check(take_save()==expected,"alternate mouse save action fires once");
        Message(WM_XBUTTONDOWN,uintptr_t(button)<<16);Check(take_save()==SaveHotkey::None,"mouse hold does not repeat save action");
        Message(WM_XBUTTONUP,uintptr_t(button)<<16);
    }
    toml::table save_hotkey_settings;condemned2::SaveInputSettings(&save_hotkey_settings);
    condemned2::SetInputPreferences(defaults);condemned2::LoadInputSettings(&save_hotkey_settings);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::QuickSave)].primary=='O'&&
          condemned2::GetInputPreferences().bindings[index(InputAction::QuickSave)].alternate==VK_XBUTTON1&&
          condemned2::GetInputPreferences().bindings[index(InputAction::QuickLoad)].primary=='U'&&
          condemned2::GetInputPreferences().bindings[index(InputAction::QuickLoad)].alternate==VK_XBUTTON2,
          "both quick-action binding slots persist and reload by stable setting names");
    Reset(true);auto old_config=toml::parse("[input_bindings]\nmove_forward=[116,0]\nkick=[120,0]\n");
    condemned2::LoadInputSettings(&old_config);const auto migrated=condemned2::GetInputPreferences();
    Check(migrated.bindings[index(InputAction::MoveForward)].primary==VK_F5&&
          migrated.bindings[index(InputAction::Kick)].primary==VK_F9&&
          !migrated.bindings[index(InputAction::QuickSave)].primary&&!migrated.bindings[index(InputAction::QuickLoad)].primary,
          "older custom F5/F9 bindings survive migration and only conflicting new defaults remain unbound");
    Reset(true);custom=defaults;custom.bindings[index(InputAction::QuickSave)]={VK_LBUTTON,0};
    custom.bindings[index(InputAction::PrimaryAttack)]={};condemned2::SetInputPreferences(custom);
    Key(VK_ESCAPE,true);Key(VK_ESCAPE,false);Message(WM_LBUTTONDOWN);
    Check(take_save()==SaveHotkey::None,"mouse recapture click cannot save");
    Message(WM_LBUTTONUP);Message(WM_LBUTTONDOWN);
    Check(take_save()==SaveHotkey::Save&&!Poll().left_trigger,"fresh captured primary mouse binding saves without attacking");
    Message(WM_LBUTTONUP);clock_ms+=100;Poll();
    p={true,input::kA,123,234,10000,20000,30000,4000};condemned2::KeyboardPad(0,p);
    Check(p.buttons==input::kA&&p.left_trigger==123&&p.right_trigger==234&&p.lx==10000&&p.ly==20000&&p.rx==30000&&p.ry==4000,
          "hotkey polling preserves real controller controls and analog values");
    using condemned2::SaveNoticeKind;
    for(bool playing:{false,true}) {
        Reset(playing);Key('W',true);Key(VK_F5,true);
        condemned2::PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
        Key(VK_RETURN,true);Key(VK_ESCAPE,true);Message(WM_LBUTTONDOWN);Raw(20,15);
        p=Poll();
        Check(!p.buttons&&!p.left_trigger&&!p.right_trigger&&!p.lx&&!p.ly&&!p.rx&&!p.ry,
              "load preparation blocks held and new keyboard/mouse gameplay and menu actions");
        Check(!condemned2::InteractHeld()&&!condemned2::SaveHotkeyPending()&&
              condemned2::ConsumeMenuMouseEvents().events.empty(),"load preparation discards grabs, queued saves and native pointer clicks");
        for(int port=0;port<app::kPorts;++port) {
            p={true,input::kA|input::kStart,123,234,10000,20000,30000,4000};condemned2::KeyboardPad(port,p);
            Check(p.connected&&!p.buttons&&!p.left_trigger&&!p.right_trigger&&!p.lx&&!p.ly&&!p.rx&&!p.ry,
                  "every physical controller is neutral while preserving its connection during load preparation");
        }
        condemned2::PublishSaveNotice(SaveNoticeKind::Error,"Load cancelled.");
        p={true,input::kA,0,0,0,0,0,0};condemned2::KeyboardPad(0,p);
        Check(!p.buttons,"failed preparation waits for controller release before accepting a new action");
        Key(VK_RETURN,true,true);Key('W',true,true);p=Poll();
        Check(!p.buttons&&!p.ly,"failed preparation never replays held keyboard input");
        p={true};condemned2::KeyboardPad(0,p);p={true,input::kA};condemned2::KeyboardPad(0,p);
        Check(p.buttons==input::kA,"controller can dismiss a real error after releasing the prior hold");
        Key(VK_RETURN,false);Key(VK_ESCAPE,false);Key('W',false);Message(WM_LBUTTONUP);
        Key(VK_RETURN,true);Check(Poll().buttons&input::kA,"fresh keyboard confirmation works after preparation fails");
    }
    // Gun melee is an appended, configurable firearm-only action. It emits the
    // native held Hook modifier first, then RT after native readiness.
    Check(index(InputAction::QuickLoad)==26&&index(InputAction::GunMelee)==27&&condemned2::kInputActionCount==28,
          "gun melee appends without changing existing action indices");
    Check(defaults.bindings[index(InputAction::GunMelee)].primary=='V'&&
          std::string(condemned2::InputActionKey(InputAction::GunMelee))=="gun_melee"&&
          std::string(condemned2::InputActionName(InputAction::GunMelee))=="Gun melee",
          "Controls enumeration exposes separate default V gun melee and stable persistence name");
    auto gun=[] {Reset(true);condemned2::SetMeleeInput(false);condemned2::ObserveGunMelee(301,401,false);};
    auto gun_hook=[] {const auto pad=Poll();Check(pad.buttons==input::kLeftThumb&&!pad.right_trigger&&!pad.left_trigger,
        "gun melee emits only Hook while waiting for native modifier readiness");};
    auto gun_strike=[] {const auto pad=Poll();
        Check(pad.buttons==input::kLeftThumb&&pad.right_trigger==255&&!pad.left_trigger,
        "acknowledged gun melee emits Hook and RT without an aim or block trigger");};
    auto gun_press=[&] {gun_hook();condemned2::ObserveGunMelee(301,401,true);gun_strike();condemned2::CompleteGunMelee(301,401);};
    auto gun_quiet=[] {const auto pad=Poll();Check(!(pad.buttons&input::kLeftThumb)&&!pad.right_trigger,
        "ineligible or released gun melee emits neither Hook nor fire");};
    gun();Key('V',true);Key('V',false);gun_press();clock_ms+=51;gun_quiet();
    gun();Key('V',true);gun_press();clock_ms+=500;Key('V',true,true);gun_quiet();Key('V',false);gun_quiet();
    gun();Key('Q',true);Message(WM_LBUTTONDOWN);gun_strike();
    gun();Message(WM_LBUTTONDOWN);p=Poll();Check(p.right_trigger==255&&!p.buttons,"ordinary gunfire keeps its original binding");
    gun();Key('Q',true);p=Poll();Check(p.buttons==input::kLeftThumb&&!p.right_trigger,"ordinary Hook remains a modifier without firing");
    gun();Message(WM_MBUTTONDOWN);gun_quiet();
    Reset(true);Message(WM_MBUTTONDOWN);p=Poll();Check(p.left_trigger==255&&p.right_trigger==255,"block remains melee-only");
    gun();custom=defaults;custom.bindings[index(InputAction::GunMelee)]={'O',VK_XBUTTON1};
    Check(condemned2::SetInputPreferences(custom),"gun melee accepts keyboard primary and mouse alternate");
    Key('V',true);gun_quiet();Key('V',false);Key('O',true);gun_press();Key('O',false);clock_ms+=51;gun_quiet();
    Message(WM_XBUTTONDOWN,uintptr_t(XBUTTON1)<<16);gun_press();Message(WM_XBUTTONUP,uintptr_t(XBUTTON1)<<16);clock_ms+=51;gun_quiet();
    toml::table gun_settings;condemned2::SaveInputSettings(&gun_settings);
    condemned2::SetInputPreferences(defaults);condemned2::LoadInputSettings(&gun_settings);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)].primary=='O'&&
          condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)].alternate==VK_XBUTTON1,
          "both gun melee slots round trip through portable settings");
    custom=defaults;custom.bindings[index(InputAction::GunMelee)]={0,'P'};
    Check(condemned2::SetInputPreferences(custom),"gun melee supports alternate-only keyboard binding");
    Key('P',true);gun_press();Key('P',false);clock_ms+=51;gun_quiet();
    for(bool alternate:{false,true}) {
        gun();auto old=toml::parse(alternate?"[input_bindings]\nmove_forward=[85,86]\ninteract=[79,0]\n":
            "[input_bindings]\nmove_forward=[86,0]\ninteract=[79,0]\n");
        condemned2::LoadInputSettings(&old);const auto value=condemned2::GetInputPreferences();
        Check(value.bindings[index(InputAction::MoveForward)].primary==uint32_t(alternate?'U':'V')&&
              value.bindings[index(InputAction::MoveForward)].alternate==uint32_t(alternate?'V':0)&&
              value.bindings[index(InputAction::Interact)].primary=='O'&&
              !value.bindings[index(InputAction::GunMelee)].primary&&!value.bindings[index(InputAction::GunMelee)].alternate,
              "old custom V bindings survive migration; only the new conflicting default becomes unbound");
        Key('V',true);p=Poll();Check(p.ly==32767&&!p.buttons&&!p.right_trigger,"migrated V still performs its original custom action");
    }
    gun();auto old=toml::parse("[input_bindings]\nmove_forward=[85,0]\n");condemned2::LoadInputSettings(&old);
    Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U'&&
          condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)].primary=='V',"nonconflicting old settings gain the V default");
    auto explicit_unbound=toml::parse("[input_bindings]\ngun_melee=[0,0]\n");condemned2::LoadInputSettings(&explicit_unbound);
    Key('V',true);gun_quiet();Check(!condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)].primary,
        "explicit saved unbound gun melee remains unbound");
    toml::table unbound_gun_settings;condemned2::SaveInputSettings(&unbound_gun_settings);
    condemned2::SetInputPreferences(defaults);condemned2::LoadInputSettings(&unbound_gun_settings);
    const auto unbound_gun=condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)];
    Check(!unbound_gun.primary&&!unbound_gun.alternate,"explicit unbound gun melee stays unbound after saving and reloading");
    for(const char* bad:{"[input_bindings]\ngun_melee=[86]\n","[input_bindings]\ngun_melee=[86,0]\nmove_forward=[86,0]\n"}) {
        auto invalid=toml::parse(bad);condemned2::LoadInputSettings(&invalid);
        Check(condemned2::GetInputPreferences().bindings[index(InputAction::MoveForward)].primary=='U'&&
              !condemned2::GetInputPreferences().bindings[index(InputAction::GunMelee)].primary,
              "malformed or explicitly conflicting new bindings preserve the current valid configuration");
    }
    for(bool short_tap:{false,true})for(unsigned context=0;context<13;++context) {
        gun();
        if(context==0)condemned2::SetMeleeInput(true);
        if(context==1)condemned2::SetGameplayInput(false);
        if(context==2)condemned2::SetTutorialInput(true);
        if(context==3)examine();
        if(context==4)body_questions();
        if(context==5)condemned2::ObserveCameraInput(101,true);
        if(context==6) {Key('R',true);Poll();condemned2::ObserveToolWheel(102,0x123400,true);}
        if(context==7) {condemned2::MouseDelta axes;condemned2::ApplyAntennaMouse(true,axes);}
        if(context==8)condemned2::SetSettingsMenuOpen(true);
        if(context==9)ImGui::test_io.WantCaptureMouse=true;
        if(context==10)foreground=nullptr;
        if(context==11)condemned2::PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
        if(context==12) {Key(VK_ESCAPE,true);Key(VK_ESCAPE,false);}
        Key('V',true);if(short_tap)Key('V',false);gun_quiet();
        if(context==0)condemned2::SetMeleeInput(false);
        if(context==1)condemned2::SetGameplayInput(true);
        if(context==2)condemned2::SetTutorialInput(false);
        if(context==3||context==4)examine(false);
        if(context==5)condemned2::ObserveCameraInput(101,false);
        if(context==6) {Key('R',false);condemned2::ObserveToolWheel(102,0x123400,false);}
        if(context==7) {condemned2::MouseDelta axes;condemned2::ApplyAntennaMouse(false,axes);}
        if(context==8)condemned2::SetSettingsMenuOpen(false);
        if(context==9)ImGui::test_io.WantCaptureMouse=false;
        if(context==10) {foreground=reinterpret_cast<HWND>(1);Message(WM_SETFOCUS);}
        if(context==11)condemned2::PublishSaveNotice(SaveNoticeKind::Error,"Cancelled.");
        if(context==12) {Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);}
        if(!short_tap)Key('V',true,true);
        gun_quiet(); // A blocked tap cannot replay during its 50 ms minimum.
        clock_ms+=51; // Let the unrelated Escape recapture tap finish.
        Key('V',false);Key('V',true);gun_press();
    }
    for(bool alternate:{false,true})for(auto [key,menu_button]:{
        std::pair{'W',input::kDpadUp},std::pair{'S',input::kDpadDown},
        std::pair{'A',input::kDpadLeft},std::pair{'D',input::kDpadRight},
        std::pair{char(VK_SPACE),input::kA},std::pair{'E',input::kA}}) {
        gun();custom=defaults;
        for(auto& binding:custom.bindings) {
            if(binding.primary==uint32_t(key))binding.primary=0;
            if(binding.alternate==uint32_t(key))binding.alternate=0;
        }
        custom.bindings[index(InputAction::GunMelee)]=alternate?condemned2::InputBinding{0,uint32_t(key)}:
            condemned2::InputBinding{uint32_t(key),0};
        Check(condemned2::SetInputPreferences(custom),"gun melee can reuse a fixed menu key after clearing its gameplay binding");
        condemned2::SetGameplayInput(false);Key(key,true);p=Poll();
        Check(p.buttons==menu_button&&!p.left_trigger&&!p.right_trigger,
            "rebinding gun melee preserves fixed WASD navigation and Space/E menu confirmation");
        condemned2::SetGameplayInput(true);Key(key,true,true);gun_quiet();
        Key(key,false);Key(key,true);gun_press();
    }
    gun();custom=defaults;custom.bindings[index(InputAction::GunMelee)]={'V','O'};condemned2::SetInputPreferences(custom);
    condemned2::ObserveCameraInput(101,true);Key('V',true);Key('O',true);Key('V',false);
    condemned2::ObserveCameraInput(101,false);gun_quiet();
    Key('O',true,true);gun_quiet(); // Releasing one binding cannot rearm another held binding.
    Key('V',true);gun_press();Key('V',false);clock_ms+=51;gun_quiet();
    Key('O',false);Key('O',true);gun_press();
    gun();Key('V',true);gun_press();condemned2::ObserveCameraInput(101,true);
    condemned2::ObserveCameraInput(202,false);gun_quiet();
    condemned2::ObserveCameraInput(101,false);Key('V',true,true);gun_quiet();
    Key('V',false);Key('V',true);gun_press();
    gun();Key('V',true);gun_press();Message(WM_KILLFOCUS);Message(WM_SETFOCUS);Key('V',true,true);gun_quiet();
    Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);Key('V',false);Key('V',true);gun_press();
    gun();Key('V',true);gun_press();condemned2::SetTutorialInput(true);condemned2::SetTutorialInput(false);gun_quiet();
    gun();Key('V',true);gun_press();examine();examine(false);gun_quiet();
    gun();Key('V',true);gun_press();condemned2::SetMeleeInput(true);condemned2::SetMeleeInput(false);gun_quiet();
    // Native readiness must follow the actual Hook report, and only native
    // Fire consumption completes the paired trigger pulse.
    gun();condemned2::ObserveGunMelee(301,401,true);Key('V',true);Key('V',false);gun_hook();
    clock_ms+=150;gun_hook();condemned2::ObserveGunMelee(301,401,false);gun_hook();
    Check(!condemned2::CompleteGunMelee(301,401),"Hook alone cannot authorize standing bash");gun_hook();
    condemned2::ObserveGunMelee(301,401,true);Check(!condemned2::CompleteGunMelee(301,401),"unreported Strike cannot authorize standing bash");gun_strike();
    Check(!condemned2::CompleteGunMelee(302,401)&&!condemned2::CompleteGunMelee(301,402),"mismatched player or weapon cannot authorize standing bash");gun_strike();
    condemned2::ObserveGunMelee(301,401,true);gun_strike();
    Check(condemned2::CompleteGunMelee(301,401),"reported dedicated Strike authorizes one standing bash");gun_quiet();
    Check(!condemned2::CompleteGunMelee(301,401),"consumed dedicated Strike cannot authorize ordinary fire");
    gun();Key('V',true);gun_hook();condemned2::ObserveGunMelee(301,401,true);gun_strike();clock_ms+=501;
    Check(!condemned2::CompleteGunMelee(301,401),"expired Strike cannot authorize standing bash even before another poll");
    gun();Key('V',true);gun_hook();condemned2::ObserveGunMelee(301,401,true);gun_strike();
    condemned2::SetGameplayInput(false,false);
    Check(!condemned2::CompleteGunMelee(301,401),"menu transition cancels standing bash authorization");
    gun();
    condemned2::ObserveGunMelee(301,401,true);gun_quiet();
    Key('V',true);gun_press();
    gun();condemned2::ObserveGunMelee(0,0,false);Key('V',true);gun_quiet();
    condemned2::ObserveGunMelee(301,401,true);gun_quiet();Key('V',true,true);gun_quiet();
    Key('V',false);Key('V',true);gun_press();
    for(bool strike:{false,true})for(bool replace_player:{false,true}) {
        gun();Key('V',true);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        condemned2::ObserveGunMelee(replace_player?302:301,replace_player?401:402,true);gun_quiet();
        condemned2::ObserveGunMelee(301,401,true);Key('V',true,true);gun_quiet();
        Key('V',false);Key('V',true);gun_press();
    }
    for(bool strike:{false,true}) {
        gun();Key('V',true);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        clock_ms+=499;
        if(strike)gun_strike();else gun_hook();
        ++clock_ms;gun_quiet(); // Timeout only aborts; it can never authorize RT.
        condemned2::ObserveGunMelee(301,401,true);Key('V',true,true);gun_quiet();
        Key('V',false);Key('V',true);gun_press();
        gun();Key('V',true);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        clock_ms+=500;condemned2::ObserveGunMelee(301,401,true);gun_quiet();
    }
    gun();Key('V',true);gun_hook();condemned2::ObserveGunMelee(301,401,true);gun_strike();
    condemned2::ObserveGunMelee(301,401,false);gun_quiet();
    condemned2::ObserveGunMelee(301,401,true);Key('V',true,true);gun_quiet();
    Key('V',false);Key('V',true);gun_press();
    // In-progress requests, including released short taps, must not cross a
    // context transition even when its native callback arrives afterward.
    for(bool strike:{false,true})for(unsigned context=0;context<15;++context) {
        gun();Key('V',true);Key('V',false);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        if(context==0)condemned2::SetMeleeInput(true);
        if(context==1)condemned2::SetGameplayInput(false);
        if(context==2)condemned2::SetTutorialInput(true);
        if(context==3)examine();
        if(context==4)body_questions();
        if(context==5)condemned2::ObserveCameraInput(101,true);
        if(context==6){Key('R',true);condemned2::ObserveToolWheel(102,0x123400,true);}
        if(context==7){condemned2::MouseDelta axes;condemned2::ApplyAntennaMouse(true,axes);}
        if(context==8)condemned2::SetSettingsMenuOpen(true);
        if(context==9)ImGui::test_io.WantCaptureMouse=true;
        if(context==10)foreground=nullptr;
        if(context==11)condemned2::PublishSaveNotice(SaveNoticeKind::PreparingLoad,"Loading...");
        if(context==12){Key(VK_ESCAPE,true);Key(VK_ESCAPE,false);}
        if(context==13)Message(WM_CAPTURECHANGED,0,2);
        if(context==14)condemned2::SetInputPreferences(defaults);
        condemned2::ObserveGunMelee(301,401,true);gun_quiet();
        if(context==0)condemned2::SetMeleeInput(false);
        if(context==1)condemned2::SetGameplayInput(true);
        if(context==2)condemned2::SetTutorialInput(false);
        if(context==3||context==4)examine(false);
        if(context==5)condemned2::ObserveCameraInput(101,false);
        if(context==6){Key('R',false);condemned2::ObserveToolWheel(102,0x123400,false);}
        if(context==7){condemned2::MouseDelta axes;condemned2::ApplyAntennaMouse(false,axes);}
        if(context==8)condemned2::SetSettingsMenuOpen(false);
        if(context==9)ImGui::test_io.WantCaptureMouse=false;
        if(context==10){foreground=reinterpret_cast<HWND>(1);Message(WM_SETFOCUS);}
        if(context==11)condemned2::PublishSaveNotice(SaveNoticeKind::Error,"Cancelled.");
        if(context==12||context==13){Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);}
        condemned2::ObserveGunMelee(301,401,true);condemned2::CompleteGunMelee(301,401);gun_quiet();
        clock_ms+=51;Key('V',true);gun_press();
    }
    gun();Key('V',true);gun_hook();Key('V',false);Key('V',true); // A second edge during this request is not queued.
    condemned2::ObserveGunMelee(301,401,true);gun_strike();condemned2::CompleteGunMelee(301,401);gun_quiet();
    Key('V',true,true);gun_quiet();Key('V',false);Key('V',true);gun_press();
    for(bool strike:{false,true}) {
        gun();Key('V',true);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        Key(VK_ESCAPE,true);Key(VK_ESCAPE,false);Message(WM_LBUTTONDOWN);Message(WM_LBUTTONUP);
        condemned2::ObserveGunMelee(301,401,true);gun_quiet();
        gun();Key('V',true);gun_hook();
        if(strike){condemned2::ObserveGunMelee(301,401,true);gun_strike();}
        Key('R',true);condemned2::ObserveToolWheel(102,0x123400,true);
        Key('R',false);condemned2::ObserveToolWheel(102,0x123400,false);
        condemned2::ObserveGunMelee(301,401,true);gun_quiet();
    }
    gun();Key('V',true);gun_hook();Message(WM_LBUTTONDOWN);gun_strike();
    condemned2::CompleteGunMelee(301,401);Message(WM_LBUTTONUP);clock_ms+=51;gun_hook();
    condemned2::ObserveGunMelee(301,401,true);gun_strike();condemned2::CompleteGunMelee(301,401);gun_quiet();
    gun();Key('V',true);gun_hook();
    input::Pad mixed{true,input::kB,123,234,10000,20000,30000,4000};
    const auto original_mixed=mixed;condemned2::KeyboardPad(0,mixed);
    Check(mixed.buttons==(original_mixed.buttons|input::kLeftThumb)&&mixed.left_trigger==123&&mixed.right_trigger==234&&
          mixed.lx==10000&&mixed.ly==20000&&mixed.rx==30000&&mixed.ry==4000,
          "awaiting gun melee adds only Hook and does not block or replace physical controller input");
    condemned2::ObserveGunMelee(301,401,true);gun_strike();condemned2::CompleteGunMelee(301,401);
    mixed=original_mixed;condemned2::KeyboardPad(0,mixed);
    Check(mixed.buttons==original_mixed.buttons&&mixed.left_trigger==123&&mixed.right_trigger==234,
          "native completion clears only the dedicated pulse while physical controller attacks remain unchanged");
    for(bool camera_active:{false,true}) {
        gun();condemned2::ObserveCameraInput(101,camera_active);
        input::Pad physical{true,input::kLeftThumb|input::kB,123,234,10000,20000,30000,4000};
        const auto expected=physical;condemned2::KeyboardPad(0,physical);
        Check(physical.buttons==expected.buttons&&physical.left_trigger==expected.left_trigger&&physical.right_trigger==expected.right_trigger&&
              physical.lx==expected.lx&&physical.ly==expected.ly&&physical.rx==expected.rx&&physical.ry==expected.ry,
              "separate keyboard gun action leaves all real controller controls unchanged");
    }
    std::printf("PASS: %d input assertions; production backend, mocked Win32/ImGui host; no desktop mutation\n",checks);
}
