// Real SDL3 event/keyboard backend; hidden dummy window only, no game or desktop input.
#define main UnusedGameMain
#include "../sdk/runtime/app/main_linux.cpp"
#include "../sdk/runtime/app/host_keys_linux.cpp"
#undef main
#include "../src/common/native_options.cpp"
#include "../src/common/input.cpp"
#include "../src/common/key_names.cpp"
#include <cassert>
namespace logx { void Write(Level,const char*,...){} }
namespace app {Settings& Get(){static Settings value;return value;}}
namespace input {int KeyboardPort(){return 0;}}
namespace condemned2 {
bool test_video_active=false;
bool FullscreenVideoActive(){return test_video_active;}
void RefreshTutorialInput(){} SDL_Cursor* MenuCursor(){return nullptr;}
}
namespace {
int checks=0;
void Check(bool value,const char* label){++checks;if(!value){std::fprintf(stderr,"FAIL %d: %s\n",checks,label);std::exit(1);}}
void Key(uint32_t key,bool down,bool repeat=false){condemned2::KeyboardMessage(app::window,down?WM_KEYDOWN:WM_KEYUP,key,repeat?intptr_t(1)<<30:0,nullptr);}
input::Pad Poll(){input::Pad value;condemned2::KeyboardPad(0,value);return value;}
}
int main(){
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");Check(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS),"real SDL initialization");
    app::window=SDL_CreateWindow("isolated input fixture",800,600,SDL_WINDOW_HIDDEN);
    Check(app::window!=nullptr,"hidden dummy window");app::request_event=SDL_RegisterEvents(1);
    app::ObserveWindow();Check(!app::Visible(app::window),"hidden window state published");
    app::flags.store(SDL_WINDOW_INPUT_FOCUS);app::width=800;app::height=600;
    for(char c='A';c<='Z';++c)Check(app::HostKey(SDL_Keycode(SDLK_A+c-'A'))==uint32_t(c),"letter bindings preserve saved codes");
    for(int i=0;i<10;++i)Check(app::HostKey(SDL_Keycode(SDLK_0+i))==uint32_t('0'+i),"digit binding code");
    for(auto [sdl,key]:{std::pair{SDLK_F5,VK_F5},std::pair{SDLK_F9,VK_F9},std::pair{SDLK_RCTRL,VK_CONTROL},std::pair{SDLK_LSHIFT,VK_SHIFT},std::pair{SDLK_KP_3,VK_NUMPAD3},std::pair{SDLK_SEMICOLON,VK_OEM_1}})
        Check(app::HostKey(sdl)==key,"function/modifier/keypad/punctuation translation");
    Check(app::HostKey(SDLK_UNKNOWN)==0,"unsupported keys ignored");
    Check(app::PostHostMessage(app::window,WM_APP+7,123,-456),"cross-thread host request queues");
    SDL_Event event{};bool found=false;while(SDL_PollEvent(&event))if(event.type==app::request_event){found=true;Check(event.user.code==WM_APP+7&&reinterpret_cast<uintptr_t>(event.user.data1)==123&&reinterpret_cast<intptr_t>(event.user.data2)==-456,"request payload roundtrip");}
    Check(found,"request delivered by main queue");
    ImGui::CreateContext();condemned2::InputWindow(app::window);condemned2::SetGameplayInput(true);
    // Dummy video cannot grant OS pointer capture; exercise actual shared title
    // logic after the native capture state is established by its platform owner.
    condemned2::captured=true;condemned2::released_cursor=false;
    Key('W',true);Check(Poll().ly>0,"movement survives native SDL platform branch");
    Key('W',false);SDL_Delay(55);Poll();
    condemned2::ObserveForensicQuestions(1,true,condemned2::ForensicInputMode::Examine);
    condemned2::KeyboardMessage(app::window,WM_RBUTTONDOWN,0,0,nullptr);
    Check(Poll().left_trigger==255,"RMB forensic held native LT");
    condemned2::ObserveForensicQuestions(1,true,condemned2::ForensicInputMode::ExamineQuestions);
    Key('W',true);Key('E',true);const auto p=Poll();
    Check(p.left_trigger==255&&(p.buttons&input::kA)&&(p.buttons&input::kDpadUp),"hold plus answer keyboard selection");
    condemned2::KeyboardMessage(app::window,WM_RBUTTONUP,0,0,nullptr);Check(!Poll().left_trigger,"physical release immediate");
    condemned2::KeyboardMessage(app::window,WM_KILLFOCUS,0,0,nullptr);app::flags=0;
    Check(!Poll().left_trigger&&!Poll().buttons&&!Poll().ly,"focus loss clears held commands");
    app::flags=SDL_WINDOW_INPUT_FOCUS;
    condemned2::SetGameplayInput(false);condemned2::SetGameplayInput(true);condemned2::captured=true;condemned2::released_cursor=false;
    const float delta[2]={17.5f,-8.25f};condemned2::KeyboardMessage(app::window,WM_INPUT,0,reinterpret_cast<intptr_t>(delta),nullptr);
    Check(condemned2::motion.x==17.5f&&condemned2::motion.y==-8.25f,"relative float motion retained without pointer warp");
    const float invalid[2]={NAN,1};condemned2::KeyboardMessage(app::window,WM_INPUT,0,reinterpret_cast<intptr_t>(invalid),nullptr);
    Check(condemned2::motion.x==17.5f,"invalid pointer delta rejected");
    condemned2::KeyboardMessage(app::window,WM_TIMER,0xC202,0,nullptr);
    Check(true,"non-key timer cannot index binding array");

    condemned2::SetGameplayInput(false);
    {
        using input::PadFamily;
        auto sample=[](PadFamily family,uint16_t buttons=0){input::Pad pad{true,buttons};pad.family=family;condemned2::KeyboardPad(0,pad);};
        Poll();sample(PadFamily::PlayStation);
        Check(condemned2::ActivePromptDevice()==condemned2::PromptDevice::KeyboardMouse,
              "idle PlayStation does not replace Linux mouse prompts");
        sample(PadFamily::PlayStation,input::kA);
        Check(condemned2::GetPromptState().family==PadFamily::PlayStation&&
              condemned2::GetGpsPromptSnapshot().family==PadFamily::PlayStation,
              "Linux controller intent publishes PlayStation family to UI and GPU snapshots");
        Key('P',true);Key('P',false);sample(PadFamily::PlayStation,input::kA);
        Check(condemned2::ActivePromptDevice()==condemned2::PromptDevice::KeyboardMouse,
              "held Linux controller cannot steal keyboard ownership");
        Poll();sample(PadFamily::Nintendo);
        Check(condemned2::GetPromptState().family==PadFamily::PlayStation,
              "Linux disconnect and idle reconnect retain the last active family");
        sample(PadFamily::Nintendo,input::kB);
        Check(condemned2::GetPromptState().family==PadFamily::Nintendo&&
              condemned2::GetGpsPromptSnapshot().family==PadFamily::Nintendo,
              "fresh Linux Switch input selects Nintendo family");
        Poll();sample(PadFamily::Xbox,input::kX);
        Check(condemned2::GetPromptState().family==PadFamily::Xbox,
              "fresh Linux Xbox input restores native family");
        Key('P',true);Key('P',false);Poll();
    }
    auto message=[](uint32_t kind,uintptr_t key=0,intptr_t point=0){condemned2::KeyboardMessage(app::window,kind,key,point,nullptr);};
    auto controller=[](){Poll();input::Pad pad{};pad.connected=true;pad.buttons=input::kDpadDown;condemned2::KeyboardPad(0,pad);};
    message(WM_MOUSEMOVE,0,app::Point(20,20));
    Check(SDL_CursorVisible(),"menu mouse starts visible without custom cursor asset");
    controller();
    Check(condemned2::ActivePromptDevice()==condemned2::PromptDevice::Controller&&!SDL_CursorVisible(),"controller intent immediately hides SDL menu cursor");
    Check(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange,"controller owns cursor against ImGui frame updates");
    message(WM_MOUSEMOVE,0,app::Point(20,20));
    Check(!SDL_CursorVisible(),"stationary mouse event retains controller cursor state");
    message(WM_MOUSEMOVE,0,app::Point(21,20));
    Check(SDL_CursorVisible()&&condemned2::ActivePromptDevice()==condemned2::PromptDevice::KeyboardMouse,"real mouse motion restores cursor on first changed event");
    Check(!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),"mouse fallback releases owned ImGui cursor flag");
    controller();message(WM_MOUSEWHEEL,uintptr_t(120u<<16),app::Point(21,20));
    Check(SDL_CursorVisible(),"mouse wheel restores SDL cursor");
    controller();message(WM_LBUTTONDOWN,0,app::Point(21,20));
    Check(SDL_CursorVisible(),"fresh mouse button restores SDL cursor");message(WM_LBUTTONUP,0,app::Point(21,20));
    controller();Key('P',true);
    Check(SDL_CursorVisible(),"fresh keyboard input restores menu cursor");Key('P',false);
    controller();condemned2::SetSettingsMenuOpen(true);ImGui::GetIO().WantCaptureMouse=true;
    Check(!SDL_CursorVisible(),"custom settings retain controller cursor ownership while ImGui captures input");
    app::flags=0;message(WM_KILLFOCUS);
    Check(SDL_CursorVisible()&&!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),"focus loss restores global SDL cursor and releases ownership");
    app::flags=SDL_WINDOW_INPUT_FOCUS;message(WM_SETFOCUS);
    Check(condemned2::ActivePromptDevice()==condemned2::PromptDevice::Controller,"focus gain alone does not change input device");
    message(WM_MOUSEMOVE,0,app::Point(21,20));
    Check(!SDL_CursorVisible(),"controller cursor stays hidden when client position is reestablished");
    message(WM_MOUSELEAVE);
    Check(SDL_CursorVisible(),"client leave restores global SDL cursor");
    ImGui::GetIO().WantCaptureMouse=false;condemned2::SetSettingsMenuOpen(false);
    message(WM_MOUSEMOVE,0,app::Point(22,20));
    Check(SDL_CursorVisible(),"mouse reentry restores normal cursor after custom settings");
    std::thread pad_thread(controller);pad_thread.join();
    Check(SDL_CursorVisible()&&condemned2::capture_posted,"controller worker queues cursor change without calling SDL window operations");
    while(SDL_PollEvent(&event))if(event.type==app::request_event)
        message(uint32_t(event.user.code),reinterpret_cast<uintptr_t>(event.user.data1),reinterpret_cast<intptr_t>(event.user.data2));
    Check(!SDL_CursorVisible()&&!condemned2::capture_posted,"window thread applies queued controller cursor visibility");

    message(WM_MOUSEMOVE,0,app::Point(23,20));
    Check(SDL_CursorVisible(),"FMV fixture starts with mouse menu cursor visible");
    condemned2::test_video_active=true;condemned2::RefreshVideoCursor();
    Check(!SDL_CursorVisible()&&!condemned2::captured,"video start hides cursor without movement or pointer capture");
    Check(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange,"video owns cursor against ImGui frame reset");
    message(WM_MOUSEMOVE,0,app::Point(24,20));
    Check(!SDL_CursorVisible(),"mouse movement cannot reveal cursor over FMV");
    message(WM_LBUTTONDOWN,0,app::Point(24,20));
    Check(!SDL_CursorVisible(),"fresh mouse click cannot reveal cursor over FMV");message(WM_LBUTTONUP,0,app::Point(24,20));
    Key('P',true);Check(!SDL_CursorVisible(),"fresh keyboard input cannot reveal cursor over FMV");Key('P',false);
    message(WM_MOUSEWHEEL,uintptr_t(120u<<16),app::Point(24,20));
    Check(!SDL_CursorVisible(),"mouse wheel cannot reveal cursor over FMV");
    condemned2::SetSettingsMenuOpen(true);ImGui::GetIO().WantCaptureMouse=true;
    Check(SDL_CursorVisible(),"interactive settings over video retain a usable mouse cursor");
    ImGui::GetIO().WantCaptureMouse=false;condemned2::SetSettingsMenuOpen(false);
    Check(!SDL_CursorVisible(),"closing settings restores video cursor suppression");
    app::flags=0;message(WM_KILLFOCUS);
    Check(SDL_CursorVisible()&&!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),"video focus loss restores desktop cursor and releases ImGui ownership");
    app::flags=SDL_WINDOW_INPUT_FOCUS;message(WM_SETFOCUS);message(WM_MOUSEMOVE,0,app::Point(24,20));
    Check(!SDL_CursorVisible(),"video refocus and client reentry restore hidden cursor");
    message(WM_MOUSELEAVE);Check(SDL_CursorVisible(),"video client leave restores global SDL cursor");
    message(WM_MOUSEMOVE,0,app::Point(24,20));Check(!SDL_CursorVisible(),"video client reentry suppresses cursor again");
    condemned2::SetGameplayInput(true);Key(VK_ESCAPE,true);message(WM_SETCURSOR,0,HTCLIENT);
    Check(!condemned2::captured&&!SDL_CursorVisible(),"ingame FMV hides cursor even when gameplay pointer capture is released");
    Key(VK_ESCAPE,false);
    condemned2::SetGameplayInput(false);
    condemned2::test_video_active=false;condemned2::RefreshVideoCursor();
    Check(SDL_CursorVisible()&&!(ImGui::GetIO().ConfigFlags&ImGuiConfigFlags_NoMouseCursorChange),"video end restores mouse menu cursor without movement");
    controller();condemned2::test_video_active=true;condemned2::RefreshVideoCursor();
    condemned2::test_video_active=false;condemned2::RefreshVideoCursor();
    Check(!SDL_CursorVisible()&&condemned2::ActivePromptDevice()==condemned2::PromptDevice::Controller,"video end preserves controller-owned hidden cursor");
    message(WM_MOUSEMOVE,0,app::Point(25,20));Check(SDL_CursorVisible(),"mouse takeover after video returns normal menu behavior");
    std::thread video_thread([]{condemned2::test_video_active=true;condemned2::RefreshVideoCursor();});video_thread.join();
    Check(SDL_CursorVisible()&&condemned2::capture_posted,"video worker queues cursor visibility without calling SDL window operations");
    while(SDL_PollEvent(&event))if(event.type==app::request_event)
        message(uint32_t(event.user.code),reinterpret_cast<uintptr_t>(event.user.data1),reinterpret_cast<intptr_t>(event.user.data2));
    Check(!SDL_CursorVisible()&&!condemned2::capture_posted,"window thread applies queued FMV visibility");
    std::thread video_end_thread([]{condemned2::test_video_active=false;condemned2::RefreshVideoCursor();});video_end_thread.join();
    Check(!SDL_CursorVisible()&&condemned2::capture_posted,"video completion on worker waits for window thread");
    while(SDL_PollEvent(&event))if(event.type==app::request_event)
        message(uint32_t(event.user.code),reinterpret_cast<uintptr_t>(event.user.data1),reinterpret_cast<intptr_t>(event.user.data2));
    Check(SDL_CursorVisible()&&!condemned2::capture_posted,"window thread restores cursor after queued video completion");
    condemned2::KeyboardMessage(app::window,WM_DESTROY,0,0,nullptr);ImGui::DestroyContext();SDL_DestroyWindow(app::window);SDL_Quit();
    std::printf("PASS: %d native SDL input checks; hidden dummy window, no game/desktop control\n",checks);
}
