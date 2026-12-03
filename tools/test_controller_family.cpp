// Production SDL controller polling with a virtual pad; no physical input is sent.
#include "../sdk/runtime/core/input.cpp"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace app {
Settings& Get() { static Settings value; return value; }
const GameInfo kGame{};
}
namespace logx { void Write(Level, const char*, ...) {} }
namespace {
int checks = 0;
void Check(bool value, const char* label) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL %d: %s (%s)\n", checks, label, SDL_GetError()); std::exit(1); }
}
}
int main() {
    using input::PadFamily;
    Check(SDL_Init(SDL_INIT_GAMEPAD), "SDL gamepad initialization");
    for (auto type : {SDL_GAMEPAD_TYPE_PS3, SDL_GAMEPAD_TYPE_PS4, SDL_GAMEPAD_TYPE_PS5})
        Check(input::Family(type) == PadFamily::PlayStation, "all supported PlayStation types");
    for (auto type : {SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,
                     SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT, SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR})
        Check(input::Family(type) == PadFamily::Nintendo, "all supported Switch types");
    for (auto type : {SDL_GAMEPAD_TYPE_UNKNOWN, SDL_GAMEPAD_TYPE_STANDARD, SDL_GAMEPAD_TYPE_XBOX360,
                     SDL_GAMEPAD_TYPE_XBOXONE, SDL_GAMEPAD_TYPE_GAMECUBE, SDL_GAMEPAD_TYPE_COUNT})
        Check(input::Family(type) == PadFamily::Xbox, "Xbox and unrecognized types retain Xbox fallback");
    SDL_VirtualJoystickDesc desc{};
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = 4;
    desc.name = "isolated controller-family fixture";
    const auto id = SDL_AttachVirtualJoystick(&desc);
    Check(id != 0, "attach virtual controller");
    char guid[33]{};
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), guid, sizeof(guid));
    app::Get().players[0].pad = 0;
    for (const auto& [type, family] : {std::pair{"PS4", PadFamily::PlayStation},
                                      std::pair{"SwitchPro", PadFamily::Nintendo},
                                      std::pair{"XboxOne", PadFamily::Xbox}}) {
        const std::string mapping = std::string(guid) + ",isolated fixture,a:b0,b:b1,x:b2,y:b3,type:" + type + ",";
        Check(SDL_AddGamepadMapping(mapping.c_str()) >= 0, "install virtual controller mapping");
        input::g_pads[0] = SDL_OpenGamepad(id);
        Check(input::g_pads[0] != nullptr, "open virtual controller");
        auto* joystick = SDL_GetGamepadJoystick(input::g_pads[0]);
        for (int button = 0; button < 4; ++button) {
            Check(SDL_SetJoystickVirtualButton(joystick, button, true), "press virtual physical position");
            SDL_UpdateGamepads();
            const auto pad = input::Poll(0);
            Check(pad.connected && pad.family == family && pad.buttons == (input::kA << button),
                  "production Poll detects family and preserves physical button position");
            SDL_SetJoystickVirtualButton(joystick, button, false);
            SDL_UpdateGamepads();
        }
        SDL_CloseGamepad(input::g_pads[0]);
        input::g_pads[0] = nullptr;
        const auto disconnected = input::Poll(0);
        Check(!disconnected.connected && !disconnected.buttons && disconnected.family == PadFamily::Xbox,
              "disconnected report is neutral with default fallback");
    }
    Check(SDL_DetachVirtualJoystick(id), "detach virtual controller");
    desc.vendor_id=0x054c;desc.product_id=0x05c4; // Actual DualShock 4 USB identity.
    const auto sony=SDL_AttachVirtualJoystick(&desc);
    Check(sony!=0,"attach hardware-identified PlayStation fixture");
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(sony),guid,sizeof(guid));
    const auto xbox_mapping=std::string(guid)+",remapped Sony,a:b0,b:b1,x:b2,y:b3,type:XboxOne,";
    Check(SDL_AddGamepadMapping(xbox_mapping.c_str())>=0,"apply Xbox mapping to identified Sony hardware");
    input::g_pads[0]=SDL_OpenGamepad(sony);
    Check(input::g_pads[0]!=nullptr,"open remapped Sony fixture");
    Check(input::Poll(0).family==PadFamily::PlayStation,"physical identity corrects an Xbox mapping automatically");
    SDL_CloseGamepad(input::g_pads[0]);input::g_pads[0]=nullptr;
    Check(SDL_DetachVirtualJoystick(sony),"detach Sony fixture");
    SDL_Quit();
    std::printf("PASS: %d controller-family assertions; production polling, real SDL, virtual controller\n", checks);
}
